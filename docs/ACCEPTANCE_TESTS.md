# ACCEPTANCE_TESTS — Abnahme der Funktionswand

Jeder Block gehört zu einem Block in `docs/SPEC_WALL.md`. „Grün“ heißt: der genannte
Selbsttest läuft auf einem Windows-Knoten mit Exit-Code 0, der pytest-Wrapper ist grün, und
der Screenshot-Beweis liegt vor. Was nicht grün ist, steht im Wellenprotokoll unter „Grenzen“.

Alle Selbsttests laufen gegen die ausgelieferte Binärdatei:

```powershell
.\build\PrivateShot.exe --test-image-file-io
.\build\PrivateShot.exe --test-window-capture
.\build\PrivateShot.exe --test-snip-overlay
.\build\PrivateShot.exe --test-scroll-capture
.\build\PrivateShot.exe --test-editor-view
.\build\PrivateShot.exe --render-capture-proof .\build\proofs
```

Die pytest-Wrapper (`tests/test_image_file_io.py`, `tests/test_window_capture.py`,
`tests/test_snip_overlay.py`, `tests/test_scroll_capture.py`, `tests/test_editor_view.py`)
rufen dieselben Schalter auf und werten die Zeilen aus.

Die Windows-CI rendert die sechs Beweisbilder bei jedem Lauf und hält sie drei Tage als
Artefakt `capture-proofs` bereit; der Lauf ist rot, wenn der Renderer scheitert oder eines
fehlt. Angesehen werden sie von Menschen — das Rücklesen des Renderers prüft nur Stichproben.

Den Exit-Code des Renderers bekommt nur ein Aufrufer, der wartet: `PrivateShot.exe` ist ein
Fensterprogramm, ein bloßer Aufruf in einem Skript wartet nicht und reicht den Code nicht
durch. Die CI startet es per `Start-Process … -Wait -PassThru -NoNewWindow` und liest
`$p.ExitCode`; ein Skript auf einem Knoten muss das gleich tun, sonst meldet es Erfolg,
bevor der Renderer fertig ist.

---

## A. Bilddatei öffnen — `--test-image-file-io`

| # | Prüfung | Beleg im Selbsttest |
| --- | --- | --- |
| A1 | PNG, JPEG, BMP, GIF, TIFF werden dekodiert; Abmessungen stimmen | jede Datei einzeln geschrieben und wieder gelesen |
| A2 | Pixelgenau: PNG-Rundlauf ist byte-identisch | Vergleich des gesamten Puffers |
| A3 | Transparente Pixel werden weiß, Alpha ist überall 255 | 4×4-Testbild mit Alpha 0 und 128 |
| A4 | EXIF-Ausrichtung 1–8 wird angewandt | JPEG mit Ausrichtungs-Tag 6 kommt gedreht zurück (Breite/Höhe getauscht, Farbfeld an der richtigen Ecke) |
| A5 | Endungs-, Größen- und Dateigrößen-Grenze lehnen ab | `.txt`, `.exe`, 0 px, 12 001 px, 8000×8001, 0 B, 96 MB + 1 |
| A6 | Müll-Bytes, Null-Zeiger, fehlende Datei: abgelehnt, Ausgabe leer, Grund genannt | Rückgabewert und Fehlertext |
| A7 | Nicht unterstützte Endung wird vor dem Lesen abgelehnt | Fehlertext „Dateityp wird nicht unterstützt“ |
| A8 | Der Systemdialog nennt die unterstützten Typen | Filterzeichenkette enthält jeden Typ und „Alle Dateien“ |
| A9 | WebP wird pixelgenau dekodiert, wo dieses Windows einen WebP-Decoder hat; ohne Decoder heißt die Zeile `[SKIP]` und nennt die Antworten dieses Windows (Klasse nicht registriert, WIC-Code) | verlustfreies 16×16-WebP, byteweise; Gang durch WIC Schritt für Schritt |
| A10 | Eine WebP-Datei, die nicht dekodiert, nennt den fehlenden Decoder als zweiten Grund | Müll-Bytes in einer `.webp`, Fehlertext |

