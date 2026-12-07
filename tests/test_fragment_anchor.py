"""Fragment anchor: a damaged piece of a name next to the mailbox that carries it.

Wave 8 measured the shape on the Windows node and left it as the Wave-9 mandate:
in scene S18 the fallback front-end read `Tomasz Wisniewski` as the fragment
`Toma=`, the mailbox in the same row was claimed and burned, and the fragment
stayed readable in the exported file
(`PASS-II-LEAKS: [('Toma=', 'tomaszwisniewskibeispielhandelexample', 0.972)]`).

These tests pin the three conditions of the rule and its place in the classifier.
The corpus scene cannot demonstrate the rule on a Linux node - the PIL stand-in
renderer reads that row unreadably, so the scene reports `UNLESBAR` there and no
fragment of that shape exists to claim. The measured shape is therefore driven
with synthetic tokens through the real classifier, which is what the sibling rule
tests do (`test_key_rescue.py`, `test_name_in_filename.py`).
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from src.pipeline.fragment_anchor import (
    BESCHAEDIGUNGS_ZEICHEN,
    MIN_FRAGMENT_BUCHSTABEN,
    fragment_anker,
    ist_beschaedigt,
    personenteil,
)
from src.pipeline.ocr_engine import OCRToken
from src.pipeline.pii_classifier import GLiNERLayoutPIIClassifier
from src.pipeline.redaction_region import RedactionRegion

MODELS = ROOT / "models"

# The measured row of S18, as the fallback front-end read it. Invented data, the
# reserved `.example` TLD - the corpus writes the same shape.
NAME_FRAGMENT = "Toma="
MAIL = "tomasz.wisniewski@beispielhandel.example"


def tokens_for_line(words, y: int = 40, x0: int = 40, char_w: int = 8, gap: int = 9):
    """One OCR line; widths estimated per character like a real OCR pass."""
    out, x = [], x0
    for i, word in enumerate(words):
        width = max(8, char_w * len(word))
        out.append(OCRToken(i, word, x, y, width, 16, 0.97, 0, 0))
        x += width + gap
    return out


def tokens_two_lines(fragment: str, mail: str, fragment_y: int = 23,
                     mail_y: int = 47, x: int = 40):
    """A two-line contact entry: the damaged name on top, the mailbox below."""
    return [
        OCRToken(0, fragment, x, fragment_y, max(8, 8 * len(fragment)), 16, 0.97, 0, 0),
        OCRToken(1, mail, x, mail_y, max(8, 8 * len(mail)), 16, 0.97, 1, 0),
    ]


def anker_region(text: str, action: str = "REDACT", data_type: str = "EMAIL",
                 y: int = 40, h: int = 16, x: int = 200) -> RedactionRegion:
    return RedactionRegion(
        region_id=0, x=x, y=y, w=max(8, 8 * len(text)), h=h, text=text,
        data_type=data_type, confidence=0.9, action=action, reason="test",
        token_ids=[1],
    )


# ----------------------------------------------------------------- die Regel

def test_the_person_part_of_a_mailbox():
    assert personenteil(MAIL) == "tomaszwisniewski"


def test_the_recognisers_comma_cuts_the_person_part_too():
    """`mailbox.py` accepts a comma where the '@' was lost; the anchor reads it."""
    assert personenteil("petra.nowak.,beispie.hande..exarnp.e") == "petranowak"


def test_a_text_without_a_separator_is_no_anchor():
    """No separator, no person part - the rule guesses nothing."""
    assert personenteil("Freigabeliste") is None


def test_the_measured_fragment_carries_damage():
    assert ist_beschaedigt(NAME_FRAGMENT) is True


def test_ordinary_punctuation_is_not_damage():
    """A comma, a hyphen, a dot and a slash are clean words; burning them would
    be a false alarm."""
    for wort in ("Müller,", "Anna-Lena", "12.03.2024", "GmbH/Co", "Anja_Schroeder"):
        assert ist_beschaedigt(wort) is False, wort


def test_the_measured_row_is_claimed():
    """The Wave-8 measurement: fragment and mailbox on one printed row."""
    tokens = tokens_for_line([NAME_FRAGMENT, MAIL])
    regionen = [anker_region(MAIL)]
    assert fragment_anker(tokens, set(), regionen) == [(0, 0)]


def test_a_clean_word_next_to_a_role_address_stays_readable():
    """`Support` beside `support-team@...` is an interface word. Without the
    damage condition this rule would burn it."""
    tokens = tokens_for_line(["Support", "support-team@firma.example"])
    assert fragment_anker(tokens, set(), [anker_region("support-team@firma.example")]) == []


def test_a_fragment_as_long_as_the_person_part_stays_out():
    """A word that IS the local part is a different shape - not a piece of it."""
    tokens = tokens_for_line(["Info=", "info@firma.example"])
    assert fragment_anker(tokens, set(), [anker_region("info@firma.example")]) == []


def test_a_fragment_below_four_letters_stays_out():
    """The gate's own bound (`mbert_pass.MIN_TREFFER_LAENGE`): too little signal."""
    tokens = tokens_for_line(["To=", MAIL])
    assert fragment_anker(tokens, set(), [anker_region(MAIL)]) == []


