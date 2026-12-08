# Wave 13 Handover — privateshot-studio

Wave 13 (Fleet-Etappe `job-mxezpklb-d66e96`) hatte genau einen offenen,
messbaren Punkt der Roadmap: den **gemeinsamen Spawn-Helfer fuer alle
Binary-Verbraucher**. Wave 12 hatte ihn als `architectural_ripple` (MINOR 6)
liegen gelassen: elf Benchmark-Skripte starten `bench_eval.exe` oder
`PrivateShot.exe` aus `build/`, ohne die Frische-Regel zu befragen, ein
Korpus-Modul trug eine zweite, schwaecher Regel mit eigenem Auto-Build, und
zwei Gates endeten bei einem misslungenen Engine-Lauf auf Exit 1 — dem Code
eines Befunds.

Der Branch `fleet/job-mxezpklb-d66e96` baut auf `5b9ad07` auf (= `main` =
`origin/main`). Kein Merge, kein Tag, kein Publish. **Vorab gemessen:** CI-Lauf
zu `5b9ad07` ist gruen, beide Jobs (08.12.2026, 15:21Z) — der Ledger-Punkt
"CI auf `main` @ `5b9ad07` beobachten" ist damit geschlossen.

**Warum kein Endnutzer-Feature in dieser Welle:** dieser Knoten hat kein MSVC
und kein `Windows.Media.Ocr`; das Win32-Binary laesst sich hier weder bauen noch
messen. Eine UI-Aenderung waere ungepruefter Code — genau das, was die
Roadmap-Doktrin verbietet. Der benannte Pflicht-Meilenstein dieser Welle ist
der Helfer, und er ist kein Meta-Punkt: er entscheidet, ob ein gruener
Datenschutz-Lauf das heutige Binary gemessen hat. Die Showcase-PNGs und der
Pipette-Cursor brauchen die Release-Maschine, Show HN/Reddit/Scoop und der
`v3.1.0`-Tag bleiben `waiting_go`.

## 1. Ausgangslage und Auswahl

| Wave-12-Punkt | Status in Wave 13 |
|---|---|
| Ein Spawn-Helfer fuer alle Binary-Verbraucher (11 Skripte) | **geschlossen** — ein Modul, elf Suites, ein Korpus-Helfer, zwei Gates (Abschnitt 2-4) |
| Zweite Frische-Regel in `benchmarks/testkorpus/seiten.py` samt Auto-Build | **geschlossen** — die gemeinsame Regel entscheidet, der Builder bleibt der Auto-Build (Abschnitt 3) |
| Absturz auf Exit 1 im Leak-Gate und im nativen Benchmark | **geschlossen** — `--dev-diag`-Fehlschlag endet auf Exit 2 (Abschnitt 4) |
| CI auf `main` @ `5b9ad07` beobachten | **beobachtet, gruen** — beide Jobs (Abschnitt 6) |
| Showcase-PNGs regenerieren, Pipette-Cursor von der Callout-Beschriftung | **offen** — Release-Maschine (Abschnitt 7/8) |
| Show HN / Reddit / Scoop, winget-PR, `v3.1.0`-Tag | `waiting_go` (Owner) |

## 2. Der eine Startweg (`benchmarks/binary_spawn.py`)

Ein Modul, vier Funktionen, eine Regel:

| Funktion | Was sie tut |
|---|---|
| `startpfad(vorgabe, argv, root)` | der Pfad eines Skripts: `--exe <pfad>`, sonst die Vorgabe — **geurteilt, bevor etwas gerendert wird** |
| `verlange_frisch(exe, root)` | dieselbe Entscheidung fuer einen Aufrufer, der den Pfad selbst hat; gibt den **aufgeloesten** Pfad zurueck |
| `pruefe(exe, root)` | die Entscheidung allein: `[MESSFEHLER]`-Zeile oder `None` (fuer den Auto-Build in `seiten.py` und die Tests) |
| `starte(exe, *argumente, env, timeout, bei_fehler, root)` | startet das geurteilte Binary; ein Exit != 0 mit `bei_fehler` ist `[MESSFEHLER]` + Exit 2 |
| `ende_mit_messfehler(zeile)` | druckt und verlaesst mit 2 — ein Lauf, der nicht stattfand, ist kein Befund |

Entscheidungen dahinter:

