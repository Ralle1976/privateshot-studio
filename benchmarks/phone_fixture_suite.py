"""Token-level phone-number regression fixtures for the native engine (no OCR, no GUI, no AppData heuristics).

Builds purely synthetic token layouts (font metrics from Segoe UI, row/block grouping like
RunWindowsMediaOcr), feeds them through `bench_eval.exe` in `tok` mode (-> InferenceEngine::ClassifyTokens)
and checks two things per scene:

  * every phone number is covered token-for-token by REDACT regions of type PHONE_NUMBER
    ("voll" / "halb" / "nicht" + wrong-type count), and
  * tokens marked `keep` (dates, times, amounts, ID columns, labels) are covered by no REDACT/REVIEW region.

Usage:  python benchmarks/phone_fixture_suite.py [--exe <bench_eval.exe>] [--json]
Exit code 0 only if all phones are fully redacted with the right type and there are 0 false positives.
All numbers are invented (reserved/demo ranges and obviously synthetic digit runs).
"""
from __future__ import annotations

import json
import os
import re
import subprocess
import sys
from dataclasses import dataclass, field
from pathlib import Path

from PIL import ImageFont

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build" / "bench_phone"
DEFAULT_EXE = ROOT / "build" / "bench" / "bench_eval.exe"
FONT = os.path.join(os.environ.get("WINDIR", ""), "Fonts", "segoeui.ttf")
FONT_B = os.path.join(os.environ.get("WINDIR", ""), "Fonts", "segoeuib.ttf")

PHONE_TYPE = "PHONE_NUMBER"
EN_DASH = "\u2013"


@dataclass
class Word:
    x: int
    y: int
    w: int
    h: int
    text: str
    label: str  # "phone:<key>" | "keep" | "notphone" | "any"
    tid: int = -1


@dataclass
class Scene:
    name: str
    fsize: int = 13
    words: list[Word] = field(default_factory=list)

    def __post_init__(self) -> None:
        self._f = ImageFont.truetype(FONT, self.fsize)
        self._fb = ImageFont.truetype(FONT_B, self.fsize)
        self._n = 0

    def put(self, x: float, y: int, s: str, label: str = "any", bold: bool = False) -> float:
        """Places a string; every whitespace-separated word becomes one token carrying `label`.
        label "phone" auto-assigns a fresh entity key for the whole string."""
        f = self._fb if bold else self._f
        if label == "phone":
            self._n += 1
            label = f"phone:{self._n}:{s}"
        for m in re.finditer(r"\S+", s):
            p = m.group(0)
            wx = float(x) + f.getlength(s[: m.start()])
            bb = f.getbbox(p)
            self.words.append(Word(round(wx + bb[0]), round(y + bb[1]), max(1, round(bb[2] - bb[0])),
                                   max(1, round(bb[3] - bb[1])), p, label))
        return float(x) + f.getlength(s)

    def row(self, y: int, cells: list[tuple[int, str, str]], bold: bool = False) -> None:
        for x, s, label in cells:
            self.put(x, y, s, label, bold=bold)

    def write_tsv(self, path: Path) -> None:
        """Row/block grouping mirrors RunWindowsMediaOcr row/block grouping."""
        rows: list[dict] = []
        for w in sorted(self.words, key=lambda v: (v.y + v.h / 2, v.x)):
            cy = w.y + w.h / 2
            for r in rows:
                if abs(cy - r["cy"]) <= max(5.0, 0.45 * max(r["h"], w.h)):
                    r["toks"].append(w)
                    break
            else:
                rows.append({"cy": cy, "h": w.h, "toks": [w]})
        out, tid = [], 0
        for lid, r in enumerate(rows):
            r["toks"].sort(key=lambda t: t.x)
            blk, prev = 0, None
            for t in r["toks"]:
                if prev is not None and t.x - (prev.x + prev.w) > max(58, round(max(prev.h, t.h) * 3.4)):
                    blk += 1
                t.tid = tid
                tid += 1
                out.append(f"{t.x}\t{t.y}\t{t.w}\t{t.h}\t{lid}\t{blk}\t{t.text}")
                prev = t
        path.write_text("\n".join(out) + "\n", encoding="utf-8")


# --------------------------------------------------------------------------------------------- scenes

