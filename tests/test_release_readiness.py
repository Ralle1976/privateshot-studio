"""Tests for the release readiness gate (scripts/release_checks.py).

The gate that blocks a release is check_release_candidate(): the commit that is
about to be tagged must carry the privacy fixes the product has since shipped.
check_public_tags() reports the tags that are already published but still ship
the old behaviour - those cannot be un-published, so they are a disclosure
obligation rather than a blocker.

These tests build throwaway git repositories so the verdict is proven against
known tag contents instead of the live repository state.
"""

from __future__ import annotations

import os
import subprocess
import sys
import time
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "scripts"))

import release_checks as rc
import release_tags as rt

# Every marker the release gate looks for; a file can carry more than one.
MARKER_FILES = {
    "src/native/export_policy.cpp": ("PromoteOpenDoubtsToRedact",),
    "src/native/main_win32.cpp": ("ResolveExportDoubts",),
    "src/native/redaction_ops_box.cpp": ("GrowBoxToInk",),
    "src/native/redaction_ops_pixel_ops.cpp": ("BlurRadius",),
    "src/native/ip_detect.cpp": ("IpLiteralKind",),
}


def _git(repo: Path, *args: str) -> None:
    subprocess.run(["git", *args], cwd=str(repo), check=True, capture_output=True)


def _make_repo(tmp_path: Path, with_fixes: bool, name: str = "repo") -> Path:
    repo = tmp_path / name
    repo.mkdir()
    _git(repo, "init", "-q")
    _git(repo, "config", "user.email", "test@example.invalid")
    _git(repo, "config", "user.name", "Test")
    (repo / "keep.txt").write_text("base\n", encoding="utf-8")
    _git(repo, "add", ".")
    _git(repo, "commit", "-q", "-m", "base")
    if with_fixes:
        for rel, markers in MARKER_FILES.items():
            target = repo / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text("".join(f"// {marker}\n" for marker in markers), encoding="utf-8")
        _git(repo, "add", ".")
        _git(repo, "commit", "-q", "-m", "privacy fixes")
    return repo


def _tag(repo: Path, name: str) -> None:
    _git(repo, "tag", "-a", name, "-m", name)


def test_the_privacy_markers_point_at_real_code():
    """A marker whose symbol is not in the named file reports the fix as missing.

    That would make the gate report NO-GO for every commit - including a
    correct one - and the finding would be indistinguishable from a real
    regression.
    """
    for name, markers in rt.PRIVACY_CAPABILITIES:
        for rel, needle in markers:
            path = REPO_ROOT / rel
            assert path.is_file(), f"{name}: marker file does not exist: {rel}"
            content = path.read_text(encoding="utf-8", errors="replace")
            assert needle in content, f"{name}: '{needle}' is not in {rel}"


def test_the_current_tree_carries_every_privacy_fix():
    missing = rt.missing_capabilities(REPO_ROOT, "HEAD")
    assert not missing, f"the tree is missing privacy fixes: {missing}"


def test_a_commit_without_the_privacy_fixes_blocks_the_release(tmp_path):
    repo = _make_repo(tmp_path, with_fixes=False)
    check = rt.check_release_candidate(repo)
    assert check.status == rt.STATUS_FAIL
    assert "4/4" in check.detail


def test_a_commit_with_the_privacy_fixes_passes(tmp_path):
    repo = _make_repo(tmp_path, with_fixes=True)
    check = rt.check_release_candidate(repo)
    assert check.status == rt.STATUS_PASS, check.detail


def test_a_published_tag_without_the_fixes_is_reported_but_does_not_block(tmp_path):
    """A published tag cannot be un-published - it is a disclosure, not a blocker."""
    repo = _make_repo(tmp_path, with_fixes=False)
    _tag(repo, "v1.0.0")
    check = rt.check_public_tags(repo)
    assert check.status == rt.STATUS_WARN, check.detail
    assert "v1.0.0" in check.detail


def test_a_published_tag_with_the_fixes_is_reported_as_current(tmp_path):
    repo = _make_repo(tmp_path, with_fixes=True)
    _tag(repo, "v1.0.0")
    check = rt.check_public_tags(repo)
    assert check.status == rt.STATUS_PASS, check.detail