- **Das Urteil faellt beim Aufloesen, nicht beim Start.** Die Suites rendern
  zuerst ihre Szenen (Segoe-UI-Fonts, Modellgewichte); ein spaetes Urteil
  haette auf Linux an einem fehlenden Font abgebrochen, statt "das Binary ist
  veraltet" zu sagen. `tests/test_binary_spawn.py` haengt genau daran: es
  faehrt alle elf `main()` und braucht dafuer kein MSVC, kein Windows-OCR und
  keine Gewichte.
- **`starte` urteilt ein zweites Mal.** Wer den Helfer direkt ruft, bekommt
  dieselbe Regel; ein vergessener `startpfad` kann die Frische nicht
  umgehen. Das Urteil ist idempotent und kostet ein paar `stat()`.
- **Ein fehlendes Binary ist ein Messfehler, kein Befund.** `binary_freshness`
  hat dafuer neu `fehlt_meldung()`: dieselbe Form wie `messfehler()`, mit dem
  Rebuild-Befehl und ohne absoluten Pfad. Ein Binary von ausserhalb des Baums
  (A/B-Kopie, gepacktes Build) bleibt ungeurteilt — die Wahl des Aufrufers.
- **Der Pfad wird aufgeloest, bevor `cwd` gesetzt wird.** Das war ein echter
  latenter Fehler in allen elf Skripten: `--exe build/PrivateShot.exe` setzte
  `cwd=build` und startete dann `build/PrivateShot.exe` **innerhalb** von
  `build/` — der Loader endet mit Exit 4 und leerem stderr (der stille
  Fehlgriff, den `blindstelle_besitz.native_diagnose` schon dokumentierte).
  `tests/test_binary_spawn.py::test_the_child_runs_in_the_binaries_directory_however_the_path_was_spelled`
  pinnt es mit einem Stub, der `pwd` schreibt.
- **`--exe` ohne Pfad** war ein `IndexError` (Exit 1, Traceback). Jetzt
  `[MESSFEHLER] --exe ohne Pfad` + Exit 2.
- **Ausgabe wird utf-8 mit `errors="replace"` gelesen.** `train_seed_knowledge`
  tat das schon (Windows-Konsole schreibt cp1252); die uebrigen Skripte
  konnten an einem Umlaut im stderr des Binaries mit `UnicodeDecodeError`
  sterben. Der Helfer vereinheitlicht es.
- **Zeitgrenze:** `starte` nimmt eine; die heutigen Aufrufer setzen keine
  (verhaltensneutral). Ein `TimeoutExpired` endet als Messfehler auf Exit 2.

## 3. Die elf Suites und der Korpus-Helfer

| Skript | Binary | vorher | jetzt |
|---|---|---|---|
| `phone_fixture_suite` | `bench_eval.exe` | eigene `--exe`-Zeile, `exists()`-Check, `SystemExit(str)` = 1 | `startpfad` + `verlange_frisch` in `run()`, `starte(bei_fehler=...)` |
| `category_policy_suite` | `bench_eval.exe` | dito, zwei Laeufe | `startpfad`, zwei `starte`-Aufrufe |
| `ip_address_suite` | `bench_eval.exe` | dito | dito |
| `deepscan_trigger_suite` | `bench_eval.exe` | dito | dito |
| `hash_hardening_suite` | `bench_eval.exe` | dito, `run_engine()` | `run_engine()` nutzt `starte` |
| `number_learning_suite` | `bench_eval.exe` | dito + `exists()` | `verlange_frisch` in `run()`, `starte` in `run_engine()` |
| `train_seed_knowledge` | `bench_eval.exe`, `PrivateShot.exe` | `is_file()`-Guard, `RuntimeError` bei Fehlschlag | `verlange_frisch`, `starte` (Exit 2 statt Traceback) |
| `heldout_eval` | `bench_eval.exe` | Returncode **ignoriert**, danach `FileNotFoundError`-Traceback | `verlange_frisch` + `starte(bei_fehler=...)` |
| `lfm_number_deepscan_suite` | `PrivateShot.exe` | `exists()`, `check=False`, dann JSON | `startpfad` + `starte` (Returncode bleibt Sache des Skripts) |
| `lfm_background_suite` | `PrivateShot.exe` | dito | dito |
| `dev_50_entries_validation` | `PrivateShot.exe` | `is_file()`-Guard, drei `check=True`-Laeufe | `verlange_frisch`, drei `starte` |
| `testkorpus/seiten.py` | `bench_eval.exe` | **zweite Regel**: mtime gegen *eine* Quelldatei, plus Auto-Build | `pruefe()` entscheidet, `build_bench.py` baut weiter automatisch, `starte` startet |

