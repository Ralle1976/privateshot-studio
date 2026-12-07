"""API-key rescue: the structural rule and its place in the classifier.

Scene S16 measured it: both OCR front-ends read the 'ghp_' prefix exactly and
garble the random body ('(' for 'O', '#' for 'Y'), so the clean-read secret
regex never matches and the key stayed readable in the redacted screenshot.
These tests drive the rule with deterministic fixtures derived from the corpus
key (no literal key sits in the repository) and the real classifier with
synthetic tokens.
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

from benchmarks.testkorpus.daten import SCHLUESSEL
from src.pipeline.key_rescue import detect_garbled_secret_word
from src.pipeline.ocr_engine import OCRToken
from src.pipeline.pii_classifier import GLiNERLayoutPIIClassifier

MODELS = ROOT / "models"


@pytest.fixture(scope="module")
def clf() -> GLiNERLayoutPIIClassifier:
    return GLiNERLayoutPIIClassifier(MODELS, intra_op_threads=2)


def _garbled(schluessel: str) -> str:
    """Splice recogniser confusion glyphs into the corpus key at fixed positions.

    The corpus key is generated from a fixed seed, so the garbled derivative is
    deterministic; no literal key material sits in this file.
    """
    body = list(schluessel[4:])
    body[3], body[9], body[15] = "(", "#", "&"
    return schluessel[:4] + "".join(body)


def _prefix_verwechselt(schluessel: str, position: int = 2, zeichen: str = "R") -> str:
    """Swap one glyph of the provider prefix, the way the Windows ONNX front-end
    read the S16 corpus key: 'ghp_' came back as 'ghR_'."""
    praefix = schluessel[:4]
    return praefix[:position] + zeichen + praefix[position + 1:] + schluessel[4:]


def tokens_for_line(words, y: int = 40, x0: int = 40, char_w: int = 8, gap: int = 9):
    """Build one OCR line; widths are estimated per character like a real OCR pass."""
    out, x = [], x0
    for i, word in enumerate(words):
        width = max(8, char_w * len(word))
        out.append(OCRToken(i, word, x, y, width, 16, 0.97, 0, 0))
        x += width + gap
    return out


# ------------------------------------------------------------------- die Regel

def test_the_measured_garble_is_rescued():
    """The S16 shape: prefix exact, body punctured - the rule has to claim it."""
    assert detect_garbled_secret_word(_garbled(SCHLUESSEL[1])) is True


def test_a_clean_key_counts_as_a_key_too():
    """The rescue is a superset of the regex path; clean keys are consumed
    first by the regex, so the rescue never fires twice for them."""
    assert detect_garbled_secret_word(SCHLUESSEL[1]) is True


def test_prose_after_a_prefix_stays_out():
    """The digit rule keeps hyphenated prose words out of the redaction."""
    assert detect_garbled_secret_word("sk-natural-language") is False


def test_a_short_body_stays_out():
    assert detect_garbled_secret_word("sk-delegation") is False


def test_the_digit_rule_keeps_letter_bodies_out():
    """An AWS-shaped body of pure letters is prose, not a key (assembled at
    runtime, so no literal access-key shape sits in the repository)."""
    buchstaben = "A" + "BCDEFGHIJKLMNOP"
    assert detect_garbled_secret_word("AKIA" + buchstaben) is False
    assert detect_garbled_secret_word("AKIA" + buchstaben + "4") is True


def test_words_without_a_known_prefix_stay_out():
    assert detect_garbled_secret_word("TOKEN_ABCDEFGHIJKLM9") is False


def test_a_body_below_the_charset_ratio_stays_out():
    """Punctuation noise beyond the confusion tolerance is not a key body."""
    assert detect_garbled_secret_word("ghp_" + "(" * 19 + "1") is False


def test_slack_family_rescues_with_the_shorter_body():
    # Synthetic shape assembled at runtime: no contiguous credential literal
    # in source (the public hygiene gate scans the working tree and history).
    body = "abcd-abcd-abcd-9"
    assert detect_garbled_secret_word("xoxp-" + body) is True


def test_a_garbled_prefix_is_still_rescued():
    """The S16 measurement on the Windows ONNX front-end: 'ghp_' comes back as
    'ghR_', so an exact prefix test never fires and the key stays readable."""
    assert detect_garbled_secret_word(_prefix_verwechselt(SCHLUESSEL[1])) is True


def test_two_garbled_prefix_glyphs_stay_out():
    """The tolerance is one substitution - beyond that it is no longer a prefix."""
    assert detect_garbled_secret_word("gXR_" + SCHLUESSEL[1][4:]) is False


def test_the_three_character_prefix_stays_exact():
    """'sk-' is three characters: one substitution would accept almost any word."""
    body = "abcdefghijkl12"
    assert detect_garbled_secret_word("sk-" + body) is True
    assert detect_garbled_secret_word("skX" + body) is False
    assert detect_garbled_secret_word("sX-" + body) is False


def test_a_garbled_prefix_still_needs_a_key_body():
    """The prefix tolerance widens the anchor, not the body guards."""
    assert detect_garbled_secret_word(_prefix_verwechselt("ghp_abcdefghijkl")) is False
    assert detect_garbled_secret_word(_prefix_verwechselt("ghp_" + "(" * 19 + "1")) is False


# ------------------------------------------------- die Stelle im Klassifikator

def test_classifier_redacts_the_garbled_key_exactly_once(clf):
    """The garbled key gets exactly one whole-word REDACT region."""
    garbled = _garbled(SCHLUESSEL[1])
    zeile = tokens_for_line(["Artefakt-Schluessel:", garbled])
    regionen = clf.classify(zeile)
    getroffen = [r for r in regionen
                 if r.data_type == "API_KEY_SECRET" and r.action == "REDACT"]
    assert len(getroffen) == 1, [(r.text, r.action) for r in regionen]
    assert getroffen[0].text == garbled
    # Whole word box: the body is garbled, so the rescue covers the full token.
    token = zeile[1]
    assert getroffen[0].x == token.x and getroffen[0].w == token.w


def test_classifier_redacts_the_key_with_a_garbled_prefix(clf):
    """The Windows ONNX reading of the S16 key still gets exactly one region."""
    garbled = _prefix_verwechselt(SCHLUESSEL[1])
    zeile = tokens_for_line(["Artefakt-Schluessel:", garbled])
    regionen = clf.classify(zeile)
    getroffen = [r for r in regionen
                 if r.data_type == "API_KEY_SECRET" and r.action == "REDACT"]
    assert len(getroffen) == 1, [(r.text, r.action) for r in regionen]
    token = zeile[1]
    assert getroffen[0].x == token.x and getroffen[0].w == token.w


def test_classifier_redacts_the_clean_key_exactly_once(clf):
    """Clean keys go through the regex path; the rescue must not duplicate them."""
    regionen = clf.classify(tokens_for_line(["Artefakt-Schluessel:", SCHLUESSEL[1]]))
    getroffen = [r for r in regionen
                 if r.data_type == "API_KEY_SECRET" and r.action == "REDACT"]
    assert len(getroffen) == 1, [(r.text, r.action) for r in regionen]


def test_prose_after_a_sk_prefix_is_claimed_by_the_structural_path(clf):
    """The shipped secret regex already covers sk- prose ('sk-natural-language'
    matches 'sk-[A-Za-z0-9_-]{12,}'); the rescue only widens the scope to
    prefixes whose garbled bodies fall out of that charset - and the consumed
    guard keeps the region count at one."""
    regionen = clf.classify(tokens_for_line(["Artefakt-Schluessel:", "sk-natural-language"]))
    getroffen = [r for r in regionen if r.data_type == "API_KEY_SECRET"]
    assert len(getroffen) == 1, [(r.text, r.action, r.reason) for r in regionen]
    assert getroffen[0].reason == "Structural pattern match"
