"""Parity and gate-logic tests for the mBERT Pass II leak gate.

Pass II (`benchmarks/mbert_pass.py`) runs the engine's second shipped model over the
second front-end's words. Its Python inference mirror (`src/pipeline/mbert_ner.py`)
must stay byte-faithful to the native contract in `privateshot_inference.cpp`: the
label order, the special-token ids and the WordPiece failure rules. These tests pin
the contract against the C++ source text itself, so a change on either side fails
here instead of silently misclassifying in the shipped binary.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

import numpy as np
import pytest

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))
if str(ROOT / "benchmarks") not in sys.path:
    sys.path.insert(0, str(ROOT / "benchmarks"))

from mbert_pass import MIN_TREFFER_LAENGE, SCHWELLE_PER, MbertPass, fuzzy_treffer

from src.pipeline.mbert_ner import (
    _CLS,
    _SEP,
    _UNK,
    LABELS,
    PER_INDICES,
    MbertNerReader,
    WordScore,
    build_line_rows,
    load_vocab,
    mbert_available,
    wordpiece_encode,
)

NATIVE_SRC = ROOT / "src" / "native" / "privateshot_inference.cpp"


# --- native contract parity -------------------------------------------------


def test_label_order_parity_with_native_comment() -> None:
    """The Python LABELS tuple must equal the id2label the native source claims.

    The comment carries the checkpoint's verified order; a label-order drift between
    the mirror and the weights would tag every word with the wrong class.
    """
    text = NATIVE_SRC.read_text(encoding="utf-8")
    match = re.search(r"id2label verified: ([A-Z,-]+)\)\.", text)
    assert match, "the id2label anchor comment disappears from the native source"
    native_labels = tuple(match.group(1).split(","))
    assert native_labels == LABELS


def test_special_token_ids_parity() -> None:
    """CLS=101, SEP=102, UNK=100 as pushed by the native encoder."""
    text = NATIVE_SRC.read_text(encoding="utf-8")
    assert "seq.push_back(101); // [CLS]" in text
    assert "seq.push_back(102); // [SEP]" in text
    assert "out.push_back(100)" in text  # the [UNK] failure path
    assert (_CLS, _SEP, _UNK) == (101, 102, 100)


def test_per_indices_match_labels() -> None:
    assert LABELS[PER_INDICES[0]] == "B-PER"
    assert LABELS[PER_INDICES[1]] == "I-PER"


# --- wordpiece mirror -------------------------------------------------------


def _encodes(word: str, vocab: dict[str, int]) -> list[int]:
    return wordpiece_encode(word, vocab)


def test_wordpiece_punctuation_is_one_piece_each() -> None:
    """Contiguous ASCII punctuation splits into single-character pieces (native ranges)."""
    vocab = {"a": 5, "b": 6, ".": 7, "!": 8}
    assert _encodes("a.b!", vocab) == [5, 7, 6, 8]


def test_wordpiece_greedy_hash_continuation() -> None:
    """Longest-match first, `##` continuations stepping back one character at a time."""
    vocab = {"Berg": 10, "##mann": 11}
    assert _encodes("Bergmann", vocab) == [10, 11]


def test_wordpiece_partial_failure_is_whole_piece_unk() -> None:
    """A piece the vocabulary cannot fully cover becomes one [UNK] - never a partial
    run that would silently read as a shorter word (native `ok_word` rule)."""
    vocab = {"Berg": 10}
    assert _encodes("Bergfrau", vocab) == [_UNK]


def test_wordpiece_piece_over_100_bytes_is_unk() -> None:
    """The native bound is std::string::size() - bytes, not characters."""
    vocab = {"ü": 1}
    assert len("ü" * 50) == 50 and len("ü".encode("utf-8")) == 2
    assert _encodes("ü" * 50, vocab) == [_UNK]  # 100 bytes would encode, 102 cannot
    assert _encodes("ü" * 51, vocab) == [_UNK]


def test_wordpiece_empty_word_or_vocab() -> None:
    assert _encodes("", {"a": 1}) == []
    assert _encodes("Anna", {}) == []


def test_wordpiece_is_cased() -> None:
    """The native pieces are cased UTF-8 chunks; no case folding in the mirror."""
    vocab = {"Anna": 3, "anna": 4}
    assert _encodes("Anna", vocab) == [3]
    assert _encodes("anna", vocab) == [4]


def test_wordpiece_whitespace_is_skipped() -> None:
    vocab = {"a": 5, "b": 6}
    assert _encodes("a b", vocab) == [5, 6]


# --- row construction -------------------------------------------------------


def test_load_vocab_keeps_the_first_id_of_a_duplicate(tmp_path: Path) -> None:
    """The native fills an unordered_map with emplace - a token that appears
    twice keeps its FIRST id. The shipped vocabulary has no duplicates, so this
    only pins the rule the mirror has to follow."""
    path = tmp_path / "vocab.txt"
    path.write_text("a\nb\na\n", encoding="utf-8")
    assert load_vocab(path) == {"a": 0, "b": 1}


def test_load_vocab_line_indexed_skipping_blank_lines() -> None:
    """Line-indexed like the native loader: blank lines keep the index numbering,
    only the newline characters themselves are stripped."""
    path = ROOT / "build" / "test_tmp_vocab.txt"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text("a\n\nb\r\n", encoding="utf-8")
    try:
        assert load_vocab(path) == {"a": 0, "b": 2}
    finally:
        path.unlink()


def test_build_line_rows_cls_sep_and_spans() -> None:
    vocab = {"aa": 1, "bb": 2}
    rows, spans = build_line_rows([["aa", "bb"], ["aa"]], vocab)
    assert rows[0] == [_CLS, 1, 2, _SEP]
    assert rows[1] == [_CLS, 1, _SEP]
    assert spans == [(0, 0, 1, 2), (0, 1, 2, 3), (1, 0, 1, 2)]


def test_build_line_rows_stops_at_row_budget() -> None:
    """Native behaviour: once the row budget is reached the line stops, keeping what
    fits; words beyond the budget never enter a row at all."""
    vocab = {"aa": 1}
    rows, spans = build_line_rows([["aa", "aa", "aa", "aa"]], vocab, max_seq=6)
    assert rows == [[_CLS, 1, 1, 1, _SEP]]
    assert len(spans) == 3 and spans[-1] == (0, 2, 3, 4)


def test_build_line_rows_skips_unencodable_words() -> None:
    """A word that fully degrades to nothing never gets a span - but unknown words
    become [UNK] instead, so only truly empty words vanish."""
    rows, spans = build_line_rows([["", "aa"]], {"aa": 1})
    assert rows == [[_CLS, 1, _SEP]]
    assert spans == [(0, 1, 1, 2)]


# --- scoring over a stub session --------------------------------------------


class _FakeSession:
    """Returns logits where token id 20 is a strong person tag, everything else flat."""

    def run(self, _names, feeds):
        ids = feeds["input_ids"]
        logits = np.zeros((ids.shape[0], ids.shape[1], len(LABELS)), dtype=np.float32)
        person_rows, person_cols = np.nonzero(ids == 20)
        logits[person_rows, person_cols, PER_INDICES[0]] = 10.0
        return [logits]


def _stub_reader(vocab: dict[str, int]) -> MbertNerReader:
    reader = MbertNerReader.__new__(MbertNerReader)
    reader.vocab = vocab
    reader.session = _FakeSession()
    return reader


def test_word_scores_max_over_subtokens_and_flat_words() -> None:
    vocab = {"Anna": 20, "##a": 21}
    reader = _stub_reader(vocab)
    scores = reader.word_scores([["Anna", "Xy"]])
    # "Xy" is not in the vocabulary and cannot be covered: it becomes [UNK] and is
    # still classified - the flat logits put PER mass at 2 of 9 classes.
    assert scores[0][0].per > 0.9
    assert abs(scores[0][1].per - 2.0 / 9.0) < 1e-6
    assert scores[0][0].org < 0.1 and scores[0][0].loc < 0.1


def test_word_scores_row_budget_words_stay_zero() -> None:
    """Words a row dropped for the budget were never classified: their score is 0.0,
    so the gate sees 'not classified', never 'not a name'."""
    vocab = {f"w{i}": 500 + i for i in range(200)}
    reader = _stub_reader(vocab)
    scores = reader.word_scores([["w0"] * 130])
    # CLS + one id per word: word 124 fills the row (CLS+124+SEP = 126 < 128), word
    # 125 would overflow the budget, so words 125+ keep their unclassified zeros.
    assert scores[0][124].per > 0.0
    assert scores[0][125] == WordScore(0.0, 0.0, 0.0)
    assert scores[0][129] == WordScore(0.0, 0.0, 0.0)


# --- fuzzy match ------------------------------------------------------------


def test_fuzzy_match_prefix_suffix_containment() -> None:
    assert fuzzy_treffer("berg", {"bergmann"}) == "bergmann"
    assert fuzzy_treffer("mann", {"bergmann"}) == "bergmann"
    assert fuzzy_treffer("ergman", {"bergmann"}) == "bergmann"
    assert fuzzy_treffer("bergmann", {"bergmann"}) == "bergmann"


def test_fuzzy_match_rejects_short_fragments() -> None:
    """Below the floor a fragment carries too little signal for a verdict."""
    assert MIN_TREFFER_LAENGE == 4
    assert fuzzy_treffer("nn", {"bergmann"}) is None


def test_fuzzy_match_no_match() -> None:
    assert fuzzy_treffer("mannheim", {"bergmann"}) is None
    assert fuzzy_treffer("berg", set()) is None
    assert fuzzy_treffer("", {"bergmann"}) is None


def test_fuzzy_match_catches_one_glyph_variant() -> None:
    """A name the front-end read differently after the burn is the same name.

    The docstring of the gate promises this shape ('a survivor variant the
    front-end garbled differently after the burn'), and the substring rules were
    blind to it: a substituted, dropped or doubled glyph shares no prefix,
    suffix or substring with the name.
    """
    assert fuzzy_treffer("tqmasz", {"tomasz"}) == "tomasz"   # one glyph misread
    assert fuzzy_treffer("tormasz", {"tomasz"}) == "tomasz"   # one glyph inserted
    assert fuzzy_treffer("tomas", {"tomasz"}) == "tomasz"     # one glyph dropped
    assert fuzzy_treffer("tomasz", {"tomasz"}) == "tomasz"


def test_fuzzy_match_keeps_two_glyphs_apart() -> None:
    """One glyph off is a garble of the same name; two are not."""
    assert fuzzy_treffer("tornasz", {"tomasz"}) is None
    assert fuzzy_treffer("tqzatz", {"tomasz"}) is None


def test_fuzzy_match_variant_rule_needs_the_length_floor() -> None:
    """Below the floor there is too little signal - also for the variant rule."""
    assert fuzzy_treffer("tom", {"tomasz"}) is None


def test_fuzzy_match_is_deterministic() -> None:
    """The report names the survivor: the same file must not name a different one per run.

    Set order follows the process's hash seed, so an unsorted walk over names
    that all matched reported whichever came first in that run. Every candidate
    below matches, so an unsorted walk names the expected one in one run out of
    a hundred; three such sets miss a regression in one run out of a million.
    """
    assert fuzzy_treffer("bergmann", {"bergmann", "berg"}) == "bergmann"  # the exact name wins
    assert fuzzy_treffer("annemann", {"annemanny", "annemannx"}) == "annemannx"  # alphabetically first
    for stamm in ("annemann", "bergmann", "schneider"):
        bekannte = {f"{stamm}{n:02d}" for n in range(100)}
        assert fuzzy_treffer(stamm, bekannte) == f"{stamm}00"


def test_an_exact_short_name_is_that_name() -> None:
    """The length floor guards a fragment of a word, not a word that is the whole name.

    Before wave 12 a three-letter name among the covered items was a finding: the
    walk skipped it as too short, exact or not.
    """
    assert fuzzy_treffer("kim", {"kim"}) == "kim"
    assert fuzzy_treffer("kim", {"kim", "schneider"}) == "kim"
    assert fuzzy_treffer("ki", {"kim"}) is None
    assert fuzzy_treffer("kim", {"schneider"}) is None


# --- gate logic -------------------------------------------------------------


class _FixedLeser:
    """Scores every word with one fixed PER probability."""

    def __init__(self, per: float):
        from src.pipeline.mbert_ner import WordScore

        self._score = WordScore(per, 0.0, 0.0)

    def word_scores(self, lines):
        return [[self._score for _ in line] for line in lines]


def _pass_with(leser) -> MbertPass:
    gate = MbertPass.__new__(MbertPass)
    gate._models_dir = ROOT / "models"
    gate._leser = leser
    gate._geladen = True
    return gate


def test_pruefe_leak_requires_person_tag_and_fuzzy_match() -> None:
    """A word the NER calls a person and that fuzzy-matches a readable-before name
    is the leak shape the exact match missed."""
    assert SCHWELLE_PER == 0.5
    gate = _pass_with(_FixedLeser(0.95))
    out = gate.pruefe([["Bergmann"]], {"bergmann"})
    assert out["verfuegbar"] is True
    assert out["leaks"] == [("Bergmann", "bergmann", 0.95)]
    assert out["funde"] == []


def test_pruefe_person_without_match_is_a_finding_not_a_leak() -> None:
    """Person-like words with no readable-before match stay evidence - the C6
    garbled-interface words land here by construction."""
    gate = _pass_with(_FixedLeser(0.95))
    out = gate.pruefe([["Bergmann"]], {"schmidt"})
    assert out["leaks"] == []
    assert out["funde"] == [("Bergmann", 0.95)]


def test_pruefe_below_threshold_is_ignored() -> None:
    gate = _pass_with(_FixedLeser(SCHWELLE_PER - 0.2))
    out = gate.pruefe([["Bergmann"]], {"bergmann"})
    assert out["leaks"] == [] and out["funde"] == []


def test_pruefe_without_weights_degrades_honestly() -> None:
    """A reader of None with _geladen already set is the post-check unavailable state:
    the verdict says "unavailable" instead of pretending Pass II ran."""
    gate = _pass_with(None)
    out = gate.pruefe([["Bergmann"]], {"bergmann"})
    assert out == {"verfuegbar": False, "leaks": [], "funde": []}


def test_pruefe_normalises_before_matching() -> None:
    """The match runs on the shared comparison form, not the raw token."""
    gate = _pass_with(_FixedLeser(0.95))
    out = gate.pruefe([["Bergmann,"]], {"bergmann"})
    assert out["leaks"] == [("Bergmann,", "bergmann", 0.95)]


# --- manifest availability --------------------------------------------------


def test_mbert_available_without_weights_is_false(tmp_path: Path) -> None:
    assert mbert_available(tmp_path) is False


# --- smoke with the real weights -------------------------------------------


def test_real_weights_classify_a_name() -> None:
    """With the fetched weights, a full name must be classified as a person. This is
    the wave-8 calibration anchor (per 0.996-1.000 for ground-truth names on both
    corpora); the model row is skipped where the weights were never fetched."""
    if not mbert_available(ROOT / "models"):
        pytest.skip("NER weights not fetched (`python scripts/fetch_models.py`)")
    reader = MbertNerReader(ROOT / "models", intra_op_threads=2)
    scores = reader.word_scores([["Maximilian"]])
    assert scores[0][0].per > 0.9
