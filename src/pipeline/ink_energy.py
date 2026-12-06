"""Foreground ink energy of an RGB screen buffer on the scale the OCR thresholds expect.

Screenshots carry two kinds of text. Grayscale anti-aliasing shades every channel alike.
Sub-pixel rendering (ClearType) spreads a thin stem over two pixel columns and gives each
column its own colour fringe. A per-channel maximum turns both fringes into full stems, so
glyphs read twice as wide and lines collapse into garbage. Plain luminance sums the fringes
back into one stem, but at full contrast both columns still pass the glyph threshold.

The energy here is luminance, scaled down by the luminance share of the per-channel peak -
and only where the local contrast is high enough for a discounted fringe to stay above the
ink threshold.
"""

from __future__ import annotations

import numpy as np

# Rec.601 luma weights.
_LUMA = np.array([0.299, 0.587, 0.114], dtype=np.float32)
# Window over which a pixel's neighbourhood is assumed to contain full coverage of every channel.
_PEAK_RADIUS = 4
# Local contrast (energy units) between which the fringe discount fades in. Below the lower
# bound a discounted fringe would drop under the ink threshold (0.34) and the stem vanish.
_DISCOUNT_FROM = 1.0
_DISCOUNT_FULL = 1.4
_EPS = 1e-3


def tile_median_energy(gray: np.ndarray, tile: int = 16) -> np.ndarray:
    """4-neighbor min-tile-median foreground energy map without boundary halos.

    Values are the distance from the local background on the engine's scale (ink threshold
    0.34, glyph threshold 0.44). Full-contrast text exceeds 1.0; callers clip where needed.
    """
    h, w = gray.shape
    pad_h = (tile - (h % tile)) % tile
    pad_w = (tile - (w % tile)) % tile
    padded = np.pad(gray, ((0, pad_h), (0, pad_w)), mode="edge")
    ph, pw = padded.shape
    gh, gw = ph // tile, pw // tile
    blocks = (
        padded.reshape(gh, tile, gw, tile)
        .transpose(0, 2, 1, 3)
        .reshape(gh, gw, tile * tile)
    )
    med = np.median(blocks, axis=2)
    bgs = [
        med,
        np.roll(med, -1, axis=0),
        np.roll(med, 1, axis=0),
        np.roll(med, -1, axis=1),
        np.roll(med, 1, axis=1),
    ]
    gb = padded.reshape(gh, tile, gw, tile)
    min_d = np.min([np.abs(gb - b[:, None, :, None]) for b in bgs], axis=0).reshape(ph, pw)
    return min_d[:h, :w] / 145.0


def _local_max(a: np.ndarray, radius: int) -> np.ndarray:
    """Separable (2*radius+1)-wide maximum filter with replicated edges."""
    h, w = a.shape
    padded = np.pad(a, radius, mode="edge")
    rows = padded[radius : radius + h, :].copy()
    for d in range(1, radius + 1):
        np.maximum(rows, padded[radius + d : radius + d + h, :], out=rows)
        np.maximum(rows, padded[radius - d : radius - d + h, :], out=rows)
    out = rows[:, radius : radius + w].copy()
    for d in range(1, radius + 1):
        np.maximum(out, rows[:, radius + d : radius + d + w], out=out)
        np.maximum(out, rows[:, radius - d : radius - d + w], out=out)
    return out


def compute_text_energy(rgb: np.ndarray, tile: int = 16) -> np.ndarray:
    """Ink energy in [0, 1] for an HxWx3 float buffer; never above the luminance energy.

    Wherever the channels carry the same coverage (grayscale text of any colour) the share is
    1 and the result is the plain luminance energy. A ClearType fringe is scaled down to its
    luminance share of the neighbourhood's per-channel peak, so a stem split over two columns
    passes the glyph threshold once instead of twice. Text softer than 1.4 keeps the plain
    luminance energy.
    """
    lum = tile_median_energy(rgb @ _LUMA, tile)
    channels = [tile_median_energy(rgb[:, :, c], tile) for c in range(3)]
    peak = np.maximum(np.maximum(channels[0], channels[1]), channels[2])
    peak_max = np.zeros_like(lum)
    luma_max = np.zeros_like(lum)
    for weight, channel in zip(_LUMA, channels):
        local = _local_max(channel, _PEAK_RADIUS)
        np.maximum(peak_max, local, out=peak_max)
        luma_max += weight * local
    # The maximum filter commutes with the per-channel maximum, so peak_max already is the
    # neighbourhood's per-channel peak the contrast gate is taken from.
    share = np.minimum(lum * peak_max / (np.maximum(peak, _EPS) * np.maximum(luma_max, _EPS)), 1.0)
    gate = np.clip((peak_max - _DISCOUNT_FROM) / (_DISCOUNT_FULL - _DISCOUNT_FROM), 0.0, 1.0)
    return np.clip(lum * (1.0 - gate * (1.0 - share)), 0.0, 1.0)
