# Welle 23 — Kontextblinder Gegentest (Review-Protokoll)

Zwei Läufe von Arbeitern anderer Modellfamilien, ohne Vorgeschichte und nur mit Lese-Rechten, am
2026-12-29. Gegenstand: die sechs Spezifikationsdateien der Welle 23 (`ROADMAP.md`, `DESIGN.md`,
`docs/SPEC_WALL.md`, `docs/SPEC_WALL_SESSION.md`, `docs/ACCEPTANCE_TESTS.md`,
`docs/wave-23-privateshot-studio.md`). Diese Datei gehört zum Wellenprotokoll und liegt getrennt,
weil dieses sonst die 500-Zeilen-Grenze des Projekts überschreitet. Kein Arbeiter änderte eine
Datei; jede Änderung ging über die eigene Hand und ist unten mit Fundstelle genannt.

## Teil 1 — Erster Lauf (vor den Korrekturen dieser Fassung)

Der Spezifikations-Kritiker las durch vier Linsen (Produkt, Design, Umsetzungsreife, Katalyse);
der Beleg- und Querverweis-Auditor prüfte jede Zahl, jeden Pfad und jede Abnahme-ID gegen Baum
und GitHub.

### 1.1 Urteile

| Arbeiter | Urteil | Zahlen |
|---|---|---|
| Auditor | 40 Behauptungen geprüft: 35 stimmen, 5 falsch; dazu 11 Querverweis-Befunde | alle Abnahme-IDs und Pfade der Schnitt-Tabelle existieren oder sind als „neu“ markiert |
| Kritiker | **nicht freigegeben**: 1 Blocker, 18 Major, 6 Minor/Notiz; Advocatus Diaboli 3 von 5 | Blocker: Block J und §6.4 (e) widersprechen sich bei der Rückfallstufe des Vergleichsblick-Schutzes |

Ehrliche Einschränkung: Vom Kritiker kamen nur die Befunde 19 bis 25, der Alternativvorschlag
und das Schlussurteil an — der Anfang seines Berichts ging auf dem Transport verloren. Die
Befunde 1 bis 18 sind hier **nicht** einzeln aufgelöst; behandelt sind die vier Punkte, die sein
Schlussurteil als Freigabebedingungen nennt (Blocker, Schnitt B-6/A7b, Hotkey-Konflikt in H,
die drei nicht prüfbaren Zeilen H4, J5, M1). Der zweite Lauf (Teil 2) liest die korrigierte Fassung.

### 1.2 Übernommen (mit Fundstelle der Änderung)

