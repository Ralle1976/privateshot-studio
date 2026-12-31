# Architecture & Code Map (Contributor Guide)

This page maps the repository (`main` @ Waves 16–22 + opt-in IP layer) so contributors can locate modules, hard invariants, and current refactoring boundaries without guessing.

---

## 1. Native C++17 Module Map (`src/native/`)

### Core Processing, Redaction & Annotation
| File(s) | Responsibility | Lines (approx.) | Test Entrypoint |
|---|---|---|---|
| `redaction_ops.h/.cpp` | Pure-BGRA pixel burning (`Blackout`, `Pixelate`, `Blur` with box-height-adaptive radius, `SmartFill`) & `VerifyBurnedBox` pixel proof (split candidate <350 LOC in Wave 21) | ~683 | `--test-v2-workflow`, `--test-blur-scale` |
| `annotation_ops.h/.cpp` | 11-tool vector & pixel engine (5 arrow styles, shapes/spotlight, highlighter, pen, inline text, auto-numbered step badges, eyedropper/HSV, 4K-safe iterative scanline flood-fill, crop, 50-step `StudioHistory`, 3-stage `RenderFinalStudioExport`) | ~1,348 | `--test-v3-annotations` |
| `studio_ui.h/.cpp` | 4-zone Studio UI layout, `EditorView` clamped pan/zoom math, 5 CVD palettes, HSV/Hex color picker popover, 9×9 pipette loupe, collapsible DSGVO & layers sidebar | ~2,176 | `--render-studio-proof`, `--test-editor-view` |
| `ui_text.h/.cpp` & `ui_shapes.h/.cpp` | Unified text rendering (`Segoe UI` + `Segoe UI Symbol` fallback for 20 status glyphs) & GDI+ shape helpers (`tests/test_ui_glyph_contract.py`) | small | `tests/test_ui_glyph_contract.py` |
| `ui_strings.h/.cpp` & `ui_strings_selftest.h/.cpp` | Catalog of interface text (block M): every string German beside English in the source, `{0}`–`{9}` placeholders, `ui::Num` (decimal comma in German, point in English), the language of a start as a pure computation; a per-file ratchet over literal wide strings keeps the rest of `src/native/` from growing new text | small | `--self-test` (runs `RunUiStringsSelfTest`), `tests/test_ui_string_catalog.py` (built with g++/clang++) |
| `dialogs_ui.h/.cpp` | Native About dialog (logo in the header, system menu, `Ansicht ▾`; `F1` opens the manual, not this dialog) & Shortcuts / AI Knowledge Hub dialog (`F8`) | ~1,070 | `--test-knowledge-pack`, `tests/test_f1_opens_manual.py` |

