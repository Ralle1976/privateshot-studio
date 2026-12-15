"""The write axis of the app-capture corpus gate.

The corpus says which items a scene carries and which strings have to stay
readable. This axis renders the scene, proves per expected item that the ONNX
front-end reads it (the positive control), burns every readable item through the
real Python companion write path (`RedactionPipeline.commit_and_save_redacted_png`
- solid blackout burn plus verified RAM zeroization of the raw buffer) and judges
the written file threefold: the second OCR re-read finds none of the readable
words again, every burned region is uniformly black (pixel destruction), and
Pass II - the multilingual NER (`mbert_pass.py`) - classifies none of the
post-burn words as a person matching a readable-before name. Person-like words
without such a match are reported as findings, evidence rather than verdict.

The independent reader (RapidOCR, a different model family) re-reads with its own
per-column positive control: a burned form it still reads from the written file
is a leak, a never-burned form it keeps reading is the documented recall gap of
the front-end - evidence, never a verdict.

Only items the front-end demonstrably reads enter the gate; a scene where it
reads nothing is VOID instead of clean, and a scene where some items stay unread
is PARTIAL - proof exactly for the read items, never for the unread ones.

The report records the render (`render_sha`) and the pre-image reading
(`lesung_signatur`): the suite compares them with the detector axis's re-render
and re-read of the same bytes - the gate's fixed-start receipt (wave 11).
"""
from __future__ import annotations

import sys
from pathlib import Path
from typing import List

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import numpy as np
from app_capture_determinismus import datei_sha256, lesung_signatur
from app_capture_gatentechnik import MIN_WORT, norm
from app_capture_ink_gate import (
    anker_regionen,
    brenn_regionen,
    regionen_schwarz,
    ueberlebende_ink,
    verbrannte_indizes,
)
from independent_ocr import IndependentOcr
from mbert_pass import MbertPass
from PIL import Image
from testkorpus.daten import Erwartungen

from src.pipeline.fragment_anchor import fragment_regionen
from src.pipeline.key_rescue import praefix_treffer
from src.pipeline.memory_guard import SecurePixelBuffer
from src.pipeline.ocr_engine import OCRToken, Stage1LayoutOCREngine
from src.pipeline.redactor import RedactionPipeline
from src.pipeline.text_compare import (
    traeger_der_woerter,
    unerfasste_woerter,
)


def lesen(png: Path, engine: Stage1LayoutOCREngine) -> list[OCRToken]:
    """One OCR pass over the given PNG, purely in RAM."""
    bild = Image.open(png).convert("RGBA")
    puffer = SecurePixelBuffer.from_rgba_array(np.asarray(bild))
    return engine.run_on_buffer(puffer)


def lesbare_worte(tokens: list[OCRToken], normen: set[str]) -> list[str]:
    return [t.text for t in tokens if norm(t.text) in normen]