def s01_stacked_bare() -> Scene:
    """The reported symptom: three numbers stacked directly below each other, nothing else on the line."""
    s = Scene("s01_stacked_bare")
    s.put(40, 30, "+49 151 23456789", "phone")
    s.put(40, 54, "0711 / 12 34 56", "phone")
    s.put(40, 78, "0711 123456 - 0", "phone")
    return s


def s02_stacked_labelled() -> Scene:
    s = Scene("s02_stacked_labelled")
    for i, (lab, num) in enumerate([
        ("Telefon:", "+49 711 123456-0"),
        ("Mobil:", "0171 / 12 34 567"),
        ("Fax:", f"(0711) 12 34 56 {EN_DASH} 78"),
        ("Zentrale:", "0711 1234567"),
    ]):
        y = 30 + 24 * i
        s.put(40, y, lab, "keep")
        s.put(130, y, num, "phone")
    return s


def s03_contact_table() -> Scene:
    s = Scene("s03_contact_table")
    cols = [30, 190, 330, 500]
    s.row(20, [(cols[0], "Name", "keep"), (cols[1], "Abteilung", "keep"),
               (cols[2], "Telefon", "keep"), (cols[3], "Mobil", "keep")], bold=True)
    data = [
        ("Zoran Kolarik", "Montage", "0711 1234567", "0171 1234567"),
        ("Branko Sesar", "Einkauf", "0711/123456-12", "0151-23456789"),
        ("Narek Kryzov", "Versand", "(030) 123 45 67", "0160 / 987 65 43"),
        ("Tarek Bensaid", "Montage", "+49 30 1234567", "+49 172 9876543"),
        ("Vjeko Babic", "Einkauf", "030 12 34 56 78", "0152 0123 4567"),
    ]
    for i, (name, dept, tel, mob) in enumerate(data):
        y = 46 + 24 * i
        s.row(y, [(cols[0], name, "any"), (cols[1], dept, "keep"), (cols[2], tel, "phone"), (cols[3], mob, "phone")])
    return s


def s04_single_token_and_prose() -> Scene:
    s = Scene("s04_single_token_and_prose")
    x = s.put(40, 30, "Bitte rufen Sie uns unter ", "keep")
    x = s.put(x, 30, "0711/1234567", "phone")
    s.put(x, 30, " an oder schreiben Sie uns.", "keep")
    x = s.put(40, 54, "R\u00fcckruf erbeten: ", "keep")
    x = s.put(x, 54, "0171-1234567", "phone")
    s.put(x, 54, " (ab 14 Uhr)", "any")
    x = s.put(40, 78, "International erreichbar unter ", "keep")
    s.put(x, 78, "+4971112345670", "phone")
    x = s.put(40, 102, "Durchwahl Lager ", "keep")
    s.put(x, 102, "0711 / 12 34 56 - 0", "phone")
    return s


def s05_ocr_noise() -> Scene:
    """OCR confusions and typographic separators."""
    s = Scene("s05_ocr_noise")
    for i, num in enumerate([
        "O711 / 12 34 56",                      # letter O instead of zero
        "+49 (0) 711 / 12 34 56 - 0",           # trunk-zero in parentheses + extension
        f"0711 12 34 56{EN_DASH}78",            # en dash glued to digits
        "0711\u00a0/\u00a0123456",              # no-break spaces -> one OCR token
        "+49 (711) 123-4567",
    ]):
        y = 30 + 24 * i
        s.put(40, y, "Tel.", "keep")
        s.put(90, y, num, "phone")
    return s


def s06_negatives_table() -> Scene:
    """Must stay untouched: dates, times, amounts, ID columns, quantities."""
    s = Scene("s06_negatives_table")
    cols = [30, 140, 220, 350, 450, 550]
    s.row(20, [(cols[0], "Datum", "keep"), (cols[1], "Uhrzeit", "keep"), (cols[2], "Betrag", "keep"),
               (cols[3], "PersNr", "keep"), (cols[4], "Kd-Nr", "keep"), (cols[5], "Menge", "keep")], bold=True)
    data = [
        ("17.11.2026", "07:02", "3.410,00 EUR", "004711", "K-20431", "12 Stk"),
        ("18.11.2026", "13:45", "48,50 EUR", "004712", "K-20432", "250 Stk"),
        ("19.11.2026", "16:30", "1.250.000,00 EUR", "010233", "K-20433", "3 Stk"),
        ("20.11.2026", "23:59", "0,99 EUR", "000815", "K-20434", "1000 Stk"),
    ]
    for i, r in enumerate(data):
        y = 46 + 24 * i
        s.row(y, [(c, t, "keep") for c, t in zip(cols, r)])
    return s


