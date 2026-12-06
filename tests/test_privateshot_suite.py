"""Comprehensive automated verification suite for PrivateShot.

Covers:
1. Classification rules (First-Name-Only=SAFE, First+Last/Layout=REDACT, Ambiguous=REVIEW).
2. In-RAM processing, redacted PNG verification, zero %TEMP% files, and buffer zeroization.
3. Offline firewall verification (Python socket block, psutil socket count, PE IAT scan).
4. Native Win32 binary (`PrivateShot.exe`) embedded resource & `--self-test` verification.
5. Installer (`PrivateShot-Setup.exe --silent`) deployment & 2 GB model budget check.
"""

from __future__ import annotations

import json
import os
import socket
import subprocess
import sys
import tempfile
import urllib.request
from pathlib import Path

import numpy as np
import pefile
import pytest
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

# The engine reads both Windows fonts and the open stand-ins the cross-platform corpus
# renders with (benchmarks/testkorpus/gdi.py), so the RAM-path tests resolve the same way.
_FONT_KANDIDATEN = (
    Path(os.environ.get("WINDIR", "")) / "Fonts" / "segoeui.ttf",
    Path("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"),
    Path("/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf"),
)


def _ui_font(size: int) -> ImageFont.FreeTypeFont:
    for pfad in _FONT_KANDIDATEN:
        if pfad.is_file():
            return ImageFont.truetype(str(pfad), size)
    pytest.skip("No usable TrueType font for the rendered text found on this host")

from src.pipeline.memory_guard import (
    NetworkFirewallGuard,
    OfflinePolicyViolation,
    SecurePixelBuffer,
)
from src.pipeline.ocr_engine import OCRToken
from src.pipeline.redactor import RedactionPipeline


@pytest.fixture(scope="module")
def pipeline() -> RedactionPipeline:
    return RedactionPipeline(ROOT / "models", intra_op_threads=8)


def test_classification_rules_and_layout_context(pipeline: RedactionPipeline):
    tokens = [
        OCRToken(0, "Hey", 30, 40, 28, 16, 0.96, 0, 0),
        OCRToken(1, "Sarah,", 64, 40, 48, 16, 0.97, 0, 0),
        OCRToken(2, "ping", 118, 40, 32, 16, 0.98, 0, 0),
        OCRToken(3, "@priya", 156, 40, 50, 16, 0.97, 0, 0),
        OCRToken(4, "Assigned:", 30, 75, 68, 16, 0.97, 1, 0),
        OCRToken(5, "Marcus", 104, 75, 52, 16, 0.97, 1, 0),
        OCRToken(6, "Vance", 162, 75, 44, 16, 0.97, 1, 0),
        OCRToken(7, "First", 30, 110, 32, 16, 0.98, 2, 0),
        OCRToken(8, "Name:", 68, 110, 44, 16, 0.98, 2, 0),
        OCRToken(9, "Emma", 118, 110, 44, 16, 0.96, 2, 0),
        OCRToken(10, "Last", 320, 110, 30, 16, 0.98, 2, 1),
        OCRToken(11, "Name:", 356, 110, 44, 16, 0.98, 2, 1),
        OCRToken(12, "Weber", 406, 110, 48, 16, 0.97, 2, 1),
        OCRToken(13, "First", 30, 145, 32, 16, 0.98, 3, 0),
        OCRToken(14, "Name:", 68, 145, 44, 16, 0.98, 3, 0),
        OCRToken(15, "Lucas", 118, 145, 40, 16, 0.97, 3, 0),
        OCRToken(16, "Last", 320, 145, 30, 16, 0.98, 3, 1),
        OCRToken(17, "Name:", 356, 145, 44, 16, 0.98, 3, 1),
        OCRToken(18, "-", 406, 145, 8, 16, 0.95, 3, 1),
        OCRToken(19, "Alexander", 30, 180, 72, 16, 0.96, 4, 0),
        OCRToken(20, "Lindqvist", 30, 202, 68, 16, 0.96, 5, 0),
        OCRToken(21, "Meyer,", 30, 240, 48, 16, 0.97, 6, 0),
        OCRToken(22, "Hannah", 84, 240, 52, 16, 0.97, 6, 0),
        OCRToken(23, "Signed:", 30, 275, 54, 16, 0.97, 7, 0),
        OCRToken(24, "Sarah", 90, 275, 44, 16, 0.96, 7, 0),
        OCRToken(25, "J.", 140, 275, 14, 16, 0.95, 7, 0),
        OCRToken(26, "Dr.", 30, 310, 22, 16, 0.97, 8, 0),
        OCRToken(27, "Kowalski", 58, 310, 62, 16, 0.97, 8, 0),
        OCRToken(28, "Jordan", 30, 345, 48, 16, 0.96, 9, 0),
        OCRToken(29, "Woods", 84, 345, 48, 16, 0.96, 9, 0),
        OCRToken(30, "Nadia", 30, 380, 44, 16, 0.95, 10, 0),
        OCRToken(31, "K...", 80, 380, 24, 16, 0.72, 10, 0),
        OCRToken(32, "hannah.o'connor@acme-corp.io", 30, 420, 210, 16, 0.98, 11, 0),
        OCRToken(33, "DOB:", 30, 455, 36, 16, 0.98, 12, 0),
        OCRToken(34, "14/05/1988", 72, 455, 84, 16, 0.98, 12, 0),
        OCRToken(35, "Build:", 220, 455, 42, 16, 0.98, 12, 1),
        OCRToken(36, "2026-11-16", 268, 455, 84, 16, 0.98, 12, 1),
    ]
    buf = SecurePixelBuffer.from_rgba_array(np.full((520, 600, 4), 255, dtype=np.uint8))
    res = pipeline.analyze_buffer(buf, precomputed_tokens=tokens)
    buf.secure_zero()

    by_text = {r.text: r for r in res.regions}
    assert by_text["Sarah,"].action == "SAFE"
    assert by_text["@priya"].action == "SAFE"
    assert by_text["Lucas"].action == "SAFE"

    assert by_text["Marcus Vance"].action == "REDACT"
    assert by_text["Emma"].action == "REDACT"
    assert by_text["Weber"].action == "REDACT"
    assert by_text["Alexander Lindqvist"].action == "REDACT"
    assert by_text["Meyer, Hannah"].action == "REDACT"
    assert by_text["hannah.o'connor@acme-corp.io"].action == "REDACT"
    assert by_text["14/05/1988"].action == "REDACT"

    assert by_text["Sarah J."].action == "REVIEW"
    assert by_text["Dr. Kowalski"].action == "REVIEW"
    assert by_text["Jordan Woods"].action == "REVIEW"
    assert by_text["Nadia K..."].action == "REVIEW"

    assert "2026-11-16" not in by_text or by_text["2026-11-16"].action == "SAFE"


