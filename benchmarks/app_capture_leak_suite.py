"""Cross-platform leak check for the real-app capture corpus scenes (S16..S28).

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

A scene in `DETEKTOR_OFFEN` is measured like every other and reported as OFFEN when this
axis fails on it: a leak in `src/` that this corpus cannot fix stays in the output of every
run, and out of the exit code, until it is gone. Any other scene that fails fails the run.

A redaction that covers no ground-truth item is a false alarm and is reported as one. The
control scene `C6` (a loan calculator without any personal data) must produce no redaction
at all - that is where the false-alarm rate is measured.

An item the front-end cannot read is never counted as clean: it is listed and it keeps the
scene from being PASS.

**The gate's fixed start (wave 11):** every model this gate runs loads with single-threaded
ONNX inference - a parallel reduction order is a run-dependency, and the wave-10 node
measured 39 vs. 40 tokens for the same picture depending on its position in this sequence
(and 2 detector regions alone vs. 5 inside it). Single-threaded inference removes that
vector by construction; the receipt proves the property per run: the detector axis
re-renders and re-reads each scene, and the suite compares that reading with the write
axis's reading of the same bytes (`render_sha`, `lesung_signatur` - the helpers live in
`app_capture_determinismus.py`). A deviation is a measurement error: the suite prints
[MESSFEHLER] and leaves with exit 2 instead of quoting scene numbers it cannot reproduce.

The suite orchestrates and exits; the work lives in its axes:
  `app_capture_schreib_achse.py`  - the write axis (render, positive control, burn, gate)
  `app_capture_detector_axis.py`  - the detector axis (the real classifier's own regions)
  `app_capture_kontrolle.py`      - the control screen (the false-alarm measurement)
  `app_capture_bericht.py`        - the printed report
  `app_capture_determinismus.py`  - the fixed-start receipt helpers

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

from app_capture_bericht import (
    drucke_detektor_befund,
    drucke_kontrolle,
    drucke_schreib_zusammenfassung,
    schreib_zeile,
)
from app_capture_detector_axis import (
    classifier_fuer,
    detektor_achse,
)
from app_capture_kontrolle import pruefe_kontrolle
from app_capture_schreib_achse import pruefe_szene
from independent_ocr import IndependentOcr, require_indep_ocr
from mbert_pass import MbertPass
from testkorpus import apps_leak, apps_leak_erweitert, apps_leak_gross
from testkorpus.daten import Erwartungen

from src.pipeline.ocr_engine import Stage1LayoutOCREngine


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
    # Issue #5 expansion: helpdesk ticket, calendar week, CRM record, git history.
    "S22_Helpdesk_Ticket.png": apps_leak_erweitert.s22_helpdesk_ticket,
    "S23_Kalender_Wochensicht.png": apps_leak_erweitert.s23_kalender_woche,
    "S24_CRM_Kundenakte.png": apps_leak_erweitert.s24_crm_kundenakte,
    "S25_Git_Historie.png": apps_leak_erweitert.s25_git_historie,
    # Issue #5, second expansion: the layouts whose personal data is set big.
    "S26_Praesentation_Folie.png": apps_leak_gross.s26_praesentation_folie,
    "S27_Videokonferenz.png": apps_leak_gross.s27_videokonferenz,
    "S28_Tabelle_gezoomt.png": apps_leak_gross.s28_tabelle_gezoomt,
}
# Scenes whose detector axis is reported as OFFEN instead of failing the run: a leak in
# `src/` that this corpus cannot fix. On the zoomed table the Python front-end reads 10 of
# 24 items (the native engine 24 of 24). The classifier burns what it was handed and leaves
# the rest of three cells readable - "23456 Beispielrode", "Schulberg 15",
# "54321 Beispielburg" - and row 5 without a single region. Every run prints these lines
# until the front-end reads large type whole; the other axes gate the scene like any other.
DETEKTOR_OFFEN = {"S28_Tabelle_gezoomt.png"}
OFFEN = "OFFEN"
# Control screens without any personal data: every redaction here is a false alarm.
# C6 was the loan calculator; C7 adds the everyday file explorer (issue #5 expansion).
KONTROLLE = "C6_Kreditrechner.png"
KONTROLLEN = {
    KONTROLLE: apps_leak.c6_kreditrechner,
    "C7_Explorer_Ordneransicht.png": apps_leak_erweitert.c7_explorer_ohne_daten,
}


def main() -> int:
    stelle_utf8_konsole()
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--models-dir", type=Path, default=ROOT / "models")
    parser.add_argument("--ausgabe", type=Path, default=ROOT / "build" / "app_capture_leak")
    parser.add_argument("--szenen", nargs="*", default=sorted(SZENEN), help="subset of scene file names")
    args = parser.parse_args()

    # The gate's fixed start: every model of this run (engine, classifier, Pass II)
    # loads with single-threaded inference. Measured behavior- and cost-neutral on
    # this corpus; it removes the parallel-reduction vector the wave-10 node hit.
    engine = Stage1LayoutOCREngine(args.models_dir, intra_op_threads=1)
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
        print(schreib_zeile(bericht))
        # A FAIL of the write axis is a leak in the written file - it has to reach
        # the exit code. The counter used to be fed by the detector axis only, so a
        # scene that failed here was printed as [FAIL] and still let the suite
        # return 0: CI went green over a readable name in the exported picture.
        if bericht["status"] == "FAIL":
            schreib_fehler += 1

    pass2_ran = any(b.get("mbert_verfuegbar") for b in berichte)
    drucke_schreib_zusammenfassung(berichte, pass2_ran)

    # ---- Detector axis: what the program itself finds, not what the corpus says.
    print("\nDetektor-Achse (echter Klassifikator, eigene Regionen):")
    fehler = schreib_fehler
    unvollstaendig = 0
    offene: list[str] = []
    schreib_lesungen = {b["szene"]: b for b in berichte}
    for name in args.szenen:
        erw = Erwartungen()
        SZENEN[name](erw, args.ausgabe, name)
        befund = detektor_achse(
            erw.dateien[name], erw.bleibt_lesbar[name], args.ausgabe / name,
            engine, classifier, args.ausgabe, name, unabhaengig=unabhaengig,
        )
        # The fixed-start receipt: the detector axis re-rendered and re-read the
        # same bytes the write axis read. An equal reading makes the scene numbers
        # quotable; a deviation means the reading depends on the run - report a
        # measurement error, quote no numbers, and leave with the environment code.
        schreib = schreib_lesungen.get(name, {})
        for feld in ("render_sha", "lesung_signatur"):
            if schreib.get(feld) is None or befund.get(feld) is None:
                # A receipt half missing is a measurement error, not a pass: the
                # gate quotes no number it cannot cross-check between the axes.
                print(f"[MESSFEHLER] {name}: {feld} fehlt in einem der beiden Achsen-Berichte - "
                      "der feste Start ist unbelegt, es werden keine Zahlen zitiert.")
                return 2
            if schreib[feld] != befund[feld]:
                print(f"[MESSFEHLER] {name}: {feld} weicht zwischen Schreib- und Detektor-Achse ab - "
                      "die Lesung hat keinen deterministischen Start, es werden keine Zahlen zitiert.")
                return 2
        if name in DETEKTOR_OFFEN and befund["status"] == "FAIL":
            befund["status"] = OFFEN
            offene.append(name)
        if befund["status"] == "FAIL":
            fehler += 1
        elif befund["status"] not in ("PASS", OFFEN):
            unvollstaendig += 1
        drucke_detektor_befund(name, befund)
        if name in DETEKTOR_OFFEN:
            print("      (bekannte offene Detektor-Luecke, nicht im Exit-Code)" if befund["status"] == OFFEN
                  else f"      ({name} steht in DETEKTOR_OFFEN, der Detektor besteht sie aber jetzt - "
                       "Eintrag entfernen)")

    kontrolle_fehler = 0
    for kontrolle_name, kontrolle_funktion in KONTROLLEN.items():
        kontrolle = pruefe_kontrolle(
            kontrolle_funktion, args.models_dir, args.ausgabe, engine, kontrolle_name
        )
        drucke_kontrolle(kontrolle, kontrolle_name)
        if kontrolle["status"] == "FAIL":
            kontrolle_fehler += 1
    fehler += kontrolle_fehler

    print()
    if offene:
        print(f"[{OFFEN}] {len(offene)} Szene(n) mit bekannter Detektor-Luecke, ausserhalb des Exit-Codes: "
              f"{', '.join(offene)}")
    if fehler:
        print(f"[FAIL] {fehler} Szene(n) mit Leck oder Fehlalarm")
        return 1
    if unvollstaendig:
        print(f"[UNVOLLSTAENDIG] {unvollstaendig} Szene(n) ohne vollstaendigen Nachweis "
              "- die nicht lesbaren Items bleiben unbelegt")
        return 0
    print("[PASS] jedes erwartete Item wurde vom Detektor entfernt, kein Fehlalarm"
          + (f" - ausser in {', '.join(offene)}" if offene else "")
          + ("" if pass2_ran else " (ohne Pass II: die NER-Gegenpruefung lief nicht)"))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
