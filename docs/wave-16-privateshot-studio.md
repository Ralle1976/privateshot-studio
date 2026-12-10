# Wave 16 — drei Wege ins Bild: Bilddatei, Fenster-Klick, Scrollbereich

Diese Welle liefert die drei Endnutzer-Kernfunktionen, die nach Wave 15 als
fehlend galten. Sie ersetzt keine Doku-Welle: die Funktionen sind gebaut,
verdrahtet, selbstgetestet und mit Screenshot-Beweisen belegt.

Dieses Blatt ist das Protokoll der Umsetzung. Die Abnahme der Welle liegt in
`docs/wave-16-abnahme-privateshot-studio.md`; sie hat auf diesem Stand fünf
Mängel am Produkt behoben. Was sich dadurch geändert hat, steht unten unter
„Stand nach der Abnahme“.

## Rollen-Review vor dem Coding (Reverse Grill / EGM)

| Rolle | Prüfung | Ergebnis |
| --- | --- | --- |
| Produktleiter | 15-Minuten-Test gegen ShareX/Greenshot: Was fehlt einem Nutzer, der ein Bild in den Editor bringen will? | Drei Lücken: eine Datei öffnen, ein Fenster ohne Rahmenziehen nehmen, einen Scrollbereich als ein Bild sichern. Genau diese drei sind der Wellen-Scope. |
| Architekt (Clean-Room / `docs/SPEC_WALL.md`) | Gibt es eine verbindliche Verhaltensbeschreibung, und hält die Umsetzung sie ein? | `docs/SPEC_WALL.md` beschreibt A (Bilddatei), B (Fenster), C (Scrollen) als Verhalten; `docs/ACCEPTANCE_TESTS.md` hängt je Block Prüfungen und Belege daran. Die Wand war aktuell, die Umsetzung folgt ihr. |
| UX/Handling | Bleibt der Bedienfluss einer: ein Editor, eine Kette? | Ja: alle drei Wege enden in `AdoptImageIntoEditor` → Schnellscan → Vorschlagsboxen → Schutz-Ebene → Export-Gate. Kein zweiter Editor, keine zweite Ablage. |
| Security / Zero-Leak | Entsteht ein neuer Schreib-, Netzwerk- oder Pfad-Ausgang? | Nein. Der Decoder arbeitet im RAM, nullt Dateibytes und ersetzte Puffer, der Dialog trägt `OFN_DONTADDTORECENT`/`OFN_NOCHANGEDIR`, Banner nennen nur den Dateinamen, die PE-IAT bleibt ohne Netzwerk-DLL. |
| QA | Ist jede Zusage messbar, und gibt es einen Screenshot-Beweis? | Vier Selbsttests (25/24/59/89 Prüfungen) und `--render-capture-proof` mit fünf PNGs; die Beweise lesen ihre eigenen Bilder zurück (Desk-Farbe, ListOnly je Streifenzeile). Nach der Abnahme sind es sechs Bilder, und die Beweise lesen auch die Statuszeile, das Statusbanner und die Knöpfe des Datei-Wächters zurück. |

**Dabei gefunden und vor dem Commit geschlossen:** `capture_proof.cpp` und
`capture_scene.cpp` fehlten in der Objektliste von `build_native.py` (der Link
wäre gescheitert), `capture_scene.cpp` kompilierte nicht (Most-Vexing-Parse,
`std::min`-Makro, `WAIT_0`), und der Beweis-Timer verzweigte auf eine Timer-ID,
die das System nicht vergibt — der Screenshot-Schritt lief nie. Alle drei sind
im selben Arbeitsgang behoben; die Fehlermeldungen der Beweise nennen jetzt den
gescheiterten Teil statt „irgendetwas stimmte nicht“.

## Was gebaut ist

### A. Bilddatei öffnen
- Einstiege: Startseiten-Schaltfläche, „Mehr“-Menü (`Strg+O`), Drag & Drop,
  Startargument (`PrivateShot.exe bild.png`, `--open-image bild.png`).
- Formate: PNG, JPEG, BMP, GIF, TIFF, WebP; EXIF-Ausrichtung 1–8; Transparenz
  über Weiß; Grenzen 12 000 px / 64 MP / 96 MB.
- Ein Decoder für Editor und Datei-Wächter (`image_file_io.*`,
  `image_orientation.*`); der Wächter hat seinen eigenen WIC-Pfad verloren.
- Kein Schreiben, keine „Zuletzt verwendet“-Spur, kein Pfad im Banner.

