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
# as a capital B ("BergstraBe 41"); the gate counts that printed form as the street, so
# the two streets of the zoomed table are located, boxed and burned like any other item.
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


def test_der_blur_der_folie_traegt_den_namen_nicht_mehr(echte_kette, tmp_path, monkeypatch):
    """The slide against the real export: the 44 px name in its 58 px box is burned with
    a blur radius that grows with the height of the box. Neither reader reads the name,
    the address, the phone number or the account at 1x, at 3x or in a stretched blur
    crop. While the radius was the fixed 6, RapidOCR read the name in the stretched crop
    ("Vorstand:Macimiian von Bergmann") and an eye read it on the export unstretched."""
    bericht = _messe(FOLIE, echte_kette, tmp_path, monkeypatch)
    assert bericht["status"] == "PASS", bericht
    assert (bericht["ohne_kasten"], bericht["ungelesen"], bericht["daneben"]) == ([], [], [])
    _sauber(bericht)


@pytest.mark.parametrize("name", [KONFERENZ, ZOOM_TABELLE])
def test_export_grosser_schriften(name, echte_kette, tmp_path, monkeypatch):
    """The video call and the zoomed table through the real export: neither reader reads an
    item inside any box, not at 1x, not at 3x, not in a stretched blur crop.

    Both recognisers print the sharp s of large type as a capital B ("BergstraBe 41"). The
    gate counts that printed form as the street, so the two streets of the zoomed table are
    located, boxed and burned like every other item - this gate's claim is the write path.
    What the product's own detection leaves is not this gate's claim: its street rule reads
    the printed form as the street with its house number (tests/test_strasse_scharfes_s.py),
    the write axis of the reference burns a carrier only under the strict comparison
    (test_die_strasse_mit_b_brennt_nicht), and the corpus suite's detector axis still
    reports the scene as an open detector gap."""
    bericht = _messe(name, echte_kette, tmp_path, monkeypatch)
    _sauber(bericht)
    assert bericht["status"] == "PASS", bericht
    assert (bericht["ohne_kasten"], bericht["ungelesen"], bericht["daneben"]) == ([], [], [])
    if name == ZOOM_TABELLE:
        # Both streets are read before the burn - the control - and not after it.
        for e in bericht["exporte"]:
            for leser_name, b in e["leser"].items():
                assert {KATHARINA.strasse, ANJA.strasse} <= set(b["gelesen"]), (e["job"], leser_name)
