"""RAM-pipe protocol, offline lock, and untrusted-input validation for the deep-scan worker.

The worker receives a binary frame (width, height, meta_len, raw BGRA pixels, JSON
metadata) on stdin. Everything read here is untrusted: dimensions and metadata length
are validated *before* any allocation so a malformed frame cannot exhaust memory or
block the process.
"""

from __future__ import annotations

import contextlib
import hashlib
import json
import os
import socket
from pathlib import Path
from typing import Any, BinaryIO, Optional

HEADER_SIZE = 12
MIN_DIM = 16
MAX_DIM = 32768
MAX_FRAME_PIXELS = 40_000_000  # 160 MB BGRA - larger frames are rejected, not allocated
MAX_META_BYTES = 8 << 20
MAX_PROMPT_TEXT = 120

os.environ.setdefault("HF_HUB_OFFLINE", "1")
os.environ.setdefault("TRANSFORMERS_OFFLINE", "1")
os.environ.setdefault("ORT_DISABLE_ALL_TELEMETRY", "1")
os.environ.setdefault("ORT_DISABLE_TELEMETRY", "1")


class FrameError(ValueError):
    """Malformed or oversized stdin frame."""


@contextlib.contextmanager
def offline_firewall_lock():
    """Hard process-level socket lock; uses NetworkFirewallGuard when in repo, else built-in."""
    guard = None
    try:
        from src.pipeline.memory_guard import NetworkFirewallGuard as _RepoGuard

        guard = _RepoGuard
    except ImportError:
        guard = None

    if guard is not None:
        with guard():
            yield
        return

    targets = (
        "socket", "SocketType", "create_connection", "getaddrinfo",
        "gethostbyname", "gethostbyname_ex", "socketpair",
    )
    saved = {name: getattr(socket, name) for name in targets if hasattr(socket, name)}

    def _blocked(*_a: Any, **_kw: Any) -> Any:
        raise PermissionError("Offline firewall lock: network access is strictly forbidden.")

    for name in saved:
        setattr(socket, name, _blocked)
    try:
        yield
    finally:
        for name, original in saved.items():
            setattr(socket, name, original)


def find_d1_model_dir() -> Optional[Path]:
    candidates: list[Path] = []
    here = Path(__file__).resolve().parent
    if (here / "onnx" / "vision_encoder_q8.onnx").is_file():
        candidates.append(here)
    local_app = os.environ.get("LOCALAPPDATA")
    if local_app:
        candidates.append(Path(local_app) / "PrivateShot" / "models" / "d1-2B-ONNX")
    candidates.append(Path(__file__).resolve().parents[2] / "models" / "d1-2B-ONNX")
    for c in candidates:
        if (
            (c / "onnx" / "vision_encoder_q8.onnx").is_file()
            and (c / "onnx" / "decoder_q4.onnx").is_file()
            and (c / "tokenizer.json").is_file()
        ):
            return c
    return None


def verify_model_dir_files(model_dir: Path) -> list[str]:
    """Check pinned digests when the model directory ships a manifest (best effort)."""
    manifest_path = model_dir / "model_manifest.json"
    if not manifest_path.is_file():
        return []
    try:
        manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as exc:
        return [f"unreadable model_manifest.json: {exc}"]
    files = manifest.get("files") if isinstance(manifest, dict) else None
    if not isinstance(files, dict):
        return ["model_manifest.json without 'files' mapping"]
    problems: list[str] = []
    for rel, expected in files.items():
        target = (model_dir / str(rel)).resolve()
        try:
            target.relative_to(model_dir.resolve())
        except ValueError:
            problems.append(f"manifest path escapes model dir: {rel}")
            continue
        if not target.is_file():
            problems.append(f"missing model file: {rel}")
            continue
        digest = hashlib.sha256(target.read_bytes()).hexdigest()
        if str(expected).lower() != digest:
            problems.append(f"digest mismatch for {rel}")
    return problems


def read_exact(stream: BinaryIO, size: int) -> bytes:
    """Read exactly `size` bytes or raise FrameError on premature EOF."""
    chunks = bytearray()
    while len(chunks) < size:
        chunk = stream.read(size - len(chunks))
        if not chunk:
            raise FrameError(f"truncated frame: expected {size} bytes, got {len(chunks)}")
        chunks += chunk
    return bytes(chunks)


def parse_frame_header(raw: bytes) -> tuple[int, int, int]:
    """Validate the 12-byte header before any pixel/meta allocation."""
    if len(raw) != HEADER_SIZE:
        raise FrameError(f"header must be {HEADER_SIZE} bytes, got {len(raw)}")
    width, height, meta_len = (int.from_bytes(raw[i : i + 4], "little") for i in (0, 4, 8))
    if not (MIN_DIM <= width <= MAX_DIM and MIN_DIM <= height <= MAX_DIM):
        raise FrameError(f"implausible image dimensions {width}x{height}")
    if width * height > MAX_FRAME_PIXELS:
        raise FrameError(f"image too large: {width}x{height} exceeds {MAX_FRAME_PIXELS} pixels")
    if not (0 < meta_len <= MAX_META_BYTES):
        raise FrameError(f"implausible metadata length {meta_len}")
    return width, height, meta_len


def write_utf8_json(payload: dict[str, Any]) -> None:
    import sys

    data = (json.dumps(payload, ensure_ascii=False) + "\n").encode("utf-8")
    sys.stdout.buffer.write(data)
    sys.stdout.buffer.flush()


def sanitize_prompt_text(text: Any, max_len: int = MAX_PROMPT_TEXT) -> str:
    """Flatten OCR text before it is embedded into the model prompt.

    Newlines/control characters would let screen content inject extra "options" or
    instructions into the classification prompt; length is capped to bound the token
    count of a single candidate.
    """
    flat = "".join(" " if (ord(ch) < 32 or ord(ch) == 127) else ch for ch in str(text))
    return " ".join(flat.split())[:max_len]
