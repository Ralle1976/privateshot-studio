"""The Studio-export leak gate against the real binary.

No stub here: the models read the scene, the native export burns through the same
`RenderFinalStudioExport` the product runs, and the independent reader reads what was
written. The verdict rules are pinned on stubs in `test_studio_export_verdikt.py`;
this file holds what the whole chain really produces, and skips where the binary or
the models are not built.
"""

from __future__ import annotations

import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
for _pfad in (ROOT, ROOT / "benchmarks"):
    if str(_pfad) not in sys.path:
        sys.path.insert(0, str(_pfad))

import app_capture_leak_suite as suite
import studio_export_leak_gate as gate
from independent_ocr import IndependentOcr, require_indep_ocr
from testkorpus.daten import ANJA, KATHARINA

from src.pipeline.ocr_engine import Stage1LayoutOCREngine

ECHTE = "S21_Zugangsdialog.png"
FOLIE = "S26_Praesentation_Folie.png"
# The video call and the zoomed table. Both recognisers read the sharp s of large type
# as a capital B: no reader locates two streets of the table, no box is drawn over them,
# and their lines stay readable beside every box - unproven, never clean.
KONFERENZ = "S27_Videokonferenz.png"
ZOOM_TABELLE = "S28_Tabelle_gezoomt.png"


@pytest.fixture(scope="module")
def echte_kette():
    """The models and the independent reader for a run against the real binary, single-
    threaded like the gate: only from that start is a reading worth pinning."""
    if not (ROOT / gate.BENCH_EXE).is_file() or not (ROOT / "models").is_dir():
        pytest.skip(f"{gate.BENCH_EXE} not built, or no models")
    unabhaengig = IndependentOcr()
    if not unabhaengig.verfuegbar:
        if require_indep_ocr():
            pytest.fail("PRIVATESHOT_REQUIRE_INDEP_OCR=1, aber der unabhaengige Leser fehlt")
        pytest.skip("rapidocr-onnxruntime fehlt: ohne zweiten Leser kein PASS moeglich")
    return Stage1LayoutOCREngine(ROOT / "models", intra_op_threads=1), unabhaengig


def _messe(name: str, echte_kette, tmp_path, monkeypatch) -> dict:
    """One scene through the whole chain, over the real RenderFinalStudioExport."""
    monkeypatch.chdir(ROOT)
    try:
        return gate.pruefe_szene(name, suite.SZENEN[name], tmp_path, *echte_kette)
    except SystemExit as fehler:
        pytest.fail(f"measurement error, exit {fehler.code}")


def _sauber(bericht: dict) -> None:
    """No reader reads an item inside a box it was read in before, and no pixel rule broke."""
    assert bericht["negativ_pixel"] == []
    for e in bericht["exporte"]:
        assert e["pixel"] == [], e["job"]
        assert all(b["ueberlebt"] == [] and b["verschmiert"] == [] and b["gestreckt"] == []
                   for b in e["leser"].values()), e["job"]


def test_gegen_das_echte_binary(echte_kette, tmp_path, monkeypatch):
    bericht = _messe(ECHTE, echte_kette, tmp_path, monkeypatch)
    assert bericht["status"] == "PASS", bericht
    _sauber(bericht)


def test_der_blur_der_folie_laesst_den_namen_lesbar(echte_kette, tmp_path, monkeypatch):
    """A finding in the product, held against the real export: the default blur radius
    leaves the 44 px name of the slide readable. Neither reader reads it at 1x or at 3x;
    over the crop with its grey range stretched, RapidOCR reads it again ("Vorstand:Macimiian
    von Bergmann") - and an eye reads it on the export without any stretch. The gate says
    FAIL. When the export closes this, the pin fails and goes with it."""
    bericht = _messe(FOLIE, echte_kette, tmp_path, monkeypatch)
    assert bericht["status"] == "FAIL", bericht
    assert (bericht["ohne_kasten"], bericht["ungelesen"], bericht["daneben"]) == ([], [], [])
    assert bericht["negativ_pixel"] == [] and all(e["pixel"] == [] for e in bericht["exporte"])
    lecks = [(e["job"], name, art, zeile) for e in bericht["exporte"] for name, b in e["leser"].items()
             for art in ("ueberlebt", "verschmiert", "gestreckt") for zeile in b[art]]
    (leck,) = lecks
    assert leck[:3] == ("manuell_blur", "indep", "gestreckt")
    # The first name comes back with letters off; which ones is the recogniser's, not the export's.
    assert leck[3].endswith("von Bergmann"), leck


@pytest.mark.parametrize("name", [KONFERENZ, ZOOM_TABELLE])
def test_export_grosser_schriften(name, echte_kette, tmp_path, monkeypatch):
    """The video call and the zoomed table through the real export: neither reader reads an
    item inside any box, not at 1x, not at 3x, not in a stretched blur crop."""
    bericht = _messe(name, echte_kette, tmp_path, monkeypatch)
    _sauber(bericht)
    if name == ZOOM_TABELLE:
        assert bericht["status"] == "UNVOLLSTAENDIG", bericht
        assert bericht["ohne_kasten"] == [KATHARINA.strasse, ANJA.strasse]
        assert sorted(bericht["daneben"]) == [
            ("frontend", KATHARINA.strasse, "BergstraBe"), ("frontend", ANJA.strasse, "MusterstraBe"),
            ("indep", KATHARINA.strasse, "BergstraBe 41"), ("indep", ANJA.strasse, "MusterstraBe 7")]
    else:
        assert bericht["status"] == "PASS", bericht
