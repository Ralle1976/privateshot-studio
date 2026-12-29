# Wave 23 — Benchmark- & Enterprise-Blueprint (Spec-Stufe, kein Code): Stabilisieren, `v3.2.0` herausgeben, Benchmark-Parität

**Datum:** 2026-12-29
**Basis:** `main` @ `3de2b03` (der Ledger-Stand `2fc729f` ist ein Vorfahre, 17 Commits dahinter)
**Ziel:** Ralle1976/privateshot-studio (Windows, MSVC)

---

## 0. Auftrag und was diese Welle liefert

Diese Welle ändert **keinen Produktcode**. Sie liefert drei Dinge, ohne die die nächste Code-Welle
nicht starten darf:

1. einen unbestechlichen Ist-Stand (was trägt, wo sitzt Schieflage — jede Aussage mit Beleg),
2. die vollständige Domänen-Landkarte mit Randfällen, Fallstricken und Lücken,
3. das eingefrorene Verhalten der nächsten Kernfunktionen (Blöcke H–M auf den Wänden) und den
   Weg zum Release `v3.2.0`.

Zum Spannungsfeld im Auftrag: Das Ledger verlangt echten Produktfortschritt und verbietet reine
Meta-Wellen; die Stufe hier verlangt strikt null Code. Aufgelöst wird das so, dass diese Welle
ihren Fortschritt in **ausführbaren Spezifikationen** misst: Jeder V1-Block hat Verhalten, Grenzen,
Abnahmezeilen, einen Selbsttest-Schalter und benannte Dateieigentümer. Die Code-Wellen 23a
(Stabilisieren) und 23b (Paritätspaket) setzen sie 1:1 um, ohne eigene Entwurfsentscheidungen.
Die Reifeprozente werden nicht angehoben — dafür fehlt der Messbeleg.

Ablageorte (unverändert, kein dritter Ort): Verhalten auf `docs/SPEC_WALL.md` (Aufnahme und
Öffnen) und `docs/SPEC_WALL_SESSION.md` (Editor-Sitzung), Abnahme in `docs/ACCEPTANCE_TESTS.md`,
Architektur in `DESIGN.md`, Rahmenplan in `ROADMAP.md`.

---

## 1. Ist-Stand, unbestechlich

### 1.1 Was trägt

| Kern | Beleg |
|---|---|
| Datenschutz-Kette: 4 Exportwege hinter einem Tor (`ResolveExportDoubts`), Brennen → Vektor → Zuschnitt, geprüfte Nullung, 0 Netzwerk-DLLs in der PE-IAT | `src/native/export_policy.*`, `redaction_ops_verify.cpp`, CI-Schritt „Windows Firewall Outbound Block Test“ |
| 17 native Selbsttest-Schalter (`--test-*`); 14 pytest-Dateien rufen solche Schalter auf (eine 15. prüft nur, dass einer **nicht** aufgerufen wird) | `src/native/`, `tests/` |
| Drei Korpus-Gates als harte CI-Schritte (Schreibpfad + Detektor-Achse, Fallback-Zweitlesung, Blindstellen mit unabhängigem Leser) | `.github/workflows/ci.yml` |
| Wellen 16–22 auf `main`: Bilddatei öffnen, Fenster-Klick, Scrollbereich, Editor-Ansicht, native Zweitlesung, Blur-Radius nach Boxhöhe, IP-Stück-Regeln, Session-Ablage | `docs/wave-16-…` bis `docs/wave-22-privateshot-studio.md` |
| Öffentliches CI auf `main` @ `3de2b03` grün, beide Jobs (2026-12-25); Aufnahme-Beweisbilder als Drei-Tage-Artefakt | `capture-proofs` in `.github/workflows/ci.yml` |

### 1.2 Schieflagen

| # | Schieflage | Beleg | Wohin die Blaupause lenkt |
|---|---|---|---|
| S1 | **Release-Rückstand.** 121 Commits nach `v3.1.0` unveröffentlicht. Beide öffentlichen Tags sind nachweislich unsicher: `v3.1.0` fehlt der Blur-Radius, `v3.0.0` zusätzlich Export-Tor, Tinte-Wachstum und IP-Ebene. `APP_VERSION` steht auf `3.1.0`. | `docs/RELEASE-CHECKLIST.md` „Known state“, `package_portable.py:12` | **A2**: `v3.2.0` so bald wie möglich, geschnitten aus `main` + A1, ohne neue Funktionen |
| S2 | **Spec-Drift.** Die Wand steht auf „Stand Wave 17“ (Blöcke A–E). Block G (Welle 22) wurde nie auf die Wand gebracht; die Abnahme hat keinen Block G. `DESIGN.md` ist die Wave-17-Blaupause. | bei `3de2b03`: `docs/SPEC_WALL.md:13`, `docs/ACCEPTANCE_TESTS.md` (kein Block G) | Diese Welle: Wände und Abnahme auf Ist (G) und V1 (H–M) |
| S3 | **Roadmap lügt unabsichtlich.** Sie meldet „In progress — Wave 16“, nennt „Next (v3.1.x)“ und führt Nachträge, die **nach** `v3.0.0` entstanden (Export-Tor, Tinte-Wachstum, IP-Ebene), unter „Shipped (`v3.0.0`)“ auf. | bei `3de2b03`: `ROADMAP.md:3`, `:24`, `:27` | Neufassung mit echter Tag-Zuordnung |
| S4 | **Welle 22 ist für Nutzer unsichtbar.** Kein Eintrag im `CHANGELOG` `[Unreleased]`, keiner in `README.md`, die Tastentabelle der Hilfe kennt Tab, Eingabe, Entf und die Vergleichstaste nicht. | Auszählung: `CHANGELOG.md` 0 Treffer für Ablage/Vergleichsblick; `PrivateShot_Hilfe.html` §6 | **A1**: Doku-Scheibe |
| S5 | **CI deckt Welle 22 nur nebenbei ab.** `--test-session-tray` läuft nur als pytest-Wrapper, nicht als eigener Schritt. Der Renderer `--render-tray-proof` (vier Ablage-Beweisbilder) existiert, aber kein Schritt ruft ihn auf. | `.github/workflows/ci.yml` (kein Schritt), `src/native/win32_tray_proof.h`, `tests/test_session_tray.py` | **A1**: eigener Schritt + Artefakt |
| S6 | **Strukturgewicht.** `privateshot_inference.cpp` 12 190 Zeilen, `file_guard_engine.cpp` 5 524, `file_guard_ui.cpp` 2 793, `studio_ui.cpp` 2 504, `win32_wndproc.h` 1 452 — weit über der 500-Zeilen-Grenze des Projekts. | `wc -l` | Kein Großumbau (Stabilitäts-Stopp). Regel: am nächsten Anlass an bestehender Naht teilen; Scheiben mit überlappenden Pfaden laufen **nacheinander** (§6) |
| S7 | **Issue-Hygiene.** #1, #4 und #5 sind umgesetzt, aber offen; #42 ist nach den Fixes `303323e`/`69b088b` ungeprüft; #24 trägt **zwei** offene Punkte (2 und 6, beide eine Produktentscheidung); PR #52, gemergt als `3de2b03` — genau die Basis dieser Welle —, hat die Punkte 1, 3, 4, 5, 7 und 8 behandelt, Punkt 9 ist gewollt. Der Issue bleibt offen, bis die beiden Entscheidungen gefallen sind. | `gh issue list`, letzter Kommentar zu #24 (2026-12-25), Baum (`scripts/release_checks.py`, `.gitignore`, `g_suppress_ui_pref_save`) | **A1**; Rest 6 und Rest 2 als markierte Entscheidungen (§6.4 f, g) |
| S8 | **Wiki-Drift auf Seitenebene.** Drei Wiki-Seiten (`Contributing`, `Overview-and-Features`, `Release-Checklist`) haben kein Gegenstück in `docs/wiki/`; kein Test prüft die Synchronität. | Seitenliste des öffentlichen Wikis gegen `docs/wiki/` | **A1**: Seiten-Parität als Test; Inhaltsgleichheit steht auf der Owner-Liste |
| S9 | **Benchmark-Lücken, im Code gemessen.** Keine erneute Aufnahme der letzten Region; keine Pfeiltasten im Auswahl-Overlay oder im Editor; kein Bildschirmübertragungs-Schutz des Vergleichsblicks; keine Bedienungshilfen-Schnittstelle; Oberfläche nur deutsch. | §2 | **A3–A7** |
| S10 | **Der offene winget-PR zeigt auf den unsicheren Tag.** microsoft/winget-pkgs#500041 (vom 2026-12-08, offen) reicht `v3.1.0` ein — genau die Version, die `docs/RELEASE-CHECKLIST.md` als nicht weitergebefähig nennt. Wird er angenommen, verteilt der Paketmanager eine Version ohne Blur-Radius-Korrektur. | Upstream-PR (offen), `packaging/winget/manifests/r/Ralle1976/PrivateShotStudio/3.1.0/` | **A2**: PR schließen und `3.2.0` einreichen (Owner-Schritt, §8) |

