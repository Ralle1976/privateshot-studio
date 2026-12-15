# Erklärvideos & Visuelles Handbuch (6 Kapitel)

> **[Live-Video-Player öffnen (MP4 H.264/AAC + WebM VP8/Opus)](https://ralle1976.github.io/privateshot-studio/)**  
> Da GitHub-Wiki-Seiten aus Sicherheitsgründen keine HTML5-`<video>`-Tags direkt einbetten, laufen alle sechs Kapitel — analog zum Dual-Format-Player von TimeStamps — über die dedizierte GitHub-Pages-Player-Seite. Jedes Video liegt als **MP4 (H.264 Main + AAC `faststart` für Safari/iOS/Desktop)** und **WebM (VP8 + Opus)** vor (`1280×720`, `25 fps`, Studio-Stimme `Orus`, `48 kHz` Stereo, `-16 LUFS`).

---

## Kapitelübersicht (Direktsprung in den Player)

| Kapitel | Abspielen im Player | Dauer (ca.) | Gezeigte Funktionen & UI-Beweise |
|---|---|---|---|
| **1/6** | [Überblick & 4-Zonen-Studio-Oberfläche](https://ralle1976.github.io/privateshot-studio/#kapitel-01) | `59 s` | Leerer RAM-Start, 4-Zonen-Studio-UI (Dark & Business Hell), Barrierefreiheits-Formen (`■`, `▲`, `○`) & `F6`-CVD-Paletten, `9×9`-Pipetten-Lupe & HSV/HEX-Farbwähler |
| **2/6** | [Vier Aufnahmewege & Scroll-Capture](https://ralle1976.github.io/privateshot-studio/#kapitel-02) | `60 s` | Bereichs-/Fenster-/Monitor-Aufnahme (`Strg+Shift+S`), Verzögerung (`F7`, `1–120 s`), Scroll-Capture direkt im RAM bis `64 MP`, zeiger-verankerter Zoom & Mittelklick-Pan, Bilddatei öffnen ohne Verlaufsspur (`OFN_DONTADDTORECENT`) |
| **3/6** | [DSGVO-Erkennung, Werkzeuge & Export-Gate](https://ralle1976.github.io/privateshot-studio/#kapitel-03) | `79 s` | Mehrstufige Lokal-Erkennung, 4 Masken-Stile (`1–4`: Schwärzen, Pixelig, proportionaler Blur, Smart-Fill), feste Reihenfolge **Burn → Annotate → Crop**, einheitliches `ResolveExportDoubts`-Gate & `RtlSecureZeroMemory` nach Speichern |
| **4/6** | [Einstellungen, Schutzprofile (F4) & IP-Layer](https://ralle1976.github.io/privateshot-studio/#kapitel-04) | `67 s` | `F4`-Schutzmenü mit 4 Praxis-Profilen (Komplettschutz 6/6, Intern 3/6, Minimal 1/6, Server-/Log-Analyse Alle+IP), Opt-in-IPv4/IPv6-Schicht (ab Werk **Aus** gegen Versionsnummer-Fehlalarme), UI-Skalierung, `F11`-Namensmuster & `portable.mode` |
| **5/6** | [Datei-Wächter (F9), Lernen (F5) & Wissens-Hub (F8)](https://ralle1976.github.io/privateshot-studio/#kapitel-05) | `65 s` | Datei-Wächter (`F9`) für Bilder, PDF (flaches Bild-PDF bis 50 Seiten), `.eml` & `.msg`; lokales Lernen (`F5`, DPAPI-HMAC + `24D` System-1), Zero-PII Wissens-Hub (`F8`) & optionaler lokaler Tiefenscan |
| **6/6** | [Multi-Capture RAM-Ablage, Rapid-Review & Hold-to-Compare](https://ralle1976.github.io/privateshot-studio/#kapitel-06) | `66 s` | Wave-22 Single-Capture (`0 px` Filmstreifen), Session-Tray ab 2 Aufnahmen (`max. 5 Slots / 256 MiB / 15 % RAM` über `GlobalMemoryStatusEx`), geschwärzte Thumbnails, `Tab`/`Enter`/`Entf` Rapid-Doubt-Review & `Leertaste` Hold-to-Compare mit roter Warnpille |

---

## Reproduzierbare Einzelbilder direkt aus der EXE

Alle Einzelbilder der Kapitel stammen unmittelbar aus den deterministischen Render-Modi der lokalen `build/PrivateShot.exe` (keine handgezeichneten Mockups):

```bat
build\PrivateShot.exe --render-studio-proof docs\screenshots
build\PrivateShot.exe --render-capture-proof docs\screenshots
build\PrivateShot.exe --test-editor-view docs\screenshots
build\PrivateShot.exe --render-tray-proof docs\screenshots
```

> **Technik-Standard der Videos:** Primärspur **MP4** (`H.264 Main Level 4.0`, `yuv420p`, `25 fps`, `1280×720`, `AAC-LC 192 kbps`, `48 kHz` Stereo, `+faststart`), Fallback **WebM** (`libvpx` VP8 + `libopus 192 kbps`), EBU R128 Ziel-Lautheit `-16 LUFS` / `-1.5 dBTP`. Die Mediendateien liegen getrennt auf dem `gh-pages`-Branch, sodass `main` frei von binären Video-Blobs bleibt.
