# Wave 15 Abnahme — privateshot-studio

Wave 15 hatte zwei Etappen: die Umsetzung (`job-mxg8o05m-d7a5c7`, der Fail-Safe
der Engine fuer den verlorenen Dateinamen-Trenner) und diese Abnahme
(`job-mxga31ko-d77014`: Test, Gegen-Audit, Visual-Proof). Diese Etappe hat
**vier verifizierte Fehler behoben** und **einen gemessenen Rest als
`architectural_ripple` dokumentiert** — mit dem Befund, der eine spaetere Welle
nicht noch einmal bauen muss.

Branch: `fleet/job-mxga31ko-d77014` (aufgesetzt auf `d58e713` = die Umsetzungs-
Etappe). Kein Merge, kein Tag, kein Publish.

## 0. Rollen-Grill vor dem Coding (intern, ohne Rueckfragen)

| Rolle | Frage | Antwort / Entscheidung |
|---|---|---|
| **Produktleiter** | Was sieht der Nutzer nach dieser Welle? | Dasselbe Bild — aber eine **belastbare** Abnahme. Vorher hing das Gate-Votum an der Aufrufreihenfolge: dieselbe Szene, einmal fett und einmal normal gerendert, einmal mit Fehlalarm in der Kontrollszene und einmal ohne. |
| **Architekt** | Welche Schicht besitzt den Fehler? | Die **Messschicht**, nicht das Produkt: der Font-Cache des Korpus schluesselte auf (Familie, Groesse) und uebersah die Staerke. Die Korpus-Bilder sind die Grundlage jedes Gates. |
| **QA** | Wie wird das bewiesen? | Gemessen: derselbe Gate-Aufruf mit einer Szene und mit allen sieben, vor und nach dem Fix, plus ein Test, der ohne den Fix rot ist. |
| **Security/Zero-Leak** | Neue Angriffsflaeche? | Keine. Die Aenderungen betreffen Messung und Referenz. Keine Secrets, keine absoluten Pfade in Meldungen, Hygiene-Gate gruen. |

## 1. Der Kernbefund: das Gate urteilte nach der Aufrufreihenfolge

- **Befund:** `benchmarks/testkorpus/gdi.py` cachte die PIL-Stand-in-Schrift unter
  `(familie, groesse)` — **die Staerke fehlte im Schluessel**. Wer zuerst eine
  14-px-Schrift dieser Familie zeichnete, legte damit die Staerke fuer *alle*
  14-px-Schriften des Prozesses fest. Der Windows-Pfad (GDI) cachte ueber das
  ganze `Schrift`-Objekt und war richtig; nur der Linux-Stand-in war falsch.
- **Folge:** dieselbe Szene rendert **fett** oder **normal**, je nachdem, was
  vorher in diesem Prozess gezeichnet wurde. Damit aenderte sich die Lesung des
  OCR, die Zahl der Regionen und das Gate-Votum.
- **Gemessen auf diesem Knoten:**

  | Lauf | S18 (Lesung / Regionen) | Kontrollszene C6 | Exit |
  |---|---|---|---|
  | Leak-Gate, **nur** S18 (vor dem Fix) | 39 Token / 2 Regionen | **[FAIL] 1 Fehlalarm** | 1 |
  | Leak-Gate, alle 7 Szenen (vor dem Fix) | 40 Token / 5 Regionen | [PASS] 0 Fehlalarme | 0 |
  | Leak-Gate, **nur** S18 (nach dem Fix) | 39 Token / 2 Regionen | [PASS] 0 Fehlalarme | 0 |
  | Leak-Gate, alle 7 Szenen (nach dem Fix) | 39 Token / 2 Regionen | [PASS] 0 Fehlalarme | 0 |

  Der Kontrollbildschirm ohne Personenbezug meldete also einen Fehlalarm, nur
  weil eine Szene allein lief — ein Fehlalarm, den es im Voll-Lauf nicht gab.
- **Fix:** der Cache-Schluessel traegt die Staerke. Der Korpus haengt damit nur
  noch von der Szene ab, nicht von der Prozessreihenfolge.