### Capture, File Opening & Scrolling
| File(s) | Responsibility | Lines (approx.) | Test Entrypoint |
|---|---|---|---|
| `monitor_geometry.h/.cpp` | Multi-monitor virtual desktop math, negative origins, per-monitor DPI scaling | small | `--test-v2-workflow` |
| `snip_overlay*.h/.cpp` | Interactive capture overlay: `snip_overlay.cpp` (window procedure, `HandleKey`), `_paint.cpp` (frame, instruction bar, note), `_target.cpp` (hit test, jump keys). Mouse: drag, window-click, monitor double-click, all-monitors Enter. Keyboard (block I): arrows move a point, Shift+Arrow spans an area, Bild/Pos1/Ende jump monitors, Ctrl+Enter takes the window under the point | modular | `--test-snip-overlay [dir]` (`_selftest.cpp`, `_selftest_keys.cpp`, `_selftest_proof.cpp`, `_selftest_parts.h`; the dir gets `privateshot_capture_overlay_keys.png`) |
| `window_capture.h/.cpp` | Visible Z-order window target resolution (skips cloaked/minimized/click-through/own overlay, crops DWM extended frame bounds) | modular | `--test-window-capture` |
| `scroll_capture*.cpp` & `scroll_stitch*.cpp` | Vertical RAM-only scroll capture pill & row-signature stitcher (25% overlap, static header/footer stripping, 12k-row / 64 MP cap) | modular | `--test-scroll-capture` (runs stitcher + capture self-tests), `tests/test_scroll_capture.py` |
| `image_decode.h/.cpp`, `image_file_io.h/.cpp` & `image_orientation.h/.cpp` | Shared WIC/GDI+ decoder for PNG/JPEG/BMP/GIF/TIFF/WebP (12k px / 64 MP / 96 MB limit, fail-closed header size of every picture incl. the GIF canvas, picture count of a multi-page TIFF / animated GIF,  EXIF orientation, alpha-over-white, zero path leakage) | modular | `--test-image-file-io` |
| `quick_export.h/.cpp`, `v2_ui.h/.cpp`, `export_policy.h/.cpp` | Export naming templates (`%Y %m %d %H %M %S %n`), `CF_DIB` + `PNG` clipboard hand-off excluding cloud/history, unified export doubt policy (`Yes`/`No`/`Cancel`) | modular | `--test-v2-workflow`, `--test-export-policy` |
| `session_tray.h/.cpp` & `session_tray_selftest.h/.cpp` | Wave 22 RAM-bounded Multi-Capture Session-Tray (`<= 5 slots`, `min(256 MiB, 15% ullAvailPhys)`, `< 512 MiB` 1-slot fallback), redacted-only thumbnails, deterministic eviction + `SecureZeroAndVerify`, Rapid-Review focus helper (`FindNextReviewIndex`) | `<= 334` / modular | `--test-session-tray`, `--render-tray-proof`, `tests/test_session_tray.py` |
| `session_messages.h` & `snip_overlay_selftest_session.cpp` | Block N for a capture under way: lock, logoff, a cut RDP line, standby and a monitor/DPI change end the capture the way `Esc` ends it and zero the darkened copy of the screen. One table, asked by every capture window (overlay, scroll pill, countdown) | `~59` / `~75` | `--test-snip-overlay`, `--test-scroll-capture`, `tests/test_session_capture_end.py` |

### Inference, PII Detection & File Guard
| File(s) | Responsibility | Lines (approx.) | Test Entrypoint |
|---|---|---|---|
| `privateshot_inference.h/.cpp` | `Windows.Media.Ocr`, embedded DistilBERT NER INT8, 40-feature layout MLP, 24D Bounded EMA-RMSProp System-1 adapter, Zero-PII Knowledge Pack parser/validator, optional external `d1-2B-ONNX` runner | ~12,190 (long-term split target) | `--inspect-resources`, `--test-knowledge-pack` (the self-test of the refused packs stands in `win32_knowledge_pack_reject.h`), `bench_eval.exe` |
| `ip_detect.h/.cpp` | Pure IPv4/IPv6 literal recognizer for the opt-in 7th layer in `F4` (no `ws2_32`, no `inet_pton`); excludes version shapes & loopback per `IpDetectPolicy` | ~497 | `--self-test`, `ip_detect_selftest.cpp` |
| `segment_reread.h/.cpp` | Isolated second-pass crop re-reading between measured separator bars on both OCR frontends (`hook B-3`) | ~533 | `tests/test_segment_reread.py`, `benchmarks/segment_reread_fallback_gate.py` (no native CLI self-test switch) |
| `name_list.h/.cpp`, `name_in_filename.h/.cpp`, `fragment_anchor.h/.cpp`, `credential_label.h/.cpp`, `label_glue.h/.cpp`, `label_value.h/.cpp`, `key_rescue.h/.cpp` | Pure structural detectors extracted from `privateshot_inference.cpp` | modular | `bench_eval.exe` & self-tests |
| `file_guard_engine.cpp`, `file_guard_ui.cpp` & `file_guard_output_name.h` | Local folder watcher & RAM scanner for images (a multi-page TIFF or an animated GIF is a page per picture, max 50, copied as a PDF), PDFs (flattened image-PDF export, max 50 pages), `.msg`, and `.eml`. Two rules: the guard's own output `<name>_geschwaerzt` goes through no scan again (name rule in `file_guard_output_name.h`, `<string>` only), and a file the live way read goes not through the scanner twice while it stays as it is (a memory of at most 4096 paths, emptied by a new engine or mask) | ~5,701 / ~2,793 / `~31` | `--test-file-guard`, `tests/test_guard_own_output.py` (builds the name rule with `tests/native/file_guard_output_name_main.cpp`) |
| `diag_pipe.h/.cpp` & `diag_pipe_answer.h` | Opt-in (`diag_pipe=0` default) local Named Pipe with `PIPE_REJECT_REMOTE_CLIENTS`, user-only SDDL DACL, DPAPI 256-bit token. Every answer is held against the rule in `diag_pipe_answer.h` before it leaves the process: coordinates, confidence values, file names - no text, picture or path | ~2,405 | `--test-diag-pipe`, `tests/test_diag_pipe_answers.py` |
| `installer_main.cpp` | User-space SHA-256-signed installer/uninstaller (no admin required) | ~865 | `tests/test_privateshot_suite.py` |

