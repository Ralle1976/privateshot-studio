"""What the second OCR front-end really reads - the gate the leak check rests on.

The leak check re-reads the file the app wrote with the Python ONNX front-end
(`benchmarks/second_ocr.py`). For 30 of its 31 scenes that re-read returned
nothing, so its verdict was `void` instead of a result. The cause was not the
scenes: the front-end read eight glyphs per image and stopped - a budget of 8
where the shipped ONNX fallback uses 4500. The number looked like a property of
the scenes, so the wave-6 handover recorded it as "the ONNX front-end reads
practically nothing on the 1920 px scenes".

This suite measures the front-end itself, so the claim is answered with numbers
and cannot silently rot:

**Probe A (width):** the same text at 900, 1200 and 1920 px canvas width. The
read must not depend on the width - the width is the hypothesis under test. The
reads must be identical, not merely non-empty.

**Probe B (far right):** a name at the right edge of a 1920 px scene. A
per-image glyph budget would hide it; a front-end that reads the picture cannot.

Both probes read with the same `SecondOcr` the leak check uses.

Usage:  python benchmarks/second_ocr_coverage_suite.py
"""
from __future__ import annotations

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
sys.path.insert(0, str(ROOT / "benchmarks"))

from PIL import Image

from benchmarks.second_ocr import SecondOcr
from benchmarks.testkorpus.daten import MAX, PETRA, TOMASZ
from benchmarks.testkorpus.gdi import Schrift, text_zeichnen
from src.pipeline.text_compare import vergleichsnorm

# The widths the wave-6 handover named: the corpus scene (1200 px) and the
# torture scenes and a desktop (1920 px). 900 px is the control scene's width.
BREITEN = (900, 1200, 1920)

# The left block carries three names, 42 characters. The front-end must read
# at least this many of them: with the old budget of 8 glyphs it read 8.
MIN_ZEICHEN = 20

# The far-right name is read as one word or as several; what matters is that
# it is read at all.
RECHTS_NAME = PETRA.vor


def szene_links(breite: int) -> Image.Image:
    """The same three names at the same pixels - only the canvas width differs."""
    im = Image.new("RGB", (breite, 260), (255, 255, 255))
    schrift = Schrift("Segoe UI", 30)
    texte = [
        (40, 30, MAX.vor + " " + MAX.nach, schrift, (22, 26, 34)),
        (40, 100, PETRA.vor + " " + PETRA.nach, schrift, (22, 26, 34)),
        (40, 170, TOMASZ.vor + " " + TOMASZ.nach, schrift, (22, 26, 34)),
    ]
    return text_zeichnen(im, texte)


def szene_rechts(breite: int) -> Image.Image:
    """One name at the left edge, one at the right edge of the same line."""
    im = Image.new("RGB", (breite, 140), (255, 255, 255))
    schrift = Schrift("Segoe UI", 30)
    texte = [
        (40, 40, MAX.vor + " " + MAX.nach, schrift, (22, 26, 34)),
        (breite - 320, 40, PETRA.vor + " " + PETRA.nach, schrift, (22, 26, 34)),
    ]
    return text_zeichnen(im, texte)


def _lies(ocr: SecondOcr, im: Image.Image, tmp: Path, name: str) -> str:
    png = tmp / f"{name}.png"
    im.save(png)
    return "".join(ocr.words(png))


def main() -> int:
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass

    tmp = ROOT / "build" / "second_ocr_coverage"
    tmp.mkdir(parents=True, exist_ok=True)
    ocr = SecondOcr(ROOT / "models", intra_op_threads=8)

    fehler: list[str] = []

    # Probe A: the width may not change the read.
    reads: dict[int, str] = {}
    zeichen: dict[int, int] = {}
    print(f"{'width':>7} {'chars':>7}  read")
    for breite in BREITEN:
        read = _lies(ocr, szene_links(breite), tmp, f"links_{breite}")
        reads[breite] = read
        zeichen[breite] = len(read)
        print(f"{breite:>7} {len(read):>7}  {read!r}")
        if len(read) < MIN_ZEICHEN:
            fehler.append(
                f"{breite} px: the front-end read {len(read)} characters, "
                f"at least {MIN_ZEICHEN} are required"
            )
    bezug = reads[BREITEN[0]]
    for breite in BREITEN[1:]:
        if reads[breite] != bezug:
            fehler.append(
                f"{breite} px reads {reads[breite]!r}, {BREITEN[0]} px reads {bezug!r} - "
                "the read must not depend on the canvas width"
            )

    # Probe B: the right edge of a 1920 px scene must be read.
    read = _lies(ocr, szene_rechts(1920), tmp, "rechts_1920")
    print(f"\n1920 px, name at the right edge: {read!r}")
    if vergleichsnorm(RECHTS_NAME) not in vergleichsnorm(read):
        fehler.append(
            f"the name at the right edge ({RECHTS_NAME!r}) was not read - "
            f"the front-end read {read!r}"
        )

    print()
    if fehler:
        print("[FAIL] the second OCR front-end does not read what it must read:")
        for f in fehler:
            print(f"   {f}")
        return 1
    print(
        f"[PASS] the front-end reads {zeichen[BREITEN[0]]} characters of the same text "
        f"at {', '.join(str(b) for b in BREITEN)} px and the name at the right edge"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
