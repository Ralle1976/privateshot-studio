"""Launch visuals: render a leak-corpus scene, burn it through the real write path, compose the launch kit.

The committed launch visuals must show what the product actually does - not a
mock. This script reuses the app-capture corpus gate itself:

1. Render the corpus scenes the way the gate renders them, in priority order.
2. Read the scene with the shipped ONNX front-end, burn every demonstrated
   personal-data item through the real companion write path
   (`RedactionPipeline.commit_and_save_redacted_png` - the same burn the leak
   suite certifies), and gate the result.
3. Only a scene that comes out PASS (every expected item read and burned, zero
   survivors in the written file, zero independent-reader leaks, zero Pass II
   leaks) may become a public visual. A PARTIAL scene - items the front-end
   never read, honest evidence of the recall gap - is no launch visual: the
   launch kit must never show a mock or an unproven burn.
4. Compose the launch kit from those proven pixels: the full before/after
   pair, a side-by-side overview and the 1280x640 social preview.

Usage (from the repo root, models fetched via scripts/fetch_models.py):

  python scripts/render_launch_visuals.py

Every name, IBAN and secret in the output is invented corpus data
(`benchmarks/testkorpus/daten.py`), never real personal data.
"""

from __future__ import annotations

import argparse
import os
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "benchmarks"))

from app_capture_leak_suite import SZENEN  # noqa: E402
from app_capture_schreib_achse import pruefe_szene  # noqa: E402
from independent_ocr import IndependentOcr  # noqa: E402
from mbert_pass import MbertPass  # noqa: E402
from PIL import Image, ImageDraw, ImageFont  # noqa: E402

from src.pipeline.ocr_engine import Stage1LayoutOCREngine  # noqa: E402

# Demo priority: the first scene that gates PASS on this node becomes the visual.
# The crop is the region the launch panels show (in scene pixel coordinates).
SZENEN_PRIORITY: list[tuple[str, tuple[int, int, int, int]]] = [
    ("S17_Banking_Webportal.png", (30, 120, 910, 344)),
    ("S18_Cloud_Freigabe_Dialog.png", (30, 150, 700, 340)),
    ("S21_Zugangsdialog.png", (40, 88, 640, 288)),  # 600x200: header fully in, cut before "Hinweise"
]
WORK_DIR = ROOT / "build" / "launch_visuals_work"
OUT_DIR = ROOT / "docs" / "launch"

# Product design language (src/native/studio_ui.cpp, dark theme tokens).
WIN_BG = (0x12, 0x14, 0x18)
HEADER_BG = (0x18, 0x1B, 0x21)
SURFACE_BORDER = (0x36, 0x3E, 0x4E)
ACCENT = (0x06, 0xB6, 0xD4)
TEXT_MAIN = (0xF3, 0xF4, 0xF6)
TEXT_SUB = (0xCB, 0xD5, 0xE1)
TEXT_MUTED = (0x94, 0xA3, 0xB8)

FONTS: dict[tuple[str, int], ImageFont.FreeTypeFont | ImageFont.ImageFont] = {}


def _font_dir() -> Path | None:
    """Resolve the system Fonts directory from environment variables without hardcoding paths."""
    win_dir = os.environ.get("WINDIR") or os.environ.get("SYSTEMROOT")
    if win_dir:
        candidate = Path(win_dir) / "Fonts"
        if candidate.is_dir():
            return candidate
    return None


def schrift(name: str, size: int) -> ImageFont.FreeTypeFont | ImageFont.ImageFont:
    """Segoe UI by key, loaded once; falls back to Pillow default outside Windows."""
    key = (name, size)
    if key not in FONTS:
        font_dir = _font_dir()
        font_path = (font_dir / name) if font_dir is not None else None
        if font_path is not None and font_path.is_file():
            FONTS[key] = ImageFont.truetype(str(font_path), size)
        else:
            FONTS[key] = ImageFont.load_default(size=size)
    return FONTS[key]


def szene_brennen(models_dir: Path) -> tuple[str, tuple[int, int, int, int], dict]:
    """Try scenes in priority order; return the first one that gates PASS."""
    engine = Stage1LayoutOCREngine(models_dir, intra_op_threads=1)
    mbert = MbertPass(models_dir)
    unabhaengig = IndependentOcr()
    if not unabhaengig.verfuegbar:
        print("[NOTE] IndependentOcr not available (rapidocr-onnxruntime missing) - "
              "the reader-independent column falls out honestly.")
        unabhaengig = None
    WORK_DIR.mkdir(parents=True, exist_ok=True)
    for name, kasten in SZENEN_PRIORITY:
        report = pruefe_szene(name, SZENEN[name], models_dir, WORK_DIR, engine, mbert, unabhaengig)
        if report["status"] == "PASS":
            return name, kasten, report
        print(f"[SKIP] not certified: {name}: status={report['status']} "
              f"gelesen={report.get('gelesen_vor')}/{report.get('erwartet')} "
              f"ungedeckt={report.get('ungedeckt')} leaks={report.get('leaks')}")
    raise SystemExit(
        "[FAIL] No corpus scene gates PASS on this node - no visual is composed. "
        "Fix the detector first; the launch kit must never show a mock or an unproven burn."
    )


