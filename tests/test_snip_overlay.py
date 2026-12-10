"""Tests for the capture overlay.

The overlay freezes the screen, darkens a second copy of it and lets the user
pick what to capture: drag a frame, click a window, double-click a monitor,
Enter for everything, Esc to cancel. It is the one place where the whole
screen sits in RAM as pixels, so the native self-test proves the darkened copy
is zeroed and the frame is cut to the virtual desktop, and it drives the real
window procedure through every way a pick can end. The source guards keep the
overlay in its own module and keep the screen pixels out of every file.
"""

from __future__ import annotations

import subprocess
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parent.parent
EXE = REPO_ROOT / "build" / "PrivateShot.exe"
NATIVE = REPO_ROOT / "src" / "native"
SKIP_LINE = "[SKIP] snip_overlay self-test: no interactive desktop in this session"
RUN_SIGNATURE = "bool RunInteractiveSnipOverlay("


@pytest.fixture(scope="module")
def snip_overlay_output() -> str:
    if not EXE.is_file():
        pytest.skip("PrivateShot.exe not built on this host (run build_native.py before pytest)")
    res = subprocess.run(
        [str(EXE), "--test-snip-overlay"],
        cwd=str(REPO_ROOT),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=120,
        check=False,
    )
    assert res.returncode == 0, f"--test-snip-overlay failed ({res.returncode}):\n{res.stdout}\n{res.stderr}"
    return res.stdout


def test_native_selftest_reports_all_guarantees(snip_overlay_output: str) -> None:
    out = snip_overlay_output
    assert "[FAIL]" not in out, out
    if SKIP_LINE in out:
        pytest.skip("the overlay needs an interactive desktop")
    procedure = [
        "overlay window registers itself with the overlay state",
        "pressing starts a frame",
        "moving while pressed moves the frame corner",
        "press and release without moving is a click that waits for the double-click time",
        "another timer does not end the wait",
        "moving the mouse leaves a waiting click on its target",
        "the end of the double-click time accepts the click",
        "the click takes the highlighted window, cut to the virtual desktop",
        "double-click ends the wait and chooses",
        "double-click takes the whole monitor under the pointer",
        "double-click takes the whole monitor wherever the desktop's origin lies",
        "pressing again cancels the waiting click",
        "Esc cancels a frame in progress",
        "Esc cancels a waiting click",
        "right click cancels",
        "losing the mouse ends a frame without choosing",
        "a dragged frame is taken at once",
        "a movement of 10 px is still a click",
        "a movement of 15 px is a frame",
        "Enter takes the whole virtual desktop",
        "Space takes the whole virtual desktop too",
        "destroying the overlay closes its windows",
    ]
    required = [
        "dimmed copy has the size of the frozen screen",
        "brightness 255, 200, 100, 30, 10 darkens to 107, 84, 42, 12, 4",
        "dimmed copy is opaque whatever the frozen alpha was",
        "area over the top-left corner is cut to the corner",
        "area over the bottom-right corner is cut to the corner",
        "area inside the virtual desktop is taken as it is",
        "area beside the virtual desktop is rejected",
        "area before the virtual desktop is rejected",
        "empty area is rejected",
        "a click over two windows takes the upper one",
        "a click inside one window takes it",
        "windows of the excluded process are never a target",
        "hover target is stored in virtual-desktop pixels",
        "the same point leaves the hover target as it is",
        "the hovered window is shown undimmed",
        "everything else is darkened",
        "the instruction bar is drawn on the primary monitor",
        "the instruction bar is left out on the other monitors",
        "the hovered window is shown undimmed on every monitor",
        "a frozen screen smaller than stated is refused",
        "snip_overlay self-test: all checks passed",
    ]
    required += ["scroll-area mode: " + line for line in procedure]
    missing = [line for line in required if line not in out]
    assert not missing, f"missing snip overlay guarantees: {missing}"


