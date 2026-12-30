"""Tests for picking a window on the capture overlay.

A click on the frozen screen takes the window under the pointer instead of
asking for a frame. The hit-test runs against the live desktop, so it must
skip what cannot be captured (minimized, hidden, fully transparent, the
desktop itself), must fall through holes in a window region, and must never
take a window of PrivateShot - the overlay windows are the topmost ones on
screen. The native self-test proves all of this on real test windows; the
source guards keep the overlay on that hit-test.
"""

from __future__ import annotations

import subprocess
from pathlib import Path

import pytest

from tests.app_source import app_source

REPO_ROOT = Path(__file__).resolve().parent.parent
EXE = REPO_ROOT / "build" / "PrivateShot.exe"
NATIVE = REPO_ROOT / "src" / "native"
SKIP_LINE = "[SKIP] window_capture self-test: no interactive desktop in this session"


@pytest.fixture(scope="module")
def window_capture_output() -> str:
    if not EXE.is_file():
        pytest.skip("PrivateShot.exe not built on this host (run build_native.py before pytest)")
    res = subprocess.run(
        [str(EXE), "--test-window-capture"],
        cwd=str(REPO_ROOT),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=120,
        check=False,
    )
    assert res.returncode == 0, f"--test-window-capture failed ({res.returncode}):\n{res.stdout}\n{res.stderr}"
    return res.stdout


def test_native_selftest_reports_all_guarantees(window_capture_output: str) -> None:
    out = window_capture_output
    assert "[FAIL]" not in out, out
    if SKIP_LINE in out:
        pytest.skip("the window hit-test needs an interactive desktop")
    required = [
        "overlap point resolves to the upper window",
        "resolved target carries the window bounds",
        "point inside the lower window only resolves to it",
        "set window region with a hole",
        "hole in the window region lets the click fall through",
        "window region keeps the rest of the window hit-testable",
        "set an empty window region",
        "window with an empty region is not a target",
        "empty window region lets the click fall through",
        "reset window region",
        "hit returns after the window region reset",
        "minimized window is skipped",
        "restored window is on top again",
        "excluded process id never resolves to own windows",
        "hidden window is skipped",
        "re-shown window is on top again",
        "click-through layered window is skipped",
        "hit returns after removing WS_EX_TRANSPARENT",
        "set test window alpha to zero",
        "window with alpha 0 is not capturable",
        "window with alpha above 0 is capturable again",
        "desktop window is not capturable",
        "borderless popup bounds equal its window rect",
        "third popup sits 100 px left of the virtual desktop",
        "bounds are clipped to the virtual desktop left edge",
        "hidden window still has bounds",
        "window_capture self-test: all checks passed",
    ]
    missing = [line for line in required if line not in out]
    assert not missing, f"missing window capture guarantees: {missing}"


def _source(name: str) -> str:
    return (NATIVE / name).read_text(encoding="utf-8", errors="replace")


def test_the_overlay_hover_takes_windows_through_the_shared_hit_test() -> None:
    """A second hit-test in the overlay would drift from the one that is tested."""
    target = _source("snip_overlay_target.cpp")
    resolve = target.split("bool ResolveHoverTarget(", 1)[1].split("\n}\n", 1)[0]
    assert "winpick::FindWindowAt(screen_pt, exclude_pid, hit)" in resolve
    # The keyboard point of block I is marked through the same call as the mouse.
    for name in ("snip_overlay.cpp", "snip_overlay_target.cpp", "snip_overlay_paint.cpp"):
        assert "WindowFromPoint" not in _source(name), f"{name} has a hit test of its own"


def test_the_overlay_is_never_its_own_target() -> None:
    """The overlay windows cover the whole screen and are topmost; a click would always hit them."""
    target = _source("snip_overlay_target.cpp")
    update = target.split("bool UpdateHover(", 1)[1].split("\n}\n", 1)[0]
    assert "ResolveHoverTarget(screen_pt, target, GetCurrentProcessId())" in update


def test_the_editor_has_no_second_window_hit_test() -> None:
    """The pick belongs to the overlay module; the editor only receives the area."""
    main = app_source()
    assert "WindowFromPoint" not in main
    assert "ChildWindowFromPoint" not in main
    assert "winpick::FindWindowAt" not in main


def test_an_empty_window_region_is_no_target() -> None:
    """The hit-test models the click: a window with an empty region lets every click through."""
    capture = _source("window_capture.cpp")
    region = capture.split("bool PointInWindowRegion(", 1)[1].split("\n}\n", 1)[0]
    assert "if (kind == NULLREGION) {" in region
