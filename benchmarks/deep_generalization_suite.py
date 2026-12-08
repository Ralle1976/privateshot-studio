"""Deep Multi-Domain & Crop-Invariance Generalization Suite for PrivateShot.

Tests 12 diverse real-world colleague screenshot layouts (light & dark mode, split-panes,
tight sub-crops, 14-16 column booking/accounting tables, TreeViews with noun-surnames &
icon artifacts, Teams/Slack dark chat, Outlook split-pane, CRM Kanban cards, hospital
rosters, Jira tickets with CamelCase stacktraces, and pure distractor dashboards) against:
  1. Primary Native C++ Engine (`bench_eval.exe` -> `Windows.Media.Ocr` + Layout Graph + DistilBERT)
  2. Secondary `LiquidAI/d1-2B-ONNX` Deep-Scan (`lfm_d1_deepscan.py` via RAM pipe, verifying speed & recall)

The layouts live in `benchmarks/deep_scenes.py`; this module runs the shared bench
binary and judges the regions.
"""

from __future__ import annotations

import json
import struct
import subprocess
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from benchmarks.binary_spawn import starte
from benchmarks.deep_scenes import (
    Scene,
    build_s01_erp_splitpane_full,
    build_s02_treeview_tight_crop,
    build_s03_treeview_lines_and_codes,
    build_s04_darkmode_chat,
    build_s05_outlook_splitpane,
    build_s06_crm_kanban,
    build_s07_hospital_roster,
    build_s08_sap_accounting,
    build_s09_hr_form,
    build_s10_jira_code_stacktrace,
    build_s11_distractor_dashboard,
)

OUT = ROOT / "build" / "bench_deep"
# The one bench binary, built by benchmarks/build_bench.py. This suite used to
# compile its own copy and link it against build/*.obj, so a stale object was
# measured as today's engine.
EXE = ROOT / "build" / "bench" / "bench_eval.exe"
def eval_scene(s: Scene, res: dict) -> tuple[int, int, list[str], list[str]]:
    boxes = [
        (r["x"] - 2, r["y"] - 2, r["x"] + r["w"] + 2, r["y"] + r["h"] + 2, r)
        for r in res["regions"]
        if r["action"] in ("REDACT", "REVIEW")
    ]

    def cov(wd):
        cx, cy = (wd[0] + wd[2]) * 0.5, (wd[1] + wd[3]) * 0.5
        for b in boxes:
            if b[0] <= cx <= b[2] and b[1] <= cy <= b[3]:
                return b[4]
        return None

    req: dict[str, list[bool]] = {}
    fps: dict[int, dict] = {}
    for wd in s.words:
        hit = cov(wd)
        if wd[5] == "name" and wd[6]:
            req.setdefault(wd[6], []).append(hit is not None and hit["action"] == "REDACT")
        elif wd[5] == "non" and hit is not None:
            fps[id(hit)] = hit

    hits = sum(1 for v in req.values() if all(v))
    missed = [
        " ".join(w[4] for w in s.words if w[6] == rk and w[5] == "name")
        for rk, v in req.items()
        if not all(v)
    ]
    fp_list = [f"{r['text']} ({r['type']}/{r['action']}: {r['reason']})" for r in fps.values()]
    return hits, len(req), fp_list, missed


def engine_bereit() -> None:
    """Rebuilds the shared bench binary when the one staleness rule says it is stale or absent."""
    sys.path.insert(0, str(ROOT / "benchmarks"))
    from binary_spawn import pruefe

    if pruefe(EXE, ROOT):
        subprocess.run([sys.executable, str(ROOT / "benchmarks" / "build_bench.py")], cwd=ROOT, check=True)


def lfm_spalte(worker: Path, frame: bytes) -> tuple[dict | None, str]:
    """The optional d1-2B column: its JSON, or the reason it did not run.

    The model is optional and not installed on every node; the worker reports
    `{"ok": false, "error": ...}` and exits 2. Reading `results` anyway turned a
    column that never ran into a KeyError traceback on the finding's exit code.
    """
    proc = subprocess.run([sys.executable, str(worker)], input=frame, capture_output=True)
    try:
        out = json.loads(proc.stdout.decode("utf-8"))
    except (UnicodeDecodeError, json.JSONDecodeError):
        return None, f"kein JSON (exit {proc.returncode})"
    if not out.get("ok") or "results" not in out:
        return None, str(out.get("error", f"exit {proc.returncode}"))
    return out, ""


