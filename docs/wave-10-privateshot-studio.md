# Wave 10 Handover — privateshot-studio

Wave 10 (Fleet-Auftrag `job-mxdumq6m-604748`) hatte den Auftrag, aus dem
Wave-9-Handover die naechste echte Kernfunktion umzusetzen. Wave 9 hatte vier
offene Punkte hinterlassen; drei davon sind Produkt- oder Mess-Schulden, einer
ist der Release-Go.

## 1. Ausgangslage und Auswahl

| Wave-9-Punkt | Status in Wave 10 |
|---|---|
| Windows-Nachweis S18 (ClearType + Engine-Binary) | **geschlossen vor dieser Welle** — der Ledger-Meilenstein nennt `65ec661` mit „S18 Fragment-Anker nativ + ClearType verifiziert" |
| Zweizeilige Zeilen und `FULL_NAME`-Anker | **zweizeilige Zeile umgesetzt**; `FULL_NAME`-Anker bleibt bewusst abgelehnt (verstaerkt Modell-Fehlalarme) |
| File-Size-Governance: drei Post-Pass-Methoden ausziehen | **umgesetzt** (`src/pipeline/post_passes.py`) |
| Lauf-Abhaengigkeit des Frontends | offen, unveraendert (keine Repro auf diesem Knoten) |
| v3.1.0 Release-Tag | `waiting_go` (Owner-Schritt, unveraendert) |

Der Fleet-Ledger nennt als Wave-10-Kandidaten ausserdem „unabhaengiges
Zweitmodell (mBERT) fuer das Leak-Gate". Das ist bereits in Wave 8 geliefert und
in `main`: `src/pipeline/mbert_ner.py` + `benchmarks/mbert_pass.py` (Pass II der
beiden Leak-Gates, Commit `ac51c3b`). Die verbleibende Unabhaengigkeit ist die
**Leseseite** (`docs/shared_blindspot_suite`-Befund), nicht das Urteilsmodell.

`docs/SPEC_WALL.md`, `docs/ACCEPTANCE_TESTS.md` und `studio_docs/` existieren in
diesem Repository nicht; die Spezifikation liegt in `ROADMAP.md`, den
`docs/wave-*.md`-Handovers und den Tests. Die Welle hat deshalb gegen diese
Quellen gearbeitet.

## 2. Die neue Regel: das Fragment auf der Nachbarzeile

Wave 9 band das Fragment an die **eine** Druckzeile der Mailadresse:

```
gleiche_zeile(a, b): |cy_a - cy_b| <= max(h_a, h_b)
```

Ein zweizeiliger Kontakteintrag druckt den Anzeigenamen aber auf Zeile 1 und die
Mailadresse auf Zeile 2:

```
Toma=
tomasz.wisniewski@beispielhandel.example
```

Das Fragment liegt dann eine Zeilenhoehe tiefer/hoeher als der Anker und blieb
lesbar. Wave 9 hat die Form zurueckgestellt, weil sie eine Geometrie-Definition
braucht, keine neue Regel. Die Definition dieser Welle:

1. **Gleiche Zeile** — unveraendert (`gleiche_zeile`), inklusive der gemessenen
   S18-Zeile, in der Fragment und Mailadresse nebeneinander liegen.
2. **Nachbarzeile** — der freie vertikale Abstand der Kaesten ist hoechstens eine
   Zeilenhoehe (`MAX_ZEILEN_ABSTAND_FAKTOR = 1.0`), **und** die Kaesten teilen
   mindestens die Haelfte der Breite des schmaleren
   (`MIN_WAAGERECHTE_UEBERLAPPUNG = 0.5`). Ein beschaedigtes Wort in der Zeile
   darueber, aber in einer anderen Spalte, ist nicht der Nachbar dieser Adresse.
3. **Zwei Zeilen entfernt** — kein Anspruch. Der Beweis ist der Nachbar; ein Wort
   weiter weg hat keinen.

Die drei Wave-9-Bedingungen bleiben unveraendert: Beschaedigungszeichen, echter
Praefix des Local-Parts ab vier Buchstaben (der Dialekt des Gates), Token noch
unbeansprucht. Der Praefix-Test traegt die Entscheidung; die Geometrie grenzt nur
den Suchraum ein. Die Region nennt im Beleg die Nachbarzeile als Anker
(`GRUND_NACHBARZEILE`), damit der Nutzer im Export-Beleg sieht, warum geschwaerzt
wurde.

