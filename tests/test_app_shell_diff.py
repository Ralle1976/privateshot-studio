"""The shell across its split: scripts/app_shell_diff.py reads the unit with its parts in place."""

from __future__ import annotations

import subprocess
import sys
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "scripts"))

import app_shell_diff as shell_diff

NATIVE = Path("src/native")
# The committer of the temporary repository: a token, not an address - nobody is reachable there.
COMMITTER = "shell-diff-test"
AHEAD = ["int Ahead(int value) {", "    return value;", "}", "const int kAhead = 1;"]
LAST = ["int Last() { return 0; }"]
# A function whose division continues onto the next line, a macro that continues onto the next
# line, and a comment over two lines.
KEPT = [
    "int Kept(int value) {",
    "    return value /",
    "    2;",
    "}",
    "#define KEPT_STEP \\",
    "    (1)",
    "/* a note that",
    "   spans two lines */",
]
# A function and three literals that hold what comments are made of.
BEHIND = [
    "int Behind(int value) {",
    "    return value * 2;",
    "}",
    'const char* kUrl = "http://x /* y";',
    "const char kQuote = '\"';",
    'const char* kNote = R"(',
    "second line of the note",
    ')";',
]
WMAIN = ["int wmain() {", "    return Behind(Kept(Ahead(1)));", "}"]
BLOCK = ["namespace {", ""]
# The shell before the split: four anonymous namespace blocks and the entry point.
UNSPLIT = "\n".join([
    "#include <windows.h>", "",
    *BLOCK, *AHEAD, "", "} // namespace", "",
    *BLOCK, *LAST, "", "} // namespace", "",
    *BLOCK, *KEPT, "", "} // namespace", "",
    *BLOCK, *BEHIND, "", "} // namespace", "",
    *WMAIN, "",
])
# The same shell after it: three blocks are parts, the one in the middle stays in the unit.
UNIT = "\n".join([
    "#include <windows.h>", "",
    "// The shell is split into parts.",
    '#include "win32_ahead.h"', "",
    '#include "win32_last.h"', "",
    *BLOCK,
    "// Kept code stays in the unit.",
    *KEPT, "", "} // namespace", "",
    '#include "win32_behind.h"', "",
    *WMAIN, "",
])
# Twenty-five lines in both that are not the edge of a block: the include, four of the first
# function with its constant, one of a one-line function, eight of the kept block (a function
# whose division runs over two lines, a macro over two lines, a comment over two lines), eight of
# the part behind (a function and three literals, one of them over three lines) and three of the
# entry point.
CODE = "25 lines unchanged"


def part(name: str, code: list[str]) -> str:
    guard = f"PRIVATESHOT_{name.upper()}_H"
    return "\n".join([
        "// What the part holds.",
        f"#ifndef {guard}", f"#define {guard}", "",
        *BLOCK, *code, "", "} // namespace", "",
        f"#endif // {guard}", "",
    ])


def _git(repo: Path, *args: str) -> str:
    shown = subprocess.run(["git", *args], cwd=str(repo), capture_output=True, text=True, encoding="utf-8", check=True)
    return shown.stdout.strip()


def _commit(repo: Path, message: str) -> str:
    _git(repo, "add", "-A")
    _git(repo, "-c", "commit.gpgsign=false", "commit", "-q", "-m", message)
    return _git(repo, "rev-parse", "HEAD")


def run(repo: Path, rev: str, *flags: str) -> int:
    return shell_diff.main([rev, *flags], root=repo)


@pytest.fixture()
def split(tmp_path: Path) -> tuple[Path, str]:
    """(repository, revision of the unsplit shell); the split lies in the working tree."""
    repo = tmp_path / "repo"
    repo.mkdir()
    _git(repo, "init", "-q", "-b", "main")
    _git(repo, "config", "user.name", "Test")
    _git(repo, "config", "user.email", COMMITTER)
    native = repo / NATIVE
    native.mkdir(parents=True)
    (native / "main_win32.cpp").write_text(UNSPLIT, encoding="utf-8")
    unsplit = _commit(repo, "one file")
    (native / "main_win32.cpp").write_text(UNIT, encoding="utf-8")
    (native / "win32_ahead.h").write_text(part("win32_ahead", AHEAD), encoding="utf-8")
    (native / "win32_last.h").write_text(part("win32_last", LAST), encoding="utf-8")
    (native / "win32_behind.h").write_text(part("win32_behind", BEHIND), encoding="utf-8")
    return repo, unsplit


def test_a_pure_split_passes_the_check(split: tuple[Path, str], capsys: pytest.CaptureFixture[str]) -> None:
    repo, unsplit = split
    assert run(repo, unsplit, "--check") == 0
    out = capsys.readouterr().out
    assert f"[PASS] the working tree holds the shell of {unsplit}: {CODE}" in out
    assert "block edges 8 -> 8, every other line at the same block depth" in out
    assert "added as comments: 2 lines and 0 at the end of a line" in out
    assert "   + // The shell is split into parts." in out and "   + // Kept code stays in the unit." in out
    assert run(repo, unsplit) == 0
    lines = capsys.readouterr().out.splitlines()
    assert [line.strip() for line in lines if line.startswith("   + ")] == [
        "+ // The shell is split into parts.", "+ // Kept code stays in the unit."]
    assert not [line for line in lines if line.startswith("-") and not line.startswith("---")], lines


