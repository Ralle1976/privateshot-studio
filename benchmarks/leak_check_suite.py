"""Second-OCR and pixel-destruction leak check on the files the app actually writes.

The 30-pattern torture suite proves recall: it checks whether the engine *finds* the
PII. It never proved that the PII is *gone* from the exported file:

- `eval_and_redact()` painted the black boxes with PIL, not through the app's own
  write path, so it verified a picture of the redaction, not the redaction.
- The leak re-read then used the same `Windows.Media.Ocr` that performed the
  detection, so a word the detector had mis-segmented could not be found by the
  verifier either - the check was blind to exactly the failure it claimed to catch.

This suite closes both gaps.

**The hard gate is a pixel-destruction assertion**, not an OCR result. For every
name the engine classified as `REDACT`, the glyph strokes that were visible in the
source image must be gone from the file the app wrote. This is deterministic: it
cannot be satisfied by a weak OCR re-read, and it fails the moment the burn path
leaves a readable fragment behind. Names the engine classified as `REVIEW` are
*not* burned by design (the app asks the user to decide) and are excluded from the
gate; names the engine never found are a recall gap and are reported separately.
A `REDACT` claim wins over an overlapping `REVIEW` box: the burn decides, not the
doubt.

**The cross-engine OCR re-read is a reported number, not the gate.** The written
file is re-read with the Python ONNX front-end (see `second_ocr.py`). Where that
front-end cannot read a name even in the *pre*-redaction image, its verdict is void
rather than clean: the suite says so instead of claiming a pass it cannot support.

**Pass II is the engine's second shipped model over those words.** The multilingual
NER (`mbert_pass.py`) classifies the re-read words of the *written* file: a word is
a leak only when the NER calls it a person and it fuzzy-matches a name readable
before the burn; every other person-like word is reported as a finding, evidence
rather than verdict. Without the fetched NER weights the column reads `-` and the
suite says so - Pass II degrades the report honestly, it never weakens the pixel gate.

Usage:  python benchmarks/leak_check_suite.py [--exe <PrivateShot.exe>]
"""
from __future__ import annotations

import json
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import binary_spawn as bsp
import numpy as np
from binary_freshness import fehlt_meldung, messfehler
from independent_ocr import IndependentOcr, require_indep_ocr
from mbert_pass import MbertPass
from PIL import Image
from presentation_30_torture_suite import TortureScene, build_all_30_scenes
from second_ocr import MIN_WORD_LEN, SecondOcr, normalize

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build" / "leak_check"
DEFAULT_EXE = ROOT / "build" / "PrivateShot.exe"

# Pixels that differ from their neighbourhood by more than this are glyph strokes
# rather than background or anti-aliasing noise.
INK_DELTA = 40


def _ink_mask(crop: np.ndarray) -> np.ndarray:
    """Pixels of a crop that carry glyph strokes rather than background."""
    if crop.size == 0:
        return np.zeros((0, 0), dtype=bool)
    gray = crop.astype(np.float32).mean(axis=2)
    return np.abs(gray - np.median(gray)) > INK_DELTA


def _surviving_ink(source: np.ndarray, written: np.ndarray) -> int:
    """How many glyph strokes of the source are still visible in the written file."""
    strokes = _ink_mask(source)
    if not strokes.any():
        return 0
    if written.size == 0:
        return int(strokes.sum())
    written_gray = written.astype(np.float32).mean(axis=2)
    # A burned box is uniform, so its median is the fill colour: any stroke pixel
    # that still differs from that median carries readable detail.
    residual = strokes & (np.abs(written_gray - np.median(written_gray)) > INK_DELTA)
    return int(residual.sum())


def _redact_with_app(exe: Path, raw_png: Path, json_out: Path, redacted_png: Path) -> dict:
    """Let the shipped engine detect and burn, writing the PNG through the app's path.

    A failed run is a measurement that did not happen: it ends on exit 2, never on
    the leak's code 1 (a crash used to read exactly like a finding).
    """
    env = os.environ.copy()
    env["PRIVATESHOT_HEURISTICS_PATH"] = str(OUT / "leak_heuristics.json")
    bsp.starte(exe, "--dev-diag", raw_png, json_out, "--redact-png", redacted_png,
               env=env, bei_fehler=f"--dev-diag auf {raw_png.name}", root=ROOT)
    return json.loads(json_out.read_text(encoding="utf-8"))


