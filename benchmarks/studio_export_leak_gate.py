"""The Studio-export leak gate: zero readable tokens inside burned boxes, read by a second OCR.

The product exports through `privateshot::v3::RenderFinalStudioExport`: every REDACT
region becomes one effect box - black, pixelated, blurred or filled - and the file
is written without a second look at the ink. This gate takes that export the way
the product makes it (`bench_eval.exe`, mode `export`) and asks two recognisers
that share nothing what is still readable inside the boxes:

  the front-end    the ONNX reading of the product (`Stage1LayoutOCREngine`)
  the independent  RapidOCR, a different model family (`independent_ocr.py`)

per style (BLACKOUT, PIXELATE, BLUR, smartfill), at two sizes: the whole file, and
every box magnified three times - the view of a user who zooms into the export. A
blur box once more over the same crop with its grey range stretched: a blur does
not delete ink, it spreads it. This reading found the 44 px name of the slide in a
box of the fixed radius, where both readers saw nothing at 1x and 3x. The radius
follows the height of the box since wave 20; this reading is what holds it there.
The manual boxes are drawn where the two readings put the items: the front-end tokenises
large type into pieces, RapidOCR reads the line whole, and both readings go in. The jobs
are built in `studio_export_jobs.py`, the readings in `studio_export_lese_probe.py`,
the printed report in `studio_export_bericht.py`.

A verdict stands on three legs:

  pixels    the export is the source with its boxes burned and nothing else: no
            pixel outside the reported boxes differs, and what a box still owns is
            flat - a BLACKOUT box opaque black, a smartfill box one colour, every
            block of a PIXELATE box one colour (`studio_export_pixel.py`). "Still
            owns", because the export burns its boxes one after another and a later
            box that overlaps an earlier one paints its own flat fill into it. A
            flat box has no ink to read - that proof beats every reading, so the
            magnified reading runs over the pixelated and blurred boxes alone.
  reading   no expected item survives strictly (a line inside a box over the
            item's control line) or smudged (a piece of an expected form) - at
            1x, at 3x, and in the stretched crop of a blur box (`gestreckt`).
  control   the same source exported without a single region is the source, byte
            for byte, and reads like it. A chain that reads nothing from an
            unburned export measures nothing: a scene where no reader reads any
            item is VOID.

What is not this gate's claim: a box nobody drew. The detected job burns what a
correct detector reads, the manual jobs what the two recognisers locate. An item
none of them locates stays readable, is listed under `ohne_kasten` and keeps the
scene from PASS: the recall gap of a detector is not this gate's leak, but an
unproven item is never a clean one. The same holds where another line carries the
item and draws the box - the surname inside its mailbox - and no reading says
where its own line lies (`indirekt_geortet`), or where both misread that line and
it lies beside every box (`daneben`). (Both Python recognisers read the sharp s
of a 26 px street as a capital B, "BergstraBe 41"; the gate counts that printed
form as the street, or two streets of the zoomed table have no box.) The detected
export names what a reader still reads of such an item outside every box.

Two things are reported and never turn the verdict:

  native verify   `VerifyBurnedBoxes` judges every box over the pixels it still owns: the
                  export burns its boxes in order, and where a later one covers an earlier
                  one the covered pixels are the later box's to answer for. It refuses a
                  box whose own pixels fail their property and blur boxes over the
                  product's contrast limit. `owned` is the share of a box that is still
                  its own.
  blur amplitude  how much of the grey range of its source a blur box still
                  carries. A number without a threshold: the same share is
                  nothing to read in one scene and a readable name in another.
                  What a blur box leaves readable is judged by the stretched
                  reading; what that reads not is not proven unreadable to an
                  eye, and the limit of the eye is not this gate's to set.

Status per scene: FAIL (a survivor inside a box, a broken pixel invariant), VOID,
UNVOLLSTAENDIG (no independent reader; an item without a box, located only through
another line, or with a line like it outside every manual box; a box the
independent reader could not read in the source), PASS. Exit: 0 for PASS and
UNVOLLSTAENDIG, 1 for FAIL, 2 for a measurement error (stale or absent binary, a
job that wrote no file, a mute control, a VOID scene: nothing was measured there).

Usage:  python benchmarks/studio_export_leak_gate.py [--models-dir models]
        [--ausgabe build/studio_export_leak] [--json <file>] [--szenen ...]
"""
from __future__ import annotations