def s07_negatives_prose() -> Scene:
    s = Scene("s07_negatives_prose")
    lines = [
        "Rechnung vom 17.11.2026 um 07:02 Uhr \u00fcber 3.410,00 EUR",
        "F\u00e4llig bis 01.12.2026, Skonto 2,00 % bei Zahlung bis 24.11.2026",
        "Version 1.6.9 Build 20261117 Laufzeit 0,35 s",
        "Zeitraum 01.01.2026 - 31.12.2026 Summe 12 345,67 EUR",
        "Auftrags-Nr. 0815 4711 2026",
        "Artikel 4006381 333931 Lagerplatz 07-12-03",
        "Messwert 0,0045 mm bei 1013,25 hPa und 21,5 \u00b0C",
    ]
    for i, ln in enumerate(lines):
        s.put(40, 30 + 24 * i, ln, "keep")
    return s


def s08_mixed_no_cross_typing() -> Scene:
    """Phones next to an IBAN: phones fully redacted as phones, IBAN must not be typed as a phone."""
    s = Scene("s08_mixed_no_cross_typing")
    s.put(40, 30, "IBAN", "keep")
    s.put(110, 30, "DE89 3704 0044 0532 0130 00", "notphone")
    s.put(40, 54, "Telefon", "keep")
    s.put(110, 54, "030 / 123 45 67", "phone")
    s.put(40, 78, "Datum", "keep")
    s.put(110, 78, "17.11.2026", "keep")
    s.put(40, 102, "Mobil", "keep")
    s.put(110, 102, "0171 12 34 567", "phone")
    return s


def s09_iban_under_phone_column() -> Scene:
    """A digit sequence that crosses a table column border is not a cell value: the IBAN tail must not become a phone."""
    s = Scene("s09_iban_under_phone_column")
    cols = [30, 200, 370]
    s.row(20, [(cols[0], "Name", "keep"), (cols[1], "Telefon", "keep"), (cols[2], "Ort", "keep")], bold=True)
    for i, (n, t, o) in enumerate([("Zoran Kolarik", "0711 1234567", "Stuttgart"), ("Branko Sesar", "+49 30 1234567", "Berlin"),
                                   ("Narek Kryzov", "0171 / 12 34 567", "Ulm")]):
        s.row(46 + 24 * i, [(cols[0], n, "any"), (cols[1], t, "phone"), (cols[2], o, "any")])
    s.put(30, 118, "IBAN", "keep")
    s.put(62, 118, "DE89 3704 0044 0532 0130 00", "notphone")
    return s


def s10_stacked_partial_and_company() -> Scene:
    """Stacked 3-row list with only 1 strict head (+49) + company phone contact row."""
    s = Scene("s10_stacked_partial_and_company")
    s.put(40, 30, "+49 711 123456", "phone")
    s.put(40, 54, "711 123457", "phone")
    s.put(40, 78, "711 123458 - 0", "phone")
    s.put(40, 118, "Musterbau GmbH", "keep")
    s.put(220, 118, "Tel.", "keep")
    s.put(260, 118, "0711 / 55 66 77", "phone")
    return s


SCENES = [s09_iban_under_phone_column, s10_stacked_partial_and_company, s01_stacked_bare, s02_stacked_labelled, s03_contact_table,
          s04_single_token_and_prose, s05_ocr_noise, s06_negatives_table, s07_negatives_prose, s08_mixed_no_cross_typing]


# ----------------------------------------------------------------------------------------- evaluation