def main() -> int:
    sys.stdout.reconfigure(encoding="utf-8")
    engine_bereit()
    OUT.mkdir(parents=True, exist_ok=True)
    scenes = [
        build_s01_erp_splitpane_full(),
        build_s02_treeview_tight_crop(),
        build_s03_treeview_lines_and_codes(),
        build_s04_darkmode_chat(),
        build_s05_outlook_splitpane(),
        build_s06_crm_kanban(),
        build_s07_hospital_roster(),
        build_s08_sap_accounting(),
        build_s09_hr_form(11, 520, 260, "SmallCrop_11px"),
        build_s09_hr_form(15, 960, 440, "Normal_15px"),
        build_s09_hr_form(22, 1440, 660, "HiDPI_22px"),
        build_s10_jira_code_stacktrace(),
        build_s11_distractor_dashboard(),
    ]
    jobs = []
    for sc in scenes:
        img_p = OUT / f"{sc.name}.png"
        js_p = OUT / f"{sc.name}.json"
        sc.img.save(img_p)
        jobs.append(f"img\t{img_p}\t{js_p}")
    jobs_tsv = OUT / "deep_jobs.tsv"
    jobs_tsv.write_text("\n".join(jobs) + "\n", encoding="utf-8")
    starte(EXE, jobs_tsv, bei_fehler="Deep-Generalization-Lauf (13 Szenen)")

    total_hits, total_req, total_fps = 0, 0, 0
    print(f"\n{'Scenario':<38} {'REDACT Recall':>15} {'FPs':>6}")
    print("-" * 64)
    for sc in scenes:
        res = json.loads((OUT / f"{sc.name}.json").read_text(encoding="utf-8"))
        hits, req, fps, missed = eval_scene(sc, res)
        total_hits += hits
        total_req += req
        total_fps += len(fps)
        pct = 100.0 if req == 0 else (100.0 * hits / req)
        print(f"{sc.name:<38} {hits:>4}/{req:<4} ({pct:>5.1f}%) {len(fps):>5}")
        for m in missed:
            print(f"   [MISS] {m}")
        for f in fps:
            print(f"   [FP]   {f}")

    overall_pct = 100.0 * total_hits / max(1, total_req)
    print("-" * 64)
    print(f"{'TOTAL ACROSS ALL 13 SCENARIOS':<38} {total_hits:>4}/{total_req:<4} ({overall_pct:>5.1f}%) {total_fps:>5}")

    # Explicit Crop-Invariance & Multi-DPI Invariance assertions
    s01_res = eval_scene(scenes[0], json.loads((OUT / f"{scenes[0].name}.json").read_text(encoding="utf-8")))
    s02_res = eval_scene(scenes[1], json.loads((OUT / f"{scenes[1].name}.json").read_text(encoding="utf-8")))
    s09_lo = eval_scene(scenes[8], json.loads((OUT / f"{scenes[8].name}.json").read_text(encoding="utf-8")))
    s09_hi = eval_scene(scenes[10], json.loads((OUT / f"{scenes[10].name}.json").read_text(encoding="utf-8")))
    crop_inv_ok = (s02_res[0] == s02_res[1]) and (s01_res[0] == s01_res[1]) and (s09_lo[0] == s09_lo[1]) and (s09_hi[0] == s09_hi[1])
    print(f"[INVARIANCE] TightCrop S02={s02_res[0]}/{s02_res[1]} vs FullScreen S01={s01_res[0]}/{s01_res[1]} | Small11px={s09_lo[0]}/{s09_lo[1]} vs HiDPI22px={s09_hi[0]}/{s09_hi[1]} -> {'PASS' if crop_inv_ok else 'FAIL'}")

    # Also test LFM3 d1-2B Deep-Scan speed & accuracy on S01 (1920x1080 split-pane!) and S02 (236x560 tight crop!)
    worker = ROOT / "src" / "pipeline" / "lfm_d1_deepscan.py"
    for sc in (scenes[0], scenes[1]):
        res = json.loads((OUT / f"{sc.name}.json").read_text(encoding="utf-8"))
        rgba = np.asarray(sc.img.convert("RGBA"), dtype=np.uint8)
        h, w = rgba.shape[:2]
        bgra = rgba[:, :, [2, 1, 0, 3]].tobytes()
        # Simulate primary layer only catching 2 names so LFM must recover the rest in 1 fast pass!
        sim_regs = [
            {"x": r["x"], "y": r["y"], "w": r["w"], "h": r["h"], "data_type": r["type"], "action": r["action"], "text": r["text"]}
            for r in res["regions"][:2]
        ]
        meta_b = json.dumps({"tokens": res["tokens"], "regions": sim_regs}, ensure_ascii=False).encode("utf-8")
        frame = struct.pack("<III", w, h, len(meta_b)) + bgra + meta_b
        out, reason = lfm_spalte(worker, frame)
        if out is None:
            # The d1-2B model is optional and not installed on every node. The engine
            # column above was measured; this one did not run - say so, do not die.
            print(f"[HINWEIS] {sc.name}: LFM3 d1-2B nicht gemessen ({reason})")
            continue
        red_cnt = sum(1 for x in out["results"] if float(x["prob"]) >= 0.48)
        print(f"[LFM3 d1-2B] {sc.name}: {out['ms']} ms ({out['candidates']} cands, max_prob={out['max_prob']}) -> +{red_cnt} REDACT hits")

    return 0 if (overall_pct >= 95.0 and total_fps == 0) else 1


if __name__ == "__main__":
    raise SystemExit(main())