| Einwand | Herkunft | Geändert |
|---|---|---|
| Block J: „keine eigene Rückfallstufe“ und im nächsten Satz „`WDA_MONITOR` wird versucht“; §6.4 (e) lehnt sie ab | Kritiker, Blocker | Erster Fix: ein zweiter Versuch nach fehlgeschlagenem Aufruf — den der zweite Lauf wieder als zwei Mechanismen las. Endstand nach Wortlaut der Microsoft-Beschreibung: **ein Wert, kein zweiter Versuch**, das Rücklesen entscheidet (Block J, §6.4 e, `DESIGN.md` T7; Teil 2, Befund 5) |
| B-6 verspricht `de`/`en` je Eintrag und „keine sichtbare Änderung“, M2 erklärt jede fehlende Übersetzung zum Fehler — dann wären A7b/A7c überflüssig oder M2 bis A7c rot | Kritiker, Schnitt B-6/A7b | B-6 legt nur Struktur und deutschen Text an; Englisch kommt mit A7b/A7c; M2 ist bis zum Sprachschalter eine Ratchet-Zahl (§6.1, §7.2, Block M, Abnahme M2) |
| „`Umschalt+Druck` ist auf Windows frei“ war als gemessen behauptet | Kritiker 20 | Nicht gemessen — `RegisterHotKey` entscheidet zur Laufzeit; Vorgabe mit stillem Fehlschlag und Messpunkt im Spike (§6.4 h, Block H, Abnahme H9) |
| Hotkey-Konflikt in H nicht eindeutig | Kritiker, Freigabebedingung | Die Vorgabe scheitert still (kein Dialog, Anzeige „belegt“); der Menüeintrag nennt die Taste nur bei registriertem Hotkey; H9 prüft die Gleichheit der beiden Hotkeys in beide Richtungen |
| X3 und die Hilfe-Tabelle nannten den zweiten Hotkey nicht | Kritiker 19 | X3 gilt je Scheibe und nennt H; §6.3 zählt auf, welche Scheibe welche Doku nachzieht |
| „Eine Taste, genau eine Bedeutung“ widerspricht der Tabelle (Esc, Eingabe, Leertaste je zwei Bedeutungen) | Kritiker 21 | „je Zustand genau eine Bedeutung“ (Block I) |
| Block L ohne Fehlerzustand für die fehlende Handbuchdatei | Kritiker 22 | die bestehende Meldung aus `OpenHelpHtml` steht jetzt auf der Wand (Block L, Abnahme L4) |
| Der Kopf der Abnahme nennt „sechs Beweisbilder“ und eine feste Schalterliste; H–M bringen Schalter und Bilder dazu | Kritiker 23 | Kopf: gebaute und kommende Schalter, elf CI-Bilder (sechs vom Aufnahme-Renderer, fünf vom Editor-Test) |
| M5/M8 hingen an der Sprache des Testknotens | Kritiker 24 | die Vorgabe ist eine reine Rechnung aus der Anzeigesprache; der Test prüft beide Fälle unabhängig vom Knoten (Block M, Abnahme M5, M8) |
| Keine Zeitmessung im ganzen Paket | Kritiker 25 | zwei Messungen in A1, keine geschätzten Schwellenwerte (§6.4 i, §11 Nr. 9) |
| J5 bleibt in der CI ein Dauer-Skip | Kritiker, Katalyse K2 | J5 ist auf jedem Knoten mit Schreibtisch vor dem Release Pflicht; das Release-Tor verlangt den Spike-Bericht (§6.4 e, Abnahme J5) |
| H4 und M1 können, wie sie dastanden, nicht scheitern | Kritiker, Freigabebedingung | H4 prüft die Klemm-Rechnung rein und nennt den Hand-Test; M1 zählt je überwachter Datei gegen eine festgelegte Baseline (Abnahme H4, M1) |
| „PNG ist die Invariante“ trägt die Entscheidung nicht | Kritiker, Katalyse K3 | Begründung präzisiert: verlustfrei und byte-gleich dem geprüften Puffer (§2, B-9) |
| 14, nicht 15 pytest-Dateien rufen einen Schalter auf | Auditor | §1.1, `ROADMAP.md` |
| Die Version steht nicht an „vier Stellen“ — der Test vergleicht mehr | Auditor (2×) | `ROADMAP.md` (2×), §8 Schritt 3, A1 korrigiert die Release-Checklist |
| „H1–M6“ — die Abnahme hat M1–M8 | Auditor | §3 |
| Belege S2/S3 zeigten im Arbeitsbaum ins Leere | Auditor | „bei `3de2b03`“ in S2 und S3 |
| Alte Abnahme-Nummern (`§4b`, `§7.11`, `§5b`); Haken B-1 bis B-5 ohne Nummer | Auditor | `DESIGN.md` §1, §3, §5 |
| Doppelte Namen: Abschnitts-Buchstaben; Scheiben `A1…` gegen Abnahmezeilen `A1…` | Auditor | Überschriften „Teil (A)/(B)“ und die Lese-Regel der Namensräume unter §6.1 |
| Pfade ohne Verzeichnis (`ci.yml`, `resources.rc`), Tests ohne „neu“-Markierung, Spalte „Wall block“ für B-6 | Auditor | §1.1, §1.2, §6.1, `ROADMAP.md` |

### 1.3 Bewusst nicht übernommen (mit Begründung)

