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

UNLESBAR is where the re-read is blind against itself: it is the front-end's own
reading, so an item it never read can stay readable without the axis reporting it.
The independent reader (`independent_ocr.py`, a different model family) reads those
no-claim items too, and what it reads is reported as `indep_lesbar`: the item is
demonstrably still readable - the same recall evidence the write axis reports, and
never a burn verdict, because the detector never claimed the item to burn it.
It never loosens a verdict: where it reads nothing, the no-claim stays.

A redaction that covers a string the corpus says has to stay readable is a false
alarm. A redaction that covers no ground-truth item is only reported: it may be
personal data the corpus does not describe.

The comparison technique itself lives in `app_capture_gatentechnik.py`, shared
with the other two corpus gates; the independent reading is judged by
`app_capture_unabhaengig.py`.
"""

from __future__ import annotations

import sys
from pathlib import Path
from typing import Any, List

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import numpy as np
from app_capture_determinismus import datei_sha256, lesung_signatur
from app_capture_gatentechnik import (
    ENTFERNT,
    LECK,
    UNLESBAR,
    ZWEIFEL,
    _achse,
    deckt,
    item_normen,
    item_wort_normen,
    lokalisieren,
    nicht_erfasste_woerter,
    norm,
    traeger,
    ueberlappt,
    zahl_fragment_leck,
)
from app_capture_ink_gate import ueberlebende_ink
from app_capture_unabhaengig import unabhaengiger_rest
from independent_ocr import IndependentOcr
from PIL import Image

from src.pipeline.memory_guard import SecurePixelBuffer
from src.pipeline.ocr_engine import Stage1LayoutOCREngine
from src.pipeline.pii_classifier import GLiNERLayoutPIIClassifier, RedactionRegion
from src.pipeline.redactor import RedactionPipeline
from src.pipeline.segment_reread import segment_leser

_CLASSIFIER: dict[Path, GLiNERLayoutPIIClassifier] = {}


def classifier_fuer(modelle: Path) -> GLiNERLayoutPIIClassifier:
    """The real classifier, loaded once per models directory.

    The gate's fixed start: single-threaded inference has no parallel reduction
    order, so a region cannot depend on the classifier's position in the run."""
    schluessel = Path(modelle)
    if schluessel not in _CLASSIFIER:
        _CLASSIFIER[schluessel] = GLiNERLayoutPIIClassifier(schluessel, intra_op_threads=1)
    return _CLASSIFIER[schluessel]


def ist_failsafe_wort_region(region: Any, tokens: List[Any]) -> bool:
    """The file-name fail-safe: a whole-word region over a token whose separator the
    OCR lost - the picture shows more bars than the text has underscores.

    There the geometry is unprovable by construction, so the corpus cannot demand
    readability of the word's front, and the whole-word cover is the engine's
    documented fail-safe ("too much is a cosmetic loss, a readable name is a data
    leak"), not a misdetection. Where the geometry is provable - as many bars
    measured as the text carries underscores - the strict rule stays: a whole-word
    region over the prefix is exactly the wrong answer the sub-token region behind
    the separator was introduced for.
    """
    if getattr(region, "sub_token", False):
        return False
    if getattr(region, "data_type", "") != "FULL_NAME":
        return False
    links = _achse(region, "x")
    oben = _achse(region, "y")
    rechts = links + _achse(region, "w")
    unten = oben + _achse(region, "h")
    for tok in tokens:
        if (_achse(tok, "x") != links or _achse(tok, "y") != oben
                or _achse(tok, "x") + _achse(tok, "w") != rechts
                or _achse(tok, "y") + _achse(tok, "h") != unten):
            continue
        if len(getattr(tok, "sep_bars", [])) > tok.text.count("_"):
            return True
    return False


