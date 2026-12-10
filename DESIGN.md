# DESIGN.md — PrivateShot Studio: Architektur-Blaupause (Wave 17, Spec-Stufe)

> Diese Datei ist die verbindliche Blaupause der Spec-Stufe Wave 17 (kein Code in dieser Stufe).
> Sie schreibt fest, wie die zwei offenen Kernfunktionen gebaut werden, und hält die
> Sicherheits- und Datenklassen-Regeln als Rahmen für jede künftige Funktion.
> Die Tiefen-Doku bleibt `ARCHITECTURE_NOTE.md`; das Nutzer-verbindliche Verhalten steht auf
> `docs/SPEC_WALL.md`, seine Abnahme in `docs/ACCEPTANCE_TESTS.md`; der Rahmenplan ist `ROADMAP.md`.
> Kein dritter Ablageort: `studio_docs/` wird bewusst nicht angelegt — Architektur lebt hier und
> in `ARCHITECTURE_NOTE.md`, Nutzer-Doku in `docs/wiki/` und der Hilfe.

Stand: Wave 17 Spec (2026-12-10). Ziel: die Umsetzungswelle nach dieser Spec baut genau das hier — nichts anderes.

---

## 1. Editor-View-Modell — Bild verschieben und zoomen (Kernfunktion A)

### Ist-Zustand (aus dem Code gelesen, Abnahme §4b)
- Das Bild steht immer mittig: kein gespeicherter Versatz, kein View-Ursprung, keine Laufleisten.
- Das Einpassen endet bei 10 %; ein ausdrücklicher Zoom ist auf mindestens 20 % begrenzt, der
  Zoom-Knopf auf 25 % — beide über der Einpass-Grenze.
- Das Mausrad über der Arbeitsfläche tut nichts (über der Seitenleiste scrollt es die Ebenen,
  über der Verzögerungspille ändert es die Sekunden).

### Ableitung der Grenze (neu gerechnet aus `ComputeStudioLayout`, `src/native/studio_ui.cpp`)
Arbeitsfläche = Fensterhöhe − 48 (Kopf) − 38 (Kontextleiste) − 28 (Status) → 686 px bei 800 px Fenster.
Innere Höhe = 686 − 18 (über dem Bild) − 18 (darunter) = 650 px; mit einem gezeigten Banner
(Wellen-16-Regel: 44 px Reserve) = 624 px. Ein Streifen passt beim Einpassen nur, wenn
innere Höhe ÷ Zeilen ≥ 0,10 — das heißt: ohne Banner bis 6 500 Zeilen, mit Banner bis
6 240 Zeilen. Die Scroll-Aufnahme setzt bis 12 000 Zeilen; jeder Streifen zwischen
6 240 und 12 000 Zeilen ist an seinen Enden unerreichbar (Fenster 1280 × 800).

### Ziel-Datenmodell (Spec, kein Code)
Ein einziger View-Zustand je geöffnetem Bild — `versatz_x`, `versatz_y`, `massstab`,
`anpass_modus` („einpassen" / „ausdrücklich"):

1. **Einpass-Modus heißt Versatz (0, 0).** Erst ein Nutzer-Eingriff verlässt den Einpass-Modus.
   Passt das Bild beim Boden von 10 % nicht in die Arbeitsfläche (Streifen zwischen 6 500 und
   12 000 Zeilen), ist der Einpass-Startzustand der Boden selbst: Maßstab 10 %, erste Bildzeile
   oben sichtbar — der Prüfdurchgang beginnt oben, nicht mittig in einem beschnittenen Bild.
2. **Der Maßstab hat die Untergrenze 10 %.** Darunter wird verschoben, nicht weiter verkleinert —
   bei 2 % ist eine einzelne Schwärzung nicht mehr zu erkennen, Verkleinern ist kein Ersatz.
3. **Zoom hält den gesehenen Ausschnitt.** Der Punkt unter dem Fokus (Zeiger über der
   Arbeitsfläche, sonst Bildmitte) bleibt beim Zoomen an derselben Bildschirmstelle.
4. **Verschieben kopiert nicht.** Der Zeichnen-Vorgang übersetzt die Quelle; es entsteht keine
   zweite Bitmap des Bildes (Privacy: der RAM wächst nicht je Verschiebung).
5. **Kein Bildinhalt verdeckt das Banner oder die Knöpfe des Wächters.** Die Wellen-16-Regel
   (Reservezeile, sobald ein Banner gezeigt wird) bleibt unverändert.
