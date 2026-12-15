"""Shared pixel-proof helpers for the app-capture corpus gates.

The corpus gates prove destruction in pixels, not in OCR re-reads: a burned box
is uniform, so any stroke pixel that still differs from the fill colour carries
readable detail. `ueberlebende_ink` measures the strokes on the source image and
counts how many of them are still visible in the written file, so a few pixels
of drift between the engine that drew the sheet (font metrics) and the engine
that reads it (recogniser glyph boxes) never turn into a fake leak.

Anchored items (a key whose OCR word only comes back up to the provider prefix)
are located by their prefix anchor and are burned as the anchor token's box; the
truth box then only has to show no surviving ink.

The write axis burns the ground-truth regions and then asks whether the burned
box is uniformly black - both halves live here, next to the ink proof they
belong to.

Mirror note: the native gate reads the engine's diag JSON and works on plain
dicts; `ueberlebende_ink` takes the same box shape either way.
"""

from __future__ import annotations

import numpy as np
from app_capture_gatentechnik import norm
from PIL import Image

from src.pipeline.key_rescue import praefix_treffer
from src.pipeline.ocr_engine import OCRToken
from src.pipeline.pii_classifier import RedactionRegion

INK_DELTA = 40


def _ink_maske(crop: np.ndarray) -> np.ndarray:
    """Pixels of a crop that carry glyph strokes rather than background."""
    if crop.size == 0:
        return np.zeros((0, 0), dtype=bool)
    grau = crop.astype(np.float32).mean(axis=2)
    return np.abs(grau - np.median(grau)) > INK_DELTA


def ueberlebende_ink(source: np.ndarray, written: np.ndarray, kasten: dict) -> int:
    """How many glyph strokes of the source are still visible in the written file.

    Strokes are measured on the source, so faint fringes never count. A burned
    box is uniform, so any stroke pixel that still differs from the fill colour
    carries readable detail.
    """
    x0, y0 = int(kasten["x"]), int(kasten["y"])
    x1, y1 = x0 + int(kasten["w"]), y0 + int(kasten["h"])
    striche = _ink_maske(source[max(0, y0):y1, max(0, x0):x1])
    if not striche.any():
        return 0
    rest = written[max(0, y0):y1, max(0, x0):x1]
    if rest.size == 0:
        return int(striche.sum())
    grau = rest.astype(np.float32).mean(axis=2)
    return int((striche & (np.abs(grau - np.median(grau)) > INK_DELTA)).sum())


def anker_regionen(tokens: list[OCRToken], eintraege: list[dict]) -> list[RedactionRegion]:
    """One REDACT region per anchor token.

    The token that carries the item's provider prefix is the word that carries
    the item - by the product's own rule (`praefix_treffer`), which forgives one
    confused glyph: the front-end cuts large type into pieces and prints "ghR_"
    for "ghp_". The write axis burns its box through the real write path so the
    pixel gate covers the key as well.
    """
    regionen: list[RedactionRegion] = []
    for eintrag in eintraege:
        anker = str(eintrag.get("praefix_anker", ""))
        if not anker:
            continue
        for token in tokens:
            if praefix_treffer(token.text, anker):
                regionen.append(RedactionRegion(
                    region_id=len(regionen), x=token.x, y=token.y, w=token.w, h=token.h,
                    text=token.text, data_type="CORPUS_EXPECTED", confidence=1.0,
                    action="REDACT", reason="app_capture_leak_suite praefix_anker",
                ))
    return regionen


def brenn_regionen(tokens: list[OCRToken], normen: set[str],
                   typen: dict[str, str] | None = None) -> list[RedactionRegion]:
    """One REDACT region per readable expected token, box padded like the editor does.

    `typen` maps a token norm to the corpus item type (FULL_NAME, EMAIL, ...), so the
    gate stamps what the detector classifies. The write axis simulates the product:
    the fragment anchor rule (`src/pipeline/fragment_anchor.py`) only fires beside a
    claimed EMAIL region. A gate that stamps CORPUS_EXPECTED everywhere simulates a
    detector without the wave 9 rule and leaves the fragment readable - measured on
    the Windows node, S18 stayed FAIL with the `Toma=` leak although the shipped
    classifier claims it. Without a stamp the region stays CORPUS_EXPECTED.
    """
    typen = typen or {}
    regionen: list[RedactionRegion] = []
    for token in tokens:
        form = norm(token.text)
        if form not in normen:
            continue
        regionen.append(RedactionRegion(
            region_id=len(regionen), x=token.x, y=token.y, w=token.w, h=token.h,
            text=token.text, data_type=typen.get(form, "CORPUS_EXPECTED"), confidence=1.0,
            action="REDACT", reason="app_capture_leak_suite ground truth",
        ))
    return regionen


def verbrannte_indizes(tokens: list[OCRToken], regionen: list[RedactionRegion]) -> set[int]:
    """Token indices the write axis burns: brenn and anker regions copy the token box,
    so token and region meet in the same quadruple. The fragment rule takes them as
    its `consumed`, so it never claims a token the write path already destroys."""
    kasten = {(r.x, r.y, r.w, r.h) for r in regionen}
    return {i for i, t in enumerate(tokens) if (t.x, t.y, t.w, t.h) in kasten}


def regionen_schwarz(png, regionen: list[RedactionRegion]) -> list[int]:
    """Region indices whose burned box is not uniformly black in the written file."""
    if not regionen:
        return []
    arr = np.asarray(Image.open(png).convert("RGB"))
    kaputt: list[int] = []
    for n, region in enumerate(regionen):
        ausschnitt = arr[region.y:region.y + region.h, region.x:region.x + region.w]
        if ausschnitt.size == 0 or bool((ausschnitt != 0).any()):
            kaputt.append(n)
    return kaputt