def _boxes_by_action(result: dict, action: str) -> list[dict]:
    return [r for r in result.get("stage1_regions", []) if r.get("action") == action]


def _hits(boxes: list[dict], x0: int, y0: int, x1: int, y1: int) -> bool:
    """Whether a word box was claimed by the engine (word centre inside a box)."""
    cx, cy = (x0 + x1) // 2, (y0 + y1) // 2
    return any(
        r["x"] <= cx <= r["x"] + r["w"] and r["y"] <= cy <= r["y"] + r["h"]
        for r in boxes
    )


def _check_scene(scene: TortureScene, ocr: SecondOcr, exe: Path, mbert: MbertPass,
                 ocr_indep: IndependentOcr | None = None) -> dict:
    raw_png = OUT / f"{scene.code}_raw.png"
    redacted_png = OUT / f"{scene.code}_app_redacted.png"
    json_out = OUT / f"{scene.code}_dev_diag.json"
    scene.img.save(raw_png)

    result = _redact_with_app(exe, raw_png, json_out, redacted_png)
    source = np.asarray(Image.open(raw_png).convert("RGB"))
    written = np.asarray(Image.open(redacted_png).convert("RGB"))

    redact_boxes = _boxes_by_action(result, "REDACT")
    review_boxes = _boxes_by_action(result, "REVIEW")

    def _review_only(word) -> bool:
        """REVIEW-claimed without a REDACT claim: readable by design, gate-exempt."""
        box = tuple(int(v) for v in word[:4])
        return _hits(review_boxes, *box) and not _hits(redact_boxes, *box)

    burned_leaks: list[tuple[str, int]] = []
    undetected: list[str] = []
    for word in scene.words:
        if word[5] != "name":
            continue
        box = tuple(int(v) for v in word[:4])
        label = word[4]
        if _hits(redact_boxes, *box):
            # A REDACT claim decides: the region was burned, and surviving ink in
            # it is the write-path proof. An overlapping REVIEW box cannot unclaim
            # a burn - the name stays measured and stays in the OCR gate below.
            x0, y0, x1, y1 = box
            surviving = _surviving_ink(
                source[max(0, y0) : y1, max(0, x0) : x1],
                written[max(0, y0) : y1, max(0, x0) : x1],
            )
            if surviving:
                burned_leaks.append((label, surviving))
        elif _review_only(word):
            # REVIEW-only names are not burned by design (the app asks the user
            # to decide) and are excluded from the gate - the documented contract.
            continue
        else:
            undetected.append(label)

    # Names claimed ONLY by REVIEW are not burned by design (the app asks the
    # user to decide) and are excluded from the gate - the documented contract.
    # A REDACT claim wins over an overlapping REVIEW box: every burned name
    # stays in the re-read gate, the REVIEW exclusion cannot drop it.
    expected = {
        normalize(w[4])
        for w in scene.words
        if w[5] == "name" and len(normalize(w[4])) >= MIN_WORD_LEN
        and not _review_only(w)
    }
    readable_before = ocr.readable_names(raw_png, expected)
    readable_before_norm = {normalize(w) for w in readable_before}
    ocr_leaks = ocr.survivors(redacted_png, readable_before_norm)

    # The reading-independent column, same per-reader positive control as the
    # sister column above: only names this front-end demonstrably reads in the
    # pre-image can be survivors.
    indep_leaks: list[str] = []
    indep_control_ok = False
    if ocr_indep is not None and ocr_indep.verfuegbar:
        readable_before_indep = ocr_indep.readable_names(raw_png, expected)
        readable_before_indep_norm = {normalize(w) for w in readable_before_indep}
        indep_leaks = ocr_indep.survivors(redacted_png, readable_before_indep_norm)
        indep_control_ok = bool(readable_before_indep)

    # Pass II over the same written file: the NER judges the re-read words per line,
    # against the names the first pass could actually read before the burn.
    pass2 = mbert.pruefe(
        ocr.words_by_line(redacted_png),
        {normalize(w) for w in readable_before},
    )

    return {
        "burned_leaks": burned_leaks,
        "ocr_leaks": ocr_leaks,
        "ocr_control_ok": bool(readable_before),
        "indep_leaks": indep_leaks,
        "indep_control_ok": indep_control_ok,
        "undetected": undetected,
        "mbert": pass2,
    }


