# Wave 8 Handover - privateshot-studio

Wave 8 (Fleet-Auftrag job-mxdol90k-ee57c8) hatte einen Auftrag: eine echte
Endnutzer-Kernfunktion ueber alle Schichten umsetzen. Gewaehlt wurde die
dringendste offene Luecke aus `docs/wave-7-privateshot-studio.md`, Kapitel 8:
das Leak-Gate bekommt ein unabhaengiges Zweitmodell - und die geteilte
Blindstelle der beiden OCR-Lesungen wird gemessen, statt sie weiter zu
behaupten. Beides ist gelaufen, gemessen, nicht behauptet.

## 1. Die formale Entscheidung: der NER liest nicht, er entscheidet

Wave 7, Kapitel 8, verlangt fuer jeden Einsatz des DistilBERT-NER eine formale
Dokumentation, weil er "Text, kein Bild" liest und die Lesung nicht unabhaengig
wiederholen kann. Genau so ist er hier eingesetzt - **nicht** als zweiter
Leser, sondern als zweites Modell auf der Entscheidungsstufe:

- Das Bild lesen weiterhin zwei Frontends: die Engine (`Windows.Media.Ocr`
  auf Windows, ONNX-Rueckfallebene sonst) und der Zweitleser
  (`benchmarks/second_ocr.py`, dasselbe ONNX-Frontend).
- `src/pipeline/mbert_ner.py` spiegelt den nativen Inferenz-Vertrag
  (`WordPieceEncodeWord`, Zeilen-Rows, id2label) byte-getreu aus
  `privateshot_inference.cpp`; `benchmarks/mbert_pass.py` ist der
  Gate-Adapter (Pass II).
- Pass II kann die Gates nur schaerfen, nie eine Szene zertifizieren: ein
  Wort ist ein Leak nur bei Person-Tag **und** Fuzzy-Treffer gegen einen
  vor dem Burn lesbaren Namen; jeder andere Person-Tag ist `funde`
  (Beleg, nie Verdict).
- Die Lesungs-Unabhaengigkeit bleibt die separate Frage und ist separat
  gemessen (Kapitel 2). Der NER entschuldigt keine geteilte Blindstelle -
  wo beide Leser nichts sehen, sieht auch Pass II nichts.

## 2. Die geteilte Blindstelle, gemessen (Wave 7, Kapitel 8.1)

`benchmarks/shared_blindspot_suite.py` faehrt dieselben Szene-Staemme einmal
durch die Fallback-Lesung und - wo das Binary vorhanden ist - durch die
native `--dev-diag`-Lesung und vergleicht Item fuer Item mit den
Gate-Match-Regeln (kein zweiter Matching-Dialekt). Messung auf diesem
Windows-Knoten (`build/PrivateShot.exe`, frische Heuristik je Lauf):

| Szene | erwartet | Fallback liest | Native liest | geteilt unlesbar |
|---|---|---|---|---|
| S16-S21 + C6 | 34 Items | 22 | 27 | **3** |

Die 3 Items der geteilten Blindstelle:

1. **S16 `ghp_N52O...`** - das farbige API-Token; beide Frontends lesen
   mindestens den Praefix nicht vollstaendig (die Key-Rescue-Regel holt das
   Wort strukturell, siehe Wave 6/7-Doku).
2. **S18 `Anna-Lena_Fuchs`** und **S18 `Anja_Schroeder`** - Namen in
   Dateinamen der Freigabeliste; beide Frontends lesen sie nicht.

S18 ist zugleich die WinRT-Dividende: die native Lesung deckt 8 von 10 Items,
die Fallback-Lesung 4 - vier Items liest nur der Windows-Primaerleser. Die
Kontrolle C6 bleibt sauber (0 Items unlesbar, 0 Regionen); ihre Garble-Woerter
(`Rdchuld`, `Lau&eit`) sind person-aehnlich fuer den NER (0.894, 0.769) und
bleiben als Funde sichtbar - das ist die Kalibrierung der Fuzzy-Bedingung.

**Konsequenz fuer das Gate-Design:** die 3 geteilten Items sind fuer JEDE
OCR-Verifikation unsichtbar; nur die Pixel-Gate-Familie (Ink-Zerstoerung,
Anker-Regionen) beweist dort noch etwas. Das Zahl ist eine Eigenschaft der
Lesungen, nicht des Produkts, und wird pro Lauf reportiert.

