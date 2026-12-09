"""End-to-end in-RAM Redaction Pipeline orchestrator."""

from __future__ import annotations

import os
import re
import time
from dataclasses import dataclass
from pathlib import Path
from typing import List, Optional

import numpy as np
import psutil
from PIL import Image, ImageDraw

from src.pipeline.export_policy import promote_open_doubts_to_redact
from src.pipeline.memory_guard import SecurePixelBuffer, capture_screen_to_ram
from src.pipeline.ocr_engine import OCRToken, Stage1LayoutOCREngine
from src.pipeline.pii_classifier import GLiNERLayoutPIIClassifier, RedactionRegion
from src.pipeline.segment_reread import segment_leser

# Characters Windows rejects in file names, plus C0/C1 control characters.
_ILLEGAL_FILENAME_CHARS = re.compile(r'[\x00-\x1f\x7f<>:"/\\|?*]')
_WINDOWS_RESERVED_NAMES = {
    "con", "prn", "aux", "nul",
    *(f"com{i}" for i in range(1, 10)),
    *(f"lpt{i}" for i in range(1, 10)),
}
_MAX_FILENAME_STEM = 120
DEFAULT_OUTPUT_NAME = "privateshot_redacted"


@dataclass
class PipelineResult:
    tokens: List[OCRToken]
    regions: List[RedactionRegion]
    ocr_ms: float
    ner_ms: float
    total_ms: float
    rss_mb: float


@dataclass
class SaveReceipt:
    output_path: str
    redacted_count: int
    review_remaining_count: int
    raw_buffer_zeroed: bool


def sanitize_output_path(output_path: os.PathLike | str) -> Path:
    """Normalize a user-supplied save target to a writable, non-device `.png` path.

    Only the file name component is rewritten; the caller-provided directory is kept
    (a save dialog may legitimately point anywhere). Reserved Windows device names,
    control characters, trailing dots/spaces and a missing/incorrect suffix would
    otherwise make `Image.save` fail with an obscured OS error.
    """
    try:
        raw = os.fspath(output_path)
    except TypeError as exc:
        raise ValueError(f"Invalid output path: {output_path!r}") from exc
    if not raw or not str(raw).strip():
        raise ValueError("Output path must not be empty.")

    path = Path(raw)
    try:
        is_dir = path.is_dir()
    except OSError:
        # A name the OS cannot even stat (ENAMETOOLONG on POSIX) is rewritten below; on
        # Windows the probe for an over-long name simply returns False instead of raising.
        is_dir = False
    if is_dir:
        raise IsADirectoryError(f"Output path is a directory: {path}")

    name = _ILLEGAL_FILENAME_CHARS.sub("_", path.name)
    if path.suffix.lower() == ".png":
        stem = name[: -len(path.suffix)]
    else:
        # Keep the user's chosen name and append .png instead of silently replacing a
        # different extension (which could overwrite an unrelated file).
        stem = name
    stem = stem.strip(" .")
    if not stem:
        stem = DEFAULT_OUTPUT_NAME
    if stem.lower() in _WINDOWS_RESERVED_NAMES or stem.lower().split(".")[0] in _WINDOWS_RESERVED_NAMES:
        stem = f"ps_{stem}"
    stem = stem[:_MAX_FILENAME_STEM]

    parent = path.parent if str(path.parent) not in ("", ".") else Path(".")
    return parent / f"{stem}.png"


def _clip_region(region: RedactionRegion, width: int, height: int, padding: int) -> Optional[tuple]:
    """Return (x1, y1, x2, y2) clipped to the image, or None if nothing is paintable."""
    # A sub-token region (a name inside a file name) is bounded by pixel anchors: the
    # padding around a detected region would eat the separator and the file name.
    rand = 0 if region.sub_token else padding
    x1 = max(0, int(region.x) - rand)
    y1 = max(0, int(region.y) - rand)
    x2 = min(width, int(region.x) + int(region.w) + rand)
    y2 = min(height, int(region.y) + int(region.h) + rand)
    if x2 <= x1 or y2 <= y1:
        return None
    return x1, y1, x2, y2


