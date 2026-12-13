"""The reader behind scripts/app_shell_diff.py: what in a line of the app shell is a comment.

The shell is C++. A reader that looks for `//` and `/*` alone is wrong about a string that holds
them, a raw string that runs over lines, a line comment that ends in a backslash. This one reads as
the compiler does before it resolves names: lines that end in a backslash are spliced first, then
comments, strings, raw strings and character literals are told apart. What only looks like a
comment counts as code.

lex() returns one record per line of the file: its text, the reader's state where the line begins
and where it ends, a flag per character that says whether it belongs to a comment, and whether a
backslash joined it to the line before. A string or a character that is still open where a line
ends stays open on the next line: the reading does not guess where a literal that never closes was
meant to end, so nothing in it passes for a comment. lex() refuses what it cannot read: a line
with a break of the line or a carriage return in it, and `??`, which may open a trigraph.

The rules at the end of this file read such records: what is nothing but a comment, what is an old
line with a comment at its end, and what is the edge of an anonymous namespace block.
"""
from __future__ import annotations

import re
import string
from typing import NamedTuple

# Where the reader stands: in code, in a line or block comment, in a string, a character or a raw string.
CODE, LINE, BLOCK, TEXT, LETTER, RAW = "code", "line", "block", "string", "char", "raw"
OPENS = re.compile(r'//|/\*|"|\'')
RAW_OPEN = re.compile(r'"([^()\\\s]{0,16})\(')
WORD_END = re.compile(r"[A-Za-z0-9_]*$")
# The two edges of an anonymous namespace block, each on a line of its own.
WRAPPERS = ("namespace {", "} // namespace")
# What separates tokens in C++. A no-break space or a file separator is none of it: both are
# characters the compiler has to make sense of, so a line that holds one is not blank.
BLANKS = " \t\v\f"


class Line(NamedTuple):
    """One line of the shell as the compiler reads it."""
    text: str
    start: str  # the reader's state where the line begins
    end: str  # the reader's state where it ends
    mask: bytes  # one flag per character: 1 when it belongs to a comment
    joined: bool  # the line before ended in a backslash: both are one line to the compiler


def spliced(line: str) -> int:
    """Where the text of a line ends: behind its last character, or before a backslash that joins it to
    the next line (blanks behind the backslash included - some compilers cut them out with it)."""
    stripped = line.rstrip(BLANKS)
    return len(stripped) - 1 if stripped.endswith("\\") else len(line)


def splice(lines: list[str]) -> list[tuple[list[str], str, list[int]]]:
    """The lines of the file in the groups the compiler reads after it cuts out every backslash that
    ends a line: for each group its lines, its text and where each of them begins in it (behind the
    last character last)."""
    out: list[tuple[list[str], str, list[int]]] = []
    group: list[str] = []
    text, offsets, offset = "", [], 0
    for line in lines:
        group.append(line)
        offsets.append(offset)
        text, offset = text + line[: spliced(line)], offset + spliced(line)
        if spliced(line) == len(line):
            out.append((group, text, [*offsets, offset]))
            group, text, offsets, offset = [], "", [], 0
    if group:
        out.append((group, text, [*offsets, offset]))
    return out


def raw_string(line: str, quote: int) -> re.Match[str] | None:
    """What opens a raw string at the quote: its delimiter and the bracket behind it. None when the
    quote opens an ordinary string: `R`, with one of its prefixes, has to stand right before it."""
    first = quote - 1
    if first < 0 or line[first] != "R":
        return None
    for prefix in ("u8", "u", "U", "L"):
        if line.endswith(prefix, None, first):
            first -= len(prefix)
            break
    if first > 0 and (line[first - 1].isalnum() or line[first - 1] == "_"):
        return None
    return RAW_OPEN.match(line, quote)


def is_separator(line: str, quote: int) -> bool:
    """The quote separates the digits of a number (1'000) instead of opening a character literal."""
    before = WORD_END.search(line, 0, quote).group()
    return before[:1].isdigit() and quote + 1 < len(line) and line[quote + 1] in string.hexdigits


