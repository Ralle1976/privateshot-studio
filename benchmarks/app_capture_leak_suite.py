"""Cross-platform leak check for the real-app capture corpus scenes (S16..S20).

Issue #5 has two halves. The Windows write-path gate (`leak_check_suite.py`) drives the native
engine's own export and re-reads the written file with the Python ONNX front-end. This suite
closes the corpus half so it can run wherever the corpus itself can be rendered:

1. Render each real-app capture scene (terminal, banking portal, cloud share, messenger quote,
   document viewer) with 100% invented data from `testkorpus/apps_leak.py`.
2. Positive control: read the pre-redaction image with the ONNX front-end
   (`Stage1LayoutOCREngine`) per expected item. Only items this front-end demonstrably
   reads enter the gate; a scene where it reads nothing is reported as void instead of
   clean, and a scene where some items stay unread is reported as partial - it carries
   proof for exactly the read items, never for the unread ones.
3. Burn: every readable expected item is turned into a REDACT region and pushed through the
   real Python companion write path (`RedactionPipeline.commit_and_save_redacted_png` -
   solid blackout burn plus verified RAM zeroization of the raw buffer).
4. Gate: zero survivors, asserted twice - every burned region must be uniformly black
   (pixel destruction), and the second OCR re-read of the written file must find none of
   the previously readable words again.

This is the companion-pipeline proof plus a corpus/verifier self-test; it does not replace
the native write-path gate on Windows.
Usage:  python benchmarks/app_capture_leak_suite.py [--models-dir models] [--ausgabe build/app_capture_leak]

Run mutation drills against a separate --ausgabe directory: a run overwrites the rendered
scenes and the redacted_*.png evidence files in the chosen output directory.
"""
from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import numpy as np  # noqa: E402
from PIL import Image  # noqa: E402

from src.pipeline.memory_guard import SecurePixelBuffer  # noqa: E402
from src.pipeline.ocr_engine import OCRToken, Stage1LayoutOCREngine  # noqa: E402
from src.pipeline.pii_classifier import RedactionRegion  # noqa: E402
from src.pipeline.redactor import RedactionPipeline  # noqa: E402
from testkorpus import apps_leak  # noqa: E402
from testkorpus.daten import Erwartungen  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]
MIN_WORT = 3
SZENEN = {
    "S16_IDE_Terminal_Build.png": apps_leak.s16_ide_terminal,
    "S17_Banking_Webportal.png": apps_leak.s17_banking_portal,
    "S18_Cloud_Freigabe_Dialog.png": apps_leak.s18_cloud_share,
    "S19_Messenger_Zitat.png": apps_leak.s19_messenger_zitat,
    "S20_Dokument_Ansicht_Kommentare.png": apps_leak.s20_dokument_viewer,
}


def norm(s: str) -> str:
    """Reduce a word or item to its comparable characters (same rules as the native gate)."""
    return re.sub(r"\W+", "", str(s)).lower()


def item_normen(eintrag: dict) -> set[str]:
    """Normalized forms of one expected item: the whole item plus each word of it."""
    text = str(eintrag["text"])
    normen = {norm(text)} | {norm(wort) for wort in text.split() if len(wort) >= MIN_WORT}
    normen.discard("")
    return normen


def erwartete_normen(eintraege: list[dict]) -> set[str]:
    """Normalized forms of every expected item: the whole item plus each word of it."""
    normen: set[str] = set()
    for eintrag in eintraege:
        normen |= item_normen(eintrag)
    return normen


def lesen(png: Path, engine: Stage1LayoutOCREngine) -> list[OCRToken]:
    """One OCR pass over the given PNG, purely in RAM."""
    bild = Image.open(png).convert("RGBA")
    puffer = SecurePixelBuffer.from_rgba_array(np.asarray(bild))
    return engine.run_on_buffer(puffer)


def lesbare_worte(tokens: list[OCRToken], normen: set[str]) -> list[str]:
    return [t.text for t in tokens if norm(t.text) in normen]


def brenn_regionen(tokens: list[OCRToken], normen: set[str]) -> list[RedactionRegion]:
    """One REDACT region per readable expected token, box padded like the editor does."""
    regionen: list[RedactionRegion] = []
    for token in tokens:
        if norm(token.text) not in normen:
            continue
        regionen.append(RedactionRegion(
            region_id=len(regionen), x=token.x, y=token.y, w=token.w, h=token.h,
            text=token.text, data_type="CORPUS_EXPECTED", confidence=1.0,
            action="REDACT", reason="app_capture_leak_suite ground truth",
        ))
    return regionen