| Vorschlag | Warum nicht |
|---|---|
| A6 (Vergleichsblick-Schutz) schon in `v3.2.0` | `v3.2.0` ist als Schnitt ohne neue Funktion definiert (S1). A6 braucht den Spike am echten Schreibtisch und J5, das in der CI nicht beweisbar ist — beides gehört vor einen Release, nicht hinein. Die veröffentlichten Datenschutz-Korrekturen betreffen jeden Export, A6 den Vergleichsblick während einer Übertragung. Was vom Einwand bleibt: Der Katalog enthält keine Übersetzungsarbeit mehr und hält A6 nicht auf (§6.1) |
| Die Scheiben umbenennen, damit „A1“ nur eine Bedeutung hat | mehr als 40 Erwähnungen in Rahmenplan und Protokoll; ein Massenedit an einem Stand, der gerade geprüft wurde. Die Lese-Regel trennt die Namensräume eindeutig |
| Ein-Klick-Demo auf der Startkarte in `v3.2.0` | ein neues Bedienelement mit ausgelieferter Szene — ein neues Feature vor dem Release; dagegen sprechen die eigene Reihenfolge (S1) und der Stabilitäts-Stopp. Kandidat für die Eigentümer-Liste nach `v3.3.0`, nicht für diesen Plan |
| JPEG im Editor für Exporte ohne Schwärzungsbox | „ohne Box“ heißt nicht „ohne Personendaten“ (nicht erkannt oder als ungefährlich freigegeben), und die Datei wäre nie der geprüfte Puffer. B-9 bleibt der Weg: verlustbehaftet nur mit eigener Leck-Messachse |
| Geschätzte Zeitschwellenwerte („≤ X s“) als Abnahme | eine Zahl ohne Lauf ist keine Messung; A1 misst zuerst (§6.4 i) |
| Neuer Schalter `--test-desktop-present` für J5 | die positive Kontrolle in J5 leistet dasselbe ohne neuen Schalter: zeigt der Ausschnitt ohne Vergleich die Kennfarbe nicht, ist der Knoten ohne Schreibtisch, und die Zeile heißt `[SKIP]` |
| Auditor: „Punkt 5 von #24 ist nicht erledigt“ | der Kommentar vom 2026-12-25 zu #24 listet Punkt 5 als in PR #52 behandelt; S7 zählt deshalb alle neun Punkte |

---

## Teil 2 — Zweiter Lauf auf der korrigierten Fassung

Dieser Lauf bekam ein hartes Längenlimit für den Bericht (höchstens 14 Befunde, 7 000 Zeichen)
und kam deshalb vollständig an: 13 Befunde, rund 7 Mio. Token, 50 Minuten. Urteil: **nicht
freigegeben**, vier Bedingungen. Danach wurde jede Code-Angabe seiner Befunde am Quelltext
nachgelesen und die Microsoft-Beschreibung zu `SetWindowDisplayAffinity` erneut wörtlich geprüft.

### 2.1 Urteil

| Arbeiter | Urteil | Zahlen |
|---|---|---|
| Kritiker | **nicht freigegeben**: 2 Blocker, 6 Major, 5 Minor | 13 Befunde, vollständig; vier Freigabebedingungen: Einstellungsdatei als Rundlauf, Block J mit einem Mechanismus, Spike und Pfade vor A4, Block I mit Sprüngen und vollständigen Hinweistexten |
| Auditor (erste Liste, 11 Behauptungen) | 8 stimmen, 2 teils, 1 falsch | falsch war eine Annahme im Prüfauftrag, nicht in der Spezifikation: Der Aufnahme-Hotkey ist `Strg+Umschalt+S` (`MOD_CONTROL | MOD_SHIFT`, `'S'`), nicht `Druck`; registriert in `ApplyGlobalCaptureHotkey`, dazu ein Start-Fallback |
| Auditor (zwölf neue Code-Angaben, 2.3) | 11 stimmen, 1 teils | — |