def test_a_fragment_on_another_row_stays_out():
    """The proof is the neighbour, so it has to be the neighbour."""
    tokens = tokens_for_line([NAME_FRAGMENT], y=200)
    assert fragment_anker(tokens, set(), [anker_region(MAIL, y=40)]) == []


# ----------------------------------------------------- zweizeilige Zeilen

def test_a_fragment_on_the_line_above_the_mailbox_is_claimed():
    """A two-line contact entry: the display name on the first line, the mailbox
    on the second. The name line is the mailbox's neighbour, so the anchor reaches
    it - wave 9 deferred this shape because `gleiche_zeile` ends at one row."""
    tokens = tokens_two_lines(NAME_FRAGMENT, MAIL)
    assert fragment_anker(tokens, set(), [anker_region(MAIL, y=47, x=40)]) == [(0, 0)]


def test_a_fragment_on_the_line_below_the_mailbox_is_claimed():
    """The same entry with the mailbox printed first - a signature block."""
    tokens = tokens_two_lines(NAME_FRAGMENT, MAIL, fragment_y=71, mail_y=47)
    assert fragment_anker(tokens, set(), [anker_region(MAIL, y=47, x=40)]) == [(0, 0)]


def test_a_fragment_two_lines_away_stays_out():
    """Only the directly adjacent row is the neighbour. A word one printed line
    further away has no proof that it belongs to this mailbox."""
    tokens = tokens_two_lines(NAME_FRAGMENT, MAIL, fragment_y=15, mail_y=63)
    assert fragment_anker(tokens, set(), [anker_region(MAIL, y=63, x=40)]) == []


def test_a_fragment_in_another_column_stays_out():
    """A damaged word on the neighbouring row but in another column is not the
    mailbox's neighbour - the boxes have to share width."""
    tokens = tokens_two_lines(NAME_FRAGMENT, MAIL, fragment_y=23, mail_y=47, x=400)
    assert fragment_anker(tokens, set(), [anker_region(MAIL, y=47, x=40)]) == []


def test_a_two_line_fragment_that_is_not_a_prefix_stays_out():
    """Geometry alone never claims: the letter core still has to be a proper
    prefix of the mailbox's person part."""
    tokens = tokens_two_lines("Woma=", MAIL)
    assert fragment_anker(tokens, set(), [anker_region(MAIL, y=47, x=40)]) == []


def test_a_fragment_that_is_not_a_prefix_stays_out():
    tokens = tokens_for_line(["Woma=", MAIL])
    assert fragment_anker(tokens, set(), [anker_region(MAIL)]) == []


