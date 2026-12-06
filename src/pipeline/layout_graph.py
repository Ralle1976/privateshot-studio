"""Spatial Token Neighborhood & Layout Context Graph (24 token + 16 neighbor features).

Builds the feature tensors consumed by `models/gliner25_pii_layout.onnx` and the
`meta_map` that carries forced types/reasons for structurally proven findings.
"""

from __future__ import annotations

from dataclasses import dataclass
from typing import Dict, List, Optional

import numpy as np

from src.pipeline.adjacency_rules import apply_adjacency_rules
from src.pipeline.line_wrap_rules import apply_line_wrapped_pairs
from src.pipeline.mailbox import email_candidate
from src.pipeline.multi_token_rules import apply_multi_token_rules
from src.pipeline.name_heuristics import (
    GREETING_OR_ROLE_PREFIX,
    HONORIFICS,
    UI_STOPWORDS,
    _is_titlecase_word,
    folded_word,
    is_initial_token,
    is_name_shape,
)
from src.pipeline.ocr_engine import OCRToken
from src.pipeline.pii_patterns import (
    RE_API_SECRET,
    RE_CC_FULL,
    RE_DOB,
    RE_IBAN,
    RE_SSN,
    STREET_SUFFIXES,
    clean_word,
    is_phone_number,
    normalize_iban_chunk,
)
from src.pipeline.span_rules import claim_high_confidence_spans
from src.pipeline.ui_vocabulary import AMBIGUOUS_DICTIONARY_WORDS

MAX_TOKENS = 20000  # O(n^2) row assembly: refuse pathological inputs instead of hanging


@dataclass
class LayoutContext:
    tokens: List[OCRToken]
    clean_words: List[str]
    low_words: List[str]
    fold_words: List[str]
    tok_feats: np.ndarray
    nbr_feats: np.ndarray
    meta_map: Dict[int, dict]
    lines: Dict[int, List[int]]
    ordered_line_ids: List[int]


def _assign_rows(tokens: List[OCRToken]) -> tuple[Dict[int, List[int]], List[float]]:
    y_order = sorted(range(len(tokens)), key=lambda idx: (tokens[idx].cy, tokens[idx].x))
    lines: Dict[int, List[int]] = {}
    row_cys: List[float] = []
    for idx in y_order:
        cy = tokens[idx].cy
        matched_row = None
        for r_id, r_cy in enumerate(row_cys):
            if abs(cy - r_cy) <= 10.0:
                matched_row = r_id
                break
        if matched_row is None:
            matched_row = len(row_cys)
            row_cys.append(cy)
            lines[matched_row] = []
        lines[matched_row].append(idx)
    for lid in lines:
        lines[lid].sort(key=lambda idx: tokens[idx].x)
    return lines, row_cys


