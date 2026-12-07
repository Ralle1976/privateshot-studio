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

Mirror note: the native gate keeps its own dict-based copy of the ink helpers
(reading the engine's diag JSON) in `app_capture_native_benchmark.py`.
"""

from __future__ import annotations

import numpy as np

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

    The token that starts with the item's provider prefix is the word that
    carries the item: the write axis burns its box through the real write path
    so the pixel gate covers the key as well.
    """
    regionen: list[RedactionRegion] = []
    for eintrag in eintraege:
        anker = str(eintrag.get("praefix_anker", ""))
        if not anker:
            continue
        for token in tokens:
            if token.text.startswith(anker):
                regionen.append(RedactionRegion(
                    region_id=len(regionen), x=token.x, y=token.y, w=token.w, h=token.h,
                    text=token.text, data_type="CORPUS_EXPECTED", confidence=1.0,
                    action="REDACT", reason="app_capture_leak_suite praefix_anker",
                ))
    return regionen
