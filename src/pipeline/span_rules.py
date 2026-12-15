"""Multi-token span rules: joins structured PII that OCR/screen readers split apart.

All rules are layout-gated (same line/block, small horizontal gap) so that unrelated
columns are never merged. High-precision patterns additionally force the region type,
because a downstream ONNX gate must not be able to veto a regex that already matched.
"""
from __future__ import annotations

import re
from typing import Dict, List, Optional

from src.pipeline.ip_literals import ZERO_LOOKALIKES, ip_address_kind, ip_token_kind
from src.pipeline.name_heuristics import is_name_shape
from src.pipeline.pii_patterns import (
    CLEAN_STRIP_CHARS,
    RE_IBAN,
    RE_IBAN_HEAD,
    RE_VAT_ID,
    de_street_span,
    ean13_ok,
    join_spaced_iban,
    klebte_ziffern,
    luhn_ok,
    normalize_iban_chunk,
    ziffern_gruppen,
)

MAX_JOIN_GAP_PX = 30
MAX_SPAN_TOKENS = 8

_CARD_GROUPING = re.compile(r"^\d{4}[\s\-]?\d{4}[\s\-]?\d{4}[\s\-]?\d{4}$")


def _is_cardlike(text: str) -> bool:
    """4x4 digit grouping is a card block, not a phone number."""
    return bool(_CARD_GROUPING.match(text))


def _is_phone_fragment(word: str) -> bool:
    """Digits plus separators/parens; OCR-glued edge punctuation is stripped first."""
    body = word.strip(CLEAN_STRIP_CHARS).lstrip("+")
    if not body:
        return False
    return all(ch.isdigit() or ch in " -./()," for ch in body)

# Token feature index -> PII type. A fired high-precision regex is authoritative;
# the ONNX classifier may only add findings, never suppress these.
FORCED_FEATURES: Dict[int, str] = {
    9: "EMAIL",
    11: "SSN_TAX_ID",
    12: "CREDIT_CARD",
    13: "IBAN_ACCOUNT",
    16: "API_KEY_SECRET",
}


def _vierer_bloecke(gruppen: List[int]) -> bool:
    """Do the printed groups add up to blocks of four?

    The recogniser splits a group ('1112' as '111 1' or as four single digits) and
    merges two ('5555 4444' as '55554444'), both measured on the shipped front-ends.
    The group sizes are therefore only walked greedily: a group that is a multiple
    of four fills whole blocks, smaller ones have to sum to exactly four.
    """
    offen = 0
    for g in gruppen:
        if g <= 0:
            return False
        if g % 4 == 0:
            if offen:
                return False
            continue
        offen += g
        if offen > 4:
            return False
        if offen == 4:
            offen = 0
    return offen == 0


def _ist_kartenblock(ziffern: str, gruppen: List[int]) -> bool:
    """The shipped engine's card contract, mirrored (privateshot_inference.cpp).

    Sixteen digits in groups of four are a card by SHAPE. The reference's own clean
    4x4 path already claims that shape without a checksum (`RE_CC_FULL` sets the
    structural feature), so the glued path must not be weaker than it: an OCR that
    garbled one digit of the card would otherwise leave the first eight digits
    readable in the redacted screenshot, which is exactly what the S17 measurement
    showed before the glue rule existed.

    A run that is not 4x4 proves nothing by shape and needs the checksum, and an
    EAN-13 article number is never a card - the same two guards the native engine
    applies. One group of sixteen proves nothing either (`IsCardShape`,
    card_glue.cpp needs two or more groups): the checksum decides.
    """
    if not ziffern.isdigit():
        return False
    if len(ziffern) == 16 and len(gruppen) >= 2 and _vierer_bloecke(gruppen):
        return True
    if 13 <= len(ziffern) <= 19 and ziffern[0] != "0" and not ean13_ok(ziffern):
        return luhn_ok(ziffern)
    return False


def _gap(tokens, left: int, right: int) -> int:
    return int(tokens[right].x) - (int(tokens[left].x) + int(tokens[left].w))


def _joinable(tokens, idxs: List[int]) -> bool:
    for a, b in zip(idxs, idxs[1:]):
        if tokens[a].line_id != tokens[b].line_id or tokens[a].block_id != tokens[b].block_id:
            return False
        if not (0 <= _gap(tokens, a, b) <= MAX_JOIN_GAP_PX):
            return False
    return True