## 3. Pass II: Zwei Bedingungen statt einer Schwelle

Die Kalibrierung (`MbertPass`-Docstring, gemessen auf beiden Korpora) zeigt:
es gibt keine Schwelle, die Namen von verhunzten Woertern trennt.

| Wort | per | Bedeutung |
|---|---|---|
| echte Namen (`Maximilian`, `Zimmermann`, ...) | 0.996-1.000 | Ground Truth, beide Korpora |
| `Birte` (S19, Einzelinstanz) | 0.317 | derselbe Name, anderer Kontext |
| `Rdchuld`, `Lau&eit` (C6-Fallen) | 0.894, 0.769 | verhunzte Interface-Woerter |
| `Sparplan` (S17) | 0.558-0.616 | Produktname |

Darum entscheidet Pass II zweistufig: Leak nur bei `per >= 0.5` **und**
Fuzzy-Treffer (Praefix/Suffix/Enthaltensein mit Laengen-Begrenzung) gegen die
vor dem Burn lesbaren Namen. Ohne die zweite Bedingung haette C6 FAILt.

## 4. Der erste echte Fall: S18 schneidet jetzt durch

Der echte `app_capture_leak_suite`-Lauf auf diesem Knoten liefert den
Wertnachweis des Features - **Pass II findet einen Export-Leak, den Exact-Match
und Pixel-Gate unsichtbar liessen** (die Zahlen dieses Kapitels sind
Lauf-Messungen des Knotens, keine Produktkonstanten - ein anderer Renderer
liest dieselbe Szene anders; siehe Kapitel 7):

- Die Fallback-Lesung liest den Namen `Tomasz Wisniewski` in S18 nur als
  Garble-Fragment `Toma=` (x=76, y=255) - vor dem Burn, und sie liest das
  Item nie als Ganzes, also bleibt es "OHNE GATE-ANSPRUCH".
- Der Burn brennt genau die Item-Formen (inkl. seiner Mail-Form). Das
  Fragment `Toma=` liegt ausserhalb jeder Region und bleibt im Export.
- Nach dem Burn: `Toma=` per=0.972, Fuzzy-Treffer gegen die gebrannte
  Mail-Form `tomaszwisniewskibei...` -> **PASS-II-LEAK**, S18-Status FAIL.
- Vor Wave 8 war derselbe Lauf PARTIAL; der Exact-Match kann ein Fragment
  prinzipiell nicht sehen, das Pixel-Gate misst nur Regionen, die der
  Detektor beansprucht hat.

Das ist ein echter Befund ueber das Export-Bild (person-lesbares Namensfragment
bleibt), nicht ein Suite-Fehler. Der Detektor-Fix (Fragmente eines Item-Worts
dem Item zuschlagen) ist ein Wave-9-Kandidat. Die Torture-Suite
(`leak_check_suite.py`) bleibt PASS: Pixel-Gate 0 Ink, Zweit-OCR 0 Leaks,
Pass II nur Funde (u. a. `Gesperrt`, `Haribo`, `Goldbiren`, `Kmatinin`,
`Markus`/`Julia`/`Lukas` aus der Isolated-FirstNames-SafeRule) - Belege, keine
Verdicts, genau wie entworfen.

## 5. Reflexion (4 Linsen, vor der Umsetzung abgeschlossen)

- **Experte:** Der nativer Inferenz-Vertrag wird gespiegelt statt neu erfunden;
  die Paritaets-Tests lesen die C++-Quelle selbst (Labels, Token-IDs,
  UNK-Regel). Simpler Weg gefunden: kein neues Modell beschafft, das im Repo
  eingebettete genutzt.
- **Blind-Spot-Scan:** Ohne-Gewichte-Fall (einfache `verfuegbar: False`-Degradation,
  nie ein stiller Ausstieg), Row-Budget-Woerter sind "nicht klassifiziert",
  nie "kein Name" (Score 0.0), Byte-gegen-Zeichen-Falle beim 100-Byte-Limit
  gefunden und gespiegelt (`len(piece.encode("utf-8")) > 100`).
- **3D:** Nah - Suite-Integration mit eigener Tabellenspalte/FAIL-Bedingung.
  Mittel - eine Gate-Entscheidung (Zwei-Bedingungen) statt Schwellen-Tuning.
  Fern - die geteilte Blindstelle ist jetzt eine Zahl, nicht eine Behauptung;
  die Abhaengigkeit von einer Modellbeschaffung entfaellt.
