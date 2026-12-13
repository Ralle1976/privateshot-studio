"""What the proof of the split reads as a comment: scripts/app_shell_reader.py and its rules.

The reader tells a comment from what only looks like one, the way the compiler reads before it
resolves names: it splices the lines that end in a backslash, and it knows strings, raw strings,
block comments and character literals. On top of it sit the rules the proof accepts a change by: a
line that holds nothing but comments, a comment put at the end of a line that is otherwise the
same, and the edges of an anonymous namespace block - on condition that every other line stands
in as many blocks as before. Most cases here were a wrong answer of an earlier reader.
"""

from __future__ import annotations

import sys
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "scripts"))

import app_shell_diff as shell_diff
import app_shell_reader as reader

# Pieces of one line and whether the compiler reads them as a comment.
READS = [
    [('const char* kUrl = "http://x /* y";', False), ("   // a note", True)],
    [('const char* kEsc = "a \\" b";', False), ("   // a note", True)],
    [("const char kQuote = '\"';", False), ("   // a note", True)],
    [("const char kEsc = '\\'';", False), ("   // a note", True)],
    [("int open = 1;", False), (" /* a note", True), (" that goes on", True)],
    [("int after = 1;", False), (" /* a note */", True), (" int before = 2;", False), (" /* and one more", True)],
    [('const char* kNote = R"(a " b // c /* d)";', False), ("   // a note", True)],
    [('const char* kWide = LR"x(a " b)x";', False), ("   // a note", True)],
    [('const char* kUtf8 = u8R"x(a " b)x";', False), ("   // a note", True)],
    [('const char* kDash = uR"-(a " b)-";', False), ("   // a note", True)],
    [('const char* kOrdinary = VAR"(";', False), ("   // a note", True)],
    [("int count = 1'000'000;", False), ("   // a note", True)],
]
# An old line, the same line with something at its end, and whether that is a comment the code
# is the same under.
TAILED = [
    ("int value = 1;", "int value = 1;   // a note", True),
    ("int value = 1;  ", "int value = 1;   /* a note */", True),
    ("// a note", "// a note, and one more", True),
    ("// a note", "// a note // and one more", True),
    ("/* a note */ int value = 1;", "/* a note */ int value = 1; // a note", True),
    ('const char* s = "a /";', 'const char* s = "a /";   // a note', True),
    ("int count = 1'000;", "int count = 1'000;   // a note", True),
    ("    double sign = 1 /", "    double sign = 1 /   // a note", True),
    ("    double sign = 1 /", "    double sign = 1 // a note", False),
    ("    double sign = 1 /", "    double sign = 1 /* a note */", False),
    ("    int tag = a <", "    int tag = a </* a note */", True),
    ("int value = 1;", "int value = 1;   /* stays open", False),
    ("int value = 1;", "int value = 1;   // a note \\", False),
    ("int value = 1;", "int value = 1;   // a note \\ ", False),
    ("int value = 1;", "int value = 2;   // a note", False),
    ("int value = 1;", "int value = 1;\u00a0// a note", False),
    ("int value = 1;\u00a0", "int value = 1;\u00a0   // a note", True),
]


@pytest.mark.parametrize("pieces", READS)
def test_the_reader_knows_comments(pieces: list[tuple[str, bool]]) -> None:
    line = "".join(text for text, _comment in pieces)
    [entry] = reader.lex([line])
    # Every character that is not blank must be flagged exactly when it belongs to a comment.
    assert [(flag, char) for flag, char in zip(entry.mask, line) if not char.isspace()] == [
        (int(comment), char) for text, comment in pieces for char in text if not char.isspace()]


def test_the_reader_spans_lines() -> None:
    entries = reader.lex(["/* a note that", "// looks like a comment", "   ends here */ int value = 1;",
                          'const char* kNote = R"(', "// looks like a comment", ')"; int after = 2;   // a note'])
    assert [(entry.start, entry.end) for entry in entries] == [
        ("code", "block"), ("block", "block"), ("block", "code"),
        ("code", "raw"), ("raw", "raw"), ("raw", "line"),
    ]
    assert entries[1].mask == b"\1" * len(entries[1].text)
    assert not any(entry.joined for entry in entries)


def test_backslash_joins_two_lines() -> None:
    entries = reader.lex(["#define STEP \\", "    (1)   // a note", "// goes on \\", "int value = 2;"])
    # Only the line behind the backslash is joined. A line comment that ends in a backslash goes
    # on over the break of the line: the line after it begins inside the comment.
    assert [entry.joined for entry in entries] == [False, True, False, True]
    # The state is the one after the last character; the break of the line is what ends a line comment.
    assert [(entry.start, entry.end) for entry in entries] == [
        ("code", "code"), ("code", "line"), ("code", "line"), ("line", "line"),
    ]


