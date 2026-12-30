"""The corpus gate must see a name whose diacritic the front-end transliterates.

Measured defect (job-mxcs9uom-9975ab): the gate compared the read text with the
ground truth without folding the diacritics. The ONNX front-end reads "Yılmaz" as
"Yilmaz" (dotless i -> i); the surname never matched an expected word, so the
gate certified the name as removed - and its own evidence file still carried the
readable surname (185 of 450 pixels of the surname field were still ink).

The gate is the CI privacy watch of this product: a name it cannot see is a
name it cannot protect. These tests keep the hole closed.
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

from app_capture_detector_axis import (
    classifier_fuer,
    detektor_achse,
)
from app_capture_gatentechnik import (
    ENTFERNT,
    LECK,
    UNLESBAR,
    norm,
)
from app_capture_leak_suite import SZENEN, pruefe_szene
from app_capture_native_benchmark import norm as native_norm

from benchmarks.testkorpus.daten import Erwartungen
from benchmarks.testkorpus.gdi import WINDOWS_RENDERING
from src.pipeline.ocr_engine import Stage1LayoutOCREngine
from src.pipeline.text_compare import (
    traeger_der_woerter,
    unerfasste_woerter,
    vergleichsnorm,
    zerlege,
)

MODELS = ROOT / "models"
SZENE = "S17_Banking_Webportal.png"


class _PassZweiLeer:
    """Pass II stub: available and empty, so the gate test below exercises the exact
    match and the pixel gate. Pass II's own logic lives in tests/test_mbert_pass.py."""

    verfuegbar = True

    def pruefe(self, zeilen, bekannte_formen):
        return {"verfuegbar": True, "leaks": [], "funde": []}


@pytest.fixture(scope="module")
def engine() -> Stage1LayoutOCREngine:
    return Stage1LayoutOCREngine(MODELS, intra_op_threads=8)


# --------------------------------------------------------------------------- die Norm


def test_vergleichsnorm_folgt_den_diakritika():
    """The transliterations the front-ends really produce are the same word."""
    assert vergleichsnorm("Yılmaz") == vergleichsnorm("Yilmaz")
    assert vergleichsnorm("Wiśniewski") == vergleichsnorm("Wisniewski")
    assert vergleichsnorm("Schröder") == vergleichsnorm("Schroder")
    assert vergleichsnorm("Straße") == vergleichsnorm("Strasse")
    assert vergleichsnorm("Ødegård") == vergleichsnorm("Odegard")


def test_vergleichsnorm_behaelt_die_wortform():
    """The fold changes the letters, not the words."""
    assert vergleichsnorm("Kenan Yılmaz") == "kenanyilmaz"
    assert vergleichsnorm("DE71 8765 4321") == "de7187654321"
    assert vergleichsnorm("") == ""


def test_alle_gates_teilen_die_norm():
    """No gate may keep its own comparison - that is how the drift started."""
    assert norm is vergleichsnorm
    assert native_norm is vergleichsnorm


def test_die_schwester_benchmarks_teilen_die_norm():
    """The two sister benchmarks carried the same un-folded copy until wave 6.

    `second_ocr.normalize` feeds the leak check's positive control and its leak
    verdict; the torture suite inlined the same expression twice. With their own
    copy a name the front-end transliterates never matched the ground truth, so a
    scene could lose its control and its verdict degraded to `void`.
    """
    from presentation_30_torture_suite import check_post_redaction_ocr_leaks
    from second_ocr import normalize

    assert normalize("Yılmaz") == normalize("Yilmaz")
    assert normalize("Nißen") == normalize("Nissen")
    assert normalize("Łukasz") == normalize("Lukasz")

    # The torture suite's leak gate must see a transliterated name as a leak, and
    # must not invent one for a name that is not in the scene.
    from presentation_30_torture_suite import TortureScene

    szene = TortureScene("T", 200, 100)
    szene.words = [(0, 0, 10, 10, "Yılmaz,", "name", "r1")]
    szene.expect_review_rows = set()
    befund = check_post_redaction_ocr_leaks(szene, {"tokens": [{"text": "Yilmaz"}]})
    assert befund == ["Yilmaz"]
    assert check_post_redaction_ocr_leaks(szene, {"tokens": [{"text": "Zimmermann"}]}) == []


