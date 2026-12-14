"""Does the build that is about to be published carry the privacy behaviour?

A build that predates a privacy fix ships a defect the fix removed. The public
tag v3.0.0 points at the initial release commit, which predates the export
doubt gate, the ink growth fix and the opt-in IP protection layer: everyone
who downloads that tag today gets a build that copies unredacted open doubts
to the clipboard while reporting "DSGVO-geschwärzt".

Two different questions, two different severities:

* `check_release_candidate` looks at the commit that is about to be tagged. If
  it lacks a privacy fix, the release must not happen - that blocks.
* `check_public_tags` looks at the tags that are already published. A stale
  tag cannot be un-published, so it is a disclosure obligation, not a blocker:
  the release notes have to name it.

Used by scripts/release_checks.py.
"""

from __future__ import annotations

from pathlib import Path

from release_base import STATUS_FAIL, STATUS_PASS, STATUS_WARN, Check, git, run_cmd

# A privacy capability is present in a tree when ALL of its markers are found.
# The markers are anchored in the files that actually carry the capability -
# a marker that points at a file where the symbol does not exist would report
# the capability as missing for every commit, including a correct one.
PRIVACY_CAPABILITIES: list[tuple[str, tuple[tuple[str, str], ...]]] = [
    ("export doubt gate", (
        ("src/native/export_policy.cpp", "PromoteOpenDoubtsToRedact"),
        ("src/native/main_win32.cpp", "ResolveExportDoubts"),
    )),
    ("ink growth over the burned ink", (
        ("src/native/redaction_ops.cpp", "GrowBoxToInk"),
    )),
    ("blur radius follows the box", (
        ("src/native/redaction_ops.cpp", "BlurRadius(b.strength, b.h)"),
    )),
    ("opt-in IP address layer", (
        ("src/native/ip_detect.cpp", "IpLiteralKind"),
    )),
]


def _marker_present(root: Path, rev: str, path: str, needle: str) -> bool:
    rc, out = git(root, "show", f"{rev}:{path}")
    if rc != 0:
        return False
    return needle in out


def missing_capabilities(root: Path, rev: str) -> list[str]:
    """The privacy capabilities the given revision does not contain."""
    missing: list[str] = []
    for name, markers in PRIVACY_CAPABILITIES:
        if not all(_marker_present(root, rev, path, needle) for path, needle in markers):
            missing.append(name)
    return missing


def _tag_commits(root: Path, tags: list[str]) -> dict[str, tuple[str, int]]:
    """Map every tag to its commit and the commit's unix timestamp."""
    commits: dict[str, tuple[str, int]] = {}
    for tag in tags:
        rc, sha = git(root, "rev-list", "-n", "1", tag)
        if rc != 0 or not sha.strip():
            continue
        sha = sha.strip()
        rc_date, date = git(root, "show", "-s", "--format=%ct", sha)
        stamp = int(date.strip()) if rc_date == 0 and date.strip().isdigit() else 0
        commits[tag] = (sha, stamp)
    return commits


def _is_ancestor(root: Path, ancestor: str, descendant: str) -> bool:
    rc, _ = run_cmd(["git", "merge-base", "--is-ancestor", ancestor, descendant], root)
    return rc == 0


def newest_tag(root: Path, tags: list[str]) -> str:
    """The tag on the most recent commit.

    Date sorting alone is not enough: two tags cut in the same second tie, and
    the order then depends on the ref name. Ties are broken by the commit
    graph - the tag whose commit is not an ancestor of the other's wins.
    """
    if not tags:
        return ""
    commits = _tag_commits(root, tags)
    if not commits:
        return tags[0]
    newest_date = max(stamp for _, stamp in commits.values())
    candidates = [tag for tag, (_, stamp) in commits.items() if stamp == newest_date]
    if len(candidates) == 1:
        return candidates[0]
    for tag in candidates:
        sha = commits[tag][0]
        superseded = any(
            other != tag and _is_ancestor(root, sha, commits[other][0]) for other in candidates
        )
        if not superseded:
            return tag
    return sorted(candidates)[0]


def check_release_candidate(root: Path) -> Check:
    """The commit that is about to be tagged must carry every privacy fix."""
    rc, out = git(root, "rev-parse", "HEAD")
    if rc != 0 or not out.strip():
        return Check("Release candidate", STATUS_FAIL, "cannot read HEAD")
    missing = missing_capabilities(root, "HEAD")
    if missing:
        return Check(
            "Release candidate",
            STATUS_FAIL,
            f"the commit to be tagged lacks {len(missing)}/{len(PRIVACY_CAPABILITIES)} privacy fix(es) "
            f"({', '.join(missing)}) - do not publish it",
        )
    return Check(
        "Release candidate",
        STATUS_PASS,
        f"HEAD carries all {len(PRIVACY_CAPABILITIES)} privacy fixes",
    )


def check_public_tags(root: Path) -> Check:
    """Report the published tags that still ship the old behaviour.

    Not a blocker: a published tag cannot be un-published. It is a disclosure
    obligation - the release notes have to name the tag that is still unsafe.
    """
    rc, out = git(root, "tag", "--list")
    if rc != 0:
        return Check("Public release tags", STATUS_FAIL, "cannot read the tag list")
    tags = [t.strip() for t in out.splitlines() if t.strip()]
    if not tags:
        return Check("Public release tags", STATUS_WARN, "no tag exists yet - the first release is still open")

    stale = [tag for tag in tags if missing_capabilities(root, tag)]
    if not stale:
        return Check("Public release tags", STATUS_PASS, f"{len(tags)} tag(s), all carry the current privacy fixes")
    newest = newest_tag(root, tags)
    order = "newest first: " if newest in stale else ""
    return Check(
        "Public release tags",
        STATUS_WARN,
        f"{len(stale)} of {len(tags)} published tag(s) still ship the old behaviour "
        f"({order}{', '.join(sorted(stale))}) - their download links stay unsafe, name them in the release notes",
    )