def evaluate(scene: Scene, res: dict) -> dict:
    redact: dict[int, list[dict]] = {}
    flagged: dict[int, list[dict]] = {}
    for r in res["regions"]:
        if r["action"] not in ("REDACT", "REVIEW"):
            continue
        for t in r["tok"]:
            flagged.setdefault(t, []).append(r)
            if r["action"] == "REDACT":
                redact.setdefault(t, []).append(r)

    phones: dict[str, list[Word]] = {}
    for w in scene.words:
        if w.label.startswith("phone:"):
            phones.setdefault(w.label, []).append(w)

    rows, full, typed = [], 0, 0
    for key, ws in phones.items():
        cov = [w for w in ws if w.tid in redact]
        types = sorted({r["type"] for w in cov for r in redact[w.tid]})
        state = "voll" if len(cov) == len(ws) else ("nicht" if not cov else "halb")
        type_ok = state == "voll" and types == [PHONE_TYPE]
        full += state == "voll"
        typed += type_ok
        rows.append({"text": key.split(":", 2)[2], "state": state, "types": types, "type_ok": type_ok,
                     "missed": [w.text for w in ws if w.tid not in redact]})

    fps = []
    for w in scene.words:
        hits = flagged.get(w.tid, [])
        if w.label == "keep" and hits:
            fps.append({"token": w.text, "by": [f"{r['type']}/{r['action']}: {r['reason']}" for r in hits]})
        elif w.label == "notphone" and any(r["type"] == PHONE_TYPE for r in hits):
            fps.append({"token": w.text, "by": ["als PHONE_NUMBER typisiert"]})
    return {"scene": scene.name, "phones": rows, "n_phones": len(rows), "full": full, "typed": typed,
            "false_positives": fps}


def run(exe: Path = DEFAULT_EXE) -> dict:
    if not exe.exists():
        raise SystemExit(f"{exe} fehlt - zuerst `python benchmarks/build_bench.py` ausf\u00fchren")
    OUT.mkdir(parents=True, exist_ok=True)
    scenes = [b() for b in SCENES]
    jobs = []
    for s in scenes:
        tsv, js = OUT / f"{s.name}.tsv", OUT / f"{s.name}.json"
        s.write_tsv(tsv)
        js.unlink(missing_ok=True)
        jobs.append(f"tok\t{tsv}\t{js}")
    jobs_path = OUT / "jobs.tsv"
    jobs_path.write_text("\n".join(jobs) + "\n", encoding="utf-8")
    p = subprocess.run([str(exe), str(jobs_path)], capture_output=True, text=True, cwd=str(exe.parent))
    if p.returncode != 0:
        raise SystemExit(f"bench_eval exit {p.returncode}: {p.stderr[-800:]}")
    results = [evaluate(s, json.loads((OUT / f"{s.name}.json").read_text(encoding="utf-8"))) for s in scenes]
    total = sum(r["n_phones"] for r in results)
    summary = {
        "phones_total": total,
        "phones_full": sum(r["full"] for r in results),
        "phones_full_and_typed": sum(r["typed"] for r in results),
        "false_positives": sum(len(r["false_positives"]) for r in results),
        "scenes": results,
    }
    summary["passed"] = summary["phones_full_and_typed"] == total and summary["false_positives"] == 0
    (OUT / "summary.json").write_text(json.dumps(summary, ensure_ascii=False, indent=2), encoding="utf-8")
    return summary


def main() -> int:
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    exe = DEFAULT_EXE
    if "--exe" in sys.argv:
        exe = Path(sys.argv[sys.argv.index("--exe") + 1])
    summary = run(exe)
    if "--json" in sys.argv:
        print(json.dumps(summary, ensure_ascii=False, indent=2))
    else:
        for r in summary["scenes"]:
            print(f"\n[{r['scene']}]  Telefon voll+Typ {r['typed']}/{r['n_phones']}  FP {len(r['false_positives'])}")
            for ph in r["phones"]:
                mark = "OK  " if ph["type_ok"] else "FAIL"
                extra = "" if ph["type_ok"] else (
                    f"  fehlt: {' '.join(ph['missed'])}" if ph["missed"] else f"  Typ: {','.join(ph['types'])}")
                print(f"  {mark} {ph['state']:<5} {ph['text']}{extra}")
            for fp in r["false_positives"]:
                print(f"  FP   {fp['token']}  <- {'; '.join(fp['by'])}")
        print(f"\nGESAMT  Telefon voll: {summary['phones_full']}/{summary['phones_total']}  "
              f"voll+Typ: {summary['phones_full_and_typed']}/{summary['phones_total']}  "
              f"False Positives: {summary['false_positives']}  -> {'PASS' if summary['passed'] else 'FAIL'}")
    return 0 if summary["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
