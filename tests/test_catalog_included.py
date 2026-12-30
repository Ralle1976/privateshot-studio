"""A file that asks the catalog of interface text names its header.

The Linux suite reads the sources; only the Windows runner compiles the program.
The reset line of the dialogs called `ui::Str` without including `ui_strings.h`:
every reading here was green, and the Windows build stopped (run #152). This reads
what the compiler missed there - a call without the include. Only the files that
are compiled on their own are asked; the `.h` parts of the program's one
translation unit are read in their order.
"""
from __future__ import annotations

import re

from tests.app_source import NATIVE
from tests.test_ui_string_catalog import code_without_comments

CALL = re.compile(r"\bui::(?:Str|Num)\s*\(|\bui::UiKey::")
INCLUDE = '#include "ui_strings.h"'


def asks(text: str) -> bool:
    """Whether the source calls the catalog outside its comments."""
    return CALL.search(code_without_comments(text)) is not None


def test_who_asks_the_catalog_includes_it() -> None:
    units = sorted(path for path in NATIVE.glob("*.cpp") if path.name != "ui_strings.cpp")
    missing = [
        path.name for path in units if asks(path.read_text(encoding="utf-8")) and INCLUDE not in path.read_text(encoding="utf-8")
    ]
    assert not missing, f"these files call the catalog without including its header: {missing}"


def test_the_reading_sees_a_call_and_no_comment() -> None:
    assert asks('const auto line = ok ? L"a" : ui::Str(ui::UiKey::ResetNotWritten);')
    assert asks("const std::wstring count = ui::Num(3);")
    assert not asks("// the way out is ui::Str, not a higher number\nint x = 1;")
    assert not asks("/* ui::UiKey::Count */\nint y = 2;")
