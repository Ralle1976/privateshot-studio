"""Protection layers (InferenceEngine::ApplyCategoryPolicy), token level.

Detection always runs for every layer. A layer that is switched off keeps its findings but shows them as SAFE
(readable); switching it back on restores the engine's verdict.

  all layers on                     -> identical to the plain scan
  phone layer off                   -> no phone number proposed for redaction, names and IBAN untouched
  profile 'Nur Namen & Geheimnisse' -> names and IBAN proposed, phone and e-mail readable
  off and on again                  -> identical to the plain scan (nothing lost)

Usage:  python benchmarks/category_policy_suite.py [--exe <bench_eval.exe>]
"""
from __future__ import annotations

import json
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import phone_fixture_suite as pf  # noqa: E402

OUT = pf.ROOT / "build" / "bench_policy"
NAMES, PHONE, EMAIL, FINANCE, ADDRESS, CUSTOM, ALL = 1, 2, 4, 8, 16, 32, 63
IP = 64  # opt-in layer: IPv4/IPv6 literals (not part of ALL - the default profile leaves it off)
INTERNAL = NAMES | FINANCE | CUSTOM
NAMES_ONLY = NAMES
CAT = {"FULL_NAME": NAMES, "AMBIGUOUS_NAME": NAMES, "PHONE_NUMBER": PHONE, "EMAIL": EMAIL, "IBAN_ACCOUNT": FINANCE,
       "CREDIT_CARD": FINANCE, "SSN_TAX_ID": FINANCE, "API_KEY_SECRET": FINANCE, "STREET_ADDRESS": ADDRESS,
       "DATE_OF_BIRTH": ADDRESS, "CUSTOM_PATTERN_REGEX": CUSTOM, "IP_ADDRESS": IP}


def mixed_scene() -> pf.Scene:
    s = pf.Scene("policy_mixed")
    cols = [30, 200, 370]
    s.row(20, [(cols[0], "Name", "any"), (cols[1], "Telefon", "any"), (cols[2], "E-Mail", "any")], bold=True)
    for i, (n, t, e) in enumerate([
        ("Zoran Kolarik", "0711 1234567", "z.kolarik@beispiel.de"),
        ("Branko Sesar", "+49 30 1234567", "b.sesar@beispiel.de"),
        ("Narek Kryzov", "0171 / 12 34 567", "n.kryzov@beispiel.de"),
    ]):
        s.row(46 + 24 * i, [(cols[0], n, "any"), (cols[1], t, "any"), (cols[2], e, "any")])
    s.put(30, 220, "Geburtsdatum:")
    s.put(140, 220, "14.05.1988")
    s.put(30, 244, "Kunden-Code:")
    s.put(140, 244, "ZX-88412", "phone")
    s.put(30, 268, "IBAN")
    s.put(110, 268, "DE89 3704 0044 0532 0130 00")
    return s


