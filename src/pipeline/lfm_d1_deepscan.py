"""Offline RAM-piped Liquid AI d1-2B-ONNX Multimodal System-1 Deep-Scan Worker.

- Offline: `offline_firewall_lock()` blocks the Python-level socket/DNS/HTTP surface
  before any image or token data is touched. Native-library egress cannot be intercepted
  from Python, which is why the shipped binary additionally proves a network-DLL-free
  import table (see tests and `PrivateShot.exe --inspect-resources`).
- Zero temp files: reads a binary frame (width, height, meta_len, raw BGRA bytes, JSON
  metadata) directly from the stdin RAM pipe, runs single-pass inference
  (`output_tokens = 0`) on `CPUExecutionProvider`, and zeroes pixel *and* OCR-metadata
  buffers in a `finally` block so they are wiped even on error.
- Emits UTF-8 JSON (`{"ok": true|false, ...}`) for every outcome, including failures.
- Optional d1-2B model; when absent the process reports `{"ok": false, "error": ...}`.
"""

from __future__ import annotations

import json
import sys
import time
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[2]
if (ROOT / "src" / "pipeline").is_dir() and str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from src.pipeline.lfm_protocol import (  # noqa: E402
    MAX_FRAME_PIXELS,
    FrameError,
    find_d1_model_dir,
    offline_firewall_lock,
    parse_frame_header,
    read_exact,
    verify_model_dir_files,
    write_utf8_json,
)

MODEL_NOT_FOUND = (
    "d1-2B-ONNX model not found in %LOCALAPPDATA%\\PrivateShot\\models\\d1-2B-ONNX"
)


def _fail(error: str, exit_code: int = 2) -> int:
    write_utf8_json({"ok": False, "error": error})
    return exit_code


def run_self_check() -> int:
    model_dir = find_d1_model_dir()
    if model_dir is None:
        return _fail(MODEL_NOT_FOUND, exit_code=1)
    problems = verify_model_dir_files(model_dir)
    if problems:
        return _fail("model integrity check failed: " + "; ".join(problems[:4]), exit_code=1)

    with offline_firewall_lock():
        lock_enforced = True
        try:
            import socket

            socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            lock_enforced = False
        except Exception:
            pass
        if not lock_enforced:
            return _fail("offline firewall lock is not enforced", exit_code=1)

        from src.pipeline.lfm_engine import LfmD1SystemOneEngine

        eng = LfmD1SystemOneEngine(model_dir, threads=4)
        vis_prov = eng.vis_sess.get_providers()
        dec_prov = eng.dec_sess.get_providers()

    ok = vis_prov == ["CPUExecutionProvider"] and dec_prov == ["CPUExecutionProvider"]
    write_utf8_json(
        {
            "ok": ok,
            "model_dir": str(model_dir),
            "providers": dec_prov,
            "offline_lock": lock_enforced,
            "temp_tokens": eng.temp,
        }
    )
    return 0 if ok else 1


def _decode_request(width: int, height: int, bgra: bytearray, meta: bytearray) -> dict[str, Any]:
    from src.pipeline.lfm_candidates import norm_regions, norm_tokens

    payload = json.loads(bytes(meta).decode("utf-8"))
    if not isinstance(payload, dict):
        raise FrameError("metadata must be a JSON object")
    return {
        "tokens": norm_tokens(payload.get("tokens", [])),
        "regions": norm_regions(payload.get("regions", [])),
        "force_visual_boxes": bool(payload.get("force_visual_boxes", False)),
    }


def run_single_stdin_request() -> int:
    bgra_bytes = bytearray()
    meta_bytes = bytearray()
    try:
        # Cheap validation first: a malformed frame is rejected before any model lookup
        # or allocation, and always with a JSON answer.
        try:
            width, height, meta_len = parse_frame_header(read_exact(sys.stdin.buffer, 12))
            bgra_len = width * height * 4
            if bgra_len > MAX_FRAME_PIXELS * 4:
                raise FrameError("frame exceeds pixel budget")
        except FrameError as exc:
            return _fail(str(exc))

        model_dir = find_d1_model_dir()
        if model_dir is None:
            return _fail(MODEL_NOT_FOUND, exit_code=0)

        import numpy as np
        from PIL import Image

        from src.pipeline.lfm_candidates import build_candidates_from_tokens_and_regions, crop_to_active_region
        from src.pipeline.lfm_engine import LfmD1SystemOneEngine

        t0 = time.perf_counter()
        # The lock is entered *before* the first image byte is read: no pixel, token or
        # model data is touched while an egress path is still reachable.
        with offline_firewall_lock():
            try:
                bgra_bytes = bytearray(read_exact(sys.stdin.buffer, bgra_len))
                meta_bytes = bytearray(read_exact(sys.stdin.buffer, meta_len))
            except FrameError as exc:
                return _fail(str(exc))

            request = _decode_request(width, height, bgra_bytes, meta_bytes)
            engine = LfmD1SystemOneEngine(model_dir)
            arr = np.frombuffer(bgra_bytes, dtype=np.uint8).reshape((height, width, 4))
            rgb = Image.fromarray(arr[:, :, [2, 1, 0]])
            if rgb.mode != "RGB":
                rgb = rgb.convert("RGB")

            cands = build_candidates_from_tokens_and_regions(
                request["tokens"], request["regions"], max_candidates=40
            )
            vis_rgb = crop_to_active_region(rgb, cands)
            img_feats = engine.encode_image(vis_rgb, max_pixels=512 * 512)
            scored = engine.score_candidates(img_feats, cands)

            if len(cands) == 0 or request["force_visual_boxes"]:
                full_feats = img_feats if vis_rgb is rgb else engine.encode_image(rgb, max_pixels=512 * 512)
                vboxes = engine.detect_visual_boxes(full_feats, width, height, max_boxes=10)
                scored.extend(vboxes)

        dt_ms = round((time.perf_counter() - t0) * 1000.0, 1)
        max_prob = round(max((float(x["prob"]) for x in scored), default=0.0), 4)
        write_utf8_json(
            {
                "ok": True,
                "model": "LiquidAI/d1-2B-ONNX (q8/q4 CPU)",
                "ms": dt_ms,
                "candidates": len(cands),
                "max_prob": max_prob,
                "visual_fallback_disabled": bool(getattr(engine, "visual_fallback_disabled", False)),
                "results": scored,
            }
        )
        return 0
    except Exception as exc:  # protocol requires a JSON answer for every outcome
        return _fail(f"{type(exc).__name__}: {exc}")
    finally:
        # Raw pixels *and* the OCR metadata (which contains the PII being redacted).
        if bgra_bytes:
            bgra_bytes[:] = b"\x00" * len(bgra_bytes)
        if meta_bytes:
            meta_bytes[:] = b"\x00" * len(meta_bytes)


if __name__ == "__main__":
    if "--self-check" in sys.argv:
        raise SystemExit(run_self_check())
    raise SystemExit(run_single_stdin_request())
