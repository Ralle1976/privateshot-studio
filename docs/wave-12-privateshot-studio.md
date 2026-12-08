# Wave 12 Handover — privateshot-studio

Wave 12 (Fleet-Etappen `job-mxei3btm-9c0576` Plan+Implementierung,
`job-mxel3fwq-878317` Test, Cross-Audit & Visual-Proof) hatte zwei
Roadmap-Punkte: (1) den Binary-Frische-Guard fuer `bench_eval.exe` gegen
geaenderte C++-Quellen und (2) die geteilte Blindstelle 3/34 leseseitig
schliessen. Die Implementierungs-Etappe lieferte beide auf `77ff21d`. Die
Abnahme-Etappe hat den Stand in zwei Reviews gegengelesen (beide Same-Family,
Abschnitt 6), auf dem echten Baum gemessen und nachgebessert. Der zweite
Review brachte 16 Befunde: 10 behoben, 2 teils behoben und teils als Grenze
dokumentiert, 3 als Grenze dokumentiert, 1 als `architectural_ripple` in die
naechste Welle eingeordnet (Abschnitt 6). Kein Merge nach `main`, kein Tag,
kein Publish: der Branch `fleet/job-mxel3fwq-878317` baut auf `77ff21d` auf
und traegt vier Commits - B Pass II, A Frische-Regel, C Blindstellen-Suite, D
Doku -, jeder Baum fuer sich getestet (Abschnitt 5).

## 1. Ausgangslage und Auswahl

| Wave-11-Punkt | Status in Wave 12 |
|---|---|
| Binary-Frische auf Dev-Knoten (Tests springen nur, wenn `bench_eval.exe` **fehlt**, nicht wenn er **stale** ist) | **geschlossen** — eine Frische-Regel fuer drei Binaries, vom Builder, Test-Guard, vier Gates und Release-Check geteilt (Abschnitt 2) |
| Geteilte Blindstelle 3/34 leseseitig schliessen | **als Lauf-Messung aufgeloest** — der unabhaengige Leser liest 1 der 3 Items; die 2 uebrigen sieht kein Leser, die Engine hat beide entfernt (Abschnitt 3) |
| Windows-CI-Lauf auf `main` @ `b0ff179` beobachten | **beobachtet, gruen** — CI-Lauf 56, Event `push`, beide Jobs `success` (08.12.2026); im Windows-Job sind das ClearType-Gate und der Firewall-Test eigene Schritte und gruen |
| `v3.1.0` Release-Tag | `waiting_go` (Owner-Schritt, unveraendert) |

## 2. Die eine Frische-Regel

**Vorher (`77ff21d`):** der Guard verglich den Zeitstempel von
`build/bench/bench_eval.exe` mit den Quellen. Das liess ein veraltetes Binary
durch: `build_native.py` signiert jedes `bench_*.exe`, das es findet, nach
dem Link neu, also traegt alter Code nach jedem App-Build einen frischen
Zeitstempel.

**Jetzt:** `benchmarks/binary_freshness.py` ist die einzige Regel. Sie kennt
die Eingaenge jedes Binaries und entscheidet damit an fuenf Stellen gleich:

| Stelle | Was sie mit der Regel tut |
|---|---|
| `benchmarks/build_bench.py` | kompiliert nach demselben Plan (`bench_plan`); "stale" heisst damit genau "der Builder wuerde neu kompilieren" (gelinkt wird bei jedem Lauf) |
| `conftest.py` (Repo-Wurzel) | haengt jedem Testmodul, das ein Binary **nennt** - oder ein Modul nennt, das eines nennt - ein Session-Fixture an, das bei veraltetem Binary mit dem Rebuild-Befehl fehlschlaegt. Ein **fehlendes** Binary bleibt ein Skip. Geurteilt wird jede Kopie im Baum, auch die in der Repo-Wurzel: `test_showcase_freshness` greift auf sie zurueck, wenn `build/` fehlt |
| `benchmarks/leak_check_suite.py`, `benchmarks/app_capture_native_benchmark.py`, `benchmarks/shared_blindspot_suite.py`, `scripts/check_showcase_freshness.py` | drucken bei veraltetem Binary `[MESSFEHLER]` und enden mit **Exit 2**, bevor ein Modell laedt. Dasselbe gilt fuer ein **fehlendes** Binary und im nativen Benchmark fuer eine **unbekannte Szene**: beides endete vorher auf Exit 1, dem Code eines Befunds. `tests/test_gate_exit_codes.py` faehrt dazu die vier `main()` |
| `scripts/release_checks.py::check_binary_freshness` | Teil der Release-Checkliste (`PrivateShot.exe` und `PrivateShot-Setup.exe`), jede Kopie im Baum. Ein nie gebautes Binary ist dort eine Warnung ("not built, not judged"), kein PASS |

