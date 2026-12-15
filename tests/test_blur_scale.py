"""Regression tests for the radius of a blur box.

Every blur box was burned with the same radius of 6, whatever its size. That is the
blur of a line of UI type; in the 58 px box of a 44 px name on a slide it left the
letter rhythm standing. RapidOCR read the name back from the export in the stretched
crop, the verifier of the burn refused the box, and an eye read it unstretched.

The default radius is therefore half the height of the box, rounded down, and never
less than 6. The native self-test proves the rule on the measured geometry of the
slide; the source guards below keep the rule wired into the burn path, the build and
the release gate.
"""

from __future__ import annotations

import subprocess
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parent.parent
EXE = REPO_ROOT / "build" / "PrivateShot.exe"
NATIVE = REPO_ROOT / "src" / "native"


@pytest.fixture(scope="module")
def blur_scale_output() -> str:
    if not EXE.is_file():
        pytest.skip("PrivateShot.exe not built on this host (run build_native.py before pytest)")
    res = subprocess.run(
        [str(EXE), "--test-blur-scale"],
        cwd=str(REPO_ROOT),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=120,
        check=False,
    )
    assert res.returncode == 0, f"--test-blur-scale failed ({res.returncode}):\n{res.stdout}\n{res.stderr}"
    return res.stdout


def test_the_native_blur_scale_selftest_passes(blur_scale_output: str) -> None:
    out = blur_scale_output
    assert "[FAIL]" not in out, out
    required = [
        "a box of 13 px or less keeps the radius of 6",
        "a box of 14 px gets a wider radius than one of 13 px",
        "the boxes of the slide (58, 51, 38 px) get a radius of 29, 25 and 19",
        "no box gets less than 6, and a taller box never gets a narrower radius",
        "an explicit strength keeps its radius",
        "a box of 13 px burns exactly as it did with radius 6",
        "the blurred name box carries no local contrast the verifier refuses",
        "the name box keeps under a tenth of the letter contrast",
        "radius 6 alone does not carry this box",
        "radius 6 alone leaves more than two fifths of the letter contrast",
        "no pixel outside the name box is touched",
        "the blur is the plain average over its window, also for a radius wider than the box",
        "Blur scale self-test complete",
    ]
    missing = [line for line in required if line not in out]
    assert not missing, f"missing blur scale guarantees: {missing}"


def _source() -> str:
    return (NATIVE / "redaction_ops_pixel_ops.cpp").read_text(encoding="utf-8", errors="replace")


def test_the_burn_reads_the_radius_from_the_height_of_its_box() -> None:
    """BlurBox sees the box after the clip, so the radius is read off the height that is
    really burned."""
    body = _source().split("void BlurBox(", 1)[1].split("\n}\n", 1)[0]
    assert "BlurRadius(b.strength, b.h)" in body, "the burn does not ask for the radius of its box"


def test_the_default_radius_grows_one_pixel_per_two_of_box_height() -> None:
    """The narrowest rule that flattens a line without descenders too.

    One pixel per 4 px left letter-sized spots in the name of the slide; one pixel per
    3 px flattened that name, but a line without descenders gets a shorter box for the
    same type and was left at the level where those spots show.
    """
    source = _source()
    assert "constexpr int kDefaultBlurRadius = 6;" in source
    assert "constexpr int kBlurHeightPerRadiusPx = 2;" in source
    body = source.split("int BlurRadius(int strength, int box_height) {", 1)[1].split("\n}\n", 1)[0]
    assert "if (strength <= 0) return std::max(kDefaultBlurRadius, box_height / kBlurHeightPerRadiusPx);" in body
    assert "return std::max(3, std::min(24, strength));" in body, "an explicit strength is no longer the radius"
    header = (NATIVE / "redaction_ops_pixel_ops.h").read_text(encoding="utf-8", errors="replace")
    assert "int BlurRadius(int strength, int box_height);" in header


def test_the_build_and_the_release_gate_run_the_selftest() -> None:
    for name in ("build_native.py", "scripts/release_checks.py"):
        assert '"--test-blur-scale"' in (REPO_ROOT / name).read_text(encoding="utf-8", errors="replace"), (
            f"{name} does not run the blur scale self-test")
