"""Tests for the native second reading of the segment boxes.

The fallback front-end's file-name rule was blind behind a destroyed page
reading: a name part came back as '/nja' where the picture shows 'Anja', and
no text rule can close that gap. The second reading (segment_reread.cpp)
reads the crop between the measured separator bars on its own - once at its
own size, once at twice its size - and hands those readings to the unchanged
file-name rule.

The step needs no Windows: its self-test is built and read here on whatever
host has a C++ compiler, the same contract as the scroll stitcher's.
"""

from __future__ import annotations

import os
import shutil
import subprocess
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parent.parent
NATIVE = REPO_ROOT / "src" / "native"
PASS_LINE = "[PASS] segment reread complete"


@pytest.fixture(scope="module")
def reread_selftest(tmp_path_factory: pytest.TempPathFactory) -> str:
    """The step's self-test, built with g++/clang++ and run once."""
    if os.name == "nt":
        pytest.skip("on Windows the built PrivateShot.exe runs these checks")
    compiler = shutil.which("g++") or shutil.which("clang++")
    if compiler is None:
        pytest.skip("no C++ compiler on this host")
    build_dir = tmp_path_factory.mktemp("segment_reread")
    exe = build_dir / "segment_reread_selftest"
    build = subprocess.run(
        [
            compiler,
            "-std=c++17",
            "-O1",
            f"-I{NATIVE}",
            str(NATIVE / "segment_reread.cpp"),
            str(NATIVE / "name_in_filename.cpp"),
            str(REPO_ROOT / "tests" / "native" / "segment_reread_selftest_main.cpp"),
            "-o",
            str(exe),
        ],
        capture_output=True,
        text=True,
        timeout=600,
        check=False,
    )
    assert build.returncode == 0, f"the reread self-test does not build:\n{build.stderr}"
    run = subprocess.run(
        [str(exe)],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=600,
        check=False,
    )
    assert run.returncode == 0, f"the reread self-test failed:\n{run.stdout}\n{run.stderr}"
    return run.stdout


def test_selftest_reports_complete(reread_selftest: str) -> None:
    """Every check passed: the complete line is there, no failure line is."""
    assert PASS_LINE in reread_selftest
    assert "[FAIL]" not in reread_selftest
