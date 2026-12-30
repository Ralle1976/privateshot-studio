"""Security regression tests for the final hardening pass.

Covers the attack surfaces that exist in this project (a local, offline Win32/Python
application - not a web app):

* model manifest path containment (CWE-22) for the ONNX loaders,
* the offline help document's Content-Security-Policy,
* the native IPC surface (named pipe): DACL, remote rejection, command allow-list,
* the native window-message surface: no pointer may ever travel through a message,
* the installer: no argument injection, no deletion outside an installation folder.

All tests are deterministic and offline. Tests that need the compiled binaries are
skipped when they have not been built on this host.
"""

from __future__ import annotations

import json
import re
import subprocess
import sys
from pathlib import Path

import pytest

from src.pipeline.model_manifest import (
    ModelManifestError,
    load_model_manifest,
    resolve_model_path,
    verify_model_digest,
)
from tests.app_source import app_source

ROOT = Path(__file__).resolve().parents[1]
MODELS = ROOT / "models"
HELP_HTML = ROOT / "PrivateShot_Hilfe.html"
NATIVE = ROOT / "src" / "native"
BUILD = ROOT / "build"


# --------------------------------------------------------------------------- model manifest containment


@pytest.mark.parametrize(
    "name",
    [
        "../outside.onnx",
        "..\\outside.onnx",
        "sub/../../outside.onnx",
        "sub\\..\\..\\outside.onnx",
        "Z:/outside.onnx",
        "Z:\\outside.onnx",
        "\\\\server\\share\\evil.onnx",
        "//server/share/evil.onnx",
        "",
        "   ",
    ],
)
def test_resolve_model_path_rejects_escapes(tmp_path: Path, name: str):
    (tmp_path / "inside.onnx").write_bytes(b"payload")
    with pytest.raises(ModelManifestError):
        resolve_model_path(tmp_path, name)


def test_resolve_model_path_accepts_a_file_inside_the_model_dir(tmp_path: Path):
    (tmp_path / "inside.onnx").write_bytes(b"payload")
    resolved = resolve_model_path(tmp_path, "inside.onnx")
    assert resolved == (tmp_path / "inside.onnx").resolve()


def test_resolve_model_path_rejects_a_missing_file(tmp_path: Path):
    with pytest.raises(ModelManifestError):
        resolve_model_path(tmp_path, "not_there.onnx")


def test_load_model_manifest_rejects_broken_json(tmp_path: Path):
    (tmp_path / "model_manifest.json").write_text("{not json", encoding="utf-8")
    with pytest.raises(ModelManifestError):
        load_model_manifest(tmp_path)


def test_verify_model_digest_rejects_a_mismatch():
    with pytest.raises(ModelManifestError, match="integrity"):
        verify_model_digest(b"payload", "0" * 64, "OCR")


def test_gliner_loader_refuses_a_manifest_that_points_outside(tmp_path: Path):
    """A tampered manifest must not be able to load an arbitrary file (CWE-22)."""
    from src.pipeline.pii_classifier import GLiNERLayoutPIIClassifier

    manifest = {
        "models": {
            "gliner25_layout_pii": {
                "file": "../models/gliner25_pii_layout.onnx",
                "sha256": "0" * 64,
            }
        }
    }
    (tmp_path / "model_manifest.json").write_text(json.dumps(manifest), encoding="utf-8")
    with pytest.raises(RuntimeError, match="manifest"):
        GLiNERLayoutPIIClassifier(tmp_path)


def test_ocr_loader_refuses_a_manifest_that_points_outside(tmp_path: Path):
    from src.pipeline.ocr_engine import Stage1LayoutOCREngine

    manifest = {
        "models": {
            "paddleocr_vl_stage1": {
                "file": "../models/ocr_patch_recognizer.onnx",
                "sha256": "0" * 64,
            }
        }
    }
    (tmp_path / "model_manifest.json").write_text(json.dumps(manifest), encoding="utf-8")
    with pytest.raises(RuntimeError, match="manifest"):
        Stage1LayoutOCREngine(tmp_path)


