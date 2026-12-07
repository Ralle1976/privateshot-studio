"""The second OCR front-end must read the picture - as a test, on every push.

`benchmarks/second_ocr_coverage_suite.py` measures the front-end the leak check
re-reads the written file with. It used to read eight glyphs per image, so 30 of
the leak check's 31 scenes had no second-OCR control at all and their verdict was
`void`. A suite nobody ran could rot back into that; this test runs it.
"""
from __future__ import annotations

import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
SUITE = ROOT / "benchmarks" / "second_ocr_coverage_suite.py"
MODELS = ROOT / "models" / "model_manifest.json"


def test_second_ocr_reads_the_picture():
    """Same text at 900/1200/1920 px reads the same, and the right edge is read."""
    if not MODELS.is_file():
        pytest.skip(f"{MODELS} missing - the OCR models are not in this checkout")
    proc = subprocess.run(
        [sys.executable, str(SUITE)],
        capture_output=True,
        text=True,
        cwd=str(ROOT),
        timeout=900,
    )
    output = proc.stdout + proc.stderr
    assert proc.returncode == 0, output[-4000:]
    assert "the read must not depend on the canvas width" not in output, output[-2000:]
