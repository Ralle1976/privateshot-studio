# Wave 4 Handover - privateshot-studio

Job: `job-mxce1z1i-57ecd3` ([Wave 4: Roadmap-Feature & Umsetzung]) | Branch:
`fleet/job-mxce1z1i-57ecd3` | PR: #9 (merge-faehig; Merge und Tag bleiben
Owner-Schritte gemaess `docs/RELEASE-CHECKLIST.md`)

## Ergebnis: die Datenschutz-Gates sind eine CI-Dauerwache

Der Windows-ClearType-Benchmark der ausgelieferten Engine
(`benchmarks/app_capture_native_benchmark.py`) und das Korpus-Gate ueber
Schreibpfad und Detektor-Achse (`benchmarks/app_capture_leak_suite.py`)
waren Einmal-Messungen auf einem Knoten. Sie laufen jetzt als **harte Gates**
im `windows-latest`-Job der CI auf jedem Push und jedem Pull Request
(`.github/workflows/ci.yml`), direkt hinter der pytest-Suite:

- **ClearType engine gate:** die frisch gebaute `PrivateShot.exe` liest,
  detektiert und brennt die GDI-/ClearType-Render (S16-S20, Kontrollszene
  C6 muss 0 Regionen liefern).
- **Korpus-Gate:** positiver OCR-Kontrolllauf pro Item, Burn ueber den
  echten Python-Schreibpfad (RAM-Nullung verifiziert), Pixel-Zerstoerungs-
  Gate, danach die Detektor-Achse (echter Klassifikator erzeugt die
  Regionen).
- **Failure-Evidence:** ein rotes Gate laedt Szenen-Render und Diag-JSONs
  als Artefakt (14 Tage) hoch - die Diagnose braucht keinen lokalen
  Windows-Knoten. Gruene Laeufe laden nichts hoch.

Die Exit-Semantik bleibt ehrlich: `UNVOLLSTAENDIG` (Items, die die OCR
nicht lesen kann, z. B. der farbige API-Token in S16) bleibt Exit 0; ein
echtes Leck oder ein Fehlalarm macht den Job rot.

## Erste Runner-Laeufe (gemessen, nicht behauptet)

- **Run 47708331806** (vor dem Encoding-Fix): das native Gate ist auf dem
  GitHub-Runner **GRUEN** - S17/S18/S19/S20 PASS mit 5/8/9/4 Regionen
  (deckungsgleich mit den Regionenzahlen des Release-Knotens), C6 PASS
  mit 0 Regionen und 0 Fehlalarmen, S16 UNVOLLSTAENDIG (farbiger
  API-Token, gleiche Ursache wie auf dem Release-Knoten), Laufzeit ~11 s.
  Das ONNX-Korpus-Gate starb danach am Console-Encoding (siehe Fix).
- **Run 47709265769** (nach dem Fix, Commit `72331e0`): **komplett GRUEN**
  (beide Jobs, ~6m43s). Korpus-Gate: 0 Lecks, 0 Pixel-Gate-Fehler,
  RAM-Nullung verifiziert; Detektor-Achse 0 Lecks, 0 Fehlalarme; die vier
  bekannten ONNX-Leselimits (S16 Token, S18 drei Items, S19/S20 je ein
  Item) liegen sauber im dokumentierten UNLESBAR-Toleranzpfad. Der
  native Lauf liest dieselben Diakritika-Namen und entfernt sie - genau
  dafuer existiert dieses Gate neben dem ONNX-Stand-in.

### Verifizierter Portabilitaets-Fix unterwegs: cp1252

Der erste Runner-Lauf starb an `UnicodeEncodeError: 'charmap' codec can't
encode character '\u015b'` - der windows-latest-Runner leitet stdout durch
cp1252, und die Per-Item-Berichte drucken die erfundenen Korpus-Namen mit
Diakritika. Der Absturz kam **nach** den Messungen; das Gate hatte sie
bereits bestanden. Beide Suiten stellen stdout/stderr jetzt beim Start auf
UTF-8 mit Ersatzzeichen um (`stelle_utf8_konsole`), so dass jede Konsole,
die ein Zeichen nicht darstellen kann, degradiert statt das Gate zu
toeten. Beweis: der gleiche Druck unter erzwungenem `PYTHONIOENCODING=
cp1252` laeuft ohne Fehler durch.