def test_a_backslash_cuts_a_raw_opener() -> None:
    """`R`, the break of the line and the quote make no raw string: the prefix has to stand right
    before the quote. What opens is an ordinary string: the line that holds the quote ends inside
    it, and the line after that begins inside it."""
    entries = reader.lex(["    const char* s = R\\", '        "x(first line', '        )x";', "int after = 2;"])
    assert [(entry.start, entry.end) for entry in entries] == [
        ("code", "code"), ("code", "string"), ("string", "code"), ("code", "code"),
    ]
    assert [entry.joined for entry in entries] == [False, True, False, False]
    assert not any(any(entry.mask) for entry in entries)


def test_an_open_string_stays_open() -> None:
    base = ["    const char* s = R\\", '        "x(first line', '        )x";', "int after = 2;"]
    now = [*base[:2], "// looks like a comment", *base[2:]]
    assert not shell_diff.check(base, now)[0]


def test_a_blank_line_counts_only_in_code() -> None:
    lines = reader.lex(["int before = 1;", "", "   ", "#define STEP \\", "", "    (1)", "/* a note", "", "goes on */"])
    # A blank line in code is nothing; one that a backslash joins ends a directive, and one
    # inside a comment is text.
    assert [reader.nothing(entry) for entry in lines] == [False, True, True, False, False, False, False, False, False]


def test_what_is_blank_in_cpp() -> None:
    """A no-break space is not blank in C++: the compiler has to make sense of it. A line that
    holds one is not nothing, and one that holds one before a comment is not a comment line."""
    [space] = reader.lex(["\u00a0"])
    [note] = reader.lex(["\u00a0// a note"])
    [blanks] = reader.lex(["\t\v\f"])
    assert not reader.nothing(space) and not reader.comment_only(space)
    assert not reader.comment_only(note)
    assert reader.nothing(blanks)


@pytest.mark.parametrize(("old", "new", "added"), TAILED)
def test_a_trailing_comment_leaves_the_code(old: str, new: str, added: bool) -> None:
    [before] = reader.lex([old])
    [after] = reader.lex([new])
    assert reader.comment_added(before, after) is added


def test_a_comment_never_spans_a_line_break() -> None:
    """A slash that ends a line and a comment mark that starts the next one are two tokens: the
    compiler reads a division and then a multiplication or another division. What closes a
    comment is code where none is open."""
    entries = reader.lex(["double ratio = total /", "*count;", "int a = b /", "/ 2;", "int c = d /", "*/"])
    assert [(entry.start, entry.end) for entry in entries] == [("code", "code")] * 6
    assert not any(any(entry.mask) for entry in entries)


def test_block_edges_stand_alone_in_code() -> None:
    lines = reader.lex(["namespace {", "} // namespace", " namespace {", "namespace { // a note",
                        'const char* s = R"(', "namespace {", ')";', "// namespace {"])
    assert [reader.block_edge(entry) for entry in lines] == [1, -1, 0, 0, 0, 0, 0, 0]


@pytest.mark.parametrize(("base", "now", "held"), [
    pytest.param(["namespace {", "int inside = 1;", "} // namespace", "int wmain() { return 0; }"],
                 ["namespace {", "int inside = 1;", "} // namespace", "namespace {", "int wmain() { return 0; }"],
                 False, id="a block was opened around the entry point"),
    pytest.param(["namespace {", "int inside = 1;", "} // namespace"], ["int inside = 1;"], False,
                 id="the edges of the block were removed"),
    pytest.param(["int outside = 1;"], ["namespace {", "int outside = 1;", "} // namespace"], False,
                 id="code that stood outside was moved into a block"),
    pytest.param(["namespace {", "int inside = 1;", "} // namespace"],
                 ["namespace {", "namespace {", "int inside = 1;", "} // namespace", "} // namespace"], False,
                 id="a block was nested into another"),
    pytest.param(["namespace {", "int inside = 1;", "} // namespace"],
                 ["namespace {", "int inside = 1;", "} // namespace", "namespace {", "} // namespace"], True,
                 id="an empty block of its own was added"),
])
def test_code_keeps_its_depth_of_blocks(base: list[str], now: list[str], held: bool) -> None:
    assert shell_diff.check(base, now)[0] is held


@pytest.mark.parametrize("line", [
    "int a; // a note\rint b = 2;",
    "int a;\nint b = 2;",
    "// a note ??/",
    'const char* s = "??/";',
])
def test_what_the_reader_cannot_read(line: str) -> None:
    """A line that holds a break of the line or a carriage return is two lines to the compiler,
    and `??` may be a trigraph: the reading says so instead of guessing."""
    with pytest.raises(ValueError, match="this reading knows neither"):
        reader.lex([line])
    with pytest.raises(ValueError):
        shell_diff.check(["int a;"], [line])
