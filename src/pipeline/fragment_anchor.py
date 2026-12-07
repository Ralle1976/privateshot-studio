"""Fragment anchor: a damaged piece of a name next to the mailbox that carries it.

Wave 8 measured the shape on the Windows node. In scene S18 (cloud share dialog)
the fallback front-end read the name `Tomasz Wisniewski` as the fragment `Toma=`
(x=76, y=255) and never read the item as a whole, so no rule started at it. The
mailbox in the same row was claimed and burned, the fragment lies outside every
region and stayed readable in the exported file. The leak gate reported it as
`PASS-II-LEAKS: [('Toma=', 'tomaszwisniewskibeispielhandelexample', 0.972)]` -
the first four letters of a surname in the clear.

No rule could close that by itself, because the fragment carries no structure of
its own: it is neither a name shape nor a mailbox nor a value behind a label. What
proves it is the neighbour. A mailbox is the one structured type whose local part
is derived from the person's name, so a claimed mailbox in the same printed row
is an anchor for the letters in front of it.

Three conditions, each with a measured reason:

1. **The token is damaged.** It carries a character no clean word of that shape
   has (`Toma=`, `Lau&eit`, `B~rburq`). Without this the rule would burn the
   interface word next to a role address (`Support` beside `support-team@...`),
   and a false alarm blackens user text.
2. **Its letter core is a proper prefix of the anchor's local part, four letters
   or more.** This is the leak gate's own dialect (`benchmarks/mbert_pass.py`,
   `fuzzy_treffer`): the same prefix test, the same length bound, so the detector
   and the gate that found the leak cannot drift apart. "Proper" keeps the whole
   local part out - a word that IS the local part is a different shape.
3. **It sits on the anchor's printed row, or on the line directly above or below
   it.** The proof is the neighbour, so the neighbour has to be the neighbour. A
   two-line contact entry prints the display name above the mailbox; wave 9
   deferred that shape because "one row" ended at the line's own height. The
   definition is geometric: the free vertical gap may be one line height, and the
   two boxes must share at least half of the narrower one's width - a damaged word
   in the row above but in another column is not this mailbox's neighbour.

What this rule does not claim: a cleanly read name next to a mailbox is not its
case (the name rules own that), a word two printed lines away is not covered, and
a claimed `FULL_NAME` is deliberately not an anchor - a name the model claimed can
itself be a false alarm, and anchoring on it would amplify one. The mailbox is
regex-proven (`src/pipeline/mailbox.py`), so the anchor cannot be a model error.

Mirror of `src/native/fragment_anchor.cpp`.
"""

from __future__ import annotations

from typing import List, Sequence, Tuple

from src.pipeline.redaction_region import RedactionRegion
from src.pipeline.text_compare import vergleichsnorm

# The gate's own bound (`mbert_pass.MIN_TREFFER_LAENGE`): a fragment shorter than
# four letters ("tim" inside "optimierung") carries too little signal.
MIN_FRAGMENT_BUCHSTABEN = 4

# Characters a clean word of a name's shape never carries. Every one of them is a
# glyph the recogniser emitted for something else in a measured reading
# (`Toma=`, `Lau&eit`, `B~rburq/nna-[enacFuch5.pdf`, `Kundenli#/<ac%chmedecc5v`).
# Ordinary punctuation - the comma of a name list, the hyphen of a double name,
# the dot and underscore of a file name, the slash of a date - is deliberately NOT
# in this set: those are clean words, and burning them is a false alarm.
BESCHAEDIGUNGS_ZEICHEN = frozenset("=~#%&<>[]{}|\\^*+?!\"§°")

# The free vertical space between fragment and anchor may be one line height: a
# two-line contact entry sets the display name directly above the mailbox.
MAX_ZEILEN_ABSTAND_FAKTOR = 1.0

# The two boxes must share at least half of the narrower one's width. A damaged
# word in the row above but in another column (a table's name column beside the
# mailbox column) is not the mailbox's neighbour.
MIN_WAAGERECHTE_UEBERLAPPUNG = 0.5

# The reasons the regions carry into the receipt. The two-line claim says so: the
# user sees that the anchor was the mailbox on the neighbour line, not the same
# printed row.
GRUND = "Namensfragment neben der Mailadresse, die es traegt (Anker: Mailadresse derselben Zeile)"
GRUND_NACHBARZEILE = (
    "Namensfragment auf der Nachbarzeile der Mailadresse, die es traegt "
    "(Anker: Mailadresse der Nachbarzeile)"
)


