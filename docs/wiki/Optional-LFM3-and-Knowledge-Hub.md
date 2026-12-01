# Optional LFM-3 DeepScan & Zero-PII Knowledge Hub

## 1. Do I Need an External LLM?

**No.** PrivateShot Studio runs **100 % standalone** out of the box using:
1. `Windows.Media.Ocr` (OS built-in, offline)
2. Embedded `Multilingual DistilBERT NER INT8` (AFL-3.0, loaded in volatile RAM)
3. Embedded 40-feature layout MLP (`gliner25_pii_layout.onnx`) + structural rules
4. Local 24D Bounded EMA-RMSProp System-1 adapter + embedded contrastive deep-scan fallback

On the heldout synthetic benchmark (`BENCHMARK_REPORT.md`), this core stack achieves **`96.8 %` cold-start recall** and **`100 %` precision** (`~259 ms` mean latency) with zero external model files.

## 2. Optional External Multimodal DeepScan (`LiquidAI/d1-2B-ONNX`)

If you process screenshots with difficult free-form prose or email body text and want a heavier local multimodal second pass:

- **Official upstream source:** [`https://huggingface.co/LiquidAI/d1-2B-ONNX`](https://huggingface.co/LiquidAI/d1-2B-ONNX) (~1.95 GB)
- **License:** **LFM Open License v1.0** (source-available; free commercial use only for organizations under \$10M USD annual revenue). Because of this revenue threshold, these weights are **never bundled** in this MIT repository or release archives.
- **Why not downloaded directly by `PrivateShot.exe`?** `PrivateShot.exe` enforces `0` network DLLs in its PE Import Address Table. Instead, run the transparent, SHA-256-verified PowerShell companion script:

```powershell
# Interactive license consent + pinned SHA-256 verification + local lfm_bpe.bin build
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\fetch_optional_lfm3.ps1

# Verify an existing installation offline (0 network calls)
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\fetch_optional_lfm3.ps1 -VerifyOnly
```

For portable installations, pass `-TargetDir "<portable-folder>\models\d1-2B-ONNX"`.

## 3. Zero-PII Knowledge Hub (`F8`) & Version Migration (`v3 16D -> v4 24D`)

PrivateShot separates local learning into two strict layers:

- **Layer A (machine-bound, never exported):** Keyed 64-bit `HMAC-SHA-256` token fingerprints wrapped by Windows DPAPI (`privateshot_heuristics.json`).
- **Layer B (portable, strictly Zero-PII):** 24D numeric residual-logit weights (`s1_delta_w`), EMA-RMSProp accumulators (`s1_grad_sq`), calibrated thresholds, and strictly anonymized `#shape:` / character-class `\d` structural regexes.

### Automatic Upgrade from Older Local Profiles (`schema_version 3 / 16D`)
When upgrading an existing PC from `schema_version 3` (`16D`) to `v3.0.0` (`schema_version 4` / `24D`):
- All Layer-A DPAPI hashes and custom regexes are preserved untouched.
- Dimensions `0..15` blend your locally learned weights with the embedded seed (`alpha = n / (n + 4 * c_seed)` — e.g., `~95.8 %` local weight after 32 commits).
- New dimensions `16..23` initialize cleanly from the embedded calibrated seed (`IDR_SEED_KNOWLEDGE`).

### Team Rollout & Multi-Pack Harmonization
- **In the GUI (`F8` -> System-1 Wissens-Hub):** Click **Export (Zero-PII)** to produce a shareable `.json` pack, or **Import & Merge** to blend a team pack into your local installation.
- **In CI / Release pipelines:** Combine multiple `v3 (16D)` or `v4 (24D)` Zero-PII packs deterministically:
  ```powershell
  python scripts/harmonize_seed_knowledge.py `
    --base models/privateshot_seed_knowledge.json `
    --pack .\team_a_pack.json `
    --pack .\team_b_pack.json `
    --out .\harmonized_seed.json
  ```