- `bench_eval.exe` wird ueber seine Objekte und `build/resources.res`
  geurteilt, nie ueber den eigenen Zeitstempel. `PrivateShot.exe` und
  `PrivateShot-Setup.exe` ueber ihre Eingaenge - inklusive der eingebetteten
  Modelle, gelesen aus den Resource-Skripten.
- Ein Binary von ausserhalb des Baums (eine A/B-Kopie, ein gepackter Build)
  ist die bewusste Wahl des Aufrufers und wird nicht geurteilt.
- Der Test-Guard ist nicht gelesen, sondern gefahren:
  `tests/test_binary_freshness.py` startet die conftest durch echte
  verschachtelte pytest-Laeufe auf Wegwerf-Layouts.
- **Auf dem echten Baum nachgestellt** (das Wave-11-Szenario): der
  Zeitstempel von `benchmarks/bench_eval.cpp` auf jetzt gesetzt, der Inhalt
  unveraendert. Die Regel meldet das Binary stale und nennt die Quelle und
  den Rebuild-Befehl; `tests/test_bench_jobs.py` endet mit 2 Fehlern in
  0,11 s, beide mit Quelle und Rebuild-Befehl. Nach
  `python benchmarks/build_bench.py` ist genau `bench_eval.obj` neu gebaut
  (plus Link), die Regel meldet frisch, das Modul ist gruen. Im frischen
  Zustand kompiliert der Builder nichts; ein geloeschtes Objekt baut er
  genau nach.

**Grenzen der Regel (bewusst):**

- Sie vergleicht Zeitstempel, keine Inhalte. Ein `git checkout` setzt die
  Zeitstempel der beruehrten Dateien auf die Checkout-Zeit; danach sind die
  Binaries stale, bis neu gebaut wurde. Das ist gewollt, aber auf einem Knoten
  ohne MSVC kommt dann ein lauter Fehlschlag statt des gewohnten Skips. Die
  Meldung nennt die Datei, deren Entfernung den Skip zurueckbringt.
- Gleichstand gilt als stale. Zwei Schreibvorgaenge im selben Clock-Tick
  (oder auf einem Dateisystem mit grober mtime-Aufloesung) lassen sich
  nicht ordnen; die Regel preist den Fehler in die sichere Richtung - ein
  falsch "stale" kostet ein Rechtkompilieren, ein falsch "frisch" ein
  falsches Urteil. (`<=`, nachgetragen aus dem Cross-Family-Audit,
  Abschnitt 6.)
- Header sind ueberapproximiert: jeder Header in `src/native` zaehlt als
  Eingang jeder Uebersetzungseinheit. Ein falsch "stale" kostet ein
  Rechtkompilieren, ein falsch "frisch" ein falsches Urteil.
- Die Resource-Skripte werden per Muster gelesen (`#include "..."` und
  ICON-, RCDATA- und aehnliche Zeilen). Ein anders geschriebener Verweis auf
  eine Datei waere kein Eingang; heute erreicht das Muster jede eingebettete
  Datei.
- `build/bench/onnxruntime.dll` kopiert der Builder einmal und zaehlt nicht
  als Eingang.
- Die Build-Skripte selbst (Compiler-Flags, Defines) sind keine Eingaenge,
  und eine **geloeschte** Quelle macht kein Binary stale.
- Die Namenssuche der conftest ueberapproximiert: ein Testmodul, das ein
  Binary nur erwaehnt (Docstring, Pfad in einem Stub), wird ebenfalls
  bewacht und failt einmal, mit dem Rebuild-Befehl in der Meldung. Ein
  verpasstes Modul testete den Engine von gestern.
- Die conftest der Wurzel wird nur geladen, wenn pytest aus der Repo-Wurzel
  laeuft. Es gibt keine pytest-INI, die die Wurzel festlegt; CI ist davon
  nicht betroffen, der Workflow startet pytest aus der Wurzel und baut
  unmittelbar davor.
- Die Regel deckt die vier Gates und die Tests. **Weitere Skripte starten ein
  Build-Binary, ohne sie zu befragen** (Abschnitt 7).

## 3. Die Blindstellen-Suite: nur sagen, was gemessen wurde

Aussagen von `benchmarks/shared_blindspot_suite.py`, die der Messung nicht
standhielten, und ihr Jetzt-Zustand:

1. **"Ohne Lesung" war eine Vereinigung** (geteilte Blindstelle plus
   Fallback-und-unabhaengig). Damit stand der S16-Key als unlesbar im
   Bericht, obwohl der unabhaengige Leser ihn liest. Jetzt ist es der
   Schnitt aller **anwesenden** Leser, mindestens zwei. Ein Leser, der nicht
   gelaufen ist, zaehlt nicht: seine Abwesenheit darf die eigenen Luecken des
   verbleibenden Lesers nicht zur geteilten Blindstelle machen.
