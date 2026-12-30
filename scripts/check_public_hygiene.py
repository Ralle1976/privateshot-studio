"""Zero-leak public-repository hygiene gate for PrivateShot Studio.

Scans both the working tree (tracked or non-ignored files) AND the Git history of
the checked-out branch (`git log HEAD -p` + commit headers when `.git` exists) for:
  1. Secrets, private keys, tokens, and `.env*` files (except `.env.example`/`.env.sample`)
  2. Generic absolute local machine/user paths (Windows user/drive paths, Unix home paths)
  3. Private RFC-1918 IPv4 literals
  4. Generic AI-assistant config files and commit trailers
  5. Non-noreply commit author/committer email addresses in Git history
  6. Disallowed large or third-party binaries in the repository
  7. Optional local private denylist entries supplied via `HYGIENE_EXTRA_DENYLIST_FILE`
  8. IBAN-shaped tokens whose check digit holds, outside the published documentation samples
     (working tree only, see `hygiene_iban.py`)

Exit code 0 strictly requires 0 findings.
"""

from __future__ import annotations

import argparse
import os
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from commit_email_audit import (
    check_commit_emails,
)
from hygiene_iban import (
    invented_iban,
)

ROOT = Path(__file__).resolve().parents[1]
SELF_REL = "scripts/check_public_hygiene.py"

ALLOWED_ENV_EXAMPLES = {".env.example", ".env.sample"}

FORBIDDEN_FILENAMES = {
    "AGENTS.md",  # hygiene: pattern-def
    "CLAUDE.md",  # hygiene: pattern-def
    ".clauderc",  # hygiene: pattern-def
    ".cursorrules",  # hygiene: pattern-def
    ".windsurfrules",  # hygiene: pattern-def
    ".env",
    "privateshot_ui.cfg",
    "privateshot_guard.cfg",
    "privateshot_heuristics.json",
    "lfm_bpe.bin",
    "ner_mbert_p0.bin",
    "ner_mbert_p1.bin",
    "ner_vocab.txt",
}

FORBIDDEN_EXTENSIONS = {
    ".pfx",
    ".p12",
    ".key",
    ".pem",
    ".cer",
    ".dpapi",
    ".exe",
    ".dll",
    ".obj",
    ".lib",
    ".pdb",
    ".png",
    ".jpg",
    ".jpeg",
    ".pdf",
    ".zip",
}

# Max single tracked file size (10 MB; tiny own ONNX models are ~0.75 MB each)
MAX_TRACKED_BYTES = 10 * 1024 * 1024

TEXT_EXTENSIONS = {
    ".py",
    ".cpp",
    ".h",
    ".c",
    ".rc",
    ".md",
    ".txt",
    ".json",
    ".yml",
    ".yaml",
    ".html",
    ".toml",
    ".ps1",
    ".sh",
    ".bat",
    ".cfg",
    ".ini",
}

TEXT_FILENAMES = {".gitignore", "CODEOWNERS", "LICENSE", "NOTICE", ".env.example", ".env.sample"}

# Strictly generic secret/token patterns that must never appear in public repos.
SECRET_PATTERNS: list[tuple[str, re.Pattern[str]]] = [
    ("github_token", re.compile(r"\b(?:ghp|gho|ghu|ghs|ghr)_[A-Za-z0-9]{20,}\b")),  # hygiene: pattern-def
    ("github_pat", re.compile(r"\bgithub_" + r"pat_[A-Za-z0-9_]{20,}\b")),  # hygiene: pattern-def
    ("stripe_key", re.compile(r"\bsk_" + r"(?:live|test)_[A-Za-z0-9]{16,}\b")),  # hygiene: pattern-def
    ("openai_key", re.compile(r"\bsk-" + r"(?:proj-)?[A-Za-z0-9_-]{24,}\b")),  # hygiene: pattern-def
    ("aws_access_key", re.compile(r"\bAKIA" + r"[0-9A-Z]{16}\b")),  # hygiene: pattern-def
    ("google_api_key", re.compile(r"\bAIza" + r"[0-9A-Za-z_-]{35}\b")),  # hygiene: pattern-def
    ("slack_token", re.compile(r"\bxox[baprs]-" + r"[A-Za-z0-9-]{10,}\b")),  # hygiene: pattern-def
    ("private_key_block", re.compile(r"-----BEGIN (?:RSA |EC |DSA |OPENSSH )?PRIVATE KEY-----")),  # hygiene: pattern-def
]