def test_a_stale_tag_does_not_block_a_correct_release(tmp_path):
    """The workflow is: run the gate, then tag. The gate must not be a deadlock."""
    repo = _make_repo(tmp_path, with_fixes=False, name="old")
    _tag(repo, "v1.0.0")

    candidate = _make_repo(tmp_path, with_fixes=True, name="candidate")
    _git(candidate, "remote", "add", "origin", str(repo))
    _git(candidate, "fetch", "-q", "origin", "--tags")
    _git(candidate, "tag", "-a", "v1.1.0", "-m", "v1.1.0")

    assert rt.check_release_candidate(candidate).status == rt.STATUS_PASS
    public = rt.check_public_tags(candidate)
    assert public.status == rt.STATUS_WARN, public.detail
    assert "v1.0.0" in public.detail


def test_no_tag_at_all_is_only_a_warning(tmp_path):
    repo = _make_repo(tmp_path, with_fixes=True)
    check = rt.check_public_tags(repo)
    assert check.status == rt.STATUS_WARN
    assert "no tag" in check.detail


def test_check_git_state_detects_a_dirty_tree(tmp_path):
    repo = _make_repo(tmp_path, with_fixes=True)
    (repo / "keep.txt").write_text("changed\n", encoding="utf-8")
    check = rc.check_git_state(repo)
    assert check.status == rt.STATUS_FAIL
    assert "uncommitted" in check.detail


def test_check_git_state_rejects_branching_from_main(tmp_path):
    repo = _make_repo(tmp_path, with_fixes=True)
    _git(repo, "branch", "-M", "main")
    check = rc.check_git_state(repo)
    assert check.status == rt.STATUS_FAIL
    assert "main" in check.detail


def test_check_git_state_accepts_a_clean_feature_branch(tmp_path):
    repo = _make_repo(tmp_path, with_fixes=True)
    _git(repo, "branch", "-M", "fleet/some-job")
    check = rc.check_git_state(repo)
    assert check.status == rt.STATUS_PASS, check.detail


@pytest.mark.parametrize("flag", ["--json"])
def test_the_gate_runs_end_to_end_and_reports_a_verdict(flag):
    proc = subprocess.run(
        [sys.executable, "scripts/release_readiness.py", flag, "--skip-slow"],
        cwd=str(REPO_ROOT), capture_output=True, text=True, errors="replace", check=False,
    )
    assert proc.returncode in (0, 1), proc.stdout + proc.stderr
    if flag == "--json":
        import json
        payload = json.loads(proc.stdout)
        assert payload["version"]
        assert payload["go"] is (proc.returncode == 0)
        assert len(payload["checks"]) >= 8


def test_leak_gate_skips_without_the_binary(tmp_path):
    """No build/PrivateShot.exe: the gate reports SKIP, not a phantom failure."""
    check = rc.check_leak_gate(tmp_path, skip_slow=False)
    assert check.status == rc.STATUS_SKIP


def test_leak_gate_skips_when_slow_checks_are_off(tmp_path):
    (tmp_path / "build").mkdir()
    (tmp_path / "build" / "PrivateShot.exe").write_bytes(b"")
    check = rc.check_leak_gate(tmp_path, skip_slow=True)
    assert check.status == rc.STATUS_SKIP


def test_leak_gate_fails_when_the_suite_fails(tmp_path, monkeypatch):
    """A non-zero suite exit makes the gate FAIL with the suite's tail."""
    (tmp_path / "build").mkdir()
    (tmp_path / "build" / "PrivateShot.exe").write_bytes(b"")
    monkeypatch.setattr(rc, "run_cmd", lambda cmd, root, timeout=0: (
        3, "scene P09 leak: 412 pixels\nsecond_ocr survivors: 2\n"))
    check = rc.check_leak_gate(tmp_path, skip_slow=False)
    assert check.status == rc.STATUS_FAIL
    assert "P09" in check.detail


def test_leak_gate_passes_when_the_suite_is_clean(tmp_path, monkeypatch):
    (tmp_path / "build").mkdir()
    (tmp_path / "build" / "PrivateShot.exe").write_bytes(b"")
    monkeypatch.setattr(rc, "run_cmd", lambda cmd, root, timeout=0: (0, "ok"))
    check = rc.check_leak_gate(tmp_path, skip_slow=False)
    assert check.status == rc.STATUS_PASS