2. **Die Abschlusszeile zaehlte Unmessbares als "ohne Besitz".** Sie haelt
   vier Klassen auseinander: besessen (nativ `ENTFERNT` oder
   Referenz-Claim), nativer `LECK`, offen (die Referenz hat den Kasten
   gemessen und beansprucht nichts, die Engine urteilt nicht) und nicht
   messbar (kein Wahrheits-Kasten, kein Binary, kein Classifier). Ein Item,
   das nichts gemessen hat, ist kein offenes.
3. **Die Tinte wurde behauptet, nicht gelesen.** `befunde` vergibt `LECK`
   alike fuer Tinte, die in der geschriebenen Datei steht, und fuer einen
   Kasten, den keine Region erreichte und der nie Tinte trug. Jetzt traegt
   jedes Item seine gemessene stehende Tinte (`tinte`, in Pixeln), und die
   Abschlusszeile unterscheidet `Engine-LECK, Tinte steht` von
   `Engine-LECK ohne Tinte-Nachweis` (nur Bericht).
4. **"Report-only, Exit 0 immer".** Ein nativer `LECK` mit stehender Tinte
   auf einem Item ohne Lesung ist der einzige Ueberlebende, den kein OCR-Gate
   je sehen kann. Die Suite endet dafuer mit **Exit 1**.
5. **Text-Dubletten: das letzte Item gewann.** S19 traegt denselben Text
   zweimal; ein zerstoerter Zwilling konnte einen leckenden verdecken. Jetzt
   steht je Text die schlechteste Instanz, und die Zeile kommt einmal je Text.
6. **Abstuerze endeten auf Exit 1.** Jede Ausnahme und jeder misslungene
   `--dev-diag`-Lauf enden jetzt mit `[MESSFEHLER]` und **Exit 2**. Dasselbe
   gilt fuer eine unbekannte Szene, ein veraltetes Binary, ein verlangtes
   und fehlendes Binary (`--exe`, vorher `[NOTE]` und ein Fallback-Bericht
   mit Exit 0) und fuer `PRIVATESHOT_REQUIRE_INDEP_OCR=1` ohne RapidOCR
   (vorher Exit 1, jetzt Exit 2, bevor die Modelle laden - im Leak-Gate
   `leak_check_suite.py` ebenso).

Die reinen Leseseiten-Helfer (`item_match`, `unlesbar_fuer_alle`,
`blindstellen_befund`) liegen in `benchmarks/blindspot_lesung.py`; die Suite
ist wieder Orchestrierung und Bericht.

**Gemessen auf diesem Knoten** (Engine-Binary, RapidOCR vorhanden), Lauf der
Suite mit `--exe build/PrivateShot.exe`, Exit 0:

| Szene | erwartet | Fallback liest | nativ liest | geteilt unlesbar |
|---|---|---|---|---|
| S16 | 3 | 2 | 2 | 1 |
| S17 | 5 | 4 | 5 | 0 |
| S18 | 10 | 4 | 8 | 2 |
| S19 | 9 | 8 | 9 | 0 |
| S20 | 4 | 3 | 4 | 0 |
| S21 | 3 | 3 | 3 | 0 |
| C6 | 0 | 0 | 0 | 0 |

- `[Befund] 3 von 34 Items in der geteilten Blindstelle - weder Fallback-
  noch Native-Lesung sieht sie; davon liest der unabhaengige Leser 1, 2 sieht
  keine verfuegbare Lesung.`
- Die zwei sind die S18-Dateinamen. Je Item:
  `ohne-lesung-besitz 'Anna-Lena_Fuchs': nativ=ENTFERNT tinte=0
  referenz=REDACT` (der zweite Name ebenso).
- `[Ohne-Lesung-Besitz] 2 Items ohne Lesung: nativ 2/2 (Engine-REDACT + Tinte
  weg), referenz 2/2 (Flaechen-Claim des Referenz-Detektors, kein
  Tinte-Nachweis); ohne jeden Besitz: 0; Engine-LECK, Tinte steht: 0`
- Ohne `--exe` (Exit 0) ist die geteilte Blindstelle nicht messbar
  (eigener Befund-Satz, 10 von 34 Items sind nur die Fallback-Zahl). "Ohne
  Lesung" ist dann der Schnitt der zwei anwesenden Leser (Fallback und
  unabhaengig, hier 2 Items), nativ wird nicht geurteilt (`nativ -/2 (kein
  Binary)`), und die Leck-Spalte der Abschlusszeile sagt "Engine-LECK: nicht
  messbar (kein Binary)". Die Erklaerung der Spalte ("Engine-REDACT + Tinte
  weg") faellt mit dem Binary weg: sie nannte ein Urteil, das kein Engine
  gefaellt hatte.