Quelltext-Verdrahtung (pytest, `tests/test_image_file_io.py`): der Loader trägt die Signatur
`bool LoadImageFileIntoEditor(` und räumt bei einem Bild, das nicht dekodiert, auf, bevor er
zurückkehrt; der Öffnen-Dialog (`bool OpenImageFileIntoEditor(`) endet im Loader und setzt
`OFN_DONTADDTORECENT` und `OFN_NOCHANGEDIR`; ein nackter Pfad auf der Kommandozeile führt in
denselben Loader; Loader und Dialog rufen keinen Schreiber auf der Platte. Die Steuer-ID
`ID_BTN_OPEN_FILE` (jetzt in `win32_app_state.h`) und der Befehl, der sie auslöst, prüft kein
Test — das war schon vor dieser Welle so. Die Schale ist seit Wave 18 eine Übersetzungseinheit
mit 21 Teilen (`win32_*.h`); die Tests lesen sie als einen Text — die Einheit mit jedem Teil an
Stelle seiner Include-Zeile (`tests/app_source.py`) — und bekommen damit dieselbe Antwort wie
früher aus der einen Datei.

Screenshot-Beweis: `privateshot_capture_hero.png` (Startseite mit der flachen Schaltfläche,
ohne Geister-Kachel), `privateshot_capture_file_opened.png` (Editor nach dem Öffnen; das
Banner steht vollständig, nichts liegt über ihm — der Renderer liest die Zeilen unter dem
Banner-Text nach), `privateshot_capture_guard_edit.png` (Bearbeitung aus dem Datei-Wächter:
beide Knöpfe in der ersten Zeile der Arbeitsfläche, das Banner vollständig in der zweiten,
das Bild darunter — der Renderer liest beide Knöpfe und das Banner nach).

---

## B. Fenster aufnehmen — `--test-window-capture`

| # | Prüfung | Beleg im Selbsttest |
| --- | --- | --- |
| B1 | Z-Ordnung: im Überlappung zweier Fenster gewinnt das obere | Punkt in der Überlappung |
| B2 | Nur das untere Fenster enthält den Punkt | Punkt außerhalb des oberen |
| B3 | Fenster mit Loch in der Fensterregion lässt den Punkt durch | `SetWindowRgn`, Punkt im Loch → unteres Fenster |
| B4 | Minimierte Fenster sind kein Ziel | `SW_MINIMIZE` → unteres Fenster |
| B5 | Fenster des eigenen Prozesses sind nie das Ziel | Ausschluss-PID = eigene PID → keines der Testfenster |
| B6 | Unsichtbare Fenster sind kein Ziel | `SW_HIDE` → unteres Fenster |
| B7 | Grenzen: die sichtbaren Rahmen, auf den virtuellen Desktop beschnitten | Fenster mit Rand außerhalb des Bildschirms; `.rc` liegt innerhalb der virtuellen Desktop-Grenzen |
| B8 | Klick-durchlässige Fenster sind kein Ziel | `WS_EX_LAYERED \| WS_EX_TRANSPARENT` → unteres Fenster |
| B9 | Desktop (Hintergrund) ist kein Fensterziel | Punkt auf dem Desktop → kein Treffer |
| B10 | Fenster mit leerer Fensterregion ist kein Ziel | `SetWindowRgn` mit leerer Region → `NULLREGION` → Fenster darunter |
| B11 | Klick ohne Ziehen nimmt das Fenster unter dem Zeiger; Doppelklick den Monitor — auch dort, wo der virtuelle Desktop nicht bei 0 beginnt; `Enter`/`Leertaste` alles; `Esc` bricht ab | `--test-snip-overlay`: echte Fensterprozedur, Desktop-Ursprung um (300, 120) verschoben |

Die Testfenster sind eigenes Eigentum des Tests, nahezu unsichtbar (Alfa 1/255) und werden
in jedem Fall wieder zerstört. Es wird kein fremdes Fenster verändert.

Screenshot-Beweis: `privateshot_capture_window_hover.png` — Auswahl-Overlay mit
unverdunkeltem Fenster, Rahmen und Hinweiszeile „Ziehen = Bereich • Klick = Fenster …“.

---

## C. Scrollbereich aufnehmen — `--test-scroll-capture`

