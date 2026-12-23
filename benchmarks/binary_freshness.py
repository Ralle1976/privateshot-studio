"""The one staleness rule for the native binaries that tests, gates and release checks run.

A binary older than its inputs is yesterday's code under today's sources, and a
green test or gate over it certifies nothing. This module alone knows what each
binary is made of; the bench builder compiles from the same plan, so "stale"
means exactly "the builder would compile again" (it links on every run).

- build/bench/bench_eval.exe is judged over its objects and its resources, never
  over the binary's own timestamp: build_native.py re-signs every bench_*.exe it
  finds, which would hand a stale binary a fresh timestamp.
- build/PrivateShot.exe and PrivateShot-Setup.exe are judged over their inputs;
  build_native.py always rebuilds both from scratch.

Headers are over-approximated on purpose: every header in src/native is an input
of every translation unit. A false "stale" costs one recompile, a false "fresh"
costs a wrong verdict.
"""
from __future__ import annotations

import os
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
NATIVE = Path("src") / "native"

# The engine objects the benchmark links, in link order.
ENGINE_MODULES = (
    ("privateshot_inference.cpp", "psi.obj"),
    ("name_list.cpp", "name_list.obj"),
    ("name_in_filename.cpp", "name_in_filename.obj"),
    ("segment_reread.cpp", "segment_reread.obj"),
    ("key_rescue.cpp", "key_rescue.obj"),
    ("credential_label.cpp", "credential_label.obj"),
    ("card_glue.cpp", "card_glue.obj"),
    ("label_glue.cpp", "label_glue.obj"),
    ("label_value.cpp", "label_value.obj"),
    ("fragment_anchor.cpp", "fragment_anchor.obj"),
    ("redaction_ops_box.cpp", "redaction_ops_box.obj"),
    ("redaction_ops_pixel_ops.cpp", "redaction_ops_pixel_ops.obj"),
    ("redaction_ops_smartfill.cpp", "redaction_ops_smartfill.obj"),
    ("redaction_ops_style.cpp", "redaction_ops_style.obj"),
    ("redaction_ops_utils.cpp", "redaction_ops_utils.obj"),
    ("redaction_ops_verify.cpp", "redaction_ops_verify.obj"),
    ("redaction_ops_history.cpp", "redaction_ops_history.obj"),
    ("annotation_ops.cpp", "annotation_ops.obj"),
    ("ip_detect.cpp", "ip_detect.obj"),
)

# The embedded model resources the link eats, compiled with rc.exe like
# build_native.py does.
RESOURCE = ("resources.rc", "resources.res")

# Everything in src/native goes into the app except the installer's own files.
INSTALLER_DATEIEN = ("installer.rc", "installer_main.cpp", "installer_resource.h")

BENCH_EXE = Path("build") / "bench" / "bench_eval.exe"
APP_EXE = Path("build") / "PrivateShot.exe"
SETUP_EXE = Path("build") / "PrivateShot-Setup.exe"

_REMEDIY = {
    BENCH_EXE.name: "python benchmarks/build_bench.py",
    APP_EXE.name: "python build_native.py",
    SETUP_EXE.name: "python build_native.py",
}

# Where each built binary lives in the tree: build_native.py copies the app and
# the installer to the repo root as well, and a gate or a test may run that copy.
# Every copy is judged, a path outside this map is not.
BAUM_KOPIEN = {
    BENCH_EXE.name: (BENCH_EXE,),
    APP_EXE.name: (APP_EXE, Path(APP_EXE.name)),
    SETUP_EXE.name: (SETUP_EXE, Path(SETUP_EXE.name)),
}
# File names are case-insensitive on Windows: `--exe build\privateshot.exe` IS the shipped binary.
_NAMEN = {name.lower(): name for name in BAUM_KOPIEN}


def baum_name(binary: Path) -> str | None:
    """The tree's own name for `binary`, whatever case the caller spelled it in; None for a foreign one."""
    return _NAMEN.get(binary.name.lower())


def stale(binary: Path, quelle: Path) -> bool:
    """A missing binary, or one not provably younger than an input, would carry yesterday's code.

    Equal mtimes count as stale: two writes inside one clock tick (or on a
    filesystem with coarse mtime resolution) cannot be ordered, and the
    module's own doctrine prices the error direction - a false "stale" costs
    one recompile, a false "fresh" costs a wrong verdict.

    A zero-byte binary (left behind by a failed cl.exe compile) is not
    provably usable code and counts as stale: linking it yields LNK1136.
    """
    if not binary.exists():
        return True
    stat = binary.stat()
    # Nur Compiler-Objekte (.obj) konnen zero-byte zurucklassen (fehlgeschlagener
    # cl.exe-Lauf). Ein zero-byte .obj ist nicht linkbar (LNK1136) und galt als
    # stale. Andere Binaries (.exe, .res) werden uber den mtime-Vergleich
    # beurteilt - eine nullbyte .exe als Test-Platzhalter darf nicht automatisch
    # stale sein, solange sie junger ist als ihre Eingaben.
    if stat.st_size == 0 and binary.suffix.lower() == ".obj":
        return True
    return stat.st_mtime <= quelle.stat().st_mtime