`seiten.py` behaelt seinen Auto-Build bewusst: ein Korpus-Lauf darf bauen. Die
Frage ist jetzt die gemeinsame — derselbe Plan, dieselben Eingaenge. Ein
veraltetes Objekt loest damit einen Rebuild aus, den die alte Ein-Datei-Regel
uebersah.

## 4. Die zwei Loecher der Gates

`leak_check_suite._redact_with_app` und
`app_capture_native_benchmark.engine_durchlauf` starten `PrivateShot.exe
--dev-diag`. Ein Fehlschlag endete dort auf `SystemExit(str)` = **Exit 1 — dem
Code eines Lecks**. Jetzt: `[MESSFEHLER] --dev-diag (exit N): <stderr>` +
**Exit 2**, mit dem PNG-Namen und der Groesse in der Meldung (der native
Benchmark behaelt seine Diagnose). Das ist der letzte Punkt der Wave-12-Liste
"Absturz auf Exit 1"; `parse_argv`/`messfehler` der Gates bleiben unveraendert
(ihre Exit-Codes pinnt `tests/test_gate_exit_codes.py` unveraendert auf 2).

**Bewusst nicht umgestellt:** `scripts/check_showcase_freshness.py` startet
`PrivateShot.exe --render-showcase` weiter selbst. Es liefert `(ok, message)`
statt zu werfen, endet bei einem misslungenen Lauf bereits auf Exit 2 und ist
zugleich das Werkzeug, das die PNGs **schreibt** — ein Helfer, der bei
Exit != 0 abbricht, passt dort nicht. `scripts/release_checks.py` bildet
`rc != 0` auf `FAIL` ab (fail-closed): ein Absturz liest sich als
fehlgeschlagenes Gate, nie als GO.

## 5. Verhaltensaenderungen (bewusst)

1. **Veraltetes oder fehlendes Binary:** Exit 2 mit dem Rebuild-Befehl, bevor
   eine Szene gerendert oder ein Modell geladen wird. Vorher: ein gruener Lauf
   ueber das Binary von gestern, oder ein Spawn-Fehler.
2. **Fehlgeschlagener Engine-Lauf:** Exit 2 in elf Suites, dem Korpus-Helfer
   und beiden Gates. Vorher je nach Skript Exit 1 (`SystemExit(str)`),
   `RuntimeError`-Traceback, `FileNotFoundError`-Traceback oder
   `CalledProcessError`.
3. **Relativer `--exe`:** wird aufgeloest; das Kind laeuft im Verzeichnis des
   Binaries. Vorher ein stiller Fehlgriff (Exit 4, leeres stderr).
4. **`--exe` ohne Wert:** Exit 2 mit Meldung statt `IndexError`.
5. **`seiten.engine_bereit`:** baut bei *jeder* veralteten Eingabe neu, nicht
   nur bei einer neueren `privateshot_inference.cpp`.

## 6. Verifiziert (auf diesem Knoten gemessen)

- **Volle Suite: 747 gruen, 57 uebersprungen** (33,9 s). Die 57 Skips sind
  unveraendert die Windows-only-Tests und die nicht gefetchten Gewichte; die
  747 sind die 737 des Wave-12-Stands plus 10 neue Tests.
- `ruff check .` sauber, `mypy` sauber (39 Dateien), Hygiene-Gate **PASS, 0
  Funde** (Arbeitsbaum + HEAD-Historie).
- **Echter Baum ohne Binaries** — die neue Absage, fuenf Beispiele:

  | Skript | Ausgabe | Exit |
  |---|---|---|
  | `phone_fixture_suite.py` | `[MESSFEHLER] bench_eval.exe fehlt. Erst \`python benchmarks/build_bench.py\` ...` | 2 |
  | `ip_address_suite.py` | dito | 2 |
  | `heldout_eval.py` | dito | 2 |
  | `dev_50_entries_validation.py` | `[MESSFEHLER] PrivateShot.exe fehlt. Erst \`python build_native.py\` ...` | 2 |
  | `lfm_background_suite.py` | dito | 2 |

