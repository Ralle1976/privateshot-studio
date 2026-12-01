"""Offline integration tests for PrivateShot v3.0 Studio Engine (Wave P1).

Exercises SmartFill redaction, vector annotations (all 5 arrow styles, shapes,
highlighter, freehand, text, step badges, fill boxes), eyedropper/color math,
iterative flood-fill, non-destructive crop, hit-testing/handles, 50-step
StudioHistory, the DSGVO Burn-Before-Annotate invariant, and PE IAT hygiene.
"""

from __future__ import annotations

import subprocess
from pathlib import Path

import pefile
import pytest

REPO_ROOT = Path(__file__).resolve().parent.parent
EXE = REPO_ROOT / "build" / "PrivateShot.exe"
NATIVE = REPO_ROOT / "src" / "native"


@pytest.fixture(scope="module")
def v3_selftest_output() -> str:
    if not EXE.is_file():
        pytest.skip("PrivateShot.exe not built on this host (run build_native.py before pytest)")
    res = subprocess.run(
        [str(EXE), "--test-v3-annotations"],
        cwd=str(REPO_ROOT),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=120,
        check=False,
    )
    assert res.returncode == 0, f"--test-v3-annotations failed ({res.returncode}):\n{res.stdout}\n{res.stderr}"
    return res.stdout


def test_native_v3_annotations_selftest_reports_all_guarantees(v3_selftest_output: str) -> None:
    out = v3_selftest_output
    assert "[FAIL]" not in out, out
    required = [
        "v3 SmartFill StyleToken returns smartfill",
        "v3 SmartFill auto-border passes VerifyBurnedBox",
        "v3 SmartFill auto-border fills with robust 2px median paper color",
        "v3 SmartFill leaves every outside pixel untouched",
        "v3 SmartFill explicit pipette passes VerifyBurnedBox",
        "v3 VerifyBurnedBox rejects tampered SmartFill pixel",
        "v3 BuildEffectBoxes preserves SmartFill style and pipette fill_argb",
        "v3 SamplePixelBgra reads exact ARGB pixel",
        "v3 FormatHexRgb formats uppercase #RRGGBB",
        "v3 ParseHexRgb parses #rrggbb",
        "v3 HSV <-> ARGB roundtrip stays within <=1 RGB unit across full palette",
        "v3 ContrastTextForBg meets WCAG >= 4.5:1 across entire palette",
        "v3 all 5 Arrow styles (Straight, Curved, DoubleHead, Line, Callout) render cleanly",
        "v3 Shape Rect outline paints border and keeps interior untouched",
        "v3 Shape RoundedRect filled renders",
        "v3 Shape Ellipse fills center while keeping bounding-box corner clear",
        "v3 Shape Spotlight dims exterior while preserving bright interior",
        "v3 Highlighter alpha-blends semi-transparently over background",
        "v3 Freehand multi-point curve renders",
        "v3 UTF-16 Text with background pill renders",
        "v3 NextStepBadgeNumber advances past highest existing badge",
        "v3 StepBadge renders filled circle with contrast numeral",
        "v3 FillBox fills solid color and skips visible=false items",
        "v3 FloodFill fills tolerance-matched interior completely",
        "v3 FloodFill respects barrier wall and never leaks outside",
        "v3 FloodFill opacity<255 alpha-blends accurately",
        "v3 FloodFill handles large 640x480 canvas iteratively without stack overflow",
        "v3 active crop produces exact target dimensions",
        "v3 cropped pixels match exact source coordinates",
        "v3 crop smaller than 16x16 minimum is rejected",
        "v3 HitTestAnnotation returns top-most visible annotation",
        "v3 HitTestAnnotation skips visible=false items",
        "v3 HitTestHandle identifies Start, End, and Control on curved arrow",
        "v3 HitTestHandle identifies all 4 corners and interior Move on shape",
        "v3 MoveAnnotation translates endpoints and control point",
        "v3 ResizeAnnotation updates control point and corner bounds",
        "v3 StudioHistory Undo restores regions, annotations, and crop",
        "v3 StudioHistory caps undo depth at 50 steps",
        "v3 DSGVO Burn-Before-Annotate invariant holds for Blackout + overlapping annotations + crop",
        "v3 DSGVO Burn-Before-Annotate invariant holds for SmartFill + overlapping annotations + crop",
        "v3 RenderFinalStudioExport never mutates source buffers",
        "v3 Studio annotations self-test complete",
    ]
    missing = [line for line in required if line not in out]
    assert not missing, f"missing v3 self-test guarantees: {missing}"


def test_v3_export_pipeline_enforces_burn_before_annotate_order() -> None:
    """Source-level guard: Stage 1 (RenderRedactedCopy) must always precede Stage 2 & Stage 3."""
    src = (NATIVE / "annotation_ops.cpp").read_text(encoding="utf-8")
    body = src.split("bool RenderFinalStudioExport(", 1)[1].split("bool RenderFinalStudioExport(", 1)[0]
    pos_redact = body.find("v2::RenderRedactedCopy(")
    pos_ann = body.find("CompositeAnnotationsOntoBgra(")
    pos_crop = body.find("ApplyCropBgra(")
    assert 0 <= pos_redact < pos_ann < pos_crop, (
        f"3-stage DSGVO export order violated: redact={pos_redact}, ann={pos_ann}, crop={pos_crop}"
    )


def test_v3_binary_imports_zero_network_dlls() -> None:
    if not EXE.is_file():
        pytest.skip("PrivateShot.exe not built on this host")
    pe = pefile.PE(str(EXE))
    try:
        imported = {entry.dll.decode().lower() for entry in pe.DIRECTORY_ENTRY_IMPORT}
    finally:
        pe.close()
    forbidden = {
        "ws2_32.dll",
        "wsock32.dll",
        "wininet.dll",
        "winhttp.dll",
        "mswsock.dll",
        "dnsapi.dll",
        "urlmon.dll",
    }
    assert not (forbidden & imported), f"Forbidden network DLLs in IAT: {sorted(forbidden & imported)}"
