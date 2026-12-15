"""A street the recogniser prints with a capital B for its sharp s ("BergstraBe 41"
for "Bergstraße 41").

Both Python recognisers of the gates read the sharp s of 26 px type as a capital B, and
no fold turns the one into the other: the street rule of the reference
(`pii_patterns.is_de_street_name`) and of the shipped engine (the German street rule of
Pass A in `src/native/privateshot_inference.cpp`) expect the ending "strasse". So the
printed form was no street, and the fallback reading of the shipped binary left both
streets of the zoomed table standing - S28, the open detector gap of wave 21.

The glyph of the sharp s carries two bowls, and a capital inside a lowercase word is no
German spelling: the rule reads that one printed form as its word. One glyph, and only
this one - a second character beside it is another word, and so is a lowercase b.

Three layers: the rule in the reference; the rule in the native classifier over
synthetic tokens (`bench_eval.exe`, mode `tok` - the rule without a recogniser); and the
scene on the shipped binary in both readings.
"""

from __future__ import annotations

import os
import sys
from contextlib import contextmanager
from pathlib import Path

import numpy as np
import pytest
from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
for _pfad in (ROOT, ROOT / "benchmarks"):
    if str(_pfad) not in sys.path:
        sys.path.insert(0, str(_pfad))

from app_capture_gatentechnik import deckt
from app_capture_leak_suite import SZENEN
from app_capture_native_benchmark import engine_durchlauf, pruefe_kontrolle
from testkorpus.daten import Erwartungen

from src.pipeline.name_heuristics import is_street_or_place_word
from src.pipeline.pii_patterns import de_street_span
from tests.test_native_fixes import _make_tok_tsv, _run_bench_batch

APP = ROOT / "build" / "PrivateShot.exe"
ZOOM_TABELLE = "S28_Tabelle_gezoomt.png"
GEDRUCKT = "straBe"
GELESEN = ("straße", "strasse")
# Blackout leaves no ink: nothing brighter than this stays in a burned token box.
SCHWARZ = 8


# The rule in the reference.


def test_die_druckform_ist_die_strasse():
    assert de_street_span(["BergstraBe", "41"], 0) == [0, 1]
    assert de_street_span(["MusterstraBe", "7"], 0) == [0, 1]
    # Read right, as before.
    assert de_street_span(["Bergstraße", "41"], 0) == [0, 1]
    assert de_street_span(["Bergstrasse", "41"], 0) == [0, 1]


def test_nur_dieses_eine_zeichen_ist_die_strasse():
    # A second glyph beside it is another word.
    assert de_street_span(["Bergstrasae", "41"], 0) is None
    assert de_street_span(["BergstraBE", "41"], 0) is None
    # A lowercase b is not the glyph this rule reads.
    assert de_street_span(["bergstrabe", "41"], 0) is None
    # What a street needs stays: a house number behind it, a stem in front.
    assert de_street_span(["BergstraBe"], 0) is None
    assert de_street_span(["BergstraBe", "Hamburg"], 0) is None
    assert de_street_span(["BergstraBe", "4x1"], 0) is None
    assert de_street_span(["StraBe", "12"], 0) is None


def test_das_ortswort_liest_nur_klein():
    """The place-word rule reads the lowercased word, so the glyph never reaches it."""
    assert is_street_or_place_word("bergstrasse")
    assert not is_street_or_place_word("bergstrabe")


# The rule in the native classifier, over synthetic tokens: no recogniser in between.

ZEILEN = {
    "sharp_s_41": [["BergstraBe", "41"]],
    "sharp_s_7": [["MusterstraBe", "7"]],
    "read_right": [["Bergstraße", "41"]],
    "second_glyph": [["Bergstrasae", "41"]],
    "no_number": [["BergstraBe"]],
    "word_before": [["BergstraBe", "Hamburg"]],
    "lowercase_b": [["bergstrabe", "41"]],
    "header_word": [["StraBe", "12"]],
}


@pytest.fixture(scope="module")
def native(tmp_path_factory: pytest.TempPathFactory) -> dict[str, dict]:
    arbeit = tmp_path_factory.mktemp("strasse_tok")
    auftraege: dict[str, str] = {}
    for name, zeilen in ZEILEN.items():
        tsv = arbeit / f"{name}.tsv"
        _make_tok_tsv(tsv, zeilen)
        auftraege[name] = f"tok\t{tsv}"
    ergebnisse, _ = _run_bench_batch(arbeit, auftraege)
    return ergebnisse


def _strassen(regs: list[dict]) -> list[str]:
    return [r["text"] for r in regs if r["type"] == "STREET_ADDRESS" and r["action"] == "REDACT"]


