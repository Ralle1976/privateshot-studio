# Wave 5 Handover - privateshot-studio

Job: `job-mxclaewr-cd152d` ([Wave 5: Roadmap-Feature & Umsetzung]) | Branch:
`fleet/job-mxclaewr-cd152d` | PR: #10 (merge-faehig; Merge und v3.1.0-Tag
bleiben Owner-Schritte gemaess `docs/RELEASE-CHECKLIST.md`)

## Ergebnis: die API-Key-Rettung - ein entstellter Key-Body wird geschwaerzt

Szene `S16` (IDE-Terminal) mass den Defekt: beide OCR-Frontends lesen das
Praefix `ghp_` exakt, der zufaellige Body kommt entstellt zurueck (`(` fuer
`O`, `#` fuer `Y`), und die Clean-Read-Secret-Regex verlangt reinen
Alnum-Body - sie greift nie. Der Klassifikator lieferte keine Region, der
Key blieb im geschwaerzten Screenshot lesbar. Das war die eine
Credential-Form, die das Release im Klartext liess.

**Jetzt** reklamieren beide Engines das Wort strukturell zurueck:
Praefix aus 12 Provider-Familien (OpenAI `sk-`, GitHub
`ghp_/gho_/ghu_/ghs_/ghr_`, AWS `AKIA/ASIA`, Slack `xoxb-/xoxp-/xoxa-/xoxs-`)
exakt, Body mindestens 12/10 Zeichen, mindestens 60% Token-Charset (die
Verwechslungs-Toleranz) UND mindestens eine Ziffer (der Prosa-Schutz -
`sk-natural-language` bleibt lesbar). Das ganze Wort wird geschwaerzt:
zu viel ist ein kosmetischer Verlust, ein lesbarer Key ist ein Leck.

- Referenz: `src/pipeline/key_rescue.py` + `_key_rescue_regions` in
  `src/pipeline/pii_classifier.py` (consumed-Guard: sauber gelesene Keys
  gehen zuerst ueber die Secret-Strukturregel, keine Doppel-Region).
- Native: `src/native/key_rescue.{h,cpp}` (Selbsttest
  `RunKeyRescueSelfTest()` mit Return-Code 22 in `RunSelfTest`,
  Build-Eintraege in `build_native.py`), Rettungs-Loop in
  `privateshot_inference.cpp` hinter dem Dateinamen-Loop.
- Korpus: `S16` tragt den Key mit fontmetrisch gemessener Pixel-Box
  (`Erwartungen.add_teil`) und Praefix-Anker; alle drei Gates
  (Schreib-Achse, Detektor-Achse, nativer Benchmark) beweisen die
  Zerstoerung ueber die **ueberlebende Tusche** auf der Truth-Box -
  engine-unabhaengig, ohne OCR-Nachmessung. Anker-Items, die das
  Frontend nicht liest, zaehlen als `UNLESBAR`, nie als sauber.

## Gemessen (nicht behauptet)

- **Linux-ONNX-Lauf, reproduziert (2x):** Detektor-Achse `S16` **PASS** -
  entfernt=3 (Name, Mailbox, Key), 0 Lecks, 0 Fehlalarme; Kontrolle `C6`
  0 Regionen. Die Regressions-Assertion
  `tests/test_app_capture_leak_suite.py::test_detector_axis_removes_the_readable_pii`
  verlangt `SCHLUESSEL[1] in entfernt` - die Rettung ist eine harte Probe.
- **Gates:** pytest 379 passed / 1 failed / 33 skipped - der eine Fail
  (`test_rendered_file_name_places_the_name_exactly`, 97 != 96) existiert
  **identisch an HEAD** (1px Font-Metrik-Drift des Linux-PIL-Renderings,
  Wave-4-Exaktheit auf Windows unberuehrt; der windows-latest-Lauf ist
  die entscheidende Messung). ruff: 0. mypy: 30 Fehler vor und nach der
  Welle (0 neue). `scripts/check_public_hygiene.py`: PASS.
- **Native Selbsttest:** `RunKeyRescueSelfTest()` mit g++ kompiliert und
  ausgefuehrt (rc=0) - C++/Python-Paritaet empirisch; der MSVC-Build
  folgt im windows-latest-CI.
- **Windows-ClearType-Lauf steht aus:** ob `Windows.Media.Ocr` den
  Key-Body ebenfalls nur bis zum Praefix entstellt liest, zeigt der
  CI-Lauf; bis dahin meldet der native Gate `S16` ehrlich als
  `UNVOLLSTAENDIG`.

## Ehrliche Grenzen und offene Punkte

1. **S18 FAIL im Linux-ONNX-Lauf (vor der Welle: FAIL mit anderem Profil):**
   die beiden Dateinamen-Sub-Token-Items sind fuer das Linux-Frontend
   unlesbar (das ONNX-Frontend liest die GDI-Stand-in-Render von `S18`
   schlecht; Wellen-4 hat die Windows-Messung der Regel bereits erbracht).
   Das Gate macht die Lücke jetzt sichtbar (LECK mit Rest-Tusche statt
   stummem `UNLESBAR`) - auf dem Windows-Runner rendert GDI und die
   Wave-4-Regel greift; der CI-Lauf ist der Massstab.
2. **Diakritika-Haelfte** (z. B. `Kenan Yilmaz` in `S17`): bekanntes
   Referenz-Erkennungslimit (`UNVOLLSTAENDIG`, Exit 0) - unveraendert.
3. **Datei-Groessen-Warnungen** (Code-Guard >300 Zeilen): benannte spaetere
   Anlaesse - `apps_leak.py` (Szene-Erzeugung splitten), 
   `app_capture_detector_axis.py`, `app_capture_leak_suite.py`,
   `app_capture_native_benchmark.py`, `pii_classifier.py`. Kein
   unfokussiertes Refactoring in dieser Welle.
4. **Kein Dependents-Update, kein Version-Bump:** die Version-Kette
   (`APP_VERSION`, PE-Ressourcen) bleibt beim Release-Workflow des Owners.
