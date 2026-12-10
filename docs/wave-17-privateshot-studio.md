# Wave 17 — Blaupause: Benchmark & Enterprise-Blaupause (Spec-Stufe, kein Code)

Diese Welle ist eine Spec-Stufe: **kein Produktcode wird geändert.** Sie liefert die
verbindliche Bauplanung für die zwei offenen Kernfunktionen aus der Wave-16-Abnahme —
das Verschieben/Zoomen im Editor (§4b) und die native zweite Lesung der Token-Box (§4a) —
plus die unbestechliche Bestands-Validierung und die vollständige Domänen-Landkarte.

Das „Harte Gesetz" (eine echte Kernfunktion statt reiner Meta-Doku) wird so erfüllt:
Die Blaupause macht aus zwei `architectural_ripple`-Befunden **umsetzungsfähige, messbar
abnehmende Kernfunktionen** — Verhalten auf der Wand (Blöcke D und E), Abnahmeprüfungen mit
Beweisbildern, Ziel-Datenmodell und Bedrohungsmodell in `DESIGN.md`. Die Umsetzungswelle
danach baut genau das; nichts muss neu diskutiert werden.

Artefakte dieser Stufe: `DESIGN.md` (neu), `docs/SPEC_WALL.md` (Blöcke D, E),
`docs/ACCEPTANCE_TESTS.md` (Blöcke D, E), `ROADMAP.md` (Wellen-17-Einträge), dieses Blatt.
`studio_docs/` wird bewusst nicht angelegt (kein dritter Ablageort — siehe `DESIGN.md` Kopf).
Branch: Stage 1 liegt auf `main` (`89f4707`), Stage 2 setzt darauf auf (`fleet/job-mxhibs5l-9981f0`).
Kein Merge, kein Tag, kein Publish.

## Rollen-Grill vor der Spec (Reverse Grill / EGM)