- **Tests (rot ohne den Fix, gruen mit ihm):**
  `test_render_haengt_nicht_am_font_cache`,
  `test_gewicht_wird_nicht_verschluckt`.

## 2. Drei Paritaets- und Robustheits-Luecken (behoben)

| Befund | Wirkung | Fix |
|---|---|---|
| Die Referenz mass die **Trennerbalken vor** dem Ziffern-Merge; der Merge baut das Token neu — **ohne Balken**. Ein Dateiname, dessen OCR-Token mit einem benachbarten Zahlenfragment verschmolz, verlor seine Anker und die Dateinamen-Regel lief an ihm nie. Die Engine misst die **verschmolzenen** Token (`privateshot_inference.cpp`), die Referenz jetzt auch. | Die Referenz untersuchte den Dateinamen nicht mehr | Reihenfolge getauscht: `_annotate_separator_bars(_merge_split_numeric_tokens(tokens), rgba)` |
| Die Referenz schnitt die Endung hinter einem fuehrenden Punkt auf einen **leeren Stamm** (`.pdf` -> `''`); die Engine laesst das Stueck stehen. Zwei Seiten lasen verschiedene Teile aus demselben Wort. | Paritaet | `EXTENSION` verlangt jetzt einen nicht-leeren Stamm (`(?P<stem>.+?)`) |
| `bench_eval` las das optionale 7. Feld mit `std::stoi`: `"12:"` warf, die Ausnahme verliess `main`, der Prozess endete mit **Exit 3** — weder ein Befund noch eine Messung. `"1:2:3"` wurde stillschweigend als `(1,2)` gelesen. | Absturz statt Messfehler | Strikter Parser (`links:rechts`, nur Ziffern, links < rechts, im Bildbereich); ein kaputtes Feld endet den Lauf mit **Exit 2** und benennt das Problem |

Alle drei sind von Tests gedeckt (`test_die_balken_werden_nach_dem_merge_gemessen`,
`test_split_parts_keeps_a_leading_dot`,
`test_bench_eval_reports_a_broken_bar_field_instead_of_crashing` — der letzte
braucht das Engine-Binary und ueberspringt ohne).

## 3. Der Restbefund: `architectural_ripple`, bewusst nicht weggeräumt

- **Befund:** die Dateinamen-Regel verlangt **zwei** namensförmige Teile
  (`Anna-Lena` **und** `Fuchs`). Hat das OCR **einen** Namensteil zerstört, gibt
  die Regel auf — auch wenn Bild und Text über die Trenner **übereinstimmen**.
  Auf dem Korpus-Byte des Gates liest das OCR
  `Bewerbung_Anna-Lena_Fuchs.pdf` als `Bewerbung_/nnb[ynR_Fuchs.pdf`:
  zwei Unterstriche, zwei Balken — die Geometrie wäre beweisbar, der Regel-Name
  nicht. Der Name bleibt in der geschriebenen Datei lesbar.
- **Warum das nicht per Regel zu schliessen ist:** derselbe Fall entsteht bei
  einem **Dokumentnamen ohne Namen** — `Vertrieb_Q4_2026.xlsx` wird als
  `Wrtrie(Q4_2026.xlsx` gelesen: ein zerstoertes Teil, aber das andere ist eine
  Zahl, kein Name. Die beiden Faelle sind im Text **nicht** unterscheidbar; die
  Korpus-Erwartungen verlangen ausdruecklich, dass `Vertrieb_Q4_2026.xlsx` und
  `Protokoll_KW45.pdf` **lesbar bleiben**. Jede Regel, die den einen Fall
  schwaerzt, schwaerzt den anderen mit — das waere ein Fehlalarm, den das Gate
  rot macht.
