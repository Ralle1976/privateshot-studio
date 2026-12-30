"""The build must be warning-free, and the CI has to say so.

The build was green while five warnings stood in its log, and nobody read them: a
green job that carries a warning teaches nobody anything. The gate writes the
build log to a file and fails the job on the first compiler warning.
"""
from __future__ import annotations

from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CI = (ROOT / ".github" / "workflows" / "ci.yml").read_text(encoding="utf-8")


def test_the_build_writes_a_log_the_gate_can_read() -> None:
    assert "Tee-Object -FilePath build/build.log" in CI, "the build log is not written to a file"
    assert "Tee-Object -FilePath build/bench_build.log" in CI, "the log of the bench build is not written to a file"
    # The folder does not exist on a fresh runner: the log cannot be written without it.
    assert "New-Item -ItemType Directory -Force -Path build" in CI, "the build log has no folder to land in"
    # The build must still fail the job when it fails: the pipe must not swallow the exit code.
    assert CI.count("if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }") >= 2, "a failed build would go on"


def test_the_gate_fails_the_job_on_a_warning() -> None:
    assert 'Select-String -LiteralPath $log -Pattern "warning (C|LNK)\\d+"' in CI, (
        "the gate does not look for a compiler warning"
    )
    assert 'Write-Host "the build carries a warning"; exit 1' in CI, "the gate warns and lets the job pass"
    # Both builds are read: a warning in the bench build counts as much as one in the program.
    assert CI.count("build/build.log") >= 2 and CI.count("build/bench_build.log") >= 2