def test_leak_gate_fails_when_pass_ii_did_not_run(tmp_path, monkeypatch):
    """The proof needs both readers.

    Without the NER weights the leak suite checks less and still exits 0. A
    release gate that certifies the weaker proof would be a false assurance
    about the one thing the product promises.
    """
    (tmp_path / "build").mkdir()
    (tmp_path / "build" / "PrivateShot.exe").write_bytes(b"")
    monkeypatch.setattr(rc, "run_cmd", lambda cmd, root, timeout=0: (
        0, "[NOTE] Pass II (NER) did not run - weights not fetched.\n[PASS] ...\n"))
    check = rc.check_leak_gate(tmp_path, skip_slow=False)
    assert check.status == rc.STATUS_FAIL
    assert "Pass II" in check.detail


def test_binary_freshness_skips_without_the_binary(tmp_path):
    check = rc.check_binary_freshness(tmp_path)
    assert check.status == rc.STATUS_SKIP


def test_binary_freshness_fails_on_a_stale_binary(tmp_path):
    """A release gate over yesterday's binary certifies yesterday's code."""
    (tmp_path / "build").mkdir()
    app = tmp_path / "build" / "PrivateShot.exe"
    app.write_bytes(b"")
    (tmp_path / "src" / "native").mkdir(parents=True)
    (tmp_path / "src" / "native" / "main_win32.cpp").write_text("// changed\n", encoding="utf-8")
    # Aged on purpose: two writes inside one clock tick share a timestamp, so the
    # order of the two writes above says nothing about which file is newer.
    vorhin = time.time() - 60
    os.utime(app, (vorhin, vorhin))
    check = rc.check_binary_freshness(tmp_path)
    assert check.status == rc.STATUS_FAIL and "python build_native.py" in check.detail


def test_binary_freshness_passes_when_no_source_is_newer(tmp_path):
    (tmp_path / "build").mkdir()
    for name in ("PrivateShot.exe", "PrivateShot-Setup.exe"):
        (tmp_path / "build" / name).write_bytes(b"")
    check = rc.check_binary_freshness(tmp_path)
    assert check.status == rc.STATUS_PASS, check.detail


def test_binary_freshness_warns_over_a_shipped_binary_that_was_never_built(tmp_path):
    """A missing installer is not judged - that is a warning, not a pass."""
    (tmp_path / "build").mkdir()
    (tmp_path / "build" / "PrivateShot.exe").write_bytes(b"")
    check = rc.check_binary_freshness(tmp_path)
    assert check.status == rc.STATUS_WARN and "PrivateShot-Setup.exe" in check.detail


def test_binary_freshness_judges_the_copy_in_the_repo_root_too(tmp_path):
    """build_native.py copies the app to the repo root: a stale twin there must not pass.

    The checklist used to read build/ alone and called the sources fresh beside it.
    """
    (tmp_path / "src" / "native").mkdir(parents=True)
    (tmp_path / "src" / "native" / "main_win32.cpp").write_text("// current\n", encoding="utf-8")
    (tmp_path / "build").mkdir()
    vorhin = time.time() - 60
    for name in ("PrivateShot.exe", "PrivateShot-Setup.exe"):
        (tmp_path / "build" / name).write_bytes(b"")  # built after the source
        kopie = tmp_path / name
        kopie.write_bytes(b"")
        os.utime(kopie, (vorhin, vorhin))  # the twin in the repo root is from before it
    check = rc.check_binary_freshness(tmp_path)
    assert check.status == rc.STATUS_FAIL and "python build_native.py" in check.detail


def test_binary_freshness_is_wired_into_the_checklist():
    import inspect
    assert "check_binary_freshness(root)" in inspect.getsource(rc.collect)


def test_leak_gate_is_wired_into_the_checklist():
    """collect() must run the gate - a wired-out gate is checklist text again."""
    import inspect
    assert "check_leak_gate(root, skip_slow)" in inspect.getsource(rc.collect)
