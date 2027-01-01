# Roadmap

> Framed on 2026-12-29 (wave 23, spec stage), refreshed on 2027-01-01 (wave 24) from the
> repository state at `main` @ `d8b32bb`. This file is the frame: where the product stands, what
> ships next, what is deliberately not built. Behaviour lives on the three walls
> (`docs/SPEC_WALL.md`, `docs/SPEC_WALL_SESSION.md`, `docs/SPEC_WALL_GUARD.md`), acceptance in
> `docs/ACCEPTANCE_TESTS.md`, architecture in `DESIGN.md`. Each wave's measurements and limits
> are in its protocol (`docs/wave-NN-privateshot-studio.md`) and in `CHANGELOG.md`. The version
> before the frame collected wave notes over ten waves and listed work after `v3.0.0` under
> `v3.0.0`; it stays readable in the history at `3de2b03`.

## Where the project stands (2027-01-01)

| Measure | Value | Evidence |
| --- | --- | --- |
| Published releases | `v3.0.0` (2026-12-01), `v3.1.0` (2026-12-07, latest) | GitHub releases |
| Commits on `main` since `v3.1.0` | 135 — waves 10 to 23a, the four acceptance steps and the QA batches, all unreleased | `git rev-list --count v3.1.0..main` |
| Public tags | **Not safe to redistribute.** `v3.0.0` predates the export doubt gate, the ink growth fix and the IP layer; both tags predate the blur-radius fix | `docs/RELEASE-CHECKLIST.md`, the `v3.1.0` release notes |
| Version in the tree | `3.1.0` everywhere a test looks: `tests/test_version_consistency.py` compares `APP_VERSION`, the version header, both resource scripts, the installer, the diagnose pipe and the version labels of the UI code; `tests/test_hardening_infra.py` compares `README.md`, `README.de.md` and `CHANGELOG.md` | both tests |
| Public CI on `main` at `d8b32bb` | green, both jobs (2026-12-31) | workflow runs on `main` |
| Last documented full suite | Linux node: 1558 passed, 238 skipped, at `d8b32bb` (2027-01-01). Windows node: 1702 passed, 13 skipped, at `71af1a6`. Windows acceptance node: 1616 passed, 185 skipped, 0 failed, at the first wave-3 acceptance (2027-01-01); 1623 passed, 186 skipped, 0 failed, at the same acceptance with the core of block P (2027-01-01) | `docs/wave-24-privateshot-studio.md` §1, `docs/STAGE4_WAVE24_CROSS_AUDIT.md` §1, `CHANGELOG.md` |
| Native self-tests | 19 `--test-*` switches against the shipped binary | `src/native/` |
| Open issues | #65 (files with several pictures in the file guard), #53 (public wiki sync), #24 (rest of the CLI observations), #4 (winget) | GitHub issues |
| Benchmark position | ahead of ShareX and Greenshot on redaction (export gate, second reading, RAM zeroing, the file guard with verdicts); since wave 23a also on `F1`, keyboard choice in the overlay and runtime boundaries; behind on re-capturing the last region, compare-peek protection, keyboard in the editor and interface languages | `docs/wave-24-privateshot-studio.md`, §2 |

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
- Wave 22: session tray, keyboard doubt review, hold-to-compare (`docs/SPEC_WALL_SESSION.md`,
  block G).
- Wave 23 and 23a: the spec stage, then the string catalog (B-6), `F1` opens the manual (block
  L), keyboard choice in the overlay (block I), runtime boundaries (block N up to N4); the
  session-tray self-test as its own CI step; `tests/test_wiki_sync.py`.
- Wave 24: spec stage — the third wall `docs/SPEC_WALL_GUARD.md` (block P: four verdict classes,
  twenty-four acceptance rows, the slices A9v to A9d), the role matrix, the threats T17 to T29
  and the hooks B-15 to B-20 in `DESIGN.md`; sharpened by a third run of the hostile review
  (`docs/wave-24-review-privateshot-studio.md`, part 3). The first slice of its implementation
  followed on 2027-01-01: the core of A9a — the picture count, the refusal in the step that
  writes, the gate of the save dialog (`docs/STAGE4_WAVE24_CROSS_AUDIT.md`); A9v and A9b to A9d
  are open.
- QA batches #12 to #64: file-guard long paths, the toolbar at small window widths, CLI bundle
  switches, zero-byte build products, the header and GIF canvas guard, overlay teardown. The
  fixes are on `main`; #42, #1, #5 and #54 to #64 are closed with a measurement or a fix.

## Next