## 3. Die Post-Passes als eigenes Modul

`GLiNERLayoutPIIClassifier` trug die drei Post-Pass-Methoden `_file_name_regions`,
`_key_rescue_regions` und `_label_value_regions`. Sie haben dieselbe Form wie
`fragment_regionen` (`tokens`, `consumed` -> Regionen), also sind sie nach
`src/pipeline/post_passes.py` gezogen. `pii_classifier.py`: 424 -> 265 Zeilen.
Reihenfolge und Verhalten sind unveraendert; die Regel-Tests und die volle Suite
sind gruen.

## 4. Die Schreib-Achse simuliert jetzt das Produkt

`benchmarks/app_capture_leak_suite.py` stempelt beim Brennen den Korpus-Typ auf
die Region (`brenn_regionen(..., typen=...)`) und wendet danach dieselbe
Fragment-Regel an, die das Produkt anwendet. Vorher stempelte die Achse
`CORPUS_EXPECTED` auf jede Region; die Fragment-Regel fand ihren `EMAIL`-Anker
nicht und hielt S18 `Toma=` als Leck am Leben, obwohl der ausgelieferte
Klassifikator das Fragment beansprucht. Die Achse simuliert damit den Detektor,
den sie messen soll.

## 5. Dateien

| Datei | Was |
|---|---|
| `src/pipeline/fragment_anchor.py` | `waagerecht_verbunden`, `benachbarte_zeile`, zwei Beleg-Texte, neue Konstanten |
| `src/native/fragment_anchor.cpp` / `.h` | der Spiegel: `BenachbarteZeile`, dieselben Konstanten, erweiterte Self-Test-Tabelle (12 Faelle) |
| `src/pipeline/post_passes.py` | die drei Post-Passes als Modul |
| `src/pipeline/pii_classifier.py` | ruft die Post-Passes, keine eigenen Methoden mehr |
| `benchmarks/app_capture_ink_gate.py` | `brenn_regionen(..., typen=)`, `verbrannte_indizes` |
| `benchmarks/app_capture_leak_suite.py` | Typ-Stempel + Produkt-Fragment-Regel in der Schreib-Achse |
| `tests/test_fragment_anchor.py` | 8 neue Tests (5 Geometrie, 2 Klassifikator/Beleg, 1 Paritaet) + Helfer fuer zweizeilige Tokens |
| `tests/test_app_capture_leak_suite.py` | 3 neue Tests fuer die Schreib-Achse |
| `CHANGELOG.md`, `ROADMAP.md` | Wave-10-Eintraege |

## 6. Verifikation — was gemessen wurde und was nicht

**Gemessen:**

- `tests/test_fragment_anchor.py`: **32 Tests gruen** — die fuenf neuen
  Geometrie-Faelle (oben, unten, zwei Zeilen entfernt, andere Spalte, kein
  Praefix), der Weg durch den **echten** Klassifikator fuer die zweizeilige Form,
  der Beleg-Text mit „Nachbarzeile", die Paritaet der Geometrie-Konstanten zum
  nativen Quelltext.
- `tests/test_app_capture_leak_suite.py`: **15 Tests gruen**, inklusive der
  Schreib-Achse, die das Fragment neben der gebrannten Mailadresse beansprucht
  und ein fremdes beschaedigtes Wort in Ruhe laesst.
- Volle Suite: **687 gruen, 1 uebersprungen**. Vor dem Eingriff dieser Welle
  standen 679/1 im Arbeitsbaum (inklusive des bereits dort liegenden
  Post-Pass-Splits und der Schreib-Achsen-Tests); die acht neuen
  Fragment-Tests dieser Welle bringen die Differenz.
- `ruff check .` sauber, `mypy` auf den geaenderten Modulen sauber (siehe
  Verifikationslauf im Commit).

**Nicht gemessen — die ehrliche Grenze dieser Welle:**

- **Kein MSVC auf diesem Knoten.** Der native Spiegel ist quelltext- und
  logik-verifiziert (Self-Test-Tabelle, Paritaets-Tests), nicht binary-verifiziert.
  Der Windows-Lauf mit ClearType und Engine-Binary bleibt der Produktnachweis.
