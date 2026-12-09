"""A person name that sits INSIDE a larger OCR word - the file name case.

`'Bewerbung_Anna-Lena_Fuchs.pdf'` is one word for the OCR. The region model works
on whole words, so the name inside such a word stayed readable: the only personal
data the current release leaves in the clear (ROADMAP "Next (v3.1.x)").

Two independent pieces live here:

  * the RULE - which part of the word is a name. It reuses the existing name
    shapes (`is_name_shape`) on the '_'-separated parts, so the decision is the
    same one the engine makes on a standalone word. The native engine carries the
    same rule in `src/native/name_in_filename.cpp`.

  * the GEOMETRY - where that part sits inside the word box. The engine has no
    font metrics, so the position is taken from the pixels: an underscore is a
    horizontal bar below the baseline, and a bar is only a separator when the
    columns above it are free of ink (a descender of 'g' or 'p' is ink below the
    baseline too, but never without the letter above it).

Both sides fail safe. If the bars in the picture do not match the underscores in
the text, the position cannot be proven and the caller redacts the WHOLE word:
covering too much is a cosmetic loss, leaving a name readable is a data leak.
"""

from __future__ import annotations

import re
from dataclasses import dataclass
from typing import Callable, List, Optional, Sequence, Tuple

import numpy as np

# A pixel differs from the background by more than this and counts as ink.
INK_DELTA = 40
# A separator bar is a horizontal stroke; a letter stem is at most a few pixels wide.
MIN_BAR_PX = 4
# How far below the baseline a descender may reach.
DESCENDER_ROWS = 4
# A file extension is cut off the last part: it is never part of a name.
# The stem must not be empty - the native engine cuts the extension only behind
# a dot that has a stem in front of it ('.pdf' stays '.pdf' there), and the two
# sides have to read the same word.
EXTENSION = re.compile(r"^(?P<stem>.+?)\.(?P<ext>[A-Za-z0-9]{1,5})$")
# Safety margin on a side that no separator anchors (the OCR box is an estimate).
UNANCHORED_MARGIN_PX = 2


@dataclass(frozen=True)
class SubTokenName:
    """The name inside a word: the character range and the name itself."""

    start: int
    end: int
    text: str


def split_parts(text: str) -> List[Tuple[str, int, int]]:
    """The '_'-separated parts of a word with their character offsets.

    A file extension is cut off the last part: `'Fuchs.pdf'` contributes the part
    `'Fuchs'`, because a dotted compound is never name-shaped and would break the
    run of name parts in front of it.
    """
    parts: List[Tuple[str, int, int]] = []
    offset = 0
    chunks = text.split("_")
    for index, chunk in enumerate(chunks):
        start = offset
        offset += len(chunk)
        last = index == len(chunks) - 1
        if not last:
            offset += 1  # the '_' itself
        if last:
            treffer = EXTENSION.match(chunk)
            if treffer:
                stem = treffer.group("stem")
                parts.append((stem, start, start + len(stem)))
                continue
        parts.append((chunk, start, start + len(chunk)))
    return parts


def ohne_endung(text: str) -> str:
    """The word without a file extension - the cut `split_parts` applies to the last part.

    A second reading of a segment comes back as the whole printed part
    ('Fuchs.pdf'), and the shape test has to see what the rule sees.
    """
    treffer = EXTENSION.match(text)
    return treffer.group("stem") if treffer else text


def segment_boxen(token_x: int, token_w: int, bars: Sequence[Tuple[int, int]]) -> List[Tuple[int, int]]:
    """The boxes between the measured separator bars, as (left, right) pixel edges.

    The bars are the only anchors a word box has. With as many bars measured as the
    text carries underscores, every part of the word sits in exactly one of these
    boxes - which is what makes a second reading of a single part possible at all.
    """
    grenzen = [int(token_x)]
    for links, rechts in bars:
        grenzen.extend((int(links), int(rechts) + 1))
    grenzen.append(int(token_x) + int(token_w))
    boxen = [(grenzen[index], grenzen[index + 1]) for index in range(0, len(grenzen), 2)]
    return [(links, rechts) for links, rechts in boxen if rechts > links]


def detect_sub_token_name(text: str, is_name_shape: Callable[[str], bool]) -> Optional[SubTokenName]:
    """The person name inside a file name, or None.

    A run of at least two consecutive name-shaped parts is a name ('Anna-Lena'
    and 'Fuchs'). One part alone is not enough: a document word next to a name
    ('Protokoll_KW45.pdf') would be a false alarm, and a single surname in a file
    name is a guess, not a proof.

    The name-shape test is the caller's: the engine owns it, and the reference uses
    the same rule the native engine uses.
    """
    if "_" not in text:
        return None
    parts = split_parts(text)
    if len(parts) < 2:
        return None
    geformt = [is_name_shape(part) for part, _start, _end in parts]
    best: List[int] = []
    run: List[int] = []
    for index, shaped in enumerate([*geformt, False]):
        if shaped:
            run.append(index)
            continue
        if len(run) >= 2 and len(run) > len(best):
            best = run
        run = []
    if not best:
        return None
    start = parts[best[0]][1]
    end = parts[best[-1]][2]
    if end <= start:
        return None
    return SubTokenName(start=start, end=end, text=text[start:end])


