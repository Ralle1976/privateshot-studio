"""The parts of the Studio-export leak gate, each pinned on its own.

`studio_export_leak_gate.py` judges an export of the product with two recognisers
and a pixel proof. Its verdict is only as good as its parts: a job list that names
another style than the native export, a box not drawn where a reader saw the item,
a reading rule that calls a readable rest clean, a box rule that overlooks a line
that reads like an item beside every box. These tests pin each part on the smallest
input that can fail - no model, no native binary, no scene. The pixel rules are
pinned in `test_studio_export_pixel.py`, the verdict built from the parts on a stub
exporter in `test_studio_export_verdikt.py`, and against the real binary in the
tests there and in `test_bench_jobs.py`.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
for _pfad in (ROOT, ROOT / "benchmarks"):
    if str(_pfad) not in sys.path:
        sys.path.insert(0, str(_pfad))

import studio_export_jobs as jobs
import studio_export_lese_probe as probe
import studio_export_pixel as pixel
from app_capture_gatentechnik import norm
from testkorpus.daten import ANJA, ANNA, BIRTE, CLAUDIA, KATHARINA, PERSONEN, gruppen

NAME = {"typ": "NAME", "text": BIRTE.name}
# The front-end cuts large type into tokens, RapidOCR reads the line whole.
GESPLITTET = (((10, 20, 60, 46), "Birte"), ((64, 20, 118, 46), "Albrecht"))
GANZE_ZEILE = (((9, 19, 120, 47), "Birte Albrecht"),)
# Both readers misread the name: the front-end in two tokens, RapidOCR as a line.
FALSCH = (((10, 20, 60, 46), "Birta"), ((64, 20, 118, 46), "Albrechl"))
FALSCHE_ZEILE = (((9, 19, 120, 47), "Birta Albrechl"),)
UEBERLEBT = (((10, 20, 60, 46), "Birte"), ((64, 20, 118, 46), "Albrecht"))
BOX = [(6, 16, 122, 50)]

WEISS = (255, 255, 255, 255)


# The contract with the native export, read from its source: a token or a number
# that moves there fails here before it fails silently in a job list.
def _nativ() -> str:
    # StyleToken is in redaction_ops_style.cpp, constants in redaction_ops_pixel_ops.cpp and redaction_ops_box.cpp
    return (
        (ROOT / "src" / "native" / "redaction_ops_style.cpp").read_text(encoding="utf-8") + "\n" +
        (ROOT / "src" / "native" / "redaction_ops_pixel_ops.cpp").read_text(encoding="utf-8") + "\n" +
        (ROOT / "src" / "native" / "redaction_ops_box.cpp").read_text(encoding="utf-8")
    )


def test_stile_sind_die_tokens_des_exports():
    rumpf = _nativ().split("const char* StyleToken(RedactionStyle style)", 1)[1].split("\n}", 1)[0]
    assert set(re.findall(r'return "(\w+)"', rumpf)) == set(jobs.STILE)


def test_block_und_rand_sind_die_exports():
    # kDefaultPixelateBlock is in redaction_ops_pixel_ops.h
    pixel_ops = (ROOT / "src" / "native" / "redaction_ops_pixel_ops.h").read_text(encoding="utf-8")
    assert int(re.search(r"kDefaultPixelateBlock = (\d+)", pixel_ops).group(1)) == pixel.BLOCK
    # kDetectedBleedPx is in redaction_ops_box.h
    redaction_box = (ROOT / "src" / "native" / "redaction_ops_box.h").read_text(encoding="utf-8")
    assert int(re.search(r"kDetectedBleedPx = (\d+)", redaction_box).group(1)) == jobs.RAND


# Jobs: which boxes an export gets.


def test_zwei_leser_einer_zeile_sind_ein_kasten():
    auftraege = jobs.manuell_auftraege([GESPLITTET, GANZE_ZEILE], [NAME])
    assert [(a.achse, a.stil) for a in auftraege] == [("manuell", stil) for stil in jobs.STILE]
    assert [a.name for a in auftraege] == [f"manuell_{stil.lower()}" for stil in jobs.STILE]
    # The union of both readings, plus the bleed a careful user draws around the text.
    for auftrag in auftraege:
        assert auftrag.regionen == (jobs.Region(5, 15, 119, 36, "MANUAL_REDACTION", auftrag.stil),)


def test_was_kein_leser_liest_bekommt_keinen_kasten():
    lesung = (((300, 300, 420, 316), "Posteingang"),)
    assert jobs.vorkommen([lesung], NAME) == []
    assert all(a.regionen == () for a in jobs.manuell_auftraege([lesung], [NAME]))


def test_gleicher_name_anderer_ort_zweiter_kasten():
    unten = (((10, 300, 60, 326), "Birte"), ((64, 300, 118, 326), "Albrecht"))
    assert sorted(jobs.vorkommen([GESPLITTET, unten], NAME)) == [(10, 20, 118, 46), (10, 300, 118, 326)]


def test_gemessener_teil_brennt_an_seinem_kasten():
    eintrag = {**NAME, "teil": (40, 150, 60, 82)}
    assert jobs.vorkommen([GESPLITTET, GANZE_ZEILE], eintrag) == [(40, 60, 150, 82)]
    (auftrag,) = jobs.manuell_auftraege([GESPLITTET, GANZE_ZEILE], [eintrag], stile=("BLACKOUT",))
    assert auftrag.regionen == (jobs.Region(36, 56, 118, 30, "MANUAL_REDACTION", "BLACKOUT"),)


def test_ungedeckt_ist_was_die_kaesten_nicht_decken():
    mail = {"typ": "EMAIL", "text": BIRTE.mail}
    zeile = ((10, 60, 260, 84), BIRTE.mail)
    items = [NAME, mail]
    sauber = {"frontend": [*GESPLITTET, zeile], "indep": [*GANZE_ZEILE, zeile]}
    auftraege = jobs.manuell_auftraege(list(sauber.values()), items)
    assert jobs.ungedeckt(sauber, items, auftraege) == ([], [], [])

    # Both readers misread the name. The mailbox carries its surname, so the item
    # counts as boxed and the box goes around the mailbox: the name line stays out.
    falsch = {"frontend": [*FALSCH, zeile], "indep": [*FALSCHE_ZEILE, zeile]}
    auftraege = jobs.manuell_auftraege(list(falsch.values()), items)
    danebenv = [("frontend", BIRTE.name, "Albrechl"), ("frontend", BIRTE.name, "Birta"),
                ("indep", BIRTE.name, "Birta Albrechl")]
    assert jobs.ungedeckt(falsch, items, auftraege) == ([], [NAME], danebenv)
    assert all(a.regionen == (jobs.Region(6, 56, 258, 32, jobs.MANUELL, a.stil),) for a in auftraege)

    # Neither reader reads the name: the mailbox alone locates it, at the mailbox.
    blind = {name: [zeile] for name in falsch}
    auftraege = jobs.manuell_auftraege(list(blind.values()), items)
    assert jobs.ungedeckt(blind, items, auftraege) == ([], [NAME], [])

    # Without the mailbox nothing carries either item: no box, and the name line beside it.
    verloren = {name: [paar for paar in lesung if paar[1] != BIRTE.mail] for name, lesung in falsch.items()}
    auftraege = jobs.manuell_auftraege(list(verloren.values()), items)
    assert jobs.ungedeckt(verloren, items, auftraege) == (items, [], danebenv)


def test_ein_label_ist_kein_fremder_traeger():
    """A reader that reads the label with the value reads the item's own line: "Telefon:"
    before the number locates the number, it does not merely carry it."""
    telefon = {"typ": "PHONE_NUMBER", "text": ANNA.tel}
    zeile = ((10, 60, 260, 84), f"Telefon: {ANNA.tel}")
    auftraege = jobs.manuell_auftraege([[zeile]], [telefon])
    assert jobs.ungedeckt({"indep": [zeile]}, [telefon], auftraege) == ([], [], [])


def test_jobliste_traegt_absolute_pfade(tmp_path, monkeypatch):
    quelle = tmp_path / "quelle.png"
    quelle.write_bytes(b"")
    monkeypatch.chdir(tmp_path)
    (auftrag,) = jobs.manuell_auftraege([GESPLITTET, GANZE_ZEILE], [NAME], stile=("BLUR",))
    tsv = jobs.schreibe(Path("arbeits"), quelle, [auftrag, jobs.negativ_auftrag()])
    arbeits = tmp_path.resolve() / "arbeits"
    assert tsv.is_absolute()
    assert tsv.read_text(encoding="utf-8").splitlines() == [
        f"export\t{quelle.resolve()}\t{arbeits / 'manuell_blur.png'}",
        f"export\t{quelle.resolve()}\t{arbeits / 'negativ.png'}",
    ]
    assert (arbeits / "manuell_blur.png.regions").read_text(encoding="ascii") == "5 15 119 36 MANUAL_REDACTION BLUR\n"
    assert (arbeits / "negativ.png.regions").read_text(encoding="ascii") == ""


# Readings: what a line is allowed to mean.


def test_lesbar_in_der_box_ist_ueberlebt():
    befund = probe.kasten_befund([NAME], GESPLITTET, UEBERLEBT, BOX)
    assert befund["gelesen"] == [BIRTE.name]
    assert befund["ueberlebt"] == ["Albrecht", "Birte"]


def test_neben_der_box_gelesen_ist_kein_leck():
    nebenbei = (((300, 300, 420, 326), "Birte Albrecht"),)
    assert probe.kasten_befund([NAME], GESPLITTET, nebenbei, BOX) == {
        "gelesen": [BIRTE.name], "ueberlebt": [], "verschmiert": []}


def test_ohne_kontrolle_beweist_nichts():
    nichts = (((300, 300, 420, 316), "Posteingang"),)
    assert probe.kasten_befund([NAME], nichts, UEBERLEBT, BOX) == {"gelesen": [], "ueberlebt": [], "verschmiert": []}


def test_zeile_zaehlt_ab_der_haelfte_als_drin():
    box = [(0, 0, 100, 20)]
    assert probe.in_kasten((80, 0, 120, 20), box)
    assert probe.in_kasten((10, 10, 50, 30), box)
    assert not probe.in_kasten((81, 0, 121, 20), box)
    assert not probe.in_kasten((95, 0, 115, 20), box)


def test_ein_stueck_eines_wortes_ist_verschmiert():
    befund = probe.kasten_befund([NAME], GESPLITTET, (((64, 20, 118, 46), "Albrech"),), BOX)
    assert befund["ueberlebt"] == []
    assert befund["verschmiert"] == ["Albrech"]


def test_ein_zeichen_daneben_ist_verschmiert():
    befund = probe.kasten_befund([NAME], GESPLITTET, (((64, 20, 118, 46), "Albricht"),), BOX)
    assert befund["ueberlebt"] == []
    assert befund["verschmiert"] == ["Albricht"]


def test_eszett_als_B_ist_in_der_box_lesbar_und_verschmiert():
    # Both recognisers read the sharp s of large type as a capital B. The strict
    # rule counts the printed form as the street; for the smudged rule it is one
    # glyph off the street and two off its folded form.
    strasse = {"typ": "STREET", "text": KATHARINA.strasse}
    vor = (((10, 20, 150, 46), KATHARINA.strasse),)
    nach = (((10, 20, 150, 46), "BergstraBe 41"),)
    befund = probe.kasten_befund([strasse], vor, nach, BOX)
    assert befund["ueberlebt"] == ["BergstraBe 41"]
    assert befund["verschmiert"] == ["BergstraBe 41"]


def test_aehnlich_nennt_was_wie_das_item_liest():
    assert probe.aehnlich("BergstraBe 41", KATHARINA.strasse)
    assert probe.aehnlich("MusterstraBe", "Musterstraße 7")
    assert probe.aehnlich("Albrechl", "Albrecht")
    assert not probe.aehnlich("Schulberg 15", KATHARINA.strasse)


def test_aehnlich_verlangt_vier_fuenftel_der_zeile():
    """Alike in the ratio alone is not enough: the match has to fill four fifths of the
    line. A balance token carries one group of an IBAN, a quote line carries the name
    between a label and a time."""
    assert not probe.aehnlich("8.432.17", "4321")
    assert not probe.aehnlich("Zitat von Anja Schroder, 08:58", ANJA.name)


def test_liest_wie_nennt_die_zeile_und_ihre_stuecke():
    # The line with letters off, and a token of it, as the front-end cuts large type.
    assert probe.liest_wie("Birta Albrechl", NAME)
    assert probe.liest_wie("Birta", NAME) and probe.liest_wie("Albrechl", NAME)
    # A label or a time beside the words makes no other text of the item.
    assert probe.liest_wie("Zitat von Birte Albrecht, 08:58", NAME)
    assert probe.liest_wie(f"Telefon: {ANNA.tel}", {"typ": "PHONE_NUMBER", "text": ANNA.tel})
    # A mailbox carries the surname without reading like the name; a control does neither.
    assert not probe.liest_wie(BIRTE.mail, NAME)
    assert not probe.liest_wie("Posteingang", NAME)


def test_ein_postfach_liest_nicht_wie_der_name():
    """Some mailboxes of the corpus hold both words of their name, glued to the domain by
    a dot: one word, not the name. Split on punctuation alone, they would read like it."""
    mit_namen = [p for p in PERSONEN
                 if {norm(w) for w in p.name.split()} <= {norm(w) for w in re.split(r"[^\w]+", p.mail.lower())}]
    assert mit_namen
    for person in mit_namen:
        assert not probe.liest_wie(person.mail, {"typ": "NAME", "text": person.name})


def test_eine_zahlengruppe_ist_nicht_das_item():
    """The front-end reads the balance beside an IBAN as "8.432.17": four of those six
    characters are one group of the IBAN. That is not the IBAN misread."""
    assert "4321" in gruppen(CLAUDIA.iban).split()
    assert not probe.liest_wie("8.432.17", {"typ": "IBAN", "text": gruppen(CLAUDIA.iban)})


def test_ausserhalb_nennt_was_draussen_wie_ein_item_liest():
    danebenv = ((300, 300, 420, 326), "Birta Albrechl")
    drin = ((10, 20, 60, 46), "Birte")
    kontrolle = ((300, 340, 420, 356), "Posteingang")
    assert probe.ausserhalb([NAME], [danebenv, drin, kontrolle], BOX) == [(BIRTE.name, "Birta Albrechl")]
    assert probe.ausserhalb([NAME], [drin], BOX) == []


def test_ausschnitt_liest_sich_auf_bildpixel_zurueck(tmp_path):
    Image.new("RGBA", (60, 40), WEISS).save(tmp_path / "bild.png")
    gesehen: list[tuple[int, int]] = []

    def leser(png: Path):
        with Image.open(png) as stueck:
            gesehen.append(stueck.size)
        return [((9, 9, 30, 24), "Birte")]

    # The box with its 8 px margin: 56 x 36 image pixels, three times as large.
    assert probe.ausschnitt(tmp_path / "bild.png", (10, 10, 50, 30), leser) == [((5, 5, 12, 10), "Birte")]
    assert gesehen == [(168, 108)]


def test_ein_bleicher_rest_liest_erst_gestreckt(tmp_path):
    """Bars a shade off the paper: nothing for a reader of dark ink, ink once the grey
    range of the crop is stretched - what a viewer does with a zoomed blur box."""
    bild = Image.new("RGBA", (60, 40), WEISS)
    for x in range(20, 40, 4):
        for y in range(10, 30):
            bild.putpixel((x, y), (225, 225, 225, 255))
    bild.save(tmp_path / "bild.png")

    def leser(png: Path):
        with Image.open(png) as stueck:
            finster = sum(stueck.convert("L").histogram()[:33])
        return [((9, 9, 30, 24), "Rest")] if finster >= 200 else []

    kasten = (10, 10, 50, 30)
    assert probe.ausschnitt(tmp_path / "bild.png", kasten, leser) == []
    assert probe.ausschnitt(tmp_path / "bild.png", kasten, leser, gestreckt=True) == [((5, 5, 12, 10), "Rest")]