---

## 2. Benchmark: ShareX / Greenshot (Datenschutz-Edition)

Beschrieben wird ausschließlich öffentlich sichtbares Verhalten (Clean Room). Quelle der
Benchmark-Spalten sind die öffentlichen Hilfen beider Programme
(`getgreenshot.org/help`, Greenshot `capture-user-guide`, `getsharex.com/docs`).

| Fähigkeit | ShareX | Greenshot | PrivateShot (`main`) | Lage |
|---|---|---|---|---|
| Bereich, Fenster, Monitor, Timer | ja | ja | ja | gleich |
| Scrollbereich | ja | (Erweiterung) | ja, Block C | gleich |
| Globaler Hotkey wählbar | ja | ja | ja, fünf Vorgaben + eigene Aufnahme (`dialogs_ui.cpp:499`) | gleich |
| **Letzte Region erneut aufnehmen** | als Aufgabe „Capture last region“, vordefinierte Bereiche | Standard `Umschalt+Druck` | **nein** (0 Treffer für eine gespeicherte Region) | **Lücke → Block H** |
| **Pfeiltasten im Auswahl-Overlay** | ja | ja (1 px, `Strg` 10 px) | **nein** (`VK_LEFT`… nur im Verzögerungsdialog und im Datei-Wächter) | **Lücke → Block I** |
| Lupe / Koordinaten beim Auswählen | ja | ja | Maßangabe `B × H px`; Lupe nur als Pipette im Editor | Hook B-13, kein V1 |
| Mehrsprachige Oberfläche | ja | ja | **nein** (1 719 literale breite Zeichenketten nach fester Zählregel, 0 `STRINGTABLE`) | **Lücke → Block M** |
| Bildformate beim Speichern | PNG, JPEG, GIF, BMP u. a. | PNG, JPEG, GIF, BMP, TIFF | Editor: nur PNG; Datei-Wächter: behält das Quellformat | bewusst: PNG ist verlustfrei und byte-gleich dem geprüften Puffer; jedes verlustbehaftete Format bricht diese Gleichheit (B-9) |
| Mauszeiger im Bild | wählbar | wählbar | nein | bewusst nicht (B-11) |
| Automatische Erkennung von Personendaten + Export-Tor | nein | nein | **ja**, 7 Ebenen, 4 Wege hinter einem Tor | **Vorsprung** |
| RAM-Nullung, Datei-Wächter mit „Kopie statt Überschreiben“ | nein | nein | ja | **Vorsprung** |
| Bedienungshilfen (Benutzeroberflächen-Automatisierung) | Standarddialoge einer Formularbibliothek, teils zugänglich | ebenda | **0 Stellen** (`UIAutomation`, `WM_GETOBJECT`: 0 Treffer) | Hook B-8; Tastaturweg als Brücke (I, K) |
| F1 | Hilfe | Hilfe | Info-Dialog, Handbuch hinter einer Schaltfläche | **Lücke → Block L** |

### 15-Minuten-OSS-Substitutionscheck

Ergebnis der öffentlichen Suche (2026-12-29): Es gibt **kein** etablierte Open-Source-
Bildschirmwerkzeug der ShareX-/Greenshot-Klasse mit eingebauter automatischer Erkennung von
Personendaten. Die nächsten Nachbarn sind schmaler: lokale Muster-Schwärzung über Texterkennung
(E-Mail, IP, Token), ein offenes Erkennungsmodell ohne fertiges Programm, ein Werkzeug für
Dokumente statt Bildschirme und ein Framework für Text. Keines liefert Erkennung, Export-Tor und
RAM-Nullung aus einem Guss.

**Urteil:** Die Differenzierung trägt. Der Benchmark bleibt ShareX/Greenshot — nicht für die
Erkennung (dort ist PrivateShot vorn), sondern für **Aufnahme- und Editor-Qualität**: genau dort
stehen die vier Lücken H, I, L und M.

---

## 3. Rollen-Grill (intern, keine Rückfrage an den Eigentümer außer an markierten Stellen)

| Rolle | Frage | Entscheidung |
|---|---|---|
| **Produktleiter** | Was bringt 80 % des Werts, und was blockiert die Marke „Benchmark-Produkt“ am härtesten? | Reihenfolge strikt: sicherer Release (`v3.2.0`) → kleine Paritäts- und Barrierefreiheits-Pakete (`v3.3.0`) → englische Oberfläche (`v3.4.0`). Kein neues Feature vor dem Release. |
| **Fach-Analyst** | Sind die V1-Verhalten vollständig, inklusive Fehlerzuständen? | Blöcke H–M je mit Gesten, Regeln, Fehlerzuständen und „bekannten Grenzen“; Abnahmezeilen H1–M8. Offene Randfälle, die nicht entschieden werden können, stehen als markierte Entscheidung mit Vorgabe (§6.4). |
| **Architekt** | Wo sitzen die neuen Zustände ohne `win32_wndproc.h` und `studio_ui.cpp` weiter aufzublähen? | Letzte Region = vier Ganzzahlen im App-Zustand, Befehl in `win32_capture.h`; Tastaturwege rufen die **bestehenden** Befehle auf (Naht B-1, kein zweiter Pfad); Zeichenketten über **einen** Katalog (B-6). |
| **UX / Anti-Slop** | Wird der Einzelbild-Betrieb unruhiger? Bleibt die linke Taste Bearbeitung? | Kein neues Bedienelement in der Kopfzeile; Einträge bleiben in bestehenden Menüs; Hinweiszeile des Overlays bleibt mausfirst, die Tastaturhilfe erscheint erst nach dem ersten Tastendruck. Die linke Taste bleibt Bearbeitung (Veto der Welle 17). |
| **Onboarding & Demo** | Findet ein Nutzer die neuen Wege ohne Doku? | Menüeintrag mit Tastenangabe, Hinweiszeile nach erster Taste, Hilfe-Tabelle, CHANGELOG, Wiki — Abnahme X3. |
| **Security & Datenschutz** | Neue Bedrohungsreihen? | T7 Vergleichsblick unter Bildschirmübertragung, T8 gespeicherte Region, T9 Lokalisierung, T10 Tastenrangfolge — `DESIGN.md` §3. |
| **QA & feindseliger Käufer** | Würde ich das abnehmen? Was ist ein Gimmick? | Jeder Block braucht einen Selbsttest am echten Fenstercode und ein Beweisbild, das gelesen wird. Verworfen: Profile-Katalog, Miniaturkarte, Bulk-Export (§7.3). |

---

## 4. Domänen-Landkarte: alle Kunden-Workflows, Randfälle, Fallstricke

„Lücke → X“ verweist auf den Block oder Haken, der sie trägt.

