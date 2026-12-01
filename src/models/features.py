"""Runtime feature contract shared by the ONNX exporter and the live pipeline.

Deliberately dependency-light (numpy + Pillow only): the shipped pipeline modules
(`src/pipeline/*`) must never pull in the training stack (torch). Keeping the label
table and the glyph feature extractor here guarantees that the exporter and the
runtime use byte-identical definitions.
"""

from __future__ import annotations

from typing import List

import numpy as np
from PIL import Image

CLASS_LABELS: List[str] = [
    "NONE",                  # 0 -> SAFE
    "SAFE_FIRST_NAME_ONLY",  # 1 -> SAFE (First name alone is NOT personal data)
    "FULL_NAME",             # 2 -> REDACT
    "AMBIGUOUS_NAME",        # 3 -> REVIEW (Flagged for manual review)
    "EMAIL",                 # 4 -> REDACT
    "PHONE_NUMBER",          # 5 -> REDACT
    "SSN_TAX_ID",            # 6 -> REDACT
    "CREDIT_CARD",           # 7 -> REDACT
    "IBAN_ACCOUNT",          # 8 -> REDACT
    "STREET_ADDRESS",        # 9 -> REDACT
    "DATE_OF_BIRTH",         # 10 -> REDACT
    "API_KEY_SECRET",        # 11 -> REDACT
]

OCR_GLYPH_CHARS: List[str] = [chr(c) for c in range(33, 127)]  # 94 printable ASCII glyphs

REDACT_CLASS_IDS = {2, 4, 5, 6, 7, 8, 9, 10, 11}
REVIEW_CLASS_IDS = {3}
SAFE_CLASS_IDS = {0, 1}

GLYPH_FEATURE_DIM = 262


def extract_glyph_feature(
    crop: np.ndarray, line_top: int, line_bot: int, crop_y0: int, crop_y1: int
) -> np.ndarray:
    """Extract 16x16 normalized glyph + 6 line-relative geometry features (dim=262)."""
    if crop.size == 0:
        raise ValueError("Cannot extract glyph features from an empty crop")
    ch_im = Image.fromarray(np.clip(crop * 255.0, 0, 255).astype(np.uint8)).resize(
        (16, 16), Image.BILINEAR
    )
    vec = np.asarray(ch_im, dtype=np.float32).reshape(-1) / 255.0
    mx = float(vec.max())
    if mx > 1e-4:
        vec = vec / mx
    h, w = crop.shape[:2]
    line_h = max(float(line_bot - line_top + 1), 1.0)
    rel_y_top = (crop_y0 - line_top) / line_h
    rel_y_bot = (crop_y1 - line_top) / line_h
    norm_w = min(w / line_h, 2.0) / 2.0
    norm_h = min(h / line_h, 1.5) / 1.5
    aspect = min(w / max(float(h), 1.0), 3.0) / 3.0
    ink = float(crop.mean())
    meta = np.array(
        [rel_y_top, rel_y_bot, norm_w, norm_h, aspect, ink], dtype=np.float32
    )
    return np.concatenate([vec, meta])


# Backwards-compatible private alias (older call sites / benchmarks).
_extract_glyph_feature = extract_glyph_feature
