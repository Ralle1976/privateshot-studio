"""The corpus gate's fixed-start receipt (wave 11).

The gate proves per run that its readings have a deterministic start: every model
runs single-threaded ONNX inference (no parallel reduction order), the detector
axis re-renders and re-reads each scene, and the suite compares that reading with
the write axis's reading of the same bytes - token signature and render hash.
Any deviation is a measurement error the suite reports with exit 2, so no
single-scene number is quoted without this receipt. On the wave-10 node the
same picture measured 39 vs. 40 tokens depending on its position in the
suite's sequence; this receipt makes such a node fail loudly instead of quietly
quoting numbers it cannot stand behind.
"""
from __future__ import annotations

import hashlib
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from src.pipeline.ocr_engine import OCRToken


def lesung_signatur(tokens: list[OCRToken]) -> list[tuple]:
    """A reading as comparable plain data: text, box and line id of every token.

    Both axes build it from the pre-image reading, so an equal signature proves
    the reading - not the comparison - stayed the same across sequence positions.
    The line id is part of the reading: Pass II (`mbert_pass.py`) judges the
    post-burn words per line, so a run-dependency that regroups lines has to be
    caught by the receipt as well, not only a moved or garbled token.
    """
    return [
        (str(t.text), int(t.x), int(t.y), int(t.w), int(t.h), int(t.line_id))
        for t in tokens
    ]


def datei_sha256(png: Path) -> str:
    """The rendered scene as a hash, so the gate can prove that both axes read the
    same bytes: a renderer that does not reproduce its pixels cannot hide behind
    equal readings."""
    return hashlib.sha256(Path(png).read_bytes()).hexdigest()
