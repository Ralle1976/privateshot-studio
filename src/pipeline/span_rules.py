"""Multi-token span rules: joins structured PII that OCR/screen readers split apart.

All rules are layout-gated (same line/block, small horizontal gap) so that unrelated
columns are never merged. High-precision patterns additionally force the region type,
because a downstream ONNX gate must not be able to veto a regex that already matched.
"""

from __future__ import annotations

import re
from typing import Dict, List

from src.pipeline.pii_patterns import (
    RE_IBAN,
    RE_IBAN_HEAD,
    RE_VAT_ID,
    STREET_SUFFIXES,
    de_street_span,
    ip_address_kind,
    ip_candidate,
    is_phone_number,
    join_spaced_iban,
    normalize_iban_chunk,
)

MAX_JOIN_GAP_PX = 30
MAX_SPAN_TOKENS = 8

_CARD_GROUPING = re.compile(r"^\d{4}[\s\-]?\d{4}[\s\-]?\d{4}[\s\-]?\d{4}$")


def _is_cardlike(text: str) -> bool:
    """4x4 digit grouping is a card block, not a phone number."""
    return bool(_CARD_GROUPING.match(text))


def _is_phone_fragment(word: str) -> bool:
    """Digits plus the separators/parens a split phone number may consist of."""
    body = word.lstrip("+")
    if not body:
        return False
    return all(ch.isdigit() or ch in " -./()" for ch in body)

# Token feature index -> PII type. A fired high-precision regex is authoritative;
# the ONNX classifier may only add findings, never suppress these.
FORCED_FEATURES: Dict[int, str] = {
    9: "EMAIL",
    11: "SSN_TAX_ID",
    12: "CREDIT_CARD",
    13: "IBAN_ACCOUNT",
    16: "API_KEY_SECRET",
}


def _gap(tokens, left: int, right: int) -> int:
    return int(tokens[right].x) - (int(tokens[left].x) + int(tokens[left].w))


def _joinable(tokens, idxs: List[int]) -> bool:
    for a, b in zip(idxs, idxs[1:]):
        if tokens[a].line_id != tokens[b].line_id or tokens[a].block_id != tokens[b].block_id:
            return False
        if not (0 <= _gap(tokens, a, b) <= MAX_JOIN_GAP_PX):
            return False
    return True


def _force(meta_map: dict, idxs: List[int], type_name: str, reason: str) -> None:
    for k in idxs:
        meta_map[k]["forced_type"] = type_name
        meta_map[k]["reason"] = reason
    meta_map[idxs[0]]["span_tokens"] = list(idxs)


def claim_high_confidence_spans(ctx) -> set[int]:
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
            if ip_address_kind(cw) or ip_address_kind(ip_candidate(tokens[i].text)):
                _force(meta, [i], "IP_ADDRESS", "IP address literal")
                reserved.add(i)
                pos += 1
                continue

            if RE_VAT_ID.match(cw.upper()):
                _force(meta, [i], "SSN_TAX_ID", "VAT identification number")
                reserved.add(i)
                pos += 1
                continue

            # Spaced / split IBAN in the printed 4-char group format.
            window = idxs[pos : pos + MAX_SPAN_TOKENS]
            if len(window) >= 2 and RE_IBAN_HEAD.match(normalize_iban_chunk(clean[window[0]])):
                joined_words = [clean[k] for k in window]
                joined = join_spaced_iban(joined_words)
                if joined is not None:
                    compact, consumed = joined
                    span = window[:consumed]
                    if _joinable(tokens, span) and RE_IBAN.match(compact):
                        _force(meta, span, "IBAN_ACCOUNT", "Grouped IBAN (country prefix + digit blocks)")
                        reserved.update(span)
                        pos += consumed
                        continue

            # German order: house number follows the street name.
            if pos + 1 < len(idxs):
                nxt = idxs[pos + 1]
                if de_street_span([clean[i], clean[nxt]], 0) == [0, 1] and _joinable(tokens, [i, nxt]):
                    _force(meta, [i, nxt], "STREET_ADDRESS", "German street + house number")
                    reserved.update([i, nxt])
                    pos += 2
                    continue

            pos += 1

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


