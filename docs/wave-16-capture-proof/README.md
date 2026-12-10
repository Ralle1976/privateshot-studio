# Wave 16 — capture proofs

The six screenshots are generated, not stored: `*.png` is ignored by
`.gitignore`, the same rule the wave-6 proof folder follows. They are
build artifacts of the shipped binary and are reproduced on a Windows machine
with an interactive desktop:

```powershell
.\build\PrivateShot.exe --render-capture-proof .\build\proofs
```

The Windows CI job renders them on every run and keeps the six pictures for
three days as the run's artifact `capture-proofs`. The job is red when the
renderer fails or one of them is missing.

Exit code 0 means every proof was rendered **and** read back — in a session
with an interactive desktop. Without one the window and the scroll proofs are
skipped with a `[SKIP]` line and the exit code is still 0: count the files,
six are owed.

A script gets that exit code only from a caller that waits. `PrivateShot.exe`
is a window program: called by its bare path it neither waits nor hands its
exit code on, and the step goes on while the renderer is still running. The
CI step starts it the way the firewall test does, then counts the files:

```powershell
$p = Start-Process -FilePath .\build\PrivateShot.exe -ArgumentList "--render-capture-proof", "build/proofs" -Wait -PassThru -NoNewWindow
if ($p.ExitCode -ne 0) { exit $p.ExitCode }
```

| File | What it must show |
| --- | --- |
| `privateshot_capture_hero.png` | start page with the flat **„Bilddatei öffnen …“** button in the second row, no ghost tile |
| `privateshot_capture_file_opened.png` | editor after opening a synthetic sample PNG; banner names the file, not a path |
| `privateshot_capture_guard_edit.png` | the File-Guard edit: both buttons („Originaldatei geschwärzt ersetzen“, „Zurück zum Wächter“) in the first row of the canvas, the banner „Datei-Wächter: …“ whole in the second row, the picture below both |
| `privateshot_capture_window_hover.png` | capture overlay with the document window undimmed, its frame and the instruction bar |
| `privateshot_capture_scroll_session.png` | scroll capture in progress: 3 px frame (one dark pixel outside, two light ones inside), status line „Scrollen … erfasst: N px“ whose count grows while the capture runs, Done/Cancel |
| `privateshot_capture_scroll_result.png` | the stitched strip in the editor, below the banner „Scrollbereich aufgenommen: … Rahmen prüfen/anpassen.“ in full (600 × 2 366 px on the wave-16 node; 600 × 2 270 px in runs 73, 77 and 80 of the CI runner and 600 × 2 190 px in run 76 — the height follows the scene's clock; at 1280 × 800 the strip fits at 27 %, its frame starting at y = 130, below the banner; the strip begins with the fifth list row because the scene scrolls from the moment it is shown) |

The read-back is a sample, not a comparison. `DeskIsIntact` reads seven points
at the edge of the picture (the corners, the middle of the sides, the middle of
the bottom) and wants the colour of the desk there; `ListOnly` reads both
margins of every strip row and wants a row background of the synthetic list;
the scroll proof reads the pill's status line twice — in the picture at 1.5 s
and on the screen right before Done — and wants the strip to have grown in
between and the two readings to differ in at least 8 pixels. `BannerReadBack`
reads the five rows under the text of the status banner in the three pictures
that show one (opened file, guard edit, scroll result) and wants the banner's
own colour from clear of one round corner to clear of the other;
`ButtonReadBack` reads the four rows under the label of each guard button and
wants the button's own colour. The places of the banner and of the buttons come
from the layout, not from numbers of the proof. The proof fails
when one of the points shows another colour (a foreign window over the edge of
the scene), when a strip row's margins do not, when a picture could not be
saved, when something lies over the status banner or over one of the guard's
buttons, or when the status line did not change with the strip; the failure line
names the part that failed. The renderer also says what the line showed:
`[proof] scroll session: the status line showed N px when the picture was
taken, M px at Done; the strip ended at K px.` Read the number in the picture
against that line.

The guard-edit picture sets the fields that the entry from a finding sets — the
guard's id, the page, the banner text — and shows what the paint does with them.
The entry itself needs a scanned folder with a finding and is not gone by the
proof.

A window over the middle of the desk, or over the content of the list, is not
caught by the read-back. That is why the pictures are looked at as well,
against the table above.

The scene itself is a second process of the same executable (`--proof-scene
hover|scroll`) so the capture can treat PrivateShot's own windows as no target.
All content is synthetic; no real data is rendered or stored.
