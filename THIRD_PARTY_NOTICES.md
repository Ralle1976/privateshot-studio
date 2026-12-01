# Third-Party Notices & Model Licenses

The source code of **PrivateShot Studio** is licensed under the **MIT License** (see [`LICENSE`](LICENSE)).  
Runtime binaries and model weights used or optionally supported by PrivateShot Studio remain under their respective upstream licenses:

| Component | Upstream Source | License | Bundled in Git / Core Release? | Notes |
|---|---|---|---|---|
| **ONNX Runtime (`onnxruntime.dll`)** | Microsoft Corporation | **MIT** | Copied at build time into release binaries | `CPUExecutionProvider`, telemetry disabled, Microsoft SHA-256 signature preserved |
| **Multilingual DistilBERT NER INT8** (`ner_mbert_p0/p1.bin`, `ner_vocab.txt`) | [`Xenova/distilbert-base-multilingual-cased-ner-hrl`](https://huggingface.co/Xenova/distilbert-base-multilingual-cased-ner-hrl) (based on [`Davlan/distilbert-base-multilingual-cased-ner-hrl`](https://huggingface.co/Davlan/distilbert-base-multilingual-cased-ner-hrl)) | **Academic Free License v3.0 (AFL-3.0)** | Fetched via `scripts/fetch_models.py` (SHA-256 verified), embedded in release binaries | OSI-approved permissive license, no revenue cap |
| **Layout MLP & Fallback Glyph OCR** (`gliner25_pii_layout.onnx`, `ocr_patch_recognizer.onnx`, `ocr_patch_weights.bin`) | Project-owned synthetic training code (`src/models/export_models.py`) | **MIT** | Yes (in-tree) | Trained exclusively on synthetic data |
| **System-1 Seed Knowledge Pack** (`privateshot_seed_knowledge.json`) | Project-owned synthetic split (`benchmarks/train_seed_knowledge.py`) | **MIT** | Yes (in-tree, Layer-B Zero-PII) | Numeric 24D weights only; 0 names, 0 hashes |
| **Optional External DeepScan (`d1-2B-ONNX`)** | [`LiquidAI/d1-2B-ONNX`](https://huggingface.co/LiquidAI/d1-2B-ONNX) | **LFM Open License v1.0** | **No** (never bundled in Git or release archives) | Optional external add-on; source-available, free commercial use only under \$10M USD annual revenue |
