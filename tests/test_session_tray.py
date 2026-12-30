"""Regression tests for Wave 22 RAM Session-Tray, Rapid Doubt Review, Hold-to-Compare, and Server/Log preset."""

from __future__ import annotations

import subprocess
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parent.parent
EXE = REPO_ROOT / "build" / "PrivateShot.exe"
NATIVE = REPO_ROOT / "src" / "native"


@pytest.fixture(scope="module")
def session_tray_output() -> str:
    if not EXE.is_file():
        pytest.skip("PrivateShot.exe not built on this host (run build_native.py before pytest)")
    res = subprocess.run(
        [str(EXE), "--test-session-tray"],
        cwd=str(REPO_ROOT),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=120,
        check=False,
    )
    assert res.returncode == 0, f"--test-session-tray failed ({res.returncode}):\n{res.stdout}\n{res.stderr}"
    return res.stdout


def test_native_session_tray_selftest(session_tray_output: str) -> None:
    """All G1..G6 RAM-budget, zeroization, redacted-thumbnail, round-trip and rapid-review checks pass."""
    for marker in ("G1:", "G2:", "G3:", "G4:", "G5:", "G6:"):
        assert marker in session_tray_output


def test_tray_wiring_and_security_guards() -> None:
    """Keep build wiring, redacted thumbnail source, shortcut guards, and Server/Log preset intact."""
    build_src = (REPO_ROOT / "build_native.py").read_text(encoding="utf-8")
    assert '"session_tray"' in build_src
    assert '"session_tray_selftest"' in build_src
    assert '"--test-session-tray"' in build_src

    tray_src = (NATIVE / "session_tray.cpp").read_text(encoding="utf-8")
    assert "SecureZeroAndVerify(slot.raw_bgra)" in tray_src
    assert "SecureZeroAndVerify(slot.thumb_bgra)" in tray_src
    assert "RenderFinalStudioExport" in tray_src

    tray_shell_src = (NATIVE / "win32_session_tray.h").read_text(encoding="utf-8")
    for key_guard in ("VK_TAB", "VK_SPACE"):
        assert key_guard in tray_shell_src

    wnd_src = (NATIVE / "win32_wndproc.h").read_text(encoding="utf-8")
    for event_guard in ("WM_KEYUP", "WM_KILLFOCUS", "WM_ACTIVATE", "HandleWave22EditorKeyDown"):
        assert event_guard in wnd_src
    assert "session_tray.WipeAll()" in wnd_src

    menu_src = (NATIVE / "win32_menus_dialogs.h").read_text(encoding="utf-8")
    assert "3063" in menu_src
    assert "PS_CAT_ALL | PS_CAT_IP" in menu_src
    assert "(g_cat_mask == PS_CAT_ALL)" in menu_src


def test_ci_runs_the_tray_selftest_and_looks_for_its_proofs() -> None:
    """The self-test is its own CI step; the four proof pictures are looked for by name."""
    ci = (REPO_ROOT / ".github" / "workflows" / "ci.yml").read_text(encoding="utf-8")
    assert 'ArgumentList "--test-session-tray"' in ci
    tray_step = ci.split('"--render-tray-proof", "build/proofs"', 1)[1].split("Windows Firewall", 1)[0]
    for picture in ("single_clean", "tray_multi", "rapid_review", "compare_peek"):
        assert picture in tray_step
