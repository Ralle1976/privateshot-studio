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

## 6. Windows-Nachmessung (Wave 7b)

Der Linux-Lauf von Wave 7 liess `S21` gruen. Auf Windows (`Ralle1976`, echte
Segoe UI 18 px) fiel dieselbe Szene durch - und der Fehler lag **nicht** in der
Regel, sondern im Lesen.

### 6.1 Die Ursache: ein zerrissenes "w"

`benchmarks/app_capture_leak_suite.py` auf Windows:

```
[FAIL] S21_Zugangsdialog.png: entfernt=1 leck=2 zweifel=0 unlesbar=0 regionen=1 fehlalarme=0
    LECK 'geheim123'
    LECK 'xK9#mQ2'
```

Der Split-Arbiter (`src/pipeline/glyph_repair.py`) zerreisst ein als Ganzes
gelesenes `w`: der Schnitt landet auf dem mittleren Zinken statt in einem Tal,
die Haelften lesen `~` und `v`. Aus `Passwort:` wird `Pass~vort:`, aus
`Kennwort:` `Kenn~vort:`, aus `password=` `pass~vord=` - die Beschriftung ist
weg, die Regel findet ihren Wert nicht mehr, und das Geheimnis bleibt lesbar.

**Gemessen, nicht vermutet** (Windows, echte Szene `S21`, die vier
verschiedenen Kandidaten-Muster ueber alle Lese-Durchgaenge):

| Ganz | Haelften | Schnitt? |
|---|---|---|
| `'w'@0.999812` | `'~'@0.999546 'v'@0.999799` | unterdrueckt |
| `'w'@0.999880` | `'~'@0.999886 'v'@0.999900` | unterdrueckt |
| `'w'@0.999798` | `'~'@0.999756 'v'@0.999921` | unterdrueckt |
| `'w'@0.999941` | keine (kein Tal, kein Teil) | unterdrueckt |

### 6.2 Der Fix und eine verworfene Alternative

Der Fix ist eine Zeile: ein Ganzes, das als `w` gelesen wird, wird nie
zerrissen. Ein `w` hat kein inneres Tal, das zwei Glyphen trennt - jeder Schnitt
darin ist geometrisch falsch.

