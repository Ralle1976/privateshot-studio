"""Test-wide freshness guard for the native benchmark binary.

Wave-11 handover finding: the native tests skip only when build/bench/bench_eval.exe
is MISSING, not when it is STALE - 14 tests failed cryptically across five modules
until the builder ran again. This guard fails LOUDLY instead of testing yesterday's
engine: every test module that runs the binary gets a session fixture that fails
with the exact rebuild command when the binary is older than any source the builder
compiles. The staleness rule is the builder's own (build_bench._stale over the
builder's own source list), so there is no second staleness dialect. A missing
binary stays a skip: nodes without an MSVC toolchain keep working. CI is unaffected
- the workflow builds the binary just before pytest, so the guard is a no-op there.
No auto-rebuild: test runs stay deterministic and never compile. The parity test
(tests/test_bench_freshness_guard.py) pins the module list against reality.
"""
from __future__ import annotations

import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parent
BENCH_EXE = ROOT / "build" / "bench" / "bench_eval.exe"

BENCH_TESTMODULES = frozenset({
    "tests/test_bench_jobs.py",
    "tests/test_native_card_glue.py",
    "tests/test_native_fixes.py",
    "tests/test_native_ip_address.py",
    "tests/test_native_label_split.py",
    "tests/test_native_label_value.py",
})


def stale_quellen(exe: Path, root: Path) -> list[Path]:
    """Which sources are newer than the binary - by the builder's own rule.

    Same sources, same _stale predicate the builder checks per object, so the
    link is stale exactly when the builder would have rebuilt something.
    """
    pfad = str(root / "benchmarks")
    if pfad not in sys.path:
        sys.path.insert(0, pfad)
    from build_bench import ENGINE_MODULES, RESOURCE, _stale

    native = root / "src" / "native"
    quellen = [native / src for src, _obj in ENGINE_MODULES]
    quellen.append(native / RESOURCE[0])
    quellen.append(root / "benchmarks" / "bench_eval.cpp")
    return [q for q in quellen if q.is_file() and _stale(exe, q)]


def stale_fehler(exe: Path, root: Path) -> str | None:
    """None when the binary is fresh or absent; the remedy message when stale."""
    if not exe.is_file():
        return None
    stale = stale_quellen(exe, root)
    if not stale:
        return None
    return (
        "bench_eval.exe ist aelter als seine Native-Quellen ("
        + ", ".join(q.relative_to(root).as_posix() for q in stale)
        + "). Erst `python benchmarks/build_bench.py` ausfuehren, dann die Tests erneut "
        "- genau das war die kryptische 14-Test-Fail-Kaskade aus Wave 11."
    )


@pytest.fixture(scope="session")
def frischer_bench_eval():
    """Loud fail on a stale binary, skip without one - never test yesterday's engine."""
    exe = BENCH_EXE
    if not exe.is_file():
        pytest.skip("bench_eval.exe fehlt - Knoten ohne MSVC-Toolchain (Skip wie bisher)")
    meldung = stale_fehler(exe, ROOT)
    if meldung:
        pytest.fail(meldung)
    return exe


def pytest_collection_modifyitems(config, items):
    """Inject the freshness fixture into the modules that run the binary."""
    for item in items:
        try:
            rel = item.path.relative_to(ROOT).as_posix()
        except ValueError:
            continue
        if rel in BENCH_TESTMODULES:
            item.add_marker(pytest.mark.usefixtures("frischer_bench_eval"))
