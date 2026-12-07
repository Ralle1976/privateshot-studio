"""Structural name heuristics (no personal-name lists, no network, no ML).

The rules here are purely shape/layout based: dictionary nouns, honorifics, abstract
German suffixes and UI chrome words are filtered out so that only token shapes that
*can* be a person name reach the ONNX classifier.

The word lists live in `src/pipeline/ui_vocabulary.py`, which is generated from the
native engine (`scripts/gen_ui_vocabulary.py`). The native engine owns them: if the
two implementations decide differently which tokens may be a name, the cross-platform
benchmarks measure a different program than the one that ships.

Every lookup against those lists uses the *folded* form of a word (ä->ae, ö->oe,
ü->ue, ß->ss, ı->i ...), because the native lists are written in ASCII
transliteration. The raw word is kept for the shape tests (title case, initials).
"""

from __future__ import annotations

import re

from src.pipeline.ocr_engine import OCRToken
from src.pipeline.pii_patterns import RE_INITIAL, clean_word, fold_german, is_de_street_name
from src.pipeline.pii_patterns import RE_NAME_WORD as RE_TITLECASE
from src.pipeline.ui_vocabulary import (
    GREETING_OR_ROLE_PREFIX,
    HONORIFICS,
    NAME_PARTICLES,
)
from src.pipeline.ui_vocabulary import UI_STOPWORDS as _NATIVE_UI_STOPWORDS

# The native engine's stop word list is the base. These are the words the reference
# pipeline additionally excluded and the native list does not contain - a union, not
# a replacement: dropping them would let interface chrome ("EUR EUR", "Copy", "Row")
# through as a person name again.
PYTHON_EXTRA_STOPWORDS = frozenset({
    "active", "admin", "ago", "agreement", "analytics", "app", "approved", "back",
    "backlog", "best", "board", "channel", "clause", "click", "column", "commented",
    "comments", "contract", "contractor", "copy", "create", "created", "day", "days",
    "dear", "debug", "delete", "directory", "done", "drafts", "effektivzinssatz",
    "error", "eur", "expiry", "fatal", "field", "form", "gbp", "here", "hour",
    "hours", "issue", "kreditbetrag", "label", "line", "linux", "logout", "mac",
    "main", "member", "members", "mins", "monatsrate", "next", "note", "notes",
    "organization", "overview", "page", "paste", "payload", "pending", "previous",
    "rate", "record", "records", "regards", "reports", "restschuld", "row", "sdk",
    "section", "sent", "signature", "sincerely", "sollzinssatz", "sort", "sprint",
    "stack", "staff", "step", "summary", "table", "tags", "thread", "ticket",
    "trace", "trash", "type", "updated", "usd", "user", "users", "value", "vendor",
    "verified", "warn", "yesterday", "zins", "zinsanteil",
})

UI_STOPWORDS = _NATIVE_UI_STOPWORDS | PYTHON_EXTRA_STOPWORDS

# The native particle list also contains German articles, weekday abbreviations and
# country codes. Between two name-shaped tokens those would re-create the very
# pattern the chain rule must not produce ("Das Paket", "Di Anbei"), so only the
# unambiguous nobiliary particles are used inside a name chain.
NAME_CHAIN_PARTICLES = frozenset({
    "van", "von", "la", "le", "da", "dos", "del", "della", "du", "de", "dei", "mac",
})

NON_NAME_ABSTRACT_SUFFIXES = (
    "ung", "heit", "keit", "schaft", "tion", "taet", "anz", "enz", "nis",
    "plan", "zeit", "liste", "bereich", "modus", "status", "datum", "nummer",
    "fehler", "meldung", "schritt", "schritte", "datei", "dateien", "ordner",
    "konto", "fenster", "leiste", "taste", "anzeige", "ansicht", "speicher",
    "suche", "filter", "hilfe", "system", "version", "abteilung",
    "ische", "liche", "bare", "lose", "hafte", "ierte",
)


def _clean_word(text: str) -> str:
    return clean_word(text)


def folded_word(tok: OCRToken) -> str:
    """The token in the form the native engine compares against its word lists."""
    return fold_german(clean_word(tok.text))


def has_non_name_abstract_suffix(low: str) -> bool:
    return any(len(low) >= len(suf) + 2 and low.endswith(suf) for suf in NON_NAME_ABSTRACT_SUFFIXES)


def is_street_or_place_word(low: str) -> bool:
    """A street or city compound is geography, not a surname.

    The measured S17 false alarms were table rows the recogniser read as
    'Tankstelle Ringallee' / 'Beispielhandel Musterstadt' and the name rules
    paired each second word as a surname. The native engine refuses the same
    shapes: its street-word test uses the same ends-with semantics and its place
    words are vetoed behind the NER gate. Street names are caught by the shared
    DE street-suffix test; city names get the same treatment when they carry the
    German city suffix with a stem in front ('Musterstadt', but not 'Stadt').
    """
    return (len(low) >= 8 and low.endswith("stadt")) or is_de_street_name(low)