import argparse
import json
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import numpy as np
from app_capture_leak_suite import SZENEN, stelle_utf8_konsole
from app_capture_schreib_achse import lesen
from app_capture_unabhaengig import Kasten
from binary_freshness import BENCH_EXE, ROOT
from binary_spawn import ende_mit_messfehler, starte, verlange_frisch
from independent_ocr import IndependentOcr, require_indep_ocr
from PIL import Image
from studio_export_bericht import drucke_szene
from studio_export_jobs import STILE, Auftrag, erkannt_auftrag, manuell_auftraege, negativ_auftrag, schreibe, ungedeckt
from studio_export_lese_probe import (
    Leser,
    ausschnitt,
    ausserhalb,
    frontend_leser,
    kasten_befund,
    unabhaengig_leser,
)
from studio_export_pixel import einfarbig, pixel_fehler, rest_amplitude
from testkorpus.daten import Erwartungen

from src.pipeline.ocr_engine import Stage1LayoutOCREngine


def geschrieben(ausgabe: Path) -> tuple[np.ndarray, dict]:
    """The written export and its native report; a job that wrote neither measured nothing."""
    if not (ausgabe.is_file() and Path(f"{ausgabe}.json").is_file()):
        ende_mit_messfehler(f"[MESSFEHLER] Studio-Export {ausgabe.name}: keine PNG und JSON geschrieben - "
                            "ein still uebersprungener Job hat nichts gemessen.")
    with Image.open(ausgabe) as bild:
        pixel = np.asarray(bild.convert("RGBA"))
    return pixel, json.loads(Path(f"{ausgabe}.json").read_text(encoding="utf-8"))


def lese_export(auftrag: Auftrag, png: Path, quelle: np.ndarray, arbeits: Path, items: list[dict],
                ungeortet: list[dict], leser: dict[str, Leser], vor: dict[str, list], quelle_cache: dict) -> dict:
    """One export: its pixel invariants, and what each reader still reads inside its boxes."""
    ausgabe = arbeits / f"{auftrag.name}.png"
    bild, bericht = geschrieben(ausgabe)
    boxen: list[Kasten] = [(b["x"], b["y"], b["x"] + b["w"], b["y"] + b["h"]) for b in bericht["boxes"]]
    ohne_ink = einfarbig(bild, boxen)
    befund: dict = {
        "job": auftrag.name, "achse": auftrag.achse, "stil": auftrag.stil, "boxen": len(boxen),
        "pixel": pixel_fehler(quelle, bild, bericht, auftrag.stil),
        "native_verify": [bool(b.get("verify")) for b in bericht["boxes"]],
        "native_warum": sorted({str(b["why"]) for b in bericht["boxes"] if not b.get("verify")}),
        "leser": {}, "ohne_kasten_gelesen": [],
        "restamplitude": [a for a in (rest_amplitude(quelle, bild, kasten) for kasten in boxen) if a is not None]
        if auftrag.stil == "BLUR" else [],
    }
    for leser_name, leser_f in leser.items():
        nach = leser_f(ausgabe)
        if auftrag.achse == "erkannt":
            # What the product's own detection left of an item no reading located at its own line.
            befund["ohne_kasten_gelesen"] += [
                (leser_name, text, zeile) for text, zeile in ausserhalb(ungeortet, nach, boxen)]
        ganz = kasten_befund(items, vor[leser_name], nach, boxen)
        gelesen, ueberlebt, verschmiert = set(ganz["gelesen"]), set(ganz["ueberlebt"]), set(ganz["verschmiert"])
        gestreckt: set[str] = set()
        stuecke = 0
        for i, kasten in enumerate(boxen):
            if i in ohne_ink:
                continue
            schluessel = (leser_name, kasten)
            if schluessel not in quelle_cache:
                quelle_cache[schluessel] = ausschnitt(png, kasten, leser_f)
            stueck = kasten_befund(items, quelle_cache[schluessel], ausschnitt(ausgabe, kasten, leser_f), [kasten])
            gelesen |= set(stueck["gelesen"])
            ueberlebt |= set(stueck["ueberlebt"])
            verschmiert |= set(stueck["verschmiert"])
            if auftrag.stil == "BLUR":
                # A blur spreads ink instead of deleting it: once more over the stretched crop.
                schluessel = (leser_name, kasten, "gestreckt")
                if schluessel not in quelle_cache:
                    quelle_cache[schluessel] = ausschnitt(png, kasten, leser_f, gestreckt=True)
                stueck = kasten_befund(items, quelle_cache[schluessel],
                                       ausschnitt(ausgabe, kasten, leser_f, gestreckt=True), [kasten])
                gestreckt |= set(stueck["ueberlebt"]) | set(stueck["verschmiert"])
            stuecke += 1
        befund["leser"][leser_name] = {"gelesen": sorted(gelesen), "ueberlebt": sorted(ueberlebt),
                                       "verschmiert": sorted(verschmiert), "ausschnitte": stuecke,
                                       "gestreckt": sorted(gestreckt - ueberlebt - verschmiert)}
    return befund


