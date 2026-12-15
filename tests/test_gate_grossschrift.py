"""Large type in the corpus gates: what the two Python recognisers print for it.

The native engine reads the zoomed table and the IDE line whole - 24 of 24 and 3
of 3 items. The Python readers of the gates do not. Both print a capital B for the
sharp s of a 26 px street ("BergstraBe 41" for "Bergstraße 41"), and no fold turns
the one into the other. The front-end cuts the key of the IDE line, and its
provider prefix comes back a glyph wrong ("ghR_" for "ghp_"); the independent
reader reads the key behind its label ("Artefakt-Schluessel: ghp_...").

Two rules let the gates judge such items all the same, and each is one printed
form wide: a sharp s read as a capital B carries its word - for the independent
reading, which judges what a reader still reads - and a key is located by the
product's own anchor rule. The write axis keeps its strict word comparison:
burning the street as the recogniser printed it leaves the house number beside
it, and the gate files what the number is read as after the burn as a leak. Every
rule is pinned with what it must refuse next to what it accepts - a gate that
forgives a second glyph would forgive the rest.
No model, no binary, no scene: the rules alone.
"""

from __future__ import annotations

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
for _pfad in (ROOT, ROOT / "benchmarks"):
    if str(_pfad) not in sys.path:
        sys.path.insert(0, str(_pfad))

import studio_export_jobs as jobs
import studio_export_lese_probe as probe
from app_capture_gatentechnik import scharfes_s_als_b
from app_capture_ink_gate import anker_regionen
from app_capture_schreib_achse import brennplan
from app_capture_unabhaengig import unabhaengiger_rest
from testkorpus.daten import ANJA, KATHARINA, SCHLUESSEL

from src.pipeline.ocr_engine import OCRToken

BOX = (10, 10, 200, 30)
STRASSE = {"typ": "ADRESSE", "text": KATHARINA.strasse}
GEDRUCKT = "BergstraBe 41"

# The GitHub-shaped key of the corpus, and the item the IDE line makes of it.
SCHLUESSEL_TEXT = SCHLUESSEL[1]
SCHLUESSEL_ITEM = {"typ": "API_KEY_SECRET", "text": SCHLUESSEL_TEXT, "praefix_anker": "ghp_",
                   "teil": (144, 571, 460, 584)}
# What the front-end makes of it: the key as one token, the prefix one glyph off.
VORNE_VERLESEN = "ghR_" + SCHLUESSEL_TEXT[4:]


def _token(text: str, x: int = 452, y: int = 464, w: int = 120, h: int = 25, token_id: int = 0) -> OCRToken:
    return OCRToken(token_id=token_id, text=text, x=x, y=y, w=w, h=h, confidence=0.9, line_id=0, block_id=0)


# A sharp s the recogniser prints as a capital B.


def test_die_druckform_ist_nur_die_mit_dem_grossen_b():
    assert scharfes_s_als_b(STRASSE) == {"bergstrabe": "bergstrasse"}
    # A name without the glyph has no printed form, and neither has its number.
    assert scharfes_s_als_b({"typ": "NAME", "text": KATHARINA.name}) == {}
    assert scharfes_s_als_b({"typ": "NAME", "text": ANJA.name}) == {}


def test_die_strasse_mit_b_ist_kontrolle_und_rest():
    # The reader that prints the street with a B read it: the control stands.
    assert unabhaengiger_rest(STRASSE, [(BOX, GEDRUCKT)], [(BOX, GEDRUCKT)]) == [GEDRUCKT]
    # Read right before the burn and with a B after it: that is the rest.
    assert unabhaengiger_rest(STRASSE, [(BOX, KATHARINA.strasse)], [(BOX, GEDRUCKT)]) == [GEDRUCKT]


def test_ein_zweites_zeichen_daneben_ist_nicht_die_strasse():
    assert unabhaengiger_rest(STRASSE, [(BOX, "Bergstrasae 41")], [(BOX, GEDRUCKT)]) == []
    assert unabhaengiger_rest(STRASSE, [(BOX, GEDRUCKT)], [(BOX, "Bergstrasae 41")]) == []
    # The printed form of one street carries no other.
    assert unabhaengiger_rest({"typ": "ADRESSE", "text": ANJA.strasse}, [(BOX, GEDRUCKT)], [(BOX, GEDRUCKT)]) == []


def test_die_strasse_mit_b_brennt_nicht():
    """The write axis burns a carrier only under the strict comparison. Burned as
    the printed form alone, the street's number stays beside the box and is read
    again after the burn as a token of its own - which the survivor rule, knowing
    no position, files as a leak (measured on the zoomed table of the corpus)."""
    plan = brennplan([_token("BergstraBe"), _token("41", x=580, w=30, token_id=1)], [STRASSE])
    assert plan["ungedeckt"] == [KATHARINA.strasse] and plan["regionen"] == []
    # Read right, the street burns as before.
    plan = brennplan([_token("Bergstraße"), _token("41", x=580, w=30, token_id=1)], [STRASSE])
    assert plan["ungedeckt"] == [] and plan["gelesen_normen"] == {"bergstrasse"}
    assert [r.text for r in plan["regionen"]] == ["Bergstraße"]


# A key behind its label, and a prefix a glyph off.


def test_der_anker_steht_auch_hinter_dem_label():
    zeile = f"Artefakt-Schluessel: {SCHLUESSEL_TEXT}"
    kasten, box = (18, 568, 465, 587), [(18, 560, 465, 595)]
    nichts = {"gelesen": [], "ueberlebt": [], "verschmiert": []}
    # A line reader that prints the label in front of the key read the key.
    assert probe.kasten_befund([SCHLUESSEL_ITEM], [(kasten, zeile)], [], box)["gelesen"] == [SCHLUESSEL_TEXT]
    assert probe.kasten_befund([SCHLUESSEL_ITEM], [(kasten, zeile)], [(kasten, zeile)], box)["ueberlebt"] == [zeile]
    # A label without the key is none: no control, no claim.
    assert probe.kasten_befund([SCHLUESSEL_ITEM], [(kasten, "Artefakt-Schluessel: N52OW")], [(kasten, zeile)], box) == nichts


def test_ein_anker_ein_zeichen_daneben_ist_der_schluessel():
    plan = brennplan([_token(VORNE_VERLESEN, x=144, y=571, w=316, h=13)], [SCHLUESSEL_ITEM])
    assert plan["ungedeckt"] == [] and plan["anker_items"] == [SCHLUESSEL_ITEM]
    assert [(r.x, r.y, r.w, r.h) for r in anker_regionen([_token(VORNE_VERLESEN, x=144, y=571, w=316, h=13)], [SCHLUESSEL_ITEM])] == [
        (144, 571, 316, 13)]
    # Two glyphs off is another word.
    plan = brennplan([_token("xyz_" + SCHLUESSEL_TEXT[4:], x=144, y=571, w=316, h=13)], [SCHLUESSEL_ITEM])
    assert plan["ungedeckt"] == [SCHLUESSEL_TEXT] and plan["regionen"] == []


def test_die_manuelle_box_des_schluessels_bleibt_die_zeile_ohne_label():
    # The reading rule forgives the label; the box is drawn where the key lies.
    zeile = [((18, 568, 465, 587), f"Artefakt-Schluessel: {SCHLUESSEL_TEXT}")]
    front = [((144, 571, 460, 584), VORNE_VERLESEN)]
    assert jobs.vorkommen([zeile, front], SCHLUESSEL_ITEM) == [(144, 571, 460, 584)]
