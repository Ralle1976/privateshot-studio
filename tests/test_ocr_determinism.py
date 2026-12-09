"""The gate's fixed start, measured: the corpus gate's readings are deterministic.

The wave-10 finding was a reading that depended on the run: the same picture
measured 39 vs. 40 tokens depending on its position in the suite's sequence, and
the detector axis measured 2 regions alone vs. 5 inside it. The gate's answer
(wave 11) is a fixed start by construction - every model loads with single-threaded
ONNX inference, which has no parallel reduction order - plus a per-run receipt:
the detector axis re-renders and re-reads each scene, and the suite compares that
reading with the write axis's reading of the same bytes (exit 2 on a deviation).

These tests pin the properties the receipt stands on:

- the same bytes read twice give the same token signature;
- a single-threaded reading equals an eight-thread reading on this node (the pin
  is behavior-neutral here; on a node where it is not, the suite's in-run receipt
  fails loudly with exit 2 instead of quoting numbers);
- every scene's render is byte-identical across output directories.
"""
from __future__ import annotations

import sys
from pathlib import Path

import numpy as np
import pytest
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))
if str(ROOT / "benchmarks") not in sys.path:
    sys.path.insert(0, str(ROOT / "benchmarks"))

from app_capture_determinismus import datei_sha256, lesung_signatur
from app_capture_leak_suite import SZENEN
from testkorpus.daten import Erwartungen

from src.pipeline.memory_guard import SecurePixelBuffer
from src.pipeline.ocr_engine import Stage1LayoutOCREngine

MODELS = ROOT / "models"


def _lesung(png: Path, engine: Stage1LayoutOCREngine) -> list[tuple]:
    bild = Image.open(png).convert("RGBA")
    puffer = SecurePixelBuffer.from_rgba_array(np.asarray(bild))
    return lesung_signatur(engine.run_on_buffer(puffer))


@pytest.fixture(scope="module")
def ein_thread() -> Stage1LayoutOCREngine:
    return Stage1LayoutOCREngine(MODELS, intra_op_threads=1)


@pytest.fixture(scope="module")
def acht_threads() -> Stage1LayoutOCREngine:
    return Stage1LayoutOCREngine(MODELS, intra_op_threads=8)


def test_gleiche_bytes_zweimal_gelesen_gleiche_signatur(ein_thread, tmp_path: Path):
    SZENEN["S16_IDE_Terminal_Build.png"](Erwartungen(), tmp_path, "S16_IDE_Terminal_Build.png")
    png = tmp_path / "S16_IDE_Terminal_Build.png"
    assert _lesung(png, ein_thread) == _lesung(png, ein_thread)


def test_ein_thread_und_acht_threads_lesen_identisch(ein_thread, acht_threads, tmp_path: Path):
    SZENEN["S16_IDE_Terminal_Build.png"](Erwartungen(), tmp_path, "S16_IDE_Terminal_Build.png")
    png = tmp_path / "S16_IDE_Terminal_Build.png"
    assert _lesung(png, ein_thread) == _lesung(png, acht_threads)


@pytest.mark.parametrize("szene", sorted(SZENEN))
def test_render_ist_byte_identisch(szene, tmp_path: Path):
    erstes, zweites = tmp_path / "a", tmp_path / "b"
    erstes.mkdir()
    zweites.mkdir()
    SZENEN[szene](Erwartungen(), erstes, szene)
    SZENEN[szene](Erwartungen(), zweites, szene)
    assert datei_sha256(erstes / szene) == datei_sha256(zweites / szene)


def test_render_haengt_nicht_am_font_cache(tmp_path: Path):
    """Der Font-Cache entschied darueber, MIT welcher Staerke gezeichnet wird. Eine
    Szene darf nicht anders rendern, weil der Cache vorher mit der anderen
    Variante gefuellt war.

    Der Cache war auf (Familie, Groesse) geschluesselt und uebersah die Staerke: wer
    zuerst eine 14-px-Schrift in dieser Familie benutzte, legte die Staerke fuer
    alle 14-px-Schriften des Prozesses fest. Dieselbe Szene rendete dadurch einmal
    fett und einmal normal - und mit ihr aenderte sich die Lesung, die Zahl der
    Regionen und das Gate-Votum (die Kontrollszene C6 meldete einen Fehlalarm,
    wenn sie allein lief).
    """
    from testkorpus import gdi
    from testkorpus.daten import SEGOE14

    def cache_leeren() -> None:
        for name in ("_fonten", "_schriften"):
            cache = getattr(gdi, name, None)
            if cache is not None:
                cache.clear()

    szene = "S18_Cloud_Freigabe_Dialog.png"
    cache_leeren()
    gdi._font(SEGOE14)          # der Cache traegt die normale Variante
    warm = tmp_path / "warm"
    warm.mkdir()
    SZENEN[szene](Erwartungen(), warm, szene)
    cache_leeren()
    kalt = tmp_path / "kalt"
    kalt.mkdir()
    SZENEN[szene](Erwartungen(), kalt, szene)
    assert datei_sha256(kalt / szene) == datei_sha256(warm / szene)


def test_gewicht_wird_nicht_verschluckt(tmp_path: Path):
    """'Segoe UI' 14 und 'Segoe UI' 14 fett sind zwei verschiedene Dateien. Der
    Cache muss die Staerke mitschluesseln, sonst erbt die zweite Variante die
    Staerke der ersten."""
    from testkorpus.daten import SEGOE14, SEGOE14B, Blatt, speichern

    blatt = Blatt(220, 40, (255, 255, 255))
    blatt.text(10, 10, "Fuchs", SEGOE14B)
    blatt.text(120, 10, "Fuchs", SEGOE14)
    speichern(blatt, tmp_path / "gewicht.png")
    pixels = np.asarray(Image.open(tmp_path / "gewicht.png").convert("L"))
    fett = int((pixels[8:26, 10:70] < 128).sum())
    normal = int((pixels[8:26, 120:180] < 128).sum())
    assert fett != normal, "fett und normal rendern gleich"
    assert fett > normal, "die fette Variante muss mehr Tinte tragen"