6. **Verschieben verliert das Bild nicht.** Der Versatz wird geklemmt: mindestens eine Bildzeile
   bleibt in der Arbeitsfläche sichtbar (Prüfen setzt Sichtbarkeit voraus).
7. **Ansicht ist kein Verlauf.** Verschieben und Zoomen erzeugen keinen Verlaufs-Eintrag; der
   Verlauf zählt nur Bildinhalte (Regionen, Ebenen, Zuschnitt).
8. **Ausdrückliche Ansicht übersteht den Bannerwechsel.** Der 26-px-Neuanpass der Wellen-16-Regel
   gilt im Einpass-Modus (dort ist Versatz 0 per Invariante 1); im ausdrücklichen Modus bleiben
   Maßstab und Versatz bestehen, der Versatz wird geklemmt.

### Bedienung (das Verhalten steht auf der Wand, Block D)
- Mausrad über der Arbeitsfläche: senkrecht verschieben.
- Ziehen mit gehaltener **mittlerer** Taste über dem Bild: frei verschieben (beide Achsen).
- Die bestehenden Zoom-Knöpfe: zoomen, ohne den gesehenen Ausschnitt zu verlieren.
- Der bestehende Maßstab-Knopf (Prozent-Anzeige zwischen „−" und „+") stellt Versatz (0, 0) und
  den Einpass-Modus wieder her.

**Die linke Taste bleibt Bearbeitung (Stage-2-Veto).** Das Standard-Werkzeug (Schwärzen) zeichnet
und vergrößert Regionen mit gehaltener linker Taste, das Auswahl-Werkzeug bewegt und vergrößert
Ebenen, Stift/Textmarker/Freistich/Zuschnitt/Pipette ziehen ebenfalls. Ein Pan über die linke
Taste hätte die Kernfunktion gebrochen; Verschieben ist ein eigener Eingang am selben Befehl —
gestensgleich mit dem Benchmark (ShareX verschiebt per Mittelmaus), ohne dass die linke Taste
ihre Bedeutung verliert.

### Offene Eigentümer-Entscheidung (markiert, mit Default)
- **Banner-Zeile immer frei halten oder nur bei Bedarf** (Abnahme §7.11). Blueprint-Default:
  **bei Bedarf** — der 26-px-Neuanpass (~4 % der Fensterhöhe bei 1280 × 800) ist sichtbar,
  aber eine immer freie Zeile kostete bei jedem Bild ohne Banner Platz. Die Umkehrung ist
  eine Konstante im Layout; beide Varianten sind testbar (Neuanpass nur bei Bannerwechsel bzw. nie).

---

## 2. Zweite Lesung der Token-Box — nativer Spiegel (Kernfunktion B)

### Ist-Zustand
- Die Referenz liest seit der PR-Readiness-Etappe die Boxen **zwischen den gemessenen
  Trennbalken isoliert** (`src/pipeline/segment_reread.py`: eigener Hintergrund, eigene
  Grundlinie, einmal in eigener und einmal in doppelter Größe) und läuft die unveränderte
  Dateinamen-Regel über diese Lesungen. Gemessen (Wellen 15): die S18-Detektorachse ging von
  `entfernt=0` auf `entfernt=2` mit `rest=0` und **0** Fehlalarmen; keine andere Szene gewann
  eine Region.
- Der native Spiegel fehlt (`src/native/name_in_filename.cpp`, `privateshot_inference.cpp` —
  der ONNX-Fallback-Pfad des Engines). Auf der ausgelieferten Engine ist die Dateinamen-Lücke
  nach CI-Lauf 62 **kein** Leck (2/2 entfernt, Tinte weg); offen ist der Fallback. Maß ist ein
  Engine-Lauf, kein Schluss aus dem Text.

### Architektur (Spec)
- Die zweite Lesung ist ein **Schritt in der Inferenz-Kette des Fallback-Frontends**, kein Teil
  der Namen-Regel: Teil-Boxen zwischen den Trennbalken erzeugen → isoliert lesen (1× und 2×) →
  an die unveränderte Dateinamen-Regel übergeben.
- Die Seitenlesung bleibt, wo die isolierte Lesung sie bestätigt; nur wo sie widerspricht,
  entscheiden die weiteren Lesungen. Ein Dokumentwort (etwa `Vertrieb_Q4_2026.xlsx`) kann
  dadurch nie durch eine Fehllesung in anderer Größe zum Namen werden.
- Die Richtung der Parität bleibt die sichere: die Referenz darf **nie mehr** behaupten als das
  Produkt. Nach dem Portieren ist das Native wieder die Quelle der Wahrheit; der Paritätstest
  bleibt gegen die native Selbsttest-Tabelle gerichtet.