def test_shipped_manifest_files_stay_inside_the_model_dir():
    manifest = json.loads((MODELS / "model_manifest.json").read_text(encoding="utf-8"))
    for model_name, entry in manifest["models"].items():
        names: list[str] = []
        for key in ("file", "weights_bin", "vocab_file"):
            val = entry.get(key)
            if val:
                names.append(str(val))
        names.extend(str(p) for p in entry.get("file_parts", []))
        for name in names:
            if (MODELS / name).is_file() or model_name != "system1_multilingual_ner":
                assert resolve_model_path(MODELS, name).is_file()
            else:
                # Downloaded third-party weights (scripts/fetch_models.py) must still declare safe relative paths.
                assert not Path(name).is_absolute()
                assert ".." not in Path(name).parts
                (MODELS / name).resolve().relative_to(MODELS.resolve())


# --------------------------------------------------------------------------- offline help document (CSP)


def _help_html() -> str:
    return HELP_HTML.read_text(encoding="utf-8")


def test_help_document_declares_a_strict_content_security_policy():
    html = _help_html()
    match = re.search(
        r'<meta\s+http-equiv="Content-Security-Policy"\s+content="([^"]+)"', html, re.IGNORECASE
    )
    assert match, "help document must ship a Content-Security-Policy"
    policy = match.group(1)
    for directive in (
        "default-src 'none'",
        "script-src 'none'",
        "object-src 'none'",
        "base-uri 'none'",
        "form-action 'none'",
        "frame-ancestors 'none'",
        "connect-src 'none'",
    ):
        assert directive in policy, f"CSP is missing {directive!r}"
    assert "img-src" in policy and "font-src" in policy


def test_help_document_has_no_script_and_no_inline_event_handlers():
    html = _help_html()
    assert "<script" not in html.lower()
    assert "javascript:" not in html.lower()
    assert not re.search(r"\son[a-z]+\s*=\s*[\"']", html, re.IGNORECASE)
    assert "eval(" not in html


def test_help_document_loads_no_external_resources():
    """The manual must stay offline: no external script, style, image or font."""
    html = _help_html()
    for pattern in (
        r"<script[^>]+src=",
        r"<link[^>]+href=[\"']https?://",
        r"<img[^>]+src=[\"']https?://",
        r"@import\s+(url\()?[\"']?https?://",
        r"url\(\s*[\"']?https?://",
    ):
        assert not re.search(pattern, html, re.IGNORECASE), f"external resource: {pattern}"


def test_help_document_does_not_leak_the_local_path_via_referrer():
    assert re.search(r'<meta\s+name="referrer"\s+content="no-referrer"', _help_html(), re.IGNORECASE)


# --------------------------------------------------------------------------- native IPC surface


def _native_source(name: str) -> str:
    return (NATIVE / name).read_text(encoding="utf-8", errors="replace")


def test_diag_pipe_keeps_its_user_scoped_dacl_and_rejects_remote_clients():
    source = _native_source("diag_pipe.cpp")
    assert "PIPE_REJECT_REMOTE_CLIENTS" in source
    assert "ConvertStringSecurityDescriptorToSecurityDescriptorW" in source
    assert "PrivateShot_Diag_" in source
    # The session token must be compared in constant time.
    assert "ConstantTimeAuthMatch" in source


def test_diag_pipe_client_only_sends_allowlisted_commands():
    server = _native_source("diag_pipe.cpp")
    client = (ROOT / "tools" / "diag_client.py").read_text(encoding="utf-8")

    server_commands = set(re.findall(r'cmd\s*==\s*"([a-z_\-]+)"', server))
    client_commands = set(re.findall(r'req\["cmd"\]\s*=\s*"([a-z_\-]+)"', client))
    assert client_commands, "client command set could not be parsed"
    assert client_commands <= server_commands, (
        f"client sends commands the server does not implement: {client_commands - server_commands}"
    )