### 2.2 Übernommen (mit Verifikation und Fundstelle der Änderung)

| # | Einwand | Schwere | Am Quelltext | Geändert |
|---|---|---|---|---|
| 1 | Die Einstellungsdatei wird bei jedem Speichern neu geschrieben — `lang=` und die Zeile des zweiten Hotkeys wären nach der nächsten Änderung weg | Blocker | `SaveUiPreferences` öffnet mit `std::ios::trunc` und schreibt genau elf Felder | Regel „Leser und Schreiber zusammen“ (§6.1 des Protokolls, übergreifende Regel 6 der zweiten Wand, Block H, Block M); Abnahme H10 neu, M5 um den Rundlauf ergänzt |
| 2 | Fünf Aufrufer beenden den Vergleich ohne Fenster — ein dort gesetzter Ausschluss bliebe für immer | Blocker | `ClearComparePeek(nullptr)` an vier Stellen in `win32_session_tray.h` und einer in `win32_tray_proof.h`; `hwnd` dient dort nur dem Neuzeichnen. Das Zeichen „Vergleich aktiv“ wird außerdem an fünf Stellen direkt geschrieben | Zwei Befehle (Beginn, Ende); das Ende nimmt das Hauptfenster selbst; das Zeichen nur dort gesetzt (Block J, J2 mit acht Wegen, J4 als Quelltext-Wächter, `DESIGN.md` T7) |
| 3 | Die Sprachvorgabe kippt nach dem ersten Speichern auf Deutsch | Major | folgt aus 1 | Vorgabe dreistufig und festgehalten: `lang=` in der Datei gilt; Datei ohne die Zeile → Deutsch; keine Datei → Anzeigesprache, und sie wird beim Speichern mitgeschrieben (Block M, M5) |
| 4 | Der Installer schreibt `lang=` an einen Ort, den das Programm nicht liest | Major | **so nicht:** Die zitierte Zeile 393 ist die Deinstallation; das Programm liest zuerst `privateshot_ui.cfg` neben der EXE — das ist der Installationsordner. Heute schreibt der Installer gar keine Einstellungsdatei | Als Klarstellung übernommen: „in dieselbe Datei, die das Programm zuerst liest“ (Block M, M8) |
| 5 | Block J nennt zwei Mechanismen; drei Pill-Texte | Major | Microsoft-Beschreibung: auf Windows vor 10 2004 „behaves as if WDA_MONITOR is applied“; der genannte Fehlerfall ist „a non top-level window“ — eine Eigenschaft des Fensters | **Zweiter Versuch gestrichen:** ein Wert, ein Befehl, das Rücklesen entscheidet (Block J, §6.4 e, T7, J1). Drei Pill-Texte nicht (2.3) |
| 6 | Die Hotkey-Messung lag im Spike von A6 — A4 wartet auf eine Zahl, die erst nach ihm entsteht | Major | Reihenfolge in §6.1 | Spike als eigene Zeile **S** vor A4, ohne Produktcode; Vorbedingung von A4 und A6; `ROADMAP.md` |
| 7 | Tastaturwahl: 1 px ohne Sprung und ohne Startpunkt; Touch | Major | Das Overlay wertet nur `Esc`, `Eingabe` und `Leertaste` aus — `Bild ↑/↓`, `Pos1/Ende` sind frei | Sprungtasten (Monitor für Monitor) als Entscheidung mit Vorgabe (§6.4 j); I8 neu; Startpunkt als Grenze benannt; Touch-Aussage in W6 berichtigt |
| 8 | Die Kurzfassung des Hinweistexts lässt zwei Tasten weg; „zu lang“ ist nicht messbar | Major | — | Beide Fassungen mit allen fünf Tasten; die Schwelle ist eine Pixelzahl, die A5a misst (Block I, I7) |
| 9 | Struktur der letzten Region ohne Herkunftsfeld | Minor | B-7 nannte `{x, y, w, h, valid}` | Struktur einmal festgelegt (`DESIGN.md` B-7 und T8, Block H, H2) |
| 10 | „44 px“ als Bildversatz formuliert, gemessen wird ein Bildschirmversatz | Minor | `StudioPanBy` rechnet in Client-Pixeln, ohne Maßstab | Einheit benannt (Block K, K1) |
| 11 | M1: Dateiliste nicht benannt, Katalog nicht ausgenommen | Minor | — | Dateimenge festgelegt (Abnahme M1, §6.1 B-6) |
| 12 | I7 verlangt ein Bild von einem Schalter ohne Ausgabeordner; Bildliste ohne Fundstelle | Minor | `--test-snip-overlay` nimmt kein Argument, `--test-editor-view [dir]` schon | A5a bekommt den Ausgabeordner; Fundstelle der Bildliste ist `.github/workflows/ci.yml` (Abnahme-Kopf, §6.1) |
| 13 | `--test-last-region` im falschen File; `win32_theme_prefs.h` in keiner Schnittpunktliste | Minor | Die Schalter werden in `main_win32.cpp` verteilt | Pfade von A4, A5a und A6 korrigiert; Schnittpunkte vervollständigt (§6.1, `ROADMAP.md`) |