### 1. Stabilise and document — no behaviour change
- Two timings measured and written to the protocol of the implementation: start until ready to
  capture, capture until the first suggestion box (reference node, median of 20 runs).
- `CHANGELOG.md` says the null check of `WM_GETMINMAXINFO` is still open; the code guards it
  since `1e1973f`. Correct the sentence and add a source guard.
- Hand tests at a desk, with the picture into the acceptance: N1, N1b, N2, N3, N5
  (`docs/wave-23a-privateshot-studio.md`, §6).
- The rule for N11 — a portable profile on a medium that stops taking files after the start —
  is the owner's decision (`docs/ACCEPTANCE_TESTS.md`, N11).
- Public wiki synced from `docs/wiki/` (#53): possible since wave 22 is on `main`; owner step.

### 2. Close the file guard for files with several pictures — slices A9v to A9d, block P
- **Status (2027-01-01):** the core of A9a is built and accepted — the picture count
  (`src/native/image_decode_count.*`), the refusal in the step that writes, the gate of the save
  dialog; 56 self-test checks, measured on 16 files from another tool
  (`docs/STAGE4_WAVE24_CROSS_AUDIT.md`). Open: A9v, A9b, A9c, A9d and the JPEG measurement P15.
- Until that day the guard read the first picture of a GIF, TIFF, PNG or WebP, judged the whole
  file by it and wrote a copy with that one picture; files whose checked parts are clean are not
  listed, even when parts were never read; a file that cannot be opened appears nowhere — the list,
  the summary and the views are still the old ones (`docs/SPEC_WALL_GUARD.md`, issue #65, threats
  T17, T18 and T23).
- Block P: four verdict classes (finding, clean, not fully checked, **not readable**); the number
  of pictures is part of the verdict; never "clean", never replaced, no copy; files that are
  not fully checked or not readable stand in the list, in every view and in the summary; a
  fourth view "Nicht geprüft" collects them; the editor says what it opened and refuses to save
  over such a file; files without a verdict of their own (a noise rule, an extension outside
  the promised formats) are counted as "Ohne Urteil" in the summary, and "clean" means every
  picture page was checked. Acceptance P1 to P24.
  A third hostile review run sharpened them (`docs/wave-24-review-privateshot-studio.md`,
  part 3): "Löschen" from the menu names the number of pictures (P23); a file ignored while it
  could not be opened is opened again at every folder scan until it opens (P24); GIF and TIFF
  carry a third count from the block structure, testable on Linux; the summary shows six numbers
  that add up ("Ignoriert" is new); the bulk-ignore confirmation in the fourth view does not call
  unchecked files harmless — and the one in the three other views names the unchecked parts as
  soon as any are among the ignored entries (T29); the closed list of ways that overwrite or
  delete an existing file has four entries, the recycle-bin question after a created copy
  included; every numbered rule of the wall names the acceptance rows that check it.
  A multi-page fax stays one entry — its first
  picture is editable; checking and exporting every picture is hook B-15. The slices: **A9v** pre-work, no behaviour (the
  engine and the window of the guard are split before a line is added), **A9a** counting,
  verdict and writing, **A9b** list and summary, **A9c** the fourth view, **A9d** the user
  docs. Files and seams: `docs/wave-24-privateshot-studio.md`, §6.2.

### 3. Release `v3.2.0` — cut from `main` plus the rest of A1, with A9 when it is accepted before the go (owner go)
- Version at every place a test compares (`tests/test_version_consistency.py`; and
  `tests/test_hardening_infra.py` for `README.md`, `README.de.md` and `CHANGELOG.md`),
  `[Unreleased]` becomes `[3.2.0]`, the showcase PNGs regenerated **on
  the release machine**, `scripts/release_readiness.py` returns GO.
  The showcase was regenerated on the acceptance node on 2027-01-01: the drift was the toolbar
  rewrite of `3de2b03`, not a font difference — every pixel outside that one band was byte-equal
  and two renders there are byte-identical. The release machine still runs the gate and publishes
  the bytes it gets (`docs/STAGE4_WAVE24_CROSS_AUDIT.md`, §3, M1).
- Tag the merged commit; publish the setup EXE and the portable ZIP with `SHA256SUMS.txt`; the
  release notes name both older tags as unsafe and — when A9 is not in — the limit of the file
  guard with files of several pictures and with files that cannot be opened.
- winget: the upstream pull request microsoft/winget-pkgs#500041 is still open and points at
  `v3.1.0`, which is not safe to redistribute. Close it and submit the `3.2.0` manifest instead
  (`packaging/winget/manifests/r/Ralle1976/PrivateShotStudio/3.2.0/`, pull request to the winget
  repository). The manifest has no `DocumentUrl` today; it gets one, to the wiki. Scoop manifest,
  wiki sync, video assets, launch (`docs/launch/`). All of it is an owner action.

### 4. Benchmark parity package — `v3.3.0`
Built in wave 23a: B-6 (the string seam), A3 (`F1`), A5a (keyboard choice in the overlay, I1
to I8) and A8 (runtime boundaries, N1 to N12; N4 waits for block H). Open:

| Slice | What | Wall block | Gate |
| --- | --- | --- | --- |
| S | Desk spike, no product code: does `Shift+PrintScreen` register next to the capture hotkey (`Ctrl+Shift+S`), and what does the compare-peek protection do on a real screen (four measurements) | H, J | report in the wave protocol; required before A4, A6 and any release with block J |
| A4 | Re-capture the last region (menu entry and a second, configurable hotkey, default `Shift+PrintScreen`) | H | H1–H10 |
| A6 | Screen-share protection of the compare peek | J | J1–J6 |
| A5b | Keyboard in the editor (the overlay part, A5a, is built) | K | K1–K6 |

Slices that share a file run one after another (`win32_wndproc.h`: A4, A6 and A5b;
`win32_session_tray.h`: A6 and A5b; `studio_ui.*`: A5b; `win32_theme_prefs.h` and
`dialogs_ui.cpp`: A4). Before one of them adds a line to a file over 500 lines, the file is split
at a seam that `docs/wave-24-privateshot-studio.md`, §6.2 names; the owned paths of the built
slices are in `docs/wave-23-privateshot-studio.md`, §6.1. Every slice that adds a line to the
settings file changes its reader and its writer together (H10, M5).

### 5. English interface — `v3.4.0`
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
| File guard: a file with several pictures is counted and never replaced or copied — the core of slice A9a is built (GIF, TIFF, PNG with an image sequence, WebP with motion; the save dialog of the editor refuses such a target) — but the list still judges the file by its first picture; files whose checked parts are clean are not listed, even when parts were never read; a file that cannot be opened appears nowhere; a JPEG with a second picture in its body counts as one (P15) | the rest of block P (A9v, A9b to A9d), `docs/SPEC_WALL_GUARD.md`, issue #65; measured in `docs/STAGE4_WAVE24_CROSS_AUDIT.md` |
| File guard: hidden content is neither read nor counted — data after the image end, metadata and thumbnails; PDF comments, forms, hidden layers, embedded files | a named limit of block P (`DESIGN.md`, T24); the measuring step is hook B-17 |
| File guard: files a sync client keeps as placeholders ("files on demand") are not told from local files; opening one lets the sync client download it — the guard itself loads nothing | a named limit of block P (`DESIGN.md`, T28); hook B-19 |
| File guard: ignored files are in no view; a file ignored while it could not be opened returns at the next folder scan once it opens | the summary counts them as "Ignoriert" (block P, P24); a view "Ignoriert" is hook B-20 |
| File guard: noise rules skip files without a message — images under 2 KB, narrower than 120 px or flatter than 50 px or square up to 128 px, and files of an extension outside the promised formats | named, not changed; block P counts them as "Ohne Urteil" (`docs/SPEC_WALL_GUARD.md`, known limits); a file with several pictures is not skipped for its measures |
| The actions of the file guard list (copy, replace, ignore, edit, delete) take the mouse only; the list itself takes the keyboard | hook B-18 (`DESIGN.md`, §5); the keyboard order of blocks I and K decides when |
| Published accuracy figures are synthetic | `BENCHMARK_REPORT.md`; `benchmarks/run_benchmarks.py` does not run from the tree and `dataset_50` is not in the repository |
| Windows may page RAM to disk or hibernation, and crash reports (WER minidumps) capture process memory (`DESIGN.md`, T6/T16) | not preventable without kernel rights; a named residual risk; the deployment note (suppress WER dumps for PrivateShot) sits in the help and the release text |
| A process of the same account can read the work memory of another (`DESIGN.md`, §3, role matrix) | the boundary the program draws is the account, not the process; zeroing shortens the time, not the right |
| Quick save falls back to a folder under the temp directory when the chosen folder does not write (`DESIGN.md`, T20) | a named limit of wave 23a; the owner decides whether a message replaces the fallback |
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
- No scanning and redaction of every picture of a file in the releases of this frame — block P
  counts what is not read; hook B-15 (`DESIGN.md`, §5) names what a later slice would need.
  Block P does not read hidden content either (T24) and gives no keyboard to the actions of the
  guard list (B-18).