def brennplan(tokens_vor: list[OCRToken], items: list[dict]) -> dict:
    """What the write axis burns for a scene, and what it leaves unread.

    One definition for two gates: the write axis burns these regions through the
    Python companion path, the Studio-export gate (`studio_export_leak_gate.py`)
    hands the same regions to the native export - a detector that is correct on
    this scene hands over exactly these boxes.

    An anchored key is located by the product's own rule (`praefix_treffer`): the
    front-end cuts large type into pieces and prints a glyph of the prefix wrong,
    "ghR_" for "ghp_", and one confused glyph still proves it saw the key.

    The word comparison stays the strict one on purpose. A street the recogniser
    prints with a capital B for its sharp s gets no carrier here, although the
    independent reading counts it as the word: burned as that printed form alone,
    the house number beside it stays, is read again as another token, and the
    survivor rule - which knows no position - files it as a leak (`testkorpus`
    S28). That is the front-end's recall gap, reported, not repaired here.
    """
    gelesen_normen: set[str] = set()
    verbrannte_wort_normen: set[str] = set()
    erwartete_normen_alle: set[str] = set()
    typen: dict[str, str] = {}
    anker_items: list[dict] = []
    ungedeckt: list[str] = []
    gelesen_tokens = [norm(t.text) for t in tokens_vor]
    for eintrag in items:
        anker = eintrag.get("praefix_anker")
        if anker:
            if any(praefix_treffer(t.text, anker) for t in tokens_vor):
                anker_items.append(eintrag)
            else:
                ungedeckt.append(str(eintrag["text"]))
                erwartete_normen_alle.add(norm(str(eintrag["text"])))
            continue
        # Every word of the item is accounted for on its own. A name whose
        # surname the front-end did not read must not be certified as removed:
        # the burn would cover the first name only, the surname would stay
        # readable in the written file - the gate would say PASS over it.
        wort_normen = [norm(wort) for wort in str(eintrag["text"]).split() if len(wort) >= MIN_WORT]
        if not wort_normen:
            wort_normen = [norm(str(eintrag["text"]))]
        erwartete_normen_alle |= set(wort_normen)
        wort_set = set(wort_normen)
        # A token that is a MERGE of the item's words carries them all
        # ("8765 4321" was read as "87654321") - it has to be burned with them.
        trager = {
            form
            for formen in traeger_der_woerter(wort_set, list(gelesen_tokens)).values()
            for form in formen
        }
        fehlend = unerfasste_woerter(wort_normen, list(gelesen_tokens))
        if not trager:
            ungedeckt.append(str(eintrag["text"]))
            continue
        gelesen_normen |= trager
        # The words the reading demonstrably accounts for are burned inside their
        # carrier - merged or not, their box ink is destroyed. Words without a
        # carrier stay recall gaps: never read, never burned, evidence only.
        verbrannte_wort_normen |= set(wort_normen) - set(fehlend)
        # The write axis stamps the corpus type onto what it burns, so the product's
        # fragment rule finds its EMAIL anchor - the write axis simulates the product.
        for form in trager:
            typen.setdefault(form, str(eintrag["typ"]))
        if fehlend:
            ungedeckt.append(str(eintrag["text"]))
    regionen = brenn_regionen(tokens_vor, gelesen_normen, typen=typen) + anker_regionen(tokens_vor, anker_items)
    # The write axis simulates the product, so it simulates the product's fragment
    # rule too: beside the burned mailbox, the damaged name fragment of the same row
    # is claimed and burned - otherwise the gate keeps the wave 9 leak alive (S18
    # `Toma=` on Windows) while the shipped detector no longer leaks it.
    verbraucht = verbrannte_indizes(tokens_vor, regionen)
    regionen.extend(fragment_regionen(tokens_vor, verbraucht, regionen))
    return {"gelesen_normen": gelesen_normen, "verbrannte_wort_normen": verbrannte_wort_normen,
            "erwartete_normen_alle": erwartete_normen_alle, "anker_items": anker_items,
            "ungedeckt": ungedeckt, "regionen": regionen}


