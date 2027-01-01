# ACCEPTANCE_TESTS — Abnahme der Funktionswand

Die Blöcke A bis E, H und I gehören zu einem Block in `docs/SPEC_WALL.md`; G, J, K, L, M und N
zu einem Block in `docs/SPEC_WALL_SESSION.md`; P zu einem Block in `docs/SPEC_WALL_GUARD.md`;
Block F ist ein Messgerät ohne Wand-Block.
„Grün“ heißt: der genannte Selbsttest läuft auf einem Windows-Knoten mit Exit-Code 0, der
pytest-Wrapper ist grün, und der Screenshot-Beweis liegt vor. Was nicht grün ist, steht im
Wellenprotokoll unter „Grenzen“.

**Gebaut ist nur, was einen Lauf hat:** A bis G, I (A5a), L (A3) und N bis auf N4 (A8). Bei M
laufen der Katalog und seine Wächter (M1 bis M4, M6); M5, M7 und M8 warten auf den
Sprachschalter (A7c). H, J, K und N4 sind festgeschrieben und noch nicht gebaut
(`docs/wave-23-privateshot-studio.md`, die Umsetzung in `docs/wave-23a-privateshot-studio.md`),
P zur Hälfte (`docs/wave-24-privateshot-studio.md`): der Kern der Scheibe A9a hat seinen Lauf
(Zählung, Weigerung im Schritt, der schreibt, Tor im Speichern-Dialog — der Abschnitt P nennt je
Zeile den Stand); Liste, Zusammenfassung, vierte Ansicht und Hinweiszeilen (A9b, A9c, A9d) warten
auf die nächste Scheibe und sind bis dahin kein Beleg.

Alle Selbsttests laufen gegen die ausgelieferte Binärdatei:

```powershell
.\build\PrivateShot.exe --test-image-file-io
.\build\PrivateShot.exe --test-window-capture
.\build\PrivateShot.exe --test-snip-overlay .\build\proofs
.\build\PrivateShot.exe --test-scroll-capture
.\build\PrivateShot.exe --test-editor-view
.\build\PrivateShot.exe --test-session-tray
.\build\PrivateShot.exe --test-session-limits
.\build\PrivateShot.exe --test-settings
.\build\PrivateShot.exe --render-capture-proof .\build\proofs
.\build\PrivateShot.exe --render-tray-proof .\build\proofs
```

Die pytest-Wrapper (`tests/test_image_file_io.py`, `tests/test_window_capture.py`,
`tests/test_snip_overlay.py`, `tests/test_scroll_capture.py`, `tests/test_editor_view.py`,
`tests/test_session_tray.py`) rufen dieselben Schalter auf und werten die Zeilen aus. Die
Quelltext-Wächter der Blöcke L, M und N (`tests/test_f1_opens_manual.py`,
`tests/test_ui_string_catalog.py`, `tests/test_session_limits.py`,
`tests/test_session_capture_end.py`, `tests/test_settings_file.py`, `tests/test_diag_pipe_answers.py`,
`tests/test_knowledge_pack_reject.py`, `tests/test_guard_own_output.py`,
`tests/test_heuristics_profile.py`) lesen den Quelltext und
die Zeilen, die die Selbsttests drucken.

Was die Blöcke mitbringen: I erweitert `--test-snip-overlay` um einen Ausgabeordner (gebaut, A5a;
Vorbild `--test-editor-view [dir]`). N bringt zwei eigene Schalter — `--test-session-limits` und
`--test-settings` —, erweitert `--test-diag-pipe`, `--test-knowledge-pack` und `--test-file-guard`
und dazu die Quelltext-Wächter; die Prüfung steht je Zeile, und was nur am echten Schreibtisch
geht, ist als Hand-Test genannt und steht im Wellenprotokoll der Umsetzung
(`docs/wave-23a-privateshot-studio.md`). L und M sind Quelltext-Wächter. Noch festgeschrieben:
`--test-last-region` (H, neuer Schalter); J und K erweitern `--test-session-tray` und
`--test-editor-view`; P erweitert `--test-file-guard` (`docs/wave-24-privateshot-studio.md`).
Jeder neue Renderer kommt als eigener CI-Schritt dazu und
sein Beweisbild in die erwartete Liste der Windows-CI (`.github/workflows/ci.yml`, die Liste
`wanted` im jeweiligen Schritt) und in die Tabelle des Wellenprotokolls
(`docs/wave-23-privateshot-studio.md`, §6.1).

Die Windows-CI erwartet heute sechzehn Beweisbilder — sechs vom Aufnahme-Renderer
(`--render-capture-proof`), fünf vom Editor-Selbsttest, vier vom Sitzungs-Renderer der Welle 22
(`--render-tray-proof`, `privateshot_wave22_*.png`) und eines von der Tastaturwahl im Overlay
(`--test-snip-overlay`, `overlay_keys`) — und hält alles unter `build/proofs`
drei Tage als Artefakt `capture-proofs` bereit; der Lauf ist rot, wenn der Renderer scheitert
oder eines fehlt. Angesehen werden sie von Menschen — das Rücklesen des Renderers prüft nur
Stichproben.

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

## F. Zweite Lesung des Studio-Exports — benchmarks/studio_export_leak_gate.py

Kein Block der Wand, sondern das Messgerät zu ihrer harten Invariante 2 (Export nur über
`RenderFinalStudioExport`), gebaut für Issue #5. Der Export läuft durch dieselbe Funktion
wie im Produkt, aufgerufen über `bench_eval.exe` im Modus `export`. Gelesen wird von zwei
Lesern, die nichts teilen: dem ONNX-Frontend der Pipeline und RapidOCR. Die Szenen sind die
erfundenen Applikations-Layouts des Korpus (S16 bis S28), zur Laufzeit gerendert; eine
Binärdatei, die älter ist als ihr Quelltext, wird vor dem ersten Rendern verweigert.

```powershell
python benchmarks\build_bench.py
python benchmarks\studio_export_leak_gate.py --ausgabe build\studio_export_leak
python -m pytest tests\test_studio_export_echt.py -v
```

| # | Prüfung | Beleg im Selbsttest |
| --- | --- | --- |
| F1 | Jeder Export ist ein getreues Abbild seiner Quelle: gleiche Größe, jedes Pixel außerhalb der gemeldeten Boxen unverändert, volle Deckkraft, jede Box im Bild und im gemeldeten Stil | `pixel_fehler` (`benchmarks/studio_export_pixel.py`) über jeden Export; `tests/test_studio_export_pixel.py` |
| F2 | Was eine Box noch besitzt, ist flache Farbe: opak schwarz bei Blackout, ein Farbton bei SmartFill, lauter konstante 12-px-Blöcke bei Pixelate. Eine später gebrannte Box, die eine frühere überdeckt, malt ihre eigene Fläche hinein; „besitzt“ zählt je Pixel den zuletzt gebrannten Kasten | `eigentum`, `farbanzahl`, `bloecke_konstant`; ein unverbrannter Export ist FAIL (`test_ein_nicht_gebrannter_export_ist_fail`) |
| F3 | Zweite Lesung durch beide Leser: über die ganze Datei und über jeden Ausschnitt, dreifach vergrößert; eine Blur-Box noch einmal über denselben Ausschnitt mit gestreckter Grauwert-Spanne (der Kontrastregler eines Bildbetrachters). Vorher liest jeder Leser das Item im Original (Positivkontrolle). Die vergrößerte Lesung läuft nur über Pixelate und Blur, denn eine einfarbige Box hat keine Tinte zu lesen | `kasten_befund`, `ausschnitt` (`benchmarks/studio_export_lese_probe.py`); `test_ein_rest_den_nur_der_ausschnitt_liest`, `test_ein_bleicher_rest_liest_erst_gestreckt` |
| F4 | Was ein Leser in einer Box, in der er das Item vorher gelesen hat, ganz oder verschmiert wieder liest, ist ein Leck — auch wenn er es erst in der gestreckten Kopie einer Blur-Box liest | `ueberlebt`, `verschmiert`, `gestreckt` → FAIL, Exit-Code 1; `test_ein_rest_den_nur_die_gestreckte_kopie_liest` |
| F5 | Der Export ohne eine einzige Region ist die Quelle, Pixel für Pixel, und liest sich für mindestens einen Leser wie sie. Liest ein Leser ein Item im Original, aber nicht im unverbrannten Export, misst die Kette nichts (Exit 2); liest kein Leser ein Item, ist die Szene VOID | `negativ_auftrag`, `negativ_pixel`; `test_kontrolle_ohne_lesung_ist_messfehler`, `test_was_kein_leser_liest_ist_void` |
| F6 | Eine Lücke im Kasten-Bezug wird nie PASS: ein Item ohne Kasten, eines, das nur über eine andere Zeile geortet ist, eine Item-Zeile, die neben jedem Kasten lesbar bleibt, ein Item, das der zweite Leser nie gelesen hat, oder gar kein zweiter Leser | `ohne_kasten`, `indirekt_geortet`, `daneben`, `ungelesen`, `indep_verfuegbar` → UNVOLLSTAENDIG, Exit-Code 0 |
| F7 | Berichtet, nie gerichtet: die native Bestätigung jeder Box (`verify`, `why`) und wie viel Grauwert-Spanne ein Blur in einer Box lässt — ein Maß ohne Schwelle: Am 13.12.2026 waren 39 % in der Zugangsdialog-Szene nichts zu lesen, und 35 % in der Folie waren ein Name; was eine Blur-Box lesbar lässt, entscheidet die gestreckte Lesung (F4) | `native_verify`, `native_warum`, `restamplitude` (nur BLUR) |
| F8 | Exit-Codes: 1 bei FAIL; 2 bei Messfehler (Binärdatei fehlt oder ist älter als ihr Quelltext, Job ohne Ausgabe, stumme Kontrolle, unbekannte Szene, VOID-Szene, zweiter Leser fehlt trotz `PRIVATESHOT_REQUIRE_INDEP_OCR=1`); 0 bei PASS und UNVOLLSTAENDIG | `test_fail_verlaesst_den_exit_code`, `test_job_ohne_ausgabe_ist_messfehler`, `test_void_ist_kein_pass`, `test_unbekannte_szene_ist_messfehler`, `test_fehlendes_binary_endet_vor_dem_modell`, `test_unvollstaendig_und_pass_bleiben_bei_null` |
| F9 | Der Treiber verweigert, was er nicht messen kann: eine unlesbare Jobliste und eine Regionenzeile ohne Datentyp und Stil enden mit Exit 2 und schreiben keinen Export; einen unbekannten Modus überspringt er mit Meldung | `tests/test_bench_jobs.py` gegen die echte Binärdatei |
| F10 | Gegen die echte Binärdatei: Zugangsdialog (S21), Videokonferenz (S27) und Präsentationsfolie (S26) sind PASS; die gezoomte Tabelle (S28) ist UNVOLLSTAENDIG, weil kein Leser zwei Straßen der Tabelle ortet und sie ohne Kasten lesbar bleiben. In der Folie liest keiner der beiden Leser den 44-px-Namen, das Postfach, die Rufnummer oder das Konto in einer Box — bei 1×, bei 3× und in der gestreckten Blur-Kopie. Nirgends ein Pixelfehler, nirgends ein lesbarer Rest in einer Box | `tests/test_studio_export_echt.py` (überspringt ohne Binärdatei oder Modelle; mit `PRIVATESHOT_REQUIRE_INDEP_OCR=1` ist ein fehlender zweiter Leser ein Fehler) |
| F11 | Der Standard-Blur-Radius folgt der Höhe seiner Box: die Hälfte, abgerundet, nie unter 6 px — 6 bis zu einer Box von 13 px, 7 ab 14 px. Eine Box von 13 px brennt pixelgleich wie mit Radius 6; eine ausdrückliche Stärke (3 bis 24) behält ihren Radius. Der 44-px-Name der Folie (Box 772 × 58 px) bekommt Radius 29 statt 6: Im Fixture des Selbsttests bleibt unter ein Zehntel des Buchstabenkontrasts; im echten Export ist der größte Schritt zwischen Nachbarpixeln in jeder der vier Boxen 1 Graustufe (Grenze der Verifikation: 8), und kein Pixel außerhalb der Boxen wird berührt. Der Blur ist für jeden Radius das plain average über sein Fenster, auch für einen Radius breiter als die Box | `--test-blur-scale` (vier Fälle, zwölf Aussagen, `src/native/blur_scale_selftest.cpp`), vom Build (`build_native.py`) und vom Release-Tor (`scripts/release_checks.py`) gefahren; `tests/test_blur_scale.py` (vier Tests am echten Binary); `tests/test_bench_jobs.py::test_blur_einer_hohen_box_verwischt_die_balken`; das Release-Tor liest `BlurRadius(b.strength, b.h)` als vierten Privacy-Marker (`tests/test_release_readiness.py`); die Messung am echten Export: Wellenprotokoll (Wave 20) |

