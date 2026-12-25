"""End-to-end CLI workflow tests for PrivateShot.exe and PrivateShot-Setup.exe.

Covers:
- #47: --bench and --dev-diag fail non-zero with stderr diagnostic on unwritable output JSON paths.
- #48: PrivateShot-Setup.exe handles --help/--version and rejects unknown switches or missing --install-dir operands.
- #49: PrivateShot.exe attaches to parent console when not redirected and preserves redirected stdout/stderr.
"""

from __future__ import annotations

import json
import subprocess
from pathlib import Path

import pytest
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
APP_EXE = ROOT / "build" / "PrivateShot.exe"
SETUP_EXE = ROOT / "build" / "PrivateShot-Setup.exe"


def _require_exe(path: Path) -> Path:
    if not path.is_file():
        pytest.skip(f"{path.name} not built on this host (run build_native.py first)")
    return path


def _make_sample_png(path: Path) -> Path:
    img = Image.new("RGB", (320, 120), (255, 255, 255))
    draw = ImageDraw.Draw(img)
    draw.text((20, 20), "Hello World", fill=(0, 0, 0))
    img.save(path)
    return path


def test_bench_and_devdiag_fail_nonzero_on_unwritable_output(tmp_path: Path) -> None:
    app = _require_exe(APP_EXE)
    sample_png = _make_sample_png(tmp_path / "sample.png")
    bad_out = tmp_path / "nonexistent_dir" / "out.json"

    for flag in ("--bench", "--dev-diag"):
        res = subprocess.run(
            [str(app), flag, str(sample_png), str(bad_out)],
            capture_output=True,
            text=True,
            errors="replace",
            timeout=60,
        )
        assert res.returncode != 0, f"{flag} unexpectedly exited 0 on unwritable path"
        assert "[FAIL]" in res.stderr, f"{flag} missing [FAIL] diagnostic on stderr: {res.stderr!r}"
        assert not bad_out.exists()


def test_bench_and_devdiag_write_valid_json_on_writable_output(tmp_path: Path) -> None:
    app = _require_exe(APP_EXE)
    sample_png = _make_sample_png(tmp_path / "sample.png")

    bench_out = tmp_path / "bench.json"
    res_bench = subprocess.run(
        [str(app), "--bench", str(sample_png), str(bench_out)],
        capture_output=True,
        text=True,
        errors="replace",
        timeout=60,
    )
    assert res_bench.returncode == 0, res_bench.stderr
    assert "regions" in json.loads(bench_out.read_text(encoding="utf-8"))

    diag_out = tmp_path / "diag.json"
    res_diag = subprocess.run(
        [str(app), "--dev-diag", str(sample_png), str(diag_out)],
        capture_output=True,
        text=True,
        errors="replace",
        timeout=60,
    )
    assert res_diag.returncode == 0, res_diag.stderr
    assert "token_count" in json.loads(diag_out.read_text(encoding="utf-8"))


@pytest.mark.parametrize("flag", ["--help", "-h", "/?"])
def test_setup_help_prints_usage_and_exits_zero(flag: str) -> None:
    setup = _require_exe(SETUP_EXE)
    res = subprocess.run(
        [str(setup), flag],
        capture_output=True,
        text=True,
        errors="replace",
        timeout=15,
    )
    assert res.returncode == 0, res.stderr
    assert "Usage: PrivateShot-Setup.exe" in res.stdout
    assert "--silent" in res.stdout


@pytest.mark.parametrize("flag", ["--version", "-v"])
def test_setup_version_prints_version_and_exits_zero(flag: str) -> None:
    setup = _require_exe(SETUP_EXE)
    res = subprocess.run(
        [str(setup), flag],
        capture_output=True,
        text=True,
        errors="replace",
        timeout=15,
    )
    assert res.returncode == 0, res.stderr
    assert "PrivateShot-Setup" in res.stdout


@pytest.mark.parametrize(
    "args",
    [
        ["--unknown-switch"],
        ["--install-dir"],
        ["--install-dir", "--silent"],
        ["--install-dir", ""],
    ],
)
def test_setup_rejects_unknown_switches_and_missing_operands(args: list[str]) -> None:
    setup = _require_exe(SETUP_EXE)
    res = subprocess.run(
        [str(setup), *args],
        capture_output=True,
        text=True,
        errors="replace",
        timeout=15,
    )
    assert res.returncode != 0, f"Setup unexpectedly exited 0 for {args}"
    assert "[ERROR]" in res.stderr
    assert "Usage: PrivateShot-Setup.exe" in res.stderr


def test_app_cli_preserves_redirected_stdout_and_has_attachconsole() -> None:
    main_src = (ROOT / "src" / "native" / "main_win32.cpp").read_text(encoding="utf-8")
    assert "AttachConsole(ATTACH_PARENT_PROCESS)" in main_src
    assert "GetFileType(GetStdHandle(STD_OUTPUT_HANDLE))" in main_src
    assert "FreeConsole()" not in main_src

    app = _require_exe(APP_EXE)
    res = subprocess.run(
        [str(app), "--inspect-resources"],
        capture_output=True,
        text=True,
        errors="replace",
        timeout=30,
    )
    assert res.returncode == 0, res.stderr
    payload = json.loads(res.stdout)
    assert payload["initialized"] is True
