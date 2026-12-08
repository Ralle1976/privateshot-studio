"""Freshness guard for the native binaries the tests run.

Wave-11 handover finding: the native tests skip only when build/bench/bench_eval.exe
is MISSING, not when it is STALE - 14 tests failed cryptically across five modules
until the builder ran again. This guard fails LOUDLY instead of testing yesterday's
engine: every test module that names one of the build binaries gets a session
fixture that fails with the exact rebuild command. The rule is the builders' own
(benchmarks/binary_freshness.py), so there is no second staleness dialect. A
missing binary stays a skip: nodes without an MSVC toolchain keep working. CI is
unaffected - the workflow builds just before pytest. No auto-rebuild: test runs
stay deterministic and never compile.

The modules are found by what they name, not by a hand-kept list, and the wiring
is not read but run: tests/test_binary_freshness.py drives this conftest through a
real nested pytest. (The first guard injected `usefixtures` during collection,
which pytest ignores - it read correct and did nothing.) Naming over-approximates
on purpose: a module that only mentions a binary (a docstring, a path in a stub)
is guarded too and fails once, with the remedy in the message. A missed module
would test yesterday's engine.
"""
from __future__ import annotations

import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent / "benchmarks"))

from binary_freshness import APP_EXE, BAUM_KOPIEN, BENCH_EXE, SETUP_EXE, stale_meldung

ROOT = Path(__file__).resolve().parent
# (binary, fixture): a module gets a binary's guard when it names the binary or
# names a module that does - the shared spawn helpers count, a list cannot be forgotten.
BINARIES = ((BENCH_EXE, "frischer_bench_eval"), (APP_EXE, "frische_app_exe"), (SETUP_EXE, "frisches_setup"))
# The guard's and the spawn helper's own tests run on tmp layouts with stub
# binaries; a stale real binary must not stop them.
GUARD_TESTS = ("test_binary_freshness", "test_binary_spawn")


def bewachte_module(items) -> dict[Path, set[str]]:
    """Module path -> the freshness fixtures its text calls for."""
    texte = {item.path: item.path.read_text(encoding="utf-8") for item in items if isinstance(item, pytest.Function)}
    texte = {pfad: text for pfad, text in texte.items() if pfad.stem not in GUARD_TESTS}
    bewacht = {pfad: {fixture for exe, fixture in BINARIES if exe.name in text} for pfad, text in texte.items()}
    # A module naming a guarded one (a shared spawn helper) shares its guard, whichever order collection has.
    while True:
        wuchs = False
        for pfad, text in texte.items():
            geerbt = {fixture for other, fixtures in bewacht.items() if other.stem in text for fixture in fixtures}
            if not geerbt <= bewacht[pfad]:
                bewacht[pfad] |= geerbt
                wuchs = True
        if not wuchs:
            return bewacht


@pytest.fixture(scope="session")
def frischer_bench_eval():
    """Loud fail on a stale benchmark binary - never test yesterday's engine."""
    return _verlange_frisch(BENCH_EXE)


@pytest.fixture(scope="session")
def frische_app_exe():
    """Loud fail on a stale PrivateShot.exe - never test yesterday's app."""
    return _verlange_frisch(APP_EXE)


@pytest.fixture(scope="session")
def frisches_setup():
    """Loud fail on a stale PrivateShot-Setup.exe."""
    return _verlange_frisch(SETUP_EXE)


def _verlange_frisch(exe: Path) -> Path:
    """Fail loudly on a stale binary, in build/ or as the copy in the repo root.

    Without a copy nothing happens here: the modules skip themselves.
    """
    for kopie in BAUM_KOPIEN[exe.name]:
        meldung = stale_meldung(ROOT / kopie, ROOT)
        if meldung:
            pytest.fail(f"{meldung} Ohne MSVC-Toolchain: `{kopie.as_posix()}` entfernen, dann "
                        "ueberspringen die Module wie bisher.")
    return ROOT / exe


def pytest_collection_modifyitems(config, items):
    """Attach the freshness fixtures to the modules that run a build binary."""
    bewacht = bewachte_module(items)
    for item in items:
        for fixture in bewacht.get(item.path, ()):
            item.fixturenames.append(fixture)