def rc_eingaenge(rc: Path) -> list[Path]:
    """A resource script plus every file it pulls in by relative path.

    rc.exe resolves those against the script's own directory, not the working
    directory (measured: the same script compiles to the same .res from any cwd).
    """
    text = rc.read_text(encoding="utf-8", errors="replace")
    pfade = re.findall(r'^\s*#include\s+"([^"]+)"', text, re.MULTILINE)
    pfade += re.findall(r'^\s*\w+\s+(?:ICON|RCDATA|CURSOR|BITMAP|PNG|HTML)\s+"([^"]+)"', text, re.MULTILINE)
    return [rc, *(Path(os.path.normpath(rc.parent / pfad.replace("\\", "/"))) for pfad in pfade)]


def app_quellen(root: Path) -> list[Path]:
    """Everything the app is made of: the native tree and what it embeds."""
    native = root / NATIVE
    eigene = [p for muster in ("*.cpp", "*.h") for p in sorted(native.glob(muster)) if p.name not in INSTALLER_DATEIEN]
    rc = native / RESOURCE[0]
    return [*eigene, *(rc_eingaenge(rc) if rc.is_file() else [])]


def setup_quellen(root: Path) -> list[Path]:
    """Everything the installer is made of: the app's inputs, its own files, and the signed app."""
    native = root / NATIVE
    rc = native / "installer.rc"
    return [*app_quellen(root), native / "installer_main.cpp", *(rc_eingaenge(rc) if rc.is_file() else [])]


def bench_plan(root: Path) -> list[tuple[Path, list[Path]]]:
    """The builder's compile steps as (target, inputs) - what decides "compile again"."""
    native = root / NATIVE
    kopfdateien = sorted(native.glob("*.h"))
    plan = [(root / "build" / "bench" / obj, [native / src, *kopfdateien]) for src, obj in ENGINE_MODULES]
    plan.append((root / "build" / "bench" / "bench_eval.obj", [root / "benchmarks" / "bench_eval.cpp", *kopfdateien]))
    rc = native / RESOURCE[0]
    plan.append((root / "build" / RESOURCE[1], rc_eingaenge(rc)))
    return plan


def neuere_quellen(ziel: Path, eingaenge: list[Path]) -> list[Path]:
    """The existing inputs a missing target has never seen, or that are newer than it."""
    if not ziel.is_file():
        return [q for q in eingaenge if q.is_file()]
    return [q for q in eingaenge if q.is_file() and stale(ziel, q)]


def stale_quellen(binary: Path, root: Path) -> list[Path]:
    """Why `binary` no longer reflects the sources - empty when it is fresh, absent or foreign.

    build/bench/bench_eval.exe: an input newer than its object or resource, a
    missing object, or an object newer than the binary. Anything else: an input
    newer than the binary.
    """
    name = baum_name(binary)
    if name is None or not binary.is_file():
        return []
    if name != BENCH_EXE.name:
        quellen = {APP_EXE.name: app_quellen, SETUP_EXE.name: setup_quellen}[name]
        return neuere_quellen(binary, quellen(root))
    funde: list[Path] = []
    for ziel, eingaenge in bench_plan(root):
        funde += neuere_quellen(ziel, eingaenge)
        if ziel.is_file() and stale(binary, ziel):
            funde.append(ziel)
    return list(dict.fromkeys(funde))


def _gleich(a: Path, b: Path) -> bool:
    return os.path.normcase(str(a.resolve())) == os.path.normcase(str(b.resolve()))


def _kurz(pfad: Path, root: Path) -> str:
    try:
        return pfad.relative_to(root).as_posix()
    except ValueError:
        return pfad.name


def stale_meldung(binary: Path, root: Path) -> str | None:
    """The remedy for a stale build output of `root`; None when it is fresh, absent or foreign.

    A binary from outside the tree (an A/B copy, a packaged build) is the caller's
    deliberate choice and is not judged.
    """
    name = baum_name(binary)
    if name is None or not any(_gleich(binary, root / p) for p in BAUM_KOPIEN[name]):
        return None
    funde = stale_quellen(binary, root)
    if not funde:
        return None
    gezeigt = ", ".join(_kurz(q, root) for q in funde[:4]) + (f", +{len(funde) - 4} weitere" if len(funde) > 4 else "")
    return f"{name} entspricht nicht mehr seinen Quellen ({gezeigt}). Erst `{_REMEDIY[name]}` ausfuehren, dann wiederholen."


def messfehler(binary: Path, root: Path) -> str | None:
    """The `[MESSFEHLER]` line a gate prints before it refuses a stale binary (exit 2)."""
    meldung = stale_meldung(binary, root)
    if not meldung:
        return None
    return f"[MESSFEHLER] {meldung} Ein Urteil ueber ein veraltetes Binary sagt nichts ueber den aktuellen Stand."


def fehlt_meldung(binary: Path, root: Path) -> str | None:
    """The `[MESSFEHLER]` line for an absent build output of `root`; None for a foreign path or one that is there.

    A missing binary is not a finding either: a benchmark script that starts it
    anyway dies on the spawn (or, worse, scores an empty run). The gates said so
    already; the scripts that measure with it had no rule to ask.
    """
    name = baum_name(binary)
    if name is None or binary.is_file() or not any(_gleich(binary, root / p) for p in BAUM_KOPIEN[name]):
        return None
    return (f"[MESSFEHLER] {name} fehlt. Erst `{_REMEDIY[name]}` ausfuehren, dann wiederholen. "
            "Ein Lauf ohne Binary hat nichts gemessen.")
