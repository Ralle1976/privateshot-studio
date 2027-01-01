# Welle 24 — Benchmark, Unternehmens-Blaupause und der nächste Kern (Spec-Stufe)

> Protokoll der Spec-Stufe vom 2027-01-01, gelesen am Stand `main` @ `d8b32bb` (135 Commits nach
> `v3.1.0`, alle unveröffentlicht). **Kein Produktcode in dieser Welle.** Sie schärft die Wände
> (`docs/SPEC_WALL.md`, `docs/SPEC_WALL_SESSION.md`, neu `docs/SPEC_WALL_GUARD.md`), die Abnahme
> (`docs/ACCEPTANCE_TESTS.md`), die Blaupause (`DESIGN.md`) und den Rahmenplan (`ROADMAP.md`).
> Der Kern, den sie festlegt — Block P, Dateien mit mehreren Bildern und alles, was nicht geprüft
> war, im Datei-Wächter — wird in der Umsetzungswelle gebaut (Scheiben A9v bis A9d, Issue #65).
> **Stand der Umsetzung (2027-01-01):** der Kern der Scheibe A9a ist gebaut und abgenommen —
> Zählung, Weigerung im Schritt, der schreibt, Tor im Speichern-Dialog
> (`docs/STAGE4_WAVE24_CROSS_AUDIT.md`); A9v, A9b, A9c, A9d und die Messung P15 bleiben offen.
> Sein Gegentest steht in `docs/wave-24-review-privateshot-studio.md`.

## 0. Auftrag und Spannungsfeld

Der Auftrag nannte „Benchmark und Unternehmens-Blaupause“. Das war die Welle 23
(`docs/wave-23-privateshot-studio.md`, 2026-12-29) — und sie ist gebaut: Welle 23a setzte den
Zeichenketten-Katalog (B-6), `F1` (A3), die Tastaturwahl im Overlay (A5a) und die
Betriebsgrenzen (A8); die Abnahme der Welle schloss ihre vier Stufen; die QA-Pakete schlossen
die Issues #54 bis #64. Eine zweite Blaupause derselben Blöcke wäre eine Meta-Welle ohne
Produktfortschritt. Diese Welle leistet drei Dinge:

1. **Den Ist-Stand gegen die Annahmen von Welle 23 prüfen** — was stimmt, was ist Drift (§1).
2. **Die Lücke benennen, die seit jeher besteht und auf keiner Wand stand** — Dateien mit
   mehreren Bildern, Dateien an der Prüfgrenze ohne Fund und Dateien, die sich nicht öffnen
   lassen, im Wächter: Block P (`docs/SPEC_WALL_GUARD.md`).
3. **Die Blaupause um das ergänzen, was der Auftrag „Enterprise“ nennt** — Rollenmatrix,
   Schnittstellen und Versionierung, die Bedrohungsreihen T17 bis T29 (`DESIGN.md`, §3).

Fortschritt wird an ausführbarer Spezifikation gemessen: Block P hat vierundzwanzig
Abnahmezeilen (nach dem dritten Lauf des Gegentests, §9), jede mit dem Selbsttest oder dem
Quelltext-Wächter, der sie liefern wird.

**Auftragsangaben gegen den Baum (2027-01-01)**

| Angabe | Befund |
| --- | --- |
| „Nächster Pflicht-Meilenstein: Wellen 21 und 22 auf `main` konsolidiert“ | erledigt und überholt: Wellen 21, 22, 23a und vier Abnahme-Stufen liegen auf `main`, Stand `d8b32bb` |
| „Fehlende Kernfunktion: Beweisbilder regenerieren, Release nach `v3.1.0`“ | keine Code-Aufgabe, sondern Eigentümer-Schritte am Release-Go (A2, §8); beide öffentlichen Tags gelten weiter als nicht weitergebbar |
| „Produktreife 99 %“ | keine Messgröße des Projekts. Gemessen: öffentliche CI grün, volle Suite grün, 9 Blöcke gebaut, 5 festgeschrieben und nicht gebaut (H, J, K, der Sprachschalter von M, P), 4 offene Issues |
| „Benchmark: ShareX und Greenshot (Datenschutz-Edition)“ | stimmt; erneuert (§2) |

## 1. Ist-Stand (2027-01-01)

### 1.1 Messwerte

| Maß | Wert | Beleg |
| --- | --- | --- |
| Öffentliche CI auf `main` @ `d8b32bb` | grün, beide Jobs (2026-12-31); die fünf Läufe davor ebenso | Workflow-Läufe auf `main` |
| Volle Suite, Linux-Knoten, vor jeder Änderung dieser Welle | 1558 passed, 238 skipped, 37 s; Hygiene-Tor 0 Befunde (Arbeitsbaum und Vorgeschichte), ruff und mypy ohne Befund | dieser Knoten, 2027-01-01 |
| Letzte dokumentierte Suite auf einem Windows-Knoten | 1702 passed, 13 skipped (`71af1a6`) | `CHANGELOG.md` |
| Selbsttest-Schalter der Binärdatei | 19 `--test-*` | `src/native/` |
| Zeichenketten-Katalog | 50 überwachte Dateien, 1830 literale breite Zeichenketten, 5 Einträge ohne Englisch | `tests/test_ui_string_catalog.py` |
| Offene Issues | #65 (Mehrbild-Dateien), #53 (Wiki-Abgleich), #24 (Rest der CLI-Beobachtungen), #4 (winget) | Issues; keine offene Pull-Anfrage |
| Gebaut | A bis E, G, I (A5a), L (A3), N bis auf N4 (A8); vom Katalog die Wächter M1 bis M4 und M6 | `docs/ACCEPTANCE_TESTS.md` |
| Festgeschrieben, nicht gebaut | H, J, K, N4, M5/M7/M8 — und neu P | dieselbe Stelle |

### 1.2 Schieflagen (Befunde dieser Welle)

| # | Schieflage | Folge |
| --- | --- | --- |
| S1 | **Der Wächter liest von jedem Bild genau das erste** (Issue #65, am Code bestätigt: `StreamDocumentPages`, Zweig Bild; der Bild-Anhang einer Mail ebenso). Urteil „sauber“ über die ganze Datei; Ersetzen und Kopie tragen ein Bild | Kernlücke, Leck-Klasse T17 → Block P, A9a |
| S2 | **Dateien mit ungeprüften Teilen und ohne Fund stehen in keiner Liste**: die Liste nimmt nur, was einen Fund hat. Eine PDF mit 51 Seiten ohne Fund in den ersten 50 gilt als sauber | dieselbe Leck-Klasse, auch ohne Mehrbild → Block P, A9b |
| S3 | Die Zahlen des Rahmenplans waren veraltet (121 Commits, 17 Schalter, Stand `3de2b03`) | mit dieser Welle korrigiert |
| S4 | `CHANGELOG.md` nennt die Null-Prüfung von `WM_GETMINMAXINFO` als offen; der Code prüft sie seit `1e1973f`. Einen Quelltext-Wächter dafür gibt es nicht | A1-Rest |
| S5 | Dateien an oder über der Grenze von 500 Zeilen, bevor ein Block sie anfasst: `win32_wndproc.h` 1464 (Deckel des Teilungs-Tests), `dialogs_ui.cpp` 1080, `installer_main.cpp` 867, `main_win32.cpp` 698, `win32_learning_ui.h` 643, `win32_studio_actions.h` 636, `studio_ui.h` 587; im Wächter `file_guard_ui.cpp` 2813 und `file_guard_engine.cpp` 5760 (der Selbsttest-Teil allein rund 1270) | jedes Teilen ist Vorarbeit der Scheibe, die dort anlegt (§6.2) |
| S6 | Die zwei Zeitmessungen von A1 (Start bis aufnahmebereit, Aufnahme bis zur ersten Vorschlagsbox) sind nie gefahren | A1-Rest |
| S7 | Der Wiki-Abgleich (#53) ist seit dem Zusammenschluss von Welle 22 möglich; Hilfe und Wiki nennen die Mehrbild-Grenze nicht | Eigentümer-Schritt; X3 |
| S8 | Der winget-Pull-Antrag zeigt weiter auf `v3.1.0`, das nicht weitergebbar ist | Eigentümer-Schritt am Release-Go |
| S9 | **Eine Datei, die sich nicht öffnen lässt, verschwindet ohne Wort.** Am Code: der Einzelschritt der Prüfung endet ohne Eintrag und ohne Zählung; der Zustand „Fehler“ ist in Aufzählung, Ansichten und Beschriftung vorhanden und wird nie gesetzt | wer sie weitergibt, tut es ohne jedes Zeichen → Block P, A9b (P16) |
| S10 | **Lärmregeln ohne Meldung:** Bilder unter 2 KB, schmaler als 120 px **oder** flacher als 50 px **oder** quadratisch bis 128 px, alles über 80 MB, und jede Datei mit einer Endung außerhalb der versprochenen Formate werden übergangen — kein Eintrag, keine Zahl. Die Regel über die Maße greift auch, wenn das erste Bild einer Datei mit mehreren Bildern winzig ist | die Grenze über 80 MB wird die Klasse „nicht lesbar“ (P16); die übrigen bleiben und werden gezählt („Ohne Urteil“, P7, P17); für Dateien mit mehreren Bildern gilt die Regel über die Maße nicht |
| S11 | **Die Aktionen der Wächter-Liste sind nur mit der Maus erreichbar**; die Liste selbst geht per Tastatur | Haken B-18, nicht Teil von A9 |
| S12 | **Ein zweiter Schreibweg:** der Speichern-Dialog des Editors überschreibt, was der Nutzer wählt — auch die Datei mit mehreren Bildern, aus der das Bild stammt. Das Ersetzen des Wächters prüft Fingerabdruck, Größe und Zeit; der Dialog fragt nur nach | die übrigen Bilder gingen verloren, ohne dass der Wächter es je sagte → Block P, A9a (P20) |
| S13 | **Verdeckte Inhalte** werden nicht gelesen und nicht gezählt: Daten hinter dem Bildende, Metadaten und Vorschaubilder; in einer PDF Kommentare, Formulare, ausgeblendete Ebenen, eingebettete Dateien | nicht gemessen; als Grenze benannt (T24), Mess-Schritt B-17 |

Nicht neu gelesen in dieser Welle und weiter als offen geführt: die Hand-Tests N1, N1b, N2, N3
und N5, die Regel N11, der Ausnahmepfad des Overlays, die Teilung von
`win32_knowledge_pack_reject.h` (318 Zeilen) — alles in `docs/wave-23a-privateshot-studio.md`,
§6, §7 und §9.

## 2. Benchmark (erneut geprüft am 2027-01-01)

Der Vergleich von Welle 23 (§2 dort) gilt unverändert: voraus bei Schwärzung, Export-Tor,
zweiter Lesung, RAM-Nullung und dem Wächter mit Urteilen; seit Welle 23a gebaut sind `F1`, die
Tastaturwahl im Overlay und die Betriebsgrenzen. Offen bleiben die erneute Aufnahme der letzten
Region (H), der Schutz des Vergleichsblicks (J), die Tastatur im Editor (K) und die Sprache (M).
Neu geprüft:

| Fähigkeit | ShareX | Greenshot | PrivateShot |
| --- | --- | --- | --- |
| Werkzeug für die Einzelbilder einer animierten GIF (Zuschneiden, Zusammensetzen) | ja, eigene Anleitung | nicht gefunden | nein — und nicht geplant (kein Videoschnitt, `ROADMAP.md`) |
| Schwärzung über alle Bilder einer Datei | nicht gefunden | nicht gefunden | nicht gebaut; Haken B-15 |
| Urteil über eine Datei („Fund“, „sauber“, „nicht vollständig geprüft“) | nein | nein | ja — für Dateien mit mehreren Bildern falsch (S1, S2), für Dateien, die sich nicht öffnen lassen, stille (S9); Block P |
| Umgang mit einer Datei, die sich nicht öffnen lässt | nicht gefunden | nicht gefunden | heute übergangen ohne Wort; Block P: Eintrag „Nicht lesbar“ mit Grund |

**15-Minuten-Substitutionscheck (2026-12-29 und 2027-01-01, öffentliche Websuche):** Kein
Open-Source-Werkzeug der Benchmark-Klasse erkennt Personendaten in Bildern automatisch. Die
Treffer außerhalb der Klasse — Schwärzer für Dokumente, ein im Browser laufender Schwärzer, ein
Erkennungs-Framework — verbinden weder Aufnahme, Editor, Wächter und Offline-Binärdatei. Gesucht,
nicht installiert: die Aussage stützt sich auf die öffentlichen Beschreibungen, nicht auf einen
Lauf. Die Differenzierung besteht; der Benchmark bleibt ShareX und Greenshot.

## 3. Rollen-Grill (intern gefragt und beantwortet; keine Rückfrage nach außen)

| Rolle | Frage | Antwort | Festgeschrieben |
| --- | --- | --- | --- |
| Produktleiter | Ist eine Datei mit mehreren Bildern ein Randfall? | **Annahme:** nein. Scans und Faxe sind mehrseitige TIFF, animierte GIF sind Alltag; beide Endungen sind versprochene Formate. Eine Häufigkeit wurde nicht gemessen | `docs/SPEC_WALL_GUARD.md`, P |
| Produktleiter | Parität oder eigenes Versprechen? | Eigenes Versprechen: Kein Benchmark urteilt über Dateien, also gibt es kein Paritätsmaß. Das Maß ist die Regel „kein ‚sauber‘ über Ungelesenes“ | ebd., harte Regel 1 |
| Architekt | Alle Bilder prüfen oder nur zählen? | **Zählen für A9:** fail-safe, klein, vollständig prüfbar. Alle Bilder brauchen einen Mehrbild-Export, ein Speicherbudget je Bild und ein eigenes Vorgehen je Bild — Haken B-15, eigene Welle nach einem Spike | §6.1, §7 |
| Architekt | Neues Feld am Eintrag? | Nein. Drei vorhandene Zahlen genügen — Bilder oder Seiten insgesamt, davon ungeprüft, Funde —, dazu das vorhandene Zeichen für Vollständigkeit und der vorhandene Zustand „Fehler“ | §6.1 |
| Architekt | Versionierung? | Nichts Neues an den Schnittstellen: kein Schalter, kein Einstellungsschlüssel, kein Pipe-Befehl, kein Exit-Code. Katalog- und Pipe-Schlüssel kommen additiv dazu; zwei Stellen ändern sich bewusst (Liste und Zusammenfassung), einer wird enger (Schalter „Original ersetzen“), ein Zähler wird genauer (`files_checked`: eine nicht lesbare Datei gilt nicht als geprüft) | §5, `DESIGN.md` §3 |
| Architekt | Wo sitzt die Weigerung? | Im Schritt, der schreibt — nicht am Knopf. Der Knopf zeigt sie nur | Wand, P; Regel 2 |
| Architekt | Zählt der Scan oder der Schritt, der schreibt? | **Beide.** Der Scan zählt für Liste und Zusammenfassung. Der Schritt, der schreibt, liest die Zahl der Datei, die er gerade liest — zwischen Scan und Ersetzen kann die Datei getauscht sein | P9; T23 |
| Architekt | Wo darf der Editor speichern? | Nie über eine vorhandene Datei mit mehreren Bildern, aus keinem Weg des Programms; unter einem neuen Namen immer | P20 |
| Architekt | Daten hinter dem Bildende? | Nicht gelesen, nicht gezählt — als Grenze benannt, nie als geprüft ausgegeben | T24; B-17 |
| UX | Was liest, wer nicht weiß, was eine GIF ist? | Die Zahl und das Wort „Bilder“, nicht der Formatname; der Grund steht neben dem grauen Knopf | Wand, „Was Nutzer sehen“ |
| Security | Ist das Ersetzen ein Leck? | Verlust, nicht Leck — deshalb ist es an einer solchen Datei verweigert, aus der Liste wie aus dem Editor (beides läuft durch denselben Schritt). Das Leck ist das Urteil über das Original. Der Speichern-Dialog des Editors war derselbe Verlust ohne jedes Urteil (S12) | T17 |
| UX | Lärm im überwachten Ordner? | Einmal je Datei und Stand, wie jeder Fund; „Ignorieren“ gilt für die ganze Datei; die Zusammenfassung trennt „Treffer“, „nicht vollständig geprüft“, „nicht lesbar“ und „ohne Urteil“ — eine übergangene Datei steht nicht in der Liste, aber in der Zahl | P7, P12, P17 |
| Architekt | Was heißt „geändert“? | Je Vorgang sein fester Begriff: das Ignorieren endet an anderer Größe oder anderem Schreibzeitpunkt; die Live-Beobachtung meldet bei gleichem Inhalt nicht erneut; der Schritt, der schreibt, verlangt alle drei gleich — so tut es der Code heute | Regel 4 der Wand; P9, P12 |
| UX | Was liest, wer eine Datei nicht öffnen kann? | Ein Eintrag „Nicht lesbar“ mit dem Grund in derselben Liste — kein Fehlerdialog, keine Stille | Wand, „Was Nutzer sehen“; P16 |
| UX | Wie findet der Nutzer die Einträge ohne Fund? | Eine vierte Ansicht „Nicht geprüft“ zeigt nur sie; „Ignorieren“ fasst dort genau sie zusammen — nach einer Rückfrage, die nicht „als unbedenklich“ sagt, denn geprüft wurde nichts (P18). In den drei anderen Ansichten fasst „Ignorieren“ nur Einträge mit Fund — ihre Rückfrage bleibt die heutige und trägt einen Satz über die ungeprüften Teile, sobald einer darunter ist (P18, Entscheidung z) | P18 |
| UX | Der Nutzer will nur das erste Bild behalten? | Er öffnet es im Editor und speichert es unter eigenem Namen; eine Zeile im Editor sagt ihm das, ehe der Rat zum Ersetzen steht | P19, P20 |
| UX | Tastatur, Touch, Barrierefreiheit? | Keine neue Taste, keine neue Geste (Rangfolge der Blöcke I und K unberührt). Das ⚠-Zeichen ist Schmuck; der Satz trägt die Aussage. **Gelesen:** die Liste geht per Tastatur (Pfeiltasten, Bild ↑/↓, Pos1/Ende; Links/Rechts wechseln die Seite); die Aktionen an einem Eintrag sind nur mit der Maus erreichbar (S11) | Haken B-18 |
| QA | Wie wird grün, ohne Windows-Knoten? | Quelltext-Wächter am Linux-Knoten, **geschlossen**: jede Stelle, die ein fremdes Bild für ein Urteil dekodiert, steht auf einer Liste, und jeder Weg, der eine vorhandene Datei überschreiben oder löschen kann, ebenso; eine Stelle außerhalb der Liste ist rot, eine leere Liste auch. Der eigene Lauf über die Blockfolge von GIF und TIFF hat seinen eigenen Test am Linux-Knoten (P1, P2, P21). Die Messungen an den Lesern von Windows laufen im Windows-Job | §6.1 |
| QA | Negativkontrollen? | Eine Datei mit einem Bild; vier Buchstaben des Blocks zufällig in den Bilddaten; ein Fund nur im zweiten Bild; eine winzige gewöhnliche Datei; eine falsche Endung | P2, P4, P5, P17, P22 |
| QA | Was, wenn die Zahl falsch gelesen wird? | Bei GIF und TIFF gilt die größte von drei Zahlen — der eigene Lauf über die Blockfolge und die Zahl je Leser (GDI+, WIC); gibt der eigene Lauf keine Zahl: nicht bestimmbar, nie „sauber“. Restrisiko: ein TIFF, dessen Vorschaubild außerhalb der Kette liegt und das kein Leser zählt — die Abnahme am Windows-Knoten nimmt eine Datei je Format aus einem anderen Werkzeug | §11 |
| QA | Was, wenn der Zähler selbst eine gebrochene Datei liest? | Begrenzter Lauf über die Blockfolge, jede Länge gegen die Dateigröße; das Ergebnis ist eine Zahl oder „unbekannt“ — kein Absturz, kein Hängen, nie eine zu kleine Zahl bei einem unversehrten Bild | P21; T23 |
| Betrieb | Versperrt A9 das Release `v3.2.0`? | Nein. Erscheint es ohne A9, nennt der Release-Text die Grenze (§6.4 i) | §8 |

## 4. Domänen-Landkarte

Die Workflows W1 bis W12 der Welle 23 (§4 dort) gelten unverändert. Neu:

| # | Workflow | Eintritte | Randfälle und Fallstricke | V1 / Haken |
| --- | --- | --- | --- | --- |
| W13 | Datei mit mehreren Bildern im Wächter | Ordner-Scan, Live-Beobachtung, Einzelprüfung, Bild-Anhang einer Mail | GIF mit 51 Bildern (nur gezählt, nicht dekodiert: der Aufwand bleibt je Datei); GIF nur mit Endlos-Schleife und einem Bild; TIFF mit Vorschaubild in den Metadaten; drei Zahlen (eigener Lauf, GDI+, WIC); Bildsteuerungsblock erst nach dem ersten Bilddatenblock (das Vorbild ist ein eigenes Bild); Blocklauf an einer falschen Länge (Zahl unbekannt); winziges erstes Bild; falsche Endung (die Zahl folgt der Signatur, nicht der Endung); WebP ohne Decoder; Datei zwischen Scan und Ersetzen getauscht; Datei hinter dem Bildende mit Müll; ein Fax mit fünf Seiten (der Alltagsfall: ein Eintrag, bearbeitbar ist das erste Bild) | **V1: Block P.** Haken: B-15, B-17 |
| W14 | Dateien an der Prüfgrenze ohne Fund | Liste, Zusammenfassung, Ersetzen, Kopie, Löschen | PDF mit 51 Seiten; Mail mit Anhang, der weder Bild noch PDF ist; Mail mit eingebettetem Bild; Filter; „Ignorieren“; Live-Beobachtung merkt sich den Stand | **V1: Block P** (A9b, A9c) |
| W15 | Release `v3.2.0` | Bau, Beweisbilder, Tag, Pakete, Paket-Verzeichnisse, Wiki | Jeder Schritt ist Eigentümer-Hand; die Beweisbilder entstehen nur auf der Release-Maschine | A2 (§8) |
| W16 | Datei mit mehreren Bildern im Editor | „Bearbeiten“ im Wächter, Öffnen, Ablegen, Speichern-Dialog | die Zeile muss kommen, ehe der Rat zum Ersetzen steht; Speichern auf die Ursprungsdatei verweigert, unter neuem Namen frei; Schnellspeichern schreibt nie über eine vorhandene Datei (eindeutiger Name, Umbenennen ohne Ersetzen) | **V1: Block P** (A9a); B-16 ist damit gebaut |
| W17 | Datei, die sich nicht öffnen lässt | Ordner-Scan, Live-Beobachtung, alle Ansichten, Zusammenfassung | Grund je Fall (beschädigt, gesperrt, leer, geschützt, größer als 80 MB, kein Decoder, Prüfung des ersten Bildes abgebrochen); die Zahl „Geprüft“ nimmt sie nicht auf — heute tut es der Zähler noch; wird sie später lesbar, tritt das neue Urteil an die Stelle — auch ohne Neuschreiben, wenn sie ignoriert war (P24); nur „Ignorieren“, „Löschen“ ist nicht erreichbar | **V1: Block P** (A9b) |
| W18 | Datei ohne jedes Urteil | Ordner-Scan, Zusammenfassung | eine Lärmregel (unter 2 KB, die Maße) oder eine Endung außerhalb der versprochenen Formate (HEIC, AVIF); 300 Fotos einer fremden Endung neben drei PNG: „Geprüft: 3 • Ohne Urteil: 300“; ein Eintrag je Datei wäre der Lärm, den die Lärmregeln vermeiden wollen; die Zahl ändert sich erst mit dem nächsten Scan | **V1: die Zahl „Ohne Urteil“** (A9a zählt, A9b zeigt); kein Eintrag, bewusst |

Getrennt danach: **(A) V1-Kernumfang dieser Welle** ist Block P in den Scheiben A9a, A9b und
A9c, mit der Vorarbeit A9v und dem Dokumentationszug A9d — konkret und vollständig prüfbar
(vierundzwanzig Abnahmezeilen). **(B) Vorbereitete Erweiterungshaken** sind B-15 (alle Bilder
prüfen und exportieren), B-17 (verdeckte Inhalte messen), B-18 (Tastatur für die Aktionen der
Wächter-Liste), B-19 (Cloud-Platzhalter erkennen) und B-20 (ignorierte Dateien wiederfinden).
Die Paritätsblöcke H, J, K und M bleiben der Kern ihrer in Welle 23
festgeschriebenen Scheiben und warten auf den Spike S; diese Welle schreibt sie nicht erneut fest.

## 5. Bedrohungsmodell (Auszug — verbindlich in `DESIGN.md`, §3)

| # | Bedrohung | Gegenmaßnahme | Stand |
| --- | --- | --- | --- |
| T17 | „Sauber“ über eine Datei mit mehreren Bildern; nur das erste war gelesen — und eine Kopie hätte die übrigen stille verloren | Zahl der Bilder im Urteil; nie „sauber“; kein Ersetzen, keine Kopie der Bilddatei; ein Mail-Anhang zählt, die PDF-Kopie sagt je Anhang „1 von N Bildern in der Kopie“; kein Speichern über eine solche Datei | festgeschrieben; A9a; #65 |
| T18 | Ungeprüfte Teile ohne Fund — auch eine Datei, die sich nicht öffnen ließ: sie steht in keiner Liste und gilt als sauber | nicht vollständig geprüfte und nicht lesbare Dateien stehen in der Liste, in jeder Ansicht und in der Zusammenfassung; „Ignorieren“ ist ein ausdrücklicher Entscheid | festgeschrieben; A9b, A9c |
| T19 | Fensternachrichten mit ungültigem Zeiger oder Handle | `WM_GETMINMAXINFO` prüft den Null-Zeiger seit `1e1973f`; das Handle von `WM_DROPFILES` bleibt ungeprüft | teilweise gebaut; Quelltext-Wächter fehlt (A1-Rest) |
| T20 | Schnellspeichern fällt auf den Ordner für temporäre Dateien zurück | das Tor läuft auch dort; der Ort ist nicht der gewählte | benannte Grenze; Entscheidung des Eigentümers (§6.4 f) |
| T21 | Fremder Prozess derselben Sitzung belegt den Mutex: kein Start | keine Daten fließen; Meldung der zweiten Instanz | benannte Grenze |
| T22 | Lernpaket ohne Prüfsumme und Ursprung: eine Änderung innerhalb der Grenzen gilt | Validator (N8, N10); Grenze gemessen | benannte Grenze; Eigentümer |
| T23 | Der Zähler liest unbelesene Bytes: eine abgebrochene Blockfolge, eine Länge über das Dateiende, ein Zählfeld von vier Milliarden | begrenzter Lauf über die Blockfolge; jede Länge gegen die Dateigröße; das Ergebnis ist eine Zahl oder „unbekannt“ — kein Absturz, kein Hängen; ein unversehrtes Bild wird nie zu niedrig gezählt | festgeschrieben; A9a (P21) |
| T24 | Verdeckte Inhalte: Daten hinter dem Bildende, Metadaten und Vorschaubilder; in einer PDF Kommentare, Formulare, ausgeblendete Ebenen, eingebettete Dateien | nicht gelesen, nicht gezählt, als Grenze benannt; die Kopien des Wächters entstehen aus Pixeln oder als neue PDF und tragen nichts davon | benannte Grenze; Mess-Schritt B-17 |
| T25 | „Löschen“ aus dem Menü des Wächters an einer Datei mit mehreren Bildern: keine Zeile sagt, dass Bilder darunter nie geprüft wurden | erlaubt — der Entschluss des Nutzers; die Rückfrage nennt die Zahl, Voreinstellung „Nein“; an einem nicht lesbaren Eintrag bleibt „Ignorieren“ die einzige Aktion | festgeschrieben; A9a (P23) |
| T26 | Eine nicht lesbare Datei wird ignoriert und ist später lesbar, ohne andere Größe oder Schreibzeit: sie bleibt ignoriert und wird nie geprüft | bei jedem Ordner-Scan öffnet der Wächter sie einmal erneut; lässt sie sich öffnen, endet das Ignorieren | festgeschrieben; A9b (P24) |
| T27 | Die Zusammenfassung lässt sich nicht nachrechnen — ignorierte Dateien in keiner Zahl, ein abgebrochener Scan sieht wie ein vollständiger aus | sechs Zahlen mit Rechenvorschrift, „Ignoriert“ neu, Pipe-Schlüssel `files_ignored`, Zusatz „— Scan abgebrochen“ | festgeschrieben; A9b (P7) |
| T28 | Der Ordner-Scan öffnet eine Datei, die ein Synchronisierungsclient nur als Platzhalter hält, und löst ihr Nachladen aus | benannte Grenze — der Wächter lädt selbst nichts; Platzhalter erkennt er nicht | benannte Grenze; Haken B-19 |
| T29 | „Ignorieren“ in „DSGVO-Kontext“, „Harte Daten“ und „Alle“ fasst auch Dateien mit Fund im ersten Bild und nie geprüften weiteren: die heutige Rückfrage nennt alles „unbedenklich“, und die Warnung vor den ungeprüften Bildern verschwindet mit ihr ohne ein Wort | die Rückfrage trägt einen Satz, sobald ungeprüfte Teile darunter sind — die Zahl dieser Einträge und „sie bleiben ungeprüft“; ohne solchen Eintrag bleibt ihr Wortlaut; Voreinstellung „Nein“ | festgeschrieben; A9c (P18) |

**Schnittstellen und Versionierung — additiv, mit bewussten Änderungen an drei Stellen** (verbindlich; die
Rollenmatrix steht in `DESIGN.md`, §3):

| Schnittstelle | Was heute festliegt | Regel |
| --- | --- | --- |
| Kommandozeile | 19 `--test-*`-Schalter, der Paket-Schalter, der Diagnose-Schalter; Exit-Codes 3 (erhöhter Start) und 4 (zweite Instanz) | Ein neuer Schalter bekommt einen neuen Namen; keiner ändert seine Bedeutung. Ein bestehender darf Ausgaben dazubekommen (N9, P) |
| Einstellungsdatei | `schlüssel=wert`-Zeilen: `diag_pipe=`, `quick_pattern=`; `lang=` kommt mit dem Sprachschalter | Ein neuer Schlüssel kommt in Leser und Schreiber zugleich (Regel 6 der Sitzungs-Wand). Ein unbekannter Schlüssel darf das Lesen nicht beenden — Anforderung, am Leser nicht gemessen |
| Diagnose-Pipe | Benutzer-SID, ferne abgewiesen, maschinengebundener Schlüssel; Antworten ohne Text, Bild und Pfad | Die Schlüssel einer Antwort stehen auf einer Liste (N7); ein neuer Schlüssel kommt auf die Liste, bevor er geantwortet wird. **Block P:** `files_unverified`, `files_unreadable`, `files_unjudged` und `files_ignored` kommen additiv dazu; `files_flagged` behält seine Bedeutung; `files_checked` wird bewusst genauer — heute zählt er jede vom Ordner-Scan angenommene Datei, auch eine, die sich nicht öffnen ließ (`++files_checked_` steht vor dem Dekodieren), künftig nur Dateien, von denen etwas geprüft wurde; die gewählte Ansicht wird mit einem eigenen Namen und einer eigenen Nummer gemeldet, die drei bisherigen behalten ihre |
| Lernpaket | Formatname, Gewichte in Grenzen, Regeln ohne rohe Ziffern, keine Wege (N8, N10) | Eine neue Fassung trägt einen eigenen Formatnamen; eine ältere Binärdatei verweigert sie, statt sie falsch zu lesen |
| Zeichenketten-Katalog | `ui::Str(UiKey, …)`, Deutsch, Englisch je Bereich | Ein neuer Schlüssel ist additiv; ein Text darf sich ändern, sein Schlüssel nicht |
| Ausgabe des Wächters | `<Name>_geschwaerzt`, Endung nach der Quelle; die Mail-Kopie ist ein PDF | Die Namensregel bleibt weiter als ihr Schreiber (N9). **Block P:** die Hinweiszeile einer Mail-Kopie sagt je Bild-Anhang „1 von N Bildern in der Kopie“ |
| Schalter „Original ersetzen“ | ersetzt, wenn eingeschaltet und die Datei sich seit der Prüfung nicht geändert hat | **Block P macht ihn enger:** nie an einer Datei mit mehreren Bildern, mit ungeprüften Teilen oder nicht lesbar — die Zahl liest der Schritt, der schreibt |
| Liste und Zusammenfassung des Wächters | Einträge mit Fund; drei Ansichten; zwei Zahlen: „Geprüft“ — ein Zähler des Ordner-Scans — und „Treffer“ — je Ansicht aus der offenen Liste | **Block P ändert sie bewusst:** Einträge mit ungeprüften Teilen oder mit Fehlerzustand kommen dazu, eine vierte Ansicht „Nicht geprüft“, sechs Zahlen (drei je Ansicht aus der Liste, „Geprüft“, „Ohne Urteil“ und „Ignoriert“ aus dem Ordner-Scan), mit Rechenvorschrift (P7). Kein Skript liest die Zusammenfassung heute; die Pipe ist die Maschinenschnittstelle |

Kein Schalter der Kommandozeile, kein Einstellungsschlüssel und kein Exit-Code ändert sich durch
Block P.

## 6. Teil A — V1-Kernumfang: Block P

### 6.1 Ist-Zustand, Datenmodell, Architektur

**Am Code gelesen (`d8b32bb`), kein Schluss aus Texten:**

- `StreamDocumentPages`, Zweig Bild: genau ein `DecodeImageBytesToBGRA`, dann `on_page(0, 1, …)`;
  der Zähler der ungeprüften Teile bleibt 0, das Vollständigkeitszeichen wahr. Eine andere Seitennummer
  heißt „Bilddatei besitzt nur 1 Seite.“
- `DecodeImageBytesToBGRA` öffnet — Windows’ Leser wie GDI+ — nur das erste Bild;
  `GetFrameCount` kommt im Quelltext nicht vor. Der Bild-Anhang einer Mail wird auf demselben
  Weg zu genau einer virtuellen Seite. Das Erzeugen der virtuellen Seiten einer Mail zählt
  Anhänge, die weder Bild noch PDF sind, und Seiten über dem Limit bereits als ungeprüft.
- `ClassifyFileKind` entscheidet die Art nach der Endung, nicht nach der Signatur; am
  Mail-Anhang entscheidet der MIME-Typ. Der Decoder bekommt die Endung als Hinweis.
- Die Aufzählung des Ordners nimmt nur Dateien versprochener Art an, Bilder ab 2 KB, keine über
  80 MB (`ClassifyFileKind` auf den Namen, `sz >= min_sz && sz <= kMaxGuardFileBytes`). Was
  außerhalb liegt, wird nicht gelesen, nicht gezählt — auch nicht die Datei einer fremden Endung.
- Die Liste nimmt nur Einträge mit Fund (`total_redact + total_review > 0`); einen offenen
  Eintrag ohne Fund entfernt sie. Die Zähler ungeprüfter Teile entscheiden dort nicht mit, und
  `MatchesFilterMode` zeigt in allen drei Ansichten nur Einträge mit Fund.
- Lärmregeln: `kMinGuardImageBytes` (2 KB), `IsTinyIconOrThumbnailDimensions` (schmaler als
  120 px **oder** flacher als 50 px **oder** quadratisch bis 128 px), `kMaxGuardFileBytes` (80 MB) —
  jede endet den Einzelschritt ohne Eintrag.
- `++files_checked_` steht vor dem Dekodieren und nur im Ordner-Scan: eine Datei, die sich nicht
  öffnen ließ, zählt heute als „Geprüft“; ein ignoriertes und ein aus der Live-Beobachtung
  geprüftes zählt nicht. „Treffer“ entsteht anders — aus der offenen Liste, je Ansicht, sofort.
- Beim Schreiben verweigert `truncated` (ungeprüfte Teile oder unvollständig) das Ersetzen und
  das Löschen — für Bilder nie erreicht. Davor prüft `RedactAndReplaceFinding` Fingerabdruck,
  Größe und Schreibzeit gegen den Scan; der Bildzweig des Exports schreibt genau ein Bild.
- Der Speichern-Dialog des Editors (`win32_action_dispatch.h`) hat kein solches Tor: er
  überschreibt das gewählte Ziel. Schnellspeichern (`win32_studio_actions.h`) nimmt einen
  eindeutigen Namen und benennt ohne Ersetzen um.
- Die Oberfläche hat Hinweiszeile und Kartenzeile für ungeprüfte Teile schon; sie sagen
  „Seite(n)“. Das Banner des Wächters zur Sitzung (`ApplyGuardFindingPayload`) rät zum Ersetzen
  der Originaldatei. Der Selbsttest hat den Fall einer PDF mit 51 Seiten als Vorbild.

**Datenmodell — kein neues Feld.** Für eine Datei mit N Bildern: Bilder insgesamt = N, davon
ungeprüft = N − 1, Vollständigkeit = nein. Ist die Zahl nicht zu bestimmen: Bilder insgesamt = 0
(heißt unbekannt, nicht leer), davon ungeprüft = 0 (wird nicht aus N geschlossen, ist nie
negativ), Vollständigkeit = nein; die Klammer sagt „Zahl nicht bestimmbar“. Eine Datei, von der
nichts geprüft wurde: der vorhandene Zustand „Fehler“ mit dem Grund; 0 Funde. „Nicht vollständig
geprüft ohne Fund“ ist aus dem Vollständigkeitszeichen und 0 Funden abgelesen — nicht aus einer
Mindestzahl. Die Zahl „Ohne Urteil“ ist ein Zähler der Aufzählung, ohne Eintrag; „Geprüft“ bleibt
ein Zähler des Ordner-Scans, die drei Zahlen der Einträge kommen aus der Liste. Kein neuer
Einstellungsschlüssel.

**Architektur (Naht B-15).** Der Leser, der eine Datei öffnet, sagt, wie viele Bilder sie hat,
solange das Bild offen ist — das Prinzip, das `src/native/image_decode.h` schon für die Größe
trägt. Die Zähl-Funktion wohnt in einer eigenen kleinen Datei neben ihm
(`src/native/image_decode_count.*`) und wird an den zwei Stellen aufgerufen, die ein fremdes
Bild dekodieren (der Bildzweig und der Bild-Anhang). GIF und TIFF werden dreifach gezählt —
der eigene Lauf über die Blockfolge (GIF: die Bildbeschreibungen am Blockanfang, das
Schlusszeichen verlangt; TIFF: die Kette der Verzeichnisse) und jeder Leser für sich (GDI+, WIC,
keiner als Ersatz für den anderen); die größte Zahl gilt, gibt der eigene Lauf keine Zahl:
„nicht bestimmbar“. PNG und WebP zählt die Blockfolge der Datei: PNG das Größere aus der
Zahl im Bildfolge-Block und der Zahl der Bildsteuerungsblöcke, plus eins, wenn der erste
Bildsteuerungsblock erst nach dem ersten Bilddatenblock kommt; Bildsteuerungsblöcke ohne
Bildfolge-Block zählen mit, die erklärte Zahl 0 oder eine über der Zahl der
Bildsteuerungsblöcke gilt als unbekannt; WebP die Zahl der Bildblöcke,
wenn ein Bewegungsblock da ist. Die Signatur der Datei sagt dem Zähler, was er liest. Der Lauf
ist begrenzt: Block um Block, jede Länge gegen die Restgröße der Datei, kein Suchen im
Bilddaten. Die Weigerung steht im Schritt, der schreibt, neben der bestehenden — und liest die
Zahl der Datei, die er gerade liest, aus dem einen Lesen unter dem Schreibschutz, dem auch der
Abdruck entstammt; der Schritt wird aus der Liste und aus dem Editor gerufen
(`CommitEditorSessionAndReplace` ruft `RedactAndReplaceFinding`), ein dritter Weg entsteht nicht.
Die Weigerung am Speicherziel des Editors steht im Speichern-Dialog, vor dem Schreiben. Eine
Datei über 80 MB wird an der Aufzählung erkannt und nicht gelesen: ihr Eintrag „Nicht lesbar“
entsteht aus der Größe. Eine leere Datei versprochener Nicht-Bild-Art wird „nicht lesbar“ mit
dem Grund „Datei ist leer“; ein leeres Bild bleibt unter der Lärmregel. Der Zähler liest
denselben Puffer, aus dem das erste Bild dekodiert wird. Das Löschen aus dem Menü
(`DeleteFinding`) bleibt erlaubt — seine Rückfrage nennt die Zahl der Bilder (P23); eine im
Zustand „nicht lesbar“ ignorierte Datei öffnet jeder Ordner-Scan einmal erneut, die Merkung ist
eine Kennzeichnung am Hash ohne Klartext (P24). Die Zahl „Ohne Urteil“ ist ein Zähler der Aufzählung neben
`files_checked_`. Jede neue Zeichenkette kommt in den Katalog; die
Ratchet-Zahlen von `file_guard_engine.cpp` (375) und `file_guard_ui.cpp` (277) steigen nicht.

**Geschlossene Liste der Stellen** (Quelltext-Wächter `tests/test_guard_multipicture.py`, neu):

| Liste | Heute | Regel |
| --- | --- | --- |
| Stellen, die ein fremdes Bild für ein Urteil dekodieren | zwei: der Bildzweig, der Bild-Anhang | an jeder steht der Aufruf des Zählers; eine Fundstelle außerhalb der Liste ist rot, eine leere Liste auch |
| Wege, die eine vorhandene Datei überschreiben oder löschen können | vier: der Speichern-Dialog des Editors; das Ersetzen des Wächters — aus der Liste und aus dem Editor gerufen, beides läuft durch `RedactAndReplaceFinding`, das bei einer Mail das Original nach der PDF löscht; das Löschen aus dem Menü des Wächters (`DeleteFinding`, ohne Prüfung — Papierkorb oder Überschreiben); die Nachfrage „Original jetzt in den Papierkorb“ nach einer erstellten Kopie — der zweite Aufrufer von `DeleteFinding`, heute nur nach einer vollständigen Kopie (`TruncationNote` leer) | an den ersten beiden steht die Weigerung — im Speichern-Dialog am Ziel, im Ersetzen im Schritt —, am dritten die Rückfrage mit der Zahl, am vierten der Ausstieg vor der Nachfrage an jeder Datei mit ungeprüften Teilen; `DeleteFinding` hat außer dem Selbsttest genau zwei Aufrufer, ein dritter ist rot; im Schritt, der schreibt, steht genau ein lesender Aufruf vor der Weigerung |
| Stellen, die die Art einer Datei bestimmen | drei, alle nach Endung oder MIME-Typ: `ClassifyFileKind` (Ordner-Scan, Einzelschritt, Live-Beobachtung), die Prüfung auf eine Bild-Endung, die Zuordnung MIME-Typ zu Endung am Mail-Anhang | der Zähler folgt der Signatur der geöffneten Bytes, nicht dieser Stellen; die Endung bleibt für die Ausgabe |

**Drei Begriffe von „geändert“, alle drei vorhanden** (am Code): das Ignorieren schlüsselt über
Pfad, Größe und Schreibzeit (`ComputeIgnoreMetadataHash`); die Live-Beobachtung merkt sich den
Inhaltsabdruck der letzten Meldung (`QuickContentFingerprint`) und meldet gleichen Inhalt nicht
erneut; der Schritt, der schreibt, vergleicht alle drei gegen die Prüfung. Block P vereinheitlicht
sie nicht — die Wand sagt jeden genau (Regel 4). Eine im Zustand „nicht lesbar“ ignorierte Datei
öffnet der Ordner-Scan bei jedem Lauf einmal erneut; die Merkung selbst bleibt Größe und
Schreibzeit (P24).

**Selbsttest.** Erweiterung von `--test-file-guard`; die Prüfung steht je Abnahmezeile. Die
Dateien baut der Selbsttest (GIF mit drei Bildern, TIFF mit zwei Seiten, PNG mit Bildfolge-Block,
das PNG mit den vier Buchstaben im Bilddaten-Block, WebP mit Bewegungsblock, die Mails, die
nicht lesbaren Dateien). Neue Dateien: `src/native/file_guard_multipicture_selftest.*`,
`tests/test_guard_multipicture.py`; Build-Liste (`build_native.py`) und die Tabellen der
Teilungs-Tests nehmen sie auf. Die Zeilen: `[PASS] P pictures: …`,
`[PASS] P unverified listed: …`, `[PASS] P replace refused: …`, `[PASS] P no copy: …`,
`[PASS] P mail: …`, `[PASS] P limits listed: …`, `[PASS] P unreadable listed: …`,
`[PASS] P views: …`, `[PASS] P editor hint: …`, `[PASS] P save refused: …`,
`[PASS] P counter robust: …`, `[PASS] P delete asks: …`, `[PASS] P ignored unreadable: …`.

### 6.2 Scheiben

| Scheibe | Was | Eigene Pfade | Beleg | Vorbedingung |
| --- | --- | --- | --- | --- |
| A9v | Vorarbeit, kein Verhalten: der Selbsttest-Teil der Wächter-Engine zieht in eigene Dateien; Engine, Oberfläche des Wächters und `win32_knowledge_pack_reject.h` werden an den Nähten darunter geteilt; die Tabellen der Teilungs-Tests und die Listen des Katalog-Tests nehmen jeden Teil auf | `src/native/file_guard*`, `src/native/win32_knowledge_pack_reject.h` und sein zweiter Teil, `build_native.py`, `tests/test_native_unit_split.py`, `tests/test_ui_string_catalog.py` | Suite unverändert grün; jede Datei, die A9a bis A9c anfasst, liegt unter 500 Zeilen; jeder neue Teil steht auf den Listen des Katalog-Tests | — |
| A9a | Zählung, Urteil, Schreiben — und der Zähler „Ohne Urteil“ in der Engine: P1 bis P5, P9, P10, P13, P15, P17, P19 bis P23 | `src/native/image_decode_count.*`, die Teile der Engine (Lesen, Schreiben) und der Wächter-Oberfläche (Karte, Knöpfe), `ui_strings.*`, `win32_image_file_open.h`, `win32_action_dispatch.h`, `win32_session_tray.h`, `file_guard_multipicture_selftest.*`, `tests/test_guard_multipicture.py` | `--test-file-guard`, Quelltext-Wächter | A9v |
| A9b | Ungeprüfte und nicht lesbare Dateien in der Liste und in der Zusammenfassung — die Zusammenfassung zeigt alle sechs Zahlen: P6 bis P8, P11, P12, P16, P24 | die Teile der Engine (Liste, Ansichten, Mail) und der Wächter-Oberfläche (Liste, Zusammenfassung), `ui_strings.*`, `diag_pipe.cpp`, derselbe Test | wie darüber | A9a |
| A9c | Die vierte Ansicht „Nicht geprüft“ und das gesammelte Ignorieren: P18 | die Teile der Wächter-Oberfläche (Ansicht-Wahl, Aktionen), `ui_strings.*`, `diag_pipe.cpp`, derselbe Test | wie darüber | A9b |
| A9d | Dokumentationszug: Hilfe, Wiki-Sicherheitsseite, beide READMEs, `CHANGELOG.md` | `PrivateShot_Hilfe.html`, `docs/wiki/`, `README.md`, `README.de.md`, `CHANGELOG.md` | X3, `tests/test_wiki_sync.py` | A9a bis A9c auf `main` |
| A1-Rest | Zwei Zeitmessungen ins Protokoll; Satz zu `WM_GETMINMAXINFO` im CHANGELOG; Quelltext-Wächter dafür | Protokoll, `CHANGELOG.md`, `tests/` | X3; zwei Zeilen des Rahmenplans | — |
| A4, A6, A5b, A7b/A7c | Blöcke H, J, K, M — unverändert, Welle 23 §6.1 | unverändert | H1–H10, J1–J6, K1–K6, M2/M5/M7/M8 | Spike S; vorher das Teilen aus der Tabelle darunter |
| A2 | Release `v3.2.0` | Versionen, Manifeste, Beweisbilder | X4, X5 | Go des Eigentümers |

**Teilen vor dem Anlegen (Regel: über 500 Zeilen wird geteilt, ehe neuer Code dazu kommt):**

| Datei | Zeilen | Scheibe | Naht |
| --- | --- | --- | --- |
| `file_guard_engine.cpp` | 5760 | A9v | erst der Selbsttest-Teil (rund 1270) in eigene Dateien hinter `--test-file-guard`; dann die drei Teile, die A9 anfasst: das Lesen (`StreamDocumentPages` samt Bildzweig und Bild-Anhang), die Liste (`ScanSingleFileInternal`, `MatchesFilterMode`, das Ignorieren), das Schreiben (`RedactAndReplaceFinding`, `SaveBGRAToImageFile`). Jeder Teil unter 500 Zeilen. Was A9 nicht anfasst, bleibt stehen und steht weiter in der Tabelle der langen Dateien (S5) |
| `file_guard_ui.cpp` | 2813 | A9v | Zeichnen der Karte und der Liste von den Aktionen; Zusammenfassung und Ansicht-Wahl als eigener Teil; jedes unter 500 |
| `win32_knowledge_pack_reject.h` | 318 | A9v | der Validator von den Meldungen; zwei Teile nach dem Muster der Schale, die Einheit schließt beide ein |
| `win32_wndproc.h` | 1464 | A4, A6, A5b | die Fensterprozedur nach Meldungsgruppen; der Deckel des Teilungs-Tests (`ABOVE_IDEAL`) sinkt mit jedem Teil |
| `dialogs_ui.cpp` | 1080 | A4, A7c | je Dialog |
| `installer_main.cpp` | 867 | A7c (M8) | Seiten des Installers / Antworten |
| `main_win32.cpp` | 698 | A4 | Startpfad und Befehlsverteiler |
| `win32_learning_ui.h`, `win32_studio_actions.h`, `studio_ui.h` | 643, 636, 587 | A5b, A7b | Lern-Dialoge; Befehle der Schale; Kopf- und Werkzeugleiste |

`win32_session_tray.h` (435) und `win32_action_dispatch.h` (377) sind über 300 und unter 500
Zeilen: ein Signal, kein Block. A9a legt dort wenige Zeilen an; werden es mehr als eine Handvoll,
teilt die Scheibe an der Naht (Banner-Zeile des Wächters; Speichern-Dialog).

**Reihenfolge in A9a:** erst `image_decode_count.*` — der eigene Lauf für GIF und TIFF zuerst,
am Linux-Knoten grün — mit dem Selbsttest (P1 bis P4, P21, P22),
dann das Lesen (P5, P17), dann das Schreiben (P9, P10, P13), dann der Editor (P19, P20), zum
Schluss die Messung (P15). P17 liest den Zähler und den Eintrag aus der Engine, nicht aus der
Liste — die Liste zeigt den Eintrag ohne Fund erst mit A9b (P6). Jeder Schritt hält die Suite
grün; nichts wird vor P9 an einer Datei ausgeliefert.

### 6.3 Release-Schnitte

- **`v3.2.0`** — `main` plus A1-Rest, ohne neues Verhalten. A9 kommt hinein, wenn es vor dem Go
  gebaut und abgenommen ist; abgenommen heißt: A9a, A9b und A9c sind gebaut, P1 bis P24 sind
  grün, A9d hat die Doku nachgezogen.
- **`v3.2.1`** — A9, falls es nach dem Go von `v3.2.0` fertig wird; der Release-Text von
  `v3.2.0` nennt dann die Mehrbild-Grenze.
- **`v3.3.0`** — Paritätspaket: Spike S, A4 (H), A6 (J), A5b (K).
- **`v3.4.0`** — Englische Oberfläche (M), unverändert.

### 6.4 Markierte Entscheidungen (mit Vorgabe; abweichen ist eine Zeile)

| # | Entscheidung | Vorgabe | Alternative |
| --- | --- | --- | --- |
| a | Kopie einer Datei mit mehreren Bildern | **keine** — der Nutzer verlöre stille die übrigen Bilder | Kopie des ersten Bildes mit lautem Hinweis (wie bei der PDF mit 51 Seiten) |
| b | Ungeprüfte Dateien ohne Fund in der Liste | **ja**, eigener Zustand „Nicht geprüft“ | nur in der Zusammenfassung zählen — die einzelne Datei bliebe unauffindbar |
| c | PNG mit Bildfolge und WebP mit Bewegung zählen | **ja**, in A9 | nur GIF und TIFF (die Meldung #65 nennt PNG einbildig; eine Bildfolge im PNG-Körper zeigen Browser aber als Film) |
| d | JPEG mit zweitem Bild | **messen, dann entscheiden** (P15) | — |
| e | Der Name „A9“ | Scheibenname wie in Welle 23; die Abnahmezeilen A9 und A10 des Blocks A bleiben, wie sie sind | — |
| f | Schnellspeichern-Rückfall auf den Ordner für temporäre Dateien (T20) | bleibt benannte Grenze; eine Meldung statt des Schreibens wäre Verhalten und ist Entscheidung des Eigentümers — nicht Teil von A9 | unverändert |
| g | Ursprung eines Lernpakets (T22) | bleibt Entscheidung des Eigentümers (Welle 23, §6.4 f) | — |
| h | Regel N11 (portables Profil auf nur lesbarem Medium) | bleibt Entscheidung des Eigentümers (Welle 23a, Grenze 10) | — |
| i | Darf `v3.2.0` ohne A9 erscheinen? | **ja** — die Grenze besteht seit jeher; der Release-Text sagt sie erstmals | Release hält, bis A9 abgenommen ist |
| j | Eine vierte Ansicht „Nicht geprüft“ | **ja** — sonst findet der Nutzer die Einträge ohne Fund nur, indem er „Alle“ absucht | keine vierte Ansicht; jeder Eintrag einzeln ignorieren |
| k | Die Lärmregeln (unter 2 KB, winzige Maße) | **benannt, gezählt, nicht geändert** — die Zahl „Ohne Urteil“ in der Zusammenfassung; bei Dateien mit mehreren Bildern greift die Regel über die Maße nicht. Die Grenze über 80 MB ist keine Lärmregel mehr, sondern die Klasse „nicht lesbar“ | jede übergangene Datei als Eintrag (Lärm im Ordner) |
| l | Der Hinweis im Editor | **mit A9a** (P19), nicht als späterer Haken — ohne ihn rät das Banner zum Ersetzen einer Datei, die der Wächter nie ersetzt | Haken B-16, später |
| m | Speichern des Editors über eine vorhandene Datei mit mehreren Bildern | **verweigert am Ziel** (P20) | nur die Zeile im Editor; der Dialog überschreibt weiter |
| n | Die Zahl im Schritt, der schreibt | **frisch gelesen** (P9) — zwischen Scan und Ersetzen kann die Datei getauscht sein | die Zahl vom Scan |
| o | Dateien, die sich nicht öffnen lassen | **vierte Klasse „nicht lesbar“ in A9b** (P16) — Stille gilt als sauber | weiter ohne Eintrag, nur in der Zusammenfassung gezählt |
| p | Dateien ohne jedes Urteil (Lärmregeln, Endung außerhalb der versprochenen Formate) | **eine Zahl „Ohne Urteil“** in der Zusammenfassung — kein Eintrag je Datei | weiter stille; oder ein Eintrag je Datei (bei 300 Fotos einer fremden Endung: 300 Einträge) |
| q | Was heißt „sauber“? | **jede Bildseite geprüft, nichts gefunden** — Metadaten, Daten hinter dem Bildende und ein zweites Bild im Dateikörper einer JPEG sind benannte Grenzen, nie geprüft | „sauber“ nur mit Zusatz am Eintrag (Lärm an jedem sauberen Eintrag) |
| r | „Ignorieren“ an einem Eintrag mit ungeprüften Teilen | **gilt für die ganze Datei** — aus jeder Ansicht und jeder Zahl der Einträge, bis die Datei sich ändert | nur den Fund ignorieren, die ungeprüften Teile bleiben gelistet |
| s | Die Zahl „Geprüft“ an einer nicht lesbaren Datei | **zählt sie nicht** — `files_checked` wird genauer; heute steht der Zähler vor dem Dekodieren | Zähler unverändert lassen („Geprüft: 8“ neben „Nicht lesbar: 1“ — ein Widerspruch am Bildschirm) |
| t | „Löschen“ aus dem Menü an einer Datei mit mehreren Bildern | **erlaubt, mit der Zahl in der Rückfrage** (P23) — der Entschluss des Nutzers, die ganze Datei zu vernichten | auch das Löschen verweigern: ein Eintrag, an dem nur „Ignorieren“ bleibt, obwohl der Nutzer die Datei loswerden will |
| u | Eine nicht lesbare Datei wird ignoriert und ist später lesbar | **das Ignorieren endet, sobald sie sich öffnen lässt** — der Ordner-Scan öffnet sie bei jedem Lauf einmal (P24) | Ignorieren gilt bis zur Änderung von Größe oder Schreibzeit — die Datei bliebe ungeprüft, obwohl sie lesbar ist |
| v | Die Zahlen der Zusammenfassung | **sechs, mit Rechenvorschrift** (P7): „Ignoriert“ kommt dazu; Geprüft + Nicht lesbar + Ohne Urteil + Ignoriert = angetroffene Dateien ohne die eigene Ausgabe | fünf Zahlen; ignorierte Dateien stehen in keiner Zahl |
| w | Die Zahl im Schritt, der schreibt — und beim Scan | **aus dem einen Lesen** (P9, P13): Zahl und Abdruck unter dem Schreibschutz; der Zähler liest den Puffer, aus dem das erste Bild dekodiert wird | ein zweites Lesen für die Zahl — ein weiterer Zeitpunkt, zu dem die Datei wechseln kann |
| x | GIF und TIFF | **dreifach gezählt** — der eigene Lauf über die Blockfolge und jeder Leser für sich; die größte gilt; der eigene Lauf ohne Zahl: „nicht bestimmbar“ (P1, P2, P21) | nur die Leser fragen — auf dem Linux-Knoten nicht entscheidbar, und die Unabhängigkeit der beiden Stapel ist nirgends zugesichert |
| y | „Ignorieren“ in der vierten Ansicht | **Rückfrage ohne „als unbedenklich“**; sie nennt die Zahl derer mit Fund im ersten Bild und der nicht lesbaren, Voreinstellung „Nein“ (P18) | die heutige Rückfrage — sie nennt alles „unbedenklich“, was gerade ungeprüft ist |
| z | „Ignorieren“ in den drei anderen Ansichten, sobald ein gebündelter Eintrag ungeprüfte Teile hat | **die heutige Rückfrage plus ein Satz über diese Einträge** („Davon %d mit Bildern oder Teilen, die nie geprüft wurden — …“), nur dann; Voreinstellung „Nein“ (P18) | die heutige Rückfrage unverändert — sie nennte auch Dateien mit nie geprüften Bildern „unbedenklich“ und ließe die Warnung ohne Wort verschwinden |
| aa | Die Nachfrage „Original jetzt in den Papierkorb“ nach einer erstellten Kopie — ein zweiter Aufrufer des löschenden Schritts | **auf der geschlossenen Liste, als vierter Weg**; an einer Datei mit ungeprüften Teilen erscheint sie nie — es gibt keine Kopie, oder die Meldung „Kopie erstellt (unvollständig)“ steht statt ihrer (P23) | die Liste mit drei Wegen — ein Aufrufer des löschenden Schritts stünde auf keiner Liste |
| ab | Die nummerierten Regeln der Wand und ihre Abnahmezeilen | **jede Regel nennt ihre Zeilen in Klammern; ein Test liest die Wand** | die Zeilen stehen nur in Tabelle P — ob jede Regel eine hat, wäre nur von Hand nachzusehen |
| ac | Wege, die nie über eine Datei des Nutzers schreiben — und das Ziel einer Kopie | **als Nicht-Mitglieder neben der Liste genannt**, samt dem Wortlaut der Nachfrage nach einer Kopie: Schnellspeicherung, Löschen einer vorläufigen Datei, eigene Dateien des Programms, Kopie unter ` (2)`, ` (3)` … | die Liste ohne ihre Nicht-Mitglieder — zwei frische Leser prüften sie am Schnellspeichern und am Kopierziel und fanden kein Wort |

## 7. Teil B — Erweiterungshaken

- **B-15 — Alle Bilder prüfen und exportieren.** *Der Alltagsfall steht dahinter:* ein
  mehrseitiges Fax oder Scan bekommt von Block P nur den Eintrag — bearbeitet wird das erste
  Bild. Die Zähl-Funktion von A9 ist die Naht: Ein
  Loop über die Bilder ruft je Bild dieselbe Kette (Lesen → Boxen → Schwärzen); der Export
  braucht einen Mehrbild-Schreiber (Windows’ Encoder für GIF und TIFF) und ein Speicherbudget
  (nicht alle Bilder gleichzeitig im RAM: lesen, schwärzen, schreiben, nullen — je Bild). Ein
  Spike vorher misst: Dauer und RAM für eine GIF mit 200 Bildern, was der Encoder erhält
  (Farbtiefe, Verzögerung, Endlos-Schleife) und was nicht. Die JPEG-Messung (P15) gehört dazu.
- **B-16 — Hinweis im Editor: mit A9a gebaut** (P19; `docs/SPEC_WALL_GUARD.md`, „Bearbeiten“).
  Was bleibt: die Zeile für eine PDF mit Seiten über dem Limit, die der Editor nicht öffnet —
  kein Weg, kein Text.
- **B-17 — Verdeckte Inhalte messen.** Ein Mess-Schritt ohne Verhalten baut je Fall eine Datei
  (Daten hinter `IEND`, ein TIFF mit Vorschaubild, eine PDF mit Kommentar, mit Formular, mit
  ausgeblendeter Ebene, mit eingebetteter Datei) und hält fest: was der Zähler sieht, was die
  Kopie des Wächters trägt, was der Renderer von Windows anzeigt. Erst das Ergebnis entscheidet,
  ob ein Hinweis nötig ist (T24).
- **B-18 — Tastatur für die Aktionen der Wächter-Liste.** Die Liste geht per Tastatur; die
  Aktionen an einem Eintrag (Kopie, Ersetzen, Ignorieren, Bearbeiten, Löschen) sind nur mit der
  Maus erreichbar (S11). Ein Tastenbefehl je Aktion dockt an denselben Befehl an, den die Maus
  ruft — kein zweiter Pfad. Gehört in die Rangfolge der Blöcke I und K.
- **B-19 — Cloud-Platzhalter erkennen.** Der Ordner-Scan öffnet jede Datei versprochener Art —
  auch eine, die ein Synchronisierungsclient nur als Platzhalter hält; das Öffnen lässt der
  Client sie nachladen (T28). Der Wächter lädt selbst nichts. Ein Mess-Schritt an einem Rechner
  mit „Dateien bei Bedarf“ steht davor: das Attribut für Platzhalter bleibt auch nach dem Laden
  gesetzt, am Attribut allein ist der Zustand nicht ablesbar.
- **B-20 — Ignorierte Dateien wiederfinden.** Die Zahl „Ignoriert“ der Zusammenfassung zählt sie;
  eine Ansicht „Ignoriert“ mit „Zurückholen“ wäre ein eigener Schnitt an der Liste und an der
  Merkung (§11, Grenze 11).
- **Nicht vorbereitet (bewusst):** ein Wächter für Office-Dokumente und Archive (außerhalb der
  versprochenen Formate); ein Video- oder GIF-Schnitt (Non-Goal); Rollen- oder
  Mandanten-Modelle (keine Fläche — `DESIGN.md`, §3).

## 8. Release `v3.2.0` — Schritte (alle nach dem Go des Eigentümers, außer Schritt 1)

1. A1-Rest auf `main`: die zwei Zeitmessungen ins Protokoll der Umsetzung, der Satz zu
   `WM_GETMINMAXINFO` im CHANGELOG, der Quelltext-Wächter dafür.
2. A9, falls vor dem Go abgenommen — dann schließt der Release `#65`; erscheint `v3.2.0` ohne
   A9, nennt der Release-Text die Mehrbild-Grenze.
3. Version an jeder Stelle, die ein Test vergleicht; `[Unreleased]` wird `[3.2.0]`.
4. Beweisbilder auf der Release-Maschine regenerieren (`check_showcase_freshness.py`: byte-identisch
   zur Binärdatei).
5. `scripts/release_readiness.py` meldet GO; Tag; Setup-EXE, portables ZIP, `SHA256SUMS.txt`.
6. Release-Text: beide älteren Tags nicht weitergebbar; Fehlerberichte für PrivateShot
   unterdrücken; die Mehrbild-Grenze, falls A9 nicht enthalten ist.
7. winget: den offenen Antrag auf `v3.1.0` schließen und das Manifest `3.2.0` einreichen (#4);
   Scoop-Manifest; Wiki aus `docs/wiki/` abgleichen (#53).
8. Video-Assets und Start (`docs/launch/`).

## 9. Kontextblinder Gegentest

Zwei Leser mit frischem Kontext sollten die Spezifikation der ersten Fassung lesen — die drei Wände,
die Abnahmezeilen P und §6 dieses Protokolls — ohne Quelltext. Jeder Befund wurde am Code
nachgelesen, bevor er übernommen oder abgelehnt wurde; Befunde, die sich am Code nicht
bestätigten, stehen als abgelehnt mit der Stelle. Der Lauf kam unvollständig: ein Leser
lieferte seinen Bericht ohne die ersten Zeilen, der zweite kam nicht zum Lesen und wurde
gestoppt; ein zweiter Anbieter stand auf diesem Knoten nicht zur Verfügung. Die übernommenen
Befunde stammen aus einem Bericht und aus eigenem Nachlesen am Code.

**Zweiter Lauf, überarbeitete Fassung:** ein Leser mit frischem Kontext, nur Lese-Rechte, ohne
Quelltext, rund elf Minuten. Urteil: „freigegeben mit Auflagen“ — acht Befunde (A1 bis A8), sieben
davon Auflagen. Jeder wurde am Code nachgelesen, bevor er übernommen wurde. A1 („Ersetzen“ im
Editor als möglicher dritter Schreibweg) bestätigte sich nicht: `CommitEditorSessionAndReplace`
ruft `RedactAndReplaceFinding`, denselben Schritt wie die Liste — die Wand sagt es jetzt
ausdrücklich. A7 fand eine Regel, die der Code nicht hielt: „Geändert“ hatte drei Bedeutungen,
die Wand eine. A4 fand einen Fehler im Abnahmetext selbst: die PNG-Datei von P3 war nach dem
Format unzulässig gebaut. Zahlen, Befunde und Fundstellen beider Läufe:
`docs/wave-24-review-privateshot-studio.md`.

**Was der Gegentest änderte** (alle in dieser Fassung): die vierte Klasse „nicht lesbar“; die
Zahl im Schritt, der schreibt; die Weigerung am Speicherziel des Editors; der Hinweis im Editor
als Teil des Kerns; die vierte Ansicht; die Zählregel für einen Bildsteuerungsblock hinter dem
ersten Bilddatenblock; die Art nach Signatur; die geschlossenen Listen im Quelltext-Wächter; die
Bedrohungen T23 und T24; die Haken B-17 und B-18. Aus dem zweiten Lauf: die fünfte Zahl „Ohne
Urteil“ für Dateien ohne jedes Urteil; „sauber“ definiert als jede Bildseite geprüft; die Grenzen
JPEG (zweites Bild im Dateikörper) und TIFF (Vorschaubild) benannt; die drei Begriffe von
„geändert“; „Ignorieren“ gilt für die ganze Datei; die Zahlen je Ansicht und die zwei aus dem
Ordner-Scan; 80 MB wird die Klasse „nicht lesbar“ statt einer Lärmregel; der fünfte Grund
„Prüfung des ersten Bildes abgebrochen“; `files_checked` wird genauer; der Alltagsfall Fax.

**Dritter Lauf — ein anderer Anbieter (2027-01-01):** zwei Leser mit
frischem Kontext und ohne Quelltext (einer als Chef-Architekt eines feindseligen
Enterprise-Kunden, einer als QA), ein Leser mit Quelltext über die Wege, die dekodieren und
schreiben, und eine kalibrierte Messung an denselben drei Dateien, vorher und nachher. Urteil über
die eingegebene Fassung: **zurückgewiesen** — beide blinden Läufe. Zehn Befunde bestätigten sich am
Code und sind eingezogen: das Löschen aus dem Menü als dritter zerstörender Weg (P23); die im
Zustand „nicht lesbar“ ignorierte Datei, die nie zurückkommt (P24); die Zusammenfassung ohne
Rechenvorschrift (sechs Zahlen, „Ignoriert“ neu); das zweite Lesen für Zahl und Abdruck; die
Unabhängigkeit zweier Leser, die niemand verbürgt (der eigene Lauf für GIF und TIFF, am
Linux-Knoten prüfbar); das erste Bild einer animierten WebP; die Gründe „gesperrt“ und „leer“;
die Rückfrage des gesammelten Ignorierens; Regel 6 an den Zeilen des Selbsttests;
Cloud-Platzhalter als Grenze (T28, B-19). **Gegenlesung der geschärften Fassung:** fünf frische
Leser ohne Vorgeschichte, je mit einer engen Frage. Vier verwarfen sie — je mit einem
Kandidaten: die Nachfrage nach einer erstellten Kopie als vierter Weg der geschlossenen Liste
(Entscheidung aa); die Rückfrage der drei anderen Ansichten, die ungeprüfte Teile „unbedenklich“
nennt (T29, Entscheidung z); Regeln ohne Verweis auf ihre Abnahmezeilen (Entscheidung ab);
dann die Nicht-Mitglieder der Liste und der Wortlaut jener Nachfrage, die nur im Quelltext
standen (Entscheidung ac), und eine Unstimmigkeit zwischen Wand und Abnahme, die die Schärfung
selbst eingeführt hatte. Der fünfte Durchgang nannte keinen Weg, keine Zahl, keine Rückfrage:
„frei für die Umsetzung“. **Messung** (fünf Ja/Nein-Fragen, 0 bis 1): vorher 0,0006 bis 0,0064,
nachher 0,9978 bis 0,9995. Die Skala „Reifegrad von 1 bis 10“ trennt nicht (0,98 gegen 0,99)
und gilt nicht als Beleg. Befunde, Fundstellen, abgelehnte Vorschläge, vier Linsen und die
Grenzen der Messung: `docs/wave-24-review-privateshot-studio.md`, Teil 3.

## 10. Reflexion — vier Linsen

| Linse | Frage | Befund | Folge |
| --- | --- | --- | --- |
| Experten | Würde das ein langer Praktiker so bauen? Ist es zu groß? | Zählen statt lesen ist der kleine Weg. Die Vorarbeit A9v (zwei lange Dateien teilen) ist der größte Posten der Welle und bringt kein Verhalten — aber die Regel des Projekts ist eindeutig, und ohne sie landet der Zuwachs in Dateien mit 5760 und 2813 Zeilen | A9v bleibt eigener Zuschnitt mit eigener Abnahme (Suite unverändert grün); A9a beginnt erst danach |
| Blind spots | Was fehlte in der ersten Fassung? | Dateien, die sich nicht öffnen lassen (S9); der zweite Schreibweg (S12); Daten hinter dem Bildende (S13); der Zähler selbst als Angriffsfläche (T23); die Lärmregeln an einer Datei mit mehreren Bildern (P17); die Art nach der Endung (P22); Tastatur (S11) | alle in dieser Fassung: Klassen, Zeilen, Haken |
| Nah, mittel, fern | Code, Architektur, System? | **Nah:** die zwei Aufrufstellen und die zwei Schreibwege. **Mittel:** kein neues Feld, keine neue Schnittstelle; zwei bewusste Änderungen an Liste und Zusammenfassung. **Fern:** das Release `v3.2.0` hängt nicht an A9 (i); die Doku folgt mit A9d; die Grenzen stehen in der Wand, nicht nur im Protokoll | — |
| Advocatus Diaboli | Warum scheitert der Plan? | **(1)** Der Zähler zählt eine GIF zu niedrig, die beide Leser falsch lesen — das Urteil hieße „sauber“ über gelesenen Bildern. Dagegen: die größere Zahl zweier unabhängiger Leser, und der Hand-Test mit fremden Werkzeugen je Format. **(2)** A9v wird zur Monster-Scheibe und A9a beginnt nie. Dagegen: A9v teilt nur die drei Teile, die A9 anfasst. **(3)** Die vierte Ansicht verwirrt, weil „Alle“ dasselbe zeigt. Dagegen: „Alle“ bleibt die vollständige Liste; „Nicht geprüft“ ist der Filter für die Sammel-Aktion. **(4)** Nutzer gewöhnen sich an „Ignorieren“ in der neuen Ansicht und übersehen einen Fund in einer anderen. Dagegen: in den drei anderen Ansichten fasst „Ignorieren“ nur Einträge mit Fund — die Entscheidung bleibt je Eintrag sichtbar | (1) Restrisiko in §11; (2) bis (4) in der Wand |
| Advocatus Diaboli, zweiter Lauf | Was übersah die erste Kritik? | **(5)** 300 Fotos einer fremden Endung neben drei PNG: „Geprüft: 3 • Treffer: 0“ — die Zahl „Ohne Urteil“ sagt es künftig. **(6)** „Geprüft: 8 • Nicht lesbar: 1“ am selben Bildschirm — der Widerspruch trieb Entscheidung s. **(7)** Wer in „Nicht geprüft“ einmal gesammelt ignoriert hat, findet die Dateien nicht wieder (Grenze 11). **(8)** Ein Fax mit fünf Seiten bleibt ein Eintrag: Block P zeigt die Lücke und schließt sie nicht — B-15 ist der nächste Kern | (5) P7, P17, P18; (6) §5, Entscheidung s; (7) Wand, bekannte Grenzen; (8) `ROADMAP.md`, Punkt 2 |
| Vier Linsen, dritter Lauf | Was sah die Schärfung selbst über? | **Experte:** der eigene Lauf über die Blockfolge ist keine doppelte Arbeit — er ist der Teil, der ohne Windows baut. **Blind spots:** der abgebrochene Scan; Klartext in der Einstellungsdatei; `[SKIP]` als Scheinbeleg. **Nah, mittel, fern:** eine Datei, zwei Rückfragen, eine Kennzeichnung; ein additiver Pipe-Schlüssel, eine sechste Zahl, drei Wege in der geschlossenen Liste; Cloud-Platzhalter sind eine Aussage über einen Synchronisierungsclient, gemessen erst an einem Rechner mit einem solchen. **Advocatus Diaboli:** (9) ein TIFF-Vorschaubild außerhalb der Kette, das kein Leser zählt; (10) „Ignoriert“ ändert sich erst mit dem nächsten Scan; (11) die Rückfrage des Löschens wird weggeklickt; (12) die Frage nach einem Weg außerhalb der Liste zahlt einen Kandidaten aus, solange einer unbenannt ist — Schnellspeicherung und Kopierziel standen im Quelltext, nicht in der Wand | alle vier in `docs/wave-24-review-privateshot-studio.md`, Teil 3.4 |

## 11. Grenzen dieser Welle

1. **Kein Windows-Knoten.** Nichts von Block P wurde gemessen; was die Decoder von Windows für
   GIF, TIFF, PNG mit Bildfolge, WebP mit Bewegung und JPEG mit zweitem Bild melden, ist offen
   bis zum ersten Lauf des Selbsttests (P1 bis P3, P15).
2. **Der gegenteilige Beweis fehlt am Lauf:** S1, S2, S9, S10 und S12 sind am Code gelesen
   (jeweils an der Stelle, die das Verhalten trägt), nicht an einer Datei reproduziert — die
   Repro-Schritte für S1 stehen in #65; die übrigen entstehen mit dem Selbsttest.
3. **Der Substitutionscheck war eine Suche**, kein Installieren und Laufen.
4. **Nicht neu gelesen:** die Hand-Tests der Welle 23a, N11, der Ausnahmepfad des Overlays und
   die Teilung von `win32_knowledge_pack_reject.h` — geführt als offen, nicht behauptet als offen.
5. **Die Häufigkeit** mehrbildiger Dateien im Zielkontext ist eine Annahme (§3).
6. **Der Gegentest lief unvollständig** (§9): im ersten Lauf ein Bericht ohne Anfang und ein
   Leser ohne Bericht. Der zweite Lauf (ein Leser) las die überarbeitete Fassung vollständig;
   seine acht Befunde sind eingezogen. Der dritte Lauf (zwei Leser eines anderen
   Anbieters ohne Quelltext, ein Lauf mit Quelltext) las die Fassung danach und wies sie
   zurück; die zehn bestätigten Befunde sind eingezogen. Die geschärfte Fassung lasen danach
   fünf frische Leser mit einer engen Frage (Weg, Zahl, Rückfrage, Urteil) — nicht mit dem
   offenen Auftrag der ersten Läufe; ein sechster mit offenem Auftrag scheiterte zweimal am
   Denkbudget des Dienstes. Die kalibrierte Messung stammt vom Verfasser der Schärfung: ihre
   fünf Fragen spiegeln seine eigenen Schärfungen, ihre Antworten liegen am Deck, und die Skala
   trennt nicht (Teil 3.5 der Review).
7. **Nicht gemessen:** ob der Decoder von Windows das Vorschaubild eines Foto-TIFF mitzählt (P2,
   Hand-Test); was ein JPEG mit zweitem Bild meldet (P15); ob der Renderer von Windows
   Kommentare in einer PDF anzeigt (B-17); wie eine Mail mit eingebettetem Bild (Content-ID)
   heute behandelt wird — im Quelltext keine Stelle dafür gefunden, P11 (c) macht es zur Messung.
8. **Zeilenzahlen der Tabelle in §6.2** gelten am `d8b32bb`; sie driften mit jedem Commit, die
   Regel (Teilen vor dem Anlegen) nicht.
9. **CHANGELOG, Hilfe, READMEs und Wiki** sagt diese Stufe nicht — es sind keine
   Spezifikationsdateien; was nach A9 dort fällig wird, steht in X3 und gehört A9d.
10. **Ein Restrisiko bleibt, kleiner als nach dem zweiten Lauf:** ein TIFF, dessen Vorschaubild
    außerhalb der Kette der Verzeichnisse liegt und das kein Leser zählt, heißt „sauber“. Bei
    GIF, PNG und WebP zählt der eigene Lauf die Blockfolge selbst — ein Leser, der weniger
    sieht, ändert die Zahl nicht mehr (die größte gilt). Getrennte Stapel sind dabei keine
    Zusicherung: dass GDI+ und WIC keinen Lesecode teilen, verbürgt niemand. Die Abnahme am
    Windows-Knoten (Hand-Test mit fremden Werkzeugen, Mess-Schritt B-17) ist der Rahmen, in dem
    es gemessen wird — ausgeschlossen ist es nicht.
11. **Ignorierte Dateien sind nicht wiederzufinden** — in keiner Ansicht, bis sie sich ändern;
    seit dem dritten Lauf zählt sie die Zahl „Ignoriert“ der Zusammenfassung (P7), und eine im
    Zustand „nicht lesbar“ ignorierte Datei kehrt zurück, sobald sie sich öffnen lässt (P24).
    Das Fehlen einer Liste gilt heute schon für Funde; bei einer Datei mit ungeprüften Bildern
    wiegt es schwerer, weil nichts mehr an sie erinnert. Benannt in der Wand, nicht geändert:
    eine Ansicht „Ignoriert“ ist Haken B-20.
12. **Die Zahl „Geprüft“ weicht vom heutigen Zähler** (`files_checked`): heute zählt er jede
    angenommene Datei, auch eine, die sich nicht öffnen ließ. Die Änderung ist bewusst (§5,
    Entscheidung s); ein Skript, das `files_checked` gegen die Zahl der Dateien im Ordner hält,
    bekommt ab A9b eine kleinere Zahl, wenn nicht lesbare Dateien dabei sind.
13. **Der Subagent einer zweiten Familie startete nicht:** sein Anbieter ist auf diesem Knoten
    nicht registriert. Der Familienwechsel kam über drei Läufe eines anderen Anbieters — zwei
    ohne Quelltext, einer mit eng gestellten Pfaden — und über die kalibrierte Messung.
14. **Cloud-Platzhalter sind nicht gemessen** (T28): dass das Öffnen einer Datei in „Dateien bei
    Bedarf“ den Client zum Nachladen bringt, ist gelesen, nicht am Wächter gesehen. Die
    Aufzählung überspringt Unterverzeichnisse mit `FILE_ATTRIBUTE_REPARSE_POINT`, prüft Dateien
    aber auf kein Attribut — ein Platzhalter in einem gescannten Ordner wird geöffnet.