- **Wegwerf-Baum, alle elf Suites** (`tests/test_binary_spawn.py`): Binary
  entfernt, `ROOT` und Binary-Konstante in den Baum umgebogen, `main()`
  gefahren — jede endet auf Exit 2, jede Meldung nennt `[MESSFEHLER]` und den
  Binary-Namen. Das ist die Verdrahtung, gefahren statt gelesen; sie braucht
  kein MSVC, kein Windows-OCR, keine Gewichte.
- **Veraltetes Binary:** `verlange_frisch` verweigert mit Quelle
  (`src/native/main_win32.cpp`), Rebuild-Befehl und ohne lokalen Pfad in der
  Meldung. Dass der Spawn **nicht** versucht wurde, zeigt der Fehlertyp: ein
  Spawn haette `OSError` geworfen, der Test erwartet `SystemExit(2)`.
- **Mutationsprobe (nicht committet):** mit abgeschaltetem Urteil stirbt
  derselbe `category_policy_suite.main()`-Aufruf auf `OSError` statt auf
  `SystemExit(2)` — der Test misst die Regel, nicht irgendeinen Abbruch.
- **Fehlgeschlagener Lauf (POSIX-Stub):** `starte(..., bei_fehler=...)` endet
  auf Exit 2 mit `[MESSFEHLER] --dev-diag (exit 3)` und dem stderr-Rest; beide
  Privacy-Gates (`_redact_with_app`, `engine_durchlauf`) ebenso — der
  Wave-12-Punkt, gemessen.
- **Arbeitsverzeichnis:** ein relativ gesprochener `--exe` laeuft im
  aufgeloesten Binary-Verzeichnis (Stub schreibt `pwd`).
- **Fremdes Binary:** `pruefe()` gibt `None` — kein Urteil ueber eine A/B-Kopie.
- **CI auf `main` @ `5b9ad07`:** gruen, beide Jobs (Hygiene/Lint und
  Windows-Build mit ClearType-Gate und Firewall-Test).

## 7. Grenzen (bewusst, ehrlich)

- **Kein Windows-Lauf der elf Suites auf diesem Knoten.** Gepinnt ist der
  Absagepfad (plattformneutral) und die Verdrahtung; ein echter Engine-Lauf
  der Suite-Inhalte bleibt auf Windows-Knoten/CI. Die zwei Gates, die in CI
  laufen, sind davon ausgenommen — ihre Fehlerpfade sind zusaetzlich durch
  Stub-Tests gepinnt, ihr Urteilspfad braucht den echten Engine.
- **Zwei Suites bauen ihre eigene Kopie:** `deep_generalization_suite.py`
  (`build/bench_deep/bench_eval.exe`) und `torture/evaluate.py`
  (`build/bench_30/bench_eval.exe`) linken aus `build/`-Objekten und starten
  ihr eigenes Binary. Die Frische-Regel kann diesen Pfad nicht identifizieren
  (kein Baum-Binary), also bleiben sie ungeurteilt — das ist der naechste
  Schritt (Bau ueber `build_bench.py`), kein Fleck, den man mit dem Helfer
  zudecken sollte.
- **`check_showcase_freshness`** behaelt seinen eigenen Start (Abschnitt 4).
- **Die Regel vergleicht weiter Zeitstempel, keine Inhalte**, und kennt die
  Build-Skripte (Flags, Defines) nicht als Eingaenge.
- **`release_checks.py`** bildet `rc != 0` auf FAIL ab (fail-closed), nicht auf
  Messfehler; ein Absturz kann dort nicht als GO gelesen werden.
- **`train_seed_knowledge.py` ist 1030 Zeilen** (vorher 1047): bestehende
  Groessen-Schuld der Datei, in dieser Welle um 17 Zeilen kleiner, nicht
  umgebaut.
- **Showcase-PNGs, Pipette-Cursor, `v3.1.0`** bleiben offen (Release-Maschine
  bzw. Owner-Go).

## 8. Offene Punkte fuer die naechste Welle

- **Release-Maschine:** die vier Showcase-PNGs regenerieren
  (`check_showcase_freshness.py --update`) und dabei den Pipette-Cursor von der
  Callout-Beschriftung nehmen (Proof 2 in `RunRenderStudioProof`, im
  Engine-Source). Danach `release_readiness.py` — der letzte NO-GO-Punkt ist
  der Showcase-Drift.
