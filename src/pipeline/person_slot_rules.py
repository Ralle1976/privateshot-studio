"""Person-slot promotion after prepositions (native mirror).

The native engine collects a person span after "bei|an|von|mit|fuer|durch|via|
from|by|per" and tests each following token with the lenient IsPersonSlotToken
(src/native/privateshot_inference.cpp): content tokens may be OCR-garbled words
the strict name shapes reject ("Geteilt von: Yusuf Demir" read as 'von=' and
'~usuf'), because the region stays AMBIGUOUS (manual review) and never silent.

Sharp GDI/ClearType reads additionally glue trigger and first content word into
ONE token ("von: Yusuf", "von:Yusuf") or leave the trigger as the last word of a
label token ("Geteilt von:"). Both shapes are handled here on the reference side:
the native trigger loop reads whole tokens, so the split shapes would silently
drop the person span - and under-redaction is the dangerous failure mode.
"""

from __future__ import annotations

import re

from src.pipeline.name_heuristics import GREETING_OR_ROLE_PREFIX, UI_STOPWORDS

# The native trigger list (privateshot_inference.cpp:5325). 'am' is deliberately
# absent: date phrases ("Rate am 01.12.") are not person slots.
PREPOSITION_TRIGGERS = frozenset(
    {"bei", "an", "von", "mit", "fuer", "durch", "via", "from", "by", "per"}
)

_TRIGGER_PREFIX = re.compile(
    rf"^({'|'.join(sorted(PREPOSITION_TRIGGERS))})\s*[:=]\s*(.+)$",
    re.IGNORECASE,
)


def _glued_trigger_rest(clean: str) -> str | None:
    """Trigger + first content word sharing one OCR token: 'von: Yusuf',
    'von:Yusuf'. Returns the content part, or None when the token does not
    carry a glued person slot."""
    m = _TRIGGER_PREFIX.match(clean)
    if m is None:
        return None
    return m.group(2).strip() or None


def _ends_with_trigger(low: str) -> bool:
    """Multi-word label token ending in the bare trigger: 'Geteilt von:'."""
    stripped = low.rstrip(":=").strip()
    if " " not in stripped:
        return False
    return stripped.rsplit(" ", 1)[-1] in PREPOSITION_TRIGGERS


def _slot_word(word: str, low: str) -> bool:
    """Lenient person-slot content test (letters vs digits vs alien chars)."""
    if low in UI_STOPWORDS or low in GREETING_OR_ROLE_PREFIX:
        return False
    buchstaben = sum(ch.isalpha() for ch in word)
    ziffern = sum(ch.isdigit() for ch in word)
    fremd = len(word) - buchstaben - ziffern
    return not (buchstaben < 1 or ziffern > buchstaben or fremd > 1)


def _promote_person_slots_after_prepositions(ctx, reserved: set[int]) -> None:
    """Reference mirror of the native preposition person slot
    (privateshot_inference.cpp "bei|an|von|mit|fuer|durch|via|from|by|with|per" ->
    collect_person_span with the lenient IsPersonSlotToken content test): a person
    slot may begin after a preposition, and its content tolerates OCR-garbled
    tokens the strict name-shape rules would drop ("Geteilt von: Yusuf Demir" with
    'Yusuf' misread as '~usuf', the trigger read as 'von='). Regions stay
    AMBIGUOUS (manual review), never silent. Glued trigger shapes ("von: Yusuf")
    stay review-side only: the native loop reads whole tokens.
    """
    tokens, clean_words, low_words = ctx.tokens, ctx.clean_words, ctx.low_words
    tok_feats, nbr_feats, meta_map = ctx.tok_feats, ctx.nbr_feats, ctx.meta_map
    for lid in ctx.ordered_line_ids:
        idxs = ctx.lines[lid]
        for pos, i in enumerate(idxs):
            if i in reserved or meta_map[i]["forced_type"] is not None or meta_map[i]["pair_with"] is not None:
                continue
            glued_rest = _glued_trigger_rest(clean_words[i])
            if glued_rest is not None and not _slot_word(glued_rest, glued_rest.lower()):
                glued_rest = None
            trailing = glued_rest is None and _ends_with_trigger(low_words[i])
            if glued_rest is None and not trailing:
                if low_words[i].rstrip("=") not in PREPOSITION_TRIGGERS:
                    continue
            trigger = tokens[i]
            start_x2 = trigger.x2
            inhalt: list[int] = [i] if glued_rest is not None else []
            prev_x2 = start_x2
            for k in idxs[pos + 1 : pos + 3]:
                tok = tokens[k]
                gap = tok.x - prev_x2
                prev_x2 = tok.x2
                if tok.block_id != trigger.block_id or not (0 <= gap <= 28):
                    break
                if (
                    k in reserved
                    or meta_map[k]["forced_type"] is not None
                    or meta_map[k]["pair_with"] is not None
                ):
                    break
                if not (_person_slot_token(tok, clean_words[k], low_words[k])):
                    break
                inhalt.append(k)
            if not inhalt:
                continue
            for k in inhalt:
                nbr_feats[k, 15] = 1.0
                meta_map[k]["reason"] = "Person slot after preposition (manual review)"
            tok_feats[inhalt[0], 3] = 0.92
            if len(inhalt) > 1:
                tok_feats[inhalt[1], 4] = 0.92
                meta_map[inhalt[0]]["pair_with"] = inhalt[1]
            meta_map[inhalt[0]]["span_tokens"] = list(inhalt)
            meta_map[inhalt[0]]["forced_type"] = "AMBIGUOUS_NAME"
            reserved.update(inhalt)


def _person_slot_token(tok, cw: str, low: str) -> bool:
    """Lenient person-slot content test, reference mirror of the native
    IsPersonSlotToken (privateshot_inference.cpp): accepts OCR-garbled words that
    never pass the strict name shapes, rejects labels, emails, digit-dominant
    tokens and tokens with more than one alien character.
    """
    raw = tok.text.strip()
    if "@" in raw or raw.endswith(":") or raw.endswith("!"):
        return False
    return _slot_word(cw, low)
