"""The second reading of a bar-anchored segment box.

The page reading fuses and destroys parts of a file name: its line and word
segmentation runs over the whole page, so a part comes back as
`'/nnb[ynR'` where the picture shows `Anna-Lena`. A text rule on that destroyed
text cannot close the gap - a document name without a person looks the same
(`Vertrieb_Q4_2026.xlsx` reads as `Wrtrie(Q4_2026.xlsx`), so any rule that
blackens the one blackens the other. What the gap needs is a better READING.

Read in isolation, the same pixels come back differently: the crop is segmented
on its own, with its own baseline and no neighbouring glyphs to fuse with.
Measured on the corpus, the isolated crop recovers the parts the page reading
fused, and the same crop at twice its size the parts whose glyphs the classifier
misread at the page's scale. Which of the two is right is not this module's
question - the name rule judges the text, and the box stays anchored at the
measured separator bars either way.

The readings are only ever taken where the geometry is provable: with as many
bars measured as the text carries underscores, every part of the word sits in
exactly one box between two bars.
"""

from __future__ import annotations

from typing import Callable, List, Sequence, Tuple

import numpy as np
from PIL import Image

from src.pipeline.memory_guard import SecurePixelBuffer
from src.pipeline.ocr_engine import OCRToken, Stage1LayoutOCREngine

# Rows of context above and below the word box: the box is the OCR's estimate,
# the glyphs may reach past it, and a neighbouring line must stay out.
KONTEXT_Y = 2
# Background margin around the crop: the crop is segmented on its own, so it
# needs a margin of its own background like any other page.
RAND = 20
# The two readings of one segment: its own size, and twice its size. The FIRST one
# is the reading the caller compares against the page's own part - it decides
# whether the page reading of that part stands at all.
SKALEN = (1.0, 2.0)

SegmentLeser = Callable[[OCRToken, Sequence[Tuple[int, int]]], List[List[str]]]


def lies_crop(engine: Stage1LayoutOCREngine, rgba: np.ndarray, x0: int, y0: int, x1: int, y1: int,
              skala: float) -> str:
    """One reading of one box: the crop, segmented and read on its own."""
    hoehe, breite = rgba.shape[:2]
    x0, y0 = max(0, int(x0)), max(0, int(y0) - KONTEXT_Y)
    x1, y1 = min(breite, int(x1)), min(hoehe, int(y1) + KONTEXT_Y)
    if x1 - x0 < 2 or y1 - y0 < 2:
        return ""
    ausschnitt = np.ascontiguousarray(rgba[y0:y1, x0:x1])
    crop = Image.fromarray(ausschnitt)
    if skala != 1.0:
        crop = crop.resize((max(1, round(crop.width * skala)), max(1, round(crop.height * skala))),
                           Image.LANCZOS)
    hintergrund = tuple(int(wert) for wert in np.median(ausschnitt[:, :, :3].reshape(-1, 3), axis=0).tolist())
    rand = Image.new("RGBA", (crop.width + 2 * RAND, crop.height + 2 * RAND), (*hintergrund, 255))
    rand.paste(crop, (RAND, RAND))
    puffer = SecurePixelBuffer.from_rgba_array(np.asarray(rand))
    return "".join(tok.text for tok in engine.run_on_buffer(puffer))


def segment_leser(engine: Stage1LayoutOCREngine, rgba: np.ndarray) -> SegmentLeser:
    """The reader `file_name_regions` asks for a second reading of a token's segments.

    One list of readings per segment box, in the order the boxes were measured.
    """

    def leser(tok: OCRToken, boxen: Sequence[Tuple[int, int]]) -> List[List[str]]:
        return [[lies_crop(engine, rgba, links, tok.y, rechts, tok.y2, skala) for skala in SKALEN]
                for links, rechts in boxen]

    return leser
