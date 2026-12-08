"""The shared blind spot must be a measurement, not a relabelled fallback number.

Wave 8 shipped the shared-blind-spot suite. The number it printed was right on a
node with the engine binary and wrong on every node without one: without a native
reading there is no second reader, so the shared blind spot is not measurable at
all - the fallback's own blind spot (12 of 34 items on this corpus) was printed
under the name "shared blind spot" together with the sentence "neither fallback
nor native reading sees them", for a native reading that had never happened.

These tests pin the honest labelling: the suite may only claim the shared blind
spot when it actually measured two readers, and "without reading" only for an
item every present reader missed. The exit code follows: an item no reader sees,
with ink standing in the file the engine wrote, ends the suite red. A run that
measured nothing - a crash, a refused run - never ends on that code.
"""
from __future__ import annotations

import sys
from pathlib import Path
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "benchmarks"))

import shared_blindspot_suite
from blindspot_lesung import blindstellen_befund, unlesbar_fuer_alle

SZENE = "S16_IDE_Terminal_Build.png"


def test_ein_leser_allein_teilt_nichts():
    """Without a native reading the shared blind spot is empty - not the fallback's."""
    assert unlesbar_fuer_alle(["A", "B", "C"], None) == []
    assert unlesbar_fuer_alle(["A", "B", "C"]) == []


def test_geteilte_blindstelle_ist_der_schnittpunkt_beider_leser():
    assert unlesbar_fuer_alle(["A", "B", "C"], ["B", "C", "D"]) == ["B", "C"]


def test_ohne_lesung_verlangt_jeden_anwesenden_leser():
    """A third reader that reads an item takes it out of "without reading".

    The first form took the union of the two shared blind spots (fallback+native,
    fallback+independent) and listed an item as unread that the independent reader
    had just read.
    """
    py, nativ, indep = ["A", "B"], ["A", "B"], ["B", "X"]
    assert unlesbar_fuer_alle(py, nativ) == ["A", "B"]
    assert unlesbar_fuer_alle(py, indep) == ["B"]
    assert unlesbar_fuer_alle(py, nativ, indep) == ["B"]


def test_befund_ohne_binary_behauptet_keine_native_lesung():
    text = blindstellen_befund(None, py_total=12, geteilt_total=0, erwartet_total=34)
    assert "12 von 34" in text
    assert "ohne Engine-Binary nicht messbar" in text
    # The sentence that was false without a native reading must not appear.
    assert "weder Fallback- noch Native-Lesung" not in text
    # `--exe` may have been given and pointed at nothing: the binary is what is missing.
    assert "--exe fehlt" not in text


def test_befund_mit_binary_nennt_die_geteilte_blindstelle():
    text = blindstellen_befund(Path("PrivateShot.exe"), py_total=12, geteilt_total=3, erwartet_total=34)
    assert "3 von 34" in text
    assert "geteilten Blindstelle" in text


def test_befund_ohne_geteilte_blindstelle_meldet_null():
    text = blindstellen_befund(Path("PrivateShot.exe"), py_total=12, geteilt_total=0, erwartet_total=34)
    assert "0 von 34" in text
    assert "nicht messbar" not in text


def test_befund_teilt_die_blindstelle_nach_der_unabhaengigen_lesung():
    """A shared-blind item the independent reader reads is closed on the reading side."""
    text = blindstellen_befund(Path("PrivateShot.exe"), py_total=12, geteilt_total=3, erwartet_total=34, indep_liest=1)
    assert "3 von 34" in text
    assert "davon liest der unabhaengige Leser 1, 2 sieht keine verfuegbare Lesung" in text
    # With an independent reader in the run, "no gate can verify them" would be false.
    assert "kein OCR-Gate kann sie verifizieren" not in text


# --- exit code over the real main() ------------------------------------------


def _bericht(ohne_lesung, native_unlesbar=None):
    """A scene report with nothing else to report - only the no-reading items vary."""
    return {"szene": SZENE, "erwartet": 1, "py_unlesbar": ["k"],
            "native_unlesbar": ["k"] if native_unlesbar is None else native_unlesbar,
            "geteilt_unlesbar": [], "nur_native_unlesbar": [], "indep_unlesbar": ["k"],
            "beide_unlesbar": ["k"], "geteilt_gelesen": None, "ohne_lesung": ohne_lesung,
            "pass2": {"verfuegbar": False, "leaks": [], "funde": []}}