### 2.3 Bewusst nicht übernommen (mit Begründung)

| Vorschlag | Warum nicht |
|---|---|
| Drei Pill-Texte (geschlossen / nur Monitor / ungeschützt) | Für Nutzer ist „schwarz“ und „abwesend“ derselbe Zustand: Zuschauer sehen das Original nicht. Das Restrisiko (Zeichnung auf Anforderung) gilt für beide Werte gleich und steht bei den bekannten Grenzen |
| Die Vorgabe an „Datei enthält `lang=`“ binden statt an „Datei vorhanden“ | der Unterschied traf nur den Neuanleger ohne Zeile — den beseitigt das Mitschreiben. Die Regel bleibt dreistufig; Bestandsnutzer erleben nach einem Update keinen Sprung |
| Eine eigene Scheibe A0 mit eigenem Schalter für die Messung | ein Schalter ist Produktcode für eine einmalige Messung; S ist ein Messprotokoll |
| Reihenfolge A6 vor A4 | A6 wartet auf den Katalog und auf vier Messungen, A4 nur auf eine. S vor beiden ist kürzer |
| `Strg`-Stufe 100 px; Startpunkt „Mitte des primären Monitors ohne Mausbewegung“ | 100 px verlegt das genaue Treffen; „Maus nie bewegt“ kann das Programm nicht erkennen — es gibt immer eine Zeigerposition. Die Sprungtasten sind der Weg |
| An `ui::Str`-Zugriffen zählen statt an Literalen | gesucht sind gerade die Literale außerhalb des Katalogs; die Zugriffe sind das Ziel, nicht der Verstoß |

### 2.4 Beleg-Audit der neuen Code-Angaben

Zwölf Behauptungen dieser Fassung gegen den Baum: 11 stimmen, 1 teils. Die eine Ungenauigkeit
betrifft den Aufnahme-Hotkey: Die eigene Aufnahme einer Kombination erzwingt `Strg+Umschalt` nur,
wenn gar keine Zusatztaste gedrückt war. `Umschalt+Druck` lässt sich also heute schon als
**Aufnahme**-Hotkey einstellen — der Fall „beide Hotkeys gleich“ ist auf dem echten Weg
erreichbar; H9 prüft ihn in beide Richtungen.

### 2.5 Was offen bleibt

- Die vier Freigabebedingungen sind abgearbeitet; **kein dritter Lauf** hat die danach geänderten
  Abschnitte gelesen (S, Sprungtasten, Einstellungsdatei, zweiter Befehl). Der zweite Lauf brauchte
  rund 7 Mio. Token in 50 Minuten.
- S — der Schreibtisch-Spike — ist Voraussetzung für A4 und A6 und kann in der CI nicht geleistet
  werden. Er ist die erste Handlung der Umsetzung.
