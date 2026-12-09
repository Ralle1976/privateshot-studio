"""The gates' exit codes: a verdict is 1, a measurement that did not happen is 2.

The app-capture gates and the blind spot suite share one convention (wave 12):
0 is clean, 1 is a finding, 2 is a run that measured nothing - a stale binary,
a binary that is not there, a scene that does not exist. These tests drive each
gate's real main() over the throwaway tree of the freshness tests.
"""
from __future__ import annotations

import sys
from pathlib import Path

import pytest

REPO = Path(__file__).resolve().parents[1]
if str(REPO / "benchmarks") not in sys.path:
    sys.path.insert(0, str(REPO / "benchmarks"))

import binary_freshness as frische

from tests.test_binary_freshness import NATIVE, _alt, _gebaut


def _gates():
    """The gate modules, imported the way the release check imports them."""
    if str(REPO / "scripts") not in sys.path:
        sys.path.insert(0, str(REPO / "scripts"))
    import app_capture_native_benchmark
    import check_showcase_freshness
    import leak_check_suite
    import shared_blindspot_suite

    return app_capture_native_benchmark, check_showcase_freshness, leak_check_suite, shared_blindspot_suite


def _gate_laeufe(exe: Path, wurzel: Path, monkeypatch: pytest.MonkeyPatch) -> dict[str, int]:
    """Each gate's main() over `exe`: gate -> exit code.

    A refusal used to be main()'s `return 2`; over the one spawn helper it is a
    SystemExit(2). Both reach the shell as the same process exit, so the helper
    reads either route as the gate's exit code.
    """
    app_capture_native_benchmark, check_showcase_freshness, leak_check_suite, shared_blindspot_suite = _gates()

    def mit_argv(argv: list[str], main) -> int:
        monkeypatch.setattr(sys, "argv", argv)
        try:
            return main()
        except SystemExit as abbruch:
            return int(abbruch.code)

    for modul in (app_capture_native_benchmark, leak_check_suite, shared_blindspot_suite):
        monkeypatch.setattr(modul, "ROOT", wurzel)
    return {
        "app_capture_native_benchmark": mit_argv(
            ["x", "--exe", str(exe), "--ausgabe", str(wurzel / "out")], app_capture_native_benchmark.main),
        "check_showcase_freshness": check_showcase_freshness.main(["--root", str(wurzel), "--exe", str(exe)]),
        "leak_check_suite": mit_argv(["x", "--exe", str(exe)], leak_check_suite.main),
        "shared_blindspot_suite": mit_argv(["x", "--exe", str(exe)], shared_blindspot_suite.main),
    }


def test_a_stale_binary_is_a_measurement_error(tmp_path, monkeypatch, capsys):
    """A gate over yesterday's binary is a measurement error (exit 2), never a verdict."""
    wurzel = _gebaut(tmp_path)
    _alt(wurzel / NATIVE / "main_win32.cpp", 50)
    codes = _gate_laeufe(wurzel / frische.APP_EXE, wurzel, monkeypatch)
    assert set(codes.values()) == {2}, codes
    assert capsys.readouterr().out.count("[MESSFEHLER]") == 4


def test_a_missing_binary_is_a_measurement_error(tmp_path, monkeypatch, capsys):
    """Exit 1 is a verdict. Without a binary nothing was measured.

    The "not found" exit of the native benchmark and the leak gate used to be 1 -
    the code of a leak. The refusal names the binary and the remedy, not the
    machine: the absolute build path used to ride along in the [MESSFEHLER] line,
    and a refused gate's output is exactly the kind of log that gets pasted
    somewhere public.
    """
    wurzel = _gebaut(tmp_path)
    (wurzel / frische.APP_EXE).unlink()
    codes = _gate_laeufe(wurzel / frische.APP_EXE, wurzel, monkeypatch)
    out = capsys.readouterr().out
    assert set(codes.values()) == {2}, codes
    assert out.count("[MESSFEHLER]") == 4
    assert str(wurzel) not in out


def test_an_unknown_scene_is_no_verdict(tmp_path, monkeypatch, capsys):
    """The native benchmark used to end an unknown scene name on SystemExit(text): code 1."""
    exe = tmp_path / "fremd.exe"
    exe.write_bytes(b"MZ")
    native_benchmark, *_ = _gates()
    monkeypatch.setattr(sys, "argv", ["x", "--exe", str(exe), "--ausgabe", str(tmp_path / "out"),
                                      "--szenen", "gibt_es_nicht"])
    assert native_benchmark.main() == 2
    assert "[MESSFEHLER] unbekannte Szene: gibt_es_nicht" in capsys.readouterr().out


def test_an_exe_without_a_path_is_a_measurement_error(monkeypatch, capsys):
    """`--exe` as the last word used to end the leak gate on an IndexError traceback.

    The raw `sys.argv` parse read `argv[index + 1]` before any judgment; over the
    spawn helper the same slip is the canonical measurement error, exit 2.
    """
    import leak_check_suite

    monkeypatch.setattr(sys, "argv", ["x", "--exe"])
    with pytest.raises(SystemExit) as abbruch:
        leak_check_suite.main()
    assert abbruch.value.code == 2
    assert "[MESSFEHLER] --exe ohne Pfad. Aufruf: --exe <pfad zum Binary>." in capsys.readouterr().out
