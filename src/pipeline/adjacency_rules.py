"""Name adjacency rules: First+Last pairing, honorifics, initials, line wrapping."""

from __future__ import annotations

from src.pipeline.name_heuristics import (
    GREETING_OR_ROLE_PREFIX,
    HONORIFICS,
    is_comma_name_candidate,
    is_flexible_name_token,
    is_name_shape,
)


def apply_adjacency_rules(
    ctx,
    paired_first: set[int],
    paired_last: set[int],
    isolated_first: set[int],
    reserved: set[int],
) -> None:
    """Annotate pairs/honorifics/ambiguous neighbours; `reserved` spans stay untouched."""
    tokens, _clean_words, low_words = ctx.tokens, ctx.clean_words, ctx.low_words
    tok_feats, nbr_feats, meta_map = ctx.tok_feats, ctx.nbr_feats, ctx.meta_map

    for lid in ctx.ordered_line_ids:
        idxs = ctx.lines[lid]
        for pos, i in enumerate(idxs):
            tok = tokens[i]
            left_i = idxs[pos - 1] if pos > 0 else None
            right_i = idxs[pos + 1] if pos + 1 < len(idxs) else None

            left_tok = tokens[left_i] if left_i is not None else None
            right_tok = tokens[right_i] if right_i is not None else None

            gap_left = (tok.x - left_tok.x2) if left_tok is not None else 9999
            gap_right = (right_tok.x - tok.x2) if right_tok is not None else 9999
            max_adj_gap = max(28, int(round(tok.h * 2.2)))

            left_window = [
                low_words[idxs[k]]
                for k in range(max(0, pos - 3), pos)
                if tokens[idxs[k]].block_id == tok.block_id and (tok.x - tokens[idxs[k]].x2) <= 140
            ]
            if any(w in {"dob", "birth", "born", "birthday"} for w in left_window):
                nbr_feats[i, 12] = 1.0
            if any(w in {"address", "street", "shipping", "billing", "location", "residence"} for w in left_window):
                nbr_feats[i, 13] = 1.0
            if any(
                w in {"ssn", "tax", "tin", "card", "iban", "account", "api", "token", "bearer", "secret", "key"}
                for w in left_window
            ):
                nbr_feats[i, 14] = 1.0

            # Structurally proven PII must never be re-consumed by a name heuristic.
            if i in reserved:
                continue

            if left_tok is not None and gap_left <= max_adj_gap:
                has_right_name = (
                    right_tok is not None
                    and right_i not in reserved
                    and 0 <= gap_right <= max_adj_gap
                    and tok.block_id == right_tok.block_id
                    and is_flexible_name_token(right_tok)
                )
                if low_words[left_i] in GREETING_OR_ROLE_PREFIX and not has_right_name and is_name_shape(tok):
                    nbr_feats[i, 4] = 1.0
                    tok_feats[i, 3] = max(tok_feats[i, 3], 0.92)
                    meta_map[i]["reason"] = f"Greeting/role prefix '{left_tok.text}' + isolated first name"
                if low_words[left_i] in HONORIFICS and (is_name_shape(tok) or is_flexible_name_token(tok)):
                    nbr_feats[i, 5] = 1.0
                    meta_map[i]["forced_type"] = "AMBIGUOUS_NAME"
                    meta_map[i]["span_tokens"] = [left_i, i]
                    meta_map[left_i]["forced_type"] = "NONE"
                    meta_map[i]["reason"] = f"Honorific '{left_tok.text}' + single surname (ambiguous)"
            if tok.text.startswith("@"):
                nbr_feats[i, 4] = 1.0
                tok_feats[i, 3] = max(tok_feats[i, 3], 0.92)
                meta_map[i]["reason"] = "Single @handle without surname"

            if i in paired_first or i in paired_last:
                nbr_feats[i, 8] = 1.0
            if i in isolated_first:
                nbr_feats[i, 9] = 1.0

            if tok.confidence < 0.65 or tok_feats[i, 18] > 0.5:
                nbr_feats[i, 15] = 1.0
                meta_map[i]["reason"] = "Low OCR confidence or truncated name token (manual review)"

            if (
                right_tok is not None
                and right_i is not None
                and right_i not in reserved
                and 0 <= gap_right <= max_adj_gap
                and tok.block_id == right_tok.block_id
            ):
                _pair_right_neighbour(ctx, i, right_i, gap_right)

            if (
                right_tok is not None
                and meta_map[i]["pair_with"] is None
                and right_i not in reserved
                and 45 <= gap_right <= 135
                and i not in paired_first
                and right_i not in paired_last
                and is_name_shape(tok)
                and is_name_shape(right_tok)
            ):
                nbr_feats[i, 10] = 1.0
                nbr_feats[right_i, 10] = 1.0
                nbr_feats[i, 4] = 0.0
                meta_map[i]["pair_with"] = right_i
                meta_map[i]["forced_type"] = "AMBIGUOUS_NAME"
                meta_map[i]["reason"] = f"Wide ambiguous gap ({gap_right}px) between name tokens"
                meta_map[right_i]["reason"] = meta_map[i]["reason"]


