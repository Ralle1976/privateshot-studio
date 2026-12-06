"""Unit tests for the ClearType wave fixes (scenes S18-S20, control scene C6).

Each test pins one decision the Windows ClearType benchmark exposed, at the
layer that owns it: name shape compounds (A), month/year stop words (B), the
avatar rescue for damaged person rows (C), the initial chain guard (D), the
ZIP+city claim gate (E) and the DOB label fuzzy hit (F). Scene-level coverage
lives in the leak suite; these tests fail fast without ONNX or screenshots.
"""

from __future__ import annotations

from types import SimpleNamespace

import numpy as np
import pytest

from src.pipeline.adjacency_rules import (
    _dob_label_hit,
    apply_adjacency_rules,
)
from src.pipeline.name_heuristics import is_name_shape
from src.pipeline.ocr_engine import OCRToken
from src.pipeline.person_slot_rules import _damaged_name_word
from src.pipeline.pii_patterns import clean_word, fold_german, is_date_shape
from src.pipeline.span_rules import claim_high_confidence_spans
from src.pipeline.ui_vocabulary import UI_STOPWORDS


def _tok(i: int, text: str, x: int, y: int, line_id: int = 0, block_id: int = 0, h: int = 16):
    return OCRToken(i, text, x, y, max(8, 8 * len(text)), h, 0.97, line_id, block_id)


def _line_tokens(words, y: int = 40, x0: int = 40, gap: int = 9):
    """One engine line; widths estimated per character like a real OCR pass."""
    out, x = [], x0
    for i, word in enumerate(words):
        out.append(_tok(i, word, x, y))
        x += max(8, 8 * len(word)) + gap
    return out


def _ctx(tokens, line_ids=None):
    """Minimal pipeline context: the fields the rule layers read."""
    n = len(tokens)
    if line_ids is None:
        line_ids = {0: list(range(n))}
    return SimpleNamespace(
        tokens=tokens,
        clean_words=[clean_word(t.text) for t in tokens],
        low_words=[fold_german(clean_word(t.text)) for t in tokens],
        tok_feats=np.zeros((n, 24), dtype=np.float32),
        nbr_feats=np.zeros((n, 16), dtype=np.float32),
        meta_map=[
            {"forced_type": None, "pair_with": None, "span_tokens": None, "reason": None}
            for _ in range(n)
        ],
        lines=line_ids,
        ordered_line_ids=sorted(line_ids),
    )


# --------------------------------------------------------------------- Fix A: name shape compounds


@pytest.mark.parametrize(
    "text,expected,why",
    [
        ("Anna-Lena", True, "hyphen compound with name words on both sides"),
        ("Anna.Lena", True, "ClearType reads the hyphen as a dot"),
        ("Karl-Heinz", True, "classic hyphenated first name"),
        ("Musterhausen", True, "plain titlecase word"),
        ("Hil-i", False, "recogniser debris, one-letter remainder"),
        ("Protokoll.pdf", False, "file name, second part not a name word"),
        ("W", False, "too short"),
        ("UserSessionManager", False, "camel case identifier"),
    ],
)
def test_is_name_shape_compound_gate(text, expected, why):
    assert is_name_shape(_tok(0, text, 40, 40)) is expected, why


# --------------------------------------------------------------------- Fix B: month/year stop words


@pytest.mark.parametrize("text", ["Monat", "Monate", "Monats", "Jahr", "Jahre", "Jahres"])
def test_month_year_stopwords_block_name_shape(text):
    # C6 control scene: 'W Monate' (loan term in months) used to reach the
    # classifier as a person-name candidate and produced a REDACT region.
    assert text.lower() in UI_STOPWORDS
    assert is_name_shape(_tok(0, text, 40, 40)) is False


# --------------------------------------------------------------------- Fix C: avatar rescue


