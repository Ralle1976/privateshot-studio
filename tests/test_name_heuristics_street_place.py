"""Street and place compounds are not surnames: the S17 table false-alarm guard.

The banking corpus scene registers its transaction table as a false-alarm probe
(only amounts, dates and invoice numbers), and the measured defect in the
reference engine was 'Tankstelle Ringallee' and 'Beispielhandel Musterstadt'
redacted as person names - black boxes over merchant rows the user needs.

The native engine reaches the same result in the corpus scene, but by a different
route: in the table context the row is not a name pair at all. In an ISOLATED line
the native engine does redact 'Tankstelle Ringallee' (measured), so the reference
is stricter here, not equal - the difference is stated, not papered over. The
corpus registers the words as 'must stay readable', which turns the difference
into a gate instead of a remark.
"""

from __future__ import annotations

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from src.pipeline.layout_graph import build_layout_graph
from src.pipeline.name_heuristics import is_name_shape, is_street_or_place_word
from src.pipeline.ocr_engine import OCRToken


def _tok(word: str) -> OCRToken:
    return OCRToken(0, word, 0, 0, 0, 16, 1.0, 0, 0)


def _line(words, x0: int = 40, y: int = 40, char_w: int = 9, gap: int = 8):
    tokens, x = [], x0
    for n, wort in enumerate(words):
        breite = char_w * len(wort)
        tokens.append(OCRToken(n, wort, x, y, breite, 16, 0.97, 0, 0))
        x += breite + gap
    return tokens


def test_street_compounds_are_vetoed():
    assert is_street_or_place_word("ringallee")
    assert is_street_or_place_word("hauptstrasse")
    assert is_street_or_place_word("nordplatz")


def test_city_compound_is_vetoed():
    assert is_street_or_place_word("musterstadt")
    assert is_street_or_place_word("grossstadt")


def test_short_and_ordinary_words_are_not_vetoed():
    # The length guard keeps 'Ring', 'Stadt' and every ordinary name out of the veto.
    assert not is_street_or_place_word("ring")
    assert not is_street_or_place_word("stadt")
    assert not is_street_or_place_word("meier")
    assert not is_street_or_place_word("weber")


def test_measured_false_alarm_words_are_no_name_shapes():
    assert not is_name_shape(_tok("Ringallee"))
    assert not is_name_shape(_tok("Musterstadt"))


def test_adjacent_pair_over_street_word_is_not_claimed():
    tokens = _line(["Tankstelle", "Ringallee"])
    _, _, meta = build_layout_graph(tokens)
    assert not any(m["forced_type"] in ("FULL_NAME", "AMBIGUOUS_NAME") for m in meta.values())


def test_ordinary_name_pair_is_still_claimed():
    tokens = _line(["Claudia", "Meier"])
    _, _, meta = build_layout_graph(tokens)
    assert meta[0]["forced_type"] == "FULL_NAME"
