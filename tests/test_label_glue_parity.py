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
    found = set()
    for label, kind in _LABEL_ENTRY.findall(body):
        found.add((label, _KINDS[kind]))
    return found


def _native_rc_expectations() -> list[tuple[str, int]]:
    """The native self-test cases, parsed live: ('Telefon:0176', 8)."""
    source = NATIVE.read_text(encoding="utf-8", errors="replace")
    hits = _RC_LINE.findall(source)
    if len(hits) < 20:
        raise AssertionError(
            f"only {len(hits)} self-test expectations found in {NATIVE.name} - parser broke"
        )
    return [(unescape, int(want)) for unescape, want in hits]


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

# The split/fold self-test blocks (rc34-47), parsed live like the rc-cases:
# fixture assignments in, expectations out.
_TOK_ASSIGN = re.compile(
    r'(?:toks|printed|anchored)\[(\d+)\]\.(\w+)\s*=\s*(?:"((?:[^"\\]|\\.)*)"|(-?\d+))'
)
_SEP_BARS = re.compile(r'(?:toks|printed|anchored)\[(\d+)\]\.sep_bars\.push_back\(std::make_pair\((-?\d+), (-?\d+)\)\)')
_VECTOR = re.compile(r'origin(?:2|3)? != std::vector<int>\(\{([^}]*)\}\)')
_PART_TEXT = re.compile(r'parts\[(\d+)\]\.text != "((?:[^"\\]|\\.)*)"')
_PART_SCALAR = re.compile(r'parts\[(\d+)\]\.(w|line_id|y|h) != (-?\d+)')
_KEPT_TEXT = re.compile(r'kept\[(\d+)\]\.text != "((?:[^"\\]|\\.)*)"')
_KEPT_SIZE = re.compile(r'kept\.size\(\) != (\d+)')
_REG_IDS_IN = re.compile(r'regs\[(\d+)\]\.token_ids = \{([^}]*)\}')
_REG_TEXT_IN = re.compile(r'regs\[(\d+)\]\.text = "((?:[^"\\]|\\.)*)"')
_REG_BOX_IN = re.compile(r'regs\[(\d+)\]\.(x|y|w|h) = (-?\d+)')
_REG_IDS_EXP = re.compile(r'regs\[(\d+)\]\.token_ids != std::vector<int>\(\{([^}]*)\}\)')
_REG_TEXT_EXP = re.compile(r'regs\[(\d+)\]\.text != "((?:[^"\\]|\\.)*)"')
_REG_SCALAR_EXP = re.compile(r'regs\[(\d+)\]\.(x|y|w|h) != (-?\d+)')


def _between(start: str, end: str) -> str:
    """The native self-test slice between two markers, comments stripped."""
    source = NATIVE.read_text(encoding="utf-8", errors="replace")
    a = source.index(start)
    b = source.index(end, a)
    return _COMMENT.sub("", source[a:b])


def _tokens_in(body: str) -> dict[int, dict]:
    """The PS_Token fixture assignments and sep_bars pushes in a self-test slice."""
    items: dict[int, dict] = {}
    for idx, field, txt, num in _TOK_ASSIGN.findall(body):
        slot = items.setdefault(int(idx), {})
        if num:
            slot[field] = int(num)
        else:
            slot["text"] = _c_unescape(txt)
    for idx, a, b in _SEP_BARS.findall(body):
        slot = items.setdefault(int(idx), {})
        slot.setdefault("sep_bars", []).append((int(a), int(b)))
    return items


def _origin_vec(body: str) -> list[int]:
    """The origin vector an expectation line demands, parsed live."""
    m = _VECTOR.search(body)
    if m is None:
        raise AssertionError("origin vector literal not found in the native self-test slice")
    return [int(x) for x in m.group(1).split(",")]


