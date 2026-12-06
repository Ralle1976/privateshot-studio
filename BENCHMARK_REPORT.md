# PrivateShot — Benchmark- & Validierungsbericht (`v1.9.4`)

Dieser Bericht dokumentiert die automatisierten Testläufe der nativen C++17-Engine (`PrivateShot.exe`) sowie den ursprünglichen Architekturvergleich für Zielsysteme der Klasse **8-Core-CPU, 16 GB RAM, ohne dedizierte GPU (`CPUExecutionProvider`)**.

> **Gültigkeit der Zahlen:** Alle Trefferquoten stammen von **synthetisch gerenderten Testbildern** (PIL, Windows-Systemschriften, vom Projekt selbst erzeugte Layouts und Namenslisten). Sie sind Regressionstests der Engine gegen ihre eigene Spezifikation und **keine Aussage über die Trefferquote auf echten Screenshots, Scans oder Dokumenten**. In den Ground-Truth-Daten gilt ein isolierter Vorname als korrekt *nicht* geschwärzt; sein Übersehen zählt dort nicht als Fehler. Für den Datei-Pfad (PDF, Scan, Foto, E-Mail) gibt es nur Funktionstests (`--test-file-guard`), keinen Benchmark mit Trefferquoten. Die einzige Messung mit echtem Texterkennungs-Ausgangsmaterial ist der Testkorpus (erste Zeile der Tabelle); auch er ist selbst gerendert.

---

## 1. Funktionstests der Engine

Alle Tests laufen gegen die kompilierte `PrivateShot.exe` bzw. `privateshot_inference.lib` mit gerenderten Bildern (`Windows.Media.Ocr` + Regelwerk + kontrastives `DistilBERT NER INT8` + Layout-Netz; optional nativ eingebundenes `LiquidAI/d1-2B-ONNX`):

| Test-Suite | Umfang | Ergebnis (synthetisch) | Messmethode und Einschränkung |
| :--- | :--- | :--- | :--- |
| **Testkorpus mit erfundenen Daten** (`benchmarks/testkorpus_eval.py`) | 41 Seiten: 14 Programmfenster, gerenderte PDF- und Mail-Seiten, ein Foto eines Briefes, ein stark komprimiertes JPEG, Dateien ohne Personendaten als Negativkontrolle; 415 erwartete Funde in 773 Vorkommen | **726 / 773 Vorkommen rot (94 %), 0 Fehlalarme** (vor den Erkennungsänderungen 614 / 782, 79 %, 22 Fehlalarme) | Mit Texterkennung, ohne Lernspeicher und ohne Tiefenscan. Jedes Vorkommen einzeln geprüft; ein Fund zählt nur, wenn alle seine Vorkommen rot sind. Alle Daten sind erfunden und selbst gerendert; die Webseite und die `.msg`-Datei fehlen. |
| **30-Muster Präsentations-Härtetest** (`benchmarks/presentation_30_torture_suite.py`) | 30 gerenderte UI-Muster, 6 Schriftarten (`10 px`–`26 px`), `JPEG-70`-Kompression, `125 %`-Bilinear-Unschärfe, blaue Auswahlzeilen, `[+]`/`[-]`-Bäume, Excel-Zellgitter, Dark-Mode-IDEs, Popups, Fenstertitel & 4 reine Fehlalarm-Fallen | **93 / 93 Namenszeilen**, **0** Fehlalarme | Treffer = Wortmittelpunkt in der erkannten Box. Kein Lecktest mit einer zweiten OCR-Engine. |
| **50er-Sammelrahmen-, Versatz- & Nativer LFM-3-Test** (`benchmarks/dev_50_entries_validation.py`) | Isolierter `--dev-diag`-Test auf rein synthetischen PNGs: ein Sammelrahmen über 50 gestapelte Zeilen, `(+7,+4)`-Crop-Shift, nativer `d1-2B-ONNX`-Multi-Kandidaten-Scan (7 Kandidaten) | **50 / 50 & 50 / 50** (Namen & Codes, exakt + Shift) / **4 / 4** (LFM-3) | Ein Layout, ein Namensvorrat. |
| **Multi-Domain-Suite** (`benchmarks/deep_generalization_suite.py`) | 13 Szenen in 11 Layouts (eine Szene in drei Schriftgrößen): ERP Split-Pane, TreeView-Crop, Teams-Chat, Outlook, CRM-Kanban, Dienstplan, SAP, HR-Formulare, Stacktrace, Distraktor-Dashboard | **62 / 62**, **0** Fehlalarme | Alle vom Projekt selbst gerendert. |
| **Held-Out** (`benchmarks/heldout_eval.py`) | 4 weitere gerenderte Layouts (Tabelle, Formular, E-Mail-Fließtext, reine Firmen-/Städte-Liste) | **17 / 17**, **0** Fehlalarme | 17 Namenszeilen: Die 95-%-Untergrenze liegt auch bei 17/17 nur bei etwa 97 %. |
| **Sicherheits- & CLI-Selbsttests** (`tests/test_privateshot_suite.py`, `--self-test`, `--test-file-guard`, `--test-diag-pipe`) | PE-Importtabelle, RAM-Nullung, Datei-Wächter (Kopie, Ersetzen, Änderungsprüfung, Seitenlimit, Löschen), Diagnose-Pipe | Funktionsnachweise | Prüfen Verhalten, keine Trefferquote. Die pytest-Klassifikationstests laufen gegen die Python-Referenz in `src/pipeline/`, nicht gegen die C++-Engine. |

