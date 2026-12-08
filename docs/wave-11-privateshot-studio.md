# Wave 11 Handover — privateshot-studio

Wave 11 (Fleet-Etappen `job-mxeb6ke0-5c0a6a` Plan+Implementierung,
`job-mxed4ceo-f6688b` Verifikation+Visual-Proof, `job-mxee5ff0-d368bb`
PR-Readiness+Handover) hatte drei verbindliche Punkte: (1) die Detektor-Achse
deterministisch machen, (2) die Lauf-Abhaengigkeit des `Stage1LayoutOCREngine`
klären (Wave-9-Punkt 4, in Wave 10 offengeblieben) und (3)
`benchmarks/app_capture_leak_suite.py` unter die 300-Zeilen-Grenze der
File-Size-Governance bringen. Alle drei sind umgesetzt; die Welle liefert
kein neues Produkt-Feature, sondern die Messbarkeit, die Einzel-Szenen-Zahlen
der Detektor-Achse erst zitierbar macht. Die PR-Readiness-Etappe hat den
letzten offenen Governance-Rest dieser Welle geschlossen
(`app_capture_detector_axis.py` unter 300 Zeilen) und den Stand voll
nachverifiziert (Abschnitt 5).

## 1. Ausgangslage und Auswahl

| Wave-10-Punkt | Status in Wave 11 |
|---|---|
| Detektor-Achse ordnungs-abhaengig (S18: 2 Regionen allein vs. 5 in der Sequenz; 39 vs. 40 Tokens) | **geschlossen** — fester Start by construction + Receipt pro Lauf |
| Lauf-Abhaengigkeit des Frontends | **geschlossen** — `intra_op_threads=1` an allen drei Gate-Modellen |
| `app_capture_leak_suite.py` 405 Zeilen | **geschlossen** — Suite 5 Module, keine Datei ueber 300 |
| `app_capture_detector_axis.py` 305 Zeilen (Warn ueber 300, von der Verify-Etappe bewusst vertagt) | **geschlossen** — `pruefe_kontrolle` in `app_capture_kontrolle.py` ausgezogen |
| Windows-/CI-Nachweis (ClearType + Engine-Binary) | offen, unveraendert (wie Wave 10) |
| v3.1.0 Release-Tag | `waiting_go` (Owner-Schritt, unveraendert) |

## 2. Der feste Start: single-threaded Inferenz an allen drei Modellen

Single-threaded ONNX-Inferenz hat keine parallele Reduktions-Reihenfolge, also
kann eine Lesung nicht von der Position im Lauf abhaengen — der Wave-10-Vektor
ist damit by construction eliminiert, nicht nur beobachtet:

| Modell | Stelle |
|---|---|
| `Stage1LayoutOCREngine` | Suite-Hauptlauf und `shared_blindspot_suite.py` laden mit `intra_op_threads=1` |
| `GLiNERLayoutPIIClassifier` | `app_capture_detector_axis.classifier_fuer` baut mit `intra_op_threads=1` |
| `MbertNerReader` | `mbert_pass.MbertPass.leser()` laedt mit `intra_op_threads=1` |

Der Pin ist auf diesem Knoten **verhaltens- und kostenneutral gemessen**:
1-Thread- und 8-Thread-Lesungen sind token-identisch (siehe Abschnitt 5), und
die Suite-Laeufe zeigen exakt die Baseline-Paritaet.

**Ehrlicher Hinweis:** der Wave-10-Befund (Linux-Knoten: 39 vs. 40 Tokens,
S18 mit 2 vs. 5 Regionen) reproduziert auf diesem Knoten **nicht** — die
Signaturen sind hier identisch. Das aendert nichts an der Diagnose: die
parallele Inferenz-Planung ist der plausible Mechanismus, und der Pin baut ihn
by construction ab. Das Receipt (Abschnitt 3) ist deshalb der zweite Bein:
es beweist Determinismus pro Lauf, statt auf der Diagnose zu bestehen. Läuft
ein Knoten, auf dem der Pin nicht neutral ist, fällt das Receipt laut auf
Exit 2 — nie auf eine falsche Zahl.

## 3. Das Receipt: die Lesung belegt sich selbst pro Lauf

Der feste Start ist eine Konstruktion, kein Beweis. Deshalb liefert die
Detektor-Achse jetzt ein Receipt und die Suite prueft es gegen die Schreib-Achse:

