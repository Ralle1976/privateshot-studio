"""Stage-1 Layout-Preserving OCR Engine (in-RAM, ONNX Runtime CPUExecutionProvider).

Processes raw RGBA pixel buffers directly in memory without writing to disk:
1. Polarity-invariant ink energy (4-neighbor tile-median background, luminance with a
   sub-pixel fringe discount; handles light, dark, and colored UI panels with zero
   panel-border artifacts).
2. UI border/divider suppression so box borders never merge text lines.
3. Spatial line, column-segment, word, and character segmentation with layout
   block_id and line_id grouping.
4. Batched character recognition via `models/ocr_patch_recognizer.onnx` loaded
   from memory bytes (SHA-256 verified against `model_manifest.json`).
"""

from __future__ import annotations

from dataclasses import dataclass, field
from pathlib import Path
from typing import List, Tuple

import numpy as np
import onnxruntime as ort

from src.models.features import OCR_GLYPH_CHARS, _extract_glyph_feature
from src.pipeline.glyph_repair import repair_bar_and_caps_i, split_wide_glyph_run
from src.pipeline.ink_energy import compute_text_energy
from src.pipeline.memory_guard import SecurePixelBuffer
from src.pipeline.model_manifest import (
    ModelManifestError,
    load_model_manifest,
    resolve_model_path,
    verify_model_digest,
)
from src.pipeline.name_in_filename import find_separator_bars


@dataclass
class OCRToken:
    token_id: int
    text: str
    x: int
    y: int
    w: int
    h: int
    confidence: float
    line_id: int
    block_id: int
    container_id: int = 0
    # The horizontal bars of the '_' separators inside the word box (absolute pixel
    # edges). Only words that carry an underscore have them: they are the anchors for
    # a name that sits inside a file name.
    sep_bars: List[Tuple[int, int]] = field(default_factory=list)

    @property
    def x2(self) -> int:
        return self.x + self.w

    @property
    def y2(self) -> int:
        return self.y + self.h

    @property
    def cy(self) -> float:
        return self.y + 0.5 * self.h


def _strip_border_lines(mask: np.ndarray) -> np.ndarray:
    """Suppress long thin horizontal/vertical UI borders so forms/tables stay crisp."""
    cleaned = mask.copy()
    row_sums = cleaned.sum(axis=1)
    for y in np.where(row_sums > 120)[0]:
        row = cleaned[y]
        padded = np.concatenate(([False], row, [False]))
        starts = np.where(~padded[:-1] & padded[1:])[0]
        ends = np.where(padded[:-1] & ~padded[1:])[0]
        for s, e in zip(starts, ends):
            if e - s >= 70:
                cleaned[y, s:e] = False

    col_sums = cleaned.sum(axis=0)
    for x in np.where(col_sums > 80)[0]:
        col = cleaned[:, x]
        padded = np.concatenate(([False], col, [False]))
        starts = np.where(~padded[:-1] & padded[1:])[0]
        ends = np.where(padded[:-1] & ~padded[1:])[0]
        for s, e in zip(starts, ends):
            if e - s >= 60:
                cleaned[s:e, x] = False
    return cleaned


def _find_1d_runs(active: np.ndarray, min_gap: int = 1, min_len: int = 1) -> List[Tuple[int, int]]:
    """Find [start, end) runs in a 1D boolean array, bridging gaps < min_gap."""
    n = len(active)
    if n == 0 or not np.any(active):
        return []
    padded = np.concatenate(([False], active, [False]))
    starts = np.where(~padded[:-1] & padded[1:])[0]
    ends = np.where(padded[:-1] & ~padded[1:])[0]

    merged: List[List[int]] = []
    for s, e in zip(starts, ends):
        if merged and (int(s) - merged[-1][1]) < min_gap:
            merged[-1][1] = int(e)
        else:
            merged.append([int(s), int(e)])

    return [(s, e) for s, e in merged if (e - s) >= min_len]


def _is_numeric_or_code_frag(text: str) -> bool:
    if not text:
        return False
    has_digit = any(c.isdigit() for c in text)
    if has_digit:
        return True
    return text in {"+", "-", "/", "|"}


