"""Model manifest loading with path containment and digest pinning.

`model_manifest.json` is data, not code: it names the model files that the pipeline
loads into ONNX Runtime. A tampered manifest must therefore not be able to redirect
the loader at an arbitrary file outside the model directory (CWE-22 path traversal),
and every loaded byte must match the pinned SHA-256 digest.
"""

from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path
from typing import Any, Dict


class ModelManifestError(RuntimeError):
    """The manifest is missing, malformed, escapes the model dir, or fails its digest."""


def load_model_manifest(models_dir: Path) -> Dict[str, Any]:
    """Read and parse `model_manifest.json` from the model directory."""
    manifest_path = Path(models_dir) / "model_manifest.json"
    try:
        raw = manifest_path.read_text(encoding="utf-8")
    except OSError as exc:
        raise ModelManifestError(f"Unreadable model manifest at {manifest_path}: {exc}") from exc
    try:
        manifest = json.loads(raw)
    except ValueError as exc:
        raise ModelManifestError(f"Invalid model manifest at {manifest_path}: {exc}") from exc
    if not isinstance(manifest, dict):
        raise ModelManifestError(f"Invalid model manifest at {manifest_path}: not a JSON object")
    return manifest


def resolve_model_path(models_dir: Path, relative_name: Any) -> Path:
    """Resolve a manifest-declared file inside `models_dir` (CWE-22 guard).

    Absolute paths, drive-relative paths, UNC paths and `..` traversal are rejected;
    the resolved path must stay inside the model directory and must exist.
    """
    name = str(relative_name)
    if not name.strip():
        raise ModelManifestError("model manifest declares an empty file name")
    drive, _tail = os.path.splitdrive(name)
    if drive or name.startswith("\\\\") or name.startswith("//"):
        raise ModelManifestError(f"model manifest path must be relative: {name}")
    if any(part == ".." for part in Path(name).parts):
        raise ModelManifestError(f"model manifest path escapes the model directory: {name}")

    base = Path(models_dir).resolve()
    target = (base / Path(name)).resolve()
    try:
        target.relative_to(base)
    except ValueError:
        raise ModelManifestError(
            f"model manifest path escapes the model directory: {name}"
        ) from None
    if not target.is_file():
        raise ModelManifestError(f"model manifest file is missing: {name}")
    return target


def verify_model_digest(data: bytes, expected_sha256: Any, label: str) -> None:
    """Raise unless `data` matches the digest pinned in the manifest."""
    digest = hashlib.sha256(data).hexdigest()
    if digest != str(expected_sha256).lower():
        raise ModelManifestError(
            f"{label} model integrity check failed: expected {expected_sha256}, got {digest}"
        )