| Rolle | Prüfung | Ergebnis |
|---|---|---|
| Produktleiter & Benchmark | Tischnummer gegen ShareX/Greenshot; 15-Minuten-OSS-Substitutionscheck | Beide Konkurrenten verschieben und zoomen stufenlos ohne Verlust des Ausschnitts — die Verschiebe-Lücke ist der direkteste Benchmark-Bezug. Substitutionscheck: ShareX/Greenshot liefern Aufnahme+Annotation+Scroll-Capture, aber keine Redaktion-erst-Engine mit Export-Gate, Zweitlesung, RAM-Nullung; die Differenzierung besteht. Details: `DESIGN.md` §4. |
| Architekt (Clean-Room) | Ist-Zustand aus dem Code, Datenmodell, Nähte | View-Zustand (Versatz, Maßstab, Modus) mit fünf Invarianten; Verschieben als gemeinsamer Befehl für alle Eingänge; isolierte Lesung als aufrufbarer Schritt statt privater Methode; fünf Erweiterungshaken ohne YAGNI-Pflichten (kein Config-Schreibpfad, kein Rollen-Modell). Details: `DESIGN.md` §1, §2, §5. |
| Security / Zero-Leak | Zero-Code-Bedrohungsmodell: Rollenmatrix, Sitzungs-Isolation, Export-Scopes, Tier-Klassen | Ehrliche Abbildung statt Behauptung: keine Rollen (ein lokaler Nutzer), Grenzen laufen gegen Datenabfluss; Sitzungs-Nullung bleibt Regel; 4 Exportwege hinter einer Pforte; Tier 1 Geheimnisse / Tier 2 Personendaten / Tier 3 Chrome. Fünf Bedrohungen T1–T5 mit offenem Rest — genau die zwei offenen Reste sind A und B. Details: `DESIGN.md` §3. |
| UX / Handling | Bedienbarkeit der langen Streifen; Barrierefreiheit | Mausrad = senkrecht verschieben, Ziehen = frei, Zoom hält den Ausschnitt; Maßstab-Untergrenze 10 % bleibt (bei 2 % ist eine Schwärzung nicht erkennbar). Tastatur (Pfeile, Bild auf/ab) und `Strg`+Rad sind Hook B-1 an denselben Befehl — kein V1-Umfang. |
| QA | Ist jede Zusage messbar, ohne dass Code existiert? | Blöcke D (D1–D8) und E (E1–E5) in `ACCEPTANCE_TESTS.md`: jeder Beweis trägt seinen Rücklese-Maßstab (Streifenzeilen, Fokuspunkt ±1 px, `entfernt=2`, 0 Fehlalarme). Der E-Maßstab ist ein Engine-Lauf — kein Schluss aus dem Text (Wellen-15-Regel). |
| Präsentation / Demo | Was gehört ins Show-HN-Erzähl, was in den Code? | Vorsprung (Export-Gate, Zweitlesung, leere PE-IAT) ist Erzähl der Owner-Aktion; die Verschiebe-Lücke ist Code. Die 4 Showcase-PNGs bleiben Owner-Aktion auf der Release-Maschine. |
| Hostile Buyer | Wird die Spec scheitern? | Zwei Fallstricke abgefangen: die Banner-Zeilen-Entscheidung blockiert nicht (Default „bei Bedarf", Umkehrung = Ein-Zeilen-Flip); keine Schalter-/Diagnose-Namen in der Spec erfunden — die Umsetzungswelle nennt den Aufruf, die Spec fixiert das gemessene Ergebnis. |

## Reflexion (4 Linsen, vor dem Schreiben angewandt)

- **Experten-Linse:** übernommen — kein dritter Doku-Ort, `DESIGN.md` nur für die Blaupause;
  Verhalten/Messung bleiben getrennt (Wand vs. Abnahme). Geändert — die Tastatur-Verschiebung
  war zunächst im V1-Umfang, ist nach dem UX-Grill Hook B-1 (denselbe Befehl, kein neuer Pfad,
  minimaler Wellen-Scope).
- **Blind-Spot-Scan:** übernommen — alle Grenzzahlen neu hergeleitet und die Herleitung daneben
  geschrieben (`DESIGN.md` §1: 6 240 Zeilen mit Banner, 6 500 ohne); „Verschieben kopiert nicht"
  als Invariante statt als vermeidbare Implementierungs-Anmerkung (Privacy, T2); kein neuer
  Diagnose-Ausgang versprochen, dessen Existenz nicht feststeht.
- **3D-Blick:** Nah — View-Zustand als eigene Struktur neben dem Zeichnen. Mittel — isolierte
  Lesung als Schritt, damit Label/Wert und Kartenzusammenwuchs andocken können. Fern —
  Release-Schuld (72+ Commits nach `v3.1.0` unveröffentlicht, Showcase-PNGs, Show HN/Reddit/
  Scoop/winget) bleibt Eigentümer-Entscheidung und ist in der Landkarte verzeichnet, nicht
  in dieser Welle gelöst.
- **Advocatus Diaboli:** „Die Spec verspricht mehr, als die nächste Welle beweisen kann" —
  abgefangen: jede Zusage hängt an einem benannten Beweis (Beweisbild, Rücklesung, Engine-Lauf).
  „Der Engine-Lauf für E ist unmöglich, weil der CI-Läufer Windows-OCR nutzt" — abgefangen:
  die Spec fordert den Lauf mit vorgewähltem Fallback auf Knoten oder Läufer und nennt den
  Aufruf erst in der Umsetzungswelle.

## Bestands-Validierung (unbestechlich, Stand `main` @ `fde660f`)

**Was trägt (gemessen, nicht behauptet):**
- Die drei Wege ins Bild stehen auf `main` (`bc09193`): Bilddatei öffnen, Fenster-Klick,
  Scrollbereich — mit sechs angesehenen Beweisbildern und 859 pytest-Prüfungen grün (CI-Lauf #80).
- Alle vier Exportwege stehen hinter einem Export-Gate; die Leck-Gates messen den echten
  Schreibpfad; die Privacy-Gates laufen als CI-Wache bei jedem Lauf.
- Übergabe-Gates (Linux-Knoten, Stand `bc09193`): pytest 801 grün / 66 übersprungen, ruff und
  mypy sauber, Zero-Leak-Hygiene 0 Funde.

**Wo es schiefliegt (und wohin die Blaupause lenkt):**
1. **Editor kann lange Streifen nicht prüfen** (Abnahme §4b, `architectural_ripple`): das
   Kernversprechen „jede Schwärzung prüfen, bevor gespeichert wird" bricht ab 6 240 Zeilen
   (mit Banner; 6 500 ohne) — die Scroll-Aufnahme nimmt bis 12 000. → Kernfunktion A (§1).
2. **Native zweite Lesung fehlt im Fallback-Zweig** (Abnahme §4a, `architectural_ripple`):
   die Referenz hat sie, der Spiegel nicht; auf der ausgelieferten Engine ist es kein Leck
   (CI-Lauf 62), der Fallback bleibt offen und braucht einen Engine-Lauf. → Kernfunktion B (§2).
3. **Release-Schuld:** alles nach dem Tag `v3.1.0` ist unveröffentlicht; Showcase-PNGs auf der
   Release-Maschine, Show HN/Reddit/Scoop/winget warten auf den Eigentümer. → Kein Scope dieser
   Welle; in der Landkarte als offener Owner-Posten geführt.
4. **Dateigrößen:** `main_win32.cpp` (9 260 Zeilen) und `scroll_capture_window.cpp` (376 Zeilen)
   liegen über der Teilungs-Grenze — eigener Architektur-Schritt, nicht mit A/B vermischt.
5. **Knoten-abhängige Messungen:** der 600 × 2 366 px-Streifen des Wave-16-Knotens wurde vom
   CI-Läufer nicht reproduziert (dort 2 270 px). Regel bleibt: Zahlen per Lauf, nie als
   Schwelle behaupten.

## Domänen-Landkarte (vollständig, auch was nicht sofort gebaut wird)

| Weg in den Editor | Zustand | Grenzen/Lücken |
|---|---|---|
| Bereichsaufnahme (Hotkey, Startkarte, Timer, Edge-Slider) | gebaut, CI-geprüft | Kontextmenüs anderer Programme schließen sich (Timer ist der Weg) |
| Fenster-Klick im Overlay | gebaut (Wave 16), CI-geprüft | Win-11-Ecken bis 8 px Hintergrund; andere Sitzung/virtueller Desktop nie Ziel |
| Scrollbereich (Stitcher) | gebaut (Wave 16), CI-geprüft | nur senkrecht; periodisch gleicher Inhalt; große leere Flächen; Animation |
| Bilddatei öffnen (5 Einstiege, 6 Formate) | gebaut (Wave 16), CI-geprüft | WebP nie byteweise dort, wo ein Decoder liegt (Skip nennt die Antwort) |
| Editor-Kette (Scan → Boxen → Ebenen → Bearbeitung → Gate) | gebaut | **A: Streifen über 6 240/6 500 Zeilen an den Enden unprüfbar** |
| Erkennung (Windows-OCR + Fallback, Geheimnisse hinter Labeln, Schlüssel-Rescue, opt-in IP) | gebaut, gemessen | **B: Fallback-Zweig ohne zweite Token-Lesung**; zerstörter Namensbestandteil ohne Separator bleibt außer Reichweite der Fail-Safe-Regel |
| Export (4 Wege + eine Pforte), Wächter (`F9`), Lernen + Knowledge Hub (`F8`) | gebaut, CI-geprüft | Wächter-Eintritt in die Bearbeitung noch nie auf einem Windows mit Desktop durchlaufen |
| Anzeige/Hilfe (Hilfe, Wiki, README) | aktuell (Wellen 15/16) | nach A/B: Hilfe und Wiki im selben Arbeitsgang ergänzen (X3-Regel) |

**Offene Owner-Posten (nicht in dieser Welle):** Merge/Release nach `v3.1.0`, Showcase-PNGs auf
der Release-Maschine, Show HN/Reddit/Scoop/winget #500041.

## (A) V1-Kernumfang der Umsetzungswelle — konkret und vollständig testbar

| # | Funktion | Wand | Abnahme | Beweis |
|---|---|---|---|---|
| A1 | Verschieben im Editor: Mausrad senkrecht, Ziehen frei, Zoom hält den Ausschnitt, Untergrenze 10 % | Block D | D1–D6, D8 | zwei Beweisbilder (Streifen oben/unten hingeschoben) + Zoom-Anker-Beweisbild, je mit Rücklesung |
| A2 | Streifen jenseits der Fensterhöhe an beide Enden erreichbar | Block D | D4 | Beweisbilder > 6 240 Zeilen, erste/letzte Zeile sichtbar |
| A3 | Verschieben kopiert nicht; kein Bildinhalt verdeckt Banner/Knöpfe | Block D, `DESIGN.md` Invarianten 4/5 | D6 (Pixelvergleich), D7 (Wellen-16-Rücklesungen bleiben grün) | dieselben sechs Bilder + neue |
| A4 | Native zweite Token-Lesung im Fallback-Zweig | Block E | E1–E5 | Engine-Lauf: S18 `entfernt=2`, `rest=0`, 0 Fehlalarme; keine neue Region sonst |

## (B) Vorbereitete modulare Erweiterungshaken

| Hook | Anbindung | Aufwand bei Andocken |
|---|---|---|
| B-1 Tastatur (Pfeile, Bild auf/ab), `Strg`+Rad-Zoom | derselbe Verschiebe-/Zoom-Befehl, neuer Eingang | klein — kein neuer Pfad |
| B-2 Banner-Zeile immer frei | benannte Layout-Konstante, Eigentümer-Flip | Ein-Zeilen-Änderung + Prüfung |
| B-3 Isolierte Lesung für Label/Wert, Kartenzusammenwuchs | aufrufbarer Schritt (§2) | mittel — Regel anschließen, Messung über dieselbe Achse |
| B-4 Messungsachse nativer Fallback | Detektor-Achse misst den Fallback-Zweig dauerhaft | klein, fällt mit A4 an |
| B-5 Miniaturkarte/Laufleiste | View-Zustand als eigene Struktur | mittel — nur Zeichnen + Befehl |

Bewusst nicht vorbereitet (YAGNI, `DESIGN.md` §5): Konfigurationsdatei, Rollen-/Mandanten-Modell,
Speichern des View-Zustands.

## Grenzen, ehrlich

1. **Kein Code, keine neue Messung.** Die Zahlen dieser Blaupause sind aus dem Code hergeleitet
   (Herleitung in `DESIGN.md` §1) oder aus den Wellen 15/16 übernommen — beide sind markiert.
   Der Engine-Lauf für Block E steht noch aus und ist die Pflicht-Aufnahme der Umsetzungswelle.
2. **Die Banner-Zeilen-Entscheidung** bleibt Eigentümer-Entscheidung; die Blaupause legt nur den
   Default fest, damit die Umsetzung nicht blockiert.
3. **Kein Merge, kein Tag, kein Publish.** Stage 1 liegt auf `main` (`89f4707`), Stage 2 setzt
   darauf auf (`fleet/job-mxhibs5l-9981f0`).
4. **Die Landkarte erhebt keinen Anspruch auf neu gefundene Lücken** — sie konsolidiert die
   dokumentierten Grenzen der Wellen 15/16; neue Entdeckungen gehören in die Abnahme der
   Umsetzungswelle.

## Stage 2 — Blindes Cross-Family-EGM & Lücken-Veto (2026-12-10, `fleet/job-mxhibs5l-9981f0`)

Die Stage-1-Blaupause wurde von einer anderen Modellfamilie kontext-blind angegriffen:
`subq-snap-latest` (kalibrierte noul/choice/score-Gates) über nur die vier Spec-Dateien —
keine Gesprächshistorie. Die freie Savant-Anfrage (`subq-savant-1.4`, minimal effort) lief
nach 240 s in den Leerlauf — das bekannte Muster dieser Flotte (snap schließt Gates, freie
Anfragen brauchen zu viel Reasoning); die snap-Gates tragen das Urteil.

| # | Befund | Schwere | Modell-B-Gate (noul) | Schärfung |
|---|---|---|---|---|
| 1 | „Ziehen mit gehaltener linker Taste über dem Bild = frei verschieben" bricht die Kerngesten: das Standard-Werkzeug Schwärzen zeichnet und vergrößert Regionen mit der linken Taste, „Auswählen" bewegt/vergrößert Ebenen, Stift/Textmarker/Freistich/Zuschnitt/Pipette ziehen ebenfalls (aus dem Bestand gelesen, nicht behauptet) | **Blocker** | 0.9997 | Verschieben läuft über die **mittlere Taste** (gestensgleich mit ShareX); die linke Taste behält jede Bearbeitungs-Geste. Wand D (Gesten, Regeln), `DESIGN.md` §1/§4, Abnahme D2 |
| 2 | Startzustand überhoher Bilder undefiniert: Einpass läge unter dem 10-%-Boden (12 000 Zeilen ÷ 650 px ≈ 5 %), „mittig, Versatz 0" und Boden widersprechen sich für diese Bilder | MAJOR | 0.9974 | Der Boden ist der Einpass-Startzustand: Maßstab 10 %, erste Zeile oben sichtbar. Wand D (Regeln), `DESIGN.md` §1 Invariante 1, Abnahme D9 (neues Beweisbild) |
| 3 | Kein definiertes Zurück zur Übersicht nach Verschieben/Zoomen | MAJOR | 0.9556 | Der bestehende Maßstab-Knopf (Prozent-Anzeige zwischen „−" und „+") stellt Versatz (0, 0) und Einpass-Modus wieder her. Wand D (Gesten/Regeln), Abnahme D12 |
| 4 | „RAM only" ohne Auslagerungs-Vorbehalt ist eine Überbehauptung | MAJOR | 0.9767 | Neue Bedrohungszeile T6 (Auslagerungsdatei/Ruhezustand) als benanntes Restrisiko. `DESIGN.md` §3 |
| 5 | Verschieben kann das Bild ganz aus der Arbeitsfläche schieben — Bildverlust widerspricht „jede Schwärzung prüfen" | MAJOR | — (eigener Befund, modellneutral) | Klemm-Invariante 6. Wand D (Regeln), Abnahme D10 |
| 6 | View-Operationen könnten Verlaufs-Einträge erzeugen | MINOR | 0.11 (kein Blocker) | Ein-Satz-Regel (Invariante 7); Abnahme D11 mit positiver Kontrolle |
| 7 | Fenstergrößen-Änderung in der Wand unbestimmt | MINOR | — (eigener Befund) | Regel: einpassen → neu einpassen, ausdrücklich → Maßstab bleibt, Versatz geklemmt. Wand D (Regeln), Invariante 8 |

Erweiterungshaken-Prüfung: B-1 bis B-5 tragen; B-1 um `Umschalt`+Rad (waagerecht) ergänzt.
Enterprise-Linse (Rollen, Export-Scopes, Mandanten-Isolation, IDOR, Webhook-/Migrationsverträge,
Offline/Wiederverbinden, Sitzung/Wiederholung): die §3-Abbildung bleibt ehrlich und vollständig —
ein Werkzeug ohne Netzfläche hat diese Flächen schlicht nicht; die einzige echte Öffnung war T6.
Die Tier-Regeln (T1–T3) bleiben unverändert.

**Urteil: PASS für Stage 3 nach Schärfung.** Modell B wählt PASS mit 0.997 (REJECT 0.003); die
Block-D-Reife vor der Schärfung lag bei ~5/10 („umsetzbar, aber mit Gesten-Mehrdeutigkeit").
Scope, Messschienen (Beweisbilder, Rücklesungen, Engine-Lauf) und Architektur der Blaupause
stehen; jeder Befund ist ein Wand-/Abnahme-/DESIGN-Edit — kein Produktcode wurde geändert.
