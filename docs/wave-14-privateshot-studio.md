# Wave 14 Handover — privateshot-studio

Wave 14 (Fleet-Etappe `job-mxf2l5s3-bbbd93`) hatte laut Ledger drei Punkte:
den Windows-CI-Lauf auf `main @ d4f1d01` beobachten, die Showcase-PNGs auf der
Release-Maschine regenerieren (Symbol-Glyphen-Drift, Pipette-Cursor von der
Callout-Beschriftung nehmen) und die zwei Eigenbau-Suiten auf `build_bench.py`
ziehen. **Der CI-Punkt war kein Beobachtungsauftrag mehr, sondern ein Befund:
der Lauf war rot.** Diese Welle hat ihn an der Wurzel erklaert und behoben, den
Glyphen-Drift im Produkt beseitigt, das Showcase neu gerendert und die zwei
Suiten auf den einen Builder gezogen.

Der Branch `fleet/job-mxf2l5s3-bbbd93` baut auf `d4f1d01` auf (= `main`).
Kein Merge, kein Tag, kein Publish.

## 0. Rollen-Grill vor dem Coding (intern, ohne Rueckfragen)

| Rolle | Frage | Antwort / Entscheidung |
|---|---|---|
| **Produktleiter** | Was sieht der Nutzer im 15-Minuten-Test? | Er oeffnet die App, zieht eine Maske, exportiert. Der erste Eindruck im oeffentlichen Repo sind die vier Showcase-PNGs — und die zeigten ein **anderes Binary** als das ausgelieferte: `⊘ Hotkey Aus` erschien als Tastatur, alle vier PNGs waren Drift. Ein Datenschutzprodukt, das sein eigenes Fenster falsch zeigt, verliert genau die Glaubwuerdigkeit, die es verkauft. |
| **Architekt** | Welche Schicht besitzt den Fehler? | Die Plattformschicht: GDI+ Font-Linking ist kein Vertrag. 20 Statusmarken fehlen in Segoe UI (QA-Messung der Wellen-Abnahme; die Umsetzung hatte 16 gezählt und vier verpasst); welche Glyphe geliefert wird, entscheidet der installierte Fontsatz. Die App muss ihre Glyphen besitzen. Zweiter Architekturbefund: zwei Suiten kompilierten ihr eigenes Binary gegen `build/*.obj` — ein zweiter Build-Dialekt, den die Frische-Regel nicht sieht. |
| **UX/Handling** | Was ist die richtige Bedienung? | Die Marken bleiben (✓/⚠ sind die Statussprache), aber sie kommen aus der Familie, die sie traegt. Der Pipette-Cursor darf nicht die Callout-Beschriftung verdecken, die er demonstriert — er samplet jetzt den festen gruenen KPI-Balken, die Lupe steht frei. |
| **Security/Zero-Leak** | Neue Angriffsflaeche? | Keine. Kein Netzwerk, kein neuer Dienst; die Symbol-Familie ist eine Systemschrift. Keine Secrets, keine absoluten Pfade in Meldungen (die neue Test- und Build-Diagnostik bleibt relativ). |
| **QA** | Wie wird das bewiesen? | Gemessen, nicht gelesen: cmap-Messung der Schriftluecke, gerenderte PNGs vorher/nachher, 30-Szenen-Suite und Deep-Suite durch den gemeinsamen Builder gefahren, CI-Fehler auf einem vollstaendigen Klon mit dem CI-Interpreter reproduziert. |

**Dokumenten-Befund:** `docs/SPEC_WALL.md` und `docs/ACCEPTANCE_TESTS.md`
existieren in diesem Repo nicht. Der Rahmenplan ist `ARCHITECTURE_NOTE.md`
(um den UI-Glyphen-Vertrag als Abschnitt 6 erweitert); die Abnahmekriterien
liegen als ausfuehrbare Tests vor (`tests/test_ui_glyph_contract.py`,
`tests/test_bench_suites_shared_builder.py`, `tests/test_binary_freshness.py`).
Eine zweite Spec-Datei daneben waere eine zweite Wahrheit — bewusst nicht
angelegt. **Issues:** #1 (opt-in IP-Layer) und #5 (Korpus + sekundaere
OCR-Verifikation) sind laut ROADMAP ausgeliefert und im Repo gemessen; #4
(winget-Manifest) wartet auf den CLA-Klick zu PR #500041. Schliessen ist eine
Owner-Aktion (GitHub-Schreibzugriff), nicht Teil dieser Welle.