### Wave 18 / Wave 22 App-Shell Modularization (`main_win32.cpp` + 26 `win32_*.h` parts)
Since Wave 18 (`99321b0`, extended in Wave 22 and by block N), the Win32 shell is split across `main_win32.cpp` (~666 lines: include order, Per-Monitor-DPI initialization for UI selftests, `ResolveExportDoubts`, `wmain`) and 26 cohesive `win32_*.h` parts compiled into one translation unit (verified line-for-line by `scripts/app_shell_diff.py` and `tests/test_native_unit_split.py`):
- **State & Preferences:** `win32_app_state.h`, `win32_theme_prefs.h`, `win32_draw_helpers.h`, `win32_settings_file.h` (one reader and one writer of the settings file, a damaged field costs its default, a save goes through a file beside the old one; `--test-settings`)
- **Capture & File Entry:** `win32_capture.h`, `win32_countdown.h`, `win32_monitor_picker.h`, `win32_image_file_open.h`, `win32_edge_sliders.h`, `win32_delay_dialog.h`, `win32_session_limits.h` (no raised start, one process per session - decided before any window exists; `--test-session-limits`)
- **Editor & Actions:** `win32_editor_layout.h`, `win32_studio_actions.h`, `win32_action_dispatch.h`, `win32_session_tray.h`, `win32_main_window_paint.h`, `win32_menus_dialogs.h`, `win32_wndproc.h`
- **Learning, DeepScan & Diag:** `win32_learning_ui.h`, `win32_lfm_deepscan.h`, `win32_diag_pipe.h`, `win32_knowledge_pack_reject.h` (the part of `--test-knowledge-pack` that sends refused packs through the import way, every field of the stats compared)
- **CLI Self-Tests & Proof Harnesses:** `win32_cli_selftests.h`, `win32_cli_devtools.h`, `win32_proofs.h`, `win32_tray_proof.h`, `capture_proof*.cpp`, `capture_scene.*`, `selftest_desktop.h`
- **Outside the parts:** `console_attach.h`, header-only, not one of the 26. A process started from a console gets that console with `AttachConsole`, but its standard streams keep pointing nowhere until they are reopened on the console devices. This is the one place the sources call `freopen` (MSVC notes it as C4996; a part of the shell may hold no directive to silence that), used by `main_win32.cpp`, `installer_main.cpp` and `win32_cli_devtools.h` (`tests/test_console_attach.py`).

---

## 2. Python Tooling, Parity Twins & Benchmarks

