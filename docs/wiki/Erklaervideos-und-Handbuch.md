# Erklärvideos & Visuelles Handbuch (6 Kapitel)

PrivateShot Studio dokumentiert alle Kernabläufe zusätzlich über sechs deutschsprachige Video-Kapitel mit klarer Studio-Sprachführung (`Orus`-Erzählstimme, `-16 LUFS`, `48 kHz` Stereo Opus) und echten gerenderten Screenshots aus der jeweils aktuellen `PrivateShot.exe`-Oberfläche (`1280×720`, `25 fps` VP8/WebM).

---

## Kapitelübersicht

| Kapitel | Video-Datei | Dauer (ca.) | Gezeigte Funktionen & UI-Beweise |
|---|---|---|---|
| **1/6** | `01-ueberblick-und-oberflaeche.webm` | `58.8 s` | Leerer RAM-Start, 4-Zonen-Studio-UI (Dark & Business Hell), Barrierefreiheits-Formen (`■`, `▲`, `○`) & `F6`-CVD-Paletten, `9×9`-Pipetten-Lupe & HSV/HEX-Farbwähler |
| **2/6** | `02-vier-aufnahmewege-und-scroll-capture.webm` | `60.2 s` | Bereichs-/Fenster-/Monitor-Aufnahme (`Strg+Shift+S`), Verzögerung (`F7`, `1–120 s`), Scroll-Capture direkt im RAM bis `64 MP`, zeiger-verankerter Zoom & Mittelklick-Pan, Bilddatei öffnen ohne Verlaufsspur (`OFN_DONTADDTORECENT`) |
| **3/6** | `03-dsgvo-erkennung-werkzeuge-und-export-gate.webm` | `78.9 s` | Mehrstufige Lokal-Erkennung, 4 Masken-Stile (`1–4`: Schwärzen, Pixelig, proportionaler Blur, Smart-Fill), feste Reihenfolge **Burn → Annotate → Crop**, einheitliches `ResolveExportDoubts`-Gate & `RtlSecureZeroMemory` nach Speichern |
| **4/6** | `04-einstellungen-schutzebenen-und-ip-layer.webm` | `66.6 s` | `F4`-Schutzmenü mit 4 Praxis-Profilen (Komplettschutz 6/6, Intern 3/6, Minimal 1/6, Server-/Log-Analyse Alle+IP), Opt-in-IPv4/IPv6-Schicht (ab Werk **Aus** gegen Versionsnummer-Fehlalarme), UI-Skalierung, `F11`-Namensmuster & `portable.mode` |
| **5/6** | `05-dateiwaechter-f9-und-wissenshub-f8.webm` | `64.9 s` | Datei-Wächter (`F9`) für Bilder, PDF (flaches Bild-PDF bis 50 Seiten), `.eml` & `.msg`; lokales Lernen (`F5`, DPAPI-HMAC + `24D` System-1), Zero-PII Wissens-Hub (`F8`) & optionaler lokaler Tiefenscan |
| **6/6** | `06-multi-capture-ram-tray-und-rapid-review.webm` | `65.8 s` | Wave-22 Single-Capture (`0 px` Filmstreifen), Session-Tray ab 2 Aufnahmen (`max. 5 Slots / 256 MiB / 15 % RAM` über `GlobalMemoryStatusEx`), geschwärzte Thumbnails, `Tab`/`Enter`/`Entf` Rapid-Doubt-Review & `Leertaste` Hold-to-Compare mit roter Warnpille |

---

## Reproduzierbare Einzelbilder direkt aus der EXE

Alle Einzelbilder der Kapitel stammen unmittelbar aus den deterministischen Render-Modi der lokalen `build/PrivateShot.exe` (keine handgezeichneten Mockups):

```bat
build\PrivateShot.exe --render-studio-proof docs\screenshots
build\PrivateShot.exe --render-capture-proof docs\screenshots
build\PrivateShot.exe --test-editor-view docs\screenshots
build\PrivateShot.exe --render-tray-proof docs\screenshots
```

> **Technik-Standard der Videospur:** `1280×720` (`yuv420p`, `libvpx` VP8 `25 fps`), Audiospur `48.000 Hz` Stereo `libopus` (`192 kbps`), EBU R128 Ziel-Lautheit `-16 LUFS` / `-1.5 dBTP`. Aktuelle gerenderte Paketdateien werden zusammen mit Releases auf GitHub bereitgestellt, sodass das Git-Repository schlank bleibt.
