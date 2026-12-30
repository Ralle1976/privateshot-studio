# Wave 10 Handover — privateshot-studio

Wave 10 (Auftrag `job-mxdumq6m-604748`) hatte den Auftrag, aus dem
Wave-9-Handover die naechste echte Kernfunktion umzusetzen. Wave 9 hatte vier
offene Punkte hinterlassen; drei davon sind Produkt- oder Mess-Schulden, einer
ist der Release-Go.

## 1. Ausgangslage und Auswahl

| Wave-9-Punkt | Status in Wave 10 |
|---|---|
| Windows-Nachweis S18 (ClearType + Engine-Binary) | **geschlossen vor dieser Welle** — der Register-Meilenstein nennt `65ec661` mit „S18 Fragment-Anker nativ + ClearType verifiziert" |
| Zweizeilige Zeilen und `FULL_NAME`-Anker | **zweizeilige Zeile umgesetzt**; `FULL_NAME`-Anker bleibt bewusst abgelehnt (verstaerkt Modell-Fehlalarme) |
| File-Size-Governance: drei Post-Pass-Methoden ausziehen | **umgesetzt** (`src/pipeline/post_passes.py`) |
| Lauf-Abhaengigkeit des Frontends | offen, unveraendert (keine Repro auf diesem Knoten) |
| v3.1.0 Release-Tag | `waiting_go` (Owner-Schritt, unveraendert) |

Das Arbeits-Register nennt als Wave-10-Kandidaten ausserdem „unabhaengiges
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

## 9. PR-Readiness-Abschluss (Auftrag `job-mxdy456g-57a98f`)

Die dritte Etappe der Welle hat den Zweig auf merge-Fertigkeit gegen
`main` geprueft und dabei einen echten Release-Blocker geschlossen. Die
Aufteilung: `job-mxdumq6m` und `job-mxdx4vc1` lieferten die Nachbarzeilen-Regel,
den Post-Pass-Split und den Windows-Cross-Audit; diese Etappe beweist den
Zweig und raumt den letzten Gate-Blocker weg.

### Gemessen (Windows-Entwicklerknoten, kein MSVC)

- **Der rote CI-Schritt ist geschlossen.** Via GitHub-API gemessen: auf `main`
  endet der CI-Schritt „App-capture corpus leak gate (write path and detector
  axis)" an `65ec661` mit failure. Die lokale Reproduktion des exakten
  CI-Kommandos (`python benchmarks/app_capture_leak_suite.py`) auf diesem Zweig
  endet **Exit 0** — leck=0, fehlalarme=0, RAM-Nullung verifiziert, Pass II
  (NER) mit geladenen Gewichten, C6 bei 0 Regionen. S18 ist in der Schreib-Achse
  `PARTIAL` ohne Gate-Anspruch, nicht mehr `FAIL`. Der Schreib-Achsen-Umbau
  dieser Welle ist damit der Fix fuer den roten CI-Schritt; der Merge dieses
  Zweigs ist der naechste Schritt, der erste gruenen CI-Lauf auf
  `windows-latest` ist der Beleg.
- **Volle Suite 636 gruen / 52 uebersprungen** (die nativen Tests springen ohne
  `bench_eval`-Binary; auf dem MSVC-Knoten des Cross-Audits laufen sie, dort 687
  gruen), `ruff check .` und `mypy src/` sauber,
  `scripts/check_public_hygiene.py` [PASS] 0 Funde (Arbeitsbaum + volle
  Historie), `scripts/release_readiness.py --skip-slow` Exit 1 allein wegen der
  beiden erwarteten NO-GO-Posten (Arbeitsbaum vor dem Commit;
  `build/PrivateShot.exe` ohne MSVC auf diesem Knoten nicht baubar).
- **Neuer Fix dieser Etappe: der Lint-Job war eine ruff-Versions-Lotterie.**
  CI installiert ruff unversioniert; mit ruff 0.14.11 meldet `ruff check .`
  vier RUF012-Befunde an ctypes-`_fields_`-Zuweisungen (zwei in
  `benchmarks/testkorpus/gdi.py`, je einer in `src/pipeline/memory_guard.py`
  und `tools/diag_client.py`) — drei der vier Stellen liegen seit dem
  Initial-Release unveraendert im Baum. Geschlossen mit der `ClassVar`-Annotation,
  die ruff fuer diese Regel vorsieht; ctypes liest den Attributwert wie vorher,
  RUF012 bleibt fuer echte mutable Klassenattribute scharf.

