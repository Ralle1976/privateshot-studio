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
- **Real-app capture corpus + cross-platform leak gate** (`#5`, corpus half): Five new `benchmarks/testkorpus/apps_leak.py` scenes (IDE terminal build log, banking portal, cloud share dialog, messenger quote thread, document viewer with comment sidebar) plus the `C6` false-alarm control, all drawn from the shared 100%-invented inventar and rendering everywhere (GDI/ClearType on Windows, metric-similar open-font stand-ins elsewhere). `benchmarks/app_capture_leak_suite.py` gates each scene per expected item: positive-control OCR read first (a scene nothing can read counts as void, never as clean; partially read scenes are marked partial and list every unread item as out of gate scope), burn through the real Python companion write path (`RedactionPipeline.commit_and_save_redacted_png` with verified RAM zeroization), then two gates on the written file — every burned box uniformly black and the second OCR read finds none of the previously readable words again.

## Next (`v3.1.x`)
- **Corpus in Windows CI**: Re-baseline the testkorpus numbers with the expanded corpus (S1–S20, C1–C6) and run the native write-path leak gate over the new app-capture scenes on Windows runners.
- **Trusted Authenticode signing in CI**: Optional EV/OV certificate signing support in release builds to eliminate Windows SmartScreen warnings on third-party machines.
- **Public showcase release**: final showcase screenshot set and the signed release tag for the public repository.

## Explicit Non-Goals
- No cloud APIs, telemetry, accounts, update checkers, or network libraries inside `PrivateShot.exe`.
- No bundling of revenue-capped or non-OSI-licensed model weights in the core binary or Git repository.
- No plaintext storage of user screenshots or personal names on disk.