def _native_split_case() -> tuple[dict, list[int], dict, dict]:
    """rc34-37 fixture + expectations, parsed live.

    Returns (token fixture, origin, part texts, part scalars) - the scalars
    keyed by token index, each a {field: value} dict of what the native
    self-test demands ('w', 'line_id', 'y', 'h').
    """
    body = _between('std::vector<PS_Token> toks(3);', 'std::vector<PS_Token> anchored(1);')
    origin = _origin_vec(body)
    texts = {int(i): _c_unescape(t) for i, t in _PART_TEXT.findall(body)}
    scalars: dict[int, dict] = {}
    for i, field, v in _PART_SCALAR.findall(body):
        scalars.setdefault(int(i), {})[field] = int(v)
    return _tokens_in(body), origin, texts, scalars


def _native_anchored_case() -> tuple[dict, list[int], int]:
    """rc38 fixture + expectations, parsed live."""
    body = _between('std::vector<PS_Token> anchored(1);', 'std::vector<PS_Region> regs(3);')
    m = re.search(r'whole\.size\(\) != (\d+)', body)
    if m is None:
        raise AssertionError("anchored size expectation not found in the native self-test")
    return _tokens_in(body), _origin_vec(body), int(m.group(1))


def _native_printed_case() -> tuple[dict, list[int], int, dict]:
    """rc45-47 fixture + expectations, parsed live."""
    body = _between('std::vector<PS_Token> printed(3);', 'return 0;')
    size_m = _KEPT_SIZE.search(body)
    if size_m is None:
        raise AssertionError("kept size expectation not found in the native self-test")
    texts = {int(i): _c_unescape(t) for i, t in _KEPT_TEXT.findall(body)}
    return _tokens_in(body), _origin_vec(body), int(size_m.group(1)), texts


def _native_fold_case() -> tuple[list[dict], dict, dict, dict]:
    """rc39-43: region fixture + folded expectations, parsed live."""
    body = _between('std::vector<PS_Region> regs(3);', 'std::vector<PS_Token> printed(3);')
    ids_in = {int(i): [int(x) for x in ids.split(',')] for i, ids in _REG_IDS_IN.findall(body)}
    texts_in = {int(i): _c_unescape(t) for i, t in _REG_TEXT_IN.findall(body)}
    boxes_in: dict[int, dict] = {}
    for i, field, v in _REG_BOX_IN.findall(body):
        boxes_in.setdefault(int(i), {})[field] = int(v)
    ids_exp = {int(i): [int(x) for x in ids.split(',')] for i, ids in _REG_IDS_EXP.findall(body)}
    texts_exp = {int(i): _c_unescape(t) for i, t in _REG_TEXT_EXP.findall(body)}
    boxes_exp: dict[int, dict] = {}
    for i, field, v in _REG_SCALAR_EXP.findall(body):
        boxes_exp.setdefault(int(i), {})[field] = int(v)
    regs = []
    for i in sorted(ids_in):
        box = boxes_in.get(i, {})
        regs.append({
            "x": box.get("x", 1), "y": box.get("y", 1),
            "w": box.get("w", 1), "h": box.get("h", 1),
            "text": texts_in[i], "token_ids": ids_in[i],
        })
    return regs, ids_exp, texts_exp, boxes_exp


def _native_card_cases() -> list[tuple[str, str | None, str | None]]:
    """The card glue self-test, parsed live from card_glue.cpp.

    Positive case: 'word' must split into the compared 'label' and 'run'.
    Negative case: the word must not split at all.
    """
    source = _CARD.read_text(encoding="utf-8", errors="replace")
    cases = []
    for escaped, rest in _SPLIT_LINE.findall(source):
        if "||" not in rest:
            cases.append((escaped, None, None))
            continue
        compared = dict(_SPLIT_COMP.findall(rest))
        cases.append((escaped, compared.get("label"), compared.get("run")))
    if len(cases) < 8:
        raise AssertionError(f"only {len(cases)} card cases found in {_CARD.name}")
    return cases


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


