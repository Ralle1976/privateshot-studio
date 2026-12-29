# ACCEPTANCE_TESTS — Abnahme der Funktionswand

Die Blöcke A bis E, H und I gehören zu einem Block in `docs/SPEC_WALL.md`; G, J, K, L, M und N
zu einem Block in `docs/SPEC_WALL_SESSION.md`; Block F ist ein Messgerät ohne Wand-Block.
„Grün“ heißt: der genannte Selbsttest läuft auf einem Windows-Knoten mit Exit-Code 0, der
pytest-Wrapper ist grün, und der Screenshot-Beweis liegt vor. Was nicht grün ist, steht im
Wellenprotokoll unter „Grenzen“.

**Gebaut ist nur, was einen Lauf hat:** A bis G. Die Zeilen H bis M sind festgeschrieben und
noch nicht gebaut (`docs/wave-23-privateshot-studio.md`) — sie nennen den Selbsttest, den die
Umsetzungswelle liefert, und sind bis dahin kein Beleg.

Alle Selbsttests laufen gegen die ausgelieferte Binärdatei:

```powershell
.\build\PrivateShot.exe --test-image-file-io
.\build\PrivateShot.exe --test-window-capture
.\build\PrivateShot.exe --test-snip-overlay
.\build\PrivateShot.exe --test-scroll-capture
.\build\PrivateShot.exe --test-editor-view
.\build\PrivateShot.exe --test-session-tray
.\build\PrivateShot.exe --render-capture-proof .\build\proofs
.\build\PrivateShot.exe --render-tray-proof .\build\proofs
```

Die pytest-Wrapper (`tests/test_image_file_io.py`, `tests/test_window_capture.py`,
`tests/test_snip_overlay.py`, `tests/test_scroll_capture.py`, `tests/test_editor_view.py`,
`tests/test_session_tray.py`) rufen dieselben Schalter auf und werten die Zeilen aus.

Was die festgeschriebenen Blöcke dazubringen: `--test-last-region` (H, neuer Schalter); I
erweitert `--test-snip-overlay` und bekommt dafür einen Ausgabeordner (heute nimmt der Schalter
keinen an; Vorbild `--test-editor-view [dir]`); J und K erweitern `--test-session-tray` und
`--test-editor-view`; L ist ein Quelltext-Wächter; M kommt ohne Schalter aus (neuer pytest
`tests/test_ui_string_catalog.py`); N bringt Quelltext-Wächter und Hand-Tests mit —
die Prüfung steht je Zeile, und was nur am echten Schreibtisch geht, ist als Hand-Test
genannt und gehört ins Wellenprotokoll der Umsetzung. Jeder neue Renderer kommt als eigener CI-Schritt dazu und
sein Beweisbild in die erwartete Liste der Windows-CI (`.github/workflows/ci.yml`, die Liste
`wanted` im jeweiligen Schritt) und in die Tabelle des Wellenprotokolls
(`docs/wave-23-privateshot-studio.md`, §6.1).

Die Windows-CI erwartet heute elf Beweisbilder — sechs vom Aufnahme-Renderer
(`--render-capture-proof`), fünf vom Editor-Selbsttest — und hält alles unter `build/proofs`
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

## I. Tastaturwahl im Overlay — `--test-snip-overlay` *(Erweiterung, noch nicht gebaut)*
| # | Prüfung | Beleg im Selbsttest |
| --- | --- | --- |
| I1 | Pfeiltasten bewegen den Punkt um 1 px, `Strg` 10 px, geklemmt | Punkte am Desktop-Rand bleiben im Rand |
| I2 | Das Ziel unter dem Tastatur-Punkt ist das der Maus an derselben Stelle | Trefferrechteck Tastatur = Trefferrechteck Maus, Punkt für Punkt |
| I3 | `Umschalt+Pfeil` spannt auf, die Ecke folgt den Pfeiltasten | Anker bleibt, gegenüberliegende Ecke wandert |
| I4 | `Eingabe` übernimmt einen Spann ab 2 × 2 px; darunter „Bereich zu klein“ | Bildgröße = Spann; kleiner Spann → Overlay bleibt |
| I5 | Ohne Spann bleiben `Eingabe`/`Leertaste` = alle Monitore; `Strg+Eingabe` = Fenster | bestehende Zeile B11 läuft unverändert; Fensterfall über den Tastatur-Punkt |
| I6 | `Esc` mit Spann: Spann weg, Overlay bleibt; zweiter `Esc`: Abbruch, Puffer genullt | Fenster vorhanden, Puffer nur Nullen |
| I7 | Die Tastatur-Hinweiszeile erscheint erst nach dem ersten Tastendruck; **beide Fassungen nennen alle fünf Tasten** | Hinweiszeile vorher = „Ziehen = Bereich …“, nach Tastendruck mit Tastaturtext; Quelltext-Wächter: Lang- und Kurzfassung enthalten „Strg+Eingabe“ und „Esc“; Bild `privateshot_capture_overlay_keys.png` |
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