- **Advocatus Diaboli:** "Der NER zertifiziert doch jetzt" - nein: er kann nur
  FAILs erzeugen, sein `funde`-Pfad ist Bericht. "False-Positives killen die
  Suite" - die C6-Kalibrierung widerlegt das (Garbles bis per 0.894 bleiben
  Funde). "Wo beide Leser blind sind hilft das nicht" - richtig, und genau
  deshalb ist Kapitel 2 eine Messung und keine Behauptung.

## 6. Offene Punkte fuer Wave 9

1. **S18-Fragment-Leak (aus Kapitel 4):** der Detektor schlaegt ein
   Garble-Fragment (`Toma=`) nicht dem Item zu, das es traegt. Referenz und
   Engine muessen dieselbe Entscheidungs-Basis bekommen. **Klassifikation aus
   der Gegen-Abnahme: `architectural_ripple`** - siehe Kapitel 8.
2. **File-Size-Governance:** `leak_check_suite.py` (305) und
   `app_capture_leak_suite.py` (314) sind ueber der 300-Zeilen-Warn. Beim
   naechsten Anlass: Pixel-Gate bzw. Detektor-Achse in eigene Module ziehen.
3. **Native gegen Python Row-Kontext (dokumentierte Differenz):** die native
   NER-Inferenz baut Rows aus tabellen-artigen Zellen (`;`-separiert, typed
   noise uebersprungen), der Python-Spiegel aus OCR-Zeilen. Das ist der
   dokumentierte Kontext-Unterschied (`privateshot_inference.cpp`-Kommentar
   bei `ComputeDistilBertScores`), kein Bug; die Klassifikation einzelner
   Woerter ist davon unberuehrt. **Die Formulierung "byte-paritaet" in
   ROADMAP/CHANGELOG war zu weit gefasst und ist auf den Inferenz-Vertrag
   praezisiert** (Labels, Token-Ids, WordPiece-Regeln) - der Zeilen-Kontext
   ist die dokumentierte Differenz.
4. **v3.1.0 Release-Tag bleibt `waiting_go`** (Owner-Schritt, unverändert).

## 7. Gegen-Abnahme dieser Welle (Abnahme, Cross-Audit, Visual-Proof)

Die Abnahme lief bewusst **nicht** als Eigenabnahme: zwei Modelle aus
anderen Familien haben den Wave-8-Stand gegengelesen (SubQ `savant-1.4` fuer
die Regelauslegung, Antigravity/Google fuer den Code-Audit), und jedes
Finding wurde gegen den Code geprueft, bevor es als Befund weiterlief.

**Befunde und Einordnung:**

| # | Befund | Einordnung | Status |
|---|---|---|---|
| 1 | `app_capture_leak_suite.py` druckt `[FAIL]`, beendet aber mit Exit 0 - der Fehlerzaehler speiste sich nur aus der Detektor-Achse. CI wurde gruen ueber einem lesbaren Namen. | `local_patch` (kritisch) | behoben |
| 2 | `shared_blindspot_suite.py` nannte die Fallback-Blindstelle die "geteilte Blindstelle" und behauptete eine Native-Lesung, die ohne Engine-Binary nie stattgefunden hatte. | `local_patch` | behoben |
| 3 | Pass II versprach die "Ueberlebens-Variante mit anders gelesenen Glyphen" - die Fuzzy-Regel kannte nur Praefix/Suffix/Teilzeichenfolge, ein vertauschtes Glyph blieb unsichtbar. | `local_patch` | behoben |
| 4 | Der Freigabe-Gate meldete PASS, wenn Pass II gar nicht gelaufen war. | `local_patch` | behoben |
| 5 | Der Python-Vocab-Spiegel nahm bei doppelten Tokens die **letzte** Id, der native `emplace` die **erste**. | `local_patch` (latent) | behoben |
| 6 | Der Detektor besitzt ein Garble-Fragment (`Toma=`) nicht dem Item zu, das es traegt. | **`architectural_ripple`** | Kapitel 8 |
| 7 | Die Zahlen 3/34, `Toma=` per 0.972 und "S18-FAIL" sind Lauf-Messungen eines Knotens, keine Produktkonstanten. | `local_patch` (Doku) | behoben |