- **Die zwei Eigenbau-Suites** auf den gemeinsamen Builder ziehen
  (`build_bench.py`), dann greift die Regel auch fuer sie.
- **Launch-Kit-Hygiene-Fix** (aus Wave 12): die hart einkodierte `FONT_DIR` in
  `scripts/render_launch_visuals.py` gehoert auf den Launch-Branch
  `fleet/job-mxenfplj-99494f`, nicht auf `main`.
- ~~CI-Schritt fuer `shared_blindspot_suite.py`~~ — **geschlossen in der
  PR-Readiness-Etappe** (Abschnitt 11).
- **`v3.1.0`-Tag und Release-Notes** inklusive der `v3.0.0`-Offenlegung —
  `waiting_go` auf den Owner-Termin; Show HN / Reddit / Scoop-Bucket und der
  winget-PR (`#500041`, CLA-Klick) ebenso.
- **Optional:** die beiden Gates koennten `--exe` ebenfalls ueber `startpfad`
  aufloesen; heute nutzen sie `argparse` mit eigenen Meldungen, und ihre
  Exit-Codes sind gepinnt — kein Zwang, nur weniger Doppelung.

## 9. Branch und Commits

`fleet/job-mxezpklb-d66e96`, aufgesetzt auf `5b9ad07` (= `main`). Die Welle
liegt in einem Commit (Helfer, elf Suites, Korpus-Helfer, zwei Gates, Tests,
Doku); jeder Baum fuer sich getestet, nichts gemergt, nichts getaggt.

## 10. QA-Etappe (Fleet-Etappe `job-mxf0gk3v-f298b8`, Folge-Commit auf diesem Branch)

Die QA-Etappe der Welle hat den Implementierungsstand **gefahren, nicht nur gelesen**, und
drei Befunde des Cross-Family-Gegen-Audits direkt geschlossen:

- **Gesamt-Verifikation auf diesem Knoten:** volle Suite **748 gruen, 57 uebersprungen**
  (747 des Implementierungsstands + 1 neuer Spawn-Test), `ruff` und `mypy` sauber
  (39 Dateien), Hygiene-Gate **PASS, 0 Funde**. E2E-Smokes: alle 13 `main()`s
  (elf Suiten, `leak_check_suite`, `app_capture_native_benchmark`) enden auf dem echten
  Baum ohne Binaries auf **Exit 2** mit `[MESSFEHLER]` — jede Absage pfadfrei. Die
  Blindstellen-Suite lehnt eine unbekannte Szene **vor** dem Modell-Laden mit
  `[MESSFEHLER]` + 2 ab (vorher: erst nach dem Laden, ohne Praefix).
- **Cross-Family-Gegen-Audit (Modell B ≠ Builder):** subq-savant-1.4 (reasoning low)
  ueber Spawn-Helfer, `binary_freshness`, die drei Gates, `test_binary_spawn`,
  `test_gate_exit_codes` und `conftest`: Spawnpfad-Ordnung und Exit-Codes **PASS**;
  drei Befunde bestaetigt und geschlossen:
  1. Die drei Gates druckten in ihrer Missing-Binary-Absage den absoluten lokalen Pfad
     (`…/build/PrivateShot.exe not found`) — gegen die Regel der Welle (`fehlt_meldung`
     nennt Namen + Rebuild-Befehl ohne lokalen Pfad). Jetzt: `fehlt_meldung(exe, ROOT)`
     mit dem Echo des vom Aufrufer gesetzten Pfads als Fallback fuer fremde Pfade.
  2. Der elf-Suiten-Verdrahtungstest pinnte die Pfadfreiheit nicht — jetzt je Suite
     `str(wurzel) not in meldung`.
  3. `starte` liess einen fehlenden **fremden** Pfad (das Urteil enthaelt Fremde bewusst)
     als uncaught `FileNotFoundError`-Traceback auf Exit 1 — dem Code eines Befunds —
     enden. Jetzt: `OSError` → `[MESSFEHLER]` + Exit 2, gepinnt mit POSIX-Test.
  Dazu der kleinere Befund: unbekannte Szenen der Blindstellen-Suite wurden erst nach
  dem Modell-Laden und ohne `[MESSFEHLER]`-Praefix abgelehnt — jetzt vor dem Laden,
  mit Praefix, Form wie im nativen Benchmark.
