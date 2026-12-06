"""The detector axis of the app-capture corpus gate.

The write axis of `app_capture_leak_suite.py` burns the regions the *corpus* names,
so it proves that the write path destroys what it is told to destroy. It says
nothing about what the program itself would find. This module runs the real
classifier over the same scene, burns the classifier's own regions through the real
write path and states, for every ground-truth item, what happened to it:

  ENTFERNT - a REDACT region covers it and it is gone from the written file
  LECK     - no REDACT region covers it, or its pixels survive the burn (a real leak)
  ZWEIFEL  - only a REVIEW region covers it (the app asks the user before exporting)
  UNLESBAR - the front-end could not read the item at all, so the suite makes no claim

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
from PIL import Image
from testkorpus.daten import Erwartungen

from src.pipeline.memory_guard import SecurePixelBuffer
from src.pipeline.name_heuristics import UI_STOPWORDS
from src.pipeline.ocr_engine import OCRToken, Stage1LayoutOCREngine
from src.pipeline.pii_classifier import GLiNERLayoutPIIClassifier, RedactionRegion
from src.pipeline.pii_patterns import fold_german
from src.pipeline.redactor import RedactionPipeline
from src.pipeline.ui_vocabulary import NAME_PARTICLES

MIN_WORT = 3

ENTFERNT = "ENTFERNT"
LECK = "LECK"
ZWEIFEL = "ZWEIFEL"
UNLESBAR = "UNLESBAR"

_CLASSIFIER: dict[Path, GLiNERLayoutPIIClassifier] = {}


def norm(s: str) -> str:
    """Reduce a word or item to its comparable characters (same rules as the native gate)."""
    return re.sub(r"\W+", "", str(s)).lower()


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


def deckt(region: RedactionRegion, token: OCRToken) -> bool:
    """Is this token inside the region (token centre inside the box)?"""
    cx = token.x + token.w // 2
    cy = token.y + token.h // 2
    return region.x <= cx <= region.x + region.w and region.y <= cy <= region.y + region.h


def lokalisieren(tokens: List[OCRToken], eintrag: dict) -> List[OCRToken]:
    """The OCR tokens that carry this ground-truth item."""
    normen = set(item_wort_normen(eintrag))
    return [t for t in tokens if norm(t.text) in normen]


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

    befunde: List[dict] = []
    for eintrag, token_liste in zip(items, positionen):
        text = str(eintrag["text"])
        if not token_liste:
            befunde.append({"text": text, "zustand": UNLESBAR})
            continue
        gedeckt = all(any(deckt(r, t) for r in redact) for t in token_liste)
        zweifel = all(any(deckt(r, t) for r in review) for t in token_liste)
        # Compare against the ground truth, not against the pre-burn reading: a
        # re-read that comes out cleaner than the first one must still count as a
        # survivor.
        normen = set(item_wort_normen(eintrag))
        rest = sorted({t.text for t in tokens_nach if norm(t.text) in normen})
        if gedeckt and not rest:
            zustand = ENTFERNT
        elif not gedeckt and zweifel:
            zustand = ZWEIFEL
        else:
            zustand = LECK
        befunde.append({"text": text, "zustand": zustand, "rest": rest})

    # A false alarm is a redaction that covers a string the corpus says has to
    # stay readable. A redaction that covers no ground-truth item is only
    # reported: it may be personal data the corpus does not describe.
    fehlalarme: List[str] = []
    for eintrag in bleibt_lesbar:
        for t in traeger(tokens_vor, str(eintrag["text"])):
            for r in redact:
                if deckt(r, t):
                    fehlalarme.append(f"{r.text!r} deckt {eintrag['text']!r}")
    unzugeordnet = sorted({
        r.text for r in redact
        if not any(any(deckt(r, t) for t in token_liste) for token_liste in positionen)
    })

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
