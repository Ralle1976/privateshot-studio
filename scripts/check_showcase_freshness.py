"""Release gate: the public showcase must show what the shipped binary renders.

The four PNGs in docs/screenshots/ are the product's shop window on the public
repository. They are produced by the shipped binary itself
(`PrivateShot.exe --render-studio-proof <dir>`), so they can drift away from the
product: every UI change that reaches the paint path silently leaves the
committed showcase showing an older build than the one users download.

This gate closes that gap:

  python scripts/check_showcase_freshness.py            # check (exit 1 on drift)
  python scripts/check_showcase_freshness.py --update    # re-render into docs/
  python scripts/check_showcase_freshness.py --render-only   # render smoke test

The strict byte comparison is deliberately a *local* gate, not a CI gate: the
renderer draws text with ClearType, so a different Windows build or a different
Segoe UI version rasterises the glyphs differently. Comparing bytes across
machines would report a false drift. The render is byte-stable on the machine
that produced the committed set (verified by re-rendering), so the comparison
is exact where it matters: the release machine.

No third-party dependency: PNG dimensions are read from the IHDR header.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "benchmarks"))

from binary_freshness import messfehler

# The showcase contract: file name -> (width, height). The renderer writes
# exactly these four files; the README links exactly these four files.
SHOWCASE_SPEC: dict[str, tuple[int, int]] = {
    "privateshot_v3_studio_dark.png": (1440, 900),
    "privateshot_v3_pipette_colorpicker.png": (1440, 900),
    "privateshot_v3_studio_light.png": (1440, 900),
    "privateshot_v3_knowledge_hub.png": (920, 700),
}

RENDER_FLAG = "--render-studio-proof"


def find_binary(root: Path, explicit: str | None = None) -> Path | None:
    """Locate the shipped binary: explicit path, build output, or repo root."""
    if explicit:
        candidate = Path(explicit)
        return candidate if candidate.is_file() else None
    for rel in ("build/PrivateShot.exe", "PrivateShot.exe"):
        candidate = root / rel
        if candidate.is_file():
            return candidate
    return None


def sha256_of(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1 << 16), b""):
            digest.update(chunk)
    return digest.hexdigest()


def png_size(path: Path) -> tuple[int, int] | None:
    """Read (width, height) from the PNG IHDR chunk, or None if not a PNG."""
    with path.open("rb") as handle:
        header = handle.read(24)
    if len(header) < 24 or header[:8] != b"\x89PNG\r\n\x1a\n" or header[12:16] != b"IHDR":
        return None
    width, height = struct.unpack(">II", header[16:24])
    return int(width), int(height)


def _plausible_render(rendered: Path, committed: Path) -> bool:
    """Reject a render that looks blank or truncated before it overwrites the set.

    A failed render can still produce a valid PNG of the right size. Comparing
    the file size with the committed one catches the common cases: an empty
    image compresses to a fraction of a real screenshot.
    """
    rendered_size = rendered.stat().st_size
    if not committed.is_file():
        return rendered_size >= 10_000
    committed_size = committed.stat().st_size
    return rendered_size >= committed_size // 5


def render_showcase(exe: Path, out_dir: Path) -> tuple[bool, str]:
    """Render the showcase set with the shipped binary. Returns (ok, message)."""
    out_dir.mkdir(parents=True, exist_ok=True)
    try:
        proc = subprocess.run(
            [str(exe), RENDER_FLAG, str(out_dir)],
            capture_output=True,
            text=True,
            errors="replace",
            timeout=300,
            check=False,
        )
    except (OSError, subprocess.TimeoutExpired) as exc:
        return False, f"{RENDER_FLAG} could not be executed: {exc}"
    if proc.returncode != 0:
        detail = (proc.stderr or proc.stdout or "").strip().splitlines()
        tail = detail[-1] if detail else "no output"
        return False, f"{RENDER_FLAG} failed with exit code {proc.returncode}: {tail}"
    return True, "rendered"


def compare(rendered_dir: Path, showcase_dir: Path) -> list[dict[str, object]]:
    """Compare rendered PNGs against the committed showcase, file by file."""
    rows: list[dict[str, object]] = []
    for name, expected_size in SHOWCASE_SPEC.items():
        rendered = rendered_dir / name
        committed = showcase_dir / name
        row: dict[str, object] = {
            "file": name,
            "expected_size": list(expected_size),
            "rendered_exists": rendered.is_file(),
            "committed_exists": committed.is_file(),
            "verdict": "unknown",
        }
        if not rendered.is_file():
            row["verdict"] = "missing-render"
            rows.append(row)
            continue
        rendered_size = png_size(rendered)
        row["rendered_size"] = list(rendered_size) if rendered_size else None
        if rendered_size != expected_size:
            row["verdict"] = "wrong-size"
            rows.append(row)
            continue
        if not committed.is_file():
            row["verdict"] = "missing-committed"
            rows.append(row)
            continue
        committed_size = png_size(committed)
        row["committed_size"] = list(committed_size) if committed_size else None
        if committed_size != expected_size:
            row["verdict"] = "wrong-size"
            rows.append(row)
            continue
        rendered_hash = sha256_of(rendered)
        committed_hash = sha256_of(committed)
        row["rendered_sha256"] = rendered_hash
        row["committed_sha256"] = committed_hash
        row["verdict"] = "match" if rendered_hash == committed_hash else "drift"
        rows.append(row)
    return rows


def _print_table(rows: list[dict[str, object]]) -> None:
    verdict_label = {
        "match": "OK      ",
        "drift": "DRIFT   ",
        "missing-render": "NO RENDER",
        "missing-committed": "NOT COMMITTED",
        "wrong-size": "BAD SIZE",
        "unknown": "?       ",
    }
    for row in rows:
        verdict = str(row["verdict"])
        name = str(row["file"])
        if verdict == "match":
            print(f"  [{verdict_label[verdict]}] {name}")
        elif verdict == "drift":
            print(f"  [{verdict_label[verdict]}] {name}")
            print(f"               committed sha256 {row['committed_sha256']}")
            print(f"               rendered  sha256 {row['rendered_sha256']}")
        else:
            print(f"  [{verdict_label.get(verdict, verdict)}] {name} ({verdict})")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--root", default=str(Path(__file__).resolve().parent.parent))
    parser.add_argument("--exe", default=None, help="path to PrivateShot.exe (default: build/, then repo root)")
    parser.add_argument("--update", action="store_true", help="write the rendered PNGs into docs/screenshots/")
    parser.add_argument("--render-only", action="store_true", help="only prove the renderer still works")
    parser.add_argument("--json", action="store_true", help="machine-readable output")
    args = parser.parse_args(argv)

    root = Path(args.root).resolve()
    showcase_dir = root / "docs" / "screenshots"
    exe = find_binary(root, args.exe)
    if exe is None:
        message = "PrivateShot.exe not found - build it first (python build_native.py)."
        if args.json:
            print(json.dumps({"ok": False, "error": message}, indent=2))
        else:
            print(f"[MESSFEHLER] {message}")
        return 2
    if zeile := messfehler(exe, root):
        if args.json:
            print(json.dumps({"ok": False, "error": zeile}, indent=2))
        else:
            print(zeile)
        return 2

    with tempfile.TemporaryDirectory(prefix="privateshot-showcase-") as tmp:
        rendered_dir = Path(tmp)
        ok, message = render_showcase(exe, rendered_dir)
        if not ok:
            if args.json:
                print(json.dumps({"ok": False, "error": message}, indent=2))
            else:
                print(f"[FAIL] {message}")
            return 2

        rows = compare(rendered_dir, showcase_dir)
        if args.update:
            implausible: list[str] = []
            for name in SHOWCASE_SPEC:
                src = rendered_dir / name
                if not src.is_file():
                    continue
                committed = showcase_dir / name
                if not _plausible_render(src, committed):
                    implausible.append(name)
            if implausible:
                if args.json:
                    print(json.dumps(
                        {"ok": False, "error": "implausible render", "files": implausible}, indent=2,
                    ))
                else:
                    print("[FAIL] The render looks implausible (blank or truncated) for: "
                          + ", ".join(implausible))
                    print("       The committed showcase was NOT overwritten.")
                return 1
            showcase_dir.mkdir(parents=True, exist_ok=True)
            for name in SHOWCASE_SPEC:
                src = rendered_dir / name
                if src.is_file():
                    shutil.copy2(src, showcase_dir / name)
            rows = compare(rendered_dir, showcase_dir)

    verdicts = [str(row["verdict"]) for row in rows]
    all_match = all(v == "match" for v in verdicts)
    render_ok = all(v not in ("missing-render", "wrong-size", "unknown") for v in verdicts)

    if args.json:
        print(json.dumps(
            {
                "ok": render_ok if args.render_only else all_match,
                "render_only": bool(args.render_only),
                "render_ok": render_ok,
                "files": rows,
            },
            indent=2,
        ))
    else:
        print(f"Showcase freshness gate - binary: {exe.relative_to(root) if exe.is_relative_to(root) else exe.name}")
        _print_table(rows)
        if args.render_only:
            print("[PASS] Showcase renderer produced all four PNGs in the documented size." if render_ok
                  else "[FAIL] Showcase renderer did not produce all four PNGs.")
        elif all_match:
            print("[PASS] The committed showcase matches what the shipped binary renders.")
        else:
            print("[FAIL] The committed showcase is out of date - the public screenshots do not show "
                  "the shipped product.")
            print("       If the UI did not change, the render came from another Windows build: "
                  "the renderer draws with ClearType, so the glyphs rasterise differently.")
            print("       Fix: python scripts/check_showcase_freshness.py --update")
        if args.update and all_match:
            print("[PASS] Showcase set updated from the shipped binary.")

    if args.render_only:
        return 0 if render_ok else 1
    return 0 if all_match else 1


if __name__ == "__main__":
    sys.exit(main())