def _gap_joinable(tokens, idxs: List[int]) -> bool:
    """Row-scoped joinability: tight x-gaps only. The OCR engine's line ids jitter
    inside a visual line (dense GDI line pitch, `_assign_rows` 10px cy tolerance),
    so tokens of one printed IBAN can carry different engine line ids - the row
    plus the gap gate is the visual-line authority here."""
    return all(0 <= _gap(tokens, a, b) <= MAX_JOIN_GAP_PX for a, b in zip(idxs, idxs[1:]))


def _looks_like_ip_fragment(text: str) -> bool:
    """Check if a token looks like an IP fragment (octets, hextets, dots, colons)."""
    if not text:
        return False
    allowed = set("0123456789.:") | set(ZERO_LOOKALIKES)
    return all(ch in allowed for ch in text)


def _join_spaced_ip(tokens_list: list[str]) -> Optional[tuple[str, int]]:
    """Join adjacent tokens that form an IPv4/IPv6 literal.

    Returns (joined_text, tokens_consumed) or None if no valid IP found.
    """
    if len(tokens_list) < 2:
        return None
    for window_size in range(2, min(len(tokens_list), 6) + 1):
        window = tokens_list[:window_size]
        if not all(_looks_like_ip_fragment(t) for t in window):
            continue
        joined = "".join(window)
        kind = ip_address_kind(joined)
        if kind is not None:
            return joined, window_size
    return None


def _force(meta_map: dict, idxs: List[int], type_name: str, reason: str) -> None:
    for k in idxs:
        meta_map[k]["forced_type"] = type_name
        meta_map[k]["reason"] = reason
    meta_map[idxs[0]]["span_tokens"] = list(idxs)


