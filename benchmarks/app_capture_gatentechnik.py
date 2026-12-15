"""The shared comparison technique of the app-capture corpus gates.

Three gates read the same corpus and judge the same ground-truth items: the
write axis (`app_capture_leak_suite`), the detector axis
(`app_capture_detector_axis`) and the shipped-engine gate
(`app_capture_native_benchmark`). Each of them carried its own copy of the
comparison primitives - three copies are three chances to drift, and the
diacritics blind spot of wave 5 was exactly such a drift. One copy, one norm.

The gates differ in the shape of their regions: the Python gates work on the
`RedactionRegion` dataclass, the native gate reads the engine's diag JSON and
works on plain dicts. The helpers below accept both.

Three match tolerances live here, and they are deliberately not the same:

  `traeger`                     - a token carries the string in either direction,
                                 each from six characters up. The detector axis
                                 searches its false alarms with this one.
  `traeger_einseitig`           - the token carries the expected string, from six
                                 characters up. The shipped-engine gate searches
                                 its false alarms with this one; the independent
                                 reading (`app_capture_unabhaengig.py`) matches the
                                 words it read with it.
  `traeger_ohne_laengenschutz`  - the token carries the expected string, with no
                                 length guard at all. The shipped-engine gate
                                 locates a part-of-word item with this one: there
                                 the item is a *part* of the word, so a short part
                                 may be the whole match.

The stricter rule finds more potential false alarms. None of the three may be
replaced by another without measuring the gate verdicts again.

Narrower than all three, `scharfes_s_als_b`: both recognisers read the sharp s of
large type as a capital B ("BergstraBe 41" for "Bergstraße 41"), and no fold turns
the one into the other. Only a word that carries the glyph has such a printed
form, so nothing else is matched through it. The independent reading counts it as
the word - as the control, and as the rest it still reads. The write axis keeps
the strict comparison (`app_capture_schreib_achse.brennplan`).
"""

from __future__ import annotations

import re
import sys
from pathlib import Path
from typing import Any, Iterator, List

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from src.pipeline.key_rescue import praefix_treffer
from src.pipeline.name_heuristics import UI_STOPWORDS
from src.pipeline.pii_patterns import fold_german
from src.pipeline.text_compare import (
    traeger_der_woerter,
    unerfasste_woerter,
    vergleichsnorm,
)
from src.pipeline.ui_vocabulary import NAME_PARTICLES

MIN_WORT = 3

ENTFERNT = "ENTFERNT"
LECK = "LECK"
ZWEIFEL = "ZWEIFEL"
UNLESBAR = "UNLESBAR"

# The gate compares what the front-end read with what the corpus wrote, and the two
# write a diacritic name differently ("Yılmaz" / "Yilmaz"). One shared fold, so no
# gate can certify a name as removed whose surname it never saw.
norm = vergleichsnorm

MIN_FRAGMENT_ZIFFERN = 6
MIN_ITEM_ZIFFERN = 12


def _achse(obj: Any, feld: str) -> int:
    """The x/y/w/h of a region or a token.

    The Python gates work on dataclasses, the native gate on the plain dicts of
    the engine's diag JSON.
    """
    wert = obj[feld] if isinstance(obj, dict) else getattr(obj, feld)
    return int(wert)


def _text(obj: Any) -> str:
    """The text of a token."""
    return str(obj["text"]) if isinstance(obj, dict) else str(obj.text)


def _bedeutende_woerter(eintrag: dict) -> Iterator[str]:
    """The significant words of an item.

    Stop words and name particles are left out - a generic word like "von" would
    otherwise match every occurrence of it in the scene and turn an innocent
    survivor into a false alarm.
    """
    for wort in str(eintrag["text"]).split():
        if len(wort) < MIN_WORT:
            continue
        gefalten = fold_german(wort.lower())
        if gefalten in UI_STOPWORDS or gefalten in NAME_PARTICLES:
            continue
        yield wort


def item_wort_normen(eintrag: dict) -> List[str]:
    """The significant words of an item, in order."""
    return [norm(wort) for wort in _bedeutende_woerter(eintrag)]


