"""Deep-scan number question, end to end with the real LFM-3 model (slow: ~45 s on CPU).

Renders one synthetic screenshot whose numbers the fast scanner deliberately leaves alone (no trunk prefix,
no phone label), then runs `PrivateShot.exe --dev-diag <png> <json> --run-lfm` (isolated temporary heuristics DB)
and checks the whole chain:

  fast scan finds nothing -> LFM-3 answers the number question -> confident hits become PHONE_NUMBER
  -> hits are distilled into shape rules -> the rescan finds them without LFM.

Pass criteria: 0 non-phone numbers answered yes (p >= 0.48), at least 2 of 3 phone numbers answered yes,
every yes-number is redacted on the rescan, the app's own plaintext check passes.

Usage:  python benchmarks/lfm_number_deepscan_suite.py [--exe <PrivateShot.exe>]
Needs the local model (%LOCALAPPDATA%\\PrivateShot\\models\\d1-2B-ONNX); exits 2 if the deep scan did not run.
"""
from __future__ import annotations

import os
import json
import subprocess
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build" / "bench_lfm"
DEFAULT_EXE = ROOT / "build" / "PrivateShot.exe"
YES = 0.48

PHONES = ["731 987654", "85 / 302 / 7716", "6221 44 55 66"]
NOT_PHONES = ["4500 118 732", "8841 2207 5531", "250 000", "1024 2048 4096"]
LINES = [
    "Ansprechpartner Lager: 731 987654",
    "Notdienst erreichbar unter 85 / 302 / 7716",
    "R\u00fcckruf bitte unter 6221 44 55 66",
    "Bestellung 4500 118 732 vom 24.11.2026",
    "Seriennummer 8841 2207 5531",
    "Lagerbestand 250 000 St\u00fcck, Betrag 3.410,00 EUR",
    "Messreihe 1024 2048 4096 Punkte um 07:02 Uhr",
]


def render(png: Path) -> None:
    font = ImageFont.truetype(os.path.join(os.environ.get("WINDIR", ""), "Fonts", "segoeui.ttf"), 17)
    img = Image.new("RGB", (980, 520), (250, 251, 252))
    d = ImageDraw.Draw(img)
    for i, line in enumerate(LINES):
        d.text((60, 50 + 56 * i), line, font=font, fill=(20, 24, 32))
    img.save(png)


def main() -> int:
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    exe = Path(sys.argv[sys.argv.index("--exe") + 1]) if "--exe" in sys.argv else DEFAULT_EXE
    if not exe.exists():
        raise SystemExit(f"{exe} fehlt")
    OUT.mkdir(parents=True, exist_ok=True)
    png, js = OUT / "numbers.png", OUT / "numbers.json"
    render(png)
    js.unlink(missing_ok=True)
    subprocess.run([str(exe.resolve()), "--dev-diag", str(png), str(js), "--run-lfm"], cwd=str(exe.resolve().parent), check=False)
    if not js.exists():
        print("Kein Ergebnis geschrieben")
        return 2
    res = json.loads(js.read_text(encoding="utf-8"))
    if not res.get("lfm_ran") or not res.get("lfm_used_d1_2b"):
        print("Tiefenscan lief nicht (Modell fehlt?)")
        return 2

    prob = {r["text"]: r["prob"] for r in res["lfm_results"] if r.get("kind") == "number"}
    rescan = " | ".join(r.get("text", "") for r in res["rescan_regions"] if r.get("action") == "REDACT")
    yes_phones = [p for p in PHONES if prob.get(p, 0.0) >= YES]
    yes_wrong = [p for p in NOT_PHONES if prob.get(p, 0.0) >= YES]
    not_relearned = [p for p in yes_phones if p not in rescan]

    print(f"Schnellscan vor Tiefenscan : {res['stage1_redact_count']} Schw\u00e4rzungen")
    print(f"Tiefenscan                 : {res['lfm_ms'] / 1000:.1f} s, {res['lfm_candidates']} Kandidaten")
    for p in PHONES:
        print(f"   Telefon      p={prob.get(p, -1):.3f}  {p}")
    for p in NOT_PHONES:
        shown = f"p={prob[p]:.3f}" if p in prob else "nicht gefragt (Kennnummer-Beschriftung)"
        print(f"   kein Telefon {shown}  {p}")
    print(f"Telefon bejaht             : {len(yes_phones)}/{len(PHONES)}")
    print(f"F\u00e4lschlich bejaht          : {len(yes_wrong)}  {yes_wrong or ''}")
    print(f"Neue Regeln nach Tiefenscan: {res['new_regexes']}   Rescan ohne LFM findet: {rescan or '-'}")
    print(f"Klartext-Pr\u00fcfung der Exe    : {res['plaintext_check_passed']}")
    ok = len(yes_phones) >= 2 and not yes_wrong and not not_relearned and res["plaintext_check_passed"]
    print("-> PASS" if ok else "-> FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
