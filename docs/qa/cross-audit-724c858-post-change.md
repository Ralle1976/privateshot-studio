# Post-Change Cross-Audit (`main @ 724c858`)

**Date:** 2026-12-30  
**Audited revision:** `main @ 724c8583f93f0467eaa0bf0a5cb0cd0aa9d7ab8a` (`docs: record the fourth step of the second wave's acceptance`)  
**Change window audited:** `9e2aca9..724c858` (`1b02a26`, `7eb9713`, `e6f5879`, `ebfb170`, `71af1a6`, `724c858`) plus cross-cutting sibling modules across `src/native/`, `src/pipeline/`, `tools/`, `docs/wiki/`, and `PrivateShot_Hilfe.html`.  
**Mode:** Diagnosis & issue tracking only (no production code changes).

---

## 1. Automated Verification Baseline

| Check | Result |
|---|---|
| `pytest -q --tb=short` (Linux) | `1478 passed, 237 skipped` (0 failures) |
| `ruff check .` | `All checks passed!` |
| `mypy` (`pyproject.toml` default scope) | `Success: no issues found in 41 source files` |
| `python3 scripts/check_public_hygiene.py` | `PASS` (0 findings, working tree + HEAD history) |
| GitHub Actions CI on `724c858` | `success` (runs `52790088480`, `52771589044`) |
| `docs/wiki/*.md` internal link & back-link check | `0` broken wiki links, `0` `blob/main/*.md` back-links |

---

## 2. E2E & Visual Inspection (`PrivateShot_Hilfe.html` & Studio Screenshots)

### `PrivateShot_Hilfe.html` (Headless Chromium, 8 Viewport/Theme Combinations)

Measured DOM bounding boxes, horizontal overflow (`scrollWidth - clientWidth`), `elementFromPoint` anchor occlusion on `#betrieb`, touch-target heights, and visually inspected rendered screenshots:

| Viewport | Scheme | Horizontal Overflow | Sticky `.topbar` Height | `#betrieb` Occluded | Min Nav Height |
|---|---|---:|---:|---|---:|
| Desktop FHD (`1920x1080`) | Light / Dark | `0 px` | `126 px` | Yes (`headingTop: 0`) | `35 px` |
| Desktop QHD (`2560x1440`) | Light | `0 px` | `76 px` | Yes (`headingTop: 0`) | `35 px` |
| Tablet Landscape (`1180x820`) | Light | `0 px` | `169 px` | Yes (`headingTop: 0`) | `35 px` |
| Tablet Portrait (`820x1180`) | Light | `+83 px` | `213 px` | Yes (`headingTop: 0`) | `35 px` |
| Smartphone Landscape (`852x393`) | Light | `+51 px` | `169 px` | Yes (`headingTop: 0`) | `35 px` |
| Smartphone Portrait (`393x852`) | Light / Dark | `+464 px` | `251 px` | Yes (`headingTop: 0`) | `28 px` |

