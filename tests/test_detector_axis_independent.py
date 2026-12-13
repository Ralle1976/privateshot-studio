"""The detector axis reads its no-claim items with the independent front-end.

The detector axis (`app_capture_detector_axis.py`) re-reads the written file with
the front-end that produced the regions. An item that front-end never read left the
axis as UNLESBAR - "no claim, never clean" - and the suite exited 0 while the name
was readable in the file the detector wrote. These tests pin the closing rule:

- a no-claim item the independent reader reads before AND after the burn is on
  record with the surviving lines as read; over a burn the axis attempted it is a
  leak, over an item the detector never claimed it is recall evidence, and the
  no-claim stands (never a burn failure, never clean);
- a reading without the per-item positive control in the pre-image is no claim;
- the rest is judged at the item's place and against the ground truth: a reader
  that splits the words differently after the burn still reports the name, and
  the same name in another item's line is not this item's rest;
- an item the front-end judged itself (ENTFERNT, LECK, ZWEIFEL) is not touched;
- and the word match cannot hit a string that has to stay readable.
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

from app_capture_detector_axis import classifier_fuer, detektor_achse
from app_capture_gatentechnik import (
    ENTFERNT,
    UNLESBAR,
    item_wort_normen,
    norm,
    traeger_einseitig,
)
from app_capture_leak_suite import SZENEN
from app_capture_unabhaengig import unabhaengiger_rest
from testkorpus.daten import Erwartungen

from src.pipeline.memory_guard import SecurePixelBuffer
from src.pipeline.ocr_engine import Stage1LayoutOCREngine

MODELS = ROOT / "models"
SZENE = "S16_IDE_Terminal_Build.png"
BOX = (10, 10, 200, 30)


# ------------------------------------------------------------------ the reading rule

def test_vor_und_nach_gelesen_ist_der_rest():
    eintrag = {"typ": "FULL_NAME", "text": "Anja Schröder"}
    # The evidence is the surviving line as it came, punctuation included.
    assert unabhaengiger_rest(eintrag, [(BOX, "Anja Schröder")], [(BOX, "Zitat von Anja Schroder, 08:58")]) == [
        "Zitat von Anja Schroder, 08:58"
    ]


def test_ohne_positive_kontrolle_kein_anspruch():
    eintrag = {"typ": "FULL_NAME", "text": "Anja Schröder"}
    # Read only in the written file: evidence for a recall gap, not a survivor.
    assert unabhaengiger_rest(eintrag, [], [(BOX, "Anja Schroder")]) == []
    # Read only before the burn: nothing survived.
    assert unabhaengiger_rest(eintrag, [(BOX, "Anja Schroder")], []) == []


def test_eine_form_traegt_ein_wort_ab_sechs_zeichen():
    mail = "kenan.yilmaz@musterfirma.example"
    name = {"typ": "FULL_NAME", "text": "Kenan Yılmaz"}
    assert unabhaengiger_rest(name, [(BOX, mail)], [(BOX, mail)]) == [mail]
    # A short word is carried by the whole form only: "petra" (5) does not rise
    # from inside a mailbox.
    kurz = {"typ": "FULL_NAME", "text": "Petra Nowak"}
    postfach = "petra.nowak@beispielhandel.example"
    assert unabhaengiger_rest(kurz, [(BOX, postfach)], [(BOX, postfach)]) == []


def test_ein_geteiltes_wort_ist_ganz_das_item():
    """The recogniser splits a long token with a gap: the 28 px mailbox of the video
    caption comes back as "name@ domain.example". Neither piece is the mailbox, so
    judged by its pieces the reading had neither a control nor a survivor."""
    mail = "kenan.yilmaz@musterfirma.example"
    eintrag = {"typ": "EMAIL", "text": mail}
    spalt = "kenan.yilmaz@ musterfirma.example"
    assert unabhaengiger_rest(eintrag, [(BOX, spalt)], [(BOX, spalt)]) == [spalt]
    # Read whole before the burn and split after it: still the mailbox, still a rest.
    assert unabhaengiger_rest(eintrag, [(BOX, mail)], [(BOX, spalt)]) == [spalt]
    # A gap that costs a letter is not the item.
    falsch = "kenan.yilmaz@ musterirma.example"
    assert unabhaengiger_rest(eintrag, [(BOX, falsch)], [(BOX, falsch)]) == []


def test_gegen_die_wahrheit_gerichtet_nicht_gegen_die_erste_lesung():
    """The recogniser splits the words differently once the neighbouring ink is
    burned - "Tomasz Wisniewski" before, "TomaszWisniewski" after. That is still
    the name: the rest is judged against the ground truth, as the front-end's own
    re-read is. A first reading that insisted on its own word forms reported no
    claim here and left a plainly readable name at exit 0."""
    eintrag = {"typ": "FULL_NAME", "text": "Tomasz Wiśniewski"}
    vor = [((75, 249, 211, 266), "Tomasz Wisniewski")]
    nach = [((76, 250, 213, 267), "TomaszWisniewski")]
    assert unabhaengiger_rest(eintrag, vor, nach) == ["TomaszWisniewski"]
    # One word left is a rest: the surname stands intact inside "Schulze".
    schulz = {"typ": "FULL_NAME", "text": "Katharina Schulz"}
    assert unabhaengiger_rest(schulz, [(BOX, "Katharina Schulz")], [(BOX, "Kathrin Schulze")]) == [
        "Kathrin Schulze"
    ]


def test_nur_was_die_kontrolle_liest_ist_ein_anspruch():
    """Read before as the first name only: the reader never proved the surname,
    so a surname it reads after the burn makes no claim."""
    eintrag = {"typ": "FULL_NAME", "text": "Kenan Yılmaz"}
    assert unabhaengiger_rest(eintrag, [(BOX, "Kenan")], [(BOX, "Yilmaz")]) == []


def test_die_gleiche_zeile_woanders_ist_nicht_der_rest_dieses_items():
    """One scene carries the same name twice: a share entry and the file named
    after her. A line elsewhere carries the name words all the same - it is the
    file item's rest, not the share entry's."""
    eintrag = {"typ": "FULL_NAME", "text": "Anja Schröder"}
    eintrag_zeile = ((738, 285, 839, 302), "Anja Schroder")
    datei_zeile = ((739, 241, 965, 257), "Kundenliste_Anja_Schroeder.csv")
    assert unabhaengiger_rest(eintrag, [eintrag_zeile], [datei_zeile]) == []
    assert unabhaengiger_rest(eintrag, [eintrag_zeile], [eintrag_zeile]) == ["Anja Schroder"]


def test_teil_item_wird_an_seinem_kasten_geurteilt():
    datei = "Bewerbung_Anna-Lena_Fuchs.pdf"
    eintrag = {"typ": "FULL_NAME", "text": "Anna-Lena_Fuchs", "teil": [300, 420, 250, 262]}
    ueber_dem_kasten = [((295, 248, 520, 264), datei)]
    assert unabhaengiger_rest(eintrag, ueber_dem_kasten, ueber_dem_kasten) == [datei]
    # The same line over another column does not lie over the measured box.
    woanders = [((900, 248, 1200, 264), datei)]
    assert unabhaengiger_rest(eintrag, woanders, woanders) == []


def test_zahlenfragment_eines_langen_items_zaehlt():
    karte = {"typ": "CREDIT_CARD", "text": "5555 4444 3333 1111"}
    # After the burn the recogniser glues the first two groups onto the label -
    # no word of the item any more, but a digit run of it.
    rest = unabhaengiger_rest(karte, [(BOX, "5555 4444 3333 1111")], [(BOX, "Guthabenkarte 55554444")])
    assert rest == ["Guthabenkarte 55554444"]
    # A number under the item threshold carries no fragment claim.
    telefon = {"typ": "PHONE_NUMBER", "text": "040 000 12 345"}
    assert unabhaengiger_rest(telefon, [(BOX, "040 000 12 345")], [(BOX, "Durchwahl 040000")]) == []


# ------------------------------------------------------------------ through the axis

class _LeserSkript:
    """Duck-typed IndependentOcr stand-in: the pre-image first, then the written file."""

    verfuegbar = True

    def __init__(self, vor, nach):
        self._vor, self._nach, self._aufrufe = vor, nach, 0

    def zeilen_mit_kasten(self, _png):
        self._aufrufe += 1
        return self._vor if self._aufrufe == 1 else self._nach


class _LeserFehlt(_LeserSkript):
    verfuegbar = False


@pytest.fixture(scope="module")
def engine() -> Stage1LayoutOCREngine:
    return Stage1LayoutOCREngine(MODELS, intra_op_threads=8)


# A name that occurs in no corpus scene: the front-end reads nothing of it on any
# render, so the item is a no-claim item on every node.
_FREMDER_NAME = {"typ": "FULL_NAME", "text": "Quirin Holzmann"}
_GELESEN = [(BOX, "Quirin Holzmann")]


def _achse(tmp_path: Path, engine, items: list[dict], leser) -> dict:
    SZENEN[SZENE](Erwartungen(), tmp_path, SZENE)
    return detektor_achse(items, [], tmp_path / SZENE, engine,
                          classifier_fuer(MODELS), tmp_path, SZENE, unabhaengig=leser)


def test_unabhaengig_gelesen_ohne_burn_ist_recall_beleg(tmp_path: Path, engine):
    """The detector never claimed this name, so it never burned it. The reading is
    the recall evidence the write axis reports - on record, and the scene stays
    UNVOLLSTAENDIG: never clean, and never a burn failure of the product."""
    bericht = _achse(tmp_path, engine, [_FREMDER_NAME], _LeserSkript(_GELESEN, _GELESEN))
    befund = bericht["befunde"][0]
    assert befund["zustand"] == UNLESBAR, bericht
    assert befund["indep_lesbar"] == ["Quirin Holzmann"], bericht
    assert "leser" not in befund and "rest_lesbar" not in befund, bericht
    assert bericht["indep_recall"] == ["Quirin Holzmann"], bericht
    assert bericht["status"] == "UNVOLLSTAENDIG", bericht


def test_lesbarer_rest_ist_beleg_auch_ueber_einer_region(tmp_path: Path, engine):
    """An item beside a region the detector burned is still no-claim, and a region on
    the line does not promote the reading: a rest the reader still reads proves the
    burn did not cover that text. Evidence, and the scene stays unvollstaendig."""
    SZENEN[SZENE](Erwartungen(), tmp_path, SZENE)
    bild = Image.open(tmp_path / SZENE).convert("RGBA")
    puffer = SecurePixelBuffer.from_rgba_array(np.array(np.asarray(bild), copy=True))
    regionen = classifier_fuer(MODELS).classify(engine.run_on_buffer(puffer))
    redact = [r for r in regionen if r.action == "REDACT"]
    assert redact, "die Szene muss eine Region liefern, sonst prueft der Test nichts"
    r = redact[0]
    kasten = (r.x, r.y, r.x + r.w, r.y + r.h)
    lesung = [(kasten, "Quirin Holzmann")]
    bericht = detektor_achse([_FREMDER_NAME], [], tmp_path / SZENE, engine,
                             classifier_fuer(MODELS), tmp_path, SZENE,
                             unabhaengig=_LeserSkript(lesung, lesung))
    befund = bericht["befunde"][0]
    assert befund["zustand"] == UNLESBAR, bericht
    assert befund["indep_lesbar"] == ["Quirin Holzmann"], bericht
    assert bericht["indep_recall"] == ["Quirin Holzmann"], bericht
    assert bericht["status"] == "UNVOLLSTAENDIG", bericht


@pytest.mark.parametrize("leser", [
    None,
    _LeserFehlt([], []),
    _LeserSkript(_GELESEN, []),
    _LeserSkript([], _GELESEN),
])
def test_ohne_kontrolle_bleibt_unlesbar(tmp_path: Path, engine, leser):
    """No reader, an unavailable one, a reading only before, a reading only after:
    none of them proves a survivor, so none of them makes a claim."""
    bericht = _achse(tmp_path, engine, [_FREMDER_NAME], leser)
    assert bericht["befunde"][0]["zustand"] == UNLESBAR, bericht
    assert "indep_lesbar" not in bericht["befunde"][0], bericht
    assert bericht["status"] == "UNVOLLSTAENDIG", bericht


def test_der_unabhaengige_leser_lockert_kein_urteil(tmp_path: Path, engine):
    """An item the front-end judged itself is not read again: the name of the
    terminal scene is ENTFERNT, whatever a reader claims to see in the file."""
    erw = Erwartungen()
    SZENEN[SZENE](erw, tmp_path, SZENE)
    gelesen = [(BOX, "Maximilian von Bergmann")]
    bericht = detektor_achse(erw.dateien[SZENE], erw.bleibt_lesbar[SZENE], tmp_path / SZENE,
                             engine, classifier_fuer(MODELS), tmp_path, SZENE,
                             unabhaengig=_LeserSkript(gelesen, gelesen))
    befund = next(b for b in bericht["befunde"] if b["text"] == "Maximilian von Bergmann")
    assert befund["zustand"] == ENTFERNT, bericht
    assert bericht["indep_recall"] == [], bericht


def test_keine_muss_lesbar_zeile_traegt_ein_erwartetes_wort(tmp_path: Path):
    """The independent word match reads the whole written file. A string that has
    to stay readable must therefore carry no expected word and must not be an item
    as a whole - otherwise an honest survivor were indistinguishable from a false
    alarm of this rule."""
    for name, funktion in SZENEN.items():
        erw = Erwartungen()
        funktion(erw, tmp_path, name)
        for eintrag in erw.dateien[name]:
            for wort in item_wort_normen(eintrag):
                for zeile in erw.bleibt_lesbar[name]:
                    stuecke = str(zeile["text"]).split()
                    assert not any(traeger_einseitig({"text": stueck}, wort) for stueck in stuecke), (
                        name, wort, zeile["text"]
                    )
            for zeile in erw.bleibt_lesbar[name]:
                assert norm(str(zeile["text"])) != norm(str(eintrag["text"])), (name, zeile["text"])