| # | Prüfung | Beleg im Selbsttest |
| --- | --- | --- |
| C1 | Herunter-scrollen: neue Zeilen kommen unten an, Streifen = Inhalt | synthetischer Inhalt, Ansicht 120 Zeilen, Schritt 30 |
| C2 | Herauf-scrollen: neue Zeilen kommen oben an | Start bei Zeile 200, Schritt −40 |
| C3 | Identisches Bild: Versatz 0, nichts wird angehängt | gleiche Ansicht erneut |
| C4 | Zu weit gescrollt (keine 25 % Überlappung): nicht gesetzt, Streifen unverändert; zurückscrollen stellt die Fortsetzung her | Schritt 100 von 120, danach Schritt 30 |
| C5 | Feststehende Fußzeile wird nicht wiederholt | 16 Zeilen Statusleiste in jeder Ansicht |
| C6 | Feststehende Kopfzeile wandert nicht mit und bleibt einmal weg | 20 Zeilen Kopfzeile in jeder Ansicht, in beide Richtungen |
| C7 | Leerer Zwischenraum bleibt in voller Länge | 80 Zeilen einheitliche Fläche im Inhalt, sonst Merkmale |
| C8 | Statischer leerer Rand unten gilt als Fußzeile | 30 leere Zeilen am unteren Rand jeder Ansicht |
| C9 | Obergrenze: 12 000 Zeilen, danach `capped` | Streifen wächst nicht weiter |
| C10 | Leicht animierter Inhalt (2 % der Pixel verändert) wird noch erkannt | Schritt bleibt korrekt |
| C11 | Freigeben überschreibt alle Puffer mit 0x00 | `Clear()`, Puffer nur Nullen |
| C12 | Setz-Regel „nichts statt Müll“: nicht zuordenbare Bilder ändern den Streifen nicht | Schrittweite 100 mitten im Lauf |
| C13 | Grenze, genannt in der Hilfe: Inhalt, der sich in kurzen Abständen wiederholt, wird lückenlos gesetzt, kann aber seltener im Streifen stehen als auf der Seite | Seite mit Periode 50, Versatz 125 → Versatz 25, Streifen = Zeilen 0–224; eine Tabelle mit hohen Zellen wird beim wahren Schritt gesetzt |

Screenshot-Beweis: `privateshot_capture_scroll_session.png` (Rahmen + Status-Leiste; der
Renderer liest die Statuszeile im Bild nach 1,5 s und vor `Fertig` noch einmal — sie muss mit
dem Streifen gewachsen sein, sonst ist der Lauf rot), `privateshot_capture_scroll_result.png`
(gesetztes Bild im Editor, unter dem vollständig lesbaren Banner).

---

## D. Im Editor verschieben und zoomen — `--test-editor-view`

Neuer Selbsttest der Umsetzungswelle (Block D der Wand); der pytest-Wrapper heißt
`tests/test_editor_view.py` und liest dieselben Zeilen aus. Der Streifen der Beweise ist
größer als die Arbeitsfläche (in einem 1280-×-800-Fenster mehr als 6 240 Zeilen mit Banner —
Herleitung in `DESIGN.md` §1).

| # | Prüfung | Beleg im Selbsttest |
| --- | --- | --- |
| D1 | Mausrad über der Arbeitsfläche verschiebt das Bild senkrecht; über der Seitenleiste und der Verzögerungspille bleibt das bisherige Verhalten | Rad-Ereignis über der Arbeitsfläche ändert den Versatz; dieselbe Zahl über Seitenleiste/Pille tut es nicht |
| D2 | Ziehen mit gehaltener mittlerer Taste verschiebt frei — beide Achsen; die linke Taste zeichnet über dem Bild weiterhin eine Schwärzungs-Region (Bestands-Geste bleibt) | zwei Mittel-Tasten-Zieh-Ereignisse; der Versatz folgt waagerecht und senkrecht; ein Link-Tasten-Zug über dem Bild erzeugt eine Region |
| D3 | Zoom hält den gesehenen Ausschnitt | Zoom-Knopf-Druck: der Fokuspunkt steht danach an derselben Bildschirmstelle (±1 px) |
| D4 | Ein Streifen jenseits der Fensterhöhe ist an beiden Enden erreichbar | Beweisbilder: Streifen nach oben geschoben (erste Streifenzeile sichtbar, der Renderer liest sie zurück), nach unten geschoben (letzte Zeile sichtbar) |
| D5 | Maßstab-Untergrenze 10 %: darunter wird verschoben, nicht weiter verkleinert | Zoom-Knopf unter 10 %: der Maßstab bleibt, der Versatz ändert sich nicht |
| D6 | Was nach dem Verschieben gezeichnet wird, sind die Bildzeilen der neuen Lage | Pixelvergleich der gezeichneten Fläche gegen die Quelle an der neuen Lage |
| D7 | Kein Bildinhalt verdeckt das Banner oder die Knöpfe des Wächters | die Banner- und Knopf-Rücklesungen der Wellen 16 (A/Bilder) laufen unverändert grün |
| D8 | Beim Öffnen Versatz (0, 0); nach Bannerwechsel gilt der Einpass-Zustand nur im Einpass-Modus, die ausdrückliche Ansicht bleibt geklemmt bestehen | nach dem Öffnen Versatz 0; Bannerwechsel im Einpass-Modus: Versatz 0; Bannerwechsel nach Verschieben: Versatz bleibt (geklemmt) |
| D9 | Ein Streifen über der Einpass-Grenze öffnet am Boden: Maßstab 10 %, erste Zeile oben sichtbar | Beweisbild Streifen > 6 500 Zeilen beim Öffnen; der Renderer liest Maßstab und erste Zeile zurück |
| D10 | Verschieben klemmt: weit über die Enden hinaus geschoben bleibt mindestens eine Zeile sichtbar | Zieh-Ereignisse weit über beide Streifen-Enden hinaus; Rücklesung: Randzeile bleibt sichtbar |
| D11 | Ansicht ist kein Verlauf: Rad-, Mittel-Tasten- und Zoom-Ereignisse ändern die Verlaufsgröße nicht | Verlaufsgröße vor/nach den Ereignissen gleich; ein Region-Zug dazwischen erhöht sie (Positive Kontrolle) |
| D12 | Der Maßstab-Knopf stellt Versatz (0, 0) und den Einpass-Modus wieder her | nach Verschieben und Zoom drückt der Test den Knopf; Rücklesung: Versatz 0, Einpass-Maßstab |