def _runs(mask: np.ndarray) -> List[Tuple[int, int]]:
    """The maximal runs of True in a boolean row, as (start, end) column indices."""
    if mask.size == 0:
        return []
    padded = np.concatenate(([False], mask, [False]))
    starts = np.where(~padded[:-1] & padded[1:])[0]
    ends = np.where(padded[:-1] & ~padded[1:])[0]
    return [(int(a), int(b) - 1) for a, b in zip(starts, ends)]


def find_separator_bars(
    pixels: np.ndarray, x: int, y: int, w: int, h: int
) -> List[Tuple[int, int]]:
    """The horizontal bars of the '_' separators inside a word box.

    Returns the bars as absolute (left, right) pixel edges, ordered from left to
    right. A bar is a run of ink below the baseline whose columns carry no ink
    above the baseline - that is what tells an underscore from the descender of
    a 'g' or a 'p', which sits below the baseline but always under its letter.
    """
    if pixels.ndim != 3 or pixels.shape[2] < 3:
        return []
    hoehe, breite = pixels.shape[:2]
    x0, y0 = max(0, int(x)), max(0, int(y))
    x1, y1 = min(breite, int(x) + int(w)), min(hoehe, int(y) + int(h))
    if x1 - x0 < MIN_BAR_PX or y1 - y0 < 4:
        return []
    ausschnitt = pixels[y0:y1, x0:x1, :3].astype(np.float32)
    hintergrund = np.median(ausschnitt.reshape(-1, 3), axis=0)
    tusche = np.abs(ausschnitt - hintergrund).max(axis=2) > INK_DELTA
    if not tusche.any():
        return []
    grundlinie = _grundlinie(tusche)
    if grundlinie + 1 >= tusche.shape[0]:
        return []
    band = tusche[grundlinie + 1 : grundlinie + 1 + DESCENDER_ROWS, :]
    above = tusche[:grundlinie, :]
    if not band.any():
        return []
    balken: List[Tuple[int, int]] = []
    for zeile in band:
        for start, end in _runs(zeile):
            # Inside the run, keep the columns that are free of ink above: that is
            # the separator, while the rest of the run belongs to a descender.
            frei = ~above[:, start : end + 1].any(axis=0)
            lauf_start = None
            for index, ist_frei in enumerate([*list(frei), False]):
                if ist_frei and lauf_start is None:
                    lauf_start = index
                elif not ist_frei and lauf_start is not None:
                    if index - lauf_start >= MIN_BAR_PX:
                        balken.append((x0 + start + lauf_start, x0 + start + index - 1))
                    lauf_start = None
    return _merge_bars(balken)


def _merge_bars(balken: Sequence[Tuple[int, int]]) -> List[Tuple[int, int]]:
    """Merge overlapping bars - an underscore is two pixels thick and shows up twice."""
    sortiert = sorted(balken)
    merged: List[Tuple[int, int]] = []
    for left, right in sortiert:
        if merged and left <= merged[-1][1] + 1:
            merged[-1] = (merged[-1][0], max(merged[-1][1], right))
            continue
        merged.append((left, right))
    return merged


def _grundlinie(tusche: np.ndarray) -> int:
    """The row the letters stand on.

    The row with the most ink is not it: the x-height band can carry more pixels
    than the baseline, and a wide underscore row can carry more than both. What
    separates the baseline is the number of separate strokes in the row - a line
    of letters is many small runs, a descender row is a handful.
    """
    runs = [len(_runs(row)) for row in tusche]
    if not runs:
        return 0
    maximum = max(runs)
    schwelle = max(2, (maximum + 1) // 2)
    grundlinie = -1
    for row, anzahl in enumerate(runs):
        if anzahl >= schwelle:
            grundlinie = row
    if grundlinie < 0:
        grundlinie = int(np.argmax(tusche.sum(axis=1)))
    return grundlinie


def sub_token_pixel_range(
    text: str,
    name: SubTokenName,
    bars: Sequence[Tuple[int, int]],
    token_x: int,
    token_w: int,
) -> Optional[Tuple[int, int]]:
    """The pixel range of the name inside its word, or None when it cannot be proven.

    The bars in the picture and the underscores in the text must match one to one;
    only then does the name sit between two known separators. A side that no
    separator anchors falls back to the word edge with a small margin.
    """
    trenner = [index for index, zeichen in enumerate(text) if zeichen == "_"]
    if len(trenner) != len(bars):
        return None
    links = token_x
    rechts = token_x + token_w
    davor = [index for index, position in enumerate(trenner) if position < name.start]
    danach = [index for index, position in enumerate(trenner) if position >= name.end]
    if davor:
        links = bars[davor[-1]][1] + 1
    else:
        links -= UNANCHORED_MARGIN_PX
    if danach:
        rechts = bars[danach[0]][0] - 1
    else:
        rechts += UNANCHORED_MARGIN_PX
    if rechts <= links:
        return None
    return links, rechts
