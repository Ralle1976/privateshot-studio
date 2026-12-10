# Wave 16 — drei Wege ins Bild: Bilddatei, Fenster-Klick, Scrollbereich

Diese Welle liefert die drei Endnutzer-Kernfunktionen, die nach Wave 15 als
fehlend galten. Sie ersetzt keine Doku-Welle: die Funktionen sind gebaut,
verdrahtet, selbstgetestet und mit Screenshot-Beweisen belegt.

## Rollen-Review vor dem Coding (Reverse Grill / EGM)

| Rolle | Prüfung | Ergebnis |
| --- | --- | --- |
| Produktleiter | 15-Minuten-Test gegen ShareX/Greenshot: Was fehlt einem Nutzer, der ein Bild in den Editor bringen will? | Drei Lücken: eine Datei öffnen, ein Fenster ohne Rahmenziehen nehmen, einen Scrollbereich als ein Bild sichern. Genau diese drei sind der Wellen-Scope. |
| Architekt (Clean-Room / `docs/SPEC_WALL.md`) | Gibt es eine verbindliche Verhaltensbeschreibung, und hält die Umsetzung sie ein? | `docs/SPEC_WALL.md` beschreibt A (Bilddatei), B (Fenster), C (Scrollen) als Verhalten; `docs/ACCEPTANCE_TESTS.md` hängt je Block Prüfungen und Belege daran. Die Wand war aktuell, die Umsetzung folgt ihr. |
| UX/Handling | Bleibt der Bedienfluss einer: ein Editor, eine Kette? | Ja: alle drei Wege enden in `AdoptImageIntoEditor` → Schnellscan → Vorschlagsboxen → Schutz-Ebene → Export-Gate. Kein zweiter Editor, keine zweite Ablage. |
| Security / Zero-Leak | Entsteht ein neuer Schreib-, Netzwerk- oder Pfad-Ausgang? | Nein. Der Decoder arbeitet im RAM, nullt Dateibytes und ersetzte Puffer, der Dialog trägt `OFN_DONTADDTORECENT`/`OFN_NOCHANGEDIR`, Banner nennen nur den Dateinamen, die PE-IAT bleibt ohne Netzwerk-DLL. |
| QA | Ist jede Zusage messbar, und gibt es einen Screenshot-Beweis? | Vier Selbsttests (25/24/59/89 Prüfungen) und `--render-capture-proof` mit fünf PNGs; die Beweise lesen ihre eigenen Bilder zurück (Desk-Farbe, ListOnly je Streifenzeile). |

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

## Messung auf dem Windows-Knoten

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