@pytest.mark.skipif(sys.platform != "win32",
                    reason="diag_client imports the Windows DPAPI diag pipe (kernel32/crypt32)")
def test_diag_client_resolves_a_free_output_name(tmp_path: Path):
    sys.path.insert(0, str(ROOT / "tools"))
    import diag_client

    target = tmp_path / "diag.png"
    assert diag_client.unique_output_path(target) == target
    target.write_bytes(b"x")
    second = diag_client.unique_output_path(target)
    assert second != target
    assert second.name == "diag_1.png"


# --------------------------------------------------------------------------- native window-message surface


def test_window_messages_never_carry_a_pointer():
    """A posted window message must not be able to hand the UI thread an address."""
    source = app_source()
    assert "reinterpret_cast<privateshot::diag::EditorSnapshot*>(lParam)" not in source
    assert "reinterpret_cast<PS_DeepScanReport*>(lParam)" not in source
    assert "delete rep_ptr" not in source


def test_native_dll_loading_has_no_unqualified_fallback():
    source = _native_source("privateshot_inference.cpp")
    assert 'LoadLibraryW(L"onnxruntime.dll")' not in source
    assert "LOAD_LIBRARY_SEARCH_SYSTEM32" in source
    assert "LOAD_LIBRARY_SEARCH_APPLICATION_DIR" in source


def test_native_installer_does_not_quote_the_executable_into_a_command_line():
    source = _native_source("installer_main.cpp")
    assert 'L"\\"" + exe_path + L"\\" --inspect-resources"' not in source
    assert "IsSafeInstallDir" in source
    assert "LooksLikePrivateShotInstallDir" in source


# --------------------------------------------------------------------------- native behaviour (needs the build)


def _require_binary(name: str) -> Path:
    path = BUILD / name
    if not path.exists():
        pytest.skip(f"{name} not built on this host (run build_native.py first)")
    return path


def test_native_self_tests_verify_the_path_guards():
    exe = _require_binary("PrivateShot.exe")
    guard = subprocess.run([str(exe), "--test-file-guard"], capture_output=True, text=True, errors="replace", timeout=900)
    assert guard.returncode == 0, guard.stdout + guard.stderr
    assert "[PASS] FileGuard self-test" in guard.stdout
    diag = subprocess.run([str(exe), "--test-diag-pipe"], capture_output=True, text=True, errors="replace", timeout=900)
    assert diag.returncode == 0, diag.stdout + diag.stderr
    assert "[PASS] DiagPipe self-test" in diag.stdout
    assert "output-path guards verified" in diag.stdout
    assert "answers carry no text, picture or path" in diag.stdout, "block N7: the answers of the pipe were not held against the rule"


def test_uninstaller_refuses_a_directory_that_is_not_a_private_shot_install(tmp_path: Path):
    """`--install-dir` must not turn the uninstaller into a file deleter."""
    setup = _require_binary("PrivateShot-Setup.exe")
    foreign = tmp_path / "Documents"
    foreign.mkdir()
    victim = foreign / "NOTICE.txt"
    victim.write_text("keep me", encoding="utf-8")

    result = subprocess.run(
        [str(setup), "--uninstall", "--silent", "--install-dir", str(foreign)],
        capture_output=True,
        text=True,
        errors="replace",
        timeout=300,
    )
    assert result.returncode != 0, result.stdout
    assert victim.exists(), "uninstaller deleted a file outside an installation folder"


def test_installer_rejects_an_install_dir_with_a_quote(tmp_path: Path):
    """A quote in the directory would break out of the quoted uninstall command line."""
    setup = _require_binary("PrivateShot-Setup.exe")
    unsafe = tmp_path / 'bad"dir'
    result = subprocess.run(
        [str(setup), "--silent", "--install-dir", str(unsafe)],
        capture_output=True,
        text=True,
        errors="replace",
        timeout=300,
    )
    assert result.returncode != 0, result.stdout
    assert not (unsafe / "PrivateShot.exe").exists()
