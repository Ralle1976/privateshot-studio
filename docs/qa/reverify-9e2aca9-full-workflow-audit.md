# QA Re-Verify & Full-Workflow Audit — `main @ 9e2aca9`

- **Repository:** `Ralle1976/privateshot-studio`
- **Audited Commit:** `9e2aca9c87b631a4e2eba9cd2539310e3f3f4da8` (*fix: harden learning banner flow, build benchmark logging, and public hygiene*)
- **Date:** 2026-12-30
- **Scope:** Full-workflow verification across cross-cutting native C++17 modules, Python tooling/hygiene gates, Windows CI capture proofs (run `52729314734`), and interactive HTML manual (`PrivateShot_Hilfe.html`) across desktop, tablet, and smartphone viewports in light and dark schemes.

---

## 1. Automated Gate Baseline

| Check | Scope | Result |
| --- | --- | --- |
| `pytest -q --tb=short` (Linux host) | Full offline suite + native `g++` harnesses (`learn_banner_check`, `file_guard_output_name`, `scroll_stitch_selftest`, `segment_reread_selftest`, `ui_strings_check`) | **PASS** (`1463 passed, 237 skipped`) |
| `python3 scripts/check_public_hygiene.py` | Working tree + `HEAD` Git history | **PASS** (`0 findings`) |
| `python3 -m ruff check .` | Python codebase | **PASS** (`All checks passed!`) |
| `python3 -m mypy` | 41 typed Python source files | **PASS** (`0 issues`) |
| GitHub Actions CI run `52729314734` | `hygiene-and-lint` + `windows-build-and-firewall-test` (MSVC build, zero-warning log gate, ClearType/leak/reread/blindspot gates, capture/editor/tray/overlay/session-limits/settings self-tests, Windows Firewall outbound block) | **PASS** (all steps green) |

### Code Quality Check (Wave 2 Additions)
Reviewed new and updated wave-2 modules (`win32_settings_file.h`, `win32_session_limits.h`, `win32_knowledge_pack_reject.h`, `file_guard_output_name.h`, `ui_strings.cpp`, `diag_pipe_answer.h`, `hygiene_iban.py`): flat control flow, clear domain names, concise why-comments, no wrapper bloat or empty error handlers (**Handwerklich**).

---

## 2. Visual Proof Inspection

### 2.1 Windows CI Capture & Tray Proofs (Run `52729314734`)
Downloaded and visually inspected rendered `PrivateShot.exe` PNG proofs from CI artifact `capture-proofs`:
- `privateshot_capture_hero.png`: clean dark-theme layout, legible toolbar/cards/status strip, version badge `v3.1.0`, zero overlap.
- `privateshot_capture_overlay_keys.png`: wide & narrow monitor hint bars, keyboard span highlight, `Bereich zu klein` pill, and `Strg+Eingabe` window selection rendered cleanly.
- `privateshot_wave22_tray_multi.png`, `privateshot_wave22_rapid_review.png`, `privateshot_wave22_compare_peek.png`: multi-slot RAM tray strip, rapid doubt review focus + inline action hint, and red non-export compare pill render without clipping or overlap.
- `privateshot_capture_guard_edit.png`, `privateshot_capture_file_opened.png`, `privateshot_capture_scroll_result.png`, `privateshot_capture_scroll_session.png`, `privateshot_capture_window_hover.png`, `privateshot_capture_editor_strip_open.png`: editor banners, scroll capture pill, and long-strip zoom fit render cleanly.

### 2.2 Offline Manual (`PrivateShot_Hilfe.html`) Universal-Device & DOM Audit
Tested `PrivateShot_Hilfe.html` in headless Chromium across six viewports in both `light` and `dark` color schemes (`extReq = 0`, `brokenAnchors = 0`, `consoleErrors = 0`, `pageErrors = 0`):

| Viewport | Scheme | Horizontal Overflow | Overflowing Elements | Small Touch Targets (`<44px`) | External Requests |
| --- | --- | ---: | ---: | ---: | ---: |
| Desktop FHD (`1920x1080`) | Light / Dark | `0 px` | `0` | `13` | `0` |
| Desktop QHD (`2560x1440`) | Light / Dark | `0 px` | `0` | `13` | `0` |
| Tablet Landscape (`1180x820`) | Light / Dark | `0 px` | `0` | `13` | `0` |
| Tablet Portrait (`820x1180`) | Light / Dark | **`+83 px`** | `22` | `13` | `0` |
| Smartphone Landscape (`852x393`) | Light / Dark | **`+51 px`** | `21` | `13` | `0` |
| Smartphone Portrait (`393x852`) | Light / Dark | **`+464 px`** | `25` | `13` | `0` |

