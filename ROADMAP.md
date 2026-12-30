# Roadmap

> Rewritten on 2026-12-29 (wave 23, spec stage) from the repository state at `main` @ `3de2b03`.
> This file is the frame: where the product stands, what ships next, what is deliberately not
> built. Behaviour lives on the two walls (`docs/SPEC_WALL.md`, `docs/SPEC_WALL_SESSION.md`),
> acceptance in `docs/ACCEPTANCE_TESTS.md`, architecture in `DESIGN.md`. Each wave's
> measurements and limits are in its protocol (`docs/wave-NN-privateshot-studio.md`) and in
> `CHANGELOG.md`. The previous version of this file collected wave notes over ten waves and
> listed work after `v3.0.0` under `v3.0.0`; it stays readable in the history at `3de2b03`.

## Where the project stands (2026-12-29)

| Measure | Value | Evidence |
| --- | --- | --- |
| Published releases | `v3.0.0` (2026-12-01), `v3.1.0` (2026-12-07, latest) | GitHub releases |
| Commits on `main` since `v3.1.0` | 121 — waves 10 to 22 and the QA batches, all unreleased | `git rev-list --count v3.1.0..main` |
| Public tags | **Not safe to redistribute.** `v3.0.0` predates the export doubt gate, the ink growth fix and the IP layer; both tags predate the blur-radius fix | `docs/RELEASE-CHECKLIST.md`, the `v3.1.0` release notes |
| Version in the tree | `3.1.0` everywhere a test looks: `tests/test_version_consistency.py` compares `APP_VERSION`, the version header, both resource scripts, the installer, the diagnose pipe and the version labels of the UI code; `tests/test_hardening_infra.py` compares `README.md` and `CHANGELOG.md`. Not read by any test: `README.de.md` (four places) — A1 closes that | `tests/test_version_consistency.py`, `tests/test_hardening_infra.py` |
| Public CI on `main` at `3de2b03` | green, both jobs (2026-12-25) | workflow runs on `main` |
| Last documented full suite on a Windows node | 1510 passed, 7 skipped, 1 failed — `tests/test_leak_check.py` at the 900 s limit of one sub-step, on a node under full foreign load; the CI run of the same branch was green in both jobs (2026-12-15) | `CHANGELOG.md`, `[Unreleased]` |
| Native self-tests | 17 `--test-*` switches against the shipped binary; 14 pytest files call such switches (a 15th only asserts that one is not called) | `src/native/`, `tests/` |
| Benchmark position | ahead of ShareX and Greenshot on redaction (export gate, second reading, RAM zeroing); behind on re-capturing the last region, keyboard selection, `F1`, interface languages | `docs/wave-23-privateshot-studio.md`, §2 |

## Shipped

### `v3.0.0` — 2026-12-01
- Native Win32 C++17 engine (`PrivateShot.exe`) with 0 network DLLs in the PE import table.
- Offline `Windows.Media.Ocr`, an embedded DistilBERT NER model (INT8, AFL-3.0), a layout graph
  and structural detectors.
- 4-zone Studio canvas (dark, light, five colour-vision profiles), eleven annotation tools, the
  `Burn -> Annotate -> Crop` export pipeline, 50-step undo.
- Zero-PII knowledge hub (`F8`) and the integrated file guard (`F9`) for images, PDFs, `.msg`
  and `.eml`; verified RAM zeroization.

### `v3.1.0` — 2026-12-07
- One export gate for every export path: save dialog, file guard replace, clipboard (`F10`),
  quick save (`F11`) (`ResolveExportDoubts`).
- Burn boxes that grow over the ink they must cover; the opt-in IP-address layer as the seventh
  protection layer (`F4`).
- Credentials behind their label without OCR, names inside file names (sub-token regions),
  glued card numbers, the API-key rescue.
- The privacy gates as a CI watch: the shipped-engine ClearType benchmark, the corpus write-path
  gate, the zero-leak hygiene gate.
- Not safe to redistribute either: a blur box used a fixed default radius whatever its height.

### On `main`, unreleased
- Waves 10 and 11: the name fragment on the neighbouring row; a deterministic start of the
  corpus gate.
- Waves 12 to 14: one freshness rule and one spawn rule for every benchmark binary; the
  blind-spot suite as a CI step; UI glyphs drawn only from fonts that carry them, the showcase
  byte-identical to the binary.
