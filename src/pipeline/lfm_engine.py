"""LiquidAI d1-2B-ONNX System-1 engine: image encoding, marked-slot inference, scoring."""

from __future__ import annotations

import json
import math
from bisect import bisect_left
from pathlib import Path
from typing import Any

import numpy as np
import onnxruntime as ort
from PIL import Image
from tokenizers import Tokenizer

from src.pipeline.lfm_protocol import MAX_FRAME_PIXELS, sanitize_prompt_text

MIN_TEMPERATURE = 0.2
MAX_TEMPERATURE = 10.0
MAX_ENCODE_PIXELS = 512 * 512
MAX_CANDIDATES_PER_PASS = 40


def as_float(value: Any, default: float) -> float:
    """Calibration JSON is untrusted: non-numeric or non-finite values fall back."""
    try:
        result = float(value)
    except (TypeError, ValueError):
        return default
    return result if math.isfinite(result) else default


def calibrate_through(value: float, knots: list[list[float]] | None) -> float:
    if not knots:
        return value
    idx = bisect_left([raw for raw, _ in knots], value)
    if idx == 0:
        return float(knots[0][1])
    if idx == len(knots):
        return float(knots[-1][1])
    (a, pa), (b, pb) = knots[idx - 1], knots[idx]
    if abs(b - a) < 1e-12:
        return float(pb)
    return float(pa + (value - a) * (pb - pa) / (b - a))


def _escape_specials(text: str) -> str:
    return text.replace("<|", "<\u200b|")


def _valid_tables(raw: Any) -> dict[str, list[list[float]]]:
    """Calibration tables must be {name: [[x, y], ...]} with finite values."""
    if not isinstance(raw, dict):
        return {}
    tables: dict[str, list[list[float]]] = {}
    for name, knots in raw.items():
        if not isinstance(knots, list):
            continue
        clean: list[list[float]] = []
        for knot in knots:
            if isinstance(knot, (list, tuple)) and len(knot) == 2:
                try:
                    x, y = float(knot[0]), float(knot[1])
                except (TypeError, ValueError):
                    continue
                if math.isfinite(x) and math.isfinite(y):
                    clean.append([x, y])
        if clean:
            tables[str(name)] = sorted(clean)
    return tables


