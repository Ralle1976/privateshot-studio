"""Regression tests for the export privacy policy.

Only ``REDACT`` regions are burned into an exported image. A ``REVIEW`` region is an
"open doubt": nobody decided about it yet, so its pixels stay perfectly readable.
Every export path therefore has to resolve the open doubts before a single pixel is
written - otherwise the app exports readable personal data while reporting success.

Covered here:

* the pure policy (count + promote) in the Python mirror of the native engine,
* the native self-test that proves the property on the real pixel pipeline,
* the wiring: no export path may reach the pixels without the shared gate.
"""

from __future__ import annotations

import re
import subprocess
from pathlib import Path

import pytest

from src.pipeline.export_policy import (
    count_open_doubts,
    promote_open_doubts_to_redact,
)
from src.pipeline.pii_classifier import RedactionRegion
from tests.app_source import app_source

ROOT = Path(__file__).resolve().parents[1]
NATIVE = ROOT / "src" / "native"
BUILD = ROOT / "build"


def _region(action: str) -> RedactionRegion:
    return RedactionRegion(
        region_id=1,
        x=10,
        y=10,
        w=40,
        h=12,
        text="synthetic",
        data_type="FULL_NAME",
        confidence=0.9,
        action=action,
        reason="test",
    )


def _native_source(name: str) -> str:
    return (NATIVE / name).read_text(encoding="utf-8", errors="replace")


# --------------------------------------------------------------------------- pure policy


def test_only_review_regions_count_as_open_doubts():
    regions = [_region("REVIEW"), _region("REDACT"), _region("SAFE"), _region("REVIEW")]
    assert count_open_doubts(regions) == 2


def test_decided_regions_are_no_open_doubts():
    assert count_open_doubts([]) == 0
    assert count_open_doubts([_region("REDACT"), _region("SAFE")]) == 0


def test_promotion_turns_open_doubts_into_redactions():
    regions = [_region("REVIEW"), _region("REDACT"), _region("SAFE")]
    assert promote_open_doubts_to_redact(regions) == 1
    assert regions[0].action == "REDACT"
    assert regions[0].user_overridden is True


def test_promotion_never_touches_a_decided_region():
    regions = [_region("REDACT"), _region("SAFE")]
    assert promote_open_doubts_to_redact(regions) == 0
    assert regions[0].action == "REDACT"
    assert regions[1].action == "SAFE"
    assert not any(r.user_overridden for r in regions)


def test_promotion_is_idempotent():
    regions = [_region("REVIEW")]
    assert promote_open_doubts_to_redact(regions) == 1
    assert promote_open_doubts_to_redact(regions) == 0
    assert count_open_doubts(regions) == 0


# --------------------------------------------------------------------------- native self-test


def _require_binary() -> Path:
    path = BUILD / "PrivateShot.exe"
    if not path.exists():
        pytest.skip("PrivateShot.exe not built on this host (run build_native.py first)")
    return path


def test_native_export_policy_self_test_passes():
    """The native engine proves the property on the real burn pipeline."""
    exe = _require_binary()
    proc = subprocess.Popen(
        [str(exe), "--test-export-policy"],
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        text=True,
        errors="replace",
    )
    try:
        out, _ = proc.communicate(timeout=60)
    except subprocess.TimeoutExpired:
        # A binary without the flag would start the main window and never return.
        proc.kill()
        proc.communicate()
        pytest.fail("--test-export-policy did not terminate: the binary does not know the flag")
    assert proc.returncode == 0, out
    assert "[FAIL]" not in out
    assert "[PASS] Export policy self-test complete" in out


# --------------------------------------------------------------------------- wiring


def _function_body(source: str, name: str) -> str:
    """Source text of the block that starts at the first occurrence of `name`."""
    idx = source.find(name)
    assert idx >= 0, f"{name} not found"
    start = source.rfind("\n", 0, idx) + 1
    brace = source.index("{", idx)
    depth = 0
    for pos in range(brace, len(source)):
        if source[pos] == "{":
            depth += 1
        elif source[pos] == "}":
            depth -= 1
            if depth == 0:
                return source[start:pos + 1]
    raise AssertionError(f"unbalanced braces after {name}")