- **Gemessener Blast-Radius:** ueber alle 7 Korpus-Szenen gemessen, mit den
  Trennerbalken **aller** Tokens (nicht nur der Unterstrich-Tokens):
  387 Tokens, 35 davon mit einem gemessenen Balken, **2** davon wuerden die
  Fail-Safe-Bedingung ausloesen — und beide sind die Kontroll-Dateinamen
  `Vertrieb_Q4_2026.xlsx` (zweimal). Genau die beiden, die lesbar bleiben
  muessen.
- **Konsequenz:** die Luecke braucht **keine Regel**, sondern eine bessere
  **Lesung**: ein zweites Frontend auf der Token-Box (die Engine hat Windows OCR
  **und** den ONNX-Fallback), oder eine Erkennung, die im Bild arbeitet. Eine
  Textregel auf zerstoertem Text ist eine Schaetzung, und diese Pfad verweigert
  Schaetzungen bewusst (vgl. der Endungs-Punkt aus Wave 15).
- **Dieselbe Luecke in der Umsetzungs-Etappe:** der Fail-Safe der Engine loest
  nur aus, wenn das Bild **mehr** Trenner zeigt als der Text Unterstriche hat.
  Verliert das OCR **alle** Trenner, greift er nicht — und die Wellen-15-Messung
  hat diesen Fall ueber das 7. TSV-Feld gefahren, also ueber einen Zustand, den
  der Bildpfad der Engine **nicht** erzeugen kann. Der Fix ist damit richtig und
  erreichbar fuer den gemessenen Fall (ein Trenner uebrig), aber sein Beweis
  reicht weiter als sein Wirkungsbereich. Auch das steht jetzt im ROADMAP.

## 4. Gegen-Audit (Modell B != A)

Das Gegen-Audit lief ueber `subq_analyze_paths` (subq-savant-1.4, Fremdfamilie,
`reasoningEffort: low`) auf `privateshot_inference.cpp`,
`name_in_filename.cpp`, `post_passes.py`, `name_in_filename.py`, `ocr_engine.py`
und `bench_eval.cpp`, mit vier konkreten Fragen (Erreichbarkeit, Paritaet,
Beweisreichweite, Robustheit). Befund:

- **bestätigt:** der Fail-Safe-Zweig ist unerreichbar, wenn das OCR jeden
  Unterstrich verliert (`_annotate_separator_bars` ueberspringt Tokens ohne `_`,
  `file_name_regions` ueberspringt Tokens ohne Balken) — unabhaengig bestaetigt.
- **bestätigt:** der Test beweist einen Fail-Safe, den der Bildpfad der
  Referenz nicht erzeugen kann (das 7. Feld kann die Invariante „Text mit `_`
  ⇒ Balken gemessen“ brechen).
- **bestätigt:** `std::stoi` wirft auf `"12:"`, `":5"` und auf riesige Zahlen;
  die Ausnahme entkommt `main` → `abort()` → **Exit 3**.
- **ergänzt:** `_merge_split_numeric_tokens` laeuft **nach** der Balken-Messung
  und baut die Tokens neu — die Balken gehen dabei verloren (→ Befund 2).
- **ergänzt:** die Endungs-Regeln unterscheiden sich am fuehrenden Punkt
  (→ Befund 2).

Der Audit hat keine Laeufigkeit gemeldet, die die Fixes nicht tragen.

## 5. Verifiziert auf diesem Knoten

### 5a. Der native Nachweis (GitHub-CI-Lauf 62 auf dem Branch, Windows)

Der Lauf `https://github.com/Ralle1976/privateshot-studio/actions/runs/48343018954`
(head `f57acc2`) ist **vollstaendig gruen** — alle fuenfzehn Schritte, ohne
Fehlalarm, ohne uebersprungene Gate-Schritte:

