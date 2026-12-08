"""30-Pattern Live-Presentation Torture & End-to-End Pixel-Redaction Validation Suite.

Generates 30 genuinely diverse, realistic UI & document screenshots across:
  - 6 Windows font families (Segoe UI, Tahoma, Arial, Calibri, Consolas, Verdana)
  - Font sizes from 10px compact lists to 26px 4K HiDPI cards
  - Real UI artifacts: bright-blue selected TreeView rows, hover bars, [+] / [-] tree boxes,
    16px scrollbars, 4-sided Excel gridlines, dark mode IDEs, modal popups, window title bars,
    JPEG quality=70 compression artifacts, and 125% non-integer DPI bilinear blur
  - 4 pure-distractor trap screens (isolated first names, German capitalized nouns, cities/brands,
    and CamelCase software architecture)

Validates EVERY pattern on THREE independent levels:
  1. Detection Recall & 0 False Positives against ground-truth word coordinates
  2. Actual Pixel Redaction: renders black REDACT boxes onto the PNG and re-runs Windows.Media.Ocr
     on the redacted image to prove ZERO personal name words remain readable in the output PNG!
  3. Visual Contact Sheet (`presentation_30_proof_grid.png`) for direct human/visual inspection.

The parts live in `benchmarks/torture/`: `scene` is the canvas, `scenes_01_08` to `scenes_25_30`
define the 30 patterns (one function each), `catalogue` lists them, `evaluate` builds the harness
and judges a run.
"""

from __future__ import annotations

import json
import sys
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from benchmarks.binary_spawn import starte
from benchmarks.torture.catalogue import build_all_30_scenes
from benchmarks.torture.evaluate import (
    EXE,
    OUT,
    build_contact_sheet,
    check_post_redaction_ocr_leaks,
    engine_bereit,
    eval_and_redact,
)
from benchmarks.torture.scene import TortureScene

# leak_check_suite.py and tests/test_gate_diakritika.py import the suite through this module.
__all__ = ["TortureScene", "build_all_30_scenes", "check_post_redaction_ocr_leaks"]


def main() -> int:
    sys.stdout.reconfigure(encoding="utf-8")
    engine_bereit()
    scenes = build_all_30_scenes()
    assert len(scenes) == 30, f"Expected 30 scenes, got {len(scenes)}"

    # Pass 1: Run C++ OCR + Inference on all 30 raw PNGs
    jobs1 = []
    for sc in scenes:
        raw_p = OUT / f"{sc.code}_raw.png"
        js1_p = OUT / f"{sc.code}_pass1.json"
        sc.img.save(raw_p)
        jobs1.append(f"img\t{raw_p}\t{js1_p}")
    tsv1 = OUT / "jobs_pass1.tsv"
    tsv1.write_text("\n".join(jobs1) + "\n", encoding="utf-8")
    starte(EXE, tsv1, bei_fehler="Playwright-Pass 1 (30 Szenen)")

    # Evaluate Pass 1 & write actual blacked-out redacted PNGs for Pass 2 leak verification
    jobs2 = []
    eval_cache = {}
    redacted_gallery: list[tuple[str, Image.Image]] = []
    for sc in scenes:
        res1 = json.loads((OUT / f"{sc.code}_pass1.json").read_text(encoding="utf-8"))
        hits, req, fps, missed, red_img = eval_and_redact(sc, res1)
        red_p = OUT / f"{sc.code}_redacted.png"
        js2_p = OUT / f"{sc.code}_pass2_leakcheck.json"
        red_img.save(red_p)
        redacted_gallery.append((sc.code, red_img))
        eval_cache[sc.code] = (hits, req, fps, missed)
        jobs2.append(f"img\t{red_p}\t{js2_p}")

    # Pass 2: Re-run Windows.Media.Ocr on the 30 REDACTED PNGs to prove 0 readable name leaks!
    tsv2 = OUT / "jobs_pass2.tsv"
    tsv2.write_text("\n".join(jobs2) + "\n", encoding="utf-8")
    starte(EXE, tsv2, bei_fehler="Playwright-Pass 2 (Leak-Re-Read)")

    grid_path = OUT / "presentation_30_proof_grid.png"
    build_contact_sheet(redacted_gallery, grid_path)

    tot_hits, tot_req, tot_fps, tot_leaks = 0, 0, 0, 0
    print(f"\n{'# Pattern (30 Real-World Scenarios)':<40} {'Recall':>13} {'FPs':>5} {'OCR-Leaks':>10}")
    print("-" * 74)
    for sc in scenes:
        hits, req, fps, missed = eval_cache[sc.code]
        res2 = json.loads((OUT / f"{sc.code}_pass2_leakcheck.json").read_text(encoding="utf-8"))
        leaks = check_post_redaction_ocr_leaks(sc, res2)
        tot_hits += hits
        tot_req += req
        tot_fps += len(fps)
        tot_leaks += len(leaks)
        pct = 100.0 if req == 0 else (100.0 * hits / req)
        print(f"{sc.code:<40} {hits:>3}/{req:<3} ({pct:>5.1f}%) {len(fps):>4} {len(leaks):>9}")
        for m in missed:
            print(f"   [MISS] {m}")
        for f in fps:
            print(f"   [FP]   {f}")
        if leaks:
            print(f"   [LEAK IN REDACTED PNG!] {leaks}")

    overall = 100.0 * tot_hits / max(1, tot_req)
    print("-" * 74)
    print(f"{'TOTAL ACROSS ALL 30 PATTERNS':<40} {tot_hits:>3}/{tot_req:<3} ({overall:>5.1f}%) {tot_fps:>4} {tot_leaks:>9}")
    print(f"Visual proof grid saved to: {grid_path}")
    return 0 if (overall >= 98.0 and tot_fps == 0 and tot_leaks == 0) else 1


if __name__ == "__main__":
    raise SystemExit(main())