def pruefe_szene(name: str, funktion, arbeits: Path, engine: Stage1LayoutOCREngine,
                 unabhaengig: IndependentOcr | None = None, stile=STILE) -> dict:
    """Render, export every job through the native Studio export, judge what the boxes still say."""
    beginn = time.perf_counter()
    erw = Erwartungen()
    png = arbeits / name
    funktion(erw, arbeits, name)
    items = erw.dateien[name]
    tokens_vor = lesen(png, engine)
    with Image.open(png) as quelle_datei:
        quelle = np.asarray(quelle_datei.convert("RGBA"))
    leser: dict[str, Leser] = {"frontend": frontend_leser(engine)}
    indep_verfuegbar = bool(unabhaengig is not None and unabhaengig.verfuegbar)
    if indep_verfuegbar:
        leser["indep"] = unabhaengig_leser(unabhaengig)
    vor = {leser_name: leser_f(png) for leser_name, leser_f in leser.items()}

    # The manual boxes are drawn where the two readings put the items, each where the
    # other is blind; the detected boxes come from the front-end alone, as in the product.
    lesungen = list(vor.values())
    negativ = negativ_auftrag()
    auftraege = [*manuell_auftraege(lesungen, items, stile), erkannt_auftrag(tokens_vor, items), negativ]
    starte(BENCH_EXE, schreibe(arbeits, png, auftraege), timeout=900, bei_fehler="Studio-Export")

    # The control of the whole chain: the export that burned nothing.
    bild_rechteck: list[Kasten] = [(0, 0, quelle.shape[1], quelle.shape[0])]
    bild, bericht = geschrieben(arbeits / f"{negativ.name}.png")
    kontrolle_pixel = pixel_fehler(quelle, bild, bericht, negativ.stil)
    kontrolle = {leser_name: kasten_befund(items, vor[leser_name], leser_f(arbeits / f"{negativ.name}.png"), bild_rechteck)
                 for leser_name, leser_f in leser.items()}
    if not kontrolle_pixel and any(b["gelesen"] and not b["ueberlebt"] for b in kontrolle.values()):
        ende_mit_messfehler(f"[MESSFEHLER] {name}: ein Export ohne eine einzige Region ist fuer einen Leser "
                            "unlesbar, der die Items im Original liest - diese Kette misst nichts.")

    # The source crops of the magnified reading are read once: the four styles share their boxes.
    ohne_kasten, indirekt, daneben = ungedeckt(vor, items, auftraege)
    stueck_quelle: dict = {}
    exporte = [lese_export(a, png, quelle, arbeits, items, ohne_kasten + indirekt, leser, vor, stueck_quelle)
               for a in auftraege if a.achse != "negativ"]
    ohnekasten = sorted({str(eintrag["text"]) for eintrag in ohne_kasten})
    nur_indirekt = sorted({str(eintrag["text"]) for eintrag in indirekt})
    von_indep = {text for e in exporte for text in e["leser"].get("indep", {}).get("gelesen", [])}
    ungelesen = sorted({str(eintrag["text"]) for eintrag in items} - set(ohnekasten) - von_indep)
    lecks = {(e["job"], name, zeile) for e in exporte for name, b in e["leser"].items()
             for art in ("ueberlebt", "verschmiert", "gestreckt") for zeile in b[art]}
    pixel_kaputt = [e["job"] for e in exporte if e["pixel"]] + (["negativ"] if kontrolle_pixel else [])
    if lecks or pixel_kaputt:
        status = "FAIL"
    elif not any(b["gelesen"] for b in kontrolle.values()):
        status = "VOID"
    elif not indep_verfuegbar or ungelesen or ohnekasten or nur_indirekt or daneben:
        status = "UNVOLLSTAENDIG"
    else:
        status = "PASS"
    return {"szene": name, "status": status, "items": len(items), "ohne_kasten": ohnekasten,
            "indirekt_geortet": nur_indirekt, "daneben": daneben,
            "exporte": exporte, "negativ": kontrolle, "negativ_pixel": kontrolle_pixel,
            "ungelesen": ungelesen, "indep_verfuegbar": indep_verfuegbar,
            "dauer_s": round(time.perf_counter() - beginn, 1)}