@pytest.mark.parametrize(("file", "old", "new", "changed"), [
    pytest.param("win32_ahead.h", "return value;", "return value + 1;", True, id="a line changed in a part"),
    pytest.param("win32_behind.h", "    return value * 2;\n", "", True, id="a line went missing in a part"),
    pytest.param("main_win32.cpp", "// Kept code stays in the unit.", "// Kept code stays in the unit.\nint Added() { return 0; }",
                 True, id="code was added to the unit"),
    pytest.param("win32_ahead.h", "// What the part holds.", "// Another lead-in.", False, id="the lead-in of a part changed"),
    pytest.param("main_win32.cpp", "int Kept(int value) {", "int Kept(int value) {\n\n", False, id="a blank line was added"),
    pytest.param("main_win32.cpp", "int Kept(int value) {", "int Kept(int value) {\n// a note \\\n",
                 True, id="a comment that continues onto the next line was added"),
    pytest.param("main_win32.cpp", "/* a note that\n", "/* a note that\n// closes */ int Added() { return 0; }\n",
                 True, id="a line was inserted that ends the block comment and adds code"),
    pytest.param("main_win32.cpp", "/* a note that\n", "/* a note that\n// looks like a comment\n",
                 True, id="a line that looks like a comment was inserted into a block comment"),
    pytest.param("main_win32.cpp", "#define KEPT_STEP \\\n", "#define KEPT_STEP \\\n// a note\n",
                 True, id="a comment line was inserted after the backslash of a macro"),
    pytest.param("main_win32.cpp", "#define KEPT_STEP \\\n", "#define KEPT_STEP \\\n\n",
                 True, id="a blank line was inserted after the backslash of a macro"),
    pytest.param("win32_behind.h", "second line of the note\n", "second line of the note\n\n",
                 True, id="a blank line was inserted into a raw string"),
    pytest.param("win32_behind.h", "second line of the note\n", "second line of the note\n   \n",
                 True, id="a line of blanks was inserted into a raw string"),
    pytest.param("win32_behind.h", "#endif // PRIVATESHOT_WIN32_BEHIND_H", "#endif // PRIVATESHOT_WIN32_BEHIND_H\nint After() { return 0; }",
                 True, id="code was added after the block of a part"),
    pytest.param("win32_ahead.h", "namespace {", "int Before() { return 0; }\nnamespace {",
                 True, id="code was added before the block of a part"),
    pytest.param("win32_ahead.h", "#define PRIVATESHOT_WIN32_AHEAD_H", "#define PRIVATESHOT_WIN32_AHEAD_H\n#define AHEAD_STEP 1",
                 True, id="a macro was defined in a part, outside its block"),
    pytest.param("win32_ahead.h", "namespace {\n\nint Ahead(int value) {\n    return value;\n}\n",
                 "namespace {\n\nnamespace {\nint Ahead(int value) {\n    return value;\n}\n} // namespace\n",
                 True, id="a block was nested into the block of a part"),
    pytest.param("win32_ahead.h", "const int kAhead = 1;\n", "} // namespace\nnamespace {\nconst int kAhead = 1;\n",
                 False, id="the code of a part was spread over two blocks"),
    pytest.param("main_win32.cpp", "int wmain() {", "namespace {\nint wmain() {",
                 True, id="a block was opened around the entry point"),
    pytest.param("main_win32.cpp", "namespace {\n\n// Kept code stays in the unit.\n", "\n// Kept code stays in the unit.\n",
                 True, id="the opening edge of the kept block was removed"),
    pytest.param("win32_ahead.h", "    return value;", "    return value;   // a note", False, id="a comment at the end of a part line"),
    pytest.param("main_win32.cpp", "    2;", "    2;   // a note", False, id="a comment at the end of a unit line"),
    pytest.param("main_win32.cpp", "// Kept code stays in the unit.", "// Kept code stays in the unit. // and one more",
                 False, id="a comment at the end of a comment line"),
    pytest.param("main_win32.cpp", "    (1)", "    (1)   // a note", False, id="a comment at the end of the line a macro continues on"),
    pytest.param("main_win32.cpp", "    return value /\n", "    return value // 2;\n",
                 True, id="the slash of a division became the start of a comment"),
    pytest.param("main_win32.cpp", "    return value /\n", "    return value /   // a note\n",
                 False, id="a comment at the end of a line that ends in a division"),
    # A slash that ends a line and a comment mark that starts the next one are two tokens.
    pytest.param("main_win32.cpp", "    return value /\n", "    return value /\n// a note\n",
                 False, id="a comment line was inserted after a line that ends in a division"),
    pytest.param("main_win32.cpp", "    return value /\n", "    return value /\n/* a note */\n",
                 False, id="a block comment line was inserted after a line that ends in a division"),
    pytest.param("win32_ahead.h", "    return value;", "    return value;   // a note \\", True,
                 id="a comment at the end of a line continues onto the next line"),
    pytest.param("main_win32.cpp", "#define KEPT_STEP \\", "#define KEPT_STEP \\   // a note", True,
                 id="a comment was put after the backslash of a macro"),
    pytest.param("win32_ahead.h", "    return value;", "    return value + 1;   // a note", True,
                 id="code changed under a comment at the end of a line"),
    pytest.param("main_win32.cpp", "   spans two lines */", "   spans two lines */ /* stays open", True,
                 id="a comment at the end of a line stays open"),
    pytest.param("win32_behind.h", "second line of the note", "second line of the note   // a note", True,
                 id="a comment at the end of a line inside a raw string"),
    pytest.param("win32_behind.h", "second line of the note", "// looks like a comment\nsecond line of the note", True,
                 id="a line that looks like a comment was inserted into a raw string"),
    pytest.param("win32_behind.h", 'const char* kUrl = "http://x /* y";', 'const char* kUrl = "http://x /* y";   // a note', False,
                 id="a comment after a string that holds comment marks"),
    pytest.param("win32_behind.h", "const char kQuote = '\"';", "const char kQuote = '\"';   // a note", False,
                 id="a comment after a character literal that holds a quote"),
    pytest.param("main_win32.cpp", "// Kept code stays in the unit.\n", "// Kept code stays in the unit.\rint Added() { return 0; }\n",
                 True, id="code hides behind a lone carriage return in a comment line"),
    pytest.param("main_win32.cpp", "// Kept code stays in the unit.\n", "// Kept code stays in the unit.\n// a note ??/\n",
                 True, id="an added comment holds what may be a trigraph"),
])
def test_only_a_pure_move_passes(
    split: tuple[Path, str], capsys: pytest.CaptureFixture[str], file: str, old: str, new: str, changed: bool,
) -> None:
    repo, unsplit = split
    path = repo / NATIVE / file
    assert path.read_text(encoding="utf-8").count(old) == 1
    path.write_text(path.read_text(encoding="utf-8").replace(old, new), encoding="utf-8")
    assert run(repo, unsplit, "--check") == (1 if changed else 0), capsys.readouterr().out


