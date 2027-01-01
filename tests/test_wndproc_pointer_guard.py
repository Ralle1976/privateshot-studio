"""The window procedure checks the pointer of `WM_GETMINMAXINFO` before it reads it.

`WM_GETMINMAXINFO` carries a pointer to a `MINMAXINFO` in `lParam`. The window
procedure has used it since the app shell was split; the null check is the
guard against a message with an empty pointer. Wave 23a named the missing check
as limit 20; the code closed it in `1e1973f`, the changelog still named it as
open, and no source guard held the check in place. This guard holds it now.
"""
from __future__ import annotations

from tests.app_source import app_source


def _handler() -> str:
    shell = app_source()
    return shell.split("case WM_GETMINMAXINFO: {", 1)[1].split("\n    case ", 1)[0]


def test_the_handler_checks_the_pointer_before_it_reads_the_struct() -> None:
    handler = _handler()
    check = handler.index("if (lParam == 0)")
    cast = handler.index("reinterpret_cast<MINMAXINFO*>")
    assert check < cast, "the null check must come before the cast that dereferences it"


def test_the_check_returns_instead_of_writing_into_a_null_pointer() -> None:
    handler = _handler()
    assert "return 0;" in handler.split("if (lParam == 0)", 1)[1].split("\n", 1)[0]
    assert "ptMinTrackSize" in handler, "the handler still sets the minimum track size"
