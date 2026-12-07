"""The shared blind spot must be a measurement, not a relabelled fallback number.

Wave 8 shipped the shared-blind-spot suite. The number it printed was right on a
node with the engine binary and wrong on every node without one: without a native
reading there is no second reader, so the shared blind spot is not measurable at
all - the fallback's own blind spot (12 of 34 items on this corpus) was printed
under the name "shared blind spot" together with the sentence "neither fallback
nor native reading sees them", for a native reading that had never happened.

These tests pin the honest labelling: the suite may only claim the shared blind
spot when it actually measured two readers.
"""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "benchmarks"))

from shared_blindspot_suite import blindstellen_befund, geteilte_blindstelle


def test_ohne_native_lesung_ist_die_geteilte_blindstelle_nicht_messbar():
    """Without a native reading the shared blind spot is empty - not the fallback's."""
    py_unlesbar = ["A", "B", "C"]
    assert geteilte_blindstelle(py_unlesbar, None) == []


def test_geteilte_blindstelle_ist_der_schnittpunkt_beider_leser():
    py_unlesbar = ["A", "B", "C"]
    native_unlesbar = ["B", "C", "D"]
    assert geteilte_blindstelle(py_unlesbar, native_unlesbar) == ["B", "C"]


def test_befund_ohne_binary_behauptet_keine_native_lesung():
    text = blindstellen_befund(None, py_total=12, geteilt_total=0, erwartet_total=34)
    assert "12 von 34" in text
    assert "nicht messbar" in text
    # The sentence that was false without a native reading must not appear.
    assert "weder Fallback- noch Native-Lesung" not in text


def test_befund_mit_binary_nennt_die_geteilte_blindstelle():
    text = blindstellen_befund(Path("PrivateShot.exe"), py_total=12, geteilt_total=3, erwartet_total=34)
    assert "3 von 34" in text
    assert "geteilten Blindstelle" in text


def test_befund_ohne_geteilte_blindstelle_meldet_null():
    text = blindstellen_befund(Path("PrivateShot.exe"), py_total=12, geteilt_total=0, erwartet_total=34)
    assert "0 von 34" in text
    assert "nicht messbar" not in text