- Wave 15: the corpus renders a scene, not the drawing order; the second reading of the segment
  boxes in the reference pipeline.
- Wave 16: three ways into the editor — image file, window click, scroll capture
  (`docs/SPEC_WALL.md`, blocks A to C).
- Wave 17: pan and zoom with a held view (block D); the native second token reading (block E).
- Wave 18: the app shell split into 21 parts. Wave 19: the synthetic corpus and a second reading
  of the studio export (issue #5).
- Waves 20 and 21: the blur radius follows the box height; IP addresses in tool notation; the
  sharp-S street rule; pixel ownership at verification.
- Wave 22: session tray, keyboard doubt review, hold-to-compare
  (`docs/SPEC_WALL_SESSION.md`, block G). **It has no changelog entry yet** (slice A1).
- QA batches #12 to #49: file-guard long paths, the toolbar at small window widths, CLI bundle
  switches, zero-byte build products. The fixes are on `main`; #42 is closed with a measurement
  (the rule since `69b088b`, CI run `52620921104`), and so are #1 and #5.

## Next

### 1. Stabilise and document — slice A1, no behaviour change
- CI: `--test-session-tray` as its own step, the four `--render-tray-proof` pictures kept as a
  three-day artifact. Today the self-test runs only through its pytest wrapper.
- Closed with evidence (`docs/wave-23a-privateshot-studio.md` §3): #42 after a measurement (the
  fixes `303323e` and `69b088b` are on `main`), #1 and #5. #4 stays open: the winget package is
  the owner's decision with the v3.2.0 release (A2).
- Wave 22 for users: `CHANGELOG.md` `[Unreleased]`, both READMEs, the shortcut table of the help
  file (Tab, Shift+Tab, Enter, Delete, held Space).
- Wiki page parity as a test (new: `tests/test_wiki_sync.py`): three wiki pages have no file in
  `docs/wiki/`.
- `docs/RELEASE-CHECKLIST.md` corrected on two stale statements: the path of
  `package_portable.py` (it sits in the repository root, not under `scripts/`) and "four places"
  of the version.
- `README.de.md` names the version in four places and no test reads it; it joins the package
  metadata test (`tests/test_hardening_infra.py`).
- Two timings measured and written to the wave protocol of the implementation: start until ready
  to capture, capture until the first suggestion box (reference node, median of 20 runs).
- The two open decision items of #24 (PR #52, merged as `3de2b03`, handled items 1, 3, 4, 5, 7
  and 8; item 9 needs no change): `--merge-knowledge-pack` writes the real profile when
  `PRIVATESHOT_HEURISTICS_PATH` is unset (item 2), and whether an explicitly labelled
  eight-digit customer number becomes a detector pattern (item 6). Blueprint defaults for both:
  `docs/wave-23-privateshot-studio.md`, §6.4 f and g.

### 2. Release `v3.2.0` — cut from `main` plus A1, no new feature (owner go)
- Version at every place a test compares (`tests/test_version_consistency.py`; and
  `tests/test_hardening_infra.py` for `README.md`, `README.de.md` and `CHANGELOG.md`),
  `[Unreleased]` becomes `[3.2.0]`, the showcase PNGs regenerated **on
  the release machine**, `scripts/release_readiness.py` returns GO.
- Tag the merged commit; publish the setup EXE and the portable ZIP with `SHA256SUMS.txt`; the
  release notes name both older tags as unsafe.
- winget: the upstream pull request microsoft/winget-pkgs#500041 is still open and points at
  `v3.1.0`, which is not safe to redistribute. Close it and submit the `3.2.0` manifest instead
  (`packaging/winget/manifests/r/Ralle1976/PrivateShotStudio/3.2.0/`, pull request to the winget
  repository). The manifest has no `DocumentUrl` today; it gets one, to the wiki. Scoop manifest,
  wiki sync, video assets, launch (`docs/launch/`). All of it is an owner action.

