"""Tests for taking a scrolling area as one tall image.

The user picks the area with the overlay and scrolls; the session stitches
every frame onto a strip that goes to the editor. The native self-test feeds
the session made-up frames, so the rules of the stitch (nothing instead of
rubbish, a quarter of the frame as overlap, fixed bars kept once) are proven
without capturing the screen. The source guards keep the capture in its
module and its pixels out of every file.

The stitcher alone needs no Windows: with a C++ compiler its self-test is
built and read here, against the same list of guarantees.
"""

from __future__ import annotations

import os
import shutil
import subprocess
from pathlib import Path

import pytest

from tests.app_source import app_source
from tests.scroll_capture_guarantees import PILL, SESSION, STITCH, WINDOWS

REPO_ROOT = Path(__file__).resolve().parent.parent
EXE = REPO_ROOT / "build" / "PrivateShot.exe"
NATIVE = REPO_ROOT / "src" / "native"
SKIP_LINE = "[SKIP] no interactive desktop: the windows are not checked"
# What the stitcher's self-test is built from, besides its `main` in tests/native/.
STITCHER_SOURCES = (
    "scroll_stitch.cpp",
    "scroll_stitch_read.cpp",
    "scroll_stitch_rows.cpp",
    "scroll_stitch_selftest.cpp",
    "scroll_stitch_selftest_rest.cpp",
    "scroll_stitch_selftest_noise.cpp",
    "scroll_stitch_selftest_bars.cpp",
    "scroll_stitch_selftest_pages.cpp",
)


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


def test_stitcher_selftest_built_here(tmp_path: Path) -> None:
    """The stitcher's checks, read on whatever host has a C++ compiler.

    Every check has to be on the list and every list entry printed: a check
    whose wording moved, or one added without being named there, fails.
    """
    if os.name == "nt":
        pytest.skip("on Windows the built PrivateShot.exe runs these checks")
    compiler = shutil.which("g++") or shutil.which("clang++")
    if compiler is None:
        pytest.skip("no C++ compiler on this host")
    exe = tmp_path / "stitch_selftest"
    sources = [str(NATIVE / name) for name in STITCHER_SOURCES]
    sources.append(str(REPO_ROOT / "tests" / "native" / "scroll_stitch_selftest_main.cpp"))
    build = subprocess.run(
        [compiler, "-std=c++17", "-O1", f"-I{NATIVE}", *sources, "-o", str(exe)],
        capture_output=True,
        text=True,
        timeout=600,
        check=False,
    )
    assert build.returncode == 0, f"the stitcher's self-test does not build:\n{build.stderr}"
    run = subprocess.run(
        [str(exe)],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=600,
        check=False,
    )
    assert run.returncode == 0, f"the stitcher's self-test failed:\n{run.stdout}"
    assert "[FAIL]" not in run.stdout, run.stdout
    printed = [line[len("[OK]   ") :] for line in run.stdout.splitlines() if line.startswith("[OK]   ")]
    assert printed == STITCH, run.stdout
    assert "scroll_stitch self-test: all checks passed" in run.stdout


def test_the_editor_only_receives_the_strip() -> None:
    """Frames, windows and timers belong to the capture module; the editor takes what it hands over."""
    main = app_source()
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
        "scroll_stitch_read.cpp",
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
