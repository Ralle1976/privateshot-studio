"""Release preconditions for PrivateShot - one check function per gate.

Used by scripts/release_readiness.py. Every check returns a Check with a
status (PASS/FAIL/WARN/SKIP) and a one-line detail, so the caller can print
a compact checklist and decide GO / NO-GO.

The semantic gate lives in scripts/release_tags.py: the commit that is about to be
tagged must carry the privacy fixes, and the published tags that still ship the
old behaviour are reported as a disclosure obligation.
"""

from __future__ import annotations

import re
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from release_base import (
    STATUS_FAIL,
    STATUS_PASS,
    STATUS_SKIP,
    STATUS_WARN,
    Check,
    git,
    run_cmd,
)
from release_tags import check_public_tags, check_release_candidate

from benchmarks.binary_freshness import APP_EXE, BAUM_KOPIEN, SETUP_EXE, stale_meldung
from package_portable import APP_VERSION

# Native self-tests the shipped build must pass. Same flags build_native.py runs.
NATIVE_GATES: list[tuple[str, list[str]]] = [
    ("self-test", ["--self-test"]),
    ("export policy", ["--test-export-policy"]),
    ("ink growth", ["--test-ink-growth"]),
    ("blur scale", ["--test-blur-scale"]),
    ("v2 workflow", ["--test-v2-workflow"]),
    ("v3 annotations", ["--test-v3-annotations"]),
    ("knowledge pack", ["--test-knowledge-pack"]),
    ("file guard", ["--test-file-guard"]),
    ("diag pipe", ["--test-diag-pipe"]),
    ("image file io", ["--test-image-file-io"]),
    ("window capture", ["--test-window-capture"]),
    ("snip overlay", ["--test-snip-overlay"]),
    ("scroll capture", ["--test-scroll-capture"]),
]

FORBIDDEN_NETWORK_DLLS = {"ws2_32.dll", "wininet.dll", "winhttp.dll", "mswsock.dll"}


def check_git_state(root: Path) -> Check:
    rc, out = git(root, "status", "--porcelain")
    if rc != 0:
        return Check("Working tree", STATUS_FAIL, "git status failed")
    if out.strip():
        lines = [ln for ln in out.splitlines() if ln.strip()]
        return Check("Working tree", STATUS_FAIL, f"{len(lines)} uncommitted change(s)")
    rc, branch = git(root, "rev-parse", "--abbrev-ref", "HEAD")
    if rc != 0:
        return Check("Working tree", STATUS_FAIL, "cannot read the current branch")
    branch = branch.strip()
    if branch in ("main", "master"):
        return Check("Working tree", STATUS_FAIL, f"on '{branch}' - tag a reviewed commit, not the branch tip")
    rc, sha = git(root, "rev-parse", "HEAD")
    return Check("Working tree", STATUS_PASS, f"clean, branch '{branch}', HEAD {sha.strip()[:12]}")


def check_hygiene(root: Path) -> Check:
    rc, out = run_cmd([sys.executable, "scripts/check_public_hygiene.py", "--history"], root)
    if rc != 0:
        tail = out.splitlines()[-1] if out else "hygiene gate failed"
        return Check("Zero-leak hygiene", STATUS_FAIL, tail)
    findings = "0 findings" if "0 findings" in out else "clean"
    return Check("Zero-leak hygiene", STATUS_PASS, f"working tree + full history, {findings}")


def check_lint(root: Path) -> Check:
    rc, out = run_cmd([sys.executable, "-m", "ruff", "check", "."], root)
    if rc != 0:
        tail = out.splitlines()[-1] if out else "ruff failed"
        return Check("Lint (ruff)", STATUS_FAIL, tail)
    return Check("Lint (ruff)", STATUS_PASS, "no findings")


def check_typecheck(root: Path) -> Check:
    rc, out = run_cmd([sys.executable, "-m", "mypy"], root)
    if rc != 0:
        tail = out.splitlines()[-1] if out else "mypy failed"
        return Check("Typecheck (mypy)", STATUS_FAIL, tail)
    return Check("Typecheck (mypy)", STATUS_PASS, "no issues")