Das sind Zahlen dieses Laufs auf diesem Knoten, keine Produktkonstanten. Die
Commit-Notiz von `77ff21d` nennt noch 3/3 und 3/3; mit dem Schnitt sind es 2
Items, weil der S16-Key vom unabhaengigen Leser gelesen wird.

**Bewusst nicht geaendert:** `app_capture_bewertung.befunde` gibt fuer nicht
verankerte Items nativ `UNLESBAR` (kein Urteil). Die Gate-Regel bleibt, wie
sie ist. Der Zustand "kein Classifier" der Abschlusszeile ist heute nicht
erreichbar, weil die Suite ohne Klassifikator-Gewichte schon beim Laden
abbricht; er bleibt als Absicherung stehen. Das native Benchmark in CI
urteilt ueber dieselbe `befunde`-Regel und faellt ueber **jeden** `LECK`,
auch ohne stehende Tinte; die Suite ist der Bericht, das Benchmark das Gate.

## 4. Pass II: das Label des Ueberlebenden ist deterministisch

`fuzzy_treffer` in `benchmarks/mbert_pass.py` lief ueber ein unsortiertes Set
bekannter Namen. Bei mehreren Nah-Treffern nannte der Bericht den, den die
Hash-Ordnung des Prozesses zuerst besuchte - dieselbe Datei konnte pro Lauf
einen anderen Ueberlebenden nennen. Jetzt gewinnt der exakte Name, danach der
alphabetisch erste Treffer.

**Verhaltensaenderung, bewusst:** ein exakter bekannter Name ist ab jeder
Laenge ein Treffer. Vorher galt fuer den kuerzeren von Wort und Name eine
Untergrenze von vier Zeichen, also war ein kurzer Name ("Kim") nie ein
Treffer, selbst wenn er unveraendert ueberlebt hatte. Ein Bruchstueck eines
laengeren Wortes bleibt ausgeschlossen.

**Am Korpus gemessen** (Export von `77ff21d` gegen den Arbeitsbaum, je fuenf
Hash-Seeds, Suite ohne `--exe`):

- 28 `pass2`-Zeilen je Lauf sind vor und nach identisch. Die
  Hash-Abhaengigkeit reproduziert am Korpus dieses Knotens **nicht** - kein
  Nah-Treffer mit mehreren Kandidaten; sie ist nur im Unit-Test bewiesen
  (drei Namensstaemme mit je 100 Kandidaten, gegen den alten Helfern unter
  zehn Seeds rot).
- Eine Zeile aendert sich: S16 `pass2-fund 'von' (per=1.0)` wird zu
  `pass2-person 'von' -> 'von' (per=1.0)`. `von` ist das Mittelwort des
  Korpus-Namens "Maximilian von Bergmann", drei Zeichen. Ein stehen
  gebliebenes Namensteil wird damit wie jeder andere Ueberlebende gemeldet,
  auch wenn das Teil allein nicht identifiziert.
- Beide Leak-Gates sind vom Lauf her unveraendert (Logzeilen identisch zu
  dem Lauf vor der Aenderung): in der geschriebenen Datei steht kein `von`
  mehr.

## 5. Verifiziert

- **Volle Suite im echten Baum: 790 gruen, 2 uebersprungen** (gegenueber
  `77ff21d`: 747 gruen, 2 uebersprungen). Die zwei Skips sind der
  Fringe-Test des Ink-Energy-Moduls, der auf Windows nicht fahrbar ist, weil
  das Korpus dort durch das echte GDI-ClearType rendert, und der optionale
  Deep-Scan-Test ohne lokal installiertes d1-Modell.
- **Jeder Commit fuer sich:** die vier Baeume im temporaeren Index gebaut,
  als Wegwerf-Repo exportiert und ohne Binaries getestet.

  | Commit | gruen | uebersprungen | rot |
  |---|---|---|---|
  | B Pass II | 698 | 52 | 1 |
  | A Frische-Regel | 720 | 53 | 1 |
  | C Blindstellen-Suite | 738 | 53 | 1 |
  | D Doku | 738 | 53 | 1 |

  Das eine Rot je Baum ist `test_public_hygiene::test_repository_history_is_clean`
  ueber den Wegwerf-Commit des Test-Repositories (Autorenadresse des Knotens,
  nicht die Repo-eigene) - ein Artefakt des Verfahrens. Die echten Commits
  tragen die Repo-Identitaet.