## L. F1 öffnet das Handbuch — Quelltext-Wächter (pytest) *(noch nicht gebaut)*
| # | Prüfung | Beleg |
| --- | --- | --- |
| L1 | `F1` ruft den Handbuch-Öffner, nicht den Info-Dialog | der `VK_F1`-Zweig endet im Handbuch-Aufruf |
| L2 | Der Info-Dialog bleibt an seinen Wegen | Marke, `ID_BTN_ABOUT` und Systemmenü rufen weiter den Info-Dialog |
| L3 | Der Menüeintrag, die Hilfe-Tabelle und das CHANGELOG nennen `F1` | X3 |
| L4 | Fehlt die Handbuchdatei, kommt die bestehende Meldung — kein Browser-Fenster | Quelltext-Wächter: `F1` endet im Handbuch-Öffner, der die Datei vor dem Aufruf prüft (heute `OpenHelpHtml`) |

## M. Sprache der Oberfläche — `tests/test_ui_string_catalog.py` *(noch nicht gebaut)*
| # | Prüfung | Beleg |
| --- | --- | --- |
| M1 | Jede sichtbare Zeichenkette kommt aus dem Katalog | Zahl der literalen breiten Zeichenketten **je überwachter Datei** gegen eine festgelegte Baseline. Überwacht: jede `.cpp`- und `.h`-Datei unter `src/native/` außer Selbsttests und Renderern (`*_selftest.*`, `win32_proofs.h`, `win32_tray_proof.h`), der CLI-Hilfe (`win32_cli_devtools.h`) und dem Katalog selbst (`ui_strings.*`). Dateiliste und Zahlen liegen im Test; eine fehlende Datei der Liste ist ein Fehler. Die Zahlen dürfen nur sinken; mit A7c stehen die Bereiche von Block M bei 0 |
| M2 | Vollständig: jede Zeichenkette hat Deutsch und Englisch | ab dem Sprachschalter: fehlende Übersetzung = Testfehler; davor ist die Zahl der Einträge ohne Englisch eine Ratchet-Zahl, die nur sinkt |
| M3 | Format-Platzhalter sind je Zeichenkette gleich | Anzahl und Reihenfolge der Platzhalter verglichen |
| M4 | Erkennungs-Wortlisten sind nicht im Katalog | kein Eintrag des Katalogs ist Teil einer Wortliste |
| M5 | `lang=` wird gelesen; fehlt die Zeile in einer vorhandenen Datei: Deutsch; keine Datei: Anzeigesprache | die Vorgabe ist eine reine Rechnung aus „Steht `lang=` in der Datei?“, „Gibt es eine Datei?“ und der Anzeigesprache; der Test füttert beide Sprachen (`de…` und eine andere), unabhängig vom Knoten: Datei mit `lang=en` → Englisch in beiden Fällen; Datei ohne `lang=` → Deutsch in beiden Fällen; keine Datei → Deutsch bzw. Englisch. **Roundtrip:** nach jedem Speichern steht die geltende Sprache in der Datei, auch die aus der Anzeigesprache gefolgerte |
| M6 | Keine Sprachdatei von der Platte | Quelltext-Wächter: der Katalog hat keinen Leseaufruf |
| M7 | Zahlen folgen der Sprache, Einheiten nicht | Formatfunktion: `0,99` (de) / `0.99` (en); `256 MiB` und `44 px` in beiden Sprachen gleich |
| M8 | Die Antwort des Installers wird `lang=` — in der Datei, die das Programm zuerst liest | der Test wählt je einmal Deutsch und Englisch, unabhängig vom Knoten: nach der Antwort enthält `privateshot_ui.cfg` im Zielordner die Zeile mit der Wahl, und das Programm liest sie über denselben Pfad; `lang=de` und Wahl „English“: `lang=en`; `lang=de` und unveränderte Vorgabe: bleibt `lang=de` |