def _is_titlecase_word(cw: str) -> bool:
    """Unicode-aware TitleCase test: 'Müller', 'Weiß', 'Ødegård', 'Karl-Heinz'."""
    return bool(cw) and cw[0].isupper() and bool(RE_TITLECASE.match(cw))


def _blocked_low(low: str) -> bool:
    """Is this word excluded from the name vocabulary?

    `low` must be the folded form (see `folded_word`). A name particle is blocked
    here on purpose: on its own, "von" is not a name. It is allowed *inside* a name
    chain, which the adjacency rules assemble - the same layering the native engine
    uses.
    """
    return (
        low in UI_STOPWORDS
        or low in HONORIFICS
        or low in GREETING_OR_ROLE_PREFIX
        or has_non_name_abstract_suffix(low)
        or is_street_or_place_word(low)
    )


def is_camel_case_identifier(cw: str) -> bool:
    """Is this a software identifier ('UserSessionManager') rather than a person name?

    Mirror of the native `IsCamelCaseIdentifier`
    (src/native/privateshot_inference.cpp): an upper-case letter directly after a
    lower-case one, when it is followed by another lower-case letter or is the
    second such transition. The adjacency is character-wise, so a hyphen or an
    apostrophe keeps 'Anna-Lena' and "O'Brien" name-shaped.
    """
    if len(cw) < 4:
        return False
    transitions = 0
    for i in range(2, len(cw)):
        if cw[i].isupper() and cw[i - 1].islower():
            if cw[:i] in ("Mc", "Mac"):
                continue
            transitions += 1
            if (i + 1 < len(cw) and cw[i + 1].islower()) or transitions >= 2:
                return True
    return False


_COMPOUND_SPLIT = re.compile(r"[-.]")


def _compound_parts_plausible(cw: str) -> bool:
    """Hyphen/dot compounds need name-word halves on both sides.

    'Anna-Lena' passes ('Anna' + 'Lena'); recogniser debris like 'Hil-i' (a
    ClearType misread of 'Hilfe') fails on the one-letter remainder, and a file
    name like 'Protokoll.pdf' fails because a real compound part is TitleCase
    with at least three letters.
    """
    parts = _COMPOUND_SPLIT.split(cw)
    if len(parts) <= 1:
        return True
    return all(len(p) >= 3 and p.isalpha() and p[0].isupper() for p in parts)


def is_name_shape(tok: OCRToken) -> bool:
    cw = _clean_word(tok.text)
    if len(cw) < 3:
        return False
    if _blocked_low(folded_word(tok)):
        return False
    if any(ch.isdigit() for ch in cw):
        return False
    if is_camel_case_identifier(cw):
        return False
    if _is_titlecase_word(cw):
        # A hyphen compound passes the titlecase regex as a whole ('Karl-Heinz'),
        # but recogniser debris hides behind the same shape: every compound part
        # must itself be a plausible name word.
        return _compound_parts_plausible(cw)
    # ClearType reads the hyphen of 'Anna-Lena' as a dot ('Anna.Lena'); a dot is
    # no name character for the whole-word regex. Accept a dotted compound only
    # when every part is a real name word, which rejects file names
    # ('Protokoll.pdf') and debris ('Hil-i' has no dot at all).
    return "." in cw and _compound_parts_plausible(cw)


def is_name_shape_word(word: str) -> bool:
    """The name shape of a plain word (not an OCR token).

    The file-name rule asks for it: the parts of a file name are words, not tokens.
    """
    return is_name_shape(OCRToken(0, word, 0, 0, 0, 0, 1.0, 0, 0))


def is_comma_name_candidate(tok: OCRToken) -> bool:
    cw = _clean_word(tok.text)
    if len(cw) < 2:
        return False
    if _blocked_low(folded_word(tok)):
        return False
    if any(ch.isdigit() for ch in cw):
        return False
    if is_camel_case_identifier(cw):
        return False
    return cw[0].isupper() and all(ch.isalpha() or ch in "'-’" for ch in cw)


def is_flexible_name_token(tok: OCRToken) -> bool:
    if is_name_shape(tok):
        return True
    cw = _clean_word(tok.text)
    if len(cw) < 3:
        return False
    if _blocked_low(folded_word(tok)):
        return False
    return cw.isalpha() and cw.isupper()


def is_name_particle(tok: OCRToken) -> bool:
    """Is this token a nobiliary particle ("Maximilian von Bergmann")?

    Only a plain lower-case word counts: a capitalised "Von" is a name candidate in
    its own right, and a particle that carries a label ("von:") is a label. The
    particle's own stop word membership is deliberately not consulted - the native
    engine resolves the same overlap by position, not by precedence.
    """
    raw = tok.text.strip()
    if raw.endswith((":", ";", ",", "?", "!")):
        return False
    cw = _clean_word(raw)
    if len(cw) < 3 or not cw.isalpha() or not cw.islower():
        return False
    folded = fold_german(cw)
    return folded in NAME_PARTICLES and folded in NAME_CHAIN_PARTICLES


def is_initial_token(raw: str) -> bool:
    return bool(RE_INITIAL.match(raw.strip(",")))
