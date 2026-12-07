# Wave 9 Handover — privateshot-studio

Wave 9 (Fleet-Auftrag job-mxdsdodh-faee6b) hatte einen Auftrag: die
`architectural_ripple` aus Wave 8, Kapitel 8, umsetzen — der Detektor besitzt das
Namensfragment neben der Mailadresse, die es traegt. Wave 8 hatte den Leak
gemessen und als Wave-9-Kandidat zurueck in die Umsetzungsphase gegeben; diese
Welle liefert die Regel, in der Engine und in der Referenz.

## 1. Was Wave 8 gemessen hat und was jetzt daraus folgt

Der Befund, woertlich aus dem Wave-8-Dokument (Windows-Knoten, ClearType/GDI):

```
S18 [FAIL] ... PASS-II-LEAKS: [('Toma=', 'tomaszwisniewskibeispielhandelexample', 0.972)]
```

Die Fallback-Lesung las den Namen `Tomasz Wisniewski` als das Fragment `Toma=`
(x=76, y=255) und die Zeile nie als Ganzes. Die Mailadresse derselben Zeile wurde
beansprucht und gebrannt; das Fragment lag ausserhalb jeder Region und blieb im
exportierten Bild lesbar.

Wave 8 hatte drei Anker-Wege mit Risiko benannt. Gewaehlt wurde der erste — und
die Reihenfolge-Frage, an der er zu haengen schien, loest sich auf, sobald die
Regel als **Pass am Ende** laeuft statt als Regel 5c im Klassifikator-Abschnitt:
`ClassifyTokensInternal` fuegt seine Regionen am Ende zusammen, aber ein Pass, der
*nach* dem Klassifikator und den anderen Regeln laeuft, hat `regions` bereits als
Anker-Quelle. Genau das ist die Regel jetzt.

## 2. Die Regel und ihre drei Bedingungen

Ein unbeanspruchtes Wort wird als `FULL_NAME` / `REDACT` beansprucht, wenn:

1. **Es ist beschaedigt.** Es traegt ein Zeichen, das ein sauberes Wort dieser
   Form nie traegt (`= ~ # % & < > [ ] { } | \ ^ * + ? ! " § °`). Gewoehnliches
   Satzzeichen — Komma einer Namensliste, Bindestrich eines Doppelnamens, Punkt
   und Unterstrich eines Dateinamens, Schraegstrich eines Datums — ist bewusst
   **nicht** in der Menge: das sind saubere Woerter, und sie zu brennen waere ein
   Fehlalarm.
2. **Sein Buchstabenkern ist ein echter Praefix des Local-Parts des Ankers, vier
   Buchstaben oder mehr.** Das ist der Dialekt des Leak-Gates selbst
   (`benchmarks/mbert_pass.py`: `fuzzy_treffer`, `MIN_TREFFER_LAENGE`,
   `vergleichsnorm`) — Detektor und das Gate, das den Leak gefunden hat, koennen
   nicht auseinanderlaufen. "Echt" heisst kuerzer als der Local-Part: ein Wort,
   das den Local-Part vollstaendig ist (`Info` neben `info@...`), ist eine andere
   Form.
3. **Es sitzt auf der Druckzeile des Ankers.** Der Beweis ist der Nachbar, also
   muss der Nachbar der Nachbar sein (Mittelpunkte hoechstens eine Zeilenhoehe
   auseinander).

Die Region deckt **nur das Fragment**, nie den Anker: eine Region, die ihren Anker
verschluckt, wuerde dessen eigene Spanne vor jeder spaeteren Regel verstecken.

## 3. Warum nur die Mailadresse als Anker

Wave 8 nannte drei moegliche Anker-Quellen. Die Entscheidung:

| Anker | Entscheidung | Grund |
|---|---|---|
| jede beanspruchte Region | **nein** | ein vom Modell beanspruchter `FULL_NAME` kann selbst ein Fehlalarm sein (`Daki Bearkikn`); darauf zu ankern verstaerkt einen Fehlalarm |
| eigene Person-Klassifikation | **nein** | deckt den gemessenen Fall nicht — der Anker ist eine Mailadresse, keine Person |
| Namens-Lexikon | **nein** | `Tomasz` steht in keinem Lexikon, das der Anker mitbringt; `Tomaten` waere ein Fehlalarm |
| **beanspruchte `EMAIL`-Region** | **ja** | regex-bewiesen (`src/pipeline/mailbox.py`), der Local-Part traegt den Namen, und der Detektor kann den Anker nicht selbst erfinden |

Eine gelernte Freigabe (`action == "SAFE"`) ankert **nie**: der Nutzer hat dem
Programm gesagt, dass diese Adresse lesbar bleiben darf.

## 4. Dateien

