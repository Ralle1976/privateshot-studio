"""A card number glued onto its label is recovered, not half-redacted.

Measured S17 defect: the ONNX front-end reads the banking scene's card line as
one glued word carrying the label plus the first two groups, followed by the
remaining two groups as clean words. The old 4x4 rule needs four clean
four-digit words, so only the last 8 digits were claimed (as a "phone number")
and the first 8 stayed readable in the redacted screenshot. The new rule demands
a Luhn-valid 16 digits, so prose numbers stay untouched. Fixtures come from the
corpus inventar, so no card number sits in this repository file.
"""

from __future__ import annotations

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))
if str(ROOT / "benchmarks") not in sys.path:
    sys.path.insert(0, str(ROOT / "benchmarks"))

from testkorpus.daten import KARTEN
from testkorpus.daten import luhn_ok as corpus_luhn_ok

from src.pipeline.layout_graph import build_layout_graph
from src.pipeline.ocr_engine import OCRToken
from src.pipeline.pii_patterns import luhn_ok as pipeline_luhn_ok

KARTE = KARTEN["mastercard"]


def _line(words, x0: int = 40, y: int = 40, char_w: int = 9, gap: int = 8):
    tokens, x = [], x0
    for n, wort in enumerate(words):
        breite = char_w * len(wort)
        tokens.append(OCRToken(n, wort, x, y, breite, 16, 0.97, 0, 0))
        x += breite + gap
    return tokens


def test_luhn_mirror_matches_corpus_semantics():
    for schluessel in ("visa", "visa2", "mastercard", "amex"):
        nummer = KARTEN[schluessel]
        assert pipeline_luhn_ok(nummer), schluessel
        assert pipeline_luhn_ok(nummer) == corpus_luhn_ok(nummer), schluessel
    # One changed digit breaks the checksum.
    verdreht = KARTE[:-1] + ("9" if KARTE[-1] != "9" else "8")
    assert not pipeline_luhn_ok(verdreht)
    assert not pipeline_luhn_ok("")


def test_glued_label_recovers_the_full_card():
    tokens = _line(["Guthabenkar1e" + KARTE[:8], KARTE[8:12], KARTE[12:16]])
    _, _, meta = build_layout_graph(tokens)
    assert meta[0]["forced_type"] == "CREDIT_CARD"
    assert meta[0]["span_tokens"] == [0, 1, 2]
    assert meta[1]["forced_type"] == "CREDIT_CARD"
    assert meta[2]["forced_type"] == "CREDIT_CARD"


def test_prose_number_without_luhn_is_untouched():
    # Same shape, but the checksum fails: a prose number must stay readable.
    nummer = KARTE[:-1] + ("9" if KARTE[-1] != "9" else "8")
    tokens = _line(["Guthabenkar1e" + nummer[:8], nummer[8:12], nummer[12:16]])
    _, _, meta = build_layout_graph(tokens)
    for k in (0, 1, 2):
        assert meta[k]["forced_type"] != "CREDIT_CARD"


def test_short_glued_run_is_untouched():
    # Eight digits glued to a label are not a card on their own.
    tokens = _line(["Rechnung" + KARTE[:8], "Offen"])
    _, _, meta = build_layout_graph(tokens)
    assert meta[0]["forced_type"] is None


def test_glued_run_without_label_letters_is_not_a_glue_claim():
    # A pure 16-digit word carries no label, so the GLUE rule must not fire. It
    # stays claimed by the old path - a 16-digit block is a card shape, and the
    # shipped native engine claims the same word (the Luhn check digit decides
    # there). Dropping that claim would be a safety regression, not a fix.
    tokens = _line([KARTE])
    _, _, meta = build_layout_graph(tokens)
    assert meta[0]["forced_type"] == "CREDIT_CARD"
    assert "geklebt" not in meta[0]["reason"]