- Die isolierte Lesung ist als **Schritt** gebaut, nicht als private Methode der Namen-Regel —
  so können künftige Regeln (Label/Wert, Kartenzusammenwuchs) denselben Schritt aufrufen
  (Erweiterungshaken B-3).

### Messung (keine Behauptung ohne Lauf)
- Windows-Knoten oder CI-Läufer, Engine mit dem vorgewählten ONNX-Fallback: die S18-Szene muss
  `entfernt=2`, `rest=0` und 0 Fehlalarme zeigen; die übrigen Szenen dürfen keine neue Region
  gewinnen. Der Aufruf (Schalter, Szenenauswahl) nennt die Umsetzungswelle im Wellenprotokoll —
  die Spec fixiert nur das gemessene Ergebnis, nicht den Aufruf.
- Die Detektor-Achse (`benchmarks/app_capture_detector_axis.py`) ist der Maßstab; der Lauf wird
  als Beleg ins Wellenprotokoll geschrieben.

---

## 3. Sicherheitsgrenzen & Bedrohungsmodell (Zero-Code Threat Model)

Das Programm hat keine Netzwerkfläche, keine Sitzungen und keine Rollen (Abnahme §5b).
Das Enterprise-Vokabular wird deshalb ehrlich abgebildet, nicht behauptet:

| Enterprise-Linse | PrivateShot-Realität | Verbindliche Regel |
|---|---|---|
| Rollen / RBAC | ein lokaler Nutzer; keine Konten, keine Netz-Fläche | Keine Rollen erfinden. Der einzige Akteur ist der Nutzer am Desktop; alle Grenzen laufen gegen den Datenabfluss, nicht gegen Privilegien. |
| Mandanten-/Sitzungs-Isolation | Aufnahme-Sitzung, Wächter-Sitzung, Editordokument | Jede Sitzung nullt ihre Puffer (`SecureZeroAndVerify`), auch bei Abbruch; sitzungsübergreifender Zustand sind nur die lokalen Lernkorrekturen. |
| Export-Scopes | 4 Exportwege: Speichern-Dialog, Wächter-Ersetzen, Zwischenablage (`F10`), Schnellspeichern (`F11`) | Alle 4 stehen hinter der einen Pforte (`ResolveExportDoubts`). Ein neuer Exportweg wird erst erlaubt, wenn er dieselbe Pforte nimmt — das ist die Erweiterungsnaht, keine Ausnahme. |
| Tier 1/2/3 | Datenklassen der Erkennung | **Tier 1** Geheimnisse (Schlüssel, Passwörter hinter Labeln, Karten, IBAN): harte Schwärzung, kein Prüfkasten. **Tier 2** Personendaten (Namen, Adressen, opt-in IP): Schwärzung, Unsicherheiten als gelbe Prüfkästen. **Tier 3** Oberflächen-Chrome (UI-Wortlisten, Stoppwörter): wird nie geschwärzt. Jeder neue Detektor benennt beim Einbau seine Klasse. |

### Bedrohungstabelle (bestehende Abwehr, offener Rest)

| Bedrohung | Gegenmaßnahme (bestehend) | Offener Rest |
|---|---|---|
| T1 Export enthält lesbare Personendaten | Export-Gate auf allen 4 Wegen; Leck-Gates über den echten Schreibpfad | Die Enden langer Streifen waren nicht prüfbar — Kernfunktion A schließt die Prüflücke. |
| T2 Personendaten bleiben im RAM | Nullung aller Puffer | Verschieben darf keine Kopie anlegen (Invariant 4). |
| T3 Netzwerk-Ausgang | PE-IAT ohne Netzwerk-DLL; Firewall-Ausgangssperre in CI | Kein neues in dieser Welle. |
| T4 Pfad leakt (Banner, Log) | Nur Dateinamen, nie Pfade | Kein neues in dieser Welle. |
| T5 Undetektierte Personendaten (OCR-Blinde Stelle) | Zweite Lesung, Pass II, unabhängiger Leser | Der Fallback-Zweig der zweiten Lesung — Kernfunktion B. |
| T6 Ausgelagerte RAM-Seiten: Windows darf Prozess-Seiten in die Auslagerungsdatei bzw. den Ruhezustand schreiben | Keine Maßnahme — bewusste, benannte Grenze. Das Programm hält die Regel „nichts aktiv schreiben, Puffer genullt vor dem Freigeben"; ohne Kernel-Rechte ist Auslagerung nicht verhinderbar | Dokumentiertes Restrisiko; kein Scope dieser Welle. „RAM only" heißt damit präzise: kein Schreiben durch das Programm — nicht „kein Byte je auf der Platte" |

