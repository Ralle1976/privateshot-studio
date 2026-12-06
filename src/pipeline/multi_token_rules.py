"""Multi-token joins for PII the recogniser split apart (e-mail, phone, card, street)."""

from __future__ import annotations

from src.pipeline.mailbox import email_candidate
from src.pipeline.pii_patterns import STREET_SUFFIXES, is_phone_number
from src.pipeline.span_rules import MAX_JOIN_GAP_PX, _gap, _is_cardlike, _is_phone_fragment


def apply_multi_token_rules(ctx, reserved: set[int]) -> None:
    """Join remaining split PII (e-mail, phone, card groups, US-style street) around claimed spans."""
    tokens = ctx.tokens
    clean, low = ctx.clean_words, ctx.low_words
    tok_feats, nbr_feats, meta = ctx.tok_feats, ctx.nbr_feats, ctx.meta_map

    for lid in ctx.ordered_line_ids:
        idxs = ctx.lines[lid]

        # E-Mail, whose '@' the recogniser read as a token of its own. Mirror of the
        # native repair (src/native/privateshot_inference.cpp, "Mehrteilige
        # E-Mail-Adresse (@-getrennt)").
        for pos in range(len(idxs) - 1):
            i0, i1 = idxs[pos], idxs[pos + 1]
            if i0 in reserved or i1 in reserved:
                continue
            if tokens[i0].block_id != tokens[i1].block_id:
                continue
            if not (0 <= _gap(tokens, i0, i1) <= MAX_JOIN_GAP_PX):
                continue
            if tokens[i1].text.strip() == "@" and pos + 2 < len(idxs):
                i2 = idxs[pos + 2]
                if i2 in reserved or tokens[i2].block_id != tokens[i0].block_id:
                    continue
                if not (0 <= _gap(tokens, i1, i2) <= MAX_JOIN_GAP_PX):
                    continue
                joined = tokens[i0].text.strip() + "@" + tokens[i2].text.strip()
                if email_candidate(joined) is None:
                    continue
                for k in (i0, i1, i2):
                    tok_feats[k, 9] = 1.0
                    meta[k]["forced_type"] = "EMAIL"
                    meta[k]["reason"] = "E-Mail-Adresse, '@' als eigenes Token gelesen"
                meta[i0]["span_tokens"] = [i0, i1, i2]
                reserved.update({i0, i1, i2})
                continue
            haengt = tokens[i0].text.rstrip().endswith("@") or tokens[i1].text.lstrip().startswith("@")
            if not haengt:
                continue
            joined = tokens[i0].text.strip() + tokens[i1].text.strip()
            if email_candidate(joined) is None:
                continue
            for k in (i0, i1):
                tok_feats[k, 9] = 1.0
                meta[k]["forced_type"] = "EMAIL"
                meta[k]["reason"] = "E-Mail-Adresse, '@' am Tokenrand gelesen"
            meta[i0]["span_tokens"] = [i0, i1]
            reserved.update({i0, i1})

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


__all__ = ["apply_multi_token_rules"]
