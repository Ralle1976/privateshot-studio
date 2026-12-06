"""Mark -> learn -> rescan regression for multi-token numbers (the `Muster lernen` / F5 path), token level.

Flow, each step in a fresh engine process against an isolated temporary heuristics DB
(PRIVATESHOT_HEURISTICS_PATH; the real %APPDATA% DB is never read or written):

  1. BEFORE: classify the rescan scene            -> the unusual numbers must NOT be found (proves the test is meaningful)
  2. LEARN : mark numbers in the training scene   -> LearnFromUserRegionsAndSave must report new rules
  3. AFTER : classify the rescan scene (other digits, shifted layout) + the negative scenes
             -> all target numbers fully REDACT, 0 false positives on dates/times/amounts/ID columns
  4. DB    : the heuristics file contains shape rules but none of the marked digit groups (0 plaintext)

Usage:  python benchmarks/number_learning_suite.py [--exe <bench_eval.exe>]
"""
from __future__ import annotations

import json
import os
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from phone_fixture_suite import DEFAULT_EXE, ROOT, Scene, evaluate, s06_negatives_table, s07_negatives_prose

OUT = ROOT / "build" / "bench_learn"

TRAIN_NUMBERS = ["711 123456", "4711 0815 22", "62 / 448 / 9031"]


def train_scene() -> Scene:
    s = Scene("learn_train")
    s.put(40, 30, "Ansprechpartner Lager", "any")
    s.put(40, 54, "711 123456", "phone")          # no trunk prefix, no label
    s.put(40, 90, "Kd-Nr", "keep")
    s.put(110, 90, "4711 0815 22", "phone")       # identifier under an ID label
    s.put(40, 126, "Bereitschaft", "any")
    s.put(140, 126, "62 / 448 / 9031", "phone")
    s.put(40, 162, "Stand 17.11.2026 um 07:02 Uhr", "keep")
    return s


def rescan_scene() -> Scene:
    """Same shapes, different digits, other wording, layout shifted by (+7,+4)."""
    s = Scene("learn_rescan")
    x = s.put(47, 34, "Rückfragen bitte an ", "keep")
    x = s.put(x, 34, "731 987654", "phone")
    s.put(x, 34, " richten", "keep")
    s.put(47, 70, "Kd-Nr", "keep")
    s.put(117, 70, "9034 1177 58", "phone")
    s.put(47, 106, "Notdienst", "any")
    s.put(147, 106, "85 / 302 / 7716", "phone")
    s.put(47, 142, "Lieferung am 24.11.2026 um 13:45 Uhr über 3.410,00 EUR", "keep")
    s.put(47, 178, "Menge 12 Stk zu je 48,50 EUR", "keep")
    return s


def run_engine(exe: Path, jobs: list[str], db: Path) -> None:
    jp = OUT / "jobs.tsv"
    jp.write_text("\n".join(jobs) + "\n", encoding="utf-8")
    env = os.environ.copy()
    env["PRIVATESHOT_HEURISTICS_PATH"] = str(db)
    p = subprocess.run([str(exe), str(jp)], capture_output=True, text=True, cwd=str(exe.parent), env=env)
    if p.returncode != 0:
        raise SystemExit(f"bench_eval exit {p.returncode}: {p.stderr[-800:]}")


