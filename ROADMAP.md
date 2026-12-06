# Roadmap

## Shipped (`v3.0.0`)
- Native Win32 C++17 engine (`PrivateShot.exe`) with 0 linked network DLLs in PE IAT
- Offline `Windows.Media.Ocr` + embedded `DistilBERT NER INT8` (AFL-3.0) + layout graph + structural detectors
- **4-Zone Studio-Canvas UI (Dark, Light & 5 CVD profiles)**: 48 px single-row header, 54 px 11-tool icon rail, 38 px dynamic property bar, HSV/Hex/RGB Color Picker, live 9×9 Pipette Loupe, and collapsible DSGVO & Layers sidebar
- **Pro Annotation & Pixel Engine**: Arrows (5 styles incl. Curved Bezier & Callout), Shapes, Highlighter, Pen, inline Text, auto-numbered Step Badges, Smart-Fill redaction, 4K-safe Flood-Fill, non-destructive Crop, 50-step Undo/Redo, and proven `Burn -> Annotate -> Crop` export pipeline
- **24D System-1 Adapter & Zero-PII Knowledge Hub**: Bounded EMA-RMSProp, embedded PE `RCDATA` Seed Knowledge Pack, lossless `v3 16D -> v4 24D` migration, 1-click Export/Merge in the `F8` Knowledge Hub dialog, and `scripts/harmonize_seed_knowledge.py`
- Integrated local File Guard (`F9`) for images, PDFs (flattened output), `.msg`, and `.eml`, plus verified `RtlSecureZeroMemory` RAM zeroization
- **Opt-in IP-address protection layer (native C++)**: Strict IPv4/IPv6 literal recognition in `src/native/ip_detect.*` (pure string logic, no network DLLs) as the 7th protection layer in the `F4` menu. Off by default, so a build log full of `1.2.3.4` stays untouched; switch it on to redact addresses as online identifiers (GDPR Art. 4(1)). The syntax rules follow `src/pipeline/pii_patterns.py::ip_address_kind`; the native layer is additionally stricter about software versions and loopback addresses.
- **IBAN trailing-token OCR resilience**: Recovers IBANs whose monospace slashed zeros (`00`) are emitted as `U+FFFD` by `Windows.Media.Ocr` (`#2`).
- **One export gate for every export path**: Open yellow `▲ REVIEW` boxes keep their pixels readable until somebody decides about them. Only the save dialog and the file guard asked — the clipboard (`F10`) and quick-save (`F11`) exported them unredacted while reporting "DSGVO-geschwärzt". All four export paths now share one gate (`ResolveExportDoubts`): *Yes* redacts the doubts, *No* keeps them visible (and the success message says so), *Cancel* aborts. The file guard keeps its promise that the yellow boxes of the other pages are redacted — on cached pages too. The clipboard export stays out of the Windows clipboard history and out of the cloud clipboard.
- **Leak check on the files the app actually writes** (`benchmarks/leak_check_suite.py`): The 30 adversarial patterns now run through the shipped burn path (`PrivateShot.exe --dev-diag … --redact-png` → `ApplyRedactionsAndZero`) instead of PIL-painted boxes, and the written PNG is re-read with a second, independently segmenting OCR front-end. The hard gate is deterministic pixel destruction (the glyph strokes of the source must be gone from the file the app wrote), with a negative control that proves the ink detector sees strokes at all. In the adversarial patterns the second front-end cannot read the names — its verdict there is reported as **void, not clean**.
- **Burn boxes that grow over the ink they must cover** (`src/native/redaction_ops.*`): The app reads an upscaled, re-rendered copy of the screen, so the word rectangle the OCR reports is an estimate — for small type it can stop several pixels short of the glyphs (a trailing comma after a surname was the measured case). A detected burn box now grows over the ink that is really in the screenshot, across gaps of at most 3 px: the attached comma (1 px away) is covered, the next word (5 px away) is not. Manual masks stay exactly as drawn.

## Next (`v3.1.x`)
- **Reproducible real-screenshot synthetic corpus**: Expand `benchmarks/testkorpus` with real-rendered app captures containing invented data, and add a leak check with a genuinely independent OCR *model* (the current second front-end shares the glyph recogniser weights).
- **Trusted Authenticode signing in CI**: Optional EV/OV certificate signing support in release builds to eliminate Windows SmartScreen warnings on third-party machines.
- **Public showcase release**: final showcase screenshot set and the signed release tag for the public repository.

## Explicit Non-Goals
- No cloud APIs, telemetry, accounts, update checkers, or network libraries inside `PrivateShot.exe`.
- No bundling of revenue-capped or non-OSI-licensed model weights in the core binary or Git repository.
- No plaintext storage of user screenshots or personal names on disk.