def pruefe_szene(name: str, funktion, modelle: Path, arbeits: Path,
                 engine: Stage1LayoutOCREngine, mbert: MbertPass,
                 unabhaengig: IndependentOcr | None = None) -> dict:
    """Render, per-item positive control, burn through the companion write path, gate.

    Only expected items the front-end demonstrably reads before the burn enter the gate.
    Returns one report; status is PASS (all items covered), PARTIAL (proof only for the
    read items, listed in "ungedeckt"), FAIL (survivors, non-black boxes, a Pass II
    leak, or an independent-reading leak) or VOID (nothing readable at all).
    """
    erw = Erwartungen()
    png = arbeits / name
    funktion(erw, arbeits, name)
    render_sha = datei_sha256(png)

    items = erw.dateien[name]
    tokens_vor = lesen(png, engine)
    lesung = lesung_signatur(tokens_vor)
    plan = brennplan(tokens_vor, items)
    gelesen_normen = plan["gelesen_normen"]
    verbrannte_wort_normen = plan["verbrannte_wort_normen"]
    erwartete_normen_alle = plan["erwartete_normen_alle"]
    anker_items = plan["anker_items"]
    ungedeckt = plan["ungedeckt"]
    if not gelesen_normen and not anker_items:
        return {"szene": name, "status": "VOID", "erwartet": len(items),
                "gelesen_vor": 0, "regionen": 0, "leaks": [], "ungedeckt": ungedeckt,
                "indep_verfuegbar": bool(unabhaengig is not None and unabhaengig.verfuegbar),
                "indep_lecks": [], "indep_funde": [],
                "mbert_verfuegbar": mbert.verfuegbar, "mbert_leaks": [], "mbert_funde": [],
                "render_sha": render_sha, "lesung_signatur": lesung}

    vor = lesbare_worte(tokens_vor, gelesen_normen)
    regionen = plan["regionen"]
    arr = np.asarray(Image.open(png).convert("RGBA"))
    zweiter_puffer = SecurePixelBuffer.from_rgba_array(np.array(arr, copy=True))
    ablage = arbeits / ("redacted_" + name)
    quittung = RedactionPipeline.commit_and_save_redacted_png(zweiter_puffer, regionen, ablage)

    tokens_nach = lesen(ablage, engine)
    nach = lesbare_worte(tokens_nach, gelesen_normen)
    survivors = sorted({w for w in nach if norm(w) in {norm(v) for v in vor}})
    # The reading-independent column: a front-end of a different model family
    # (RapidOCR) re-reads the same images. Positive control at column level -
    # only a reader that proves it can read this scene in the pre-image gets to
    # make claims about the written file. Burned pixels are destroyed: if that
    # reader still reads a burned form from the written file - the carrier the
    # engine read, or any word it demonstrably carried inside a merged carrier -
    # the burn demonstrably failed, regardless of which front-end read the form
    # first and whether carrier and word form differ. Words of a claimed item
    # the fallback never read were never burned (its recall gap, not a write
    # failure), so their independent re-reading is evidence, not a verdict.
    indep_verfuegbar = bool(unabhaengig is not None and unabhaengig.verfuegbar)
    indep_lecks: List[str] = []
    indep_funde: List[str] = []
    if unabhaengig is not None and unabhaengig.verfuegbar:
        indep_vor = {norm(w) for w in unabhaengig.words(png) if norm(w) in erwartete_normen_alle}
        indep_nach = {norm(w) for w in unabhaengig.words(ablage)}
        if indep_vor:
            gebrannte_formen = gelesen_normen | verbrannte_wort_normen
            indep_lecks = sorted(indep_nach & gebrannte_formen)
            indep_funde = sorted(
                indep_nach & (erwartete_normen_alle - gebrannte_formen - set(indep_lecks))
            )
    # Pass II: the NER judges the post-burn words per line, against the names the
    # first pass could actually read before the burn. A leak here is a person tag
    # that also fuzzy-matches a readable-before name; the rest is reported evidence.
    nach_zeilen: dict[int, list[str]] = {}
    for t in tokens_nach:
        nach_zeilen.setdefault(t.line_id, []).append(t.text)
    pass2 = mbert.pruefe(
        [nach_zeilen[k] for k in sorted(nach_zeilen)],
        {norm(v) for v in vor},
    )
    kaputt = regionen_schwarz(ablage, regionen)
    # Anchored items: the burn box is the OCR token, the truth box is the
    # font-measured range of the key. No surviving ink there is the proof that
    # the key pixels are destroyed, independently of any OCR re-read.
    geschrieben = np.asarray(Image.open(ablage).convert("RGB"))
    quelle = arr[:, :, :3]
    anker_lecks = []
    for eintrag in anker_items:
        x0, x1, y0, y1 = (int(w) for w in eintrag["teil"])
        kasten = {"x": x0, "y": y0, "w": x1 - x0, "h": y1 - y0}
        if ueberlebende_ink(quelle, geschrieben, kasten):
            anker_lecks.append(str(eintrag["text"]))
    status = "FAIL" if (survivors or kaputt or anker_lecks or pass2["leaks"] or indep_lecks) else \
        ("PARTIAL" if ungedeckt else "PASS")
    return {
        "szene": name, "status": status,
        "erwartet": len(items), "gelesen_vor": len(vor), "regionen": len(regionen),
        "pixel_gate_fehler": kaputt, "leaks": survivors, "ungedeckt": ungedeckt,
        "indep_verfuegbar": indep_verfuegbar, "indep_leaks": indep_lecks, "indep_funde": indep_funde,
        "mbert_verfuegbar": pass2["verfuegbar"], "mbert_leaks": pass2["leaks"],
        "mbert_funde": pass2["funde"],
        "ram_genullt": quittung.raw_buffer_zeroed, "ausgabe": str(ablage.name),
        "render_sha": render_sha, "lesung_signatur": lesung,
    }