def check_version_identity(root: Path) -> Check:
    """The PE version resources, the packaging version and the docs must agree."""
    problems: list[str] = []
    version_tuple = APP_VERSION.replace("-", ".").split(".")
    if len(version_tuple) != 3:
        return Check("Release identity", STATUS_FAIL, f"APP_VERSION '{APP_VERSION}' is not a 3-part version")
    file_version = ",".join(version_tuple) + ",0"
    for name in ("resources.rc", "installer.rc"):
        content = (root / "src" / "native" / name).read_text(encoding="utf-8", errors="replace")
        if not re.search(rf"FILEVERSION\s+{re.escape(file_version)}\b", content):
            problems.append(f"{name} does not carry FILEVERSION {file_version}")
    for doc in ("README.md", "CHANGELOG.md"):
        text = (root / doc).read_text(encoding="utf-8", errors="replace")
        if APP_VERSION not in text:
            problems.append(f"{doc} does not mention v{APP_VERSION}")
    if problems:
        return Check("Release identity", STATUS_FAIL, "; ".join(problems))
    return Check("Release identity", STATUS_PASS, f"v{APP_VERSION} consistent in PE resources, README and CHANGELOG")


def check_changelog(root: Path) -> Check:
    text = (root / "CHANGELOG.md").read_text(encoding="utf-8", errors="replace")
    if APP_VERSION not in text:
        return Check("CHANGELOG", STATUS_FAIL, f"CHANGELOG.md does not mention v{APP_VERSION}")
    if "## [Unreleased]" not in text:
        return Check("CHANGELOG", STATUS_WARN, "no [Unreleased] section")
    return Check("CHANGELOG", STATUS_PASS, f"v{APP_VERSION} documented")


def check_showcase(root: Path) -> Check:
    rc, out = run_cmd([sys.executable, "scripts/check_showcase_freshness.py"], root)
    if rc != 0:
        tail = out.splitlines()[-1] if out else "showcase drift"
        return Check("Showcase matches the binary", STATUS_FAIL, tail)
    import check_showcase_freshness as csf
    count = len(csf.SHOWCASE_SPEC)
    return Check("Showcase matches the binary", STATUS_PASS, f"{count}/{count} PNGs byte-identical to the shipped render")


def check_binary_freshness(root: Path) -> Check:
    """The shipped binaries are the ones the current sources build.

    A stale binary turns the native gates into a statement about yesterday's code.
    Every copy in the tree is judged, the ones build_native.py puts in the repo
    root included; a binary from outside the tree is not.
    """
    if not (root / APP_EXE).is_file():
        return Check("Binaries match the sources", STATUS_SKIP, f"build/{APP_EXE.name} not present - build it first")
    stale_notes = list(dict.fromkeys(
        meldung for name in (APP_EXE.name, SETUP_EXE.name) for pfad in BAUM_KOPIEN[name]
        if (meldung := stale_meldung(root / pfad, root))))
    if stale_notes:
        return Check("Binaries match the sources", STATUS_FAIL, "; ".join(stale_notes))
    # Not built is not judged. The checklist may not call that "matches the sources".
    unbuilt = [pfad.name for pfad in (APP_EXE, SETUP_EXE) if not (root / pfad).is_file()]
    if unbuilt:
        return Check("Binaries match the sources", STATUS_WARN, f"not built, not judged: {', '.join(unbuilt)}")
    return Check("Binaries match the sources", STATUS_PASS,
                 "no copy in the tree is older than any of its known inputs")


def check_native_gates(root: Path, skip_slow: bool) -> Check:
    exe = root / "build" / "PrivateShot.exe"
    if not exe.is_file():
        return Check("Native gates", STATUS_SKIP, "build/PrivateShot.exe not present - build it first")
    if skip_slow:
        return Check("Native gates", STATUS_SKIP, "skipped by --skip-slow")
    failed: list[str] = []
    with tempfile.TemporaryDirectory(prefix="ps_release_selftest_") as td:
        for name, flags in NATIVE_GATES:
            run_flags = [*flags, str(Path(td) / "privateshot_selftest_out.png")] if name == "self-test" else flags
            rc, out = run_cmd([str(exe), *run_flags], root, timeout=300)
            if rc != 0:
                tail = out.splitlines()[-1] if out else "no output"
                failed.append(f"{name}: {tail}")
    if failed:
        return Check("Native gates", STATUS_FAIL, "; ".join(failed))
    return Check("Native gates", STATUS_PASS, f"{len(NATIVE_GATES)}/{len(NATIVE_GATES)} self-tests pass")


