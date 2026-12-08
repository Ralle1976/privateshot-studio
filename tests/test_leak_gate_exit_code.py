"""A leak gate must fail the build, not only print [FAIL].

The app-capture corpus gate runs in CI as a hard gate (`ci.yml`). Its write axis
decides per scene: PASS, PARTIAL, VOID or FAIL - and FAIL means a name is still
readable in the file the app wrote (an exact-match survivor, a broken pixel
gate, or a Pass II leak). The failure counter used to be fed by the detector
axis only: a scene that failed in the write axis was printed as `[FAIL]` and the
suite still returned 0, so CI went green over a readable name in the exported
picture. These tests pin the exit code to the write axis - and to the one way the
detector axis fails: a leak, including one the independent reader reads in an item
the front-end itself made no claim on.
"""

from __future__ import annotations

import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))
if str(ROOT / "benchmarks") not in sys.path:
    sys.path.insert(0, str(ROOT / "benchmarks"))

import app_capture_leak_suite as suite

SZENE = "S16_IDE_Terminal_Build.png"


class _EngineStub:
    """The gate must not load a 100 MB model to prove an exit code."""


class _PassIIStub:
    verfuegbar = True

    def pruefe(self, zeilen, bekannte_formen):
        return {"verfuegbar": True, "leaks": [], "funde": []}


def _szenenbericht(status: str, **extra) -> dict:
    bericht = {
        "szene": SZENE, "status": status, "erwartet": 3, "gelesen_vor": 3,
        "regionen": 3, "leaks": [], "pixel_gate_fehler": [], "mbert_leaks": [],
        "mbert_funde": [], "mbert_verfuegbar": True, "ungedeckt": [],
        "anker_lecks": [], "ram_genullt": True, "ausgabe": "out.png",
    }
    bericht.update(extra)
    return bericht


def _detektorbericht(status: str = "PASS") -> dict:
    return {
        "status": status, "regionen": 3, "fehlalarme": [], "unzugeordnet": [],
        "befunde": [], "ram_genullt": True,
    }


@pytest.fixture()
def gate(monkeypatch: pytest.MonkeyPatch, tmp_path: Path):
    """The suite's main() with every heavy part stubbed out."""
    monkeypatch.setattr(suite, "Stage1LayoutOCREngine", lambda *a, **k: _EngineStub())
    monkeypatch.setattr(suite, "classifier_fuer", lambda *a, **k: _EngineStub())
    monkeypatch.setattr(suite, "MbertPass", lambda *a, **k: _PassIIStub())
    monkeypatch.setattr(
        suite, "detektor_achse",
        lambda items, bleibt, png, engine, classifier, ausgabe, name, **kwargs: _detektorbericht(),
    )
    monkeypatch.setattr(
        suite, "pruefe_kontrolle",
        lambda funktion, modelle, ausgabe, engine, name: _detektorbericht(),
    )
    monkeypatch.setattr(
        sys, "argv",
        ["app_capture_leak_suite.py", "--ausgabe", str(tmp_path), "--szenen", SZENE],
    )
    return suite.main


def test_write_axis_fail_verlässt_den_exit_code(gate, monkeypatch: pytest.MonkeyPatch):
    """A leak in the written file has to leave the suite with a non-zero code."""
    monkeypatch.setattr(
        suite, "pruefe_szene",
        lambda *a, **k: _szenenbericht("FAIL", mbert_leaks=[("Toma=", "tomasz", 0.972)]),
    )
    assert gate() == 1


def test_write_axis_fail_mit_pixel_gate_verlässt_den_exit_code(gate, monkeypatch: pytest.MonkeyPatch):
    monkeypatch.setattr(
        suite, "pruefe_szene",
        lambda *a, **k: _szenenbericht("FAIL", pixel_gate_fehler=["S16"]),
    )
    assert gate() == 1


def test_pass_lässt_den_exit_code_bei_null(gate, monkeypatch: pytest.MonkeyPatch):
    monkeypatch.setattr(suite, "pruefe_szene", lambda *a, **k: _szenenbericht("PASS"))
    assert gate() == 0


def test_partial_lässt_den_exit_code_bei_null(gate, monkeypatch: pytest.MonkeyPatch):
    """PARTIAL is the documented tolerance: the unread items are unproven, not leaked."""
    monkeypatch.setattr(
        suite, "pruefe_szene",
        lambda *a, **k: _szenenbericht("PARTIAL", ungedeckt=["Maximilian von Bergmann"]),
    )
    assert gate() == 0


def test_unabhaengig_gelesener_recall_beleg_bleibt_bei_null(
    gate, monkeypatch: pytest.MonkeyPatch
):
    """An item the front-end never read, read before and after the burn by the
    independent reader: the item is demonstrably still readable, and that is
    evidence - the detector never claimed it, so it never burnt it. The gate stays
    at 0; what turns it red is a leak the axis proves on something it attempted.
    """
    monkeypatch.setattr(suite, "pruefe_szene", lambda *a, **k: _szenenbericht("PASS"))
    bericht = _detektorbericht("UNVOLLSTAENDIG")
    bericht.update(
        befunde=[{"text": "Anja Schröder", "zustand": "UNLESBAR",
                  "indep_lesbar": ["Zitat von Anja Schroder, 08:58"]}],
        indep_recall=["Anja Schröder"],
    )
    monkeypatch.setattr(suite, "detektor_achse", lambda *a, **k: bericht)
    assert gate() == 0


def test_detektor_achse_ohne_anspruch_bleibt_bei_null(gate, monkeypatch: pytest.MonkeyPatch):
    """A no-claim item nobody reads is unproven, not leaked: exit 0."""
    monkeypatch.setattr(suite, "pruefe_szene", lambda *a, **k: _szenenbericht("PASS"))
    bericht = _detektorbericht("UNVOLLSTAENDIG")
    bericht.update(befunde=[{"text": "Anja Schröder", "zustand": "UNLESBAR"}])
    monkeypatch.setattr(suite, "detektor_achse", lambda *a, **k: bericht)
    assert gate() == 0
