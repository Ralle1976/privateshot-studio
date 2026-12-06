"""Parity between the native engine's word lists and the Python reference pipeline.

The native engine (`src/native/privateshot_inference.cpp`) owns the vocabulary that
decides which tokens may be a person name. The reference pipeline reads the same
images with a different OCR front-end, so it can only serve as a stand-in for the
shipped product if it decides the same way. These tests hold that line:

- the generated reference module is in sync with the native source,
- the effective stop word set contains every native stop word (a union, never a
  replacement - a word the reference used to exclude must not come back),
- no person name of the corpus is swallowed by the vocabulary,
- the German folding matches the native `NormalizeUtf8German`.
"""

from __future__ import annotations

import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))
if str(ROOT / "benchmarks") not in sys.path:
    sys.path.insert(0, str(ROOT / "benchmarks"))

from testkorpus.daten import LERNNAMEN, PERSONEN

from src.pipeline.mailbox import email_candidate
from src.pipeline.name_heuristics import (
    PYTHON_EXTRA_STOPWORDS,
    UI_STOPWORDS,
    folded_word,
    is_camel_case_identifier,
    is_name_particle,
)
from src.pipeline.ocr_engine import OCRToken
from src.pipeline.pii_patterns import fold_german
from src.pipeline.ui_vocabulary import NAME_PARTICLES


def _token(text: str) -> OCRToken:
    return OCRToken(0, text, 10, 10, 60, 12, 0.95, 0, 0)


def test_generated_vocabulary_is_in_sync_with_the_native_source():
    """`scripts/gen_ui_vocabulary.py --check` fails when the two drift apart."""
    ergebnis = subprocess.run(
        [sys.executable, str(ROOT / "scripts" / "gen_ui_vocabulary.py"), "--check"],
        cwd=str(ROOT), capture_output=True, text=True,
    )
    assert ergebnis.returncode == 0, ergebnis.stdout + ergebnis.stderr


def test_effective_stopwords_contain_every_native_stopword():
    """The port is a union: the native list must be a subset of the effective list."""
    from src.pipeline.ui_vocabulary import UI_STOPWORDS as NATIVE

    assert NATIVE <= UI_STOPWORDS
    assert PYTHON_EXTRA_STOPWORDS <= UI_STOPWORDS
    assert len(NATIVE) > 800, "die native Wortliste ist unerwartet klein"


def test_no_corpus_person_name_is_swallowed_by_the_vocabulary():
    """A name of the corpus must never be excluded as interface chrome."""
    kandidaten = set()
    for person in PERSONEN:
        kandidaten |= {person.vor.lower(), person.nach.lower()}
        kandidaten |= {teil.lower() for teil in person.nach.split()}
    for name in LERNNAMEN:
        kandidaten |= {wort.lower() for wort in name.split()}
    # The nobiliary particle is a name part, not a word that excludes a name.
    kandidaten.discard("von")

    kollisionen = sorted(wort for wort in kandidaten if wort in UI_STOPWORDS)
    assert not kollisionen, f"Personennamen im Stoppwort-Set: {kollisionen}"


@pytest.mark.parametrize(
    "wort,erwartet",
    [
        ("ä", "ae"), ("ö", "oe"), ("ü", "ue"), ("ß", "ss"),
        ("æ", "ae"), ("œ", "oe"), ("ø", "o"), ("ł", "l"),
        ("đ", "d"), ("ð", "d"), ("þ", "th"), ("ı", "i"),
        ("ś", "s"), ("ż", "z"), ("ć", "c"), ("ń", "n"),
        ("Schröder", "schroeder"), ("Yılmaz", "yilmaz"), ("Wiśniewski", "wisniewski"),
        ("Straße", "strasse"), ("Geschäftsführung", "geschaeftsfuehrung"),
    ],
)
def test_folding_matches_the_native_normalisation(wort: str, erwartet: str):
    assert fold_german(wort) == erwartet


def test_folded_word_is_used_for_the_word_lists():
    """A German word written with an umlaut must find its native entry.

    The native list is written in ASCII transliteration, so only the folded form
    can ever match it - the unfolded form is not in the list by construction.
    """
    from src.pipeline.ui_vocabulary import UI_STOPWORDS as NATIVE

    assert fold_german("Geschäftsführung") in NATIVE
    assert folded_word(_token("Geschäftsführung")) in NATIVE
    assert "geschäftsführung" not in NATIVE


def test_camel_case_identifiers_are_not_person_names():
    """Mirror of the native IsCamelCaseIdentifier."""
    assert is_camel_case_identifier("MuAerKasse")
    assert is_camel_case_identifier("DauerauRrag")
    assert is_camel_case_identifier("UserSessionManager")
    assert not is_camel_case_identifier("Anna-Lena")
    assert not is_camel_case_identifier("O'Brien")
    assert not is_camel_case_identifier("Bergmann")


def test_name_particle_is_only_a_plain_lower_case_word():
    assert is_name_particle(_token("von"))
    assert is_name_particle(_token("van"))
    assert not is_name_particle(_token("Von"))
    assert not is_name_particle(_token("von:"))
    assert not is_name_particle(_token("Das"))
    # The chain subset leaves out the German articles and weekday abbreviations.
    assert "von" in NAME_PARTICLES


@pytest.mark.parametrize(
    "kandidat",
    [
        "anna-lena.fuchs@beispielhandel.example",
        "petra.nowak@beispielhandel.example",
        "kenan.yilmaz@musterfirma.example",
    ],
)
def test_an_intact_mailbox_is_a_candidate(kandidat: str):
    assert email_candidate(kandidat) is not None


@pytest.mark.parametrize(
    "kandidat",
    [
        "ann>Iena.fuchs@beispieIhandeI.exampIe",
        "petra.nowak,beispie.hande..examp.e",
        "knan.yilmaz@mu#e|na.example",
    ],
)
def test_a_mangled_mailbox_is_still_a_candidate(kandidat: str):
    """The three real readings of the corpus mailboxes, damage and all."""
    assert email_candidate(kandidat) is not None


@pytest.mark.parametrize(
    "kandidat",
    [
        "abc,def.ghi",
        "Berlin,Mitte.Berlin",
        "Notiert,Das.Paket",
        "www.example.com,index.html",
        "Datei,version.txt",
        "Mueller,Max.Mueller",
        "user@example.2024",
        "8.432,17",
        "-249,00",
        "statistik.csv",
    ],
)
def test_something_that_is_no_mailbox_stays_no_candidate(kandidat: str):
    """A comma is not an '@', and a version number is not a top level domain."""
    assert email_candidate(kandidat) is None