def _source(name: str) -> str:
    return (NATIVE / name).read_text(encoding="utf-8", errors="replace")


def _body(source: str, signature: str) -> str:
    """The text of one function, up to the closing brace at column 0."""
    return source.split(signature, 1)[1].split("\n}\n", 1)[0]


def test_the_overlay_lives_in_its_own_module() -> None:
    """The editor file only starts and finish a capture; picking is the overlay's job."""
    main = _source("main_win32.cpp")
    assert "SnipWndProc" not in main
    assert "SnipState" not in main
    run = _body(main, RUN_SIGNATURE)
    assert "snip::RunSelectionOverlay(frozen, vx, vy, vw, vh, out_region != nullptr)" in run


def test_the_screen_pixels_are_zeroed_after_the_pick() -> None:
    """Both copies hold the whole screen; neither may outlive the capture."""
    overlay = _body(_source("snip_overlay.cpp"), "SelectionResult RunSelectionOverlay(")
    assert "InferenceEngine::SecureZeroAndVerify(ov.dim);" in overlay
    run = _body(_source("main_win32.cpp"), RUN_SIGNATURE)
    zeroed = run.index("InferenceEngine::SecureZeroAndVerify(frozen);")
    assert zeroed < run.index("FinishScreenCapture(owner_hwnd, adopted);")
    assert zeroed < run.rindex("return true;")


def test_the_capture_path_writes_no_file() -> None:
    """A screenshot tool that stores nothing has to stay that way while the screen is in RAM."""
    run = _body(_source("main_win32.cpp"), RUN_SIGNATURE)
    for name in ("snip_overlay.cpp", "snip_overlay_target.cpp", "snip_overlay_paint.cpp"):
        for writer in ("SaveBgraToPng", "CreateFileW", "std::ofstream", "DeleteFileW"):
            assert writer not in _source(name), f"{name} writes to disk: {writer}"
            assert writer not in run, f"the capture path writes to disk: {writer}"


def test_a_click_waits_for_the_double_click_time() -> None:
    """A click takes a window and a double-click takes a monitor. They start with the same press."""
    overlay = _source("snip_overlay.cpp")
    assert "SetTimer(hwnd, kClickTimer, GetDoubleClickTime(), nullptr)" in overlay
    assert "constexpr int kMinDragPx = 15;" in overlay
    # The second click ends the wait and takes the monitor instead of the window.
    double_click = overlay.split("case WM_LBUTTONDBLCLK:", 1)[1].split("return 0;", 1)[0]
    assert "ClearClickPending(hwnd, *ov);" in double_click
    assert "AcceptMonitorAt(*ov, CursorScreen());" in double_click


def test_every_pick_is_cut_to_the_virtual_desktop() -> None:
    """A frame dragged over the edge would read past the frozen screen's last row."""
    overlay = _source("snip_overlay.cpp")
    # A dragged frame, a clicked window and a double-clicked monitor: each one clipped.
    assert overlay.count("sel = clipped;") == 3, "a pick no longer goes through ClipToVirtual"
    assert "clipped = RECT{0, 0, st.vw, st.vh};" in overlay
    # Enter and Space are the only picks that need no clipping: the whole virtual desktop.
    assert overlay.count("sel = RECT{") == 1, "a pick takes a rectangle that was never cut to the desktop"
    assert "ov->sel = RECT{0, 0, ov->vw, ov->vh};" in overlay
    # A monitor is found in screen pixels. It is the frozen screen's pixels that
    # are picked, and a desktop may start anywhere.
    monitor = _body(overlay, "void AcceptMonitorAt(")
    assert monitor.index("OffsetRect(&mi.rcMonitor, -st.vx, -st.vy);") < monitor.index(
        "ClipToVirtual(mi.rcMonitor, st, clipped)"
    )
    main = _source("main_win32.cpp")
    assert "AdoptScreenGrab(frozen, vw, picked.rect, vx, vy);" in _body(main, RUN_SIGNATURE)
