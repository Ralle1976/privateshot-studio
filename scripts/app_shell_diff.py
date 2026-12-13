"""The app shell as one text, across its split into parts.

  python scripts/app_shell_diff.py <rev>            what changed in the shell since <rev>
  python scripts/app_shell_diff.py <rev> --check    ... and exit 1 when anything but comments did

The shell is one translation unit (src/native/main_win32.cpp) whose code lies in parts
(src/native/win32_*.h) that the unit includes. git diff cannot follow a line from the file it was
cut out of into its part, so this reads the shell the way the compiler does: the unit with every
part in place of its include line. A revision before the split holds the whole shell in the unit,
one after it holds the parts as well; both are read from that revision.

What a part adds around its code, the revision never had: its include guard and its lead-in
comment are left out (no line of the revision stands against them), and the two edges of its
anonymous namespace block need no counterpart. --check accepts three kinds of change and nothing
else: a line that holds nothing but comments, a comment put at the end of a line that is otherwise
the same, and block edges (`namespace {`, `} // namespace`) that come or go - on condition that
every other line stands in as many blocks as before. The blocks of one unit all name the same
namespace, so one more block around code that stood inside one changes nothing for it; a block
nested into another is refused all the same: this reading does not tell what it means for the
code inside.

What a comment is decides the reader in app_shell_reader.py: it knows strings, raw strings, block
comments and the backslash that joins two lines, so what only looks like a comment counts as
code. A blank line is left out only where the reader stands in code. Every kind of line end reads
as one break of the line; `??`, which may open a trigraph, is refused. A part that holds code or a
directive outside its block is refused as well: the reading would lose it.
"""
from __future__ import annotations

import difflib
import hashlib
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from app_shell_reader import (
    block_edge,
    comment_added,
    comment_only,
    depths,
    lex,
    nothing,
)

ROOT = Path(__file__).resolve().parent.parent
NATIVE = Path("src/native")
UNIT = NATIVE / "main_win32.cpp"
PART_INCLUDE = re.compile(r'^#include "(win32_[a-z0-9_]+\.h)"$', re.MULTILINE)
GUARD = re.compile(r"#ifndef ([A-Za-z_][A-Za-z0-9_]*)\n#define \1\n#endif // \1")


def read(rev: str | None, root: Path, path: Path) -> str:
    """A file of the shell as it stands in the working tree, or as it stood at a revision."""
    if rev is None:
        return (root / path).read_bytes().decode("utf-8")
    shown = subprocess.run(["git", "-C", str(root), "show", f"{rev}:{path.as_posix()}"], capture_output=True, check=True)
    return shown.stdout.decode("utf-8")


def lines_of(text: str) -> list[str]:
    """The lines of a file: every kind of line end is one break of the line."""
    return text.replace("\r\n", "\n").replace("\r", "\n").split("\n")


def part_code(name: str, text: str) -> list[str]:
    """A part's own lines from its first block edge to its last. Outside of them a part holds nothing
    but comments, blank lines and its include guard: any other line there would reach the compiler
    and be lost by this reading, so the part is refused instead."""
    own = lines_of(text)
    seen = lex(own)
    edges = [block_edge(line) for line in seen]
    if 1 not in edges or -1 not in edges or edges.index(-1) < edges.index(1):
        raise ValueError(f"{name} has no anonymous namespace block of its own")
    first, last = edges.index(1), len(edges) - 1 - edges[::-1].index(-1)
    stray = [line.text for line in seen[:first] + seen[last + 1 :]
             if not line.text.startswith("#") and not comment_only(line)]
    marks = "\n".join(line for line in own if line.startswith("#"))
    if stray or not GUARD.fullmatch(marks):
        raise ValueError(f"{name} holds something besides comments and its include guard outside its "
                         f"anonymous namespace block: {stray[:1] or marks.splitlines()[:3]}")
    return own[first : last + 1]


def shell(rev: str | None, root: Path) -> list[str]:
    """The shell's lines as the compiler reads them: parts in place of their include lines, and no
    blank line of the code (one inside a literal or a comment is text and stays)."""
    lines: list[str] = []
    for line in lines_of(read(rev, root, UNIT)):
        match = PART_INCLUDE.match(line)
        if match:
            name = match.group(1)
            lines.extend(part_code(name, read(rev, root, NATIVE / name)))
        else:
            lines.append(line)
    return [line.text for line in lex(lines) if not nothing(line)]


def check(base: list[str], now: list[str]) -> tuple[bool, list[str], list[str]]:
    """(nothing but comments and block edges were added, the comment lines that were added, the
    lines that got a comment at their end).

    Both sides are read line by line; wherever a change is accepted, the reader is back in code
    on both sides, so every line after it is read from the same state as before. Block edges are
    left out of the comparison; every other line has to stand in as many blocks as before."""
    before, after = lex(base), lex(now)
    # Every line but the block edges, with the number of blocks it stands in.
    old = [(entry, depth) for entry, depth in zip(before, depths(before)) if not block_edge(entry)]
    new = [(entry, depth) for entry, depth in zip(after, depths(after)) if not block_edge(entry)]
    whole: list[str] = []
    tailed: list[str] = []
    matcher = difflib.SequenceMatcher(None, [entry.text for entry, _ in old], [entry.text for entry, _ in new], autojunk=False)
    for tag, start, stop, from_line, up_to in matcher.get_opcodes():
        was, became = old[start:stop], new[from_line:up_to]
        tailed_here = tag == "replace" and len(was) == len(became) and all(comment_added(a, b) for (a, _), (b, _) in zip(was, became))
        if tag == "equal" or tailed_here:
            if [depth for _, depth in was] != [depth for _, depth in became]:
                return False, [], []
        elif tag == "insert":
            if not all(comment_only(entry) for entry, _ in became):
                return False, [], []
            whole.extend(entry.text for entry, _ in became)
        else:
            return False, [], []
        if tailed_here:
            tailed.extend(entry.text for entry, _ in became)
    return True, whole, tailed


def main(argv: list[str] | None = None, root: Path = ROOT) -> int:
    args = sys.argv[1:] if argv is None else argv
    if not args or args[1:] not in ([], ["--check"]):
        print(__doc__.strip())
        return 2
    rev = args[0]
    try:
        base, now = shell(rev, root), shell(None, root)
        held, whole, tailed = check(base, now)
    except (ValueError, OSError, subprocess.CalledProcessError) as error:
        print(f"[FAIL] {error}")
        return 1
    if held:
        edges = [sum(block_edge(line) != 0 for line in lex(lines)) for lines in (base, now)]
        counted = f"{len(whole)} lines and {len(tailed)} at the end of a line"
        digest = hashlib.sha256("\n".join(base).encode()).hexdigest()
        print(f"[PASS] the working tree holds the shell of {rev}: {len(base) - edges[0] - len(tailed)} lines unchanged, "
              f"{len(tailed)} with a comment at their end; block edges {edges[0]} -> {edges[1]}, every other line at "
              f"the same block depth; added as comments: {counted}; sha256 of the revision's {len(base)} lines: {digest}")
        for line in whole + tailed:
            print(f"   + {line}")
        return 0
    print(f"[FAIL] the shell of {rev} was changed: {len(base)} -> {len(now)} lines")
    print("(line numbers count the lines shown: blank lines are left out)")
    for line in difflib.unified_diff(base, now, fromfile=f"{rev}: src/native/main_win32.cpp",
                                     tofile="working tree: the unit with its parts", lineterm="", n=2):
        print(line)
    return 1 if len(args) == 2 else 0


if __name__ == "__main__":
    sys.exit(main())