# --------------------------------------------------------------------------- die Merge-Regel


def test_verschmolzene_gruppen_traegt_ihre_woerter():
    """The recogniser merged two groups: "8765 4321" became "87654321"."""
    woerter = {"de71", "8765", "4321", "1000", "0000", "003"}
    assert zerlege("87654321", woerter) == ["8765", "4321"]
    traeger = traeger_der_woerter(["8765", "4321"], ["87654321"])
    assert traeger["8765"] == ["87654321"]
    assert traeger["4321"] == ["87654321"]


def test_verschmolzenes_label_traegt_nur_seine_woerter():
    """A token that carries a word together with a label carries nothing."""
    traeger = traeger_der_woerter(
        ["5555", "4444", "3333", "1111"],
        ["guthabenkar1e55554444", "3333", "1111"],
    )
    assert traeger["5555"] == []
    assert traeger["3333"] == ["3333"]
    assert zerlege("843217", {"4321"}) is None, "eine Zahl ist kein Teil des anderen"


def test_unerfasste_woerter_meldet_je_wort():
    gelesen = ["kenan", "yilmaz"]
    assert unerfasste_woerter(["kenan", "yilmaz"], gelesen) == []
    assert unerfasste_woerter(["kenan", "yılmaz"], ["kenan", "yilmaz"]) == ["yılmaz"]


def test_zerlegte_gruppe_traegt_ihr_wort():
    """The native engine read the card number "1111" as four single "1"."""
    gelesen = ["guthabenkarte", "5555", "4444", "3333", "1", "1", "1", "1"]
    traeger = traeger_der_woerter(["5555", "4444", "3333", "1111"], gelesen)
    assert traeger["1111"] == ["1", "1", "1", "1"]
    assert unerfasste_woerter(["5555", "4444", "3333", "1111"], gelesen) == []


# --------------------------------------------------------------------------- das Gate


def _szene(tmp_path: Path) -> tuple[Erwartungen, Path]:
    erw = Erwartungen()
    SZENEN[SZENE](erw, tmp_path, SZENE)
    return erw, tmp_path / SZENE


def _befund(befunde: list[dict], text: str) -> dict:
    for b in befunde:
        if b["text"] == text:
            return b
    raise AssertionError(f"Item {text!r} fehlt in {befunde}")


@pytest.mark.skipif(
    not WINDOWS_RENDERING,
    reason=(
        "Die Szene wird ausserhalb von Windows mit Ersatzschriften gezeichnet: "
        "der Front-End liest den Nachnamen dann so weit, dass das Tor 'unlesbar' "
        "meldet - die ehrliche Antwort, aber keine Windows-Messung."
    ),
)
def test_diakritika_name_wird_als_entfernt_belegt(engine, tmp_path: Path):
    """The diacritic name is proven removed - the gate sees the surname now."""
    erw, png = _szene(tmp_path)
    bericht = detektor_achse(erw.dateien[SZENE], erw.bleibt_lesbar[SZENE], png,
                             engine, classifier_fuer(MODELS), tmp_path, SZENE)
    befund = _befund(bericht["befunde"], "Kenan Yılmaz")
    assert befund["zustand"] == ENTFERNT, befund
    assert not befund.get("nicht_gelesen"), befund