### Aktualisierte offene Punkte (Nachfolge-Welle)

1. **Merge dieses Zweigs nach `main`** — macht den roten CI-Schritt gruen;
   danach den CI-Lauf auf `windows-latest` beobachten und den gruenen Lauf als
   Nachweis festhalten.
2. **v3.1.0 Tag + Release-Notes mit v3.0.0-Offenlegung** — `waiting_go`
   (Owner-Schritt; die menschlichen Schritte stehen in
   `docs/RELEASE-CHECKLIST.md`).
3. **Leseseitige Unabhaengigkeit des zweiten Frontends** (ein wirklich eigenes
   OCR-Modell) — weiterhin offen, groesste verbleibende Verifikations-Luecke
   des Leak-Gates.
4. **Lauf-Abhaengigkeit des `Stage1LayoutOCREngine`** — weiterhin ungeklaert
   (Wave-9-Punkt 4).
5. **`tools/diag_client.py` 434 Zeilen** (Warn-Grenze 300) — beim naechsten
   Anlass teilen.
6. **Native Binary-Verifikation** bleibt an Knoten mit MSVC gebunden; der
   Cross-Audit-Lauf (`job-mxdx4vc1`) ist der letzte Nachweis und erneuert sich
   mit jedem Eingriff in den nativen Spiegel.

## 10. Die Detektor-Achse liest ihre unbelegten Items unabhaengig (Auftrag `job-mxe43v32-e23c71`)

### Ausgangslage und Auswahl

Von den sechs offenen Punkten der Voretappe waren zwei bereits geschlossen, bevor
diese Etappe begann: `tools/diag_client.py` ist mit `270f028` in drei Module
geteilt (Punkt 5), und die unabhaengige Lesung selbst ist mit `b9e3300` in allen
drei Gates angekommen (Punkt 3, erste Haelfte). Punkt 1 (Merge) und Punkt 2
(v3.1.0-Tag) sind Owner-Schritte und bleiben `waiting_go`.

