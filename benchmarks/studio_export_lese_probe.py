"""Reading a burned box with both recognisers - at native size and magnified.

The export gate asks two recognisers that share nothing (the ONNX front-end of the
product and RapidOCR) the same question about every burned box: is anything left
of the expected items here? A reading is a claim only with a positive control: the
same reader, at the same size, has to read the item in the unburned source first.
A reader that sees nothing proves nothing (wave 8).

Two sizes per export: the whole file, and every burned box as a crop magnified
three times with a margin. The recognisers judge at their own input size, and a
word inside a small box reaches them as few strokes; the magnified crop is the
view a user gets from zooming into the export.

A blur box is read a third time: the same crop with its grey range stretched over
the full range. A blur does not delete ink, it spreads it. This reading is what
found the leak of the fixed blur radius: the 44 px name of the slide was readable
to an eye, both recognisers read nothing of it at 1x and at 3x, and stretched -
the contrast knob of a picture viewer - RapidOCR read the name again ("von
Bergmann" whole). The radius follows the height of the box since wave 20; with it
the same stretch reads nothing in any scene of the corpus. What the stretched
crop does not read is not proven unreadable to an eye; that limit is not this
gate's to set.

What counts as a readable rest of an item - the same rules for both readers:

  strict     `app_capture_unabhaengig.unabhaengiger_rest`: a line over the item's
             control line that carries one of its significant words (or a 6+ digit
             run of a 12+ digit item), a measured part at its own box. A sharp s the
             reader prints as a capital B carries its word.
  smudged    `mbert_pass.fuzzy_treffer`: a word at least half inside a burned box
             that is a piece of an expected form, or one glyph off it. Blur and
             pixelate smear ink instead of deleting it, and a smeared word is read
             with a letter or two off - the strict rule would call that clean.
             Counted on the folded and on the unfolded item: the fold writes a
             sharp s as two letters, and a recogniser's capital B for it is one
             glyph off the street and two off its folded form.
  anchored   a key the front-end only reads up to its provider prefix: a line that
             prints the prefix again - at its start, as the front-end reads the key,
             or behind the label in front of it, as a line reader prints it.

The control is the strict rule run source against source: `unabhaengiger_rest`
with the pre-image on both sides returns the control lines themselves, the
reader's own proof that it reads the item. A box is only judged where that proof
exists; the caller turns a box without any into an open point, never into clean.

Both rules look inside the burned boxes only. A line at least half inside a box
is the burn's business; a readable item beside every box was never covered, and
that is a claim about the detector or the user's box, not about the ink a burn
left behind. The scope is what makes the claim exact: zero readable tokens
*inside* the redacted boxes. `ausserhalb` names what reads like an item beside the
boxes - its words as words of the line, or the whole line or one of its significant
words with letters off (`liest_wie`). Over an
export it is evidence for the report; over the source readings it says whether
the gate's own boxes cover the item (`studio_export_jobs.ungedeckt`).

The strict rule is exact on purpose, with one printed form it counts as the word:
both recognisers read the sharp s of large type as a capital B ("BergstraBe 41"),
which no fold turns into the item. Without that form the item gets no control, and
with no control no box - two streets of the zoomed table had none. The smudged
rule has it inside a box all the same.
"""
from __future__ import annotations

import re
import sys
import tempfile
from difflib import SequenceMatcher
from pathlib import Path
from typing import Callable

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from app_capture_gatentechnik import MIN_WORT, item_normen, item_wort_normen, norm
from app_capture_schreib_achse import lesen
from app_capture_unabhaengig import Kasten, Lesung, unabhaengiger_rest
from independent_ocr import IndependentOcr
from mbert_pass import fuzzy_treffer
from PIL import Image, ImageOps

from src.pipeline.key_rescue import praefix_treffer
from src.pipeline.ocr_engine import Stage1LayoutOCREngine

# A reader turns a PNG into lines: their boxes in image pixels and their text as read.
Leser = Callable[[Path], Lesung]

RAND = 8       # margin around a box in its magnified crop, in image pixels
MASSSTAB = 3   # magnification of that crop


def frontend_leser(engine: Stage1LayoutOCREngine) -> Leser:
    """The product's own ONNX front-end; every token is a line of its own."""
    def lese(png: Path) -> Lesung:
        return [((t.x, t.y, t.x + t.w, t.y + t.h), t.text) for t in lesen(png, engine)]
    return lese


def unabhaengig_leser(ocr: IndependentOcr) -> Leser:
    """RapidOCR: line boxes and line text, a different model family."""
    return ocr.zeilen_mit_kasten