def gate_streng(report: dict) -> None:
    """Refuse to compose visuals from anything the gate did not certify."""
    if report["leaks"]:
        raise SystemExit(f"[FAIL] Survivors in the written file: {report['leaks']}")
    if report.get("indep_leaks"):
        raise SystemExit(f"[FAIL] Independent-reader leaks: {report['indep_leaks']}")
    if report.get("mbert_leaks"):
        raise SystemExit(f"[FAIL] Pass II leaks: {report['mbert_leaks']}")


def panel(bild: Image.Image, box: tuple[int, int, int, int], breite: int) -> Image.Image:
    """Crop a region and scale it to the panel width."""
    ausschnitt = bild.crop(box)
    maßstab = breite / ausschnitt.width
    ziel = (breite, round(ausschnitt.height * maßstab))
    return ausschnitt.resize(ziel, Image.LANCZOS)


def rahmen(ziel: Image.Image) -> Image.Image:
    """One crisp 1px hairline border, no shadow."""
    d = ImageDraw.Draw(ziel)
    d.rectangle([0, 0, ziel.width - 1, ziel.height - 1], outline=SURFACE_BORDER)
    return ziel


def social_preview(szene: str, kasten: tuple[int, int, int, int]) -> Image.Image:
    """1280x640 GitHub social preview, composed from the proven pixels."""
    ziel = Image.new("RGB", (1280, 640), WIN_BG)
    d = ImageDraw.Draw(ziel)

    d.rectangle([0, 0, 3, 639], fill=ACCENT)  # single domain accent, left edge
    d.text((56, 76), "PrivateShot Studio", font=schrift("segoeuib.ttf", 44), fill=TEXT_MAIN)
    d.text((58, 148), "Offline PII redaction for Windows", font=schrift("segoeui.ttf", 24), fill=TEXT_SUB)
    d.text((58, 196), "RAM-only capture, 0 network DLLs, MIT license",
           font=schrift("segoeui.ttf", 17), fill=TEXT_MUTED)
    d.text((58, 228), "Windows.Media.Ocr + embedded DistilBERT NER",
           font=schrift("segoeui.ttf", 17), fill=TEXT_MUTED)
    d.text((58, 260), "Burn, annotate, crop: in that order, on every export path",
           font=schrift("segoeui.ttf", 17), fill=TEXT_MUTED)
    d.text((58, 566), "v3.1.0", font=schrift("segoeui.ttf", 16), fill=TEXT_MUTED)
    d.text((58, 594), "github.com/Ralle1976/privateshot-studio",
           font=schrift("segoeui.ttf", 14), fill=TEXT_MUTED)

    vor = Image.open(WORK_DIR / szene).convert("RGB")
    nach = Image.open(WORK_DIR / f"redacted_{szene}").convert("RGB")
    panel_vor = rahmen(panel(vor, kasten, 700))
    panel_nach = rahmen(panel(nach, kasten, 700))
    d.text((548, 52), "BEFORE", font=schrift("segoeuib.ttf", 15), fill=TEXT_MUTED)
    d.text((548, 334), "AFTER", font=schrift("segoeuib.ttf", 15), fill=TEXT_MUTED)
    ziel.paste(panel_vor, (548, 78))
    ziel.paste(panel_nach, (548, 358))
    return ziel


def uebersicht(szene: str) -> Image.Image:
    """Full corpus scene pair side by side, with labels, for README and posts."""
    vor = Image.open(WORK_DIR / szene).convert("RGB")
    nach = Image.open(WORK_DIR / f"redacted_{szene}").convert("RGB")
    kopf = 46
    ziel = Image.new("RGB", (vor.width * 2 + 96, vor.height + kopf + 24), HEADER_BG)
    d = ImageDraw.Draw(ziel)
    d.text((24, 10), "BEFORE - corpus scene (invented data)",
           font=schrift("segoeuib.ttf", 22), fill=TEXT_SUB)
    d.text((vor.width + 72, 10), "AFTER - shipped write path, gate-certified burn",
           font=schrift("segoeuib.ttf", 22), fill=TEXT_SUB)
    ziel.paste(vor, (32, kopf))
    ziel.paste(nach, (32 + vor.width + 32, kopf))
    return ziel


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--models-dir", type=Path, default=ROOT / "models")
    args = parser.parse_args()

    print("[RENDER] burning corpus scenes through the real write path ...")
    szene, kasten, report = szene_brennen(args.models_dir)
    gate_streng(report)
    print(f"[PASS] demo scene: {szene} status=PASS regions={report['regionen']} "
          f"leaks=0 false_alarms=0")

    OUT_DIR.mkdir(parents=True, exist_ok=True)
    vor = Image.open(WORK_DIR / szene).convert("RGB")
    nach = Image.open(WORK_DIR / f"redacted_{szene}").convert("RGB")
    artefakte: list[tuple[str, Image.Image]] = [
        ("redaction_demo_before.png", vor),
        ("redaction_demo_after.png", nach),
        ("redaction_demo_before_after.png", uebersicht(szene)),
        ("social_preview_1280x640.png", social_preview(szene, kasten)),
    ]
    for name, bild in artefakte:
        ziel_pfad = OUT_DIR / name
        bild.save(ziel_pfad)
        print(f"[WRITE] {ziel_pfad.relative_to(ROOT)} ({bild.width}x{bild.height})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