**W1 Installieren und Starten.** Nutzer-Installer ohne Adminrechte, portables ZIP mit
`portable.mode`. winget ist **eingereicht, aber kein Installationsweg**: Der Upstream-PR
microsoft/winget-pkgs#500041 ist offen; die Manifest-Dateien liegen getrackt unter
`packaging/winget/manifests/r/Ralle1976/PrivateShotStudio/3.1.0/`.
Randfälle: SmartScreen (Selbstsignatur), Nebeneinander alt/neu, Update nur über den Paketmanager
(es gibt keinen Updater — Non-Goal).
Fallstrick: Der eingereichte PR zeigt auf `v3.1.0` (unsicher, S10). Das Manifest hat keine
`DocumentUrl`; `PublisherUrl` zeigt auf das Besitzerprofil statt auf eine Anleitung.
Lücke → A2: PR ersetzen durch `3.2.0`, `DocumentUrl` auf das Wiki.

**W2 Aufnahme beginnen.** Globaler Hotkey (fünf Vorgaben + eigene Aufnahme), Startkarte, Monitor-
Wähler (`1..9`), Timer 1–120 s (`F7`), Kanten-Schieber.
Randfälle: Hotkey von einem anderen Programm belegt (Registrierung schlägt fehl → Meldung), Timer
für sich schließende Kontextmenüs, gemischte DPI.
Fallstrick: Die Aufnahme startet auch dann, wenn die letzte Aufnahme noch unbearbeitet ist — sie
wird in die Ablage geräumt (W9). Lücke → H (erneute Aufnahme ohne Overlay).

**W3 Bereich auswählen.** Ziehen = Bereich, Klick = Fenster, Doppelklick = Monitor,
`Eingabe`/`Leertaste` = alle Monitore, `Esc`/Rechtsklick = Abbruch; Maßangabe am Rahmen.
Randfälle: virtuelle Desktops (kein Ziel), cloaked, klick-durchlässig, Fensterregion mit Loch,
Desktop-Ursprung nicht bei 0.
Fallstrick: **Nur mit der Tastatur ist kein Bereich wählbar** — nur „alles“. Kontextmenüs anderer
Programme schließen sich, sobald das Overlay den Vordergrund nimmt (Timer bleibt der Weg).
Lücke → I (Tastatur), B-13 (Lupe).

**W4 Bild auf anderem Weg einlesen.** Bilddatei (Startseite, `Strg+O`, Drag & Drop, Startargument,
bis 12 000 px / 64 MP / 96 MB, EXIF-Ausrichtung, Alpha über Weiß).
Randfälle: Datei, die nicht dekodiert (altes Bild bleibt), Pfad erscheint nie, keine
„Zuletzt verwendet“-Spur.
Fallstrick: Einlesen aus der Zwischenablage gibt es nicht (die Zwischenablage ist nur Schreibpfad).
Bewusst nicht in V1 (kein neuer Lesepfad; Hook B-12).

**W5 Erkennen.** Schnellscan → Vorschlagsboxen → Schutz-Ebene (`F4`, sieben Ebenen, IP opt-in,
drei Profile) → optionaler Tiefenscan → Lernen (`F5`).
Randfälle: gedruckter Text nur 11 px, JPEG-Artefakte, durchgestrichene Nullen, farbige Schlüssel
(OCR liest den Körper nicht), Namen in Dateinamen, Fließtext (bekannte Rückruflücke).
Fallstrick: **Gelbe Prüfkästen bleiben lesbar, bis jemand entscheidet** — das ist Absicht; wer sie
übersieht, exportiert sie sichtbar (das Tor fragt nach). Eine ausdrücklich bezeichnete
8-stellige Kundennummer wird nicht erkannt (`#24`, Rest 6; Entscheidung mit Vorgabe, §6.4 f).
Lücke → K (Tastaturdurchlauf hoher Streifen), B-3 (zweite Lesung als Schritt).

**W6 Prüfen und vergleichen.** Seitenleiste mit Zählern, Ebenenliste, Ansicht (Rad, Mitteltaste,
Zoom, Maßstab-Knopf), `Tab`/`Umschalt+Tab` durch die Prüfkästen, gehaltene `Leertaste` zeigt das
Original.
Randfälle: Streifen bis 12 000 Zeilen (Enden erreichbar seit Welle 17), Bannerwechsel, Fokusverlust
während des Vergleichs, Streifen ohne jede Markierung.
Fallstrick: **Ohne Rad und Mitteltaste (Tastatur) bleibt ein hoher Streifen unprüfbar**; für Touch
bleibt er es auch nach K (Ziehen mit einem Finger ist Erweiterungshaken B-14). Der Vergleichsblick
zeigt das Original auch einem Bildschirm-Zuschauer. Lücke → K, J.

**W7 Schwärzen und Kommentieren.** Elf Werkzeuge mit einer Taste, vier Schwärzungs-Stile,
Auto-Maske, 50 Schritte Verlauf, Ebenen mit Sichtschaltern.
Randfälle: manuelle Maske bleibt exakt wie gezeichnet (wächst nicht), überlappende Boxen
(Pixelbesitz bei der Verifikation), Zuschnitt als Entwurf.
Fallstrick: Ein Werkzeugwechsel mit laufendem Inline-Textfeld; `Entf` löscht zuerst eine gewählte
Vektor-Annotation, erst danach gibt es einen Prüfkasten frei (Welle 22, bleibt).
Lücke → K2 (Pfeiltastenrangfolge mit gewählter Annotation).

**W8 Exportieren.** Speichern-Dialog, Wächter-Ersetzen, Zwischenablage (`F10`), Schnellspeichern
(`F11`) — vier Wege, ein Tor.
Randfälle: „Nein“ im Tor exportiert offene Kästen **sichtbar** und sagt es; Zwischenablage bleibt
ohne Verlaufs- und Cloud-Anbindung; Datei-Wächter behält das Quellformat.
Fallstrick: Der Editor schreibt nur PNG — wer JPEG erwartet, sucht vergebens (bewusst, B-9).
Lücke → L (Handbuch statt Info-Dialog), M (englische Texte des Tores).

**W9 Mehrere Bilder in einer Sitzung (Welle 22).** Ablage ab zwei Bildern, Budget
`min(5 Plätze, 15 % freier RAM, 256 MiB)`, bei unter 512 MiB ein Platz, Verdrängung nullt beide
Puffer, Vorschaubilder nur aus dem gebrannten Stand, „Speichern“ schließt den Platz.
Randfälle: Riesen-Streifen größer als das Budget (alle anderen Plätze werden geräumt), Hintergrund-
Tiefenscan während des Wechsels (wird entkoppelt), Fokusverlust beim Vergleich.
Fallstrick: Offene Prüfkästen eines **anderen** Platzes werden beim Wechsel nicht nachgefragt — nur
Export fragt. Kein Sammel-Export (Hook B-10; jeder Platz durch dasselbe Tor).

**W10 Datei-Wächter (`F9`).** Ordner beobachten, Bilder/PDF (bis 50 Seiten)/`.msg`/`.eml`,
geschwärzte Kopie statt Überschreiben, Ausschlussliste, drei Filter, Bearbeiten aus dem Wächter.
Randfälle: sehr lange Temp-Pfade (`#20`), PDF ohne Textlayer-Ausgabe, Unicode-Namen.
Fallstrick: Keine Office-Formate, keine Metadaten (bekannte Grenze); längste Zeichenketten-Menge
des Produkts (240) — nicht in Etappe 1 der Lokalisierung.

**W11 Wissen und Lernen (`F8`).** Einweg-Hashes (HMAC + DPAPI, maschinengebunden), portables
Zero-PII-Paket, Ein-Klick-Export/Zusammenführen.
Randfälle: Schema v3 → v4, fremdes Paket.
Fallstrick: `--merge-knowledge-pack` ohne `PRIVATESHOT_HEURISTICS_PATH` schreibt ins echte Profil
(`#24`, Rest 2).

**W12 Hilfe, Info, Ansicht, Diagnose.** Handbuch (HTML), Info-Dialog, `F6` Darstellung (Hell,
Dunkel, 5 CVD-Profile, UI-Maßstab 90–220 %), `F7` Timer, Diagnose-Pipe opt-in.
Randfälle: UI-Maßstab und Werkzeugleiste unter 1280 px Breite (`#22`, `#28` gefixt), Symbolzeichnen
über `Segoe UI Symbol`.
Fallstrick: **`F1` öffnet den Info-Dialog**, das Handbuch steckt hinter einer Schaltfläche. Die
Hilfe-Tabelle kennt die Tasten der Welle 22 nicht. Lücke → L, A1.

