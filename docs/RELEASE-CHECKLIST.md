# Release checklist - PrivateShot Studio

The compact gate before a public tag. Everything in it is mechanical: run the
gate, read the verdict, then do the human steps at the end.

```bash
python scripts/release_readiness.py          # full gate incl. the native self-tests
python scripts/release_readiness.py --json   # machine-readable
python scripts/release_readiness.py --skip-slow   # without the native self-tests
```

Exit code `0` = GO, `1` = NO-GO (at least one precondition failed).

## What the gate checks

| Check | What a failure means |
|---|---|
| Working tree | Uncommitted changes, or a tag cut from the branch tip instead of a reviewed commit |
| Zero-leak hygiene | A secret or a private path would enter the public history |
| Lint (ruff) / Typecheck (mypy) | The tree does not build cleanly |
| Release identity | PE version resources, packaging version, README and CHANGELOG disagree |
| CHANGELOG | The version is not documented |
| Showcase matches the binary | The public screenshots do not show what users download |
| Release candidate | The commit that is about to be tagged lacks a privacy fix - **do not publish it** |
| Public release tags | A published tag still ships the old behaviour - name it in the release notes (warning, not a blocker) |
| Native gates | A self-test of the shipped binary fails |
| Offline PE | A network DLL crept into the import table |

## Known state of the published release

**The public tags `v3.0.0` and `v3.1.0` are not safe to redistribute.** `v3.0.0`
points at the initial release commit and predates three privacy fixes:

- the export doubt gate (the clipboard and quick-save paths wrote unredacted
  open doubts to the file while reporting "DSGVO-geschwärzt"),
- the ink growth (the tail of a name - a trailing comma - stayed readable in
  the burned file),
- the opt-in IP address protection layer.

Both tags predate a fourth fix:

- the blur radius that follows the box (large type was blurred with the 6 px
  radius of UI type; a 44 px name stayed readable in the stretched crop).

The gate reports this under **Public release tags** as a warning: a published
tag cannot be un-published, so the obligation is to name it in the release
notes. The blocking check is **Release candidate**: the commit you are about to
tag must carry all four fixes, and it does as soon as the reviewed branch is
merged.

## Human steps (the agent does not perform these)

1. Merge the reviewed branch into `main` after the owner approval.
2. Build and verify on the release machine:
   ```bash
   python scripts/fetch_models.py
   python build_native.py
   python -m pytest tests/ -v
   python scripts/check_showcase_freshness.py
   python scripts/release_readiness.py
   ```
3. Raise the version first, then tag the **merged** commit (not the branch tip)
   under it. `v3.1.0` is published and predates the blur radius fix, so it
   cannot be reused. The version is written by hand in more places than the
   packaging script: `APP_VERSION` in `package_portable.py` (repository root,
   not under `scripts/`); `PRIVATESHOT_VERSION_STR` and `PRIVATESHOT_VERSION_WSTR`
   in `src/native/app_version.h`; `FILEVERSION` and `ProductVersion` in
   `src/native/resources.rc` and `src/native/installer.rc`; `kAppVersion` and
   the printed notice and title in `src/native/installer_main.cpp`;
   `kDiagVersion` and the literal in the pipe's self-test and proof picture in
   `src/native/diag_pipe.cpp`; and the version named in `README.md`,
   `README.de.md` and `CHANGELOG.md`. `python scripts/release_checks.py`
   compares the packaging version, both `.rc` files, `README.md` and
   `CHANGELOG.md` under **Release identity**; `tests/test_version_consistency.py`
   and `tests/test_hardening_infra.py` compare the rest. With `v3.2.0` as the
   example:
   ```bash
   git tag -a v3.2.0 -m "PrivateShot Studio v3.2.0"
   git push origin v3.2.0
   ```
4. Publish the release with the signed `PrivateShot.exe` and
   `PrivateShot-Setup.exe` as assets, and note in the release text that
   `v3.0.0` predates the export doubt gate, the ink growth fix and the IP
   protection layer, and that both `v3.0.0` and `v3.1.0` predate the blur
   radius fix.
5. Update `CHANGELOG.md`: rename the `[Unreleased]` section to the released
   version, and start a fresh `[Unreleased]` section.
6. **Check the GitHub account's email setting once.** The platform's merge UI
   writes the account's verified address into the *author* slot of every merge
   commit. The gate accepts exactly one such commit by SHA and by role
   (`PLATFORM_MERGE_AUTHOR_EXEMPTIONS` in `scripts/check_public_hygiene.py`),
   and it prints that exemption on every run. Turning on **Settings → Emails →
   "Keep my email addresses private"** makes the platform write the no-reply
   address from then on, so no further exemption is needed - and the release
   notes should name the address that is already public in the history, because
   a published fact cannot be taken back.

## The native ClearType gate (Windows only)

The corpus scenes are rendered by Windows itself (GDI with font smoothing), so
the measurements that decide what a user sees only exist on a Windows node:

```bash
python benchmarks/app_capture_native_benchmark.py   # the shipped engine over the GDI renders
```

It gates the **shipped binary** (`PrivateShot.exe --dev-diag … --redact-png …`):
the glyph strokes of every `REDACT` item must be gone from the written file, and
the control scene `C6` must produce no region at all. On a Windows node the
current state is `S17`, `S18`, `S19`, `S20` PASS and `C6` PASS with 0 regions;
`S16` stays `UNVOLLSTAENDIG` because its API token is set in coloured text and
stays unreadable for the OCR.

## Showcase set

The four PNGs in `docs/screenshots/` are rendered by the shipped binary itself
(`PrivateShot.exe --render-studio-proof`). The gate compares them byte for
byte with what the current binary renders, so a UI change can no longer leave
the public showcase showing an older build.

If the gate reports drift, the committed set was rendered by a different build
or on a different Windows/font environment. Refresh it on the release machine:

```bash
python scripts/check_showcase_freshness.py --update
```

The byte comparison is a local gate on purpose: the renderer draws text with
ClearType, so another Windows build rasterises the glyphs differently. The CI
workflow therefore only proves that the renderer still produces all four PNGs
in the documented size.
