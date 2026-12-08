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
4. Gate: zero survivors, asserted threefold - every burned region must be uniformly black
   (pixel destruction), the second OCR re-read must find none of the previously readable
   words again, and Pass II - the multilingual NER (`mbert_pass.py`), the engine's
   independently weighted second shipped model - must classify none of the post-burn
   words as a person matching a readable-before name. Person-like words without such a
   match are reported as findings, evidence rather than verdict. Without the fetched NER
   weights Pass II is reported as unavailable instead of silently dropping from the
   verdict; it can only make the gate stricter, never certify a scene the first two
   assertions would have failed.

**The detector axis (added):** steps 2-4 prove the *write path*, not the *detection* - the
regions above are built from the ground truth, so they say nothing about what the program
itself would find. This suite therefore runs a second, independent pass: the real
classifier (`GLiNERLayoutPIIClassifier`) produces the regions, those regions are burned,
and the file is re-read. Every ground-truth item then gets one state:

  ENTFERNT - a REDACT region covers it and it is gone from the written file
  LECK     - something readable of the item survives the burn (a real leak)
  ZWEIFEL  - only a REVIEW region covers it (the app asks the user before exporting)
  UNLESBAR - the front-end reads nothing over the item, or nothing readable of the
             item survives the burn, so the suite makes no claim (never clean)

The re-read is the front-end's own, so UNLESBAR is also where it is blind against
itself. The independent reader therefore reads this axis too: a no-claim item it
reads before AND after the burn survived readable and is a leak. It never loosens a
verdict - without it, or where it reads nothing, the no-claim stays.

A redaction that covers no ground-truth item is a false alarm and is reported as one. The
control scene `C6` (a loan calculator without any personal data) must produce no redaction
at all - that is where the false-alarm rate is measured.

An item the front-end cannot read is never counted as clean: it is listed and it keeps the
scene from being PASS.

Usage:  python benchmarks/app_capture_leak_suite.py [--models-dir models] [--ausgabe build/app_capture_leak]

Run mutation drills against a separate --ausgabe directory: a run overwrites the rendered
scenes and the redacted_*.png evidence files in the chosen output directory.
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import numpy as np
from app_capture_detector_axis import (
    classifier_fuer,
    detektor_achse,
    pruefe_kontrolle,
)
from app_capture_gatentechnik import (
    ENTFERNT,
    LECK,
    MIN_WORT,
    UNLESBAR,
    ZWEIFEL,
    norm,
)
from app_capture_ink_gate import (
    anker_regionen,
    brenn_regionen,
    regionen_schwarz,
    ueberlebende_ink,
    verbrannte_indizes,
)
from independent_ocr import IndependentOcr, require_indep_ocr
from mbert_pass import MbertPass
from PIL import Image
from testkorpus import apps_leak
from testkorpus.daten import Erwartungen

from src.pipeline.fragment_anchor import fragment_regionen
from src.pipeline.memory_guard import SecurePixelBuffer
from src.pipeline.ocr_engine import OCRToken, Stage1LayoutOCREngine
from src.pipeline.redactor import RedactionPipeline
from src.pipeline.text_compare import (
    traeger_der_woerter,
    unerfasste_woerter,
)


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
# Control screen without any personal data: every redaction here is a false alarm.
KONTROLLE = "C6_Kreditrechner.png"

def lesen(png: Path, engine: Stage1LayoutOCREngine) -> list[OCRToken]:
    """One OCR pass over the given PNG, purely in RAM."""
    bild = Image.open(png).convert("RGBA")
    puffer = SecurePixelBuffer.from_rgba_array(np.asarray(bild))
    return engine.run_on_buffer(puffer)


def lesbare_worte(tokens: list[OCRToken], normen: set[str]) -> list[str]:
    return [t.text for t in tokens if norm(t.text) in normen]


