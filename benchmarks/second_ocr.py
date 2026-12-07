"""Second OCR front-end used by the leak check.

The shipping engine reads text with `Windows.Media.Ocr` (WinRT). This module reads
the same images with the Python ONNX front-end (`Stage1LayoutOCREngine`), whose
segmentation and preprocessing differ entirely - polarity-invariant tile diff,
border suppression, spatial line/column/word/char segmentation - while the glyph
recogniser weights are the ones the native engine also ships as its ONNX fallback.

So this is a second front-end over that recogniser, not a second unrelated model.
The leak check therefore treats a re-read that finds nothing in the *pre*-redaction
image as void rather than clean: only the positive control turns a reading into a
result.
"""
from __future__ import annotations

from pathlib import Path

import numpy as np
from PIL import Image

from src.pipeline.memory_guard import SecurePixelBuffer
from src.pipeline.ocr_engine import Stage1LayoutOCREngine
from src.pipeline.text_compare import vergleichsnorm

# A name word counts as read back when it has at least this many characters; the
# torture suite uses the same floor, so a single glyph of OCR noise cannot raise it.
MIN_WORD_LEN = 3


def normalize(text: str) -> str:
    """Reduce a token to its comparable characters.

    The one shared comparison form (`src/pipeline/text_compare.py`). This module used
    to carry its own copy that folded nothing, so a name the ONNX front-end
    transliterates ("Yılmaz" read as "Yilmaz") never matched the expected word: the
    scene lost its positive control and its verdict degraded to `void` - never
    `clean`, but also never a result. The corpus gates were switched to the shared
    norm in wave 5; this is the same drift in the two sister benchmarks.
    """
    return vergleichsnorm(text)


class SecondOcr:
    """Reads PNGs with the ONNX front-end and reports which names it can still see.

    The glyph budget is the engine's own (`run_on_buffer` defaults to the same
    4500 glyphs the shipped ONNX fallback uses). It used to be 8 - and 8 was
    the number of glyphs of the *whole image* this front-end read, so it
    stopped after the first few characters of the top-left corner. Every
    re-read came back empty, the leak gate called 30 of its 31 scenes `void`,
    and the number looked like a property of the scenes instead of a property
    of the budget.
    """

    def __init__(self, models_dir: Path, intra_op_threads: int = 8):
        self.engine = Stage1LayoutOCREngine(Path(models_dir), intra_op_threads=intra_op_threads)

    def words(self, png: Path) -> list[str]:
        image = Image.open(png).convert("RGBA")
        buffer = SecurePixelBuffer.from_rgba_array(np.asarray(image))
        return [t.text for t in self.engine.run_on_buffer(buffer)]

    def words_by_line(self, png: Path) -> list[list[str]]:
        """The words grouped by their text line, in reading order.

        Pass II (`mbert_pass.py`) feeds the NER one line per row: a person tag
        must not bleed from a name into an unrelated line, the same clause
        boundary the shipped engine draws between disconnected cells.
        """
        image = Image.open(png).convert("RGBA")
        buffer = SecurePixelBuffer.from_rgba_array(np.asarray(image))
        zeilen: dict[int, list[str]] = {}
        for token in self.engine.run_on_buffer(buffer):
            zeilen.setdefault(token.line_id, []).append(token.text)
        return [zeilen[key] for key in sorted(zeilen)]

    def readable_names(self, png: Path, expected: set[str]) -> set[str]:
        """The expected names this front-end can actually read in the given image."""
        return {w for w in self.words(png) if normalize(w) in expected}

    def survivors(self, png: Path, readable_before: set[str]) -> list[str]:
        """The names that were readable before and are still readable now."""
        if not readable_before:
            return []
        return sorted({w for w in self.words(png) if normalize(w) in readable_before})
