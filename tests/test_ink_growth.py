"""Regression tests for the ink growth of a detected burn box.

The app reads an upscaled, re-rendered copy of the screen, so the word rectangle the
OCR reports is an estimate. For small type it can stop a few pixels short of the
glyphs that are really in the screenshot - a trailing comma after a surname was the
observed case, and the fragment that survived the burn was still readable in the
exported file.

The detected burn box is therefore grown over the ink it actually has to cover. The
native self-test proves the property on the measured geometry; the source guards
below make sure the growth stays wired into the burn path.
"""

from __future__ import annotations

import subprocess
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parent.parent
EXE = REPO_ROOT / "build" / "PrivateShot.exe"
NATIVE = REPO_ROOT / "src" / "native"


@pytest.fixture(scope="module")
def ink_growth_output() -> str:
    if not EXE.is_file():
        pytest.skip("PrivateShot.exe not built on this host (run build_native.py before pytest)")
    res = subprocess.run(
        [str(EXE), "--test-ink-growth"],
        cwd=str(REPO_ROOT),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=120,
        check=False,
    )
    assert res.returncode == 0, f"--test-ink-growth failed ({res.returncode}):\n{res.stdout}\n{res.stderr}"
    return res.stdout


def test_native_ink_growth_selftest_reports_all_guarantees(ink_growth_output: str) -> None:
    out = ink_growth_output
    assert "[FAIL]" not in out, out
    required = [
        "the tight detected region still produces one effect box",
        "the grown box reaches the end of the name",
        "the grown box covers the trailing comma of the name",
        "the grown box does not swallow the next word",
        "the burn of the tight region renders",
        "no ink of the name survives the burn",
        "the next word is not burned",
        "a manual box stays exactly as drawn",
        "without source pixels the box keeps the 4 px bleed",
        "the growth never modifies the source buffer",
        "Ink growth self-test complete",
    ]
    missing = [line for line in required if line not in out]
    assert not missing, f"missing ink growth guarantees: {missing}"


def test_every_burn_path_builds_the_boxes_from_the_source_pixels() -> None:
    """Without the source there is nothing to measure, so the growth would be skipped."""
    expected = {
        "annotation_ops.cpp": "BuildEffectBoxes(regions, img_w, img_h, src)",
        "privateshot_inference.cpp": "BuildEffectBoxes(regions, w, h, raw_bgra)",
        "studio_ui.cpp": "BuildEffectBoxes(regions, img_w, img_h, raw_bgra)",
    }
    for name, call in expected.items():
        source = (NATIVE / name).read_text(encoding="utf-8", errors="replace")
        assert call in source, f"{name} builds the effect boxes without the source pixels"


def test_the_growth_only_touches_detected_regions() -> None:
    """A manual box is the user's own drawing and must stay exactly as drawn."""
    source = (NATIVE / "redaction_ops.cpp").read_text(encoding="utf-8", errors="replace")
    body = source.split("std::vector<Box> BuildEffectBoxes(", 1)[1]
    assert "if (!IsManualBox(r))" in body
    grow_at = body.index("GrowBoxToInk(b, src, img_w, img_h)")
    manual_at = body.index("if (!IsManualBox(r))")
    assert manual_at < grow_at, "the growth must happen inside the detected-region branch"


def test_the_growth_gap_is_smaller_than_a_word_gap() -> None:
    """A real word gap is wider than the tolerance, so the next word is never swallowed."""
    source = (NATIVE / "redaction_ops.cpp").read_text(encoding="utf-8", errors="replace")
    assert "constexpr int kInkGrowGapPx = 3;" in source
