"""Tests for the showcase freshness gate.

The showcase PNGs in docs/screenshots/ are the product's public shop window.
The gate proves two things:

  1. the committed set is structurally intact in every environment (portable), and
  2. on a machine with the shipped binary, the renderer still produces all four
     PNGs in the documented size.

The byte-exact claim - "the committed set is what this binary draws" - is
deliberately NOT a pytest test: the renderer draws text with ClearType, so
another Windows build rasterises the glyphs differently and a byte comparison
across machines would report a false drift. That claim lives in
scripts/check_showcase_freshness.py, which the release engineer runs on the
release machine (see docs/RELEASE-CHECKLIST.md).
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "scripts"))

import check_showcase_freshness as csf

SHOWCASE_DIR = REPO_ROOT / "docs" / "screenshots"


def _binary() -> Path | None:
    for rel in ("build/PrivateShot.exe", "PrivateShot.exe"):
        candidate = REPO_ROOT / rel
        if candidate.is_file():
            return candidate
    return None


def test_every_showcase_file_exists_and_has_the_documented_size():
    """The four showcase PNGs must exist with the size the renderer produces."""
    for name, expected in csf.SHOWCASE_SPEC.items():
        path = SHOWCASE_DIR / name
        assert path.is_file(), f"showcase file missing: {name}"
        size = csf.png_size(path)
        assert size is not None, f"{name} is not a valid PNG"
        assert size == expected, f"{name} is {size}, expected {expected}"


def test_showcase_files_are_referenced_by_the_readme():
    """A screenshot nobody links is dead weight; a link without a file is broken."""
    readme = (REPO_ROOT / "README.md").read_text(encoding="utf-8")
    for name in csf.SHOWCASE_SPEC:
        assert f"docs/screenshots/{name}" in readme, f"README does not show {name}"
    for match in re.findall(r"docs/screenshots/([A-Za-z0-9_.\-]+\.png)", readme):
        assert (SHOWCASE_DIR / match).is_file(), f"README links a missing screenshot: {match}"


def test_showcase_spec_matches_the_renderer_contract():
    """The gate's contract must name exactly the four files the renderer writes."""
    assert set(csf.SHOWCASE_SPEC) == {
        "privateshot_v3_studio_dark.png",
        "privateshot_v3_pipette_colorpicker.png",
        "privateshot_v3_studio_light.png",
        "privateshot_v3_knowledge_hub.png",
    }
    for name, (width, height) in csf.SHOWCASE_SPEC.items():
        assert width > 0 and height > 0, name


def test_png_size_rejects_a_non_png(tmp_path):
    fake = tmp_path / "not-a-png.bin"
    fake.write_bytes(b"this is not a png at all")
    assert csf.png_size(fake) is None


def test_compare_detects_drift(tmp_path):
    """A committed file that differs from the render must be reported as drift."""
    rendered = tmp_path / "rendered"
    committed = tmp_path / "committed"
    rendered.mkdir()
    committed.mkdir()
    name = "privateshot_v3_studio_dark.png"
    width, height = csf.SHOWCASE_SPEC[name]

    # Minimal valid PNG header: signature + IHDR with the documented size.
    header = b"\x89PNG\r\n\x1a\n" + b"\x00\x00\x00\rIHDR"
    header += width.to_bytes(4, "big") + height.to_bytes(4, "big")
    (rendered / name).write_bytes(header + b"rendered-bytes")
    (committed / name).write_bytes(header + b"different-bytes")

    rows = csf.compare(rendered, committed)
    row = next(r for r in rows if r["file"] == name)
    assert row["verdict"] == "drift"
    assert row["rendered_sha256"] != row["committed_sha256"]


def test_compare_reports_missing_committed_file(tmp_path):
    rendered = tmp_path / "rendered"
    committed = tmp_path / "committed"
    rendered.mkdir()
    committed.mkdir()
    name = "privateshot_v3_studio_dark.png"
    width, height = csf.SHOWCASE_SPEC[name]
    header = b"\x89PNG\r\n\x1a\n" + b"\x00\x00\x00\rIHDR"
    header += width.to_bytes(4, "big") + height.to_bytes(4, "big")
    (rendered / name).write_bytes(header + b"bytes")

    rows = csf.compare(rendered, committed)
    row = next(r for r in rows if r["file"] == name)
    assert row["verdict"] == "missing-committed"


@pytest.mark.skipif(_binary() is None, reason="PrivateShot.exe not built")
def test_shipped_binary_renders_the_showcase_in_the_documented_size(tmp_path):
    """The renderer must still produce all four PNGs at the documented size."""
    exe = _binary()
    assert exe is not None
    ok, message = csf.render_showcase(exe, tmp_path)
    assert ok, message
    for name, expected in csf.SHOWCASE_SPEC.items():
        rendered = tmp_path / name
        assert rendered.is_file(), f"renderer did not produce {name}"
        assert csf.png_size(rendered) == expected


def test_showcase_gate_reports_the_missing_binary(tmp_path):
    rc = csf.main(["--root", str(tmp_path), "--exe", str(tmp_path / "nope.exe")])
    assert rc == 2, "a missing binary must be reported as an error, not as a pass"