- `ruff check .` sauber, `mypy` sauber (39 Dateien), Hygiene-Gate 0 Funde -
  ueber den Arbeitsbaum und ueber die volle Historie mit den vier Commits.
- **Gates auf dem echten Baum** (Endstand):

| Gate | Exit | Ergebnis |
|---|---|---|
| `leak_check_suite.py --exe build/PrivateShot.exe` | 0 | jede REDACT-Markierung in der geschriebenen Datei zerstoert |
| `app_capture_native_benchmark.py` | 0 | S16 bis S21 PASS (Regionen 3/5/10/9/4/3), C6 PASS mit 0 Regionen |
| `app_capture_leak_suite.py` | 0 | leck=0, Fehlalarme=0 in allen Szenen; 4 Szenen `UNVOLLSTAENDIG` (bekannter ONNX-Lesegrenzen-Pfad) |
| `shared_blindspot_suite.py --exe build/PrivateShot.exe` | 0 | Abschnitt 3 |
| `shared_blindspot_suite.py` ohne `--exe` | 0 | Abschnitt 3 |
| `check_showcase_freshness.py` | 1 | alle vier PNGs im Drift, Umgebungsursache (unten) |
| `release_readiness.py` (voll, ohne `--skip-slow`, committeter Baum) | 1 | NO-GO ueber genau einen Punkt: den Showcase-Drift (Umgebungsursache, unten). Alle uebrigen Checks PASS, darunter Native Gates 8/8, Leak-Gate und "Binaries match the sources". Eine Warnung: der veroeffentlichte Tag `v3.0.0` traegt noch das alte Verhalten und gehoert in die Release-Notes |

- **Native Gates des Binaries:** 8 von 8 gruen (`--self-test`,
  `--test-export-policy`, `--test-ink-growth`, `--test-v2-workflow`,
  `--test-v3-annotations`, `--test-knowledge-pack`, `--test-file-guard`,
  `--test-diag-pipe`), zusammen 210 PASS, 0 FAIL. 14 importierte
  DLLs, 0 Netzwerk-DLLs in der Importtabelle.
- **Visual-Proof** (die vier Showcase-Renders dieses Knotens, im Bild
  gesehen): kein Kaeufer-Veto. Layout, Texte und Farben sind in Ordnung,
  Hell und Dunkel zeigen dieselben Ebenen, und das REVIEW-Item steht in
  allen drei Studio-Shots auf der Leinwand. Ein Schoenheitsfehler, der auch
  in den committeten PNGs steht: im Pipette-Screenshot sitzt der
  Pipette-Cursor auf den letzten beiden Buchstaben der
  Callout-Beschriftung (Abschnitt 7).
- **Showcase-Drift ist Umgebungsursache, kein UI-Unterschied:** die lokalen
  Renders sind auf diesem Knoten byte-stabil (zwei Laeufe, gleiche
  Pruefsumme) und von den committeten PNGs nur in Symbol-Glyphen verschieden
  - Chevrons, Kreisziffern, Haken, Pfeil- und Augen-Symbole - sowie in dem
  Versatz von ein bis zwei Pixeln, den ein breiterer oder schmalerer Glyph
  fuer den Text dahinter bedeutet. Buchstaben und Ziffern sind pixelgleich:
  1222 Pixel (0,09 %) je Studio-Shot in fuenf Clustern, 6450 Pixel (1,00 %)
  im Wissens-Hub in acht. Die Symbole stammen offenbar aus einer
  System-Schrift, die je Windows-Build anders aussieht. Die PNGs sind hier
  nicht ueberschrieben worden und muessen auf der Release-Maschine
  regeneriert werden (`check_showcase_freshness.py --update`).
- **Nicht lokal gefahren, nur in CI:** der Windows-Firewall-Outbound-Test.
  Er ist ein eigener Schritt des Windows-Jobs und in CI-Lauf 56 auf
  `b0ff179` `success`.

## 6. Review-Verfahren: Same-Family, dann Cross-Family

Auf dem Knoten der Abnahme-Etappe war nur eine Modellfamilie registriert.
Beide Reviews sind deshalb **Same-Family** aus je einem frischen Kontext,
mit strikter Trennung von Umsetzer und Reviewer (der Reviewer liest nur,
faehrt nichts und aendert nichts).

**Das Cross-Family-Gegen-Audit ist inzwischen erfolgt** (Etappe
`job-mxetgsqe-ac82a7`, SubQ, beide fremde Familien auf einem anderen
Knoten): einmal kalibriert (`subq-snap-latest`, sieben Ja/Nein-Gates) und
einmal als strukturierter Zehn-Punkte-Verdict (`subq-savant-1.4`,
reasoning minimal, ueber den vollstaendigen 109-kB-Code-Diff gegen
`b0ff179`). Kalibrierte Selbst-Vertrauenswerte: Secrets 0.030,
absolute Pfade 0.003, private IPs 0.002, KI-Artefakte 0.027,
Korrektheits-Rote-Fahnen 0.082, Test-Gaming 0.369 - keine Schwelle
ueberschritten.

