"""The freshness guard must fail loudly on a stale binary - these tests pin it.

Wave-11 handover: native tests skipped only on a MISSING binary, not a STALE one,
so 14 tests failed cryptically until the builder ran. The guard fails with the
builder's own staleness rule instead, and never rebuilds by itself - a test run
stays deterministic and never compiles. The parity test keeps the injected module
list honest against reality.
"""
from __future__ import annotations

import os
import sys
import time
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO_ROOT))
sys.path.insert(0, str(REPO_ROOT / "benchmarks"))

from build_bench import ENGINE_MODULES, RESOURCE

import conftest

_ALT = time.time() - 10000


def _szenario_wurzel(tmp_path: Path) -> Path:
    """A tmp repo root with the builder's exact source layout and the newest binary.

    The exe is written LAST, so with fresh timestamps it is never stale - the
    stale scenarios age it explicitly below.
    """
    native = tmp_path / "src" / "native"
    bench = tmp_path / "benchmarks"
    native.mkdir(parents=True)
    bench.mkdir(parents=True)
    for name in [src for src, _obj in ENGINE_MODULES] + [RESOURCE[0]]:
        (native / name).write_text("int main(void) { return 0; }\n", encoding="utf-8")
    (bench / "bench_eval.cpp").write_text("int main(void) { return 0; }\n", encoding="utf-8")
    exe = tmp_path / "build" / "bench" / "bench_eval.exe"
    exe.parent.mkdir(parents=True)
    exe.write_bytes(b"MZ")
    return exe


def test_stale_quellen_nennt_neue_quellen(tmp_path):
    exe = _szenario_wurzel(tmp_path)
    os.utime(exe, (_ALT, _ALT))
    stale = conftest.stale_quellen(exe, tmp_path)
    assert stale, "alle Quellen sind frisch getippt, der Binary aber alt"
    assert "bench_eval.cpp" in {p.name for p in stale}


def test_frische_binary_listet_nichts(tmp_path):
    exe = _szenario_wurzel(tmp_path)
    assert conftest.stale_quellen(exe, tmp_path) == []


def test_fehlermeldung_enthaelt_remedy(tmp_path):
    exe = _szenario_wurzel(tmp_path)
    os.utime(exe, (_ALT, _ALT))
    meldung = conftest.stale_fehler(exe, tmp_path)
    assert meldung and "python benchmarks/build_bench.py" in meldung
    assert "bench_eval.cpp" in meldung


def test_fehlende_binary_ist_kein_fehler():
    assert conftest.stale_fehler(REPO_ROOT / "build" / "bench" / "fehlt.exe", REPO_ROOT) is None


def test_modulliste_paritaet_mit_wirklichkeit():
    """Every module that touches the binary must get the freshness fixture."""
    erkannt = {
        p.relative_to(REPO_ROOT).as_posix()
        for p in (REPO_ROOT / "tests").glob("*.py")
        if "bench_eval" in p.read_text(encoding="utf-8") and p.name != Path(__file__).name
    }
    assert erkannt == set(conftest.BENCH_TESTMODULES)


def test_kein_auto_rebuild():
    """The guard diagnoses, it never compiles: no subprocess, no builder call."""
    text = Path(conftest.__file__).read_text(encoding="utf-8")
    assert "subprocess" not in text
    assert ".main(" not in text
