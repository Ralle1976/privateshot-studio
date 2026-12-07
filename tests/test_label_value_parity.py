"""Parity between the shipped engine's label rule and the Python reference.

The native engine (`src/native/label_value.cpp`) redacts a printed value behind
a label that names a secret and asks the user about a login name behind its
label. The reference pipeline had no such rule, so every gate that judges
through Python saw a class of secrets the product removes as nothing at all.

These tests hold the line:

- the generated word lists are in sync with the native source,
- the label words behave like the native's (`IsSecretLabel`, `IsLoginLabel`,
  `IsInterfaceWordBehindLabel`),
- the value search returns exactly what the native's own self-test expects -
  the same token table, the same expectations, so the mirror is proven equal
  on the contract cases instead of merely similar.
"""

from __future__ import annotations

import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from src.pipeline.label_value import (
    LOGIN,
    SECRET,
    is_interface_word_behind_label,
    is_login_label,
    is_secret_label,
    values_behind_label,
)
from src.pipeline.ocr_engine import OCRToken

# The native's own self-test table (src/native/label_value.cpp, RunLabelValueSelfTest).
# Same words, same positions, same line ids: the mirror has to find the same
# values in the same rows.
_TOKENS = [
    ("Passwort:", 40, 80, 0), ("geheim123", 126, 90, 0),
    ("Kennwort:", 40, 80, 1), ("abc", 120, 30, 1),
    ("Passwort:", 40, 80, 2), ("vergessen?", 126, 90, 2),
    ("Token:", 40, 60, 3), ("1234", 100, 40, 3),
    ("Passwort:", 40, 80, 4), ("123", 126, 30, 4),
    ("password", 40, 80, 5), ("=", 126, 10, 5), ("hunter2", 142, 70, 5),
    ("API-Key", 40, 70, 6), ("xK9#mQ2", 300, 70, 6),
    ("Passwort", 40, 70, 7),
    ("x", 40, 10, 8), ("Passwort:", 60, 80, 8), ("y", 146, 10, 8),
    ("Passwort", 40, 70, 9), ("geheim123", 116, 90, 9),
    ("Passwort.", 40, 80, 10), ("Sommer2024", 120, 100, 10),
    ("Benutzername:", 40, 110, 11), ("mmuster71", 156, 90, 11),
    ("Login:", 40, 60, 12), ("anmelden", 106, 80, 12),
    ("Authorization:", 40, 110, 13), ("Bearer", 156, 60, 13), ("eyJhbGciOi.abc", 222, 130, 13),
    ("Benutzername:", 40, 110, 14), ("Passwort", 156, 80, 14),
    ("Passwort:", 40, 80, 15), ("Sommer", 126, 70, 15), ("2024", 202, 50, 15),
    ("Passwort:", 40, 80, 16), ("geheim123", 126, 90, 16), ("gilt", 222, 40, 16), ("nicht", 268, 50, 16),
    ("Passwort:", 40, 80, 17), ("geheim", 126, 60, 17), ("123", 192, 30, 17), ("anzeigen", 228, 80, 17),
    ("Benutzername:", 40, 110, 18), ("mm", 156, 20, 18), ("71", 182, 20, 18),
    ("Passwort:", 40, 80, 19), ("6-stellig", 126, 90, 19),
    ("Passwort:", 40, 80, 20), ("mindestens", 126, 90, 20),
]

_LOW = [
    "passwort", "geheim123", "kennwort", "abc", "passwort", "vergessen", "token", "1234",
    "passwort", "123", "password", "", "hunter2", "api-key", "xk9#mq2", "passwort", "x",
    "passwort", "y", "passwort", "geheim123", "passwort.", "sommer2024", "benutzername",
    "mmuster71", "login", "anmelden", "authorization", "bearer", "eyjhbgcioi.abc",
    "benutzername", "passwort", "passwort", "sommer", "2024", "passwort", "geheim123",
    "gilt", "nicht", "passwort", "geheim", "123", "anzeigen", "benutzername", "mm", "71",
    "passwort", "6-stellig", "passwort", "mindestens",
]

# The native's expectation for the table without a glued label (its first run).
_EXPECTED = {1, 3, 7, 9, 12, 24, 29, 33, 34, 36, 40, 41, 44}
_LOGINS = {24, 44}


def _tokens() -> list[OCRToken]:
    return [
        OCRToken(index, text, x, 40 + line * 36, w, 14, 0.95, line, 0)
        for index, (text, x, w, line) in enumerate(_TOKENS)
    ]


