"""Windows ClearType benchmark with the SHIPPED engine (Windows.Media.Ocr).

`app_capture_leak_suite.py` measures the Python ONNX front-end, which is a
stand-in: the product ships with Windows.Media.Ocr, and only the native engine
can say what the shipped program finds in a real ClearType raster. On a Windows
node the corpus scenes are drawn by GDI with font smoothing, so this suite
closes the gap that wave 2 had to defer ("Windows-Gegenprobe steht aus").

The shipped binary does the whole job: `PrivateShot.exe --dev-diag <in.png>
<out.json> --redact-png <out.png>` reads the picture with the Windows OCR
engine, runs the real detector and burns the redactions through the real write
path. The JSON carries the OCR tokens and the detector's own regions, so every
ground-truth item gets one state:

  ENTFERNT - a REDACT region covers it and its glyph strokes are gone
  LECK     - no region covers it, or its pixels survive the burn (a real leak)
  ZWEIFEL  - only a REVIEW region covers it (the app asks the user)
  UNLESBAR - the native OCR could not read the item at all, so no claim is made

Two further gates make the verdict hard rather than probabilistic:

  - pixel destruction: the strokes of a burned item must be gone from the file
    the app wrote (deterministic, independent of any OCR re-read),
  - false alarms: the control scene C6 must produce no region at all, and the
    strings the corpus registers as "must stay readable" must not be covered.

An item the native OCR cannot read is never counted as clean: it is listed and
it keeps the scene from being PASS.

Usage:  python benchmarks/app_capture_native_benchmark.py [--exe build/PrivateShot.exe]
                                                [--ausgabe build/native_cleartype]
"""

from __future__ import annotations

import argparse
import json
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import binary_spawn as bsp
import numpy as np
from app_capture_bewertung import befunde, fehlalarme
from app_capture_gatentechnik import (
    ENTFERNT,
    LECK,
    deckt,
    item_wort_normen,
    norm,
    teil_tragende,
)
from binary_freshness import fehlt_meldung, messfehler
from PIL import Image
from testkorpus import apps_leak
from testkorpus.daten import Erwartungen


def stelle_utf8_konsole() -> None:
    """Windows consoles default to a legacy codepage; the corpus prints names like Wiesniewski."""
    for strom in (sys.stdout, sys.stderr):
        if hasattr(strom, "reconfigure"):
            strom.reconfigure(encoding="utf-8", errors="replace")


ROOT = Path(__file__).resolve().parents[1]
SZENEN = {
    "S16_IDE_Terminal_Build.png": apps_leak.s16_ide_terminal,
    "S17_Banking_Webportal.png": apps_leak.s17_banking_portal,
    "S18_Cloud_Freigabe_Dialog.png": apps_leak.s18_cloud_share,
    "S19_Messenger_Zitat.png": apps_leak.s19_messenger_zitat,
    "S20_Dokument_Ansicht_Kommentare.png": apps_leak.s20_dokument_viewer,
    "S21_Zugangsdialog.png": apps_leak.s21_zugangsdialog,
}
KONTROLLE = "C6_Kreditrechner.png"


def engine_durchlauf(exe: Path, png: Path, json_out: Path, redacted: Path) -> dict:
    """Let the shipped binary read, detect and burn the picture.

    A failed run is a measurement that did not happen: it ends on exit 2, never on
    the leak's code 1 (a crash used to read exactly like a finding).
    """
    env = os.environ.copy()
    env["PRIVATESHOT_HEURISTICS_PATH"] = str(json_out.parent / "heuristics.json")
    bsp.starte(exe, "--dev-diag", png, json_out, "--redact-png", redacted, env=env,
               bei_fehler=f"--dev-diag auf {png.name} ({png.stat().st_size if png.is_file() else 'fehlt'} bytes)",
               root=ROOT)
    return json.loads(json_out.read_text(encoding="utf-8"))


def pruefe_szene(name: str, renden, exe: Path, arbeits: Path) -> dict:
    """Render, run the shipped engine, judge every ground-truth item."""
    erw = Erwartungen()
    png = arbeits / name
    renden(erw, arbeits, name)
    items = erw.dateien[name]

    json_out = arbeits / (name.replace(".png", "_diag.json"))
    redacted = arbeits / (name.replace(".png", "_redacted.png"))
    diag = engine_durchlauf(exe, png, json_out, redacted)
    tokens = diag.get("tokens", [])
    regionen = diag.get("stage1_regions", [])

    source = np.asarray(Image.open(png).convert("RGB"))
    written = np.asarray(Image.open(redacted).convert("RGB"))
    zustaende = befunde(items, tokens, regionen, source, written)
    falsch = fehlalarme(erw.bleibt_lesbar[name], tokens, regionen)

    # A region that covers no ground-truth item is only reported: it may be
    # personal data the corpus does not describe.
    positionen = []
    for eintrag in items:
        teil = eintrag.get("teil")
        if teil:
            positionen.append(teil_tragende(tokens, str(eintrag["text"]), int(teil[0]), int(teil[1]),
                                            str(eintrag.get("praefix_anker", ""))))
        else:
            positionen.append([t for t in tokens if norm(t["text"]) in set(item_wort_normen(eintrag))])
    unzugeordnet = sorted({
        r.get("text") for r in regionen
        if r.get("action") in ("REDACT", "REVIEW")
        and not any(any(deckt(r, t) for t in treffer) for treffer in positionen)
    })

    zustandsliste = [b["zustand"] for b in zustaende]
    if LECK in zustandsliste or falsch:
        status = "FAIL"
    elif zustandsliste and all(z == ENTFERNT for z in zustandsliste):
        status = "PASS"
    else:
        status = "UNVOLLSTAENDIG"
    # A detector that claims nothing cannot prove anything.
    if status != "FAIL" and any(positionen) and not regionen:
        status = "FAIL"
        falsch.append("<die Engine hat keine Region geliefert>")

    return {
        "szene": name, "status": status, "regionen": len(regionen),
        "befunde": zustaende, "fehlalarme": falsch, "unzugeordnet": unzugeordnet,
        "tokens": len(tokens), "ocr_ms": diag.get("ocr_ms"),
    }


