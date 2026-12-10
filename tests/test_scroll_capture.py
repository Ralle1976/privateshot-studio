"""Tests for taking a scrolling area as one tall image.

The user picks the area with the overlay and scrolls; the session stitches
every frame onto a strip that goes to the editor. The native self-test feeds
the session made-up frames, so the rules of the stitch (nothing instead of
rubbish, a quarter of the frame as overlap, fixed bars kept once) are proven
without capturing the screen. The source guards keep the capture in its
module and its pixels out of every file.
"""

from __future__ import annotations

import subprocess
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parent.parent
EXE = REPO_ROOT / "build" / "PrivateShot.exe"
NATIVE = REPO_ROOT / "src" / "native"
SKIP_LINE = "[SKIP] no interactive desktop: the windows are not checked"

STITCH = [
    "a frame keeps a quarter of its rows, or one, as the smallest overlap",
    "a strip ends at 12000 rows or 64 million pixels, whichever comes first",
    "an area under 40 px on a side is refused: too little to compare",
    "the first frame starts the strip, pixel for pixel",
    "the same frame again adds nothing",
    "a step of 100 rows is measured exactly; the strip stays pixel-exact",
    "steps of 97, 60, 150, 3 and 1 rows are each measured exactly",
    "a frame of another size is refused as lost; the strip is not touched",
    "a step of 151 rows is beyond the smallest overlap: lost, the strip untouched",
    "scrolling back into reach resumes without a gap",
    "a frame scrolled back 61 rows shows content the strip already has",
    "a frame from further up than a frame is tall is still recognised as behind",
    "the frame that sits exactly at the end of the strip is unchanged, not behind",
    "a fixed header and footer come out right over 4 steps of 80 rows: one header, no footer, flat line or blinking caret inside it",
    "a scrollbar thumb moving at the right edge does not move the seam",
    "a caret blinking in the text is not a scroll step",
    "an empty frame claims nothing: no step, no loss",
    "text that comes back over the end of the strip is matched again",
    "something moving on a page that stands still is not a scroll step either",
    "a strip stops at 12000 rows, seamless to the last row",
    "a full strip takes no more rows",
    "rows that repeat every 50 take the smallest shift that fits; the strip is still seamless",
    "a table with tall ruled cells is stitched at the true step, not at a multiple of its row pitch",
    "a fixed side panel on a quarter of the area does not move the seam",
    "a button floating in the corner of the page is no bar: no row is cut from the strip",
    "a dark bar with flat padding over its content is a header: kept once, never in a seam",
    "30 single-row steps are each measured exactly",
    "a page with a single line in view is still measured",
    "Clear empties the strip",
    "DetachStrip hands over the exact strip and leaves the stitcher empty",
]

SESSION = [
    "area under 40 px wide is not accepted",
    "area of 120 x 200 is accepted",
    "first frame starts the strip",
    "three steps of 100 rows give 500 rows",
    "steps that join give no hint",
    "Esc held at the start does not end",
    "Esc still held does not end",
    "letting go of Esc does not end",
    "Esc pressed anew ends with the strip",
    "the strip handed over is whole",
    "the strip is handed over once",
    "a frame that does not join gives no hint yet",
    "no hint before 900 ms are over",
    "hint after 900 ms without a join",
    "a frame with nothing moving keeps the hint",
    "a frame that joins clears the hint",
    "one failed capture gives no hint yet",
    "standing still after a lost frame: no hint",
    "standing still after a lost frame: hint",
    "result is as tall as the strip",
    "result is taken once",
    "cancel ends without the strip",
    "a cancelled capture hands over nothing",
    "a frame after the end changes nothing",
    "a cancelled capture is no result",
    "a running session is no result",
    "a full strip ends the capture",
    "the full strip has every row",
    "a full strip is reported as capped",
    "a strip under the limit is not capped",
    "row counts get their thousands point",
]

PILL = [
    "pill goes above the area",
    "area under a pill above is taken whole",
    "no room above: pill goes below",
    "no room above or below: pill goes left",
    "no room on the left: pill goes right",
    "no room anywhere: pill over the lower part",
    "the larger part above the pill is captured",
    "pill fits its line and both buttons",
    "pill grows with the monitor scale",
    "button seat is pill colour before the button",
    "border tinted in its quiet colour",
    "button drawn in its rest colour",
    "button word clear of both edges",
    "button drawn pressed",
    "hint turns the border amber",
]

WINDOWS = [
    "windows are made invisible for the whole area",
    "room above: the area is captured whole",
    "frame is topmost, click-through, takes no focus",
    "pill is topmost, takes clicks, takes no focus",
    "frame encloses the area",
    "pill sits free of the area",
    "pill carries Done and Cancel",
    "buttons are owner-drawn and visible",
    "pill corners are cut off",
    "frame window is the frame only, the area stays on screen",
    "session waits for frames",
    "Done ends with the strip",
    "both windows go with the capture",
    "area at the top edge: pill goes below",
    "Cancel ends without the strip",
]


@pytest.fixture(scope="module")
def scroll_capture_output() -> str:
    if not EXE.is_file():
        pytest.skip("PrivateShot.exe not built on this host (run build_native.py before pytest)")
    res = subprocess.run(
        [str(EXE), "--test-scroll-capture"],
        cwd=str(REPO_ROOT),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=120,
        check=False,
    )
    assert res.returncode == 0, f"--test-scroll-capture failed ({res.returncode}):\n{res.stdout}\n{res.stderr}"
    return res.stdout


def test_native_selftest_reports_guarantees(scroll_capture_output: str) -> None:
    out = scroll_capture_output
    assert "[FAIL]" not in out, out
    # Without a desktop the windows are not made; everything else still runs.
    windows_checked = SKIP_LINE not in out
    required = (
        STITCH
        + ["scroll_stitch self-test: all checks passed"]
        + SESSION
        + PILL
        + (WINDOWS if windows_checked else [])
        + ["scroll_capture self-test: all checks passed"]
    )
    missing = [line for line in required if line not in out]
    assert not missing, f"missing scroll capture guarantees: {missing}"


def _source(name: str) -> str:
    return (NATIVE / name).read_text(encoding="utf-8", errors="replace")


def test_the_editor_only_receives_the_strip() -> None:
    """Frames, windows and timers belong to the capture module; the editor takes what it hands over."""
    main = _source("main_win32.cpp")
    start = main.split("void StartScrollCapture(HWND owner_hwnd) {", 1)[1].split("\n}\n", 1)[0]
    finish = main.split("void FinishScrollCapture(HWND owner_hwnd, scrollcap::ScrollCaptureResult& result) {", 1)[1].split("\n}\n", 1)[0]
    assert "scrollcap::RunScrollCaptureSession(g_app->engine, region)" in start
    for part in (start, finish):
        assert "CaptureRectToRAM" not in part
        assert "TakeFrame" not in part
    assert "scrollcap::TakeSessionResult" not in main


def test_nothing_of_the_scroll_is_written() -> None:
    """RAM only is a promise of the feature: no module of it opens a file."""
    for name in (
        "scroll_stitch.cpp",
        "scroll_stitch_rows.cpp",
        "scroll_capture.cpp",
        "scroll_capture_pill.cpp",
        "scroll_capture_window.cpp",
    ):
        src = _source(name)
        for needle in (
            "CreateFileW",
            "CreateFileA",
            "fopen(",
            "ofstream",
            "DeleteFileW",
            "WriteFile(",
            "GetTempPath",
            "Save(",
        ):
            assert needle not in src, f"{name} touches a file: {needle}"