def apply_multi_token_rules(ctx, reserved: set[int]) -> None:
    """Join remaining split PII (phone, card groups, US-style street) around claimed spans."""
    tokens = ctx.tokens
    clean, low = ctx.clean_words, ctx.low_words
    tok_feats, nbr_feats, meta = ctx.tok_feats, ctx.nbr_feats, ctx.meta_map

    for lid in ctx.ordered_line_ids:
        idxs = ctx.lines[lid]

        for pos in range(len(idxs) - 1):
            i0, i1 = idxs[pos], idxs[pos + 1]
            if low[i0] == "bearer" and len(clean[i1]) >= 10 and i1 not in reserved:
                tok_feats[i1, 16] = 1.0
                meta[i1]["reason"] = "Bearer API secret token"

        for pos in range(len(idxs) - 2):
            i0, i1, i2 = idxs[pos], idxs[pos + 1], idxs[pos + 2]
            if any(k in reserved for k in (i0, i1, i2)):
                continue
            if clean[i0].isdigit() and len(clean[i0]) <= 6 and _gap(tokens, i0, i1) <= MAX_JOIN_GAP_PX:
                if low[i2] in STREET_SUFFIXES and _gap(tokens, i1, i2) <= MAX_JOIN_GAP_PX:
                    span = [i0, i1, i2]
                    if pos + 3 < len(idxs) and low[idxs[pos + 3]] in {"apt", "ste", "suite", "unit", "#"}:
                        span.append(idxs[pos + 3])
                        if pos + 4 < len(idxs):
                            span.append(idxs[pos + 4])
                    for k in span:
                        tok_feats[k, 14] = 1.0
                        nbr_feats[k, 13] = 1.0
                        meta[k]["forced_type"] = "STREET_ADDRESS"
                        meta[k]["reason"] = "Multi-token street address pattern"
                    meta[i0]["span_tokens"] = span
                    reserved.update(span)

        for pos in range(len(idxs) - 3):
            grp = idxs[pos : pos + 4]
            if any(k in reserved for k in grp):
                continue
            if all(len(clean[k]) == 4 and clean[k].isdigit() for k in grp):
                if all(_gap(tokens, grp[j], grp[j + 1]) <= 25 for j in range(3)):
                    for k in grp:
                        tok_feats[k, 12] = 1.0
                        nbr_feats[k, 14] = 1.0
                        meta[k]["forced_type"] = "CREDIT_CARD"
                        meta[k]["reason"] = "16-digit credit card block"
                    meta[grp[0]]["span_tokens"] = grp
                    reserved.update(grp)

        # Phone joins run last: 4x4 card groups and IBAN blocks are more specific.
        # Longest run first so "(0711) 12 34 56" is claimed as one span, not as pairs.
        claimed_phone = False
        for length in (4, 3, 2):
            if claimed_phone:
                break
            for pos in range(len(idxs) - length + 1):
                span = idxs[pos : pos + length]
                if any(k in reserved for k in span):
                    continue
                if not all(_is_phone_fragment(tokens[k].text.strip()) for k in span):
                    continue
                if not all(_gap(tokens, span[j], span[j + 1]) <= 25 for j in range(length - 1)):
                    continue
                # Raw token text keeps area-code parentheses that clean_word strips.
                joined = " ".join(tokens[k].text.strip() for k in span)
                if _is_cardlike(joined) or not is_phone_number(joined):
                    continue
                for k in span:
                    tok_feats[k, 10] = 1.0
                    meta[k]["forced_type"] = "PHONE_NUMBER"
                    meta[k]["reason"] = "Multi-token phone number"
                meta[span[0]]["span_tokens"] = list(span)
                reserved.update(span)
                claimed_phone = True
                break


__all__ = ["claim_high_confidence_spans", "apply_multi_token_rules", "FORCED_FEATURES"]
