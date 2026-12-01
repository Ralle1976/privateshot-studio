# Roadmap

## Shipped (`v3.0.0`)
- Native Win32 C++17 engine (`PrivateShot.exe`) with 0 linked network DLLs in PE IAT
- Offline `Windows.Media.Ocr` + embedded `DistilBERT NER INT8` (AFL-3.0) + layout graph + structural detectors
- **4-Zone Studio-Canvas UI (Dark, Light & 5 CVD profiles)**: 48 px single-row header, 54 px 11-tool icon rail, 38 px dynamic property bar, HSV/Hex/RGB Color Picker, live 9×9 Pipette Loupe, and collapsible DSGVO & Layers sidebar
- **Pro Annotation & Pixel Engine**: Arrows (5 styles incl. Curved Bezier & Callout), Shapes, Highlighter, Pen, inline Text, auto-numbered Step Badges, Smart-Fill redaction, 4K-safe Flood-Fill, non-destructive Crop, 50-step Undo/Redo, and proven `Burn -> Annotate -> Crop` export pipeline
- **24D System-1 Adapter & Zero-PII Knowledge Hub**: Bounded EMA-RMSProp, embedded PE `RCDATA` Seed Knowledge Pack, lossless `v3 16D -> v4 24D` migration, 1-click Export/Merge in the `F8` Knowledge Hub dialog, and `scripts/harmonize_seed_knowledge.py`
- Integrated local File Guard (`F9`) for images, PDFs (flattened output), `.msg`, and `.eml`, plus verified `RtlSecureZeroMemory` RAM zeroization

## Next (`v3.1.x`)
- **Opt-in IP-address protection layer in native C++**: Align the C++ engine with `src/pipeline/pii_patterns.py` (`IP_ADDRESS`) behind an explicit toggle so system-log controls remain false-positive-free by default.
- **IBAN trailing-token OCR resilience**: Improve recovery when monospace slashed zeros (`00`) are emitted as `U+FFFD` by `Windows.Media.Ocr`.
- **Reproducible real-screenshot synthetic corpus**: Expand `benchmarks/testkorpus` with real-rendered app captures containing invented data and a second independent OCR leak check.
- **Trusted Authenticode signing in CI**: Optional EV/OV certificate signing support in release builds to eliminate Windows SmartScreen warnings on third-party machines.

## Explicit Non-Goals
- No cloud APIs, telemetry, accounts, update checkers, or network libraries inside `PrivateShot.exe`.
- No bundling of revenue-capped or non-OSI-licensed model weights in the core binary or Git repository.
- No plaintext storage of user screenshots or personal names on disk.