def test_a_learned_release_never_anchors():
    """The user told the program this address may stay readable."""
    tokens = tokens_for_line([NAME_FRAGMENT, MAIL])
    assert fragment_anker(tokens, set(), [anker_region(MAIL, action="SAFE")]) == []


def test_a_claimed_name_is_not_an_anchor():
    """A name the model claimed can itself be a false alarm; anchoring on it
    would amplify one. The mailbox is regex-proven, so it is the only anchor."""
    tokens = tokens_for_line([NAME_FRAGMENT])
    region = anker_region("Tomasz Wisniewski", data_type="FULL_NAME")
    assert fragment_anker(tokens, set(), [region]) == []


def test_a_claimed_fragment_is_not_claimed_twice():
    tokens = tokens_for_line([NAME_FRAGMENT, MAIL])
    assert fragment_anker(tokens, {0}, [anker_region(MAIL)]) == []


def test_the_rule_speaks_the_gates_dialect():
    """The gate found this leak with `mbert_pass.fuzzy_treffer` over
    `vergleichsnorm`; the detector uses the same norm and the same length bound,
    so the two cannot drift apart."""
    sys.path.insert(0, str(ROOT / "benchmarks"))
    from mbert_pass import MIN_TREFFER_LAENGE, fuzzy_treffer
    from second_ocr import normalize

    assert MIN_FRAGMENT_BUCHSTABEN == MIN_TREFFER_LAENGE
    # What the gate called a leak in S18 is what the rule now claims.
    assert fuzzy_treffer(normalize(NAME_FRAGMENT), {normalize(MAIL)}) is not None


# ------------------------------------------------------- im Klassifikator

@pytest.fixture(scope="module")
def clf() -> GLiNERLayoutPIIClassifier:
    return GLiNERLayoutPIIClassifier(MODELS, intra_op_threads=2)


def test_the_classifier_claims_the_fragment_of_the_measured_row(clf):
    """The whole path: the real classifier claims the mailbox, the rule claims
    the fragment next to it."""
    regionen = clf.classify(tokens_for_line([NAME_FRAGMENT, MAIL]))
    typen = {r.text: (r.data_type, r.action) for r in regionen}
    assert typen[MAIL] == ("EMAIL", "REDACT")
    assert typen[NAME_FRAGMENT] == ("FULL_NAME", "REDACT")


def test_the_classifier_claims_the_fragment_of_a_two_line_row(clf):
    """The whole path over the two-line shape: the mailbox is claimed on its own
    line, the fragment one line above it is claimed by the neighbour rule."""
    regionen = clf.classify(tokens_two_lines(NAME_FRAGMENT, MAIL))
    typen = {r.text: (r.data_type, r.action) for r in regionen}
    assert typen[MAIL] == ("EMAIL", "REDACT")
    assert typen[NAME_FRAGMENT] == ("FULL_NAME", "REDACT")


def test_the_two_line_region_says_why_it_is_there(clf):
    """The receipt has to name the anchor: a claim over an adjacent row says so
    instead of pretending the fragment sat on the mailbox's own line."""
    regionen = clf.classify(tokens_two_lines(NAME_FRAGMENT, MAIL))
    fragment = next(r for r in regionen if r.text == NAME_FRAGMENT)
    assert "Nachbarzeile" in fragment.reason


def test_the_region_covers_the_fragment_and_not_the_anchor(clf):
    """A region that swallowed its anchor would hide the anchor's own span."""
    regionen = clf.classify(tokens_for_line([NAME_FRAGMENT, MAIL]))
    fragment = next(r for r in regionen if r.text == NAME_FRAGMENT)
    assert fragment.token_ids == [0]
    assert fragment.w < 8 * len(MAIL)


def test_a_clean_row_claims_nothing_extra(clf):
    """The same row without damage: the mailbox is claimed, the word stays."""
    regionen = clf.classify(tokens_for_line(["Support", "support-team@firma.example"]))
    assert not [r for r in regionen if r.text == "Support"]