@pytest.mark.parametrize(
    "function_name",
    [
        "CopyRedactedToClipboard",
        "QuickSaveAction",
    ],
)
def test_quick_export_paths_resolve_the_open_doubts_first(function_name: str):
    """F10 (clipboard) and F11 (quick save) must not bypass the doubt gate."""
    source = app_source()
    body = _function_body(source, function_name)
    assert "ResolveExportDoubts" in body, f"{function_name} exports without resolving the open doubts"


def test_save_dialog_and_guard_commit_resolve_the_open_doubts():
    source = app_source()
    # The save dialog (ID_BTN_SAVE) and the file guard commit (ID_BTN_GUARD_COMMIT_REPLACE).
    assert source.count("ResolveExportDoubts(") >= 5, "the shared export gate is not used by every export path"
    assert "AskAboutOpenDoubts" not in source, "the old per-call-site doubt dialog is still in use"


def test_the_export_gate_runs_before_the_image_is_rendered():
    """The doubt decision has to happen before the burn, otherwise a promotion is too late."""
    source = app_source()
    for function_name in ("CopyRedactedToClipboard", "QuickSaveAction"):
        body = _function_body(source, function_name)
        assert "ResolveExportDoubts" in body, f"{function_name} exports without resolving the open doubts"
        gate = body.index("ResolveExportDoubts")
        render = body.index("RenderCurrentBurned")
        assert gate < render, f"{function_name} renders before the open doubts are resolved"


def test_export_success_messages_do_not_claim_redaction_when_doubts_remain():
    source = app_source()
    assert "ExportPrivacyClaim" in source
    body = _function_body(source, "ExportPrivacyClaim")
    assert "Zweifelsf" in body
    assert "DSGVO-geschw" in body


def test_file_guard_promotes_open_doubts_on_cached_pages():
    """The guard promise "yellow boxes are redacted" must hold for already scanned pages."""
    source = _native_source("file_guard_engine.cpp")
    assert "PromoteOpenDoubtsToRedact" in source
    body = _function_body(source, "resolve_page_regions")
    assert re.search(r"finalize\s*\(\s*cached\.regions\s*\)", body), "the cached page branch bypasses the promotion"
    assert re.search(r"finalize\s*\(\s*regs\s*\)", body), "the freshly classified page branch bypasses the promotion"
    assert not re.search(r"return\s+cached\.regions\s*;", body), "cached regions are returned unpromoted"


def test_the_file_guard_banner_does_not_claim_redaction_when_doubts_stay_visible():
    """The guard lets the user keep the yellow boxes readable - then it must say so.

    The instant-redact path asked its own question ("Nein = Prüfkästen bleiben
    lesbar") and still reported "✓ geschwärzt". The banner has to name the state
    instead, and must not be painted as a success.
    """
    source = _native_source("file_guard_ui.cpp")
    assert "Zweifelsf" in source, "the guard banner does not name the state of the open doubts"
    assert re.search(r"doubts_kept", source), "the guard banner does not distinguish the two outcomes"
    assert re.search(r"status_banner_ok_\s*=\s*!\s*doubts_kept", source), (
        "the banner is marked as success even when the doubts stay visible"
    )


def test_clipboard_export_is_excluded_from_the_windows_clipboard_history():
    source = _native_source("v2_ui.cpp")
    assert "CanIncludeInClipboardHistory" in source
    assert "ExcludeClipboardContentFromMonitorProcessing" in source
    body = _function_body(source, "CopyBgraToClipboard")
    assert "ExcludeClipboardContentFromHistory" in body


def test_the_native_and_python_policy_agree_on_the_region_action_names():
    native = _native_source("export_policy.cpp")
    assert '"REVIEW"' in native
    assert '"REDACT"' in native
    python_source = (ROOT / "src" / "pipeline" / "export_policy.py").read_text(encoding="utf-8")
    assert 'ACTION_REVIEW = "REVIEW"' in python_source
    assert 'ACTION_REDACT = "REDACT"' in python_source


def test_the_build_runs_the_export_policy_self_test():
    build_script = (ROOT / "build_native.py").read_text(encoding="utf-8")
    assert "--test-export-policy" in build_script
    assert "export_policy.cpp" in build_script
    assert "export_policy_selftest" in build_script


def test_no_absolute_local_paths_leak_into_the_new_sources():
    for name in ("export_policy.h", "export_policy.cpp", "export_policy_selftest.h", "export_policy_selftest.cpp"):
        text = _native_source(name)
        assert "C:\\" not in text
        assert "C:/" not in text
