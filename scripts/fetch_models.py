"""Download and SHA-256-verify the pinned third-party ONNX NER model before building.

PrivateShot keeps large third-party model weights out of Git history and downloads
them on demand from Hugging Face with strict SHA-256 digest pinning before they are
embedded into `PrivateShot.exe` as read-only PE RCDATA resources.

Run:
    python scripts/fetch_models.py
    python scripts/fetch_models.py --verify-only
"""

from __future__ import annotations

import argparse
import hashlib
import json
import sys
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MODELS_DIR = ROOT / "models"
MANIFEST_PATH = MODELS_DIR / "model_manifest.json"

HF_BASE_URL = "https://huggingface.co/Xenova/distilbert-base-multilingual-cased-ner-hrl/resolve/main"
MODEL_URL = f"{HF_BASE_URL}/onnx/model_quantized.onnx"
VOCAB_URL = f"{HF_BASE_URL}/vocab.txt"

EXPECTED_MODEL_SHA256 = "24a0b98f4dd4cd92842f5a541272f86f760225a64a29928eddef14bdb2edb986"
EXPECTED_MODEL_BYTES = 135_359_829
EXPECTED_VOCAB_SHA256 = "fe0fda7c425b48c516fc8f160d594c8022a0808447475c1a7c6d6479763f310c"
EXPECTED_VOCAB_BYTES = 995_526


def _sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _download_bytes(url: str, label: str) -> bytes:
    print(f"[FETCH] Downloading {label} from {url} ...")
    req = urllib.request.Request(url, headers={"User-Agent": "PrivateShot-ModelFetcher/2.0"})
    chunks: list[bytes] = []
    downloaded = 0
    with urllib.request.urlopen(req, timeout=120) as resp:
        while True:
            buf = resp.read(1024 * 1024)
            if not buf:
                break
            chunks.append(buf)
            downloaded += len(buf)
    data = b"".join(chunks)
    print(f"[FETCH] Received {downloaded:,} bytes for {label}")
    return data


def _verify_existing(models_dir: Path) -> bool:
    p0 = models_dir / "ner_mbert_p0.bin"
    p1 = models_dir / "ner_mbert_p1.bin"
    vocab = models_dir / "ner_vocab.txt"
    if not (p0.is_file() and p1.is_file() and vocab.is_file()):
        return False

    combined = p0.read_bytes() + p1.read_bytes()
    model_sha = _sha256_bytes(combined)
    vocab_bytes = vocab.read_bytes()
    vocab_sha = _sha256_bytes(vocab_bytes)

    if len(combined) != EXPECTED_MODEL_BYTES or model_sha != EXPECTED_MODEL_SHA256:
        raise RuntimeError(
            f"ner_mbert integrity mismatch: got {len(combined)} bytes / {model_sha}, "
            f"expected {EXPECTED_MODEL_BYTES} bytes / {EXPECTED_MODEL_SHA256}"
        )
    if len(vocab_bytes) != EXPECTED_VOCAB_BYTES or vocab_sha != EXPECTED_VOCAB_SHA256:
        raise RuntimeError(
            f"ner_vocab.txt integrity mismatch: got {len(vocab_bytes)} bytes / {vocab_sha}, "
            f"expected {EXPECTED_VOCAB_BYTES} bytes / {EXPECTED_VOCAB_SHA256}"
        )
    return True


def _verify_in_tree_models(models_dir: Path) -> None:
    manifest = json.loads((models_dir / "model_manifest.json").read_text(encoding="utf-8"))
    for key in ("gliner25_layout_pii", "paddleocr_vl_stage1"):
        entry = manifest["models"][key]
        for file_key, sha_key in (("file", "sha256"), ("weights_bin", "weights_bin_sha256")):
            fname = entry.get(file_key)
            if not fname:
                continue
            fpath = models_dir / fname
            if not fpath.is_file():
                raise RuntimeError(f"Missing required model file: {fpath}")
            actual = _sha256_bytes(fpath.read_bytes())
            expected = str(entry[sha_key]).lower()
            if actual != expected:
                raise RuntimeError(f"{fname} SHA-256 mismatch: expected {expected}, got {actual}")


def fetch_and_verify(models_dir: Path, verify_only: bool = False) -> None:
    models_dir.mkdir(parents=True, exist_ok=True)
    _verify_in_tree_models(models_dir)

    if _verify_existing(models_dir):
        print("[PASS] All pinned models already present and SHA-256 verified.")
        return

    if verify_only:
        raise RuntimeError(
            "Third-party DistilBERT NER weights are missing. Run `python scripts/fetch_models.py` first."
        )

    model_bytes = _download_bytes(MODEL_URL, "Xenova/distilbert-base-multilingual-cased-ner-hrl (INT8 ONNX)")
    model_sha = _sha256_bytes(model_bytes)
    if len(model_bytes) != EXPECTED_MODEL_BYTES or model_sha != EXPECTED_MODEL_SHA256:
        raise RuntimeError(
            f"Downloaded ONNX failed SHA-256 verification: expected {EXPECTED_MODEL_SHA256} "
            f"({EXPECTED_MODEL_BYTES} bytes), got {model_sha} ({len(model_bytes)} bytes)"
        )

    vocab_bytes = _download_bytes(VOCAB_URL, "vocab.txt")
    # Normalize CRLF just in case, though upstream is LF
    vocab_sha = _sha256_bytes(vocab_bytes)
    if len(vocab_bytes) != EXPECTED_VOCAB_BYTES or vocab_sha != EXPECTED_VOCAB_SHA256:
        raise RuntimeError(
            f"Downloaded vocab.txt failed SHA-256 verification: expected {EXPECTED_VOCAB_SHA256} "
            f"({EXPECTED_VOCAB_BYTES} bytes), got {vocab_sha} ({len(vocab_bytes)} bytes)"
        )

    mid = len(model_bytes) // 2
    (models_dir / "ner_mbert_p0.bin").write_bytes(model_bytes[:mid])
    (models_dir / "ner_mbert_p1.bin").write_bytes(model_bytes[mid:])
    (models_dir / "ner_vocab.txt").write_bytes(vocab_bytes)

    assert _verify_existing(models_dir)
    print(
        f"[PASS] Verified and prepared ner_mbert_p0.bin ({mid:,} B), "
        f"ner_mbert_p1.bin ({len(model_bytes) - mid:,} B), and ner_vocab.txt ({len(vocab_bytes):,} B)."
    )


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Fetch and SHA-256 verify PrivateShot ONNX models.")
    parser.add_argument(
        "--verify-only",
        action="store_true",
        help="Verify that all pinned models exist locally and match SHA-256 without downloading.",
    )
    args = parser.parse_args(argv)
    try:
        fetch_and_verify(MODELS_DIR, verify_only=args.verify_only)
    except Exception as exc:
        print(f"[FAIL] {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