def _ink_control_ok(scene: TortureScene) -> bool:
    """Negative control: the ink detector must find strokes in the untouched source.

    Without this, a gate measuring "0 surviving ink" could also be a gate that never
    sees ink at all - for example if the threshold or the crop were wrong. Comparing
    the source against itself must produce surviving strokes. Scenes without a single
    name word (the pure false-alarm traps) carry nothing to check.
    """
    source = np.asarray(Image.open(OUT / f"{scene.code}_raw.png").convert("RGB"))
    checked = 0
    for word in scene.words:
        if word[5] != "name":
            continue
        x0, y0, x1, y1 = (int(v) for v in word[:4])
        crop = source[max(0, y0) : y1, max(0, x0) : x1]
        checked += 1
        if _surviving_ink(crop, crop):
            return True
    return checked == 0


def _control_scene() -> TortureScene:
    """A clean, legible scene that both OCR front-ends can read.

    The 30 torture patterns are deliberately hostile - 10 px type, JPEG artefacts,
    blur - and the second front-end cannot read names in most of them. That makes its
    verdict there void rather than clean. This scene carries large, plain text so the
    cross-engine re-read is exercised end to end: the second front-end must read the
    names before the redaction and must not read them afterwards.
    """
    scene = TortureScene("X00_CrossEngineControl", 900, 220, bg=(255, 255, 255), family="segoe", fsize=34)
    scene.put(40, 40, "Max Mustermann", "name", row_id="ctl1")
    scene.put(40, 110, "Sabine Kraemer", "name", row_id="ctl2")
    return scene