### 3. Benchmark parity package — `v3.3.0`
| Slice | What | Wall block | Gate |
| --- | --- | --- | --- |
| B-6 | The string seam: one catalog for every visible string, German text only, no visible change | — (hook B-6, `DESIGN.md` §5) | new `tests/test_ui_string_catalog.py` |
| S | Desk spike, no product code: does `Shift+PrintScreen` register next to the capture hotkey (`Ctrl+Shift+S`), and what does the compare-peek protection do on a real screen (four measurements) | H, J | report in the wave protocol; required before A4, A6 and any release with block J |
| A4 | Re-capture the last region (menu entry and a second, configurable hotkey, default `Shift+PrintScreen`) | H | H1–H10 |
| A3 | `F1` opens the manual | L | L1–L4 |
| A6 | Screen-share protection of the compare peek | J | J1–J6 |
| A5 | Keyboard in the capture overlay (point, span, monitor jumps) and in the editor | I, K | I1–I8, K1–K6 |
| A8 | Runtime boundaries from the Stage-2 audit: elevated start refused; lock, logoff, RDP disconnect, standby and display/DPI changes abort and zero running captures; single instance per user; atomic settings write; the file guard skips its own output | N | N1–N9 |

Slices that share a file run one after another (`win32_wndproc.h`: A4, A3, A6, A5b and A8;
`win32_theme_prefs.h`: A4, A7c and A8; `dialogs_ui.cpp`: A4 and A7c; `win32_session_tray.h`:
A6 and A5b; `studio_ui.*`: A5b and A7b/A7c; `main_win32.cpp`: A4, A5a and A8). The order, the
owned paths and the three things that are called `A1` are in
`docs/wave-23-privateshot-studio.md`, §6.1. Every slice that adds a line to the settings file
changes its reader and its writer together (H10, M5).

### 4. English interface — `v3.4.0`
- Block M. The catalog exists since B-6 (`v3.3.0`) with German text only; the translation
  arrives in two inner steps (A7b, A7c) that are never shipped on their own — a mixed language
  is not released. Complete in one release: language choice in the installer and under "View",
  the help file in English, README.

## Carried forward — measured limits that stay open

| Limit | Why it stays open |
| --- | --- |
| The file extension behind a name inside a file name is covered with the name | a period is not provable from the pixels at the sizes the product renders; closing it needs font metrics |
| Eight digits glued to a label with no neighbouring group stay readable | not a card on any evidence; reference and shipped engine agree |
| IP piece rule, second reading: 18 of 18 at 1×, 17 of 18 at 2× | a reading limit of the second pass; `src/pipeline/span_rules.py` does not call the piece rules yet |
| Two scenes of the studio export gate stay `UNVOLLSTAENDIG` (S16, S28) | the measuring instrument cannot locate them, not a leak; 0 FAIL |
| Running prose, ~11 px print, heavy JPEG, slashed zeros; faces, handwriting, signatures, stamps | recognition limits; the manual mask is the way |
| File guard: no Office documents, `.pst`, archives, file metadata | out of the promised formats (`README.md`, Known Limitations) |
| Published accuracy figures are synthetic | `BENCHMARK_REPORT.md`; `benchmarks/run_benchmarks.py` does not run from the tree and `dataset_50` is not in the repository |
| Windows may page RAM to disk or hibernation, and crash reports (WER minidumps) capture process memory (`DESIGN.md`, T6/T16) | not preventable without kernel rights; a named residual risk; the deployment note (suppress WER dumps for PrivateShot) sits in the help and the release text |
| Releases carry a self-signed certificate; SmartScreen warns | a commercial EV/OV certificate is an owner decision |
| No accessibility provider for UI automation | the hit rectangles exist (`ComputeStudioLayout`); keyboard paths I and K are the bridge until a provider is built (hook B-8) |
| The compare peek (held Space) is visible to everyone who sees the screen or a screen share of it | it shows the original on purpose; block J closes this with `v3.3.0` (`docs/SPEC_WALL_SESSION.md`) |
| No timing figures are documented (start until ready to capture, capture until the first suggestion box) | never measured; A1 measures both, thresholds become acceptance rows only after the first measurement |

## Explicit Non-Goals
- No cloud APIs, telemetry, accounts, update checkers, or network libraries inside
  `PrivateShot.exe`.
- No bundling of revenue-capped or non-OSI-licensed model weights in the core binary or Git
  repository.
- No plaintext storage of user screenshots or personal names on disk.
- No video editing suite; no forced cloud upload; no autosave; no updater.
- No translation of detection vocabulary, and no language packs loaded from disk.