Frühere Versionen dieses Berichts nannten einen „Zweit-OCR-Lecktest mit 0 Lecks". Er lief mit **derselben** Windows-OCR wie die Erkennung, zählte nur ganze Wörter als Treffer, und die schwarzen Boxen wurden von PIL gemalt, nicht vom Speicherpfad der App. Er ist deshalb hier nicht mehr als Beleg aufgeführt.

**Neu (dieser Branch) — erweiterter Korpus + Cross-Platform-Leak-Gate (`benchmarks/app_capture_leak_suite.py`):** Der Testkorpus wurde um sechs gerenderte Programmfenster erweitert: dunkles IDE-Terminal mit Build-Log, Banking-Webportal, Cloud-Freigabe-Dialog, Messenger mit Zitat-Block, Dokument-Ansicht mit Kommentar-Spalte (`S16`–`S20`) sowie der Kreditrechner `C6` als Fehlalarm-Kontrolle ohne Personendaten — allesamt 100 % erfundene Daten. Die Suite rendert die fünf Personendaten-Szenen auf jedem System (Windows: GDI/ClearType wie zuvor; sonst: metrisch ähnliche Open-TrueType-Schriften), liest sie vor der Schwärzung **je erwartetem Item** mit dem Python-ONNX-Frontend (**per-Item-Positivkontrolle**: liest sie nichts, zählt die Szene als `VOID`, nicht als sauber; liest sie ein Item nicht, bleibt es mit lautem `OHNE GATE-ANSPRUCH`-Vermerk außerhalb des Gate-Anspruchs und die Szene zählt als `PARTIAL`), schwärzt über den echten Python-Companion-Schreibpfad (`RedactionPipeline.commit_and_save_redacted_png`, Blackout-Burn plus verifizierte RAM-Nullung) und verlangt auf der geschriebenen Datei doppelten Nachweis: jede gebrannte Box uniform schwarz (Pixel-Zerstörung) und das Zweit-OCR-Rücklesen findet kein zuvor lesbares Wort wieder. Stand auf dem Linux-Fallback-Rendering: 5/5 Szenen `PARTIAL` — 17/29 Items vom Frontend lesbar, jedes gelesene Item gebrannt (0 lesbare Reste, 0 Pixel-Gate-Fehler); ein Mutationstest ohne Schwärzung fällt wie gefordert auf `FAIL` durch. Die volle Abdeckungsaussage (alle Items gelesen und gebrannt) erhebt der Windows-GDI-Lauf mit demselben Gate. Die Kennzahlen der Tabelle oben (726/773) beziehen sich auf den Korpusstand **vor** dieser Erweiterung und werden beim nächsten Windows-Lauf mit der nativen Engine neu erhoben.

## 2. Architektur-Vergleich (Modellauswahl auf 8-Core-CPU, Stand des ursprünglichen Vergleichs)

