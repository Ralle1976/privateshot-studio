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
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import numpy as np
from PIL import Image
from testkorpus import apps_leak
from testkorpus.daten import Erwartungen

from src.pipeline.name_heuristics import UI_STOPWORDS
from src.pipeline.pii_patterns import fold_german
from src.pipeline.text_compare import (
    traeger_der_woerter,
    unerfasste_woerter,
    vergleichsnorm,
)
from src.pipeline.ui_vocabulary import NAME_PARTICLES


def stelle_utf8_konsole() -> None:
    """Windows consoles default to a legacy codepage; the corpus prints names like Wiesniewski."""
    for strom in (sys.stdout, sys.stderr):
        if hasattr(strom, "reconfigure"):
            strom.reconfigure(encoding="utf-8", errors="replace")


ROOT = Path(__file__).resolve().parents[1]
MIN_WORT = 3
INK_DELTA = 40

ENTFERNT = "ENTFERNT"
LECK = "LECK"
ZWEIFEL = "ZWEIFEL"
UNLESBAR = "UNLESBAR"

SZENEN = {
    "S16_IDE_Terminal_Build.png": apps_leak.s16_ide_terminal,
    "S17_Banking_Webportal.png": apps_leak.s17_banking_portal,
    "S18_Cloud_Freigabe_Dialog.png": apps_leak.s18_cloud_share,
    "S19_Messenger_Zitat.png": apps_leak.s19_messenger_zitat,
    "S20_Dokument_Ansicht_Kommentare.png": apps_leak.s20_dokument_viewer,
}
KONTROLLE = "C6_Kreditrechner.png"


# The gate compares what the front-end read with what the corpus wrote, and the two
# write a diacritic name differently ("Yılmaz" / "Yilmaz"). One shared fold, so no
# gate can certify a name as removed whose surname it never saw.
norm = vergleichsnorm


def item_wort_normen(eintrag: dict) -> list[str]:
    """The significant words of an item, in order.

    Stop words and name particles are left out - a generic word like "von" would
    otherwise match every occurrence of it in the scene.
    """
    normen: list[str] = []
    for wort in str(eintrag["text"]).split():
        if len(wort) < MIN_WORT:
            continue
        gefaltet = fold_german(wort.lower())
        if gefaltet in UI_STOPWORDS or gefaltet in NAME_PARTICLES:
            continue
        normen.append(norm(wort))
    return normen


def deckt(region: dict, token: dict) -> bool:
    """Is this token inside the region (token centre inside the box)?"""
    cx = token["x"] + token["w"] // 2
    cy = token["y"] + token["h"] // 2
    return region["x"] <= cx <= region["x"] + region["w"] and region["y"] <= cy <= region["y"] + region["h"]


def deckt_teil(region: dict, box: list[int]) -> bool:
    """Does the region cover this pixel box completely?"""
    x0, x1, y0, y1 = box
    return (region["x"] <= x0 and region["x"] + region["w"] >= x1
            and region["y"] <= y0 and region["y"] + region["h"] >= y1)


def ueberlappt(region: dict, box: list[int]) -> bool:
    """Does the region's area intersect the box (anchored key items)?

    Part-of-word and anchored items are claimed by area intersection, not by
    exact box containment: the proof is the surviving ink over the measured box.
    """
    x0, x1, y0, y1 = box
    return (region["x"] < x1 and region["x"] + region["w"] > x0
            and region["y"] < y1 and region["y"] + region["h"] > y0)


def traegt(token: dict, text: str) -> bool:
    """Does this word carry the item?

    A name inside a file name is one word for the OCR, so the item is a part of the
    word and not the word itself.
    """
    ziel = norm(text)
    gefunden = norm(token["text"])
    return bool(ziel) and (gefunden == ziel or ziel in gefunden)