| Datei | Was |
|---|---|
| `src/pipeline/fragment_anchor.py` | die Regel (Referenz), reine String- und Geometriefunktion |
| `src/pipeline/redaction_region.py` | `RedactionRegion` aus `pii_classifier` herausgezogen, damit eine Regel eine Region bauen kann, ohne den Klassifikator zu importieren (`pii_classifier` re-exportiert den Namen) |
| `src/pipeline/pii_classifier.py` | ein Aufruf: `regions.extend(fragment_regionen(tokens, consumed, regions))` |
| `src/native/fragment_anchor.h` / `.cpp` | der Spiegel der Engine, mit `RunFragmentAnchorSelfTest` |
| `src/native/privateshot_inference.cpp` | der Pass am Ende von `ClassifyTokensInternal`, vor `FoldGluedLabelRegions` |
| `src/native/main_win32.cpp` | `RunFragmentAnchorSelfTest` im `RunSelfTest` (Exit-Code 27) |
| `build_native.py`, `benchmarks/build_bench.py` | die neue Objekt-Datei in beiden Link-Listen |
| `tests/test_fragment_anchor.py` | 24 Tests: Regel, echter Klassifikator, nativer Quelltext |

## 5. Verifikation — was gemessen wurde und was nicht

**Gemessen:**

- `tests/test_fragment_anchor.py`: 24 Tests gruen. Sie decken die drei Bedingungen
  und ihre Negativfaelle, den Weg durch den **echten** Klassifikator
  (`Toma=` + `tomasz.wisniewski@beispielhandel.example` → `EMAIL/REDACT` **und**
  `FULL_NAME/REDACT`), die C6-Kalibrierung (verhunzte Interface-Woerter bleiben
  ohne Region) und die Paritaet zum nativen Quelltext.
- Der native Spiegel: mit einem Linux-Shim fuer die vier Win32-String-APIs
  uebersetzt und `RunFragmentAnchorSelfTest()` ausgefuehrt — **Exit 0**, alle
  13 Pruefungen. Der Shim liegt bewusst ausserhalb des Repos; er ist ein
  Logik-Nachweis, kein Produkt-Build.
- `pytest tests/`: 599 → 623 gruen, 54 uebersprungen (die nativen Tests
  ueberspringen ohne `bench_eval.exe`), keine Regression.
- `ruff check .` sauber, `mypy` auf den neuen Modulen sauber,
  `scripts/check_public_hygiene.py` `[PASS]`, 0 Funde.

**Nicht gemessen — und das ist die ehrliche Grenze dieser Welle:**

- **Das Korpus-Gate kann die Regel auf diesem Knoten nicht zeigen.** Der
  PIL-Stand-in-Renderer liest die S18-Namenszeile unlesbar, es entsteht kein
  Fragment dieser Form, und die Szene bleibt `PARTIAL`. Der Vorher/Nachher-Lauf
  der `app_capture_leak_suite` (volle Szenenliste, gleiche Gewichte) ist
  **byte-identisch**, beide Exit 0 — der Beweis, dass die Regel nichts verschlechtert
  und keinen Fehlalarm erzeugt (C6 bleibt bei 0 Regionen), aber kein Nachweis, dass
  sie den Leak schliesst.
- **Der Nachweis gehoert auf den Windows-Knoten.** Dort, mit ClearType-Render und
  Engine-Binary, ist S18 `FAIL` mit `PASS-II-LEAKS: [('Toma=', ...)]` — und genau
  dieser Lauf ist nach dieser Welle der Test der Regel. Er ist auf diesem Knoten
  nicht ausfuehrbar.
- Die Engine-Seite ist **quelltext- und logik-verifiziert, nicht binary-verifiziert**:
  ohne MSVC kein `build/PrivateShot.exe`, also kein `bench_eval`-Lauf gegen die
  neue Regel.

## 6. Zwei Defekte, die erst der Shim-Compile gefunden hat

Der Linux-Shim-Compile des nativen Spiegels hat zwei Fehler gefunden, die eine
reine Quelltext-Durchsicht nicht gesehen haette — beide waeren im Produkt
gewesen:

1. `std::iswalnum` antwortet unter der CRT-Standard-Locale `"C"`, in der **jeder**
   Nicht-ASCII-Buchstabe nicht alphanumerisch ist. `Vergleichsnorm("Müller")`
   lieferte `mller` statt `muller` — der Detektor haette seinen eigenen
   Gate-Dialekt verfehlt. Behoben durch `IstWortzeichen` (ASCII fragt `iswalnum`,
   alles ab den Latin-1-Buchstaben ist ein Wortzeichen, ausser den
   Satzzeichen-Bloecken).
2. `BasisBuchstabe` schrieb fuer unbekannte Codepoints das rohe Zeichen und der
   Aufrufer sprang mit `continue` weiter — der `FoldStringW(MAP_COMPOSITE)`-Pfad
   war damit **nie** erreichbar. Behoben: die Funktion meldet jetzt, ob sie den
   Buchstaben behandelt hat.

Beide Faelle sind als Self-Test-Pruefungen 11–13 im nativen Spiegel und als
Paritaets-Test im Python-Test festgeschrieben.

## 7. Reflexion (4 Linsen, vor der Umsetzung abgeschlossen)

