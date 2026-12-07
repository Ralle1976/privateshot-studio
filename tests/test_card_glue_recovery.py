"""A card number glued onto its label is recovered, not half-redacted.

Measured S17 defect: the ONNX front-end reads the banking scene's card line as
one glued word carrying the label plus the first two groups, followed by the
remaining two groups as clean words. The old 4x4 rule needs four clean
four-digit words, so only the last 8 digits were claimed (as a "phone number")
and the first 8 stayed readable in the redacted screenshot.

The block is now judged by the shipped engine's contract
(`src/native/privateshot_inference.cpp`): sixteen digits in groups of four are a
card by SHAPE, and a run that is not 4x4 needs the checksum and must not be an
EAN-13 article number. Fixtures come from the corpus inventar, so no card number
sits in this repository file.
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
from testkorpus.daten import ean13 as korpus_ean13
from testkorpus.daten import luhn_ok as corpus_luhn_ok

from src.pipeline.layout_graph import build_layout_graph
from src.pipeline.ocr_engine import OCRToken
from src.pipeline.pii_patterns import ean13_ok as pipeline_ean13_ok
from src.pipeline.pii_patterns import luhn_ok as pipeline_luhn_ok

KARTE = KARTEN["mastercard"]
AMEX = KARTEN["amex"]


def _line(words, x0: int = 40, y: int = 40, char_w: int = 9, gap: int = 8):
    tokens, x = [], x0
    for n, wort in enumerate(words):
        breite = char_w * len(wort)
        tokens.append(OCRToken(n, wort, x, y, breite, 16, 0.97, 0, 0))
        x += breite + gap
    return tokens


def _meta(words):
    _, _, meta = build_layout_graph(_line(words))
    return meta


def _verdreht(nummer: str) -> str:
    """The same number with a check digit that no longer fits."""
    return nummer[:-1] + ("9" if nummer[-1] != "9" else "8")


def test_luhn_mirror_matches_corpus_semantics():
    for schluessel in ("visa", "visa2", "mastercard", "amex"):
        nummer = KARTEN[schluessel]
        assert pipeline_luhn_ok(nummer), schluessel
        assert pipeline_luhn_ok(nummer) == corpus_luhn_ok(nummer), schluessel
    # One changed digit breaks the checksum.
    assert not pipeline_luhn_ok(_verdreht(KARTE))
    assert not pipeline_luhn_ok("")


def test_ean13_mirror_matches_corpus_semantics():
    for n in range(6):
        nummer = korpus_ean13(f"4006381{n:05d}")
        assert pipeline_ean13_ok(nummer), nummer
    assert not pipeline_ean13_ok(_verdreht(korpus_ean13("400638133393")))
    # A 13-digit string that is not an article number, and no other length, is not EAN.
    assert not pipeline_ean13_ok("378282246310005")
    assert not pipeline_ean13_ok("400638133393")


def test_glued_label_recovers_the_full_card():
    meta = _meta(["Guthabenkar1e" + KARTE[:8], KARTE[8:12], KARTE[12:16]])
    assert meta[0]["forced_type"] == "CREDIT_CARD"
    assert meta[0]["span_tokens"] == [0, 1, 2]
    assert meta[1]["forced_type"] == "CREDIT_CARD"
    assert meta[2]["forced_type"] == "CREDIT_CARD"


def test_glued_4x4_block_with_broken_checksum_is_still_a_card():
    """The measured leak: one garbled digit used to leave the first 8 digits readable.

    Before the shape rule the glued path demanded a valid Luhn check digit, so this
    line produced only a "phone number" region over the last two groups - the first
    eight digits stayed readable in the redacted screenshot. The reference's own
    clean 4x4 path never required the checksum, so the glued path was the weaker of
    the two; it now decides like the shipped engine.
    """
    nummer = _verdreht(KARTE)
    assert not pipeline_luhn_ok(nummer)
    meta = _meta(["Guthabenkar1e" + nummer[:8], nummer[8:12], nummer[12:16]])
    assert meta[0]["forced_type"] == "CREDIT_CARD"
    assert meta[0]["span_tokens"] == [0, 1, 2]


def test_glued_15_digit_card_is_recovered():
    """A 15-digit card glued to its label claimed nothing at all before the fix.

    The old rule demanded exactly sixteen digits, so a shorter card length fell
    through every branch and the whole number stayed readable.
    """
    meta = _meta(["Guthabenkar1e" + AMEX[:11], AMEX[11:]])
    assert meta[0]["forced_type"] == "CREDIT_CARD"
    assert meta[0]["span_tokens"] == [0, 1]


def test_glued_non_4x4_run_without_luhn_stays_untouched():
    """The prose guard still holds where the shape proves nothing.

    A glued run that is not a 4x4 block is only a card when the checksum confirms
    it, so a number in a sentence stays readable.
    """
    nummer = _verdreht(AMEX)
    assert not pipeline_luhn_ok(nummer)
    meta = _meta(["Guthabenkar1e" + nummer[:11], nummer[11:]])
    assert meta[0]["forced_type"] != "CREDIT_CARD"


def test_colon_glued_first_group_is_recovered():
    """Measured on the shipped OCR front-end: 'Kartennummer:' one pixel ahead of the
    card reads as ONE word 'Kartennummer:5555'. The glue rule demanded eight glued
    digits, so it produced nothing and the whole card stayed readable. One glued
    group is enough - the card verdict over the whole run decides, not the count.
    """
    meta = _meta(["Kartennummer:5555", KARTE[4:8], KARTE[8:12], KARTE[12:16]])
    assert meta[0]["forced_type"] == "CREDIT_CARD"
    assert meta[0]["span_tokens"] == [0, 1, 2, 3]


def test_glued_card_with_a_split_group_is_still_a_card():
    """The recogniser splits a group ('1112' as '111 1' or as four single digits).

    Measured on both front-ends. The block is then no longer "four groups of four",
    so only the checksum decided and one garbled digit left the card in the clear.
    The groups must merely add up to four blocks of four.
    """
    nummer = _verdreht(KARTE)
    assert not pipeline_luhn_ok(nummer)
    gruppe = nummer[12:16]
    for letzte in (list(gruppe), [gruppe[:3], gruppe[3:]], [gruppe[:2], *gruppe[2:]]):
        meta = _meta(["Kartennummer:5555", nummer[4:8], nummer[8:12], *letzte])
        assert meta[0]["forced_type"] == "CREDIT_CARD", letzte
        assert meta[0]["span_tokens"] == list(range(3 + len(letzte))), letzte


def test_four_glued_digits_without_a_card_run_are_untouched():
    # A four-digit amount behind its label is not the start of a card.
    for woerter in (["Rechnung:1234", "bezahlt"], ["Telefon:0176", "55554444"]):
        meta = _meta(woerter)
        assert meta[0]["forced_type"] != "CREDIT_CARD", woerter


def test_glued_ean13_article_number_is_not_a_card():
    """An article number behind its label is not a card, checksum or not."""
    nummer = korpus_ean13("400638133393")
    assert pipeline_ean13_ok(nummer)
    meta = _meta(["Artikelnummer" + nummer])
    assert meta[0]["forced_type"] != "CREDIT_CARD"


def test_hyphen_between_groups_belongs_to_the_block():
    """A hyphen printed between two card groups is part of the block.

    Measured: the glued rule stopped at the first non-digit word, so a hyphenated
    card produced no claim at all. The shipped engine carries the hyphen in the run.
    """
    meta = _meta(["Guthabenkar1e" + KARTE[:8], "-", KARTE[8:12], "-", KARTE[12:16]])
    assert meta[0]["forced_type"] == "CREDIT_CARD"
    assert meta[0]["span_tokens"] == [0, 1, 2, 3, 4]


def test_hyphen_inside_the_glued_run_is_read():
    """'Guthabenkarte 5555-4444' is the same glue as 'Guthabenkarte 55554444'."""
    meta = _meta(["Guthabenkar1e" + KARTE[:4] + "-" + KARTE[4:8], KARTE[8:12], KARTE[12:16]])
    assert meta[0]["forced_type"] == "CREDIT_CARD"
    assert meta[0]["span_tokens"] == [0, 1, 2]


def test_trailing_hyphen_is_not_part_of_the_span():
    """A hyphen after the last group is not a card digit and must not widen the box."""
    meta = _meta(["Guthabenkar1e" + KARTE[:8], KARTE[8:12], KARTE[12:16], "-"])
    assert meta[0]["forced_type"] == "CREDIT_CARD"
    assert meta[0]["span_tokens"] == [0, 1, 2]


def test_short_glued_run_is_untouched():
    # Eight digits glued to a label are not a card on their own.
    meta = _meta(["Rechnung" + KARTE[:8], "Offen"])
    assert meta[0]["forced_type"] is None


def test_glued_run_without_label_letters_is_not_a_glue_claim():
    # A pure 16-digit word carries no label, so the GLUE rule must not fire. It
    # stays claimed by the old path - a 16-digit block is a card shape, and the
    # shipped native engine claims the same word (the Luhn check digit decides
    # there). Dropping that claim would be a safety regression, not a fix.
    meta = _meta([KARTE])
    assert meta[0]["forced_type"] == "CREDIT_CARD"
    assert "geklebt" not in meta[0]["reason"]