Stand 14.12.2026, alle 13 Szenen: 11 PASS, 2 UNVOLLSTAENDIG (S16, S28), 0 FAIL, Exit 0.
In keiner Box — auch nicht in einer Blur-Box, auch nicht in der gestreckten Kopie — liest
ein Leser einen Rest. Die FAIL-Szene des 13.12.2026 (S26) ist seit Welle 20 PASS, weil der
Blur-Radius der Höhe seiner Box folgt (F11): Die Restamplitude ihrer Blur-Boxen ging von
35–66 % auf 8–14 % zurück, und keine Blur-Box der 13 Szenen liegt über 16 %. Die zwei
UNVOLLSTAENDIG-Szenen sind unverändert und liegen am Messgerät, nicht am Produkt; was nicht
PASS ist und warum, steht im Wellenprotokoll (Wave 19) unter „Grenzen“. Nach dem Lauf liegen
unter `--ausgabe` die Quellen aller Szenen und die Exporte der letzten; wer die Blätter einer
Szene behalten will, gibt ihr ein eigenes `--ausgabe`. Sie sind der Sichtbeweis; eingecheckt
wird davon nichts.

---

## G. Ablage, Prüfdurchlauf, Vergleichsblick — `--test-session-tray` *(gebaut, Welle 22)*

Block G der Sitzungs-Wand (`docs/SPEC_WALL_SESSION.md`). Der pytest-Wrapper heißt
`tests/test_session_tray.py`; die Zeilen folgen dem Wellenprotokoll 22.

| # | Prüfung | Beleg im Selbsttest |
| --- | --- | --- |
| G1 | Budget-Rechnung unter normalem und knappem Arbeitsspeicher | 16 GiB frei → 5 Plätze / 256 MiB; 384 MiB frei → 1 Platz / 0 B |
| G2 | Räumen bevorzugt exportierte Plätze und nullt beide Puffer | nach dem Einfügen von Platz 6 ist der älteste exportierte Platz weg; alle Bytes `0x00`, geprüft |
| G3 | Vorschaubild enthält keine ungeschwärzten Pixel | klare Quelle unter einer Schwärzungs-Box → an der Stelle nur Schwarz (≤ 0x05) |
| G4 | Der Wechsel ist verlustfrei | 1 → 2 → 1 ergibt Regionen, Annotationen und Verlaufstiefe von Platz 1 zurück |
| G5 | „Alle nullen“ und Programmende räumen alles | alle Puffer aller Plätze `0x00`, Zähler 0 |
| G6 | Prüfdurchlauf vorwärts und rückwärts mit Umlauf | Sprung über bereits entschiedene Kästen |
| G7 | Der Ein-Bild-Modus bleibt pixelgleich | `check_showcase_freshness.py` Exit 0 (4/4 byte-identisch) |
| G8 | Offline- und Null-Leck-Invarianten | 0 Netzwerk-DLLs in der PE-IAT; Hygiene-Gate Exit 0 |

Screenshot-Beweis: `--render-tray-proof` schreibt `privateshot_wave22_single_clean.png`,
`privateshot_wave22_tray_multi.png`, `privateshot_wave22_rapid_review.png` und
`privateshot_wave22_compare_peek.png`. **Stand Wave 23:** Die CI ruft den Selbsttest nur über
den pytest-Wrapper auf und den Renderer gar nicht. Beides als eigener Schritt ist Scheibe A1.

## H. Letzte Region erneut aufnehmen — `--test-last-region` *(noch nicht gebaut)*
| # | Prüfung | Beleg im Selbsttest |
| --- | --- | --- |
| H1 | Nach einer Bereichsaufnahme nimmt der Eintrag denselben Ausschnitt auf | Lage und Größe des zweiten Bildes gleich der ersten Auswahl; kein Overlay-Fenster wurde erzeugt |
| H2 | Fenster-Klick und Monitor-Doppelklick hinterlassen deren Rechteck, nie einen Titel | Quelltext-Wächter: der Zustand trägt vier Ganzzahlen, die Herkunft und ein Gültigkeitszeichen, kein Textfeld; kein Leseaufruf für Fenstertitel im Code-Pfad |
| H3 | Leerer Zustand | Menüeintrag ausgegraut; der Hotkey öffnet das Overlay mit der Hinweiszeile „Noch keine Region …“; kein Bild |
| H4 | Monitor weggeklemmt | Rest ≥ 50 % und ≥ 2 × 2 px → Aufnahme des Rests, Banner nennt die neue Größe; darunter kein Bild, Overlay mit Hinweis „passt nicht mehr …“. Geprüft wird die Klemm-Rechnung rein: letzte Region und kleinerer virtueller Desktop als Werte, kein Monitor wird umgesteckt. Der echte Monitorwechsel ist ein Hand-Test am Schreibtisch; sein Ergebnis steht im Wellenprotokoll der Umsetzung |
| H5 | Dieselbe Kette wie eine Bereichsaufnahme | gleiche Szene, gleiche Vorschlagsboxen wie der Overlay-Weg; automatische Zone-Maske an |
| H6 | Nichts auf der Platte | Quelltext-Wächter: kein Schreibaufruf im Code-Pfad; die Einstellungsdatei enthält kein Rechteck |
| H7 | Ein abgebrochenes Overlay ändert die letzte Region nicht | Rechteck vorher = nachher |
| H8 | Das Hauptfenster kommt nie ins Bild — auch nicht auf dem Menüweg | Markierung im Hauptfenster vor der Aufnahme: 0 Pixel davon im aufgenommenen Bild |
| H9 | Fehlerzustände der beiden Hotkeys | Vorgabe `Umschalt+Druck` nicht registrierbar (von einem anderen Fenster vorregistriert): kein Dialog, Menüeintrag nimmt weiter auf, Hotkey-Dialog zeigt „belegt“; selbst gewählte Kombination nicht registrierbar: Meldung; gleiche Kombination wie der Aufnahme-Hotkey — in **beide** Richtungen gesetzt: wird abgelehnt; „Aus“: kein zweiter Aufruf von `RegisterHotKey` |
| H10 | Die gewählte Kombination überlebt das nächste Speichern | Roundtrip im Selbsttest: zweite Hotkey-Zeile setzen, eine andere Einstellung ändern (speichert die Datei neu), Datei neu laden: Kombination unverändert; „Aus“ bleibt „Aus“ |