# Detector-regex definition files are allowed to contain regex syntax describing secret formats
# (never concrete secret values).
REGEX_DEF_ALLOWLIST = {
    "src/pipeline/pii_patterns.py",
    "src/native/privateshot_inference.cpp",
}

# Files explicitly allowlisted for RFC-1918 documentation/test examples (empty by default).
RFC1918_ALLOWLIST: set[str] = set()

# Generic absolute local paths (benign bare drive roots like `C:\` in UI docs stay allowed).
ABS_PATH_PATTERNS: list[tuple[str, re.Pattern[str]]] = [
    (
        "win_user_or_drive_path",
        re.compile(
            r"(?i)(?<![A-Za-z0-9_])(?:[A-Z]:[\\/](?:Users|Program Files|Windows|dev|Temp|Work)[\\/]|G:[\\/])"  # hygiene: pattern-def
        ),
    ),
    (
        "unix_home_path",
        re.compile(r"(?<![A-Za-z0-9_])(?:/home/[A-Za-z0-9._-]+|/Users/[A-Za-z0-9._-]+)"),  # hygiene: pattern-def
    ),
]

PRIVATE_NET_PATTERNS: list[tuple[str, re.Pattern[str]]] = [
    ("rfc1918_10", re.compile(r"\b10\.\d{1,3}\.\d{1,3}\.\d{1,3}\b")),  # hygiene: pattern-def
    ("rfc1918_192_168", re.compile(r"\b192\.168\.\d{1,3}\.\d{1,3}\b")),  # hygiene: pattern-def
    ("rfc1918_172", re.compile(r"\b172\.(?:1[6-9]|2\d|3[01])\.\d{1,3}\.\d{1,3}\b")),  # hygiene: pattern-def
]

AGENT_ARTIFACT_PATTERNS: list[tuple[str, re.Pattern[str]]] = [
    (
        "agent_artifact",
        re.compile(
            r"(?i)(?:\bco-authored-by\s*:|\bAGENTS\.md\b|\bCLAUDE\.md\b|\.clauderc\b|\.cursorrules\b|\.windsurfrules\b)"  # hygiene: pattern-def
        ),
    ),
]

# Names of the readers, models, methods and the machinery behind the work. They say who or
# what did a step, not what the project is - and the project is public. Like the IBAN rule
# this one keeps to the working tree: the published history carries the names of earlier
# waves, and rewriting history is not this gate's business.
INTERNAL_TOOLING_PATTERNS: list[tuple[str, re.Pattern[str]]] = [
    (
        "internal_tooling",
        re.compile(
            r"(?i:\bsubq(?:\b|[_-])|deepseek|savant|antigravity|cross[- _]?family|same[- _]?family"  # hygiene: pattern-def
            r"|modell-?familie|fremd-?familie|reasoning_exhausted|hub_write|reverse[- ]grill|\bmodell [abc]\b|\bfleet\b)"  # hygiene: pattern-def
            r"|\bEGM\b|\bAUDITOR_(?:RESULT|LIMIT)\b|\bCI_WIN_[A-F0-9]{7}\b"  # hygiene: pattern-def
        ),
    ),
]

# Commit author/committer email verification in Git history mode.
ALLOWED_COMMIT_EMAILS: set[str] = set()

# SHA-pinned legacy baseline: the platform's rebase-merge set a private primary address as the
# committer of these two commits. The address is already part of the published history, so the
# exemption does not keep it out - it keeps the gate from naming it again. It is pinned to the SHA
# and to the COMMITTER role; the author role and every other commit stay checked.
LEGACY_COMMITTER_EMAIL_EXEMPTIONS: dict[str, str] = {
    "b24c1583caa340b7df3f0ca79b528887df241e90": "platform rebase-merge rewrote the committer",
    "fdd7447132e6b416507d0f315ea86d5f56278be6": "platform rebase-merge rewrote the committer",
    "b3eaaf051cdeea133323fd8925477a7e7ef9a9fb": "platform rebase-merge rewrote the committer",
}