**EGM-Zoom-Out nach der Umsetzung:** die Codebasis hat jetzt **einen** nativen
Bench-Builder (`benchmarks/build_bench.py`) und **einen** Spawn-Helfer
(`benchmarks/binary_spawn.py`); `grep` ueber `benchmarks/` findet `cl.exe` nur
noch im Builder. Die UI zeichnet markentragende Texte nur noch durch
`privateshot::ui::DrawText`; der Test scannt alle `DrawString`-Literale. Der
Launch-Kit-Punkt (`FONT_DIR` in `scripts/render_launch_visuals.py`) liegt
weiterhin nur auf dem Launch-Branch und ist auf `main` nicht vorhanden.

## 1. Der rote CI-Lauf auf `main @ d4f1d01` — Ursache und Fix

- **Befund:** Run 60, Windows-Job: Schritt 9 „Run full offline pytest suite"
  failed nach 304 s; die drei Gates und der Firewall-Test danach `skipped`.
  Der Hygiene-/Lint-Job war gruen. Das Job-Log ist ohne Repository-Admin-Rechte
  nicht abrufbar (`Must have admin rights to Repository`), die Check-Run-
  Annotationen nennen nur „Process completed with exit code 1".
- **Reproduktion:** vollstaendiger Klon von HEAD, Build ueber `build_native.py`
  und `benchmarks/build_bench.py`, Modellgewichte wie im CI, dann die Suite mit
  **Python 3.12** (CI-Interpreter): **1 failed, 798 passed** —
  `tests/test_binary_freshness.py::test_fresh_binaries_change_nothing`.
  Derselbe Klon mit Python 3.14 war gruen (799 passed).
- **Ursache:** der Wegwerf-Baum-Helfer `_gebaut()` setzte die mtimes der
  Build-Produkte mit `time.time() - 100` **pro Datei**. Auf Windows tickt
  `time.time()` bis Python 3.12 in 15,6-ms-Schritten — alle Produkte bekamen
  **identische** Zeitstempel. Die Wave-12-Regel „gleich alt = veraltet" (zwei
  Schreibvorgaenge in einem Tick sind nicht ordbar) hat den frischen Stub
  damit **korrekt** als veraltet gelesen. Der Helfer war falsch, nicht die
  Regel: er nimmt jetzt **einen** Uhrwert und einen strikt steigenden Offset je
  Produkt (0,05 s), sodass der Link echt juenger ist als jedes Objekt.
- **Verifiziert:** `tests/test_binary_freshness.py` unter 3.12: **17 passed**
  (vorher 1 failed). Volle Suite unter 3.12 und 3.14 gruen (Abschnitt 6).
- **Operativer Fix obendrauf:** der pytest-Schritt schreibt
  `build/pytest-junit.xml`, und der Failure-Evidence-Upload traegt die Datei —
  ein roter Lauf nennt kuenftig seinen Test im Artefakt, ohne Admin-Logzugriff.

## 2. Der Glyphen-Vertrag (`src/native/ui_text.{h,cpp}`)

- **Gemessen (cmap von `segoeui.ttf`/`segoeuib.ttf` gegen `seguisym.ttf`):**
  `✓` U+2713, `✕` U+2715, `⚠` U+26A0, `⚡` U+26A1, `⊘` U+2298, `⌨` U+2328,
  `⇧`/`⇩` U+21E7/E9, `↺`/`↻` U+21BA/BB, `↶`/`↷` U+21B6/B7,
  `▶`/`◀`/`▾`/`▸`/`◂` U+25B6/C0/BE/B8/C2 und
  `①②③` U+2460–62 sind in Segoe UI **nicht** enthalten, nur in Segoe UI Symbol.
  GDI+ loest sie per Font-Linking auf; die gewaehlte Glyphe ist
  maschinenabhaengig. Auf diesem Knoten zeichnete `⊘ Hotkey Aus` bei 12 px
  fett eine **Tastatur**, auf dem Release-Knoten den durchgestrichenen Kreis.