def claim_high_confidence_spans(ctx, enable_ip_address: bool = False) -> set[int]:
    """Claim tokens whose regex already proves structured PII (single token + joins)."""
    tokens = ctx.tokens
    clean, tok_feats = ctx.clean_words, ctx.tok_feats
    meta = ctx.meta_map
    reserved: set[int] = set()

    for lid in ctx.ordered_line_ids:
        idxs = ctx.lines[lid]
        pos = 0
        while pos < len(idxs):
            i = idxs[pos]
            cw = clean[i]

            # IPv4/IPv6 literals (online identifiers under GDPR Art. 4(1)).
            # The layer is opt-in: with it off, an address in a build log stays
            # untouched - the same factory default the native engine ships.
            if enable_ip_address:
                # First try single token
                kind = ip_token_kind(
                    cw, tokens[i].text,
                    clean[idxs[pos - 1]] if pos > 0 else "",
                )
                if kind:
                    _force(meta, [i], "IP_ADDRESS", "IP address literal")
                    reserved.add(i)
                    pos += 1
                    continue
                # Then try joining with adjacent tokens on the same line
                # Look ahead up to 5 tokens (IPv6 can be longer)
                for window_size in range(2, min(6, len(idxs) - pos) + 1):
                    window = idxs[pos:pos + window_size]
                    # Check if all tokens in window are on same line/block and within gap
                    same_line = all(tokens[window[0]].line_id == tokens[k].line_id and
                                    tokens[window[0]].block_id == tokens[k].block_id
                                    for k in window)
                    gaps_ok = all(0 <= _gap(tokens, a, b) <= MAX_JOIN_GAP_PX
                                  for a, b in zip(window, window[1:]))
                    if not (same_line and gaps_ok):
                        continue
                    # Join and validate
                    joined = "".join(clean[k] for k in window)
                    kind = ip_address_kind(joined)
                    if kind:
                        _force(meta, window, "IP_ADDRESS", "IP address literal (joined)")
                        reserved.update(window)
                        pos += window_size
                        break
                else:
                    pos += 1
                    continue
                break

            if RE_VAT_ID.match(cw.upper()):
                _force(meta, [i], "SSN_TAX_ID", "VAT identification number")
                reserved.add(i)
                pos += 1
                continue

            # Spaced / split IBAN in the printed 4-char group format.
            window = idxs[pos : pos + MAX_SPAN_TOKENS]
            if len(window) >= 2 and RE_IBAN_HEAD.match(normalize_iban_chunk(clean[window[0]])):
                # The OCR engine's line ids jitter inside a visual line (dense GDI
                # line pitch, `_assign_rows` 10px cy tolerance): tokens of one
                # printed IBAN arrive split across engine lines, and neighbouring
                # rows merge into one y-band so the raw window can run across a
                # printed line boundary. Try row-robust candidate shapes, in
                # precision order: the authoritative full window, the same window
                # gated by gaps only (engine-line jitter inside one visual line),
                # then the contiguous same-line run (x-disjoint row merges). The
                # gap gate (<=30px) keeps every candidate visually contiguous;
                # structural regex + mod97 keep it an IBAN.
                candidates = [(window, _joinable)]
                head_line = (tokens[window[0]].line_id, tokens[window[0]].block_id)
                if any((tokens[k].line_id, tokens[k].block_id) != head_line for k in window[1:]):
                    candidates.append((window, _gap_joinable))
                    run = [window[0]]
                    for k in window[1:]:
                        if (tokens[k].line_id, tokens[k].block_id) != head_line:
                            break
                        run.append(k)
                    if len(run) >= 2:
                        candidates.append((run, _joinable))
                claimed = False
                for cand, gate in candidates:
                    joined = join_spaced_iban([clean[k] for k in cand])
                    if joined is None:
                        continue
                    compact, consumed = joined
                    span = cand[:consumed]
                    if gate(tokens, span) and RE_IBAN.match(compact):
                        _force(meta, span, "IBAN_ACCOUNT", "Grouped IBAN (country prefix + digit blocks)")
                        reserved.update(span)
                        pos += consumed
                        claimed = True
                        break
                if claimed:
                    continue

            # German order: house number follows the street name.
            if pos + 1 < len(idxs):
                nxt = idxs[pos + 1]
                if de_street_span([clean[i], clean[nxt]], 0) == [0, 1] and _joinable(tokens, [i, nxt]):
                    _force(meta, [i, nxt], "STREET_ADDRESS", "German street + house number")
                    reserved.update([i, nxt])
                    pos += 2
                    continue

            # German PLZ + city: a bare five-digit ZIP block followed by a
            # titlecase city word ("67890 Musterhausen"). ClearType can destroy
            # the street name ('G,'), so the address claim anchors on the ZIP:
            # five adjacent digits are never a date/amount shape here, and the
            # city word keeps the claim specific enough for a forced REDACT.
            if pos + 1 < len(idxs):
                nxt = idxs[pos + 1]
                if (
                    len(clean[i]) == 5
                    and clean[i].isdigit()
                    and is_name_shape(tokens[nxt])
                    and _joinable(tokens, [i, nxt])
                ):
                    _force(meta, [i, nxt], "STREET_ADDRESS", "German ZIP code + city name")
                    reserved.update([i, nxt])
                    pos += 2
                    continue

            pos += 1

    # A card number the recogniser glued onto its label. Measured S17 defect: the
    # front-end read 'Guthabenkarte 5555 4444 3333 1111' as ONE word
    # ('Guthabenkar1e55554444') plus the two clean groups '3333' and '1111'. The 4x4
    # rule needs four clean four-digit words, so it never fired - only the trailing
    # eight digits were claimed (as a phone number) and the first eight stayed
    # readable in the redacted screenshot. The block is judged by the shipped
    # engine's contract (`_ist_kartenblock`), so the glued path is never weaker than
    # the clean one.
    for lid in ctx.ordered_line_ids:
        idxs = ctx.lines[lid]
        for pos, i in enumerate(idxs):
            if i in reserved:
                continue
            # One glued group is enough: the recogniser also glues only the first
            # group ('Kartennummer:5555 4444 3333 1111'), and the verdict below
            # runs over the digits of the whole run.
            kleb = klebte_ziffern(clean[i], min_digits=4)
            if kleb is None:
                continue
            span = [i]
            ziffern = kleb[1]
            gruppen = ziffern_gruppen(ziffern)
            ziffern = ziffern.replace("-", "")
            for j in idxs[pos + 1 :]:
                if j in reserved or _gap(tokens, span[-1], j) > MAX_JOIN_GAP_PX:
                    break
                if clean[j] == "-":
                    # A hyphen printed between two card groups belongs to the block;
                    # the shipped engine carries it in the run the same way.
                    span.append(j)
                    continue
                if not clean[j].isdigit() or not 1 <= len(clean[j]) <= 6:
                    break
                if len(ziffern) + len(clean[j]) > 19:
                    break
                span.append(j)
                ziffern += clean[j]
                gruppen.append(len(clean[j]))
                if len(ziffern) >= 19:
                    break
            while span and clean[span[-1]] == "-":
                span.pop()
            if not _ist_kartenblock(ziffern, gruppen):
                continue
            for k in span:
                tok_feats[k, 12] = 1.0
            _force(meta, span, "CREDIT_CARD", "Kartennummer an ihre Beschriftung geklebt")
            reserved.update(span)

    # Strong single-token features (email, IBAN, card, tax id, API secret).
    for i in range(len(tokens)):
        if i in reserved:
            continue
        for feat_idx, type_name in FORCED_FEATURES.items():
            if tok_feats[i, feat_idx] >= 0.5:
                _force(meta, [i], type_name, "Structural pattern match")
                reserved.add(i)
                break
    return reserved