class RedactionPipeline:
    """Closed, local-only screenshot PII redaction pipeline."""

    def __init__(self, models_dir: Path, intra_op_threads: int = 8):
        self.models_dir = Path(models_dir)
        self.ocr = Stage1LayoutOCREngine(self.models_dir, intra_op_threads=intra_op_threads)
        self.classifier = GLiNERLayoutPIIClassifier(
            self.models_dir, intra_op_threads=intra_op_threads
        )

    def capture_to_ram(self) -> SecurePixelBuffer:
        return capture_screen_to_ram()

    def analyze_buffer(
        self,
        sec_buf: SecurePixelBuffer,
        precomputed_tokens: Optional[List[OCRToken]] = None,
        enable_ip_address: bool = False,
    ) -> PipelineResult:
        t0 = time.perf_counter()
        if precomputed_tokens is None:
            tokens = self.ocr.run_on_buffer(sec_buf)
        else:
            tokens = precomputed_tokens
        t1 = time.perf_counter()
        # The file-name pass reads the boxes between the measured separators a second
        # time; it needs the pixels the tokens were read from.
        regions = self.classifier.classify(
            tokens,
            enable_ip_address=enable_ip_address,
            zweit_lesung=segment_leser(self.ocr, sec_buf.as_numpy()),
        )
        t2 = time.perf_counter()

        rss_mb = psutil.Process(os.getpid()).memory_info().rss / (1024 * 1024)
        return PipelineResult(
            tokens=tokens,
            regions=regions,
            ocr_ms=(t1 - t0) * 1000.0,
            ner_ms=(t2 - t1) * 1000.0,
            total_ms=(t2 - t0) * 1000.0,
            rss_mb=rss_mb,
        )

    @staticmethod
    def render_review_overlay(
        sec_buf: SecurePixelBuffer,
        regions: List[RedactionRegion],
        show_safe: bool = True,
    ) -> Image.Image:
        """Render non-destructive visual review overlay in RAM."""
        rgba = sec_buf.as_numpy()
        overlay = Image.fromarray(np.ascontiguousarray(rgba))
        if overlay.mode != "RGBA":
            overlay = overlay.convert("RGBA")
        draw = ImageDraw.Draw(overlay, "RGBA")
        width, height = overlay.size

        for r in regions:
            box = _clip_region(r, width, height, padding=2)
            if box is None:
                continue
            if r.action == "REDACT":
                draw.rectangle(list(box), fill=(220, 38, 38, 95), outline=(220, 38, 38, 255), width=2)
            elif r.action == "REVIEW":
                draw.rectangle(list(box), fill=(245, 158, 11, 80), outline=(217, 119, 6, 255), width=2)
            elif r.action == "SAFE" and show_safe:
                draw.rectangle(list(box), fill=(16, 185, 129, 35), outline=(16, 185, 129, 220), width=1)
        return overlay

    @staticmethod
    def commit_and_save_redacted_png(
        sec_buf: SecurePixelBuffer,
        regions: List[RedactionRegion],
        output_path: Path,
        padding: int = 4,
        promote_doubts: bool = False,
    ) -> SaveReceipt:
        """Burn solid #000000 redactions, save ONLY the redacted PNG, zero raw RAM buffer.

        `promote_doubts` resolves the open yellow REVIEW boxes the way the native
        engine does when the user answers the export question with "yes": every
        REVIEW region becomes a REDACT region before the burn. Without it the
        pixels of an undecided doubt stay readable in the written file.

        The raw pixel buffer is zeroized even when saving fails: an exception must never
        leave unredacted screenshot pixels resident in the process.
        """
        out_path = sanitize_output_path(output_path)
        pad = max(0, int(padding))
        if promote_doubts:
            promote_open_doubts_to_redact(regions)

        rgba = sec_buf.as_numpy()
        h, w = rgba.shape[0], rgba.shape[1]
        channels = rgba.shape[2]
        redacted_arr = np.array(rgba, copy=True, order="C")
        if channels == 3:
            redacted_arr = np.concatenate(
                [redacted_arr, np.full((h, w, 1), 255, dtype=redacted_arr.dtype)], axis=2
            )

        redacted_count = 0
        review_count = 0
        save_error: Optional[BaseException] = None
        try:
            for r in regions:
                if r.action == "REDACT":
                    box = _clip_region(r, w, h, pad)
                    if box is None:
                        continue
                    x1, y1, x2, y2 = box
                    redacted_arr[y1:y2, x1:x2, 0:3] = 0
                    redacted_arr[y1:y2, x1:x2, 3] = 255
                    redacted_count += 1
                elif r.action == "REVIEW":
                    review_count += 1

            out_path.parent.mkdir(parents=True, exist_ok=True)
            Image.fromarray(redacted_arr).save(str(out_path), format="PNG")
        except Exception as exc:
            save_error = exc
        finally:
            redacted_arr.fill(0)
            zeroed_ok = sec_buf.secure_zero()

        if not zeroed_ok:
            raise RuntimeError("Failed to verify zeroization of raw screenshot buffer.")
        if save_error is not None:
            raise RuntimeError(f"Saving redacted PNG failed ({out_path}): {save_error}") from save_error

        return SaveReceipt(
            output_path=str(out_path),
            redacted_count=redacted_count,
            review_remaining_count=review_count,
            raw_buffer_zeroed=True,
        )
