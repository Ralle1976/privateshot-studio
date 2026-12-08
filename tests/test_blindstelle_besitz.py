"""Detector ownership of the blind-spot items must be measured, not asserted.

The suite prints, for every item no reader can see, whether the shipped engine
and the reference detector claim it without reading. These tests pin that
measurement with the gates' own machinery: the native verdict is the native
gate's `befunde` (REDACT over the measured box plus surviving-ink proof), the
reference verdict is the detector axis's area rule - no second verdict dialect.
"""
from __future__ import annotations

import sys
from pathlib import Path
from types import SimpleNamespace

import numpy as np
from PIL import Image

REPO_ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO_ROOT))
sys.path.insert(0, str(REPO_ROOT / "benchmarks"))

from blindstelle_besitz import (
    NICHT_MESSBAR,
    besitz_zusammenfassung,
    drucke_besitz,
    nativ_besitz,
    ohne_lesung_besitz,
    referenz_besitz,
)


def _item(text, x0, x1, y0, y1, anker="sk_live"):
    return {"text": text, "teil": [x0, x1, y0, y1], "praefix_anker": anker}


def _region(action="REDACT", x=8, y=8, w=26, h=14):
    return SimpleNamespace(action=action, x=x, y=y, w=w, h=h, text="region")


def _diag(action="REDACT", x=8, y=8, w=26, h=14):
    return {"tokens": [], "stage1_regions": [
        {"action": action, "x": x, "y": y, "w": w, "h": h, "text": "region"}]}


def _quelle():
    """Source with ink strokes inside the measured box."""
    bild = np.full((24, 40, 3), 200, dtype=np.uint8)
    bild[12:18, 12:28] = 0
    return bild


def test_referenz_besitz_claim_ueber_kasten():
    items = [_item("schluessel", 10, 30, 10, 20)]
    assert referenz_besitz(items, [_region()]) == {"schluessel": "REDACT"}


def test_referenz_besitz_ohne_claim():
    items = [_item("schluessel", 10, 30, 10, 20)]
    assert referenz_besitz(items, [_region(x=40, y=40)]) == {"schluessel": NICHT_MESSBAR}


def test_referenz_besitz_ohne_kasten_ist_nicht_messbar():
    items = [{"text": "woerter ohne box"}]
    assert referenz_besitz(items, [_region()]) == {"woerter ohne box": NICHT_MESSBAR}


def test_nativ_besitz_entfernt_bei_tinte_weg(tmp_path):
    png = tmp_path / "s.png"
    redacted = tmp_path / "w.png"
    quelle = _quelle()
    Image.fromarray(quelle).save(png)
    Image.fromarray(np.full_like(quelle, 0)).save(redacted)
    items = [_item("schluessel", 10, 30, 10, 20)]
    assert nativ_besitz(items, _diag(), png, redacted) == {"schluessel": "ENTFERNT"}


def test_nativ_besitz_leck_bei_tinte_rest(tmp_path):
    png = tmp_path / "s.png"
    redacted = tmp_path / "w.png"
    quelle = _quelle()
    Image.fromarray(quelle).save(png)
    Image.fromarray(quelle).save(redacted)
    items = [_item("schluessel", 10, 30, 10, 20)]
    assert nativ_besitz(items, _diag(), png, redacted) == {"schluessel": "LECK"}


def test_ohne_lesung_besitz_referenz_spalte(monkeypatch, tmp_path):
    """modelle gesetzt, diag None: nur die Referenz-Spalte ist gemessen."""
    stub = SimpleNamespace(classify=lambda tokens: [_region()])
    monkeypatch.setitem(sys.modules, "app_capture_detector_axis",
                        SimpleNamespace(classifier_fuer=lambda modelle: stub))
    items = [_item("schluessel", 10, 30, 10, 20)]
    bericht = ohne_lesung_besitz(items, ["schluessel"], tmp_path, [object()], None, None, None)
    assert bericht == [{"text": "schluessel", "nativ": None, "referenz": "REDACT"}]


def test_ohne_lesung_besitz_nativ_spalte(tmp_path):
    """diag gesetzt, modelle None: nur die Native-Spalte ist gemessen."""
    png = tmp_path / "s.png"
    redacted = tmp_path / "w.png"
    quelle = _quelle()
    Image.fromarray(quelle).save(png)
    Image.fromarray(np.full_like(quelle, 0)).save(redacted)
    items = [_item("schluessel", 10, 30, 10, 20)]
    bericht = ohne_lesung_besitz(items, ["schluessel"], None, None, _diag(), png, redacted)
    assert bericht == [{"text": "schluessel", "nativ": "ENTFERNT", "referenz": None}]


def test_besitz_zusammenfassung_nennt_offene_items():
    bericht = [
        {"text": "a", "nativ": "ENTFERNT", "referenz": "REDACT"},
        {"text": "b", "nativ": NICHT_MESSBAR, "referenz": NICHT_MESSBAR},
    ]
    text = besitz_zusammenfassung([bericht], Path("x.exe"), Path("models"))
    assert "2 Items ohne Lesung" in text
    assert "ohne jeden Besitz: 1: ['b']" in text


def test_besitz_zusammenfassung_ohne_binary_und_classifier():
    bericht = [{"text": "a", "nativ": None, "referenz": None}]
    text = besitz_zusammenfassung([bericht], None, None)
    assert "kein Binary" in text and "kein Classifier" in text
    assert "ohne jeden Besitz: 1: ['a']" in text


def test_drucke_besitz_nennt_nicht_messbar_als_strich(capsys):
    drucke_besitz([{"text": "a", "nativ": None, "referenz": "REDACT"}])
    out = capsys.readouterr().out
    assert "nativ=- referenz=REDACT" in out
