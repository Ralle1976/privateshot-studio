"""Ink energy under ClearType: grayscale text keeps its luminance, a fringed stem stops reading twice.

The terminal scene is additionally rendered through a sub-pixel stand-in (three horizontal
samples per pixel, R/G/B = the samples). The PIL fallback of the corpus draws grayscale
anti-aliasing only, which is how the per-channel maximum of wave 2 passed every Linux gate
while reading 16 of 288 words on real Windows renders.
"""

from __future__ import annotations

import os
import sys
from pathlib import Path

import numpy as np
import pytest

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))
if str(ROOT / "benchmarks") not in sys.path:
    sys.path.insert(0, str(ROOT / "benchmarks"))

from src.pipeline.ink_energy import _LUMA, compute_text_energy, tile_median_energy

INK, GLYPH = 0.34, 0.44  # the engine's foreground and glyph-core thresholds

# One "glyph": a bar and an aligned two-column stem in full coverage, then the same stem split
# by ClearType over two columns (first keeps the red, second the blue half). The aligned stem
# sits inside the 9x9 window of the split one, like the stem of an "H" next to a fringed one.
_X_BAR, _X_STEM, _X_RED, _X_BLUE = (24, 48), (30, 32), 34, 35
_Y0, _Y1, _Y_BAR = 20, 40, 22
_RED_FIRST = ((1.0, 0.5, 0.0), (0.0, 0.5, 1.0))


def _paint(rgb, x0, x1, y0, y1, background, foreground, coverage) -> None:
    """Fill a column range with one per-channel coverage of `foreground` over `background`."""
    delta = np.array(foreground) - np.array(background)
    rgb[y0:y1, x0:x1, :] = np.array(background) + np.array(coverage) * delta


def _glyph(background, foreground, split) -> np.ndarray:
    """64x64 float RGB sheet with the glyph above, placed so every tile median stays the background."""
    rgb = np.empty((64, 64, 3), dtype=np.float32)
    rgb[:] = background
    full = (1.0, 1.0, 1.0)
    _paint(rgb, _X_BAR[0], _X_BAR[1], _Y0, _Y_BAR, background, foreground, full)
    _paint(rgb, _X_STEM[0], _X_STEM[1], _Y0, _Y1, background, foreground, full)
    _paint(rgb, _X_RED, _X_RED + 1, _Y0, _Y1, background, foreground, split[0])
    _paint(rgb, _X_BLUE, _X_BLUE + 1, _Y0, _Y1, background, foreground, split[1])
    return rgb


def _luminance(rgb: np.ndarray) -> np.ndarray:
    return np.clip(tile_median_energy(rgb @ _LUMA), 0.0, 1.0)


def test_grayscale_text_keeps_its_luminance():
    """Aligned coverage of every channel, any text colour: the fringe discount is the identity."""
    for background, foreground in (
        ((250, 250, 250), (12, 120, 230)),  # saturated blue on white
        ((30, 32, 40), (235, 235, 240)),  # near-white on a dark theme
        ((255, 255, 255), (0, 0, 0)),  # full contrast, where the gate is wide open
    ):
        rgb = _glyph(background, foreground, ((0.55,) * 3, (0.2,) * 3))
        np.testing.assert_allclose(compute_text_energy(rgb), _luminance(rgb), atol=1e-5)


def test_split_stem_is_glyph_core_once():
    """Black on white: the red fringe stays glyph core, the blue one is not even ink."""
    energy = compute_text_energy(_glyph((255, 255, 255), (0, 0, 0), _RED_FIRST))
    row = _Y0 + 10
    red, blue = 0.299 + 0.587 * 0.5, 0.587 * 0.5 + 0.114  # luminance share of each fringe
    contrast = 255 / 145.0

    np.testing.assert_allclose(energy[row, _X_RED], red * red * contrast, rtol=1e-3)
    np.testing.assert_allclose(energy[row, _X_BLUE], blue * blue * contrast, rtol=1e-3)
    assert energy[row, _X_RED] > GLYPH, "the stem itself must stay glyph core"
    assert energy[row, _X_BLUE] < INK, "the fringe column must not count as a second stem"
    assert energy[row, _X_STEM[0]] > 0.99, "the aligned stem is untouched"


def test_soft_text_keeps_plain_luminance():
    """Low contrast: a discounted fringe would drop under the ink threshold, so nothing is scaled."""
    rgb = _glyph((40, 44, 52), (70, 74, 82), _RED_FIRST)
    np.testing.assert_allclose(compute_text_energy(rgb), _luminance(rgb), atol=1e-5)