@pytest.mark.parametrize(
    "text,expected,why",
    [
        ("p#ra", True, "ClearType destroyed one glyph of 'Petra'"),
        ("Toma=", True, "trailing debris on 'Tomasz'"),
        ("Petra", False, "clean name word"),
        ("Anna-Lena", False, "hyphen compound is a name shape, not damage"),
        ("p#r4", False, "a digit means data, not a damaged glyph"),
        ("ab", False, "too short"),
    ],
)
def test_damaged_name_word(text, expected, why):
    assert _damaged_name_word(_tok(0, text, 40, 40)) is expected, why


def test_avatar_rescue_claims_damaged_person_row():
    # 'A p#ra Nowak': initial, destroyed first name, clean surname.
    tokens = [_tok(0, "A", 44, 207), _tok(1, "p#ra", 64, 211), _tok(2, "Nowak", 117, 211)]
    ctx = _ctx(tokens)
    ctx.tok_feats[0, 2] = 1.0  # initial-token feature
    reserved: set[int] = set()
    apply_adjacency_rules(ctx, set(), set(), set(), reserved)
    assert ctx.meta_map[0]["forced_type"] == "AMBIGUOUS_NAME"
    assert ctx.meta_map[0]["span_tokens"] == [0, 1, 2]
    assert reserved == {0, 1, 2}
    assert ctx.nbr_feats[1, 15] == 1.0


def test_avatar_rescue_finds_initial_across_engine_lines():
    # The 1px apostrophe artefact above seeds the row band, so the engine may
    # put the initial in a different line id than the damaged word. Geometry
    # (same block, cy within 14px) must still find it.
    tokens = [_tok(0, "A", 44, 207, line_id=1), _tok(1, "p#ra", 64, 211), _tok(2, "Nowak", 117, 211)]
    ctx = _ctx(tokens, line_ids={0: [1, 2], 1: [0]})
    ctx.tok_feats[0, 2] = 1.0
    reserved: set[int] = set()
    apply_adjacency_rules(ctx, set(), set(), set(), reserved)
    assert reserved == {0, 1, 2}
    assert ctx.meta_map[0]["forced_type"] == "AMBIGUOUS_NAME"


def test_avatar_rescue_ignores_clean_rows():
    tokens = [_tok(0, "A", 44, 207), _tok(1, "Petra", 64, 211), _tok(2, "Nowak", 117, 211)]
    ctx = _ctx(tokens)
    ctx.tok_feats[0, 2] = 1.0
    reserved: set[int] = set()
    apply_adjacency_rules(ctx, set(), set(), set(), reserved)
    assert reserved == set()
    assert ctx.meta_map[0]["forced_type"] is None


# --------------------------------------------------------------------- Fix D: initial chain guard


def test_initial_does_not_break_a_full_name_chain():
    # 'A Anna-Lena Fuchs': the initial+surname pair must not consume the first
    # name; the first name pairs with the surname instead.
    tokens = _line_tokens(["A", "Anna-Lena", "Fuchs"])
    ctx = _ctx(tokens)
    ctx.tok_feats[0, 2] = 1.0
    reserved: set[int] = set()
    apply_adjacency_rules(ctx, set(), set(), set(), reserved)
    assert ctx.meta_map[0]["pair_with"] is None
    assert ctx.meta_map[0]["forced_type"] is None
    assert ctx.meta_map[1]["pair_with"] == 2
    assert ctx.meta_map[1]["forced_type"] == "FULL_NAME"


def test_initial_still_pairs_when_no_chain_follows():
    # The guard is narrow: without a successor name word the classic
    # 'Initial + surname' ambiguity pairing stays in place.
    tokens = _line_tokens(["A", "Fuchs"])
    ctx = _ctx(tokens)
    ctx.tok_feats[0, 2] = 1.0
    reserved: set[int] = set()
    apply_adjacency_rules(ctx, set(), set(), set(), reserved)
    assert ctx.meta_map[0]["pair_with"] == 1
    assert ctx.meta_map[0]["forced_type"] == "AMBIGUOUS_NAME"


