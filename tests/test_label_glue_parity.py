"""Parity between the shipped engine's label/value split and the Python reference.

The native engine (`src/native/label_glue.cpp`) splits a printed word the
recogniser glued together ('Telefon:0176', 'Passwort.geheim123') into a label
half and a value half before any rule runs, and folds the regions back onto
the words the caller passed in. The reference had no such split, so a value
behind a glued label ('Passwort.geheim123') stayed readable where the product
redacts.

These tests hold the line:

- the label table is compared entry for entry against the native source
  (parsed live from `src/native/label_glue.cpp`, so a drifted entry fails),
- `glued_label_value_start` must return what the native's own self-test
  expects, case for case (parsed live, byte offsets converted to characters),
- the split and the region fold reproduce the native's split/fold self-tests,
- `klebte_ziffern` and `_ist_kartenblock` follow the engine's card glue
  (`card_glue.cpp`): one letter and one digit are enough, one group of
  sixteen proves nothing,
- `values_behind_label` claims the glued rows exactly when it receives the
  split's `origin`, like the native's glued rule.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from src.pipeline.label_glue import (
    _LABEL_TEXTS,
    fold_glued_label_regions,
    glued_label_value_start,
    split_glued_label_tokens,
)
from src.pipeline.label_value import SECRET, values_behind_label
from src.pipeline.ocr_engine import OCRToken
from src.pipeline.pii_classifier import RedactionRegion
from src.pipeline.pii_patterns import clean_word, fold_german, klebte_ziffern
from src.pipeline.span_rules import _ist_kartenblock

NATIVE = ROOT / "src" / "native" / "label_glue.cpp"

_COMMENT = re.compile(r"//[^\n]*")
_LABEL_ENTRY = re.compile(r'"([^"]*)",\s*LabelKind::k(None|Value|Secret|Word)')
_RC_LINE = re.compile(r'GluedLabelValueStart\("((?:[^"\\]|\\.)*)"\) != (-?\d+)\)')

# The label kinds in the native source, by the native's name.
_KINDS = {"None": 0, "Value": 1, "Secret": 2, "Word": 3}


def _c_unescape(literal: str) -> str:
    """The native self-test spells the sharp s as octal escapes ('Stra\\303\\237e')."""
    data = bytearray()
    i = 0
    while i < len(literal):
        ch = literal[i]
        if ch == "\\" and i + 1 < len(literal) and literal[i + 1] in "01234567":
            data.append(int(literal[i + 1 : i + 4], 8))
            i += 4
        else:
            data.extend(ch.encode("utf-8"))
            i += 1
    return data.decode("utf-8")


def _byte_offset_to_char(word: str, byte_off: int) -> int:
    return len(word.encode("utf-8")[:byte_off].decode("utf-8"))


def _native_labels() -> set[tuple[str, int]]:
    """The label table parsed live from the native source."""
    source = NATIVE.read_text(encoding="utf-8", errors="replace")
    start = source.find("kLabels[]")
    if start < 0:
        raise AssertionError(f"label table not found in {NATIVE.name}")
    body_start = source.index("{", start)
    depth = 0
    end = body_start
    while True:
        if source[end] == "{":
            depth += 1
        elif source[end] == "}":
            depth -= 1
            if depth == 0:
                break
        end += 1
    body = _COMMENT.sub("", source[body_start:end])
    gefundene = set()
    for wert, art in _LABEL_ENTRY.findall(body):
        gefundene.add((wert, _KINDS[art]))
    return gefundene


def _native_rc_expectations() -> list[tuple[str, int]]:
    """The native self-test cases, parsed live: ('Telefon:0176', 8)."""
    source = NATIVE.read_text(encoding="utf-8", errors="replace")
    treffer = _RC_LINE.findall(source)
    if len(treffer) < 20:
        raise AssertionError(
            f"only {len(treffer)} self-test expectations found in {NATIVE.name} - parser broke"
        )
    return [(unescape, int(want)) for unescape, want in treffer]


def test_label_table_matches_native_source():
    """Entry for entry: the mirror's table is the native's table.

    A label added to the engine without its reference entry (or the other way
    round) fails here before it can split differently.
    """
    assert _native_labels() == set(_LABEL_TEXTS)


@pytest.mark.parametrize(("escaped", "want_bytes"), _native_rc_expectations())
def test_value_start_matches_native_self_test(escaped: str, want_bytes: int):
    """The mirror returns what the native's own self-test expects, case for case.

    The native reports byte offsets; the mirror reports characters, what a
    Python caller slices with - so the expectation is converted first.
    """
    word = _c_unescape(escaped)
    want = -1 if want_bytes < 0 else _byte_offset_to_char(word, want_bytes)
    assert glued_label_value_start(word) == want


_CARD = ROOT / "src" / "native" / "card_glue.cpp"
_SPLIT_LINE = re.compile(r'SplitGluedDigitRun\("((?:[^"\\]|\\.)*)", label, run\)([^;]*);')
_SPLIT_COMP = re.compile(r'(label|run) != "((?:[^"\\]|\\.)*)"')


def _native_card_cases() -> list[tuple[str, str | None, str | None]]:
    """The card glue self-test, parsed live from card_glue.cpp.

    Positive case: 'word' must split into the compared 'label' and 'run'.
    Negative case: the word must not split at all.
    """
    quelle = _CARD.read_text(encoding="utf-8", errors="replace")
    faelle = []
    for escaped, rest in _SPLIT_LINE.findall(quelle):
        if "||" not in rest:
            faelle.append((escaped, None, None))
            continue
        vergleiche = dict(_SPLIT_COMP.findall(rest))
        faelle.append((escaped, vergleiche.get("label"), vergleiche.get("run")))
    if len(faelle) < 8:
        raise AssertionError(f"only {len(faelle)} card cases found in {_CARD.name}")
    return faelle


@pytest.mark.parametrize(("escaped", "label", "run"), _native_card_cases())
def test_card_glue_matches_native_self_test(escaped, label, run):
    """`klebte_ziffern` splits what the engine's SplitGluedDigitRun splits.

    Called with `min_digits=1` - the engine has no minimum run length; the
    reference's `min_digits` is its own guard on top, so the parity call is
    without it. Umlauts inside the label are part of the parity: the native
    spells them as octal escapes.
    """
    word = _c_unescape(escaped)
    got = klebte_ziffern(word, min_digits=1)
    if run is None:
        # the word must not split at all
        assert got is None
        return
    assert got is not None
    if label is not None:
        assert got[0] == _c_unescape(label)
    assert got[1] == _c_unescape(run)


def _tok(token_id, text, x, y, w, h, line, block=0, sep_bars=()):
    return OCRToken(
        token_id, text, x, y, w, h, 0.9, line, block, sep_bars=list(sep_bars)
    )


def test_split_reproduces_native_split_self_test():
    """'Telefon:0176' splits into its halves with the native's pixel math.

    The native's own split self-test (rc34-37): the label half keeps the
    proportional width, the value half starts where the label ends, ids and
    line stay. A word the caller anchored (sep_bars) and a word the caller
    keeps whole ('Fall:2024-1234', an anchor token itself) stay untouched.
    """
    toks = [
        _tok(0, "Telefon:0176", 100, 50, 60, 20, 3),
        _tok(1, "12345678", 170, 50, 70, 20, 3),
        _tok(2, "Fall:2024-1234", 10, 10, 90, 10, 1),
    ]
    keep_whole = lambda w: w.rfind("Fall:", 0) == 0  # noqa: E731
    out, origin = split_glued_label_tokens(toks, clean_word, keep_whole)
    assert len(out) == 4 and origin == [0, 0, 1, 2]
    assert [t.text for t in out] == ["Telefon:", "0176", "12345678", "Fall:2024-1234"]
    label, value = out[0], out[1]
    assert (label.w, value.w) == (40, 20)
    assert value.x == label.x + label.w
    assert (value.line_id, value.y, value.h) == (3, 50, 20)
    # rc38: a word the caller anchored with sep_bars is never split.
    anchored = [_tok(0, "Telefon:0176", 100, 50, 60, 20, 3, sep_bars=[(120, 130)])]
    out2, origin2 = split_glued_label_tokens(anchored, clean_word)
    assert len(out2) == 1 and origin2 == [0]


def test_split_leaves_ipv6_and_umlaut_compounds_alone():
    """rc45-47: a printed separator must sit exactly where the split cuts.

    '::ffff:203.0.113.9' has its first ':' nowhere near the cut (and its only
    real one behind a digit, not a label), so it stays whole - the reference
    must not read an IPv6 mapping as a label/value pair. '(Tel:0176' keeps its
    open paren on the label half, 'Tel.0176' splits at the dot.
    """
    toks = [
        _tok(0, "::ffff:203.0.113.9", 10, 10, 90, 14, 1),
        _tok(1, "(Tel:0176", 10, 40, 50, 14, 2),
        _tok(2, "Tel.0176", 10, 70, 50, 14, 3),
    ]
    out, origin = split_glued_label_tokens(toks, clean_word)
    assert len(out) == 5 and origin == [0, 1, 1, 2, 2]
    assert [t.text for t in out] == [
        "::ffff:203.0.113.9", "(Tel:", "0176", "Tel.", "0176",
    ]


def _reg(region_id, x, y, w, h, text, token_ids):
    return RedactionRegion(
        region_id=region_id, x=x, y=y, w=w, h=h, text=text,
        data_type="SECRET", confidence=0.9, action="REDACT", reason="test",
        token_ids=list(token_ids),
    )


def test_fold_reproduces_native_fold_self_test():
    """rc39-43: regions over split words fold back onto the printed words.

    'Telefon:0176 12345678' was printed as two words; after the split it is
    three tokens over two words. The region over all three folds to the two
    owner words, a region over the clean word keeps its width, and a region
    over only the value half pulls in the whole printed word.
    """
    raw = [
        _tok(0, "Telefon:0176", 100, 50, 60, 20, 3),
        _tok(1, "12345678", 170, 50, 70, 20, 3),
    ]
    origin = [0, 0, 1]  # the split turned 2 printed words into 3 tokens
    regs = [
        _reg(0, 100, 50, 140, 20, "Telefon: 0176 12345678", [0, 1, 2]),
        _reg(1, 170, 50, 70, 20, "12345678", [2]),
        _reg(2, 140, 50, 20, 20, "0176", [1]),
    ]
    fold_glued_label_regions(regs, raw, origin)
    assert regs[0].token_ids == [0, 1]
    assert regs[0].text == "Telefon:0176 12345678"
    assert (regs[0].x, regs[0].y, regs[0].w, regs[0].h) == (100, 50, 140, 20)
    assert regs[1].token_ids == [1]
    assert (regs[1].x, regs[1].y, regs[1].w, regs[1].h) == (170, 50, 70, 20)
    assert regs[2].token_ids == [0]
    assert regs[2].text == "Telefon:0176"
    assert (regs[2].x, regs[2].y, regs[2].w, regs[2].h) == (100, 50, 60, 20)


def test_ist_kartenblock_follows_native_card_shape():
    """One group of sixteen proves nothing; four groups of four are a card by shape.

    The engine's `IsCardShape` (card_glue.cpp) needs two or more printed
    groups: a bare sixteen-digit run is decided by the checksum alone - the
    glued path must not be weaker than the clean one.
    """
    assert not _ist_kartenblock("5555444433331112", [16])
    assert _ist_kartenblock("5555444433331112", [4, 4, 4, 4])
    assert _ist_kartenblock("5555444433331112", [2, 2, 4, 4, 4])
    # a bare run with a valid checksum IS a card, by the checksum alone
    assert _ist_kartenblock("5555444433331111", [16])


def test_values_behind_label_needs_origin_for_glued_rows():
    """Label and value cut from one printed word waive the separator rule.

    With the split's `origin` the value behind 'Passwort.' is claimed even
    though no printed ':' follows the label; without the origin the same words
    are a heading and its text. Separate words behind an unlabeled 'Kennwort'
    stay untouched in both runs - the glued waiv is for glued rows only.
    """
    toks = [
        _tok(0, "Passwort.", 100, 50, 40, 20, 1),
        _tok(1, "geheim123", 140, 50, 60, 20, 1),
        _tok(2, "Passwort.", 300, 50, 40, 20, 1),
        _tok(3, "Sommer2024", 340, 50, 60, 20, 1),
        _tok(4, "Kennwort", 500, 50, 50, 20, 1),
        _tok(5, "zusammen123", 650, 50, 60, 20, 1),
    ]
    low = [fold_german(clean_word(t.text)) for t in toks]
    origin = [0, 0, 1, 1, 2, 3]
    mit = values_behind_label(toks, low, lambda i: False, origin)
    assert set(mit) == {(1, 0, SECRET), (3, 2, SECRET)}
    ohne = values_behind_label(toks, low, lambda i: False)
    assert ohne == []


def test_glued_word_end_to_end():
    """'Passwort.geheim123' printed as ONE word ends up claimed, not readable.

    The chain the pipeline runs: split, then the rule over the split tokens
    with the split's origin. Before the split existed, the value half of this
    exact word stayed readable in the redacted screenshot.
    """
    raw = [_tok(0, "Passwort.geheim123", 100, 50, 120, 20, 1)]
    split_tokens, origin = split_glued_label_tokens(raw, clean_word)
    assert [t.text for t in split_tokens] == ["Passwort.", "geheim123"]
    assert origin == [0, 0]
    low = [fold_german(clean_word(t.text)) for t in split_tokens]
    claims = values_behind_label(split_tokens, low, lambda i: False, origin)
    assert claims == [(1, 0, SECRET)]