## N. Betriebsgrenzen der Sitzung — Quelltext-Wächter und Hand-Tests *(noch nicht gebaut)*
| # | Prüfung | Beleg |
| --- | --- | --- |
| N1 | Ein Start mit erhöhten Rechten endet mit Meldung, ehe ein Fenster oder eine Aufnahme entsteht; der Standardstart läuft | Quelltext-Wächter: die Rechteprüfung liegt im Startpfad vor der Fenstererzeugung; Hand-Test: Start „als Administrator“, Meldung, Ende |
| N2 | Sperre, Abmeldung, RDP-Trennung und Standby brechen laufende Aufnahmen ab und nullen alle Puffer | Quelltext-Wächter: `WTSRegisterSessionNotification` ist registriert, und Sperre/Abmeldung/Trennung wie `WM_POWERBROADCAST` rufen denselben Abbruchpfad wie `Esc`; Nullung im Selbsttest geprüft. Hand-Test: Sitzung sperren und trennen, Pufferprüfung im Protokoll |
| N3 | Anzeige-Wechsel bricht Overlay und Scroll-Aufnahme ab; im Editor wird die Ansicht geklemmt | Quelltext-Wächter: `WM_DISPLAYCHANGE` und `WM_DPICHANGED` rufen im Overlay den Abbruchpfad, im Editor dieselbe Klemmrechnung wie D10; Hand-Test Monitor an/ab und DPI-Wechsel |
| N4 | Die letzte Region folgt nach einem Anzeige-Wechsel derselben Klemm-Regel wie H4 | dieselbe Rechenfunktion wie H4, kein zweiter Pfad (Quelltext-Wächter) |
| N5 | Eine zweite Instanz (gleicher Benutzer) zeigt eine Meldung und endet | Quelltext-Wächter: benannter Mutex im Startpfad, vor Hotkey-Registrierung und Einstellungslesen; Hand-Test zweiter Start |
| N6 | Beschädigte Werte der Einstellungsdatei fallen je Feld auf die Vorgabe; das Schreiben ist atomar | Selbsttest: Datei mit Müll-Werten laden → Vorgaben je Feld; Quelltext-Wächter: Schreiben über temporäre Datei und `ReplaceFileW`, kein direktes `trunc` |
| N7 | Die Diagnose-Pipe weist fremde Benutzer und ferne Verbindungen ab; Antworten ohne OCR-Text, Bilder oder Pfade | bestehender Selbsttest (SID-DACL, `PIPE_REJECT_REMOTE_CLIENTS`) läuft unverändert grün; neue Zeile: der Antworttext enthält kein Text-, Bild- oder Pfadfeld |
| N8 | Ein fremdes oder manipuliertes Lernpaket wird abgelehnt, ohne zu schreiben | Selbsttest: Paket einer fremden Maschine (Entschlüsselung scheitert) und Paket mit geänderter Prüfsumme → Meldung, Profilbyte-Vergleich vor/nach: unverändert; bestehende `pack_format`-Prüfung läuft unverändert |
| N9 | Der Wächter verarbeitet die eigene Ausgabe nicht erneut, und eine Datei geht nicht zweimal durch einen Scan | Hand-Test: beobachteter Ordner, Datei schwärzen, Kopie erscheint ohne erneuten Scan; Quelltext-Wächter: Ausgabenamen sind übersprungen |

---

## Übergreifend

| # | Prüfung | Beleg |
| --- | --- | --- |
| X1 | Keine Netzwerk-DLL in der Importtabelle | `--inspect-resources` (bestehendes Gate) |
| X2 | Keine absoluten lokalen Pfade, keine privaten Adressen, keine KI-Artefakte | `python scripts/check_public_hygiene.py --history` |
| X3 | Hilfe, Wiki, CHANGELOG, README nennen die Wege, die gebaut sind — je Scheibe: nach A1 die Tasten der Blöcke G; nach A4 den zweiten Hotkey mit Vorgabe `Umschalt+Druck`, seinem „Aus“ und dem Weg, ihn zu ändern; nach A3 den `F1`-Eintrag; nach A5 die Tasten der Blöcke I (mit den Sprungtasten) und K; nach A6 die Grenzen des Vergleichsblick-Schutzes in Hilfe und Release-Text | Lesen gegen die Liste der fertigen Scheiben: `PrivateShot_Hilfe.html` §1 + §6, `docs/wiki/Anleitung-Deutsch.md` §2, `docs/wiki/Architecture-and-Code-Map.md`, `CHANGELOG.md` `[Unreleased]`, `README.md`, `README.de.md` |
| X4 | Build der Binärdatei auf einem Windows-Knoten | `python build_native.py` endet mit Exit-Code 0 |
| X5 | Release-Manifeste tragen die freigegebene Version und ihre Herkunft | `release_readiness.py`/`release_checks.py`: die winget- und Scoop-Manifeste im Baum nennen die freigegebene Version, die URL zeigt auf das Release, der SHA-256 entspricht `SHA256SUMS.txt`, `DocumentUrl` ist gesetzt und permanent; der Release-Text trägt die Warnung zu `v3.0.0`/`v3.1.0` (das Schließen des offenen winget-PR #500041 bleibt §8 Schritt 6, Eigentümer) |
