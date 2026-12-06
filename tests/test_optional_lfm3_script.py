"""Tests for the optional external LiquidAI/d1-2B-ONNX companion script."""

from __future__ import annotations

import os
import re
import subprocess
import sys
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parent.parent
SCRIPT_PATH = REPO_ROOT / "scripts" / "fetch_optional_lfm3.ps1"


def _win_ps_cmd() -> tuple[str, dict[str, str]]:
    env = os.environ.copy()
    sys_root = os.environ.get("SYSTEMROOT") or os.environ.get("WINDIR") or ""
    win_ps_root = Path(sys_root) / "System32" / "WindowsPowerShell" / "v1.0" if sys_root else Path()
    if sys_root and (win_ps_root / "Modules").is_dir():
        env["PSModulePath"] = str(win_ps_root / "Modules")
    exe = str(win_ps_root / "powershell.exe") if sys_root and (win_ps_root / "powershell.exe").is_file() else "powershell"
    return exe, env


def test_optional_lfm3_script_exists_and_pins_all_sha256_digests() -> None:
    assert SCRIPT_PATH.is_file()
    text = SCRIPT_PATH.read_text(encoding="utf-8")
    assert "https://huggingface.co/LiquidAI/d1-2B-ONNX" in text
    assert "LFM Open License v1.0" in text
    assert "AcceptLfmLicense" in text
    assert "LFMBPE01" in text
    for required in [
        "onnx/vision_encoder_q8.onnx",
        "onnx/vision_encoder_q8.onnx_data",
        "onnx/decoder_q4.onnx",
        "onnx/decoder_q4.onnx_data",
        "calibration.json",
        "tokenizer.json",
        "config.json",
    ]:
        assert required in text, f"Missing required model file in manifest: {required}"
    hashes = re.findall(r'Sha256\s*=\s*"([0-9a-f]{64})"', text)
    assert len(hashes) == 7


@pytest.mark.skipif(sys.platform != "win32",
                    reason="parses the install script with the Windows PowerShell helper")
def test_optional_lfm3_script_parses_cleanly_and_verify_only_fails_on_empty_dir(tmp_path: Path) -> None:
    ps_exe, ps_env = _win_ps_cmd()
    empty_dir = tmp_path / "missing_lfm3"
    res = subprocess.run(
        [
            ps_exe,
            "-NoProfile",
            "-NonInteractive",
            "-ExecutionPolicy",
            "Bypass",
            "-File",
            str(SCRIPT_PATH),
            "-TargetDir",
            str(empty_dir),
            "-VerifyOnly",
        ],
        capture_output=True,
        text=True,
        env=ps_env,
        check=False,
    )
    assert res.returncode == 1
    assert "[FAIL]" in res.stdout
