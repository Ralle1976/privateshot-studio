"""The independent front-end must be available, deterministic, and honest.

`benchmarks/independent_ocr.py` closes the wave-8 blind-spot finding: a RapidOCR
reader ends the gates' dependency on shared recogniser weights (the second
front-end used to read with the same weights the engine ships as its ONNX
fallback, so a systematic reading miss was invisible to both sides). These tests
pin the reader's contract:

- an unavailable package degrades to an empty reading (and CI's REQUIRE flag
  turns that into a gate failure, never a silently weaker gate),
- line order is deterministic even though the library makes no promise on
  return order,
- survivors are measured only against words readable before the burn,
- and both readers - the app's Stage1LayoutOCREngine and RapidOCR itself -
  produce identical token sequences across fresh engine instances (the wave 9
  run dependency must stay dead).
"""
from __future__ import annotations

import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "benchmarks"))

import independent_ocr
from independent_ocr import IndependentOcr, normalize


class _FakeEngine:
    """RapidOCR stand-in: returns a fixed (box, text, score) table."""

    def __init__(self, eintraege):
        self.eintraege = eintraege

    def __call__(self, _pfad):
        return list(self.eintraege), 0.0


def _box(x0, y0, x1, y1):
    return [[x0, y0], [x1, y0], [x1, y1], [x0, y1]]


def _mit_fake_engine(monkeypatch, eintraege):
    monkeypatch.setattr(independent_ocr, "RapidOCR", lambda: _FakeEngine(eintraege))
    return IndependentOcr()


def test_unverfuegbar_degradiert_ehrlich(monkeypatch):
    monkeypatch.setattr(independent_ocr, "RapidOCR", None)
    leser = IndependentOcr()
    assert not leser.verfuegbar
    png = Path("egal.png")
    assert leser.zeilen(png) == []
    assert leser.zeilen_mit_kasten(png) == []
    assert leser.words(png) == []
    assert leser.words_by_line(png) == []
    assert leser.readable_names(png, {normalize("Max")}) == set()
    assert leser.survivors(png, {normalize("Max")}) == []


def test_zeilen_sind_deterministisch_geordnet(monkeypatch):
    # Same row must tie-break on the left x, then on the text: the library's
    # own return order is not a contract, so the reader sorts itself.
    leser = _mit_fake_engine(monkeypatch, [
        (_box(500, 195, 700, 205), "zeta", 0.9),   # row 2, far right
        (_box(10, 95, 110, 105), "alpha", 0.9),    # row 1
        (_box(100, 195, 200, 205), "beta", 0.9),   # row 2, left of zeta
        (_box(10, 95, 60, 105), "aaa", 0.9),       # row 1, same origin as alpha
    ])
    assert leser.zeilen(Path("egal.png")) == ["aaa", "alpha", "beta", "zeta"]


def test_zeilen_mit_kasten_liefert_achsenparallele_kaesten(monkeypatch):
    leser = _mit_fake_engine(monkeypatch, [
        (_box(10, 95, 110, 105), "alpha", 0.9),
        (_box(500, 195, 700, 205), "zeta", 0.9),
    ])
    assert leser.zeilen_mit_kasten(Path("egal.png")) == [
        ((10, 95, 110, 105), "alpha"), ((500, 195, 700, 205), "zeta"),
    ]


def test_words_und_words_by_line_gruppieren_nach_zeile(monkeypatch):
    leser = _mit_fake_engine(monkeypatch, [
        (_box(10, 0, 300, 20), "Anna Leicht", 0.9),
        (_box(10, 40, 300, 60), "Spenden Konto", 0.9),
    ])
    assert leser.words(Path("egal.png")) == ["Anna", "Leicht", "Spenden", "Konto"]
    assert leser.words_by_line(Path("egal.png")) == [["Anna", "Leicht"], ["Spenden", "Konto"]]


def test_readable_names_und_survivors_nutzen_die_vergleichsnorm(monkeypatch):
    leser = _mit_fake_engine(monkeypatch, [
        (_box(0, 0, 200, 20), "Mustermann Rest", 0.9),
    ])
    erwartete = {normalize("Mustermann"), normalize("Lindemann")}
    assert leser.readable_names(Path("egal.png"), erwartete) == {"Mustermann"}
    # survivors measure only what was readable before: Lindemann was not read
    # before, so seeing it now is not a survivor; an empty control is not a pass.
    assert leser.survivors(Path("egal.png"), {normalize("Lindemann")}) == []
    assert leser.survivors(Path("egal.png"), {normalize("Mustermann")}) == ["Mustermann"]
    assert leser.survivors(Path("egal.png"), set()) == []


def test_require_flag_liesst_die_umgebungsvariable(monkeypatch):
    monkeypatch.setenv("PRIVATESHOT_REQUIRE_INDEP_OCR", "1")
    assert independent_ocr.require_indep_ocr()
    monkeypatch.setenv("PRIVATESHOT_REQUIRE_INDEP_OCR", "0")
    assert not independent_ocr.require_indep_ocr()
    monkeypatch.delenv("PRIVATESHOT_REQUIRE_INDEP_OCR", raising=False)
    assert not independent_ocr.require_indep_ocr()


def _mini_kontrollbild(arbeits: Path) -> Path:
    """A plain white/black render - the smallest honest determinism subject."""
    from PIL import Image, ImageDraw, ImageFont

    arbeits.mkdir(parents=True, exist_ok=True)
    png = arbeits / "indep_determinismus.png"
    bild = Image.new("RGB", (460, 90), "white")
    stift = ImageDraw.Draw(bild)
    schrift = None
    for name in ("segoeui.ttf", "arial.ttf"):
        try:
            schrift = ImageFont.truetype(name, 32)
            break
        except OSError:
            continue
    if schrift is None:
        pytest.skip("no TrueType font available for the control image")
    stift.text((16, 24), "Max Mustermann Koeln", fill="black", font=schrift)
    bild.save(png)
    return png


def test_rapidocr_zwei_frische_instanzen_token_identisch(tmp_path):
    if independent_ocr.RapidOCR is None:
        pytest.skip("rapidocr-onnxruntime not installed - determinism gate needs it")
    png = _mini_kontrollbild(tmp_path)
    sigs = [tuple(IndependentOcr().words(png)) for _ in range(2)]
    assert sigs[0] == sigs[1] and sigs[0], sigs


def test_stage1_engine_zwei_frische_instanzen_token_identisch(tmp_path):
    import numpy as np
    from PIL import Image

    from src.pipeline.memory_guard import SecurePixelBuffer
    from src.pipeline.ocr_engine import Stage1LayoutOCREngine

    modelle = ROOT / "models"
    if not (modelle / "model_manifest.json").is_file():
        pytest.skip(f"{modelle} missing - the OCR models are not in this checkout")
    png = _mini_kontrollbild(tmp_path)
    pixel = np.asarray(Image.open(png).convert("RGBA"))

    sigs = []
    for _ in range(2):
        engine = Stage1LayoutOCREngine(modelle, intra_op_threads=8)
        tokens = engine.run_on_buffer(SecurePixelBuffer.from_rgba_array(pixel))
        sigs.append([(t.text, t.x, t.y, t.w, t.h) for t in tokens])
    # A red result here is a finding, not flakiness: no retries, the wave 9
    # run-dependency would show up exactly as this inequality.
    assert sigs[0] == sigs[1] and sigs[0], sigs