def _pair_right_neighbour(ctx, i: int, right_i: int, gap_right: int) -> None:
    tokens, clean_words = ctx.tokens, ctx.clean_words
    tok_feats, nbr_feats, meta_map = ctx.tok_feats, ctx.nbr_feats, ctx.meta_map
    tok = tokens[i]
    right_tok = tokens[right_i]
    cw = clean_words[i]

    if is_name_shape(tok) and tok_feats[right_i, 18] > 0.5 and clean_words[right_i][:1].isupper():
        nbr_feats[i, 15] = 1.0
        nbr_feats[right_i, 15] = 1.0
        nbr_feats[i, 4] = 0.0
        meta_map[i]["pair_with"] = right_i
        meta_map[i]["forced_type"] = "AMBIGUOUS_NAME"
        meta_map[i]["reason"] = "First name + truncated surname (manual review)"
        meta_map[right_i]["reason"] = meta_map[i]["reason"]
    elif is_name_shape(tok) and tok_feats[right_i, 2] > 0.5:
        nbr_feats[i, 6] = 1.0
        nbr_feats[right_i, 7] = 1.0
        nbr_feats[i, 4] = 0.0
        meta_map[i]["pair_with"] = right_i
        meta_map[i]["forced_type"] = "AMBIGUOUS_NAME"
        meta_map[i]["reason"] = "First name + single initial (ambiguous)"
        meta_map[right_i]["reason"] = "Initial paired with first name (ambiguous)"
    elif tok_feats[i, 2] > 0.5 and is_name_shape(right_tok):
        nbr_feats[i, 6] = 1.0
        nbr_feats[right_i, 7] = 1.0
        nbr_feats[i, 4] = 0.0
        meta_map[i]["pair_with"] = right_i
        meta_map[i]["forced_type"] = "AMBIGUOUS_NAME"
        meta_map[i]["reason"] = "Initial + surname (ambiguous)"
        meta_map[right_i]["reason"] = "Surname after initial (ambiguous)"
    elif tok_feats[i, 22] > 0.5 and is_comma_name_candidate(tok) and is_flexible_name_token(right_tok):
        nbr_feats[i, 1] = 0.95
        nbr_feats[i, 2] = 1.0
        nbr_feats[right_i, 0] = 0.95
        nbr_feats[right_i, 2] = 1.0
        nbr_feats[i, 4] = 0.0
        meta_map[i]["pair_with"] = right_i
        meta_map[i]["forced_type"] = "FULL_NAME"
        meta_map[i]["reason"] = "Comma-inverted full name (Last, First)"
        meta_map[right_i]["reason"] = "Comma-inverted full name (Last, First)"
    elif (
        tok_feats[i, 22] == 0.0
        and is_flexible_name_token(tok)
        and is_flexible_name_token(right_tok)
        and tok_feats[right_i, 22] == 0.0
    ):
        dual = max(tok_feats[i, 5], tok_feats[right_i, 5])
        if dual >= 0.7:
            nbr_feats[i, 11] = dual
            nbr_feats[right_i, 11] = dual
            nbr_feats[i, 4] = 0.0
            meta_map[i]["pair_with"] = right_i
            meta_map[i]["forced_type"] = "AMBIGUOUS_NAME"
            meta_map[i]["reason"] = f"Dual-use ambiguous name/noun pair '{cw} {clean_words[right_i]}'"
            meta_map[right_i]["reason"] = meta_map[i]["reason"]
        elif tok_feats[right_i, 18] > 0.5 or right_tok.confidence < 0.65:
            nbr_feats[i, 15] = 1.0
            nbr_feats[right_i, 15] = 1.0
            nbr_feats[i, 4] = 0.0
            meta_map[i]["pair_with"] = right_i
            meta_map[i]["forced_type"] = "AMBIGUOUS_NAME"
            meta_map[i]["reason"] = "Truncated or low-confidence surname (manual review)"
            meta_map[right_i]["reason"] = meta_map[i]["reason"]
        else:
            nbr_feats[i, 1] = 0.92
            nbr_feats[right_i, 0] = 0.92
            tok_feats[i, 3] = 0.92
            tok_feats[right_i, 4] = 0.92
            nbr_feats[i, 4] = 0.0
            meta_map[i]["pair_with"] = right_i
            meta_map[i]["forced_type"] = "FULL_NAME"
            meta_map[i]["reason"] = "Adjacent structural First Name + Last Name"
            meta_map[right_i]["reason"] = "Adjacent structural First Name + Last Name"


