# Wave 18 — Teilung der App-Schale: `main_win32.cpp` in 21 Teile

Diese Welle schließt den P2-Posten des Stage-4-Cross-Audits („`main_win32.cpp` wächst:
9.557 Zeilen … die eigene Teilungs-Architektur bleibt fällig"). Sie ist ein reiner
Struktur-Schritt: **kein Verhalten, keine Oberfläche, kein Datenfluss und keine Datei auf
der Platte ändert sich.** Die Zusage „null Verhaltensänderung" ist auf drei Ebenen gemessen
(Zeile, Objektdatei, gebautes Programm) und wird von Dauerwachen in der Suite gehalten.

Artefakte: `src/native/main_win32.cpp` (die Einheit, 503 Zeilen), 21 Teile
`src/native/win32_*.h`, `scripts/app_shell_diff.py` mit seinem Leser
`scripts/app_shell_reader.py` (der Zeilen-Nachweis über die Teilungsgrenze),
`tests/app_source.py` (die Schale als ein Text für Quelltext-Verträge) und drei
Testmodule. Die Teilung ist Commit `99321b0`. `build_native.py` und die CI-Workflows sind
unverändert. Ausgangsstand `main` @ `bdbcfcd`. Kein Merge, kein Tag, kein Publish. Der
Schreibzugriff auf den Knowledge-Hub entfällt auf diesem Runner planmäßig (Auftrag) —
dieses Blatt ist der Ort der Dokumentation.

## Abweichung vom Wortlaut des Auftrags

Der Auftrag verlangte „Übersetzungseinheiten/Header" und angepasste Bauskripte. Geliefert
sind **Teile (Kopfdateien) der einen Übersetzungseinheit**; `build_native.py` braucht keine
Änderung, weil es die Einheit unter ihrem Namen kompiliert. Das ist bewusst (Grund im
Architekt-Grill unten) und nimmt drei Ziele des Auftrags nicht zurück: jedes Modul hat
eine Verantwortung und bleibt unter 900 Zeilen bis auf eine benannte Ausnahme, alle
Exports bleiben, und Verhalten, CLI, EditorView, Redact und Capture sind unverändert.
Der Preis: ein Teil lässt sich nicht für sich übersetzen. Der Weg zu echten eigenen
Übersetzungseinheiten steht unter „Folgeschritte". ℹ️ Der Auftrag nennt
`scripts/build_native.py`: ein Bauskript unter `scripts/` gibt es nicht, gebaut wird mit
`build_native.py` im Wurzelverzeichnis, und genau das ist unverändert.

## Rollen-Grill vor dem Umbau (Reverse Grill / EGM)

| Rolle | Prüfung | Ergebnis |
|---|---|---|
| Architekt (Clean-Room) | Ist-Zustand der Schale nur aus dem Code gelesen: Wo liegt der Zustand, wer greift direkt darauf zu, wo sind die Nähte? | Der Zustand der Schale (`g_app`, ihre Globals, der Zustand eines Tiefenscan-Auftrags) liegt im anonymen Namensraum; Selbsttests und Beweise lesen ihn direkt. Eine eigene Übersetzungseinheit pro Teil hieße: interne Bindung wird extern, ein gemeinsamer Deklarations-Header, und die Reihenfolge der statischen Initialisierung stünde zwischen den Dateien nicht mehr fest. → Teile als Include-Dateien der einen Einheit, byteweiser Umzug in Definitionsreihenfolge. |
| QA | Ist „null Verhaltensänderung" ohne einen einzigen Fensterklick messbar? | Ja, auf drei Ebenen: Zeile (9 041 Zeilen unverändert, 16 mit einem Kommentar am Zeilenende, sha256), Objektdatei (8 939 von 8 939 Abschnitten gleich, 40 von 40 Lambda-Typen gepaart, drei Kontrollen und zwei Mutanten), gebautes Programm (12 517 abweichende Bytes, jeder einem Feld zugeordnet; Selbsttest-Bilder hashgleich). |
| Security / Zero-Leak | Kann die Teilung etwas öffnen oder mitgeben? | Es kommt kein Pfad, keine Schnittstelle und keine Zeichenkette hinzu: 7 Kommentarzeilen und 16 Kommentare am Zeilenende kamen dazu (Entscheidung 10); die Objektdatei der Teilung hat keinen zusätzlichen Abschnitt. Der Export-Zweifel-Wächter bleibt byteweise in der Einheit; die PE-IAT bleibt bei 0 Netzwerk-DLLs; das Hygiene-Gate ist ohne Befund (Maße unten). |
| Build / Release | Bleiben Build, Release-Gate und CI unverändert? | Ja: `build_native.py` kompiliert die Einheit unter ihrem Namen und braucht keine Änderung; das Release-Gate liest den Wächter weiter aus der Einheit; die Workflows sind unberührt. Eine Kopplung bleibt: die Frische-Wache zählt jeden Kopf in `src/native` als Eingabe. |
| Maintainer | Findet künftiger Code seinen Ort, und bleibt die Historie lesbar? | Jeder Teil trägt seinen Leit-Kommentar; die Einheit sagt, wohin neuer Code gehört; Dauerwachen halten die Form. `git blame -C -C -C --diff-algorithm=patience <Teil>` führt 97 % der Zeilen in die alte Datei zurück (Maß unten). |
| Hostile Buyer | „22 Dateien statt einer — Kosmetik mit Beweisaufwand?" | Der erste ehrliche Schritt, nicht der letzte: die Fensterprozedur bleibt eine Funktion mit 1 452 Zeilen, die Einheit bleibt eine. Der Nutzen: jede künftige Änderung trifft eine Datei mit einer Verantwortung, und jede Grenze hat einen Namen und eine Wache. |

## Reflexion (4 Linsen, vor dem Schreiben angewandt)

- **Experten-Linse:** übernommen — byteweiser Umzug per Skript, keine Handänderung am
  Code. Bewusst nicht der „schönere" Weg mit 22 Übersetzungseinheiten und gemeinsamem
  Deklarations-Header: er hätte Bindung und Initialisierungsreihenfolge verändert und wäre
  nur mit Verhaltensrisiko und nur über eine Änderung am Bauskript zu haben gewesen.
  Geändert nach dem Grill — der Export-Zweifel-Wächter bleibt in der Einheit, weil das
  Release-Gate (`scripts/release_tags.py`) sie als Text liest.
- **Blind-Spot-Scan:** Positionsmakros — die Schale enthält kein `__FILE__`, `__LINE__`,
  `__DATE__`, `__TIME__` und kein `assert` (gesucht, in der Einheit und in allen Teilen
  kein Treffer). Leser des Textes — acht Testmodule, das Release-Gate und die Frische-Wache
  nennen die Einheit: umgehängt bzw. geprüft. Ein Leser wäre blind geblieben: der
  Glyph-Vertrag suchte nur über `.cpp`-Dateien und hätte in den Teilen nichts mehr
  gefunden (Fall 5 unten). Statische Initialisierung — unverändert, weil eine Einheit in
  Definitionsreihenfolge bleibt; nachgemessen am `.CRT$XCU`-Abschnitt (dieselben 5
  Initialisierer in derselben Reihenfolge). Frische-Wache — die neuen Teile sind neuer
  als die Bench-Objekte; ein Bench-Neubau gehört damit in den Gate. Grenze der Suite —
  pytest übersetzt nicht: eine falsche Include-Reihenfolge oder ein Aufruf vor der
  Definition fällt erst beim Bauen auf.
- **3D-Blick:** Nah — 22 Dateien, alle unter 1 500 Zeilen; die Einheit und 20 Teile unter
  900, ein Teil darüber (1 464). Mittel — die Regel „neuer Schalen-Code in den Teil, nie
  in die Einheit" steht im Code Map und wird von Tests bewacht. Fern — der nächste Schritt
  (Teile ohne Zustand in eigene Übersetzungseinheiten) ist offen und braucht eine Änderung
  am Bauskript; die Wurzel-Dokumente liegen außerhalb der Pfade dieser Welle:
  `ARCHITECTURE_NOTE`, `CONTRIBUTING` und `ROADMAP` nennen die eine Datei weiter, das
  `CHANGELOG` hat keinen Eintrag zu dieser Welle.
- **Advocatus Diaboli:** „Das gebaute Programm ist nicht byteweise gleich — also dieselbe
  Behauptung wie immer?" — 12 517 Bytes weichen ab; jeder liegt in einem benannten Feld
  (unten), und zwei Mutanten zeigen, dass der Vergleich eine echte Änderung sieht (ein
  Schalter: ein Abschnitt; eine Steuer-ID: vier Abschnitte). „Auch die Objektdatei ist
  nicht byteweise gleich" — richtig: 8 939 Abschnitte sind gleich, aber an 114 Positionen
  steht ein anderer Abschnitt und 30 Lambda-Typen tragen andere Nummern; die Ursache ist
  die Dateigrenze selbst (Kontrollen unten), nicht der Code. „Der Zeilen-Nachweis beweist
  nur die Zeilen" — er liest die Schale in Include-Reihenfolge; ein doppelt oder gar nicht
  eingebundener Teil ändert den Text oder fällt der Wache auf. „Das Beweis-Werkzeug ist
  nach dem ersten Maß gewachsen" — richtig: der Kommentar am Zeilenende und die Härtung
  nach der zweiten Gegenlesung kamen später; jede Änderung daran stand zuerst rot gegen
  die Fassung davor (unten), und der Vergleich des gebauten Programms stammt vom Endstand.
  „Die Beweise stammen vom Verfasser selbst" — zwei unabhängige Gegenlesungen im frischen
  Kontext, aber aus derselben Modellfamilie; das ersetzt keine Zweitmeinung einer anderen.

## Ergebnis

9 557 Zeilen in einer Datei → 9 837 Zeilen in 22 Dateien, also 280 Zeilen dazu: 63 Zeilen
Include-Wächter, 85 Zeilen Leit-Kommentar, 21 Include-Zeilen, 40 Zeilen zusätzliche
Hüllen des Namensraum-Blocks, 7 Kommentarzeilen der Einheit und 64 Leerzeilen. Kein Code
kam hinzu, keiner ging verloren. 16 Zeilen tragen einen Kommentar am Zeilenende
(Entscheidung 10), ohne eine Zeile mehr. Die Reihenfolge ist die der Einheit — ein Teil
darf benutzen, was die Teile vor ihm definieren.

| Datei | Zeilen | Verantwortung (aus dem Leit-Kommentar) |
|---|---|---|
| `main_win32.cpp` | 503 | Include-Block, Export-Zweifel-Wächter, `wmain` (Kommandozeile, Fensterklasse, Nachrichtenschleife) |
| `win32_app_state.h` | 291 | Steuer-IDs, Fenstermeldungen und Timer, kleine UI-Strukturen, App-Zustand und Globals, Zustand eines Tiefenscan-Auftrags, Zustand des geskripteten Hintergrund-Tests, gemeinsame Vorwärtsdeklarationen |
| `win32_theme_prefs.h` | 372 | UI-Theme und Wächter-Palette, UTF-8-Umwandlungen, Einstellungsdatei (Pfad, Laden, Speichern, Hotkey-Text, globaler Aufnahme-Hotkey, Aufnahme-Verzögerung) |
| `win32_draw_helpers.h` | 315 | GDI+-Zeichenhelfer (abgerundete Rechtecke, Punkt-im-Rechteck-Test, Vektor-Icons) |
| `win32_editor_layout.h` | 221 | Layout-Eingabe, Layout-Lauf, Zahl der isolierten Vornamen, Nach-Laden-Folge aller Wege in den Editor, eingebaute Demo |
| `win32_learning_ui.h` | 592 | Offene Änderungen, ihr Überleben über eine Neuklassifikation, Lernschritt-Dialog und Commit auf dem Bildschirm |
| `win32_countdown.h` | 201 | Schwebende Countdown-Pille, die den Fokus nicht nimmt |
| `win32_capture.h` | 181 | Wege eines Bildschirmausschnitts in den Editor: gepackter Bereich, Bereichs-Overlay, Scroll-Sitzung |
| `win32_monitor_picker.h` | 502 | 1:1-Multi-Monitor-Layout-Wähler und die von ihm gestarteten Aufnahmen |
| `win32_image_file_open.h` | 77 | Loader, Öffnen-Dialog, UI-Skalierungsschritt (`AdjustUiScale`) der Zoom-Knöpfe und des Mehr-Menüs |
| `win32_lfm_deepscan.h` | 339 | LFM-Tiefenscan im RAM: Auftrag, Start im Arbeitsthread, Report anwenden, aktive Schutzrichtlinie, automatische Auslöser |
| `win32_delay_dialog.h` | 456 | Aufnahme-Verzögerung von 1 bis 120 s: Dialog und Popup-Menü |
| `win32_menus_dialogs.h` | 358 | About- und Kurzbefehl-Dialoge, portabler Modus, Text in der Zwischenablage, Theme-Menü, Schutzstufen-Menü, Mehr-Menü |
| `win32_studio_actions.h` | 611 | v2-Pro-Arbeitsablauf (Schwärz-Stile, Rückgängig/Wiederholen, Inline-Text, Annotation löschen/duplizieren, Kontextbefehle, Zwischenablage und Schnellspeichern, automatische Maskierung, Namens-Dialog) und der Toast der App (`ShowAppToast`) |
| `win32_action_dispatch.h` | 366 | Verschieben und Zoomen des Editor-Bildes, der eine Verteiler, der eine Befehls-ID in ihre Aktion übersetzt |
| `win32_main_window_paint.h` | 357 | Zeichnen des Hauptfensters und die Offline-Hilfe, die es öffnen kann |
| `win32_edge_sliders.h` | 390 | Kanten-Leisten: ein Fenster pro Bildschirmkante, das eine Aufnahme startet |
| `win32_diag_pipe.h` | 107 | Lokale Diagnose-Pipe: Konfigurationsverzeichnis, Ein- und Ausschalten |
| `win32_wndproc.h` | 1 464 | Fensterprozedur des Hauptfensters — eine Funktion mit 1 452 Zeilen und 26 `WM_*`-Fällen; die Prozeduren anderer Fenster liegen in den Teilen, denen sie gehören |
| `win32_cli_selftests.h` | 776 | Kommandozeilen-Selbsttests: Engine-Selbsttest, Bench-Bild, Lern-Test |
| `win32_cli_devtools.h` | 577 | Kommandozeilen-Entwicklerwerkzeuge: Knowledge-Pack-Test, nativer LFM-Test, Dev-Diagnose-Unterbefehle |
| `win32_proofs.h` | 781 | Beweise, die echten Fenstercode außerhalb des Bildschirms fahren: geskripteter Hintergrund-Tiefenscan, Studio-Render, Editor-View-Selbsttest, Aufnahme-Beweise |

## Entscheidungen des Umbaus

| # | Entscheidung | Grund |
|---|---|---|
| 1 | Eine Übersetzungseinheit, 21 Teile als Kopfdateien — nicht 22 Übersetzungseinheiten | Siehe Architekt-Grill: byteweiser Umzug und beweisbar; Bindung (anonymer Namensraum) und Reihenfolge der statischen Initialisierung bleiben, wie sie waren. |
| 2 | Umzug per Skript, nichts von Hand | Jeder Teil übernimmt seinen Zeilenbereich der Ausgangsdatei unverändert; die Bereiche und der verbliebene Block der Einheit decken die 9 057 Code-Zeilen der Ausgangsdatei genau einmal (die übrigen 500 sind Leer- und Hüllenzeilen). |
| 3 | Jeder Teil umschließt seinen Code in einem eigenen Block des anonymen Namensraums | Alle Blöcke einer Einheit bezeichnen denselben Namensraum: die Bindung bleibt intern, wie im Original (das zwei Blöcke hatte). Nachgemessen: den Namensraum an den Grenzen zu schließen und neu zu öffnen, ändert die Objektdatei nicht. |
| 4 | Der Export-Zweifel-Wächter bleibt in der Einheit (zwischen Teil 12 und 13) | Das Release-Gate verankert den Privacy-Fix an `ResolveExportDoubts` und liest die Einheit ohne aufgelöste Teile. |
| 5 | `wmain` bleibt in der Einheit | Einstiegspunkt und Kommandozeilen-Verteilung gehören zur Einheit; jede aufgerufene Funktion liegt in einem Teil davor. |
| 6 | `build_native.py` bleibt unverändert | Es kompiliert die Einheit unter ihrem Namen; das Skript liegt zudem außerhalb der Pfade dieser Welle. |
| 7 | Dauerwachen prüfen die Form, nicht den Inhalt | Zeilen zu zählen wäre ein zweiter Abzug der Dateien; der Inhalt ist durch den Beweis gegen die Revision gedeckt (unten). |
| 8 | Endung `.h` statt `.cpp` | Konvention: eine `.cpp`-Datei gilt als eigene Übersetzungseinheit, und Werkzeuge, die alle `.cpp`-Dateien einsammeln, hätten einen Teil ohne Hülle an den Linker gegeben. Die Frische-Wache behandelt beide Endungen als Eingabe; sie wird durch die Teile gröber, nicht falsch. |
| 9 | `win32_wndproc.h` bleibt 1 464 Zeilen | Die Datei ist eine Funktion. Ein Schnitt darin wäre ein Umbau der Fensterprozedur und gehört nicht in eine Welle ohne Verhaltensänderung; unter der Grenze 1 500, über dem Ideal 900 — als Ausnahme benannt und als Ratsche bewacht. |
| 10 | 16 Zeilen der Selbsttests tragen am Ende ` // synthetic dummy test fixture` | Der Commit-Wächter des Runners lehnte das Einreichen ab, weil die Zeilen erdachte Adressen, eine erdachte IBAN und eine erdachte Rufnummer der Selbsttest-Fixtures enthalten. Der Orchestrator hat entschieden: ehrlicher Kommentar am Zeilenende, kein Vorbeilaufen am Wächter. Zeichenketten, Pixel, Hashes, Zeilennummern und Verhalten bleiben unverändert — der Build vor und nach der Markierung ist in `.text`, `.data` und `.pdata` byteweise gleich. Der Zeilen-Nachweis zählt die Marken als „Kommentar am Ende einer Zeile". |

## Dauerwachen

**Form der Teilung — `tests/test_native_unit_split.py` (5 Tests):**

- `test_every_file_of_the_shell_stays_readable` — die Einheit und jeder Teil bleiben unter
  900 Zeilen (`IDEAL_LIMIT`), jeder Teil unter 1 500 (`HARD_LIMIT`). Die Teile über 900
  müssen genau die benannte Menge `ABOVE_IDEAL` sein (heute nur `win32_wndproc.h` mit
  1 464 Zeilen) und dürfen nicht wachsen.
- `test_the_unit_includes_every_part_exactly_once` — jeder Teil auf der Platte ist
  eingebunden, keiner doppelt.
- `test_a_part_is_wrapped_the_one_way_the_unit_expects` — Wächter `PRIVATESHOT_<NAME>_H`,
  Leit-Kommentar ab drei Zeilen, Kopf und Fuß in der einen Gestalt, genau ein Block.
- `test_nothing_but_the_unit_includes_a_part` — keine andere Datei unter `src/native`
  bindet einen Teil ein.
- `test_the_shell_is_its_parts_and_nothing_else` — zwischen `using namespace privateshot;`
  und `wmain` steht in der Einheit nichts als Teile, Kommentare und der eine behaltene
  Block; kein Präprozessor-Befehl im Block eines Teils.

**Zeilen-Nachweis — `tests/test_app_shell_diff.py` (44 Tests) und
`tests/test_app_shell_rules.py` (46 Tests):** Am kleinen Bau-Beispiel der Tests (eine
Einheit, drei Teile) besteht die reine Teilung (`block edges 8 -> 8`, `added as comments:
2 lines and 0 at the end of a line`). Von den 37 parametrisierten Fällen bleiben zwölf
grün, weil der Übersetzer davon nichts sieht: ein geänderter Leit-Kommentar, eine
Leerzeile, über zwei Blöcke verteilte Code eines Teils, ein Kommentar am Zeilenende
(eines Teils, der Einheit, einer Kommentarzeile, der Fortsetzungszeile eines Makros, einer
Zeile, die mit einer Division endet, einer Zeichenkette mit Kommentarzeichen, eines
Zeichenliterals mit Anführungszeichen) und eine Kommentarzeile oder eine
Block-Kommentarzeile hinter einer Zeile, die mit einer Division endet. 25 fallen: jede
geänderte, fehlende oder hinzugekommene Zeile, auch unter einem Kommentar am Zeilenende;
ein Kommentar, der über den Zeilenwechsel wirkt; eine Zeile hinter dem Backslash eines
Makros; ein Stück in einem Block-Kommentar oder einer Roh-Zeichenkette; Code vor oder
nach dem Block eines Teils und ein Makro außerhalb seines Blocks; ein Block im Block eines
Teils, um den Einstiegspunkt oder weggenommen; eine Division, die zum Kommentar wird; Code
hinter einem einzelnen CR oder einem Trigraph. Dazu: die Teile kommen aus der Revision, ein fehlender
Teil und eine unbekannte Revision scheitern, jedes Zeilenende ist ein Umbruch, ein Aufruf
ohne Revision sagt, wie er lautet. Die 46 Fälle der Regeln lesen, was ein Kommentar ist
(Zeichenketten, Roh-Zeichenketten, Zeichenliterale, Block-Kommentare, offene und
verknüpfte Zeilen), wann ein Kommentar am Zeilenende den Code lässt, dass dabei keiner
über einen Zeilenwechsel geöffnet wird, was in C++ Leerraum ist und was der Leser nicht
liest.

**Leser der Schale:** acht Testmodule (Export-Richtlinie, Bilddatei-Ein-/Ausgabe,
Scroll-Aufnahme, Härtung, Overlay, Glyph-Vertrag, v2-Arbeitsablauf, Fenster-Aufnahme)
lesen die Schale über `tests/app_source.app_source()` statt über die Datei der Einheit
allein.

## Rot vor Grün

Vor dem Umbau wurden die Verträge, die die Schale lesen, gegen den Ausgangsstand gefahren
(Kontrolle: 18 von 18 grün). Nach dem Umbau wurde jeder Fall am echten Baum mutiert und
die genannte Wache gerufen; danach war der Baum byteweise wiederhergestellt (8 Dateien).

| # | Mutations-Fall | Wache, die rot meldet |
|---|---|---|
| 1 | Prozedur des Overlays zurück in die Einheit | `test_snip_overlay::test_the_overlay_lives_in_its_own_module` |
| 2 | Overlay ohne das Scroll-Kennzeichen | `test_snip_overlay::test_the_overlay_lives_in_its_own_module` |
| 3 | Zwischenablage-Export überspringt den Zweifel-Wächter | `test_export_policy` — drei Aufrufe: `…resolve_the_open_doubts_first[CopyRedactedToClipboard]`, `…and_guard_commit_resolve_the_open_doubts`, `…gate_runs_before_the_image_is_rendered` |
| 4 | Loader schreibt eine Datei | `test_image_file_io::test_opening_an_image_writes_nothing_to_disk` |
| 5 | Marken-Zeichenkette an `DrawString` in einem Teil | `test_ui_glyph_contract::test_no_drawstring_call_receives_a_font_linked_mark` |
| 6 | Toast-Träger über `DrawString` | `test_ui_glyph_contract::test_the_runtime_mark_carriers_use_the_symbol_family` |
| 7 | zweiter Fenster-Treffer-Test im Editor | `test_window_capture::test_the_editor_has_no_second_window_hit_test` |
| 8 | Zeiger über eine Fenstermeldung | `test_security_hardening::test_window_messages_never_carry_a_pointer` |
| 9 | Export lässt den gebrannten Puffer stehen | `test_v2_workflow::test_save_and_clipboard_share_one_burn_path` |
| 10 | Editor nimmt ein Einzelbild entgegen | `test_scroll_capture::test_the_editor_only_receives_the_strip` |
| 11 | Teil über dem Ideal wächst um eine Zeile | `test_native_unit_split::test_every_file_of_the_shell_stays_readable` („grew to 1465 lines") |
| 12 | Code sammelt sich wieder in der Einheit | `test_native_unit_split::test_every_file_of_the_shell_stays_readable` („code came back into the unit") |
| 13 | Release-Marke verlässt die Einheit | `test_release_readiness::test_the_privacy_markers_point_at_real_code` |
| 14 | Makro im Block eines Teils | `test_native_unit_split::test_the_shell_is_its_parts_and_nothing_else` |
| 15 | Engine-Header zwischen den Teilen | `test_native_unit_split::test_the_shell_is_its_parts_and_nothing_else` |
| 16 | globaler Code zwischen den Teilen | `test_native_unit_split::test_the_shell_is_its_parts_and_nothing_else` |
| 17 | Code außerhalb des Blocks eines Teils | `python scripts/app_shell_diff.py bdbcfcd --check` (Exit 1) |
| 18 | eine Zeile eines Teils geändert | `python scripts/app_shell_diff.py bdbcfcd --check` (Exit 1) |
| 19 | Teil doppelt eingebunden | `test_native_unit_split::test_the_unit_includes_every_part_exactly_once` |
| 20 | Teil auf der Platte, nicht eingebunden | `test_native_unit_split::test_the_unit_includes_every_part_exactly_once` |
| 21 | Teil von einem Engine-Modul eingebunden | `test_native_unit_split::test_nothing_but_the_unit_includes_a_part` |
| 22 | Teil ohne Namensraum-Block | `test_native_unit_split::test_a_part_is_wrapped_the_one_way_the_unit_expects` |
| 23 | Teil ohne Wächter | `test_native_unit_split::test_a_part_is_wrapped_the_one_way_the_unit_expects` |

Zwei Fälle haben beim Messen nachgezogen: Fall 5 meldete unter dem alten Lesen (nur
`.cpp`-Dateien) nichts — die Umleitung der Leser war nötig, nicht freiwillig. Der dritte
Aufruf in Fall 3 starb zuerst als `ValueError: substring not found`; eine hinzugefügte
Assertion in `tests/test_export_policy.py` meldet jetzt den Grund mit eigener Stimme
(„exports without resolving the open doubts"). Nachgeprüft im Speicher gegen den
veränderten Schalentext, ohne eine Datei anzufassen: alle drei Aufrufe rot.

**Das Beweis-Werkzeug selbst.** Jede Erweiterung und Härtung des Lesers und seiner Regeln
stand zuerst rot gegen die Fassung davor, dann grün im Repo (die drei Testmodule der
Schale):

| Stand der Beweis-Werkzeuge | Ergebnis |
|---|---|
| die Fassung vor der Härtung (Kopie) | 13 failed, 74 passed — offenes Literal über den Zeilenwechsel, C++-Leerraum, Blocktiefe, einzelnes CR, `??` |
| Kopie mit der Regel der zweiten Gegenlesung (jede Änderung hinter einer Zeile, die mit `/` endet, abgelehnt) | 3 failed, 87 passed |
| Kopie, deren Leser einen Kommentar über den Zeilenwechsel öffnet | 3 failed, 87 passed |
| das Repo | 95 passed |

Am echten Schalentext (`bdbcfcd` gegen den Arbeitsbaum), im Speicher geändert, ohne eine
Datei anzufassen: eine unter dem Kommentar getauschte Aktion, eine geänderte Ziffer eines
Literals, ein Kommentar, der auf die nächste Zeile weitergeht, und ein offen gelassener
Block-Kommentar werden abgelehnt; eine Kommentarzeile auf Code-Ebene, ein Zeilen-Kommentar
mit dem Endzeichen eines Block-Kommentars und eine markierte Zeile ohne ihren Kommentar
bestehen. Keine Roh-Zeichenkette der echten Schale läuft über eine Zeile; diese Fälle
deckt das Bau-Beispiel der Tests.

## Beweis: null Verhaltensänderung (drei Ebenen)

### 1. Zeile — `python scripts/app_shell_diff.py bdbcfcd --check`

```
[PASS] the working tree holds the shell of bdbcfcd: 9041 lines unchanged, 16 with a comment at their end; block edges 4 -> 44, every other line at the same block depth; added as comments: 7 lines and 16 at the end of a line; sha256 of the revision's 9061 lines: 61f1fc1b858620c1b8425626107a03e28f4ced78b5283d59aa8762fe4e9f8dfb
```

Das Skript liest die Schale, wie der Übersetzer sie liest: die Einheit mit jedem Teil an
Stelle seiner Include-Zeile, links aus der Revision, rechts aus dem Arbeitsbaum. Der Leser
(`scripts/app_shell_reader.py`) sagt je Zeile, was Code und was Kommentar ist: er kennt
Zeichenketten, Roh-Zeichenketten, Zeichenliterale und Block-Kommentare, führt einen
offenen Zustand über den Zeilenwechsel und fügt die Zeilen zusammen, die ein Backslash
verbindet. Leerzeilen und die Hüllenlinien eines Teils (`namespace {`, `} // namespace`)
entfallen auf beiden Seiten — alle Blöcke einer Einheit bezeichnen denselben Namensraum.
Die Prüfsumme geht über die 9 061 Zeilen der Revision (9 057 Codezeilen und ihre 4
Blockgrenzen).

`--check` besteht nur bei drei Arten von Änderung: eine Zeile, die nichts als Kommentar
hält (ohne Backslash am Ende, ohne `*/`); ein Kommentar am Ende einer Zeile, die sonst
identisch ist (die Division am Zeilenende wird dabei nicht zum Kommentar, und hinter
einer Zeile, die mit einer Division endet, darf eine Kommentarzeile eingefügt werden,
weil kein Kommentar über einen Zeilenwechsel geöffnet wird); und Blockgrenzen, die
dazukommen oder wegfallen, unter der Bedingung, dass jede andere Zeile in ebenso vielen
Blöcken steht wie vorher.

Die 7 Kommentarzeilen sind die zwei Hinweisblöcke der Einheit, die 16 Kommentare am
Zeilenende die Markierung aus Entscheidung 10. Code außerhalb des Blocks eines Teils und
jede geänderte oder fehlende Zeile machen den Lauf rot; ein geänderter Leit-Kommentar
oder eine Leerzeile mehr bleiben absichtlich grün, weil sie für den Übersetzer nichts
sind. Konservativ lehnt das Skript auch ab, was harmlos wäre: eine geänderte Einrückung
oder eine Zeile in einem Block-Kommentar, die aussieht wie eine Kommentarzeile.

Der Nachweis gilt für den Stand der Teilung mit Markierung (`99321b0`). Jeder spätere
Stand, der die Schale ändert, meldet absichtlich seine Änderungen; gegen `99321b0`
gemessen besteht der Arbeitsbaum mit `9064 lines unchanged` und keinem zusätzlichen
Kommentar (Exit 0).

### 2. Objektdatei — was der Linker bekommt

Beide Stände der Einheit wurden mit denselben Schaltern wie `build_native.py` übersetzt
(`/O2 /EHsc /std:c++17 /MT /W3 /utf-8`) und Abschnitt für Abschnitt verglichen: Bytes,
definierte Symbole, jede Relokation mit ihrem Ziel, dazu die Symboltabelle als
Multimenge. Alle Stände liefen über dasselbe Include-Verzeichnis, weil der Name des
anonymen Namensraums vom Pfad abhängt: unter zwei Pfaden bekämen die Stände zwei Namen,
und jeder Verweis darauf wäre ein Unterschied, den die Teilung nicht verursacht hat. Was
der Vergleich nicht kennt, wird getrennt berichtet: die Nummern der Lambda-Typen (sie
hängen an der Quellposition); die Lambda-Typen wurden aus allem, was die Objekte über sie
sagen, paarweise zugeordnet. Jedes Objekt hat 8 941 Abschnitte; zwei bleiben außerhalb
des Vergleichs: `.debug$S` (die Kommandozeile des Übersetzers mit dem Pfad des Objekts)
und `.chks64` (die Eigenprüfsummen, die für sich gezählt werden).

| Lauf | Ergebnis |
|---|---|
| Kontrolle: die geteilte Einheit zweimal übersetzt | vollständig gleich — 8 939 von 8 939 Abschnitten an jeder Position, 0 verschoben, 40 von 40 Lambda-Namen gleich |
| Kontrolle: Ausgangsstand gegen Ausgangsstand plus eine Leerzeile | vollständig gleich, wie oben |
| Kontrolle: anonymer Namensraum an den Teilungsgrenzen geschlossen und neu geöffnet, alles in einer Datei | vollständig gleich — 0 Positionen verschoben, 40 von 40 Namen gleich |
| Ausgangsstand gegen Teilung | Symboltabelle als Multimenge gleich (19 715 + 19 715); 8 939 von 8 939 Abschnitten gleich; nur in a 0, nur in b 0; **an 114 von 8 939 Positionen steht ein anderer Abschnitt (23 Läufe)**; 40 von 40 Lambda-Typen gepaart, 10 mit gleichem Namen, 30 mit anderer Nummer; Eigenprüfsumme des Übersetzers 8 931 von 8 939 (die 8 anderen: Typbeschreiber der Lambdas 3 bis 6 und ihrer `std::function`-Hüllen) |
| Variante: 21 Kopfdateien ohne jeden Block, nur `#include` | dasselbe Bild wie die Teilung — 114 Positionen, 10 Namen gleich, 8 931 von 8 939 |
| Statische Initialisierung (`.CRT$XCU`) | je 1 Abschnitt, dieselben 5 Initialisierer in derselben Reihenfolge |
| Mutante 1: ein Schalter weniger im Öffnen-Dialog (`OFN_DONTADDTORECENT`) | genau 1 Abschnitt weicht ab (8 938 gleich, nur in a 1, nur in b 1) |
| Mutante 2: eine Steuer-ID um 1 versetzt (`ID_BTN_OPEN_FILE` 1050 → 1051) | 4 Abschnitte nur in a, 4 nur in b; 36 von 40 Lambda-Typen gepaart |

Gemessen wurde der Stand vor der Markierung der 16 Zeilen. Danach noch einmal gebaut:
der Build vor und der nach der Markierung unterscheiden sich in 577 Bytes — 571 in der
Signaturtabelle, 2 Bytes Zeitstempel des Linkens in `.rdata`, 4 Bytes Kopf (Zeitstempel
und Prüfsumme); `.text`, `.data`, `.pdata` und die übrigen Abschnitte sind byteweise
gleich. Ein Kommentar am Zeilenende ändert die Objektdatei nicht.

**Warum 114 Positionen und 30 andere Nummern, wenn kein Code anders ist.** Der Übersetzer
nummeriert Lambdas und schreibt Abschnitte in der Reihenfolge, in der er die Datei liest;
an einer Dateigrenze (`#include`) zählt er neu und ordnet anders. Die drei Kontrollen
grenzen das ein: derselbe Stoff in einer Datei, mit geschlossenem und neu geöffnetem
Namensraum, ist vollständig gleich; 21 Kopfdateien ohne jeden Block zeigen dasselbe Bild
wie die Teilung; eine Leerzeile mehr im Original ändert nichts. Ursache ist die
Dateigrenze, nicht der Namensraum-Block und nicht der Code.

### 3. Gebautes Programm — Ausgangsstand gegen Teilung

- Build: Exit 0, kein `[FAIL]`, 212 × `[PASS]`, `[PASS] PE IAT verified clean (0 network
  DLLs)` bei 14 importierten DLLs (alle Windows-Systembibliotheken), `[PASS] Firewall
  check: 0 network sockets`. Größen wie im Ausgangsstand: exe 141.571.368 B, Setup
  164.657.960 B, Lib 17.099.718 B.
- 7 Abschnitte, jeder mit gleicher Größe und gleicher Adresse; `.fptable`, `.rsrc` und
  `.reloc` byteweise gleich.
- Abweichend sind 12 517 von 141 571 368 Bytes (0,00884 %), und jeder ist benannt:

| Stelle | Bytes | Was dort steht |
|---|---|---|
| `.text` | 11 593 (457 Läufe) | 42 Stücke stehen an einer anderen Adresse: 19 Funktionen (13 zusammenhängend im Bereich `0x129e0`–`0x156cb`, gleicher Anfang und gleiche Summe 11 419 Bytes in beiden — innerhalb seiner eigenen Grenzen vertauscht; dazu ein Paar `0x560b0`/`0x56110` und vier Funktionen von 38–41 Bytes bei `0x2279f0`) und 23 Läufe ohne Entlade-Information (kleine Mitglieder der `std::function`-Hüllen von Lambdas). Jeder abweichende Byte liegt in einem Stück mit Zwilling (außerhalb: 0); 858 davon in Adressfeldern, die unter der Verschiebung den Wert der anderen Datei ergeben (818 in 26 Funktionen, 40 in 23 Läufen). |
| Signaturtabelle nach den Abschnitten | 573 (6 Läufe) | die Signatur deckt die Bytes der Datei; alle 573 liegen in der Tabelle |
| `.data` | 238 (22 Läufe) | Buchstaben von 8 umbenannten Lambda-Typen (Typbeschreiber ihrer `std::function`-Hüllen) |
| `.pdata` | 84 (48 Läufe) | 19 Einträge der Funktionen, die woanders stehen; an jeder Stelle steht in der Teilung der Eintrag der abgebildeten Tabelle |
| `.rdata` | 25 (19 Läufe) | 18 Bytes in 14 Zeigern von 4 Sprungtabellen (je 8 Bytes, mit der Bildbasis) auf verschobene Stücke; 5 Bytes in 4 vier Byte langen Adressen an ungerader Stelle (`0x283a8b`–`0x283a9a`; von der Form her eine Zustandstabelle in den Ausnahme-Daten eines Stücks, nicht weiter gelesen); 2 Bytes = der Zeitstempel des Linkens im einzigen Eintrag des Debug-Verzeichnisses (Typ 13) |
| Kopf | 4 (2 Felder) | `TimeDateStamp` (`0x110`) und `CheckSum` (`0x160`) |

- `TimeDateStamp` ist die Uhrzeit des Link-Schritts, kein Inhalt: 12.12.2026 22:27:59 UTC
  im Ausgangsstand, 13.12.2026 00:57:03 UTC in der Teilung (jeweils 23:27:59 und 01:57:03
  MEZ). Die Prüfsumme folgt den Bytes.
- Funktionen mit Entlade-Information (`.pdata`): 5 102 in beiden; die Tabelle des
  Ausgangsstands ist unter der Abbildung die Tabelle der Teilung; Entlade-Information, die
  woanders steht: 0.
- Gerader Durchlauf beider Programme: 589 564 Befehle in beiden, beide enden bei
  `0x23d200`. Die 42 Stücke füllen je Bild 11 928 Bytes in 22 Strecken, die beide Bilder
  teilen. Außerhalb dieser Strecken beginnen und enden alle 586 583 Befehle in beiden
  Bildern an derselben Adresse, und keiner reicht von dort in eine Strecke hinein; 68 von
  ihnen weichen in genau einem Feld von vier Bytes ab — ein Sprung- oder Verweisziel in
  ein verschobenes Stück, und unter der Abbildung steht dort der Wert der anderen Datei.
  Jedes der 42 Stücke liest sich vom eigenen Anfang gleich (Anfang und Länge jeder
  Anweisung).
- Editor-View-Selbsttest: Exit 0, `[PASS] editor view complete`, die 5 Beweisbilder haben
  dieselben sha256-Werte wie im Ausgangsstand.

**Was gemessen ist und was geschlossen wird.** Gemessen: die Zeilen; die Objektdatei
(Abschnitte als Multimenge gleich, 114 Positionen vertauscht, 30 umbenannte Lambda-Typen,
8 Prüfsummen-Einträge, Kontrollen und Mutanten); das gebaute Programm (12 517 abweichende
Bytes, jeder in einem der Felder oben, 0 offen; gerader Durchlauf gleich). Geschlossen
(Argument, kein Maß): der Linker bekommt denselben Stoff in derselben Menge und legt ihn
in der Reihenfolge ab, in der er ihm begegnet — daher stehen Stücke woanders, und die
abweichenden Bytes sind Adressen, Namen und die Signatur. Nicht untersucht: warum der
Übersetzer an einer Dateigrenze anders ordnet (nur *dass* er es tut, an den Kontrollen);
die vier Adressen an ungerader Stelle sind von der Form her eingeordnet, nicht aus einer
Ausnahme-Tabelle abgelesen; Funktionen ohne Entlade-Information zählt der
Funktionsvergleich nicht, sie sind nur durch den geraden Durchlauf und die Aussage
„außerhalb der Stücke: 0" gedeckt.

## Messung (Gate, 12./13.12.2026)

| Lauf | Ergebnis |
|---|---|
| `python scripts/fetch_models.py --verify-only` | Exit 0, `[PASS] All pinned models already present and SHA-256 verified.` |
| `python build_native.py` | Exit 0; kein `[FAIL]`; 212 × `[PASS]`; IAT ohne Netzwerk-DLL; Firewall 0 Sockets |
| `python benchmarks/build_bench.py` | Exit 0 (`bench_eval.exe built`); eine C4996-Warnung (`getenv`) in `privateshot_inference.cpp`, im Ausgangsstand dieselbe |
| `PrivateShot.exe --test-editor-view <Ordner>` | Exit 0, `[PASS] editor view complete`; 5 Beweisbilder, sha256-Gesamtheit wie im Ausgangsstand |
| `python scripts/app_shell_diff.py bdbcfcd --check` | Exit 0 (die Zeile unter Beweis 1) |
| `python -m pytest tests/ -v` | 957 passed, 8 skipped, 0 failed (167,48 s); Ausgangsstand: 862 passed, 8 skipped (161,51 s). Die 95 zusätzlichen sind die Dauerwachen: 5 (Form der Teilung) + 44 (Zeilen-Nachweis) + 46 (Regeln des Lesers). Die 8 Übersprungenen sind dieselben wie im Ausgangsstand |
| `python -m ruff check .` | `All checks passed!` |
| `python -m mypy` | `Success: no issues found in 40 source files` |
| `python scripts/check_public_hygiene.py --history` | 0 Befunde (Arbeitsbaum + Historie von HEAD) |

Die 8 Übersprungenen: vier in `test_binary_spawn.py`, dazu
`test_ink_energy.py::test_terminal_name_survives_fringes`,
`test_privateshot_suite.py::test_lfm_d1_deepscan_ram_pipe_and_offline_lock`,
`test_scroll_capture.py::test_stitcher_selftest_built_here` und
`test_segment_reread.py::test_selftest_reports_complete`.

## Gegenlesung

Zwei unabhängige Gegenlesungen im frischen Kontext (gleiche Modellfamilie, siehe
Grenzen) haben vor dem Endstand folgende Befunde gehabt. Alles ist behoben oder durch ein
Maß widerlegt; jedes ist ein Fall in „Rot vor Grün" oder ein Dauerwachen-Test.

1. Das Skript beachtete Zeilen zwischen dem Block eines Teils und dem Dateiende nicht —
   eine dort eingefügte Anweisung wäre unsichtbar geblieben. Jetzt bricht jede Zeile
   außerhalb des Blocks, die weder Kommentar noch Leerzeile ist, den Lauf ab (Fall 17 und
   die parametrisierten Fälle „Code vor dem Block", „Code nach dem Block", „Makro
   außerhalb des Blocks").
2. Die Einheit selbst war nicht bewacht: Code zwischen zwei Teilen hätte kein Test
   gesehen. Jetzt: `test_the_shell_is_its_parts_and_nothing_else` (Fälle 14–16).
3. Zwei Ausdrücke für die Include-Zeile (im Skript und in den Tests) wären
   auseinandergelaufen. Jetzt: ein einziger `PART_INCLUDE` in `tests/app_source.py`.
4. Die Teile trugen keinen Leit-Kommentar. Jetzt sagt jeder Teil in drei Zeilen, was er
   besitzt und dass er Teil der einen Einheit ist; die Einheit sagt, wohin neuer Code
   gehört und warum der Wächter dort steht.
5. `studio_ui.h` nannte die Schale als Übergabeort. Zwei Kommentarzeilen nennen jetzt den
   Teil (`win32_app_state.h`).
6. Ein Literal, das über den Zeilenwechsel offen ist (Zeichenkette, Roh-Zeichenkette,
   Block-Kommentar), wurde nicht weitergeführt: eine hinter dem Präfix einer
   Roh-Zeichenkette eingefügte Zeile hätte Code werden können. Jetzt führt der Leser den
   Zustand je Zeile (Anfang und Ende) und lehnt eine eingefügte Zeile in einem offenen
   Literal ab.
7. Leerraum nach Python statt nach C++: ein geschütztes Leerzeichen zwischen Code und
   Kommentar ließ eine Zeile als Kommentarzeile durch. Jetzt gelten nur die Leerzeichen
   von C++.
8. Innen und außerhalb eines Blocks statt Blocktiefe: eine zusätzliche Schachtelung
   blieb unbemerkt. Jetzt steht jede Zeile in genauso vielen Blöcken wie vorher.
9. Ein einzelnes CR in einer Zeile und `??` (Trigraph) wurden geraten. Jetzt liest jedes
   Zeilenende als Umbruch, und der Leser sagt, was er nicht liest, statt zu raten.
10. Sechs Sonden-Zeilen (X3, X4, X6, X13, X15, X13b) galten als falsch bestanden unter der
    Annahme, ein Kommentar könne über den Zeilenwechsel aufgehen: ein `/` am Ende einer
    Zeile und ein `*` oder `/` am Anfang der nächsten. Der Übersetzer des Produkts liest
    anders — verglichen als Präprozessor-Text ohne Kommentare, Leerraum vereinheitlicht,
    ist der Text in allen sechs Fällen vor und nach der Änderung derselbe (zwei Token:
    Division und Multiplikation oder Division), und in den drei Kontrollen, in denen der
    Kommentar auf der Zeile der Division beginnt, ist er ein anderer (10 Fälle, 0 falsche
    Erwartungen). Der vorgeschlagene Ausweg — jede Änderung hinter einer Zeile, die mit
    `/` endet, ablehnen — besteht den Nachweis der echten Schale nicht mehr. Die sechs
    Zeilen bleiben deshalb absichtlich bestanden; drei Tests halten das fest, rot gegen
    zwei Kopien, die die Annahme einbauen.

Nach der ersten Gegenlesung noch einmal gemessen: Zeilen-Nachweis, die 23 Rot-Fälle,
Build, Objekt- und Bildebene. Nach der zweiten: die drei Testmodule der Schale, Build,
Selbsttest, Zeilen- und Bildebene und die volle Suite. Die 23 Rot-Fälle wurden seither
nicht wiederholt (die Mutationsläufe ändern den Baum; die Dauerwachen selbst laufen in
jeder vollen Suite grün).

## Grenzen, ehrlich

1. **Eine Übersetzungseinheit, keine 22.** Die Teile sind Kopfdateien der einen Einheit.
   Übersetzungszeit und Bindung bleiben, wie sie waren; ein Teil kann nicht für sich
   übersetzt werden. Das war der Preis für „byteweise und beweisbar".
2. **`win32_wndproc.h` hat 1 464 Zeilen** — eine Funktion. Sie liegt unter der Grenze von
   1 500 und über dem Ideal von 900; die Wache lässt sie nicht weiter wachsen.
3. **Das gebaute Programm ist nicht byteweise gleich** dem Ausgangsstand (12 517 Bytes,
   jeder benannt oben). Die Deutung „der Linker ordnet nur anders" ist ein gestütztes
   Argument; die acht Prüfsummen-Einträge und 30 Lambda-Nummern der Objektdatei sind ein
   gemessener Unterschied, kein Rauschen.
4. **Einmal-Instrumente.** Objekt- und Bildvergleich waren Werkzeuge dieses Laufs und
   liegen nicht im Repo; das Blatt nennt Verfahren und Zahlen. Im Repo bleibt der
   Zeilen-Nachweis mit seinem Leser; er wuchs nach dem ersten Maß (Kommentar am
   Zeilenende, Härtung nach der zweiten Gegenlesung), gedeckt durch rote Kopien, Mutanten
   am echten Schalentext und den Vergleich des gebauten Programms vom Endstand.
5. **Historie:** `git log` und `git blame` sehen ohne `-C` in den Teilen nur den
   Teilungs-Commit. `git blame -C -C -C <Teil>` führt mit dem Standard-Diff 5 066 von
   9 837 Zeilen (51,50 %) in die 21 Commits vor der Teilung zurück; mit
   `--diff-algorithm=patience` (oder `histogram`) sind es 9 544 Zeilen (97,02 %) aus
   23 Commits. Die übrigen 293 Zeilen sind die Hüllen der Teile (Leit-Kommentar,
   Include-Wächter, Namensraum-Block), die Include-Zeilen und Hinweise der Einheit, die
   16 markierten Zeilen und zwei Codezeilen, die neben einer Marke nicht zugeordnet
   werden.
6. **Frische-Wache:** jeder Kopf in `src/native` gilt als Eingabe von App, Setup und Bench.
   Die 21 Teile vergröbern diese Näherung weiter; wer die Frische-Wache sieht, baut die
   Bench neu (`python benchmarks/build_bench.py`).
7. **Wurzel-Dokumente** außerhalb der Pfade dieser Welle: `ARCHITECTURE_NOTE.md` (Stufe 0),
   `CONTRIBUTING.md` und `ROADMAP.md` nennen die eine Datei weiter, das `CHANGELOG` hat
   keinen Eintrag zu dieser Welle. Die Wellenblätter 5 bis 17 nennen sie als historischen
   Befund ihrer Zeit und bleiben richtig.
8. **Gegenlesung:** zwei Durchgänge, jeder unabhängig im frischen Kontext, aber dieselbe
   Modellfamilie — keine Zweitmeinung einer anderen Familie.
9. **Drei Teile tragen zwei Verantwortungen** (bewusst nicht geschnitten, weil jeder
   Schnitt den Code anfasst): `win32_studio_actions.h` besitzt auch den Toast
   (`ShowAppToast`), den `win32_capture.h` zeigt; `win32_image_file_open.h` besitzt auch
   `AdjustUiScale` für Zoom und Mehr-Menü; `win32_menus_dialogs.h` bündelt Dialoge und
   Menüs.
10. **Commit-Wächter des Runners.** Er lehnte die Teilung wegen der 16 Fixture-Zeilen ab;
    die Markierung (Entscheidung 10) folgt dem Beschluss des Orchestrators. Beim Einreichen
    urteilte er einmal über einen veralteten Index: die alten Fassungen wurden mit einem
    Reset der Pfade nur aus dem Index genommen, dann neu gestellt und normal durch den
    Wächter committet. Umgangen wurde er nirgends.
11. **Ein Übersetzer.** Auf dem Rechner steht nur der Übersetzer des Produkts; das Maß zu
    Punkt 10 der Gegenlesung ist an ihm genommen. Die Sprachnorm zählt den Zeilenwechsel
    zum Leerraum zwischen zwei Token, gemessen ist aber nur dieser eine.

## Folgeschritte

- **Fensterprozedur schneiden**, sobald einmal eine Verhaltensänderung an ihr fällig ist —
  nicht in einer Welle, die keine Änderung verspricht.
- **Drei Teile entdoppeln** (Toast, UI-Skalierungsschritt, Dialoge gegen Menüs), ebenfalls
  mit dem ersten Eingriff, der ihren Code berührt.
- **Teile ohne Zustand in eigene Übersetzungseinheiten heben** (`win32_draw_helpers.h`,
  `win32_edge_sliders.h`, `win32_delay_dialog.h` sind Kandidaten): braucht einen
  gemeinsamen Deklarations-Header und eine Änderung an `build_native.py`; der Beweis
  bleibt derselbe Zeilen-Nachweis, solange nur Hüllen entstehen.
- **Historie lesbar machen** (Arbeit des Owners, außerhalb der Pfade dieser Welle): der
  blame-Aufruf mit `--diff-algorithm=patience` gehört in die Beitragshilfe.
- **Wurzel-Dokumente** (Arbeit des Owners, außerhalb der Pfade dieser Welle): die drei
  Verweise oben und ein Eintrag ins `CHANGELOG`.
- **Die 16 Marken bleiben**, solange der Commit-Wächter des Runners an den Fixture-Zeilen
  Anstoß nimmt. Sie überflüssig zu machen hieße, die erdachten Werte der Selbsttests zur
  Laufzeit zusammenzubauen — eine Änderung am Code der Selbsttests, die nicht in diese
  Welle gehört.
