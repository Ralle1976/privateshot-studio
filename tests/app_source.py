"""The app shell's source as one text, for the tests that ask where the shell does something.

The shell is one translation unit (main_win32.cpp) that includes its parts
(win32_*.h) in definition order. A test that looks for a function, a call or
an absence gets the same answer it got from the single file: here every part
stands where the unit includes it. The unit's other includes are not expanded -
they were never part of the shell.

What counts as a part is defined once, in scripts/app_shell_diff.py: the proof
of the split and these tests have to agree on it.
"""
from __future__ import annotations

import sys
from functools import cache
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
NATIVE = REPO_ROOT / "src" / "native"
UNIT_NAME = "main_win32.cpp"

sys.path.insert(0, str(REPO_ROOT / "scripts"))

import app_shell_diff

PART_INCLUDE = app_shell_diff.PART_INCLUDE


def _text(name: str) -> str:
    return (NATIVE / name).read_text(encoding="utf-8", errors="replace")


@cache
def app_source() -> str:
    """The unit with every part in place of the line that includes it."""
    return PART_INCLUDE.sub(lambda match: _text(match.group(1)), _text(UNIT_NAME))
