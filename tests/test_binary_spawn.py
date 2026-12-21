"""One spawn helper, proven by running it: the same rule the gates use, before the binary starts.

Wave 12 gave the gates one staleness rule and left eleven benchmark scripts
starting whatever lay in `build/`. This module pins the helper those scripts now
share (`benchmarks/binary_spawn.py`): a stale or absent tree binary is a
measurement error with exit 2 - never a finding, never a spawn - and a failed
run is the same error, not the exit code of a leak.

The wiring is not read, it is run: a throwaway repo with the real modules, their
`ROOT` and binary constant redirected into it, and no binary at all. Every suite
must refuse before it renders a scene (which would need Windows fonts), which is
why this test needs no MSVC, no Windows OCR and no model weights.
"""
from __future__ import annotations

import importlib
import os
import sys
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[1]
if str(REPO / "benchmarks") not in sys.path:
    sys.path.insert(0, str(REPO / "benchmarks"))

import binary_spawn as bsp

from tests.test_binary_freshness import NATIVE, _alt, _gebaut

BENCH = Path("build") / "bench" / "bench_eval.exe"
APP = Path("build") / "PrivateShot.exe"

# (script, the module whose ROOT and binary constant its main() reads, the attribute, the binary)
SUITES = [
    ("category_policy_suite", "phone_fixture_suite", "DEFAULT_EXE", BENCH),
    ("deepscan_trigger_suite", "phone_fixture_suite", "DEFAULT_EXE", BENCH),
    ("hash_hardening_suite", "phone_fixture_suite", "DEFAULT_EXE", BENCH),
    ("ip_address_suite", "phone_fixture_suite", "DEFAULT_EXE", BENCH),
    ("number_learning_suite", "number_learning_suite", "DEFAULT_EXE", BENCH),
    ("phone_fixture_suite", "phone_fixture_suite", "DEFAULT_EXE", BENCH),
    ("train_seed_knowledge", "train_seed_knowledge", "BENCH_EXE", BENCH),
    ("heldout_eval", "heldout_eval", "EXE", BENCH),
    ("lfm_number_deepscan_suite", "lfm_number_deepscan_suite", "DEFAULT_EXE", APP),
    ("lfm_background_suite", "lfm_number_deepscan_suite", "DEFAULT_EXE", APP),
    ("dev_50_entries_validation", "dev_50_entries_validation", "EXE", APP),
]


def _modul(name: str):
    return importlib.import_module(name)


def test_every_suite_refuses_a_missing_binary_with_the_measurement_code(tmp_path, monkeypatch, capsys):
    """No tree binary: each suite says so and leaves on 2, before it renders or loads a model."""
    wurzel = _gebaut(tmp_path)
    for suite, besitzer, konstante, binary in SUITES:
        (wurzel / binary).unlink(missing_ok=True)
        eigentuemer = _modul(besitzer)
        monkeypatch.setattr(eigentuemer, "ROOT", wurzel)
        monkeypatch.setattr(eigentuemer, konstante, wurzel / binary)

        with pytest.raises(SystemExit) as abbruch:
            _modul(suite).main()

        assert abbruch.value.code == 2, (suite, abbruch.value.code)
        meldung = capsys.readouterr().out
        assert "[MESSFEHLER]" in meldung, (suite, meldung)
        assert binary.name in meldung, (suite, meldung)
        # The refusal names the remedy, not the machine - these logs get pasted.
        assert str(wurzel) not in meldung, (suite, meldung)


def test_a_stale_binary_is_refused_before_anything_is_spawned(tmp_path, capsys):
    """A stale copy is refused here: spawning it would have raised OSError, not SystemExit."""
    wurzel = _gebaut(tmp_path)
    _alt(wurzel / NATIVE / "main_win32.cpp", 50)

    with pytest.raises(SystemExit) as abbruch:
        bsp.verlange_frisch(wurzel / APP, wurzel)

    assert abbruch.value.code == 2
    meldung = capsys.readouterr().out
    assert "src/native/main_win32.cpp" in meldung and "python build_native.py" in meldung
    assert str(wurzel) not in meldung


def test_a_missing_binary_names_the_remedy_and_no_local_path(tmp_path, capsys):
    wurzel = _gebaut(tmp_path)
    (wurzel / BENCH).unlink()

    with pytest.raises(SystemExit):
        bsp.verlange_frisch(wurzel / BENCH, wurzel)

    meldung = capsys.readouterr().out
    assert "python benchmarks/build_bench.py" in meldung and "nichts gemessen" in meldung
    assert str(wurzel) not in meldung


def test_the_exe_argument_without_a_value_is_a_measurement_error(tmp_path, capsys):
    wurzel = _gebaut(tmp_path)
    with pytest.raises(SystemExit) as abbruch:
        bsp.startpfad(wurzel / BENCH, ["--exe"], wurzel)
    assert abbruch.value.code == 2
    assert "--exe ohne Pfad" in capsys.readouterr().out