def pruefe_kontrolle(exe: Path, arbeits: Path) -> dict:
    """The control screen without personal data must produce no redaction at all."""
    erw = Erwartungen()
    png = arbeits / KONTROLLE
    apps_leak.c6_kreditrechner(erw, arbeits, KONTROLLE)
    json_out = arbeits / (KONTROLLE.replace(".png", "_diag.json"))
    redacted = arbeits / (KONTROLLE.replace(".png", "_redacted.png"))
    diag = engine_durchlauf(exe, png, json_out, redacted)
    regionen = diag.get("stage1_regions", [])
    treffer = sorted({r.get("text") for r in regionen if r.get("action") in ("REDACT", "REVIEW")})
    return {"szene": KONTROLLE, "status": "FAIL" if treffer else "PASS",
            "regionen": len(regionen), "fehlalarme": treffer, "tokens": len(diag.get("tokens", []))}


def main() -> int:
    stelle_utf8_konsole()
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--exe", type=Path, default=ROOT / "build" / "PrivateShot.exe")
    parser.add_argument("--ausgabe", type=Path, default=ROOT / "build" / "native_cleartype")
    parser.add_argument("--szenen", nargs="*", default=sorted(SZENEN))
    parser.add_argument("--json", type=Path, help="write the full report as JSON")
    args = parser.parse_args()

    if not args.exe.is_file():
        # Exit 1 is a scene that failed. Without a binary no scene ran. The
        # tree rule refuses path-free; a foreign path stays the caller's words.
        print(fehlt_meldung(args.exe, ROOT) or f"[MESSFEHLER] {args.exe.name} fehlt unter dem angegebenen Pfad.")
        return 2
    if zeile := messfehler(args.exe, ROOT):
        print(zeile)
        return 2
    unbekannt = [name for name in args.szenen if name not in SZENEN]
    if unbekannt:
        print(f"[MESSFEHLER] unbekannte Szene: {', '.join(unbekannt)}")
        return 2
    # The engine runs with the binary's directory as its working directory, so every
    # path it gets has to be absolute - a relative one would be looked up below
    # build/ and the engine would report a missing file.
    args.exe = args.exe.resolve()
    args.ausgabe = args.ausgabe.resolve()
    args.ausgabe.mkdir(parents=True, exist_ok=True)
    (args.ausgabe / "heuristics.json").unlink(missing_ok=True)

    berichte = []
    fehler = 0
    unvollstaendig = 0
    for name in args.szenen:
        bericht = pruefe_szene(name, SZENEN[name], args.exe, args.ausgabe)
        berichte.append(bericht)
        if bericht["status"] == "FAIL":
            fehler += 1
        elif bericht["status"] != "PASS":
            unvollstaendig += 1
        print(f"[{bericht['status']}] {name}: regionen={bericht['regionen']} "
              f"tokens={bericht['tokens']} ocr={bericht['ocr_ms']}ms")
        for b in bericht["befunde"]:
            if b["zustand"] != ENTFERNT:
                print(f"      {b['zustand']:<9} {b['text']!r}" + (f"  Rest: {b['rest']}px" if b.get("rest") else ""))
        for t in bericht["fehlalarme"]:
            print(f"      FEHLALARM {t}")
        for t in bericht["unzugeordnet"]:
            print(f"      (keinem Item zugeordnet) {t!r}")

    kontrolle = pruefe_kontrolle(args.exe, args.ausgabe)
    berichte.append(kontrolle)
    if kontrolle["status"] == "FAIL":
        fehler += 1
    print(f"[{kontrolle['status']}] {KONTROLLE}: regionen={kontrolle['regionen']} "
          f"tokens={kontrolle['tokens']} fehlalarme={len(kontrolle['fehlalarme'])}")
    for t in kontrolle["fehlalarme"]:
        print(f"      FEHLALARM {t!r}")

    if args.json:
        args.json.parent.mkdir(parents=True, exist_ok=True)
        args.json.write_text(json.dumps(berichte, indent=2, ensure_ascii=False), encoding="utf-8")

    print()
    if fehler:
        print(f"[FAIL] {fehler} Szene(n) mit Leck oder Fehlalarm")
        return 1
    if unvollstaendig:
        print(f"[UNVOLLSTAENDIG] {unvollstaendig} Szene(n) ohne vollstaendigen Nachweis "
              "- die nicht lesbaren Items bleiben unbelegt")
        return 0
    print("[PASS] jedes erwartete Item wurde von der ausgelieferten Engine entfernt, kein Fehlalarm")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
