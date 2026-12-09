"""The second reading of a file name's segment boxes: what it may claim, and what it may not.

The page reading destroys parts of a file name ('Bewerbung_/nnb[ynR_Fuchs.pdf'), and
a text rule on destroyed text cannot close that gap - a document name without a
person looks the same. These tests pin what the second reading is allowed to do:

  * it only runs where the geometry is provable (as many bars measured as the text
    carries underscores), and only where the first reading found no name;
  * it never overrides a part the isolated re-read confirms - a document word the
    page and the crop agree on stays what the page read;
  * the region stays anchored at the measured separator bars;
  * a part-of-word expectation of the corpus is judged by its measured box, so the
    right answer can be certified at all.

The readings themselves are stubs here: what the corpus pixels read is a measurement
(see the wave record), not something a unit test may assert on both platforms.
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

from app_capture_detector_axis import fehlalarme_fuer

from src.pipeline.name_in_filename import ohne_endung, segment_boxen
from src.pipeline.ocr_engine import OCRToken
from src.pipeline.post_passes import file_name_regions
from src.pipeline.redaction_region import RedactionRegion


def _token(text: str, x: int, y: int, w: int, h: int, bars: list[tuple[int, int]]) -> OCRToken:
    tok = OCRToken(0, text, x, y, w, h, 0.97, 0, 0)
    tok.sep_bars = bars
    return tok


def _leser(lesungen: list[list[str]], aufrufe: list[list[tuple[int, int]]] | None = None):
    def lesen(tok, boxen):
        if aufrufe is not None:
            aufrufe.append(list(boxen))
        return lesungen

    return lesen


# --------------------------------------------------------------------------- the geometry

def test_segment_boxen_legt_die_teile_zwischen_die_balken():
    boxen = segment_boxen(741, 234, [(820, 826), (901, 907)])
    assert boxen == [(741, 820), (827, 901), (908, 975)], boxen


def test_ohne_endung_schneidet_die_endung_ab():
    assert ohne_endung("Fuchs.pdf") == "Fuchs"
    assert ohne_endung("Bewerbung") == "Bewerbung"
    assert ohne_endung(".pdf") == ".pdf", "ohne Stamm davor bleibt die Endung stehen"


# --------------------------------------------------------------------------- the rule

def test_die_zweite_lesung_schliesst_den_zerstoerten_namen():
    """'kJndenliste_/nja_Schroedeccw': the page reading destroyed 'Anja', the
    isolated crop reads it - the region covers the name, anchored at the bars."""
    tok = _token("kJndenliste_/nja_Schroedeccw", 741, 242, 223, 14, [(822, 828), (860, 866)])
    regionen = file_name_regions(
        [tok], set(), _leser([["Qndenliste"], ["Anja"], ["Schroedeccw"]])
    )
    assert len(regionen) == 1, [(r.text, r.reason) for r in regionen]
    region = regionen[0]
    assert region.sub_token, "die Region muss an den Balken verankert sein"
    assert (region.x, region.x + region.w) == (829, 964), (region.x, region.w)
    assert region.text == "Anja_Schroedeccw"
    assert region.action == "REDACT"


def test_die_seitenlesung_steht_wo_die_isolierte_lesung_sie_bestaetigt():
    """'Bewerbung' reads as 'Bewerbung' on the page and in the crop: the page reading
    stands, so the word in front of the name is not claimed - even though the crop at
    twice its size misreads it as the name-shaped 'Bewerbunq'."""
    tok = _token("Bewerbung_/nnb[ynR_Fuchs.pdf", 741, 166, 234, 14, [(820, 826), (901, 907)])
    regionen = file_name_regions(
        [tok], set(), _leser([["Bewerbung", "Bewerbunq"], ["Anni-lna", "Anna-Lena"], ["Fuchs.pdf"]])
    )
    assert len(regionen) == 1, [(r.text, r.reason) for r in regionen]
    region = regionen[0]
    assert (region.x, region.x + region.w) == (827, 975), (region.x, region.w)
    assert region.text == "Anna-Lena_Fuchs"


def test_ein_einzelner_namensfoermiger_teil_bleibt_lesbar():
    """'Protokoll_KW45.pdf' is a document name: one name-shaped part is not a name."""
    tok = _token("Protokoll_KW45.pdf", 741, 204, 134, 14, [(800, 806)])
    regionen = file_name_regions([tok], set(), _leser([["Protokol|"], ["KW45.pdf"]]))
    assert regionen == [], [(r.text, r.reason) for r in regionen]


def test_ohne_leser_bleibt_das_wort_unberuehrt():
    """Without a reader the pass behaves exactly as before: nothing is claimed."""
    tok = _token("kJndenliste_/nja_Schroedeccw", 741, 242, 223, 14, [(822, 828), (860, 866)])
    assert file_name_regions([tok], set()) == []


def test_der_leser_wird_nur_bei_bewiesener_geometrie_gefragt():
    """More bars than underscores: the parts cannot be placed, the reader is not asked."""
    tok = _token("Wrtrie(Q4_2026.xlsx", 740, 128, 157, 14, [(795, 801), (822, 828)])
    aufrufe: list[list[tuple[int, int]]] = []
    regionen = file_name_regions([tok], set(), _leser([["Wrtrieb"], ["Q4"], ["2026.xlsx"]], aufrufe))
    assert aufrufe == [], aufrufe
    assert regionen == [], [(r.text, r.reason) for r in regionen]


def test_ein_leser_der_falsch_zaehlt_erzeugt_keine_region():
    tok = _token("kJndenliste_/nja_Schroedeccw", 741, 242, 223, 14, [(822, 828), (860, 866)])
    assert file_name_regions([tok], set(), _leser([["Anja"], ["Schroedeccw"]])) == []


def test_ein_wort_ohne_balken_wird_nie_gelesen():
    tok = _token("Anna-Lena_Fuchs", 10, 10, 100, 14, [])
    aufrufe: list[list[tuple[int, int]]] = []
    assert file_name_regions([tok], set(), _leser([["Anna-Lena"], ["Fuchs"]], aufrufe)) == []
    assert aufrufe == []


# --------------------------------------------------------------------------- the gate

def _region(x: int, y: int, w: int, h: int, text: str, sub_token: bool = True) -> RedactionRegion:
    return RedactionRegion(region_id=0, x=x, y=y, w=w, h=h, text=text, data_type="FULL_NAME",
                           confidence=0.9, action="REDACT", reason="Test", token_ids=[0],
                           sub_token=sub_token)


def test_eine_region_hinter_dem_trenner_ist_kein_fehlalarm():
    """The corpus measured the prefix box; a sub-token region behind the separator
    does not touch it, so the right answer is certifiable at all."""
    tok = _token("Bewerbung_/nnb[ynR_Fuchs.pdf", 741, 166, 234, 14, [(820, 826), (901, 907)])
    bleibt_lesbar = [{"text": "Bewerbung_", "teil": [740, 826, 166, 180]}]
    region = _region(827, 166, 148, 14, "Anna-Lena_Fuchs")
    assert fehlalarme_fuer(bleibt_lesbar, [tok], [region]) == []


def test_eine_region_ueber_dem_praefix_ist_ein_fehlalarm():
    tok = _token("Bewerbung_/nnb[ynR_Fuchs.pdf", 741, 166, 234, 14, [(820, 826), (901, 907)])
    bleibt_lesbar = [{"text": "Bewerbung_", "teil": [740, 826, 166, 180]}]
    region = _region(741, 166, 234, 14, "Bewerbung_/nnb[ynR_Fuchs.pdf")
    assert fehlalarme_fuer(bleibt_lesbar, [tok], [region]) == [
        "'Bewerbung_/nnb[ynR_Fuchs.pdf' deckt 'Bewerbung_'"
    ]


def test_der_failsafe_ueber_einem_verlorenen_trenner_ist_kein_fehlalarm():
    """'Baverbung/nna-Lena_Fuchs.pdf': the picture shows 2 bars, the text carries 1
    underscore - the geometry is unprovable, so the engine covers the whole word by
    the documented fail-safe. The corpus's readability expectation for the front
    cannot be judged there; the whole-word cover is the deliberate answer, not a
    misdetection. Measured on the Windows corpus reading (the PR CI gate went red
    on exactly these two regions)."""
    tok = _token("Baverbung/nna-Lena_Fuchs.pdf", 741, 166, 234, 14, [(820, 826), (901, 907)])
    bleibt_lesbar = [{"text": "Bewerbung_", "teil": [740, 826, 166, 180]}]
    region = _region(741, 166, 234, 14, "Baverbung/nna-Lena_Fuchs.pdf", sub_token=False)
    assert fehlalarme_fuer(bleibt_lesbar, [tok], [region]) == []


def test_ein_ganzes_wort_ueber_bewiesener_geometrie_bleibt_fehlalarm():
    """Bars and underscores agree: the geometry is provable, so a whole-word region
    is the wrong answer - the sub-token region behind the separator exists - and the
    fail-safe exemption must not swallow it, whatever flags the region carries."""
    tok = _token("Bewerbung_/nnb[ynR_Fuchs.pdf", 741, 166, 234, 14, [(820, 826), (901, 907)])
    bleibt_lesbar = [{"text": "Bewerbung_", "teil": [740, 826, 166, 180]}]
    region = _region(741, 166, 234, 14, "Bewerbung_/nnb[ynR_Fuchs.pdf", sub_token=False)
    assert fehlalarme_fuer(bleibt_lesbar, [tok], [region]) == [
        "'Bewerbung_/nnb[ynR_Fuchs.pdf' deckt 'Bewerbung_'"
    ]


def test_ein_ganzes_wort_wird_weiter_am_token_gerichtet():
    """An expectation without a measured box is judged at the token, as before."""
    tok = _token("Vertrieb_Q4_2026.xlsx", 740, 128, 157, 14, [(795, 801), (822, 828)])
    region = _region(740, 128, 157, 14, "Vertrieb_Q4_2026.xlsx")
    assert fehlalarme_fuer([{"text": "Vertrieb_Q4_2026.xlsx"}], [tok], [region]) == [
        "'Vertrieb_Q4_2026.xlsx' deckt 'Vertrieb_Q4_2026.xlsx'"
    ]


# --------------------------------------------------------------------------- the corpus

@pytest.mark.skipif(not (ROOT / "models" / "ocr_patch_recognizer.onnx").is_file(),
                    reason="ohne Modelle keine Lesung")
def test_die_kontrolle_bleibt_ohne_region(tmp_path: Path):
    """The control screen carries no personal data: with the second reading it must
    still produce no redaction at all - every region there is a false alarm."""
    from app_capture_kontrolle import pruefe_kontrolle
    from testkorpus import apps_leak

    from src.pipeline.ocr_engine import Stage1LayoutOCREngine

    engine = Stage1LayoutOCREngine(ROOT / "models", intra_op_threads=1)
    bericht = pruefe_kontrolle(apps_leak.c6_kreditrechner, ROOT / "models", tmp_path, engine,
                               "C6_Kreditrechner.png")
    assert bericht["status"] == "PASS", bericht
    assert bericht["fehlalarme"] == [], bericht