| Modell / Architektur | Modus | Gewichte | Mittlere Latenz | Peak RAM | F1 (Datensatz `dataset_50`) | Einzel-Vorname-FPR ↓ |
| :--- | :--- | ---: | ---: | ---: | ---: | ---: |
| **Zweistufig: OCR + Layout-Graph + kontrastives DistilBERT INT8 + Layout-Netz [produktiv in `PrivateShot.exe`]** | Messung eines früheren Engine-Stands; kein gültiger Wert für die ausgelieferte Engine (siehe unten) | 0,139 GB | ~0,13–0,87 s | ~340 MB | **nicht belegt** | — |
| **Optionaler Zusatz-Pass: `LiquidAI/d1-2B-ONNX` (`q8`/`q4`, In-Process C++17 ORT CPU)** | CPU-Messung des Entwicklers | 1,94 GB (Dateigröße im Modellordner) | Laden 10–13 s je Programmstart, je Frage 5–32 s | nicht gemessen | — (Zweitschicht) | — |
| Reine Texterkennung + isolierte Keyword-/Wörterbuchsuche | Gemessen | 0,560 GB | 2,085 s | 1145 MB | 0,685 | 90,9 % |
| Autoregressive Standalone-VLMs (`0,8B`–`2,0B`, Freitext-JSON) | Architektur-Abschätzung, keine Messung | 0,89–1,80 GB | 3,25–5,08 s | 2180–2940 MB | 0,799–0,903 | 10,9–25,4 % |

**Zur früheren Angabe „F1 1,000" für die produktive Engine:** Sie stammte aus `benchmarks/benchmark_results.json` und ist nicht belastbar. Die betreffende Zeile wurde in der Python-Pipeline mit fehlerfreien Ground-Truth-Tokens aus dem Datensatz gemessen, also ohne Texterkennung (`run_benchmarks.py`, `precomputed_tokens=toks`), und mit Modellnamen beschriftet („PaddleOCR-VL 1.6", „GLiNER2.5-base 194M"), die so nicht ausgeliefert werden. Die Zeile darunter („Shipped in PrivateShot.exe") weist Recall 0,455 und F1 0,60 aus, ebenfalls ein älterer Engine-Stand. Der Vergleichs-Benchmark selbst ist derzeit nicht lauffähig: `run_benchmarks.py` importiert `FIRST_NAMES`/`LAST_NAMES` aus `src/pipeline/pii_classifier.py`, wo sie nicht definiert sind, und `benchmarks/dataset_50/` liegt nicht im Repo. **Für die ausgelieferte Engine gibt es auf diesem Datensatz deshalb keine gültige Kennzahl.**

### Zentrale Erkenntnisse

1. **Deterministische Pixel-Koordinaten statt VLM-Koordinatendrift:** Alle Boxränder stammen aus den Zeichenboxen der Texterkennung. Ob damit jede Schriftgröße, jede Neigung und jede Fremdschrift vollständig abgedeckt ist, wurde nur an den 30 gerenderten Mustern geprüft.
2. **Standard-Reaktion unter 1 s + optionale multimodale Reserve:** Die eingebettete Primärschicht arbeitet verzögerungsfrei im RAM. Der native `LFM3 d1-2B-ONNX`-Tiefenscan startet bei installiertem Modell **standardmäßig automatisch**, wenn der Schnellscan Zweifelsfälle offen lässt (abschaltbar unter „Ansicht & Mehr").

## 3. Was für eine Aussage über die Praxis fehlt

- Ein Korpus aus echten Screenshots und Dokumenten mit fiktiven Daten, beschriftet mit Typ und Box. Der Testkorpus ist selbst gerendert; seine Fehler sind deshalb überwiegend Lücken der Regeln, nicht der Texterkennung auf echten Bildern.
- Recall und Precision je Datentyp gibt es im Testkorpus; es fehlen Kennzahlen pro Seite, Konfidenzintervalle und der Anteil gelber Prüfkästen als eigene Größe.
- Ein Lecktest mit einer zweiten OCR-Engine auf den vom Programm tatsächlich geschriebenen Dateien.
- Ein eigener Benchmark für den Datei-Pfad mit echtem Ausgangsmaterial (PDF in 150/200/300 dpi, Scan, Foto, E-Mail). Im Testkorpus sind nur gerenderte PDF- und Mail-Seiten, ein Foto und ein JPEG enthalten.
- Klein geschriebene Namen im Chat werden erst nach dem Lernen erkannt (gemessen 0 von 8 vorher, 8 von 8 nach dem Lernen auf einem zweiten Bild).