@pytest.mark.skipif(
    not WINDOWS_RENDERING,
    reason=(
        "Die Mutationsbohrung setzt die Region auf den Vornamen - das setzt den "
        "Nachnamen im Bild voraus, den der Front-End ausserhalb von Windows "
        "nicht liest."
    ),
)
def test_mutation_drill_diakritika_name_schlaegt_feh(engine, tmp_path: Path):
    """The drill: the region covers the first name only - the gate must fail.

    Before the fix this was reported as PASS: the surname never matched an
    expected word, so it was never looked at.
    """

    class NurVorname:
        """The detector that covers only the first name - the surname stays."""

        def __init__(self, inner):
            self.inner = inner

        def classify(self, tokens, **kwargs):
            regionen = self.inner.classify(tokens, **kwargs)
            for r in regionen:
                if "Yilmaz" in r.text:
                    r.w = 40
                    r.text = "Kenan"
            return regionen

    erw, png = _szene(tmp_path)
    bericht = detektor_achse(erw.dateien[SZENE], erw.bleibt_lesbar[SZENE], png,
                             engine, NurVorname(classifier_fuer(MODELS)), tmp_path, SZENE)
    assert bericht["status"] == "FAIL", bericht
    befund = _befund(bericht["befunde"], "Kenan Yılmaz")
    assert befund["zustand"] == LECK, befund


def test_unlesbares_wort_wird_nie_als_entfernt_zertifiziert(tmp_path: Path):
    """A name the front-end could not read word by word is not removed either."""
    from src.pipeline.ocr_engine import OCRToken
    from src.pipeline.pii_classifier import RedactionRegion

    class Gelesen:
        """The engine stand-in: the reading before and after the burn."""

        def __init__(self, vor):
            self.vor = vor
            self.n = 0

        def run_on_buffer(self, _puffer):
            self.n += 1
            return self.vor if self.n == 1 else []

    class Klassifikator:
        """The detector that covers the first name only."""

        def classify(self, _tokens, **_kwargs):
            return [RedactionRegion(0, 725, 227, 40, 10, "Kenan", "FULL_NAME",
                                   1.0, "REDACT", "test")]

    _, png = _szene(tmp_path)
    tokens = [OCRToken(0, "Kenan", 725, 227, 40, 10, 1.0, 0, 0)]
    bericht = detektor_achse([{"typ": "FULL_NAME", "text": "Kenan Yılmaz"}], [], png,
                             Gelesen(tokens), Klassifikator(), tmp_path, SZENE)
    befund = bericht["befunde"][0]
    assert befund["zustand"] == UNLESBAR, befund
    assert befund["nicht_gelesen"] == ["yilmaz"], befund


@pytest.mark.skipif(
    not WINDOWS_RENDERING,
    reason=(
        "Die Szene wird ausserhalb von Windows mit Ersatzschriften gezeichnet: "
        "was das Front-End dort nicht liest, brennt die Schreib-Achse nicht - "
        "ein Befund ohne Nachnamen wäre ohne Beweiskraft."
    ),
)
def test_geschriebene_datei_traegt_den_nachnamen_nicht(engine, tmp_path: Path):
    """The evidence file of the write axis carries no readable surname."""
    bericht = pruefe_szene(SZENE, SZENEN[SZENE], MODELS, tmp_path, engine, mbert=_PassZweiLeer())
    assert bericht["status"] in ("PASS", "PARTIAL"), bericht
    assert bericht["ram_genullt"] is True
    ausgabe = tmp_path / bericht["ausgabe"]
    assert ausgabe.is_file()
    from PIL import Image

    from src.pipeline.memory_guard import SecurePixelBuffer

    bild = Image.open(ausgabe).convert("RGBA")
    tokens = engine.run_on_buffer(SecurePixelBuffer.from_rgba_array(
        __import__("numpy").asarray(bild)))
    # The surname box of the scene (measured from the scene render).
    lesbar = [t.text for t in tokens
              if t.x >= 769 and t.x + t.w <= 815 and t.y >= 227 and t.y + t.h <= 238]
    assert not lesbar, f"der Nachname ist lesbar geblieben: {lesbar}"
