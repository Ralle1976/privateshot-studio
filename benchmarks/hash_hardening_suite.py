"""Keyed name fingerprints (hash scheme 2) and migration of scheme-1 entries, token level.

Every step runs `bench_eval.exe` against an isolated heuristics file (PRIVATESHOT_HEURISTICS_PATH); the real
%APPDATA% database is never read or written.

  A  learn a (synthetic) name in installation A   -> file has hash_scheme 2 and a DPAPI-wrapped key, no plaintext
  B  fresh process, file A                        -> the name is recognised again (key unwrap + reload work)
  C  learn the same name in installation B        -> A and B share no fingerprint (the old scheme gave identical ones)
  D  scheme-1 file written by an older version    -> name still recognised; after the next save its entries are
                                                     re-keyed and gone from the legacy list
  E  dictionary test on file A with the old public formula -> 0 matches

Usage:  python benchmarks/hash_hardening_suite.py [--exe <bench_eval.exe>]
"""
from __future__ import annotations

import json
import os
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import phone_fixture_suite as pf  # noqa: E402

OUT = pf.ROOT / "build" / "bench_hash"
NAME = ("Quorin", "Velmasch")
M64 = (1 << 64) - 1


def legacy_hash(word: str) -> str:
    """Scheme 1 exactly as older versions wrote it (unkeyed FNV-1a + SplitMix64)."""
    h1, h2 = 14695981039346656037 ^ 0x5052495653484F54, 0x9E3779B97F4A7C15
    for c in word.encode("utf-8"):
        h1 = ((h1 ^ c) * 1099511628211) & M64
        h2 = ((h2 ^ c) * 0xBF58476D1CE4E5B9) & M64
        h2 ^= h2 >> 30

    def mix(x: int) -> int:
        x = (x + 0x9E3779B97F4A7C15) & M64
        x = ((x ^ (x >> 30)) * 0xBF58476D1CE4E5B9) & M64
        x = ((x ^ (x >> 27)) * 0x94D049BB133111EB) & M64
        return x ^ (x >> 31)

    return f"h_{mix(h1) ^ mix(h2):016x}"


def train_scene() -> pf.Scene:
    s = pf.Scene("hash_train")
    s.put(40, 30, "Bearbeiter", "keep")
    s.put(140, 30, " ".join(NAME), "phone")  # label reused only as "marked entity"
    s.put(40, 60, "Freigabe erteilt am 17.11.2026", "keep")
    return s


def rescan_scene() -> pf.Scene:
    s = pf.Scene("hash_rescan")
    x = s.put(47, 34, "Rückfrage bitte an ", "keep")
    x = s.put(x, 34, " ".join(NAME), "phone")
    s.put(x, 34, " richten", "keep")
    return s


def number_scene() -> pf.Scene:
    s = pf.Scene("hash_force_save")
    s.put(40, 30, "711 123456", "phone")
    return s


def write_marks(s: pf.Scene) -> None:
    marks: dict[str, list[int]] = {}
    for w in s.words:
        if w.label.startswith("phone:"):
            marks.setdefault(w.label, []).append(w.tid)
    (OUT / f"{s.name}.tsv.marks").write_text("\n".join(",".join(map(str, v)) for v in marks.values()) + "\n", encoding="utf-8")


def run_engine(exe: Path, jobs: list[str], db: Path) -> None:
    jp = OUT / "jobs.tsv"
    jp.write_text("\n".join(jobs) + "\n", encoding="utf-8")
    env = os.environ.copy()
    env["PRIVATESHOT_HEURISTICS_PATH"] = str(db)
    env["PRIVATESHOT_BENCH_LOAD_HEURISTICS"] = "1"
    p = subprocess.run([str(exe), str(jp)], capture_output=True, text=True, cwd=str(exe.parent), env=env)
    if p.returncode != 0:
        raise SystemExit(f"bench_eval exit {p.returncode}: {p.stderr[-600:]}")