- **Regel:** `privateshot::ui::DrawText` waehlt fuer eine Zeichenkette, die eine
  dieser Marken traegt, `Segoe UI Symbol` in gleicher Groesse und gleichem
  Schnitt — ein einziger `DrawString`-Aufruf, also unveraenderte Ausrichtung,
  Truncation und Umbruch. Fehlt die Familie, bleibt das alte Font-Linking-
  Verhalten — das bei einer fehlenden Glyphe auch eine Ersatzbox zeichnen kann.
  Kein Umbau der 84 String-Literale: nur die Stellen, an denen
  markentragende Texte gezeichnet werden, rufen den Helfer — 21 nach der
  Wellen-Abnahme (die Sidebar-Toggle-Pill fehlte in der Umsetzung, s. Abschnitt 7).
- **Verdrahtet:** Status-Banner und Status-Badge (File Guard), Hotkey-Status
  und Preset-Pills, Knowledge-Hub-Meldungen und -Buttons, Copy-Button,
  Toasts, Statusleiste, Hero-Card-Badge, Ebenen-Titel (Schritt ③), Combobox-
  Pfeile, „Bestand pruefen"/„Zurueck"/„Weiter"/„Datei loeschen", Dialog-Buttons
  (⇧/⇩/⚡/↺/⊘/⌨), Sidebar-Toggle-Pill (`Ebenen ▸`/`◂ Ebenen`, QA-Nachtrag).
- **Test (`tests/test_ui_glyph_contract.py`):** (1) kein `DrawString`-Aufruf in
  `src/native/*.cpp` erhaelt ein Literal mit einer der 20 Marken; (2) die
  Laufzeit-Traeger sind an `ui::DrawText` verdrahtet (Regex ueber die
  Aufrufstellen); (3) die Marken-Menge in `ui_text.cpp` ist exakt die gemessene
  Schriftluecke.
- **Nebenprodukt:** `ui_text` steht in der Build-Liste und ist damit automatisch
  Eingang der Frische-Regel (jeder Header ist Eingang jedes Objekts).

## 3. Showcase und Pipette-Cursor

- **Vorher:** `check_showcase_freshness.py` meldete alle vier PNGs als Drift
  (die Dateien stammten vom 2.12., das Binary vom 8.12.); Proof 2 setzte den
  Pipette-Cursor auf `(898, 446)` — mitten in das „IBAN per Smart-Fill"-Pill,
  die Lupe verdeckte das Wortende der Beschriftung.
- **Jetzt:** Cursor auf `(586, 120)`, die feste 5-px-Flaeche des gruenen
  KPI-Accent-Balkens (`#15803D`); die Lupe steht frei, die Callout-Beschriftung
  ist voll lesbar, das Reticle sitzt sichtbar auf dem Balken.
- **Neu gerendert** mit dem gebauten Binary: `scripts/check_showcase_freshness.py
  --update`, danach das Gate: **4/4 byte-identisch, PASS**. Die vier PNGs sind
  im Arbeitsbaum geaendert (Rauschen der Schrift fuer markentragende Zeilen,
  Pipette-Komposition), sonst unveraendert.
- **Visuell geprueft (eigene Anschauung):** Dark Studio (Ebenen ③/②/① korrekt),
  Pipette (Lupe frei, Callout lesbar), Knowledge Hub (✓/⌘/⊘/⇧/⇩/⚡/↺ korrekt),
  Light Studio. Fiktive Daten, eingebrannte Redactions, keine AI-Artefakte.

## 4. Die zwei Eigenbau-Suiten auf den einen Builder

- **Vorher:** `deep_generalization_suite.py` und `benchmarks/torture/evaluate.py`
  kompilierten `bench_eval.cpp` selbst und linkten gegen `build/redaction_ops.obj`
  und `build/privateshot_inference.lib`. Diese Objekte gehören `build_native.py`
  und werden von `binary_freshness.py` nicht beurteilt — ein veraltetes Objekt
  wurde als heutige Engine gemessen. `presentation_30_torture_suite.py` startete
  das Binary mit `subprocess.run(..., check=True)`; ein Absturz war ein
  Traceback, kein Messfehler.
- **Jetzt:** beide Suiten messen `build/bench/bench_eval.exe`; `engine_bereit()`
  fragt die gemeinsame Regel (`binary_spawn.pruefe`) und baut ueber
  `benchmarks/build_bench.py`; gestartet wird ueber `binary_spawn.starte`
  (Messfehler → `[MESSFEHLER]` + Exit 2). Die eigenen cl/link-Aufrufe und der
  eigene DLL-Copy sind geloescht. `deep_generalization_suite.py` fiel von 519
  auf 192 Zeilen; die 13 Layout-Builder liegen in `benchmarks/deep_scenes.py`
  (330 Zeilen, eine Aufgabe).
