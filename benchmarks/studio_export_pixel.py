"""The first leg of the Studio-export verdict: the export is its source with the boxes burned.

No reading is stronger than this proof. A black or filled box has no ink left to read, so the
gate skips the magnified reading over such a box and runs it over the pixelated and the
blurred ones alone.

The invariant is checked against the boxes the native export reports
(`RenderFinalStudioExport` writes `boxes[{x,y,w,h,style,verify,why}]` next to the file),
not against the sidecar the gate wrote: the report is the export's own word about what it
burned, and a pixel changed outside those boxes is the export doing something nobody asked
for.

The export burns its boxes one after another into the same picture, so two boxes may
overlap - a line's box drawn tall by one recogniser, the next line's drawn high by another.
The later box paints its own fill into the edge of the earlier one, and the earlier box
then carries two colours although no ink survived. The invariant therefore judges what a
box burned and still owns: its pixels that no later box covers. The native verifier judges
every box alone and refuses such an overlap; that refusal is an artefact of the order, not
a finding about ink.
"""
from __future__ import annotations

import numpy as np

Kasten = tuple[int, int, int, int]
# kDefaultPixelateBlock of the native export: the sidecar carries no strength.
BLOCK = 12


def eigentum(form: tuple[int, int], boxen: list[Kasten]) -> np.ndarray:
    """Index of the box that burned each pixel last; -1 outside every box."""
    karte = np.full(form, -1, dtype=np.int32)
    for i, (x0, y0, x1, y1) in enumerate(boxen):
        karte[y0:y1, x0:x1] = i
    return karte


def farbanzahl(bild: np.ndarray, kasten: Kasten, besitzer: np.ndarray | None = None) -> int:
    """How many distinct colours a box of the export carries - over the pixels its own box still owns."""
    x0, y0, x1, y1 = kasten
    pixel = bild[y0:y1, x0:x1]
    if besitzer is not None:
        pixel = pixel[besitzer[y0:y1, x0:x1]]
    return len(np.unique(pixel.reshape(-1, 4), axis=0))


def einfarbig(bild: np.ndarray, boxen: list[Kasten]) -> set[int]:
    """The boxes without ink: every pixel one colour, per box that burned it.

    A box that a later box overlaps keeps that later box's flat fill in the overlap. Both
    fills are ink-free, so a box is one colour when its own pixels are and so are those of
    every later box inside it.
    """
    karte = eigentum(bild.shape[:2], boxen)
    flach = {i: farbanzahl(bild, kasten, karte == i) <= 1 for i, kasten in enumerate(boxen)}
    return {i for i, kasten in enumerate(boxen)
            if all(flach[j] for j in np.unique(karte[kasten[1]:kasten[3], kasten[0]:kasten[2]]))}


def bloecke_konstant(bild: np.ndarray, kasten: Kasten, eigen: np.ndarray) -> bool:
    """Every pixel block of the box is one colour where the box still owns it."""
    x0, y0, x1, y1 = kasten
    stueck = bild[y0:y1, x0:x1]
    for by in range(0, y1 - y0, BLOCK):
        for bx in range(0, x1 - x0, BLOCK):
            zelle = stueck[by:by + BLOCK, bx:bx + BLOCK][eigen[by:by + BLOCK, bx:bx + BLOCK]]
            if len(np.unique(zelle.reshape(-1, 4), axis=0)) > 1:
                return False
    return True


def pixel_fehler(quelle: np.ndarray, bild: np.ndarray, bericht: dict, stil: str) -> list[str]:
    """The export is the source with its boxes burned, and nothing else."""
    fehler: list[str] = []
    if not bericht.get("ok"):
        fehler.append("ok=false")
    if bild.shape != quelle.shape:
        fehler.append(f"Groesse {bild.shape[1]}x{bild.shape[0]} statt {quelle.shape[1]}x{quelle.shape[0]}")
        return fehler
    hoehe, breite = quelle.shape[:2]
    maske = np.zeros((hoehe, breite), dtype=bool)
    innen: list[tuple[int, str, Kasten]] = []
    for i, b in enumerate(bericht["boxes"]):
        x, y, w, h = (int(b[k]) for k in ("x", "y", "w", "h"))
        if x < 0 or y < 0 or x + w > breite or y + h > hoehe or w <= 0 or h <= 0:
            fehler.append(f"Box {i}: ausserhalb des Bildes")
            continue
        maske[y:y + h, x:x + w] = True
        if b["style"] != stil:
            fehler.append(f"Box {i}: Stil {b['style']} statt {stil}")
        innen.append((i, str(b["style"]), (x, y, x + w, y + h)))
    karte = eigentum((hoehe, breite), [kasten for _i, _stil, kasten in innen])
    for j, (i, box_stil, kasten) in enumerate(innen):
        x0, y0, x1, y1 = kasten
        eigen = karte[y0:y1, x0:x1] == j
        pixel = bild[y0:y1, x0:x1][eigen]
        farben = len(np.unique(pixel.reshape(-1, 4), axis=0))
        if box_stil == "BLACKOUT" and (farben > 1 or pixel[:, :3].any()):
            fehler.append(f"Box {i}: nicht opak schwarz")
        if box_stil == "smartfill" and farben > 1:
            fehler.append(f"Box {i}: nicht einfarbig ({farben} Farben)")
        if box_stil == "PIXELATE" and not bloecke_konstant(bild, kasten, eigen):
            fehler.append(f"Box {i}: ein Pixelblock ist nicht konstant")
    aussen = int(np.any(quelle != bild, axis=2)[~maske].sum())
    if aussen:
        fehler.append(f"{aussen} Pixel ausserhalb der Boxen veraendert")
    if int((bild[:, :, 3] != 255).sum()):
        fehler.append("Pixel ohne volle Deckkraft")
    return fehler


def rest_amplitude(quelle: np.ndarray, bild: np.ndarray, kasten: Kasten) -> int | None:
    """How much of the grey range of the source a burned box still carries, in percent.

    A blur spreads ink instead of deleting it. What is left of a word is its shape at a
    lower amplitude: the figure says how much, and nothing about whether an eye reads it.
    """
    x0, y0, x1, y1 = kasten
    grau_vor = quelle[y0:y1, x0:x1, :3].mean(axis=2)
    grau_nach = bild[y0:y1, x0:x1, :3].mean(axis=2)
    spanne = float(grau_vor.max() - grau_vor.min())
    if spanne <= 0:
        return None
    return round(100 * float(grau_nach.max() - grau_nach.min()) / spanne)
