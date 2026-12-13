"""Issue #5 corpus expansion (S22..S25, control C7): rendering, registration and gates.

The expansion scenes must behave like S16..S21: render through the corpus drawing
backends, carry only invented data from the shared inventory, and pass the write-axis
gate (real companion write path, second-OCR re-read, pixel gate) - while the control
screen C7 must produce no redaction at all. The negative control proves the gate is not
vacuous: without the burn the same reading must fail the scene.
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

from app_capture_kontrolle import pruefe_kontrolle
from app_capture_gatentechnik import erwartete_normen
from app_capture_leak_suite import SZENEN
from app_capture_schreib_achse import pruefe_szene

from benchmarks.second_ocr import SecondOcr, normalize
from benchmarks.testkorpus import apps_leak_erweitert, bilder
from benchmarks.testkorpus.daten import Erwartungen
from src.pipeline.ocr_engine import Stage1LayoutOCREngine

MODELS = ROOT / "models"

NEUE_SZENEN = {
    "S22_Helpdesk_Ticket.png": apps_leak_erweitert.s22_helpdesk_ticket,
    "S23_Kalender_Wochensicht.png": apps_leak_erweitert.s23_kalender_woche,
    "S24_CRM_Kundenakte.png": apps_leak_erweitert.s24_crm_kundenakte,
    "S25_Git_Historie.png": apps_leak_erweitert.s25_git_historie,
}
KONTROLLE_C7 = "C7_Explorer_Ordneransicht.png"

INVENTAR = {
    "S22_Helpdesk_Ticket.png": 3,
    "S23_Kalender_Wochensicht.png": 8,
    "S24_CRM_Kundenakte.png": 4,
    "S25_Git_Historie.png": 6,
    KONTROLLE_C7: 0,
}


class _PassZweiLeer:
    """Pass II stub like the S16..S21 gate tests: available and empty."""

    verfuegbar = True

    def pruefe(self, zeilen, bekannte_formen):
        return {"verfuegbar": True, "leaks": [], "funde": []}


@pytest.fixture(scope="module")
def engine() -> Stage1LayoutOCREngine:
    return Stage1LayoutOCREngine(MODELS, intra_op_threads=8)


@pytest.mark.parametrize("name", sorted(NEUE_SZENEN) + [KONTROLLE_C7])
def test_neue_szene_in_bilder_registry(name: str):
    registriert = {img: fn.__name__ for _, img, fn in bilder.BILDER}
    funktion = dict(NEUE_SZENEN, **{KONTROLLE_C7: apps_leak_erweitert.c7_explorer_ohne_daten})[name]
    assert registriert.get(name) == funktion.__name__, f"{name} fehlt in benchmarks/testkorpus/bilder.py"


@pytest.mark.parametrize("name", sorted(INVENTAR))
def test_neue_szene_rendert_mit_inventar(name: str, tmp_path: Path):
    erw = Erwartungen()
    funktion = dict(NEUE_SZENEN, **{KONTROLLE_C7: apps_leak_erweitert.c7_explorer_ohne_daten})[name]
    funktion(erw, tmp_path, name)
    assert (tmp_path / name).is_file(), f"{name} wurde nicht gerendert"
    assert len(erw.dateien[name]) == INVENTAR[name], f"{name}: ERWARTET-Zahl gedriftet"
    if name == KONTROLLE_C7:
        # The control scene carries no expectation and no probe at all.
        assert not erw.dateien[name] and not erw.bleibt_lesbar[name]
    else:
        assert erw.bleibt_lesbar[name], f"{name}: Sonden fehlen (Fehlalarm-Messung)"


@pytest.mark.parametrize("name", sorted(NEUE_SZENEN))
def test_write_achse_entfernt_lesbare_items(name: str, engine, tmp_path: Path):
    """The second-OCR gate: every readable expected item is burned through the real
    companion write path and the re-read finds 0 survivors in the written file."""
    bericht = pruefe_szene(name, dict(NEUE_SZENEN)[name], MODELS, tmp_path, engine,
                           mbert=_PassZweiLeer())
    assert bericht["status"] in ("PASS", "PARTIAL"), bericht
    assert bericht["gelesen_vor"] > 0, "Positivkontrolle leer: Frontend liest die Szene nicht"
    assert bericht["leaks"] == [], bericht
    assert bericht["pixel_gate_fehler"] == [], bericht
    assert bericht["ram_genullt"] is True
    if bericht["status"] == "PARTIAL":
        assert bericht["ungedeckt"], "PARTIAL ohne Liste ungelesener Items"
    assert (tmp_path / bericht["ausgabe"]).is_file()


def test_second_ocr_null_ueberlebende(engine, tmp_path: Path):
    """The explicit second-OCR layer on the exported PNG: the reader proves it can see
    the expected tokens in the pre-redaction export, and reads none of them back from
    the burned file - 0 surviving readable PII tokens, on the picture itself."""
    name = "S24_CRM_Kundenakte.png"
    erw = Erwartungen()
    dict(NEUE_SZENEN)[name](erw, tmp_path, name)

    ocr = SecondOcr(MODELS, intra_op_threads=8)
    # The gate compares word by word: a full-name item reaches the token comparison
    # through its words, never as one joined string.
    erwartet = erwartete_normen(erw.dateien[name])
    lesbar_vor = ocr.readable_names(tmp_path / name, erwartet)
    assert lesbar_vor, "Positivkontrolle leer: das zweite Frontend liest die Szene nicht"

    bericht = pruefe_szene(name, dict(NEUE_SZENEN)[name], MODELS, tmp_path, engine,
                           mbert=_PassZweiLeer())
    geschrieben = tmp_path / bericht["ausgabe"]
    assert geschrieben.is_file()
    ueberlebende = ocr.survivors(
        geschrieben, {normalize(w) for w in lesbar_vor}
    )
    assert ueberlebende == [], f"geschwaerzter Export enthaelt lesbare Reste: {ueberlebende}"


def test_negativkontrolle_ohne_brand_ist_fail(engine, tmp_path: Path, monkeypatch: pytest.MonkeyPatch):
    """The gate is not vacuous: the same scene with the burn switched off must fail
    with readable survivors - unredacted exports are found, not passed."""
    import app_capture_schreib_achse

    name = "S24_CRM_Kundenakte.png"
    monkeypatch.setattr(app_capture_schreib_achse, "brenn_regionen",
                        lambda tokens, normen, typen=None: [])
    bericht = pruefe_szene(name, dict(NEUE_SZENEN)[name], MODELS, tmp_path, engine,
                           mbert=_PassZweiLeer())
    assert bericht["status"] == "FAIL", bericht
    assert bericht["leaks"], "gate accepted an unredacted export"


def test_detektor_achse_entfernt_lesbares_pii_ohne_leck(engine, tmp_path: Path):
    """The real classifier over the CRM scene: no readable-before item survives, no
    false alarm covers a probe word."""
    from app_capture_detector_axis import classifier_fuer, detektor_achse
    from app_capture_gatentechnik import LECK

    name = "S24_CRM_Kundenakte.png"
    erw = Erwartungen()
    dict(NEUE_SZENEN)[name](erw, tmp_path, name)
    befund = detektor_achse(
        erw.dateien[name], erw.bleibt_lesbar[name], tmp_path / name,
        engine, classifier_fuer(MODELS), tmp_path, name,
    )
    assert not any(b["zustand"] == LECK for b in befund["befunde"]), befund
    assert not befund["fehlalarme"], befund
    assert befund["ram_genullt"] is True


def test_kontrolle_c7_kein_einzelner_treffer(engine, tmp_path: Path):
    """C7 (file explorer) carries no personal data: every redaction is a false alarm."""
    kontrolle = pruefe_kontrolle(
        apps_leak_erweitert.c7_explorer_ohne_daten, MODELS, tmp_path, engine, KONTROLLE_C7
    )
    assert kontrolle["status"] == "PASS", kontrolle
    assert kontrolle["fehlalarme"] == [], kontrolle