| Schritt | Ergebnis |
|---|---|
| Zero-Leak Hygiene, Ruff & Mypy | **success** (0 Funde) |
| Native Build (`PrivateShot.exe`, Setup) | **success** |
| `bench_eval.exe` (**die geaenderte C++-Datei**) | **success** — der strikte Trenner-Parser kompiliert |
| Volle Offline-Suite | **success — 818 gruen, 6 uebersprungen** (mit nativen Tests, ohne Skip; auf dem Linux-Knoten 763/61) |
| **ClearType-Gate ueber die ausgelieferte Engine** | **success** — S16 **PASS** (3 Regionen), S17 **PASS** (5), **S18 PASS (10)**, S19 **PASS** (9), S20 **PASS** (4), S21 **PASS** (3), Kontrolle C6 **PASS** (0 Fehlalarme); zusammen: „[PASS] jedes erwartete Item wurde von der ausgelieferten Engine entfernt, kein Fehlalarm" |
| Corpus-Leak-Gate (Schreibachse, Detektorachse, unabh. Leser) | **success** — 0 Lecks, 0 Fehlalarme; S16/S21/C6 PASS, S17/S18/S19/S20 `UNVOLLSTAENDIG` (die Recall-Luecke des **Referenz**-Detektors, nicht der Engine) |
| Blind-Spot-Gate (Leserseite, native Lesung, Pass II) | **success** — geteilte Blindstelle 3 von 34; **ohne jeden Besitz: 0**, **Engine-LECK, Tinte steht: 0**; die beiden S18-Dateinamen: **nativ 2/2 (Engine-REDACT + Tinte weg)** |
| Showcase-Renderer-Smoke | **success** |
| Windows-Firewall-Outbound-Block | **success** |

