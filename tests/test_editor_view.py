"""Tests for the editor view: pan, zoom and the fit of long strips.

The native self-test drives the real pan/zoom commands and reads the result
back from the layout and from the painted pictures, so the acceptance block D
is proven on the shipped window code. The four acceptance pictures and the
100% comparison picture must exist in the output directory and carry pixels.

This needs the built Windows executable; on other hosts it is skipped.
"""

from __future__ import annotations

import subprocess
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parent.parent
EXE = REPO_ROOT / "build" / "PrivateShot.exe"

PROOF_PICTURES = (
    "privateshot_capture_editor_strip_open.png",
    "privateshot_capture_editor_zoom_anchor.png",
    "privateshot_capture_editor_d6_scale100.png",
    "privateshot_capture_editor_pan_bottom.png",
    "privateshot_capture_editor_pan_top.png",
)


@pytest.fixture(scope="module")
def editor_view_output(tmp_path_factory: pytest.TempPathFactory) -> str:
    if not EXE.is_file():
        pytest.skip("PrivateShot.exe not built on this host (run build_native.py before pytest)")
    out_dir = tmp_path_factory.mktemp("editor_view_proofs")
    res = subprocess.run(
        [str(EXE), "--test-editor-view", str(out_dir)],
        cwd=str(REPO_ROOT),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=180,
        check=False,
    )
    assert res.returncode == 0, f"--test-editor-view failed ({res.returncode}):\n{res.stdout}\n{res.stderr}"
    return res.stdout


def test_native_selftest_passes(editor_view_output: str) -> None:
    assert "[PASS] editor view complete" in editor_view_output
    assert "[FAIL]" not in editor_view_output


def test_proof_pictures_written(tmp_path_factory: pytest.TempPathFactory) -> None:
    if not EXE.is_file():
        pytest.skip("PrivateShot.exe not built on this host (run build_native.py before pytest)")
    out_dir = tmp_path_factory.mktemp("editor_view_pictures")
    res = subprocess.run(
        [str(EXE), "--test-editor-view", str(out_dir)],
        cwd=str(REPO_ROOT),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=180,
        check=False,
    )
    assert res.returncode == 0, res.stderr
    for fname in PROOF_PICTURES:
        picture = out_dir / fname
        assert picture.is_file(), f"missing proof picture: {fname}"
        assert picture.stat().st_size > 10_000, f"proof picture suspiciously small: {fname}"