### B. Fenster aufnehmen
- Klick ohne Ziehen nimmt das Fenster unter dem Zeiger; Ziehen bleibt Bereich,
  Doppelklick Monitor, `Enter`/`Leertaste` alle Monitore.
- Trefferregel: Z-Ordnung, sichtbar, nicht minimiert, nicht cloaked, nicht
  klick-durchlässig, Fensterregion beachtet, eigener Prozess ausgeschlossen,
  Desktop ⇒ Monitor; Grenzen sind die DWM-Rahmen, auf den virtuellen Desktop
  beschnitten (`window_capture.*`).
- Das Overlay zeigt das Ziel unverdunkelt; was der Rahmen zeigt, wird genommen.

### C. Scrollbereich aufnehmen
- „Mehr“ → „Scrollbereich aufnehmen …“; Bereich ziehen, scrollen, `Fertig`
  oder `Abbrechen`; ein neuer `Esc`-Druck beendet ebenfalls.
- Stitcher (`scroll_stitch*`): zeilenweise Signaturen, mindestens 25 %
  Überlappung, feste Kopf-/Fußzeilen einmal, Scrollbalken/Caret tragen keine
  Evidenz, „nichts statt Müll“, 12 000 Zeilen / 64 MP.
- Session (`scroll_capture*`): 3-px-Rahmen (innen klick-durchlässig),
  Status-Leiste mit erfasster Höhe, Poll alle 75 ms, Nullung aller Puffer.

## Messung auf dem Windows-Knoten (Stand der Umsetzung, `eb2ca3b`)

- `python build_native.py`: **Exit 0**, PE-IAT **0 Netzwerk-DLLs**.
- `--test-image-file-io`: **25 OK**; `--test-window-capture`: **23 OK**;
  `--test-snip-overlay`: **62 OK**; `--test-scroll-capture`: **91 OK**.
- `--render-capture-proof`: **Exit 0**, fünf PNGs (Reproduktion, Inhalt und
  Prüfungen: `docs/wave-16-capture-proof/README.md`): Startseite, geöffnete
  Datei, Fenster-Hover, Scroll-Sitzung, gesetztes Bild 600 × 2.366 px.
- `ruff` **All checks passed**, `mypy` sauber (40 Dateien).
- pytest: **853 passed, 7 skipped, 0 failed** (1 Test deselektiert:
  `test_silent_installer_and_model_budget` verlangt einen signierten Installer;
  dieser Knoten kann keinen privaten Schlüssel importieren, CI deckt ihn ab).
- **Windows-CI auf dem Branch (Lauf 48447108768, Commit `eb2ca3b`): beide Jobs
  grün** — Build mit Signatur, volle pytest-Suite (inklusive der vier neuen
  Wrapper und des Installer-Signatur-Tests), ClearType-Gate über die
  ausgelieferte Engine, Corpus-Leak-Gate, Shared-Blindspot-Gate,
  Showcase-Smoke-Test und Windows-Firewall-Ausgangssperre.

## Stand nach der Abnahme

Die Abnahme hat die Messung nicht wiederholt, sondern fünf Mängel am Produkt
behoben, die auf dem Knoten nicht auffielen:

- **Stitcher** (`a43ac1e`): Eine ruhende Seite wurde an einer festen Stelle
  oberhalb des Streifenendes gelesen und Zeilen einer feststehenden Leiste
  galten dort als Übereinstimmung; ein Bild von weiter oben ging verloren, wenn
  keine seiner verschobenen Zeilen zu finden war; eine Leiste, die sich in dem
  Bildpaar änderte, das den Schritt nimmt, ging in die Naht. Der Selbsttest
  baut jetzt auch ohne Windows (`g++`) und läuft in der Linux-CI.
- **Fenster-Klick** (`2286f51`): Die Monitorwahl des Doppelklicks war auf
  jedem Desktop verschoben, der nicht an seinem Primärmonitor beginnt. Ein
  Fenster mit leerer Fensterregion ist kein Ziel mehr.
- **Bilddatei öffnen** (`1feb3e8`): Eine Datei, die nicht dekodiert, wandte die
  noch offenen Lern-Ergänzungen des alten Bildes an, obwohl nichts ersetzt
  wurde. WebP wird im Selbsttest dekodiert, wo dieses Windows einen Decoder hat.