| Path | Purpose |
|---|---|
| `build_native.py` & `build_native_toolchain.py` | Compiles C++17 static lib, `PrivateShot.exe`, `PrivateShot-Setup.exe`, checks `PE-IAT = 0` network DLLs, runs native self-tests |
| `src/pipeline/ip_literals.py` & `src/pipeline/text_compare.py` | Python reference twins for IP literal syntax & diacritic-folding leak-gate word matching (deliberately conservative vs. native `IpDetectPolicy`) |
| `src/pipeline/fragment_anchor.py`, `post_passes.py`, `segment_reread.py`, `redaction_region.py`, `mbert_ner.py` | Reference pipeline stages matching native detector behavior |
| `benchmarks/studio_export_leak_gate.py` & `benchmarks/independent_ocr.py` | Wave 19 export-reread gate (`PrivateShot.exe --redact-png` + pixel-level burn proof + independent OCR model family verification) |
| `benchmarks/app_capture_*.py` & `benchmarks/segment_reread_fallback_gate.py` | Real-app capture corpus (`S17`–`S28`, `C6` control), ONNX fallback re-read gate, and Windows ClearType verification |
| `scripts/check_public_hygiene.py` & `scripts/commit_email_audit.py` | Zero-leak CI gate scanning working tree + git history for secrets, absolute paths, private IPs, email leaks, or AI markers |
| `scripts/release_readiness.py` & `scripts/check_showcase_freshness.py` | Full GO/NO-GO release gate & byte-for-byte screenshot freshness verifier |
| `tools/diag_pipe.py`, `diag_config.py`, `diag_dpapi.py` | Split Python diagnostic client for opt-in Named Pipe inspection |

---

## 3. Hard Invariants (Never Violate in PRs)

1. **Zero network DLLs in `PrivateShot.exe`:** Never link `ws2_32.lib`, `wininet.lib`, `winhttp.lib`, or WebView2. Pure string logic only for URLs/IPs (`ip_detect.*`).
2. **Single 3-stage export path:** All exports must flow through `privateshot::v3::RenderFinalStudioExport` (`Burn -> Annotate -> Crop`), preceded by `ResolveExportDoubts` and followed by `SecureZeroAndVerify()` on raw buffers.
3. **No raw pointers in Win32 messages:** Pass only integer generation/request IDs through `PostMessageW` / `SendMessageW` (see `DiagSnapshotBridge` in `win32_app_state.h`).
4. **Extract new features into pure modules:** Never dump new logic into `main_win32.cpp` or `privateshot_inference.cpp` — put Win32 shell glue into the dedicated `win32_*.h` part and new algorithms into standalone `.h/.cpp` units.

---

## 4. Known Architecture Backlog (Honest Open Items)

- **`redaction_ops.cpp` (683 LOC):** Scheduled for modular split (Wave 21) alongside `VerifyBurnedBox` per-pixel ownership accounting (`S19`, `S27`).
- **Large legacy files (`privateshot_inference.cpp` ~12.2k LOC, `file_guard_engine.cpp` ~5.7k LOC, `win32_wndproc.h` ~1.46k LOC):** Remain slated for incremental extraction when their behavior is touched (`win32_wndproc.h` keeps its single-procedure structure until a message-handler change requires splitting it).
- **IP-Layer P2 Follow-ups:** Token joining across whitespace/line breaks and second-pass crop re-reading for the opt-in IP detector (`13/18` / `8/18` in current proof scene).
- **Large-Font & `ß` OCR Handling (`S16`, `S28`):** Remaining incomplete corpus items stem from large-font frontend splitting and uppercase `ß` behavior rather than the blur engine.

See the wiki page [Contributing](https://github.com/Ralle1976/privateshot-studio/wiki/Contributing) (`git commit -s` DCO required) and open [`good first issue`](https://github.com/Ralle1976/privateshot-studio/labels/good%20first%20issue) tickets before opening a PR.
