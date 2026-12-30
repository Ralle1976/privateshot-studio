"""The limits of a session (block N): what the sources pin down.

The start gate of the session - no raised start, no second instance - is read
from the unit with its parts in place, because that is what the compiler sees.
The mutex mechanics run in the self-test on any machine; the two refusals
themselves need a desktop and stay hand tests of the acceptance list.
"""
from __future__ import annotations

import re
from pathlib import Path

from tests.app_source import NATIVE, app_source

ROOT = Path(__file__).resolve().parent.parent
GATE_PART = (NATIVE / "win32_session_limits.h").read_text(encoding="utf-8")
CI = (ROOT / ".github" / "workflows" / "ci.yml").read_text(encoding="utf-8")


def _start_path() -> str:
    """The unit from wmain on: the switches, then the start of the program."""
    return app_source().split("\nint wmain(", 1)[1]


def test_the_gate_comes_before_anything_of_the_program_exists() -> None:
    # From the gate on: the switches before it may well wake the DPI awareness.
    start = _start_path().split("CheckStartGate(session_mutex)", 1)[1]
    order = ["EnablePerMonitorDpiAwareness();", "LoadUiPreferences(", "RegisterClassExW(", "CreateWindowExW("]
    places = [start.index(mark) for mark in order]
    assert places == sorted(places), "something of the program starts before the gate has answered"
    assert _start_path().count("CheckStartGate(") == 1, "the gate is asked more than once"


def test_a_refused_start_says_why_from_the_catalog_and_ends() -> None:
    start = _start_path()
    block = start.split("if (gate != StartGate::Go) {", 1)[1].split("\n    }", 1)[0]
    assert "MessageBoxW(" in block and "ui::Str(" in block, "the refusal is not shown from the catalog"
    assert re.search(r"return gate == StartGate::RaisedStart \? \d+ : \d+;", block), "the refusal has no exit code"
    assert start.index("return gate == StartGate::RaisedStart") < start.index("g_app = new AppState();"), "the program starts after the refusal"


def test_the_raised_start_is_read_from_the_process_token() -> None:
    assert "OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)" in GATE_PART
    assert "TokenElevation" in GATE_PART and "TokenIsElevated" in GATE_PART
    assert GATE_PART.index("if (StartIsRaised()) return StartGate::RaisedStart;") < GATE_PART.index(
        "if (SessionIsTaken(kSessionMutexName, session_mutex))"
    ), "the raised start is not the first question"


def test_one_process_per_session_owns_the_program() -> None:
    assert 'kSessionMutexName[] = L"Local\\\\PrivateShotStudio.Session";' in GATE_PART
    assert "CreateMutexW(nullptr, FALSE, name)" in GATE_PART and "ERROR_ALREADY_EXISTS" in GATE_PART
    # The handle of the first process stays open: the mutex lives as long as the program.
    second = GATE_PART.split("if (GetLastError() != ERROR_ALREADY_EXISTS) return false;", 1)[1]
    assert second.index("CloseHandle(handle);") < second.index("return true;")


def test_the_self_test_asks_under_a_name_of_its_own() -> None:
    assert "Local\\\\PrivateShotStudio.SelfTest.%lu" in GATE_PART
    for text in (
        "the first process to open the session mutex owns it",
        "a second process finds the session taken and holds nothing",
        "once the owner is gone the session is free again",
    ):
        assert text in GATE_PART, text


def test_ci_runs_the_session_limits_selftest() -> None:
    assert '"--test-session-limits"' in CI
    assert CI.index('"--test-session-limits"') < CI.index("the token of the run was not reported")
