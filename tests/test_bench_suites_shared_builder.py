"""The two self-building benchmark suites measure the one bench binary.

`deep_generalization_suite` and the 30-scene torture suite used to compile their
own copy of `bench_eval.cpp` and link it against `build/*.obj`. Those objects
belong to `build_native.py` and are not judged by `binary_freshness.py`, so a
stale `redaction_ops.obj` or `privateshot_inference.lib` was measured as today's
engine - the second build dialect wave 13 removed from the eleven spawn scripts.

The rule now: the shared `build/bench/bench_eval.exe`, rebuilt through
`benchmarks/build_bench.py` when the one staleness rule says it is stale or
absent, and started through the shared spawn helper.
"""
from __future__ import annotations

import re
import subprocess
import sys
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parent.parent
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from benchmarks import deep_generalization_suite as deep
from benchmarks import presentation_30_torture_suite as torture_suite
from benchmarks.torture import evaluate as torture

SHARED = Path("build") / "bench" / "bench_eval.exe"


def _code_only(path: Path) -> str:
    """The Python source without docstrings and comments - the reason may name what the code no longer does."""
    text = path.read_text(encoding="utf-8")
    text = re.sub(r'""".*?"""', "", text, flags=re.S)
    return re.sub(r"#[^\n]*", "", text)


def test_both_suites_measure_the_shared_bench_binary():
    assert deep.EXE == REPO_ROOT / SHARED
    assert torture.EXE == REPO_ROOT / SHARED


@pytest.mark.parametrize("modul", [deep, torture])
def test_no_suite_carries_its_own_compiler_call(modul):
    text = _code_only(Path(modul.__file__))
    for verboten in ("cl.exe", "link.exe", "find_toolchain", "privateshot_inference.lib", "redaction_ops.obj"):
        assert verboten not in text, (modul.__name__, verboten)


def test_both_spawn_through_the_shared_helper():
    for modul in (deep, torture_suite):
        text = _code_only(Path(modul.__file__))
        assert "starte(" in text, modul.__name__
        assert "subprocess.run([str(EXE)" not in text, modul.__name__


def test_a_missing_shared_binary_triggers_the_one_builder(tmp_path, monkeypatch):
    """The question is binary_freshness's, the build is build_bench.py's - no second dialect."""
    calls: list[list[str]] = []

    def fake_run(cmd, **_kwargs):
        calls.append([str(c) for c in cmd])
        return subprocess.CompletedProcess(cmd, 0)

    monkeypatch.setattr(subprocess, "run", fake_run)
    for modul in (deep, torture):
        exe = tmp_path / SHARED
        monkeypatch.setattr(modul, "ROOT", tmp_path)
        monkeypatch.setattr(modul, "EXE", exe)
        assert modul.engine_bereit() in (None, exe)
    assert len(calls) == 2, calls
    for cmd in calls:
        assert cmd[0] == sys.executable
        assert cmd[-1].endswith("build_bench.py"), cmd


def test_the_optional_deep_scan_column_is_no_traceback():
    """The d1-2B model is optional; a worker error must read as 'not measured', never as a crash.

    An empty frame is rejected before the model lookup, so the worker reports
    `{"ok": false, ...}` on every node - the same shape a missing model produces.
    """
    worker = REPO_ROOT / "src" / "pipeline" / "lfm_d1_deepscan.py"
    out, reason = deep.lfm_spalte(worker, b"")
    assert out is None
    assert reason, "the suite must say why the optional column did not run"
