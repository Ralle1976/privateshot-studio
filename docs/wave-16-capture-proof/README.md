# Wave 16 — capture proofs

The five screenshots are generated, not stored: `*.png` is ignored by
`.gitignore`, the same rule the wave-6 proof folder follows. They are
build artifacts of the shipped binary and are reproduced on a Windows node
with an interactive desktop:

```powershell
.\build\PrivateShot.exe --render-capture-proof .\build\proofs
```

The Windows CI job runs this command on every run and keeps the five pictures
for three days as the run's artifact `capture-proofs`. The job is red when one
of them is missing.

Exit code 0 means every proof was rendered **and** read back — in a session
with an interactive desktop. Without one the window and the scroll proofs are
skipped with a `[SKIP]` line and the exit code is still 0: count the files,
five are owed.

| File | What it must show |
| --- | --- |
| `privateshot_capture_hero.png` | start page with the flat **„Bilddatei öffnen …“** button in the second row, no ghost tile |
| `privateshot_capture_file_opened.png` | editor after opening a synthetic sample PNG; banner names the file, not a path |
| `privateshot_capture_window_hover.png` | capture overlay with the document window undimmed, its frame and the instruction bar |
| `privateshot_capture_scroll_session.png` | scroll capture in progress: 3 px frame, status line „Scrollen … erfasst: N px“, Done/Cancel |
| `privateshot_capture_scroll_result.png` | the stitched strip in the editor (measured on the wave-16 node: 600 × 2 366 px) |

The read-back is a sample, not a comparison. `DeskIsIntact` reads seven points
at the edge of the picture (the corners, the middle of the sides, the middle of
the bottom) and wants the colour of the desk there; `ListOnly` reads both
margins of every strip row and wants a row background of the synthetic list.
The proof fails when one of the points shows another colour (a foreign window
over the edge of the scene), when a strip row's margins do not, or when a
picture could not be saved; the failure line names the part that failed.

A window over the middle of the desk, or over the content of the list, is not
caught by the read-back. That is why the pictures are looked at as well,
against the table above.

The scene itself is a second process of the same executable (`--proof-scene
hover|scroll`) so the capture can treat PrivateShot's own windows as no target.
All content is synthetic; no real data is rendered or stored.
