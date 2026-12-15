"""The independent reading of one ground-truth item, for the corpus gates' detector axis.

The detector axis (`app_capture_detector_axis.py`) re-reads the written file with the
same front-end that produced the regions. Where that front-end read nothing over an
item, it can neither prove the removal nor report a survivor: the item stays
UNLESBAR, the scene stays UNVOLLSTAENDIG, and a readable name can leave the gate
with exit 0 - the wave 8 blind spot, on the axis that measures the detector.

The independent reader (`independent_ocr.py`, a different model family) closes
exactly that gap and nothing else. This module states what that reader still reads
of an item: the same positive control per item as the sister columns - only a form
the reader demonstrably reads in the pre-image may make a claim about the written
file. A reader that reads nothing proves nothing; the claim stays with the caller.

What the reading proves, and what it does not. Readable residue the independent
reader sees is a fact about the written file, and it is reported as one. It is not
a burn verdict: the items this module reads are exactly the ones the front-end
never claimed, so the product never burnt them - a recall gap, the same finding the
write axis reports as "Beleg fuer die Fallback-Recall-Luecke, kein
Write-Path-Versagen". A readable rest also proves the region did not cover that
text (the burn is an opaque fill), so no line-level geometry can upgrade it: a
region over the name beside a mailbox overlaps the mailbox's line without touching
the mailbox. The verdict stays with the callers that measure what they can prove -
the ink over a measured box, the tokens of a read item.
"""

from __future__ import annotations

import sys
from pathlib import Path
from typing import List, Set, Tuple

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from app_capture_gatentechnik import (
    item_wort_normen,
    item_ziffern,
    norm,
    scharfes_s_als_b,
    traeger_einseitig,
    traeger_ohne_laengenschutz,
    ueberlappt,
    zahl_fragment_leck,
)

# One read line: its axis-aligned box (x0, y0, x1, y1) and its text as read.
Kasten = Tuple[int, int, int, int]
Lesung = List[Tuple[Kasten, str]]

# A digit run of a long number item: none of its words, but readable rest all the
# same. No comparison norm contains angle brackets, so it collides with no word.
ZAHL_LAUF = "<ziffernlauf>"


def _region(kasten: Kasten) -> dict:
    x0, y0, x1, y1 = kasten
    return {"x": x0, "y": y0, "w": x1 - x0, "h": y1 - y0}


def _uebereinander(a: Kasten, b: Kasten) -> bool:
    """Two read lines lie over each other. The burn moves no text, so what is left
    of an item lies where its control lay."""
    return ueberlappt(_region(a), [b[0], b[2], b[1], b[3]])


def unabhaengiger_rest(eintrag: dict, lese_vor: Lesung, lese_nach: Lesung) -> List[str]:
    """The lines the independent reader still reads of an item - before AND after the burn.

    Returns the surviving lines as read; empty means no claim. The caller reports
    them as what they are: the item is demonstrably still readable in the written
    file. See the module docstring for why that is evidence and not a verdict.

    The claim is positional and strict on both sides. A line of the pre-image that
    carries the item is the positive control: the reader demonstrably reads the
    item on this render, and the line's box is where the item lies. A line of the
    written file is the readable rest when it lies over a control line and carries
    what that line carried.

    Judged against the ground truth, not against the form of the first reading -
    the same rule as the front-end's own re-read: the recogniser splits the words
    differently once the neighbouring ink is burned ("Tomasz Wisniewski" before,
    "TomaszWisniewski" after), and that is still the name. The place keeps the
    items apart where one scene carries the same name twice (a share entry and
    the file named after her): a line elsewhere is not this item's rest.

    A measured part (`teil`) is judged at its own box instead: a line over the box
    must carry the part. A word item is judged by its significant words: a read
    word carries an expected word when it is that word or - from six characters
    up - contains it, the rule the shipped-engine gate searches with. A sharp s the
    reader prints as a capital B carries its word all the same
    (`scharfes_s_als_b`). A 6+ digit run of a 12+ digit item counts as well. No
    carrier composition and no word order: an independent reading has no token
    boxes to compose from.

    A line that is the item as a whole carries all of its words. The recogniser
    splits a long token with a gap - the 28 px mailbox of a video caption comes
    back as "name@ domain.example" - and neither piece is the mailbox. Judged by
    its pieces alone the reader neither proves it reads the item, nor reports it
    when it survives a burn.
    """
    text = str(eintrag["text"])
    teil = eintrag.get("teil")
    ziel = item_wort_normen(eintrag)
    if not teil and not ziel:
        return []

    def traegt(zeile: str) -> Set[str]:
        """What a read line carries of the item."""
        if teil:
            return {text} if traeger_ohne_laengenschutz({"text": zeile}, text) else set()
        stuecke = zeile.split()
        getragen = {norm(wort) for stueck in stuecke for wort in ziel
                    if traeger_einseitig({"text": stueck}, wort)}
        getragen |= {wort for druckform, wort in scharfes_s_als_b(eintrag).items()
                     if any(traeger_einseitig({"text": stueck}, druckform) for stueck in stuecke)}
        if norm(zeile) == norm(text):
            getragen |= set(ziel)
        # A long number is read as its groups before the burn and as a digit run
        # after it, glued onto its label: the item is the number, not one group.
        if item_ziffern(eintrag) and (getragen or zahl_fragment_leck([{"text": zeile}], eintrag)):
            getragen.add(ZAHL_LAUF)
        return getragen

    if teil:
        box = [int(w) for w in teil]

        def ueber_dem_item(lesung: Lesung) -> List[str]:
            return [zeile for kasten, zeile in lesung
                    if ueberlappt(_region(kasten), box) and traegt(zeile)]

        if not ueber_dem_item(lese_vor):
            return []
        return sorted(set(ueber_dem_item(lese_nach)))

    kontrolle: List[Tuple[Kasten, Set[str]]] = []
    for kasten, zeile in lese_vor:
        worte = traegt(zeile)
        if worte:
            kontrolle.append((kasten, worte))
    if not kontrolle:
        # The reader does not read the item on this render: its word about the
        # written file would be evidence without a control.
        return []
    rest = set()
    for kasten, zeile in lese_nach:
        worte = traegt(zeile)
        if any(worte & getragen and _uebereinander(kasten, andere)
               for andere, getragen in kontrolle):
            rest.add(zeile)
    return sorted(rest)