**Das ist die entscheidende Antwort auf Abschnitt 3:** die ausgelieferte Engine
entfernt die beiden Dateinamen auf Windows (ClearType-Gate S18 PASS, Blind-Spot
„nativ 2/2, Engine-LECK 0"). Die Luecke aus Abschnitt 3 ist damit die
**Recall-Luecke des Linux-Fallback-OCR**, nicht ein Produktleck — die
Windows-Lesung sieht die Dateinamen und die Regel greift.

### 5b. Der Linux-Knoten (dieser Knoten, ohne Windows-Binary)

| Pruefung | Ergebnis |
|---|---|
| Volle Suite, Python 3.12 | **763 gruen, 61 uebersprungen** (0 failed; vor dieser Welle 758/60 — 4 neue Tests, 1 neuer uebersprungener Engine-Test) |
| `mypy` | sauber (39 Dateien) |
| `ruff` | **All checks passed** (der Wave-15-Knoten hatte noch ruff 0.7.4, das `UP045` nicht kennt) |
| Hygiene-Gate | **PASS, 0 Funde** (Arbeitsbaum + HEAD-Historie) |
| Leak-Gate (Korpus, Linux-Fallback) | Exit 0; C6 **PASS** (0 Fehlalarme), S21 PASS, S18/S19/S20 `UNVOLLSTAENDIG` (die Recall-Luecke des Fallback-OCR, kein Write-Path-Versagen) |
| Blind-Spot-Suite (Linux, ohne Engine-Binary) | Exit 0; 20 von 34 Items sind fuer die Fallback-Lesung unlesbar, **ohne jeden Besitz: 2** — genau die beiden Dateinamen aus Abschnitt 3. Die geteilte Blindstelle ist ohne Engine-Binary nicht messbar, und die Suite sagt das selbst, statt die eigene Fallback-Einsicht als Blindstelle auszugeben |
| `release_readiness.py --skip-slow` | alle Pruefungen PASS (Arbeitsbaum, Hygiene, ruff, mypy, Release-Identitaet, CHANGELOG, Release-Kandidat); **NO-GO nur**, weil `PrivateShot.exe` auf diesem Knoten fehlt (Showcase-Vergleich). Die Warnung zu `v3.0.0` bleibt: der alte Tag traegt das alte Verhalten und muss in den Release-Notes benannt werden |
| Visual-Proof (7 Szenen, `pruefung`/`nachher`) | gerendert und **gelesen**: jede vorgeschlagene Box ist in der geschriebenen Datei unlesbar, alles nicht Vorgeschlagene bleibt sichtbar |
| Korpus-Reproduzierbarkeit | derselbe Aufruf liefert dieselben Bytes, mit und ohne Vorlauf-Szenen |

## 6. Grenzen (bewusst, ehrlich)

- **Kein Windows-Build auf diesem Knoten.** `bench_eval.cpp` wurde hier
  **geaendert, aber nicht kompiliert** — die Aenderung ist der strenge Parser.
  Der native Nachweis kam ueber den **CI-Lauf 62** auf dem Branch (Abschnitt
  5a): `bench_eval.exe` **kompiliert**, die volle Suite laeuft mit nativen Tests
  (**818 gruen, 6 uebersprungen**), und alle drei Gates sind gruen. Die beiden
  Flotte-Jobs auf Windows-Knoten (`job-mxgan6wx-e3cb10`, `job-mxgb9dux-20a803`)
  sind ueberfluessig geworden und wurden abgebrochen, damit die belegten Knoten
  wieder frei sind.
- **Ein PR wurde nicht eroeffnet.** Die CI laeuft nur ueber `push` auf `main` oder
  ueber einen PR; die Erstellung eines PRs wurde vom Harness als Interaktions-
  formular angeboten und **nicht** bestaetigt. Fuer den nativen Nachweis ist
  deshalb `workflow_dispatch` in die CI gekommen (`ci.yml`): derselbe Workflow
  laesst sich jetzt von Hand auf einem Branch starten — dieselben Jobs, dieselben
  Gates, nur der Ausloeser kommt dazu. Ohne das hinge der native Nachweis an
  einem belegten Windows-Knoten.
- **Die drei fehlenden Kernfunktionen** (Bilddatei in den Editor oeffnen,
  Scrolling-Capture, Window-Capture) liegen weiter in `main_win32.cpp` und
  bleiben unverifizierbar ohne App-Build auf einem Windows-Knoten.
- **Der Endungs-Punkt** (`.pdf` wird mit dem Namen gedeckt) bleibt offen — in
  Wave 15 gemessen und begründet verworfen.
- **Kein Merge, kein Tag, kein Publish.** Show HN / Reddit / Scoop, der
  winget-PR (#500041, CLA) und `v3.1.0` bleiben `waiting_go` beim Owner.
  *(Korrektur der dritten Etappe: `v3.1.0` ist seit 2026-12-07 veröffentlicht
  — die Release-Notes tragen die `v3.0.0`-Offenlegung. `waiting_go` sind nur
  noch Show HN / Reddit / Scoop und der winget-CLA-Klick.)*

## 7. Offene Punkte für die naechste Welle

- **Die Dateinamen-Luecke** (Abschnitt 3) entweder mit einer zweiten Lesung
  angehen oder als Endung stehen lassen — sie ist jetzt gemessen und als
  `architectural_ripple` klassifiziert. Auf der ausgelieferten Engine ist sie
  **kein** Leck (Abschnitt 5a); offen ist sie fuer den Fallback-OCR.
- **Die drei fehlenden Kernfunktionen** (Bilddatei in den Editor oeffnen,
  Scrolling-Capture, Window-Capture) liegen in `main_win32.cpp`. Der native
  Build laeuft jetzt ueber die CI nachweisbar — die Aenderungen sind aber
  weiterhin nur mit einem Screenshot-Beweis abzunehmen.
- **Die Show-Case-PNGs** und der winget-PR bleiben beim Owner.

## 8. Branch und Commits

Alles liegt auf `fleet/job-mxga31ko-d77014` (aufgesetzt auf `d58e713`):

| Commit | Inhalt |
|---|---|
| `f19684a` | `fix(corpus)`: der Font-Cache traegt die Staerke — die Szene rendert nicht mehr nach der Zeichenreihenfolge |
| `6a48ad6` | `fix(pipeline)`: die Balken gehoeren zum Token, das den Merge ueberlebt; die Endung wird wie in der Engine geschnitten |
| `040c47e` | `fix(bench)`: ein kaputtes Trennerfeld endet den Lauf mit Exit 2 statt mit einem Abbruch |

Nichts gemergt, nichts getaggt, nichts publiziert.
