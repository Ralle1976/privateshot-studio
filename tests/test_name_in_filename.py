"""The name inside a file name: the rule that finds it and the geometry that places it.

The rule and the geometry are proved against the real corpus rendering: the corpus
draws 'Bewerbung_Anna-Lena_Fuchs.pdf' with the platform's own text engine, so the
expected pixel range of the name is known exactly (the width of the prefix measured
with the same engine) and the geometry has to find it in the rendered pixels.
"""

from __future__ import annotations

import sys
from pathlib import Path

import numpy as np
import pytest

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))
if str(ROOT / "benchmarks") not in sys.path:
    sys.path.insert(0, str(ROOT / "benchmarks"))

from src.pipeline.name_heuristics import is_name_shape_word
from src.pipeline.name_in_filename import (
    SubTokenName,
    detect_sub_token_name,
    find_separator_bars,
    split_parts,
    sub_token_pixel_range,
)

# --------------------------------------------------------------------------- the rule

def test_rule_finds_the_name_inside_the_file_name():
    name = detect_sub_token_name("Bewerbung_Anna-Lena_Fuchs.pdf", is_name_shape_word)
    assert name is not None, "der Name im Dateinamen wurde nicht erkannt"
    assert name.text == "Anna-Lena_Fuchs"
    assert "Bewerbung_Anna-Lena_Fuchs.pdf"[name.start:name.end] == name.text


def test_rule_finds_the_name_in_a_customer_list():
    name = detect_sub_token_name("Kundenliste_Anja_Schroeder.csv", is_name_shape_word)
    assert name is not None
    assert name.text == "Anja_Schroeder"


def test_rule_finds_the_name_when_it_comes_first():
    name = detect_sub_token_name("Anna-Lena_Fuchs_Bewerbung.pdf", is_name_shape_word)
    assert name is not None
    assert name.text == "Anna-Lena_Fuchs"


def test_rule_ignores_file_names_without_a_name():
    for text in ("Vertrieb_Q4_2026.xlsx", "Protokoll_KW45.pdf", "Rechnung_2026_4711.pdf"):
        assert detect_sub_token_name(text, is_name_shape_word) is None, text


def test_rule_needs_two_name_parts():
    """One name part alone is a guess - 'Protokoll_Anna.pdf' is not proof of a name."""
    assert detect_sub_token_name("Bewerbung_Anna.pdf", is_name_shape_word) is None


def test_rule_ignores_words_without_an_underscore():
    assert detect_sub_token_name("Anna-Lena Fuchs", is_name_shape_word) is None


def test_split_parts_cuts_the_file_extension():
    parts = split_parts("Bewerbung_Anna-Lena_Fuchs.pdf")
    assert [part for part, _s, _e in parts] == ["Bewerbung", "Anna-Lena", "Fuchs"]
    assert parts[-1][2] == 25, "die Endung gehoert nicht zum Namen"


def test_split_parts_keeps_a_leading_dot():
    """Die Endung wird nur abgeschnitten, wenn ein Stamm davor steht. Die Engine
    schneidet nur hinter einem Punkt mit Stamm ('.pdf' bleibt '.pdf'), also muss
    die Referenz dasselbe lesen - sonst haetten die beiden Seiten verschiedene
    Teile fuer dasselbe Wort."""
    parts = split_parts("Anna-Lena_.pdf")
    assert [part for part, _s, _e in parts] == ["Anna-Lena", ".pdf"]


def test_verschmolzenes_token_behaelt_die_trennerbalken():
    """Zwei Ziffernfragmente werden nach dem Merge ein Token. Die Balken gehoeren zu
    dem Token, das bleibt: die Engine misst die verschmolzenen Token, und ein neu
    gebautes Token traegt keine Balken - die Dateinamen-Regel liefe an ihm nie."""
    from src.pipeline.ocr_engine import (
        _annotate_separator_bars,
        _merge_split_numeric_tokens,
        OCRToken,
    )

    pixels = np.full((40, 90, 4), 255, dtype=np.uint8)
    for start in (14, 24, 44, 64):
        pixels[13:15, start:start + 3, :3] = 20     # die Buchstaben ueber der Grundlinie
    pixels[16, 34:42, :3] = 20                      # der Trenner unter dem Wort

    erstes = OCRToken(0, "12_3", 10, 10, 20, 12, 0.9, 0, 0)
    zweites = OCRToken(1, "456", 34, 10, 20, 12, 0.9, 0, 0)
    verschmolzen = _merge_split_numeric_tokens([erstes, zweites])
    assert len(verschmolzen) == 1, "die Fragmente muessen verschmelzen"
    gemessen = _annotate_separator_bars(verschmolzen, pixels)
    assert gemessen[0].sep_bars, "das verschmolzene Token muss die Balken behalten"