---

## 5. Zero-Code-Bedrohungsmodell (Neuerungen)

Die bestehenden Reihen T1–T6 und die ehrliche Abbildung der Enterprise-Linsen (Rollen, Isolation,
Export-Scopes, Tier 1/2/3) stehen in `DESIGN.md` §3. Neu:

| # | Bedrohung | Gegenmaßnahme (Spec) | Block |
|---|---|---|---|
| T7 | Vergleichsblick zeigt während einer Bildschirmübertragung das ungeschwärzte Original den Zuschauern (der normale Editor zeigt den gebrannten Stand) | Hauptfenster wird für die Dauer des Vergleichs von Aufnahmen und Übertragung ausgeschlossen (`SetWindowDisplayAffinity`, `WDA_EXCLUDEFROMCAPTURE`; Windows stuft vor 10 2004 von selbst auf `WDA_MONITOR` herab), zurück auf allen Wegen, die den Vergleich beenden. Benannter Rest: ein Programm, das die Zeichnung des Fensters selbst anfordert, oder ein Prozess mit höheren Rechten | J |
| T8 | Gespeicherte „letzte Region“ wird zur Spur oder nimmt etwas anderes als erwartet | Nur vier Ganzzahlen im RAM, nie Fenstertitel (Titel tragen Namen), auf den virtuellen Desktop geklemmt, Banner „Rahmen prüfen“ | H |
| T9 | Lokalisierung übersetzt Erkennungs-Wortlisten mit oder bricht Format-Platzhalter | Katalog trägt nur Oberflächentext; Wortlisten sind Inhalts-Vokabular; Platzhalter-Parität je Zeichenkette als Test; keine Sprachdateien auf der Platte | M |
| T10 | Neue Tasten rangeln mit Inline-Textfeld, Zuschnitt, gewählter Annotation, Guard-Reiter | Rangfolge festgeschrieben: Textfeld > Guard-Reiter > Zuschnitt-Entwurf > gewählte Annotation > Ansicht; Fokusverlust und `Esc` beenden jeden Tastatur-Span | I, K |

---

## 6. Teil (A): V1-Kernumfang

### 6.1 Reihenfolge und Schnittpunkte

| Scheibe | Inhalt | Eigene Pfade | Beleg | Vorbedingung |
|---|---|---|---|---|
| **A1** Stabilisieren | `--test-session-tray` als eigener CI-Schritt mit Ablage-Beweisbildern als Artefakt; #42 nach Messung schließen; #1, #4, #5 mit Beleg schließen; Einträge für Welle 22 in CHANGELOG, README, Hilfe §6, Wiki; Wiki-Seiten-Parität als Test; `docs/RELEASE-CHECKLIST.md` auf zwei veraltete Angaben korrigiert (Pfad von `package_portable.py`, „vier Stellen“ der Version); `README.de.md` in den Paket-Metadaten-Test aufnehmen (die deutsche README nennt die Version an vier Stellen, kein Test liest sie); zwei Zeitmessungen ins Wellenprotokoll (Start bis aufnahmebereit, Aufnahme bis erster Vorschlagskasten; Referenzknoten, Median aus 20 Läufen) | `.github/workflows/ci.yml`, `tests/test_session_tray.py`, `tests/test_hardening_infra.py`, neuer `tests/test_wiki_sync.py`, `CHANGELOG.md`, `README.md`, `README.de.md`, `PrivateShot_Hilfe.html`, `docs/wiki/*`, `docs/RELEASE-CHECKLIST.md` | CI grün; Hygiene-Gate 0 | keine |
| **A2** Release `v3.2.0` | Schnitt aus `main` + A1, **ohne** A3–A7. Owner-Schritte markiert (§8) | `package_portable.py`, `src/native/app_version.h`, `src/native/resources.rc`, `src/native/installer.rc`, `src/native/installer_main.cpp`, `src/native/diag_pipe.cpp`, `README*.md`, `CHANGELOG.md`, `docs/screenshots/*`, neu `packaging/winget/manifests/r/Ralle1976/PrivateShotStudio/3.2.0/*` (mit `DocumentUrl`), `packaging/scoop/*.json` | `release_readiness.py` = GO | A1 gemergt; **Owner-Go** |
| **B-6** Zeichen-Naht | Katalog `ui_strings.*` (`ui::Str`) mit deutschem Text je Eintrag — Englisch kommt mit A7b/A7c —, Platzhalter-Parität, Ratchet-Test **je Datei**. Überwacht: jede `.cpp`/`.h` unter `src/native/` außer Selbsttests und Renderern, der CLI-Hilfe und dem Katalog selbst (Dateiliste und gemessene Baseline kommen beim Bau ins Protokoll; Abnahme M1). Keine sichtbare Änderung, keine Übersetzungsarbeit | neu `src/native/ui_strings.{h,cpp}`, `build_native.py`, neu `tests/test_ui_string_catalog.py` | Suite grün, Ratchet-Baseline gemessen | A2 geschnitten |
| **S** Schreibtisch-Spike | **Kein Produktcode.** Messungen an einem echten Schreibtisch: Registrierung von `Umschalt+Druck` neben dem Aufnahme-Hotkey (§6.4 h) und die vier Messpunkte des Vergleichsblick-Schutzes (§6.4 e). Der Bericht ist ein Abschnitt im Wellenprotokoll der Umsetzung | — (kein Quelltext) | Bericht mit fünf Messwerten, jeder mit Windows-Version | A2 geschnitten |
| **A4** Letzte Region | Block H | `src/native/win32_app_state.h` (Struktur, zweite Hotkey-ID), `win32_capture.h`, `main_win32.cpp` (Schalter `--test-last-region`, Verteilung), `win32_wndproc.h` (Auswertung der zweiten Hotkey-ID), `win32_theme_prefs.h` (Leser und Schreiber der Einstellungsdatei, Registrierung), `win32_menus_dialogs.h` (Menü, Dialog-Host), `dialogs_ui.{h,cpp}` (zweite Zeile, Vorgabe als wählbare Kombination, „belegt“), neu `last_region_selftest.h` | H1–H10 | B-6; **S** (die Vorgabe ist gemessen) |
| **A3** `F1` | Block L | `win32_wndproc.h` (eine Verzweigung), `win32_menus_dialogs.h` | L1–L4 | B-6 |
| **A6** Vergleichsblick-Schutz | Block J | `win32_session_tray.h` (die zwei Befehle; Hauptfenster als Rückfall, wenn der Aufrufer keins mitgibt), neue `compare_guard.{h,cpp}` (Aufruf + Rücklesen), `win32_tray_proof.h` (Renderer geht über die Befehle), `win32_studio_actions.h`, `win32_action_dispatch.h` (Aufrufer mit Fenster), `session_tray_selftest.cpp` | J1–J6 | B-6; **S** |
| **A5a** Tastatur im Overlay | Block I | `snip_overlay.cpp` (Punkt, Spann, Sprungtasten), `snip_overlay_target.cpp` (Monitor-Mitte), `snip_overlay_paint.cpp` (Hinweiszeile in zwei Fassungen), `snip_overlay_selftest.cpp` (Renderer mit Ausgabeordner), `main_win32.cpp` (der Schalter nimmt `[dir]` an) | I1–I8 | B-6 |
| **A5b** Tastatur im Editor | Block K | `studio_ui.{h,cpp}` (View-Befehl), `win32_wndproc.h`, `session_tray_selftest.cpp` | K1–K6 | A6, A5a (gemeinsame Datei `win32_wndproc.h`) |
| **A7b** Englisch, erster Weg | Block M, **inneres Zwischenziel, nicht auslieferbar** (eine gemischte Sprache wird nie ausgeliefert): Startseite, Overlay, Monitor-Wähler, Verzögerung, Kopfzeile, Kontextleiste, Statuszeile, Seitenleiste, Export-Texte, Ablage-Leiste | `ui_strings.*` und die Zeichnstellen dieser Bereiche | M1–M8 | A5b |
| **A7c** Englisch, Rest und Schalter | Block M, Abschluss: Datei-Wächter, Wissens-Hub, Lernen, Info, Installer, Hilfe; Schalter „Sprache“, Vorgabe, Sprachfrage im Installer | dieselben + `file_guard_ui.cpp`, `dialogs_ui.cpp`, `installer_main.cpp`, `win32_theme_prefs.h` (`lang=`) | M1–M8 | A7b |

