"""Commit author/committer address audit for the public hygiene gate.

The gate rejects every commit whose author or committer used an address that is
not a GitHub no-reply address. Three kinds of commit need a decision:

* the platform's own merge commits - GitHub's merge UI stamps the account
  owner's verified address into the AUTHOR slot and its own bot address into the
  COMMITTER slot. That address belongs to the repository owner and it is
  already published: a rewrite of the history is a red line and would not take
  it back out of the clones of third parties. The exemption is therefore
  *named* (one SHA) and *property-verified* - it applies only to the AUTHOR
  slot of a commit that really is a platform merge.
* the two legacy rebase-merge commits, whose COMMITTER slot the platform
  rewrote with the same private address. They carry their own pinned baseline
  in the caller.
* everything else - a hand-made commit with a real address is a finding, in the
  author role as well as in the committer role.

The exemption is narrow on purpose. A pin names one commit, so a different
commit with the same display name and the same address still falls. The pin
additionally requires the platform signature of the commit: two parents, the
platform's own committer and a merge subject - so it cannot be re-pointed at a
hand-made commit. The author slot of every other commit stays checked, and no
address is stored in this repository.

The findings never carry the address itself: the address would be published in
every public CI log the gate writes, and the gate exists to keep it out of the
public history. The commit and the role are named instead, and `git log` shows
the address locally.
"""

from __future__ import annotations

import hashlib
import re
import subprocess
from pathlib import Path

# The platform's own addresses. `noreply@github.com` is the identity GitHub writes into every
# commit it creates itself; it cannot receive mail, so it carries no address that could leak.
GITHUB_BOT_EMAIL = "noreply@github.com"
GITHUB_NOREPLY_SUFFIX = "@users.noreply.github.com"

EMAIL_HEADER_RE = re.compile(r"^(AUTHOR|COMMITTER)\s+(.*)<([^>]+)>\s*$")
MERGE_SUBJECT_RE = re.compile(r"^Merge pull request #\d+ from ")


def _is_allowed_commit_email(email: str, allowed_emails: set[str]) -> bool:
    """A GitHub no-reply address, or one the owner allowed explicitly."""
    lowered = email.strip().lower()
    if lowered.endswith(GITHUB_NOREPLY_SUFFIX) or lowered == GITHUB_BOT_EMAIL:
        return True
    return lowered in allowed_emails


def _mask(email: str) -> str:
    """A stable, non-reversible stand-in for an address, so a finding can be
    recognised without publishing the address itself."""
    return "sha256:" + hashlib.sha256(email.strip().lower().encode("utf-8")).hexdigest()[:12]


def _published_commits(root: Path) -> set[str]:
    """Every commit the published branch carries - the platform's merge commits live here."""
    res = subprocess.run(
        ["git", "rev-list", "origin/main"],
        cwd=str(root),
        capture_output=True,
        text=True,
        check=False,
    )
    return set(res.stdout.split()) if res.returncode == 0 else set()


def _hat_merge_eltern(root: Path, sha: str) -> bool:
    """Has this commit more than one parent? A platform merge always has two."""
    res = subprocess.run(
        ["git", "rev-list", "--parents", "-n", "1", sha],
        cwd=str(root),
        capture_output=True,
        text=True,
        check=False,
    )
    if res.returncode != 0:
        return False
    return len(res.stdout.split()) >= 3


def _ist_plattform_merge(
    root: Path,
    sha: str,
    subject: str,
    committer: tuple[str, str] | None,
    published: set[str],
    gepinnt: bool,
) -> bool:
    """Is this the platform's own merge commit, covered by a named pin?

    `gepinnt` says the SHA is named in the caller's pin list - a different
    commit with the same name and the same address is not covered. The rest
    proves that the commit really is a platform merge: two parents, the
    platform's own committer, a merge subject and a place on the published
    branch.
    """
    if not gepinnt or committer is None:
        return False
    name, email = committer
    if name.strip() != "GitHub" or email.strip().lower() != GITHUB_BOT_EMAIL:
        return False
    if not MERGE_SUBJECT_RE.match(subject.strip()):
        return False
    if sha not in published:
        return False
    return _hat_merge_eltern(root, sha)


def check_commit_emails(
    root: Path,
    header_text: str,
    allowed_emails: set[str],
    legacy_exemptions: dict[str, str],
    platform_merge_exemptions: dict[str, str],
) -> list[str]:
    """Every commit header of the history whose author or committer address is not allowed."""
    published = _published_commits(root)

    findings: list[str] = []
    aktueller_sha = ""
    betreff = ""
    nach_kopf = False
    kopf: dict[str, tuple[str, str, int]] = {}

    def _pruefe_kopf() -> None:
        """Judge the collected author and committer of the commit that just ended."""
        nonlocal kopf, betreff
        committer = kopf.get("COMMITTER")
        for rolle, (_name, email, lineno) in kopf.items():
            if rolle == "COMMITTER" and aktueller_sha in legacy_exemptions:
                continue
            if _is_allowed_commit_email(email, allowed_emails):
                continue
            if rolle == "AUTHOR" and _ist_plattform_merge(
                root, aktueller_sha, betreff,
                (committer[0], committer[1]) if committer else None,
                published,
                aktueller_sha in platform_merge_exemptions,
            ):
                continue
            findings.append(
                f"[COMMIT_EMAIL:{rolle}] git-log:{aktueller_sha[:12]} (line {lineno}): "
                f"non-noreply address <{_mask(email)}>"
            )
        kopf = {}

    for lineno, line in enumerate(header_text.splitlines(), 1):
        if line.startswith("COMMIT "):
            _pruefe_kopf()
            aktueller_sha = line[7:].strip()
            betreff = ""
            nach_kopf = False
            continue
        treffer = EMAIL_HEADER_RE.match(line)
        if treffer:
            rolle, name, email = treffer.group(1), treffer.group(2).strip(), treffer.group(3)
            kopf[rolle] = (name, email, lineno)
            nach_kopf = rolle == "COMMITTER"
            continue
        if nach_kopf:
            # The subject is the first line of the body the log prints after the headers.
            betreff = line
            nach_kopf = False
    _pruefe_kopf()
    return findings


def main(argv: list[str] | None = None) -> int:
    """Standalone CLI: audit commit author/committer emails in HEAD history."""
    import subprocess
    root = Path(__file__).resolve().parents[1]
    allowed: set[str] = set()
    hdr = subprocess.run(
        ["git", "log", "HEAD", "--format=COMMIT %H%nAUTHOR %an <%ae>%nCOMMITTER %cn <%ce>%n%B"],
        cwd=str(root), capture_output=True, text=True, encoding="utf-8", errors="replace",
        check=True,
    )
    findings = check_commit_emails(root, hdr.stdout, allowed, {}, {})
    if findings:
        print(f"[FAIL] Commit email audit: {len(findings)} non-noreply address(es):")
        for item in findings:
            print("  -", item)
        return 1
    print("[PASS] Commit email audit: 0 findings.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