def test_the_control_screen_shape_stays_clean(clf):
    """The C6 calibration: garbled interface words are not names and have no
    mailbox anchor - the rule must not turn them into redactions."""
    tokens = tokens_for_line(["Rdchuld", "Lau&eit", "Kreditrechner"])
    assert not [r for r in clf.classify(tokens) if r.action in ("REDACT", "REVIEW")]


# ------------------------------------------------------------ nativer Spiegel

NATIVE_CPP = ROOT / "src" / "native" / "fragment_anchor.cpp"
NATIVE_H = ROOT / "src" / "native" / "fragment_anchor.h"
INFERENCE_CPP = ROOT / "src" / "native" / "privateshot_inference.cpp"


def _native_source() -> str:
    if not NATIVE_CPP.is_file():
        pytest.skip("native mirror not present")
    return NATIVE_CPP.read_text(encoding="utf-8")


def test_the_native_mirror_carries_the_same_damage_characters():
    """A drifting damage set is a rule that burns different words in the product
    than in the reference, so the two sets are compared, not merely spotted."""
    quelle = _native_source()
    treffer = re.search(r'kBeschaedigungsZeichen\s*=\s*"((?:[^"\\]|\\.)*)"', quelle)
    assert treffer, "the native damage set literal was not found"
    nativ = set(treffer.group(1).replace('\\"', '"').replace("\\\\", "\\"))
    assert nativ == set(BESCHAEDIGUNGS_ZEICHEN)


def test_the_native_mirror_carries_the_same_length_bound():
    quelle = _native_source()
    assert f"kMinFragmentBuchstaben = {MIN_FRAGMENT_BUCHSTABEN}" in quelle


def test_the_native_mirror_carries_the_same_row_geometry():
    """The two-line tolerance is geometry, and drifting geometry burns different
    words in the product than in the reference. The factors are pinned as
    literals in both sources, the self-test in the native carries the same cases."""
    from src.pipeline.fragment_anchor import (
        MAX_ZEILEN_ABSTAND_FAKTOR,
        MIN_WAAGERECHTE_UEBERLAPPUNG,
    )

    quelle = _native_source()
    assert f"kZeilenAbstandFaktor = {MAX_ZEILEN_ABSTAND_FAKTOR}" in quelle
    assert f"kUeberlappungAnteil = {MIN_WAAGERECHTE_UEBERLAPPUNG}" in quelle


def test_the_native_mirror_folds_the_same_way():
    """The detector and the gate that found the leak must agree on the comparable
    form, diacritics included. The native self-test pins the same three words this
    test pins on the Python side - `RunFragmentAnchorSelfTest` fails the build when
    the native norm drifts."""
    from src.pipeline.text_compare import vergleichsnorm

    erwartet = {"Müller": "muller", "Yılmaz": "yilmaz", "Straße": "strasse"}
    for wort, form in erwartet.items():
        assert vergleichsnorm(wort) == form
        assert f'Vergleichsnorm("{wort}") != "{form}"' in _native_source()


def test_the_native_engine_runs_the_rule_before_it_folds_the_regions():
    """The anchor is a claimed region, so the pass has to run after the
    classifier and the other rules - and before `FoldGluedLabelRegions` maps the
    regions back into the caller's token space."""
    if not INFERENCE_CPP.is_file():
        pytest.skip("native engine not present")
    quelle = INFERENCE_CPP.read_text(encoding="utf-8")
    assert "FragmentAnkerRegions" in quelle
    assert quelle.index("FragmentAnkerRegions") < quelle.index("FoldGluedLabelRegions(regions")


def test_the_native_mirror_has_a_self_test():
    """The parity convention of the sibling rule modules (`label_value.cpp`,
    `card_glue.cpp`): the native carries its own table, the Python test mirrors
    the same cases."""
    if not NATIVE_H.is_file():
        pytest.skip("native mirror not present")
    assert "RunFragmentAnchorSelfTest" in NATIVE_H.read_text(encoding="utf-8")