Screenshot-Beweise: `privateshot_capture_editor_pan_top.png` und
`privateshot_capture_editor_pan_bottom.png` (Streifen an beide Enden geschoben; der Renderer
liest die erste bzw. letzte Streifenzeile zurück), `privateshot_capture_editor_zoom_anchor.png`
(zoomed; der Renderer liest den Fokuspunkt zurück), `privateshot_capture_editor_strip_open.png`
(über hoher Streifen beim Öffnen, erste Zeile oben; der Renderer liest Maßstab und Zeile zurück).
D10 läuft im selben Lauf wie `pan_bottom` (Zieh-Ereignisse weit über das Streifenende hinaus);
D11 und D12 sind Rücklesungen ohne eigenes Bild.

---

## E. Zweite Lesung der Token-Box (Fallback-Zweig) — Engine-Lauf

Block E der Wand. Der Maßstab ist ein Engine-Lauf auf Windows mit dem vorgewählten
ONNX-Fallback — kein Schluss aus dem Text. Der Aufruf (Schalter, Szenenauswahl) nennt die
Umsetzungswelle im Wellenprotokoll; die Detektor-Achse (`benchmarks/app_capture_detector_axis.py`)
ist das Messgerät.

| # | Prüfung | Beleg im Selbsttest |
| --- | --- | --- |
| E1 | Boxen zwischen den gemessenen Trennbalken werden isoliert ein zweites Mal gelesen (1× und 2× Größe) | Selbsttest des Fallback-Pfads mit gerenderten Trennbalken-Szenen |
| E2 | Ein zerstörter Namensbestandteil wird trotzdem überdeckt | Fallback-Gate (S18): 0 Leck, 0 Fehlalarm, jede Entfernung `rest=0` (die entfernte Zahl wird berichtet — der CI-Runner liest die Dateinamen-Zeilen generell nicht; am Wellen-15-Messknoten: `entfernt=2`) |
| E3 | Dokumentwörter werden nie zu Namen | `Vertrieb_Q4_2026.xlsx` bleibt lesbar; keine andere Szene gewinnt eine Region |
| E4 | Die Seitenlesung bleibt, wo die isolierte Lesung sie bestätigt | Selbsttest: bestätigende Lesung ändert keine Region |
| E5 | Fail-Safe bleibt: nicht beweisbare Grenzen überdecken das ganze Wort | die bestehende Wellen-15-Prüfung läuft unverändert grün |

---

## Übergreifend

| # | Prüfung | Beleg |
| --- | --- | --- |
| X1 | Keine Netzwerk-DLL in der Importtabelle | `--inspect-resources` (bestehendes Gate) |
| X2 | Keine absoluten lokalen Pfade, keine privaten Adressen, keine KI-Artefakte | `python scripts/check_public_hygiene.py --history` |
| X3 | Hilfe, Wiki, CHANGELOG, README nennen die neuen Wege | Lesen gegen diese Liste: `PrivateShot_Hilfe.html` §1 + §6, `docs/wiki/Anleitung-Deutsch.md` §2, `docs/wiki/Architecture-and-Code-Map.md`, `CHANGELOG.md` `[Unreleased]`, `README.md`, `README.de.md` |
| X4 | Build der Binärdatei auf einem Windows-Knoten | `python build_native.py` endet mit Exit-Code 0 |