def personenteil(text: str) -> str | None:
    """The comparable form of the half of a mailbox that carries the person.

    The local part of `tomasz.wisniewski@beispielhandel.example` is
    `tomaszwisniewski`. The recogniser also writes the separator as a comma
    (`petra.nowak.,beispie.hande..exarnp.e`), which `mailbox.py` accepts as a
    damaged mailbox, so the comma cuts as well. A text with neither separator is
    not a mailbox this rule can read a person out of - `None`, never a guess.
    """
    kopf, trenner, _rest = str(text).partition("@")
    if not trenner:
        kopf, trenner, _rest = str(text).partition(",")
    if not trenner:
        return None
    return vergleichsnorm(kopf) or None


def ist_beschaedigt(text: str) -> bool:
    """Does the token carry a glyph that proves the recogniser lost something?"""
    return any(zeichen in BESCHAEDIGUNGS_ZEICHEN for zeichen in str(text))


def gleiche_zeile(a, b) -> bool:
    """Do two boxes sit on the same printed row?

    The vertical centres may differ by one line height at most: a share list row
    is one printed line, and a table cell that is merely close is not a neighbour.
    """
    return abs((a.y + 0.5 * a.h) - (b.y + 0.5 * b.h)) <= max(a.h, b.h)


def waagerecht_verbunden(a, b) -> bool:
    """Do two boxes share enough width to belong to the same visual column?

    At least half of the narrower box must overlap the other. A damaged word in
    the row above but in another column (a table's name column beside the mailbox
    column) is not the mailbox's neighbour.
    """
    ueberlappung = min(a.x + a.w, b.x + b.w) - max(a.x, b.x)
    return ueberlappung >= MIN_WAAGERECHTE_UEBERLAPPUNG * min(a.w, b.w)


def benachbarte_zeile(a, b) -> bool:
    """Same printed row, or the line directly above/below in the same column.

    A two-line contact entry prints the display name above the mailbox. The free
    vertical space between the boxes may be one line height; anything further away
    has no proof that it belongs to this mailbox.
    """
    if gleiche_zeile(a, b):
        return True
    if not waagerecht_verbunden(a, b):
        return False
    abstand = max(0.0, max(a.y, b.y) - min(a.y + a.h, b.y + b.h))
    return abstand <= MAX_ZEILEN_ABSTAND_FAKTOR * max(a.h, b.h)


def fragment_anker(
    tokens: Sequence,
    consumed: set,
    regionen: Sequence,
) -> List[Tuple[int, int]]:
    """`(fragment_index, anker_region_index)` for every fragment this rule claims.

    `regionen` are the regions the classifier and the rules before this one
    already produced; an anchor is one of them with `data_type == "EMAIL"` and
    `action == "REDACT"`. A learned release (`action == "SAFE"`) is never an
    anchor: the user told the program that this address may stay readable, and a
    name piece next to it is then his decision, not the rule's.

    The fragment's own tokens are returned, never the anchor's: a region that
    swallowed its anchor would short-circuit nothing here but would hide the
    anchor's own span from every rule that runs after it.
    """
    anker: List[Tuple[int, str]] = []
    for index, region in enumerate(regionen):
        if getattr(region, "data_type", "") != "EMAIL":
            continue
        if getattr(region, "action", "") != "REDACT":
            continue
        form = personenteil(getattr(region, "text", ""))
        if form:
            anker.append((index, form))
    if not anker:
        return []

    treffer: List[Tuple[int, int]] = []
    for index, tok in enumerate(tokens):
        if index in consumed or not ist_beschaedigt(tok.text):
            continue
        form = vergleichsnorm(tok.text)
        if sum(1 for zeichen in form if zeichen.isalpha()) < MIN_FRAGMENT_BUCHSTABEN:
            continue
        for anker_index, anker_form in anker:
            if not benachbarte_zeile(tok, regionen[anker_index]):
                continue
            if len(form) < len(anker_form) and anker_form.startswith(form):
                treffer.append((index, anker_index))
                break
    return treffer


def fragment_regionen(tokens: Sequence, consumed: set, regionen: Sequence) -> List[RedactionRegion]:
    """The claimed fragments as regions: the fragment's own box, never the anchor's.

    A region that swallowed its anchor would hide the anchor's own span from every
    rule that runs after it - and the anchor is already claimed.
    """
    neue: List[RedactionRegion] = []
    for index, anker_index in fragment_anker(tokens, consumed, regionen):
        tok = tokens[index]
        zweizeilig = not gleiche_zeile(tok, regionen[anker_index])
        neue.append(
            RedactionRegion(
                region_id=-1,
                x=tok.x,
                y=tok.y,
                w=max(1, tok.w),
                h=max(1, tok.h),
                text=tok.text,
                data_type="FULL_NAME",
                confidence=0.90,
                action="REDACT",
                reason=GRUND_NACHBARZEILE if zweizeilig else GRUND,
                token_ids=[index],
            )
        )
        consumed.add(index)
    return neue


