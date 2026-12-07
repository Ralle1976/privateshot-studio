"""Numeric fragments of a long numeric item are a readable rest.

The exact-norm survivor test needs the whole item re-read as its own word, but
the ONNX front-end glues the card onto its label ('Guthabenkar1e' plus the
first eight digits) and that word shares no norm with the item - a half-covered
card read as removed. The fragment rule makes the gate truthful: when the item
carries 12+ digits and a survivor still carries a 6+ digit run of them, the
gate reports the leak instead of a clean removal. Years and page numbers
(4 digits) never match. Fixtures come from the corpus inventar, so no card
number sits in this repository file.
"""

from __future__ import annotations

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))
if str(ROOT / "benchmarks") not in sys.path:
    sys.path.insert(0, str(ROOT / "benchmarks"))

from app_capture_detector_axis import zahl_fragment_leck
from testkorpus.daten import KARTEN

from src.pipeline.ocr_engine import OCRToken

KARTE = KARTEN["mastercard"]
KARTEN_ITEM = {
    "text": "Guthabenkarte " + " ".join(KARTE[i:i + 4] for i in range(0, 16, 4)),
}


def _tok(text: str) -> OCRToken:
    return OCRToken(0, text, 0, 0, 0, 16, 1.0, 0, 0)


def test_glued_survivor_is_flagged():
    uebrig = _tok("Guthabenkar1e" + KARTE[:8])
    assert zahl_fragment_leck([uebrig], KARTEN_ITEM) == [uebrig.text]


def test_short_runs_alone_are_not_flagged():
    # The last two groups are 4-digit runs - below the fragment window.
    uebrig = [_tok(KARTE[8:12]), _tok(KARTE[12:16])]
    assert zahl_fragment_leck(uebrig, KARTEN_ITEM) == []


def test_short_numeric_items_are_never_flagged():
    jahr = {"text": "Rechnung 2026"}
    assert zahl_fragment_leck([_tok("2026")], jahr) == []


def test_words_without_digits_are_not_flagged():
    assert zahl_fragment_leck([_tok("Guthabenkarte")], KARTEN_ITEM) == []