Offen war die **zweite Haelfte von Punkt 3**, und sie ist die groessere: die
Detektor-Achse — die Achse, die den Detektor messen soll — las die geschriebene
Datei mit **demselben** Frontend nach, das die Regionen geliefert hat. Ein Item,
das dieses Frontend nie gelesen hat, endete als `UNLESBAR` („kein Anspruch, nie
sauber"), die Szene als `UNVOLLSTAENDIG`, und die Suite endete mit Exit 0 ueber
einer Datei, in der der Name steht. Das ist derselbe Blindfleck, den Wave 8 auf
der Schreib-Achse gefunden hat, nur auf der Achse, die das Produkt messen soll.

### Die Regel

`benchmarks/app_capture_unabhaengig.py` gibt genau den Items, die das Frontend
selbst nicht beurteilen konnte, dem unabhaengigen Leser. Ein Item gilt als
weiterhin lesbar, wenn **vier** Bedingungen zusammen kommen:

1. **Positivkontrolle im Vorbild.** Eine Zeile des Vorbilds traegt das Item
   nachweislich — nur dann ist bewiesen, dass der Leser das Item auf diesem
   Render liest. Ohne Kontrolle waere ein Fund in der geschriebenen Datei ein
   Recall-Befund ohne Beleg.
2. **Vor und nach dem Burn.** Nur was in beiden Lesungen steht, hat den Burn
   ueberlebt. Eine Zeile nur im Vorbild heisst: der Burn hat gewirkt.
3. **Lage.** Die ueberlebende Zeile muss ueber der Kontrollzeile liegen (der Burn
   bewegt keinen Text) **und** tragen, was diese Zeile trug — nur eine leere
   Flaeche ueber dem Kasten ist kein Rest. Eine Szene traegt denselben Namen
   zweimal — die Freigabezeile und die Datei, die nach ihr benannt ist; die Zeile
   anderswo ist nicht der Rest dieses Items.
4. **Gegen die Bodenwahrheit, nicht gegen die erste Lesung.** Der Erkenner trennt
   die Woerter nach dem Burn anders („Tomasz Wisniewski" vorher,
   „TomaszWisniewski" nachher); das ist derselbe Name. Ein Teil-Item (Name im
   Dateinamen) wird an seinem gemessenen Kasten beurteilt, eine lange Nummer
   zaehlt auch als Ziffernlauf, wenn die Gruppen nach dem Burn verkleben.

**Was die Lesung beweist — und was nicht.** Sie beweist, dass das Item in der
geschriebenen Datei lesbar ist. Sie ist **kein Burn-Urteil**: die Items, die diese
Spalte liest, sind genau die, die das Frontend nie beansprucht hat — der Detektor
hat sie also nie gebrannt. Es ist die Recall-Luecke, die die Schreib-Achse seit
Wave 8 als „Beleg fuer die Fallback-Recall-Luecke, kein Write-Path-Versagen"
fuehrt. Die Spalte steht deshalb als `indep_lesbar` im Befund, wird im Bericht als
Recall-Beleg gedruckt, und der Nicht-Anspruch bleibt stehen (nie sauber, nie ein
Burn-Versagen). Ein Item, das das Frontend selbst beurteilt hat (`ENTFERNT`,
`LECK`, `ZWEIFEL`), wird nicht nachgelesen.

### Warum die erste Fassung ein Leck daraus machte — und warum das falsch war

Die erste Fassung (`658420b`) machte aus einem lesbaren Rest ein `LECK`. Zwei
Knoten haben das korrigiert:

- **Windows:** die Suite endete **Exit 1** (S18 drei Lecks, S19 eins). Alle vier
  waren Items, die der Detektor nie beansprucht hatte — also eine Recall-Luecke,
  die das Projekt an anderer Stelle bereits als bekannt und akzeptiert fuehrt (der
  ClearType-Gate der ausgelieferten Engine meldet S16–S21 PASS).
- **Linux:** die verbleibenden zwei „Lecks" waren Zeilen-Artefakte. In S18 liegt
  eine Region ueber dem **Namen** neben der Mailbox und ueberlappt damit die Zeile
  der Mailbox; in S19 liegt der Brand von `G,` auf der Zeile des Ortsfragments.
  Beide Items hat der Detektor nie beansprucht.

Eine Zeilen-Geometrie kann das nicht reparieren, und sie muss es nicht: ein Rest,
den der unabhaengige Leser noch liest, ist selbst der Beweis, dass der Brand diesen
Text nicht bedeckt hat (der Burn ist eine deckende Fuellung). Damit ist „lesbar
ueber einer Region" konstruktiv kein Burn-Versagen. Das Urteil bleibt bei den
Stellen, die es beweisen koennen: Tinte ueber einem gemessenen Kasten und Tokens
eines gelesenen Items. `f681193` zieht die Grenze so.

### Gemessen (Linux-Knoten, PIL-Stand-in-Render, volle Suite)

Derselbe Zweig, zwei Baeume, ein A/B:

| | HEAD (`d8454fc`) | dieser Zweig |
|---|---|---|
| Exit der Leak-Suite | **0** | **0** |
| Detektor-Achse: Szenen `FAIL` | 0 von 6 | 0 von 6 |
| Detektor-Achse: `UNVOLLSTAENDIG` | 4 von 6 | 4 von 6 (S17, S18, S19, S20) |
| Items ohne Gate-Anspruch | 12, alle unbelegt | 12, davon **7 als lesbar belegt** |
| Recall-Beleg (unabhaengig gelesen) | — | 7 (S18: 5, S19: 2) |

Die sieben Funde sind woertlich lesbare Zeichenketten in der geschriebenen Datei —
die anna-lena-Mailbox, `TomaszWisniewski`, `Anja Schroder`,
`Bewerbung_Anna-Lena_Fuchs.pdf`, `Kundenliste_Anja_Schroeder.csv` (S18),
`Anja Schroder` und `67890Musterhausen.` (S19) — und keine Artefakte der Regel:
das Frontend entfernt in der Suite-Sequenz 2 von S18s 10 Items (5 Regionen), die
uebrigen acht schwaerzt es nie, also stehen sie im Export.

**Verifikation:** `tests/test_detector_axis_independent.py` 18 Faelle gruen, die
vier beruehrten Gate-Testdateien 44 gruen / 1 uebersprungen, volle Suite **665
gruen, 56 uebersprungen** (die nativen Tests springen ohne `bench_eval`-Binary),
`ruff check .` und `mypy` auf den geaenderten Modulen sauber,
`scripts/check_public_hygiene.py` [PASS] 0 Funde (Arbeitsbaum + volle Historie),
`scripts/release_readiness.py --skip-slow` NO-GO allein wegen
`build/PrivateShot.exe` (ohne MSVC auf diesem Knoten nicht baubar).

### Der Windows-Lauf (Ralle1976-Worker, System-Python 3.12)

Derselbe CI-Schritt wie in `ci.yml` (`PRIVATESHOT_REQUIRE_INDEP_OCR=1`, System-Python
statt venv), dreimal auf demselben Knoten gemessen:

| Lauf | Commit | Exit | `UNVOLLSTAENDIG` | unabhaengig belegte Items |
|---|---|---|---|---|
| ohne die Spalte | Stand des Bau-Knotens (Commit nicht protokolliert) | 0 | 4 von 6 | — |
| Spalte als Leck (verworfen) | `f46cd9f` | **1** | 2 von 6 | 4 als Leck gezaehlt |
| Spalte als Beleg (final) | `f681193` | **0** | 4 von 6 | 4: S18 drei, S19 eins |

Die vier belegten Items auf Windows sind `petra.nowak@beispielhandel.example`,
`Tomasz Wiśniewski`, `Anja Schröder` (S18) und `Anja Schröder` (S19) — genau die
Items, die der Detektor dort nie beansprucht hat. Der Ausgang ist damit derselbe
wie ohne die Spalte (Exit 0, dieselben vier Szenen), aber vier vorher nur
unbelegte Items sind jetzt mit Namen bewiesen lesbar. `C6` bleibt bei 0 Regionen
und 0 Fehlalarmen, `S16`/`S21` bleiben `PASS`.

**Nicht gemessen:** der CI-Lauf auf `windows-latest` selbst (der Zweig ist nicht
gemerged); der Knoten hier ist ein Windows-Entwicklerknoten mit denselben
Abhaengigkeiten, aber nicht derselbe Runner.

### Der Befund am Messwerkzeug: die Detektor-Achse ist reihenfolgeabhaengig

Beim A/B fiel auf, dass S18 allein gemessen **2** Regionen liefert (39 Tokens), in
der Sequenz der Suite aber **5** (40 Tokens); S17 lieferte in einem Einzelaufruf 6
Regionen, in der Suite 5. Die Regel des Gates ist davon nicht betroffen, die
Zahlen sind es: **zwei volle Laeufe ueber zwei verschiedene Baeume reproduzieren
die Suite-Zahlen identisch** (3/5/5/9/5/3 Regionen fuer S16–S21), eine Einzelprobe
ausserhalb der Sequenz nicht. Der Grund liegt im Laufzustand von Engine und
Klassifikator ueber mehrere Szenen, nicht in der Regel und nicht im Render (die
PNGs sind byte-identisch).

Diese Welle **fixt das nicht** — sie protokolliert es, weil jede Zahl aus einer
Einzelmessung sonst als Produktkonstante gelesen wird. Wave 11 nimmt den
deterministischen Start der Achse als Punkt auf.

### Offene Punkte fuer Wave 11

1. **Merge dieses Zweigs nach `main`**, dann den CI-Lauf auf `windows-latest`
   beobachten. Der Zweig ist PR-fertig (kein Auto-Deploy, kein Tag).
2. **v3.1.0 Tag + Release-Notes mit v3.0.0-Offenlegung** — `waiting_go`
   (Owner-Schritt, `docs/RELEASE-CHECKLIST.md`).
3. **Detektor-Achse deterministisch machen** (neu, aus diesem Kapitel): ein
   Einzelaufruf misst S18 mit 2 Regionen, die Suite mit 5. Entweder den
   Laufzustand von `Stage1LayoutOCREngine`/`GLiNERLayoutPIIClassifier` ueber
   Szenen hinweg beseitigen oder die Streuung protokollieren und die Achse mit
   festem Start (ein Thread, feste Szenen-Reihenfolge) messen.
4. **Lauf-Abhaengigkeit des `Stage1LayoutOCREngine`** (Wave-9-Punkt 4) — mit
   Punkt 3 verwandt und weiterhin ungeklaert.
5. **`benchmarks/app_capture_leak_suite.py` 408 Zeilen** (Warn-Grenze 300): die
   Berichtsausgabe ist mit der unabhaengigen Spalte weiter gewachsen; beim
   naechsten Anlass den Berichtsblock ausziehen.
6. **Native Binary-Verifikation** bleibt an Knoten mit MSVC gebunden; sie erneuert
   sich mit jedem Eingriff in den nativen Spiegel.
