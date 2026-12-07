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
   **Nachtrag Job `job-mxcs9uom-9975ab`:** diese Diagnose war falsch - siehe
   den Nachtrag unten. Das Frontend liest den Namen, das Gate war blind.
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

---

## Nachtrag: Job `job-mxcs9uom-9975ab` (Wave 5, PR-Readiness)

Die Diakritika-Haelfte aus dem Abschnitt oben war **kein Erkennungslimit,
sondern ein Fehler im Gate selbst**. Das Frontend las den Namen die ganze
Zeit - es war das Gate, das ihn nie ansah.

### Der Befund (gemessen, nicht behauptet)

Das Korpus-Gate verglich den **gelesenen** Text mit der **Ground Truth**,
ohne die Diakritika zu falten:

- Das ONNX-Frontend liest `Yılmaz` als `Yilmaz` (punktloses i → i).
- Die native Engine `Windows.Media.Ocr` liest es **genauso** (Regionstext
  `Kenan Yilmaz` im nativen Diagnose-Lauf) - die Luecke war in **beiden**
  Gates, nicht nur im Referenzpfad.
- Also passte der Nachname auf keiner Seite. Er wurde nie gesucht, nie
  geschwaerzt, nie geprueft - und das Gate meldete **PASS**.

Der Beweis lag in der **Beweisfdatei** des Gates selbst
(`redacted_S17_Banking_Webportal.png`): im Nachnamen-Feld standen noch
**185 von 450** Pixeln Tinte, der Re-Read lieferte `['Y', '|maz']`.

Der Mutantenbefund: verkuerzt man die Region des Detektors auf den Vornamen
(`Kenan`), meldete das Gate **PASS** - der Nachname blieb im Bild und das
Gate sah es nicht.

### Die Aenderung

- `src/pipeline/text_compare.py` (neu): eine gemeinsame Vergleichsform fuer
  alle drei Korpus-Gates. Jedes lateinische Diakritika auf seinen
  Grundbuchstaben. Bewusst **nicht** die deutsche Transliteration (`ä`→`ae`)
  der Wortlisten - das Gate muss erkennen, was der Erkenner geschrieben hat.
- **Jedes Wort zaehlt einzeln:** ein Item, dessen Nachname das Frontend
  nicht gelesen hat, wird nicht mehr als entfernt zertifiziert, sondern
  `UNLESBAR` (kein Anspruch, Szene `UNVOLLSTAENDIG`, Exit 0).
- **Verschmolzene und zerschnittene Gruppen** tragen das Item, ohne seine
  Woerter zu vermischen: `8765 4321` → `87654321` (verschmolzen) und
  `1111` → vier einzelne `1` (im nativen Lauf zerschnitten) zaehlen; ein
  Token, der ein Wort **mit einem Label** traegt (`Guthabenkar1e55554444`),
  traegt nichts.
- Alle drei Gates (`app_capture_leak_suite`, `app_capture_detector_axis`,
  `app_capture_native_benchmark`) benutzen jetzt **eine** Norm - vorher
  hatten sie drei eigene Kopien, und die Drift war die Ursache.

### Gemessen

| Gate | Ergebnis |
|---|---|
| pytest (volle Suite) | **431 passed / 1 skipped** (vorher 420/1, +12 neue Tests) |
| ruff | sauber |
| mypy | sauber (33 Dateien) |
| `check_public_hygiene.py` | PASS (0 findings, Working Tree + volle History) |
| Referenz-Gate (Linux-ONNX) | **0 Lecks, 0 Fehlalarme, Exit 0**; `S17` `Kenan Yılmaz` = **ENTFERNT** |
| natives ClearType-Gate (ausgelieferte Engine) | **S17-S20 PASS**, `C6` PASS mit 0 Regionen, Exit 0 |
| Mutationsdrill (Region auf den Vornamen verkuerzt) | vorher **PASS** → jetzt **LECK → FAIL** mit `rest_lesbar: ['Y', '|maz']` |

Geaenderte Dateien: `src/pipeline/text_compare.py` (neu),
`benchmarks/app_capture_leak_suite.py`,
`benchmarks/app_capture_detector_axis.py`,
`benchmarks/app_capture_native_benchmark.py`,
`tests/test_gate_diakritika.py` (neu),
`tests/test_app_capture_leak_suite.py` (eine Erwartung, die das alte
Verhalten festschrieb - siehe unten), `CHANGELOG.md`, `ROADMAP.md`.

### Konkrete Restluecken fuer Wave 6

1. **ONNX-Front-End-Erkennung (Kartenlabel):** das ONNX-Frontend verschmilzt
   in `S17` das Label `Guthabenkarte` mit den ersten beiden Zifferngruppen
   der Kartennummer (`Guthabenkar1e55554444`); der Referenzdetektor schwaerzt
   damit nur `3333 1111`. Die native Engine liest die Gruppen getrennt und
   schwaerzt die **ganze** Nummer - die ausgelieferte Engine ist also nicht
   betroffen. Das Gate meldet es jetzt ehrlich (`UNLESBAR`, `Lese: ['3333',
   '1111']`) statt es zu zertifizieren.
2. **Gleiche Luecke in den Schwester-Benchmarks:** `benchmarks/second_ocr.py`
   und `benchmarks/presentation_30_torture_suite.py` haben je eine eigene
   `norm`-Kopie ohne Falte (`KD-802` traegt `Yılmaz, Ayşe`). Diese Welle hat
   sie bewusst nicht angefasst - die Torture-Suite hat eigene Semantik und
   eigene 30 Szenen, eine Umstellung dort kann einen dokumentierten PASS
   aus einem anderen Grund rot machen. **Konkreter Auftrag fuer Wave 6:**
   beide auf `src/pipeline/text_compare.py` umstellen und den Vorher/Nachher-
   Lauf messen.
3. **Datei-Groessen-Warnungen** (benannte Anlaesse aus der vorigen Welle):
   `app_capture_leak_suite.py` (333 Zeilen), `app_capture_detector_axis.py`
   (371), `app_capture_native_benchmark.py` (430), `apps_leak.py` (337),
   `pii_classifier.py` (345). Diese Welle hat sie **vergroessert** (die
   Gate-Logik braucht die Abdeckungsregel), ein unfokussiertes Splitten
   gehoert nicht in den Fix.
4. **Der Merge-Teil der Abdeckungsregel braucht eine eigene Probe:** die
   verschmolzene IBAN-Gruppe (`87654321`) und die zerschnittene Kartennummer
   (`1111` → vier `1`) sind gemessen, aber nur in den Korpus-Szenen - ein
   synthetischer Test, der die Regel ohne OCR absichert, fehlt noch.
5. **Kein Deploy, kein Tag:** die rote Linie gilt unveraendert - kein
   Auto-Prod-Deploy, kein Auto-Public-Publish, kein Push nach `main`. Der
   `v3.1.0`-Tag bleibt ein Owner-Schritt (`docs/RELEASE-CHECKLIST.md`).
