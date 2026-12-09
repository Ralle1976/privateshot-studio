# Wave 15 Handover — privateshot-studio

Wave 15 hatte ein hartes Gesetz: ein echtes Endnutzer-Feature, eine fehlende
Kernfunktion oder einen verifizierten Funktions-Fix — keine Meta-Welle. Sie hat
**einen verifizierten Leak-Fix in der ausgelieferten Engine** geliefert, die
**zweite Lesung der Segment-Boxen** im Referenz-Pfad (der offene
`architectural_ripple` der Abnahme, gemessen geschlossen), plus die Messschicht,
auf der jedes Gate urteilt. Drei Etappen, drei Fleet-Branches; nichts gemergt,
nichts getaggt, nichts publiziert — der Merge ist der PR, und der Merge ist
Owner-Aktion.

## Die Etappen

| Etappe | Job | Branch | Ergebnis |
|---|---|---|---|
| Umsetzung | `job-mxg8o05m-d7a5c7` | `fleet/job-mxg8o05m-d7a5c7` | der Engine-Fail-Safe für den verlorenen Dateinamen-Trenner, der headless-fahrbare `tok`-Modus, drei Regressionstests, zwei Hilfe-Korrekturen |
| Abnahme | `job-mxga31ko-d77014` | `fleet/job-mxga31ko-d77014` | vier verifizierte Fixes an der Messschicht, Gegen-Audit (Fremdfamilie), der native Nachweis über CI-Lauf 62, Visual-Proof über alle sieben Szenen |
| PR-Readiness & Handover | `job-mxgbuuj1-7fabff` | `fleet/job-mxgbuuj1-7fabff` | die **zweite Lesung der Segment-Boxen** im Referenz-Pfad (der offene `architectural_ripple` der Abnahme, gemessen geschlossen), der Box-Fix der Detektor-Achse, Re-Verifikation auf dem Merge-Kandidaten, dieser konsolidierte Handover-Stand |

Das vollständige Abnahmeprotokoll (Mess-Tabellen, Gegen-Audit, Grenzen) steht in
`docs/wave-15-abnahme-privateshot-studio.md`; die Produktänderungen stehen im
CHANGELOG unter `[Unreleased]`.

## Was die Welle dem Nutzer bringt

1. **Der Leak ist zu:** die Engine brach den Dateinamen-Durchlauf ab, wenn der
   OCR einen Trenner verlor (`Baverbung/nna-Lena_Fuchs.pdf`, 2 Balken / 1
   Unterstrich) — der Name blieb in der geschriebenen Datei lesbar. Der
   Fail-Safe-Zweig der Referenz deckt jetzt auch in der Engine das **ganze Wort**;
   gemessen auf dem Engine-Binary: vorher `regs=0` (Name lesbar), nachher eine
   `REDACT`-Region über das ganze Wort. Ein konsistentes Dokument-Dateiname
   (`Protokoll_KW45.pdf`) bleibt unberührt.
2. **Der native Dateinamen-Pfad ist headless beweisbar:** `bench_eval` nimmt
   gemessene Trennerbalken im `tok`-Format (striktes Feldmuster; ein kaputtes
   Feld endet mit Exit 2, nicht mit einem Abbruch) und führt den
   Dateinamen-Selbsttest bei jedem Lauf aus. Drei Regressionstests pinnen ihn.
3. **Die Messschicht urteilt nach der Szene, nicht nach der Aufrufreihenfolge:**
   der Font-Cache des Korpus trägt die Staerke, die Trennerbalken werden **nach**
   dem Ziffern-Merge gemessen, die Endungs-Schnitt ist mit der Engine paritätisch.
   Vorher meldete dasselbe Gate über die Einzelszene einen Fehlalarm in der
   Kontrollszene — jetzt nicht mehr (gemessen, vor/nach).
4. **Die Hilfe nennt die Realität:** 50 statt 40 Undo-Schritte, Auto-Maske ist
   die Schaltfläche, nicht `Strg+Z`.
5. **Der native Nachweis (CI-Lauf 62 auf dem Branch):** alle fünfzehn Schritte
   grün — volle Suite **818 grün, 6 übersprungen** mit nativen Tests,
   ClearType-Gate über die **ausgelieferte Engine** alle sieben Szenen **PASS**
   (S18 mit 10 Regionen, Kontrolle 0 Fehlalarme), Corpus-Leak-Gate 0 Lecks /
   0 Fehlalarme, Blind-Spot-Gate „ohne jeden Besitz: 0, Engine-LECK: 0" — die
   beiden S18-Dateinamen werden von der Engine **mit Tinte weg** entfernt (2/2).