- **Nebenbefund geschlossen:** die optionale d1-2B-Spalte las `out["results"]`
  auch dann, wenn der Worker `{"ok": false, "error": ...}` meldete (Modell nicht
  installiert) — ein `KeyError`-Traceback auf Exit 1. Jetzt: `lfm_spalte()`
  liefert `(None, Grund)`, die Suite druckt `[HINWEIS] … nicht gemessen` und
  behaelt ihr Urteil. Der Worker-Fehlerpfad ist mit einem leeren Frame
  gepinnt (`test_the_optional_deep_scan_column_is_no_traceback`).

## 5. Verhaltensaenderungen (bewusst)

1. **Markentragende UI-Texte** werden in `Segoe UI Symbol` gezeichnet; die
   Glyphen sind damit auf jedem Windows-Build dieselben. Texte ohne Marken
   bleiben unveraendert.
2. **Showcase-PNGs** sind neu (Pipette-Komposition + Schrift der markentragenden
   Zeilen); das Gate vergleicht wieder byte-genau.
3. **Ein Bench-Binary:** `build/bench_deep` und `build/bench_30` enthalten kein
   eigenes `bench_eval.exe` mehr; die Suiten nutzen `build/bench/bench_eval.exe`.
4. **Deep-Suite ohne d1-2B-Modell:** Exit 0 mit `[HINWEIS]` statt Traceback.
5. **CI:** pytest schreibt JUnit-XML, der Failure-Upload traegt sie.

## 6. Verifiziert (auf diesem Knoten gemessen)

| Prüfung | Ergebnis |
|---|---|
| Volle Suite, Python 3.14 | **808 gruen, 6 uebersprungen** (9 neue Tests: 3 Glyphen-Vertrag, 6 Builder/Suite) |
| Volle Suite, Python 3.12 (CI-Interpreter) | **808 gruen, 6 uebersprungen** (151 s); vor dem Helper-Fix 798/1 rot — exakt der CI-Test |
| `tests/test_binary_freshness.py` unter 3.12 | **17 passed** (vorher 1 failed) |
| `ruff check .` / `mypy` | sauber (mypy: 39 Dateien) |
| Hygiene-Gate | **PASS, 0 Funde** (Arbeitsbaum + HEAD-Historie) |
| Showcase-Gate | **4/4 byte-identisch, PASS** |
| `release_readiness.py --skip-slow` | alle Checks PASS; einziges NO-GO: uncommitteter Arbeitsbaum (vor dem Commit erwartet); `WARN` oeffentliche Tags (v3.0.0) unveraendert |
| 30-Szenen-Torture-Suite (gemeinsamer Builder) | **93/93 (100 %), 0 Fehlalarme, 0 OCR-Lecks, Exit 0** |
| Deep-Generalization (gemeinsamer Builder) | **62/62 (100 %), 0 Fehlalarme**, Crop-/DPI-Invarianz **PASS**; d1-2B-Spalte `[HINWEIS]` (Modell nicht installiert), Exit 0 |
| Glyphen-Vertrag | 3 Tests gruen; `⊘`/`✓` im gerenderten Hub korrekt |
| CI auf `main @ 5b9ad07` (Ledger-Punkt) | Run 59 gruen (Wave 13); Run 60 auf `d4f1d01` rot → hier erklaert und gefixt |

## 7. Wellen-Abnahme (QA, Cross-Family-Gegen-Audit)

Die Abnahme-Etappe (`fleet/job-mxfofeyt-408aac`, aufgesetzt auf dem
Umsetzungs-Branch) hat die Welle gegengeprueft: ein Modell anderer Familie
auditete den Fix blind gegen den Code, die Abnahme selbst mass zusaetzlich
(cmap, Pixel-Diff, Re-Runs). Alle fuenf Befunde waren `local_patch` und sind
im selben Arbeitsgang behoben — kein architectural_ripple, kein Rollback.

- **Befund 1 — Marken-Menge (gemessen, nicht gelesen):** die Umsetzung hatte
  16 Marken im IsMark-Switch; die cmap-Messung der Schriftluecke ergibt 20
  (`↶`/`↷` U+21B6/B7 und `▸`/`◂` U+25B8/C2 fehlten). Fix: die vier Cases
  ergaenzt; die Marken-Menge im Test ist exakt die gemessene Luecke.