## Warum diese Welle (Ledger-Abgleich)

- Roadmap-Ledger, fehlende Kernfunktionen: v3.1.0-Tag = `waiting_go`
  (Owner-Schritt, rote Linie fuer Agenten), **CI-Dauerwache = der
  unblockierte Pflicht-Meilenstein**, Sub-Token-Dateinamen und
  Diakritika-Stabilitaet = spaetere Welle (Auftrags-Scoping).
- Roadmap `Next (v3.1.x)` "Corpus in Windows CI": der offene Teil
  ("running it automatically in the GitHub Actions Windows runner on
  every push") ist damit geliefert.
- Issue #5: der Automatisierungs-Anteil ("Automated check asserts 0
  leaked tokens ... on every push") ist damit verankert.

## EGM & Reflexion (kurz, 4 Linsen)

- **Produktleiter:** die Benchmark-Aussage gegenueber
  ShareX/Greenshot-Datenschutz-Edition ist nur haltbar, wenn sie auf
  jedem Commit neu bewiesen wird - die Wache ist die Invariante.
- **Architekt:** keine neuen Engine-Teile; beide Suiten sind bereits
  selbst-gatend (Exit-Codes gelesen und verifiziert). Gates im
  existierenden windows-Job nach dem Build, Evidence nur bei Rot.
- **Blind-Spots:** Runner-vs-Release-Knoten ClearType-Varianz (Gate-
  Semantik ist maschinenunabhaengig, die PASS/UNVOLLSTAENDIG-Aufteilung
  nicht - heute deckungsgleich, Garantie gibt es keine), OCR-
  Verfuegbarkeit auf Server-Runnern (empirisch GRUEN; die Engine faellt
  auf en-US zurueck, falls kein de-DE-Pack da ist), cp1252 (gefunden und
  gefixt).
- **Advocatus Diaboli:** "CI-Edit ist Meta-Arbeit" - nein, es ist die im
  Ledger explizit gelistete fehlende Kernfunktion; der Beweis ist der
  gruene Runner-Lauf mit Messzahlen, nicht die YAML-Zeilen.

## Gates (ehrlich, auf diesem Branch verifiziert)

- Workflow-YAML validiert; `scripts/check_public_hygiene.py` PASS (Baum
  + volle Historie).
- `ruff check benchmarks/` sauber (beide geaenderten Dateien).
- CI Run 47709265769: Hygiene/Ruff/Mypy GRUEN; Windows-Job GRUEN inkl.
  pytest-Suite, beider Gates, Showcase-Smoke und Firewall-Test.
- Encoding-Guard unter erzwungenem cp1252 funktional bewiesen.

## Grenzen und Hinweise

- **Die Wache haengt bewusst NICHT an der Firewall-Outbound-Block-Regel**
  des letzten Schritts: falls `Windows.Media.Ocr` beim Erststart
  Sprachressourcen anfasst, wuerde das Kopplung ein falsches Rot
  erzeugen. Den Gate-Lauf zusaetzlich unter Block zu messen ist eine
  saubere Folge-Idee, sobald einige grune Laeufe historisch vorliegen.
- **Runner-ClearType ist maschinenabhaengig:** die Regionenzahlen sind
  heute mit dem Release-Knoten identisch; die Wache beweist die Gate-
  Semantik (Glyphen zerstoert, kein Fehlalarm, C6 leer), nicht die
  Byte-Identitaet der Render.
- **File-Size-Governance:** beide Benchmark-Skripte liegen ueber 300
  Zeilen (durch den ~10-Zeilen-Guard leicht gewachsen) - bewusst nicht
  in dieser Welle gesplittet (Verifikationspfad-Vorrang, wie in Wave 3);
  der Split ist der benannte naechste Anlass.
- Unverändert offen (spaetere Wellen laut Scoping): Namen in Dateinamen
  (Sub-Token-Region), farbiger API-Token in S16 (Engine-Limit),
  Diakritika-Stabilitaet des ONNX-Frontends (der native Lauf liest sie).
- Owner-Schritte zum v3.1.0-Tag stehen unverändert in
  `docs/RELEASE-CHECKLIST.md`; diese Welle beruehrt sie nicht.
