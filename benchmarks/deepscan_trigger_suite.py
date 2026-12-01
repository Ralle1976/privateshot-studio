"""Automatic deep-scan trigger decision (InferenceEngine::AssessDeepScanNeed), token level, no model call.

The deep scan costs 30-45 s of CPU, so it may start by itself only when the fast scan left an open question:
a REVIEW region or a multi-group digit run (>= 7 digits) that is neither redacted nor behind an ID label.

  must start     : numbers without trunk prefix / phone label that the fast scan cannot decide
  must NOT start : everything the fast scan already settled (phones redacted, dates, times, amounts, ID columns,
                   order numbers behind an ID label)

Usage:  python benchmarks/deepscan_trigger_suite.py [--exe <bench_eval.exe>]
"""
from __future__ import annotations

import json
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import phone_fixture_suite as pf  # noqa: E402
from number_learning_suite import rescan_scene  # noqa: E402

OUT = pf.ROOT / "build" / "bench_trigger"


def open_question_scene() -> pf.Scene:
    s = pf.Scene("trigger_open_numbers")
    s.put(40, 30, "Ansprechpartner Lager: 731 987654")
    s.put(40, 54, "Bitte bis Freitag melden")
    return s


def settled_mixed_scene() -> pf.Scene:
    s = pf.Scene("trigger_settled_mixed")
    s.put(40, 30, "Telefon +49 711 123456-0")
    s.put(40, 54, "Auftrags-Nr. 0815 4711 2026")
    s.put(40, 78, "Lieferung am 24.11.2026 um 13:45 Uhr, Betrag 3.410,00 EUR")
    s.put(40, 102, "Lagerbestand 250 000 Stk")
    return s


CASES = [
    (open_question_scene, True),
    (rescan_scene, True),
    (settled_mixed_scene, False),
    (pf.s01_stacked_bare, False),
    (pf.s03_contact_table, False),
    (pf.s06_negatives_table, False),
    (pf.s07_negatives_prose, False),
    (pf.s08_mixed_no_cross_typing, False),
]


def main() -> int:
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    exe = Path(sys.argv[sys.argv.index("--exe") + 1]) if "--exe" in sys.argv else pf.DEFAULT_EXE
    OUT.mkdir(parents=True, exist_ok=True)
    scenes = [(b(), want) for b, want in CASES]
    jobs = []
    for s, _ in scenes:
        s.write_tsv(OUT / f"{s.name}.tsv")
        (OUT / f"{s.name}.json").unlink(missing_ok=True)
        jobs.append(f"need\t{OUT / (s.name + '.tsv')}\t{OUT / (s.name + '.json')}")
    (OUT / "jobs.tsv").write_text("\n".join(jobs) + "\n", encoding="utf-8")
    p = subprocess.run([str(exe), str(OUT / "jobs.tsv")], capture_output=True, text=True, cwd=str(exe.parent))
    if p.returncode != 0:
        raise SystemExit(f"bench_eval exit {p.returncode}: {p.stderr[-600:]}")
    bad = 0
    for s, want in scenes:
        r = json.loads((OUT / f"{s.name}.json").read_text(encoding="utf-8"))
        ok = r["would_start"] == want
        bad += not ok
        print(f"{'OK  ' if ok else 'FAIL'} {s.name:<28} start={str(r['would_start']):<5} erwartet={str(want):<5} "
              f"(Prüffälle {r['review_regions']}, offene Nummern {r['open_number_runs']})")
    print("-> PASS" if not bad else f"-> FAIL ({bad})")
    return 0 if not bad else 1


if __name__ == "__main__":
    raise SystemExit(main())
