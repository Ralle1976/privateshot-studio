# Wave 5 Handover - privateshot-studio

Job: `job-mxclaewr-cd152d` ([Wave 5: Roadmap-Feature & Umsetzung]) | Branch:
`fleet/job-mxclaewr-cd152d` @ `d7f711d` | PR: #10 (merge-faehig; Merge und
v3.1.0-Tag bleiben Owner-Schritte gemaess `docs/RELEASE-CHECKLIST.md`).
Parallel lief auf demselben Branch der Windows-PR-Fix-Job
`job-mxcnyh1a-ebc4fb` (Root-Cause-Fixes in `553625b`, per fleet_steer
koordiniert - keine Doppelfixes).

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

- **Windows-CI, Run auf `e8e6b6f` (47739300588):** pytest **411 passed /
  2 skipped**; ClearType-Gate S16 `UNVOLLSTAENDIG` regionen=2 (Key
  UNLESBAR, `***`-maskiert - `Windows.Media.Ocr` liest den Body gar
  nicht, kein fake PASS), S17/S18/S19/S20 PASS (S18 **regionen=10** -
  die Produkt-Engine raumt auch die Datei-Namen-Items ab), C6 PASS
  regionen=0; Hygiene PASS. Nur der Leak-Suite-CLI-Step (Python-
  Referenzpfad) war rot: `LECK 'Anna-Lena_Fuchs' Rest: 373 Lese:
  ['Baverbung/nna-Lena_Fuchs.pdf']` - reines ONNX-Leselimit, s. u.
- **Windows-CI auf `553625b`:** vom Windows-Sibling-Job verifiziert und
  vom Orchestrator bestaetigt - **beide CI-Jobs gruen** (C++17 Build,
  S16/S18 Leak-Gate, ClearType & Outbound Block Gate). PR #10 war damit
  merge-faehig, bevor die eigenen Bench-Ergaenzungen aufgesetzt wurden.
- **Root-Cause-Fixes des Siblings (`553625b`):** fuzzy Praefix-Erkennung
  (`ghp_` mit 1 Substitution, `sk-` exakt) in `key_rescue.{cpp,py}`;
  Fail-safe im `pii_classifier`: mehr Trenner-Balken im Bild als
  Unterstriche im Text + name-shaped Teil -> ganzes Wort schwaerzen.
  Genau das fixt den Windows-CLI-Rot (`Baverbung/` - ein Unterstrich
  geht verloren, zwei Balken bleiben im Bild).
- **Gate-Doktrin in beiden Docstrings verbindlich (`e8e6b6f`,
  `bdfd281`):** LECK braucht einen lesbaren Traeger (ein Re-Read-Token
  ueber der Box, dessen Norm zu einer Norm des Items passt); Pixelreste
  allein machen keine Leck-Aussage -> `UNLESBAR` (nie sauber, Szene
  `UNVOLLSTAENDIG`). Jeder Nicht-ENTFERNT-Befund traegt seine Diagnostik
  (`gelesen`/`anker`, bei LECK `rest_lesbar`) - ein Gate-Urteil erklaert
  sich selbst. Beweis-Tests in `tests/test_app_capture_leak_suite.py`.
- **Linux-ONNX-CLI auf `d7f711d`, kombiniert mit `553625b`:** **null
  LECKs, Exit 0** ueber alle Szenen. S16 PASS entfernt=3; S18
  entfernt=3, fehlalarme=0 - die beiden Datei-Namen-Items sind
  UNLESBAR mit Garble-Beweis (`Bewerbung_/nnb[ynR_Fuchs.pdf`,
  `kJndenliste_/nja_Schroedeccsv`); C6 PASS. Der Sibling-Fail-safe
  greift damit auch auf Linux mit echtem ONNX-Garble.
- **Lokale Gates auf `d7f711d`:** pytest 388 passed / 33 skipped (volle
  Suite; 27 passed in den beiden geänderten Dateien), ruff clean,
  mypy clean (29 Dateien), `check_public_hygiene.py` PASS (0 findings,
  Working Tree + volle History).
- **Native Selbsttest:** `RunKeyRescueSelfTest()` mit g++ kompiliert und
  ausgefuehrt (rc=0) - C++/Python-Paritaet empirisch; MSVC-Build im
  windows-latest-CI (gruen).
- **ONNX-Garble ist nichtdeterministisch** (ueber drei Laeufe: `(`- fuer
  `O` im Key-Body, `Baverbung/nna-Lena_Fuchs.pdf`,
  `Bewerbung_/nnb[ynR_Fuchs.pdf`) - deshalb traegt die Doktrin die
  Garble-Vielfalt, statt einen einzelnen Garble zu pinnen.

## Ehrliche Grenzen und offene Punkte

1. **Diakritika-Haelfte** (z. B. `Kenan Yilmaz` in `S17`): bekanntes
   Referenz-Erkennungslimit (`UNVOLLSTAENDIG`, Exit 0) - unveraendert.
2. **Datei-Groessen-Warnungen** (Code-Guard >300 Zeilen): benannte
   spaetere Anlaesse - `apps_leak.py` (Szene-Erzeugung splitten),
   `app_capture_detector_axis.py`, `app_capture_leak_suite.py`,
   `app_capture_native_benchmark.py`, `pii_classifier.py`. Kein
   unfokussiertes Refactoring in dieser Welle.
3. **Kein Dependents-Update, kein Version-Bump:** die Version-Kette
   (`APP_VERSION`, PE-Ressourcen) bleibt beim Release-Workflow des
   Owners.
4. **ONNX-Frontend bleibt der schwache Leser** gegenueber GDI-Render:
   die Referenzpfad-Gates melden das ehrlich als `UNVOLLSTAENDIG`/Exit 0;
   die entscheidende Messung ist die ausgelieferte Engine im
   windows-latest-CI (gruenein).