def test_die_engine_liest_die_druckform_als_strasse(native: dict[str, dict]):
    assert _strassen(native["sharp_s_41"]["regions"]) == ["BergstraBe 41"]
    assert _strassen(native["sharp_s_7"]["regions"]) == ["MusterstraBe 7"]
    assert _strassen(native["read_right"]["regions"]) == ["Bergstraße 41"]


def test_die_engine_liest_nur_dieses_eine_zeichen(native: dict[str, dict]):
    for name in ("second_glyph", "no_number", "word_before", "lowercase_b", "header_word"):
        assert _strassen(native[name]["regions"]) == [], (name, native[name]["regions"])


# The scene on the shipped binary, in both readings.

braucht_binary = pytest.mark.skipif(not APP.is_file(), reason=f"{APP.name} not built")


@contextmanager
def _lesung(fallback: bool):
    """One engine run in the fallback reading (Windows media OCR off) or in the default one."""
    war = os.environ.get("PRIVATESHOT_DISABLE_WINDOWS_OCR")
    if fallback:
        os.environ["PRIVATESHOT_DISABLE_WINDOWS_OCR"] = "1"
    else:
        os.environ.pop("PRIVATESHOT_DISABLE_WINDOWS_OCR", None)
    try:
        yield
    finally:
        os.environ.pop("PRIVATESHOT_DISABLE_WINDOWS_OCR", None)
        if war is not None:
            os.environ["PRIVATESHOT_DISABLE_WINDOWS_OCR"] = war


def _strassen_auf_dem_bild(arbeit: Path, fallback: bool) -> dict[str, tuple[str, str | None]]:
    """The zoomed table through the shipped binary, in one reading. Per house number: the
    street word as the engine read it, and the type of the region that claims the word and
    its number - None where no region does, or where the word is not black in the written
    file."""
    arbeit.mkdir(parents=True, exist_ok=True)
    png = arbeit / ZOOM_TABELLE
    SZENEN[ZOOM_TABELLE](Erwartungen(), arbeit, ZOOM_TABELLE)
    redacted = arbeit / "s28_redacted.png"
    with _lesung(fallback):
        diag = engine_durchlauf(APP, png, arbeit / "s28_diag.json", redacted)
    tokens = diag.get("tokens", [])
    regionen = [r for r in diag.get("stage1_regions", []) if r.get("action") == "REDACT"]
    written = np.asarray(Image.open(redacted).convert("RGB"))
    fund: dict[str, tuple[str, str | None]] = {}
    for n, t in enumerate(tokens[:-1]):
        text = str(t["text"])
        zahl = tokens[n + 1]
        if not text.endswith((GEDRUCKT, *GELESEN)) or not str(zahl["text"]).isdigit():
            continue
        region = next((r for r in regionen if deckt(r, t) and deckt(r, zahl)), None)
        x, y, w, h = (int(t[k]) for k in ("x", "y", "w", "h"))
        # The token box must be black in the file; anything else is the street still standing.
        if region is None or written[y : y + h, x : x + w].max() > SCHWARZ:
            fund[str(zahl["text"])] = (text, None)
        else:
            fund[str(zahl["text"])] = (text, str(region["data_type"]))
    return fund


@braucht_binary
@pytest.mark.parametrize("fallback", [True, False])
def test_die_strassen_der_gezoomten_tabelle_brennen(tmp_path: Path, fallback: bool):
    """Both streets of the zoomed table are claimed with their house number and black in the
    written file - in the fallback reading and in the default one (Windows media OCR), which
    burns them as read right; its language packs are the node's, not this test's."""
    fund = _strassen_auf_dem_bild(tmp_path, fallback)
    assert {zahl: typ for zahl, (_, typ) in fund.items()} == {"41": "STREET_ADDRESS", "7": "STREET_ADDRESS"}, fund
    if fallback:
        # The fallback reader prints the sharp s as a capital B: the rule did the work, not the reader.
        assert [text for text, _ in fund.values()] == ["BergstraBe", "MusterstraBe"], fund


@pytest.mark.parametrize("fallback", [True, False])
@braucht_binary
def test_das_kontrollbild_bleibt_ohne_region(tmp_path: Path, fallback: bool):
    """The rule costs nothing on a screen without personal data: no region, in either reading."""
    arbeit = tmp_path / "kontrolle"
    arbeit.mkdir()
    with _lesung(fallback):
        kontrolle = pruefe_kontrolle(APP, arbeit)
    assert kontrolle["fehlalarme"] == [], kontrolle