def _main_ueber_stubs(monkeypatch, tmp_path, ohne_lesung, mit_exe=True, native_unlesbar=None,
                      unabhaengig=True, szene=None) -> int:
    """main() over a stubbed scene: no model loads, the exit rule is what runs.

    A native verdict only exists when an engine ran, so the scenes that carry one
    pass a throwaway binary from outside the tree (the freshness rule does not
    judge a foreign path).
    """
    monkeypatch.setattr(shared_blindspot_suite, "szene_blindstelle",
                        szene or (lambda *args: _bericht(ohne_lesung, native_unlesbar)))
    monkeypatch.setattr(shared_blindspot_suite, "Stage1LayoutOCREngine", lambda *args, **kwargs: object())
    monkeypatch.setattr(shared_blindspot_suite, "MbertPass", lambda *args: object())
    monkeypatch.setattr(shared_blindspot_suite, "IndependentOcr",
                        lambda: SimpleNamespace(verfuegbar=unabhaengig))
    argv = ["shared_blindspot_suite", "--szenen", SZENE, "--ausgabe", str(tmp_path)]
    if mit_exe:
        exe = tmp_path / "PrivateShot.exe"
        exe.write_bytes(b"MZ")
        argv += ["--exe", str(exe)]
    monkeypatch.setattr(sys, "argv", argv)
    return shared_blindspot_suite.main()


def test_leck_ohne_lesung_endet_rot(monkeypatch, tmp_path, capsys):
    """Ink standing on an item no reader sees: named, and red - whatever the reference says.

    The reference detector is not what the user runs, and no reader can ever flag
    the survivor, so a reference claim does not settle a native leak.
    """
    item = [{"text": "k", "nativ": "LECK", "tinte": 96, "referenz": "REDACT"}]
    assert _main_ueber_stubs(monkeypatch, tmp_path, item) == 1
    out = capsys.readouterr().out
    assert "Engine-LECK, Tinte steht: 1: ['k']" in out
    assert "[FAIL] 1 Item(s) ohne Lesung" in out and "['k']" in out.split("[FAIL]")[1]


def test_leck_ohne_tinte_nachweis_endet_nicht_rot(monkeypatch, tmp_path, capsys):
    """`befunde` issues LECK as well for a box no region reached that never carried ink.

    That verdict has no ink proof: the closure line reports it apart, and it is
    not the finding the exit code stands for.
    """
    item = [{"text": "k", "nativ": "LECK", "tinte": 0, "referenz": "NEIN"}]
    assert _main_ueber_stubs(monkeypatch, tmp_path, item) == 0
    out = capsys.readouterr().out
    assert "Engine-LECK, Tinte steht: 0" in out
    assert "Engine-LECK ohne Tinte-Nachweis (nicht voll abgedeckt, keine stehende Tinte gemessen; nur Bericht): ['k']" in out
    assert "[FAIL]" not in out


def test_ein_item_ohne_lesung_ohne_leck_endet_exit_0(monkeypatch, tmp_path, capsys):
    item = [{"text": "k", "nativ": "ENTFERNT", "tinte": 0, "referenz": "REDACT"}]
    assert _main_ueber_stubs(monkeypatch, tmp_path, item) == 0
    out = capsys.readouterr().out
    assert "Engine-LECK, Tinte steht: 0" in out
    assert "[FAIL]" not in out


def test_ohne_binary_wird_kein_leck_frei_gezaehlt(monkeypatch, tmp_path, capsys):
    """Without an engine no native verdict exists: the leak column says so instead of 0."""
    item = [{"text": "k", "nativ": None, "tinte": None, "referenz": "REDACT"}]
    assert _main_ueber_stubs(monkeypatch, tmp_path, item, mit_exe=False, native_unlesbar=None) == 0
    out = capsys.readouterr().out
    assert "Engine-LECK: nicht messbar (kein Binary)" in out
    assert "Tinte steht" not in out
    assert "ohne Engine-Binary nicht messbar" in out


def test_ein_fehlgeschlagenes_dev_diag_ist_kein_leck(monkeypatch, tmp_path, capsys):
    """A failed engine run used to end in SystemExit(text): exit code 1, the code of a leak."""
    def kaputt(*args):
        raise RuntimeError("--dev-diag failed (4): boom")

    assert _main_ueber_stubs(monkeypatch, tmp_path, [], szene=kaputt) == 2
    out = capsys.readouterr().out
    assert "[MESSFEHLER]" in out and "RuntimeError" in out
    assert "Engine-LECK" not in out and "[FAIL]" not in out


def test_ein_abbruch_beim_lesen_ist_kein_leck(monkeypatch, tmp_path, capsys):
    """Missing model weights, an empty diag JSON: nothing was measured, so nothing is red."""

    def kaputt(*args):
        raise OSError("onnxruntime: model file missing")

    assert _main_ueber_stubs(monkeypatch, tmp_path, [], szene=kaputt) == 2
    out = capsys.readouterr().out
    assert "[MESSFEHLER] Die Suite ist abgebrochen (OSError" in out
    assert "[FAIL]" not in out


def test_require_indep_ocr_ohne_rapidocr_ist_kein_leck(monkeypatch, tmp_path, capsys):
    """The refusal used to be SystemExit("[FAIL] ..."): exit 1 without any measurement."""
    monkeypatch.setattr(shared_blindspot_suite, "require_indep_ocr", lambda: True)
    assert _main_ueber_stubs(monkeypatch, tmp_path, [], unabhaengig=False) == 2
    out = capsys.readouterr().out
    assert "[MESSFEHLER] PRIVATESHOT_REQUIRE_INDEP_OCR=1" in out
    assert "[FAIL]" not in out