# --------------------------------------------------------------------- Fix E: ZIP + city gate


def test_zip_city_claim():
    tokens = _line_tokens(["67890", "Musterhausen"])
    ctx = _ctx(tokens)
    reserved = claim_high_confidence_spans(ctx)
    assert reserved == {0, 1}
    assert ctx.meta_map[0]["forced_type"] == "STREET_ADDRESS"
    assert ctx.meta_map[1]["forced_type"] == "STREET_ADDRESS"


def test_zip_city_gate_rejects_debris_city():
    # 'Hil-i' is recogniser debris, not a city word - no forced REDACT.
    tokens = _line_tokens(["67890", "Hil-i"])
    ctx = _ctx(tokens)
    reserved = claim_high_confidence_spans(ctx)
    assert reserved == set()
    assert ctx.meta_map[0]["forced_type"] is None
    assert ctx.meta_map[1]["forced_type"] is None


def test_zip_city_gate_rejects_wide_gap():
    out, x = [], 40
    for i, word in enumerate(["67890", "Musterhausen"]):
        out.append(_tok(i, word, x, 40))
        x += 8 * len(word) + 60  # column gap, no longer a printed address row
    ctx = _ctx(out)
    reserved = claim_high_confidence_spans(ctx)
    assert reserved == set()


# --------------------------------------------------------------------- Fix F: DOB label fuzzy hit


@pytest.mark.parametrize(
    "window,expected,why",
    [
        (["geburtsdatum"], True, "exact label"),
        (["geb"], True, "exact short label"),
        (["dob"], True, "exact English label"),
        (["gebur1sdatum"], True, "one ClearType glyph swap inside the label"),
        (["gebur12datum"], False, "two substitutions is too loose"),
        (["foo"], False, "unrelated word"),
        (["bitte", "gebur1sdatum"], True, "label in the left window"),
        (["birte"], False, "a first name one letter from 'birth' is not a label"),
        (["albrecht"], False, "unrelated word"),
    ],
)
def test_dob_label_fuzzy_hit(window, expected, why):
    assert _dob_label_hit(window) is expected, why


def test_dob_window_fires_and_stays_precise():
    for label, expected_flag in (("Geburtsdatum", 1.0), ("Gebur1sdatum", 1.0), ("Gebur12datum", 0.0)):
        tokens = _line_tokens(["Bitte", label, "27.07.1991"])
        ctx = _ctx(tokens)
        reserved: set[int] = set()
        apply_adjacency_rules(ctx, set(), set(), set(), reserved)
        assert ctx.nbr_feats[2, 12] == expected_flag, label


def test_a_first_name_behind_a_timestamp_does_not_open_the_dob_window():
    # 'Birte Albrecht 09:21': the first name is one letter from the label 'birth'.
    # With the fuzzy window open the timestamp became a date-of-birth region - a
    # chat time is not personal data.
    tokens = _line_tokens(["Birte", "Albrecht", "09:21"])
    ctx = _ctx(tokens)
    reserved: set[int] = set()
    apply_adjacency_rules(ctx, set(), set(), set(), reserved)
    assert ctx.nbr_feats[2, 12] == 0.0


# --------------------------------------------------------------------- Fix G: a date of birth is a date


@pytest.mark.parametrize(
    "text,expected",
    [
        ("27.07.1991", True),
        ("1991-07-27", True),
        ("27071991", True),
        ("09:21", False),
        ("09:02", False),
        ("2026", False),
    ],
)
def test_date_shape(text, expected):
    assert is_date_shape(text) is expected, text


def test_a_clock_time_is_never_a_date_of_birth():
    # The classifier guard: a model may label '09:21' as DATE_OF_BIRTH, and a chat
    # timestamp must stay readable.
    assert not is_date_shape("09:21")
    assert is_date_shape("27.07.1991")
