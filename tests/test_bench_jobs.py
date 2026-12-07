"""The job file of bench_eval.exe: a mode the driver does not know is refused, not guessed."""

from __future__ import annotations

import subprocess
from pathlib import Path

import pytest

from tests.test_native_fixes import BENCH_EXE, REPO_ROOT


def test_unknown_job_mode_is_skipped(tmp_path: Path) -> None:
    """The layer mask belongs to 'tok' alone. Measured before the guard, a job written as
    'img@63' fell through to the token reader: with a real image behind it the process
    died (0xC0000409), with a missing one it wrote an empty result file that looked
    like a clean run."""
    if not BENCH_EXE.is_file():
        pytest.skip(f"{BENCH_EXE} not built")
    jobs = tmp_path / "jobs.tsv"
    out = tmp_path / "never.json"
    jobs.write_text(f"img@63\t{tmp_path / 'scene.png'}\t{out}\n", encoding="utf-8")
    res = subprocess.run([str(BENCH_EXE), str(jobs)], cwd=str(REPO_ROOT), capture_output=True, text=True, encoding="utf-8", timeout=120, check=False)
    assert res.returncode == 0, res.stderr
    assert "unknown mode 'img@63'" in res.stderr
    assert not out.exists()


def test_known_modes_still_run(tmp_path: Path) -> None:
    """The guard must not eat a mode the header of bench_eval.cpp names."""
    if not BENCH_EXE.is_file():
        pytest.skip(f"{BENCH_EXE} not built")
    tsv = tmp_path / "tok.tsv"
    tsv.write_text("40\t40\t60\t14\t0\t0\tAnna\n", encoding="utf-8")
    specs = [f"{mode}\t{tsv}" for mode in ("tok", "tok@63", "tok@0@127", "need", "s1dump_tok")]
    jobs = tmp_path / "jobs.tsv"
    lines, outs = [], []
    for i, spec in enumerate(specs):
        out = tmp_path / f"out{i}.json"
        lines.append(f"{spec}\t{out}\n")
        outs.append(out)
    jobs.write_text("".join(lines), encoding="utf-8")
    res = subprocess.run([str(BENCH_EXE), str(jobs)], cwd=str(REPO_ROOT), capture_output=True, text=True, encoding="utf-8", timeout=120, check=False)
    assert res.returncode == 0, res.stderr
    assert "unknown mode" not in res.stderr
    assert all(out.is_file() for out in outs), res.stderr
