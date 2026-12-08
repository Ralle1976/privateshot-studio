"""Quantifies the shared blind spot between detector-side and verifier-side reading.

Wave 7 handover section 8.1 asked for one run that drives the same scene stems
through the fallback reading against the second OCR front-end and quantifies the
shared blind spot. The leak gate's second front-end (`second_ocr.py`) reads with
the same glyph recogniser weights the native engine carries as its ONNX fallback,
so a systematic reading miss is invisible to both: the detector never redacts a
name it never saw, and the verifier never sees a survivor. This suite measures
that gap on the app-capture corpus (S16..S21 plus control C6):

- The Python ONNX front-end (the fallback weights path) reads each rendered stem.
- If the shipped engine binary is available, its `--dev-diag` tokens are the native
  engine's own reading of the same stem. On Windows that reader is the
  Windows.Media.Ocr primary (an independent primary per the wave 7 handover).
- Per ground-truth item the readings are compared:
    PY-UNLESBAR         item the fallback reading cannot account for
    NATIV-UNLESBAR      item the native reading cannot account for
    GETEILT-UNLESBAR    item neither reading accounts for - the true shared blind
                        spot. Detector and verifier are blind there; a fallback-only
                        pipeline ships such an item verbatim and no OCR re-read can
                        flag it as a survivor. Needs both readers: without
                        `--exe` there is no native reading, so this column is not
                        measurable and the suite says so instead of printing the
                        fallback's own blind spot under this name.
    NUR-NATIV-UNLESBAR  item the native reading misses but the fallback reading covers.
    INDEP-UNLESBAR      item the independent front-end (RapidOCR) cannot account for -
                        the reading-side independence this wave adds to the report.
    PY+INDEP-UNLESBAR   item neither the fallback nor the independent reader accounts
                        for: no available reader sees it, so no OCR gate column can
                        flag it as a survivor. Distinct from GETEILT-UNLESBAR
                        (fallback ∩ native).
- OHNE-LESUNG-BESITZ  for every item in geteilt or py+indep, which detector owns it
                        WITHOUT reading: the shipped engine's REDACT-over-box verdict
                        with the surviving-ink proof, and the reference classifier's
                        area claim. Measured by `blindstelle_besitz.py` with the gates'
                        own verdict rules - the blind spot is explained, not left open.
- Pass II: the multilingual NER (`mbert_pass.py`) classifies the words the fallback
  reading produced, per line, against the items it could account for. A person tag
  that fuzzy-matches a covered item is classification evidence (the second model
  independently identifies the item as a person); every other person-like word is a
  finding, evidence not verdict. On the control C6 the garbled interface words
  (Rdchuld, Lau&eit) are person-like to the NER (per 0.894 and 0.769) but stay
  findings, because nothing they match was ever a name.

Exit codes follow the gate convention. 0: the report is the finding; the suite
claims nothing about readable pixels, the hard gates stay `leak_check_suite.py` and
`app_capture_leak_suite.py`. 2: a measurement that did not happen (unknown scene,
stale binary, missing binary).
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from app_capture_gatentechnik import MIN_WORT, norm
from app_capture_leak_suite import KONTROLLE, SZENEN, stelle_utf8_konsole
from app_capture_schreib_achse import lesen
from binary_freshness import messfehler
from blindstelle_besitz import (
    besitz_zusammenfassung,
    drucke_besitz,
    native_diagnose,
    ohne_lesung_besitz,
)
from independent_ocr import IndependentOcr, require_indep_ocr
from mbert_pass import MbertPass
from testkorpus import apps_leak
from testkorpus.daten import Erwartungen

from src.pipeline.ocr_engine import Stage1LayoutOCREngine
from src.pipeline.text_compare import traeger_der_woerter, unerfasste_woerter

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_EXE = ROOT / "build" / "PrivateShot.exe"
KONTROLLE_FUNKTION = apps_leak.c6_kreditrechner


def item_match(eintrag: dict, texte: list[str]) -> tuple[set[str], bool]:
    """The gate's item-to-reading match (`pruefe_szene`), as forms-plus-predicate.

    Anchor items are covered when an anchor-prefix token exists; word items are
    covered when every word has a read carrier and no word is missing. Using the
    gate's own matching rules keeps the blind-spot numbers on the same standard the
    leak gate applies - no second matching dialect. The returned forms are exactly
    what the item contributes to Pass II's known set.
    """
    anker = eintrag.get("praefix_anker")
    if anker:
        return set(), any(text.startswith(anker) for text in texte)
    wort_normen = [norm(w) for w in str(eintrag["text"]).split() if len(w) >= MIN_WORT]
    if not wort_normen:
        wort_normen = [norm(str(eintrag["text"]))]
    gelesen = [norm(t) for t in texte]
    trager = {
        form
        for formen in traeger_der_woerter(set(wort_normen), gelesen).values()
        for form in formen
    }
    fehlend = unerfasste_woerter(wort_normen, gelesen)
    return trager, bool(trager) and not fehlend


def geteilte_blindstelle(py_unlesbar: list[str], native_unlesbar: list[str] | None) -> list[str]:
    """What BOTH readers miss - the shared blind spot.

    Without a native reading there is no second reader, so the shared blind spot
    is not measurable. The fallback's own blind spot is a different, per-node
    number (12 of 34 on the Linux node that measured the 3, 10 of 34 on this
    one - not the 3 of 34 the two readers share); reporting it under this name
    would claim a measurement that was never made.
    """
    if native_unlesbar is None:
        return []
    py_set = set(py_unlesbar)
    return [t for t in native_unlesbar if t in py_set]


def blindstellen_befund(exe: Path | None, py_total: int, geteilt_total: int, erwartet_total: int) -> str:
    """The one line that says what was measured - and what was not."""
    if exe is None:
        return (
            f"[Befund] {py_total} von {erwartet_total} Items sind fuer die Fallback-Lesung "
            "unlesbar. Die GETEILTE Blindstelle ist ohne Engine-Binary nicht messbar "
            "(--exe fehlt): sie ist nur der Schnittpunkt zweier Lesungen."
        )
    if geteilt_total:
        return (
            f"[Befund] {geteilt_total} von {erwartet_total} Items in der geteilten Blindstelle - "
            "weder Fallback- noch Native-Lesung sieht sie; kein OCR-Gate kann sie verifizieren."
        )
    return (
        f"[Befund] 0 von {erwartet_total} Items in der geteilten Blindstelle - "
        "die geteilten Gewichte fuehren auf diesem Korpus zu keiner gemeinsamen Leseluecke."
    )


def szene_blindstelle(name: str, funktion, arbeits: Path, engine, mbert: MbertPass,
                      exe: Path | None, unabhaengig: IndependentOcr | None = None,
                      modelle: Path | None = None) -> dict:
    """Render one stem, read it with both readers, quantify the gap, run Pass II."""
    erw = Erwartungen()
    funktion(erw, arbeits, name)
    png = arbeits / name
    items = erw.dateien.get(name, [])

    tokens_py = lesen(png, engine)
    texte_py = [t.text for t in tokens_py]

    gelesen_normen: set[str] = set()
    py_unlesbar: list[str] = []
    for eintrag in items:
        formen, abgedeckt = item_match(eintrag, texte_py)
        if abgedeckt:
            gelesen_normen |= formen
        else:
            py_unlesbar.append(str(eintrag["text"]))
    bekannte = {norm(t.text) for t in tokens_py if norm(t.text) in gelesen_normen}

    native_unlesbar: list[str] | None = None
    geteilt_unlesbar: list[str] = []
    nur_native_unlesbar: list[str] = []
    diag: dict | None = None
    json_out: Path | None = None
    if exe:
        json_out = arbeits / f"{Path(name).stem}_dev_diag.json"
        diag = native_diagnose(exe, png, json_out)
        texte_native = [t["text"] for t in diag.get("tokens", [])]
        native_unlesbar = [str(e["text"]) for e in items if not item_match(e, texte_native)[1]]
        geteilt_unlesbar = geteilte_blindstelle(py_unlesbar, native_unlesbar)
        nur_native_unlesbar = [t for t in native_unlesbar if t not in set(py_unlesbar)]

    # Independent-reader column: items the RapidOCR front-end cannot account for,
    # plus the fallback/indep intersection - distinct from geteilt_unlesbar
    # (fallback/native), so no column name claims a measurement it never made.
    indep_unlesbar: list[str] | None = None
    beide_unlesbar: list[str] = []
    if unabhaengig is not None and unabhaengig.verfuegbar:
        texte_indep = unabhaengig.words(png)
        indep_unlesbar = [str(e["text"]) for e in items if not item_match(e, texte_indep)[1]]
        beide_unlesbar = [t for t in py_unlesbar if t in set(indep_unlesbar)]

    # Detector ownership for the items no reader sees: the blind spot stops
    # being an open line and becomes a measured claim on both detector sides.
    keine_lesung = sorted(set(geteilt_unlesbar) | set(beide_unlesbar))
    redacted = json_out.with_suffix(".redacted.png") if json_out else None
    ohne_lesung = ohne_lesung_besitz(items, keine_lesung, modelle, tokens_py, diag, png, redacted)

    zeilen: dict[int, list[str]] = {}
    for t in tokens_py:
        zeilen.setdefault(t.line_id, []).append(t.text)
    pass2 = mbert.pruefe(
        [zeilen[k] for k in sorted(zeilen)],
        bekannte,
    )

    return {
        "szene": name,
        "erwartet": len(items),
        "py_unlesbar": py_unlesbar,
        "native_unlesbar": native_unlesbar,
        "geteilt_unlesbar": geteilt_unlesbar,
        "nur_native_unlesbar": nur_native_unlesbar,
        "indep_unlesbar": indep_unlesbar,
        "beide_unlesbar": beide_unlesbar,
        "ohne_lesung": ohne_lesung,
        "pass2": pass2,
    }


def main() -> int:
    stelle_utf8_konsole()
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--models-dir", type=Path, default=ROOT / "models")
    parser.add_argument("--ausgabe", type=Path, default=ROOT / "build" / "shared_blindspot")
    parser.add_argument("--exe", type=Path, default=None,
                        help="engine binary for the native reading comparison")
    parser.add_argument("--szenen", nargs="*", default=[*sorted(SZENEN), KONTROLLE])
    args = parser.parse_args()

    funktionen = {**SZENEN, KONTROLLE: KONTROLLE_FUNKTION}
    if args.exe and not args.exe.is_file():
        # Requested and not there: the native reading did not happen, and a report
        # over the fallback alone would not say so on its own.
        print(f"[MESSFEHLER] {args.exe} nicht gefunden - die native Lesung wurde verlangt und hat "
              "nicht stattgefunden. Erst `python build_native.py`, dann wiederholen.")
        return 2
    exe = args.exe
    if exe and (zeile := messfehler(exe, ROOT)):
        print(zeile)
        return 2

    # The gate's fixed start: single-threaded inference has no parallel reduction
    # order, so the fallback's blind-spot reading cannot depend on the run's
    # sequence (the wave-10 order-dependence hit exactly this reading).
    unabhaengig = IndependentOcr()
    if not unabhaengig.verfuegbar and require_indep_ocr():
        # Refused before the models load, and on the measurement-error code: an
        # exit on its own text used to end on 1, the code of a leak.
        print("[MESSFEHLER] PRIVATESHOT_REQUIRE_INDEP_OCR=1 but rapidocr-onnxruntime is not "
              "installed - the independent front-end is required, and its column is not "
              "measurable without it.")
        return 2
    engine = Stage1LayoutOCREngine(args.models_dir, intra_op_threads=1)
    mbert = MbertPass(args.models_dir)
    if not unabhaengig.verfuegbar:
        print("[NOTE] independent front-end (RapidOCR) unavailable - indep columns degrade to '-'.")
    args.ausgabe.mkdir(parents=True, exist_ok=True)

    berichte = []
    for name in args.szenen:
        if name not in funktionen:
            print(f"unbekannte Szene: {name} (verfuegbar: {', '.join(sorted(funktionen))})")
            return 2
        bericht = szene_blindstelle(name, funktionen[name], args.ausgabe, engine, mbert, exe,
                                    unabhaengig, args.models_dir)
        berichte.append(bericht)
        py_liest = bericht["erwartet"] - len(bericht["py_unlesbar"])
        nativ_liest = "-" if bericht["native_unlesbar"] is None else bericht["erwartet"] - len(bericht["native_unlesbar"])
        geteilt = "-" if bericht["native_unlesbar"] is None else str(len(bericht["geteilt_unlesbar"]))
        print(f"[{bericht['szene']}] erwartet={bericht['erwartet']} "
              f"py-lesung={py_liest} nativ={nativ_liest} "
              f"geteilt_unlesbar={geteilt}")
        if bericht["py_unlesbar"]:
            print(f"   py-unlesbar: {bericht['py_unlesbar']}")
        if bericht["native_unlesbar"]:
            print(f"   nativ-unlesbar: {bericht['native_unlesbar']}")
        if bericht["nur_native_unlesbar"]:
            print(f"   nur-nativ-unlesbar (Fallback-Lesung liest besser): {bericht['nur_native_unlesbar']}")
        if bericht["indep_unlesbar"] is not None:
            print(f"   indep-unlesbar (RapidOCR): {bericht['indep_unlesbar']}")
        if bericht["beide_unlesbar"]:
            print(f"   py+indep-unlesbar (kein verfuegbarer Leser sieht sie mehr): {bericht['beide_unlesbar']}")
        if bericht["ohne_lesung"]:
            drucke_besitz(bericht["ohne_lesung"])
        pass2 = bericht["pass2"]
        if not pass2["verfuegbar"]:
            print("   Pass II nicht gelaufen (Gewichte fehlen)")
        for wort, treffer, prob in pass2["leaks"]:
            print(f"   pass2-person {wort!r} -> {treffer!r} (per={prob})")
        for wort, prob in pass2["funde"]:
            print(f"   pass2-fund {wort!r} (per={prob})")

    geteilt_total = sum(len(b["geteilt_unlesbar"]) for b in berichte)
    py_total = sum(len(b["py_unlesbar"]) for b in berichte)
    erwartet_total = sum(b["erwartet"] for b in berichte)
    print()
    print(blindstellen_befund(exe, py_total, geteilt_total, erwartet_total))
    zusammenfassung = besitz_zusammenfassung([b["ohne_lesung"] for b in berichte], exe, args.models_dir)
    if zusammenfassung:
        print(zusammenfassung)
    if unabhaengig.verfuegbar:
        indep_total = sum(len(b["indep_unlesbar"]) for b in berichte)
        beide_total = sum(
            len(b["beide_unlesbar"]) if b["indep_unlesbar"] is not None else 0 for b in berichte
        )
        print(
            f"[Indep] unabhaengige Lesung (RapidOCR): {indep_total} von {erwartet_total} Items unlesbar; "
            f"{beide_total} davon auch fuer die Fallback-Lesung unlesbar - keine verfuegbare Lesung sieht sie."
        )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