## I. Tastaturwahl im Overlay — `--test-snip-overlay [Verzeichnis]` *(Erweiterung, gebaut — A5a)*
| # | Prüfung | Beleg im Selbsttest |
| --- | --- | --- |
| I1 | Pfeiltasten bewegen den Punkt um 1 px, `Strg` 10 px, geklemmt | Punkte am Desktop-Rand bleiben im Rand |
| I2 | Das Ziel unter dem Tastatur-Punkt ist das der Maus an derselben Stelle | Trefferrechteck Tastatur = Trefferrechteck Maus, Punkt für Punkt |
| I3 | `Umschalt+Pfeil` spannt auf, die Ecke folgt den Pfeiltasten | Anker bleibt, gegenüberliegende Ecke wandert |
| I4 | `Eingabe` übernimmt einen Spann ab 2 × 2 px; darunter „Bereich zu klein“ | Bildgröße = Spann; kleiner Spann → Overlay bleibt |
| I5 | Ohne Spann bleiben `Eingabe`/`Leertaste` = alle Monitore; `Strg+Eingabe` = Fenster | bestehende Zeile B11 läuft unverändert; Fensterfall über den Tastatur-Punkt |
| I6 | `Esc` mit Spann: Spann weg, Overlay bleibt; zweiter `Esc`: Abbruch, Puffer genullt | Fenster vorhanden, Puffer nur Nullen |
| I7 | Die Tastatur-Hinweiszeile erscheint erst nach dem ersten Tastendruck; **beide Fassungen nennen alle fünf Tasten** | Hinweiszeile vorher = „Ziehen = Bereich …“, nach Tastendruck mit Tastaturtext; Quelltext-Wächter: Lang- und Kurzfassung enthalten „Strg+Eingabe“ und „Esc“; Bild `privateshot_capture_overlay_keys.png` aus drei synthetischen Monitoren — gespannter Bereich mit Langfassung, schmaler Monitor mit Kurzfassung und Meldung, Fenster unter dem Punkt mit seiner Maßangabe im Rahmen. Vor dem Speichern an acht Stellen zurückgelesen (Leiste, Spann, Unschärfe daneben, Meldung, Fenster, Schreibtisch, Maßangabe, freier Schreibtisch zwischen Leiste und Rahmen), nach dem Speichern dekodiert. Der CI-Schritt „Overlay selftest with the keyboard-choice proof (block I)“ sucht das Bild in `build/proofs`; Läufe 52615655757 und 52616733520 auf dem Branch grün |
| I8 | Sprungtasten: `Bild ↑`/`Bild ↓` in die Mitte des Monitors darüber/darunter, `Pos1`/`Ende` in die Mitte des linken/rechten Randmonitors | Punkt nach dem Sprung = Monitor-Mitte; kein Monitor dort: Punkt unverändert; mit Spann springt der Bereichs-Punkt, die Anker-Ecke nicht |

## J. Vergleichsblick unter Bildschirmübertragung — `--test-session-tray` *(Erweiterung, noch nicht gebaut)*
| # | Prüfung | Beleg im Selbsttest |
| --- | --- | --- |
| J1 | Während des Vergleichsblicks ist das Fenster von Aufnahmen ausgeschlossen | Rücklesen `GetWindowDisplayAffinity` direkt nach dem Start des Vergleichs: `WDA_EXCLUDEFROMCAPTURE`, auf Windows vor 10 2004 `WDA_MONITOR` — beides gilt als „geschützt“. Quelltext-Wächter: `SetWindowDisplayAffinity` wird im Programm mit genau einem Schutzwert aufgerufen, kein zweiter Versuch |
| J2 | Jeder Weg, der den Vergleich beendet, hebt den Ausschluss auf — auch die ohne eigenes Fenster | Loslassen, Fokusverlust, Fensterwechsel, `Esc`, Export, Platzwechsel, Platz schließen, „Alle nullen“: Rücklesen = `WDA_NONE` |
| J3 | Die Pille sagt die Wahrheit — in beide Richtungen | Rückleswert geschützt → „nur auf Ihrem Bildschirm“; nicht geschützt → „für Zuschauer sichtbar“. Den ungeschützten Fall erzwingt der Test mit einem Fenster, das keinen Ausschluss annimmt (untergeordnetes Fenster — der in der Microsoft-Beschreibung genannte Fehlerfall) — sonst bliebe der zweite Text nie geprüft |
| J4 | Kein Zustand hält den Ausschluss ohne Vergleich | nach jedem Ereignis von J2 ist der Vergleichsblick aus und der Ausschluss weg; Quelltext-Wächter: das Zeichen „Vergleich aktiv“ wird nur in den zwei Befehlen (Beginn, Ende) gesetzt |
| J5 | **Pixel-Beweis am echten Fenster:** ein echter Bildschirm-Ausschnitt enthält während des Vergleichs kein Originalpixel | Fenster sichtbar auf dem Schreibtisch, Original mit einer nur dort vorhandenen Kennfarbe; Bildschirm-Ausschnitt (BitBlt vom Bildschirm-DC) über dem Fensterrechteck: 0 Pixel der Kennfarbe. **Positive Kontrolle zuerst:** derselbe Ausschnitt ohne Vergleich muss die Kennfarbe zeigen; zeigt er sie nicht (kein sichtbarer Schreibtisch, z. B. im CI-Knoten), heißt die Zeile `[SKIP]` mit Grund — nie PASS. Auf jedem Knoten mit Schreibtisch (Entwicklerrechner, Release-Maschine) ist diese Zeile vor einem Release mit Block J Pflicht; das Release-Tor verlangt den Spike-Bericht (`docs/wave-23-privateshot-studio.md`, §6.4 e) |
| J6 | Öffentliche Beweisbilder bleiben byte-identisch | `check_showcase_freshness.py` Exit 0 nach dem Einbau (4/4). Die Bilder malen in einen Speicher-DC und belegen J5 dadurch nicht — sie sind die Regression, nicht der Beweis |

## K. Tastatur im Editor — `--test-editor-view` *(Erweiterung, noch nicht gebaut)*
| # | Prüfung | Beleg im Selbsttest |
| --- | --- | --- |
| K1 | Pfeiltasten verschieben die Ansicht um 44 px auf dem Bildschirm (`Strg` 440 px) — bei jedem Maßstab dieselbe Strecke wie eine Mausrad-Rastung; Bild ↑/↓ um eine Arbeitsflächen-Höhe; Pos1/Ende an die Enden | Versatz auf dem Bildschirm vor/nach, bei 100 % und bei 10 % dieselbe Zahl; erste und letzte Zeile sichtbar (Beweisbild wie D4) |
| K2 | Bei gewählter Vektor-Annotation bewegen die Pfeiltasten die Annotation (1 px, `Strg` 10 px) mit Verlaufsschritt | Annotationslage ändert sich, Versatz nicht; Verlauf +1 |
| K3 | Ohne Auswahl schreiben die Tasten keinen Verlauf und keine Kopie | Verlaufsgröße gleich; Pufferzahl gleich (wie D11) |
| K4 | Inline-Textfeld und Wächter-Reiter bekommen jede Taste | Tastendruck ändert den Versatz nicht |
| K5 | Die Klemmung gilt | weit über die Enden hinaus: mindestens eine Zeile sichtbar |
| K6 | Ohne Bild tun die Tasten nichts | Versatz und Maßstab unverändert |

## L. F1 öffnet das Handbuch — Quelltext-Wächter (pytest) *(gebaut — A3)*
| # | Prüfung | Beleg |
| --- | --- | --- |
| L1 | `F1` ruft den Handbuch-Öffner, nicht den Info-Dialog | der `VK_F1`-Zweig endet im Handbuch-Aufruf |
| L2 | Der Info-Dialog bleibt an seinen Wegen | Marke, `ID_BTN_ABOUT` und Systemmenü rufen weiter den Info-Dialog |
| L3 | Der Menüeintrag, die Hilfe-Tabelle und das CHANGELOG nennen `F1` | X3 |
| L4 | Fehlt die Handbuchdatei, kommt die bestehende Meldung — kein Browser-Fenster | Quelltext-Wächter: `F1` endet im Handbuch-Öffner, der die Datei vor dem Aufruf prüft (heute `OpenHelpHtml`) |

## M. Sprache der Oberfläche — `tests/test_ui_string_catalog.py` *(Katalog-Wächter laufen: M1 bis M4 und M6; M5, M7 und M8 warten auf den Sprachschalter A7c)*
| # | Prüfung | Beleg |
| --- | --- | --- |
| M1 | Jede sichtbare Zeichenkette kommt aus dem Katalog | Zahl der literalen breiten Zeichenketten **je überwachter Datei** gegen eine festgelegte Baseline. Überwacht: jede `.cpp`- und `.h`-Datei unter `src/native/` außer Selbsttests und Renderern (`*_selftest.*`, `win32_proofs.h`, `win32_tray_proof.h`), der CLI-Hilfe (`win32_cli_devtools.h`) und dem Katalog selbst (`ui_strings.*`). Dateiliste und Zahlen liegen im Test; eine fehlende Datei der Liste ist ein Fehler. Die Zahlen dürfen nur sinken; mit A7c stehen die Bereiche von Block M bei 0 |
| M2 | Vollständig: jede Zeichenkette hat Deutsch und Englisch | ab dem Sprachschalter: fehlende Übersetzung = Testfehler; davor ist die Zahl der Einträge ohne Englisch eine Ratchet-Zahl, die nur sinkt |
| M3 | Format-Platzhalter sind je Zeichenkette gleich | Anzahl und Reihenfolge der Platzhalter verglichen |
| M4 | Erkennungs-Wortlisten sind nicht im Katalog | kein Eintrag des Katalogs ist Teil einer Wortliste |
| M5 | `lang=` wird gelesen; fehlt die Zeile in einer vorhandenen Datei: Deutsch; keine Datei: Anzeigesprache | *(noch nicht gebaut — wartet auf den Sprachschalter, A7c)* die Vorgabe ist eine reine Rechnung aus „Steht `lang=` in der Datei?“, „Gibt es eine Datei?“ und der Anzeigesprache; der Test füttert beide Sprachen (`de…` und eine andere), unabhängig vom Knoten: Datei mit `lang=en` → Englisch in beiden Fällen; Datei ohne `lang=` → Deutsch in beiden Fällen; keine Datei → Deutsch bzw. Englisch. **Roundtrip:** nach jedem Speichern steht die geltende Sprache in der Datei, auch die aus der Anzeigesprache gefolgerte |
| M6 | Keine Sprachdatei von der Platte | Quelltext-Wächter: der Katalog hat keinen Leseaufruf |
| M7 | Zahlen folgen der Sprache, Einheiten nicht | *(noch nicht gebaut — wartet auf den Sprachschalter, A7c)* Formatfunktion: `0,99` (de) / `0.99` (en); `256 MiB` und `44 px` in beiden Sprachen gleich |
| M8 | Die Antwort des Installers wird `lang=` — in der Datei, die das Programm zuerst liest | *(noch nicht gebaut — wartet auf den Sprachschalter, A7c)* der Test wählt je einmal Deutsch und Englisch, unabhängig vom Knoten: nach der Antwort enthält `privateshot_ui.cfg` im Zielordner die Zeile mit der Wahl, und das Programm liest sie über denselben Pfad; `lang=de` und Wahl „English“: `lang=en`; `lang=de` und unveränderte Vorgabe: bleibt `lang=de` |