def main() -> int:
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    import os
    exe = Path(sys.argv[sys.argv.index("--exe") + 1]) if "--exe" in sys.argv else pf.DEFAULT_EXE
    OUT.mkdir(parents=True, exist_ok=True)
    db = OUT / "policy_heuristics.json"
    db.unlink(missing_ok=True)

    train = pf.Scene("policy_train")
    train.put(30, 40, "Code:")
    train.put(100, 40, "ZX-10421", "phone")
    t_tsv = OUT / f"{train.name}.tsv"
    train.write_tsv(t_tsv)
    marks = [str(w.tid) for w in train.words if w.label.startswith("phone:")]
    (OUT / f"{train.name}.tsv.marks").write_text(",".join(marks) + "\n", encoding="utf-8")
    env = os.environ.copy()
    env["PRIVATESHOT_HEURISTICS_PATH"] = str(db)
    env["PRIVATESHOT_BENCH_LOAD_HEURISTICS"] = "1"
    (OUT / "learn_job.tsv").write_text(f"learn\t{t_tsv}\t{OUT / 'learn.json'}\n", encoding="utf-8")
    p_lrn = subprocess.run([str(exe), str(OUT / "learn_job.tsv")], capture_output=True, text=True, cwd=str(exe.parent), env=env)
    if p_lrn.returncode != 0:
        raise SystemExit(f"bench_eval learn exit {p_lrn.returncode}: {p_lrn.stderr[-600:]}")

    s = mixed_scene()
    tsv = OUT / f"{s.name}.tsv"
    s.write_tsv(tsv)
    modes = {
        "plain": "tok",
        "all": f"tok@{ALL}",
        "no_phone": f"tok@{ALL & ~PHONE}",
        "internal": f"tok@{INTERNAL}",
        "internal_no_custom": f"tok@{INTERNAL & ~CUSTOM}",
        "names_only": f"tok@{NAMES_ONLY}",
        "off_on": f"tok@0@{ALL}",
        "all_plus_ip": f"tok@{ALL | IP}",
    }
    (OUT / "jobs.tsv").write_text("\n".join(f"{m}\t{tsv}\t{OUT / (k + '.json')}" for k, m in modes.items()) + "\n", encoding="utf-8")
    p = subprocess.run([str(exe), str(OUT / "jobs.tsv")], capture_output=True, text=True, cwd=str(exe.parent), env=env)
    if p.returncode != 0:
        raise SystemExit(f"bench_eval exit {p.returncode}: {p.stderr[-600:]}")
    res = {k: json.loads((OUT / f"{k}.json").read_text(encoding="utf-8"))["regions"] for k in modes}

    def view(regs):
        return sorted((tuple(r["tok"]), r["type"], r["action"]) for r in regs)

    def proposed(regs, cat):
        return [r for r in regs if CAT.get(r["type"]) == cat and r["action"] in ("REDACT", "REVIEW")]

    def count(regs, cat):
        return sum(1 for r in regs if CAT.get(r["type"]) == cat)

    plain = res["plain"]
    base = {c: len(proposed(plain, c)) for c in (NAMES, PHONE, EMAIL, FINANCE, ADDRESS, CUSTOM)}
    checks = [
        ("Ausgangslage: alle 6 Ebenen (Namen, Telefon, E-Mail, Finanzen, Adresse/Geburtsdatum, Eigene Muster) vorhanden",
         all(v > 0 for v in base.values())),
        ("Alle 6 Ebenen an = unverändert", view(res["all"]) == view(plain)),
        ("Telefon aus: keine Telefonnummer vorgeschlagen", not proposed(res["no_phone"], PHONE)),
        ("Telefon aus: Fundstellen bleiben als SICHER erhalten", count(res["no_phone"], PHONE) == count(plain, PHONE)),
        ("Telefon aus: übrige 5 Ebenen unberührt",
         all(len(proposed(res["no_phone"], c)) == base[c] for c in (NAMES, EMAIL, FINANCE, ADDRESS, CUSTOM))),
        ("Profil Intern (3/6): Namen, Finanzen & Eigene Muster aktiv; Telefon, E-Mail & Geburtsdaten lesbar",
         len(proposed(res["internal"], NAMES)) == base[NAMES]
         and len(proposed(res["internal"], FINANCE)) == base[FINANCE]
         and len(proposed(res["internal"], CUSTOM)) == base[CUSTOM]
         and not proposed(res["internal"], PHONE)
         and not proposed(res["internal"], EMAIL)
         and not proposed(res["internal"], ADDRESS)),
        ("Eigene Muster schalten unabhängig von Adressen/Geburtsdaten",
         not proposed(res["internal_no_custom"], CUSTOM)
         and len(proposed(res["internal_no_custom"], FINANCE)) == base[FINANCE]
         and not proposed(res["internal_no_custom"], ADDRESS)),
        ("Profil Minimal (1/6): nur Personennamen aktiv, Finanzen & Eigene Muster lesbar",
         len(proposed(res["names_only"], NAMES)) == base[NAMES]
         and not proposed(res["names_only"], FINANCE)
         and not proposed(res["names_only"], CUSTOM)
         and not proposed(res["names_only"], PHONE)
         and not proposed(res["names_only"], EMAIL)
         and not proposed(res["names_only"], ADDRESS)),
        ("Aus und wieder an = unverändert", view(res["off_on"]) == view(plain)),
        ("IP-Ebene an: die übrigen 6 Ebenen bleiben unverändert", view(res["all_plus_ip"]) == view(plain)),
    ]
    db.unlink(missing_ok=True)
    for name, ok in checks:
        print(f"{'OK  ' if ok else 'FAIL'} {name}")
    print(f"     vorgeschlagen im Ausgang: Namen {base[NAMES]}, Telefon {base[PHONE]}, E-Mail {base[EMAIL]}, "
          f"Finanzen {base[FINANCE]}, Adresse/Geb. {base[ADDRESS]}, Eigene {base[CUSTOM]}")
    ok = all(c[1] for c in checks)
    print("-> PASS" if ok else "-> FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
