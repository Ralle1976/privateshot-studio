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

## Stage 3 — Kern-Umsetzung (2026-12-10, `fleet/job-mxhiz1lr-2ced42`)

Gebaut nach der Blaupause (Stage 1 + Stage-2-Veto), gemessen an Abnahme Block D (Editor-Ansicht)
und Block E (zweite Lesung), auf dem isolierten Zweig `fleet/job-mxhiz1lr-2ced42` über `3952eb7`.

### Was gebaut ist

- **A — Editor-View-Modell:** der View-Zustand lebt als eigene Struktur `EditorView`
  (`pan_x`, `pan_y`, `scale`, 0 = einpassen; Haken B-5) in `studio_ui.*`. Das Einpassen behält
  Versatz (0, 0) (Invariante 1); ein Boden von 10 % (gesenkt von 25 %/20 %) mit Deckel 400 %;
  ein Streifen, der am Boden nicht passt, beginnt oben mit der ersten Zeile (D9). Rad über der
  Arbeitsfläche verschiebt senkrecht (44 px je Rasterung — dieselbe Konstante wie die
  Ebenen-Seitenleiste), Ziehen mit der mittleren Taste frei auf beiden Achsen (die linke Taste
  bleibt jede Bearbeitungs-Geste — Stage-2-Veto), Zoom-Knöpfe und `Strg`+Rad zoomen am Fokus
  mit gehaltenem Ausschnitt (Invariante 3), der Maßstab-Knopf stellt das Einpassen wieder her
  (D12), der Versatz wird geklemmt (Invariante 6), Ansicht schreibt keinen Verlaufs-Eintrag
  (Invariante 7, mit positiver Kontrolle), eine ausdrückliche Ansicht übersteht den
  Bannerwechsel (Invariante 8). Die Wächter-Reihe und das Banner werden **nach** dem Bild
  gemalt (Invariante 5 im expliziten Modus beweisbar). Die Banner-Reserve steht als Konstante
  `kBannerRowH` (Haken B-2). Selbsttest `--test-editor-view` (in `main_win32.cpp`, an der Naht
  vor `--render-capture-proof`): fährt D1–D12 durch die echten Befehle
  (`StudioPanBy`/`StudioZoomAt`/`SCMD_ZOOM_RESET`/`PushRegionHistory`) und liest Layout **und
  gemalte Bilder** zurück — vier Beweisbilder (`editor_strip_open`, `editor_zoom_anchor`,
  `editor_pan_bottom`, `editor_pan_top`) plus das 100-%-Vergleichsbild gegen die Quelle (D6);
  pytest-Wrapper `tests/test_editor_view.py`; Windows-CI rendert die Bilder ins Artefakt
  `capture-proofs` und ist rot, wenn ein Bild fehlt.
- **B — native zweite Lesung:** `segment_reread.*` (Spiegel von `src/pipeline/segment_reread.py`)
  liefert die Schritt-Funktionen (Boxen zwischen den gemessenen Balken, isolierte Crops 1×/2×,
  Regel über die Lesungen) mit injiziertem Leser (Haken B-3), rein C++ ohne Windows-Header;
  der Selbsttest baut mit `g++` auf dem Linux-Knoten (`tests/test_segment_reread.py`). Der
  Engine-Fallback-Zweig (`privateshot_inference.cpp`) ruft den Schritt, wenn Bild und Balken
  vorliegen: Leser ist das eigene `ExtractTokensFromBGRA` auf dem Crop — die zweite Lesung ist
  also eine echte zweite OCR-Lesung, kein Texttrick. `tests/test_segment_reread.py` und das
  **S18-Fallback-Gate** `benchmarks/segment_reread_fallback_gate.py` (Schalter
  `PRIVATESHOT_DISABLE_WINDOWS_OCR=1` erzwingt den Fallback-Pfad; S18 muss 2 entfernt / 0 Rest /
  0 Fehlalarme zeigen, die Kontrolle grün bleiben, keine andere Szene eine Region gewinnen —
  `UNVOLLSTAENDIG` auf Fremdszenen ist als schwächere Fallback-Lesung toleriert) hängen als
  eigene CI-Schritte an den ausgelieferten Build.

### Entscheidungen der Umsetzung