Der Savant-Verdict ("Q4: fix A, B and D before merge") gegen die
Repo-Evidenz geprueft:

| Fund | Savant-Einwand | Verdict |
|---|---|---|
| A - `unlesbar_fuer_alle` liefert `[]` bei unter zwei anwesenden Lesern | eine anwesende Lesung, die ein Item nicht liest, sei trotzdem Blindstelle | **zurueckgewiesen.** Bewusstes Design: die eigene Fehlzahl jedes Readers steht separat im Bericht (Fallback-Spalte); die gemeinsame Kategorie ist per Definition der Schnitt. In der leckrelevanten Konfiguration (Binary vorhanden) sind immer mindestens zwei Leser anwesend - die Exit-1-Route ist davon nicht beruehrt |
| B - `LECK` ohne `tinte` endet auf Exit 0 | ungemessene Tinte muesse Exit 2 sein | **zurueckgewiesen.** `tinte` ist hier eine **gemessene** Null, nicht ungemessen: `befunde` vergibt `LECK` auch fuer einen Kasten, der nie Tinte trug, und `tinte` zaehlt die stehende Tinte in Pixeln. Ungemessen (kein Binary) heisst die Spalte ausdruecklich "nicht messbar", und das native Benchmark in CI faellt ueber **jeden** `LECK`, mit oder ohne Tinte (Abschnitt 3). Genau die Bedingung, unter der der Savant "report-apart" gelten lassen wollte ("tinte=False means measured-no-ink"), ist erfuellt |
| C - Exit-2-Neuzuordnung | zustimmend | bestaetigt |
| D - striktes `<` bei Gleichstand von mtimes | Gleichstand gelte als frisch, das sei die falsche Fehlerrichtung | **angenommen und behoben.** `stale()` vergleicht jetzt `<=`; gleichalte Dateien gelten als stale, `tests/test_build_bench_stale.py::test_equal_mtime_is_stale` pinnt es (Abschnitt 2) |
| E - mbert-Determinismus | zustimmend | bestaetigt |
| F - Exit-Codes nur gepinnt, wenn Tests jeden Pfad fahren | bedingt zustimmend | bestaetigt: die Tests pinnen jeden Pfad (`test_gate_exit_codes`, Suite-Tests, `test_release_readiness`) |

**Erstes Review (auf `77ff21d`):** 15 Befunde - 2 MAJOR, 8 MINOR, 5 NOTE -
alle als `local_patch` klassifiziert: kein architektonischer Rueckschlag,
kein Zuruecksetzen. Die MAJOR-Befunde betrafen die zwei Kernstuecke von
`77ff21d`, den Frische-Guard und die Aussagen der Blindstellen-Suite.

**Zweites Review** (unabhaengiger Kontext, statisch, auf dem gesamten Diff
dieser Etappe gegen `77ff21d`): 16 Befunde - 6 MINOR, 10 NOTE. Kein `REJECT:
AI-SLOP`, kein `phase_rollback`.

| Befund | Einordnung | Stand |
|---|---|---|
| MINOR 1 - die Besitzzeile zaehlte `LECK` als belegt, ohne Tinte zu messen | `local_patch` | `tinte` je Item gemessen, Exit 1 nur bei stehender Tinte (Abschnitt 3) |
| MINOR 2 - conftest-Docstring: Module, die ein Binary "fahren" | `local_patch` | "nennt", Ueberapproximation dokumentiert (Abschnitt 2) |
| MINOR 3 - Absturz und `--dev-diag`-Fehlschlag endeten auf Exit 1 | `local_patch` | `[MESSFEHLER]` + Exit 2 (Abschnitt 3) |
| MINOR 4 - drei Aussagen des Modul-Docstrings hielten nicht (Tinte bei jedem LECK, CI-Gate, letztes Item je Text) | `local_patch` | Docstring neu (Abschnitt 3) |
| MINOR 5 - der Determinismus-Test pruefte nichts; ein exakter kurzer Name war kein Treffer | `local_patch` | Test verschaerft, Regel geaendert, am Korpus gemessen (Abschnitt 4) |
| MINOR 6 - weitere Skripte starten ein Binary ohne die Frische-Regel | `architectural_ripple` | dokumentiert (Abschnitt 7) |
| NOTE 7 - das Muster der Resource-Skripte ist schmaler als die Sprache | Grenze | dokumentiert (Abschnitt 2) |
| NOTE 8 - `onnxruntime.dll` wird einmal kopiert, kein Eingang | Grenze | dokumentiert (Abschnitt 2) |
| NOTE 9 - der Release-Check urteilte nur die Kopie in `build/` | `local_patch` | jede Kopie im Baum, roter Test zuerst (Abschnitt 2) |
| NOTE 10 - der Zustand "kein Classifier" ist unerreichbar | Grenze | dokumentiert (Abschnitt 3) |
| NOTE 11 - Text-Dubletten: das letzte Item gewann | `local_patch` | schlechteste Instanz je Text (Abschnitt 3) |
| NOTE 12 - "(--exe fehlt)" im Befund-Satz | `local_patch` | entfernt |
| NOTE 13 - (a) Subprocess ohne Zeitgrenze, (b) bleibender `sys.path`-Eintrag, (c) Text-Pins | (a) `local_patch`, (b, c) Grenze | Zeitgrenze 180 s (Abschnitt 7) |
| NOTE 14 - fehlendes Binary und unbekannte Szene endeten auf Exit 1 | `local_patch` | Exit 2 in vier Gates, Tests (Abschnitt 2) |
| NOTE 15 - (a) Dateigroessen, (b) ungenutztes `DEFAULT_EXE`, (c) Modul in zwei Schreibweisen importiert | (b) `local_patch`, (a, c) Grenze | entfernt (Abschnitt 7) |
| NOTE 16 - "the builder would build again" | `local_patch` | "compile again" (Abschnitt 2) |