**Schnittpunkte, bewusst nacheinander:** `win32_wndproc.h` berühren A4, A3, A6, A5b;
`win32_theme_prefs.h` und `dialogs_ui.cpp` berühren A4 und A7c; `win32_session_tray.h` berühren
A6 und A5b; `studio_ui.*` berühren A5b und A7b/c; `main_win32.cpp` (die Schalter) berühren A4 und
A5a. Zwei Arbeiter editieren nie dieselbe Datei auf demselben Branch.

**Einstellungsdatei — Leser und Schreiber zusammen** (`win32_theme_prefs.h`): Die Datei wird bei
jedem Speichern komplett neu geschrieben (`SaveUiPreferences`, `std::ios::trunc`). Jede neue
Zeile — der zweite Hotkey in A4, `lang=` in A7c — kommt deshalb in einem Zug in Lesen und
Schreiben; sonst überlebt sie die nächste Einstellungsänderung nicht. Die Abnahme prüft den
Roundtrip (H10, M5).

**Der Spike kommt vor A4, nicht erst vor A6:** Die Messung der Vorgabe `Umschalt+Druck` gehörte
im ersten Entwurf zum Spike von A6 — A4 hätte auf eine Zahl gewartet, die erst nach ihm entsteht.
S ist deshalb eine eigene Zeile ohne Produktcode und steht vor A4.

**Namensräume (drei Dinge, die gleich lauten können):** *Scheiben* heißen `A1`–`A7c` und `B-6`
(diese Tabelle und `ROADMAP.md`). *Abnahmezeilen* heißen Blockbuchstabe plus Nummer (`H1`, `M2`;
`docs/ACCEPTANCE_TESTS.md`). *Erweiterungshaken* heißen mit Bindestrich (`B-1` bis `B-14`;
`DESIGN.md` §5). Wo ein Name doppelt vergeben ist — Scheibe `A1` und Abnahmezeile `A1` —, meint
dieses Protokoll und der Rahmenplan immer die Scheibe, die Abnahme immer ihre Zeile.

B-6 ist klein: Er legt Struktur und deutschen Text an, keinen übersetzten. Die
Übersetzungsarbeit liegt in A7b und A7c. Dadurch wartet A6 — die Datenschutz-Scheibe des Pakets —
nicht auf die englische Oberfläche, sondern nur auf den Katalog und den Spike.

### 6.2 Release-Schnitte

- `v3.2.0` = `main` + A1. Kleinstmöglicher sicherer Release; er bringt die Datenschutz-Korrekturen
  der Wellen 10 bis 22 zu den Nutzern, die heute `v3.1.0` laden.
- `v3.3.0` = B-6 + A4 + A3 + A6 + A5a + A5b.
- `v3.4.0` = A7b + A7c.

### 6.3 Was A1 in der Doku nachträgt (Abnahme X3)

- `CHANGELOG.md` `[Unreleased]`: Abschnitt „Welle 22: Ablage, Prüfdurchlauf, Vergleichsblick,
  Protokoll-Profil“ mit dem Verweis auf `docs/wave-22-privateshot-studio.md`; Messzahlen nur, wo
  ein Lauf sie liefert.
- `PrivateShot_Hilfe.html` §6: Zeilen für `Tab`/`Umschalt+Tab`, `Eingabe`, `Entf`/`Rücktaste`
  (Prüfkasten), gehaltene `Leertaste` (Vergleich), „Alle nullen“.
- `README.md`, `README.de.md`: ein Abschnitt zur Ablage unter „Key Features“.
- `tests/test_wiki_sync.py`: Seitenliste `docs/wiki/*.md` gegen die Pflichtseiten; die drei
  Wiki-only-Seiten werden entweder nach `docs/wiki/` übernommen oder im Wiki archiviert — das ist
  eine Schreibaktion am öffentlichen Wiki und steht auf der Owner-Liste (§8).

Jede spätere Scheibe mit einem neuen Weg zieht dieselben Stellen nach (Abnahme X3 gilt je
Scheibe): A4 den zweiten Hotkey mit Vorgabe `Umschalt+Druck` und dem Weg, ihn zu ändern; A3 den
`F1`-Eintrag; A5 die Tasten der Blöcke I (auch die Sprungtasten) und K; A6 die Grenzen des
Vergleichsblick-Schutzes in Hilfe und Release-Text.

### 6.4 Markierte Entscheidungen mit Vorgabe (Eigentümer kann anders entscheiden)