# The platform's merge UI stamps the account owner's verified address into the AUTHOR slot of the
# merge commit it creates, and its own bot address into the COMMITTER slot. That address belongs
# to the repository owner and is already published: a rewrite of the history is a red line and
# would not take it back out of the clones of third parties. The exemption is therefore named
# (one SHA) and property-verified - it applies only to the AUTHOR slot of a commit that really is
# a platform merge (two parents, the platform's committer, a merge subject, published branch). A
# different commit with the same name and the same address still falls. The owner has closed the
# way back by hiding the address in the GitHub account and by using a no-reply address as the
# repository-local git identity, so new commits need no exemption at all.
PLATFORM_MERGE_AUTHOR_EXEMPTIONS: dict[str, str] = {
    "70d1da9d867639fff3d5cee7608166124dde4238": "platform merge commit - the owner's own address in the author slot",
    "8ed6bfb0ff2e4f070b707d7ed953db9f2a2c5dd5": "platform merge commit - the owner's own address in the author slot",
    "ecaf15d2bebe2ff4d5ca9e92434148faed7aaaaf": "platform merge commit - the owner's own address in the author slot",
}

# Files/directories ignored when scanning working tree without Git (mirrors .gitignore).
UNTRACKED_SKIP_DIRS = {
    ".git",
    "build",
    "__pycache__",
    ".pytest_cache",
    ".venv",
    ".ruff_cache",
    ".mypy_cache",
    "Testkorpus",
}

SELF_PATTERN_MARKER = "# hygiene: pattern-def"


def _has_git_repo(root: Path) -> bool:
    return (root / ".git").exists()


def _load_extra_denylist() -> list[str]:
    """Load optional untracked local denylist substrings from HYGIENE_EXTRA_DENYLIST_FILE."""
    env_path = os.environ.get("HYGIENE_EXTRA_DENYLIST_FILE", "").strip()
    if not env_path:
        return []
    path = Path(env_path)
    if not path.is_file():
        return []
    terms: list[str] = []
    for raw in path.read_text(encoding="utf-8", errors="replace").splitlines():
        term = raw.strip()
        if not term or term.startswith("#"):
            continue
        terms.append(term.lower())
    return terms


def _load_allowed_commit_emails() -> set[str]:
    allowed = {email.lower() for email in ALLOWED_COMMIT_EMAILS}
    extra = os.environ.get("HYGIENE_ALLOWED_EMAILS", "").strip()
    if extra:
        for item in extra.split(","):
            cleaned = item.strip().lower()
            if cleaned:
                allowed.add(cleaned)
    return allowed


def _list_working_files(root: Path) -> list[Path]:
    if _has_git_repo(root):
        # Tracked files.
        res = subprocess.run(
            ["git", "ls-files", "-z"],
            cwd=str(root),
            capture_output=True,
            check=True,
        )
        rels = [p for p in res.stdout.decode("utf-8", errors="replace").split("\0") if p]
        tracked = [root / r for r in sorted(rels) if (root / r).is_file()]

        # Untracked, non-ignored files: git status --porcelain gives "?? " lines.
        # These are the files `git add` would pick up - they can carry secrets
        # just as tracked files can, and the gate must not skip them.
        untracked: list[Path] = []
        st = subprocess.run(
            ["git", "status", "--porcelain", "-z"],
            cwd=str(root),
            capture_output=True,
            check=True,
        )
        for entry in st.stdout.decode("utf-8", errors="replace").split("\0"):
            if not entry:
                continue
            # Porcelain v1 format: XY PATH or XY SRC -> DST for renames.
            code = entry[:2]
            path = entry[3:]
            if code.startswith("??"):
                p = root / path
                if p.is_file():
                    untracked.append(p)

        return tracked + untracked

    files: list[Path] = []
    for p in sorted(root.rglob("*")):
        if p.is_dir():
            continue
        rel_parts = p.relative_to(root).parts
        if any(part in UNTRACKED_SKIP_DIRS or part.startswith("PrivateShot_Portable_") for part in rel_parts):
            continue
        if p.name in FORBIDDEN_FILENAMES and p.parent.name == "models":
            continue
        if p.suffix.lower() in {".exe", ".dll", ".obj", ".lib", ".res", ".pdb", ".cer", ".zip"} and len(rel_parts) == 1:
            continue
        files.append(p)
    return files