- Layout overflow, sticky header occlusion, missing dark mode, and sub-44px nav links confirm open issue **#56** (no duplicate created).
- Visual screenshot inspection of `#betrieb` additionally exposed factual contradictions against shipped N12/N8/N9 behavior (filed as **#64**).

### Studio Showcase Screenshots (`docs/screenshots/`)

Visually reviewed all four committed PNGs (`privateshot_v3_studio_dark.png`, `privateshot_v3_studio_light.png`, `privateshot_v3_pipette_colorpicker.png`, `privateshot_v3_knowledge_hub.png`): clean contrast, zero clipping or overlapping controls, legible typography across Light and Dark themes.

---

## 3. New Confirmed Findings (GitHub Issues Filed)

| Issue | Severity | Area | Summary |
|---|---|---|---|
| **#60** | High | UI / WYSIWYG Preview | `ApplyDeepScanReport` (`src/native/win32_lfm_deepscan.h:111-236`), F5 `CommitActiveScreenLearning` (`src/native/win32_learning_ui.h:563-598`), and `ResolveExportDoubts` (`src/native/main_win32.cpp:132-135`) mutate `g_app->regions` without calling `g_app->studio.MarkPreviewDirty()`, leaving `EnsureStudioPreviewBuffer` (`src/native/studio_ui.cpp:2318-2322`) and `RefreshActiveTrayThumbnailIfNeeded` (`src/native/win32_session_tray.h:42`) serving stale unredacted preview pixels beneath red borders. |
| **#61** | High | DeepScan / Concurrency | (1) `ApplyDeepScanReport` ignores `user_overridden` in `kind == "review"` (`win32_lfm_deepscan.h:111-121`) and candidate merge (`lines 150-185`), flipping user-released `SAFE` boxes back to `REDACT`. (2) `WM_LFM_DONE` (`win32_wndproc.h:173-191`) calls `OnLfmDeepScanDone(..., nullptr)` even when `have == false`; proven via native C++17 harness that a spoofed message blocks the UI thread on `worker.join()` while active (`ui_blocked_ms=120`) and triggers fake `DeepScanDiscarded` toasts when idle. (3) `StartLfmDeepScan` (`win32_lfm_deepscan.h:21-25`) downgrades/drops manual scans queued during an older scan to `pending_auto`. |
| **#62** | Medium-High | Security / Win32 IPC | Cross-cutting scan of all `CALLBACK` window procedures after `7eb9713` & `71af1a6` found 11 unchecked sibling `lParam` struct casts: `WndProc` `WM_GETMINMAXINFO` (`win32_wndproc.h:157`), `EdgeSliderWndProc` `WM_NCCREATE` (`win32_edge_sliders.h:126`), `PillProc` `WM_CREATE` & `WM_DRAWITEM` and `RingProc` `WM_CREATE` (`scroll_capture_window.cpp:118,157,229`), `QuickNameDlgProc` (`win32_studio_actions.h:532`), `DelayDialogWndProc` (`win32_delay_dialog.h:182`), `MonitorPickerWndProc` (`win32_monitor_picker.h:216`), `LearnStepDialogWndProc` (`win32_learning_ui.h:379`), `AboutDialogWndProc` & `ShortcutsAiDialogWndProc` (`dialogs_ui.cpp:190,822`), and `WizardWndProc` (`installer_main.cpp:610`). |
| **#63** | Medium | Capture / Session Hygiene | `CaptureScreenRectToEditor` (`src/native/win32_monitor_picker.h:377-391`) stashes and clears the active editor slot before `CaptureRectToRAM` succeeds, leaving the editor blank on capture failure; `RunVisualMonitorPicker` (`lines 474-478`) drops `WM_QUIT` without `PostQuitMessage(0)` and `MonitorPickerWndProc` ignores `session::EndsCapture` on display/session changes. |
| **#64** | Low-Medium | Documentation | `PrivateShot_Hilfe.html:764` still states that Save/Replace/QuickSave stay silent without warning when profile writing fails (contradicting shipped N12 and `docs/wiki/Einstellungen-und-Schutzebenen.md:52`), and `PrivateShot_Hilfe.html:830` reports `7 packs refused` instead of the shipped `10` in `src/native/win32_knowledge_pack_reject.h` while omitting `N9 learning step` and `N9 copies`. |

---

## 4. Existing Open Issues Verified (No Duplicates Filed)

- **#59** (`native-decode-overlay`): WIC fail-closed header / GIF canvas / `snip_overlay.cpp` `lpCreateParams` null check / `capture_proof.cpp` unconditional `EndOverlay` — open, distinct from #62.
- **#58** (`ui`): `last_banner_is_success` unused in paint, F5 dialog green style on `!saved`, failed Guard/Save warning drops — open, distinct from #60.
- **#57** (`engine`): `ClassifyTokens` omitting BGRA on 5 sibling callers — open, distinct from #60.
- **#56** (`ui`): `PrivateShot_Hilfe.html` mobile/tablet overflow, sticky topbar occlusion, touch targets, dark mode — re-confirmed on `724c858`, distinct from #64.
- **#55** (`guard`): `IsRedactedCopyName` case-sensitivity — open.
- **#54** (`cli`): `--help` missing `--test-session-limits` / `--test-settings`, `--yes` argument order — open.
- **#53** (`documentation`): Public wiki sync pending maintainer go — open.
- **#24** (`cli`): Observations bundle — open.
- **#4** (`packaging`): Official winget manifest — open.
