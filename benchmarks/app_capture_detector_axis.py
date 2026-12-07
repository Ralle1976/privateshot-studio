"""The detector axis of the app-capture corpus gate.

The write axis of `app_capture_leak_suite.py` burns the regions the *corpus* names,
so it proves that the write path destroys what it is told to destroy. It says
nothing about what the program itself would find. This module runs the real
classifier over the same scene, burns the classifier's own regions through the real
write path and states, for every ground-truth item, what happened to it:

  ENTFERNT - a REDACT region covers it and it is gone from the written file
  LECK     - something readable of the item survives the burn (a real leak)
  ZWEIFEL  - only a REVIEW region covers it (the app asks the user before exporting)
  UNLESBAR - the front-end reads nothing over the item, or nothing readable of the
             item survives the burn, so the suite makes no claim (never clean)

A redaction that covers a string the corpus says has to stay readable is a false
alarm. A redaction that covers no ground-truth item is only reported: it may be
personal data the corpus does not describe.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path
from typing import List

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import numpy as np
from app_capture_ink_gate import ueberlebende_ink
from PIL import Image
from testkorpus.daten import Erwartungen

from src.pipeline.key_rescue import praefix_treffer
from src.pipeline.memory_guard import SecurePixelBuffer
from src.pipeline.name_heuristics import UI_STOPWORDS
from src.pipeline.ocr_engine import OCRToken, Stage1LayoutOCREngine
from src.pipeline.pii_classifier import GLiNERLayoutPIIClassifier, RedactionRegion
from src.pipeline.pii_patterns import fold_german
from src.pipeline.redactor import RedactionPipeline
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

_CLASSIFIER: dict[Path, GLiNERLayoutPIIClassifier] = {}


# The gate compares what the front-end read with what the corpus wrote, and the two
# write a diacritic name differently ("Yılmaz" / "Yilmaz"). One shared fold, so no
# gate can certify a name as removed whose surname it never saw.
norm = vergleichsnorm


def classifier_fuer(modelle: Path) -> GLiNERLayoutPIIClassifier:
    """The real classifier, loaded once per models directory."""
    schluessel = Path(modelle)
    if schluessel not in _CLASSIFIER:
        _CLASSIFIER[schluessel] = GLiNERLayoutPIIClassifier(schluessel, intra_op_threads=8)
    return _CLASSIFIER[schluessel]


def item_wort_normen(eintrag: dict) -> List[str]:
    """The significant words of an item, in order.

    Stop words and name particles are left out. A generic word like "von" would
    otherwise match every occurrence of it in the scene and turn an innocent
    survivor into a false alarm.
    """
    normen: List[str] = []
    for wort in str(eintrag["text"]).split():
        if len(wort) < MIN_WORT:
            continue
        gefaltet = fold_german(wort.lower())
        if gefaltet in UI_STOPWORDS or gefaltet in NAME_PARTICLES:
            continue
        normen.append(norm(wort))
    return normen


def item_normen_set(eintrag: dict) -> set:
    """The survivor norms of an item: the whole item plus each long word.

    Same rule as the write axis (item_normen in app_capture_leak_suite), so the
    readable-survivor test is identical on both axes.
    """
    text = str(eintrag["text"])
    normen = {norm(text)} | {norm(wort) for wort in text.split() if len(wort) >= MIN_WORT}
    normen.discard("")
    return normen


MIN_FRAGMENT_ZIFFERN = 6
MIN_ITEM_ZIFFERN = 12


def zahl_fragment_leck(tokens_nach: List[OCRToken], eintrag: dict) -> List[str]:
    """Readable numeric fragments of a long numeric item.

    The exact-norm survivor test needs the whole item re-read as its own word,
    but the recogniser glues the card onto its label ('Guthabenkar1e' plus the
    first eight digits) and that word shares no norm with the item, so a
    half-covered card read as removed. When the item carries 12+ digits and a
    survivor still carries a 6+ digit run of them, the fragment is the readable
    rest: years and page numbers (4 digits) never match, and a phone item stays
    under the 12-digit threshold.
    """
    ziffern = "".join(ch for ch in norm(eintrag["text"]) if ch.isdigit())
    if len(ziffern) < MIN_ITEM_ZIFFERN:
        return []
    rest: List[str] = []
    for t in tokens_nach:
        for lauf in re.findall(r"\d+", t.text):
            if any(lauf[i:i + MIN_FRAGMENT_ZIFFERN] in ziffern
                   for i in range(len(lauf) - MIN_FRAGMENT_ZIFFERN + 1)):
                rest.append(t.text)
                break
    return sorted(set(rest))


def deckt(region: RedactionRegion, token: OCRToken) -> bool:
    """Is this token inside the region (token centre inside the box)?"""
    cx = token.x + token.w // 2
    cy = token.y + token.h // 2
    return region.x <= cx <= region.x + region.w and region.y <= cy <= region.y + region.h


def ueberlappen(region: RedactionRegion, box) -> bool:
    """Does the region's area intersect the item's pixel box?

    Part-of-word items are claimed by area intersection, not by exact box
    containment: a few pixels of drift between the engine that drew the sheet
    and the recogniser's glyph box must not turn into a fake leak. The
    surviving-ink check carries the proof: a region that misses part of the item
    leaves glyph strokes behind and those count as surviving ink.
    """
    x0, x1, y0, y1 = box
    return (region.x < x1 and region.x + region.w > x0
            and region.y < y1 and region.y + region.h > y0)


def lokalisieren(tokens: List[OCRToken], eintrag: dict) -> List[OCRToken]:
    """The OCR tokens that carry this ground-truth item.

    Word items: norm word match. Part-of-word items: the tokens whose boxes
    overlap the measured pixel box. Anchored items (a key the OCR reads only up
    to the provider prefix): the tokens that start with the prefix - the anchor
    is the positive control that the front-end demonstrably saw the word.
    """
    anker = eintrag.get("praefix_anker")
    if anker:
        return [t for t in tokens if praefix_treffer(t.text, anker)]
    teil = eintrag.get("teil")
    if teil:
        x0, x1, y0, y1 = (int(w) for w in teil)
        return [t for t in tokens if t.x <= x1 and t.x + t.w >= x0
                and t.y <= y1 and t.y + t.h >= y0]
    normen = set(item_wort_normen(eintrag))
    # A token that is a MERGE of the item's words carries them all: the
    # recogniser read "8765 4321" as one token "87654321".
    trager = {
        form
        for formen in traeger_der_woerter(normen, [norm(t.text) for t in tokens]).values()
        for form in formen
    }
    return [t for t in tokens if norm(t.text) in trager]


def nicht_erfasste_woerter(eintrag: dict, tokens: List[OCRToken]) -> List[str]:
    """The significant words of the item that the reading does not account for.

    A name whose surname the front-end did not read is only partly removed -
    and an item the gate cannot prove is never counted as clean.
    """
    gelesen = [norm(t.text) for t in tokens]
    return unerfasste_woerter(item_wort_normen(eintrag), gelesen)


def traeger(tokens: List[OCRToken], text: str) -> List[OCRToken]:
    """Tokens that carry a given string, tolerating a recogniser that appended ink.

    "192.0.2.17" is read as "192.0.2.17=8443" when the port follows; the shorter
    string is contained in the longer one.
    """
    ziel = norm(text)
    treffer = []
    for t in tokens:
        gefunden = norm(t.text)
        if gefunden == ziel or (len(ziel) >= 6 and ziel in gefunden) or (len(gefunden) >= 6 and gefunden in ziel):
            treffer.append(t)
    return treffer


def detektor_achse(
    items: List[dict],
    bleibt_lesbar: List[dict],
    png: Path,
    engine: Stage1LayoutOCREngine,
    classifier: GLiNERLayoutPIIClassifier,
    arbeits: Path,
    name: str,
) -> dict:
    """What the real detector does with every ground-truth item of this scene.

    The detector's own regions are burned through the real write path (the open
    doubts resolved, the way the native engine resolves them when the user agrees),
    and the written file is read back. An item that the detector never claimed, or
    whose pixels survive the burn, is a leak.
    """
    bild = Image.open(png).convert("RGBA")
    puffer = SecurePixelBuffer.from_rgba_array(np.array(np.asarray(bild), copy=True))
    tokens_vor = engine.run_on_buffer(puffer)
    regionen = classifier.classify(tokens_vor)

    positionen = [lokalisieren(tokens_vor, eintrag) for eintrag in items]
    ablage = arbeits / ("detektor_" + name)
    quittung = RedactionPipeline.commit_and_save_redacted_png(
        puffer, regionen, ablage, promote_doubts=True
    )
    # The promotion above rewrites the action of the open doubts in place, so the
    # split has to be read after the burn: a doubt that was resolved counts as
    # burned, not as a region the detector left open.
    redact = [r for r in regionen if r.action == "REDACT"]
    review = [r for r in regionen if r.action == "REVIEW"]
    tokens_nach = engine.run_on_buffer(
        SecurePixelBuffer.from_rgba_array(np.asarray(Image.open(ablage).convert("RGBA")))
    )
    quelle = np.asarray(bild)[:, :, :3]
    geschrieben = np.asarray(Image.open(ablage).convert("RGB"))

    befunde: List[dict] = []
    for eintrag, token_liste in zip(items, positionen):
        text = str(eintrag["text"])
        teil = eintrag.get("teil")
        if teil:
            box = [int(w) for w in teil]
            kasten = {"x": box[0], "y": box[2], "w": box[1] - box[0], "h": box[3] - box[2]}
            if not token_liste:
                # The front-end produced no token over this measured box, so
                # nothing detectable overlaps it and a surviving-ink count
                # alone is not a leak - a leak needs something readable left
                # behind. No claim (UNLESBAR), never counted as clean; this
                # is the rule the write axis and the native gate follow.
                befunde.append({"text": text, "zustand": UNLESBAR})
                continue
            # Part-of-word items are claimed by area intersection, not by exact
            # box containment: the proof is the surviving ink over the measured
            # box, not the box arithmetic of a second, independently measured
            # engine (drawing font metrics vs. recogniser glyph boxes).
            gedeckt = any(ueberlappen(r, box) for r in redact)
            zweifel = any(ueberlappen(r, box) for r in review)
            rest = ueberlebende_ink(quelle, geschrieben, kasten)
            # The readable-survivor test, same as the write axis: a token over
            # the box that re-reads as one of the item's norms. Pixels left
            # behind are not a leak claim by themselves - a leak needs
            # something readable of the item left behind.
            normen = item_normen_set(eintrag)
            lesbar = sorted({t.text for t in tokens_nach
                             if t.x <= box[1] and t.x + t.w >= box[0]
                             and t.y <= box[3] and t.y + t.h >= box[2]
                             and norm(t.text) in normen})
            if gedeckt and not rest:
                zustand = ENTFERNT
            elif lesbar:
                zustand = LECK
            elif not gedeckt and zweifel and not rest:
                zustand = ZWEIFEL
            else:
                zustand = UNLESBAR
            eintrag_befund = {"text": text, "zustand": zustand, "rest": rest}
            if zustand == LECK:
                # The leak evidence: what the re-read still carries of the item.
                eintrag_befund["rest_lesbar"] = lesbar
            if zustand != ENTFERNT and token_liste:
                # A leak needs its explanation: what did the front-end actually
                # read over this box (the anchor for a rescued key, the raw
                # tokens for any other measured item)?
                feld = "anker" if eintrag.get("praefix_anker") else "gelesen"
                eintrag_befund[feld] = [t.text for t in token_liste]
            befunde.append(eintrag_befund)
            continue
        if not token_liste:
            befunde.append({"text": text, "zustand": UNLESBAR})
            continue
        fehlend = nicht_erfasste_woerter(eintrag, tokens_vor)
        if fehlend:
            # The front-end did not read every word of the item. The detector may
            # well have covered the name - but the gate cannot prove it, and a
            # word it never saw is a word that may still be readable in the
            # written file. An item it cannot prove is never counted as clean.
            befunde.append({"text": text, "zustand": UNLESBAR,
                            "gelesen": [t.text for t in token_liste],
                            "nicht_gelesen": fehlend})
            continue
        gedeckt = all(any(deckt(r, t) for r in redact) for t in token_liste)
        zweifel = all(any(deckt(r, t) for r in review) for t in token_liste)
        # Compare against the ground truth, not against the pre-burn reading: a
        # re-read that comes out cleaner than the first one must still count as a
        # survivor.
        normen = set(item_wort_normen(eintrag))
        rest = sorted({t.text for t in tokens_nach if norm(t.text) in normen}
                      | set(zahl_fragment_leck(tokens_nach, eintrag)))
        if gedeckt and not rest:
            zustand = ENTFERNT
        elif not gedeckt and zweifel:
            zustand = ZWEIFEL
        else:
            zustand = LECK
        eintrag_befund = {"text": text, "zustand": zustand, "rest": rest}
        if zustand == LECK:
            # The leak evidence: what is still readable over the item's own
            # boxes. The norm match alone is not enough - a survivor that the
            # re-read garbles ("Y" + "|maz" instead of "Yilmaz") would be a leak
            # without evidence.
            boxen = [(t.x, t.x + t.w, t.y, t.y + t.h) for t in token_liste]
            eintrag_befund["rest_lesbar"] = sorted({
                t.text for t in tokens_nach
                if any(t.x <= x1 and t.x + t.w >= x0 and t.y <= y1 and t.y + t.h >= y0
                       for x0, x1, y0, y1 in boxen)
            })
        befunde.append(eintrag_befund)

    # A false alarm is a redaction that covers a string the corpus says has to
    # stay readable. A redaction that covers no ground-truth item is only
    # reported: it may be personal data the corpus does not describe.
    fehlalarme: List[str] = []
    for eintrag in bleibt_lesbar:
        for t in traeger(tokens_vor, str(eintrag["text"])):
            for r in redact:
                if deckt(r, t):
                    fehlalarme.append(f"{r.text!r} deckt {eintrag['text']!r}")
    def attribuiert(r: RedactionRegion) -> bool:
        """A region is attributed when it covers a located token of an item or
        intersects a part-of-word item's measured box."""
        for eintrag, token_liste in zip(items, positionen):
            if any(deckt(r, t) for t in token_liste):
                return True
            teil = eintrag.get("teil")
            if teil and ueberlappen(r, [int(w) for w in teil]):
                return True
        return False

    unzugeordnet = sorted({r.text for r in redact if not attribuiert(r)})

    zustaende = [b["zustand"] for b in befunde]
    if LECK in zustaende or fehlalarme:
        status = "FAIL"
    elif zustaende and all(z == ENTFERNT for z in zustaende):
        status = "PASS"
    else:
        status = "UNVOLLSTAENDIG"
    # A detector that claims nothing cannot prove anything: with readable items and
    # no region at all, the scene is a failure, not a clean run.
    if status != "FAIL" and any(positionen) and not redact:
        status = "FAIL"
        fehlalarme.append("<der Detector hat keine Region geliefert>")

    return {
        "status": status,
        "regionen": len(regionen),
        "befunde": befunde,
        "fehlalarme": fehlalarme,
        "unzugeordnet": unzugeordnet,
        "ram_genullt": quittung.raw_buffer_zeroed,
        "ausgabe": ablage.name,
    }


def pruefe_kontrolle(
    renden, modelle: Path, arbeits: Path, engine: Stage1LayoutOCREngine, datei: str
) -> dict:
    """The control screen without personal data must produce no redaction at all.

    Every finding there is a false alarm - that is where the false-alarm rate of
    the detector is measured.
    """
    erw = Erwartungen()
    png = arbeits / datei
    renden(erw, arbeits, datei)
    classifier = classifier_fuer(modelle)
    bild = Image.open(png).convert("RGBA")
    puffer = SecurePixelBuffer.from_rgba_array(np.array(np.asarray(bild), copy=True))
    regionen = classifier.classify(engine.run_on_buffer(puffer))
    treffer = sorted({r.text for r in regionen if r.action in ("REDACT", "REVIEW")})
    return {
        "szene": datei,
        "status": "FAIL" if treffer else "PASS",
        "regionen": len(regionen),
        "fehlalarme": treffer,
    }