def check_leak_gate(root: Path, skip_slow: bool) -> Check:
    """The leak suite over the shipped binary: no ink left, no 2nd-OCR survivors.

    The checklist carried this gate as text only; here it runs for real -
    the same suite the benchmarks folder ships, against build/PrivateShot.exe.
    """
    exe = root / "build" / "PrivateShot.exe"
    if not exe.is_file():
        return Check("Leak gate", STATUS_SKIP, "build/PrivateShot.exe not present - build it first")
    if skip_slow:
        return Check("Leak gate", STATUS_SKIP, "skipped by --skip-slow")
    rc, out = run_cmd(
        [sys.executable, "benchmarks/leak_check_suite.py", "--exe", str(exe)],
        root, timeout=900,
    )
    if rc != 0:
        tail = "\n".join(out.splitlines()[-3:]) if out else "no output"
        return Check("Leak gate", STATUS_FAIL, tail.replace("\n", "; "))
    if "Pass II (NER) did not run" in out:
        # The proof needs both readers. Without the NER weights the suite checks
        # less and still exits 0 - a release gate that certifies the weaker
        # proof would be a false assurance.
        return Check("Leak gate", STATUS_FAIL,
                     "Pass II (the second model) did not run - fetch the NER weights")
    return Check("Leak gate", STATUS_PASS, f"leak suite clean over {exe.name}")


def check_pe_offline(root: Path) -> Check:
    exe = root / "build" / "PrivateShot.exe"
    if not exe.is_file():
        return Check("Offline PE (0 network DLLs)", STATUS_SKIP, "build/PrivateShot.exe not present")
    try:
        import pefile  # type: ignore
    except ImportError:
        return Check("Offline PE (0 network DLLs)", STATUS_SKIP, "pefile not installed")
    try:
        pe = pefile.PE(str(exe))
        imported = {entry.dll.decode().lower() for entry in pe.DIRECTORY_ENTRY_IMPORT}
        pe.close()
    except Exception as exc:
        return Check("Offline PE (0 network DLLs)", STATUS_FAIL, f"PE could not be read: {exc}")
    found = FORBIDDEN_NETWORK_DLLS.intersection(imported)
    if found:
        return Check("Offline PE (0 network DLLs)", STATUS_FAIL, f"forbidden DLLs in the import table: {sorted(found)}")
    return Check("Offline PE (0 network DLLs)", STATUS_PASS, f"{len(imported)} imported DLLs, 0 network DLLs")


def collect(root: Path, skip_slow: bool = False) -> list[Check]:
    """Run every release precondition and return the checklist."""
    return [
        check_git_state(root),
        check_hygiene(root),
        check_lint(root),
        check_typecheck(root),
        check_version_identity(root),
        check_changelog(root),
        check_showcase(root),
        check_release_candidate(root),
        check_public_tags(root),
        check_binary_freshness(root),
        check_native_gates(root, skip_slow),
        check_leak_gate(root, skip_slow),
        check_pe_offline(root),
    ]


def main(argv: list[str] | None = None) -> int:
    """Standalone CLI: run all release preconditions and print a compact checklist."""
    import argparse
    parser = argparse.ArgumentParser(description="Release preconditions for PrivateShot.")
    parser.add_argument("--skip-slow", action="store_true", help="Skip slow native/leak gates")
    args = parser.parse_args(argv)
    root = Path(__file__).resolve().parents[1]
    checks = collect(root, skip_slow=args.skip_slow)
    failed = 0
    for c in checks:
        mark = {"PASS": "[PASS]", "FAIL": "[FAIL]", "WARN": "[WARN]", "SKIP": "[SKIP]"}.get(c.status, "[?]")
        print(f"{mark} {c.name}: {c.detail}")
        if c.status == STATUS_FAIL:
            failed += 1
    if failed:
        print(f"\n[FAIL] {failed} check(s) failed.")
        return 1
    print("\n[PASS] All release preconditions green.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
