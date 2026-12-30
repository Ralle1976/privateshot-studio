"""The IBAN rule of the public hygiene gate: demo data names an account only as a published
documentation sample. Two invented ones whose check digit held came with the first release; this
test builds its own invented one at run time, so that no such value stands in the repository.
"""

from __future__ import annotations

import os
import subprocess
import sys
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "scripts"))

import check_public_hygiene as hygiene
from hygiene_iban import IBAN_DOCUMENTATION_SAMPLES, IBAN_LENGTHS, check_digit_holds, invented_iban

FINDING = "[PII:iban]"


def _invented(bban: str) -> str:
    """A German IBAN over an account that no bank gave: the check digits that make it hold
    (98 minus the remainder of the account with the country and 00 at its end)."""
    return "DE" + f"{98 - int(bban + '1314' + '00') % 97:02d}" + bban


def _spaced(compact: str) -> str:
    return " ".join([compact[:4], *(compact[i : i + 4] for i in range(4, len(compact), 4))])


def test_samples_hold_and_are_allowed() -> None:
    assert len(IBAN_DOCUMENTATION_SAMPLES) >= 4
    for compact in sorted(IBAN_DOCUMENTATION_SAMPLES):
        assert IBAN_LENGTHS[compact[:2]] == len(compact), compact
        assert check_digit_holds(compact), compact
        assert invented_iban(f'{{"iban": "{_spaced(compact)}"}}') is None, compact
        assert invented_iban(f'{{"iban": "{compact}"}}') is None, compact


@pytest.mark.parametrize("bban", ["0" * 18, "9" * 8 + "0" * 10])
def test_an_invented_one_that_holds_is_a_finding(bban: str) -> None:
    value = _invented(bban)
    assert len(value) == IBAN_LENGTHS["DE"] and check_digit_holds(value)
    for line in (value, _spaced(value), f'    ("BEL-90013", "{value}", "Offen"),', f"IBAN: {_spaced(value)} Ende"):
        assert invented_iban(line) == value, line


def test_what_does_not_hold_is_no_account() -> None:
    sample = sorted(IBAN_DOCUMENTATION_SAMPLES)[0]
    # The sample with its last digit moved holds no longer; a country's word with one character
    # too many is no IBAN; a prefix is none either.
    assert invented_iban(sample[:-1] + ("0" if sample[-1] != "0" else "1")) is None
    assert invented_iban(sample + "0") is None
    assert invented_iban("DE44 5001 0517") is None
    assert invented_iban("Telefon: 0176 12345678, Konto: DE89 3704 0044 0532 0130 00") is None


def test_the_gate_names_the_line_and_not_the_value(tmp_path: Path) -> None:
    value = _invented("0" * 18)
    (tmp_path / "scene.py").write_text(f'IBAN = "{value}"\n', encoding="utf-8")
    (tmp_path / "notes.md").write_text("IBAN: DE89 3704 0044 0532 0130 00\n", encoding="utf-8")
    findings = hygiene.check_working_tree(tmp_path, [])
    assert len(findings) == 1 and findings[0].startswith(f"{FINDING} scene.py:1:"), findings
    assert value not in findings[0]


def test_the_published_history_is_not_scanned(tmp_path: Path) -> None:
    # The first release carried two invented ones into the history. A rewrite would not take them
    # back out of the clones, so the rule keeps to the working tree and leaves the history alone.
    repo = tmp_path / "repo"
    repo.mkdir()
    env = dict(os.environ, GIT_AUTHOR_NAME="T", GIT_AUTHOR_EMAIL="t@example.invalid",
               GIT_COMMITTER_NAME="T", GIT_COMMITTER_EMAIL="t@example.invalid")
    for args in (["init", "-q"], ["config", "core.autocrlf", "false"]):
        subprocess.run(["git", *args], cwd=repo, env=env, check=True)
    (repo / "scene.py").write_text(f'IBAN = "{_invented("0" * 18)}"\n', encoding="utf-8")
    for args in (["add", "-A"], ["-c", "commit.gpgsign=false", "commit", "-q", "-m", "demo data"]):
        subprocess.run(["git", *args], cwd=repo, env=env, check=True)
    (repo / "scene.py").write_text("IBAN = 'DE89370400440532013000'\n", encoding="utf-8")
    assert not [f for f in hygiene.check_working_tree(repo, []) if f.startswith(FINDING)]
    assert not [f for f in hygiene.check_git_history(repo, []) if f.startswith(FINDING)]
