"""Shared primitives for the PrivateShot release gates.

Kept free of any gate logic so the gate modules stay independent of each
other: release_checks.py and release_tags.py both build on this.
"""

from __future__ import annotations

import subprocess
from pathlib import Path

STATUS_PASS = "PASS"
STATUS_FAIL = "FAIL"
STATUS_WARN = "WARN"
STATUS_SKIP = "SKIP"


class Check:
    __slots__ = ("detail", "name", "status")

    def __init__(self, name: str, status: str, detail: str) -> None:
        self.name = name
        self.status = status
        self.detail = detail


def run_cmd(cmd: list[str], cwd: Path, timeout: int = 900) -> tuple[int, str]:
    try:
        proc = subprocess.run(
            cmd, cwd=str(cwd), capture_output=True, text=True, errors="replace",
            timeout=timeout, check=False,
        )
    except (OSError, subprocess.TimeoutExpired) as exc:
        return 1, str(exc)
    out = (proc.stdout or "") + (proc.stderr or "")
    return proc.returncode, out.strip()


def git(root: Path, *args: str) -> tuple[int, str]:
    return run_cmd(["git", *args], root)