def test_die_balken_werden_nach_dem_merge_gemessen():
    """Die Reihenfolge IST die Regel.

    Misst man vor dem Merge, verliert das verschmolzene Token seine Balken - der
    Merge baut es neu - und die Dateinamen-Regel laeuft an ihm nie. Die Engine
    misst die verschmolzenen Token (privateshot_inference.cpp), also muss die
    Referenz in derselben Reihenfolge messen.
    """
    quelle = (ROOT / "src" / "pipeline" / "ocr_engine.py").read_text(encoding="utf-8")
    assert "_annotate_separator_bars(_merge_split_numeric_tokens(tokens), rgba)" in quelle, (
        "die Balken muessen nach dem Merge gemessen werden"
    )


# --------------------------------------------------------------------------- the geometry

def _bild() -> np.ndarray:
    """A small picture: a text line, an underscore below it and a descender under a letter.

    Row 4 is the baseline (many separate strokes), row 5 carries the underscore and the
    descender of the 'g'. The 'g' has ink above the baseline, the underscore has not -
    that is what tells the two apart.
    """
    bild = np.full((12, 60, 4), 255, dtype=np.uint8)
    for start in list(range(4, 28, 4)) + list(range(44, 56, 4)):   # a row of letters
        bild[3:5, start : start + 2, :3] = 20
    bild[5, 30:38, :3] = 20    # the underscore: a wide bar, nothing above it
    bild[5, 6:9, :3] = 20      # the descender of a 'g': narrow, and ink above it
    bild[3, 6:9, :3] = 20      # the body of the 'g'
    return bild


def test_geometry_finds_the_separator_bar():
    bars = find_separator_bars(_bild(), 0, 0, 60, 12)
    assert bars == [(30, 37)], bars


def test_geometry_ignores_the_descender():
    """The tail of a 'g' is ink below the baseline too - but it hangs under its letter."""
    bars = find_separator_bars(_bild(), 0, 0, 60, 12)
    assert not any(left <= 6 and right >= 8 for left, right in bars), bars


def test_geometry_needs_a_picture():
    assert find_separator_bars(np.full((4, 4, 4), 255, dtype=np.uint8), 0, 0, 4, 4) == []


def test_pixel_range_places_the_name_between_two_separators():
    text = "Bewerbung_Anna-Lena_Fuchs.pdf"
    name = SubTokenName(start=10, end=25, text="Anna-Lena_Fuchs")
    bars = [(10, 17), (88, 95)]
    links, rechts = sub_token_pixel_range(text, name, bars, 0, 200)
    assert links == 18, "der Name beginnt hinter dem ersten Trenner"
    assert rechts == 202, "ohne rechten Trenner laeuft die Box bis zum Wortende"


def test_pixel_range_stops_at_the_next_separator():
    text = "Anna-Lena_Fuchs_Bewerbung.pdf"
    name = SubTokenName(start=0, end=15, text="Anna-Lena_Fuchs")
    bars = [(10, 17), (88, 95)]
    links, rechts = sub_token_pixel_range(text, name, bars, 0, 200)
    assert links == -2, "ohne linken Trenner bleibt nur das Wortende mit Rand"
    assert rechts == 87, "der Name endet vor dem zweiten Trenner"


def test_pixel_range_refuses_when_the_bars_do_not_match_the_text():
    """A picture whose bars do not match the text cannot prove a position."""
    name = SubTokenName(start=10, end=25, text="Anna-Lena_Fuchs")
    assert sub_token_pixel_range("Bewerbung_Anna-Lena_Fuchs.pdf", name, [(10, 17)], 0, 200) is None
    assert sub_token_pixel_range("Bewerbung_Anna-Lena_Fuchs.pdf", name, [], 0, 200) is None