def run(exe: Path = DEFAULT_EXE) -> dict:
    if not exe.exists():
        raise SystemExit(f"{exe} fehlt - zuerst `python benchmarks/build_bench.py` ausführen")
    OUT.mkdir(parents=True, exist_ok=True)
    db = OUT / "isolated_heuristics.json"
    db.unlink(missing_ok=True)

    train, rescan = train_scene(), rescan_scene()
    negs = [s06_negatives_table(), s07_negatives_prose()]
    for s in [train, rescan, *negs]:
        s.write_tsv(OUT / f"{s.name}.tsv")
    marks: dict[str, list[int]] = {}
    for w in train.words:
        if w.label.startswith("phone:"):
            marks.setdefault(w.label, []).append(w.tid)
    (OUT / f"{train.name}.tsv.marks").write_text(
        "\n".join(",".join(map(str, ids)) for ids in marks.values()) + "\n", encoding="utf-8")

    def job(mode: str, s: Scene, tag: str) -> str:
        return f"{mode}\t{OUT / (s.name + '.tsv')}\t{OUT / (s.name + '_' + tag + '.json')}"

    def load(s: Scene, tag: str) -> dict:
        return json.loads((OUT / f"{s.name}_{tag}.json").read_text(encoding="utf-8"))

    # 1. BEFORE (fresh DB)
    run_engine(exe, [job("tok", rescan, "before")], db)
    before = evaluate(rescan, load(rescan, "before"))
    db.unlink(missing_ok=True)

    # 2. LEARN + 3. AFTER in one process (rules applied from memory; the DB file is checked in step 4)
    run_engine(exe, [job("learn", train, "learn"), job("tok", rescan, "after")] + [job("tok", s, "after") for s in negs], db)
    learn = load(train, "learn")
    after = evaluate(rescan, load(rescan, "after"))
    neg_res = [evaluate(s, load(s, "after")) for s in negs]

    # 4. DB content
    db_text = db.read_text(encoding="utf-8") if db.exists() else ""
    groups = sorted({g for num in TRAIN_NUMBERS for g in re.findall(r"\d{3,}", num)})
    # hex material (wrapped key, fingerprints) contains digit runs by chance: it is not plaintext
    plain_text = re.sub(r'"hash_key_dpapi"\s*:\s*"[0-9a-f]*"|h_[0-9a-f]{16}', "", db_text)
    leaked = [g for g in groups if g in plain_text]
    shapes = re.findall(r"#shape:[PZN]:[0-9,]+", db_text)

    def redacted_all(res: dict) -> int:
        return sum(1 for p in res["phones"] if p["state"] == "voll")

    summary = {
        "before_found": redacted_all(before), "targets": after["n_phones"], "after_found": redacted_all(after),
        "after_detail": [{"text": p["text"], "state": p["state"], "types": p["types"]} for p in after["phones"]],
        "new_rules": learn.get("new_rules", 0), "rules_saved": bool(learn.get("rules_updated")),
        "shape_rules_in_db": shapes, "leaked_digit_groups": leaked,
        "false_positives": [fp for r in [after, *neg_res] for fp in r["false_positives"]],
    }
    summary["passed"] = (
        summary["before_found"] == 0 and summary["after_found"] == summary["targets"]
        and summary["new_rules"] >= len(TRAIN_NUMBERS) and summary["rules_saved"]
        and len(shapes) >= len(TRAIN_NUMBERS) and not leaked and not summary["false_positives"]
    )
    (OUT / "summary.json").write_text(json.dumps(summary, ensure_ascii=False, indent=2), encoding="utf-8")
    return summary


def main() -> int:
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    exe = Path(sys.argv[sys.argv.index("--exe") + 1]) if "--exe" in sys.argv else DEFAULT_EXE
    s = run(exe)
    print(f"Vor dem Lernen erkannt : {s['before_found']}/{s['targets']} (erwartet 0)")
    print(f"Neue Regeln            : {s['new_rules']} (gespeichert: {s['rules_saved']})  Formregeln in DB: {s['shape_rules_in_db']}")
    print(f"Nach dem Lernen erkannt: {s['after_found']}/{s['targets']}")
    for d in s["after_detail"]:
        print(f"   {d['state']:<5} {d['text']}  {','.join(d['types'])}")
    print(f"Klartext-Ziffern in DB : {s['leaked_digit_groups'] or 'keine'}")
    print(f"False Positives        : {len(s['false_positives'])}")
    for fp in s["false_positives"]:
        print(f"   FP {fp['token']} <- {'; '.join(fp['by'])}")
    print("-> PASS" if s["passed"] else "-> FAIL")
    return 0 if s["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
