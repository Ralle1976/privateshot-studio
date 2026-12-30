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


def test_cli_usage_documents_all_main_switches() -> None:
    """Every --test-* and CLI switch in wmain must appear in PrintCliUsage (#54)."""
    import re

    main_src = (ROOT / "src" / "native" / "main_win32.cpp").read_text(encoding="utf-8")
    cli_src = (ROOT / "src" / "native" / "win32_cli_devtools.h").read_text(encoding="utf-8")
    usage = cli_src.split("void PrintCliUsage(", 1)[1].split("\n}\n", 1)[0]

    wmain_switches = set(re.findall(r'wcscmp\(argv\[i\],\s*L"(--[a-z0-9-]+)"\)', main_src))
    assert "--test-session-limits" in wmain_switches
    assert "--test-settings" in wmain_switches
    assert "--yes" in wmain_switches
    missing = sorted(sw for sw in wmain_switches if sw not in usage)
    assert not missing, f"PrintCliUsage is missing CLI switches handled in wmain: {missing}"


def test_merge_knowledge_pack_yes_order_and_strict_args_source() -> None:
    """--yes works before or after --merge-knowledge-pack; standalone --yes and trailing unknowns exit 2 (#54)."""
    main_src = (ROOT / "src" / "native" / "main_win32.cpp").read_text(encoding="utf-8")
    wmain = main_src.split("int wmain(int argc, wchar_t** argv)", 1)[1]
    loop_part = wmain.split("if (cli_yes && cli_merge_pack.empty())", 1)[0]
    assert 'if (wcscmp(argv[i], L"--yes") == 0)' in loop_part
    assert 'if (wcscmp(argv[i], L"--merge-knowledge-pack") == 0)' in loop_part
    # --merge-knowledge-pack continues the loop so trailing unknown options are rejected.
    merge_arm = loop_part.split('L"--merge-knowledge-pack") == 0', 1)[1].split("if (wcscmp(argv[i],", 1)[0]
    assert "cli_merge_pack = argv[++i];" in merge_arm
    assert "continue;" in merge_arm
    assert "MergeKnowledgePackFile(" not in merge_arm
    # Standalone --yes and GUI combinations are rejected after the loop.
    post_loop = wmain.split("if (cli_yes && cli_merge_pack.empty())", 1)[1].split("HANDLE session_mutex", 1)[0]
    assert "[FAIL] --yes requires --merge-knowledge-pack" in post_loop
    assert "[FAIL] --merge-knowledge-pack cannot be combined with GUI options." in post_loop


def test_merge_knowledge_pack_refuses_switches_that_end_the_process() -> None:
    """--version and --test-settings end the process before the merge would run (#54)."""
    main_src = (ROOT / "src" / "native" / "main_win32.cpp").read_text(encoding="utf-8")
    cli_src = (ROOT / "src" / "native" / "win32_cli_devtools.h").read_text(encoding="utf-8")
    assert "bool CommandLineWantsMergePack(int argc, wchar_t** argv)" in cli_src

    wmain = main_src.split("int wmain(int argc, wchar_t** argv)", 1)[1]
    assert "const bool cli_wants_merge_pack = CommandLineWantsMergePack(argc, argv);" in wmain
    for other in ("--version", "--test-settings"):
        arm = wmain.split(f'if (wcscmp(argv[i], L"{other}") == 0)', 1)[1].split("if (wcscmp(argv[i],", 1)[0]
        assert "cli_wants_merge_pack" in arm, f"{other} does not look at the requested pack"
        assert "return 2;" in arm, f"{other} does not refuse the mix"


def test_merge_knowledge_pack_yes_order_and_unknown_trailing_runtime(tmp_path: Path) -> None:
    """Runtime verification of --yes order and unknown trailing switches when PrivateShot.exe is built (#54)."""
    app = _require_exe(APP_EXE)
    seed_pack = ROOT / "models" / "privateshot_seed_knowledge.json"
    assert seed_pack.is_file(), "the shipped seed pack is the pack this test merges"
    dst_db = tmp_path / "heur.json"
    env = dict(__import__("os").environ, PRIVATESHOT_HEURISTICS_PATH=str(dst_db))

    # --help includes wave-2 switches
    help_res = subprocess.run([str(app), "--help"], capture_output=True, text=True, errors="replace", timeout=30)
    assert help_res.returncode == 0
    assert "--test-session-limits" in help_res.stdout
    assert "--test-settings" in help_res.stdout

    # --yes before --merge-knowledge-pack works
    ok_res = subprocess.run(
        [str(app), "--yes", "--merge-knowledge-pack", str(seed_pack)],
        env=env,
        capture_output=True,
        text=True,
        errors="replace",
        timeout=60,
    )
    assert ok_res.returncode == 0, ok_res.stdout + ok_res.stderr
    assert json.loads(ok_res.stdout)["ok"] is True

    # Standalone --yes fails with exit 2
    lone_yes = subprocess.run([str(app), "--yes"], capture_output=True, text=True, errors="replace", timeout=30)
    assert lone_yes.returncode == 2
    assert "[FAIL]" in lone_yes.stderr

    # Trailing unknown option fails with exit 2
    bogus = subprocess.run(
        [str(app), "--merge-knowledge-pack", str(seed_pack), "--bogus"],
        env=env,
        capture_output=True,
        text=True,
        errors="replace",
        timeout=30,
    )
    assert bogus.returncode == 2
    assert "[FAIL]" in bogus.stderr

    # A switch that ends the process would drop the pack without a word: refused, in both orders.
    mix_db = tmp_path / "mix_heur.json"
    mix_env = dict(__import__("os").environ, PRIVATESHOT_HEURISTICS_PATH=str(mix_db))
    for other in ("--version", "--test-settings"):
        for args in (
            ["--merge-knowledge-pack", str(seed_pack), other],
            [other, "--merge-knowledge-pack", str(seed_pack)],
        ):
            mix = subprocess.run(
                [str(app), *args],
                env=mix_env,
                capture_output=True,
                text=True,
                errors="replace",
                timeout=30,
            )
            assert mix.returncode == 2, f"{args} merged instead of refusing: {mix.stdout}{mix.stderr}"
            assert "[FAIL]" in mix.stderr
            assert not mix_db.exists(), f"{args} wrote a learning profile"