def _scan_text_lines(
    source_label: str,
    text: str,
    findings: list[str],
    *,
    extra_denylist: list[str],
    is_regex_def: bool = False,
    is_rfc1918_allowed: bool = False,
    is_self: bool = False,
    iban: bool = True,
    internal_tooling: bool = False,
) -> None:
    for lineno, line in enumerate(text.splitlines(), 1):
        # Extra denylist applies unconditionally to EVERY line of EVERY file (including this script).
        if extra_denylist:
            lowered = line.lower()
            for term in extra_denylist:
                if term in lowered:
                    findings.append(f"[DENYLIST] {source_label}:{lineno}: matched local denylist entry")

        # An invented account in demo data. The message names the line, never the value.
        if iban and invented_iban(line) is not None:
            findings.append(f"[PII:iban] {source_label}:{lineno}: an IBAN-shaped token whose check digit holds")

        # Inside this script itself, only explicitly tagged pattern-definition lines are exempt
        # from the built-in generic regexes (never from the extra denylist above).
        if is_self and SELF_PATTERN_MARKER in line:
            continue

        for tag, rx in SECRET_PATTERNS:
            if is_regex_def and ('r"' in line or 'R"(' in line):
                continue
            if rx.search(line):
                findings.append(f"[SECRET:{tag}] {source_label}:{lineno}: {line.strip()[:120]}")
        for tag, rx in ABS_PATH_PATTERNS:
            if rx.search(line):
                findings.append(f"[PATH:{tag}] {source_label}:{lineno}: {line.strip()[:120]}")
        if not is_rfc1918_allowed:
            for tag, rx in PRIVATE_NET_PATTERNS:
                if rx.search(line):
                    findings.append(f"[NET:{tag}] {source_label}:{lineno}: {line.strip()[:120]}")
        for tag, rx in AGENT_ARTIFACT_PATTERNS:
            if rx.search(line):
                findings.append(f"[HYGIENE:{tag}] {source_label}:{lineno}: {line.strip()[:120]}")
        if internal_tooling:
            for tag, rx in INTERNAL_TOOLING_PATTERNS:
                if rx.search(line):
                    findings.append(f"[HYGIENE:{tag}] {source_label}:{lineno}: {line.strip()[:120]}")


def check_working_tree(root: Path, extra_denylist: list[str]) -> list[str]:
    findings: list[str] = []
    for path in _list_working_files(root):
        rel = path.relative_to(root).as_posix()
        name = path.name
        if name in FORBIDDEN_FILENAMES or (name.startswith(".env") and name not in ALLOWED_ENV_EXAMPLES):
            findings.append(f"[FORBIDDEN_FILE] {rel}")
        is_doc_screenshot = rel.startswith(("docs/screenshots/", "docs/launch/")) and path.suffix.lower() == ".png"
        if path.suffix.lower() in FORBIDDEN_EXTENSIONS and not is_doc_screenshot:
            findings.append(f"[FORBIDDEN_BINARY] {rel}")
        if path.stat().st_size > MAX_TRACKED_BYTES:
            findings.append(f"[OVERSIZED] {rel} ({path.stat().st_size:,} bytes > {MAX_TRACKED_BYTES:,})")

        if path.suffix.lower() in TEXT_EXTENSIONS or name in TEXT_FILENAMES:
            txt = path.read_text(encoding="utf-8", errors="replace")
            _scan_text_lines(
                rel,
                txt,
                findings,
                extra_denylist=extra_denylist,
                is_regex_def=(rel in REGEX_DEF_ALLOWLIST),
                is_rfc1918_allowed=(rel in RFC1918_ALLOWLIST),
                is_self=(rel == SELF_REL),
                internal_tooling=True,
            )
    return findings


