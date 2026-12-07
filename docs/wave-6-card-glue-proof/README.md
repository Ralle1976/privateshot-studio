# Visual proof: a card glued to its label

A form field with the card number **without** a space between the label and the
first group - how a form with a column-less label draws it. Rendered with GDI and
ClearType, read by `Windows.Media.Ocr`, written by the shipped engine.

## The images are not part of the repository

The proof was taken with four images. An earlier version of this page listed
them by name as if they were here: the rendered scene (`szene-vorher.png`,
`szene-nachher.png` - the same picture, the difference is in the written file)
and the file the app wrote before and after the rule
(`karte-geklebt-vorher.png`, `karte-geklebt-nachher.png`). They are PNG
binaries, and the repository does not have them: it ignores them (`.gitignore`,
`*.png`) and the public hygiene gate (`scripts/check_public_hygiene.py`) allows
binaries under `docs/screenshots/` only. This page is what remains of the proof:
the measurement, and the tests that pin its result.

## What `Windows.Media.Ocr` reads from the scene

| Token | |
|---|---|
| `Kartennummer:5555` | label and first group **fused** |
| `4444`, `3333` | the middle groups |
| `1`, `1`, `1`, `1` | the last group **cut into single digits** |

The card rule started only at a word that contains **only** digits - a glued
word was no start of a card, so the rule never fired.

## The measurement

The before state was produced by **reverting the commit and rebuilding**
(`python build_native.py`), not asserted. Both states are the same rendered
scene, the same engine, the same recognition path.

| | Regions | Result in the written file |
|---|---|---|
| **before** | **0** | the complete card number readable - 142 columns of readable ink |
| **after** | **1** (`REDACT`) | 0 columns of readable ink - the whole line is blacked out |

Three control scenes, measured before and after, unchanged: the separated card
(`Kartennummer: 5555 ...`) is still blacked out over the digits only, the
13-digit EAN-13 article number is still claimed by the token classifier and
**not** by the card rule, and a four-digit amount behind a label still not at
all.

## What proves it without the images

- `tests/test_native_card_glue.py`: the real classifier (`bench_eval.exe`) over
  the token rows the recogniser makes of such a scene - the glued card is
  redacted over all groups, a split or merged group does not depend on the
  checksum, and glued digits that are no card stay untouched.
- `RunCardGlueSelfTest()`, self-test code 24 of the `--self-test` run that
  `build_native.py` executes.
- `benchmarks/leak_check_suite.py` lets the shipped `build/PrivateShot.exe`
  detect and burn the corpus scenes, writes the PNG through the app's path and
  reads the written file back with a second OCR.

The card number `5555 4444 3333 1111` comes from the invented inventory of the
test corpus (`benchmarks/testkorpus/daten.py`) - it is no real data.
