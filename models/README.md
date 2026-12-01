# Models, Provenance & Licenses

PrivateShot ships **100 % offline** at runtime (`CPUExecutionProvider`, zero network DLLs in the compiled `PrivateShot.exe`).  
To keep Git history lean and maintain clean license separation, large third-party weights are **not** committed to Git; instead, they are fetched once before building with strict SHA-256 verification.

## 1. Included In-Tree (Project-Owned, Regenerable via `src/models/export_models.py`)

| File | Size | Purpose | License | SHA-256 |
| :--- | ---: | :--- | :--- | :--- |
| `gliner25_pii_layout.onnx` | 748 KB | 4-layer MLP over 40 engineered token + neighbor layout features (historically named `gliner25_*`; not a GLiNER transformer) | Project license (own synthetic training code) | `80073c8a0ef4175ad6c9e0a1b17d64713cfdfbe0fa58a3d1d0347fc8f74d1d2f` |
| `ocr_patch_recognizer.onnx` | 773 KB | Lightweight fallback glyph patch recognizer | Project license (own synthetic training code) | `4bfe7c4e60132d0c078f35e2e73241cf83f2d701dfdc12a8a83f1fcffba4fe21` |
| `ocr_patch_weights.bin` | 770 KB | Raw weight table companion for fallback glyph recognizer | Project license (own synthetic training code) | `b2f2848e294aaf27469ccb55a5763482d2a017265e0fc4459214ffc19e6f963a` |
| `privateshot_seed_knowledge.json` | ~1.4 KB | Layer-B Zero-PII 24D System-1 seed knowledge pack embedded as `IDR_SEED_KNOWLEDGE` (`RCDATA`); strictly zero hashes, names, or raw digits (regenerable via `benchmarks/train_seed_knowledge.py`) | Project license (synthetic train/heldout split) | — |
| `model_manifest.json` | 2 KB | Pinned manifest (`allow_network_runtime: false`, SHA-256 digests) | Project license | — |

## 2. Fetched Before Native Build (`python scripts/fetch_models.py`)

| Files | Combined Size | Upstream Model | Upstream License | Pinned SHA-256 |
| :--- | ---: | :--- | :--- | :--- |
| `ner_mbert_p0.bin` + `ner_mbert_p1.bin` | 135,359,829 B (~129.1 MiB) | [`Xenova/distilbert-base-multilingual-cased-ner-hrl`](https://huggingface.co/Xenova/distilbert-base-multilingual-cased-ner-hrl) (`onnx/model_quantized.onnx`), quantized ONNX export of [`Davlan/distilbert-base-multilingual-cased-ner-hrl`](https://huggingface.co/Davlan/distilbert-base-multilingual-cased-ner-hrl) | **Academic Free License v3.0 (AFL-3.0)** | `24a0b98f4dd4cd92842f5a541272f86f760225a64a29928eddef14bdb2edb986` |
| `ner_vocab.txt` | 995,526 B (~0.95 MiB) | WordPiece vocabulary from the same upstream repository (`vocab.txt`) | **AFL-3.0** | `fe0fda7c425b48c516fc8f160d594c8022a0808447475c1a7c6d6479763f310c` |

> **Why split into `p0` / `p1`?** The Windows resource compiler (`rc.exe`) embeds `ner_mbert_p0.bin` and `ner_mbert_p1.bin` as two `RCDATA` sections in `PrivateShot.exe` (`IDR_NER_MBERT_P0` / `IDR_NER_MBERT_P1`) and reassembles them exclusively in volatile RAM at startup, followed immediately by `RtlSecureZeroMemory`.
>
> **License note (AFL-3.0):** `Davlan/distilbert-base-multilingual-cased-ner-hrl` is released under the OSI-approved **Academic Free License v3.0 (AFL-3.0)** (permissive, commercial use allowed with no revenue cap; retain upstream attribution and license notice when distributing binaries that embed these weights).

## 3. Runtime Inference Engine (Fetched via `pip install onnxruntime`)

| Component | License | Notes |
| :--- | :--- | :--- |
| `onnxruntime.dll` (Microsoft ONNX Runtime) | **MIT** | Copied from the installed Python `onnxruntime` wheel into `build/onnxruntime.dll`, retaining Microsoft's commercial SHA-256 signature; telemetry disabled via `DisableTelemetryEvents`. |

## 4. Optional External Deep-Scan Layer (NOT Bundled, NOT Embedded)

PrivateShot optionally supports a local multimodal second-pass deep scan (`LiquidAI/d1-2B-ONNX`) loaded from disk at `%LOCALAPPDATA%\PrivateShot\models\d1-2B-ONNX\` (or `models/d1-2B-ONNX/` in portable mode), including its BPE tokenizer (`lfm_bpe.bin`).

- **Not included in this repository or in `PrivateShot.exe`.**
- **Upstream license:** **LFM Open License v1.0** — source-available (not OSI open source); free commercial use is restricted to organizations with **under $10M USD annual revenue**. Larger organizations require a commercial license from Liquid AI.
- PrivateShot works completely without this optional layer.