def main() -> int:
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    exe = Path(sys.argv[sys.argv.index("--exe") + 1]) if "--exe" in sys.argv else pf.DEFAULT_EXE
    OUT.mkdir(parents=True, exist_ok=True)
    train, rescan, force = train_scene(), rescan_scene(), number_scene()
    for s in (train, rescan, force):
        s.write_tsv(OUT / f"{s.name}.tsv")
    write_marks(train)
    write_marks(force)

    def job(mode: str, s: pf.Scene, tag: str) -> str:
        return f"{mode}\t{OUT / (s.name + '.tsv')}\t{OUT / (s.name + '_' + tag + '.json')}"

    def found(tag: str) -> bool:
        res = pf.evaluate(rescan, json.loads((OUT / f"{rescan.name}_{tag}.json").read_text(encoding="utf-8")))
        return res["full"] == res["n_phones"] == 1

    def hashes(db: Path, key: str) -> set[str]:
        m = re.search(r'"%s"\s*:\s*\[(.*?)\]' % key, db.read_text(encoding="utf-8"), re.S)
        return set(re.findall(r"h_[0-9a-f]{16}", m.group(1))) if m else set()

    db_a, db_b, db_c, db_0 = (OUT / n for n in ("inst_a.json", "inst_b.json", "legacy_c.json", "fresh.json"))
    for d in (db_a, db_b, db_c, db_0):
        d.unlink(missing_ok=True)

    run_engine(exe, [job("tok", rescan, "fresh")], db_0)                              # control
    run_engine(exe, [job("learn", train, "a"), job("tok", rescan, "a_mem")], db_a)    # A
    run_engine(exe, [job("tok", rescan, "a_reload")], db_a)                           # B
    run_engine(exe, [job("learn", train, "b")], db_b)                                 # C

    legacy_words = [NAME[0].lower(), NAME[1].lower(), f"{NAME[0]}_{NAME[1]}".lower(), f"{NAME[1]}_{NAME[0]}".lower()]
    legacy = sorted(legacy_hash(w) for w in legacy_words)
    db_c.write_text(json.dumps({"schema_version": 3, "learned_name_hashes": legacy, "learned_safe_hashes": [],
                                "custom_structural_regexes": [], "safe_dismiss_counts": {}}), encoding="utf-8")
    run_engine(exe, [job("tok", rescan, "c_legacy"), job("learn", force, "c_save")], db_c)   # D
    run_engine(exe, [job("tok", rescan, "c_after")], db_c)

    ta, tb, tc = (d.read_text(encoding="utf-8") for d in (db_a, db_b, db_c))
    ha, hb = hashes(db_a, "learned_name_hashes"), hashes(db_b, "learned_name_hashes")
    checks = [
        ("Kontrolle: ohne Lernen nicht erkannt", not found("fresh")),
        ("A: nach dem Lernen erkannt", found("a_mem")),
        ("A: Datei hat hash_scheme 2 und verpackten Schlüssel",
         '"hash_scheme": 2' in ta and len(re.search(r'"hash_key_dpapi": "([0-9a-f]*)"', ta).group(1)) > 200),
        ("A: kein Klartext des Namens in der Datei", not any(n.lower() in ta.lower() for n in NAME)),
        ("B: neuer Prozess erkennt den Namen aus der Datei", found("a_reload")),
        ("C: zwei Installationen teilen keinen Fingerabdruck", len(ha) >= 2 and len(hb) >= 2 and not (ha & hb)),
        ("E: Wörterbuch-Probe mit alter Formel trifft nichts", not (set(legacy) & (ha | hb))),
        ("D: alter Eintrag wird weiterhin erkannt", found("c_legacy")),
        ("D: nach dem Speichern umgeschlüsselt, Altliste leer",
         '"hash_scheme": 2' in tc and not (set(legacy) & hashes(db_c, "legacy_name_hashes"))
         and len(hashes(db_c, "learned_name_hashes")) >= 2 and not (set(legacy) & hashes(db_c, "learned_name_hashes"))),
        ("D: neuer Prozess erkennt den umgeschlüsselten Namen", found("c_after")),
    ]
    for name, ok in checks:
        print(f"{'OK  ' if ok else 'FAIL'} {name}")
    ok = all(c[1] for c in checks)
    print("-> PASS" if ok else "-> FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