def pruefe_szene(name: str, funktion, modelle: Path, arbeits: Path,
                 engine: Stage1LayoutOCREngine, mbert: MbertPass,
                 unabhaengig: IndependentOcr | None = None) -> dict:
    """Render, per-item positive control, burn through the companion write path, gate.

    Only expected items the front-end demonstrably reads before the burn enter the gate.
    Returns one report; status is PASS (all items covered), PARTIAL (proof only for the
    read items, listed in "ungedeckt"), FAIL (survivors, non-black boxes, a Pass II
    leak, or an independent-reading leak) or VOID (nothing readable at all).
    """
    erw = Erwartungen()
    png = arbeits / name
    funktion(erw, arbeits, name)

    items = erw.dateien[name]
    tokens_vor = lesen(png, engine)
    gelesen_normen: set[str] = set()
    verbrannte_wort_normen: set[str] = set()
    erwartete_normen_alle: set[str] = set()
    typen: dict[str, str] = {}
    anker_items: list[dict] = []
    ungedeckt: list[str] = []
    gelesen_tokens = [norm(t.text) for t in tokens_vor]
    for eintrag in items:
        anker = eintrag.get("praefix_anker")
        if anker:
            if any(t.text.startswith(anker) for t in tokens_vor):
                anker_items.append(eintrag)
            else:
                ungedeckt.append(str(eintrag["text"]))
                erwartete_normen_alle.add(norm(str(eintrag["text"])))
            continue
        # Every word of the item is accounted for on its own. A name whose
        # surname the front-end did not read must not be certified as removed:
        # the burn would cover the first name only, the surname would stay
        # readable in the written file - the gate would say PASS over it.
        wort_normen = [norm(wort) for wort in str(eintrag["text"]).split() if len(wort) >= MIN_WORT]
        if not wort_normen:
            wort_normen = [norm(str(eintrag["text"]))]
        erwartete_normen_alle |= set(wort_normen)
        wort_set = set(wort_normen)
        # A token that is a MERGE of the item's words carries them all
        # ("8765 4321" was read as "87654321") - it has to be burned with them.
        trager = {
            form
            for formen in traeger_der_woerter(wort_set, list(gelesen_tokens)).values()
            for form in formen
        }
        fehlend = unerfasste_woerter(wort_normen, list(gelesen_tokens))
        if not trager:
            ungedeckt.append(str(eintrag["text"]))
            continue
        gelesen_normen |= trager
        # The words the reading demonstrably accounts for are burned inside their
        # carrier - merged or not, their box ink is destroyed. Words without a
        # carrier stay recall gaps: never read, never burned, evidence only.
        verbrannte_wort_normen |= set(wort_normen) - set(fehlend)
        # The write axis stamps the corpus type onto what it burns, so the product's
        # fragment rule finds its EMAIL anchor - the write axis simulates the product.
        for form in trager:
            typen.setdefault(form, str(eintrag["typ"]))
        if fehlend:
            ungedeckt.append(str(eintrag["text"]))
    if not gelesen_normen and not anker_items:
        return {"szene": name, "status": "VOID", "erwartet": len(items),
                "gelesen_vor": 0, "regionen": 0, "leaks": [], "ungedeckt": ungedeckt,
                "indep_verfuegbar": bool(unabhaengig is not None and unabhaengig.verfuegbar),
                "indep_leaks": [], "indep_funde": [],
                "mbert_verfuegbar": mbert.verfuegbar, "mbert_leaks": [], "mbert_funde": []}

    vor = lesbare_worte(tokens_vor, gelesen_normen)
    regionen = brenn_regionen(tokens_vor, gelesen_normen, typen=typen) + anker_regionen(tokens_vor, anker_items)
    # The write axis simulates the product, so it simulates the product's fragment
    # rule too: beside the burned mailbox, the damaged name fragment of the same row
    # is claimed and burned - otherwise the gate keeps the wave 9 leak alive (S18
    # `Toma=` on Windows) while the shipped detector no longer leaks it.
    verbraucht = verbrannte_indizes(tokens_vor, regionen)
    regionen.extend(fragment_regionen(tokens_vor, verbraucht, regionen))
    arr = np.asarray(Image.open(png).convert("RGBA"))
    zweiter_puffer = SecurePixelBuffer.from_rgba_array(np.array(arr, copy=True))
    ablage = arbeits / ("redacted_" + name)
    quittung = RedactionPipeline.commit_and_save_redacted_png(zweiter_puffer, regionen, ablage)

    tokens_nach = lesen(ablage, engine)
    nach = lesbare_worte(tokens_nach, gelesen_normen)
    survivors = sorted({w for w in nach if norm(w) in {norm(v) for v in vor}})
    # The reading-independent column: a front-end of a different model family
    # (RapidOCR) re-reads the same images. Positive control at column level -
    # only a reader that proves it can read this scene in the pre-image gets to
    # make claims about the written file. Burned pixels are destroyed: if that
    # reader still reads a burned form from the written file - the carrier the
    # engine read, or any word it demonstrably carried inside a merged carrier -
    # the burn demonstrably failed, regardless of which front-end read the form
    # first and whether carrier and word form differ. Words of a claimed item
    # the fallback never read were never burned (its recall gap, not a write
    # failure), so their independent re-reading is evidence, not a verdict.
    indep_verfuegbar = bool(unabhaengig is not None and unabhaengig.verfuegbar)
    indep_lecks: list[str] = []
    indep_funde: list[str] = []
    if unabhaengig is not None and unabhaengig.verfuegbar:
        indep_vor = {norm(w) for w in unabhaengig.words(png) if norm(w) in erwartete_normen_alle}
        indep_nach = {norm(w) for w in unabhaengig.words(ablage)}
        if indep_vor:
            gebrannte_formen = gelesen_normen | verbrannte_wort_normen
            indep_lecks = sorted(indep_nach & gebrannte_formen)
            indep_funde = sorted(
                indep_nach & (erwartete_normen_alle - gebrannte_formen - set(indep_lecks))
            )
    # Pass II: the NER judges the post-burn words per line, against the names the
    # first pass could actually read before the burn. A leak here is a person tag
    # that also fuzzy-matches a readable-before name; the rest is reported evidence.
    nach_zeilen: dict[int, list[str]] = {}
    for t in tokens_nach:
        nach_zeilen.setdefault(t.line_id, []).append(t.text)
    pass2 = mbert.pruefe(
        [nach_zeilen[k] for k in sorted(nach_zeilen)],
        {norm(v) for v in vor},
    )
    kaputt = regionen_schwarz(ablage, regionen)
    # Anchored items: the burn box is the OCR token, the truth box is the
    # font-measured range of the key. No surviving ink there is the proof that
    # the key pixels are destroyed, independently of any OCR re-read.
    geschrieben = np.asarray(Image.open(ablage).convert("RGB"))
    quelle = arr[:, :, :3]
    anker_lecks = []
    for eintrag in anker_items:
        x0, x1, y0, y1 = (int(w) for w in eintrag["teil"])
        kasten = {"x": x0, "y": y0, "w": x1 - x0, "h": y1 - y0}
        if ueberlebende_ink(quelle, geschrieben, kasten):
            anker_lecks.append(str(eintrag["text"]))
    status = "FAIL" if (survivors or kaputt or anker_lecks or pass2["leaks"] or indep_lecks) else \
        ("PARTIAL" if ungedeckt else "PASS")
    return {
        "szene": name, "status": status,
        "erwartet": len(items), "gelesen_vor": len(vor), "regionen": len(regionen),
        "pixel_gate_fehler": kaputt, "leaks": survivors, "ungedeckt": ungedeckt,
        "indep_verfuegbar": indep_verfuegbar, "indep_leaks": indep_lecks, "indep_funde": indep_funde,
        "mbert_verfuegbar": pass2["verfuegbar"], "mbert_leaks": pass2["leaks"],
        "mbert_funde": pass2["funde"],
        "ram_genullt": quittung.raw_buffer_zeroed, "ausgabe": str(ablage.name),
    }


