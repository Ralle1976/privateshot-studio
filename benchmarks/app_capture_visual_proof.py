"""Visual proof for the app-capture corpus: what the detector sees, and what it removes.

For every scene this writes three images into the output directory:

  <scene>_vorher.png     - the rendered capture
  <scene>_pruefung.png   - the same capture with the review overlay (red = REDACT,
                           amber = REVIEW, green = SAFE), i.e. what the user is
                           shown before the export question is answered
  <scene>_nachher.png    - the file the write path actually produced

The pair "pruefung" / "nachher" is the buyer-veto evidence: every box the app
proposes has to be unreadable in the written file, and everything the app did not
propose has to be visible there.

Usage:  python benchmarks/app_capture_visual_proof.py [--ausgabe build/visual_proof]
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import numpy as np
from app_capture_detector_axis import classifier_fuer
from PIL import Image
from testkorpus import apps_leak
from testkorpus.daten import Erwartungen

from src.pipeline.memory_guard import SecurePixelBuffer
from src.pipeline.ocr_engine import Stage1LayoutOCREngine
from src.pipeline.redactor import RedactionPipeline
from src.pipeline.segment_reread import segment_leser

ROOT = Path(__file__).resolve().parents[1]
SZENEN = {
    "S16_IDE_Terminal_Build.png": apps_leak.s16_ide_terminal,
    "S17_Banking_Webportal.png": apps_leak.s17_banking_portal,
    "S18_Cloud_Freigabe_Dialog.png": apps_leak.s18_cloud_share,
    "S19_Messenger_Zitat.png": apps_leak.s19_messenger_zitat,
    "S20_Dokument_Ansicht_Kommentare.png": apps_leak.s20_dokument_viewer,
    "S21_Zugangsdialog.png": apps_leak.s21_zugangsdialog,
    "C6_Kreditrechner.png": apps_leak.c6_kreditrechner,
}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--models-dir", type=Path, default=ROOT / "models")
    parser.add_argument("--ausgabe", type=Path, default=ROOT / "build" / "visual_proof")
    args = parser.parse_args()

    args.ausgabe.mkdir(parents=True, exist_ok=True)
    engine = Stage1LayoutOCREngine(args.models_dir, intra_op_threads=8)
    classifier = classifier_fuer(args.models_dir)

    for name, funktion in SZENEN.items():
        erw = Erwartungen()
        png = args.ausgabe / name
        funktion(erw, args.ausgabe, name)

        bild = Image.open(png).convert("RGBA")
        puffer = SecurePixelBuffer.from_rgba_array(np.array(np.asarray(bild), copy=True))
        tokens = engine.run_on_buffer(puffer)
        regionen = classifier.classify(tokens, zweit_lesung=segment_leser(engine, np.asarray(bild)))

        RedactionPipeline.render_review_overlay(puffer, regionen).save(
            args.ausgabe / name.replace(".png", "_pruefung.png")
        )
        nachher = args.ausgabe / name.replace(".png", "_nachher.png")
        RedactionPipeline.commit_and_save_redacted_png(puffer, regionen, nachher, promote_doubts=True)
        print(f"{name}: {len(regionen)} Region(en) -> {nachher.name}")

    print(f"Bilder in {args.ausgabe}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