- `render_sha` — SHA-256 der gerenderten Bytes (die Achse rendert jede Szene
  selbst neu; der Hash beweist, dass beide Achsen ueber dieselben Bytes
  geurteilt haben).
- `lesung_signatur` — Text plus Kasten `(text, x, y, w, h)` je Token der
  Vorbild-Lesung.

Weicht ein Feld zwischen den Achsen ab, ist die Lesung nicht deterministisch:
die Suite druckt `[MESSFEHLER]` und verlaesst sich mit **Exit 2**, ohne
Szenen-Zahlen zu zitieren. Ein **fehlender** Beleg (ein Achsen-Bericht ohne
`render_sha`/`lesung_signatur`) ist selbst ein Messfehler — die Suite zitiert
niemals eine Zahl, die sie nicht gegengeprueft hat. Exit-Codes damit
vollstaendig dokumentiert: 0 = bestanden/unvollstaendig, 1 = Leck oder
Fehlalarm, 2 = Umgebungs-/Messfehler.

Die Signatur umfasst Text, Kasten **und Zeilen-ID je Token** — Pass II
(`mbert_pass.py`) urteilt pro Zeile, also ist die Zeilengruppierung Teil der
belegten Lesung. Die Receipt-Helper leben in
`benchmarks/app_capture_determinismus.py` (`datei_sha256`, `lesung_signatur`)
und importieren `OCRToken` direkt aus `src.pipeline.ocr_engine` — kein eigener
Token-Dialekt.

## 4. Der Suite-Split

`app_capture_leak_suite.py` (405 Zeilen) ist in vier Module aufgeteilt;
Verhalten und Ausgabe sind unveraendert (Baseline-Paritaet, Abschnitt 5):

| Modul | Inhalt | Zeilen |
|---|---|---|
| `app_capture_leak_suite.py` | Orchestrierung, `SZENEN`, `KONTROLLE`, `main()`, Receipt-Vergleich | 219 |
| `app_capture_schreib_achse.py` | `lesen`, `lesbare_worte`, `pruefe_szene`, `brenn_regionen` | 216 |
| `app_capture_detector_axis.py` | Detektor-Achse: `classifier_fuer`, `detektor_achse` | 280 |
| `app_capture_kontrolle.py` | Kontrollszene: `pruefe_kontrolle` (False-Alarm-Messung) | 49 |
| `app_capture_bericht.py` | `schreib_zeile`, `drucke_schreib_zusammenfassung`, `drucke_detektor_befund`, `drucke_kontrolle` | 91 |
| `app_capture_determinismus.py` | `datei_sha256`, `lesung_signatur` | 44 |

Import-Anpassungen an den abhaengigen Stellen:

- `shared_blindspot_suite.py`: `lesen` kommt jetzt aus der Schreib-Achse,
  `MIN_WORT`/`norm` weiter aus `app_capture_gatentechnik`, `SZENEN`/`KONTROLLE`
  weiter aus der Suite.
- `tests/test_app_capture_leak_suite.py`: patcht `lesen`/`pruefe_szene`/
  `brenn_regionen` in `sys.modules["app_capture_schreib_achse"]`.
- `tests/test_leak_gate_exit_code.py`: alle Stub-Patches bleiben auf
  Suite-Level (`pruefe_szene`, `detektor_achse`, `pruefe_kontrolle` und die
  Modell-Klassen), weil `main()` dort zugreift — die Kontrollszene kommt jetzt
  aus `app_capture_kontrolle.py`, die Suite importiert sie dorther, die
  Suite-Level-Patches greifen unverändert.
- PR-Readiness-Etappe: `pruefe_kontrolle` ist in `app_capture_kontrolle.py`
  ausgezogen; `app_capture_detector_axis.py` steht jetzt bei 280 Zeilen,
  die neue Datei bei 49.

**Governance-Stand:** `app_capture_gatentechnik.py` ist durch den Split auf
270 Zeilen gefallen. `app_capture_detector_axis.py` ist mit dem
Kontrollszene-Auszug auf 280 Zeilen gefallen — keine Gate-Datei mehr ueber
300. `tests/test_app_capture_leak_suite.py` ist mit 396 Zeilen
Bestand, nicht von dieser Welle.

## 5. Verifiziert

- **Volle Suite: 732 gruen, 1 uebersprungen** (inklusive der nativen Tests,
  die ohne `bench_eval`-Binary springen); `ruff` sauber ueber alle geaenderten
  Dateien; `mypy` sauber ueber 7 Quell-Module. (Verify-Etappe)