**Verworfen wurde eine Gewissheits-Schwelle** auf der Konfidenz des Ganzen
(`>= 0.999`). Sie ist auf den ersten Blick plausibel ("oben sind die
Unterschiede Float-Rauschen"), hat aber einen echten Fehler erzeugt:

| Szene | Ganz | Haelften | mit Schwelle | ohne |
|---|---|---|---|---|
| `P19_EU_Diacritics_Roster` | `'W'@0.999447` | `'V'@1.0000 'e'@1.0000` | `Wrtrieb` | **`Vertrieb`** |

Das verklebte `Ve` von "Vertrieb" liest sich als Ganzes `W` mit 0.999447 - knapp
ueber der Schwelle, mitten in den echten Daten. Die Schwelle hat dort einen
richtigen Schnitt blockiert.

**Was das Veto tatsaechlich tut** (gemessen, nicht behauptet - jede
Arbiter-Kandidaten-Zeile beider Korpora wurde mit und ohne Veto ausgewertet):

| Szene | Kandidaten `w` | davon ohne Veto gespalten | Wirkung |
|---|---|---|---|
| `S16` | 2 | 0 | keine |
| `S17` | 0 | 0 | keine |
| `S18` | 12 | 0 | keine |
| `S19` | 6 | 0 | keine |
| `S20` | 8 | 0 | keine |
| `S21` | 28 | **18** | die Risse, die den Leak erzeugten |
| `C6` | 0 (kein Arbiter-Aufruf) | 0 | keine |

Das Veto feuert also auf 56 Kandidaten, **aendert den Ausgang aber nur bei 18 -
und alle 18 liegen in `S21`**. Die 28 Kandidaten in `S16`-`S20` waeren auch ohne
Veto nicht gespalten worden (die Haelften gewinnen den Konfidenzvergleich dort
nicht); das Veto ist dort ein No-Op. Die 18 sind Ereignisse, keine
verschiedenen Glyphen: `S21` wird pro Lauf mehrfach gelesen (Vorlauf, Burn-Re-Read,
Detektor-Achse), dieselben Risse erscheinen also in mehreren Durchgaengen.

Bestaetigt wird das durch den vollen A/B-Vergleich der Suite-Ausgaben: mit und
ohne Veto unterscheidet sich **ausschliesslich** die `S21`-Zeile, `S16`-`S20` und
`C6` sind bytegleich. Der 30-Szenen-Torture-Korpus (`leak_check_suite.py`) ist
mit und ohne Veto ebenfalls bytegleich.

### 6.3 Die Paritaets-Aussage ist jetzt belegt statt behauptet

Der Modul-Docstring behauptete, die native Engine repariere verklebte Paare
"mit ihrer Wide-Gap-Regel". Das war falsch und ist korrigiert: Die native Engine
liest Text mit `Windows.Media.Ocr`
(`src/native/privateshot_inference.cpp:8218-8491`); der Glyphen-Klassifikator
dort ist ausschliesslich die Fail-Closed-Rueckfallebene fuer unlesbare Tinte
(`:8744`) und klassifiziert **ganze** Runs (`Find1DRuns` bei `:9187`, je Run ein
`ExtractGlyphFeature` bei `:9212`) - es gibt dort keinen Split.
`auto_promote_wide_gap` ist ein Knowledge-Pack-Flag und hat mit Glyphen nichts zu
tun.

Damit gilt die Paritaetsrichtung der Welle auch hier: vor dem Fix las die
Referenz **weniger** als das Produkt (`Pass~vort:` statt `Passwort:`), nach dem
Fix liest sie, was das Produkt liest.

### 6.4 Die ausgelieferte Engine auf Windows gemessen

Sauberer Neuaufbau ohne alte Objektdateien (`build/*.obj`, `*.lib`, `*.res`
geloescht, dann `python build_native.py`): alle nativen Selbsttests `PASS`, PE-IAT
ohne Netzwerk-DLLs.

| Messung | Ergebnis |
|---|---|
| `app_capture_native_benchmark.py` (7 Szenen) | **PASS** - jedes erwartete Item entfernt, kein Fehlalarm |
| `S21_Zugangsdialog.png` nativ | `regionen=3`, `tokens=22`, `ocr=268 ms` |
| `C6_Kreditrechner.png` nativ | `regionen=0`, `tokens=54`, `fehlalarme=0` |
| `leak_check_suite.py` (30 Torture-Szenen) | **PASS** - `ink left 0` in allen 31 Szenen |
| Brauchbare Zweit-OCR-Kontrollen | **18 von 31** (Linux: 22 von 31) |

Die 13 Szenen ohne Kontrolle sind `void`, nicht sauber: der Zweitleser kannte die
Namen schon im Originalbild nicht. Die Pixel-Zerstoerung ist davon unabhaengig
und gilt fuer alle 31.

### 6.5 Gates auf Windows

| Gate | Ergebnis |
|---|---|
| `ruff check .` | PASS |
| `python -m mypy src` | PASS (35 Dateien) |
| `scripts/check_public_hygiene.py` | PASS (0 Funde, Arbeitsbaum + Historie) |
| `python -m pytest -q` | **467 passed, 34 skipped** |
| `second_ocr_coverage_suite.py` | PASS (49 Zeichen bei 900/1200/1920 px) |
| `app_capture_leak_suite.py` | `S21` **PASS** (`entfernt=3 leck=0`), `C6` `regionen=0` |
| `Quality-Guardian --public` | **PASS (0 Hinweise)** |

Zur letzten Zeile, ehrlich: Im Worktree meldet der Guardian `BLOCK` mit zwei
Funden in `.git`. Das ist ein Scanner-Fehler, kein Repository-Fund:
`walkRepoTextFiles` ueberspringt `.git` nur, wenn es ein **Verzeichnis** ist
(`SKIP_DIRS`); im Worktree ist es eine **Datei**, die den absoluten Pfad des
Worktree-Verzeichnisses im Hauptklon enthaelt, und dieser Zeiger wird
mitgescannt (`abs-windows-path`, `abs-unix-path`).

Nachgeprueft statt vermutet: ein echter Klon desselben Branches mit exakt
denselben Arbeitsbaum-Aenderungen (`.git` als Verzeichnis) meldet
`PASS (0 Hinweise)`. Die Korrektur gehoert in
`antigravity-fleet/hub/quality-guardian.cjs`, nicht in dieses Repository.

## 7. Konsolidierung (dritte Etappe dieser Welle)

Die drei Commits nach der Windows-Nachmessung haben drei der fuenf Restluecken
aus der ersten Fassung dieses Abschnitts geschlossen; dieser Stand ist auf dem
Konsolidierungsknoten (Linux) verifiziert:

| Restluecke (erste Fassung) | Stand jetzt | Nachweis |
|---|---|---|
| Klebe-Schnitt fuer die Referenz (+ `klebte_ziffern` 1+1) | **geschlossen** | `src/pipeline/label_glue.py` spiegelt `label_glue.cpp` byte-getreu; `klebte_ziffern` folgt `SplitGluedDigitRun` (ein Buchstabe, eine Ziffer), `_ist_kartenblock` folgt `IsCardShape`; die Paritaets-Suite parst Tabelle und Selbsttests live aus den C++-Quellen (`tests/test_label_glue_parity.py`) |
| Release-Gate kennt das Leak-Gate nicht | **geschlossen** | `check_leak_gate()` in `scripts/release_checks.py` faehrt `benchmarks/leak_check_suite.py` gegen `build/PrivateShot.exe` (`tests/test_release_readiness.py`) |
| `build_bench.py --bench-only` linkt veraltete Objekte | **geschlossen** | stale-Behandlung fuer jedes Objekt + `resources.res`, Link-Zeile aus `ENGINE_MODULES` (`tests/test_build_bench_stale.py`) |
| Das zerrissene "w" (6.1-6.2) | **geschlossen** | das Veto in `src/pipeline/glyph_repair.py`, Windows-Messung in 6.2 |
| Knowledge-Pack-Loader der Referenz | **geschlossen** | `src/pipeline/knowledge_pack.py` spiegelt Parser, Zero-PII-Gate und Clamp, `pack_rules.py` die Merge-Stelle und beide Verbraucher; 51 Tests (`tests/test_knowledge_pack_loader.py`) |
| Unabhaengiges Zweitmodell | **offen** - siehe 8.1 | - |

**Verifizierung der Konsolidierung (Linux-Knoten, 2026-12-07):**

| Tor | Ergebnis |
|---|---|
| `python -m pytest -q` | **559 passed, 54 skipped** (Skips = Windows-Messungen) |
| `ruff check .` | PASS |
| `python -m mypy src` | PASS (38 Dateien) |
| `scripts/check_public_hygiene.py --history` | PASS, 0 Funde (Arbeitsbaum + Historie) |
| `scripts/release_readiness.py --skip-slow` | 7 PASS; 1 FAIL ist umgebungsbedingt (`Showcase matches the binary`: kein `build/PrivateShot.exe` auf Linux); 3 SKIP dito; 1 WARN ist die dokumentierte `v3.0.0`-Offenlegungspflicht |
| `benchmarks/second_ocr_coverage_suite.py` | PASS - 47 Zeichen, identisch bei 900/1200/1920 px, Name am rechten Rand gelesen |

**Release-Notes vervollstaendigt:** die `[Unreleased]`-Sektion des
`CHANGELOG.md` endete vor den fuenf letzten Commits dieser Welle. Die vier
fehlenden Eintraege (Release-Gate, `--bench-only`, Klebe-Schnitt-Spiegel,
"w"-Veto) sind nachgetragen, und die "ehrliche Grenze" des Label-Wert-Eintrags
("die Referenz hat keinen solchen Schnitt") ist korrigiert - sie stimmt seit
dem Klebe-Spiegel nicht mehr. Korrigierte Behauptungen statt nur neuer Texte. Dieselbe Richtung im
selben Atemzug: die "dokumentierte Divergenz" (die Referenz laedt kein
Knowledge-Pack) ist geschlossen - der `[Unreleased]`-Eintrag zum
Pack-Loader in `CHANGELOG.md` belegt sie mit 51 Tests.

## 8. Was Wave 8 aufnehmen muss

1. **Ein unabhaengiges Zweitmodell fuer das Leak-Gate.** Der zweite Leser teilt
   die Glyphen-Gewichte mit der ONNX-Rueckfallebene der Engine; ein
   systematischer Lesefehler bleibt fuer beide unsichtbar. Die ehrlichen
   Optionen, mit Massnahmen:
   - *Windows-Primarleser ist bereits unabhaengig:* auf dem Windows-Knoten
     liest die Engine mit `Windows.Media.Ocr`, der zweite Leser mit dem
     ONNX-Front-End - unterschiedliche Gewichte, echte Unabhaengigkeit. Die
     Luecke besteht nur in der Rueckfall-Konstellation (Engine-Fallback vs.
     zweiter Leser, beide `ocr_patch_recognizer.onnx`). Wave 8 sollte das
     **benennen und messen**, bevor es Gewichte beschafft: ein Lauf, der
     denselben Szene-Stamm einmal mit Fallback-Lesung gegen den Zweitleser
     faehrt, quantifiziert die geteilte Blindstelle.
   - *Ein zweites Lesemodell mit anderen Gewichten existiert im Repo nicht.*
     `LiquidAI/d1-2B-ONNX` ist lizenzbeschraenkt (LFM Open License, nicht
     gebuendelt) und der DistilBERT-NER (`system1_multilingual_ner`) liest
     Text, kein Bild - er kann die Lesung nicht unabhaengig wiederholen. Beide
     sind keine Abkuerzung; wer sie trotzdem zieht, muss das formal als
     eigene Entscheidung dokumentieren.
2. **`v3.1.0` Release-Tag und Assets nach Owner-Go (`waiting_go`).** Alles
   andere ist vorbereitet: Release-Notes im `CHANGELOG.md` vollstaendig
   (einschliesslich der Pflicht-Offenlegung zum unsicheren `v3.0.0`-Tag),
   `release_readiness.py` gruen bis auf die Windows-Binary-Tore (Showcase,
   Native Gates, Leak Gate, PE offline), die auf dem Freigabe-Knoten mit
   `build/PrivateShot.exe` zu fahren sind.
3. **Windows-Nachmessung der Klebe-Szene:** `S21`-Klebeformen
   (`Passwort.geheim123`) nativ und ueber die Referenz gegeneinander messen,
   damit der neue Klebe-Spiegel denselben Windows-Beleg hat wie der
   Label-Wert-Spiegel (6.4).
4. **Quality-Guardian-Scanner-Bug (operativ, nicht dieses Repo):** im
   Worktree meldet der Guardian zwei Funde *in* `.git`, weil
   `walkRepoTextFiles` `.git` nur als Verzeichnis ueberspringt; als Datei
   (Worktree-Zeiger) wird der Pfad mitgescannt. Korrektur gehoert nach
   `antigravity-fleet/hub/quality-guardian.cjs` - ein echter Klon desselben
   Stands meldet PASS (6.5).
