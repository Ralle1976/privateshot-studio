"""Multi-token span rules: joins structured PII that OCR/screen readers split apart.

All rules are layout-gated (same line/block, small horizontal gap) so that unrelated
columns are never merged. High-precision patterns additionally force the region type,
because a downstream ONNX gate must not be able to veto a regex that already matched.
"""

from __future__ import annotations

import re
from typing import Dict, List

from src.pipeline.pii_patterns import (
    CLEAN_STRIP_CHARS,
    RE_IBAN,
    RE_IBAN_HEAD,
    RE_VAT_ID,
    de_street_span,
    ip_address_kind,
    ip_candidate,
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
            if enable_ip_address and (
                ip_address_kind(cw) or ip_address_kind(ip_candidate(tokens[i].text))
            ):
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
