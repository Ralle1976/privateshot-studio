"""The comparable form of a text, and the rule that accounts for it.

The corpus gates compare what a front-end READ with what the corpus WROTE.
The two write the same person differently:

- the native engine (`Windows.Media.Ocr`) keeps the Unicode: "Yılmaz"
- the ONNX front-end transliterates it: "Yilmaz" (dotless i -> i)

Without a fold the two forms are different words. The gate then cannot see the
surname it did not recognise: it certifies the name as removed, and it writes
its own evidence file with the surname still readable in it. Measured on the
scene `S17` before this module existed: the gate reported PASS while the
written file still carried "Yilmaz" (185 of 450 pixels of the surname field
were still ink).

`vergleichsnorm` folds every Latin diacritic to its base letter. It is
deliberately NOT the German transliteration ("ä" -> "ae") that the engine uses
for its word lists (`src/pipeline/pii_patterns.fold_german`): the gate has to
recognise what the recogniser wrote, and the recogniser writes the base letter.
Both sides of every comparison go through the same fold, so the fold can only
make the comparison more forgiving, never asymmetric.

The second half is the accounting. The recogniser merges neighbouring groups,
so one token can carry several words of an item ("8765 4321" was read as one
token "87654321"). Such a token carries both words. A token that carries a word
together with something else ("Guthabenkarte 5555 4444" read as one token) does
NOT: the rest of it is not part of the item, and the gate cannot say what the
digits in it mean. An item with a word that nothing accounts for is never
certified as removed.
"""

from __future__ import annotations

import re
import unicodedata
from typing import Dict, Iterable, List, Optional, Set

# The Latin letters whose base letter is not reachable by decomposition: the
# dotless i, the stroked l, the o with stroke, the eth, the sharp s.
_BASIS = {
    "ı": "i",
    "ł": "l",
    "ø": "o",
    "đ": "d",
    "ð": "d",
    "þ": "th",
    "æ": "ae",
    "œ": "oe",
    "ß": "ss",
    "ħ": "h",
    "ŧ": "t",
    "ŋ": "ng",
    "ſ": "s",
}

# Combining marks: they survive a decomposition and are not characters of the word.
_KOMBINIEREND = range(0x0300, 0x0370)

_NICHTS = re.compile(r"\W+", re.UNICODE)


def basis(text: str) -> str:
    """Every Latin letter of the text reduced to its base letter."""
    out: List[str] = []
    for ch in text:
        mapped = _BASIS.get(ch)
        if mapped is None:
            mapped = _BASIS.get(ch.lower())
        if mapped is not None:
            out.append(mapped)
            continue
        zerlegt = unicodedata.normalize("NFD", ch)
        out.append("".join(c for c in zerlegt if ord(c) not in _KOMBINIEREND))
    return "".join(out)


def vergleichsnorm(text: str) -> str:
    """The comparable form of a text: no non-word characters, lower case, no diacritics.

    The word list lookups of the engine use `fold_german` (the German
    transliteration); this is the other direction - what the recogniser is able
    to write. "Yılmaz" and "Yilmaz" are the same name for the gate, "Straße"
    and "Strasse" likewise.
    """
    return basis(_NICHTS.sub("", str(text)).lower())


def zerlege(text: str, woerter: Set[str]) -> Optional[List[str]]:
    """Cut the text into the words of the item - None when it does not fit.

    The recogniser merges neighbouring groups: "8765 4321" was read as the one
    token "87654321". Such a token carries both words of the item. A token
    that carries a word together with something else ("Guthabenkarte 5555 4444"
    read as one token) does not fit: the rest of it is not part of the item.
    """
    if not text:
        return None
    if text in woerter:
        return [text]
    for laenge in range(len(text) - 1, 0, -1):
        kopf = text[:laenge]
        if kopf not in woerter:
            continue
        rest = text[laenge:]
        if not rest:
            return [kopf]
        zerlegt = zerlege(rest, woerter)
        if zerlegt is not None:
            return [kopf, *zerlegt]
    return None


def wort_erfasst(wort: str, woerter: Set[str], gelesen: Iterable[str]) -> bool:
    """Does the reading account for this word of the item?

    A token that IS the word accounts for it, and so does a token that is a
    merge of the item's words. Nothing else does: a word that only shares a
    fragment with a token is the surname the gate must not lose sight of.
    """
    formen = set(gelesen)
    if wort in formen:
        return True
    return any(wort in (zerlege(form, woerter) or []) for form in formen)


def komposition(wort: str, formen: Iterable[str]) -> List[str]:
    """The consecutive tokens that compose this word.

    The recogniser may also SPLIT a group: the native engine read the card
    number "1111" as four single "1". Those tokens carry the word.
    """
    formen_liste = list(formen)
    for start in range(len(formen_liste)):
        rest = wort
        kette: List[str] = []
        for form in formen_liste[start:]:
            if not form or not rest.startswith(form):
                break
            rest = rest[len(form):]
            kette.append(form)
            if not rest:
                return kette
    return []


def traeger_der_woerter(woerter: Iterable[str], formen: Iterable[str]) -> Dict[str, List[str]]:
    """Which token forms carry each word of the item.

    A word is carried by the token that IS it, by a token that is a merge of the
    item's words, or by the consecutive tokens the recogniser split it into.
    An empty list means: nothing accounts for this word.
    """
    formen_liste = list(formen)
    form_set = set(formen_liste)
    wort_set = set(woerter)
    ergebnis: Dict[str, List[str]] = {}
    for wort in wort_set:
        traeger: List[str] = []
        if wort in form_set:
            traeger.append(wort)
        else:
            for form in form_set:
                zerlegt = zerlege(form, wort_set)
                if zerlegt and wort in zerlegt:
                    traeger.append(form)
                    break
            if not traeger:
                traeger = komposition(wort, formen_liste)
        ergebnis[wort] = traeger
    return ergebnis


def unerfasste_woerter(woerter: Iterable[str], gelesen: Iterable[str]) -> List[str]:
    """The words of the item that the reading does not account for."""
    traeger = traeger_der_woerter(woerter, gelesen)
    return [wort for wort, t in traeger.items() if not t]