Visual inspection of `#sicherheit` and `#betrieb` at `393x852` confirmed both severe table clipping (Table 0 = `849 px`, Table 2 = `469 px`, Table 3 = `548 px` with no horizontal scroll wrapper) and sticky `.topbar` occlusion of the anchored `#betrieb` / `#sicherheit` headings and first table rows.

---

## 3. Confirmed Findings & Filed GitHub Issues

Checked open issues beforehand (`#4`, `#24`, `#53` — public wiki sync already tracked in `#53`). Filed five new, non-duplicate `qa-audit` issues (no production code modified during this audit):

| Issue | Key | Severity | Summary |
| --- | --- | --- | --- |
| **#57** | `engine:classify-tokens-drops-bgra-reread` | **High** | `ClassifyTokens` still omits BGRA pixels (`bgra == nullptr`) on 5 sibling product callers: F5 learn reclassify (`win32_learning_ui.h:565`), IP-layer toggle (`win32_menus_dialogs.h:196`), and all 3 File Guard paths (`file_guard_engine.cpp:3303, 3980, 4110`). Pressing F5 or toggling the IP layer silently un-redacts auto-detected `segment_reread` PII regions and blocks IP reread after `ip_speicher.bgra` is cleared. |
| **#58** | `ui:learn-banner-warning-style-and-paths` | **Medium-High** | Four gaps in the hardened learning-warning flow: (1) `last_banner_is_success` has 0 readers in `src/` — `PaintMainWindow` (`win32_main_window_paint.h:212-231`) renders warnings in the same cyan style as successes and wraps/clips long `LearningNotWrittenAfter` strings in 26 px; (2) `PaintLearnStepDialog` (`win32_learning_ui.h:204, 226-237`) shows green border/subtitle and `"Lernschritt erfolgreich ausgeführt"` with right-clipped `PointF` text when `!info.saved`; (3) `ID_BTN_GUARD_COMMIT_REPLACE` drops `!profile_written` on failed/cancelled replace and overwrites next tray slot banner; (4) `ID_BTN_SAVE` drops `!profile_written` on PNG save failure and does not preserve it on the banner after `LoadActiveTraySlotToEditor`. |
| **#56** | `ui:hilfe-html-mobile-overflow-and-sticky-anchor` | **Medium** | `PrivateShot_Hilfe.html` overflows horizontally by `+464 px` at `393x852` (`+83 px` tablet portrait, `+51 px` mobile landscape) due to unwrapped tables; sticky `.topbar` covers anchored `#betrieb`/`#sicherheit` headings and first rows; breakpoint limited to `<= 393px`; nav touch targets `28-35 px`; missing `viewport-fit=cover` and dark-scheme styling. |
| **#55** | `guard:redacted-copy-name-case-sensitive` | **Medium** | `IsRedactedCopyName` (`file_guard_output_name.h:26-27`) compares `_geschwaerzt` case-sensitively against case-preserving `CanonicalizePath` output (`file_guard_engine.cpp:3227`), allowing uppercase/mixed-case copies on case-insensitive Windows/SMB/OneDrive volumes to be re-scanned. |
| **#54** | `cli:help-missing-wave2-switches-and-yes-order` | **Low** | `PrintCliUsage` (`win32_cli_devtools.h:632-675`) omits `--test-session-limits` and `--test-settings`; passing `--yes` before `--merge-knowledge-pack <file>` fails with exit 2 (`Unknown option or argument: --yes`) while trailing bogus switches after `--merge-knowledge-pack <file>` are ignored. |

---

## 4. Existing Open Items (Not Duplicated)

- **#53:** Public GitHub Wiki sync from `docs/wiki/` after wave-2 merge (five changed pages, two outdated switch rows, three `blob/main/*.md` links) — already tracked.
- **#24:** Smaller CLI observations bundle — already tracked.
- **#4:** Official winget manifest — already tracked.
