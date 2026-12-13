# Architecture & Code Map (Contributor Guide)

This page maps the repository so new contributors can locate modules quickly without reading thousands of lines blindly.

## 1. Module Map

### Native C++17 Core (`src/native/`)
| File(s) | Responsibility | Test Entrypoint |
|---|---|---|
| `redaction_ops.h/.cpp` | Pure-BGRA pixel burning (`Blackout`, `Pixelate`, `Blur`, `SmartFill`) & pixel-level `VerifyBurnedBox` proof | `--test-v2-workflow` |
| `annotation_ops.h/.cpp` | 11-tool vector & pixel engine (5 arrow styles, shapes, highlighter, pen, text, step badges, eyedropper/HSV, 4K-safe iterative scanline flood-fill, crop, 50-step `StudioHistory`, and 3-stage `RenderFinalStudioExport`) | `--test-v3-annotations` |
| `studio_ui.h/.cpp` | 4-zone Studio UI layout & GDI+ painting (48 px header, 54 px icon rail, 38 px dynamic property bar, HSV/Hex/RGB color picker popover, 9×9 live pipette loupe, collapsible DSGVO & layers sidebar) and the per-image view state `EditorView` (pan, zoom with a held crop, fit at the 10 % floor, clamped placement) | `--render-studio-proof`, `--test-editor-view` |
| `monitor_geometry.h/.cpp` | Multi-monitor virtual desktop math, negative origins, per-monitor DPI scaling | `--test-v2-workflow` |
| `quick_export.h/.cpp`, `v2_ui.h/.cpp` | Export naming templates (`%Y %m %d %H %M %S %n`), `CF_DIB` + `PNG` clipboard hand-off, PNG encoding, toast state | `--test-v2-workflow` |
| `name_list.h/.cpp` | Pure comma/`und` name-list splitter extracted from `ClassifyTokens` | `--self-test` |
| `segment_reread.h/.cpp` | The second reading of a bar-anchored token box (native mirror of `src/pipeline/segment_reread.py`): boxes between the measured separator bars, isolated crops read once at their own size and once at twice, the unchanged file-name rule over those readings; a step with an injected reader (extension hook B-3), pure C++ with no Windows headers | `tests/test_segment_reread.py` (builds with `g++` anywhere) |
| `ip_detect.h/.cpp` | Pure IPv4/IPv6 literal recognizer for the opt-in IP protection layer (no `ws2_32`, no `inet_pton`); version shapes and loopback addresses stay out | `--self-test` |
| `privateshot_inference.h/.cpp` | `Windows.Media.Ocr`, embedded DistilBERT NER INT8, 40-feature layout MLP, 24D Bounded EMA-RMSProp System-1 adapter, Zero-PII Knowledge Pack parser/validator, optional external `d1-2B-ONNX` runner | `--inspect-resources`, `--test-knowledge-pack`, `bench_eval.exe` |
| `file_guard_engine.cpp`, `file_guard_ui.cpp` | Local folder watcher & RAM scanner for images, PDFs (flattened output, max 50 pages), `.msg`, and `.eml` | `--test-file-guard` |
| `diag_pipe.h/.cpp` | Opt-in (`diag_pipe=0` default) local Named Pipe with `PIPE_REJECT_REMOTE_CLIENTS`, user-only SDDL DACL, DPAPI 256-bit token | `--test-diag-pipe` |
| `image_file_io.h/.cpp`, `image_orientation.h/.cpp` | One image decoder for the editor and the file guard (PNG/JPEG/BMP/GIF/TIFF/WebP, 12 000 px / 64 MP / 96 MB limits, alpha composited over white, EXIF orientation 1–8 applied, `SecureZeroAndVerify` on the encoded bytes) | `--test-image-file-io` |
| `window_capture.h/.cpp` | Window hit-test for the capture overlay: z-order, visible/not minimized, cloaked check via `DwmGetWindowAttribute`, window regions, click-through and own-process exclusion, DWM extended frame bounds clipped to the virtual desktop | `--test-window-capture` |
| `snip_overlay*.h/.cpp`, `ui_shapes.h/.cpp` | Region overlay windows (one per monitor), dimmed frozen screen, drag/click/double-click/Enter gestures, hover highlight, instruction bar; pure hit-test and paint helpers kept separate from the window proc | `--test-snip-overlay` |
| `scroll_stitch*.h/.cpp` | Row-signature stitcher: 25 % overlap, fixed header/footer detection, evidence-only slices (scrollbar/caret), nothing instead of rubbish, 12 000 rows / 64 MP caps | `--test-scroll-capture` |
| `scroll_capture*.h/.cpp` | Scroll session: pill with Done/Cancel, click-through frame, 75 ms frame polling, Esc handling, `ScrollCaptureResult` hand-off | `--test-scroll-capture` |
| `capture_proof.*`, `capture_scene.*` | Reproducible screenshot proofs on a second-process synthetic scene (hero, file opened, File-Guard edit, window hover, scroll session, stitched result); reads samples of its own pictures back (desk colour at the edge, the margins of every strip row, the scroll session's status line twice, the status banner of the editor pictures, the File-Guard's two buttons). The Windows CI job renders them on every run, fails when the renderer fails or a picture is missing, and keeps them as a short-lived artifact | `--render-capture-proof` |
| `main_win32.cpp` | The app shell's one translation unit (503 lines): the include block, the export doubt gate (`ResolveExportDoubts`, which the release gate reads from this file as text) and `wmain` (CLI dispatch, window class, message loop). The shell's code is not written here: it goes into the `win32_*.h` part that owns it | Full integration |
| `win32_*.h` (21 parts) | The app shell cut by responsibility, each included by the unit in definition order and each wrapped in its own block of the unit's anonymous namespace (so linkage and initialization order stay what they were in the single file): `win32_app_state.h` (control ids, messages, timers, UI structs, app state, shared forward declarations), `win32_theme_prefs.h`, `win32_draw_helpers.h`, `win32_editor_layout.h`, `win32_learning_ui.h`, `win32_countdown.h`, `win32_capture.h`, `win32_monitor_picker.h`, `win32_image_file_open.h`, `win32_lfm_deepscan.h`, `win32_delay_dialog.h`, `win32_menus_dialogs.h` (`About`, `ShortcutsAiDialog` / Knowledge Hub), `win32_studio_actions.h`, `win32_action_dispatch.h`, `win32_main_window_paint.h`, `win32_edge_sliders.h`, `win32_diag_pipe.h`, `win32_wndproc.h` (the main window procedure), `win32_cli_selftests.h`, `win32_cli_devtools.h`, `win32_proofs.h` | `tests/test_native_unit_split.py` (the shape of the split), `python scripts/app_shell_diff.py <rev> --check` (the shell of a revision, line by line) |
| `installer_main.cpp` | User-space SHA-256-signed installer/uninstaller (no admin required) | `tests/test_privateshot_suite.py` |

