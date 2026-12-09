# Wave 15 Handover — privateshot-studio

Wave 15 hatte ein hartes Gesetz: ein echtes Endnutzer-Feature, eine fehlende
Kernfunktion oder einen verifizierten Funktions-Fix — keine Meta-Welle. Sie hat
**einen verifizierten Leak-Fix in der ausgelieferten Engine** geliefert, plus die
Messschicht, auf der jedes Gate urteilt. Drei Etappen, drei Fleet-Branches;
nichts gemergt, nichts getaggt, nichts publiziert — der Merge ist der PR, und der
Merge ist Owner-Aktion.

## Die Etappen

| Etappe | Job | Branch | Ergebnis |
|---|---|---|---|
| Umsetzung | `job-mxg8o05m-d7a5c7` | `fleet/job-mxg8o05m-d7a5c7` | der Engine-Fail-Safe für den verlorenen Dateinamen-Trenner, der headless-fahrbare `tok`-Modus, drei Regressionstests, zwei Hilfe-Korrekturen |
| Abnahme | `job-mxga31ko-d77014` | `fleet/job-mxga31ko-d77014` | vier verifizierte Fixes an der Messschicht, Gegen-Audit (Fremdfamilie), der native Nachweis über CI-Lauf 62, Visual-Proof über alle sieben Szenen |
| PR-Readiness & Handover | `job-mxgbuuj1-7fabff` | `fleet/job-mxgbuuj1-7fabff` | Re-Verifikation auf dem Merge-Kandidaten, PR Richtung `main`, dieser konsolidierte Handover-Stand |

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

## Verifiziert auf dem Merge-Kandidaten (diese Etappe)

| Prüfung | Ergebnis |
|---|---|
| Hygiene-Gate (Arbeitsbaum + HEAD-Historie) | **PASS, 0 Funde** |
| Volle Suite, Python 3.12, Linux, ohne Windows-Binary | **763 grün, 61 übersprungen, 0 failed** |
| `ruff` | **All checks passed** |
| `mypy` | sauber (39 Dateien) |

Die Code-Änderungen der Welle sind seit CI-Lauf 62 unverändert; diese Etappe
trägt nur Dokumentation und den PR. Der PR-CI-Lauf wiederholt dieselben Gates
auf der Spitze des PR-Branches.

## Konkrete Restlücken für Wave 16 (priorisiert)

1. **Merge + nächste Release-Entscheidung (Owner):** den PR nach grüner
   Windows-CI mergen. Danach liegt alles nach dem veröffentlichten `v3.1.0`
   (2026-12-07, Tag `3abe0f9` — die Notes tragen die `v3.0.0`-Offenlegung bereits)
   unreleased auf `main`: 36 Commits der Wellen 12–14 plus dieser PR. Die nächste
   Release-Entscheidung (`v3.1.1` oder `v3.2.0`) und das Beobachten der CI auf
   `main` sind die Folge-Aktionen.
2. **Die zweite Lesung der Token-Box** (`architectural_ripple`, gemessen):
   zerstört das OCR **einen** Namensteil, gibt die Dateinamen-Regel auf — auf der
   ausgelieferten Engine **kein** Leck (nativ 2/2 entfernt), offen für den
   ONNX-Fallback. Die Abhilfe ist eine **zweite Lesung** der Token-Box (Windows
   OCR und ONNX-Fallback stehen der Engine beide zur Verfügung), **keine** Regel
   auf zerstörtem Text: gemessen würde sie genau die zwei Kontroll-Dateinamen
   (`Vertrieb_Q4_2026.xlsx`, zweimal) mitschwärzen, die lesbar bleiben müssen.
3. **Die drei fehlenden Kernfunktionen** — die echten Lücken gegen
   ShareX/Greenshot, alle in `main_win32.cpp`: **Bilddatei in den Editor
   öffnen**, **Scrolling-Capture**, **Window-Capture**. Der native Build läuft
   nachweisbar in der CI; abgenommen werden können sie nur mit einem
   Screenshot-Beweis auf einem Windows-Knoten (Fleet-Windows-Knoten oder
   Release-Maschine). Ein unkompilierter 9000-Zeilen-UI-Eingriff ist kein Plan.
4. **Showcase-PNGs auf der Release-Maschine regenerieren** (`v3.1.0`-Binary,
   Pipette-Cursor von der Callout-Beschriftung weg; Symbol-Glyphen-Drift) —
   Owner-Aktion auf dem Windows-Knoten.
5. **Show HN / Reddit / Scoop** nach dem Go einreichen (weiterhin `waiting_go`);
   der winget-PR (#500041) wartet auf den CLA-Klick. `v3.1.0` selbst ist seit
   2026-12-07 veröffentlicht — die Welle-15-Aufzeichnungen, die den Tag noch als
   `waiting_go` führen, sind an dieser Stelle korrigiert.

Stehende, gemessene Grenzen — nicht als Wave-16-Aufgabe missverstehen: der
Endungs-Punkt (`.pdf` wird mit dem Namen gedeckt) ist ohne Fontmetriken nicht
schliessbar (in der Umsetzungs-Etappe gemessen und begründet verworfen); die
Frische-Regel der Binaries vergleicht Zeitstempel, keine Inhalte.

## Branch und Commits

Alles liegt auf `fleet/job-mxgbuuj1-7fabff` (aufgesetzt auf
`fleet/job-mxga31ko-d77014`, das `fleet/job-mxg8o05m-d7a5c7` enthält, das auf
`c675be5` = `main` aufsetzt). Diese Etappe fügt nur den Handover-Stand hinzu; der
PR trägt die ganze Welle. Kein Auto-Merge, kein Tag, kein Publish.