def teil_tragende(tokens: list[dict], text: str, x0: int, x1: int, anker: str = "") -> list[dict]:
    """The words that carry a part-of-word item - a name inside a file name, or a
    key whose word the OCR only reads up to the provider prefix (the anchor).

    Anchored items locate by the anchor: a token that starts with the prefix is
    the positive control that the front-end demonstrably saw the word.
    """
    if anker:
        return [t for t in tokens if t["text"].startswith(anker)]
    treffer = [t for t in tokens if traegt(t, text)]
    if not treffer:
        return []
    return [t for t in treffer if t["x"] <= x1 and t["x"] + t["w"] >= x0] or treffer


def _ink_mask(crop: np.ndarray) -> np.ndarray:
    """Pixels of a crop that carry glyph strokes rather than background."""
    if crop.size == 0:
        return np.zeros((0, 0), dtype=bool)
    gray = crop.astype(np.float32).mean(axis=2)
    return np.abs(gray - np.median(gray)) > INK_DELTA


def ueberlebende_ink(source: np.ndarray, written: np.ndarray, box: dict) -> int:
    """How many glyph strokes of the source are still visible in the written file.

    The engine-independent proof of destruction: a burned box is uniform, so
    any stroke pixel that still differs from the fill colour carries readable
    detail.
    """
    x0, y0 = int(box["x"]), int(box["y"])
    x1, y1 = x0 + int(box["w"]), y0 + int(box["h"])
    strokes = _ink_mask(source[max(0, y0):y1, max(0, x0):x1])
    if not strokes.any():
        return 0
    rest = written[max(0, y0):y1, max(0, x0):x1]
    if rest.size == 0:
        return int(strokes.sum())
    grau = rest.astype(np.float32).mean(axis=2)
    return int((strokes & (np.abs(grau - np.median(grau)) > INK_DELTA)).sum())


def engine_durchlauf(exe: Path, png: Path, json_out: Path, redacted: Path) -> dict:
    """Let the shipped binary read, detect and burn the picture."""
    env = os.environ.copy()
    env["PRIVATESHOT_HEURISTICS_PATH"] = str(json_out.parent / "heuristics.json")
    proc = subprocess.run(
        [str(exe), "--dev-diag", str(png), str(json_out), "--redact-png", str(redacted)],
        capture_output=True,
        text=True,
        cwd=str(exe.parent),
        env=env,
    )
    if proc.returncode != 0:
        raise SystemExit(
            f"--dev-diag failed ({proc.returncode}) on {png.name} "
            f"({png.stat().st_size if png.is_file() else 'fehlt'} bytes): "
            f"{proc.stderr[-800:]} {proc.stdout[-400:]}"
        )
    return json.loads(json_out.read_text(encoding="utf-8"))