| # | Entscheidung | Vorgabe | Alternativen |
|---|---|---|---|
| (a) | Tast für „Fenster unter dem Tastatur-Punkt“ | `Strg+Eingabe` | `Einfg`; ein eigener Buchstabe (kollidiert mit keinem Werkzeug, ist aber unlesbar) |
| (b) | Pfeiltasten bei gewählter Vektor-Annotation | bewegen die **Annotation** (1 px, `Strg` 10 px, mit Verlaufsschritt) | immer Verschieben (einfacher, aber eine Erwartungs-Falle) |
| (c) | Vergleichsblick-Schutz | immer an, nicht abschaltbar | Schalter im Menü „Ansicht“ (YAGNI) |
| (d) | Sprachvorgabe | keine Überraschung: Bestandsnutzer (Einstellungsdatei ohne `lang=`) bleiben bei Deutsch; ohne Datei folgt die Vorgabe der Windows-Anzeigesprache (`de*` → Deutsch, sonst Englisch); der Installer fragt; Wahl unter „Ansicht ▾ → Sprache“ | die Vorgabe folgt immer der Anzeigesprache (beim Benchmark üblich, ändert aber die Oberfläche deutscher Nutzer mit englischem Windows nach einem Update) |
| (e) | Tragweite von `SetWindowDisplayAffinity` | **Spike S vor A4 und A6, an einem echten Schreibtisch gemessen (nicht im CI-Knoten):** (1) Bildschirm-Ausschnitt über dem Fenster während des Vergleichs ohne Originalpixel (Abnahme J5, mit positiver Kontrolle); (2) Rückleswert auf dem ältesten unterstützten Windows, das zur Hand ist — Windows stuft vor 10 2004 selbst herab, das Programm fragt keine Version ab; (3) was eine übliche Übertragung (Videokonferenz, Browser-Aufnahme) tatsächlich zeigt: schwarz oder das Dahinterliegende; (4) das ehrliche Ergebnis eines Wegs, der die Zeichnung des Fensters selbst anfordert (`PrintWindow`): liefert er das Original, ist das ein **benanntes Restrisiko** in Hilfe und Release-Text, kein Abbruch. Die öffentlichen Beweisbilder sind kein Maß — sie malen in einen Speicher-DC (`RenderMainToPng`). Der Bericht zu den vier Messpunkten kommt als Abschnitt ins Wellenprotokoll der Umsetzung | Abgelehnt: eine Versionsabfrage im Programm (Windows stuft von selbst herab); ein Schalter zum Abschalten (YAGNI); ein zweiter Versuch mit `WDA_MONITOR` nach einem fehlgeschlagenen Aufruf (die Beschreibung von Microsoft nennt als Fehlerfall eine Eigenschaft des Fensters — kein oberstes Fenster —, nicht des Werts; der zweite Versuch scheiterte genauso). **Ein Wert, ein Befehl, das Rücklesen entscheidet.** `release_readiness.py` verlangt den Spike-Bericht vor einem Release mit Block J und ohne offenen Messpunkt |
| (f) | Ausdrücklich bezeichnete 8-stellige Kundennummer (`Kunden-Nr. 12345678`) als eigenes Muster (`#24`, Rest 6) | **kein Muster in V1.** Eine Kundennummer allein ist keine Person; steht daneben ein Name, wird der geschwärzt. Ein Muster ohne Beleg aus dem Korpus erzeugt Fehlalarme auf jeder achtstelligen Zahl mit Beschriftung — für ein Schwärzungsprogramm so schlimm wie ein Leck (`DESIGN.md` §6). Kommt ein Beleg aus dem Korpus (Szene mit ungeschwärzter Kundennummer neben dem Namen), wird es eine opt-in Ebene | opt-in Ebene ab `v3.3.x`; bis dahin in „Mitgeführt" der Roadmap |
| (g) | `--merge-knowledge-pack` ohne `PRIVATESHOT_HEURISTICS_PATH` schreibt ins echte Profil (`#24`, Rest 2) | **Rückfrage vor dem Schreiben:** der Befehl nennt sein Ziel („das eigene Lernprofil“ — ohne Pfad) und verlangt `Ja`; `--yes` überspringt die Rückfrage für Skripte. Das Verhalten selbst bleibt: ein bewusst aufgerufenes Zusammenführen soll das eigene Profil ändern | Ziel als Pflichtargument (bricht den dokumentierten Ablauf in der README) |
| (h) | Zweiter Hotkey für die letzte Region (Block H): Vorgabe und Fehlschlag | **Vorgabe `Umschalt+Druck`** — die Taste, die Greenshot dafür vorgibt. Schlägt die Registrierung der Vorgabe fehl, kommt **kein** Dialog: Der Menüeintrag nimmt weiter auf, der Hotkey-Dialog zeigt „belegt“. Eine selbst gewählte Kombination, die nicht registriert werden kann, bekommt die Meldung wie beim Aufnahme-Hotkey. Die Registrierung wird in **S** am echten Schreibtisch gemessen, **bevor A4 gebaut wird**; schlägt sie dort fehl, wird die Vorgabe vor dem Bau neu festgelegt | Meldung wie beim Aufnahme-Hotkey (stört bei jedem Start, wer die Funktion nie nutzt); Vorgabe „Aus“ (die Funktion ist dann kaum auffindbar) |
| (i) | Zeitschwellenwerte (Start bis aufnahmebereit, Aufnahme bis erster Vorschlagskasten) | A1 misst beide (Referenzknoten, Median aus 20 Läufen) und legt sie ins Wellenprotokoll; Schwellenwerte als Abnahme werden erst nach der ersten Messung festgelegt | Schwellenwerte jetzt schätzen — eine Zahl ohne Lauf ist keine Messung |
| (j) | Tastaturwahl: weite Sprünge | Die Pfeiltasten bleiben fein (1 px, `Strg` 10 px, mit der Tastaturwiederholung von Windows); **`Bild ↑`/`Bild ↓`** springen den Punkt in die Mitte des Monitors darüber/darunter, **`Pos1`/`Ende`** in die Mitte des linken/rechten Randmonitors — mit Spann springt der Bereichs-Punkt, die Anker-Ecke bleibt. Alle vier Tasten sind im Overlay heute unbelegt (gemessen: Es wertet nur `Esc`, `Eingabe` und `Leertaste` aus) | `Strg`-Stufe auf 100 px (verlegt das genaue Treffen); keine Sprünge (ohne Maus sind es mit `Strg` rund sechs Sekunden je Monitorbreite); Beschleunigung nach Haltedauer (YAGNI) |

---

## 7. Teil (B): Vorbereitete Erweiterungshaken

### 7.1 Weitergeführt (aus `DESIGN.md` §5)

B-1 Eingangs-Naht Verschieben · B-2 Layout-Konstante Banner-Zeile · B-3 isolierte Lesung als
Schritt · B-4 Messachse Fallback · B-5 View-Zustand als eigene Struktur.

### 7.2 Neu

| Haken | Naht (wird benannt, nicht gebaut) | Dockt später an ohne Umbau |
|---|---|---|
| **B-6** Zeichen-Naht | `ui::Str(UiKey, …)` in `src/native/ui_strings.*`; ein Eintrag je Zeichenkette — Deutsch ab dem Bau des Katalogs, Englisch je Bereich mit A7b/A7c; Ratchet-Test gegen neue literale Zeichenstellen | jede weitere Oberfläche, das Help-HTML, der Installer |
| **B-7** Zustand „letzte Region“ | `struct LastRegion { int x, y, w, h; bool valid; }` im App-Zustand; Befehl `StartLastRegionCapture()` in `win32_capture.h` | benannte Bereiche (ShareX), Region je Monitor, „Erneut“ aus der Ablage |
| **B-8** Bedienungshilfen-Naht | die Treffer-Rechtecke der Kopfzeile und Werkzeugleiste sind bereits eine Tabelle (`ComputeStudioLayout`); ein künftiger Anbieter für Benutzeroberflächen-Automatisierung liest daraus | Fokus-Rahmen, Sprachausgabe der Zähler |
| **B-9** Export-Format | PNG ist die Invariante „geschriebene Datei = geprüfter Puffer“ | ein JPEG-Weg nur als **neue Achse** der Leck-Gates (geschriebene Datei wird gelesen) |
| **B-10** Sammel-Export | kein fünfter Exportweg | Export mehrerer Plätze, jeder einzeln durch `ResolveExportDoubts` |
| **B-11** Zeiger und Stempel | keine Bilddaten außerhalb der Kette | wählbarer Mauszeiger, Bild-Stempel, Wasserzeichen |
| **B-12** Zwischenablage-Einlesung | der Loader `LoadImageFileIntoEditor` ist der eine Einweg | Einfügen eines Bildes aus der Zwischenablage über denselben Loader-Pfad (RAM-only) |
| **B-13** Lupe im Overlay | Zeichnung des Overlays (`snip_overlay_paint.cpp`) | Vergrößerung am Zeiger beim Auswählen |
| **B-14** Touch-Verschieben | Befehl View-Verschieben (B-1) | Ziehen mit einem Finger über dem Bild auf Touch-Geräten |

### 7.3 Bewusst nicht vorbereitet (YAGNI, Non-Goals)

Cloud-Zwangsuploads, Video-/Schnitt-Suite, Konten, Rollen- oder Mandanten-Modell, Aktualisierer,
Automatisches Speichern, Texterkennung zum Kopieren (würde ungeschwärzten Text in die
Zwischenablage legen), Profile-Katalog in `F4` (drei Profile genügen), Miniaturkarte, Automatische
Erkennung von Gesichtern, Handschrift und Signaturen (bekannte Grenze; manueller Weg ist die
Maske).

---

## 8. Release-Architektur `v3.2.0`

Grundlage: `docs/RELEASE-CHECKLIST.md`. Reihenfolge und Zuständigkeit:

| Schritt | Wer | Was | Beleg |
|---|---|---|---|
| 1 | Agent (Welle 23a) | A1 auf einem Branch; CI grün; PR | Lauf-Link |
| 2 | Eigentümer | Merge nach `main` | — |
| 3 | Agent, auf Freigabe | Version an jeder Stelle, die ein Test vergleicht — `tests/test_version_consistency.py`: `APP_VERSION` in `package_portable.py`, `src/native/app_version.h`, beide Ressourcen-Skripte, `installer_main.cpp`, `diag_pipe.cpp`, der Import in `build_native.py`, die Versionszeichen der Oberfläche (`win32_app_state.h`, `win32_main_window_paint.h`, `dialogs_ui.cpp`), kein veraltetes `v3.0` in `README.md`; `tests/test_hardening_infra.py`: `README.md`, `README.de.md` (seit A1) und `CHANGELOG.md` nennen die laufende Version. `[Unreleased]` → `[3.2.0]` mit dem Hinweis auf `v3.0.0`/`v3.1.0` | beide Tests grün; `release_checks.py`: „Release identity“ grün |
| 4 | Eigentümer / Release-Maschine | Modelle holen, bauen und signieren, volle Suite, Showcase-PNGs **auf der Release-Maschine** neu rendern (`check_showcase_freshness.py --update`), `release_readiness.py` | 4/4 byte-identisch; GO |
| 5 | Eigentümer | Tag am gemergten Commit, Release mit `PrivateShot.exe` und `PrivateShot-Setup.exe`, Hinweistext auf die beiden unsicheren Tags | Release-Seite |
| 6 | Agent, auf Freigabe | winget-Manifest `3.2.0` (Version, URL, SHA-256 aus `SHA256SUMS.txt`, neue `DocumentUrl` auf das Wiki), Scoop-Manifest; PR gegen das winget-Verzeichnis. Der offene PR #500041 (`v3.1.0`) wird **geschlossen, nicht ergänzt** — ein Paketmanager soll den unsicheren Tag nicht verteilen (S10) | Validierung `winget validate`; #500041 ist zu |
| 7 | Eigentümer | Wiki synchronisieren, Video-Anhänge, Show-HN/Reddit (`docs/launch/`) | — |