def scharfes_s_als_b(eintrag: dict) -> dict[str, str]:
    """The words of the item with a sharp s as a recogniser prints them: with a
    capital B for it.

    Maps the norm of the printed form to the norm of the word - "bergstrabe" to
    "bergstrasse". Both recognisers read the sharp s of large type that way
    ("BergstraBe 41"), and no fold turns the one into the other: the street would
    have no carrier although the reader demonstrably reads it. The printed form
    stands in for its word in both directions of a rule - as the control that the
    reader reads the item, and as the rest it still reads of it.
    """
    formen: dict[str, str] = {}
    for wort in _bedeutende_woerter(eintrag):
        if "ß" in wort:
            formen.setdefault(norm(wort.replace("ß", "b")), norm(wort))
    return formen


def item_normen(eintrag: dict) -> set:
    """The survivor norms of an item: the whole item plus each long word.

    The whole item carries the ground truth as one string, each long word is
    what a recogniser that split the item would read.
    """
    text = str(eintrag["text"])
    normen = {norm(text)} | {norm(wort) for wort in text.split() if len(wort) >= MIN_WORT}
    normen.discard("")
    return normen


def erwartete_normen(eintraege: List[dict]) -> set:
    """Normalized forms of every expected item: the whole item plus each word of it."""
    normen: set = set()
    for eintrag in eintraege:
        normen |= item_normen(eintrag)
    return normen


def deckt(region: Any, token: Any) -> bool:
    """Is this token inside the region (token centre inside the box)?"""
    cx = _achse(token, "x") + _achse(token, "w") // 2
    cy = _achse(token, "y") + _achse(token, "h") // 2
    return (_achse(region, "x") <= cx <= _achse(region, "x") + _achse(region, "w")
            and _achse(region, "y") <= cy <= _achse(region, "y") + _achse(region, "h"))


def deckt_teil(region: Any, box: List[int]) -> bool:
    """Does the region cover this pixel box completely?"""
    x0, x1, y0, y1 = box
    return (_achse(region, "x") <= x0 and _achse(region, "x") + _achse(region, "w") >= x1
            and _achse(region, "y") <= y0 and _achse(region, "y") + _achse(region, "h") >= y1)


def ueberlappt(region: Any, box: List[int]) -> bool:
    """Does the region's area intersect the item's pixel box?

    Part-of-word items are claimed by area intersection, not by exact box
    containment: a few pixels of drift between the engine that drew the sheet
    and the recogniser's glyph box must not turn into a fake leak. The
    surviving-ink check carries the proof: a region that misses part of the item
    leaves glyph strokes behind and those count as surviving ink.
    """
    x0, x1, y0, y1 = box
    return (_achse(region, "x") < x1 and _achse(region, "x") + _achse(region, "w") > x0
            and _achse(region, "y") < y1 and _achse(region, "y") + _achse(region, "h") > y0)


def traeger(tokens: List[Any], text: str) -> List[Any]:
    """Tokens that carry a given string, tolerating a recogniser that appended ink.

    "192.0.2.17" is read as "192.0.2.17=8443" when the port follows; the shorter
    string is contained in the longer one. From six characters up, so a short
    string does not match inside an unrelated longer one.
    """
    ziel = norm(text)
    treffer = []
    for t in tokens:
        gefunden = norm(_text(t))
        if gefunden == ziel or (len(ziel) >= 6 and ziel in gefunden) or (len(gefunden) >= 6 and gefunden in ziel):
            treffer.append(t)
    return treffer


def traeger_einseitig(token: Any, text: str) -> bool:
    """Does this token carry the expected string - from six characters up.

    The shipped-engine gate searches its false alarms with this rule: a token
    that carries the expected string counts, a token that is only a part of it
    does not.
    """
    ziel = norm(text)
    gefunden = norm(_text(token))
    return gefunden == ziel or (len(ziel) >= 6 and ziel in gefunden)