def ausschnitt(png: Path, kasten: Kasten, leser: Leser, gestreckt: bool = False) -> Lesung:
    """The reading of one box, magnified and mapped back to image pixels.

    `gestreckt`: the same crop in grey, its grey range stretched over the full range.
    """
    with Image.open(png) as bild:
        x0, y0 = max(kasten[0] - RAND, 0), max(kasten[1] - RAND, 0)
        x1, y1 = min(kasten[2] + RAND, bild.width), min(kasten[3] + RAND, bild.height)
        stueck = bild.convert("RGBA").crop((x0, y0, x1, y1))
        stueck = stueck.resize((stueck.width * MASSSTAB, stueck.height * MASSSTAB), Image.LANCZOS)
        if gestreckt:
            stueck = ImageOps.autocontrast(stueck.convert("L"), cutoff=1)
        with tempfile.TemporaryDirectory() as tmp:
            pfad = Path(tmp) / "ausschnitt.png"
            stueck.save(pfad)
            gelesen = leser(pfad)
    return [((k[0] // MASSSTAB + x0, k[1] // MASSSTAB + y0, k[2] // MASSSTAB + x0, k[3] // MASSSTAB + y0), zeile)
            for k, zeile in gelesen]


def in_kasten(kasten: Kasten, boxen: list[Kasten]) -> bool:
    """The line lies at least half inside one of the burned boxes."""
    flaeche = (kasten[2] - kasten[0]) * (kasten[3] - kasten[1])
    for b in boxen:
        dx, dy = min(kasten[2], b[2]) - max(kasten[0], b[0]), min(kasten[3], b[3]) - max(kasten[1], b[1])
        if dx > 0 and dy > 0 and 2 * dx * dy >= flaeche:
            return True
    return False


# How much of a line and of an item have to match, character for character in order,
# for the report to set the two side by side.
AEHNLICH = 0.8


def aehnlich(zeile: str, text: str) -> bool:
    """A line that reads like the item without being it: evidence, never a verdict.

    The two are `AEHNLICH` alike, and the match fills that share of the line as well.
    The second clause keeps a longer line that happens to carry one group of an
    IBAN's digits - a balance beside it - from passing as the IBAN misread.
    """
    zeile, text = norm(zeile), norm(text)
    treffer = sum(block.size for block in SequenceMatcher(None, zeile, text).get_matching_blocks())
    return 2 * treffer >= AEHNLICH * (len(zeile) + len(text)) and treffer >= AEHNLICH * len(zeile)


def liest_wie(zeile: str, eintrag: dict) -> bool:
    """A line that reads like the item: its words as whole words of the line - a label
    or a time beside them makes no other text of it - or the line, or a token of it,
    being the item or one of its significant words with letters off. A mailbox keeps a
    name glued to its domain and does not read like it."""
    text = str(eintrag["text"])
    woerter = {norm(wort) for wort in re.findall(r"[\w@.-]+", zeile)} - {""}
    if all(norm(wort) in woerter for wort in text.split()):
        return True
    return any(aehnlich(zeile, form) for form in (text, *item_wort_normen(eintrag)))


def traegt_anker(zeile: str, anker: str) -> bool:
    """The line prints the key's provider prefix again, as a word of its own.

    The front-end reads the key as one token. A line reader prints the label in
    front of it ("Artefakt-Schluessel: ghp_...") and read the key all the same.
    """
    return any(praefix_treffer(wort, anker) for wort in re.findall(r"[\w@.+-]+", zeile))


def ausserhalb(eintraege: list[dict], lese_nach: Lesung, boxen: list[Kasten]) -> list[tuple[str, str]]:
    """The lines outside every box that read like an item, as (item, line)."""
    return [(str(eintrag["text"]), zeile) for kasten, zeile in lese_nach if not in_kasten(kasten, boxen)
            for eintrag in eintraege if liest_wie(zeile, eintrag)]


def _ungefaltet(eintrag: dict) -> set[str]:
    """The item and its long words lowercased, not folded: as the recogniser sees them."""
    text = str(eintrag["text"])
    formen = {text.lower()} | {wort.lower() for wort in text.split() if len(wort) >= MIN_WORT}
    formen.discard("")
    return formen


def _verschmiert(zeile: str, eintrag: dict) -> bool:
    bekannte, ungefaltet = item_normen(eintrag), _ungefaltet(eintrag)
    return any(fuzzy_treffer(norm(stueck), bekannte) or fuzzy_treffer(stueck.lower(), ungefaltet)
               for stueck in zeile.split())


def kasten_befund(eintraege: list[dict], lese_vor: Lesung, lese_nach: Lesung, boxen: list[Kasten]) -> dict:
    """What one reader still reads of the items; `gelesen` is the positive control.

    `lese_vor` and `lese_nach` are readings of the same size (the whole file, or
    the same magnified crop): source and export. `boxen` are the burned boxes that
    reading covers; only the lines inside them are judged.
    """
    innerhalb: Lesung = [paar for paar in lese_nach if in_kasten(paar[0], boxen)]
    gelesen, ueberlebt, verschmiert = [], [], []
    for eintrag in eintraege:
        anker = eintrag.get("praefix_anker")
        if anker:
            if not any(traegt_anker(zeile, anker) for _k, zeile in lese_vor):
                continue
            gelesen.append(str(eintrag["text"]))
            ueberlebt += [zeile for _k, zeile in innerhalb if traegt_anker(zeile, anker)]
            continue
        if not unabhaengiger_rest(eintrag, lese_vor, lese_vor):
            continue
        gelesen.append(str(eintrag["text"]))
        ueberlebt += unabhaengiger_rest(eintrag, lese_vor, innerhalb)
        verschmiert += [zeile for _k, zeile in innerhalb if _verschmiert(zeile, eintrag)]
    return {"gelesen": gelesen, "ueberlebt": sorted(set(ueberlebt)), "verschmiert": sorted(set(verschmiert))}