def fit_encode_size(width: int, height: int, max_pixels: int, factor: int = 32) -> tuple[int, int]:
    """Patch-aligned encode size that never upscales and never exceeds `max_pixels`.

    Degenerate aspect ratios (e.g. 100000x1) previously scaled *up* because the
    proportional factor went below 1 and the 32-pixel floor dominated; the long axis is
    now clamped to the pixel budget after proportional downscaling.
    """
    if width <= 0 or height <= 0:
        raise ValueError(f"Invalid image size {width}x{height}")
    max_pixels = max(factor * factor, int(max_pixels))
    w = max(factor, round(width / factor) * factor)
    h = max(factor, round(height / factor) * factor)
    if w * h <= max_pixels:
        return w, h

    scale = math.sqrt(max_pixels / (w * h))
    w2 = max(factor, math.floor(w * scale / factor) * factor)
    h2 = max(factor, math.floor(h * scale / factor) * factor)
    if w2 * h2 > max_pixels:
        if w2 >= h2:
            w2 = max(factor, (max_pixels // h2) // factor * factor)
        else:
            h2 = max(factor, (max_pixels // w2) // factor * factor)
    return w2, h2


class LfmD1SystemOneEngine:
    def __init__(self, model_dir: Path, threads: int = 8) -> None:
        self.model_dir = model_dir
        self.tok = Tokenizer.from_file(str(model_dir / "tokenizer.json"))
        cal_path = model_dir / "calibration.json"
        self.cal = json.loads(cal_path.read_text(encoding="utf-8")) if cal_path.is_file() else {}
        if not isinstance(self.cal, dict):
            raise RuntimeError("calibration.json must contain a JSON object")
        temps = self.cal.get("temperatures", {})
        raw_temp: Any = temps.get("noul", self.cal.get("default", 1.0)) if isinstance(temps, dict) else 1.0
        self.temp = min(MAX_TEMPERATURE, max(MIN_TEMPERATURE, as_float(raw_temp, 1.0)))
        self.tables = _valid_tables(self.cal.get("tables", {}))

        opts = ort.SessionOptions()
        opts.intra_op_num_threads = threads
        opts.graph_optimization_level = ort.GraphOptimizationLevel.ORT_ENABLE_ALL
        self.vis_sess = ort.InferenceSession(
            str(model_dir / "onnx" / "vision_encoder_q8.onnx"),
            opts,
            providers=["CPUExecutionProvider"],
        )
        self.dec_sess = ort.InferenceSession(
            str(model_dir / "onnx" / "decoder_q4.onnx"),
            opts,
            providers=["CPUExecutionProvider"],
        )
        self.yes_ids = [
            self.tok.encode(s, add_special_tokens=False).ids[0]
            for s in ("yes", "Yes", "YES")
            if len(self.tok.encode(s, add_special_tokens=False).ids) == 1
        ]
        self.no_ids = [
            self.tok.encode(s, add_special_tokens=False).ids[0]
            for s in ("no", "No", "NO")
            if len(self.tok.encode(s, add_special_tokens=False).ids) == 1
        ]
        if not self.yes_ids or not self.no_ids:
            raise RuntimeError(
                "tokenizer.json does not encode 'yes'/'no' as single tokens; "
                "the d1-2B slot protocol cannot be evaluated with this tokenizer."
            )
        self._num_groups: list[tuple[int, ...]] | None = None
        self.visual_fallback_disabled = False

    def _get_thousandths_groups(self) -> list[tuple[int, ...]]:
        if self._num_groups is not None:
            return self._num_groups
        groups: list[tuple[int, ...]] = []
        for k in range(1000):
            g: list[int] = []
            for form in (str(k), f" {k}"):
                ids = self.tok.encode(form, add_special_tokens=False).ids
                if len(ids) == 1 and ids[0] not in g:
                    g.append(ids[0])
            groups.append(tuple(g))
        self._num_groups = groups
        return groups

    def encode_image(self, rgb_img: Image.Image, max_pixels: int = MAX_ENCODE_PIXELS) -> np.ndarray:
        """Fast 256-token visual encoding (<1s CPU) after tight auto-crop onto active candidate region."""
        w, h = rgb_img.size
        if w <= 0 or h <= 0:
            raise ValueError(f"Invalid image size {w}x{h}")
        max_pixels = max(64 * 64, min(int(max_pixels), MAX_FRAME_PIXELS))
        factor = 32
        hb_px = max(factor, round(h / factor) * factor)
        wb_px = max(factor, round(w / factor) * factor)
        if hb_px * wb_px > max_pixels:
            # Only ever downscale: a degenerate aspect ratio must not upscale past the cap.
            beta = math.sqrt((h * w) / max_pixels)
            if beta > 1.0:
                hb_px = max(factor, math.floor(h / beta / factor) * factor)
                wb_px = max(factor, math.floor(w / beta / factor) * factor)
        im_r = rgb_img.resize((wb_px, hb_px), Image.Resampling.BICUBIC)
        arr = np.asarray(im_r, dtype=np.float32) / 255.0
        arr = (arr - 0.5) / 0.5
        chw = np.transpose(arr, (2, 0, 1))
        gh, gw = hb_px // 16, wb_px // 16
        hb, wb = gh // 2, gw // 2
        if hb == 0 or wb == 0:
            raise ValueError(f"Image {wb_px}x{hb_px} too small for patch encoding")
        patches = chw.reshape(3, hb, 2, 16, wb, 2, 16).transpose(1, 4, 2, 5, 0, 3, 6)
        patches = np.repeat(patches[:, :, :, :, :, None, :, :], 2, axis=5).reshape(hb, wb, 2, 2, 1536).astype(np.float32)
        return self.vis_sess.run(None, {"pixel_values": patches})[0]

    def _run_marked_slots(self, img_feats: np.ndarray, q_body: str, slot_names: list[str], after: str = "\n") -> np.ndarray:
        n_img_toks = int(img_feats.shape[0])
        media_str = "<|vision_start|>" + ("<|image|>" * n_img_toks) + "<|vision_end|>"
        prefix = f"<|startoftext|><|im_start|>user\n{media_str}"
        lead = "<think></think>"

        suffix = f"{_escape_specials(q_body)}<|im_end|>\n<|im_start|>assistant\n{lead}"
        slot_char_ends: list[int] = []
        for idx, nm in enumerate(slot_names):
            clean_nm = _escape_specials(nm)
            suffix += ("\n" if idx else "") + clean_nm + ":"
            slot_char_ends.append(len(suffix))

        if after:
            test_ids = self.tok.encode(suffix + after, add_special_tokens=False).ids
            if test_ids and self.tok.decode([test_ids[-1]]).rstrip().endswith(":"):
                suffix += after

        enc_suf = self.tok.encode(suffix, add_special_tokens=False)
        suf_ids = enc_suf.ids
        suf_offs = enc_suf.offsets
        slot_rel: list[int] = []
        for ch_end in slot_char_ends:
            matches = [i for i, (st, sp) in enumerate(suf_offs) if st <= ch_end - 1 < sp]
            idx_tok = matches[0] if matches else (len(suf_ids) - 1)
            slot_rel.append(idx_tok - len(suf_ids) + 1)

        full_enc = self.tok.encode(prefix + suffix, add_special_tokens=False)
        ids = full_enc.ids
        state_len = len(ids) - len(suf_ids)
        slot_pos = [len(ids) - 1 + r for r in slot_rel]

        input_ids = np.array([ids], dtype=np.int64)
        attn_mask = np.ones_like(input_ids, dtype=np.int64)
        pos_ids = np.arange(len(ids), dtype=np.int64)[None, :]
        q_ids = np.array([[-1] * state_len + [0] * (len(ids) - state_len)], dtype=np.int64)
        video_feats = np.zeros((0, 2048), dtype=np.float32)
        slot_positions = np.array(slot_pos, dtype=np.int64)

        return self.dec_sess.run(
            None,
            {
                "input_ids": input_ids,
                "attention_mask": attn_mask,
                "position_ids": pos_ids,
                "image_features": img_feats,
                "video_features": video_feats,
                "question_ids": q_ids,
                "slot_positions": slot_positions,
            },
        )[0]

    def _check_slot_rows(self, logits: np.ndarray, needed: int) -> None:
        if logits.ndim != 2 or int(logits.shape[0]) < needed:
            raise RuntimeError(
                f"decoder returned {getattr(logits, 'shape', None)} rows, expected at least {needed} slot rows"
            )

    def score_candidates(self, img_feats: np.ndarray, candidates: list[dict[str, Any]]) -> list[dict[str, Any]]:
        if not candidates:
            return []
        mult_knots = self.tables.get("multiple")

        # Deduplicate repeated candidate texts (e.g. 12 identical table status cells) so each unique phrase is scored once
        unique_reps: list[dict[str, Any]] = []
        rep_idx_of: list[int] = []
        key_to_rep: dict[tuple[str, str, bool], int] = {}
        for c in candidates:
            is_peer = str(c.get("ctx", "")).startswith("[tree/list peer")
            dedup_key = (str(c.get("kind", "unmarked")), str(c.get("text", "")).strip().lower(), is_peer)
            if dedup_key not in key_to_rep:
                key_to_rep[dedup_key] = len(unique_reps)
                unique_reps.append(c)
            rep_idx_of.append(key_to_rep[dedup_key])

        rep_probs: list[float] = [0.0] * len(unique_reps)
        chunk_sz = MAX_CANDIDATES_PER_PASS
        for c0 in range(0, len(unique_reps), chunk_sz):
            batch_cands = unique_reps[c0 : c0 + chunk_sz]
            c_map = {}
            for idx, c in enumerate(batch_cands):
                text = sanitize_prompt_text(c.get("text", ""))
                ctx = sanitize_prompt_text(c.get("ctx", ""), max_len=64)
                c_map[f"c{idx}"] = f"{text}  {ctx}" if ctx else text
            opts_lines = "\n".join(f"{json.dumps(k, ensure_ascii=False)}: {v}" for k, v in c_map.items())
            q_body = (
                "Look at the screenshot layout (tree views, employee lists, tables, forms) and classify each candidate span: "
                "is it a real human person's name (first/last name, comma-inverted 'Lastname, Firstname', rare surname, or right-clipped name like 'Mark-Peter Ja') "
                "that must be redacted as personal data? Note: candidates marked with '[tree/list peer of N persons]' sit at the exact same indentation as confirmed person names! "
                "Answer no for companies (GmbH/AG), cities, departments, UI buttons, or dummy placeholders (Testo/Tester).\n\n"
                f"Options:\n{opts_lines}\n\nReply with yes or no for each option."
            )
            slot_names = [json.dumps(k, ensure_ascii=False) for k in c_map]
            logits = self._run_marked_slots(img_feats, q_body, slot_names, after="\n")
            self._check_slot_rows(logits, len(batch_cands))

            for idx in range(len(batch_cands)):
                row = logits[idx]
                sy = max(float(row[i]) for i in self.yes_ids) / self.temp
                sn = max(float(row[i]) for i in self.no_ids) / self.temp
                m = max(sy, sn)
                raw_py = math.exp(sy - m) / (math.exp(sy - m) + math.exp(sn - m))
                rep_probs[c0 + idx] = calibrate_through(raw_py, mult_knots)

        results: list[dict[str, Any]] = []
        for cand, r_idx in zip(candidates, rep_idx_of):
            py = rep_probs[r_idx]
            out_item: dict[str, Any] = {
                "id": cand["id"],
                "x": cand["x"],
                "y": cand["y"],
                "w": cand["w"],
                "h": cand["h"],
                "text": cand["text"],
                "kind": cand.get("kind", "unmarked"),
                "prob": round(py, 4),
            }
            if "reg_idx" in cand:
                out_item["reg_idx"] = cand["reg_idx"]
            results.append(out_item)
        return results

    def detect_visual_boxes(self, img_feats: np.ndarray, img_w: int, img_h: int, max_boxes: int = 10) -> list[dict[str, Any]]:
        groups = self._get_thousandths_groups()
        if any(not g for g in groups):
            # Numeric read-out of the edge slots is impossible with this tokenizer: the
            # visual fallback is unavailable, but the caller must see that explicitly.
            self.visual_fallback_disabled = True
            return []
        q_body = (
            "Every real human person's full name (first and last name) visible in the picture.\n\n"
            "Every one of them, in reading order (left edge, then top). "
            "Present k is yes when there are at least k. "
            "Each edge is a number from 0 to 999, in thousandths of the picture: top and bottom from its top edge, "
            "left and right from its left edge. Reply with yes or no at each present, then its top, bottom, left and right."
        )
        slot_names = [
            f"{edge} {k}"
            for k in range(1, max_boxes + 1)
            for edge in ("present", "top", "bottom", "left", "right")
        ]
        logits = self._run_marked_slots(img_feats, q_body, slot_names, after="\n")
        self._check_slot_rows(logits, len(slot_names))
        found_knots = self.tables.get("found:boxes")
        out_boxes: list[dict[str, Any]] = []
        below = 1.0
        for b_idx in range(max_boxes):
            prow = logits[b_idx * 5]
            sy = max(float(prow[i]) for i in self.yes_ids) / self.temp
            sn = max(float(prow[i]) for i in self.no_ids) / self.temp
            m = max(sy, sn)
            raw_p = math.exp(sy - m) / (math.exp(sy - m) + math.exp(sn - m))
            p_found = min(below, calibrate_through(raw_p, found_knots))
            below = p_found
            if p_found < 0.50:
                break

            edges_frac: list[float] = []
            for e_off in range(1, 5):
                erow = logits[b_idx * 5 + e_off]
                scores = np.array([max(float(erow[tid]) for tid in grp) / self.temp for grp in groups], dtype=np.float64)
                exps = np.exp(scores - scores.max())
                probs = exps / exps.sum()
                csum = np.cumsum(probs)
                med_bin = max(0, min(999, int(np.searchsorted(csum, 0.5))))
                edges_frac.append(med_bin / 1000.0)

            top_f, bot_f, left_f, right_f = edges_frac
            if bot_f <= top_f or right_f <= left_f:
                continue
            bx = max(0, int(round(left_f * img_w)))
            by = max(0, int(round(top_f * img_h)))
            bw = min(img_w - bx, int(round((right_f - left_f) * img_w)))
            bh = min(img_h - by, int(round((bot_f - top_f) * img_h)))
            if bw >= 16 and 8 <= bh <= max(96, int(img_h * 0.22)):
                out_boxes.append(
                    {
                        "id": f"vbox_{b_idx}",
                        "x": bx,
                        "y": by,
                        "w": bw,
                        "h": bh,
                        "text": "<LFM Visueller Name>",
                        "kind": "visual_box",
                        "prob": round(p_found, 4),
                    }
                )
        return out_boxes
