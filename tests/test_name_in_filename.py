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


# --------------------------------------------------------------------------- the shipped engine

def _engine_regions(tmp_path: Path, text: str, bars: str) -> list[dict]:
    """The regions the SHIPPED engine produces for one token with measured bars.

    The bars come from pixels in the image modes, so a token file has to carry them
    (an optional 7th field, "l:r;l:r") - without that the sub-token geometry cannot
    be driven headlessly at all.
    """
    import json
    import subprocess

    exe = ROOT / "build" / "bench" / "bench_eval.exe"
    if not exe.is_file():
        pytest.skip("bench_eval.exe not built")
    tok = tmp_path / "tok.tsv"
    tok.write_text(f"741\t169\t206\t13\t0\t0\t{text}\t{bars}\n", encoding="utf-8")
    out = tmp_path / "out.json"
    jobs = tmp_path / "jobs.tsv"
    jobs.write_text(f"tok\t{tok}\t{out}\n", encoding="utf-8")
    proc = subprocess.run([str(exe), str(jobs)], capture_output=True, text=True,
                          encoding="utf-8", errors="replace", timeout=300, cwd=str(exe.parent))
    assert proc.returncode == 0, proc.stderr
    return json.loads(out.read_text(encoding="utf-8"))["regions"]


def test_the_engine_redacts_a_file_name_whose_separator_the_ocr_lost(tmp_path: Path):
    """The shipped engine has to fail safe where the reference does.

    The recogniser read the first '_' as '/', so the name rule cannot run and the
    geometry has nothing to anchor. The engine used to return NO region at all here,
    which left 'Anna-Lena' and 'Fuchs' readable in the written file - the reference
    covered the whole word, the shipped engine did not.
    """
    regionen = _engine_regions(tmp_path, "Baverbung/nna-Lena_Fuchs.pdf", "808:814;882:887")
    assert len(regionen) == 1, regionen
    r = regionen[0]
    assert r["action"] == "REDACT" and r["data_type"] == "FULL_NAME"
    assert (r["x"], r["w"]) == (741, 206), "das ganze Wort muss gedeckt sein"


def test_the_engine_leaves_a_plain_document_file_name_readable(tmp_path: Path):
    """The fail-safe needs the picture to disagree with the text - and a name part."""
    assert _engine_regions(tmp_path, "Protokoll_KW45.pdf", "170:176") == []


def test_the_engine_still_places_a_consistent_file_name_between_its_separators(tmp_path: Path):
    """The unchanged path: two bars, two underscores, the name sits between them."""
    regionen = _engine_regions(tmp_path, "Bewerbung_Anna-Lena_Fuchs.pdf", "808:814;882:887")
    assert len(regionen) == 1, regionen
    assert regionen[0]["text"] == "Anna-Lena_Fuchs"
    assert regionen[0]["x"] == 815