def _merge_split_numeric_tokens(tokens: List[OCRToken]) -> List[OCRToken]:
    """Rejoin phone numbers, IBANs, or IDs split by narrow glyph side-bearings (e.g. '1')."""
    if len(tokens) <= 1:
        return tokens
    out: List[OCRToken] = [tokens[0]]
    for tok in tokens[1:]:
        prev = out[-1]
        gap = tok.x - prev.x2
        if (
            prev.line_id == tok.line_id
            and prev.block_id == tok.block_id
            and 0 <= gap <= 5
            and _is_numeric_or_code_frag(prev.text)
            and _is_numeric_or_code_frag(tok.text)
            and not prev.text.endswith(":")
        ):
            nx2 = max(prev.x2, tok.x2)
            ny1 = min(prev.y, tok.y)
            ny2 = max(prev.y2, tok.y2)
            out[-1] = OCRToken(
                token_id=prev.token_id,
                text=prev.text + tok.text,
                x=prev.x,
                y=ny1,
                w=nx2 - prev.x,
                h=ny2 - ny1,
                confidence=min(prev.confidence, tok.confidence),
                line_id=prev.line_id,
                block_id=prev.block_id,
                container_id=prev.container_id,
            )
        else:
            out.append(tok)
    for idx, t in enumerate(out):
        t.token_id = idx
    return out


