"""The one way a benchmark script starts a build binary: fresh, present, or not at all.

Wave 12 gave the four gates and the test guard one staleness rule
(`binary_freshness.py`). The benchmark scripts kept their own copy of the same
three lines - `--exe` or a default, `subprocess.run(...)`, "a non-zero exit
stops me" - so eleven of them started whatever lay in `build/`: a stale binary,
or an absent one that died on the spawn. A green suite over yesterday's engine
certifies nothing, which is the sentence the rule already holds the gates to.

The judgment happens where the path is resolved, not when the process starts: a
suite renders its scenes first, and it would die of a missing font or model
before it ever said the binary is stale. Refusing there also names the remedy.

A non-zero exit of the binary is a measurement that did not happen, not a
finding: `starte(..., bei_fehler=...)` ends on exit 2, the code the gates
already use for a stale or absent binary. A script that judges the binary's own
output first passes `bei_fehler=None` and reads `returncode` itself.
"""
from __future__ import annotations

import os
import subprocess
import sys
from collections.abc import Mapping
from pathlib import Path
from typing import NoReturn

try:  # imported as `benchmarks.binary_spawn` (release checks do it that way) ...
    from .binary_freshness import ROOT, fehlt_meldung, messfehler
except ImportError:  # ... or from a script that put benchmarks/ on sys.path
    from binary_freshness import ROOT, fehlt_meldung, messfehler


def ende_mit_messfehler(zeile: str) -> NoReturn:
    """Print the measurement error and leave with 2: a run that did not happen is not a finding."""
    print(zeile)
    raise SystemExit(2)


def pruefe(exe: Path, root: Path = ROOT) -> str | None:
    """The `[MESSFEHLER]` line that forbids starting `exe`; None when it may run.

    Stale in-tree binary or an absent one. A copy from outside the tree (an A/B
    build, a packaged one) is the caller's deliberate choice and is not judged.
    """
    return messfehler(exe, root) or fehlt_meldung(exe, root)


def verlange_frisch(exe: Path, root: Path = ROOT) -> Path:
    """The resolved path of a binary that may run; refuses with exit 2 otherwise.

    Resolved here because the caller's path is also the working directory of the
    child: a relative `--exe build/PrivateShot.exe` would be looked up inside
    `build/` again (exit 4, empty stderr - the classic silent misdial).
    """
    pfad = Path(exe).resolve()
    if zeile := pruefe(pfad, root):
        ende_mit_messfehler(zeile)
    return pfad


def startpfad(vorgabe: Path, argv: list[str] | None = None, root: Path = ROOT) -> Path:
    """The binary a script starts from its command line: `--exe <path>`, else `vorgabe`.

    Judged here rather than at the spawn: the refusal has to come before the
    scenes are rendered, and it names the command that rebuilds the binary.
    """
    argv = sys.argv[1:] if argv is None else argv
    if "--exe" not in argv:
        return verlange_frisch(vorgabe, root)
    stelle = argv.index("--exe")
    if stelle + 1 >= len(argv):
        ende_mit_messfehler("[MESSFEHLER] --exe ohne Pfad. Aufruf: --exe <pfad zum Binary>.")
    return verlange_frisch(Path(argv[stelle + 1]), root)


def starte(exe: Path, *argumente: object, env: Mapping[str, str] | None = None, timeout: float | None = None,
           bei_fehler: str | None = None, root: Path = ROOT) -> subprocess.CompletedProcess[str]:
    """Start the judged binary with the engine's own working directory.

    The engine resolves its arguments and loads onnxruntime.dll against its own
    directory, so the binary's directory is the cwd - which is why `exe` is
    resolved once more here: every caller gets that right without a second rule.

    `bei_fehler` names the step in the message of a failed run; without it the
    caller reads `returncode` itself (the LFM suites judge their JSON, not the code).

    On Windows a `.bat` stub is executed via `cmd /c` because `CreateProcess`
    cannot start a batch file directly.
    """
    pfad = verlange_frisch(exe, root)
    cmd: list[str] = [str(pfad), *(str(a) for a in argumente)]
    if os.name == "nt" and pfad.suffix.lower() == ".bat":
        cmd = ["cmd", "/c", str(pfad), *(str(a) for a in argumente)]
    try:
        proc = subprocess.run(cmd, capture_output=True, text=True,
                              encoding="utf-8", errors="replace",
                              cwd=str(pfad.parent), env=None if env is None else dict(env), timeout=timeout)
    except subprocess.TimeoutExpired:
        ende_mit_messfehler(f"[MESSFEHLER] {pfad.name} lief nicht zu Ende (Zeitgrenze {timeout} s) - "
                            "ein abgebrochener Lauf hat nichts gemessen.")
    except OSError as fehler:
        # The judgment passes a foreign path (the caller's choice); if that word
        # was wrong - vanished binary, wrong spelling - the spawn dies, and that
        # death used to be a traceback on the finding's code.
        ende_mit_messfehler(f"[MESSFEHLER] {pfad.name} liess sich nicht starten ({fehler}) - "
                            "ein Lauf, der nicht stattfand, hat nichts gemessen.")
    if bei_fehler and proc.returncode != 0:
        rest = (proc.stderr or proc.stdout or "").strip()[-600:]
        ende_mit_messfehler(f"[MESSFEHLER] {bei_fehler} (exit {proc.returncode}): {rest}")
    return proc