def _detect_form_and_table_pairs(
    ctx: LayoutContext,
) -> tuple[set[int], set[int], set[int], Optional[int]]:
    """Pair First/Last Name form fields and table columns; returns pairing sets."""
    tokens, low_words, meta_map = ctx.tokens, ctx.low_words, ctx.meta_map

    form_first_tokens: List[int] = []
    form_last_tokens: List[int] = []
    table_first_col_xs: List[int] = []
    table_last_col_xs: List[int] = []
    table_header_y: Optional[int] = None

    for lid in ctx.ordered_line_ids:
        idxs = ctx.lines[lid]
        for pos, i in enumerate(idxs):
            lw = low_words[i]
            next_lw = low_words[idxs[pos + 1]] if pos + 1 < len(idxs) else ""
            next_raw = tokens[idxs[pos + 1]].text if pos + 1 < len(idxs) else ""
            if lw in {"first", "given", "vorname"} and next_lw.startswith("name"):
                if next_raw.endswith(":"):
                    if pos + 2 < len(idxs):
                        val_i = idxs[pos + 2]
                        dx_val = tokens[val_i].x - tokens[idxs[pos + 1]].x2
                        if dx_val < 95 and low_words[val_i] not in {"last", "family", "empty", "blank", "n/a", "-", ""}:
                            form_first_tokens.append(val_i)
                else:
                    table_first_col_xs.append(tokens[i].x)
                    table_header_y = tokens[i].y2
            elif lw in {"first_name", "\"first_name\""}:
                if pos + 1 < len(idxs):
                    val_i = idxs[pos + 1]
                    if low_words[val_i] not in {"", "null", "none"}:
                        form_first_tokens.append(val_i)
            elif lw in {"last", "family", "surname", "nachname"} and next_lw.startswith("name"):
                if next_raw.endswith(":"):
                    if pos + 2 < len(idxs):
                        val_i = idxs[pos + 2]
                        dx_val = tokens[val_i].x - tokens[idxs[pos + 1]].x2
                        if dx_val < 95 and low_words[val_i] not in {"empty", "blank", "n/a", "-", ""}:
                            form_last_tokens.append(val_i)
                else:
                    table_last_col_xs.append(tokens[i].x)
                    table_header_y = tokens[i].y2
            elif lw in {"last_name", "\"last_name\""}:
                if pos + 1 < len(idxs):
                    val_i = idxs[pos + 1]
                    if low_words[val_i] not in {"", "null", "none"}:
                        form_last_tokens.append(val_i)

    paired_form_first: set[int] = set()
    paired_form_last: set[int] = set()
    isolated_form_first: set[int] = set()

    for fi in form_first_tokens:
        ft = tokens[fi]
        best_li = None
        best_dist = 1e9
        for li in form_last_tokens:
            lt = tokens[li]
            dy = abs(lt.cy - ft.cy)
            dx = abs(lt.x - ft.x)
            if (dy <= 24 and dx <= 520) or (0 < lt.y - ft.y <= 95 and dx <= 160):
                dist = dy * 2.0 + dx
                if dist < best_dist:
                    best_dist = dist
                    best_li = li
        if best_li is not None:
            paired_form_first.add(fi)
            paired_form_last.add(best_li)
            meta_map[fi]["reason"] = "Layout-paired First Name + Last Name form field"
            meta_map[best_li]["reason"] = "Layout-paired Last Name + First Name form field"
        else:
            isolated_form_first.add(fi)
            meta_map[fi]["reason"] = "Isolated First Name field (Last Name blank/absent)"

    if table_first_col_xs and table_last_col_xs and table_header_y is not None:
        for lid in ctx.ordered_line_ids:
            idxs = ctx.lines[lid]
            if not idxs or tokens[idxs[0]].y <= table_header_y:
                continue
            row_f = [
                i
                for i in idxs
                if any((cx - 48) <= tokens[i].x <= (cx + 90) for cx in table_first_col_xs)
                and is_name_shape(tokens[i])
            ]
            row_l = [
                i
                for i in idxs
                if any((cx - 48) <= tokens[i].x <= (cx + 90) for cx in table_last_col_xs)
                and is_name_shape(tokens[i])
            ]
            if row_f and row_l:
                for fi in row_f:
                    paired_form_first.add(fi)
                    meta_map[fi]["reason"] = "Table column-paired First + Last Name"
                for li in row_l:
                    paired_form_last.add(li)
                    meta_map[li]["reason"] = "Table column-paired First + Last Name"
            elif row_f and not row_l:
                for fi in row_f:
                    isolated_form_first.add(fi)
                    meta_map[fi]["reason"] = "Table column isolated First Name (empty Last Name cell)"

    return paired_form_first, paired_form_last, isolated_form_first, table_header_y