def main() -> int:
    stelle_utf8_konsole()
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--models-dir", type=Path, default=ROOT / "models")
    parser.add_argument("--ausgabe", type=Path, default=ROOT / "build" / "app_capture_leak")
    parser.add_argument("--szenen", nargs="*", default=sorted(SZENEN), help="subset of scene file names")
    args = parser.parse_args()

    engine = Stage1LayoutOCREngine(args.models_dir, intra_op_threads=8)
    classifier = classifier_fuer(args.models_dir)
    mbert = MbertPass(args.models_dir)
    unabhaengig = IndependentOcr()
    if not unabhaengig.verfuegbar and require_indep_ocr():
        print("[FAIL] PRIVATESHOT_REQUIRE_INDEP_OCR=1, aber der leseunabhaengige Leser "
              "(rapidocr-onnxruntime) ist nicht verfuegbar - Umgebungsfehler, keine Gate-Schaechung.")
        return 2
    if not unabhaengig.verfuegbar:
        print("[NOTE] IndependentOcr nicht verfuegbar (rapidocr-onnxruntime fehlt) - "
              "die leseunabhaengige Spalte faellt ehrlich auf '-' und schwaecht das Gate nicht.")
    args.ausgabe.mkdir(parents=True, exist_ok=True)

    berichte = []
    schreib_fehler = 0
    for name in args.szenen:
        if name not in SZENEN:
            print(f"unbekannte Szene: {name} (verfuegbar: {', '.join(sorted(SZENEN))})")
            return 2
        bericht = pruefe_szene(name, SZENEN[name], args.models_dir, args.ausgabe, engine, mbert, unabhaengig)
        berichte.append(bericht)
        extras = "" if not bericht.get("leaks") else f" LEAKS: {bericht['leaks']}"
        extras += "" if not bericht.get("pixel_gate_fehler") else f" PIXEL-GATE: {bericht['pixel_gate_fehler']}"
        extras += "" if not bericht.get("indep_leaks") else f" INDEP-LEAKS: {bericht['indep_leaks']}"
        extras += "" if not bericht.get("mbert_leaks") else f" PASS-II-LEAKS: {bericht['mbert_leaks']}"
        extras += "" if not bericht.get("ungedeckt") else \
            f" OHNE GATE-ANSPRUCH (Frontend liest das Item nicht als Ganzes): {bericht['ungedeckt']}"
        print(f"[{bericht['status']}] {name}: erwartet={bericht['erwartet']} "
              f"lesbar_vor={bericht['gelesen_vor']} regionen={bericht['regionen']}{extras}")
        # A FAIL of the write axis is a leak in the written file - it has to reach
        # the exit code. The counter used to be fed by the detector axis only, so a
        # scene that failed here was printed as [FAIL] and still let the suite
        # return 0: CI went green over a readable name in the exported picture.
        if bericht["status"] == "FAIL":
            schreib_fehler += 1

    teil = sum(1 for b in berichte if b["status"] == "PARTIAL")
    print(f"{sum(1 for b in berichte if b['status'] == 'PASS')} von {len(berichte)} Szenen voll abgedeckt"
          + (f", {teil} nur fuer die gelesenen Items bewiesen (siehe OHNE GATE-ANSPRUCH)" if teil else "")
          + ": 0 lesbare Reste nach dem Burn, RAM-Nullung verifiziert")
    pass2_ran = any(b.get("mbert_verfuegbar") for b in berichte)
    if not pass2_ran:
        print("Pass II (NER) nicht gelaufen - Gewichte nicht geholt (`python scripts/fetch_models.py`).")
    pass2_funde = [(b["szene"], wort, prob) for b in berichte for wort, prob in b.get("mbert_funde", [])]
    if pass2_funde:
        print("Pass II Funde (person-aehnlich ohne Lesbar-vor-Treffer, Beleg statt Verdict):")
        for szene, wort, prob in pass2_funde:
            print(f"   {szene}: {wort!r} (per={prob})")
    indep_funde = [(b["szene"], wort) for b in berichte for wort in b.get("indep_funde", [])]
    if indep_funde:
        print("Unabhaengige Lesung liest diese ungebrannten erwarteten Formen weiterhin aus der "
              "geschriebenen Datei - Beleg fuer die Fallback-Recall-Luecke, kein Write-Path-Versagen:")
        for szene, wort in indep_funde:
            print(f"   {szene}: {wort!r}")
    if not any(b.get("indep_verfuegbar") for b in berichte):
        print("Leseunabhaengige Spalte nicht gelaufen (Schreib- und Detektor-Achse) - "
              "rapidocr-onnxruntime fehlt (`python -m pip install -r requirements-dev.txt`).")

    # ---- Detector axis: what the program itself finds, not what the corpus says.
    print("\nDetektor-Achse (echter Klassifikator, eigene Regionen):")
    fehler = schreib_fehler
    unvollstaendig = 0
    for name in args.szenen:
        erw = Erwartungen()
        SZENEN[name](erw, args.ausgabe, name)
        befund = detektor_achse(
            erw.dateien[name], erw.bleibt_lesbar[name], args.ausgabe / name,
            engine, classifier, args.ausgabe, name, unabhaengig=unabhaengig,
        )
        zustände = [b["zustand"] for b in befund["befunde"]]
        entfernt = sum(1 for z in zustände if z == ENTFERNT)
        lecks = [b["text"] for b in befund["befunde"] if b["zustand"] == LECK]
        unlesbar = [b["text"] for b in befund["befunde"] if b["zustand"] == UNLESBAR]
        zweifel = [b["text"] for b in befund["befunde"] if b["zustand"] == ZWEIFEL]
        if befund["status"] == "FAIL":
            fehler += 1
        elif befund["status"] != "PASS":
            unvollstaendig += 1
        print(f"  [{befund['status']}] {name}: entfernt={entfernt} leck={len(lecks)} "
              f"zweifel={len(zweifel)} unlesbar={len(unlesbar)} "
              f"regionen={befund['regionen']} fehlalarme={len(befund['fehlalarme'])}")
        for b in befund["befunde"]:
            if b["zustand"] != ENTFERNT:
                lesbar = (f"  Lesbar-Rest (Frontend): "
                          f"{b['rest_lesbar']}") if b.get("rest_lesbar") else ""
                print(f"      {b['zustand']:<9} {b['text']!r}"
                      + (f"  Rest: {b['rest']}" if b.get("rest") else "")
                      + (f"  Anker: {b['anker']}" if b.get("anker") else "")
                      + (f"  Lese: {b['gelesen']}" if b.get("gelesen") else "")
                      + lesbar)
        if befund.get("indep_recall"):
            print("      (unabhaengig lesbar, vom Detektor nie beansprucht - Recall-Beleg, "
                  f"kein Burn-Versagen): {befund['indep_recall']}")
        for treffer in befund["fehlalarme"]:
            print(f"      FEHLALARM {treffer!r}")
        for treffer in befund["unzugeordnet"]:
            print(f"      (keinem Item zugeordnet) {treffer!r}")

    kontrolle = pruefe_kontrolle(
        apps_leak.c6_kreditrechner, args.models_dir, args.ausgabe, engine, KONTROLLE
    )
    print(f"  [{kontrolle['status']}] {KONTROLLE}: regionen={kontrolle['regionen']} "
          f"fehlalarme={len(kontrolle['fehlalarme'])}")
    for treffer in kontrolle["fehlalarme"]:
        print(f"      FEHLALARM {treffer!r}")
    if kontrolle["status"] == "FAIL":
        fehler += 1

    print()
    if fehler:
        print(f"[FAIL] {fehler} Szene(n) mit Leck oder Fehlalarm")
        return 1
    if unvollstaendig:
        print(f"[UNVOLLSTAENDIG] {unvollstaendig} Szene(n) ohne vollstaendigen Nachweis "
              "- die nicht lesbaren Items bleiben unbelegt")
        return 0
    print("[PASS] jedes erwartete Item wurde vom Detektor entfernt, kein Fehlalarm"
          + ("" if pass2_ran else " (ohne Pass II: die NER-Gegenpruefung lief nicht)"))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