**Visual-Proof / Kaeufer-Veto:** die Korpus-Szenen wurden gerendert und
angesichtet (`benchmarks/app_capture_visual_proof.py`, `build/visual_proof/`).
Die S18-Nachher-Aufnahme zeigt die **Referenz**-Engine, nicht das Produkt -
sie schwaerzt dort, was der Linux-ONNX-Frontend ueberhaupt liest. Die
Mailadressen, die darin lesbar bleiben, sind **kein Regel-Fehler**: native
(`^[A-Za-z0-9._%+\-']+@...`) und Referenz (`[\w.!#$%&'’*+/=?^\`{|}~\-]{1,64}@...`)
lassen den Bindestrich im Local-Part zu, `anna-lena.fuchs@...` ist also
regelkonform. Der Renderer dieses Knotens liefert die Mailadressen
unlesbar - das ist eine Lesegrenze, keine Regelgrenze, und genau die Art von
Zahl, die pro Lauf berichtet und nicht als Schranke behauptet wird.

## 8. Kapitel 6.1 als `architectural_ripple` mit Blast-Radius

Die Fragment-Zurechnung ist nicht lokal nachruestbar, weil der Anker in der
Referenz und in der Engine **anders herkunft** ist:

- Die Referenz kennt die Regionen des Klassifikators (`pii_classifier`) und
  kann ein bereits beanspruchtes Token als Anker nehmen.
- Die native Engine fuegt ihre Regionen erst **am Ende** von
  `ClassifyTokensInternal` zusammen (`regions.push_back` an vier Stellen,
  alle hinter dem Regel-Abschnitt). An der Stelle der Person-Regeln (5a/5b)
  ist die Mailadresse bzw. der Dateiname deshalb **noch kein Anker** - dort
  steht nur das Merkmal (`tf[9] = is_mail`), die Beanspruchung selbst wird
  spaeter entschieden. Eine Regel 5c an der jetzigen Stelle haette im
  gemessenen Fall **keinen Anker**.

**Die entscheidende Messung (Windows-Knoten, ClearType/GDI):** das Korpus-Gate
meldet `S18 [FAIL] ... PASS-II-LEAKS: [('Toma=', 'tomaszwisniewskibeispielhandelexample', 0.972)]`
und beendet mit Exit 1 (vor dem Exit-Code-Fix: Exit 0). Der Leak ist damit
real belegt: die ersten vier Buchstaben eines Nachnamens bleiben im Export
lesbar. Auf einem Linux-Knoten (PIL-Stand-in) liest derselbe Frontend die
Namenszeile unlesbar - S18 ist dort `PARTIAL`. Die Szene ist renderer-
abhaengig; beide Werte sind Lauf-Messungen.

**Der Befund betrifft die Referenz, nicht das ausgelieferte Produkt:** die
Engine liest mit `Windows.Media.Ocr` (nicht dem ONNX-Fallback, den die
Referenz benutzt) und schwaerzt den Namen vollstaendig - das ClearType-Gate
ueber die ausgelieferte Binary ist der Produkt-Nachweis. Der ONNX-Fallback-
Pfad der Engine teilt die Luecke der Referenz.

Blast-Radius (SubQ-4M): die Regel braucht eine Anker-Quelle, die es heute in
beiden Engines nicht gibt. Drei moegliche Wege, mit Risiko:

1. **Anker = jede beanspruchte Region** (Referenz-seitig moeglich, native
   erst nach dem Klassifikator-Schritt): haengt an der Reihenfolge der
   Pipeline-Abschnitte und damit an der Architektur, nicht an einer Regel.
2. **Anker = eigene Person-Klassifikation**: deckt die gemessenen Faelle
   nicht - der Anker ist eine Mailadresse bzw. ein Dateiname, keine Person.
3. **Anker = Namens-Lexikon**: `Tomasz` steht in keinem Lexikon, das der
   Anker mitbringt - `tomaten`/`Tomaten` waere ein Fehlalarm.

Zusaetzliche Grenzen, die die Regel selbst betreffen (SubQ): der Kern des
Fragments muss mindestens vier Buchstaben haben, der Anker muss im selben
Druckbereich liegen, ein Fehlalarm schwaerzt Nutzertext, und die Regel darf
den Anker **nicht** in den eigenen Span aufnehmen - sonst verdeckt der
kurz-circuit spaetere Regeln und erzeugt erst recht ein Leck. Deshalb:
`architectural_ripple`, zurueck in die Umsetzungsphase, mit der Referenz
zuerst und der Engine danach (die Engine besitzt die Regeln).