def test_the_exe_argument_wins_and_comes_back_resolved(tmp_path, monkeypatch):
    """A relative `--exe` is the latent cwd bug: `cwd=exe.parent` would look it up inside itself."""
    wurzel = _gebaut(tmp_path)
    monkeypatch.chdir(wurzel)
    assert bsp.startpfad(wurzel / APP, ["--exe", "build/PrivateShot.exe"], wurzel) == (wurzel / APP).resolve()


def test_a_foreign_binary_is_not_judged(tmp_path):
    """An A/B copy or a packaged build is the caller's deliberate choice."""
    wurzel = _gebaut(tmp_path)
    fremd = tmp_path / "alt" / "PrivateShot.exe"
    fremd.parent.mkdir()
    fremd.write_bytes(b"")
    _alt(fremd, 1000)
    assert bsp.pruefe(fremd, wurzel) is None


def _stub(pfad: Path, skript: str) -> Path:
    pfad.parent.mkdir(parents=True, exist_ok=True)
    if os.name == "nt":
        bat_pfad = pfad.with_suffix(".bat")
        bat = skript.replace("exit 3\n", "exit /b 3\n").replace("exit 4\n", "exit /b 4\n").replace("pwd > cwd.txt\n", "cd > cwd.txt\n")
        bat_pfad.write_text(bat, encoding="utf-8")
        return bat_pfad
    pfad.write_text("#!/bin/sh\n" + skript, encoding="utf-8")
    pfad.chmod(0o755)
    return pfad


def test_a_failed_run_ends_on_two_not_on_the_findings_code(tmp_path, capsys):
    """Exit 1 is a finding. A crashed run measured nothing, so it leaves with 2."""
    wurzel = _gebaut(tmp_path)
    stub = _stub(wurzel / APP, "echo 'boom' >&2\nexit 3\n")

    with pytest.raises(SystemExit) as abbruch:
        bsp.starte(stub, "--dev-diag", bei_fehler="--dev-diag", root=wurzel)

    assert abbruch.value.code == 2
    meldung = capsys.readouterr().out
    assert "[MESSFEHLER] --dev-diag (exit 3)" in meldung and "boom" in meldung


def test_a_crashed_engine_is_no_leak_in_the_two_privacy_gates(tmp_path, capsys):
    """The wave-12 open point: `--dev-diag` dying used to end the leak gate on 1 - the leak's code."""
    import app_capture_native_benchmark
    import leak_check_suite

    wurzel = _gebaut(tmp_path)
    stub = _stub(wurzel / APP, "exit /b 4\n")
    png = tmp_path / "szene.png"
    png.write_bytes(b"\x89PNG\r\n\x1a\n")

    for gate in (leak_check_suite, app_capture_native_benchmark):
        with pytest.raises(SystemExit) as abbruch:
            if gate is leak_check_suite:
                gate._redact_with_app(stub, png, tmp_path / "a.json", tmp_path / "b.png")
            else:
                gate.engine_durchlauf(stub, png, tmp_path / "a.json", tmp_path / "b.png")
        assert abbruch.value.code == 2, gate.__name__
        assert "[MESSFEHLER] --dev-diag" in capsys.readouterr().out


def test_the_child_runs_in_the_binaries_directory_however_the_path_was_spelled(tmp_path, monkeypatch):
    """The engine resolves its arguments and its DLL against its own directory; cwd is that directory."""
    wurzel = _gebaut(tmp_path)
    stub = _stub(wurzel / APP, "cd > cwd.txt\n")
    monkeypatch.chdir(wurzel)

    bsp.starte(stub, root=wurzel)

    assert (wurzel / "build" / "cwd.txt").read_text(encoding="utf-8").strip() == str((wurzel / "build").resolve())


def test_a_spawn_that_cannot_happen_is_a_measurement_error(tmp_path, capsys):
    """A foreign path that is simply not there dies on the spawn: that death used to
    be an uncaught FileNotFoundError - a traceback on the finding's code."""
    wurzel = _gebaut(tmp_path)
    fremd = tmp_path / "anderswo" / "fremd.exe"

    with pytest.raises(SystemExit) as abbruch:
        bsp.starte(fremd, "--dev-diag", bei_fehler="--dev-diag", root=wurzel)

    assert abbruch.value.code == 2
    meldung = capsys.readouterr().out
    assert "[MESSFEHLER] fremd.exe" in meldung and "nicht stattfand" in meldung


def test_no_suite_starts_a_binary_on_its_own_any_more():
    """The ripple's root cause was eleven copies of the same three lines. None may come back."""
    for suite, *_ in SUITES:
        text = (REPO / "benchmarks" / f"{suite}.py").read_text(encoding="utf-8")
        assert "subprocess" not in text, suite