def _tok_from(fixture: dict, token_id: int):
    """A PS_Token fixture dict (parsed live) rebuilt as an OCRToken."""
    return _tok(token_id, fixture["text"], fixture.get("x", 0),
                fixture.get("y", 0), fixture.get("w", 1), fixture.get("h", 1),
                fixture.get("line_id", 0), sep_bars=fixture.get("sep_bars", ()))


def test_split_reproduces_native_split_self_test():
    """'Telefon:0176' splits into its halves with the native's pixel math.

    The native's own split self-test (rc34-38): the label half keeps the
    proportional width, the value half starts where the label ends, ids and
    line stay. Fixture and expectations are parsed live from label_glue.cpp -
    an engine edit to the pixel math now fails this suite too. The keep-whole
    rule ('Fall:' prefix, a stored structural regex) stays hand-written, and
    rc38's anchored word (sep_bars) must not split at all.
    """
    d, origin, texts, scalars = _native_split_case()
    toks = [_tok_from(d[i], i) for i in sorted(d)]
    keep_whole = lambda w: w.rfind("Fall:", 0) == 0  # noqa: E731
    out, got = split_glued_label_tokens(toks, clean_word, keep_whole)
    assert got == origin
    assert {i: t.text for i, t in enumerate(out)} == texts
    for i, fields in scalars.items():
        for field, want in fields.items():
            assert getattr(out[i], field) == want
    assert out[1].x == out[0].x + out[0].w  # rc36, the one relational line
    # rc38: a word the caller anchored with sep_bars is never split - the native
    # runs the anchored word through the same keep rule as the split above.
    d2, origin2, whole_n = _native_anchored_case()
    out2, got2 = split_glued_label_tokens(
        [_tok_from(d2[i], i) for i in sorted(d2)], clean_word, keep_whole)
    assert len(out2) == whole_n and got2 == origin2


def test_split_leaves_ipv6_and_umlaut_compounds_alone():
    """rc45-47: a printed separator must sit exactly where the split cuts.

    The fixture and kept-token expectations are parsed live from
    label_glue.cpp - an engine edit to the pixel math or the expectations now
    fails this suite too.
    """
    d, origin, kept_n, texts = _native_printed_case()
    toks = [_tok_from(d[i], i) for i in sorted(d)]
    out, got = split_glued_label_tokens(toks, clean_word)
    assert len(out) == kept_n and got == origin
    assert [t.text for t in out] == [texts[i] for i in sorted(texts)]


def _reg(region_id, x, y, w, h, text, token_ids):
    return RedactionRegion(
        region_id=region_id, x=x, y=y, w=w, h=h, text=text,
        data_type="SECRET", confidence=0.9, action="REDACT", reason="test",
        token_ids=list(token_ids),
    )


def test_fold_reproduces_native_fold_self_test():
    """rc39-43: regions over split words fold back onto the printed words.

    'Telefon:0176 12345678' was printed as two words; after the split it is
    three tokens over two words. The region fixture and its expectations are
    parsed live from label_glue.cpp - an engine edit to the fold now fails
    this suite too.
    """
    d, origin, _texts, _scalars = _native_split_case()
    fold_regs, exp_ids, exp_texts, exp_box = _native_fold_case()
    raw = [_tok_from(d[i], i) for i in sorted(d)]
    regs = []
    for i, r in enumerate(fold_regs):
        regs.append(_reg(i, r["x"], r["y"], r.get("w", 1), r.get("h", 1),
                         r["text"], r["token_ids"]))
    fold_glued_label_regions(regs, raw, origin)
    for i, ids in exp_ids.items():
        assert regs[i].token_ids == ids
    for i, want in exp_texts.items():
        assert regs[i].text == want
    for i, fields in exp_box.items():
        for field, want in fields.items():
            assert getattr(regs[i], field) == want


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
    with_origin = values_behind_label(toks, low, lambda i: False, origin)
    assert set(with_origin) == {(1, 0, SECRET), (3, 2, SECRET)}
    without_origin = values_behind_label(toks, low, lambda i: False)
    assert without_origin == []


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