def _token_features(ctx: LayoutContext, paired_first: set[int], paired_last: set[int], isolated_first: set[int]) -> None:
    tokens, clean_words, low_words = ctx.tokens, ctx.clean_words, ctx.low_words
    fold_words = ctx.fold_words
    tok_feats = ctx.tok_feats
    for i, tok in enumerate(tokens):
        raw = tok.text
        cw = clean_words[i]
        lw = low_words[i]
        fw = fold_words[i]
        n_ch = max(len(raw), 1)

        tok_feats[i, 0] = 1.0 if _is_titlecase_word(cw) else 0.0
        tok_feats[i, 1] = 1.0 if (len(cw) >= 2 and cw.isalpha() and cw.isupper()) else 0.0
        tok_feats[i, 2] = 1.0 if is_initial_token(raw) else 0.0
        # Purely structural role priors (no hardcoded name lists)
        tok_feats[i, 3] = 0.92 if (i in isolated_first or i in paired_first) else 0.0
        tok_feats[i, 4] = 0.92 if (i in paired_last) else 0.0
        tok_feats[i, 5] = 1.0 if lw in AMBIGUOUS_DICTIONARY_WORDS else 0.0
        tok_feats[i, 6] = 1.0 if fw in HONORIFICS else 0.0
        tok_feats[i, 7] = 1.0 if fw in GREETING_OR_ROLE_PREFIX else 0.0
        tok_feats[i, 8] = 1.0 if raw.startswith("@") else 0.0
        tok_feats[i, 9] = 1.0 if email_candidate(raw) else 0.0
        tok_feats[i, 10] = 1.0 if is_phone_number(cw) else 0.0
        tok_feats[i, 11] = 1.0 if RE_SSN.match(cw) else 0.0
        tok_feats[i, 12] = 1.0 if RE_CC_FULL.match(cw) and sum(c.isdigit() for c in cw) >= 13 else 0.0
        tok_feats[i, 13] = 1.0 if RE_IBAN.match(normalize_iban_chunk(cw)) else 0.0
        tok_feats[i, 14] = 1.0 if (fw in STREET_SUFFIXES and fw not in HONORIFICS) else 0.0
        tok_feats[i, 15] = 1.0 if RE_DOB.match(cw) else 0.0
        tok_feats[i, 16] = 1.0 if RE_API_SECRET.match(cw) else 0.0
        tok_feats[i, 17] = float(np.clip(tok.confidence, 0.0, 1.0))
        tok_feats[i, 18] = 1.0 if raw.endswith("...") or raw.endswith("…") else 0.0
        tok_feats[i, 19] = min(len(raw), 32) / 32.0
        tok_feats[i, 20] = sum(c.isdigit() for c in raw) / n_ch
        tok_feats[i, 21] = sum(c.isalpha() for c in raw) / n_ch
        tok_feats[i, 22] = 1.0 if raw.endswith(",") else 0.0
        tok_feats[i, 23] = 1.0 if fw in UI_STOPWORDS else 0.0


def build_layout_graph(
    tokens: List[OCRToken], enable_ip_address: bool = False
) -> tuple[np.ndarray, np.ndarray, Dict[int, dict]]:
    """Build 24 token features + 16 spatial/layout neighborhood features per token.

    `enable_ip_address` mirrors the native engine's opt-in IP layer: with it off
    (the factory default) an address in a build log stays untouched.
    """
    n = len(tokens)
    if n > MAX_TOKENS:
        raise ValueError(
            f"Refusing to classify {n} tokens (limit {MAX_TOKENS}); split the screenshot region first."
        )

    tok_feats = np.zeros((n, 24), dtype=np.float32)
    nbr_feats = np.zeros((n, 16), dtype=np.float32)
    meta_map: Dict[int, dict] = {
        i: {
            "pair_with": None,
            "span_tokens": [i],
            "reason": "ONNX token classification",
            "forced_type": None,
        }
        for i in range(n)
    }
    if n == 0:
        return tok_feats, nbr_feats, meta_map

    lines, row_cys = _assign_rows(tokens)
    ordered_line_ids = sorted(lines.keys(), key=lambda lid: row_cys[lid])
    ctx = LayoutContext(
        tokens=tokens,
        clean_words=[clean_word(t.text) for t in tokens],
        low_words=[clean_word(t.text).lower() for t in tokens],
        fold_words=[folded_word(t) for t in tokens],
        tok_feats=tok_feats,
        nbr_feats=nbr_feats,
        meta_map=meta_map,
        lines=lines,
        ordered_line_ids=ordered_line_ids,
    )

    paired_first, paired_last, isolated_first, _ = _detect_form_and_table_pairs(ctx)
    _token_features(ctx, paired_first, paired_last, isolated_first)
    reserved = claim_high_confidence_spans(ctx, enable_ip_address)
    apply_adjacency_rules(ctx, paired_first, paired_last, isolated_first, reserved)
    apply_line_wrapped_pairs(ctx, reserved)
    apply_multi_token_rules(ctx, reserved)
    return tok_feats, nbr_feats, meta_map