def check_git_history(root: Path, extra_denylist: list[str]) -> list[str]:
    if not _has_git_repo(root):
        return []
    findings: list[str] = []
    allowed_emails = _load_allowed_commit_emails()

    # The IBAN rule keeps to the working tree: the first release carried two invented ones into
    # the published history, and a rewrite would not take them back out of the clones.

    # 1. Check commit headers (author/committer name, email, subject, body)
    hdr = subprocess.run(
        ["git", "log", "HEAD", "--format=COMMIT %H%nAUTHOR %an <%ae>%nCOMMITTER %cn <%ce>%n%B"],
        cwd=str(root),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        check=True,
    )
    findings.extend(
        check_commit_emails(
            root, hdr.stdout, allowed_emails,
            LEGACY_COMMITTER_EMAIL_EXEMPTIONS, PLATFORM_MERGE_AUTHOR_EXEMPTIONS,
        )
    )
    _scan_text_lines("git-log-headers", hdr.stdout, findings, extra_denylist=extra_denylist, iban=False)

    # 2. Check the full patch history of HEAD (including this script itself).
    #    The scope is HEAD, never --all: CI checks out with fetch-depth 0, so
    #    every sibling branch exists as a remote-tracking ref there. Scanning
    #    those would make this gate's verdict depend on which branches
    #    happen to be pushed - a leak on an unmerged branch would turn main's
    #    CI red without ever being merged. A pull request checks out its own
    #    head, so a branch still fails at the merge boundary, where it counts.
    diff = subprocess.run(
        ["git", "log", "HEAD", "-p"],
        cwd=str(root),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        check=True,
    )
    current_file = "git-history"
    is_regex_def = False
    is_rfc1918_allowed = False
    is_self = False
    for line in diff.stdout.splitlines():
        if line.startswith("+++ b/"):
            current_file = line[6:].strip()
            is_regex_def = current_file in REGEX_DEF_ALLOWLIST
            is_rfc1918_allowed = current_file in RFC1918_ALLOWLIST
            is_self = current_file == SELF_REL
            continue
        if not line.startswith("+") or line.startswith("+++"):
            continue
        content = line[1:]
        _scan_text_lines(
            f"git-history:{current_file}",
            content,
            findings,
            extra_denylist=extra_denylist,
            iban=False,
            is_regex_def=is_regex_def,
            is_rfc1918_allowed=is_rfc1918_allowed,
            is_self=is_self,
        )
    return findings


def _parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Zero-leak public-repository hygiene gate (working tree + HEAD git history)."
    )
    parser.add_argument(
        "--history",
        action="store_true",
        help="Require and scan full Git history in addition to the working tree.",
    )
    parser.add_argument(
        "--working-tree-only",
        action="store_true",
        help="Scan only the working tree and skip Git history.",
    )
    return parser.parse_args(argv)


def main(argv: list[str] | None = None) -> int:
    args = _parse_args(argv)
    extra_denylist = _load_extra_denylist()
    has_git = _has_git_repo(ROOT)

    if args.history and not has_git:
        print("[FAIL] --history requested, but no .git directory found.")
        return 1

    findings = check_working_tree(ROOT, extra_denylist)
    scan_history = (not args.working_tree_only) and (args.history or has_git)
    if scan_history:
        findings.extend(check_git_history(ROOT, extra_denylist))

    mode = "working tree + HEAD history" if scan_history else "working tree only"
    if extra_denylist:
        mode += f" (+{len(extra_denylist)} local denylist entries)"

    if scan_history:
        for sha, reason in sorted(LEGACY_COMMITTER_EMAIL_EXEMPTIONS.items()):
            print(f"[INFO] SHA-pinned legacy committer baseline: {sha[:12]} ({reason})")
        for sha, reason in sorted(PLATFORM_MERGE_AUTHOR_EXEMPTIONS.items()):
            print(f"[INFO] SHA-pinned platform merge author baseline: {sha[:12]} ({reason})")

    if findings:
        print(f"[FAIL] Public hygiene gate failed ({len(findings)} finding(s), scope: {mode}):")
        for item in findings[:100]:
            print("  -", item)
        if len(findings) > 100:
            print(f"  ... ({len(findings) - 100} additional findings omitted)")
        return 1

    print(f"[PASS] Public hygiene gate clean: 0 findings ({mode}).")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