def apply_line_wrapped_pairs(ctx, reserved: set[int]) -> None:
    """First name on one line, surname directly below in the same column."""
    tokens = ctx.tokens
    tok_feats, nbr_feats, meta_map = ctx.tok_feats, ctx.nbr_feats, ctx.meta_map
    for l_idx in range(len(ctx.ordered_line_ids) - 1):
        row_a = ctx.lines[ctx.ordered_line_ids[l_idx]]
        row_b = ctx.lines[ctx.ordered_line_ids[l_idx + 1]]
        for ia in row_a:
            if ia in reserved or not is_name_shape(tokens[ia]):
                continue
            if (
                nbr_feats[ia, 1] > 0.0
                or nbr_feats[ia, 4] > 0.0
                or nbr_feats[ia, 5] > 0.0
                or nbr_feats[ia, 6] > 0.0
                or nbr_feats[ia, 8] > 0.0
                or nbr_feats[ia, 9] > 0.0
                or tok_feats[ia, 22] > 0.0
                or meta_map[ia]["forced_type"] is not None
                or meta_map[ia]["pair_with"] is not None
            ):
                continue
            ta = tokens[ia]
            for ib in row_b:
                if ib in reserved:
                    continue
                if (
                    nbr_feats[ib, 5] > 0.0
                    or nbr_feats[ib, 0] > 0.0
                    or nbr_feats[ib, 8] > 0.0
                    or meta_map[ib]["forced_type"] is not None
                    or meta_map[ib]["pair_with"] is not None
                ):
                    continue
                tb = tokens[ib]
                dy = tb.y - ta.y2
                if 0 <= dy <= max(24, int(1.8 * ta.h)) and abs(tb.x - ta.x) <= 45:
                    if is_name_shape(tb):
                        nbr_feats[ia, 8] = 1.0
                        nbr_feats[ib, 8] = 1.0
                        meta_map[ia]["pair_with"] = ib
                        meta_map[ia]["forced_type"] = "FULL_NAME"
                        meta_map[ia]["reason"] = "Line-wrapped First Name + Last Name"
                        meta_map[ib]["reason"] = "Line-wrapped First Name + Last Name"
                        break
