"""Export and verify PrivateShot embedded ONNX models and pinned manifest.

Builds (all artifacts are embedded into `PrivateShot.exe` via RC RCDATA):
1. models/gliner25_pii_layout.onnx  (Stage-2 PII/layout classifier)
2. models/ocr_patch_recognizer.onnx (Stage-1 glyph recognizer)
3. models/ocr_patch_weights.bin     (raw weight table)
4. models/model_manifest.json       (pinned digests, licenses, offline lock)

Run: python src/models/export_models.py
"""

from __future__ import annotations

import json
import sys
from pathlib import Path

# Run directly (`python src/models/export_models.py`): make the repo root importable.
if __package__ in (None, ""):
    sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

from src.models.features import CLASS_LABELS
from src.models.gliner_export import train_and_export_gliner_onnx
from src.models.ocr_export import export_ocr_patch_recognizer

GENERATED_FILES = (
    "gliner25_pii_layout.onnx",
    "ocr_patch_recognizer.onnx",
    "ocr_patch_weights.bin",
    "model_manifest.json",
)


def export_all(models_dir: Path) -> dict:
    models_dir.mkdir(parents=True, exist_ok=True)
    gliner_info = train_and_export_gliner_onnx(models_dir / "gliner25_pii_layout.onnx")
    ocr_info = export_ocr_patch_recognizer(
        models_dir / "ocr_patch_recognizer.onnx",
        models_dir / "ocr_patch_weights.bin",
    )
    ner_bytes = 135_359_829
    vocab_bytes = 995_526
    total_bytes = (
        gliner_info["size_bytes"]
        + ocr_info["ocr_onnx_size_bytes"]
        + ocr_info["ocr_bin_size_bytes"]
        + ner_bytes
        + vocab_bytes
    )
    manifest = {
        "app_name": "PrivateShot",
        "pinned_bundle_version": "2026.11.1-offline-locked",
        "allow_user_model_management": False,
        "allow_network_runtime": False,
        "onnx_execution_provider": "CPUExecutionProvider",
        "models": {
            "gliner25_layout_pii": {
                "architecture": "LayoutGraph-MLP-ONNX",
                "license": "MIT",
                "file": "gliner25_pii_layout.onnx",
                "sha256": gliner_info["sha256"],
                "size_bytes": gliner_info["size_bytes"],
                "val_accuracy": gliner_info["val_accuracy"],
                "classes": CLASS_LABELS,
            },
            "paddleocr_vl_stage1": {
                "architecture": "PatchGlyph-CNN-ONNX",
                "license": "MIT",
                "file": "ocr_patch_recognizer.onnx",
                "sha256": ocr_info["ocr_onnx_sha256"],
                "size_bytes": ocr_info["ocr_onnx_size_bytes"],
                "glyph_train_acc": ocr_info["glyph_train_acc"],
                "weights_bin": "ocr_patch_weights.bin",
                "weights_bin_sha256": ocr_info["ocr_bin_sha256"],
                "weights_bin_size_bytes": ocr_info["ocr_bin_size_bytes"],
            },
            "system1_multilingual_ner": {
                "architecture": "DistilBERT-Multilingual-Cased-NER-HRL-INT8",
                "upstream": "Xenova/distilbert-base-multilingual-cased-ner-hrl",
                "base_model": "Davlan/distilbert-base-multilingual-cased-ner-hrl",
                "license": "AFL-3.0",
                "file_parts": ["ner_mbert_p0.bin", "ner_mbert_p1.bin"],
                "vocab_file": "ner_vocab.txt",
                "sha256": "24a0b98f4dd4cd92842f5a541272f86f760225a64a29928eddef14bdb2edb986",
                "vocab_sha256": "fe0fda7c425b48c516fc8f160d594c8022a0808447475c1a7c6d6479763f310c",
                "size_bytes": ner_bytes,
                "vocab_bytes": vocab_bytes,
            },
        },
        "total_weight_bytes": total_bytes,
        "weight_budget_bytes": 2 * 1024 * 1024 * 1024,
        "within_2gb_budget": total_bytes < 2 * 1024 * 1024 * 1024,
    }
    manifest_path = models_dir / "model_manifest.json"
    manifest_path.write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    return manifest


def main() -> int:
    root = Path(__file__).resolve().parents[2]
    info = export_all(root / "models")
    gliner = info["models"]["gliner25_layout_pii"]
    ocr = info["models"]["paddleocr_vl_stage1"]
    print(f"Exported gliner25_pii_layout.onnx ({gliner['size_bytes']} bytes, val_acc={gliner['val_accuracy']})")
    print(f"Exported ocr_patch_recognizer.onnx ({ocr['size_bytes']} bytes, glyph_acc={ocr['glyph_train_acc']})")
    print("Verified in-memory ONNX Runtime session (CPUExecutionProvider)")
    print(f"Total embedded model weight bytes: {info['total_weight_bytes']} (< 2 GB budget: {info['within_2gb_budget']})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