def fehlalarme_fuer(bleibt_lesbar: List[dict], tokens: List[Any], redact: List[Any]) -> List[str]:
    """The redactions that cover a string the corpus says has to stay readable.

    A part of a printed word is judged by the pixel box the corpus measured for it,
    and by intersection: the box has to stay readable, so a region that touches it
    at all is a false alarm. The token's centre said nothing there - a sub-token
    region behind the separator (the name inside a file name) counted as covering
    the word in front of it, so the right answer could never be certified, while a
    whole-word region over the same token went unflagged whenever it missed the
    centre.

    The one exemption is the file-name fail-safe (`ist_failsafe_wort_region`): a
    whole-word region over a token whose separator the OCR lost. There the corpus
    cannot prove where the name starts, and the engine's documented answer is to
    cover the word whole - suspending the expectation is honest, calling it a
    misdetection is not.

    The shipped-engine gate (`app_capture_bewertung.fehlalarme`) judges the same
    entries by complete cover, which is looser: a region over half the box passes
    there. That asymmetry is open - it can only be closed with an engine run.
    """
    treffer: List[str] = []
    for eintrag in bleibt_lesbar:
        teil = eintrag.get("teil")
        if teil:
            box = [int(wert) for wert in teil]
            for r in redact:
                if ueberlappt(r, box) and not ist_failsafe_wort_region(r, tokens):
                    treffer.append(f"{r.text!r} deckt {eintrag['text']!r}")
            continue
        for t in traeger(tokens, str(eintrag["text"])):
            for r in redact:
                if deckt(r, t):
                    treffer.append(f"{r.text!r} deckt {eintrag['text']!r}")
    return treffer


def detektor_achse(
    items: List[dict],
    bleibt_lesbar: List[dict],
    png: Path,
    engine: Stage1LayoutOCREngine,
    classifier: GLiNERLayoutPIIClassifier,
    arbeits: Path,
    name: str,
    unabhaengig: IndependentOcr | None = None,
) -> dict:
    """What the real detector does with every ground-truth item of this scene.

    The detector's own regions are burned through the real write path (the open
    doubts resolved, the way the native engine resolves them when the user agrees),
    and the written file is read back. An item that the detector never claimed, or
    whose pixels survive the burn, is a leak. An item the front-end's own re-read
    makes no claim on gets the independent reader's reading, when one is given.

    The report carries the fixed-start receipt (`render_sha`, `lesung_signatur`):
    the suite compares it with the write axis's reading of the same bytes and
    exits 2 on a deviation, so no scene number is quoted for an unreproducible
    reading.
    """
    render_sha = datei_sha256(png)
    bild = Image.open(png).convert("RGBA")
    puffer = SecurePixelBuffer.from_rgba_array(np.array(np.asarray(bild), copy=True))
    tokens_vor = engine.run_on_buffer(puffer)
    lesung = lesung_signatur(tokens_vor)
    # The detector is the program: the file-name pass reads the boxes between the
    # measured separators a second time, exactly as `RedactionPipeline` does.
    regionen = classifier.classify(tokens_vor, zweit_lesung=segment_leser(engine, np.asarray(bild)))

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
            gedeckt = any(ueberlappt(r, box) for r in redact)
            zweifel = any(ueberlappt(r, box) for r in review)
            rest = ueberlebende_ink(quelle, geschrieben, kasten)
            # The readable-survivor test, same as the write axis: a token over
            # the box that re-reads as one of the item's norms. Pixels left
            # behind are not a leak claim by themselves - a leak needs
            # something readable of the item left behind.
            normen = item_normen(eintrag)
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

    # Readable in the written file, over an item the detector never claimed: the
    # recall evidence the write axis reports, never a burn verdict - a rest proves
    # the burn did not cover that text, whatever line-level geometry overlaps.
    if unabhaengig is not None and unabhaengig.verfuegbar:
        lese_vor = unabhaengig.zeilen_mit_kasten(png)
        lese_nach = unabhaengig.zeilen_mit_kasten(ablage)
        for eintrag, befund in zip(items, befunde):
            if befund["zustand"] != UNLESBAR:
                continue
            rest = unabhaengiger_rest(eintrag, lese_vor, lese_nach)
            if rest:
                befund["indep_lesbar"] = rest

    # A false alarm is a redaction that covers a string the corpus says has to
    # stay readable. A redaction that covers no ground-truth item is only
    # reported: it may be personal data the corpus does not describe.
    fehlalarme = fehlalarme_fuer(bleibt_lesbar, tokens_vor, redact)

    def attribuiert(r: RedactionRegion) -> bool:
        """A region is attributed when it covers a located token of an item or
        intersects a part-of-word item's measured box."""
        for eintrag, token_liste in zip(items, positionen):
            if any(deckt(r, t) for t in token_liste):
                return True
            teil = eintrag.get("teil")
            if teil and ueberlappt(r, [int(w) for w in teil]):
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
        "indep_recall": [b["text"] for b in befunde if b.get("indep_lesbar")],
        "ram_genullt": quittung.raw_buffer_zeroed,
        "ausgabe": ablage.name,
        "render_sha": render_sha,
        "lesung_signatur": lesung,
    }
