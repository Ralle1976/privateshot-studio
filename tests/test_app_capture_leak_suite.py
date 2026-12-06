"""Real-app capture corpus scenes (issue #5 corpus half): rendering, registration and leak gate.

Runs everywhere the repo's ONNX models are present: the scenes render through the corpus
drawing backends (GDI on Windows, PIL stand-ins elsewhere), and the gate burns through the
real Python companion write path before re-reading the file with the ONNX front-end.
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

from app_capture_leak_suite import (
    SZENEN,
    erwartete_normen,
    lesbare_worte,
    lesen,
    norm,
    pruefe_szene,
)

from benchmarks.testkorpus import apps_leak, bilder
from benchmarks.testkorpus.daten import Erwartungen
from src.pipeline.ocr_engine import Stage1LayoutOCREngine

MODELS = ROOT / "models"


@pytest.fixture(scope="module")
def engine() -> Stage1LayoutOCREngine:
    return Stage1LayoutOCREngine(MODELS, intra_op_threads=8)


def test_scenes_registered_in_corpus():
    registriert = {name: funktion.__name__ for _, name, funktion in bilder.BILDER}
    for name, funktion in SZENEN.items():
        assert registriert.get(name) == funktion.__name__, f"{name} fehlt in benchmarks/testkorpus/bilder.py"
    assert registriert.get("C6_Kreditrechner.png") == apps_leak.c6_kreditrechner.__name__


def test_all_scenes_render_with_inventory(tmp_path: Path):
    inventar = {
        "S16_IDE_Terminal_Build.png": 3,
        "S17_Banking_Webportal.png": 5,
        "S18_Cloud_Freigabe_Dialog.png": 8,
        "S19_Messenger_Zitat.png": 9,
        "S20_Dokument_Ansicht_Kommentare.png": 4,
        "C6_Kreditrechner.png": 0,
    }
    for name, erwartet_mindestens in inventar.items():
        erw = Erwartungen()
        funktion = dict(SZENEN).get(name, apps_leak.c6_kreditrechner)
        funktion(erw, tmp_path, name)
        assert (tmp_path / name).is_file(), f"{name} wurde nicht gerendert"
        assert len(erw.dateien[name]) == erwartet_mindestens, f"{name}: ERWARTET-Zahl gedriftet"
        normen = erwartete_normen(erw.dateien[name])
        if erwartet_mindestens:
            assert normen, f"{name}: keine pruefbaren Normen"


def test_terminal_scene_gate_covers_read_items(engine, tmp_path: Path):
    bericht = pruefe_szene("S16_IDE_Terminal_Build.png", SZENEN["S16_IDE_Terminal_Build.png"],
                           MODELS, tmp_path, engine)
    assert bericht["status"] in ("PASS", "PARTIAL"), bericht
    assert bericht["gelesen_vor"] > 0, "Positivkontrolle leer: Frontend liest die Szene nicht"
    assert bericht["ram_genullt"] is True
    assert (tmp_path / bericht["ausgabe"]).is_file()
    if bericht["status"] == "PARTIAL":
        assert bericht["ungedeckt"], "PARTIAL ohne Liste ungelesener Items"


def test_gate_marks_partially_read_scenes_as_partial(engine, tmp_path: Path, monkeypatch: pytest.MonkeyPatch):
    from src.pipeline.ocr_engine import OCRToken

    name_token = OCRToken(token_id=0, text="Maximilian", x=205, y=484, w=83, h=11,
                          confidence=1.0, line_id=0, block_id=0)
    lese_aufrufe = {"n": 0}

    def _lesen(png, _engine):
        lese_aufrufe["n"] += 1
        return [name_token] if lese_aufrufe["n"] == 1 else []

    monkeypatch.setattr(sys.modules["app_capture_leak_suite"], "lesen", _lesen)
    bericht = pruefe_szene("S16_IDE_Terminal_Build.png", SZENEN["S16_IDE_Terminal_Build.png"],
                           MODELS, tmp_path, engine)
    assert bericht["status"] == "PARTIAL", bericht
    assert bericht["gelesen_vor"] == 1
    assert len(bericht["ungedeckt"]) == 2, "Mailbox und Artefakt-Schluessel bleiben ungelesen"
    assert bericht["ram_genullt"] is True


def test_gate_fails_without_burn(engine, tmp_path: Path, monkeypatch: pytest.MonkeyPatch):
    monkeypatch.setattr(sys.modules["app_capture_leak_suite"], "brenn_regionen",
                        lambda tokens, normen: [])
    bericht = pruefe_szene("S16_IDE_Terminal_Build.png", SZENEN["S16_IDE_Terminal_Build.png"],
                           MODELS, tmp_path, engine)
    assert bericht["status"] == "FAIL"
    assert bericht["leaks"], "gate accepted an unredacted export"


def test_readback_normalization_matches(engine, tmp_path: Path):
    erw = Erwartungen()
    SZENEN["S16_IDE_Terminal_Build.png"](erw, tmp_path, "S16_IDE_Terminal_Build.png")
    normen = erwartete_normen(erw.dateien["S16_IDE_Terminal_Build.png"])
    assert norm("Maximilian") in normen
    tokens = lesen(tmp_path / "S16_IDE_Terminal_Build.png", engine)
    assert tokens, "OCR ohne Tokens"
    worte = lesbare_worte(tokens, normen)
    assert all(norm(w) in normen for w in worte)