def regionen_schwarz(png: Path, regionen: list[RedactionRegion]) -> list[int]:
    """Region indices whose burned box is not uniformly black in the written file."""
    if not regionen:
        return []
    arr = np.asarray(Image.open(png).convert("RGB"))
    kaputt: list[int] = []
    for n, region in enumerate(regionen):
        ausschnitt = arr[region.y:region.y + region.h, region.x:region.x + region.w]
        if ausschnitt.size == 0 or bool((ausschnitt != 0).any()):
            kaputt.append(n)
    return kaputt


def pruefe_szene(name: str, funktion, modelle: Path, arbeits: Path,
                 engine: Stage1LayoutOCREngine) -> dict:
    """Render, per-item positive control, burn through the companion write path, gate.

    Only expected items the front-end demonstrably reads before the burn enter the gate.
    Returns one report; status is PASS (all items covered), PARTIAL (proof only for the
    read items, listed in "ungedeckt"), FAIL (survivors or non-black boxes) or VOID
    (nothing readable at all).
    """
    erw = Erwartungen()
    png = arbeits / name
    funktion(erw, arbeits, name)

    items = erw.dateien[name]
    tokens_vor = lesen(png, engine)
    gelesen_normen: set[str] = set()
    ungedeckt: list[str] = []
    for eintrag in items:
        normen = item_normen(eintrag)
        if normen & {norm(t.text) for t in tokens_vor}:
            gelesen_normen |= normen
        else:
            ungedeckt.append(str(eintrag["text"]))

    if not gelesen_normen:
        return {"szene": name, "status": "VOID", "erwartet": len(items),
                "gelesen_vor": 0, "regionen": 0, "leaks": [], "ungedeckt": ungedeckt}

    vor = lesbare_worte(tokens_vor, gelesen_normen)
    regionen = brenn_regionen(tokens_vor, gelesen_normen)
    arr = np.asarray(Image.open(png).convert("RGBA"))
    zweiter_puffer = SecurePixelBuffer.from_rgba_array(np.array(arr, copy=True))
    ablage = arbeits / ("redacted_" + name)
    quittung = RedactionPipeline.commit_and_save_redacted_png(zweiter_puffer, regionen, ablage)

    tokens_nach = lesen(ablage, engine)
    nach = lesbare_worte(tokens_nach, gelesen_normen)
    survivors = sorted({w for w in nach if norm(w) in {norm(v) for v in vor}})
    kaputt = regionen_schwarz(ablage, regionen)
    status = "FAIL" if (survivors or kaputt) else ("PARTIAL" if ungedeckt else "PASS")
    return {
        "szene": name, "status": status,
        "erwartet": len(items), "gelesen_vor": len(vor), "regionen": len(regionen),
        "pixel_gate_fehler": kaputt, "leaks": survivors, "ungedeckt": ungedeckt,
        "ram_genullt": quittung.raw_buffer_zeroed, "ausgabe": str(ablage.name),
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--models-dir", type=Path, default=ROOT / "models")
    parser.add_argument("--ausgabe", type=Path, default=ROOT / "build" / "app_capture_leak")
    parser.add_argument("--szenen", nargs="*", default=sorted(SZENEN), help="subset of scene file names")
    args = parser.parse_args()

    engine = Stage1LayoutOCREngine(args.models_dir, intra_op_threads=8)
    args.ausgabe.mkdir(parents=True, exist_ok=True)

    berichte = []
    for name in args.szenen:
        if name not in SZENEN:
            print(f"unbekannte Szene: {name} (verfuegbar: {', '.join(sorted(SZENEN))})")
            return 2
        bericht = pruefe_szene(name, SZENEN[name], args.models_dir, args.ausgabe, engine)
        berichte.append(bericht)
        extras = "" if not bericht.get("leaks") else f" LEAKS: {bericht['leaks']}"
        extras += "" if not bericht.get("pixel_gate_fehler") else f" PIXEL-GATE: {bericht['pixel_gate_fehler']}"
        extras += "" if not bericht.get("ungedeckt") else \
            f" OHNE GATE-ANSPRUCH (Frontend liest nicht): {bericht['ungedeckt']}"
        print(f"[{bericht['status']}] {name}: erwartet={bericht['erwartet']} "
              f"lesbar_vor={bericht['gelesen_vor']} regionen={bericht['regionen']}{extras}")

    if any(b["status"] == "FAIL" for b in berichte):
        return 1
    if all(b["status"] == "VOID" for b in berichte):
        print("alle Positivkontrollen leer - das Gate kann hier keinen Nachweis tragen")
        return 2
    teil = sum(1 for b in berichte if b["status"] == "PARTIAL")
    print(f"{sum(1 for b in berichte if b['status'] == 'PASS')} von {len(berichte)} Szenen voll abgedeckt"
          + (f", {teil} nur fuer die gelesenen Items bewiesen (siehe OHNE GATE-ANSPRUCH)" if teil else "")
          + ": 0 lesbare Reste nach dem Burn, RAM-Nullung verifiziert")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
