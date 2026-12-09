"""The control screen of the app-capture corpus gate.

`pruefe_kontrolle` renders the one corpus scene that carries no personal data and
runs the real detector over it: every redaction there is a false alarm, so this
is where the detector's false-alarm rate is measured. It rides the same fixed
start as the detector axis (the single-threaded classifier built by
`classifier_fuer`), so its reading is covered by the same determinism receipt
rules as every other gate run.
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import numpy as np
from app_capture_detector_axis import classifier_fuer
from PIL import Image
from testkorpus.daten import Erwartungen

from src.pipeline.memory_guard import SecurePixelBuffer
from src.pipeline.ocr_engine import Stage1LayoutOCREngine
from src.pipeline.segment_reread import segment_leser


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
    regionen = classifier.classify(
        engine.run_on_buffer(puffer), zweit_lesung=segment_leser(engine, np.asarray(bild))
    )
    treffer = sorted({r.text for r in regionen if r.action in ("REDACT", "REVIEW")})
    return {
        "szene": datei,
        "status": "FAIL" if treffer else "PASS",
        "regionen": len(regionen),
        "fehlalarme": treffer,
    }