def test_ram_only_save_redacted_and_zeroization(pipeline: RedactionPipeline, tmp_path: Path):
    img = Image.new("RGBA", (640, 320), (250, 250, 252, 255))
    d = ImageDraw.Draw(img)
    fnt = _ui_font(16)
    d.text((40, 40), "Hey Sarah, contact d.chen@acme.io", fill=(20, 20, 25, 255), font=fnt)
    d.text((40, 90), "First Name: Emma   Last Name: Weber", fill=(20, 20, 25, 255), font=fnt)

    buf = SecurePixelBuffer.from_rgba_array(np.asarray(img))
    with pytest.raises(PermissionError):
        buf.forbid_raw_save()

    temp_dir = Path(tempfile.gettempdir())
    before_temps = {p.name for p in temp_dir.glob("*privateshot*")}

    res = pipeline.analyze_buffer(buf)
    assert any(r.action == "REDACT" for r in res.regions)

    out_png = tmp_path / "redacted_only.png"
    receipt = pipeline.commit_and_save_redacted_png(buf, res.regions, out_png)
    assert receipt.raw_buffer_zeroed is True
    assert buf.verify_zeroed() is True
    assert out_png.exists()

    after_temps = {p.name for p in temp_dir.glob("*privateshot*")}
    assert before_temps == after_temps

    saved = np.asarray(Image.open(out_png).convert("RGBA"))
    redacted_boxes = [r for r in res.regions if r.action == "REDACT"]
    r0 = redacted_boxes[0]
    cx = r0.x + r0.w // 2
    cy = r0.y + r0.h // 2
    assert tuple(int(v) for v in saved[cy, cx]) == (0, 0, 0, 255)


def test_network_firewall_guard_and_ort_cpu_lock(pipeline: RedactionPipeline):
    assert pipeline.ocr.session.get_providers() == ["CPUExecutionProvider"]
    assert pipeline.classifier.session.get_providers() == ["CPUExecutionProvider"]

    with NetworkFirewallGuard():
        with pytest.raises(OfflinePolicyViolation):
            socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        with pytest.raises(OfflinePolicyViolation):
            urllib.request.urlopen("https://example.com")

        buf = SecurePixelBuffer.from_rgba_array(np.full((120, 240, 4), 255, dtype=np.uint8))
        _ = pipeline.analyze_buffer(buf)
        buf.secure_zero()
        assert NetworkFirewallGuard.assert_zero_active_inet_sockets() == 0