def test_energy_never_exceeds_luminance():
    """The discount only takes energy away from the luminance map, never adds any."""
    rgb = np.random.default_rng(7).uniform(0, 255, (96, 128, 3)).astype(np.float32)
    rgb[20:50, 30:70] = (255, 40, 20)  # hard colour edges: the channels disagree on the background
    rgb[60:90, 60:120] = (20, 40, 255)
    rgb[40:70, 10:40] = (0, 0, 0)

    energy = compute_text_energy(rgb)
    assert np.all((energy >= 0.0) & (energy <= 1.0))
    assert np.all(energy <= _luminance(rgb) + 1e-6)


# --------------------------------------------------------------------------- read path

NAME_WORDS = {"maximilian", "von", "bergmann"}
SCENE = "S16_IDE_Terminal_Build.png"
_SUBPIXEL_FONTS: dict = {}


def _norm(text: str) -> str:
    return "".join(ch for ch in text if ch.isalnum()).lower()


def _subpixel_zeichnen(im, texte):
    """ClearType stand-in: three horizontal samples per pixel, R/G/B = the three samples."""
    from PIL import Image, ImageDraw, ImageFont

    from benchmarks.testkorpus import gdi

    width, height = im.size
    sheet = np.asarray(im.convert("RGB")).astype(np.float32)
    for x, y, s, schrift, (r, g, b) in texte:
        key = (schrift.familie, schrift.fett, schrift.groesse)
        if key not in _SUBPIXEL_FONTS:
            datei = gdi._datei(schrift.familie, schrift.fett)
            _SUBPIXEL_FONTS[key] = ImageFont.truetype(str(datei), size=3 * schrift.groesse)
        font = _SUBPIXEL_FONTS[key]
        breite = int(font.getlength(s)) + 8
        coverage = Image.new("L", (breite, 6 * schrift.groesse), 0)
        ImageDraw.Draw(coverage).text((0, 0), s, font=font, fill=255)
        samples = np.asarray(coverage.resize((breite, 2 * schrift.groesse), Image.BOX)).astype(np.float32) / 255.0
        samples = (np.roll(samples, 1, axis=1) + samples + np.roll(samples, -1, axis=1)) / 3.0
        x0, y0 = int(x), int(y)
        px0, px1 = max(0, x0), min(width, x0 + (samples.shape[1] + 2) // 3)
        py0, py1 = max(0, y0), min(height, y0 + samples.shape[0])
        if px1 <= px0 or py1 <= py0:
            continue
        start = (px0 - x0) * 3
        count = min(samples.shape[1] - start, 3 * (px1 - px0))
        canvas = np.zeros((py1 - py0, 3 * (px1 - px0)), dtype=np.float32)
        canvas[:, :count] = samples[py0 - y0 : py1 - y0, start : start + count]
        for k in range(3):
            column = canvas[:, k::3]
            sheet[py0:py1, px0:px1, k] = sheet[py0:py1, px0:px1, k] * (1.0 - column) + (r, g, b)[k] * column
    return Image.fromarray(np.clip(sheet, 0, 255).astype(np.uint8))


@pytest.fixture(scope="module")
def engine():
    from src.pipeline.ocr_engine import Stage1LayoutOCREngine

    return Stage1LayoutOCREngine(ROOT / "models", intra_op_threads=8)


def _read_terminal_scene(render, tmp_path: Path, monkeypatch: pytest.MonkeyPatch, engine) -> list:
    """Render the terminal scene through `render` and read it with the real engine."""
    from PIL import Image

    from benchmarks.testkorpus import daten
    from benchmarks.testkorpus.apps_leak import s16_ide_terminal
    from src.pipeline.memory_guard import SecurePixelBuffer

    monkeypatch.setattr(daten, "text_zeichnen", render)
    s16_ide_terminal(daten.Erwartungen(), tmp_path, SCENE)
    buf = SecurePixelBuffer.from_rgba_array(np.asarray(Image.open(tmp_path / SCENE).convert("RGB")))
    try:
        return engine.run_on_buffer(buf)
    finally:
        assert buf.secure_zero()


@pytest.mark.skipif(os.name == "nt", reason="Windows renders the corpus through real GDI ClearType")
def test_terminal_name_survives_fringes(tmp_path: Path, monkeypatch: pytest.MonkeyPatch, engine):
    """The name in the build log reads as whole words under fringes, as it does in grayscale."""
    from benchmarks.testkorpus import daten

    grayscale = {_norm(t.text) for t in _read_terminal_scene(daten.text_zeichnen, tmp_path, monkeypatch, engine)}
    assert grayscale >= NAME_WORDS, "control: the grayscale rendering must read the name"
    fringed = {_norm(t.text) for t in _read_terminal_scene(_subpixel_zeichnen, tmp_path, monkeypatch, engine)}
    assert fringed >= NAME_WORDS, sorted(fringed)
