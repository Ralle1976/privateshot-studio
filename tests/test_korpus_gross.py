"""Issue #5, second corpus expansion (S26..S28): personal data set in large type.

A slide, a video call and a spreadsheet at 200 % zoom set their names, mailboxes and
numbers at 26 to 66 px. These tests hold the three scenes to what S16..S25 have to
meet - invented inventory, write axis, detector axis - and pin what was measured on
them. The registry is pinned over every scene in `test_app_capture_leak_suite.py`,
and the export through `RenderFinalStudioExport` in `test_studio_export_echt.py`.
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
from app_capture_detector_axis import classifier_fuer, detektor_achse
from app_capture_gatentechnik import LECK
from app_capture_schreib_achse import pruefe_szene
from independent_ocr import IndependentOcr, require_indep_ocr

from benchmarks.testkorpus import apps_leak_gross
from benchmarks.testkorpus.daten import ANNA, MAX, PERSONEN, TOMASZ, Erwartungen, gruppen
from benchmarks.testkorpus.gdi import WINDOWS_RENDERING
from src.pipeline.ocr_engine import Stage1LayoutOCREngine

MODELS = ROOT / "models"

# Scene file name: the drawing function, and how many expected items it registers.
SZENEN = {
    "S26_Praesentation_Folie.png": (apps_leak_gross.s26_praesentation_folie, 4),
    "S27_Videokonferenz.png": (apps_leak_gross.s27_videokonferenz, 8),
    "S28_Tabelle_gezoomt.png": (apps_leak_gross.s28_tabelle_gezoomt, 24),
}
# The one form each field of the shared invented inventory is printed in.
FORMEN = {form for p in PERSONEN
          for form in (p.name, p.mail, p.tel, p.strasse, f"{p.plz} {p.ort}", gruppen(p.iban), p.geb, p.steuer)}

# What the detector leaves of each scene. The front-end reads large type in pieces and
# never claims a name, a mailbox or a phone number set big; on the zoomed table it
# burns three cells in part only, and the rest of those stays readable.
BEKANNT = {
    "S26_Praesentation_Folie.png": [],
    "S27_Videokonferenz.png": [],
    "S28_Tabelle_gezoomt.png": ["23456 Beispielrode", "54321 Beispielburg", "Schulberg 15"],
}
# What the independent reader still reads of the written file over items the detector
# never claimed: the recall evidence that the miss is real.
RECALL = {
    "S26_Praesentation_Folie.png": [MAX.name, MAX.mail, MAX.tel],
    "S27_Videokonferenz.png": [ANNA.name, TOMASZ.name],
}


class _PassZweiLeer:
    """Pass II stub like the S16..S25 gate tests: available and empty."""

    verfuegbar = True

    def pruefe(self, zeilen, bekannte_formen):
        return {"verfuegbar": True, "leaks": [], "funde": []}


@pytest.fixture(scope="module")
def engine() -> Stage1LayoutOCREngine:
    """Single-threaded like the suite: only from that start are its scene numbers quotable."""
    return Stage1LayoutOCREngine(MODELS, intra_op_threads=1)


def _unabhaengig() -> IndependentOcr | None:
    """The independent reader, None where none is installed and none is required."""
    leser = IndependentOcr()
    if leser.verfuegbar:
        return leser
    if require_indep_ocr():
        pytest.fail("PRIVATESHOT_REQUIRE_INDEP_OCR=1, aber der unabhaengige Leser fehlt")
    return None


@pytest.mark.parametrize("name", sorted(SZENEN))
def test_szene_druckt_nur_erfundene_werte(name: str, tmp_path: Path):
    """Strictly synthetic: every value the scene prints is a field of the shared invented
    inventory, and no probe that has to stay readable carries one."""
    funktion, anzahl = SZENEN[name]
    erw = Erwartungen()
    funktion(erw, tmp_path, name)
    assert (tmp_path / name).is_file(), f"{name} wurde nicht gerendert"
    items = [str(e["text"]) for e in erw.dateien[name]]
    assert len(items) == anzahl, f"{name}: ERWARTET-Zahl gedriftet"
    assert set(items) <= FORMEN, sorted(set(items) - FORMEN)
    assert erw.bleibt_lesbar[name], f"{name}: Sonden fehlen (Fehlalarm-Messung)"
    for zeile in erw.bleibt_lesbar[name]:
        assert not any(form in str(zeile["text"]) for form in FORMEN), zeile


@pytest.mark.skipif(
    not WINDOWS_RENDERING,
    reason=(
        "Die Szene wird ausserhalb von Windows mit Ersatzschriften gezeichnet: "
        "was das Front-End dort nicht liest, brennt die Schreib-Achse nicht - "
        "die ehrliche Antwort, aber keine Windows-Messung."
    ),
)
@pytest.mark.parametrize("name", sorted(SZENEN))
def test_schreib_achse_brennt_ohne_leck(name: str, engine, tmp_path: Path):
    """Through the companion write path: no readable item survives the burn and no pixel
    rule breaks. What the front-end does not read whole stays unproven, never clean."""
    bericht = pruefe_szene(name, SZENEN[name][0], MODELS, tmp_path, engine,
                           mbert=_PassZweiLeer(), unabhaengig=_unabhaengig())
    assert bericht["status"] in ("PASS", "PARTIAL"), bericht
    assert bericht["gelesen_vor"] > 0, "Positivkontrolle leer: Frontend liest die Szene nicht"
    assert bericht["leaks"] == [], bericht
    assert bericht["pixel_gate_fehler"] == [], bericht
    assert bericht["ram_genullt"] is True
    if bericht["status"] == "PARTIAL":
        assert bericht["ungedeckt"], "PARTIAL ohne Liste ungelesener Items"
    assert (tmp_path / bericht["ausgabe"]).is_file()


@pytest.mark.skipif(
    not WINDOWS_RENDERING,
    reason=(
        "Die Szene wird ausserhalb von Windows mit Ersatzschriften gezeichnet: "
        "der Detektor-Achse fehlt dort die Treffer, die sie an den bekannten Rest "
        "halten soll - die ehrliche Antwort, aber keine Windows-Messung."
    ),
)
@pytest.mark.parametrize("name", sorted(SZENEN))
def test_detektor_achse_laesst_das_bekannte(name: str, engine, tmp_path: Path):
    """The real classifier over the scene: it leaves exactly the known rest and covers no
    probe; what the independent reader still reads of an unclaimed item is on record."""
    erw = Erwartungen()
    SZENEN[name][0](erw, tmp_path, name)
    leser = _unabhaengig()
    befund = detektor_achse(erw.dateien[name], erw.bleibt_lesbar[name], tmp_path / name, engine,
                            classifier_fuer(MODELS), tmp_path, name, unabhaengig=leser)
    lecks = sorted(b["text"] for b in befund["befunde"] if b["zustand"] == LECK)
    assert lecks == BEKANNT[name], befund
    assert befund["fehlalarme"] == [], befund
    assert befund["ram_genullt"] is True
    assert befund["status"] == ("FAIL" if BEKANNT[name] else "UNVOLLSTAENDIG"), befund
    if leser is not None and name in RECALL:
        assert befund["indep_recall"] == RECALL[name], befund


def test_offene_szene_ist_die_mit_bekanntem_leck():
    """The suite excuses a scene by name. A scene whose leak is gone has to leave the set."""
    assert {name for name, lecks in BEKANNT.items() if lecks} == suite.DETEKTOR_OFFEN
