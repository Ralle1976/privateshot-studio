"""IP token joining and Zweitlesung (isolated reread) for the opt-in IP protection layer.

This module extends the core ip_literals.py with:
1. Token joining across spaces/linebreaks (e.g., "192.0" + "2.5" -> "192.0.2.5")
2. Isolated reread (Zweitlesung) for tokens with unreadable/damaged characters
"""
from __future__ import annotations

import string
from typing import Callable, Optional

import numpy as np

from src.pipeline.ip_literals import (
    ZERO_LOOKALIKES,
    ip_address_kind,
    ip_token_kind,
)


def _looks_like_ip_fragment(text: str) -> bool:
    """Check if a token looks like an IP fragment (octets, hextets, dots, colons).

    This is used for joining adjacent tokens that form a complete IP address
    when combined (e.g., "192.0" + "2.5" -> "192.0.2.5").
    """
    if not text:
        return False
    # Allow digits, dots, colons, and zero lookalikes
    allowed = set(string.digits + ".:") | set(ZERO_LOOKALIKES)
    return all(ch in allowed for ch in text)


def join_spaced_ip(tokens: list[str]) -> Optional[tuple[str, int]]:
    """Join adjacent tokens that form an IPv4/IPv6 literal.

    Returns (joined_text, tokens_consumed) or None if no valid IP found.
    The joined text is validated with ip_address_kind.
    """
    if len(tokens) < 2:
        return None
    # Try windows of increasing size
    for window_size in range(2, min(len(tokens), 6) + 1):
        window = tokens[:window_size]
        # Check if all tokens in window look like IP fragments
        if not all(_looks_like_ip_fragment(t) for t in window):
            continue
        # Join without spaces
        joined = "".join(window)
        kind = ip_address_kind(joined)
        if kind is not None:
            return joined, window_size
    return None


def ip_token_kind_with_reread(
    clean: str,
    raw_text: str,
    before: str,
    line_tokens: list[str],
    token_idx: int,
    reread_fn: Optional[Callable[[np.ndarray, int, int], str]] = None,
    bgra: Optional[np.ndarray] = None,
    img_w: int = 0,
    img_h: int = 0,
    token_x: int = 0,
    token_y: int = 0,
    token_w: int = 0,
    token_h: int = 0,
) -> Optional[str]:
    """Extended IP token kind that supports:

    1. Token joining: adjacent tokens across spaces/linebreaks that form a complete IP.
    2. Zweitlesung (isolated reread): when a token has unreadable characters (U+FFFD or
       zero-lookalikes in suspicious positions), attempt an isolated reread of the
       token's crop using segment_reread logic.

    Args:
        clean: clean_word() output for this token
        raw_text: printed text of this token
        before: word before this token on the same line
        line_tokens: all clean tokens on the same line
        token_idx: index of this token in line_tokens
        reread_fn: optional callback (crop_bgra, w, h) -> text for isolated reread
        bgra, img_w, img_h, token_x, token_y, token_w, token_h: image data for reread

    Returns:
        "IPv4"/"IPv6" if address detected, None otherwise.
    """
    # First try the standard single-token check
    kind = ip_token_kind(clean, raw_text, before)
    if kind is not None:
        return kind

    # Try joining with adjacent tokens on the same line
    # Look back up to 2 tokens and forward up to 2 tokens
    max_window = 3
    start = max(0, token_idx - max_window + 1)
    end = min(len(line_tokens), token_idx + max_window)
    window = line_tokens[start:end]

    # Find position of our token in the window
    rel_idx = token_idx - start

    # Try windows that include our token
    for ws in range(2, min(len(window), 5) + 1):
        for w_start in range(max(0, rel_idx - ws + 1), min(rel_idx + 1, len(window) - ws + 1)):
            w_end = w_start + ws
            candidate_tokens = window[w_start:w_end]
            # Check if all tokens in window look like IP fragments
            if not all(_looks_like_ip_fragment(t) for t in candidate_tokens):
                continue
            joined = "".join(candidate_tokens)
            kind = ip_address_kind(joined)
            if kind is not None:
                return kind

    # Try Zweitlesung (isolated reread) for tokens with unreadable chars
    if reread_fn is not None and bgra is not None:
        # Check if token has U+FFFD or suspicious zero-lookalikes
        has_unreadable = "\ufffd" in raw_text or any(
            ch in ZERO_LOOKALIKES for ch in raw_text
        )
        if has_unreadable:
            # Try isolated reread at 1x and 2x scale
            for scale in (1.0, 2.0):
                # Build a crop around the token (similar to segment_reread)
                x0 = max(0, token_x - 20)
                y0 = max(0, token_y - 2)
                x1 = min(img_w, token_x + token_w + 20)
                y1 = min(img_h, token_y + token_h + 2)
                if x1 > x0 and y1 > y0:
                    crop_w = x1 - x0
                    crop_h = y1 - y0
                    # Extract crop
                    crop = bgra[y0:y1, x0:x1].copy()
                    if scale != 1.0:
                        import cv2
                        crop = cv2.resize(crop, (int(crop_w * scale), int(crop_h * scale)),
                                         interpolation=cv2.INTER_LINEAR)
                    reread_text = reread_fn(crop, crop.shape[1], crop.shape[0])
                    if reread_text:
                        kind = ip_token_kind(reread_text, reread_text, before)
                        if kind is not None:
                            return kind
    return None
