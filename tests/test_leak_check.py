"""Runs the leak check as part of the pytest suite.

`benchmarks/leak_check_suite.py` drives the shipped engine through its real write
path and verifies that every name it marked `REDACT` is destroyed in the file the
app produced. Until now no gate executed it - the benchmark numbers in
`BENCHMARK_REPORT.md` could go stale without anything noticing. This test makes the
suite part of the normal test run, so CI verifies it on every push.

The suite needs `build/PrivateShot.exe` (built by `build_native.py`); without it the
test skips rather than fails, so a source-only checkout still collects.
"""
from __future__ import annotations

import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
SUITE = ROOT / "benchmarks" / "leak_check_suite.py"
EXE = ROOT / "build" / "PrivateShot.exe"


def test_leak_check_suite_passes():
    """No name the engine marked REDACT may survive in the file the app wrote."""
    if not EXE.is_file():
        pytest.skip(f"{EXE} not built - run `python build_native.py` first")
    if not SUITE.is_file():
        pytest.fail(f"{SUITE} is missing")

    proc = subprocess.run(
        [sys.executable, str(SUITE)],
        capture_output=True,
        text=True,
        cwd=str(ROOT),
        timeout=900,
    )
    output = proc.stdout + proc.stderr
    assert proc.returncode == 0, f"leak check failed:\n{output[-4000:]}"
    assert "destroyed in the file the app wrote" in output, output[-2000:]