## N. Betriebsgrenzen der Sitzung — Quelltext-Wächter und Hand-Tests *(gebaut — A8; N4 wartet auf Block H; N10 kam mit der Abnahme der Welle; N11 ist deren offene Grenze)*
| # | Prüfung | Beleg |
| --- | --- | --- |
| N1 | Ein Start mit erhöhten Rechten endet mit Meldung (Exit-Code 3), ehe ein Fenster oder eine Aufnahme entsteht; der Standardstart läuft | Quelltext-Wächter: die Rechteprüfung liegt im Startpfad vor der Fenstererzeugung. Hand-Test *offen*: Start „als Administrator“, Meldung, Ende; ebenso offen ein Konto mit stets erhöhtem Token (eingebauter Administrator, UAC aus) — es endet an derselben Sperre, an einem solchen Rechner nicht ausprobiert |
| N2 | Sperre, Abmeldung, RDP-Trennung und Standby beenden laufende Aufnahmen und nullen die Bildpuffer der Aufnahme — das Overlay wie `Esc`, die Scroll-Aufnahme ohne ihren Streifen | Quelltext-Wächter: `WTSRegisterSessionNotification` ist registriert, und Sperre/Abmeldung/Trennung wie `WM_POWERBROADCAST` rufen im Overlay denselben Abbruchpfad wie `Esc`, in der Scroll-Aufnahme `Cancel()`; die Nullung der abgedunkelten Bildschirmkopie ist im Selbsttest geprüft. Hand-Test *offen*: Sitzung sperren, Standby. Das Trennen einer Konsole ohne Sperrung beendet die Aufnahme nicht (Grenze der Wand) |
| N3 | Anzeige-Wechsel bricht Overlay und Scroll-Aufnahme ab; im Editor wird die Ansicht geklemmt | Quelltext-Wächter: `WM_DISPLAYCHANGE` und `WM_DPICHANGED` rufen im Overlay den Abbruchpfad, im Editor dieselbe Klemmrechnung wie D10. Hand-Test *offen*: Monitor an/ab und DPI-Wechsel |
| N4 | Die letzte Region folgt nach einem Anzeige-Wechsel derselben Klemm-Regel wie H4 | *(noch nicht gebaut — die Rechenfunktion entsteht mit Block H)* dieselbe Rechenfunktion wie H4, kein zweiter Pfad (Quelltext-Wächter) |
| N5 | Eine zweite Instanz (dieselbe Windows-Sitzung) zeigt eine Meldung und endet (Exit-Code 4) | Quelltext-Wächter: benannter Mutex im Startpfad, vor Hotkey-Registrierung und Einstellungslesen; der Selbsttest `--test-session-limits` misst die Mutex-Mechanik unter einem Namen ihrer eigenen. Hand-Test *offen*: zweiter Start |
| N6 | Beschädigte Werte der Einstellungsdatei: Ein Wert außerhalb seiner Grenze kostet sein Feld die Vorgabe, ein unlesbarer beendet das Lesen (dieses Feld und alle folgenden: Vorgabe); das Schreiben ist atomar | Selbsttest `--test-settings`: Müll an erster Stelle → alle Felder Vorgabe; ein Wert außerhalb der Grenze → nur sein Feld Vorgabe, die anderen werden genommen; Speichern über die Datei daneben → alte Datei ganz oder neue ganz, nie halb. Quelltext-Wächter `tests/test_settings_file.py`: ein Wert außerhalb der Grenze lässt sein Feld allein, Schreiben über `ReplaceFileW`, kein direktes `trunc` |
| N7 | Die Diagnose-Pipe weist fremde Benutzer und ferne Verbindungen ab; Antworten ohne OCR-Text, Bilder oder Pfade | bestehender Selbsttest (SID-DACL, `PIPE_REJECT_REMOTE_CLIENTS`, DPAPI-Token) läuft unverändert grün; neue Zeile: jede Antwort des Laufs wird an der Regel gemessen (der Text, den das Testbild malt; die Ordner des Laufs; Feld-, Pfad- und Bildsignatur) und die Regel selbst an vierzehn Antworten bewiesen, die je eines davon tragen (ein Feld, erkannter Text, ein Laufwerk mit Backslash und mit Schrägstrich, eine Freigabe am Anfang eines Werts, als Element und mitten in einem Satz, eine Freigabe mit zwei Schrägstrichen — stehend und mit escapetem Schrägstrich, seit `d4816ac` —, ein Gerät, PNG, JPEG, WebP) und an zwei sauberen Antworten (der eigene Name der Pipe, eine Adresse des Netzes) — `[PASS] DiagPipe self-test passed (… answers carry no text, picture or path, the rule proven on answers that carry each …)`; Quelltext-Wächter `tests/test_diag_pipe_answers.py`: die Schlüssel einer Antwort stehen auf einer Liste, der Server hält jede Antwort vor dem Schreiben dagegen |
| N8 | Ein fremdes oder verändertes Lernpaket wird abgelehnt, ohne zu schreiben | Selbsttest `--test-knowledge-pack`, Teil `win32_knowledge_pack_reject.h`, auf dem Weg des Dialogs und des Schalters (`MergeKnowledgePackFile`): eine Kontrolle beweist zuerst, dass dieser Weg ein gültiges Paket übernimmt und schreibt; dann zehn Pakete — Schlüssel und Hashes einer anderen Installation, fremder Formatname, Gewicht außerhalb der Grenzen, Regel mit rohen Ziffern am Stück (ab vier verweigert der Validator), Weg zu einer Freigabe hinter zwei Schrägstrichen (stehend und mit escapetem Schrägstrich), Worte hinter dem Paket, leere Datei, fehlende Datei — jedes: abgelehnt mit Grund, Lerndatei vor = nach (Bytes), jede Zahl des Lernens vor = nach; als zehntes ein Paket, das besteht, während das Speichern scheitert (seit `6d4c294` härter gestellt: unter einem sandboxed `%APPDATA%` liegt ein Profil eines Benutzers als Wächterinhalt, und `PRIVATESHOT_HEURISTICS_PATH` nennt einen Ordner — das neue Profil entsteht daneben und kann nicht an seine Stelle treten): abgelehnt mit „nichts geändert", Lerndatei vor = nach, jede Zahl vor = nach, die Zahl des Urteils unbewegt, das Profil des Benutzers wird Byte für Byte zurückgelesen, und dasselbe Paket wird danach übernommen; die Grenze, gemessen: ein innerhalb der Grenzen geändertes Paket wird übernommen (das Paket hat keine Prüfsumme, keinen Ursprung); ein Profil von anderswo: seine gebundenen Hashes fallen beim Start, seine Commits bleiben, sein Schlüssel steht nicht in der Datei, die der nächste Lernschritt schreibt (der Schritt wird herbeigeführt, die gespeicherte Datei gelesen). Zeilen `knowledge pack: 10 packs refused on the import way, the profile as it was after each (block N8)` und `[PASS] Zero-PII Knowledge Pack & 24D EMA-RMSProp verified (… refused packs leave the profile as it was (N8))`. Quelltext-Wächter `tests/test_knowledge_pack_reject.py`: der Validator steht vor dem Zusammenführen und vor dem Speichern, der Export schreibt kein gebundenes Feld, der Selbsttest liest nach jedem Versuch die Lerndatei zurück und vergleicht jedes Feld der Zahlen (die Liste kommt aus dem Header) — siebzehn Mutationen je mindestens einen Wächter rot. Die Grenze der ersten Messung — ein gültiges Paket, dessen Speichern scheitert, war im Speicher übernommen, während der Dialog eine Ablehnung meldete — ist mit dem zehnten Paket geschlossen |
| N9 | Der Wächter verarbeitet die eigene Ausgabe nicht erneut, und eine Datei geht nicht zweimal durch einen Scan | Selbsttest `--test-file-guard`: (a) am echten Beobachter — ein Bild mit Fundstellen unter dem Ausgabenamen `live_eingang_geschwaerzt.png` erscheint nicht in der Liste; (b) die Datei des Live-Funds wird mit denselben Bytes neu geschrieben: in der gemessenen Wartezeit (mindestens 3 s, sonst doppelt so lang wie der Live-Fund brauchte) kommt keine Meldung eines zweiten Scans — jede Meldung ab dem Schreibbeginn gezählt; (c) derselbe Pfad mit anderen Bytes kommt wieder durch den Scanner; (d) nach einem anderen Schutzprofil kommt die unveränderte Datei erneut durch den Scanner; (e) nach einem Lernschritt der Engine (acht Token, drei eigene Boxen, geschrieben nur in das Profil des Tests) kommt sie ebenfalls erneut durch den Scanner; dazu die Leak-Prüfung der Kopien, die durch die Namensregel sonst entfiele: die geschwärzten Kopien, unter klarem Namen in einen eigenen Ordner gelegt, ergeben beim Ordner-Scan keinen Fund. Zeilen `[PASS] N9 copies: …`, `[PASS] N9 own output: …`, `[PASS] N9 second scan: …`, `[PASS] N9 changed file: …`, `[PASS] N9 new judgement: …`, `[PASS] N9 learning step: …`. Quelltext-Wächter `tests/test_guard_own_output.py`: die Namensregel läuft lokal in 13 Fällen (die drei Schreibformen, ähnliche Namen, die keine sind), die Tür steht in `ScanSingleFileInternal` vor jeder Dateiart, das Gedächtnis gehört allein dem Live-Worker, hat eine Grenze und wird bei neuem Urteil geleert, der Selbsttest liest „nichts kam“ erst nach gemessener Zeit — achtzehn Mutationen je mindestens einen Wächter rot (neun der ersten Fassung, neun der Gegenlesung; zwei davon zählen auf den lokalen Bau der Namensregel, der auf Windows dem Selbsttest der gebauten Datei weicht) |
| N10 | Zwei Schließungen aus der Abnahme der Welle (Stufe 4, 2026-12-30). (a) Ein Profil, das die Variable `PRIVATESHOT_HEURISTICS_PATH` nennt, wird nicht an das Profil des Benutzers weitergegeben: Scheitert das Speichern dort, ist es nicht gespeichert — kein Rückfall auf `%APPDATA%`; der Rückfall gilt nur für das Profil, das das Programm selbst gewählt hat. (b) Ein Lernpaket mit einem Weg zu einer Freigabe — zwei Rückstriche oder zwei Schrägstriche, stehend oder mit escapetem Schrägstrich — wird abgelehnt | Selbsttest `--test-knowledge-pack`, der zehnte Fall von N8: Das Profil eines Benutzers unter sandboxed `%APPDATA%` wird nach dem fehlgeschlagenen Import Byte für Byte zurückgelesen (`a profile the variable named is not given way: … as it was`). Quelltext-Wächter: `tests/test_heuristics_profile.py` — das Tor steht einmal, nach dem Versuch am benannten Ort und vor dem Lesen von `%APPDATA%`; der Name der Variable ist eine Konstante und `inline` (ohne das hält der Windows-Bau an, C2864); `tests/test_pack_path_rules.py` und `tests/test_knowledge_pack_reject.py` — der Validator verweigert beide Schrägstrich-Formen, dasselbe im Spiegel des Seed-Skripts; `tests/test_diag_pipe_answers.py` — die Pipe-Regel mit beiden Formen, eine Adresse des Netzes bleibt sauber. Vier Wegnahmen am 2026-12-30 gemessen: das Tor, die Suche im Validator, das `inline`, die Regel der Pipe — je genau ein Wächter rot. Grenze, bewusst: Eine Adresse des Netzes mit zwei Schrägstrichen im eigenen Pfad (`https://host/a//b`) verweigert die Pipe ebenfalls — in die sichere Richtung, die Antwort kommt nicht heraus |
| N11 | Ein portables Programm — das Profil liegt neben der EXE — lernt auf einem Medium, das nach dem Start keine Dateien mehr annimmt (Schreibschutz geschaltet, eine Freigabe nur noch lesbar): Nach dem Neustart kommt das Gelernte zurück | *Noch nicht gefahren — die offene Grenze der Abnahme der Welle (Stufe 4, 2026-12-30, Grenze 10); ob das neuere Profil gewinnt oder ein Verweis auf den Rückfall führt, ändert, welches Profil gelesen wird, und ist Entscheidung des Eigentümers.* Am Quelltext gelesen (`docs/SPEC_WALL_SESSION.md`): Das Programm liest das Profil weiter von dort; ein Speichern fällt auf `%APPDATA%` zurück und meldet Erfolg, und beim nächsten Start steht wieder das alte Profil neben der EXE — das unter `%APPDATA%` Gespeicherte wird nicht gelesen, das Gelernte ist weg. Die Lücke steckt in der Regel darüber („liegt ein Profil dort, wird es gelesen"). Der Hand-Test, sobald gebaut: portables ZIP auf einen Stick mit Schreibschutzschalter, dort lernen, Schalter auf „sperren", neu starten |
| N12 | Ein Lernschritt, den das Lernprofil nicht nehmen konnte, wird dem Benutzer gesagt — auf jedem Weg, der lernt | *(gebaut — zweite Lesart der Abnahme, Stufe 4, 2026-12-30; am selben Tag um die fünf Wege der Schale ergänzt, die das Gesagte verworfen hatten, ehe der Benutzer es las.)* Quelltext-Wächter `tests/test_learn_warning.py` (achtzehn Prüfungen): der Lernschritt sagt, ob das Profil ihn genommen hat (`bool* profile_written`); die fünf Lernwege — „Speichern unter", „Ersetzen", „Schnellspeichern", die Scroll-Aufnahme, die geöffnete Datei — tragen die Warnung; kein Aufruf von `CommitPendingLearning(` und `CommitActiveScreenLearning(` in `src/native/*.h` verwirft das Banner oder überschreibt es, ehe er zurückkehrt: `CommitPendingLearning` gibt das Banner des Schritts zurück, und die fünf Wege, die danach ein anderes Bild zeigen — gegriffener Bereich, Monitor-Aufnahme, Demo, Fund des Wächters, Schließen eines Ablagefachs — nehmen es mit `ShowLearnStepBanner` auf den nächsten Bildschirm (`tests/test_learn_banner_flow.py`: die fünf Wege in der gelesenen Reihenfolge; die Übergabe selbst am gebauten Programm, `tests/native/learn_banner_check_main.cpp`, zehn Fälle); der Katalog trägt die drei Texte in deutscher und englischer Sprache. Vierzehn Wegnahmen am Quelltext machen je mindestens einen Wächter rot. Belegt ist der Weg am Quelltext und an den Wegnahmen, nicht an einem Lauf der Schale: die Selbsttests der Schale haben keinen Schreiberfehler am Profil gestellt. Grenze, offen: Der Tiefenscan mit eigenem Modell (`ApplyDeepScanReport`) kommt asynchron und leert das Banner, wenn er während eines Lernschritts eintrifft — nicht Teil dieser fünf Wege. Dritte Ergänzung (Stufe 4 der Welle-2-Abnahme, 2026-12-30): Der Tiefenscan schreibt das Banner nicht mehr — er leerte es, wenn er während eines Lernschritts eintrifft, und überschrieb mit „verworfen" das Banner des Bilds, das danach kam. Er besitzt seine Anzeige, solange er läuft, und einen Hinweis, wenn ein Scan verworfen wird, den der Benutzer gestartet hat (`tests/test_deepscan_banner.py`, neun Prüfungen: zwei Wächter am Scan, der Katalog, fünf Wegnahmen, die gebaute Endbehandlung aus der Funktion der Schale selbst — `tests/native/deepscan_done_check_main.cpp`, sieben Fälle); gegen den Quelltext von `9e2aca9` sind die zwei Wächter am Scan rot. Offen bleibt, was kein Benutzerweg ist: Der Hintergrundtest und der Selbsttest des Wächters melden einen Lernschritt, der im Arbeitsspeicher blieb, stumm (Grenze 15) |
---

## P. Dateien mit mehreren Bildern — `--test-file-guard` *(Kern der Scheibe A9a gebaut und gelaufen; Liste, Zusammenfassung, Ansicht und Hinweiszeilen offen — A9b bis A9d)*

Block P der Wächter-Wand (`docs/SPEC_WALL_GUARD.md`, Issue #65). Zwei Zahlen in einer Zeile
heißen: Bilder insgesamt / davon ungeprüft. Der Selbsttest baut jede Datei selbst — nichts davon
liegt im Baum. Die Quelltext-Wächter lesen am Knoten ohne Windows; die Beweisbilder entstehen im
Windows-Job. Ein `[SKIP]` mit Grund ist kein Beleg: die Zeile muss am Windows-Knoten ohne
`[SKIP]` stehen, bevor eine Scheibe von A9 ausgeliefert wird.

**Stand der Umsetzung (2027-01-01):** `build/PrivateShot.exe --test-file-guard` meldet 56 ×
`[PASS] P`, 0 × `[FAIL]` — 30 Prüfungen des Zählers (`src/native/image_decode_count.*`,
`file_guard_multipicture_selftest_count.cpp`) und 26 des Wächters an drei gebauten Dateien
(`file_guard_multipicture_selftest.cpp`). *Gebaut und gemessen* sind die Zählung (P1, P2, P3,
P21, P22), das Lesen der Kette statt ihrer Suche (P4), die Weigerung des Schritts, der schreibt
(P9, P10 im Schritt, P11 nur die Zählung, P13, P20, P23 als „weiter erlaubt"), der Katalog (P14).
*Offen* sind P5 bis P8, P12, P16 bis P19 und P24 — und P15 die Messung. Je Zeile steht es in der
Tabelle; gemessen und begründet in `docs/STAGE4_WAVE24_CROSS_AUDIT.md`.

| # | Prüfung | Beleg im Selbsttest |
| --- | --- | --- |
| P1 | Eine GIF mit drei Bildern ist teilgeprüft; das Urteil ist nie „sauber“ | *Zählung gebaut und gemessen* (eigen 3, GDI+ 1, WIC 3 → 3; ohne Schlusszeichen → nicht bestimmbar); Urteil und Klammer in der Liste offen — A9b. GIF mit drei selbst gebauten Bildern: 3 / 2, Vollständigkeit nein. Drei Zahlen in der Zeile: der eigene Lauf über die Blockfolge sagt 3 — auf jedem Knoten, auch ohne Decoder; GDI+ und WIC stehen je für sich mit ihrer Zahl; ein Stummel, der beiden Lesern 2 sagt, ändert die 3 nicht, denn die größte gilt. Eine GIF ohne Schlusszeichen: der eigene Lauf gibt keine Zahl — „nicht bestimmbar“, kein „sauber“, auch wenn ein Leser das erste Bild zeigt |
| P2 | Ein TIFF mit zwei Seiten ebenso; GIF und TIFF mit genau einem Bild bleiben gewöhnliche Dateien | *Zählung gebaut und gemessen* (2/2/2; eine Seite bleibt 1); ein Foto-Scan-TIFF mit Vorschaubild ist nicht gemessen — keine solche Datei am Knoten; das Urteil offen — A9b. zwei Seiten: 2 / 1; zwei Dateien mit je einem Bild: keine ungeprüften Teile, keine Hinweiszeile. Der eigene Lauf über die Kette der Verzeichnisse sagt bei der zweiseitigen Datei 2 auf jedem Knoten; ein TIFF mit gebrochenem Verweis: keine Zahl — „nicht bestimmbar“. Ein TIFF aus einem echten Foto-Scan mit Vorschaubild in den Metadaten: die drei gemessenen Zahlen (eigener Lauf, GDI+, WIC) stehen im Protokoll der Umsetzung — die größte gilt (1: gewöhnlich; 2: teilgeprüft); nie „1 und ungeprüft“ |
| P3 | PNG mit Bildfolge und WebP mit Bewegung: die Zahl kommt aus der Blockfolge, ohne Decoder | *Zählung gebaut und gemessen* (die drei PNG-Fälle und WebP 3); der Farbtest und das Urteil offen. PNG mit Bildfolge-Block (Zahl 3) und drei Bildsteuerungsblöcken, der erste vor dem ersten Bilddaten-Block: 3 / 2; Bildfolge-Block (Zahl 2) vor dem ersten Bilddaten-Block, zwei Bildsteuerungsblöcke dahinter: 3 / 2 — das Vorbild ist ein eigenes Bild; zwei Bildsteuerungsblöcke ohne Bildfolge-Block: gezählt; WebP mit Bewegungs- und drei Bildblöcken: der Zähler sagt 3 auf jedem Knoten; das Urteil 3 / 2 nur, wo ein WebP-Decoder ist (sonst „Nicht lesbar“, Grund Decoder — `[SKIP]` mit Grund für den Urteils-Teil); ein animiertes WebP mit magentafarbener Zeichenfläche und rotem ersten Bildblock: das geprüfte Bild ist rot — gemessen am Windows-Knoten (`[SKIP]` mit Grund sonst). Ist es magenta, steht die Messung im Protokoll und in den Grenzen der Wand; „sauber“ ist eine animierte WebP nie |
| P4 | Die Blockfolge wird gelesen, nicht gesucht: ein PNG, dessen Bilddaten die Zeichenfolge eines Blocks zufällig enthalten, ist eine gewöhnliche Datei | *gebaut und gepinnt* — `[PASS] P pictures png: block letters inside the picture data count nothing`; „kein Hinweis" ist A9b. PNG ohne Bildfolge, dessen Bilddaten-Block die Zeichenfolge `fcTL` enthält: 1 Bild, kein Hinweis |
| P5 | Das erste Bild bleibt geprüft | *offen — A9b, A9c.* Fund nur im ersten Bild → Boxen und „(1 Bild geprüft, 2 nicht geprüft ⚠)“; Fund nur im zweiten Bild → keine Box, der Eintrag mit „Nicht geprüft“ |
| P6 | Ist das erste Bild sauber, steht die Datei gleichwohl in der Liste — ohne Boxen, mit „Nicht geprüft“ | *offen — A9b.* aus der Liste gelesen: Eintrag vorhanden, 0 Boxen, Kennzeichnung und Klammer. Beweisbild `privateshot_guard_unverified_entry.png`: Karte ohne Rahmen, mit Klammer und Hinweiszeile — dekodiert, auf Maß und zwei Messpunkte geprüft; den Text liest das Auge |
| P7 | Die Zusammenfassung des Ordner-Scans trennt „Treffer“, „nicht vollständig geprüft“, „nicht lesbar“, „ohne Urteil“ und „ignoriert“ — die ersten drei je gewählter Ansicht —; ihre Zahlen lassen sich nachrechnen | *offen — A9b.* Ordner mit elf Dateien: drei sauberen gewöhnlichen, einem Fund, einer Datei mit Fund im ersten Bild und zwei weiteren, zwei teilgeprüften ohne Fund, einer nicht lesbaren, einem Bild unter 2 KB und zwei Dateien mit anderer Endung — dazu die eigene Ausgabe `alt_geschwaerzt.png` und im Unterordner eine saubere Datei. Ansicht „Alle“: „Geprüft: 8 Dateien • Treffer: 2 • Nicht vollständig geprüft: 3 • Nicht lesbar: 1 • Ohne Urteil: 3 • Ignoriert: 0“ — 8 + 1 + 3 + 0 = 12 angetroffene Dateien, die eigene Ausgabe in keiner Zahl. Die gemischte Datei ignorieren: sofort „Treffer: 1 • Nicht vollständig geprüft: 2 • Ohne Urteil: 3 • Ignoriert: 0“, „Geprüft“ noch 8; nach dem nächsten Ordner-Scan „Geprüft: 7 … • Ignoriert: 1“ — 7 + 1 + 3 + 1 = 12. Ein nach der Hälfte abgebrochener Scan: die Zahlen tragen den Zusatz „— Scan abgebrochen“ bis zum nächsten Scan |
| P8 | Dieselbe Regel für Dateien an der Prüfgrenze: eine PDF mit 51 Seiten ohne Fund und eine Mail mit ungeprüftem Anhang ohne Fund stehen in der Liste | *offen — A9b.* beide Einträge mit Klammer „(50 Seiten geprüft, 1 nicht geprüft ⚠)“ beziehungsweise der bestehenden Anhangs-Zeile und der Klammer „(… nicht geprüft ⚠)“; in „Nicht vollständig geprüft“ stehen beide; die Kopie der PDF bleibt erlaubt |
| P9 | „Original ersetzen“ wird verweigert, auch wenn es eingeschaltet ist — aus der Liste wie aus dem Editor, und auch über einen Wechsel der Datei zwischen Scan und Ersetzen; Zahl und Abdruck kommen aus einem Lesen | *gebaut und gemessen* für den Kopie- und den Ersetzen-Modus, auch über den Weg des Editors: Ordnerinhalt vor = nach, der Grund aus dem Katalog. Der Zeitstempel ist nicht verglichen; der Tausch zwischen Scan und Ersetzen ist am Quelltext gepinnt (ein Lesen unter dem Schreibschutz), nicht gefahren. Ersetzen eingeschaltet, der Weg aus der Liste gerufen: abgelehnt mit der Zahl; Original Bytes vor = nach, Zeitstempel vor = nach; keine neue Datei, auch keine vorläufige. Derselbe Aufruf aus dem Editor („Bearbeiten“, dann „Ersetzen“): dasselbe. Die Datei durch eine mit drei Bildern gleicher Größe ersetzt: erneut abgelehnt, Bytes vor = nach. Ein Fall, in dem die Prüfung gegen die Änderung nichts sieht (gleiche Größe, gleicher Schreibzeitpunkt, kein Abdruck vom Scan): die am Ziel gelesene Zahl verweigert. Eine Datei mit nicht bestimmbarer Zahl: abgelehnt mit dem Satz zur Zahl. Zahl und Abdruck des Zielstandes stammen aus dem einen Lesen unter dem Schreibschutz — der Quelltext-Wächter zeigt es: im Schritt, der schreibt, steht genau ein lesender Aufruf vor der Weigerung, und der Zähler liest denselben Puffer |
| P10 | „Sofort schwärzen & Kopie erstellen“ schreibt nichts | *im Schritt gebaut* — Ordnerinhalt vor = nach, der Grund nennt die Zahl; der Knopf ist nicht ausgegraut, kein Beweisbild — A9c. Ordnerinhalt vor = nach; der Grund nennt die Zahl. Beweisbild `privateshot_guard_multipicture_button.png`: ausgegrauter Knopf mit Grundzeile |
| P11 | Mail mit Bild-Anhängen | *teilweise* — die Zählung je Bildanhang und die Marke „unvollständig" sind am Quelltext gepinnt; die Hinweiszeile je Anhang, der Lauf von „Original löschen" und Fall (c) sind offen. (a) ein Anhang mit drei Bildern: 2 ungeprüft; „Original löschen“ verweigert; die Kopie hat eine Seite mit dem ersten Bild; Hinweiszeile „Anhang ‚Name‘: 1 von 3 Bildern in der Kopie“. (b) zwei Bildanhänge (einer mit drei Bildern) und ein ZIP: 3 ungeprüft, je Anhang eine Zeile. (c) eine Mail mit eingebettetem Bild (Content-ID): das Bild steht in der Zählung — geprüft oder ungeprüft; in keiner von beiden ist rot. Welche von beiden heute gilt, misst der erste Lauf, und das Protokoll schreibt es fest |
| P12 | Live-Beobachtung und Ignorieren an einer teilgeprüften Datei, deren erstes Bild sauber ist | *offen — A9b.* (a) neu im Ordner: ein Eintrag, eine Meldung „Nicht vollständig geprüft: ‚Name‘“; (b) dieselben Bytes neu geschrieben: der Eintrag bleibt, keine zweite Meldung; (c) andere Bytes: der Eintrag wird ersetzt, die Meldung kommt erneut; (d) nach einem anderen Schutzprofil kommt die Datei erneut durch den Scanner, wie N9 d; (e) die Datei war ignoriert und wird mit denselben Bytes neu geschrieben: das Ignorieren endet, der Eintrag kehrt zurück |
| P13 | Die Nullung bleibt — auch für den Zähler | *gebaut* — der Zähler liest den Puffer des Wächters mit (Quelltext-Wächter: kein zweites Lesen, kein eigener Puffer im Schritt); der eigene Puffer des Speichern-Dialogs wird auf dem einen Ausweg genullt. Rücklesung: rohe Bytes und dekodiertes Bild sind nach dem Lesen nur `0x00` — der Zähler liest die rohen Bytes mit, ein eigener Puffer des Zählers entsteht nicht; die bestehenden Rücklesungen laufen unverändert grün |
| P14 | Jede neue Zeichenkette kommt aus dem Katalog; jede neue Datei steht auf der überwachten Liste | *gebaut* — die drei neuen Dateien stehen auf der Liste. `tests/test_ui_string_catalog.py`: die Ratchet-Zahlen von `file_guard_engine.cpp` und `file_guard_ui.cpp` steigen nicht; jede Datei, die A9 anlegt oder aus ihnen teilt, steht mit ihrer Zahl auf der Liste — eine fehlende ist ein Fehler |
| P15 | Messung: was die Leser von Windows für eine JPEG-Datei mit zwei Bildern melden | *offen* — eine JPEG zählt nach Signatur 1; der Wächter behandelt eine solche Datei wie ein Bild. Zeile mit beiden Zahlen; Ergebnis ins Protokoll der Umsetzung. Meldet ein Leser mehr als eins, tritt JPEG im nächsten Release zählend in die Tabelle der Wand; bis dahin gilt die Grenze als benannt |
| P16 | Nicht lesbare Dateien stehen in der Liste — mit Grund, in jeder Ansicht, in der Zählung | *offen — A9b.* sieben Fälle: ein beschädigtes PNG, eine Datei, die der Selbsttest so sperrt, wie ein anderes Programm sie hält (Grund „von einem anderen Programm gesperrt oder nicht verfügbar“), eine leere PDF (0 Bytes, Grund „Datei ist leer“ — heute nimmt die Aufzählung weder sie noch ein Bild über 80 MB an: das ändert diese Zeile), ein geschütztes PDF, ein WebP ohne Decoder (`[SKIP]` mit Grund, wo der Knoten einen hat), ein Bild über 80 MB, eine Datei, deren Prüfung des ersten Bildes abgebrochen wird: je ein Eintrag „Nicht lesbar“ mit seinem Grund, 0 geprüfte Seiten, in allen vier Ansichten; „Nicht lesbar: 7“, keine davon in „Geprüft“; keine Aktion außer „Ignorieren“ schreibt und „Löschen“ ist nicht erreichbar; wird die Datei lesbar neu geschrieben, tritt ihr neues Urteil an die Stelle — wird sie es ohne Neuschreiben, gilt P24. Beweisbild `privateshot_guard_unreadable_entry.png` |
| P17 | Die Lärmregeln gelten weiter — bei mehreren Bildern nicht die über die Maße | *Lärmregeln unverändert; die Einträge für mehrere Bilder offen — A9b.* drei gewöhnliche Dateien (unter 2 KB; 119 × 49 px; 128 × 128 px): kein Eintrag, wie bisher, jede gezählt in „Ohne Urteil“; ein Streifen von 119 × 800 px: ebenfalls kein Eintrag (die Regel lautet „oder“); ein TIFF mit zwei Seiten, dessen erstes 100 × 70 px misst, und eines, dessen erstes 128 × 128 px misst: je ein Eintrag „Nicht geprüft“, 2 / 1; eine GIF mit drei Bildern unter 2 KB: kein Eintrag, gezählt in „Ohne Urteil“ |
| P18 | Die vierte Ansicht „Nicht geprüft“ | *offen — A9c.* zeigt genau die Einträge ohne vollständige Prüfung (mit und ohne Fund) und die nicht lesbaren; in „Alle“ stehen dieselben Einträge; in „DSGVO-Kontext“ steht jeder von ihnen ebenfalls, ein Eintrag ohne Fund dort ohne Boxen; „Ignorieren“ in der vierten Ansicht fasst genau sie zusammen — die ganze Datei, auch ihre ungeprüften Teile; in „DSGVO-Kontext“ und „Harte Daten“ fasst „Ignorieren“ keinen Eintrag ohne Fund zusammen; die Diagnose-Pipe meldet die Ansicht mit neuem Namen und neuer Nummer und die Zahlen `files_unverified`, `files_unreadable`, `files_unjudged`, `files_ignored`; die drei bisherigen Namen behalten ihre Bedeutung. Die Rückfrage des gesammelten Ignorierens in der vierten Ansicht nennt die Zahl der Einträge, derer mit Fund im ersten Bild und der nicht lesbaren — und sagt nicht „als unbedenklich“, denn geprüft wurde nichts; „Nein“ ist voreingestellt und ändert nichts; die drei anderen Ansichten behalten ihre heutige Rückfrage („… als unbedenklich ignorieren?“, „Nein“ voreingestellt) und tragen einen mittleren Satz, sobald einer ihrer gebündelten Einträge ungeprüfte Teile hat: „Davon %d mit Bildern oder Teilen, die nie geprüft wurden — sie bleiben ungeprüft; die Dateien stehen danach in keiner Liste mehr, die Zahl ‚Ignoriert‘ führt sie weiter.“ — ohne solchen Eintrag steht der Satz nicht; beide Fälle am Wortlaut gemessen |
| P19 | Der Editor sagt, dass die Datei mehr hat | *offen — die Hinweiszeile ist nicht gebaut.* „Bearbeiten“ an einem Eintrag mit drei Bildern, ebenso Öffnen und Ablegen einer GIF mit drei Bildern: Bannerzeile „Datei mit 3 Bildern — geöffnet ist das erste. …“; der Rat, das Original zu ersetzen, steht dann nicht mehr darüber. Beweisbild `privateshot_editor_multipicture_hint.png` |
| P20 | Kein Speichern über eine vorhandene Datei mit mehreren Bildern | *gebaut und gepinnt* — Quelltext-Wächter und Katalog: verweigert bei mehreren Bildern, bei nicht bestimmbarer Zahl und bei einem Ziel, das sich nicht zählen lässt; ein neuer Name wird geschrieben. Der Dialog selbst ist nicht automatisiert gefahren. Speichern-Dialog auf den Pfad der Datei mit drei Bildern: verweigert mit der Zahl; Bytes vor = nach; keine vorläufige Datei. Dasselbe Ziel mit nicht bestimmbarer Zahl. Speichern unter einem neuen Namen: die Datei entsteht, mit einem Bild |
| P21 | Der Zähler an kaputten Dateien und an Zahlen, die keiner glaubt | *gebaut und gemessen* — 30 Prüfungen; 96 Rauschdateien in 7 bis 19 ms, ein 8-MB-Blocksturm in 165 bis 205 ms; der eigene Lauf hat seinen Test am Linux-Knoten (`test_count_selftest_built_here`). abgebrochene GIF, PNG und WebP; Längenfeld über das Dateiende; erklärte Zahl 0, 1 und 4 294 967 295 bei zwei Bildsteuerungsblöcken; leere Datei: das Ergebnis ist eine Zahl oder „unbekannt“ — kein Absturz, kein Hängen, kein Lauf über 2 s je Datei; U ist nie negativ; drei Zahlen mit verschiedenen Werten (der eigene Lauf und zwei Stummel der Leser): die größte gilt; eine GIF ohne Schlusszeichen und ein TIFF mit gebrochenem Verweis: der eigene Lauf gibt keine Zahl — „nicht bestimmbar“, auch wenn ein Leser das erste Bild dekodiert; ein GIF mit drei Bildern, an das Müll gehängt ist, zählt weiter 3. Der eigene Lauf für GIF und TIFF hat seinen eigenen Test am Linux-Knoten, an selbst gebauten Dateien |
| P22 | Der Zähler folgt dem Inhalt, nicht der Endung | *Zählung gebaut und gemessen* — eine GIF mit drei Bildern unter dem Namen `.png` zählt 3; die Endungsfälle der Liste sind offen (A9b). eine GIF mit drei Bildern unter den Namen `a.gif`, `A.GIF` und `a.png`: Grün ist je 3 / 2 oder, wo der Decoder das erste Bild wegen der falschen Endung nicht öffnet, ein Eintrag „Nicht lesbar“ mit Grund; Rot ist „sauber“ oder kein Eintrag |
| P23 | „Löschen“ aus dem Menü des Wächters bleibt an einer Datei mit mehreren Bildern erlaubt — als Entschluss des Nutzers, mit der Zahl in der Rückfrage; ein Schritt, der etwas als sauber zurückließe, bleibt es nicht | *Löschen bleibt erlaubt — unverändert; die Zahl in der Rückfrage ist offen (A9c).* Menü „In den Papierkorb verschieben“ an der Datei mit drei Bildern: die Rückfrage nennt „3 Bilder, 2 davon wurden nie geprüft“, Voreinstellung „Nein“. „Nein“: Bytes vor = nach, der Eintrag bleibt. „Ja“: die Datei liegt im Papierkorb, der Eintrag ist „Gelöscht“ — von jeder Ansicht fort, in keiner Zahl. Dasselbe für „Sicher überschreiben“. Die Nachfrage „Original jetzt in den Papierkorb“, die nach einer erstellten Kopie steht, erscheint an der Datei nie — es gibt keine Kopie; nach der Kopie einer PDF mit 51 Seiten und einer Mail mit ungeprüftem Anhang steht die Meldung „Kopie erstellt (unvollständig)“ mit allein „OK“ — ebenfalls ohne die Nachfrage. Der löschende Schritt hat außer dem Selbsttest genau zwei Aufrufer: das Menü und diese Nachfrage; der Wortlaut der Nachfrage steht in der Wand, „Nein“ ist voreingestellt. An einem nicht lesbaren Eintrag ist das Menü nicht erreichbar; „Ignorieren“ bleibt die einzige Aktion. Zeile `[PASS] P delete asks: …` mit Zahl und `written=0` |
| P24 | Eine nicht lesbare Datei, die ignoriert wurde, kommt zurück, sobald sie sich öffnen lässt — auch bei gleicher Größe und gleichem Schreibzeitpunkt | *offen — A9b.* der Selbsttest sperrt eine Datei so, wie ein anderes Programm sie hält (sie ist „nicht lesbar“), und ignoriert sie: kein Eintrag. Nächster Ordner-Scan bei gehaltener Sperre: „Ignoriert: 1“, weiterhin kein Eintrag, keine Meldung. Sperre frei, nächster Ordner-Scan — Größe und Schreibzeitpunkt unverändert: „Ignoriert: 0“, der Eintrag steht mit dem Urteil der nun lesbaren Datei. Von der Merkung steht in der Konfigurationsdatei nur der Hash, wie beim Ignorieren — die bestehende Rücklesung auf Klartext bleibt grün. Zeile `[PASS] P ignored unreadable: …` |

Quelltext-Wächter (`tests/test_guard_multipicture.py`) — geschlossen, damit ein dritter Weg
nicht unbemerkt bleibt. *Stand:* gepinnt sind die zwei Lesestellen des Zählers, das eine Lesen
unter dem Schreibschutz, das Tor des Speichern-Dialogs, der Katalog und die Bauliste; die
geschlossene Liste der löschenden und überschreibenden Wege, das Feld `written=` und der
Regel-Verweis der Wand folgen mit A9b und A9c:

- Die Zähl-Funktion wohnt neben den Bild-Lesern (`src/native/image_decode_count.*`). Jede
  Stelle, die ein fremdes Bild für ein Urteil dekodiert, steht als Liste im Test (heute zwei: der
  Bildzweig, der Bild-Anhang), und an jeder steht der Aufruf des Zählers — aus dem Puffer, aus dem
  das erste Bild dekodiert wird; ein zweites Lesen für die Zahl gibt es nicht. Eine Fundstelle
  außerhalb der Liste ist rot; findet die Liste nichts, ist das ebenfalls rot. Der eigene Lauf für
  GIF und TIFF steht in einer Datei, die ohne Windows baut, und hat seinen Test am Linux-Knoten.
- Der Schritt, der schreibt, ruft den Zähler beim eigenen Lesen; die Weigerung steht dort, vor
  jedem Schreiben, und genau ein lesender Aufruf steht vor ihr. Jeder Weg, der eine vorhandene
  Datei überschreiben oder löschen kann, steht als Liste im Test (vier: der Speichern-Dialog des
  Editors, das Ersetzen des Wächters — es ersetzt das Original oder löscht bei einer Mail das
  Original nach der PDF —, das Löschen aus dem Menü des Wächters, die Nachfrage nach einer
  erstellten Kopie) — an den ersten beiden steht die Weigerung, am dritten die Rückfrage mit der
  Zahl, am vierten der Ausstieg vor der Nachfrage an jeder Datei mit ungeprüften Teilen; der
  löschende Schritt hat außer dem Selbsttest genau zwei Aufrufer, ein dritter ist rot. Die
  Nicht-Mitglieder stehen als Erlaubnisliste im Test — die Schnellspeicherung (vorläufiger
  Name, `MoveFileW` ohne Ersetzen), das Löschen einer vorläufigen Datei nach einem
  fehlgeschlagenen Schreiben, das Ersetzen der eigenen Dateien des Programms (Einstellungsdatei,
  Lernprofil, Lernpaket), das Ziel einer Kopie (vergebener Name: ` (2)`, ` (3)` … —
  `FindFreeRedactedCopyPath`, nie über eine vorhandene Datei); eine Fundstelle außerhalb beider
  Listen ist rot.
- Die Liste nimmt jeden Eintrag mit ungeprüften Teilen oder mit Fehlerzustand und löscht nur
  einen ohne Fund und ohne ungeprüfte Teile; die Ansichten zeigen ihn.
- Der Zähler folgt der Signatur; im Bildzweig steht das feste `on_page(0, 1` nicht mehr; keine
  neue literale breite Zeichenkette in Engine und Wächter-Oberfläche.
- Jede `[PASS] P …`-Zeile, die ein Urteil oder ein Schreiben belegt, nennt Datei, Zahl und
  `written=` (0 oder 1); der Test liest es an den Zeichenketten des Selbsttests. Ein Feld, das
  fehlt, ist rot.
- Jede nummerierte Regel der Wand — die sechs harten wie die fünf übergreifenden — nennt in
  Klammern ihre Abnahmezeilen; der Test liest die Wand: eine Regel ohne Verweis ist rot, ein
  Verweis auf eine Zeile, die es nicht gibt, auch. Der Zusatz der Rückfrage in den drei anderen
  Ansichten steht nur über ungeprüften Einträgen — am Wortlaut der Zeichenketten gelesen.

Jede Wegnahme macht mindestens einen Wächter rot; die Zahl je Klausel steht im Protokoll der
Umsetzung. Zeilen des Selbsttests: `[PASS] P pictures: …`, `[PASS] P unverified listed: …`,
`[PASS] P replace refused: …`, `[PASS] P no copy: …`, `[PASS] P mail: …`, `[PASS] P limits listed: …`,
`[PASS] P unreadable listed: …`, `[PASS] P views: …`, `[PASS] P editor hint: …`,
`[PASS] P save refused: …`, `[PASS] P counter robust: …`, `[PASS] P delete asks: …`,
`[PASS] P ignored unreadable: …`.

Hand-Test *teilweise — vor einem Release mit Block P Pflicht*: der **Zähler** ist an sechzehn
Dateien aus einem anderen Werkzeug gemessen (Pillow: GIF, TIFF als RGB und als Fax, PNG mit
Bildfolge, WebP mit Bewegung, je drei und 51 Bilder, drei Dateien unter falschem Namen; die
Zahlen stehen in `docs/STAGE4_WAVE24_CROSS_AUDIT.md`). Offen ist der Lauf des **Wächters** selbst
an solchen Dateien — Eintrag, Zahl und „nichts geschrieben“ als Bild. Je Format eine Datei aus einem anderen
Werkzeug als der Selbsttest in den überwachten Ordner legen — ein Scan als mehrseitiges TIFF, ein
Foto-TIFF mit Vorschaubild, eine aus dem Netz geladene animierte GIF, ein PNG mit Bildfolge aus
einem Browser, ein animiertes WebP. Je Datei steht die erwartete Zahl vorher fest; nach dem Test
kommen Zahl, Eintrag und „nichts geschrieben“ als Bild in die Abnahme der Umsetzungswelle.

---

## Übergreifend

| # | Prüfung | Beleg |
| --- | --- | --- |
| X1 | Keine Netzwerk-DLL in der Importtabelle | `--inspect-resources` (bestehendes Gate) |
| X2 | Keine absoluten lokalen Pfade, keine privaten Adressen, keine KI-Artefakte | `python scripts/check_public_hygiene.py --history` |
| X3 | Hilfe, Wiki, CHANGELOG, README nennen die Wege, die gebaut sind — je Scheibe: nach A1 die Tasten der Blöcke G; nach A4 den zweiten Hotkey mit Vorgabe `Umschalt+Druck`, seinem „Aus“ und dem Weg, ihn zu ändern; nach A3 den `F1`-Eintrag; nach A5 die Tasten der Blöcke I (mit den Sprungtasten) und K; nach A6 die Grenzen des Vergleichsblick-Schutzes in Hilfe und Release-Text; nach A9 die Mehrbild-Grenze des Wächters (erstes Bild geprüft, die übrigen nicht; nicht vollständig geprüfte und nicht lesbare Dateien stehen in der Liste; die vierte Ansicht „Nicht geprüft“ mit ihrer Rückfrage beim Ignorieren — und dem Zusatz dieser Rückfrage in den drei anderen Ansichten, sobald ungeprüfte Teile darunter sind; die Zahl „Ignoriert“ in der Zusammenfassung; „Löschen“ aus dem Menü nennt die Zahl der Bilder) in Hilfe, Wiki-Sicherheitsseite, beiden READMEs und Release-Text | Lesen gegen die Liste der fertigen Scheiben: `PrivateShot_Hilfe.html` §1 + §6, `docs/wiki/Anleitung-Deutsch.md` §2, `docs/wiki/Architecture-and-Code-Map.md`, `docs/wiki/Security-and-GDPR-Verification.md`, `CHANGELOG.md` `[Unreleased]`, `README.md`, `README.de.md` |
| X4 | Build der Binärdatei auf einem Windows-Knoten | `python build_native.py` endet mit Exit-Code 0 |
| X5 | Release-Manifeste tragen die freigegebene Version und ihre Herkunft | `release_readiness.py`/`release_checks.py`: die winget- und Scoop-Manifeste im Baum nennen die freigegebene Version, die URL zeigt auf das Release, der SHA-256 entspricht `SHA256SUMS.txt`, `DocumentUrl` ist gesetzt und permanent; der Release-Text trägt die Warnung zu `v3.0.0`/`v3.1.0` (das Schließen des offenen winget-PR #500041 bleibt §8 Schritt 6, Eigentümer) |
