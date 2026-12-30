"""Regression tests for the public hygiene gate.

The gate scans the history of HEAD and rejects every commit whose author or committer used an
address that is not a GitHub noreply address. Two commits on main were rewritten by the platform's
rebase-merge, which set a private primary address as their committer. The gate therefore carries a
SHA-pinned baseline that exempts exactly these commits - and only their committer role. A new
commit with a non-noreply address must still fail.
"""

from __future__ import annotations

import os
import re
import subprocess
import sys
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "scripts"))

import check_public_hygiene as hygiene

NOREPLY = "1234567+Test@users.noreply.github.com"
PRIVATE = "committer@private.invalid"


def _git(repo: Path, *args: str, env: dict[str, str] | None = None) -> str:
    res = subprocess.run(
        ["git", *args], cwd=str(repo), capture_output=True, text=True, encoding="utf-8", check=True, env=env
    )
    return res.stdout.strip()


def _commit(repo: Path, message: str, author_email: str, committer_email: str) -> str:
    (repo / "file.txt").write_text(f"{message}\n", encoding="utf-8")
    _git(repo, "add", "-A")
    env = dict(os.environ)
    env.update(
        {
            "GIT_AUTHOR_NAME": "Test Author",
            "GIT_AUTHOR_EMAIL": author_email,
            "GIT_COMMITTER_NAME": "Test Committer",
            "GIT_COMMITTER_EMAIL": committer_email,
        }
    )
    _git(repo, "-c", "commit.gpgsign=false", "commit", "-m", message, env=env)
    return _git(repo, "rev-parse", "HEAD")


@pytest.fixture()
def repo(tmp_path: Path) -> Path:
    path = tmp_path / "repo"
    path.mkdir()
    _git(path, "init", "-b", "main")
    _git(path, "config", "user.name", "Test Committer")
    _git(path, "config", "user.email", NOREPLY)
    return path


def test_baseline_contains_no_address() -> None:
    assert hygiene.LEGACY_COMMITTER_EMAIL_EXEMPTIONS, "the SHA-pinned baseline must not be empty"
    for sha, reason in hygiene.LEGACY_COMMITTER_EMAIL_EXEMPTIONS.items():
        assert re.fullmatch(r"[0-9a-f]{40}", sha), sha
        assert "@" not in reason, reason
        assert "@" not in sha, sha


def test_private_committer_is_rejected(repo: Path) -> None:
    _commit(repo, "private committer", NOREPLY, PRIVATE)
    findings = hygiene.check_git_history(repo, [])
    assert any("[COMMIT_EMAIL:COMMITTER]" in f for f in findings), findings


def test_private_author_is_rejected(repo: Path) -> None:
    _commit(repo, "private author", PRIVATE, NOREPLY)
    findings = hygiene.check_git_history(repo, [])
    assert any("[COMMIT_EMAIL:AUTHOR]" in f for f in findings), findings


def test_noreply_committer_passes(repo: Path) -> None:
    _commit(repo, "noreply committer", NOREPLY, NOREPLY)
    findings = hygiene.check_git_history(repo, [])
    assert not any("[COMMIT_EMAIL" in f for f in findings), findings


def test_baseline_exempts_the_committer_role_only(repo: Path, monkeypatch: pytest.MonkeyPatch) -> None:
    sha = _commit(repo, "baseline candidate", PRIVATE, PRIVATE)
    monkeypatch.setattr(hygiene, "LEGACY_COMMITTER_EMAIL_EXEMPTIONS", {sha: "test baseline"})
    findings = hygiene.check_git_history(repo, [])
    # The committer is covered by the baseline, the author still is not.
    assert not any("[COMMIT_EMAIL:COMMITTER]" in f for f in findings), findings
    assert any("[COMMIT_EMAIL:AUTHOR]" in f for f in findings), findings


def test_baseline_does_not_cover_other_commits(repo: Path, monkeypatch: pytest.MonkeyPatch) -> None:
    _commit(repo, "first", NOREPLY, NOREPLY)
    other = _commit(repo, "second", NOREPLY, PRIVATE)
    monkeypatch.setattr(hygiene, "LEGACY_COMMITTER_EMAIL_EXEMPTIONS", {"0" * 40: "test baseline"})
    findings = hygiene.check_git_history(repo, [])
    assert any(other[:12] in f for f in findings), findings


def test_repository_history_is_clean() -> None:
    findings = hygiene.check_git_history(REPO_ROOT, [])
    assert not any("[COMMIT_EMAIL" in f for f in findings), findings


