"""Repairs at the glyph layer: split fused glyph runs, un-confuse thin strokes.

At 14px app-screenshot body size the recognizer fuses neighbouring glyphs into one
run ("rt" as a single 10px run) and confuses bare vertical bars ("l" -> "|",
dotless i -> "I"). The native engine (src/native/privateshot_inference.cpp) keeps
every run whole; the reference pipeline repairs fused pairs here at the glyph
layer so that names like "Claudia Zimmermann" read as "C|audia" or "Kenan Yilmaz"
read as "YI|m=" survive as complete, matchable tokens.
"""

from __future__ import annotations

from typing import Callable, List, Optional, Tuple

import numpy as np

from src.models.features import OCR_GLYPH_CHARS, _extract_glyph_feature

MIN_SPLIT_WIDTH_PX = 8
SPLIT_WIDTH_FACTOR = 1.2
TAL_RATIO = 0.35
NEVER_SPLIT_WHOLE = "w"


def _glyph_tal_position(char_cols: np.ndarray) -> Optional[int]:
    """Split column inside a run: centre of its deepest ink valley.

    Plateaus split at their centre; None when no valley is deep enough (<=
    TAL_RATIO of the run's peak ink) to separate two glyphs.
    """
    peak = int(char_cols.max()) if len(char_cols) else 0
    if peak == 0:
        return None
    if int(char_cols.min()) > TAL_RATIO * peak:
        return None
    deepest = int(char_cols.min())
    plateau = np.where(char_cols == deepest)[0]
    tal = int((int(plateau.min()) + int(plateau.max()) + 1) // 2)
    if tal <= 0 or tal >= len(char_cols):
        return None
    return tal


def repair_bar_and_caps_i(text: str) -> str:
    """Repair thin-stroke glyph confusions inside a word ("C|audia", "YIlmaz").

    At 14px body size "l" is a bare vertical bar and loses its distinction from
    "|" and "I" once sub-pixel rendering blurs it. Edge characters are left alone
    (clean_word strips border punctuation anyway). Interior bars become "l" next
    to a lowercase letter, "I" between uppercase letters; bars next to digits
    stay untouched (numeric fragments merge separately). A second pass turns an
    interior "I" with a lowercase neighbour into "i" ("YIlmaz" -> "Yilmaz"), but
    only for purely alphabetic words: in mixed tokens a caps-"I" can be part of a
    secret, and rewriting characters there would corrupt pattern evidence.
    """
    if len(text) < 3:
        return text
    inner = text[1:-1]
    if "|" not in inner and "I" not in inner:
        return text
    chars = list(text)
    for pos in range(1, len(chars) - 1):
        if chars[pos] != "|":
            continue
        nachbarn = (chars[pos - 1], chars[pos + 1])
        if any(n.islower() for n in nachbarn):
            chars[pos] = "l"
        elif all(n.isupper() for n in nachbarn):
            chars[pos] = "I"
    if not "".join(chars).isalpha():
        return "".join(chars)
    for pos in range(1, len(chars) - 1):
        if chars[pos] == "I" and (chars[pos - 1].islower() or chars[pos + 1].islower()):
            chars[pos] = "i"
    return "".join(chars)


def split_wide_glyph_run(
    ganz_feat: np.ndarray,
    word_diff: np.ndarray,
    char_mask: np.ndarray,
    run: Tuple[int, int],
    char_cols: np.ndarray,
    med_breite: float,
    ly0: int,
    ly1: int,
    classify: Callable[[np.ndarray], Tuple[int, float]],
) -> Optional[List[np.ndarray]]:
    """Arbiter for fused glyph runs: split at the deepest valley only when the
    halves classify with strictly higher mean confidence than the whole run.

    Valley profiles alone cannot decide - "m" and "w" dip exactly like fused pairs
    do - so the classifier arbitrates, with one verdict it does not get to make: a
    "w" is never torn. It has no inner valley that separates two glyphs; the cut
    lands on its middle peak and the halves read as "~" and "v", which hides a
    label from the label-value rule ("Passwort:" -> "Pass~vort:" on Windows Segoe
    UI 18px, so the secret behind it stayed readable). Measured over the app-capture
    and 30-scene torture corpora, that tear is the only one of its kind: every
    other wide run arbitrates as before. Returns the part features when the split
    wins, else None.
    """
    cx0_rel, cx1_rel = run
    breite = cx1_rel - cx0_rel
    if breite < MIN_SPLIT_WIDTH_PX or breite < SPLIT_WIDTH_FACTOR * med_breite:
        return None
    tal_rel = _glyph_tal_position(char_cols)
    if tal_rel is None:
        return None
    absolute = cx0_rel + tal_rel
    linke = _find_runs(char_mask[:, cx0_rel:absolute])
    rechte = _find_runs(char_mask[:, absolute:cx1_rel])
    teile = [(cx0_rel + s, cx0_rel + e) for s, e in linke] + [
        (absolute + s, absolute + e) for s, e in rechte
    ]
    if len(teile) < 2:
        return None
    teil_feats = []
    for tx0, tx1 in teile:
        ergebnis = _crop_glyph(word_diff, char_mask, tx0, tx1, ly0)
        if ergebnis is None:
            return None
        crop, y0, y1 = ergebnis
        if crop.size == 0:
            return None
        teil_feats.append(_extract_glyph_feature(
            crop, line_top=ly0, line_bot=ly1 - 1, crop_y0=ly0 + y0, crop_y1=ly0 + y1 - 1,
        ))
    ganz = classify(ganz_feat)
    if OCR_GLYPH_CHARS[ganz[0]] == NEVER_SPLIT_WHOLE:
        return None
    teil_confs = [classify(f)[1] for f in teil_feats]
    if sum(teil_confs) / len(teil_confs) > ganz[1]:
        return teil_feats
    return None



def _find_runs(mask: np.ndarray) -> List[Tuple[int, int]]:
    """Ink column runs [start, end) of a word-crop mask, bridging hairline gaps."""
    m = mask.sum(axis=0) > 0
    padded = np.concatenate(([False], m, [False]))
    starts = np.where(~padded[:-1] & padded[1:])[0]
    ends = np.where(padded[:-1] & ~padded[1:])[0]
    return [(int(s), int(e)) for s, e in zip(starts, ends)]


def _crop_glyph(
    word_diff: np.ndarray,
    char_mask: np.ndarray,
    x0_rel: int,
    x1_rel: int,
    ly0: int,
) -> Optional[Tuple[np.ndarray, int, int]]:
    """Diff-energy crop of one run plus its relative ink rows (for the geometry).

    Returns None for empty crops (no ink in the columns).
    """
    rows = np.where(char_mask[:, x0_rel:x1_rel].sum(axis=1) > 0)[0]
    if len(rows) == 0:
        return None
    y0, y1 = int(rows.min()), int(rows.max()) + 1
    return word_diff[y0:y1, x0_rel:x1_rel], y0, y1