class Stage1LayoutOCREngine:
    """In-memory Stage-1 Layout OCR powered by ONNX Runtime (CPUExecutionProvider)."""

    def __init__(self, models_dir: Path, intra_op_threads: int = 8):
        self.models_dir = Path(models_dir)
        manifest_path = self.models_dir / "model_manifest.json"
        try:
            manifest = load_model_manifest(self.models_dir)
            ocr_meta = manifest["models"]["paddleocr_vl_stage1"]
            # The manifest names the file: it must not point outside the model directory.
            onnx_path = resolve_model_path(self.models_dir, ocr_meta["file"])
            expected = str(ocr_meta["sha256"]).lower()
        except (ModelManifestError, KeyError, TypeError) as exc:
            raise ModelManifestError(f"Invalid OCR model manifest at {manifest_path}: {exc}") from exc
        model_bytes = onnx_path.read_bytes()
        verify_model_digest(model_bytes, expected, "OCR")

        opts = ort.SessionOptions()
        opts.intra_op_num_threads = max(1, int(intra_op_threads))
        opts.inter_op_num_threads = 1
        opts.graph_optimization_level = ort.GraphOptimizationLevel.ORT_ENABLE_ALL

        self.session = ort.InferenceSession(
            model_bytes, sess_options=opts, providers=["CPUExecutionProvider"]
        )
        self.input_name = self.session.get_inputs()[0].name

    def _classify_glyph(self, feat: np.ndarray) -> Tuple[int, float]:
        """Classify one glyph feature vector inline (used by the split arbiter)."""
        logits = self.session.run(None, {self.input_name: feat[None, :].astype(np.float32)})[0][0]
        shifted = logits - np.max(logits)
        p = np.exp(shifted) / np.sum(np.exp(shifted))
        best = int(np.argmax(p))
        return best, float(p[best])

    def run_on_buffer(
        self,
        sec_buf: SecurePixelBuffer,
        max_chars: int = 4500,
    ) -> List[OCRToken]:
        """Extract layout-grouped OCR tokens directly from RAM pixel buffer."""
        rgba = sec_buf.as_numpy()
        # Luminance with the sub-pixel (ClearType) fringe discount; grayscale text of any
        # colour keeps the plain luminance energy.
        diff = sec_buf.register_scratch(compute_text_energy(rgba[:, :, :3].astype(np.float32)))

        fg_mask = _strip_border_lines(diff > 0.34)
        row_has_ink = fg_mask.sum(axis=1) >= 2
        y_lines = _find_1d_runs(row_has_ink, min_gap=3, min_len=5)

        char_feats: List[np.ndarray] = []
        word_specs: List[Tuple[int, int, int, int, int, int, int]] = []

        line_counter = 0
        for y0, y1 in y_lines:
            line_h = y1 - y0
            if line_h > 48 or line_h < 5:
                continue

            strip_mask = fg_mask[y0:y1, :]
            col_ink = strip_mask.sum(axis=0) > 0
            block_runs = _find_1d_runs(col_ink, min_gap=24, min_len=2)

            for b_idx, (bx0, bx1) in enumerate(block_runs):
                sub_mask = strip_mask[:, bx0:bx1]
                sub_rows = np.where(sub_mask.sum(axis=1) > 0)[0]
                if len(sub_rows) == 0:
                    continue
                ly0 = y0 + int(sub_rows.min())
                ly1 = y0 + int(sub_rows.max()) + 1
                local_h = ly1 - ly0
                if local_h < 5 or local_h > 44:
                    continue

                word_gap = max(4, min(5, int(round(local_h * 0.28))))
                local_col_ink = fg_mask[ly0:ly1, bx0:bx1].sum(axis=0) > 0
                word_runs = _find_1d_runs(local_col_ink, min_gap=word_gap, min_len=1)

                line_id = line_counter
                block_id = b_idx
                for wx0_rel, wx1_rel in word_runs:
                    wx0 = bx0 + wx0_rel
                    wx1 = bx0 + wx1_rel
                    word_mask = fg_mask[ly0:ly1, wx0:wx1]
                    word_diff = diff[ly0:ly1, wx0:wx1]

                    wy_rows = np.where(word_mask.sum(axis=1) > 0)[0]
                    if len(wy_rows) == 0:
                        continue
                    tight_y0 = ly0 + int(wy_rows.min())
                    tight_y1 = ly0 + int(wy_rows.max()) + 1

                    char_mask = word_diff > 0.44
                    char_runs = _find_1d_runs(char_mask.sum(axis=0) > 0, min_gap=1, min_len=1)
                    if not char_runs:
                        char_mask = word_mask
                        char_runs = _find_1d_runs(char_mask.sum(axis=0) > 0, min_gap=1, min_len=1)

                    run_breiten = [e - s for s, e in char_runs]
                    med_breite = float(np.median(run_breiten)) if run_breiten else 0.0

                    added_chars = 0
                    for cx0_rel, cx1_rel in char_runs:
                        if len(char_feats) >= max_chars:
                            break
                        cm = char_mask[:, cx0_rel:cx1_rel]
                        cy_idx = np.where(cm.sum(axis=1) > 0)[0]
                        if len(cy_idx) == 0:
                            continue
                        cy0_rel = int(cy_idx.min())
                        cy1_rel = int(cy_idx.max())
                        crop = word_diff[cy0_rel : cy1_rel + 1, cx0_rel:cx1_rel]
                        if crop.size == 0:
                            continue
                        ganz_feat = _extract_glyph_feature(
                            crop,
                            line_top=ly0,
                            line_bot=ly1 - 1,
                            crop_y0=ly0 + cy0_rel,
                            crop_y1=ly0 + cy1_rel,
                        )
                        # Split arbiter: wide runs with a deep valley may be fused
                        # glyph pairs ("rt" as one run). The classifier arbitrates:
                        # accept only when the halves read more confidently - and
                        # never a whole read as a "w".
                        teile = split_wide_glyph_run(
                            ganz_feat, word_diff, char_mask,
                            (cx0_rel, cx1_rel), cm.sum(axis=0),
                            med_breite, ly0, ly1, self._classify_glyph,
                        )
                        if teile is not None:
                            char_feats.extend(teile)
                            added_chars += len(teile)
                            continue
                        char_feats.append(ganz_feat)
                        added_chars += 1
                    if added_chars > 0:
                        word_specs.append(
                            (wx0, tight_y0, wx1 - wx0, tight_y1 - tight_y0, line_id, block_id, added_chars)
                        )
                line_counter += 1

        if not char_feats:
            return []

        batch = sec_buf.register_scratch(np.asarray(char_feats, dtype=np.float32))
        logits = self.session.run(None, {self.input_name: batch})[0]
        shifted = logits - np.max(logits, axis=1, keepdims=True)
        exp_l = np.exp(shifted)
        probs = exp_l / np.sum(exp_l, axis=1, keepdims=True)
        pred_ids = np.argmax(probs, axis=1)
        pred_confs = np.max(probs, axis=1)

        tokens: List[OCRToken] = []
        cursor = 0
        for tok_id, (x, y, w, h, lid, bid, n_ch) in enumerate(word_specs):
            ch_ids = pred_ids[cursor : cursor + n_ch]
            ch_confs = pred_confs[cursor : cursor + n_ch]
            cursor += n_ch
            text = repair_bar_and_caps_i("".join(OCR_GLYPH_CHARS[int(i)] for i in ch_ids))
            conf = float(np.mean(ch_confs)) if len(ch_confs) else 0.0
            tokens.append(
                OCRToken(
                    token_id=tok_id,
                    text=text,
                    x=x,
                    y=y,
                    w=w,
                    h=h,
                    confidence=conf,
                    line_id=lid,
                    block_id=bid,
                    container_id=bid,
                )
            )
        # The bars belong to the token that survives: the merge joins two tokens into
        # one box, and a merged token built from scratch would carry no bars - the
        # file-name rule would then never run on it. The native engine measures the
        # merged tokens (privateshot_inference.cpp), the reference has to do the same.
        return _annotate_separator_bars(_merge_split_numeric_tokens(tokens), rgba)


def _annotate_separator_bars(tokens: List[OCRToken], rgba: np.ndarray) -> List[OCRToken]:
    """The separator bars of the '_' in a word: the anchors for a name in a file name.

    Only words that carry an underscore are measured - the ink analysis needs the box
    of the word, and a word without a separator has no sub-word name to place.
    """
    for tok in tokens:
        if "_" not in tok.text or tok.w <= 0 or tok.h <= 0:
            continue
        tok.sep_bars = find_separator_bars(rgba, tok.x, tok.y, tok.w, tok.h)
    return tokens