def test_native_exe_embedded_resources_iat_and_self_test(tmp_path: Path):
    exe_path = ROOT / "build" / "PrivateShot.exe"
    if not exe_path.exists():
        pytest.skip("PrivateShot.exe not built on this host (run build_native.py, done by CI before pytest)")

    pe = pefile.PE(str(exe_path))
    imports = {entry.dll.decode().lower() for entry in pe.DIRECTORY_ENTRY_IMPORT}
    assert imports.isdisjoint({"ws2_32.dll", "wininet.dll", "winhttp.dll", "mswsock.dll"})

    res_info = subprocess.run([str(exe_path), "--inspect-resources"], capture_output=True, text=True, check=True)
    meta = json.loads(res_info.stdout)
    assert meta["initialized"] is True
    assert meta["ort_loaded"] is True
    assert meta["zero_network_dlls"] is True
    assert meta["gliner_onnx_bytes"] > 100000

    out_png = tmp_path / "native_out.png"
    self_test = subprocess.run([str(exe_path), "--self-test", str(out_png)], capture_output=True, text=True, check=True)
    assert "[PASS] Embedded resources verified" in self_test.stdout
    assert "[PASS] Classification rule verified" in self_test.stdout
    assert "[PASS] Raw RAM buffer zeroed (RtlSecureZeroMemory)" in self_test.stdout
    assert "[PASS] Firewall check: 0 network sockets" in self_test.stdout
    assert out_png.exists()


def test_silent_installer_and_model_budget(tmp_path: Path):
    manifest = json.loads((ROOT / "models" / "model_manifest.json").read_text(encoding="utf-8"))
    assert manifest["allow_user_model_management"] is False
    assert manifest["allow_network_runtime"] is False
    assert manifest["within_2gb_budget"] is True
    assert manifest["total_weight_bytes"] < 2 * 1024 * 1024 * 1024

    setup_exe = ROOT / "build" / "PrivateShot-Setup.exe"
    if not setup_exe.exists():
        pytest.skip("PrivateShot-Setup.exe not built on this host (run build_native.py, done by CI before pytest)")
    install_dir = tmp_path / "InstalledPrivateShot"
    inst = subprocess.run(
        [str(setup_exe), "--silent", "--install-dir", str(install_dir)],
        capture_output=True,
        text=True,
        check=True,
    )
    assert "[PASS] Installed PrivateShot.exe" in inst.stdout
    installed_exe = install_dir / "PrivateShot.exe"
    installed_dll = install_dir / "onnxruntime.dll"
    installed_help = install_dir / "PrivateShot_Hilfe.html"
    assert installed_exe.exists()
    assert installed_dll.exists()
    assert installed_help.exists()

    # Verify SHA-256 Authenticode signatures on installer, extracted PrivateShot.exe, and onnxruntime.dll
    ps_env = os.environ.copy()
    sys_root = os.environ.get("SYSTEMROOT") or os.environ.get("WINDIR") or ""
    win_ps_root = Path(sys_root) / "System32" / "WindowsPowerShell" / "v1.0" if sys_root else Path()
    if sys_root and (win_ps_root / "Modules").is_dir():
        ps_env["PSModulePath"] = str(win_ps_root / "Modules")
    ps_exe = str(win_ps_root / "powershell.exe") if sys_root and (win_ps_root / "powershell.exe").is_file() else "powershell"
    ps_sig = subprocess.run(
        [
            ps_exe,
            "-NoProfile",
            "-NonInteractive",
            "-Command",
            f"@('{setup_exe}', '{installed_exe}', '{installed_dll}') | ForEach-Object {{ "
            "$s = Get-AuthenticodeSignature $_; "
            "if ($s.Status -eq 'NotSigned' -or -not $s.SignerCertificate) { throw \"Unsigned PE: $_\" }; "
            "if ($s.SignerCertificate.SignatureAlgorithm.FriendlyName -notmatch 'sha256') { throw \"Non-SHA256 sig: $_\" } "
            "}",
        ],
        capture_output=True,
        text=True,
        check=True,
        env=ps_env,
    )
    assert ps_sig.returncode == 0

    test_png = tmp_path / "installed_self_test.png"
    chk = subprocess.run([str(installed_exe), "--self-test", str(test_png)], capture_output=True, text=True, check=True)
    assert "[PASS] Firewall check: 0 network sockets" in chk.stdout
    assert test_png.exists()

    # Verify User Commit-Learning end-to-end (0 plaintext stored, reversed name + new code auto-redacted, greeting SAFE)
    learn_db = tmp_path / "test_heuristics.json"
    lrn = subprocess.run([str(installed_exe), "--test-learning", str(learn_db)], capture_output=True, text=True, check=True)
    assert "[PASS] User Commit-Learning verified" in lrn.stdout

    # Verify clean silent uninstaller removes installed binaries cleanly
    uninst_exe = install_dir / "Uninstall-PrivateShot.exe"
    assert uninst_exe.exists()
    uninst = subprocess.run(
        [str(setup_exe), "--uninstall", "--silent", "--install-dir", str(install_dir)],
        capture_output=True,
        text=True,
        check=True,
    )
    assert "[PASS] Uninstalled PrivateShot" in uninst.stdout
    assert not installed_exe.exists()