def _found(claimed: set[int] | None = None) -> set[tuple[int, str]]:
    blocked = claimed or set()
    return {
        (value, kind)
        for value, _label, kind in values_behind_label(
            _tokens(), _LOW, lambda index: index in blocked
        )
    }


def test_generated_label_vocabulary_is_in_sync_with_the_native_source():
    """`scripts/gen_label_vocabulary.py --check` fails when the two drift apart."""
    ergebnis = subprocess.run(
        [sys.executable, str(ROOT / "scripts" / "gen_label_vocabulary.py"), "--check"],
        cwd=str(ROOT), capture_output=True, text=True,
    )
    assert ergebnis.returncode == 0, ergebnis.stdout + ergebnis.stderr


@pytest.mark.parametrize(
    "label",
    ["passwort", "api-key", "db_password", "accesstoken", "x-private-key"],
)
def test_ein_geheimnis_label_ist_ein_geheimnis_label(label: str):
    """The native's secret labels (src/native/label_value.cpp:271-275)."""
    assert is_secret_label(label)


@pytest.mark.parametrize(
    "label",
    ["key", "auth", "benutzername", "passwordrequired", "passwordexpire", "keyboard"],
)
def test_kein_geheimnis_label_ist_kein_geheimnis_label(label: str):
    """The native's counter cases (src/native/label_value.cpp:276-282).

    A bare 'key' names a hotkey, a compound that only starts with the word does
    not name a secret.
    """
    assert not is_secret_label(label)


def test_anmelde_labels():
    """The native's login labels (src/native/label_value.cpp:283-285)."""
    assert is_login_label("benutzername")
    assert is_login_label("login")
    assert not is_login_label("passwort")


def test_interface_worte_hinter_der_beschriftung():
    """The native's interface words (src/native/label_value.cpp:286-287)."""
    assert is_interface_word_behind_label("vergessen")
    assert not is_interface_word_behind_label("geheim123")
    # The measure of a secret is not the secret.
    assert is_interface_word_behind_label("6-stellig")


def test_die_werte_hinter_der_beschriftung_sind_die_des_native():
    """The native's self-test expectation, token for token.

    The native expects the values {1, 3, 7, 9, 12, 24, 29, 33, 34, 36, 40, 41, 44}
    with the logins {24, 44}. The two glued rows (the label and the value out of
    one printed word) are not part of it: the reference has no label/value
    split, so it must not claim them - a subset of what the product claims,
    never more.
    """
    found = _found()
    assert {value for value, _kind in found} == _EXPECTED
    assert {value for value, kind in found if kind == LOGIN} == _LOGINS
    assert all(kind in (SECRET, LOGIN) for _value, kind in found)


def test_eine_regel_die_das_wort_hat_behaelt_es():
    """A word a rule already claimed keeps its type (the native's second run)."""
    found = _found(claimed={9})
    assert {value for value, _kind in found} == _EXPECTED - {9}


def test_die_verklebten_zeilen_bleiben_unberuehrt():
    """The two rows the native claims only when the label was split for it.

    'Passwort' + 'geheim123' without a separator and 'Passwort.' +
    'Sommer2024' are a heading and the text under it - and a glued word, which
    the reference does not split. The native claims them only when its
    `label_glue` cut the printed word; the mirror must not claim them on its
    own.
    """
    found = {value for value, _kind in _found()}
    assert 20 not in found
    assert 22 not in found


def test_der_wert_hinter_einer_beschriftung_ist_ein_geheimnis():
    """The everyday case: 'Passwort: geheim123' is a secret."""
    tokens = [
        OCRToken(0, "Passwort:", 40, 40, 80, 14, 0.95, 0, 0),
        OCRToken(1, "geheim123", 126, 40, 90, 14, 0.95, 0, 0),
    ]
    low = ["passwort", "geheim123"]
    found = values_behind_label(tokens, low, lambda index: False)
    assert found == [(1, 0, SECRET)]


def test_der_anmeldename_hinter_seiner_beschriftung_ist_eine_pruefung():
    """'Benutzername: mmuster71' is a question to the user, not a secret."""
    tokens = [
        OCRToken(0, "Benutzername:", 40, 40, 110, 14, 0.95, 0, 0),
        OCRToken(1, "mmuster71", 156, 40, 90, 14, 0.95, 0, 0),
    ]
    low = ["benutzername", "mmuster71"]
    found = values_behind_label(tokens, low, lambda index: False)
    assert found == [(1, 0, LOGIN)]