def traeger_ohne_laengenschutz(token: Any, text: str) -> bool:
    """Does this token carry the expected string - without the length guard.

    The shipped-engine gate locates a part-of-word item with this rule: there
    the item is a part of the word, so a short part may be the whole match.
    """
    ziel = norm(text)
    gefunden = norm(_text(token))
    return bool(ziel) and (gefunden == ziel or ziel in gefunden)


def teil_tragende(tokens: List[Any], text: str, x0: int, x1: int, anker: str = "") -> List[Any]:
    """The words that carry a part-of-word item - a name inside a file name, or a
    key whose word the OCR only reads up to the provider prefix (the anchor).

    Anchored items locate by the anchor: a token that starts with the prefix is
    the positive control that the front-end demonstrably saw the word.
    """
    if anker:
        return [t for t in tokens if _text(t).startswith(anker)]
    treffer = [t for t in tokens if traeger_ohne_laengenschutz(t, text)]
    if not treffer:
        return []
    return [t for t in treffer if _achse(t, "x") <= x1 and _achse(t, "x") + _achse(t, "w") >= x0] or treffer


def lokalisieren(tokens: List[Any], eintrag: dict) -> List[Any]:
    """The OCR tokens that carry this ground-truth item.

    Word items: norm word match. Part-of-word items: the tokens whose boxes
    overlap the measured pixel box. Anchored items (a key the OCR reads only up
    to the provider prefix): the tokens that start with the prefix - the anchor
    is the positive control that the front-end demonstrably saw the word.
    """
    anker = eintrag.get("praefix_anker")
    if anker:
        return [t for t in tokens if praefix_treffer(_text(t), anker)]
    teil = eintrag.get("teil")
    if teil:
        x0, x1, y0, y1 = (int(w) for w in teil)
        return [t for t in tokens
                if _achse(t, "x") <= x1 and _achse(t, "x") + _achse(t, "w") >= x0
                and _achse(t, "y") <= y1 and _achse(t, "y") + _achse(t, "h") >= y0]
    normen = set(item_wort_normen(eintrag))
    # A token that is a MERGE of the item's words carries them all: the
    # recogniser read "8765 4321" as one token "87654321".
    trager = {
        form
        for formen in traeger_der_woerter(normen, [norm(_text(t)) for t in tokens]).values()
        for form in formen
    }
    return [t for t in tokens if norm(_text(t)) in trager]


def nicht_erfasste_woerter(eintrag: dict, tokens: List[Any]) -> List[str]:
    """The significant words of the item that the reading does not account for.

    A name whose surname the front-end did not read is only partly removed -
    and an item the gate cannot prove is never counted as clean.
    """
    gelesen = [norm(_text(t)) for t in tokens]
    return unerfasste_woerter(item_wort_normen(eintrag), gelesen)


def item_ziffern(eintrag: dict) -> str:
    """The item's digits, when it carries twelve or more - else empty."""
    ziffern = "".join(ch for ch in norm(eintrag["text"]) if ch.isdigit())
    return ziffern if len(ziffern) >= MIN_ITEM_ZIFFERN else ""


def zahl_fragment_leck(tokens_nach: List[Any], eintrag: dict) -> List[str]:
    """Readable numeric fragments of a long numeric item.

    The exact-norm survivor test needs the whole item re-read as its own word,
    but the recogniser glues the card onto its label ('Guthabenkar1e' plus the
    first eight digits) and that word shares no norm with the item, so a
    half-covered card read as removed. When the item carries 12+ digits and a
    survivor still carries a 6+ digit run of them, the fragment is the readable
    rest: years and page numbers (4 digits) never match, and a phone item stays
    under the 12-digit threshold.
    """
    ziffern = item_ziffern(eintrag)
    if not ziffern:
        return []
    rest: List[str] = []
    for t in tokens_nach:
        for lauf in re.findall(r"\d+", _text(t)):
            if any(lauf[i:i + MIN_FRAGMENT_ZIFFERN] in ziffern
                   for i in range(len(lauf) - MIN_FRAGMENT_ZIFFERN + 1)):
                rest.append(_text(t))
                break
    return sorted(set(rest))