def test_lfm_d1_deepscan_ram_pipe_and_offline_lock():
    import struct

    from src.pipeline.lfm_d1_deepscan import find_d1_model_dir

    model_dir = find_d1_model_dir()
    if model_dir is None:
        pytest.skip("Optional d1-2B-ONNX deep-scan model not installed locally")

    worker = ROOT / "src" / "pipeline" / "lfm_d1_deepscan.py"
    chk = subprocess.run([sys.executable, str(worker), "--self-check"], capture_output=True, text=True, check=True)
    info = json.loads(chk.stdout)
    assert info["ok"] is True
    assert info["providers"] == ["CPUExecutionProvider"]

    img = Image.new("RGBA", (560, 220), (248, 249, 252, 255))
    d = ImageDraw.Draw(img)
    fnt = ImageFont.truetype(str(Path(os.environ.get("WINDIR", "")) / "Fonts" / "segoeui.ttf"), 15)
    d.text((24, 24), "Abteilung Fertigung   |   Hotel Seeblick GmbH", fill=(20, 24, 32, 255), font=fnt)
    d.text((24, 68), "00001  Friedrich Kutschus", fill=(20, 24, 32, 255), font=fnt)
    d.text((24, 110), "00002  Nißen Melina", fill=(20, 24, 32, 255), font=fnt)
    rgba = np.asarray(img, dtype=np.uint8)
    bgra = rgba[:, :, [2, 1, 0, 3]].tobytes()

    meta = {
        "tokens": [
            {"id": 0, "x": 24, "y": 24, "w": 70, "h": 18, "line_id": 0, "block_id": 0, "text": "Abteilung"},
            {"id": 1, "x": 100, "y": 24, "w": 72, "h": 18, "line_id": 0, "block_id": 0, "text": "Fertigung"},
            {"id": 2, "x": 220, "y": 24, "w": 42, "h": 18, "line_id": 0, "block_id": 1, "text": "Hotel"},
            {"id": 3, "x": 268, "y": 24, "w": 62, "h": 18, "line_id": 0, "block_id": 1, "text": "Seeblick"},
            {"id": 4, "x": 336, "y": 24, "w": 48, "h": 18, "line_id": 0, "block_id": 1, "text": "GmbH"},
            {"id": 5, "x": 24, "y": 68, "w": 44, "h": 18, "line_id": 1, "block_id": 0, "text": "00001"},
            {"id": 6, "x": 80, "y": 68, "w": 68, "h": 18, "line_id": 1, "block_id": 1, "text": "Friedrich"},
            {"id": 7, "x": 154, "y": 68, "w": 68, "h": 18, "line_id": 1, "block_id": 1, "text": "Kutschus"},
            {"id": 8, "x": 24, "y": 110, "w": 44, "h": 18, "line_id": 2, "block_id": 0, "text": "00002"},
            {"id": 9, "x": 80, "y": 110, "w": 46, "h": 18, "line_id": 2, "block_id": 1, "text": "Nißen"},
            {"id": 10, "x": 132, "y": 110, "w": 52, "h": 18, "line_id": 2, "block_id": 1, "text": "Melina"},
        ],
        "regions": [],
    }
    meta_bytes = json.dumps(meta, ensure_ascii=False).encode("utf-8")
    frame = struct.pack("<III", 560, 220, len(meta_bytes)) + bgra + meta_bytes

    temp_dir = Path(tempfile.gettempdir())
    before_temps = {p.name for p in temp_dir.glob("*privateshot*")}

    proc = subprocess.run([sys.executable, str(worker)], input=frame, capture_output=True, check=True)
    after_temps = {p.name for p in temp_dir.glob("*privateshot*")}
    assert before_temps == after_temps

    out = json.loads(proc.stdout.decode("utf-8"))
    assert out["ok"] is True
    by_txt = {r["text"]: r["prob"] for r in out["results"]}
    assert by_txt["Friedrich Kutschus"] >= 0.65
    assert by_txt["Nißen Melina"] >= 0.65
    assert by_txt.get("Abteilung Fertigung", 0.0) < 0.25
    assert by_txt.get("Hotel Seeblick GmbH", 0.0) < 0.25