- **Nachverifiziert auf der PR-Readiness-Etappe** (Stand `fleet/job-mxee5ff0-d368bb`
  inkl. Kontrollszene-Auszug): volle Suite **730 gruen, 3 uebersprungen** (die
  zwei zusaetzlichen Skipps gegenueber der Verify-Etappe betreffen die
  rapidocr-Spalte, die auf diesem Knoten nicht installiert ist); `ruff check .`
  sauber, `mypy` sauber; `scripts/check_public_hygiene.py
  --working-tree-only` PASS mit 0 Findings. Der E2E-Suite-Lauf endet Exit 0
  mit exakter Baseline-Paritaet und keinem `[MESSFEHLER]` — das Receipt
  (render_sha + lesung_signatur) ist auf beiden Achsen uebernommen.
- **Neue Tests:** `tests/test_ocr_determinism.py` pinnt (a) dieselbe Signatur
  bei zweimal Lesen derselben Bytes, (b) 1-Thread == 8-Thread auf diesem Knoten,
  (c) byte-identische Renderings ueber Ausgabeverzeichnisse (parametrisiert
  ueber alle sechs Szenen). `tests/test_leak_gate_exit_code.py` pinnt Exit 2
  auf Lesungs-Abweichung, Exit 2 auf Render-Abweichung, Exit 2 auf
  **fehlendem** Beleg (ein Achsen-Bericht ohne `render_sha`/`lesung_signatur`
  ist Messfehler, kein Stilluebergehen) und Exit 0 auf identischem Receipt.
- **Baseline-A/B:** Suite-Lauf mit dem Pin endet Exit 0 mit exakt den
  Baseline-Zahlen (S16 3 Regionen PASS; S17 5 entfernt/4; S18 8 entfernt/6;
  S19 11 entfernt/8; S20 5 entfernt/3; S21 3 PASS; C6 0 Regionen, 0
  Fehlalarme; 4 UNVOLLSTAENDIG), kein `[MESSFEHLER]`, Write-Zeilen und
  Pass-II-Funde woertlich identisch.
- **Zero-Leak:** `scripts/check_public_hygiene.py` auf dem Arbeitsbaum PASS
  (0 Findings), zusaetzlich manueller Diff-Scan auf Secrets, absolute Pfade,
  private IPs und KI-Artefakte — sauber. Der Branch wird ohne Merge nach
  `main` geliefert; v3.1.0 bleibt `waiting_go`.

## 6. Offene Punkte fuer die naechste Welle

- Windows-/CI-Nachweis: der Pin und das Receipt gelten dort pro Lauf; der
  CI-Schritt `python benchmarks/app_capture_leak_suite.py` faehrt das Receipt
  automatisch mit. Ein Lauf mit ClearType und Engine-Binary ueberprueft, dass
  auch dort kein `[MESSFEHLER]` faellt. (CI auf `windows-latest` beobachten —
  die Merge-Entscheidung fuer diesen PR gehoert dem Owner.)
- **Binary-Frische auf Dev-Knoten (neu, in der PR-Readiness-Etappe gemessen):**
  die Tests springen nur, wenn `build/bench/bench_eval.exe` **fehlt** — nicht,
  wenn er **stale** ist. Auf diesem Knoten war der Binary vom 06.12. gegen
  Native-Quellen vom 08.12. alt: 14 Tests (`test_native_label_value`,
  `test_native_label_split`, `test_native_card_glue`, `test_native_fixes`,
  `test_bench_jobs`) failten, bis `benchmarks/build_bench.py` neu gebaut hat —
  danach alle 14 gruen. Der Builder hat die Stale-Logik selbst
  (`test_build_bench_stale.py` haelt sie fest), aber der Testfluss erzwingt
  den Rebuild nicht. Wave-12-Kandidat: ein Frische-Guard (conftest-Check oder
  CI-Schritt, der Binary-Mtime gegen Native-Quellen prueft bzw. den Builder
  vor der Suite aufruft).
- Der dokumentierte leseseitige Befund (geteilte Blindstelle 3/34 mit
  Engine-Binary) ist unveraendert offen.
- `v3.1.0` Release-Tag + Release-Notes (inkl. v3.0.0-Offenlegung) bleiben
  `waiting_go` auf den Owner-Termin.