- **Die Korpus-Szene kann die zweizeilige Form auf dem PIL-Stand-in-Renderer
  nicht erzeugen.** Wie in Wave 9 fuehrt der synthetische Weg durch den echten
  Klassifikator den Nachweis; die Szene bleibt `PARTIAL` und liefert keinen
  zweizeiligen Fragment-Fall.
- **Die Lauf-Abhaengigkeit des Frontends** (Wave-9-Punkt 4) ist ungeklaert; die
  Zahlen bleiben Lauf-Messungen.

## 7. Reflexion (4 Linsen, vor der Umsetzung)

- **Experte:** Kein neues Modell, kein Lexikon. Die vorhandene Regel bekommt eine
  zweite, geometrisch definierte Nachbarschaft; der Praefix-Test bleibt die
  Entscheidung. Die Alternative — ein eigener `FULL_NAME`-Anker — wurde in Wave 9
  verworfen und bleibt verworfen (Modell-Fehlalarm-Verstaerkung).
- **Blind-Spot-Scan:** Fehlerpfade — Anker ohne Trennzeichen (`None`), `SAFE`
  ankert nicht, bereits beanspruchtes Fragment, Wort gleich Local-Part. Testing —
  die Szene kann die Form nicht zeigen, deshalb der echte Klassifikator plus
  native Self-Test-Tabelle. Security — die Regel kann ein Gate nur verschaerfen,
  nie ein Leck zertifizieren; der Fehlalarm-Fall (andere Spalte, zwei Zeilen
  entfernt) ist als Negativtest festgeschrieben. Performance — O(Fragmente x
  Anker), beide durch `MAX_TOKENS` begrenzt; die neue Distanzrechnung ist
  konstant. Governance — `pii_classifier.py` ist mit dem Post-Pass-Split unter
  der 300er-Warnung.
- **3D-Blick:** Nah — die neuen Funktionen lesen sich wie die vorhandenen
  Geometrie-Helfer, benannte Konstanten, ein oeffentlicher Einstieg. Mittel — das
  Regelmodul kennt den Klassifikator nicht; `post_passes.py` importiert nur
  Regel-Module, keine Zyklen. Fern — das Produkt schwaerzt jetzt auch den
  Anzeigenamen ueber der Mailadresse in einem zweizeiligen Kontakteintrag; das
  ist der etablierte Handel (zu viel ist Kosmetik, zu wenig ist ein Leck).
- **Advocatus Diaboli:** (1) „Die Nachbarzeile erzeugt Fehlalarme in Tabellen" —
  deshalb die horizontale Ueberlappung und der Praefix-Test; eine andere Spalte
  und ein fremder Name fallen beide durch. (2) „Die Regel ist auf diesem Knoten
  ungetestet" — ja, deshalb der synthetische Weg durch den echten Klassifikator
  und die native Self-Test-Tabelle; der Windows-Lauf bleibt der Test. (3) „Die
  Schreib-Achse misst jetzt, was der Detektor tut, statt der Bodenwahrheit" — die
  Bodenwahrheit bleibt der Vergleichsmassstab; die Achse brennt weiter genau die
  erwarteten Woerter, sie stempelt nur den Typ und wendet die Produktregel an,
  damit das Gate nicht einen Detektor ohne Wave 9 simuliert.

**Ergebnis:** uebernommen — horizontale Ueberlappung als zusaetzliche Bedingung,
Beleg-Text fuer die Nachbarzeile, Paritaets-Test auf die Geometrie-Konstanten,
Post-Pass-Split. Bewusst akzeptiert — keine neue Korpus-Szene fuer die
zweizeilige Form (Renderer-Grenze), kein `FULL_NAME`-Anker, native
Binary-Verifikation bleibt offen.

## 8. Offene Punkte fuer Wave 11

1. **Windows-/CI-Nachweis der Nachbarzeilen-Regel** mit ClearType und
   Engine-Binary; die CI-Gates laufen auf `windows-latest`.
2. **Leseseitige Unabhaengigkeit** des zweiten Frontends (Wave-8-Befund): ein
   wirklich eigenes OCR-Modell fehlt weiter.
3. **Lauf-Abhaengigkeit des `Stage1LayoutOCREngine`** klaeren (Wave-9-Punkt 4).
4. **v3.1.0 Release-Tag** bleibt `waiting_go` (Owner-Schritt).
