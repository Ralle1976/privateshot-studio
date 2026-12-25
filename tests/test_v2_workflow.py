"""Offline integration tests for the v2 Pro workflow (blur/blackout, clipboard, geometry).

The actual pixel proofs run inside the shipped binary via ``--test-v2-workflow``;
this module keeps that gate wired into pytest/CI and adds a few source-level
invariants that would otherwise regress silently (e.g. a second, unburned copy
path for the clipboard).
"""

from __future__ import annotations

import subprocess
from pathlib import Path

import pefile
import pytest

from tests.app_source import app_source

REPO_ROOT = Path(__file__).resolve().parent.parent
EXE = REPO_ROOT / "build" / "PrivateShot.exe"
NATIVE = REPO_ROOT / "src" / "native"


@pytest.fixture(scope="module")
def v2_selftest_output() -> str:
    if not EXE.is_file():
        pytest.skip("PrivateShot.exe not built on this host (run build_native.py, done by CI before pytest)")
    res = subprocess.run(
        [str(EXE), "--test-v2-workflow"],
        cwd=str(REPO_ROOT),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=120,
        check=False,
    )
    assert res.returncode == 0, f"--test-v2-workflow failed ({res.returncode}):\n{res.stdout}\n{res.stderr}"
    return res.stdout


def test_native_v2_selftest_reports_all_guarantees(v2_selftest_output: str) -> None:
    out = v2_selftest_output
    assert "[FAIL]" not in out, out
    required = [
        "v2 blackout pixels are exactly opaque black",
        "v2 blackout leaves every outside pixel untouched",
        "v2 pixelate blocks are constant",
        "v2 pixelate output is identical for two different originals (information destroyed)",
        "v2 blur leaves no readable local contrast",
        "v2 blur removes the high-frequency signal",
        "v2 negative-origin box is clamped to the visible part",
        "v2 zero/negative-size boxes are ignored",
        "v2 detected regions keep the 4 px privacy bleed",
        "v2 manual boxes are used exactly as drawn",
        "v2 undo restores the previous region set",
        "v2 redo re-applies the undone edit",
        "v2 a new edit clears the redo branch",
        "v2 virtual bounds include negative monitor origins",
        "v2 point on the left monitor maps to monitor 2",
        "v2 point above the primary maps to monitor 3",
        "v2 selection with negative origin is clipped to the image",
        "v2 DPI scale factors are exact",
        "v2 naming pattern expands date, time and sequence",
        "v2 reserved device names are escaped",
        "v2 clipboard DIB is bottom-up as CF_DIB requires",
        "v2 auto mask finds taskbar and address bar only",
        "v2 toast hides itself after the deadline without a dialog",
        "v2 burnt pixels are still opaque black after PNG encoding",
        "v2 PNG roundtrip deletes its temporary file",
        "v2 quick-save never overwrites an existing file",
        "v2 quick-save keeps a traversal-shaped stem inside the target directory",
        "v2 clipboard rejects an invalid image and reports why",
        "v2 clipboard carries a CF_DIB of the burned image",
        "v2 Pro workflow self-test complete",
    ]
    missing = [line for line in required if line not in out]
    assert not missing, f"missing self-test guarantees: {missing}"


def test_save_and_clipboard_share_one_burn_path() -> None:
    """No second redaction implementation: every export must use the proven effects."""
    inference = (NATIVE / "privateshot_inference.cpp").read_text(encoding="utf-8")
    engine_body = inference.split("bool InferenceEngine::ApplyRedactionsAndZero", 1)[1]
    assert "v2::BuildEffectBoxes" in engine_body
    assert "v2::RenderRedactedCopy" in engine_body
    # The old direct fill loop must not come back next to the shared burn path.
    assert "row[0] = 0; row[1] = 0; row[2] = 0; row[3] = 255;" not in engine_body

    main = app_source()
    assert "bool RenderCurrentBurned(" in main
    copy_fn = main.split("void CopyRedactedToClipboard", 1)[1].split("void QuickSaveAction", 1)[0]
    save_fn = main.split("void QuickSaveAction", 1)[1].split("void AutoMaskSensitiveZones", 1)[0]
    assert "RenderCurrentBurned(burned)" in copy_fn
    assert "RenderCurrentBurned(burned)" in save_fn
    # Copy/quick-save must zero their temporary burned buffer like every other path.
    assert "SecureZeroAndVerify(burned)" in copy_fn
    assert "SecureZeroAndVerify(burned)" in save_fn


def test_shipped_binary_still_imports_no_network_dlls() -> None:
    if not EXE.is_file():
        pytest.skip("PrivateShot.exe not built on this host")
    pe = pefile.PE(str(EXE))
    try:
        imported = {entry.dll.decode().lower() for entry in pe.DIRECTORY_ENTRY_IMPORT}
    finally:
        pe.close()
    forbidden = {"ws2_32.dll", "wininet.dll", "winhttp.dll", "mswsock.dll"}
    assert not (forbidden & imported), f"network DLLs in IAT: {sorted(forbidden & imported)}"


def test_help_and_readme_document_the_pro_workflow() -> None:
    readme = (REPO_ROOT / "README.md").read_text(encoding="utf-8")
    help_html = (REPO_ROOT / "PrivateShot_Hilfe.html").read_text(encoding="utf-8")
    for token in ["F10", "F11", "Auto-Maske", "Weichzeichnen", "Pixelig"]:
        assert token in readme, f"README is missing {token}"
        assert token in help_html, f"Help is missing {token}"