def befunde(items: list[dict], tokens: list[dict], regionen: list[dict],
            source: np.ndarray, written: np.ndarray) -> list[dict]:
    """One state per ground-truth item, judged by the shipped engine's own output."""
    redact = [r for r in regionen if r.get("action") == "REDACT"]
    review = [r for r in regionen if r.get("action") == "REVIEW"]
    ergebnis: list[dict] = []
    for eintrag in items:
        text = str(eintrag["text"])
        teil = eintrag.get("teil")
        if teil:
            box = [int(wert) for wert in teil]
            anker = str(eintrag.get("praefix_anker", ""))
            treffer = teil_tragende(tokens, text, box[0], box[1], anker)
            if not treffer and anker:
                # The front-end could not read the word AT ALL: Windows.Media.Ocr
                # drops it when its glyphs defeat the binarisation (measured on the
                # corpus scene S16 - the API key came back as one unreadable token).
                # The anchor cannot serve as the positive control then, but the truth
                # box can: it is measured with the font metrics of the drawing engine,
                # and the destruction is proven over the surviving ink - engine
                # independent, no OCR re-measurement. A word the engine never
                # redacted leaves its ink standing and is a LECK, not a shrug.
                gedeckt = any(ueberlappt(r, box) for r in redact)
                zweifel = any(ueberlappt(r, box) for r in review)
                rest = ueberlebende_ink(source, written,
                                        {"x": box[0], "y": box[2],
                                         "w": box[1] - box[0], "h": box[3] - box[2]})
                if gedeckt and not rest:
                    zustand = ENTFERNT
                elif not gedeckt and zweifel and not rest:
                    zustand = ZWEIFEL
                else:
                    zustand = LECK
                ergebnis.append({"text": text, "zustand": zustand, "rest": rest})
                continue
            if not treffer:
                ergebnis.append({"text": text, "zustand": UNLESBAR})
                continue
            if anker:
                # Anchored: OCR token box and font-metric box are measured
                # independently - box arithmetic is not the proof standard,
                # surviving ink is.
                gedeckt = any(ueberlappt(r, box) for r in redact)
                zweifel = any(ueberlappt(r, box) for r in review)
            else:
                gedeckt = any(deckt_teil(r, box) for r in redact)
                zweifel = any(deckt_teil(r, box) for r in review)
            rest = sum(
                ueberlebende_ink(source, written,
                                 {"x": box[0], "y": box[2], "w": box[1] - box[0], "h": box[3] - box[2]})
                for t in treffer
            )
        else:
            normen = set(item_wort_normen(eintrag))
            # A token that is a MERGE of the item's words carries them all: the
            # recogniser merged two groups ("8765 4321" was read as "87654321").
            trager = {
                form
                for formen in traeger_der_woerter(normen, [norm(t["text"]) for t in tokens]).values()
                for form in formen
            }
            treffer = [t for t in tokens if norm(t["text"]) in trager]
            if not treffer:
                ergebnis.append({"text": text, "zustand": UNLESBAR})
                continue
            gelesen = [norm(t["text"]) for t in tokens]
            fehlend = unerfasste_woerter(item_wort_normen(eintrag), gelesen)
            if fehlend:
                # A word of the item the front-end did not read: the item is only
                # partly removed, and an item the gate cannot prove is never
                # counted as clean.
                ergebnis.append({"text": text, "zustand": UNLESBAR,
                                 "gelesen": [t["text"] for t in treffer],
                                 "nicht_gelesen": fehlend})
                continue
            gedeckt = all(any(deckt(r, t) for r in redact) for t in treffer)
            zweifel = all(any(deckt(r, t) for r in review) for t in treffer)
            rest = sum(ueberlebende_ink(source, written, t) for t in treffer)
        if gedeckt and not rest:
            zustand = ENTFERNT
        elif not gedeckt and zweifel and not rest:
            zustand = ZWEIFEL
        else:
            zustand = LECK
        ergebnis.append({"text": text, "zustand": zustand, "rest": rest})
    return ergebnis


def fehlalarme(bleibt_lesbar: list[dict], tokens: list[dict], regionen: list[dict]) -> list[str]:
    """Redactions that cover a string the corpus says has to stay readable."""
    treffer: list[str] = []
    for eintrag in bleibt_lesbar:
        teil = eintrag.get("teil")
        if teil:
            box = [int(wert) for wert in teil]
            for r in regionen:
                if r.get("action") in ("REDACT", "REVIEW") and deckt_teil(r, box):
                    treffer.append(f"{r.get('text')!r} deckt {eintrag['text']!r}")
            continue
        ziel = norm(eintrag["text"])
        for t in tokens:
            gefunden = norm(t["text"])
            if gefunden != ziel and not (len(ziel) >= 6 and ziel in gefunden):
                continue
            for r in regionen:
                if r.get("action") in ("REDACT", "REVIEW") and deckt(r, t):
                    treffer.append(f"{r.get('text')!r} deckt {eintrag['text']!r}")
    return treffer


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
        raise SystemExit(f"{args.exe} not found - build it with `python build_native.py` first.")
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
        if name not in SZENEN:
            raise SystemExit(f"unbekannte Szene: {name}")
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
