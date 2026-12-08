"""The reading-independent front-end for the leak gates.

The gate's second front-end (`second_ocr.py`) reads with the same glyph recogniser
weights the native engine ships as its ONNX fallback, so a systematic reading miss
is invisible to both sides: the detector never redacts a name it never saw, and the
verifier never sees a survivor. The blind-spot suite measured the consequence on
its first real run (a Linux node) - 3 of 34 items unreadable by BOTH, 12 of 34
readable only by the independent verifier (which still could not help: same
weights, same blind spots).

This module closes that gap on the reading side: it reads with RapidOCR
(`rapidocr-onnxruntime`), a different model family entirely - PaddleOCR DBNet
text detection plus a CRNN recogniser. Provenance record:

  package    rapidocr-onnxruntime == 1.4.4 (pinned in requirements-dev.txt and CI)
  license    Apache-2.0 (RapidAI/RapidOCR and PaddlePaddle/PaddleOCR), OSI, not
             revenue-capped - respects the roadmap non-goal, because the weights
             ride in the pip wheel: they enter neither the core binary nor the
             Git repository. The package is a gate/benchmark dependency, never a
             runtime dependency of the app.
  weights    PP-OCR det+rec conversions bundled in the wheel; their hashes are
             therefore pinned transitively by the wheel version, not by this repo.

Verdict discipline (same doctrine as `second_ocr.py`): a reading only counts
where the positive control proves it - a scene the reader cannot read in the
pre-image stays void, never clean.
"""
from __future__ import annotations

import os
from pathlib import Path
from typing import Any

from src.pipeline.text_compare import vergleichsnorm

try:
    from rapidocr_onnxruntime import RapidOCR
except ImportError:  # the honest degradation: column reported as unavailable
    RapidOCR = None

# Same floor as the sister front-end: a single glyph of OCR noise cannot raise a name.
MIN_WORD_LEN = 3


def normalize(text: str) -> str:
    """The one shared comparison form (`src/pipeline/text_compare.py`)."""
    return vergleichsnorm(text)


def require_indep_ocr() -> bool:
    """Whether the environment demands the independent reader (CI hardening).

    CI sets this so an install or import failure can never silently drop the
    column and weaken the gate; locally the column degrades to `-` with a note.
    """
    return os.environ.get("PRIVATESHOT_REQUIRE_INDEP_OCR") == "1"


class IndependentOcr:
    """Reads PNGs with RapidOCR and reports which expected words it can still see.

    RapidOCR's DBNet detector already returns one box per text line, so each
    result entry is a line; the entries are ordered deterministically by
    (centre-y, left-x, text) because the library's own return order is not a
    contract. Two-column scenes can merge into one box - harmless for word
    matching, a known limit for line-context consumers.
    """

    def __init__(self):
        # This module is not in the mypy gate and the package is optional: the
        # engine type is the third party's, kept untyped rather than mirrored.
        self.engine: Any = RapidOCR() if RapidOCR is not None else None

    @property
    def verfuegbar(self) -> bool:
        return self.engine is not None

    def zeilen_mit_kasten(self, png: Path) -> list[tuple[tuple[int, int, int, int], str]]:
        """(box, text) per read line, in deterministic (centre-y, left-x, text) order.

        The box is the line's axis-aligned (x0, y0, x1, y1) in image pixels.
        """
        if not self.verfuegbar:
            return []
        result, _ = self.engine(str(png))
        geordnet = []
        for kasten, text, _score in (result or []):
            xs = [p[0] for p in kasten]
            ys = [p[1] for p in kasten]
            box = (int(min(xs)), int(min(ys)), int(max(xs)), int(max(ys)))
            geordnet.append((((box[1] + box[3]) / 2, box[0], str(text)), box))
        geordnet.sort()
        return [(box, text) for (_cy, _x0, text), box in geordnet]

    def zeilen(self, png: Path) -> list[str]:
        """The read text lines, in deterministic (centre-y, left-x, text) order."""
        return [text for _kasten, text in self.zeilen_mit_kasten(png)]

    def words(self, png: Path) -> list[str]:
        """Every read word, line by line in reading order."""
        worte: list[str] = []
        for zeile in self.zeilen(png):
            worte.extend(zeile.split())
        return worte

    def words_by_line(self, png: Path) -> list[list[str]]:
        """The words grouped by their text line, in reading order (Pass II shape)."""
        return [zeile.split() for zeile in self.zeilen(png) if zeile.split()]

    def readable_names(self, png: Path, expected: set[str]) -> set[str]:
        """The expected words this front-end can actually read in the given image."""
        return {w for w in self.words(png) if normalize(w) in expected}

    def survivors(self, png: Path, readable_before: set[str]) -> list[str]:
        """The words that were readable before and are still readable now."""
        if not readable_before:
            return []
        return sorted({w for w in self.words(png) if normalize(w) in readable_before})