- **Experte:** Der einfachere Weg wurde gesucht und gefunden — kein neues Modell,
  kein Lexikon, kein Umbau der Pipeline-Reihenfolge, sondern ein Pass am Ende, der
  `regions` als Anker-Quelle nimmt. Die Norm ist die des Gates (`vergleichsnorm`),
  nicht die der Engine (`ToLower`): ein Detektor, der `Müller` zu `mueller` faltet,
  sieht den Leak nicht, den sein eigenes Gate meldet.
- **Blind-Spot-Scan:** Fehlerpfade — Anker ohne Trennzeichen (`None`, nie eine
  Vermutung), Anker mit `SAFE` (kein Anker), Fragment bereits beansprucht (kein
  Doppelanspruch), Fragment gleich Local-Part (kein Anspruch). Testing — die
  Szene kann die Regel auf diesem Knoten nicht zeigen, deshalb der synthetische
  Weg durch den echten Klassifikator. Security — die Regel kann ein Gate nur
  verschaerfen, nie ein Leck zertifizieren; ein Fehlalarm kostet Kosmetik, eine
  Luecke kostet ein Leck. Performance — O(Fragmente × Anker), beide begrenzt durch
  `MAX_TOKENS`. Governance — `pii_classifier.py` haette mit der Methode die
  500-Zeilen-Blocke gerissen; deshalb wanderte `RedactionRegion` in ein eigenes
  Modul und die Regel in ihres.
- **3D-Blick:** Nah — die Regel liest sich wie `key_rescue.py`: Docstring mit dem
  gemessenen Fall, benannte Konstanten, eine oeffentliche Funktion. Mittel — das
  Regelmodul kennt den Klassifikator nicht, es nimmt `tokens`, `consumed`,
  `regionen` und gibt Regionen zurueck; keine zirkulaere Abhaengigkeit. Fern — die
  Regel aendert, was das Produkt brennt: in Freigabe-Dialogen wird ein
  beschaedigtes Namensfragment neben einer Mailadresse geschwaerzt. Das ist
  gewollt und der etablierte Handel des Projekts.
- **Advocatus Diaboli:** "Die Regel ist auf diesem Knoten ungetestet" — ja, und
  deshalb ist der synthetische Weg durch den echten Klassifikator plus die
  native Self-Test-Tabelle der Nachweis, und der Windows-Lauf der Test. "Der
  Schadenszeichen-Satz driftet zwischen Python und C++" — deshalb vergleicht ein
  Test die beiden Mengen, statt sie nur zu suchen. "Die Regel verstaerkt einen
  Fehlalarm" — nein, der Anker ist regex-bewiesen, und ein vom Modell beanspruchter
  Name ist bewusst kein Anker.

**Ergebnis:** uebernommen — Basis-Faltung statt deutscher Transliteration, Anker
ohne Trennzeichen ueberspringen, Paritaets-Test auf die Zeichenmenge, kein neuer
Methode in `pii_classifier.py`. Bewusst akzeptiert — die Regel deckt keine
zweizeilige Zeile und keinen sauber gelesenen Namen neben einer Mailadresse; beides
ist dokumentiert und nicht der gemessene Fall.

## 8. Offene Punkte fuer Wave 10

1. **Der Windows-Nachweis steht aus.** Ein Lauf der `app_capture_leak_suite` auf
   einem Windows-Knoten mit ClearType-Render und Engine-Binary muss zeigen, dass
   S18 nicht mehr `PASS-II-LEAKS` meldet. Erst dann ist die Welle abgeschlossen;
   die CI ist seit dem Wave-8-Exit-Code-Fix an dieser Stelle rot.
2. **Zweizeilige Zeilen und `FULL_NAME`-Anker** bleiben unbearbeitet — beide
   brauchen eine Entscheidung, keine Regel: der `FULL_NAME`-Anker verstaerkt
   Modell-Fehlalarme, die zweizeilige Zeile braucht eine Geometrie-Definition, die
   der aktuelle Zeilenbegriff nicht hergibt.
3. **File-Size-Governance:** `pii_classifier.py` liegt mit 420 Zeilen weiter ueber
   der 300er-Warn (der Block bei 500 ist durch die Extraktion von `RedactionRegion`
   abgewendet). Beim naechsten Anlass: die drei Post-Pass-Methoden
   (`_file_name_regions`, `_key_rescue_regions`, `_label_value_regions`) in ein
   eigenes Modul ziehen — sie haben dieselbe Form wie `fragment_regionen`.
4. **Lauf-Abhaengigkeit des Frontends ist ungeklaert.** Zwei Laeufe derselben
   Szene auf diesem Knoten lieferten verschiedene Lesungen (`B~rburq/nna-[enacFuch5.pdf`
   gegen `Bewerbung_/nnb[ynR_Fuchs.pdf`) und damit verschiedene Region-Zahlen.
   Ob das ein Budget-/Zustandseffekt des `Stage1LayoutOCREngine` ueber Aufrufe
   hinweg ist, ist nicht geklaert — die Doku nennt die Zahlen deshalb
   "Lauf-Messungen", aber die Ursache ist nicht benannt.
5. **v3.1.0 Release-Tag bleibt `waiting_go`** (Owner-Schritt, unveraendert).
