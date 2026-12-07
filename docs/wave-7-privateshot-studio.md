# Wave 7 Handover - privateshot-studio

Wave 7 hatte zwei Auftritte: "ONNX-Front-End-Erkennung fuer 1920px-/klebende
Szenen verbessern" und "Python-Referenz-Paritaet nachziehen". Der erste war
eine Fehlmessung, der zweite eine echte Luecke. Beide sind gemessen, nicht
behauptet.

## 1. Der Auftrag "1920 px" war eine Fehlmessung

Die Restluecke aus Wave 6 (`docs/wave-6-privateshot-studio.md`, "Restluecken
fuer Wave 7", Punkt 1) lautete: das ONNX-Front-End liest auf den 1920-px-Szenen
praktisch nichts; darum hat das Leak-Gate `1/31` brauchbare Zweit-OCR-Kontrollen
und 30 `void`. Die Ursache war nicht gemessen, und die Vermutung der
Wellen-Doku ("Front-End auf grossen Szenen messen") zielte auf die
Aufloesung.

**Gemessen wurde die Ursache: sie ist ein Aufruf, keine Aufloesung.**

`benchmarks/second_ocr.py` rief das Front-End so:

```python
return [t.text for t in self.engine.run_on_buffer(buffer, 8)]
```

Der zweite Parameter ist `max_chars` (`src/pipeline/ocr_engine.py:195`,
Default `4500`). Er begrenzt die Glyphen **des ganzen Bildes**, nicht die eines
Wortes. Mit `8` las das Front-End die ersten acht Zeichen der Szene - die linke
obere Ecke - und nichts sonst.

| | Budget | Tokens je Szene | Gelesene Namen |
|---|---|---|---|
| 30 Torture-Szenen + Kontrolle | `8` | 1-8 | **0 von 31** |
| 30 Torture-Szenen + Kontrolle | `4500` | 9-155 | **22 von 31** (Linux, Ersatzschriften) |

Die `1/31` der ausgelieferten Windows-Messung sind ebenfalls vorhergesagt: nur
ein einziges Namenswort aller 31 Szenen passt in die ersten acht Glyphen
("Max", drei Zeichen, im Kontrollbild). Die im Repository gespeicherten
Windows-Tokenlisten bestaetigen es unabhaengig: jede von ihnen summiert sich auf
**genau acht** Glyphen (`P01` -> `['l-','`-d','l/','-']`).

**Die Aufloesung ist nicht die Ursache.** Dieselbe Szene, derselbe Text,
drei Breiten:

| Breite | Gelesene Zeichen | Gelesener Text |
|---|---|---|
| 900 px | 47 | `MaximilianvonBergmannPetraNowak"bmaszWiiniewski` |
| 1200 px | 47 | identisch |
| 1920 px | 47 | identisch |

Der Name am rechten Rand eines 1920-px-Bildes wird gelesen. Die
Wellen-6-Hypothese ist widerlegt; sie ist im Wave-6-Dokument als Korrektur
vermerkt.

**Was der Fix ist:** `benchmarks/second_ocr.py` ruft das Front-End ohne den
Aufrufparameter, also mit dem Budget der ausgelieferten Engine. Die
ausgelieferte Engine selbst war nie betroffen - ihre ONNX-Rueckfallebene
arbeitet mit denselben `4500` (`src/native/privateshot_inference.cpp:9096`).
Der Fehler lag im Mess-Harness.

**Was daraus ein Gate macht:** `benchmarks/second_ocr_coverage_suite.py` liest
dieselbe Szene in drei Breiten und verlangt zwei Dinge: der Text muss
breitenunabhaengig gleich gelesen werden, und der Name am rechten Rand muss
gelesen werden. `tests/test_second_ocr_coverage.py` fährt die Suite bei jedem
Push. Ein per-image Budget kann nicht zurueckkehren, ohne dass das Gate rot
wird.

### Was das Gate *nicht* behauptet

Die Zahl der brauchbaren Kontrollen je Szene ist eine Eigenschaft des
*Lesens*, nicht des Produkts: sie haengt an der Token-Segmentierung des
Front-Ends und ist je Plattform zu messen. Sie wird je Lauf berichtet und
**nicht** als Schwelle behauptet - ein Zaehlwert, der an der Segmentierung
haengt, kann sinken, ohne dass ein Leck entstanden ist. Zwei weitere Grenzen
sind gemessen und benannt:

- Die Detektor-Achse (`benchmarks/app_capture_detector_axis.py`) war vom Cap
  **nie** betroffen - sie nutzte das Default-Budget von Anfang an. Ihr
  `UNVOLLSTAENDIG` fuer `S17`-`S20` kommt aus dem Erkennungslimit des
  Front-Ends (es liest Namen in Fragmenten), nicht aus dem Budget. Der Fix
  macht diese Szene **nicht** gruen.
- Das zweite Front-End teilt die Glyphen-Gewichte mit dem Erkennungs-Front-End.
  Ein unabhaengiges Zweitmodell fehlt weiterhin - der Fix macht den Test
  schaerfer, nicht unabhaengig.

## 2. Die Referenz kannte die Regel "Geheimwert hinter Beschriftung" nicht

Die ausgelieferte Engine schwaerzt einen Wert ohne eigene Struktur, wenn eine
Beschriftung davor ein Geheimnis benennt (`Passwort: Sommer24`,
`password=xK9#mQ2`), und stellt einen Anmeldenamen hinter seinem Label zur
Pruefung (`src/native/label_value.cpp`). Die Python-Referenz kannte weder die
Regel noch ihre Wortlisten.

**Gemessen (Linux, ONNX-Front-End, echter Klassifikator):** vorher **0
Regionen** auf einer Geheimnis-Szene, nachher 3 Geheimnisse `REDACT` und die
Interface-Zeilen unberuehrt.

Der Spiegel:

| Teil | native | Referenz |
|---|---|---|
| Regel | `src/native/label_value.cpp` (197-268) | `src/pipeline/label_value.py` |
| Geheimnis-Beschriftungen (44) | `label_value.cpp:72-83` | `src/pipeline/label_vocabulary.py` (generiert) |
| Anmelde-Beschriftungen (13) | `label_value.cpp:85-91` | dito |
| Interface-Woerter (~250) | `label_value.cpp:97-157` | dito |
| Anbindung | `privateshot_inference.cpp:7925` | `src/pipeline/pii_classifier.py` (`_label_value_regions`) |

Die Wortlisten sind **generiert**, nicht abgetippt (`scripts/gen_label_vocabulary.py`,
Drift-Waechter in `tests/test_label_value_parity.py`) - dasselbe Muster wie
`scripts/gen_ui_vocabulary.py` fuer die Namensvokabulare.

**Der Paritaetsnachweis ist der Selbsttest der nativen Engine.** Die Testdatei
`tests/test_label_value_parity.py` benutzt dieselbe Token-Tabelle und
verlangt dieselbe Erwartung: Geheimnisse
`{1, 3, 7, 9, 12, 24, 29, 33, 34, 36, 40, 41, 44}`, Anmeldenamen `{24, 44}`.
Die Referenz findet genau dieselben Werte in denselben Zeilen.

**Ehrliche Grenze:** der Spiegel gilt fuer die **getrennten** Schreibweisen. Die
native Engine schneidet zuerst ein verklebtes gedrucktes Wort auseinander
(`Passwort.geheim123`, `src/native/label_glue.cpp`); die Referenz hat keinen
solchen Schnitt und behauptet diese Form deshalb nicht. Der Spiegel behauptet
damit eine **Teilmenge** des Produkts - nie mehr. Das ist die Richtung, in der
eine Divergenz unkritisch ist: die Gates unterschaetzen die Produktstaerke,
sie uebertreiben sie nicht.

## 3. Die Klasse hat jetzt einen Korpus-Beleg

`S21_Zugangsdialog.png` (neu, in beiden Achsen des Korpus-Gates und in der
Gate der ausgelieferten Engine registriert):

- drei Geheimnisse hinter ihrer Beschriftung (`Passwort:`, `Kennwort:`,
  `password=`),
- drei Interface-Zeilen, die lesbar bleiben muessen (`Passwort: vergessen?`,
  `Passwort: eingeben`, `Passwort: 6-stellig`).

**Gemessen (Linux, ONNX-Front-End):** Schreibachse `PASS` (erwartet 3,
lesbar_vor 3, Regionen 3), Detektor-Achse `PASS` (entfernt 3, Leck 0, Fehlalarm
0, unlesbar 0). Die Kontrollszene `C6` bleibt bei **0 Regionen**.

Der Wert steht **direkt hinter** seiner Beschriftung: das ist die Form, die die
Regel abdeckt (eine Konfigurationsdatei und eine Ausgabe setzen sie
nebeneinander, ein Formularfeld nicht). Ein Wert 240 px weiter rechts wird
von der Regel nicht beansprucht - so ist sie in der nativen Engine gebaut.

## 4. Nebenbefund: die 30 Muster waren eine Windows-Messung

`benchmarks/torture/scene.py`nahm die Windows-Schriften ohne Ersatz. Jeder
andere Rechner starb mit `OSError: cannot open resource`, und drei Gate-Tests
fielen mit demselben Fehler um. Jetzt steht dort derselbe Font-Ersatz wie im
Korpus (`benchmarks/testkorpus/gdi.py`). Zwei der drei Tests sind
Windows-Messungen - sie pruefen eine *Lesung*, die nur mit den Windows-Schriften
gelingt - und ueberspringen ausserhalb von Windows mit dieser Begruendung.

**Suite auf diesem Knoten: 443 passed / 54 skipped.**

## 5. Reflexion (vier Linsen)

**Experten-Linse.** Der Fix selbst ist eine Zeile; die Arbeit lag in der
Messung. Die Paritaet wurde ueber den Weg gespiegelt, den das Repository
bereits fuer die Namensvokabulare geht (generieren, nicht abtippen), statt
ueber eine Handkopie. Der native Selbsttest ist als Vertrag benutzt, damit
"Paritaet" eine pruefbare Aussage ist und nicht eine Absicht.

**Blind-Spot-Scan.**

| Kategorie | Status | Hinweis |
|---|---|---|
| Error paths | ✅ | Das Gate laeuft auf Linux wie auf Windows; die Rueckfall-Datei ist der Default des Aufrufers. |
| Testing | ✅ | Zwei Tests (Cap-Regression, Paritaet), ein stehendes Gate, eine Korpus-Szene. |
| Security | ⚠️ | Die neue Regel schwaerzt **mehr**; die Fehlerrichtung ist "Interface-Wort schwarz" - genau das, was die Interface-Liste und die drei Fallen in `S21` verhindern. |
| Performance | ⚠️ | Das Budget waechst von 8 auf 4500 Glyphen: die 30 Szenen brauchen 6,5 s statt 0,2 s (gemessen, Linux). Nur die Gates betroffen, nicht das Produkt. |
| Dependencies | ✅ | Keine neue Abhaengigkeit. |
| State / Concurrency / Operational | ✅ | Keine Migration, kein Zustand, kein Nebenläufer. |

**3D-Blick.** *Nah:* die neuen Module sind je eine Sache (Wortlisten, Regel,
Generator, Probe). *Mittel:* die Referenz richtet sich nach der nativen Quelle
und zieht die Wortlisten aus ihr - eine Richtung, keine Zirkularitaet.
*Fern:* der Release-Gate kennt das Leak-Gate weiterhin nicht
(`scripts/release_checks.py`); das ist eine offene Kante fuer den Owner, keine
Welle.

**Advocatus Diaboli.** Drei Failure-Modes, alle mit Massnahme:

1. *Ein per-image Budget kehrt zurueck.* Massnahme: die Probe liest den
   rechten Rand - genau dort, wo ein Cap zuerst schneidet.
2. *Die gespiegelte Regel produziert Fehlalarme* (jede Formularzeile wird
   schwarz). Massnahme: die Interface-Liste ist mitgespiegelt, und `S21`
   stellt drei Fallen daneben, die lesbar bleiben muessen.
3. *Die Szene beweist auf Linux etwas anderes als auf Windows.* Massnahme:
   Die Szene ist so gebaut, dass ihre **Beschriftungen** mit den
   Ersatzschriften lesbar sind (gemessen: `Passwort:`, `Kennwort:`,
   `password=` bei 18 px fett lesbar, `Authorization:` nicht); der Windows-Lauf
   ist eine zusaetzliche Messung, keine Voraussetzung fuer die lokale.

## 6. Was Wave 8 aufnehmen muss

1. **Die Zahl der brauchbaren Zweit-OCR-Kontrollen auf dem Windows-Knoten neu
   messen.** Die Linux-Messung (22 von 31) gilt fuer die Ersatzschriften.
   `benchmarks/leak_check_suite.py` druckt die Zahl je Lauf; sie ist eine
   Diagnose, keine Schwelle.
2. **Ein unabhaengiges Zweitmodell.** Der zweite Leser teilt die Glyphen-Gewichte
   mit dem ersten; ein systematischer Ausfall bleibt fuer beide unsichtbar.
3. **Der Klebe-Schnitt fuer die Referenz** (`src/native/label_glue.cpp`): die
   verklebten Formen (`Passwort.geheim123`, `Kartennummer:5555 ...`) behauptet
   die Referenz weiterhin nicht. Der Karten-Spiegel weicht ausserdem ab
   (`pii_patterns.klebte_ziffern` verlangt drei Buchstaben und vier Ziffern, die
   native Engine einen Buchstaben und eine Ziffer).
4. **Der Release-Gate kennt das Leak-Gate nicht** (`scripts/release_checks.py`):
   die Zusicherung "jeder als REDACT markierte Name ist in der geschriebenen
   Datei nicht mehr lesbar" ist eine Zeile in einer Checkliste, kein
   automatischer Check.
5. **`build_bench.py --bench-only` linkt veraltete Objektdateien** (Restluecke
   aus Wave 6, Punkt 5): jeder native Messlauf dieser Welle waere auf einem so
   gebauten Knoten wertlos. Auf diesem Knoten gibt es kein `cl.exe`, die
   Messung ist hier also nicht erfolgt.