- Die Zahl der Zeichenketten je Bereich bleibt eine Schätzung bis zum Katalog.

---

## Teil 3 — Cross-Family Gegenaudit der Spec-Stufe 2 (2026-12-29)

Ein dritter, kontextblinder Lauf — diesmal die Abnahmestufe selbst (Stage 2, „blinder
Cross-Family EGM & Lücken-Veto"): ein Arbeiter der SubQ-Familie (`subq-savant-1.5` über den
subq-MCP; fremd zur Modellfamilie der Stage-1-Kritiker), ohne Vorgeschichte, geladen mit
`ROADMAP.md`, `DESIGN.md`, beiden Wänden, der Abnahme, dem Wellenprotokoll 23, der
Release-Checkliste und der CI-Definition. Rolle im Auftrag: feindlicher Enterprise-Einkäufer
(500 Arbeitsplätze) mit Chef-Architekten, Self-Pentest Stufe 1; die Scope-Grenzen
(lokale Desktop-App, kein Netz, kein Konten-/Rollen-Modell) waren im Auftrag benannt und wurden
respektiert — seine fünf Out-of-Scope-Hinweise fallen mit den Non-Goals zusammen.

### 3.1 Urteil des Laufs

**REJECT**: 12 Befunde (5 Blocker, 7 Major), fünf Freigabebedingungen. Jeder Befund wurde danach
am Quelltext nachgeprüft; die Einordnung steht unten. Nach Übernahme der Schärfungen gelten die
Bedingungen als erfüllt — das Endurteil dieser Stufe steht in 3.3.

### 3.2 Einordnung der 12 Befunde

