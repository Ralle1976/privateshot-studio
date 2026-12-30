"""The one place the sources reopen a standard stream on the console.

`console_attach.h` holds both calls to freopen - MSVC notes each of them as C4996 - under one
suppression that ends with the header. A part of the app shell may hold no directive
(`tests/test_native_unit_split.py`), so a second copy of the call there would either bring the
note back or, silenced, reach every part after it. These tests pin where the call lives; the
build without the note is what a Windows CI run shows.
"""
from __future__ import annotations

from tests.app_source import NATIVE

UNIT = NATIVE / "console_attach.h"
SOURCE_SUFFIXES = (".c", ".cpp", ".h")
DIRECTIVES = [
    "#ifndef PRIVATESHOT_CONSOLE_ATTACH_H",
    "#define PRIVATESHOT_CONSOLE_ATTACH_H",
    "#include <cstdio>",
    "#if defined(_MSC_VER)",
    "#pragma warning(push)",
    "#pragma warning(disable : 4996)"
    " // freopen on a standard stream is the documented way to attach it to the console",
    "#endif",
    "#if defined(_MSC_VER)",
    "#pragma warning(pop)",
    "#endif",
    "#endif // PRIVATESHOT_CONSOLE_ATTACH_H",
]


def _sources() -> dict[str, str]:
    return {path.name: path.read_text(encoding="utf-8") for path in sorted(NATIVE.iterdir()) if path.suffix in SOURCE_SUFFIXES}


def test_freopen_is_called_in_the_console_unit_only() -> None:
    """A second caller would need a second suppression, and a part cannot carry one."""
    sources = _sources()
    callers = sorted(name for name, text in sources.items() if "freopen(" in text)
    assert callers == [UNIT.name], f"freopen is called outside {UNIT.name}: {callers}"
    devices = sorted(name for name, text in sources.items() if '"CONOUT$"' in text or '"CONIN$"' in text)
    assert devices == [UNIT.name], f"a console device is named outside {UNIT.name}: {devices}"


def test_the_suppression_ends_with_the_header() -> None:
    """A push without its pop, or outside the MSVC guard, would silence C4996 for every line
    after the include - in the app shell that is every part that follows."""
    lines = UNIT.read_text(encoding="utf-8").split("\n")
    assert [line for line in lines if line.startswith("#")] == DIRECTIVES