def test_history_scope_is_head_not_all_refs(repo: Path) -> None:
    """The history scan reads HEAD's ancestry, not every fetched ref.

    CI checks out with fetch-depth 0, so every sibling branch exists as a
    remote-tracking ref on the runner. The scan must not depend on which
    branches happen to be pushed: a leak on an unmerged branch must not fail
    main's gate, and the same leak must still fail on the branch itself, where
    a pull request would scan it before the merge.
    """
    _commit(repo, "clean main", NOREPLY, NOREPLY)
    _git(repo, "checkout", "-b", "sibling")
    env = dict(os.environ)
    env.update(
        {
            "GIT_AUTHOR_NAME": "Test Author",
            "GIT_AUTHOR_EMAIL": NOREPLY,
            "GIT_COMMITTER_NAME": "Test Committer",
            "GIT_COMMITTER_EMAIL": NOREPLY,
        }
    )
    leak = repo / "leak.txt"
    leak.write_text('FONT_DIR = Path(r"C:\\Windows\\Fonts")\n', encoding="utf-8")
    _git(repo, "add", "-A")
    _git(repo, "-c", "commit.gpgsign=false", "commit", "-m", "sibling leak", env=env)
    _git(repo, "checkout", "main")

    findings = hygiene.check_git_history(repo, [])
    assert findings == [], findings

    _git(repo, "checkout", "sibling")
    findings = hygiene.check_git_history(repo, [])
    assert any("[PATH:win_user_or_drive_path]" in f for f in findings), findings


# Built by concatenation: this file is scanned by the rule it tests.
INTERNAL_NAMES = [
    "sub" + "q_snap",
    "Sub" + "Q-4M",
    "deep" + "seek-analyst",
    "sub" + "q-sav" + "ant-1.4",
    "Anti" + "gravity/Google",
    "Cross" + "-Family-Gegen-Audit",
    "same" + "_family",
    "Modell" + "familie",
    "Fremd" + "familie",
    "reasoning" + "_exhausted",
    "AUDITOR" + "_RESULT",
    "AUDITOR" + "_LIMIT",
    "CI" + "_WIN_ED0E94E",
    "Fle" + "et" + "-Auftrag",
    "the " + "fle" + "et" + " verifies a branch",
    "Reverse " + "Grill / E" + "GM",
    "hub" + "_write",
    "Modell " + "B",
]

# Words of the product that look like the names above and are none.
PRODUCT_LINES = [
    'temps.get("noul", cal.get("default", 1.0))',
    "from src.pipeline.segment_reread import segment_leser",
    '"Sachbearbeiter", "Facharbeiter", "Bearbeiter:"',
    'headers={"User-Agent": "PrivateShot-ModelFetcher/2.0"}',
    "liest die Gates mit einem eigenen OCR-Modell und ersetzt",
    '"""End-to-end in-RAM Redaction Pipeline orchestrator."""',
    "der Abgleich mit dem zentralen Wissensbestand (Knowledge-Hub)",
]


def test_tree_rejects_internal_names(repo: Path) -> None:
    (repo / "doc.md").write_text("\n".join(INTERNAL_NAMES) + "\n", encoding="utf-8")
    findings = hygiene.check_working_tree(repo, [])
    hits = [f for f in findings if f.startswith("[HYGIENE:internal_tooling]")]
    assert len(hits) == len(INTERNAL_NAMES), findings
    assert [f.split()[1] for f in hits] == [f"doc.md:{n}:" for n in range(1, len(INTERNAL_NAMES) + 1)]


def test_rule_spares_product_vocabulary(repo: Path) -> None:
    (repo / "product.py").write_text("\n".join(PRODUCT_LINES) + "\n", encoding="utf-8")
    findings = hygiene.check_working_tree(repo, [])
    assert not any("[HYGIENE:internal_tooling]" in f for f in findings), findings


def test_history_is_not_judged_by_internal_names(repo: Path) -> None:
    """What is published stays published: the rule reads the working tree only."""
    (repo / "doc.md").write_text(INTERNAL_NAMES[0] + "\n", encoding="utf-8")
    _git(repo, "add", "-A")
    _git(repo, "-c", "commit.gpgsign=false", "commit", "-m", "a name enters the history")
    (repo / "doc.md").unlink()
    _git(repo, "add", "-A")
    _git(repo, "-c", "commit.gpgsign=false", "commit", "-m", "the name leaves the tree")

    assert not any("[HYGIENE:internal_tooling]" in f for f in hygiene.check_working_tree(repo, []))
    assert not any("[HYGIENE:internal_tooling]" in f for f in hygiene.check_git_history(repo, []))


def test_repository_tree_carries_no_internal_name() -> None:
    findings = hygiene.check_working_tree(REPO_ROOT, [])
    assert not any("[HYGIENE:internal_tooling]" in f for f in findings), findings
