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
import pytest
from PIL import Image

REPO_ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(REPO_ROOT))
sys.path.insert(0, str(REPO_ROOT / "benchmarks"))

import blindstelle_besitz
from blindstelle_besitz import (
    NICHT_BEANSPRUCHT,
    NICHT_MESSBAR,
    besitz_zusammenfassung,
    drucke_besitz,
    nativ_besitz,
    native_diagnose,
    native_lecks,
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


def _szene(tmp_path, quelle, geschrieben):
    png, redacted = tmp_path / "s.png", tmp_path / "w.png"
    Image.fromarray(quelle).save(png)
    Image.fromarray(geschrieben).save(redacted)
    return png, redacted


def _zwillinge(tmp_path):
    """Two items of one text: box A lies under the REDACT region and is burned, box B leaks."""
    bild = np.full((40, 40, 3), 200, dtype=np.uint8)
    bild[12:18, 12:28] = 0
    bild[28:32, 12:28] = 0
    geschrieben = bild.copy()
    geschrieben[8:22, :] = 0
    png, redacted = _szene(tmp_path, bild, geschrieben)
    return png, redacted, _item("k", 10, 30, 10, 20), _item("k", 10, 30, 26, 34)


def test_referenz_besitz_claim_ueber_kasten():
    items = [_item("schluessel", 10, 30, 10, 20)]
    assert referenz_besitz(items, [_region()]) == {"schluessel": "REDACT"}


def test_referenz_besitz_ohne_claim():
    """A measured box no REDACT region reaches is a definite no - not a '-'."""
    items = [_item("schluessel", 10, 30, 10, 20)]
    assert referenz_besitz(items, [_region(x=40, y=40)]) == {"schluessel": NICHT_BEANSPRUCHT}


def test_referenz_besitz_ohne_kasten_ist_nicht_messbar():
    items = [{"text": "woerter ohne box"}]
    assert referenz_besitz(items, [_region()]) == {"woerter ohne box": NICHT_MESSBAR}


def test_ein_beanspruchter_zwilling_verdeckt_keinen_offenen(tmp_path):
    """S19 carries the same text twice: one claimed box is no claim on the other.

    The last instance used to win, so the order of the corpus decided the verdict.
    """
    _, _, abgedeckt, offen = _zwillinge(tmp_path)
    for items in ([abgedeckt, offen], [offen, abgedeckt]):
        assert referenz_besitz(items, [_region()]) == {"k": NICHT_BEANSPRUCHT}


def test_nativ_besitz_entfernt_bei_tinte_weg(tmp_path):
    quelle = _quelle()
    png, redacted = _szene(tmp_path, quelle, np.full_like(quelle, 0))
    items = [_item("schluessel", 10, 30, 10, 20)]
    assert nativ_besitz(items, _diag(), png, redacted) == {"schluessel": ("ENTFERNT", 0)}


def test_nativ_besitz_leck_traegt_die_stehende_tinte_mit(tmp_path):
    """The state says LECK; only the measured ink says whether something is standing."""
    quelle = _quelle()
    png, redacted = _szene(tmp_path, quelle, quelle)
    items = [_item("schluessel", 10, 30, 10, 20)]
    assert nativ_besitz(items, _diag(), png, redacted) == {"schluessel": ("LECK", 96)}


def test_leck_ohne_stehende_tinte_traegt_keinen_nachweis(tmp_path):
    """`befunde` issues LECK as well for a box no region reached that never carried ink.

    That is "not removed" without an ink proof, and the two differ in `rest` alone.
    """
    quelle = np.full((24, 40, 3), 200, dtype=np.uint8)  # no stroke anywhere
    png, redacted = _szene(tmp_path, quelle, quelle)
    items = [_item("schluessel", 10, 30, 10, 20)]
    assert nativ_besitz(items, _diag(x=40, y=40), png, redacted) == {"schluessel": ("LECK", 0)}


def test_ein_zerstoerter_zwilling_verdeckt_keinen_leck(tmp_path):
    """The destroyed instance used to win when it came last: the leak left the report.

    The worst instance stands for the text, whatever order the corpus lists it in.
    """
    png, redacted, abgedeckt, leck = _zwillinge(tmp_path)
    for items in ([leck, abgedeckt], [abgedeckt, leck]):
        assert nativ_besitz(items, _diag(), png, redacted) == {"k": ("LECK", 64)}


def test_native_diagnose_fehlschlag_ist_kein_exit(monkeypatch, tmp_path):
    """A failed engine run is a measurement error, not an exit on the leak's code."""
    monkeypatch.setattr(blindstelle_besitz.subprocess, "run",
                        lambda *args, **kwargs: SimpleNamespace(returncode=4, stderr="boom"))
    with pytest.raises(RuntimeError):
        native_diagnose(tmp_path / "x.exe", tmp_path / "s.png", tmp_path / "d.json")


def test_ohne_lesung_besitz_referenz_spalte(monkeypatch, tmp_path):
    """modelle gesetzt, diag None: nur die Referenz-Spalte ist gemessen."""
    stub = SimpleNamespace(classify=lambda tokens, **kwargs: [_region()])
    monkeypatch.setitem(sys.modules, "app_capture_detector_axis",
                        SimpleNamespace(classifier_fuer=lambda modelle: stub))
    items = [_item("schluessel", 10, 30, 10, 20)]
    bericht = ohne_lesung_besitz(items, ["schluessel"], tmp_path, [object()], None, None, None)
    assert bericht == [{"text": "schluessel", "nativ": None, "tinte": None, "referenz": "REDACT"}]


def test_ohne_lesung_besitz_nativ_spalte(tmp_path):
    """diag gesetzt, modelle None: nur die Native-Spalte ist gemessen."""
    quelle = _quelle()
    png, redacted = _szene(tmp_path, quelle, np.full_like(quelle, 0))
    items = [_item("schluessel", 10, 30, 10, 20)]
    bericht = ohne_lesung_besitz(items, ["schluessel"], None, None, _diag(), png, redacted)
    assert bericht == [{"text": "schluessel", "nativ": "ENTFERNT", "tinte": 0, "referenz": None}]


def test_ohne_lesung_besitz_fuehrt_einen_zwilling_einmal(monkeypatch, tmp_path):
    """The readings are keyed by text, so the ownership report is too: one row, the worst box."""
    stub = SimpleNamespace(classify=lambda tokens, **kwargs: [_region()])
    monkeypatch.setitem(sys.modules, "app_capture_detector_axis",
                        SimpleNamespace(classifier_fuer=lambda modelle: stub))
    _, _, abgedeckt, offen = _zwillinge(tmp_path)
    bericht = ohne_lesung_besitz([abgedeckt, offen], ["k", "k"], tmp_path, [object()], None, None, None)
    assert bericht == [{"text": "k", "nativ": None, "tinte": None, "referenz": NICHT_BEANSPRUCHT}]


def test_zusammenfassung_offen_ist_nicht_unmessbar():
    """Open means measured and unclaimed; a missing truth box is not a finding."""
    bericht = [
        {"text": "a", "nativ": "ENTFERNT", "tinte": 0, "referenz": "REDACT"},
        {"text": "b", "nativ": "UNLESBAR", "tinte": None, "referenz": NICHT_BEANSPRUCHT},
        {"text": "c", "nativ": "UNLESBAR", "tinte": None, "referenz": NICHT_MESSBAR},
    ]
    text = besitz_zusammenfassung([bericht], Path("x.exe"), Path("models"))
    assert "3 Items ohne Lesung" in text
    assert "ohne jeden Besitz: 1: ['b']" in text
    assert "nicht messbar: ['c']" in text
    assert "Engine-LECK, Tinte steht: 0" in text
    assert "ohne Tinte-Nachweis" not in text


def test_leck_zaehlt_trotz_referenz_claim():
    """A native leak stays a leak when the reference detector claims the box too."""
    bericht = [{"text": "k", "nativ": "LECK", "tinte": 96, "referenz": "REDACT"}]
    text = besitz_zusammenfassung([bericht], Path("x.exe"), Path("models"))
    assert "Engine-LECK, Tinte steht: 1: ['k']" in text
    assert "ohne jeden Besitz: 0" in text
    assert native_lecks([bericht]) == ["k"]


def test_leck_ohne_tinte_nachweis_ist_kein_gemessener_leck():
    """A LECK with nothing measured standing is reported apart and ends no suite."""
    bericht = [{"text": "k", "nativ": "LECK", "tinte": 0, "referenz": NICHT_BEANSPRUCHT}]
    text = besitz_zusammenfassung([bericht], Path("x.exe"), Path("models"))
    assert "Engine-LECK, Tinte steht: 0" in text
    assert "Engine-LECK ohne Tinte-Nachweis (nicht voll abgedeckt, keine stehende Tinte gemessen; nur Bericht): ['k']" in text
    assert native_lecks([bericht]) == []


def test_besitz_zusammenfassung_nennt_zweifel_als_eigenen_zustand():
    bericht = [{"text": "z", "nativ": "ZWEIFEL", "tinte": 0, "referenz": NICHT_BEANSPRUCHT}]
    text = besitz_zusammenfassung([bericht], Path("x.exe"), Path("models"))
    assert "nur per Zweifel entfernt (Tinte weg): ['z']" in text
    assert "ohne jeden Besitz: 0" in text
    assert native_lecks([bericht]) == []


def test_besitz_zusammenfassung_ohne_binary_und_classifier():
    """Nothing measured is nothing claimed - such an item is not an open one."""
    bericht = [{"text": "a", "nativ": None, "tinte": None, "referenz": None}]
    text = besitz_zusammenfassung([bericht], None, None)
    assert "kein Binary" in text and "kein Classifier" in text
    assert "nicht messbar: ['a']" in text
    assert "ohne jeden Besitz: 0" in text


def test_zusammenfassung_ohne_binary_zaehlt_keinen_leck_frei():
    """No engine ran, so no native verdict exists - "0 leaks" would be a clean bill nobody issued."""
    bericht = [{"text": "a", "nativ": None, "tinte": None, "referenz": "REDACT"}]
    text = besitz_zusammenfassung([bericht], None, Path("models"))
    assert "Engine-LECK: nicht messbar (kein Binary)" in text
    assert "Tinte steht" not in text
    # The column's own explanation names a verdict too: no engine, no "REDACT".
    assert "Engine-REDACT" not in text


def test_drucke_besitz_nennt_nicht_messbar_als_strich(capsys):
    drucke_besitz([{"text": "a", "nativ": None, "tinte": None, "referenz": "REDACT"},
                   {"text": "b", "nativ": "LECK", "tinte": 64, "referenz": "NEIN"}])
    out = capsys.readouterr().out
    assert "nativ=- tinte=- referenz=REDACT" in out
    assert "nativ=LECK tinte=64 referenz=NEIN" in out
