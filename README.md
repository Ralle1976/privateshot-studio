# PrivateShot Studio (`v3.1.0`)

[![CI & Firewall Gate](https://github.com/Ralle1976/privateshot-studio/actions/workflows/ci.yml/badge.svg)](https://github.com/Ralle1976/privateshot-studio/actions/workflows/ci.yml)
[![Release v3.1.0](https://img.shields.io/github/v/release/Ralle1976/privateshot-studio)](https://github.com/Ralle1976/privateshot-studio/releases/latest)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![Network DLLs: 0](https://img.shields.io/badge/PE%20IAT%20Network%20DLLs-0-brightgreen.svg)](ARCHITECTURE_NOTE.md)

**English** | **[Deutsch (Kurzanleitung & Nutzer-Doku)](README.de.md)** | **[GitHub Wiki](https://github.com/Ralle1976/privateshot-studio/wiki)** | **[Video Walkthroughs (DE)](https://ralle1976.github.io/privateshot-studio/)** | **[Download v3.1.0](https://github.com/Ralle1976/privateshot-studio/releases/latest)**

**Offline-first, RAM-only Windows PII redaction and screenshot annotation studio — built in native C++17 + ONNX Runtime (`CPUExecutionProvider`) with zero linked network DLLs.**

PrivateShot captures screenshots strictly in volatile RAM, detects personal data offline via `Windows.Media.Ocr`, an embedded `Multilingual DistilBERT NER INT8` model, a 40-feature layout MLP (`gliner25_pii_layout.onnx`), and structural table/form rules, burns irreversible redactions (`Schwärzen`, `Pixelig`, `Weichzeichnen`, `Smart-Fill`) **before** adding vector annotations (arrows, callouts, shapes, highlighters, text, step badges, eyedropper, flood-fill, crop), and wipes raw pixel buffers with `RtlSecureZeroMemory` + `0x00` byte verification.

---

## Screenshots (`v3.1.0` Native Win32 / GDI+ Builds)

| Dark Studio — 4-Zone UI, Redactions & Vector Annotations | HSV/Hex Color Picker & Live 9×9 Pipette Loupe |
|---|---|
| ![PrivateShot Dark Studio](docs/screenshots/privateshot_v3_studio_dark.png) | ![PrivateShot Pipette and Color Picker](docs/screenshots/privateshot_v3_pipette_colorpicker.png) |

| Light Studio — Smart-Fill & Layer Inspector | System-1 24D AI & Zero-PII Knowledge Hub (`F8`) |
|---|---|
| ![PrivateShot Light Studio](docs/screenshots/privateshot_v3_studio_light.png) | ![PrivateShot Knowledge Hub](docs/screenshots/privateshot_v3_knowledge_hub.png) |

---

## Quick Start (End Users — No Build Needed)

Download the pre-built Windows 10/11 (x64) binaries from [**Releases**](https://github.com/Ralle1976/privateshot-studio/releases/latest):

- **`PrivateShot-Studio-v3.1.0-Setup.exe`**: User-space installer (no administrator rights required).
- **`PrivateShot-Studio-v3.1.0-Portable-win64.zip`**: Zero-footprint portable archive (`portable.mode`, zero Registry or `%APPDATA%` writes).
- **`SHA256SUMS.txt`**: Verify downloaded binaries before launching.

> **SmartScreen note:** Pre-built releases currently carry a self-signed SHA-256 signature until signed with a commercial EV/OV certificate. Verify `SHA256SUMS.txt` or build from source below.

---

## Core Privacy & Security Guarantees

1. **Zero network DLLs in `PrivateShot.exe`**: The PE Import Address Table (IAT) links no network libraries (`ws2_32.dll`, `wininet.dll`, `winhttp.dll`, `mswsock.dll` are absent, verified by `--inspect-resources`, `pytest`, and a strict Windows Firewall outbound block test in CI). ONNX Runtime is locked to `CPUExecutionProvider` with `DisableTelemetryEvents`.
2. **RAM-only screenshot processing**: No unredacted screenshot is written to `%TEMP%` or the clipboard. After saving or wiping, `SecureZeroAndVerify()` overwrites raw BGRA buffers with `RtlSecureZeroMemory` and verifies every byte equals `0x00`.
3. **Unbreakable 3-Stage Export Order (`Burn -> Annotate -> Crop`)**: Every export path (PNG save, clipboard `F10` / `Ctrl+Shift+C`, quick-save `F11` / `Ctrl+Shift+D`, File Guard commit) runs through one shared pipeline (`src/native/annotation_ops.cpp` + `src/native/redaction_ops_box.cpp` / `redaction_ops_pixel_ops.cpp` / `redaction_ops_verify.cpp`):
   - **Stage 1**: All DSGVO `REDACT` regions burn irreversibly into the target buffer (`VerifyBurnedBox` pixel-level proof). A detected burn box grows over the ink it really has to cover, because the word rectangle the OCR reports is an estimate made on an upscaled image and can stop short of the glyphs — a trailing comma after a surname was the measured case.
   - **Stage 2**: Visible vector annotations and flood-fill layers composite on top of the already-redacted image (annotations can never expose redacted pixels).
   - **Stage 3**: Optional non-destructive crop is applied before encoding.
   - **One shared export gate for all four paths** (`src/native/export_policy.*`): A yellow `▲ REVIEW` box is an *open doubt* — its pixels stay readable until someone decides, so **every** export path asks first: *Yes* redacts the open doubts, *No* exports them visible (and the success message then says exactly that instead of claiming "geschwärzt"), *Cancel* aborts. Without open doubts the export is unchanged and no dialog appears.
4. **Clipboard export stays out of the Windows clipboard history**: `F10` sets `CanIncludeInClipboardHistory = 0` and `ExcludeClipboardContentFromMonitorProcessing = 1`, so a redacted screenshot is not silently kept by the clipboard history or a cloud clipboard sync.
5. **No plaintext names on disk & Zero-PII Knowledge Rollout (`v3 16D -> v4 24D`)**:
   - **Layer A (machine-bound)**: Keyed 64-bit `HMAC-SHA-256` fingerprints wrapped with Windows DPAPI in `privateshot_heuristics.json` never leave the PC.
   - **Layer B (portable, Zero-PII)**: `models/privateshot_seed_knowledge.json` (embedded via PE `RCDATA`) transfers only calibrated 24D weights, thresholds, and anonymized `#shape:` / character-class `\d` rules. Older `schema_version 3` (`16D`) local profiles auto-migrate losslessly into `schema_version 4` (`24D`), preserving local weights via confidence blending while initializing dimensions `16..23` from the embedded seed.
   - Manageable directly via **1-click Export / Merge in the `F8` Knowledge Hub dialog**, via CLI (`--export-knowledge-pack`, `--merge-knowledge-pack`, `--validate-knowledge-pack`), or across team packs via `scripts/harmonize_seed_knowledge.py`.
6. **Hardened local IPC & File Guard (`F9`)**:
   - File Guard watches local folders for images (a multi-page TIFF or an animated GIF is a page per picture, copied as a PDF), PDFs (up to 50 pages, flattened image-PDF export with no text layer), Outlook `.msg`, and `.eml` files, writing a redacted copy (`<name>_geschwaerzt.*`) by default without touching the original. Its own copy goes through no scan again, however late a synchroniser reports it, and a file the live watcher read is not read twice while it stays as it is.
   - Optional local diagnostic Named Pipe is disabled by default (`diag_pipe=0`) and enforces `PIPE_REJECT_REMOTE_CLIENTS`, user-only SDDL DACL, and a DPAPI-protected 256-bit session token. Every answer is held against a block list before it leaves the process — fields with recognized text or reason, path and picture fields, drive paths and picture signatures do not come out; answers carry state and measurement values, the leaf names of files and watched folders, never the way to a file. `--test-diag-pipe` measures every answer of a run against that list.
7. **Session boundaries**:
   - No administrator rights needed: a start with raised rights is refused with a message before any window or capture exists (exit code 3). A second start in the same Windows session ends with a message (exit code 4).
   - A lock, logoff, RDP disconnect or standby ends a running capture — the selection overlay the way `Esc` ends it, a scroll capture without its strip — and overwrites the buffers of that capture with `0x00`; an open image in the editor stays. A monitor or DPI change ends a capture the same way and re-clamps the editor view.
   - A damaged settings file: a value outside its bounds costs its field the default; a value that cannot be read ends the reading, so that field and the ones after it keep theirs. A save is atomic.
   - A refused knowledge pack changes nothing: `--test-knowledge-pack` sends seven refused packs through the import way and reads the learning file back after each. Honest limit: a pack carries no checksum and no origin.

---

## Key Features (`v3.1.0`)

- **4-Zone Studio-Canvas UI (Dark, Light & 5 CVD Profiles via `F6`)**:
  - **48 px single-row top header**: Mode switch (`Screenshot-Editor` / `Datei-Wächter`), capture controls, 50-step Undo/Redo, zoom, and direct export (`Kopieren`, `Schnell-PNG`, `Speichern`).
  - **54 px left tool icon-rail (11 tools, 1-key shortcuts)**:
    - `V` **Select / Transform** — select, move, resize corners or Bezier control points, delete (`Del`), duplicate (`Ctrl+D`)
    - `M` **Redaction Mask** — `Schwärzen` (`#000000` Blackout), `Pixelig` (12 px block average), `Weichzeichnen` (two rounds of a separable box blur; the radius is half the box height, at least 6 px), and **`Smart-Fill`** (auto 2 px border median or sampled pipette color)
    - `A` **Arrows & Lines** — Straight, Curved Bezier, Double-Head, Line, and Callout with configurable width, color, and drop shadow
    - `R` **Shapes** — Rectangle, Rounded Rectangle, Ellipse, and Spotlight (outline or filled)
    - `H` / `P` **Highlighter & Freehand Pen** — semi-transparent marker and smoothed polyline pen
    - `T` / `N` **Text Box & Step Badges** — inline Win32 text entry and auto-numbered step badges (`①`, `②`, `③`, …) with automatic WCAG >= 4.5:1 label contrast
    - `I` **Eyedropper (Pipette)** — live magnified **9×9 pixel loupe** with crosshair, `#RRGGBB` / `RGB(r,g,b)` readout, recent swatches, and one-click HEX copy
    - `G` **Paint Bucket (Fill)** — non-recursive 4K-safe scanline **Flood-Fill** with configurable tolerance (`0..64`) + solid Fill-Box mode
    - `C` **Non-Destructive Crop** — interactive crop frame applied cleanly at export
  - **Editor view (Wave 17)**: wheel over the canvas pans vertically, dragging with the **middle button** pans freely on both axes, and the zoom buttons or `Ctrl`+wheel zoom at the focus (image center / pointer) while holding the seen crop (steps ±20 %, floor 10 %, cap 400 %). The scale button restores fit-at-pan-(0, 0); strips up to 12 000 rows stay inspectable at both ends (pan clamped, ≥ 1 row visible). The **left button keeps every editing gesture**; view commands write no history entry and copy no pixels.
  - **38 px dynamic context bar & HSV/Hex/RGB Color Picker popover**: Shows only controls for the active tool, plus full 2D saturation/value picker, hue bar, studio presets, and recent pipette colors.
  - **Collapsible right sidebar**: DSGVO detection counters (`■ REDACT`, `▲ REVIEW`, `○ SAFE`), 1-click `Auto-Maske`/DeepScan/Learn (`F5`), and an interactive **Layers panel** (`Alle` / `Masken` / `Vektor` with visibility toggles and deletion).
- **Multi-Monitor & Mixed-DPI Capture**: Per-monitor DPI-aware snip overlays with negative virtual desktop origin support and active-monitor selection.
- **Three more ways into the editor (Wave 16)**: **Open an image file** from the start page, the "More" menu / `Ctrl+O`, drag & drop, or a command-line path (`PrivateShot.exe bild.png`, `--open-image bild.png`) — PNG, JPEG, BMP, GIF, TIFF and WebP, EXIF orientation applied, alpha composited over white, limited to 12 000 px / 64 MP / 96 MB, RAM-only, and the banner names the file, never its path. **Click a window** on the capture overlay to take exactly that window (double-click still takes a monitor, `Enter` all monitors); the hit-test skips minimized, hidden, cloaked and click-through windows, falls through window-region holes, never takes PrivateShot's own windows, and falls back to the monitor over the desktop. **Scroll capture** (`More → Scrollbereich aufnehmen …`) stitches a scrolling area into one tall image — 25 % overlap, fixed headers and footers kept once, nothing instead of rubbish when a frame cannot be placed, capped at 12 000 rows / 64 MP. Every one of them runs through the same scan → boxes → protection-layer → export-gate chain as a screenshot.
- **Session tray, doubt review and hold-to-compare (Wave 22)**: a new capture or file no longer discards the image in work — it moves to the RAM tray (up to 5 slots, at most 15 % of free memory and 256 MiB; thumbnails are rendered from the redacted state only; every eviction, close, "Alle nullen" and program end overwrites both buffers with `0x00` and verifies it). Switching slots loses nothing: regions, annotations, crop, history and view belong to the slot. In the editor, `Tab`/`Shift+Tab` jump to the next/previous open review box, `Enter` redacts it and moves on, `Del`/`Backspace` releases it as harmless, and holding `Space` shows the unredacted original for comparison (ends on release, focus loss, window change, `Esc` and before every export; it never reaches the export or the history). `F4` gains the profile **Server-/Log-Analyse** (all layers plus IP).
- **Keyboard choice in the capture overlay (Wave 23, block I)**: the overlay can be driven without the mouse. The arrow keys move a point that starts where the pointer is (`Ctrl` = 10 px) and mark the target under it at once; `Shift`+arrow makes it the moving corner of an area whose other corner stays; `PgUp`/`PgDn` jump to the middle of the monitor above or below, `Home`/`End` to the leftmost or rightmost one (the one sharing more width wins, then the nearer); `Enter`/`Space` takes the span from 2 × 2 px (under that the overlay says „Bereich zu klein“ and stays open), and everything as before when no span is under way; `Ctrl`+`Enter` takes the window under the point the way a click would; `Esc` takes a span back first and cancels on the second press, a change of focus ends a span. The keys share the path of the mouse: one hit test, one frame, one take-over. The key hints join the instruction bar after the first key that did something, in a long or a short version chosen by the measured text width.
- **7 Protection Layers (`F4`)**: Six standard layers — person names, phone/fax, e-mail, finance/IBAN/tax-ID/API secrets, address/birth date, learned patterns — plus the **opt-in IP layer** for IPv4/IPv6 literals, which are online identifiers under GDPR Art. 4(1). The IP layer is **off by default**, so a build log full of `1.2.3.4` stays untouched; one click (or `--enable-ip-address`) switches it on and addresses are redacted as `IP_ADDRESS`. Switched on, it still leaves version shapes (`1.2.3.4`), loopback addresses (`127.0.0.1`) and a software version printed right behind a word that ends in "version" (`Version 2.3.4.5`, `App-Version: 2.3.4.5`) untouched, while a quad with a port (`2.3.4.5:8443`) is read as a service address even behind that word. A bracketed literal with a port (`[2001:db8::1]:443`, `[203.0.113.9]:443`) is read as an address too; only a valid port (1–65535) may follow the closing bracket, and the rules for version shapes and loopback addresses apply to the host inside. An address is also read the way tools print it — with a path behind it (`192.0.2.5/admin`), with a bracketed remark (`192.0.2.5(Preferred)`), behind a login (`user@192.0.2.5`) or as a Windows network path.

---

## Optional External LLM DeepScan (`LiquidAI/d1-2B-ONNX`) — Not Required

PrivateShot works **100 % standalone without any external LLM**. Its built-in offline stack (`Windows.Media.Ocr` + embedded `DistilBERT NER INT8` + Layout MLP + 24D System-1 + embedded contrastive fallback) is trained and measured by the reproducible offline script `benchmarks/train_seed_knowledge.py`, which reaches `96.8 %` cold-start recall on its held-out synthetic split (`30/31`, precision `100 %`, `0` false positives). The independent comparison benchmark described in `BENCHMARK_REPORT.md` is currently not runnable and is therefore not cited as a figure here.

If you want an **optional** multimodal second-pass scan for hard prose/email body names:
- **Official upstream model:** [`LiquidAI/d1-2B-ONNX`](https://huggingface.co/LiquidAI/d1-2B-ONNX) (~1.95 GB total).
- **License notice:** Released under **LFM Open License v1.0** (source-available, free commercial use under \$10M USD annual revenue) — therefore **never bundled** in this MIT repository or release archives.
- **Why not downloaded inside `PrivateShot.exe`?** Keeping `PrivateShot.exe` strictly at `0` network DLLs means downloads must stay outside the core binary. Use the separate, auditable SHA-256-verified companion script instead:

```powershell
# Downloads official LiquidAI/d1-2B-ONNX files, verifies pinned SHA-256 hashes,
# and compiles lfm_bpe.bin into %LOCALAPPDATA%\PrivateShot\models\d1-2B-ONNX\
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\fetch_optional_lfm3.ps1
```

---

## Known Limitations (Honest Scope)

- **Synthetic benchmarks only**: Published accuracy figures come from synthetically rendered test images (`BENCHMARK_REPORT.md`), not real-world user screenshots.
- **Printed text only**: Faces, handwriting, signatures, and stamps are not detected automatically (use manual mask tool `M`).
- **Running prose & small fonts**: Names embedded in free-form prose or email body text are the main recall gap (once marked and learned via `F5`, subsequent matches are detected). Very small fonts (~11 px), heavy JPEG compression, and monospace slashed zeros (`00`) can degrade `Windows.Media.Ocr` output.
- **File Guard formats**: Scans images (a multi-page TIFF or an animated GIF is a page per picture, exported as a PDF copy), PDFs (max. 50 pages), `.msg`, and `.eml` only — not Office documents (`.docx`/`.xlsx`/`.pptx`), `.pst`, archives, or file metadata (EXIF/PDF properties).

---

## Build & Verification (Windows 10/11 x64)

### Prerequisites
- Windows 10 or Windows 11 (64-bit) with `Windows.Media.Ocr` language pack
- Visual Studio 2022 or 2026 (Build Tools or IDE) with **Desktop development with C++** and Windows 10/11 SDK
- Python 3.12+

### Step-by-step Build & Test

```powershell
# 1. Install build, test, and lint dependencies
python -m pip install -r requirements-dev.txt

# 2. Fetch and SHA-256-verify the pinned DistilBERT NER INT8 model (AFL-3.0, ~136 MB)
python scripts/fetch_models.py

# 3. Compile PrivateShot.exe, PrivateShot-Setup.exe, and run native self-tests + PE IAT check
python build_native.py

# 4. Compile headless benchmark evaluator (required for native C++ regression tests in pytest)
python benchmarks/build_bench.py

# 5. Run full offline test suite, linter, typechecker, and public hygiene gate
python -m pytest tests/ -v
python -m ruff check .
python -m mypy
python scripts/check_public_hygiene.py --history

# 6. Release gate: GO/NO-GO over every publishing precondition
#    (includes the check that the newest public tag carries the privacy fixes)
python scripts/release_readiness.py
```

### Direct Binary Self-Tests, Knowledge Harmonization & Packaging

```powershell
.\build\PrivateShot.exe --inspect-resources
.\build\PrivateShot.exe --self-test .\build\selftest_out.png
.\build\PrivateShot.exe --test-v2-workflow
.\build\PrivateShot.exe --test-v3-annotations
.\build\PrivateShot.exe --test-export-policy
.\build\PrivateShot.exe --test-ink-growth
.\build\PrivateShot.exe --test-blur-scale
.\build\PrivateShot.exe --test-knowledge-pack
.\build\PrivateShot.exe --validate-knowledge-pack .\models\privateshot_seed_knowledge.json
.\build\PrivateShot.exe --test-file-guard
.\build\PrivateShot.exe --test-diag-pipe

# Export, merge, or harmonize Zero-PII Knowledge Packs (supports v3 16D -> v4 24D)
.\build\PrivateShot.exe --export-knowledge-pack .\team_knowledge_pack.json
.\build\PrivateShot.exe --merge-knowledge-pack .\team_knowledge_pack.json
python scripts/harmonize_seed_knowledge.py --base models/privateshot_seed_knowledge.json --pack .\team_knowledge_pack.json --dry-run

# Build zero-footprint portable folder + ZIP
python package_portable.py
```

### Public Showcase Screenshots

The four screenshots in [`docs/screenshots/`](docs/screenshots/) are rendered by the
shipped binary itself, so they can drift away from the product. The gate compares
them byte for byte with what the current build renders:

```powershell
python scripts/check_showcase_freshness.py            # check
python scripts/check_showcase_freshness.py --update    # re-render after a UI change
```

The byte comparison is a local gate on purpose: the renderer draws text with
ClearType, so another Windows build rasterises the glyphs differently. CI only
proves that the renderer still produces all four PNGs in the documented size.

---

## License, Documentation & Contributing

Source code is licensed under the [**MIT License**](LICENSE). Third-party model weights and runtime libraries are documented in [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) and [`models/README.md`](models/README.md).

- [**README.de.md**](README.de.md) — Deutsche Kurzanleitung für Anwender & Datenschutzbeauftragte
- [**GitHub Wiki**](https://github.com/Ralle1976/privateshot-studio/wiki) (mirrored from [`docs/wiki/`](docs/wiki/Home.md)) — Architecture map, GDPR verification commands, optional LFM-3 setup, German user guide
- [**Video Walkthroughs (6 Chapters, MP4 + WebM)**](https://ralle1976.github.io/privateshot-studio/) — HTML5 studio player with Safari/iOS-compatible H.264/AAC MP4 and WebM fallback
- [`ARCHITECTURE_NOTE.md`](ARCHITECTURE_NOTE.md) — Native C++17 architecture, RAM zeroization, IPC security model
- [`BENCHMARK_REPORT.md`](BENCHMARK_REPORT.md) — Synthetic benchmark methodology & honest limitations
- [`CONTRIBUTING.md`](CONTRIBUTING.md) — DCO (`git commit -s`), PR rules, and local verification gates
- [`SECURITY.md`](SECURITY.md) — Security reporting and threat model
- [`ROADMAP.md`](ROADMAP.md) — Shipped milestones and upcoming scope