Zusaetzlich aus dem Selbst-Gegenlesen der Laeufe dieser Etappe (jeweils roter
Test zuerst, dann behoben): die Abschlusszeile ohne Binary nannte
"Engine-REDACT + Tinte weg"; der Release-Check meldete PASS, obwohl der
Installer nie gebaut worden war; ohne Binary endete die Leck-Spalte mit
"Tinte steht: 0". Es ist dasselbe Fehlerbild wie die MAJOR-Befunde des ersten
Reviews: eine Aussage, die wie ein Messergebnis aussieht, ohne dass die
Messung stattfand.

## 7. Offene Punkte fuer die naechste Welle

- **Cross-Family-Gegen-Audit: erledigt** (Abschnitt 6) - Rest: die beiden
  zurueckgewiesenen Savant-Funde A und B stehen als Design-Begruendung nur
  in dieser Note; ein Reviewer, der sie aendern will, liest zuerst
  Abschnitt 6 und den `befunde`-Docstring.
- **Launch-Kit Hygiene-Fix vor Merge (Roadmap-Pflicht):** der Branch
  `fleet/job-mxenfplj-99494f` traegt in `scripts/render_launch_visuals.py`
  Zeile 1 eine hart einkodierte `FONT_DIR` auf einem Windows-Systempfad -
  genau das Muster, das das Hygiene-Gate als `[PATH:win_user_or_drive_path]` meldet.
  Der Fix gehoert auf **jenen** Branch (die Datei existiert auf `main`
  nicht): den Font-Pfad nicht hart einkodieren, sondern aus einer
  Umgebungsvariablen lesen oder in `build/` cachen und die Datei so
  schreiben, dass der Gate-Lauf des Branches gruen endet. Erst danach
  mergen; der Scope-Fix dieser Etappe (Abschnitt 8) stellt sicher, dass
  der ungemergte Leak main-CI nicht mehr faerbt.
- **Ein Spawn-Helfer fuer alle Binary-Verbraucher (`architectural_ripple`,
  MINOR 6):** elf Skripte unter `benchmarks/` starten `bench_eval.exe` oder
  `PrivateShot.exe` aus `build/` - `--exe` mit Vorgabe oder fester Pfad -,
  ohne die Frische-Regel zu befragen (`category_policy_suite`,
  `deepscan_trigger_suite`, `hash_hardening_suite`, `ip_address_suite`,
  `lfm_background_suite`, `lfm_number_deepscan_suite`,
  `number_learning_suite`, `phone_fixture_suite`,
  `dev_50_entries_validation`, `heldout_eval`, `train_seed_knowledge`).
  `testkorpus/seiten.py` traegt eine zweite, eigene Frische-Regel samt
  Auto-Build (`testkorpus_eval.py` laeuft ueber sie). Zwei weitere bauen ihre
  eigene Kopie aus den Quellen (`deep_generalization_suite`,
  `torture/evaluate.py`) und linken sie gegen Objekte aus `build/`, die nach
  der Regel der Welle nicht geurteilt werden. Die saubere Loesung ist ein
  gemeinsamer Helfer, den alle nutzen - nicht zwoelf Einzelflecken.