6. **Die zweite Lesung schliesst die Dateinamen-Lücke im Referenz-Pfad**
   (diese Etappe): zerstört das OCR **einen** Namensteil
   (`Bewerbung_/nnb[ynR_Fuchs.pdf`, `kJndenliste_/nja_Schroedeccw` — je zwei
   Balken, zwei Unterstriche, die Geometrie wäre beweisbar), gab die Regel auf
   und der Name blieb in der geschriebenen Datei lesbar. Jetzt liest
   `src/pipeline/segment_reread.py` die Boxen **zwischen den gemessenen
   Trennerbalken** einzeln — enger Ausschnitt, eigene Grundlinie, eigener
   Hintergrund, einmal in Originalgröße und einmal doppelt so groß —, und die
   **unveränderte** Dateinamen-Regel läuft über diese Lesungen. Die Seitenlesung
   steht überall, wo die isolierte Lesung sie bestätigt: ein Dokumentwort
   (`Bewerbung`) kann nie über eine Fehllesung in anderer Skala (`Bewerbunq`)
   zum Namen werden — das hält den Dateinamen vor dem Namen lesbar. Gemessen:
   Detektor-Achse S18 von `entfernt=0` (beide Dateinamen `UNLESBAR`, **Tinte
   steht**: 458 und 447 px) auf `entfernt=2`, `rest=0`, **0 Fehlalarme**; über
   alle sieben Szenen kam **keine** weitere Region dazu, die Kontrollszene C6
   bleibt PASS mit 0 Fehlalarmen.
7. **Dabei gefunden — die Detektor-Achse richtete eine teilwortige
   „muss lesbar bleiben"-Erwartung am Token-Zentrum statt an ihrer gemessenen
   Box:** eine korrekte Sub-Token-Region hinter dem Trenner zählte als
   Fehlalarm über dem Wort davor (die richtige Antwort war nicht
   zertifizierbar), während eine das ganze Wort deckende Region unflaggt blieb,
   sobald sie das Zentrum verfehlte. `fehlalarme_fuer` richtet teilwortige
   Erwartungen jetzt an der Box und an **Überlappung**; Erwartungen ohne Box
   bleiben am Token gerichtet.

## Verifiziert auf dem Merge-Kandidaten (diese Etappe)

| Prüfung | Ergebnis |
|---|---|
| Hygiene-Gate (Arbeitsbaum + HEAD-Historie) | **PASS, 0 Funde** |
| Volle Suite, Python 3.12, Linux, ohne Windows-Binary | **776 grün, 61 übersprungen, 0 failed** (vorher 763/61, +13 neue Tests) |
| `ruff` | **All checks passed** |
| `mypy` | sauber (40 Dateien) |
| Leak-Gate S18/S20, Detektor-Achse | S18 `entfernt=2 leck=0 zweifel=0 unlesbar=8 fehlalarme=0` (vorher `entfernt=0 … unlesbar=10`), C6 **PASS** 0 Fehlalarme, Exit 0 |

Die Code-Änderungen der Umsetzungs- und Abnahme-Etappe sind seit CI-Lauf 62
unverändert; diese Etappe trägt die zweite Lesung, den Box-Fix der
Detektor-Achse, die Dokumentation und den PR. Der PR-CI-Lauf wiederholt
dieselben Gates auf der Spitze des PR-Branches.

## Konkrete Restlücken für Wave 16 (priorisiert)

1. **Merge + nächste Release-Entscheidung (Owner):** den PR nach grüner
   Windows-CI mergen. Danach liegt alles nach dem veröffentlichten `v3.1.0`
   (2026-12-07, Tag `3abe0f9` — die Notes tragen die `v3.0.0`-Offenlegung bereits)
   unreleased auf `main`: 36 Commits der Wellen 12–14 plus dieser PR. Die nächste
   Release-Entscheidung (`v3.1.1` oder `v3.2.0`) und das Beobachten der CI auf
   `main` sind die Folge-Aktionen.