- **Scrollbereich** (`67a97d2`): Die Statuszeile „Scrollen … erfasst: N px“
  stand vom ersten Bild an still. Sie folgt jetzt dem Streifen.
- **Editor** (`9be5356`): Ein der Höhe nach eingepasstes Bild lag über dem
  Statusbanner, und in der Bearbeitung aus dem Datei-Wächter lag das Banner
  über seinen zwei Knöpfen. Das Bild liegt jetzt unter beiden.

Dazu kam der sechste Beweis (Bearbeitung aus dem Datei-Wächter), und der
CI-Schritt der Beweisbilder wartet auf den Renderer und kann rot werden
(`6ca71f7`) — er war grün, obwohl der Renderer noch lief.

Gemessen auf dem CI-Läufer (Lauf #80, `ebbc8ef`, beide Jobs grün): Die volle
pytest-Suite 859 bestanden, 8 übersprungen; die fünf nativen Selbsttests 237 OK
und 1 SKIP (`image_file_io` 26 + 1, `window_capture` 26, `snip_overlay` 64,
`scroll_stitch` 59, `scroll_capture` 62); das Hygiene-Gate 0 Funde in beiden
Jobs. Die sechs Beweisbilder wurden gerendert, zurückgelesen und angesehen
(226 063 Bytes, nur die synthetische Szene). Der Streifen war 600 × 2 270 px und
passt im 1280-×-800-Fenster jetzt mit 624 px innerer Höhe („27 %“, vorher 650 px
und „29 %“). Er beginnt mit der fünften Listenzeile: Die Szene scrollt, sobald
sie sichtbar ist, und die Aufnahme nahm ihr erstes Bild zwei Schritte später.

Offen geblieben ist ein Befund der Klasse `architectural_ripple`: Der Editor
kann das Bild nicht verschieben, und das Einpassen endet bei 10 % — die Enden
eines langen Streifens sind unerreichbar (Abnahme, Abschnitt 4b). Die Grenzen
der Abnahme selbst stehen dort in Abschnitt 7.

## Übergabe (Stage 5, 2026-12-10)

Diese Etappe (`fleet/job-mxhfdhqq-602e51`) fährt die Übergabe-Gates, stellt
den konsolidierten Stand fest und trägt die Discovery-Lücken für Wave 17
nach. Die Welle selbst ist auf `main` (`bc09193`, 2026-12-10) gemergt;
released ist keines davon — auf `main` liegen 72 Commits nach dem Tag
`v3.1.0`.

### Übergabe-Gates (Linux-Knoten, gemessen auf `bc09193`)

| Gate | Ergebnis |
|---|---|
| pytest (voll, `.venv`) | **801 bestanden, 66 übersprungen, 0 fehlgeschlagen** |
| ruff / mypy | `All checks passed!` / `Success: no issues found in 40 source files` |
| Zero-Leak-Hygiene (`scripts/check_public_hygiene.py`, Arbeitsbaum + Historie) | **0 Funde** |
| Ergänzender Scan: private IPs, `/home`-/`C:\Users`-Pfade, KI-Trailer über den Wellen-Diff (`b30cc9a..HEAD`) und den Arbeitsbaum | **0 Funde** (das Repo-Gate prüft Pfade und KI-Artefakte, aber keine privaten Adressen — deshalb ergänzt) |
| Windows-CI als Referenz (Lauf #80, `ebbc8ef`) | beide Jobs grün — 859 pytest bestanden, 8 übersprungen, 237 nativ OK + 1 SKIP, alle sechs Beweisbilder |

Vor dem Weiterbau geprüft: die zwei restlichen Fremd-Zweige auf dem Ursprung
(`origin/fleet/job-mxdol90k-ee57c8`, `origin/fleet/job-mxdq8ysw-28f57e`) sind
veraltete Wave-8-Überbleibsel. Ihr Inhalt ist über eigene Commits auf `main`
(`ac51c3b`, `dd14d53`, `1866928`) gelandet und seitdem weiterentwickelt
(`b9e3300` liest die Gates mit einer eigenen OCR-Modellfamilie und ersetzt
genau den alten Ansatz); der Wave-8-Handover-Text ist byte-identisch auf
`main`. Nichts zu konsolidieren. Das Löschen der beiden Fern-Zweige bleibt
dem Eigentümer.

### Wave 17 — Discovery-Lücken aus Kundensicht

1. **Bild verschieben und Zoom, der den Ausschnitt hält** (Abnahme,
   Abschnitt 4b): das
   Kernversprechen — jede Schwärzung prüfen, bevor gespeichert wird — bricht
   bei Streifen über 6 240 Zeilen (Fenster 1280 × 800, 624 px innere Höhe);
   die Scroll-Aufnahme nimmt bis 12 000. Konkrete Abnahme: ein Streifen
   jenseits der Fensterhöhe an beide Enden geschoben, ein Zoom, der den
   gesehenen Ausschnitt hält; dazu die Entscheidung, ob die Banner-Zeile
   immer oder nur bei Bedarf frei bleibt (Abnahme, Abschnitt 7, Punkt 11).
2. **Native zweite Lesung der Token-Box** (Abnahme, Abschnitt 4a): die
   Referenz liest
   zwischen den gemessenen Trennbalken isoliert (`segment_reread.py`); der
   native Spiegel (`name_in_filename.cpp`, `privateshot_inference.cpp`)
   fehlt. Maß ist ein Engine-Lauf für den ONNX-Fallback auf einem
   Windows-Knoten — nicht ein Schluss aus dem Text. Kundensicht:
   Dateilisten in Freigabe-Dialogen (S18-Form) sind genau der Fall, den ein
   datenschutzbewusster Nutzer nicht durchlassen darf.
3. **Kleinere Kundenlücken aus dieser Abnahme**: den Eintritt in die
   Bearbeitung aus dem Datei-Wächter auf einem Windows mit Desktop
   durchlaufen und ansehen; WebP byteweise dort, wo ein Decoder liegt;
   waagerechtes Scrollen (dokumentierte `SPEC_WALL`-Grenze); die
   Knoten-Messung des 600 × 2 366 px Streifens auf einem freien Knoten
   nachziehen.

### Wave 17 — Discovery aus Wettbewerbssicht (Benchmark ShareX / Greenshot)

- **Tischnummer der Konkurrenz:** beide Benchmark-Editoren verschieben das
  Bild (Ziehen) und zoomen stufenlos, ohne den gesehenen Ausschnitt zu
  verlieren — Lücke 1 oben ist deshalb der direkteste Benchmark-Bezug und
  keine Kosmetik.
- **Vorsprung, nicht Lücke:** der Export-Gate-Zwang über alle vier
  Exportwege, die zweite Lesung plus Pass II und die leere PE-IAT ohne
  Netzwerk-DLL sind Punkte, die ShareX/Greenshot so nicht bieten; sie
  gehören in das Show-HN-/Reddit-Erzähl der Owner-Aktion, nicht in den
  Code von Wave 17.
- **Beobachtung für später, kein Scope:** Hotkey-zu-Datei-Workflows,
  dieselbe Region neu aufnehmen, Multi-Monitor-Verhalten des Fenster-Klicks
  — erst bewerten, wenn die zwei Kernlücken oben geschlossen sind.

Nichts gemergt, nichts getaggt, nichts publiziert von dieser Etappe: sie
steht auf `fleet/job-mxhfdhqq-602e51`.

## Grenzen, ehrlich

1. **Signatur:** Der lokale Build lief unsigniert, weil der Krypto-Stack dieses
   Knotens keinen privaten Schlüssel importieren kann (`NTE_BAD_KEYSET` beim
   PFX-Import, `0x8007007b` bei der Zertifikatserzeugung). Die Release-Toolchain
   ist unverändert; CI signiert weiterhin, der Signatur-Test der Suite ist eine
   CI-/Release-Prüfung und wurde lokal deselektiert.
2. **Scrollen** wird nur senkrecht gesetzt; waagerechtes Scrollen, periodisch
   identischer Inhalt und große merkmalsfreie Flächen bleiben die in
   `docs/SPEC_WALL.md` dokumentierten Grenzen.
3. **Windows-11-Ecken:** bis zu 8 px des Hintergrunds stehen in den Ecken mit
   im Fensterbild (bewusst akzeptiert, dort passt kein lesbarer Inhalt hinein).
4. **Native zweite Token-Lesung** (`segment_reread`, `name_in_filename.cpp`)
   ist nicht Teil dieser Welle. Auf der ausgelieferten Engine ist die
   Dateinamen-Lücke nach CI-Lauf 62 kein Leck (2/2 mit Tinte entfernt); der
   ONNX-Fallback bleibt offen und braucht einen Engine-Lauf.
5. **Fenster-Klick und Scrollbereich** brauchen eine interaktive
   Desktop-Sitzung; headless melden die Selbsttests `[SKIP]`.
