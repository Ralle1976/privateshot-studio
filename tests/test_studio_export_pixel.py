"""The pixel rules of a Studio export, each pinned on its own.

`studio_export_pixel.py` judges an export against its source without a recogniser:
outside the reported boxes nothing differs, and what a box still owns is flat - the
proof that there is no ink left to read. These tests pin every rule on the smallest
picture that can fail; no model, no native binary, no scene. The verdict built from
them is pinned on a stub exporter in `test_studio_export_verdikt.py`, and against
the real binary in `test_bench_jobs.py`.
"""

from __future__ import annotations

import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
for _pfad in (ROOT, ROOT / "benchmarks"):
    if str(_pfad) not in sys.path:
        sys.path.insert(0, str(_pfad))

import studio_export_pixel as pixel

SCHWARZ = (0, 0, 0, 255)
WEISS = (255, 255, 255, 255)
GRAU = (128, 128, 128, 255)


def _bild(form: tuple[int, int], farbe=WEISS) -> np.ndarray:
    bild = np.empty((*form, 4), dtype=np.uint8)
    bild[:] = farbe
    return bild


def _bericht(stil: str, *boxen: tuple[int, int, int, int], ok: bool = True) -> dict:
    return {"ok": ok, "boxes": [{"x": x, "y": y, "w": w, "h": h, "style": stil} for x, y, w, h in boxen]}


def _tinte() -> tuple[np.ndarray, np.ndarray]:
    """A white picture with a black stroke, and its export with the stroke blacked out."""
    quelle = _bild((30, 30))
    quelle[5:15, 5:15] = SCHWARZ
    bild = quelle.copy()
    bild[4:16, 4:16] = SCHWARZ
    return quelle, bild


def test_schwarze_box_ohne_tinte_rest_unveraendert():
    quelle, bild = _tinte()
    assert pixel.pixel_fehler(quelle, bild, _bericht("BLACKOUT", (4, 4, 12, 12)), "BLACKOUT") == []
    assert pixel.einfarbig(bild, [(4, 4, 16, 16)]) == {0}


def test_pixel_ausserhalb_ist_eine_veraenderung():
    quelle, bild = _tinte()
    bild[25, 25] = (1, 1, 1, 255)
    assert pixel.pixel_fehler(quelle, bild, _bericht("BLACKOUT", (4, 4, 12, 12)), "BLACKOUT") == [
        "1 Pixel ausserhalb der Boxen veraendert"]


def test_eine_blackout_box_muss_opak_schwarz_sein():
    quelle, bild = _tinte()
    bild[10, 10] = (1, 1, 1, 255)
    assert pixel.pixel_fehler(quelle, bild, _bericht("BLACKOUT", (4, 4, 12, 12)), "BLACKOUT") == [
        "Box 0: nicht opak schwarz"]
    # Black it is; the missing opacity is its own finding.
    bild[4:16, 4:16] = (0, 0, 0, 254)
    assert pixel.pixel_fehler(quelle, bild, _bericht("BLACKOUT", (4, 4, 12, 12)), "BLACKOUT") == [
        "Pixel ohne volle Deckkraft"]


def test_pixelate_ohne_tinte_wo_bloecke_flach_sind():
    quelle = _bild((30, 30))
    quelle[5:20, 5:25] = SCHWARZ
    bild = quelle.copy()
    for y0 in (2, 14):
        for x0 in (2, 14):
            block = quelle[y0:y0 + 12, x0:x0 + 12]
            bild[y0:y0 + 12, x0:x0 + 12] = block.reshape(-1, 4).mean(axis=0).round().astype(np.uint8)
    bericht = _bericht("PIXELATE", (2, 2, 24, 24))
    assert pixel.pixel_fehler(quelle, bild, bericht, "PIXELATE") == []
    # Block means are no ink to read, and no flat fill either.
    assert 0 not in pixel.einfarbig(bild, [(2, 2, 26, 26)])
    bild[15, 15] = SCHWARZ
    assert pixel.pixel_fehler(quelle, bild, bericht, "PIXELATE") == ["Box 0: ein Pixelblock ist nicht konstant"]


def test_smartfill_mit_zwei_farben_traegt_noch_tinte():
    quelle, bild = _tinte()
    bild[4:16, 4:16] = GRAU
    assert pixel.pixel_fehler(quelle, bild, _bericht("smartfill", (4, 4, 12, 12)), "smartfill") == []
    assert pixel.einfarbig(bild, [(4, 4, 16, 16)]) == {0}
    bild[10, 10] = (127, 127, 127, 255)
    assert pixel.pixel_fehler(quelle, bild, _bericht("smartfill", (4, 4, 12, 12)), "smartfill") == [
        "Box 0: nicht einfarbig (2 Farben)"]


def _ueberlappung() -> tuple[np.ndarray, np.ndarray, dict]:
    """Two fills that overlap: the later one paints its own grey into the lower edge of the earlier."""
    quelle = _bild((70, 130))
    bild = quelle.copy()
    bild[10:42, 10:120] = (100, 100, 100, 255)
    bild[34:60, 40:110] = (150, 150, 150, 255)
    return quelle, bild, _bericht("smartfill", (10, 10, 110, 32), (40, 34, 70, 26))


def test_eine_ueberlappende_box_ist_ordnung_nicht_tinte():
    quelle, bild, bericht = _ueberlappung()
    assert pixel.einfarbig(bild, [(10, 10, 120, 42), (40, 34, 110, 60)]) == {0, 1}
    assert pixel.pixel_fehler(quelle, bild, bericht, "smartfill") == []


def test_tinte_in_jeder_box_wird_gefunden():
    quelle, bild, bericht = _ueberlappung()
    bild[20, 20] = SCHWARZ
    assert pixel.pixel_fehler(quelle, bild, bericht, "smartfill") == ["Box 0: nicht einfarbig (2 Farben)"]
    bild[20, 20] = (100, 100, 100, 255)
    bild[50, 50] = SCHWARZ
    assert pixel.pixel_fehler(quelle, bild, bericht, "smartfill") == ["Box 1: nicht einfarbig (2 Farben)"]


def test_eine_box_ausserhalb_des_bildes_ist_kein_befund():
    quelle = _bild((20, 20))
    assert pixel.pixel_fehler(quelle, quelle.copy(), _bericht("BLACKOUT", (10, 10, 20, 20)), "BLACKOUT") == [
        "Box 0: ausserhalb des Bildes"]


def test_bericht_ohne_ok_oder_falscher_stil_wird_genannt():
    quelle, bild = _tinte()
    assert pixel.pixel_fehler(quelle, bild, _bericht("BLACKOUT", (4, 4, 12, 12), ok=False), "BLACKOUT") == ["ok=false"]
    assert pixel.pixel_fehler(quelle, bild, _bericht("PIXELATE", (4, 4, 12, 12)), "BLACKOUT") == [
        "Box 0: Stil PIXELATE statt BLACKOUT"]


def test_restamplitude_misst_den_rest():
    quelle, _ = _tinte()
    assert pixel.rest_amplitude(quelle, quelle.copy(), (0, 0, 30, 30)) == 100
    assert pixel.rest_amplitude(quelle, _bild((30, 30), GRAU), (0, 0, 30, 30)) == 0
    assert pixel.rest_amplitude(_bild((30, 30)), _bild((30, 30)), (0, 0, 30, 30)) is None
