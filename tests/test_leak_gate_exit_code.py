"""A leak gate must fail the build, not only print [FAIL].

The app-capture corpus gate runs in CI as a hard gate (`ci.yml`). Its write axis
decides per scene: PASS, PARTIAL, VOID or FAIL - and FAIL means a name is still
readable in the file the app wrote (an exact-match survivor, a broken pixel
gate, or a Pass II leak). The failure counter used to be fed by the detector
axis only: a scene that failed in the write axis was printed as `[FAIL]` and the
suite still returned 0, so CI went green over a readable name in the exported
picture. These tests pin the exit code to the write axis - and to the one way the
detector axis fails: a leak, including one the independent reader reads in an item
the front-end itself made no claim on. They also pin the gate's fixed-start
receipt (wave 11): a reading the detector axis cannot reproduce from the same
bytes is a measurement error, and the suite leaves with exit 2 instead of
quoting scene numbers.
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
        # The receipt every real axis report carries; the receipt tests below
        # override it explicitly.
        "render_sha": "abc", "lesung_signatur": [("Token", 1, 2, 3, 4, 0)],
    }
    bericht.update(extra)
    return bericht


def _detektorbericht(status: str = "PASS") -> dict:
    return {
        "status": status, "regionen": 3, "fehlalarme": [], "unzugeordnet": [],
        "befunde": [], "ram_genullt": True,
        "render_sha": "abc", "lesung_signatur": [("Token", 1, 2, 3, 4, 0)],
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


def test_detektor_leck_verlässt_den_exit_code(gate, monkeypatch: pytest.MonkeyPatch):
    """A rest the classifier's own regions left readable fails the run - unless the
    scene is one of the known open leaks."""
    monkeypatch.setattr(suite, "pruefe_szene", lambda *a, **k: _szenenbericht("PASS"))
    monkeypatch.setattr(suite, "detektor_achse", lambda *a, **k: _detektorbericht("FAIL"))
    assert gate() == 1


def test_offene_detektor_luecke_steht_im_bericht_nicht_im_exit_code(
    gate, monkeypatch: pytest.MonkeyPatch, tmp_path: Path, capsys
):
    """A scene in DETEKTOR_OFFEN is measured like every other and printed as OFFEN
    with its leaked lines: the leak stays in the output of every run, out of the
    exit code, and the PASS line names it."""
    szenen = sorted(suite.DETEKTOR_OFFEN)
    monkeypatch.setattr(sys, "argv",
                        ["app_capture_leak_suite.py", "--ausgabe", str(tmp_path), "--szenen", *szenen])
    monkeypatch.setattr(suite, "pruefe_szene", lambda name, *a, **k: _szenenbericht("PASS", szene=name))
    monkeypatch.setattr(suite, "detektor_achse", lambda *a, **k: _detektorbericht("FAIL"))
    assert gate() == 0
    out = capsys.readouterr().out
    for name in szenen:
        assert f"[{suite.OFFEN}] {name}" in out
    assert "bekannte offene Detektor-Luecke, nicht im Exit-Code" in out
    assert "[FAIL]" not in out
    assert f"- ausser in {', '.join(szenen)}" in out


def test_bestaende_der_detektor_eine_offene_szene_stehen_ihre_zeilen_es_im_bericht(
    gate, monkeypatch: pytest.MonkeyPatch, tmp_path: Path, capsys
):
    """The excuse must not outlive the leak: once the detector passes the scene,
    the output says the entry has to go."""
    szene = sorted(suite.DETEKTOR_OFFEN)[0]
    # "-" is no special value to the suite: it would make a folder of that name in the cwd.
    monkeypatch.setattr(sys, "argv",
                        ["app_capture_leak_suite.py", "--ausgabe", str(tmp_path), "--szenen", szene])
    monkeypatch.setattr(suite, "pruefe_szene", lambda name, *a, **k: _szenenbericht("PASS", szene=name))
    monkeypatch.setattr(suite, "detektor_achse", lambda *a, **k: _detektorbericht())
    assert gate() == 0
    assert f"{szene} steht in DETEKTOR_OFFEN, der Detektor besteht sie aber jetzt - Eintrag entfernen" in capsys.readouterr().out


# ---------------------------------------------------------------- fixed-start receipt

def test_lesungsabweichung_zwischen_achsen_ist_messfehler(gate, monkeypatch: pytest.MonkeyPatch):
    """The gate's fixed start: the detector axis's re-read of the same bytes must
    match the write axis's reading, token by token. A deviation means the reading
    depends on the run's sequence position - the wave-10 finding (39 vs. 40 tokens
    for the same picture). The suite reports a measurement error with exit 2 and
    quotes no scene numbers."""
    monkeypatch.setattr(suite, "pruefe_szene", lambda *a, **k: _szenenbericht(
        "PASS", render_sha="abc", lesung_signatur=[("Token", 1, 2, 3, 4, 0)]))
    bericht = _detektorbericht()
    bericht.update(render_sha="abc", lesung_signatur=[("Token", 1, 2, 3, 5, 0)])
    monkeypatch.setattr(suite, "detektor_achse", lambda *a, **k: bericht)
    assert gate() == 2


def test_render_abweichung_zwischen_achsen_ist_messfehler(gate, monkeypatch: pytest.MonkeyPatch):
    """A renderer that does not reproduce its pixels cannot hide behind equal
    readings: the render hash is part of the receipt, and its deviation is exit 2."""
    monkeypatch.setattr(suite, "pruefe_szene", lambda *a, **k: _szenenbericht(
        "PASS", render_sha="abc", lesung_signatur=[("Token", 1, 2, 3, 4, 0)]))
    bericht = _detektorbericht()
    bericht.update(render_sha="fff", lesung_signatur=[("Token", 1, 2, 3, 4, 0)])
    monkeypatch.setattr(suite, "detektor_achse", lambda *a, **k: bericht)
    assert gate() == 2


def test_fehlendes_receipt_ist_messfehler(gate, monkeypatch: pytest.MonkeyPatch):
    """A receipt half missing is not a silent skip: the gate never quotes a number
    it cannot cross-check between the axes. A report without the receipt fields
    is a measurement error with exit 2, whatever its verdict says."""
    monkeypatch.setattr(suite, "pruefe_szene", lambda *a, **k: _szenenbericht("PASS"))
    bericht = _detektorbericht()
    for feld in ("render_sha", "lesung_signatur"):
        bericht.pop(feld)
    monkeypatch.setattr(suite, "detektor_achse", lambda *a, **k: bericht)
    assert gate() == 2


def test_gleiche_lesung_beider_achsen_bleibt_bei_null(gate, monkeypatch: pytest.MonkeyPatch):
    """Identical receipt: the detector axis read the same bytes the same way - the
    scene numbers are quotable and the run keeps its verdict."""
    monkeypatch.setattr(suite, "pruefe_szene", lambda *a, **k: _szenenbericht(
        "PASS", render_sha="abc", lesung_signatur=[("Token", 1, 2, 3, 4, 0)]))
    bericht = _detektorbericht()
    bericht.update(render_sha="abc", lesung_signatur=[("Token", 1, 2, 3, 4, 0)])
    monkeypatch.setattr(suite, "detektor_achse", lambda *a, **k: bericht)
    assert gate() == 0
