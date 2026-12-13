"""Stubs for the Studio-export leak gate: a scene, a reader and an exporter.

With the models and the native binary replaced, a fault in a test of the gate's
verdict sits exactly where the test puts it, and no scene decides the outcome:
the reader reads an item where its ink is, the exporter burns what its sidecar
says - or fails in the one way the test names.
"""

from __future__ import annotations

import json
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT / "benchmarks") not in sys.path:
    sys.path.insert(0, str(ROOT / "benchmarks"))

from testkorpus.daten import BIRTE, Erwartungen

SZENE = "szene.png"
TINTE = {BIRTE.name: (200, 0, 0), BIRTE.mail: (0, 0, 200)}
# The box of each line, as both readings put it, with the bleed of 4 px.
KAESTEN = [(16, 16, 51, 28), (16, 46, 27, 28)]
JOBS = ("manuell_blackout", "manuell_pixelate", "manuell_blur", "manuell_smartfill", "erkannt")


def szene(erw: Erwartungen, arbeits: Path, name: str) -> None:
    """A name in two words and a mailbox in one: each a line of 3 px bars in its own colour."""
    bild = Image.new("RGBA", (200, 80), (255, 255, 255, 255))
    stift = ImageDraw.Draw(bild)
    for x in (20, 24, 28, 32, 48, 52, 56, 60):
        stift.rectangle((x, 20, x + 2, 39), fill=TINTE[BIRTE.name] + (255,))
    for x in (20, 24, 28, 32, 36):
        stift.rectangle((x, 50, x + 2, 69), fill=TINTE[BIRTE.mail] + (255,))
    bild.save(arbeits / name)
    erw.add(name, "NAME", BIRTE.name)
    erw.add(name, "EMAIL", BIRTE.mail)
    erw.add_bleibt_lesbar(name, "Posteingang")


class Leser:
    """Reads an item exactly where its ink is, or not at all.

    An item is read when at least 150 pixels lie near its colour: one bar is too
    little in the file and enough in the magnified crop. The colour has to be met
    closely, so that a block mean of the pixelate - ink mixed with paper - is not
    ink. `luecke` cuts a line into
    tokens where the ink leaves a gap wider than a quarter of its height, as the
    front-end does; without it the line is read whole, as RapidOCR does. `falsch`
    is what an item is misread as, `blind` what is never read, `stumm` the files
    that yield nothing.
    """

    def __init__(self, luecke: bool, falsch: dict[str, str] | None = None, blind=(), stumm=()):
        self.luecke, self.falsch, self.blind, self.stumm = luecke, falsch or {}, set(blind), set(stumm)

    def __call__(self, png: Path) -> list:
        if png.name in self.stumm:
            return []
        with Image.open(png) as bild:
            pixel = np.asarray(bild.convert("RGB")).astype(np.int16)
        zeilen = []
        for text, farbe in TINTE.items():
            if text not in self.blind:
                tinte = (np.abs(pixel - farbe) <= 32).all(axis=2)
                if tinte.sum() >= 150:
                    zeilen += _zeile(tinte, self.falsch.get(text, text), self.luecke)
        return zeilen


def _zeile(tinte: np.ndarray, text: str, luecke: bool) -> list[tuple[tuple[int, int, int, int], str]]:
    spalten = np.flatnonzero(tinte.any(axis=0))
    reihen = np.flatnonzero(tinte.any(axis=1))
    y0, y1 = int(reihen[0]), int(reihen[-1]) + 1
    woerter = [[int(spalten[0])]]
    for links, rechts in zip(spalten, spalten[1:]):
        if luecke and rechts - links > (y1 - y0) // 4:
            woerter.append([])
        woerter[-1].append(int(rechts))
    stuecke = text.split()
    if len(stuecke) != len(woerter):
        stuecke = [text] * len(woerter)
    return [((min(w), y0, max(w) + 1, y1), stueck) for w, stueck in zip(woerter, stuecke)]


def _brenne(pixel: np.ndarray, kasten: tuple[int, int, int, int], stil: str) -> None:
    x0, y0, x1, y1 = kasten
    if stil == "BLACKOUT":
        pixel[y0:y1, x0:x1] = (0, 0, 0, 255)
    elif stil == "smartfill":
        pixel[y0:y1, x0:x1] = (128, 128, 128, 255)
    elif stil == "PIXELATE":
        for y in range(y0, y1, 12):
            for x in range(x0, x1, 12):
                block = pixel[y:min(y + 12, y1), x:min(x + 12, x1)]
                block[:] = block.reshape(-1, 4).mean(axis=0).round().astype(np.uint8)
    elif stil == "BLUR":
        grau = np.linspace(90, 170, x1 - x0).round().astype(np.uint8)
        pixel[y0:y1, x0:x1, :3] = grau[None, :, None]


class Exporteur:
    """Stands in for the native export: burns what the sidecar says, in the style it
    names, and writes the picture with the report `RenderFinalStudioExport` writes.
    `fehler` names, per job, the one thing it does wrong."""

    def __init__(self, fehler: dict[str, str] | None = None):
        self.fehler, self.tsv = fehler or {}, None

    def __call__(self, exe, tsv, **_):
        self.tsv = Path(tsv)
        for zeile in self.tsv.read_text(encoding="utf-8").splitlines():
            _modus, quelle, ausgabe = zeile.split("\t")
            self._export(Path(quelle), Path(ausgabe))

    def _export(self, quelle: Path, ausgabe: Path) -> None:
        fehler = self.fehler.get(ausgabe.stem)
        if fehler == "keine_ausgabe":
            return
        with Image.open(quelle) as bild:
            pixel = np.asarray(bild.convert("RGBA")).copy()
        regionen = [z.split() for z in Path(f"{ausgabe}.regions").read_text(encoding="ascii").splitlines()]
        bericht = {"ok": True, "w": pixel.shape[1], "h": pixel.shape[0], "out_w": pixel.shape[1], "out_h": pixel.shape[0],
                   "boxes": [{"x": int(x), "y": int(y), "w": int(w), "h": int(h), "style": stil, "verify": True, "why": ""}
                             for x, y, w, h, _typ, stil in regionen]}
        if fehler != "unberuehrt":
            for x, y, w, h, _typ, stil in regionen:
                rand = 4 if fehler == "verschwiegen" else 0   # burned wider than reported
                x0, y0 = int(x) - rand, int(y) - rand
                _brenne(pixel, (x0, y0, x0 + int(w) + 2 * rand, y0 + int(h) + 2 * rand), stil)
        if fehler == "rest":
            with Image.open(quelle) as bild:
                pixel[20:40, 24:27] = np.asarray(bild.convert("RGBA"))[20:40, 24:27]
        if fehler == "aussen":
            pixel[5, 5] = (1, 1, 1, 255)
        Image.fromarray(pixel).save(ausgabe)
        Path(f"{ausgabe}.json").write_text(json.dumps(bericht), encoding="utf-8")