class Reader:
    """Where the compiler stands between two characters of the shell: in code, in a line or block
    comment, in a string, a character or a raw string; `stop` is what ends the raw string."""

    def __init__(self) -> None:
        self.state, self.stop = CODE, ""

    def read(self, text: str, offsets: list[int]) -> tuple[bytes, list[str]]:
        """One line the compiler reads: a flag per character (1 when it lies in a comment) and the
        reader's state at every offset, which is where a line of the file begins in it. The state
        changes once the token that changes it is read to its end."""
        mask = bytearray(len(text))
        at: list[str] = []
        seen, pos = 0, 0

        def go(end: int, after: str) -> None:
            """The reader walks on to `end` and stands in `after` from there on."""
            nonlocal pos, seen
            while seen < len(offsets) and offsets[seen] < end:
                at.append(self.state)
                seen += 1
            pos, self.state = end, after

        while pos < len(text):
            if self.state == LINE:
                mask[pos:] = b"\1" * (len(text) - pos)
                go(len(text), LINE)
            elif self.state == BLOCK:
                hit = text.find("*/", pos)
                end = hit + 2 if hit >= 0 else len(text)
                mask[pos:end] = b"\1" * (end - pos)
                go(end, CODE if hit >= 0 else BLOCK)
            elif self.state == RAW:
                hit = text.find(self.stop, pos)
                go(hit + len(self.stop) if hit >= 0 else len(text), CODE if hit >= 0 else RAW)
            elif self.state in (TEXT, LETTER):
                if text[pos] == "\\":
                    go(pos + 2, self.state)
                else:
                    go(pos + 1, CODE if text[pos] == self.stop else self.state)
            else:
                hit = OPENS.search(text, pos)
                if hit is None:
                    break
                where = hit.start()
                go(where, CODE)
                if text.startswith("//", where):
                    mask[where : where + 2] = b"\1\1"
                    go(where + 2, LINE)
                elif text.startswith("/*", where):
                    mask[where : where + 2] = b"\1\1"
                    go(where + 2, BLOCK)
                elif text[where] == '"':
                    opener = raw_string(text, where)
                    if opener is None:
                        self.stop, end, opened = '"', where + 1, TEXT
                    else:
                        self.stop, end, opened = f"){opener.group(1)}\"", opener.end(), RAW
                    go(end, opened)
                elif is_separator(text, where):
                    go(where + 1, CODE)
                else:
                    self.stop = "'"
                    go(where + 1, LETTER)
        at.extend([self.state] * (len(offsets) - len(at)))
        return bytes(mask), at


def lex(lines: list[str]) -> list[Line]:
    """The lines as a reader sees them that knows strings, raw strings, both kinds of comment and the
    backslash that joins a line to the next: what is joined is read as one line, and each line of the
    file keeps its own place in it."""
    for number, line in enumerate(lines, 1):
        if "\r" in line or "\n" in line or "??" in line:
            raise ValueError(f"line {number} holds a break of the line, a carriage return or '??', and this reading knows neither")
    reader = Reader()
    out: list[Line] = []
    for group, text, offsets in splice(lines):
        mask, at = reader.read(text, offsets)
        out.extend(Line(line, at[index], at[index + 1], mask[offsets[index] : offsets[index + 1]], index > 0)
                   for index, line in enumerate(group))
        if reader.state == LINE:
            reader.state = CODE  # the break of the line ends a line comment
    return out


def settled(line: Line) -> bool:
    """The line ends with the compiler ready for code again: no comment or literal stays open over
    the break of the line, and no backslash joins it to the next line."""
    return spliced(line.text) == len(line.text) and line.end in (CODE, LINE)


def blank_or_comment(line: Line, from_pos: int) -> bool:
    """From `from_pos` to its end the line holds nothing but comments and blanks."""
    return all(flag or char in BLANKS for flag, char in zip(line.mask[from_pos:], line.text[from_pos:]))


def comment_only(line: Line) -> bool:
    """A line that holds nothing but comments and blanks, between two whole lines."""
    return line.start == CODE and not line.joined and settled(line) and blank_or_comment(line, 0)


def nothing(line: Line) -> bool:
    """A line of nothing but blank space in code: the compiler sees none of it. A blank line inside
    a literal or a comment is text and stays, and so does one that a backslash joined to the line
    before: there it ends a directive."""
    return comment_only(line) and not any(line.mask)


def comment_added(old: Line, new: Line) -> bool:
    """The new line is the old one with a comment at its end. What the old line holds still reads the
    same character for character - a slash at its end did not become the start of a comment - and
    behind it lies nothing but comments and blanks."""
    head = old.text.rstrip(BLANKS)
    if not settled(old) or new.start != CODE or not settled(new) or not new.text.startswith(head):
        return False
    return (new.mask[: len(head)] == old.mask[: len(head)] and any(new.mask[len(head) :])
            and blank_or_comment(new, len(head)))


def block_edge(line: Line) -> int:
    """1 where a line of its own opens the anonymous namespace block, -1 where it closes it, else 0."""
    if line.text not in WRAPPERS or line.start != CODE or line.joined or not settled(line):
        return 0
    return 1 if line.text == WRAPPERS[0] else -1


def depths(entries: list[Line]) -> list[int]:
    """For every line how many anonymous namespace blocks it stands in."""
    out: list[int] = []
    depth = 0
    for entry in entries:
        out.append(depth)
        depth += block_edge(entry)
    return out