### Python Tooling, Verification & Benchmarks
| Path | Purpose |
|---|---|
| `build_native.py` | Compiles C++17 static lib, `PrivateShot.exe`, `PrivateShot-Setup.exe`, verifies `PE-IAT = 0` network DLLs, runs native self-tests |
| `build_native_toolchain.py` | MSVC/Windows-SDK discovery, process runner, and SHA-256 Authenticode signing (imported and re-exported by `build_native.py`) |
| `scripts/fetch_models.py` | Downloads & SHA-256-verifies pinned DistilBERT NER INT8 (AFL-3.0) before build |
| `scripts/fetch_optional_lfm3.ps1` | Optional separate companion downloader for external `LiquidAI/d1-2B-ONNX` (SHA-256 verified, compiles `lfm_bpe.bin`) |
| `scripts/harmonize_seed_knowledge.py` | Zero-PII validator & deterministic `v3 (16D) -> v4 (24D)` seed knowledge pack harmonizer |
| `scripts/check_public_hygiene.py` | Zero-leak CI gate scanning working tree + full `git log --all -p` for secrets, absolute paths, private IPs, or AI markers |
| `scripts/app_shell_diff.py`, `scripts/app_shell_reader.py` | The app shell as one text across its split: the unit with every `win32_*.h` part in place of its include line, compared with a revision. `--check` passes only when nothing but comments was added (a comment line, a comment put at the end of an otherwise unchanged line) and block edges came or went, with every other line in as many blocks as before; the reader tells a comment from what only looks like one (strings, raw strings, character literals, lines a backslash joins). `tests/test_app_shell_diff.py` and `tests/test_app_shell_rules.py` hold both against a small shell of their own |
| `benchmarks/testkorpus/apps_leak.py` + `benchmarks/app_capture_leak_suite.py` | Real-app capture scenes for the leak corpus (terminal build log, banking portal, cloud share, messenger quote, document viewer, plus the `C6` false-alarm control), all 100% invented data; renders anywhere (GDI/ClearType on Windows, metric-similar open-font stand-ins elsewhere) and gates every scene per expected item through a positive-control OCR read (unread items are listed as out of gate scope), the real Python companion write path, pixel-destruction and second-OCR read-back checks |
| `benchmarks/segment_reread_fallback_gate.py` | Engine-run gate for the fallback branch with Windows OCR switched off (`PRIVATESHOT_DISABLE_WINDOWS_OCR=1` mirrors the variable into every engine run): scene S18 must verify the safety axis (`0` leaks / `rest=0` per removed item / `0` false alarms, reporting the removal count), the control scene must stay green, and no other scene may gain a false alarm (a weaker `UNVOLLSTAENDIG` there is tolerated); runs against the shipped `PrivateShot.exe` in the Windows CI job |
| `tests/` | 200+ offline `pytest` unit, security, native-CLI, and hardening tests |

## 2. Hard Invariants (Never Violate in PRs)

1. **Zero network DLLs in `PrivateShot.exe`**: Never link `ws2_32.lib`, `wininet.lib`, `winhttp.lib`, or WebView2.
2. **Single 3-stage export path**: All exports must flow through `privateshot::v3::RenderFinalStudioExport` (`Burn -> Annotate -> Crop`), followed by `SecureZeroAndVerify()` on raw buffers.
3. **No raw pointers in Win32 messages**: Pass only integer generation/request IDs through `PostMessageW` / `SendMessageW`.
4. **Extract new features into pure modules**: Avoid growing `main_win32.cpp` or `privateshot_inference.cpp` directly — follow the pattern of `redaction_ops.*`, `annotation_ops.*`, and `studio_ui.*`.
5. **Shell code goes into its part, never into the unit**: Code that has to live in the app shell's translation unit (`g_app`, the window procedure, the dialogs) goes into the `win32_*.h` part that owns it and never into `main_win32.cpp` itself; a new part is included once, in definition order, and has the same wrapper as the others (lead-in comment, include guard, one anonymous namespace block). Tests that look for something in the shell read it through `tests/app_source.py`, not the unit file alone. Keep every file of the shell under 900 lines; `win32_wndproc.h` (1 464 lines, the window procedure) is the one named exception — it may not grow, and the ceiling of 1500 lines holds for every file. `tests/test_native_unit_split.py` fails otherwise.

## 3. Recommended First Contributions

Check open issues labeled [`good first issue`](https://github.com/Ralle1976/privateshot-studio/labels/good%20first%20issue) and read [`CONTRIBUTING.md`](https://github.com/Ralle1976/privateshot-studio/blob/main/CONTRIBUTING.md) (DCO `git commit -s` required).