---

## 4. Benchmark-Positionierung (ShareX / Greenshot, Datenschutz-Edition)

- **Tischnummer:** beide Benchmark-Editoren verschieben das Bild und zoomen stufenlos, ohne den
  gesehenen Ausschnitt zu verlieren (ShareX: Rad-Zoom und Verschieben per Mittelmaus; Greenshot:
  einfacherer Editor, ebenfalls mit Zoom). Öffentliche Vergleiche bestätigen es
  (getgreenshot.app-Guide „Greenshot vs ShareX"; TipsMake-Vergleich). Kernfunktion A ist
  deshalb der direkteste Benchmark-Bezug und keine Kosmetik. Die Blaupause übernimmt genau
  diese Geste (mittlere Taste) und lässt die linke Taste dem Schwärzen — Umgang-kompatibel mit
  beiden Benchmarks, ohne das eigene Versprechen zu opfern.
- **Vorsprung, nicht Lücke:** das Export-Gate über alle vier Wege, die zweite Lesung plus
  Pass II und der unabhängige Leser, die leere PE-IAT ohne Netzwerk-DLL und der
  „Redaktion zuerst"-Fluss sind Punkte, die ShareX/Greenshot so nicht bieten. Sie gehören in
  das Show-HN-/Reddit-Erzähl (Owner-Aktion), nicht in den Code dieser Welle.
- **15-Minuten-OSS-Substitutionscheck:** ShareX/Greenshot liefern Aufnahme, Annotation und
  Scroll-Capture — aber keine Redaktion-erst-Engine mit Export-Gate, Zweitlesung und
  RAM-Nullung. Die Differenzierung besteht; der Benchmark bleibt ShareX/Greenshot.
- **Beobachtet, kein Scope:** Hotkey-zu-Datei-Workflows, dieselbe Region neu aufnehmen,
  Multi-Monitor-Verhalten des Fenster-Klicks — erst bewerten, wenn A und B geschlossen sind.

---

## 5. Vorbereitete Erweiterungshaken (B) — andockbar ohne Umbau

1. **Eingangsnaht Verschieben:** Rad, Mitteltasten-Ziehen und die Zoom-Knöpfe rufen denselben
   Verschiebe-/Zoom-Befehl mit dem Fokuspunkt auf. Tastatur (Pfeiltasten, Bild auf/ab),
   `Strg`+Rad-Zoom und `Umschalt`+Rad (waagerecht) docken an denselben Befehl an — kein neuer
   Code-Pfad.
2. **Layout-Konstante Banner-Zeile:** die Reserve steht als benannte Konstante; die
   Eigentümer-Entscheidung (§1) wird ein Ein-Zeilen-Flip, nicht ein Umbau.
3. **Isolierte Lesung als Schritt:** sie ist für künftige Regeln aufrufbar (Label/Wert,
   Kartenzusammenwuchs), nicht Privatsache der Dateinamen-Regel (§2).
4. **Messungsachse Fallback:** die Detektor-Achse misst nach dem Portieren auch den nativen
   Fallback-Zweig — künftige Erkennungsänderungen werden auf derselben Achse gemessen.
5. **View-Zustand als eigene Struktur:** Versatz, Maßstab und Modus leben getrennt vom Zeichnen;
   eine künftige Miniaturkarte oder Laufleiste dockt an dieselbe Struktur an.

Nicht vorbereitet werden (bewusst, YAGNI): Konfigurationsdatei/Richtlinienschalter (neuer
Schreibpfad), Rollen- oder Mandanten-Modell (keine Fläche), Speichern des View-Zustands
(RAM-only-Grundsatz).

---

## 6. Verboten in diesem Repo (gilt für jede Umsetzung dieser Blaupause)

- Keine Netzwerk-DLL in der Importtabelle, kein Cloud-Aufruf, kein Telemetrie-Handshake
  (`ROADMAP.md`, Explicit Non-Goals).
- Kein Schreiben von Bildern oder Personendaten auf die Platte außer durch das Export-Gate.
- Keine Kopie des Bildpuffers beim Verschieben; Puffer werden genullt, nie nur freigegeben.
- Keine Region, die nicht beweisbar gezeichnet ist, außer dem fail-safe „das ganze Wort" —
  zu viel deckt ein kosmetisches Verlust, ein lesbarer Name ist ein Leck.
- Keine Schwärzung von Oberflächen-Chrome (Tier 3) — Fehlalarme sind für ein
  Schwärzungsprogramm so schlimm wie Lecks.