def test_a_trailing_comment_passes(split: tuple[Path, str], capsys: pytest.CaptureFixture[str]) -> None:
    repo, unsplit = split
    path = repo / NATIVE / "win32_ahead.h"
    path.write_text(path.read_text(encoding="utf-8").replace("    return value;", "    return value;   // a note"), encoding="utf-8")
    assert run(repo, unsplit, "--check") == 0
    out = capsys.readouterr().out
    assert "24 lines unchanged, 1 with a comment at their end" in out
    assert "added as comments: 2 lines and 1 at the end of a line" in out
    assert "   +     return value;   // a note" in out


def test_parts_come_from_the_revision(split: tuple[Path, str], capsys: pytest.CaptureFixture[str]) -> None:
    """A change to a part after the revision shows although the unit file did not change."""
    repo, _unsplit = split
    split_rev = _commit(repo, "split")
    assert run(repo, split_rev, "--check") == 0
    assert "added as comments: 0 lines and 0 at the end of a line" in capsys.readouterr().out
    path = repo / NATIVE / "win32_ahead.h"
    path.write_text(path.read_text(encoding="utf-8").replace("return value;", "return value + 1;"), encoding="utf-8")
    assert run(repo, split_rev, "--check") == 1
    out = capsys.readouterr().out
    assert "-    return value;" in out and "+    return value + 1;" in out


def test_a_part_that_is_missing_fails(split: tuple[Path, str], capsys: pytest.CaptureFixture[str]) -> None:
    repo, unsplit = split
    (repo / NATIVE / "win32_ahead.h").unlink()
    assert run(repo, unsplit, "--check") == 1
    assert capsys.readouterr().out.startswith("[FAIL]")


def test_an_unknown_revision_fails(split: tuple[Path, str], capsys: pytest.CaptureFixture[str]) -> None:
    repo, _unsplit = split
    assert run(repo, "no-such-revision", "--check") == 1
    assert capsys.readouterr().out.startswith("[FAIL]")


def test_every_line_end_is_one_break() -> None:
    assert shell_diff.lines_of("int a;\r\nint b;\rint c;\n") == ["int a;", "int b;", "int c;", ""]


def test_no_revision_shows_how_to_run_it(tmp_path: Path, capsys: pytest.CaptureFixture[str]) -> None:
    assert shell_diff.main([], root=tmp_path) == 2
    assert "python scripts/app_shell_diff.py <rev> --check" in capsys.readouterr().out