2. **Der native Spiegel der zweiten Lesung** (`src/native/name_in_filename.cpp`,
   `privateshot_inference.cpp`): die Engine liest die Boxen zwischen den
   gemessenen Trennerbalken nicht ein zweites Mal. Die Referenz tut es
   (gemessen, siehe Punkt 6); die Engine hat dafür Windows OCR **und** den
   ONNX-Fallback, die Abnahme braucht einen Windows-Knoten. Auf der
   ausgelieferten Engine ist die Lücke nach CI-Lauf 62 **kein** Leck (nativ 2/2
   mit Tinte weg entfernt) — der Spiegel schließt den Fallback-Pfad.
3. **Die Asymmetrie der beiden Fehlalarm-Regeln:** die Detektor-Achse richtet
   eine teilwortige „muss lesbar bleiben"-Erwartung an der gemessenen Box und an
   Überlappung, die native Achse (`app_capture_bewertung.fehlalarme`) an
   **vollständiger Deckung** — eine Region über der halben Box passiert dort.
   Das ist nur mit einem Engine-Lauf zu schließen (und darf nicht blind
   nachgezogen werden: der strengere Maßstab könnte einen heute grünen
   nativen Lauf rot machen).
4. **Verliert das OCR alle Trenner**, wird kein Balken gemessen und die zweite
   Lesung läuft nie — derselbe Rand wie beim Fail-Safe der Umsetzungs-Etappe.
   Offen, gemessen, nicht als Regel schließbar.
5. **`blindstelle_besitz.native_diagnose` startet das Engine-Binary weiterhin
   selbst** (`subprocess.run`, ohne Zeitgrenze) — der zwölfte Binary-Verbraucher
   neben den elf Suiten, die `binary_spawn` teilen. Die Frische-Regel greift
   davor in der Suite (`messfehler`), der eigene Spawn bleibt: ein hängendes
   Binary hängt die CI, ein `OSError` endet als Traceback im Aufrufer.
6. **Die drei fehlenden Kernfunktionen** — die echten Lücken gegen
   ShareX/Greenshot, alle in `main_win32.cpp`: **Bilddatei in den Editor
   öffnen**, **Scrolling-Capture**, **Window-Capture**. Der native Build läuft
   nachweisbar in der CI; abgenommen werden können sie nur mit einem
   Screenshot-Beweis auf einem Windows-Knoten (Fleet-Windows-Knoten oder
   Release-Maschine). Ein unkompilierter 9000-Zeilen-UI-Eingriff ist kein Plan.
7. **Showcase-PNGs auf der Release-Maschine regenerieren** (`v3.1.0`-Binary,
   Pipette-Cursor von der Callout-Beschriftung weg; Symbol-Glyphen-Drift) —
   Owner-Aktion auf dem Windows-Knoten.
8. **Show HN / Reddit / Scoop** nach dem Go einreichen (weiterhin `waiting_go`);
   der winget-PR (#500041) wartet auf den CLA-Klick. `v3.1.0` selbst ist seit
   2026-12-07 veröffentlicht — die Welle-15-Aufzeichnungen, die den Tag noch als
   `waiting_go` führen, sind an dieser Stelle korrigiert.

Stehende, gemessene Grenzen — nicht als Wave-16-Aufgabe missverstehen: der
Endungs-Punkt (`.pdf` wird mit dem Namen gedeckt) ist ohne Fontmetriken nicht
schliessbar (in der Umsetzungs-Etappe gemessen und begründet verworfen); die
Frische-Regel der Binaries vergleicht Zeitstempel, keine Inhalte; die
Schreib-Achse des Leak-Gates brennt weiterhin nur Items, die das Front-End als
Ganzes liest — die Dateinamen-Items stehen dort nach wie vor unter „OHNE
GATE-ANSPRUCH".

## Branch und Commits

Alles liegt auf `fleet/job-mxgbuuj1-7fabff` (aufgesetzt auf
`fleet/job-mxga31ko-d77014`, das `fleet/job-mxg8o05m-d7a5c7` enthält, das auf
`c675be5` = `main` aufsetzt). Diese Etappe fügt die zweite Lesung, den Box-Fix
der Detektor-Achse, dreizehn Tests und den Handover-Stand hinzu; der PR trägt
die ganze Welle. Kein Auto-Merge, kein Tag, kein Publish.
