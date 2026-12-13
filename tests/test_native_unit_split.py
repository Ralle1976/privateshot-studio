"""The shape of the app shell after it was split into its parts.

The shell is one translation unit (main_win32.cpp) that includes its parts
(win32_*.h) in definition order; the move changed no line of code. These tests
keep the shape that made the split worth it: every file stays small enough to
read, every part is wrapped the one way the unit expects, nothing but the unit
includes a part, and the shell is nothing but its parts and the one kept block.
"""
from __future__ import annotations

from pathlib import Path

from tests.app_source import NATIVE, PART_INCLUDE

UNIT = NATIVE / "main_win32.cpp"
ENTER = "using namespace privateshot;"
LEAVE = "\nint wmain("
FRAME = ("namespace {", "} // namespace")
HARD_LIMIT = 1500   # the ceiling no file of the shell may pass
IDEAL_LIMIT = 900   # what a file should stay under to be read in one sitting
SOURCE_SUFFIXES = (".c", ".cpp", ".h", ".rc")

# The parts above the ideal, with the length each one may not pass. A part is
# cut where one responsibility ends; the window procedure is one function with
# its message cases, and a cut inside it would cost more than its length does.
ABOVE_IDEAL = {"win32_wndproc.h": 1464}


def _lines(path: Path) -> int:
    return path.read_text(encoding="utf-8").count("\n")


def _parts() -> list[Path]:
    return sorted(NATIVE.glob("win32_*.h"))


def test_every_file_of_the_shell_stays_readable() -> None:
    """The ceiling is the point of the split; the ideal is the ratchet that keeps it."""
    assert _lines(UNIT) <= IDEAL_LIMIT, "code came back into the unit instead of its part"
    too_long = {path.name: _lines(path) for path in _parts() if _lines(path) > IDEAL_LIMIT}
    assert all(lines <= HARD_LIMIT for lines in too_long.values()), f"a part is over {HARD_LIMIT} lines: {too_long}"
    assert set(too_long) == set(ABOVE_IDEAL), f"parts over {IDEAL_LIMIT} lines: {sorted(too_long)}"
    for name, lines in too_long.items():
        assert lines <= ABOVE_IDEAL[name], f"{name} grew to {lines} lines"


def test_the_unit_includes_every_part_exactly_once() -> None:
    """A part nobody includes is dead code that is never compiled; a missing one is a dead include."""
    included = PART_INCLUDE.findall(UNIT.read_text(encoding="utf-8"))
    assert included, "the unit includes no part"
    assert len(included) == len(set(included)), "a part is included twice"
    assert sorted(included) == [path.name for path in _parts()], "the parts on disk and the includes differ"


def test_a_part_is_wrapped_the_one_way_the_unit_expects() -> None:
    """Each part is its own block of the unit's anonymous namespace, behind its own guard."""
    assert _parts()
    for path in _parts():
        name = path.name
        guard = "PRIVATESHOT_" + name.upper().replace(".", "_")
        lines = path.read_text(encoding="utf-8").split("\n")
        head = [f"#ifndef {guard}", f"#define {guard}", "", "namespace {", ""]
        assert f"#ifndef {guard}" in lines, f"{name}: no guard"
        lead_in = lines[: lines.index(head[0])]
        assert len(lead_in) >= 3 and all(line.startswith("// ") for line in lead_in), f"{name}: no lead-in"
        assert lines[lines.index(head[0]):][: len(head)] == head, f"{name}: head is not the wrapper"
        assert lines[-5:] == ["", "} // namespace", "", f"#endif // {guard}", ""], f"{name}: tail is not the wrapper"
        assert lines.count("namespace {") == 1 and lines.count("} // namespace") == 1, f"{name}: more than one block"


def test_nothing_but_the_unit_includes_a_part() -> None:
    """A part holds the shell's code once. Behind its guard a second includer would
    get a silent copy of it, not an error: a second set of the shell's state."""
    sources = [path for path in sorted(NATIVE.iterdir()) if path.suffix in SOURCE_SUFFIXES and path != UNIT]
    including = [path.name for path in sources if '#include "win32_' in path.read_text(encoding="utf-8", errors="replace")]
    assert not including, f"a part is included outside the unit: {including}"


def _body(path: Path) -> list[str]:
    lines = path.read_text(encoding="utf-8").split("\n")
    return lines[lines.index("namespace {") + 1 : len(lines) - 1 - lines[::-1].index("} // namespace")]


def test_the_shell_is_its_parts_and_nothing_else() -> None:
    """Every test that reads the shell sees the unit and its parts, nothing else: a
    file included under another name would be left out of that text. And a directive
    inside a part would reach every part that comes after it."""
    lines = UNIT.read_text(encoding="utf-8").split(ENTER, 1)[1].split(LEAVE, 1)[0].split("\n")
    assert [line for line in lines if line in FRAME] == list(FRAME), "the unit keeps other blocks than its one"
    outside = lines[: lines.index(FRAME[0])] + lines[lines.index(FRAME[1]) + 1 :]
    stray = [line for line in outside if line.strip() and not line.startswith("//") and not PART_INCLUDE.match(line)]
    assert not stray, f"the unit holds something besides parts, comments and the kept block: {stray}"
    for path in _parts():
        directives = [line for line in _body(path) if line.startswith("#")]
        assert not directives, f"{path.name}: a directive inside its block: {directives}"