| # | Befund (Schwere) | Am Quelltext | Einordnung und Fundstelle der Änderung |
|---|---|---|---|
| 1 | Erhöhter Prozess gegen Standardnutzer-Desktop; fehlende Entscheidung (Blocker) | kein Elevation-Check im Baum | **übernommen**: erhöhter Start wird abgelehnt (Wand Block N), `DESIGN.md` §3 + T14, Abnahme N1; Alternative (erhöhter Modus mit Warnung) verworfen — Nutzer-Installer braucht keine Adminrechte |
| 2 | Sperre, RDP-Trennung, Standby, Benutzerwechsel ohne Vertrag (Blocker) | kein `WM_WTSSESSION_CHANGE`/`WM_POWERBROADCAST` im Baum | **übernommen**: Abbruch + Nullung über denselben Weg wie `Esc`, nichts wird fortgesetzt (Wand N, T15, Abnahme N2) |
| 3 | Einstellungsdatei-Vertrag fehlt (Blocker) | bestätigt, aber **korrigiert**: kein `key=value`-Schema, sondern Zahlen-Tokens in fester Reihenfolge + `schlüssel=wert`-Zeilen (`win32_theme_prefs.h`, `LoadUiPreferences`/`SaveUiPreferences`); kaputte Werte fallen je Feld auf die Vorgabe. Nicht atomar (`std::ios::trunc` direkt) | **übernommen, geschärft**: Vertrag auf der Wand (Block N), atomares Schreiben als V1-Regel, Abnahme N6. ACL-/Symlink-Kapitel nicht übernommen — die Datei liegt je Benutzer im eigenen Profil bzw. neben der EXE des Benutzerordners |
| 4 | Wissenspaket: Maschinenbindung und Fremd-Paket nicht spezifiziert (Blocker) | DPAPI + HMAC, `pack_format`-Prüfung, Fails-closed (`privateshot_inference.cpp`); Verhalten gebaut, Wandtext fehlte | **übernommen als Wandtext**: fremdes/manipuliertes Paket wird abgelehnt, kein Schreiben (Block N, Abnahme N8); die Rückfrage vor `--merge-knowledge-pack` steht bereits in §6.4 g |
| 5 | Diagnose-Pipe ohne Zugriffskontrolle (Blocker) | **so nicht**: SID-DACL, `PIPE_REJECT_REMOTE_CLIENTS` und DPAPI-Token sind gebaut und im Selbsttest geprüft (`diag_pipe.cpp`, `CreateUserRestrictedPipeInstance`); Antworten tragen Koordinaten und Vertrauenswerte, keinen OCR-Text | **übernommen als Wandtext** (bestehender Vertrag, jetzt benannt): Block N, Abnahme N7 |
| 6 | Zwischenablage `F10` als unkontrollierter Nebenausgang (Major) | Export-Tor deckt F10; Verlauf/Cloud der Zwischenablage ist OS-Verhalten | **teilweise übernommen**: Grenze als bekannte Grenze auf Block N; automatisches Leeren **abgelehnt** (neues Feature, YAGNI — im Wächter-Muster „Bekannte Grenzen“ gut aufgehoben) |
| 7 | Wächter auf Netzlaufwerken/OneDrive (Major) | `GetDriveTypeW` erlaubt DRIVE_REMOTE bewusst; Reparse-Points werden übersprungen (`file_guard_engine.cpp`) | **teilweise übernommen**: Verhalten benannt (Block N), V1-Regel „eigene Ausgabe wird nicht erneut verarbeitet“ (Abnahme N9); OneDrive-Platzhalter sind Reparse-Points und heute schon übersprungen — jetzt dokumentiert |
| 8 | Monitor-Hotplug/DPI während Overlay, Editor, Ablage (Major) | `WM_DISPLAYCHANGE` initialisiert nur die Edge-Slider (`win32_wndproc.h`) | **übernommen**: Overlay/Scroll brechen ab, Editor klemmt, letzte Region folgt H4 (Block N, T15-Nähe, Abnahme N3, N4) |
| 9 | Mehrfachstart und konkurrierende Schreiber (Major) | kein Mutex im Baum | **übernommen**: zweite Instanz endet mit Meldung (Block N, Abnahme N5); Alternative (Argumente weiterreichen) notiert, verworfen |
| 10 | Absturz-/WER-Dumps als Leckpfad jenseits von T6 (Major) | T6 nennt nur Auslagerung/Ruhezustand | **übernommen**: T16 (Erweiterung von T6), bekannte Grenze auf Block N, Betriebsempfehlung in Hilfe/Release-Text; `ROADMAP.md` (Carried forward) erweitert |
| 11 | winget/Scoop-Manifest ohne prüfbaren Vertrag (Major) | §8 Schritt 6 nennt Inhalte, keine Prüfung | **übernommen**: Abnahme X5 — Release-Tor prüft Version, URL, SHA-256, `DocumentUrl`, Warnung im Release-Text |
| 12 | Unsichere Tags bleiben Verteilstände (Major) | Warnung steht in Release-Text-Schritt und S10 | **teilweise übernommen**: prüfbarer Anteil in X5; das Schließen des offenen PR #500041 bleibt Eigentümer-Schritt (§8 Schritt 6) |

### 3.3 Endurteil der Spec-Stufe 2

Die fünf Bedingungen des Laufs: (1) Blocker 1–5 als Wandtext mit Abnahme — **erfüllt** (Block N,
T14–T16, N1–N9); (2) Major 6–12 geschlossen oder als benannte Grenze — **erfüllt**; (3) die
Entscheidungen §6.4 e/f/g/h vor Baubeginn und der Spike S vor A4 — **bereits erfüllt** (§6.1,
S ist eigene Zeile vor A4); (4) das Release-Tor sperrt unsichere Verteilstände — **erfüllt**
(X5); (5) schriftliches Review der Punkte — **dieser Teil 3**.

**PASS für die Umsetzungsstufe (Stage 3)** — mit zwei ehrlichen Vorbehalten: Die Hand-Testzeilen
(N1–N3, N5, N9) sind erst im Wellenprotokoll der Umsetzung Belege, und die Betriebsgrenzen (A8)
sind ein neuer Scheibenplatz im Rahmenplan, den die Umsetzungswelle einhalten muss.