Alles, was nach außen wirkt (Tag, Release, winget-PR, Scoop, Wiki, Launch), ist Owner-Go. Der Agent
bereitet die Artefakte vor und veröffentlicht nichts davon aus eigenem Antrieb.

---

## 9. Kontextblinder Gegentest (drei Läufe, Arbeiter anderer Modellfamilien)

Der vollständige Bericht — beide Urteile, jede übernommene und jede abgelehnte Änderung mit
Fundstelle, der Beleg-Audit der neuen Code-Angaben — liegt in eigener Datei, weil dieses Protokoll
sonst die 500-Zeilen-Grenze des Projekts überschreitet:
`docs/wave-23-review-privateshot-studio.md`.

| Lauf | Urteil | Zahlen |
|---|---|---|
| 1 — Auditor | 40 Behauptungen geprüft: 35 stimmen, 5 falsch; dazu 11 Querverweis-Befunde | alle Abnahme-IDs und Pfade der Schnitt-Tabelle existieren oder sind als „neu“ markiert |
| 1 — Kritiker | **nicht freigegeben**: 1 Blocker, 18 Major, 6 Minor/Notiz | nur die Befunde 19 bis 25 kamen an |
| 2 — Kritiker | **nicht freigegeben**: 2 Blocker, 6 Major, 5 Minor | 13 Befunde, vollständig; alle vier Freigabebedingungen abgearbeitet (Review-Datei, Teil 2) |
| 2 — Auditor | erste Liste: 8 stimmen, 2 teils, 1 falsch (eine Annahme des Prüfauftrags, nicht der Spezifikation); neue Code-Angaben: 11 stimmen, 1 teils | — |
| 3 — Stage-2-Gegenaudit (`subq-savant-1.5`, fremde Familie, kontextblind) | **REJECT**: 12 Befunde (5 Blocker, 7 Major) mit 5 Bedingungen, feindlicher Enterprise-Einkäufer; jede Code-Angabe danach am Baum geprüft, Schärfung übernommen — Endurteil der Stufe: **PASS** | `docs/wave-23-review-privateshot-studio.md`, Teil 3; Änderungen: Block N (Wand 2), T14–T16 (`DESIGN.md`), Abnahme N1–N9 und X5, Scheibe A8 (`ROADMAP.md`) |

Stand danach: Beide Blocker des zweiten Laufs sind am Quelltext bestätigt und in Wänden, Abnahme
und Schnitt-Tabelle behoben. Der dritte Lauf hat die korrigierte Fassung kontextblind gelesen,
REJECT gesprochen und seine Bedingungen wurden durch die Schärfung erfüllt (Teil 3, Abschnitt
3.3). Kein vierter Lauf hat die durch Teil 3 geänderten Abschnitte gelesen (§11 Nr. 14).

---

## 10. Reflexion (vier Linsen)

**Experten-Linse.** Ein Erfahrener würde zuerst die unsichere Download-Seite reparieren, dann die
vier sichtbaren Benchmark-Lücken schließen und die Lokalisierung als eigenen, gemessenen Bau
behandeln — nicht als Anhang. Dieser Plan tut genau das; er verzichtet auf den naheliegenden
Großumbau der 12 000-Zeilen-Datei, weil ein Release vor der Tür steht und ein Umbau nicht
nachweisbar verhaltensneutral ist.

**Blind-Spot-Scan.**

| Kategorie | Befund |
|---|---|
| Fehlerpfade | Jeder V1-Block hat Fehlerzustände; H: Region passt nicht mehr, Hotkey nicht registrierbar (die Vorgabe scheitert still), beide Hotkeys gleich, die Zeile des zweiten Hotkeys geht beim Speichern verloren (H10); I: Bereich zu klein; J: Aufruf schlägt fehl (Pille „sichtbar“), Vergleich endet auf einem Weg ohne Fenster (der Befehl nimmt das Hauptfenster selbst); K: Inline-Textfeld, Zuschnitt; L: Handbuchdatei fehlt (bestehende Meldung); M: fehlende Übersetzung fällt als Test, `lang=` geht beim Speichern verloren (M5) |
| Tests | Jeder Block hat einen Selbsttest am Fenstercode und ein Beweisbild, das gelesen wird; Ratchet für Zeichenketten; Seiten-Parität fürs Wiki. Der Pixel-Beweis J5 verlangt die positive Kontrolle — ohne sichtbaren Schreibtisch `[SKIP]`, nie PASS; auf jedem Knoten mit Schreibtisch ist er vor dem Release Pflicht. H4 prüft die Klemm-Rechnung rein, der echte Monitorwechsel bleibt Hand-Test. M1 zählt je überwachter Datei gegen eine festgelegte Baseline; H10 und M5 prüfen den Roundtrip der Einstellungsdatei |
| Security | T7–T10 neu; Export-Scopes unverändert vier; keine neuen Schreibpfade; `lang=` ist ein zusätzlicher Schlüssel in der bestehenden Datei |
| Performance | kein neues Per-Frame-Element; Katalog-Lookup ist eine Tabelle |
| Abhängigkeiten | keine neue Bibliothek. `SetWindowDisplayAffinity` gibt es seit Windows 7, der Wert `WDA_EXCLUDEFROMCAPTURE` seit Windows 10 2004; auf älteren Versionen stuft Windows selbst herab — keine Versionsabfrage und kein zweiter Versuch im Programm (Wortlaut der Microsoft-Beschreibung am 2026-12-29 nachgelesen) |
| State | Tastatur-Span hat genau einen Eigentümer (das Overlay) und endet auf drei Wegen; kein Zustand über Programmende |
| Nebenwirkungen | `Strg+Eingabe` und `Umschalt+Pfeil` sind im Overlay unbelegt (gemessen). Ob `Umschalt+Druck` frei ist, entscheidet erst `RegisterHotKey` auf dem Zielrechner — Windows registriert `Druck` selbst (Microsoft-Doku); deshalb Vorgabe mit stillem Fehlschlag (§6.4 h) und Messpunkt in S |
| Betrieb | CI-Schritte benannt; Release-Reihenfolge mit Zuständigkeit |

**3D-Blick.** Nah: Scheiben mit Pfadeigentum, keine zwei Arbeiter in einer Datei. Mittel: neue
Zustände an bestehenden Nahten (B-1, B-6, B-7), kein zweiter Code-Pfad für Tastatur und Region.
Fern: der Release ist der Meilenstein, an dem sich „99 % reif“ messen lässt — an der Zahl der Nutzer
mit den vier Datenschutz-Fixes, nicht an einer Prozentangabe.

**Advocatus Diaboli.**