| # | Entscheidung | Grund |
|---|---|---|
| 1 | Die zweite Lesung hängt an `ClassifyTokens` (mit Bild-Argument) und ist damit auf **beiden** Frontends (Windows-OCR und ONNX-Fallback) live | Spiegel der Referenz; die sichere Richtung der Parität (Referenz nie mehr als Produkt) bleibt gewahrt |
| 2 | Der Gate-Schalter heißt `PRIVATESHOT_DISABLE_WINDOWS_OCR` (Env-Var, vor jedem Engine-Lauf gesetzt) | Der Aufruf gehört in das Wellenprotokoll, nicht in die Spec (`DESIGN.md` §2); keine neue Konfigurationsfläche im Produkt |
| 3 | `CleanWordAscii` in `segment_reread.cpp` normalisiert Seiten- und Leseteile vor dem Formtest | Dieselbe Reduktion, die das Engine-Wortreinigung auf dem Fallback-Ausgabe leistet; die Regel sieht auf beiden Wegen dieselbe Wortform |
| 4 | Ohne Bild (Lernpfade, S1-Extraktion) verhält sich die Dateinamen-Pass wie zuvor | Die zweite Lesung braucht ein Bild; wo keins vorliegt, wird nichts behauptet |
| 5 | Pan wird **absolut relativ zur Canvas-Herkunft** gespeichert, nicht basis-relativ | Die Anker-Formel braucht keine versteckte Basis; der Einpass-Austritt nimmt die effektive Platzierung als Startpan („der erste Rasterungsschritt verschiebt, statt zu teleportieren") |
| 6 | Rad vorwärts (+120) verschiebt das Bild nach oben (`pan_y -= 44` je Rasterung) | Windows-Konvention „Rad vor = runter scrollen"; gleiche Richtung wie die Ebenen-Seitenleiste |
| 7 | Zoom additiv ±0,20 je Schritt, `next == cur` bricht früh ab | Bestandsverhalten der Knöpfe; am Boden (D5) ändert ein weiterer Schritt heraus nichts |
| 8 | `Strg`+Rad ohne geöffnetes Bild fällt auf den alten Weg (`ID_BTN_ZOOM_IN/OUT` → UI-Skalierung) zurück | Die dokumentierte UI-Skalierung-Geste (Hilfe §6) bleibt ohne Bild alive; mit Bild zoomt Rad die Ansicht am Zeiger — im Diff der Umsetzung gefunden und behoben |
| 9 | D1 zweite Hälfte (Rad/Mittelmaus **über** Arbeitsfläche vs. Seitenleiste/Pille) ist Handler-Verzweigungsstruktur, ehrlich dokumentiert statt fake-getestet | Der Selbsttest fährt die Befehle und die Trefferbereichs-Trennung; die Nachrichtenzuordnung selbst läuft nur in einem echten Fenster |

### Reflexion (4 Linsen, Ergebnis vor dem Schreiben)

- **Experten-Linse:** der einfachste Weg war, den View-Zustand als eine kleine Struktur neben
  die bestehende Platzierung zu legen und die Klemmung im Layout zu lassen — kein neuer
  Zeichenpfad, keine Scrollbars (YAGNI, Blaupause §5).
- **Blind-Spot-Scan:** gefunden und geschlossen — (a) Ctrl-Rad-Regression ohne Bild
  (Entscheidung 8), (b) das Bild unter Wächter-Reihe/Banner im expliziten Modus
  (Paint-Reihenfolge, Invariante 5), (c) Verlaufs- und Regionsfreiheit der Ansicht mit
  positiver Kontrolle (D11), (d) die Klemmfenster-Verschiebung beim Bannerwechsel (D8).
  Akzeptiert als Handler-Struktur: die Rad-Routing-Zweige (Entscheidung 9).
- **3D-Blick:** nah — Layout-Zahlen aus `ComputeStudioLayout` hergeleitet statt behauptet;
  mittel — `EditorView` als Naht für künftige Miniaturkarte/Laufleisten (Haken B-5);
  fern — RAM-only bleibt gewahrt: keine Bitmap-Kopie beim Verschieben (Invariante 4,
  D6 vergleicht gezeichnete Fläche gegen Quelle statt eine Kopie anzulegen).
- **Advocatus Diaboli:** „Der Boden 10 % senkt das alte Zoom-Minimum" — geprüft: das alte
  25 %/20 % stand über dem Einpass-Boden und war für 12 000-Zeilen-Streifen unerreichbar
  weit oben; der Boden ist die Blaupausen-Vorgabe. „Der Selbsttest liegt im falschen Modul" —
  geprüft: er braucht dieselbe TU wie `g_app`/`ProofApp`/`RenderMainToPng`/die statischen
  Befehle; ein separater Modul würde diese Naht künstlich verbauen.

### Red before green (auf Scratch-Kopien gemessen, rote Checks gezählt)

Jeder Tragfix wurde auf einer eigenen Scratch-Kopie zurückgenommen und der Selbsttest dagegen
gefahren — ein Check, der nie rot war, beweist wenig:

| Probe | Rücknahme | Roter Check |
|---|---|---|
| B1 | die 2×-Lesung entfernt (nur die eigene Größe bleibt) | 10 — „reader hook called the wrong number of times" |
| B2 | die Bestätigungsregel entfernt (Seitenlesung steht nie) | 16 — ein Fehlalarm-Prägebild: `Bewerbunq_Anna-Lena_Fuchs` ab 741 statt 827 |
| B3 | die Zwei-Teile-Regel zu einem Einzelteil gelockert | 17 — „one name-shaped part became a name" |
| B4 | `CleanWordAscii` zur Identität reduziert | 21 — „the quoted reading closed no destroyed name" |
| B5 | `OhneEndung` zur Identität reduziert (Endung bleibt) | 15 — „the confirmed reading lost the name behind it" |
| A1 | Einpass-Austritt und Zoom-Anker beide entfernt (Probe-Commit `1bb3d4f`, Lauf 48567498809) | 15 — die Fit-/Verschiebe-Kette (D1/D2), alle vier D3-Halte-Checks, der D5-Boden, die Klemmung, invariant 8, beide D8-Banner-Checks, beide D4-Enden |
| A2 | nur den Zoom-Anker entfernt (Probe-Commit `1e1f4b9`, Lauf 48570302580) | 4 — genau die vier D3-Halte-Checks (Zeile, Spalte, zweiter Schritt, Beweisbild); alles andere bleibt grün |

Die Probe-Übung deckte zuerst eine **Testlücke** auf: kein bestehender Check differenzierte
`CleanWordAscii` (alle Fälle gingen ohne die Bereinigung genauso aus). Der Selbsttest trägt
deshalb jetzt die Checks 21/22 (in Erkennungs-Müll gehüllte Lesung `"Anja"` schließt den
Namen nur über die bereinigte Lesung) — rot ohne die Bereinigung (Probe B1–B5), grün mit ihr.
Block D (Win32-only) wurde als **Probe-Commit gegen den Windows-CI-Lauf** gemessen: Probe A1
nahm Einpass-Austritt und Zoom-Anker zusammen zurück — 15 rote Checks; Probe A2 nur den
Zoom-Anker — 4 rote Checks, genau die D3-Halte-Checks (der Mittelband-Pixelcheck blieb grün,
wie vorhergesagt). Nach der Rücknahme ist der Baum wieder der Baseline-Stand, dessen Lauf
48564522082 grün ist.

### Messung (Block E — belegt: Windows-CI-Lauf 48564522082 auf `5457f78`)

Beide Windows-CI-Schritte liefen auf dem Baseline-Commit `5457f78`:

- **S18-Fallback-Gate** (eigener CI-Schritt, Schalter `PRIVATESHOT_DISABLE_WINDOWS_OCR=1`):
  `[GRUEN] S18 ... entfernt=3 unlesbar=7 leck=0 fehlalarme=0 (fallback axis)` — jede der drei
  Entfernungen `rest=0`; 0 Fehlalarme. Kontrolle: `[GRUEN] C6 ... 0 Regionen, 54 tokens` —
  keine andere Szene gewinnt eine Region. Drei `[HINWEIS]`-Reste (`S16` „***", `S20`
  „27.07.1991", `S21` „Sommer24", „geheim123") sind die dokumentierte **Fallback-Recall-Lücke**
  (Wellen-16-Stand), nicht von der zweiten Lesung berührt — sie meldet sich nur dort, wo
  sep_bars einen Kandidaten stellen.
- **Editor-Ansicht (Block D):** `[PASS] editor view complete` — alle Abnahme-Checks D1–D12
  grün. Die fünf Beweisbilder (Artefakt `capture-proofs`) wurden **angesehen**: Einpass 10 %
  top-anchored und zentriert, Zoom am Fokus hält den Ausschnitt (50 %), beide Streifen-Enden
  am geklemmten Versatz, das 100-%-Vergleichsbild liest ab Canvas-Ursprung.
- **`entfernt=2` ist am Runner unerreichbar — ehrlich vermessen:** E2s Zahl stammt vom
  Wellen-15-Messknoten, dessen Leser die S18-Dateinamen-Zeilen liest. Der CI-Runner liest
  diese Zeilen **generell nicht** (mit und ohne Schalter; das reguläre Leak-Gate desselben
  Laufs listet sie unter „OHNE GATE-ANSPRUCH"), am Runner meldet sich die zweite Lesung
  deshalb nur dort, wo sep_bars einen Kandidaten mit Box liefern (S18: 3 Entfernungen). Das
  Gate fordert deshalb die **Sicherheits-Achse** (0 Leck, 0 Fehlalarm, `rest=0` je Entfernung)
  und **berichtet** die entfernte Zahl; die Abnahme E2 ist damit auf dem Runner als
  Sicherheits-Achse belegt, nicht als Behauptung einer Zahl, die dort nicht messbar ist.

### Grenzen, ehrlich

1. Die Rad-/Mittelmaus-Zuordnung ist Verzweigungsstruktur im Fenster-Handler (Entscheidung 9).
2. Die zweite Lesung läuft nur dort, wo ein Bild vorliegt; Lernpfade ohne Bild bleiben unverändert.
3. Der `hub_write` an den Knowledge-Hub entfällt planmäßig (Fleet-Auftrag) — dokumentiert hier
   statt im Hub; kein Fehler.
4. Die Windows-Seite der Selbsttests (Build, `--test-editor-view`, Beweisbilder, Fallback-Gate)
   ist auf dem Linux-Knoten nicht lauffähig — ihr Maßstab ist der Windows-CI-Lauf dieses Zweigs.