- **Visual-Proof & Kaeufer-Veto:** die vier Showcase-PNGs (`docs/screenshots/`) und die
  Launch-Visuals (`docs/launch/`) in eigener Anschauung geprueft: durchgehend fiktive
  Daten (NovaERP/Nordwind/MusterKasse), Redactions eingebrannt, keine AI-Artefakte.
  Sichtbar bleibt der **Icon-Glyphen-Drift** der linken Toolbar (Fallback-Buchstaben
  neben den Icons) — der bekannte, offene Release-Maschinen-Punkt (Abschnitt 8).
- **Bewusst offen:** die elf Suiten-Inhalte brauchen weiter den Windows-Knoten; die zwei
  Eigenbau-Suites bleiben ungeurteilt; Showcase-PNGs/Pipette-Cursor/`v3.1.0` bleiben an
  die Release-Maschine bzw. Owner-Go gebunden. Kein Blocker, kein Major-Befund der
  Etappe.

## 11. PR-Readiness-Etappe (Fleet-Etappe `job-mxf12rhm-c114bf`, Folge-Commit auf diesem Branch)

Diese Etappe macht den Wellen-Stand merge-fertig Richtung `main`, fuehrt das
Zero-Leak-Gate, schliesst den letzten von diesem Knoten erreichbaren offenen
Punkt der Welle und urteilt ueber die aelteren Wellen-Branches.

- **Branch-Kette verifiziert:** beide frueheren Etappen (`job-mxezpklb-d66e96`,
  `job-mxf0gk3v-f298b8`) sind Vorfahren von HEAD. Die zwei ungebergten
  Remote-Geschwister `fleet/job-mxdol90k-ee57c8` und `fleet/job-mxdq8ysw-28f57e`
  (beide 2026-12-07, ab `a93b7bb`) sind **ueberholt**: sie tragen Pass II,
  Frische-Regel und Blindstellen-Suite als Parallel-Fassung — `mbert_ner.py`
  ist byte-identisch mit HEAD, die Leak-Gate-Tests der Geschwister (4) sind in
  HEADs Fassung enthalten (10 Tests, inkl. Diakritika und Unabhaengig-Achse),
  HEAD fuehrt ueberall mehr Tests. Nichts zu bergen; die Branches koennen
  geloescht werden, sobald der Owner das bestaetigt.
- **Wellen-Verifikation auf diesem Knoten:** volle Suite **748 gruen,
  57 uebersprungen** (identisch zum QA-Stand), `ruff`/`mypy` sauber (39
  Dateien), Hygiene-Gate **PASS, 0 Funde** (Arbeitsbaum + HEAD-Historie).
- **CI auf `main` @ `5b9ad07`:** Run 59, beide Jobs **success** — der
  Ledger-Punkt „CI auf main beobachten" bleibt geschlossen.
- **Neu in dieser Etappe — der CI-Schritt fuer die Blindstellen-Suite** (der
  seit Wave 12 offene Punkt): `shared_blindspot_suite.py --exe
  build/PrivateShot.exe` als eigener harter Schritt im Windows-Job nach dem
  Leak-Gate. Fail-closed wie der Leak-Gate-Schritt
  (`PRIVATESHOT_REQUIRE_INDEP_OCR=1`), der Evidence-Upload traegt bei einem
  roten Lauf zusaetzlich `build/shared_blindspot`. Gemessen auf diesem Knoten:
  die Suite ohne `--exe` endet Exit 0 mit allen Lesungsspalten, `--exe` auf ein
  fehlendes Binary endet pfadfrei auf `[MESSFEHLER]` + 2, die 41 Gate-Tests
  gruen, YAML validiert. Die erwartete CI-Basis ist die Wave-12-Messung
  (Exit 0 mit Engine, geteilte Blindstelle 3/34); ein roter erster CI-Lauf
  waere ein echter Befund, kein Harness-Defekt. ROADMAP und CHANGELOG
  nachgezogen.
- **Ehrliche Grenzen:** der echte Windows-CI-Lauf des neuen Schritts ist erst
  nach dem Merge sichtbar — hier ist die Verdrahtung und der
  plattformneutrale Pfad gefahren, nicht der Engine-Lauf auf windows-latest.
  Showcase-PNGs, Pipette-Cursor, `v3.1.0`, Show HN/Reddit/Scoop und der
  winget-PR bleiben `waiting_go` bzw. an die Release-Maschine gebunden.