# --------------------------------------------------------------------------- the corpus rendering

def test_rendered_file_name_places_the_name_exactly(tmp_path: Path):
    """The real rendering: the name must land exactly between the separators."""
    from testkorpus.daten import SEGOE14, Blatt, speichern
    from testkorpus.gdi import text_breite

    text = "Bewerbung_Anna-Lena_Fuchs.pdf"
    blatt = Blatt(400, 60, (255, 255, 255))
    blatt.text(10, 10, text, SEGOE14, farbe=(30, 30, 40))
    speichern(blatt, tmp_path / "datei.png")

    from PIL import Image

    pixels = np.asarray(Image.open(tmp_path / "datei.png").convert("RGBA"))
    breite = text_breite(text, SEGOE14)
    erwartet_links = 10 + text_breite("Bewerbung_", SEGOE14)
    erwartet_rechts = 10 + text_breite("Bewerbung_Anna-Lena_Fuchs", SEGOE14)

    bars = find_separator_bars(pixels, 10, 10, breite, 40)
    assert len(bars) == 2, f"zwei Trenner erwartet, gefunden: {bars}"

    name = detect_sub_token_name(text, is_name_shape_word)
    assert name is not None
    links, rechts = sub_token_pixel_range(text, name, bars, 10, breite)
    # The position is anchored to the MEASURED separator, not to a metric
    # estimate - that is the exact claim. The metric comparison is a
    # cross-check with a small tolerance: glyph hinting differs per platform
    # (the wave-4 handover documents that nodes rasterise differently), so
    # exact equality there is platform-fragile. The right edge runs to the
    # word end: the second '_' belongs to the name itself ('Anna-Lena_Fuchs'),
    # so no separator anchors the right side.
    assert links == bars[0][1] + 1, f"{links} nicht hinter dem ersten Trenner {bars[0][1] + 1}"
    assert abs(links - erwartet_links) <= 2, f"{links} vs Metrik {erwartet_links}"
    assert rechts >= erwartet_rechts - 2, f"{rechts} vs Metrik {erwartet_rechts}"


# --------------------------------------------------------------------------- the lost separator

def test_a_lost_separator_still_redacts_the_whole_word():
    """The recogniser read the first '_' as '/': the picture keeps two bars, the
    text keeps one underscore, so the name rule cannot run and the geometry has
    nothing to anchor. The caller has to fail safe on the whole word - that is
    the S18 corpus leak ('Baverbung/nna-Lena_Fuchs.pdf')."""
    from src.pipeline.ocr_engine import OCRToken
    from src.pipeline.pii_classifier import GLiNERLayoutPIIClassifier

    clf = GLiNERLayoutPIIClassifier(ROOT / "models", intra_op_threads=2)
    tok = OCRToken(0, "Baverbung/nna-Lena_Fuchs.pdf", 741, 169, 206, 13, 0.97, 0, 0)
    tok.sep_bars = [(808, 814), (882, 887)]
    regionen = clf.classify([tok])
    treffer = [r for r in regionen if r.data_type == "FULL_NAME" and r.action == "REDACT"]
    assert len(treffer) == 1, [(r.text, r.action) for r in regionen]
    assert treffer[0].x == tok.x and treffer[0].w == tok.w, "das ganze Wort muss gedeckt sein"


def test_a_consistent_file_name_without_a_name_stays_readable():
    """The fail-safe needs the picture to disagree with the text: a document file
    name whose bars match its underscores is still not a name."""
    from src.pipeline.ocr_engine import OCRToken
    from src.pipeline.pii_classifier import GLiNERLayoutPIIClassifier

    clf = GLiNERLayoutPIIClassifier(ROOT / "models", intra_op_threads=2)
    tok = OCRToken(0, "Protokoll_KW45.pdf", 100, 40, 150, 13, 0.97, 0, 0)
    tok.sep_bars = [(170, 176)]
    regionen = clf.classify([tok])
    assert not [r for r in regionen if r.data_type == "FULL_NAME"], [
        (r.text, r.action) for r in regionen
    ]