def main() -> int:
    stelle_utf8_konsole()
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--models-dir", type=Path, default=ROOT / "models")
    parser.add_argument("--ausgabe", type=Path, default=ROOT / "build" / "studio_export_leak")
    parser.add_argument("--json", type=Path, help="write the reports of all scenes to this file")
    parser.add_argument("--szenen", nargs="*", default=sorted(SZENEN), help="subset of scene file names")
    args = parser.parse_args()

    # Judged before a scene is rendered: a stale or absent binary must not cost
    # the render first and say so afterwards (`binary_spawn`'s rule).
    verlange_frisch(BENCH_EXE)
    engine = Stage1LayoutOCREngine(args.models_dir, intra_op_threads=1)
    unabhaengig = IndependentOcr()
    if not unabhaengig.verfuegbar and require_indep_ocr():
        print("[FAIL] PRIVATESHOT_REQUIRE_INDEP_OCR=1, aber der leseunabhaengige Leser "
              "(rapidocr-onnxruntime) ist nicht verfuegbar - Umgebungsfehler, keine Gate-Schwaechung.")
        return 2
    if not unabhaengig.verfuegbar:
        print("[NOTE] IndependentOcr nicht verfuegbar (rapidocr-onnxruntime fehlt) - jede Szene bleibt "
              "UNVOLLSTAENDIG: ohne den zweiten Leser ist kein Kasten voll belegt.")
    args.ausgabe.mkdir(parents=True, exist_ok=True)

    berichte = []
    for name in args.szenen:
        if name not in SZENEN:
            print(f"unbekannte Szene: {name} (verfuegbar: {', '.join(sorted(SZENEN))})")
            return 2
        bericht = pruefe_szene(name, SZENEN[name], args.ausgabe, engine, unabhaengig)
        berichte.append(bericht)
        drucke_szene(bericht)
    if args.json:
        args.json.parent.mkdir(parents=True, exist_ok=True)
        args.json.write_text(json.dumps(berichte, ensure_ascii=False, indent=1), encoding="utf-8")

    fehler = sum(1 for b in berichte if b["status"] == "FAIL")
    leer = sum(1 for b in berichte if b["status"] == "VOID")
    unvollstaendig = sum(1 for b in berichte if b["status"] == "UNVOLLSTAENDIG")
    print()
    if fehler:
        print(f"[FAIL] {fehler} Szene(n): ein Item ist innerhalb einer gebrannten Box noch lesbar, "
              "oder ein Export ist kein getreues Abbild seiner Quelle")
        return 1
    if leer:
        print(f"[VOID] {leer} Szene(n) ohne eine Lesung der Kontrolle - ueber diese Szenen ist nichts belegt, "
              "auch kein Leck")
        return 2
    if unvollstaendig:
        print(f"[UNVOLLSTAENDIG] {unvollstaendig} Szene(n) nicht fuer jedes Item belegt - kein zweiter Leser "
              "auf einem Kasten, kein Kasten fuer ein Item oder nur ueber eine andere Zeile, eine Item-Zeile "
              "daneben; 0 lesbare Reste in gelesenen Kasten")
        return 0
    print("[PASS] in keiner gebrannten Box ist ein Item lesbar, in keinem Stil, fuer keinen der beiden Leser, "
          "eine Blur-Box auch nicht mit gestreckter Grauwert-Spanne")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