def main() -> int:
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")

    exe = Path(sys.argv[sys.argv.index("--exe") + 1]) if "--exe" in sys.argv else DEFAULT_EXE
    if not exe.is_file():
        # Exit 1 is a leak or a false alarm. Without a binary no scene ran. The
        # tree rule refuses path-free; a foreign path stays the caller's words.
        print(fehlt_meldung(exe, ROOT) or f"[MESSFEHLER] {exe.name} fehlt unter dem angegebenen Pfad.")
        return 2
    if zeile := messfehler(exe, ROOT):
        print(zeile)
        return 2

    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "leak_heuristics.json").unlink(missing_ok=True)

    unabhaengig = IndependentOcr()
    if not unabhaengig.verfuegbar and require_indep_ocr():
        # Refused before the models load, and on the measurement-error code: an
        # exit on its own text used to end on 1, the code of a leak.
        print("[MESSFEHLER] PRIVATESHOT_REQUIRE_INDEP_OCR=1 but rapidocr-onnxruntime is not installed - "
              "the independent front-end is required, and its column is not measurable without it.")
        return 2
    ocr = SecondOcr(ROOT / "models", intra_op_threads=8)
    mbert = MbertPass(ROOT / "models")
    if not unabhaengig.verfuegbar:
        print("[NOTE] independent front-end (RapidOCR) unavailable - the Indep-OCR column degrades to '-'.")
    scenes = [_control_scene(), *build_all_30_scenes()]

    burned_leaks: list[tuple[str, str, int]] = []
    ocr_leaks: list[tuple[str, str]] = []
    mbert_leaks: list[tuple[str, str, str, float]] = []
    mbert_funde: list[tuple[str, str, float]] = []
    undetected: list[tuple[str, str]] = []
    control_failed: list[str] = []
    indep_leaks: list[tuple[str, str]] = []
    scenes_with_control = 0
    scenes_with_indep_control = 0
    pass2_ran = False

    print(f"{'# Scene':<40} {'ink left':>9} {'2nd-OCR':>9} {'Pass-II':>8} {'Indep-OCR':>10}")
    print("-" * 82)
    for scene in scenes:
        outcome = _check_scene(scene, ocr, exe, mbert, unabhaengig)
        for label, strokes in outcome["burned_leaks"]:
            burned_leaks.append((scene.code, label, strokes))
        for label in outcome["ocr_leaks"]:
            ocr_leaks.append((scene.code, label))
        pass2 = outcome["mbert"]
        if pass2["verfuegbar"]:
            pass2_ran = True
            for wort, treffer, prob in pass2["leaks"]:
                mbert_leaks.append((scene.code, wort, treffer, prob))
            for wort, prob in pass2["funde"]:
                mbert_funde.append((scene.code, wort, prob))
        for label in outcome["undetected"]:
            undetected.append((scene.code, label))
        if outcome["ocr_control_ok"]:
            scenes_with_control += 1
        for wort in outcome["indep_leaks"]:
            indep_leaks.append((scene.code, wort))
        if outcome["indep_control_ok"]:
            scenes_with_indep_control += 1
        if not _ink_control_ok(scene):
            control_failed.append(scene.code)
        ocr_cell = "void" if not outcome["ocr_control_ok"] else str(len(outcome["ocr_leaks"]))
        pass2_cell = "-" if not pass2["verfuegbar"] else str(len(pass2["leaks"]))
        indep_cell = (
            "-"
            if not unabhaengig.verfuegbar
            else ("void" if not outcome["indep_control_ok"] else str(len(outcome["indep_leaks"])))
        )
        strokes_left = sum(s for _, s in outcome["burned_leaks"])
        print(f"{scene.code:<40} {strokes_left:>9} {ocr_cell:>9} {pass2_cell:>8} {indep_cell:>10}")

    print("-" * 82)
    print(f"scenes with a usable second-OCR control: {scenes_with_control}/{len(scenes)}")
    if unabhaengig.verfuegbar:
        print(f"scenes with a usable independent-reader control: {scenes_with_indep_control}/{len(scenes)}")
    if not pass2_ran:
        print("[NOTE] Pass II (NER) did not run - weights not fetched (`python scripts/fetch_models.py`).")

    if undetected:
        print(f"\nDetector recall gaps (the app never claimed these - not leaks): {len(undetected)}")
        for code, label in undetected[:20]:
            print(f"   [MISS] {code}: {label}")
    if control_failed:
        print(
            f"\n[FAIL] the ink detector found no strokes in the untouched source of "
            f"{len(control_failed)} scene(s) - the pixel gate could not have detected a leak there."
        )
    if burned_leaks:
        print("\n[FAIL] glyph strokes survived inside a region the engine marked REDACT:")
        for code, label, strokes in burned_leaks:
            print(f"   {code}: {label!r} ({strokes} px)")
    if ocr_leaks:
        print("\n[FAIL] the second OCR front-end still reads these names from the written file:")
        for code, label in ocr_leaks:
            print(f"   {code}: {label!r}")
    if mbert_leaks:
        print("\n[FAIL] Pass II (NER) still classifies these as a person matching a readable-before name:")
        for code, wort, treffer, prob in mbert_leaks:
            print(f"   {code}: {wort!r} -> {treffer!r} (per={prob})")
    if mbert_funde:
        print("\n[NOTE] Pass II person-like words with no readable-before match (evidence, not verdict):")
        for code, wort, prob in mbert_funde:
            print(f"   {code}: {wort!r} (per={prob})")
    if indep_leaks:
        print("\n[FAIL] the independent front-end (RapidOCR) still reads these names from the written file:")
        for code, wort in indep_leaks:
            print(f"   {code}: {wort!r}")
    if scenes_with_control < len(scenes):
        print(
            f"\n[NOTE] {len(scenes) - scenes_with_control} scene(s) had no name the second front-end could read "
            "in the pre-redaction image. Its verdict there is void, not clean - the pixel gate above still applies."
        )
    if unabhaengig.verfuegbar and scenes_with_indep_control < len(scenes):
        print(
            f"\n[NOTE] {len(scenes) - scenes_with_indep_control} scene(s) had no name the independent front-end "
            "could read in the pre-redaction image. Its verdict there is void, not clean."
        )

    ok = (
        not burned_leaks
        and not ocr_leaks
        and not mbert_leaks
        and not control_failed
        and not indep_leaks
    )
    print("\n[PASS] every name the engine marked REDACT is destroyed in the file the app wrote" if ok else "\n[FAIL]")
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
