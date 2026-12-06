"""Name adjacency rules: First+Last pairing, honorifics, initials, name particles."""

from __future__ import annotations

from src.pipeline.name_heuristics import (
    GREETING_OR_ROLE_PREFIX,
    HONORIFICS,
    is_comma_name_candidate,
    is_flexible_name_token,
    is_name_particle,
    is_name_shape,
)
from src.pipeline.person_slot_rules import (
    _promote_person_slots_after_prepositions,
    _rescue_damaged_person_rows,
)

# Exact DOB label window plus the ClearType tolerance: one same-length
# substitution. Only the DOB window gets the fuzzy path - a swapped letter in
# the address/SSN windows would drag arbitrary numbers into REDACT.
_DOB_LABELS = frozenset(
    {"dob", "birth", "born", "birthday", "geburtsdatum", "geburtstag", "geb", "geboren"}
)


def _dob_label_hit(window: list) -> bool:
    """Exact DOB label, or one same-length substitution in which a DIGIT was
    swapped in ('Gebur1sdatum' matches 'geburtsdatum').

    Only a digit counts as the damaged glyph: ClearType turns a letter into a
    digit ('t' -> '1'), not into another letter. A letter-for-letter swap is a
    different word - and one letter is enough to make a first name look like a
    label: 'Birte' is one letter from 'birth', and a chat timestamp behind it
    would then be redacted as a date of birth.
    """
    for w in window:
        if w in _DOB_LABELS:
            return True
        for lbl in _DOB_LABELS:
            if len(w) != len(lbl):
                continue
            if sum(a != b for a, b in zip(w, lbl)) != 1:
                continue
            if any(a.isdigit() != b.isdigit() for a, b in zip(w, lbl)):
                return True
    return False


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
            # Mirror of the native label window (privateshot_inference.cpp:5475:
            # dob|birth|born|geburtsdatum|geburtstag|geb|geboren); "birthday" stays
            # as a reference extra so English UI labels keep working. ClearType
            # swaps single glyphs inside labels ('Gebur1sdatum' for
            # 'Geburtsdatum'), so one same-length substitution is tolerated on top
            # of the exact words - only for the DOB window; address and SSN
            # windows stay exact because a swapped letter there would drag
            # arbitrary numbers into REDACT.
            if _dob_label_hit(left_window):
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
                    _pair_right_neighbour(ctx, i, right_i, gap_right, idxs, pos, reserved)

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

            # Name chain with a nobiliary particle: "Maximilian von Bergmann".
            # Mirror of the native rule (src/native/privateshot_inference.cpp,
            # "Vorname von/van der/de la/da ... Nachname"). The particle is part of
            # the span, so its pixels are burned with the name.
            if (
                right_tok is not None
                and pos + 2 < len(idxs)
                and meta_map[i]["pair_with"] is None
                and meta_map[i]["forced_type"] is None
                and right_i not in reserved
                and 0 <= gap_right <= max_adj_gap
                and tok.block_id == right_tok.block_id
                and is_name_shape(tok)
                and is_name_particle(right_tok)
            ):
                last_i = idxs[pos + 2]
                last_tok = tokens[last_i]
                gap_last = last_tok.x - right_tok.x2
                if (
                    last_i not in reserved
                    and 0 <= gap_last <= max_adj_gap
                    and tok.block_id == last_tok.block_id
                    and is_name_shape(last_tok)
                ):
                    span = [i, right_i, last_i]
                    nbr_feats[i, 1] = 0.92
                    nbr_feats[last_i, 0] = 0.92
                    tok_feats[i, 3] = 0.92
                    tok_feats[last_i, 4] = 0.92
                    nbr_feats[i, 4] = 0.0
                    meta_map[i]["span_tokens"] = span
                    meta_map[i]["forced_type"] = "FULL_NAME"
                    meta_map[i]["reason"] = "First name + name particle + Last name"
                    meta_map[right_i]["forced_type"] = "NONE"
                    meta_map[right_i]["reason"] = "Name particle inside a full name"
                    meta_map[last_i]["reason"] = "First name + name particle + Last name"
                    reserved.update(span)
                    continue

    _rescue_damaged_person_rows(ctx, reserved)
    _promote_person_slots_after_prepositions(ctx, reserved)


def _pair_right_neighbour(
    ctx, i: int, right_i: int, gap_right: int, idxs: list, pos: int, reserved: set
) -> None:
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
        # An avatar initial must not swallow the head of a full name chain: in
        # "A Anna-Lena Fuchs" the first name pairs with the surname, while the
        # 'Initial + surname' pair would consume the first name and leave the
        # chain broken behind a review region over the wrong two tokens.
        if pos + 2 < len(idxs):
            succ_i = idxs[pos + 2]
            succ_tok = tokens[succ_i]
            succ_gap = succ_tok.x - right_tok.x2
            succ_max_gap = max(28, int(round(right_tok.h * 2.2)))
            if (
                succ_i not in reserved
                and 0 <= succ_gap <= succ_max_gap
                and right_tok.block_id == succ_tok.block_id
                and is_name_shape(succ_tok)
            ):
                return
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



# The native preposition trigger set (privateshot_inference.cpp:5325). 'am' is
# deliberately absent: date phrases ("Rate am 01.12.") are not person slots.
PREPOSITION_TRIGGERS = frozenset({"bei", "an", "von", "mit", "fuer", "durch", "via", "from", "by", "per"})