| So kann der Plan scheitern | Gegenmittel |
|---|---|
| Der Release wartet weiter auf Freigaben, und die Features warten hinter ihm | A1 ist ohne Freigabe ausführbar; A3–A7 laufen auf Branches parallel; nur der Tag wartet |
| Die Lokalisierung wird ein halbes Ding | Etappen mit harten Vollständigkeitskriterien (M2); der Schalter erscheint erst, wenn der erste Weg vollständig ist |
| Das Overlay bekommt eine zweite, widersprüchliche Tastenlogik | eine Punkt-Variable, dieselben Treffer- und Übernahmeregeln; Test I2 vergleicht Tastatur- und Maus-Treffer |
| Der Ausschluss des Vergleichsblicks wird behauptet, aber nie gesehen: In der CI gibt es keinen sichtbaren Schreibtisch, J5 wäre dort ein Dauer-Skip | J5 verlangt die positive Kontrolle (ohne sie kein PASS); der Schreibtisch-Spike S läuft an einem echten Schreibtisch, sein Ergebnis kommt ins Wellenprotokoll, und das Release-Tor verlangt diesen Bericht (§6.4 e); Hilfe und Release-Text nennen den Rest (Zeichnung auf Anforderung, höhere Rechte) |
| Nach dem Vergleich bleibt das Hauptfenster aus jeder Bildschirmfreigabe verschwunden — ein Weg beendet ihn ohne Fensterhandle | der Ende-Befehl nimmt das Hauptfenster selbst; J2 prüft jeden Weg, J4 wacht über das Zeichen |
| Die Sprachwahl oder der zweite Hotkey ist nach der nächsten Einstellungsänderung weg | Leser und Schreiber der Einstellungsdatei in einem Zug; H10 und M5 prüfen den Roundtrip |
| T7 wird als „absolut sicher“ verkauft | Hilfe und Release-Text nennen die Grenze: Standard-Übertragung und -Aufnahme, nicht ein privilegierter Prozess |
| Die Wand wächst und wird unlesbar | zwei Wände nach Lebensbereich (Aufnehmen/Öffnen, Editor-Sitzung), je unter 300 Zeilen |

---

## 11. Grenzen dieser Welle, ehrlich

1. **Kein Code, kein Lauf auf Windows.** Alle „gemessen“-Angaben stammen aus dem Quelltext und den
   öffentlichen Metadaten dieses Baums, nicht aus einem neuen Binär-Lauf.
2. **Wiki nur auf Seitenebene verglichen** — über die öffentliche Seitenliste (12 Seiten gegen
   10 Dateien in `docs/wiki/`; `Contributing`, `Overview and Features`, `Release Checklist`
   haben keine Datei). Der Inhalt der Wiki-Seiten wurde nicht gelesen; die
   Inhalts-Synchronität ist ungeprüft.
3. **Die Zahl der Zeichenketten ist eine Zählung, keine Aussage über den Umfang** (1 719
   `L"…"`-Literale mit drei oder mehr Buchstaben in `src/native/*.{cpp,h}`; darunter sind auch
   Zeichenketten, die keine Oberflächentexte sind, und gleiche Texte an mehreren Stellen). Die
   Zahl der Katalog-Einträge liefert erst die Umsetzung.
4. **Die Benchmark-Spalten** stammen aus öffentlichen Hilfen, nicht aus einer Messung an den
   Programmen selbst.
5. **Block G** wird hier aus dem Wellenprotokoll 22 und dem Quelltext auf die Wand gebracht; der
   gemessene Beleg bleibt der Windows-CI-Lauf über den pytest-Wrapper. Die vier Bilder des
   Ablage-Renderers wurden in dieser Welle nicht neu gerendert und nicht angesehen.
6. **Was ein Fensterwechsel bei geöffnetem Auswahl-Overlay bewirkt, ist heute nicht
   spezifiziert** — das Overlay hat keine Fokusbehandlung. Block I legt für seinen Spann fest,
   dass er endet; für das Overlay selbst bleibt der heutige Zustand, bis er gemessen ist.
7. **Die Zahl der Zeichenketten je Bereich ist eine Schätzung** aus der Verteilung der literalen
   breiten Zeichenketten auf die Dateien (Oberfläche des Datei-Wächters rund 240, Editor rund
   150, Dialoge rund 110, Installer rund 110 — darunter auch keine Oberflächentexte). Die genaue
   Zahl liefert der Katalog der Umsetzung.
8. **Was in dieser Fassung nachgeprüft wurde (zweite Ausführung der Welle, gleicher Stand
   `3de2b03`):** Alle Zahlen und Dateiangaben der Tabelle 1.1 und der Schieflagen gegen den Baum
   und gegen GitHub (`gh`), die API-Fakten von Block J gegen die öffentliche Microsoft-Doku, die
   Wiki-Seitenliste gegen die öffentliche Wiki-Seite. Dabei korrigiert: #24 hat zwei Reste, nicht
   vier (S7); der winget-PR ist offen und zeigt auf den unsicheren Tag (S10); das Manifest hat
   keine `DocumentUrl`; `SetWindowDisplayAffinity` ist älter und die Herabstufung macht Windows
   selbst; die Beweisbilder lesen keinen Bildschirm. Nicht geprüft wurde irgendetwas an einer
   laufenden Binärdatei — dafür ist der Spike S (§6.4 e und h) da.
9. **Keine Zeitmessung.** Startzeit bis zur Aufnahmebereitschaft und Zeit bis zum ersten
   Vorschlagskasten sind in diesem Paket nirgends belegt — es gibt keine Zahl aus einem Lauf.
   A1 misst beides (§6.4 i); Schwellenwerte erst danach.
10. **Drei Dokumente liegen über der 300-Zeilen-Grenze des Projekts:** `docs/SPEC_WALL.md`,
    `docs/ACCEPTANCE_TESTS.md` und dieses Protokoll. Die Wand wird beim nächsten Block, der dazu
    kommt, nach Lebensbereich geteilt (Aufnahme gegen Öffnen) — so wie die zweite Wand entstanden
    ist; die Abnahme ebenso, wenn der erste neue Schalter dazukommt. Der Gegentest-Bericht liegt
    aus demselben Grund in eigener Datei (`docs/wave-23-review-privateshot-studio.md`), sonst
    hätte dieses Protokoll die 500-Zeilen-Grenze überschritten. Die Abschnitte 1 bis 5 dieses
    Protokolls sind der Ist-Stand dieser Welle und werden nicht fortgeführt; die
    Umsetzungswellen schreiben eigene Protokolle.
11. **Vom ersten Kritiker-Lauf kamen nur die Befunde 19 bis 25 an** (Review-Datei, Teil 1). Die
    Befunde 1 bis 18 sind nicht einzeln aufgelöst; behandelt sind die vier Freigabebedingungen
    aus seinem Schlussurteil.
12. **Kein dritter Lauf hat die nach dem zweiten Kritiker geänderten Abschnitte gelesen** — die
    Spike-Zeile S, die Sprungtasten, die Einstellungsdatei als Rundlauf, der zweite Befehl von
    Block J. Der zweite Lauf brauchte rund 7 Mio. Token in 50 Minuten. Ersatz, kein Gleichwertiges:
    Jede Code-Angabe seiner 13 Befunde am Quelltext nachgelesen, die Microsoft-Beschreibung
    wörtlich, zwölf neue Code-Angaben dieser Fassung durch einen Beleg-Auditor (Review-Datei,
    Teil 2). Beide Urteile lauten „nicht freigegeben“; die Bedingungen beider Läufe sind
    abgearbeitet, ein Freigabe-Urteil gibt es nicht.
13. **Der Schreibtisch-Spike S ist nicht geleistet.** Ob `Umschalt+Druck` neben dem Aufnahme-Hotkey
    (`Strg+Umschalt+S`) registriert und was der Schutz auf einem echten Bildschirm einer
    Übertragung zeigt, ist weiterhin ungemessen. S ist die erste Handlung der Umsetzung, vor A4.
14. **Der dritte Lauf (Stage 2) sprach REJECT zu dieser Fassung** — 12 Befunde, 5 Bedingungen
    (Teil 3 der Review-Datei). Seine Schärfungen (Block N, T14–T16, Abnahme N1–N9 und X5,
    Scheibe A8) hat kein weiterer kontextblinder Lauf gelesen; ihre Code-Angaben sind am Baum
    nachgeprüft, die Hand-Testzeilen von N sind erst Belege, wenn die Umsetzung sie läuft.