- **Befund 2 — eine rohe Zeichenstelle:** die Sidebar-Toggle-Pill
  (`Ebenen ▸`/`◂ Ebenen`, `tog_lbl` in `studio_ui.cpp`) zeichnete ueber
  `gr.DrawString` statt `ui::DrawText`. Fix: Verdrahtung; die Carrier-Pins
  `b.label.c_str()` (Header-Buttons, „Ansicht ▾"/„Schutz ▾") und `tog_lbl`
  ergaenzt. Beweis: Pixel-Diff der Showcase-PNGs gegen die des
  Umsetzungs-Binarys aendert genau die Pill-Glyphen-Region (84 px,
  bbox 1383,64–1407,71; Knowledge Hub 0 px).
- **Befund 3 (Cross-Audit) — ungepinnter Carrier:** `cp.label.c_str()`
  traegt via `CircledStepNumber` die Marken ①②③ („Nächster Schritt: ①",
  „Schritt ①") und wird verdrahtet gezeichnet, war aber nicht gepinnt —
  eine spaetere Regression an dieser Stelle haette der Vertrag nicht
  bemerkt. Fix: Pin ergaenzt.
- **Befund 4 (Cross-Audit) — ueberzogene Behauptung:** „kein Tofu" im
  Fallback war nicht garantierbar; Font-Linking kann bei einer fehlenden
  Glyphe eine Ersatzbox zeichnen. Fix: beide Doku-Stellen formulieren das
  jetzt ehrlich; der Code verspricht nur „caller's font statt nichts".
- **Befund 5 (Cross-Audit) — Zaehlwiderspruch:** Abschnitt 10 nannte „20
  Zeichenstellen" neben Abschnitt 2 „21". Aufgeloest: 20 war der Stand des
  Umsetzungs-Commits, die Abnahme ergaenzte die 21. Stelle (Befund 2).

Nachmessung auf diesem Knoten (Python 3.12, frisch gebaute Binaries):

| Pruefung | Ergebnis |
|---|---|
| Volle Suite | **809 gruen, 5 uebersprungen** (814 gesamt; ein Test flipped skip→pass zwischen Umgebungen, Gesamtzahl in beiden Zaehlungen 814) |
| 30-Szenen-Torture-Suite | **93/93 (100 %), 0 Fehlalarme, 0 OCR-Lecks, Exit 0** |
| Deep-Generalization | **62/62 (100 %), 0 Fehlalarme**, Crop-/DPI-Invarianz **PASS**, Exit 0; die d1-2B-Spalte war diesmal **echt gemessen** (S01 23,8 s → +12 REDACT hits, S02 16,9 s → +10 hits) — gegenueber der Umsetzungsmessung (`[HINWEIS]`, Modell dort nicht installiert) |
| Showcase-Gate | 4/4 byte-identisch, PASS (Doppellauf zum Determinismus-Beweis) |
| ruff / mypy | sauber (mypy: 39 Dateien, kanonischer Scope aus pyproject) |
| release_readiness --skip-slow | alle Checks PASS; einziges NO-GO: der uncommittete Arbeitsbaum (vor dem Commit erwartet) |

Visuell geprueft (eigene Anschauung, alle vier PNGs): Dark/Light Studio
(„Ebenen ▸" sauber, ③②①-Badges korrekt), Pipette (Lupe frei auf dem
gruennen KPI-Balken, Callout voll lesbar), Knowledge Hub (✓ ⌨ ⇧ ⇩ ⚡ ↺ ⊘
korrekt). Fiktive Daten, eingebrannte Redactions, keine AI-Artefakte —
kein Kaeufer-Veto.

## 8. Grenzen (bewusst, ehrlich)

- **Der CI-Lauf dieses Branches ist hier nicht sichtbar.** CI laeuft nur auf
  `main` und `pull_request`; der Fix ist auf einem vollstaendigen Klon mit dem
  CI-Interpreter reproduziert und behoben, der naechste `main`-Lauf ist die
  Bestaetigung.
- **`Segoe UI Symbol` ist eine Systemschrift.** Sie ist seit Vista auf jedem
  Windows vorhanden; fehlt sie, faellt `ui::DrawText` auf das alte
  Font-Linking-Verhalten zurueck — dann wieder maschinenabhaengig, und wenn
  keine verlinkte Schrift die Glyphe traegt, zeichnet es eine Ersatzbox.
- **Die File-Guard-Oberflaeche hat keinen headless-Renderer.** Ihr Beweis ist
  der gemeinsame Zeichenweg (Compile + Test + gleiche Aufrufstellen), nicht ein
  Screenshot; die geaenderten Stellen in `file_guard_ui.cpp` liegen auf
  Status-Banner, Status-Badge, Laufwerks-Chips und den Navigations-Buttons.
- **`deep_scenes.py` ist 330 Zeilen** — ueber der 300-Zeilen-Warnschwelle, aber
  eine Aufgabe (13 Layout-Builder). Weitere Aufteilung waere Fragmentierung.
- **Die d1-2B-Spalte ist auf diesem Knoten nicht gemessen** (Modell nicht
  installiert); sie meldet das jetzt ehrlich statt zu crashen.
- **Kein Merge, kein Tag, kein Publish.** Show HN/Reddit/Scoop, winget-PR
  (#500041, CLA) und `v3.1.0` bleiben `waiting_go` beim Owner.

## 9. Offene Punkte fuer die naechste Welle

- **CI auf dem naechsten `main`-Commit beobachten** (nach Merge dieses Branches):
  erwartet wird ein gruener Windows-Job inklusive des neuen JUnit-Artefakts.
- **v3.1.0:** Tag und Release-Notes inklusive der `v3.0.0`-Offenlegung —
  `waiting_go`; Show HN / Reddit / Scoop-Bucket und der winget-PR (#500041, CLA)
  ebenso.
- **Optional:** ein headless-Renderer fuer den File-Guard-Tab, damit dessen
  Statusmasten visuell gepinnt werden koennen (heute nur der gemeinsame
  Zeichenweg).
- **Die zwei ungemergten Remote-Geschwister** aus der Wave-13-Notiz koennen
  geloescht werden, sobald der Owner es bestaetigt.

## 10. Branch und Commits

Die Umsetzungs-Etappe liegt auf `fleet/job-mxf2l5s3-bbbd93` (aufgesetzt auf
`d4f1d01` = `main`) in einem Commit (ui_text, 20 Zeichenstellen, Showcase-PNGs,
Bench-Suiten, deep-Split, CI-JUnit, Helper-Fix, Tests, Doku). Die Abnahme-
Etappe `fleet/job-mxfofeyt-408aac` setzt darauf auf und traegt die Befunde aus
Abschnitt 7 (21. Zeichenstelle, vier fehlende Marken, Carrier-Pins, ehrliche
Fallback-Formulierung, Tests); jeder Baum fuer sich getestet, nichts gemergt,
nichts getaggt.

Die PR-Readiness-Etappe (`fleet/job-mxfqmr6z-2af4f1`, aufgesetzt auf dem
Abnahme-Branch) verifiziert den gemeinsamen Stand auf dem Fleet-Linux-Knoten
und schliesst den optionalen Restpunkt aus Abschnitt 9: die zwei Corpus-Gates
(Windows-Schreibachse, nativer ClearType-Benchmark) loesen `--exe` ueber die
eine Spawn-Regel (`startpfad`/`verlange_frisch`) auf — die Beurteilung hat
eine Quelle, `--exe` ohne Pfad ist `[MESSFEHLER]` + Exit 2 statt eines
IndexError-Tracebacks (der rohe `sys.argv`-Zugriff des Leak-Gates), und die
Welle-13-Zusage „ein fremder, fehlender Pfad antwortet mit dem Binary-Namen"
bleibt erhalten (lokale Existenzprüfung). Die Blindstellen-Suite traegt ihre
Beurteilung bewusst weiter selbst (optionaler `--exe`-Vertrag, eigene
Konsequenz-Meldung). Der Exit-Code-Test liest `return` und `SystemExit` als
denselben Prozess-Exit; ein neuer Test pinnt `--exe` ohne Pfad.

Gemessen auf dem Linux-Knoten (kein Windows-Binary, die nativen Schritte
skippen): volle Suite **757 gruen, 57 uebersprungen, 0 failed**; `ruff`/
`mypy` sauber (39 Dateien); Hygiene-Gate **PASS, 0 Funde** (Arbeitsbaum +
HEAD-Historie); `release_readiness.py --skip-slow` **7 PASS** — der
Showcase-Check bleibt hier unverifizierbar (kein `PrivateShot.exe`; auf dem
Windows-Knoten **4/4 byte-identisch**, Abschnitt 7). Der Branch-CI-Lauf
bleibt bis zum Merge unsichtbar (CI laeuft nur auf `main`/PR).