- **Absturz auf Exit 1 im Leak-Gate und im nativen Benchmark:** ein
  misslungener `--dev-diag`-Lauf endet dort weiter auf Exit 1 (die Suite
  endet auf 2). Die heutigen Verbraucher werten beide Codes gleich, es kostet
  also kein falsches Gruen; der gemeinsame `main()`-Wrapper fuer alle Gates
  ist der naechste Schritt.
- **Showcase-PNGs** auf der Release-Maschine regenerieren; solange der Drift
  besteht, meldet `release_readiness.py` NO-GO. Dabei mitnehmen: im
  Pipette-Screenshot den Cursor von der Callout-Beschriftung nehmen
  (Proof 2 in `RunRenderStudioProof`). Nicht hier geaendert: das PNG wird
  nur auf der Release-Maschine referenzgetreu gerendert, und die
  Cursorposition steht im Engine-Source.
- **Dateigroessen (Bestand, nicht dieser Welle):**
  `benchmarks/leak_check_suite.py` (374 Zeilen) und `tests/test_mbert_pass.py`
  (376 Zeilen) liegen ueber der 300-Zeilen-Grenze. Die Gate-Tests der Welle
  liegen deshalb in eigener Datei (`tests/test_gate_exit_codes.py`).
- **Keine pytest-INI:** ausserhalb der Repo-Wurzel gestartete pytest-Laeufe
  laden den Frische-Guard nicht.
- **`shared_blindspot_suite.py` laeuft nicht in CI** (nur die Leak-Gates und
  das native Benchmark). Ein CI-Schritt waere die naechste Hartung.
- **Frische-Regel kennt keine Build-Skripte:** geaenderte Compiler-Flags oder
  Defines machen kein Binary stale.
- **Text-Pins statt Verhalten** in `tests/test_build_bench_stale.py`: die
  Tests lesen den Quelltext des Builders, `main()` wird nicht gefahren.
- **`scripts/release_tags.py`:** fehlt `git`, gilt die Faehigkeit als fehlt
  - fail-closed, aber die Meldung nennt das Falsche. Nicht geaendert.
- `v3.1.0` Release-Tag und Release-Notes (mit der v3.0.0-Offenlegung) bleiben
  `waiting_go` auf den Owner-Termin.

## 8. Etappe PR-Readiness (`job-mxetgsqe-ac82a7`, 08.12.2026)

Diese Etappe stellte den gepushten Stand merge-fertig Richtung `main`:

1. **CI auf `dd64769` beobachtet - und der Grund fuer Rot gefunden.** Der
   erste push-Run (Run 57) fiel ueber
   `[PATH:win_user_or_drive_path] git-history:scripts/render_launch_visuals.py:1`
   rot. Der Leak lebt **nur** auf dem ungemergten Launch-Branch
   `fleet/job-mxenfplj-99494f`; das Gate scannte aber `git log --all -p`
   und CI checkt mit `fetch-depth: 0` aus - damit hing das Urteil ueber
   `main` davon ab, welche Fleet-Branches zufaellig gepusht sind. Ein
   Leak auf einem ungemergten Branch faerbte main-CI, ohne je gemergt zu
   werden. **Behoben, nicht umgangen:** das Gate scannt jetzt die
   Ancestrie von HEAD (`git log HEAD -p` + Commit-Header von HEAD); ein
   Pull Request checkt seinen eigenen Head aus, also scheitert ein
   Leak-Branch weiterhin an der Merge-Grenze, wo es zaehlt.
   `tests/test_public_hygiene.py::test_history_scope_is_head_not_all_refs`
   beweist beide Richtungen auf einem Baum: alter Scope findet den
   Sibling-Leak, HEAD-Scope nicht, auf dem Sibling selbst weiterhin rot.
   `ci.yml` benennt den Scope im Schritt-Namen und checkt den PR-Head
   aus (`github.event.pull_request.head.sha`). Auf dem echten Baum
   gemessen: alter Scope 1 Treffer, neuer Scope PASS 0 Funde - mit dem
   Launch-Branch-Ref noch im Baum, also bewusst im alten Fehlerfall-Setup.
2. **Cross-Family-Gegen-Audit durchgefuehrt** (Abschnitt 6): kalibriert
   via `subq-snap-latest`, strukturierter Verdict via `subq-savant-1.4`.
   Vier Funde bestaetigt, zwei zurueckgewiesen (A, B) - mit Begruendung
   in Abschnitt 6 -, ein echter Fix daraus gebaut (D, Abschnitt 2).
3. **Merge-Ready-Marker:** `ruff` sauber, `mypy` sauber (39 Dateien),
   Hygiene-Gate PASS (0 Funde, working tree + HEAD history), volle Suite
   737 gruen / 57 skipped (Linux-Knoten; die Skips sind Windows-only-
   Tests und die nicht gefetchten Modell-Gewichte).
