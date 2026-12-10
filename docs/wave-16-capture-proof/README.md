# Wave 16 — capture proofs

The five screenshots are generated, not stored: `*.png` is ignored by
`.gitignore`, the same rule the wave-6 proof folder follows. They are
build artifacts of the shipped binary and are reproduced on a Windows node
with an interactive desktop:

```powershell
.\build\PrivateShot.exe --render-capture-proof .\build\proofs
```

Exit code 0 means every proof was rendered **and** read back:

| File | What it must show |
| --- | --- |
| `privateshot_capture_hero.png` | start page with the flat **„Bilddatei öffnen …“** button in the second row, no ghost tile |
| `privateshot_capture_file_opened.png` | editor after opening a synthetic sample PNG; banner names the file, not a path |
| `privateshot_capture_window_hover.png` | capture overlay with the document window undimmed, its frame and the instruction bar |
| `privateshot_capture_scroll_session.png` | scroll capture in progress: 3 px frame, status line „Scrollen … erfasst: N px“, Done/Cancel |
| `privateshot_capture_scroll_result.png` | the stitched strip in the editor (measured on the wave-16 node: 600 × 2 366 px) |

The proof fails honestly when a foreign window lies over the scene
(`DeskIsIntact`), when a row of the strip is not a row of the synthetic list
(`ListOnly`) or when a picture could not be saved; the failure line names the
part that failed.

The scene itself is a second process of the same executable (`--proof-scene
hover|scroll`) so the capture can treat PrivateShot's own windows as no target.
All content is synthetic; no real data is rendered or stored.
