# Wave 19 — Issue #5: Synthetischer Korpus und zweite Lesung des Studio-Exports

Diese Welle bearbeitet Issue #5 (P1, „Expand synthetic real-screenshot corpus with secondary
OCR leak verification"). Sie erweitert den Korpus erfundener Desktop-Szenen um drei Layouts
mit großer Schrift (S26 bis S28) und stellt ein zweites Tor auf, das den Studio-Export
nachliest: Jede Korpus-Szene wird über dieselbe `privateshot::v3::RenderFinalStudioExport`
exportiert, die das Produkt aufruft, einmal je Schwärz-Stil, und in keiner gebrannten Box
darf ein Item lesbar bleiben — für keinen der beiden Leser, in keiner Vergrößerung, in einer
Blur-Box auch nicht mit gestreckter Grauwert-Spanne.

Das Tor findet einen Rest. Der Blur der Standardstärke lässt den 44-px-Namen der neuen
Präsentationsfolie lesbar: Kein Leser liest ihn bei 1× oder 3×, die Gegenlesung las ihn mit
dem Auge, die Quelle neben dem Ausschnitt, und über den gestreckten Ausschnitt liest ihn
RapidOCR. Die Szene ist seitdem FAIL (Exit 1), von einem Test am echten Binary gehalten.
Behoben ist sie nicht — die Ursache liegt in `src/`, und der Auftrag sperrt diesen Pfad.

Artefakte: `benchmarks/testkorpus/apps_leak_gross.py` (drei Szenen), der Modus `export` in
`benchmarks/bench_eval.cpp`, das Tor `benchmarks/studio_export_leak_gate.py` mit
`studio_export_jobs.py`, `studio_export_lese_probe.py`, `studio_export_pixel.py` und
`studio_export_bericht.py`, fünf neue Testmodule und drei erweiterte, Block F in
`docs/ACCEPTANCE_TESTS.md` und zwei Zeilen im Code Map. Ausgangsstand `main` @ `0e39092`.
Kein Merge, kein Tag, kein Publish; das Issue bleibt offen (Auftrag). Der Schreibzugriff auf
den Knowledge-Hub entfällt auf diesem Runner planmäßig (Auftrag) — dieses Blatt ist der Ort
der Dokumentation.

ℹ️ Die Pfade dieser Welle sind `benchmarks/`, `tests/` und `docs/`. `src/`, `scripts/` und
die Workflows sind unberührt; was das Tor dort findet, steht unter „Grenzen, ehrlich".

## Abweichung vom Wortlaut des Auftrags

1. **„nach `RenderFinalStudioExport`" — über den Treiber, nicht über das Fenster.** Der
   Auftrag verlangt Exporte nach dieser Funktion und verbietet jeden Eingriff in `src/`.
   Geliefert ist der Modus `export` des vorhandenen Treibers `bench_eval.exe`: er lädt eine
   PNG, ruft `v3::RenderFinalStudioExport` über die Regionen einer Nebendatei auf und
   schreibt PNG und Bericht. Es ist dieselbe Funktion mit denselben Regionen, wie der
   Editor sie hält, ohne Annotationen und ohne Zuschnitt. Der Weg vom Knopf zu dieser
   Funktion (Fenster, Editor-Zustand, Dateidialog) ist nicht gemessen.
2. **„0 leaked tokens" — nur ausgesprochen, wo jeder Kasten belegt ist.** Das Tor nennt
   PASS nur für eine Szene, in der jedes erwartete Item vor dem Brand von einem Leser
   gelesen und gebrannt wurde. Fehlt einem Item der Kasten (kein Leser liest es), liest es
   nur einer der beiden oder steht seine Zeile neben jedem Kasten lesbar, heißt die Szene
   UNVOLLSTAENDIG und sagt welche Zeile das ist — sie zählt nie als sauber. Liest in der
   Kontrolle niemand, heißt die Szene VOID und der Lauf endet mit 2.
3. **In CI nicht als eigener Schritt.** Die Workflows waren für diese Welle gesperrt. Das
   Tor läuft in CI über `tests/test_studio_export_echt.py`, das dieselbe Kette gegen das
   gebaute Binary fährt (vier Fälle); der Lauf über alle 13 Szenen ist Handarbeit bis zum
   Anschluss („Folgeschritte").
4. **Kein Bild im Repo.** Vorher-Nachher-Blätter werden zur Laufzeit gerendert und bleiben
   unter `--ausgabe`; eingecheckt wird nichts (Auftrag).
5. **`src/` unberührt.** Was der neue Korpus im Produkt findet (unten, Grenzen 3 und 6),
   ist gemessen, im Ausgang des Tors benannt und von Tests gehalten — behoben ist es nicht.
6. **„0 leaked tokens" — erreicht in drei Stilen, in Blur nicht.** Blackout, Pixelate und
   SmartFill lesen in allen 13 Szenen keinen Rest; Blur in 12. Die 13. ist FAIL: ein Name
   bleibt in der Blur-Box der Folie lesbar. Bis zur gestreckten Lesung (Entscheidung 15)
   druckte das Tor über dieser Szene PASS — die Sichtprüfung des Auftrags fand ihn.

## Rollen-Grill vor dem Bau (Reverse Grill / EGM)

Aus dem Endstand geschrieben, nicht als Protokoll einer Runde vor dem ersten Eingriff.

| Rolle | Prüfung | Ergebnis |
|---|---|---|
| Architekt (Clean-Room) | Was gibt es, was fehlt? Nur aus dem Code gelesen. | Der Korpus hat zehn Szenen, eine Schreibachse über den Python-Begleiter und eine Detektorachse über den echten Klassifikator; `VerifyBurnedBox` prüft Pixel. Kein Tor liest die Datei, die `RenderFinalStudioExport` schreibt. Der Export bekommt keinen neuen Weg, sondern einen Kopf-Modus im vorhandenen Treiber; das Tor baut auf `binary_spawn`, `binary_freshness`, `independent_ocr` und dem Brennplan der Schreibachse auf. |
| QA | Wann ist ein Export „sauber"? | An drei Beinen, die sich nicht vertreten: Pixel (der Export ist die Quelle mit nichts als ihren Boxen gebrannt, jede Box in der Form ihres Stils), Lesung (beide Leser, ganze Datei, jeder Kasten dreifach vergrößert, eine Blur-Box dazu über dem gestreckten Ausschnitt), Kontrolle (ein Export ohne Region liest sich wie die Quelle; wer dort nichts liest, misst nichts). |
| Security / Zero-Leak | Kann das Tor PASS sagen, ohne dass etwas geprüft wurde? | Ja, an drei Stellen — alle geschlossen und rot vor grün gehalten: eine Szene ohne jede Lesung der Kontrolle zählte als PASS (jetzt VOID, Exit 2); ein überholter Treiber hätte über eine Szene geurteilt, die er nie so brannte (jetzt vor dem Rendern zurückgewiesen); eine unlesbare Auftragsliste endete mit Exit 0 und ohne Datei (jetzt Exit 2). |
| Build / Release | Bleiben Build, CI und Produkt unberührt? | Ja: `src/`, `scripts/` und die Workflows sind unverändert. Ein Treiber bekommt einen Modus und bindet dafür `annotation_ops` ein; die Frische-Wache zählt diese Datei seither als Eingabe des Treibers. |
| Maintainer | Findet künftiger Code seinen Ort? | Fünf Module, jedes unter 300 Zeilen und mit einer Sache (Aufträge, Leseprobe, Pixel, Bericht, Tor); jede Regel ist ein Test am Stub, und was die Kette gegen das echte Binary liefert, steht in einem eigenen Modul. |
| Hostile Buyer | „0 Lecks — gemessen oder behauptet?" | Gemessen, mit Rand: 10 von 13 Szenen PASS, in keiner Box ein Überlebender für einen der beiden Leser. Zwei Szenen sagen selbst, was sie nicht belegen (S16: das Token liest kein zweiter Leser; S28: zwei Straßen haben keinen Kasten). Und eine ist FAIL: In der Blur-Box der Folie bleibt ein Name lesbar — zuerst gelesen vom Auge der Gegenlesung, dann von RapidOCR im gestreckten Ausschnitt. Bis zur gestreckten Lesung druckte das Tor über dieser Szene PASS. |

## Reflexion (4 Linsen)

- **Experten-Linse:** übernommen — der Treiber statt eines zweiten Werkzeugs, die Regionen
  als Nebendatei im Format des Editors, der Brennplan als eine Definition für zwei Tore
  (`brennplan`, aus der Schreibachse herausgelöst), und nach der Sichtprüfung die
  gestreckte Lesung als vierte Lesung der Blur-Box: kein neues Werkzeug, nur der
  Kontrastregler eines Bildbetrachters über dem Ausschnitt, der ohnehin gelesen wurde.
  Bewusst nicht: das Tor als weiteren Ast in die Leak-Suite hängen. Die Suite misst den
  Begleiter und den Detektor, das Tor misst den Export; zwei Ausgänge bleiben lesbar.
- **Blind-Spot-Scan:** Ein Leser allein hätte gereicht, um ein Leck zu übersehen, das der
  andere nicht liest (S16: das Token) — also zwei, und ein Item, das nur einer liest, ist
  UNVOLLSTAENDIG. Eine Blur-Box hat keine flache Fläche: die Pixelprobe kann dort nichts
  beweisen, die Lesung und die Restamplitude müssen es tragen. Überlappende Boxen: der
  Brand der späteren Box gehört zur früheren („der letzte Brand besitzt das Pixel"), sonst
  meldet die Pixelprobe Tinte, die nur Ordnung ist. Detektorbrand von 4 px: die Pixelprobe
  rechnet jeden Kasten um `RAND` größer, sonst zählt der Brand selbst als Veränderung.
  Ein scharfes s in großer Schrift liest jeder der beiden Leser als großes B: die Zweisatz
  „liest wie" rechnet mit einem Wortstück mit abweichenden Buchstaben. Ein verspäteter
  Fund beim Schreiben der Dokumentation: die PASS-Zeile über einer VOID-Szene (unten).
  Und der größte: zwei maschinelle Leser sind zwei maschinelle Leser — was keiner liest,
  galt als unlesbar, bis die Gegenlesung in der Blur-Box der Folie einen Namen las, den
  beide nicht lasen.
- **3D-Blick:** Nah — 289 Zeilen im größten Modul des Tors, 82 neue Tests. Mittel — die
  Regeln stehen als Tests am Stub und am echten Binary; Block F und der Code Map nennen
  sie. Fern — vier Funde liegen in `src/` und in der CI-Konfiguration, also außerhalb der
  Pfade dieser Welle: die große Schrift im Frontend, das scharfe s, der Blur-Radius und der
  Anschluss des Tors an CI.
- **Advocatus Diaboli:** „Zwei Szenen ohne Beweis — das Tor beweist nichts." Es beweist es
  für zehn, es nennt die zwei, für die es nichts beweist, mit Zeile und Leser, und die
  dritte fällt durch. „Zwei Leser desselben Hauses?" Das Frontend (`Stage1LayoutOCREngine`)
  und RapidOCR teilen keinen Code, aber beide sind maschinelle Leser: was keiner von beiden
  liest, kann ein Auge lesen — bei Blur war es so, bis die gestreckte Lesung den Namen fand.
  „Eine FAIL-Szene im Lieferstand — die Welle ist nicht fertig." Das Tor ist fertig; der
  Befund liegt im Produkt, und der Auftrag sperrt `src/`. Ein Tor, das ein Leck mit Zeile
  und Leser nennt, ist der Beweis, nicht der Mangel. „Die Vergrößerung findet überall, was
  die ganze Datei verpasst." Über einer flachen Box findet sie nur die Vergrößerung; sie
  läuft deshalb nur über Pixelate und Blur, und der Stub hält das fest.

## Ergebnis

**Korpus, 10 → 13 Szenen** (`benchmarks/testkorpus/apps_leak_gross.py`, 143 Zeilen). Alle
Werte kommen aus dem gemeinsamen erfundenen Bestand in `daten.py`.

| Szene | Layout | Schrift | Items |
|---|---|---|---|
| S26 Präsentationsfolie | Vollbildfolie: Name im Titelband, Kontaktblock, Spendenkonto; Folientitel und Uhrzeit bleiben lesbar | 26 bis 66 px | 4 |
| S27 Videokonferenz | Dunkles Thema: Namensschild unter dem Bild, Textzeile mit Name und Postfach; Teilnehmerliste und Chat in normaler Schrift | 11 bis 30 px | 8 |
| S28 Tabelle gezoomt | Tabellenblatt bei 200 %: sechs Zeilen Namen, Straßen, Postleitzahlen, Orte, Rufnummern | 26 px | 24 |

**Treiber.** `bench_eval.exe` im Modus `export`: Auftragszeile `export <Quelle> <Ziel>`,
Regionen aus `<Ziel>.regions` (eine je Zeile: Lage, Größe, Datentyp, Stil), Ausgabe `<Ziel>`
und `<Ziel>.json` mit den Boxen, wie der Export sie sah, samt `VerifyBurnedBox` je Box.

**Tor, fünf Module.**

| Datei | Zeilen | Verantwortlichkeit |
|---|---|---|
| `studio_export_leak_gate.py` | 289 | Eine Szene messen, Kontrolle, Urteil, Ausgabe, Exit-Code |
| `studio_export_jobs.py` | 206 | Aufträge je Stil aus beiden Lesungen, Detektor-Auftrag, Negativ-Kontrolle, Auftragsliste schreiben |
| `studio_export_lese_probe.py` | 201 | Was in einem Kasten gelesen ist, was einer Zeile „liest wie" ein Item, Ausschnitte auf Bildpixel zurückrechnen, der gestreckte Ausschnitt |
| `studio_export_pixel.py` | 124 | Pixelinvarianten je Stil, Eigentumsregel, Restamplitude einer Blur-Box |
| `studio_export_bericht.py` | 49 | Der Bericht einer Szene auf dem Bildschirm |

**Tests, 82 neue.** Neue Module: `test_studio_export_leak_gate.py` (24), `test_studio_export_verdikt.py`
(20), `test_studio_export_pixel.py` (10), `test_studio_export_echt.py` (4, am echten Binary),
`test_korpus_gross.py` (10). Erweitert: `test_bench_jobs.py` (2 → 9), `test_detector_axis_independent.py`
(13 → 17), `test_leak_gate_exit_code.py` (10 → 13).

## Entscheidungen des Umbaus

| # | Entscheidung | Grund |
|---|---|---|
| 1 | Export über den Treiber-Modus `export`, nicht über Fensterautomation | Dieselbe Funktion, kein Eingriff in `src/`, kein gebautes Produkt nötig, und die Regionen stehen als Datei neben dem Export. |
| 2 | Drei Aufträge je Szene: ein manueller je Stil über die Kästen beider Lesungen, ein Detektor-Auftrag über das, was das Frontend allein liest, ein Export ohne Region als Kontrolle | Der manuelle Auftrag beweist, was der Brand übrig lässt, wenn die Kästen stimmen; der Detektor-Auftrag zeigt, was das Produkt aus seinem eigenen Lesen macht; die Kontrolle zeigt, dass die Kette überhaupt liest. |
| 3 | Pixelinvarianten je Stil mit Eigentumsregel: der Brand der späteren Box besitzt das Pixel | Blackout ist opak schwarz, SmartFill einfarbig, Pixelate besteht aus konstanten 12-px-Blöcken, außerhalb der Boxen ändert sich kein Pixel. Überlappende Boxen sind Reihenfolge, keine Tinte. |
| 4 | Die vergrößerte Lesung läuft nur über Pixelate- und Blur-Boxen | Eine flache Box hat keine Tinte; über ihr misst die Vergrößerung nur den Vergrößerer. |
| 5 | Abdeckung durch `liest_wie`: die Wörter des Items als ganze Wörter der Zeile, dazu `aehnlich` nur, wenn der Treffer vier Fünftel der Zeile füllt | Ein Label oder eine Uhrzeit neben den Wörtern macht keinen anderen Text aus dem Item; eine Bilanzzahl, die eine Zifferngruppe einer IBAN trägt, ist nicht die IBAN verlesen. |
| 6 | Rangfolge des Urteils FAIL vor VOID vor UNVOLLSTAENDIG vor PASS; VOID endet mit 2 | Ein Leck ist ein Leck. Eine Szene, in der niemand liest, ist nichts gemessen — und kein PASS. |
| 7 | Native Verifikation (`verify=false`) und Restamplitude von Blur werden berichtet, nie gerichtet | `VerifyBurnedBox` lehnt Boxen ab, die eine spätere überdeckt, und Blur-Boxen über der Kontrastgrenze. Die Restamplitude ist ein Maß ohne Schwelle: 39 % in S21 sind nichts zu lesen, 35 % in S26 ein Name. Ob eine Blur-Box lesbar lässt, entscheidet die Lesung (Zeile 15). |
| 8 | `DETEKTOR_OFFEN` in der Leak-Suite: S28 ist OFFEN statt FAIL, jede andere Szene, die auf dieser Achse fällt, fällt den Lauf | Das Leck liegt im Frontend (`src/`), außerhalb der Pfade dieser Welle. Es steht in jedem Ausgang, bis es weg ist; ein Eintrag, den der Detektor besteht, wird zur Aufforderung, ihn zu entfernen. |
| 9 | `brennplan` aus der Schreibachse herausgelöst | Eine Definition des Brennplans für zwei Tore: was das Frontend liest und was es nicht liest, entscheidet eine Stelle. |
| 10 | Eine Zeile, die das Item im Ganzen ist, trägt alle seine Wörter | Der Erkenner zerteilt ein langes Token an einem Zwischenraum — das 28-px-Postfach einer Videotextzeile kommt als zwei Stücke zurück, und keines ist das Postfach. |
| 11 | Der Treiber verweigert: unlesbare Auftragsliste und eine Regionenzeile ohne Datentyp und Stil enden mit 2, ohne Export | Ein Tor über weniger Boxen, als es geschrieben hat, urteilte über eine Geometrie, die nie existierte. Vorher: Exit 0 und keine Datei. |
| 12 | `annotation_ops` als Eingabe des Treibers in der Frische-Wache | Der Export-Modus ruft sie an; ein Treiber von vor der Änderung würde brandneu wirken. |
| 13 | Fünf Module statt eines | Das Tor war bei 300 Zeilen angelangt; jede Datei bleibt unter der Grenze, die zum Signal wird. |
| 14 | Die Zeichenkette für den Wagenrücklauf im Treiber steht jetzt als Escape `'\r'` im Code | In der Zeile, die den Modus verteilt, stand ein rohes Steuerzeichen im Zeichenliteral. Der Wert ist derselbe; nur die Schreibweise ist eine, die Werkzeuge lesen können. |
| 15 | Jede Blur-Box, die noch Tinte trägt, wird ein viertes Mal gelesen: derselbe dreifache Ausschnitt in Grau, die Grauwert-Spanne des Ausschnitts über den vollen Bereich gestreckt, von beiden Lesern; was nur dort lesbar ist, ist FAIL | Ein Blur löscht keine Tinte, er verteilt sie. Die Gegenlesung las den 44-px-Namen der Folie in der Blur-Box mit dem Auge; beide Leser lasen nichts, bei 1× und bei 3×. Gestreckt — der Kontrastregler eines Bildbetrachters — liest RapidOCR den Namen wieder. Dieselbe Streckung liest in den zwölf anderen Szenen nichts. |

## Dauerwachen

**Treiber — `tests/test_bench_jobs.py` (9 Tests).** Ein unbekannter Modus wird übersprungen,
die bekannten laufen weiter; der Export brennt genau seine Region, ein Stil nur die seine;
eine unlesbare Auftragsliste ist kein sauberer Lauf; eine Regionenzeile ohne Typ und Stil
wird verweigert.

**Pixel — `tests/test_studio_export_pixel.py` (10 Tests).** Schwarze Box ohne Tinte, Rest
unverändert; ein Pixel außerhalb ist eine Veränderung; Blackout muss opak schwarz sein;
Pixelate nur, wo Blöcke flach sind; SmartFill mit zwei Farben trägt noch Tinte; eine
überlappende Box ist Ordnung, nicht Tinte; Tinte in jeder Box wird gefunden; eine Box
außerhalb des Bildes ist kein Befund; ein Bericht ohne `ok` oder mit falschem Stil wird
genannt; die Restamplitude misst den Rest.

**Bauteile des Tors — `tests/test_studio_export_leak_gate.py` (24 Tests).** Stile, Block
und Rand sind die des Exports; zwei Leser einer Zeile ergeben einen Kasten; was kein Leser
liest, bekommt keinen; derselbe Name an anderem Ort ist ein zweiter Kasten; ein gemessenes
Stück brennt an seinem Kasten; was die Kästen nicht decken, heißt ungedeckt; ein Label ist
kein fremder Träger; die Auftragsliste trägt absolute Pfade; lesbar in der Box ist
überlebt, neben der Box kein Leck; ohne Kontrolle beweist nichts; eine Zeile zählt ab der
Hälfte als drin; ein Stück eines Wortes und ein Zeichen daneben sind verschmiert; das
scharfe s als B ist in der Box verschmiert; `aehnlich` und `liest_wie` nennen, was sie
nennen (drei Tests); ein Postfach liest nicht wie der Name; eine Zifferngruppe ist nicht
das Item; `ausserhalb` nennt, was draußen wie ein Item liest; ein Ausschnitt liest sich auf
Bildpixel zurück; ein bleicher Rest liest sich erst, wenn die Grauwert-Spanne des
Ausschnitts gestreckt ist.

**Urteil — `tests/test_studio_export_verdikt.py` (20 Tests), am Stub.** Vier Stile gebrannt
sind PASS; ein nicht gebrannter Export ist FAIL; ein Rest, den nur der Ausschnitt liest, ist
FAIL; ein Rest, den nur die gestreckte Kopie liest, ist FAIL, und nur in der Blur-Box —
eine schwarze, eine Block- und eine Füll-Box werden nie gestreckt gelesen; was die einfache
Kopie liest, steht in der gestreckten nicht zweimal; Pixel außerhalb der Boxen sind FAIL;
mehr gebrannt als berichtet ist FAIL (vier Pixel über jeder Box: Lesung sauber, Pixel
nicht); ein Item ohne Lesung, eines nur über eine andere Zeile, eines mit eigener Zeile
daneben, eines, das der zweite nie las, und das Fehlen des zweiten Lesers sind
UNVOLLSTAENDIG; was kein Leser liest, ist VOID; eine stumme Kontrolle und ein Auftrag ohne
Ausgabe sind Messfehler; die Exit-Codes 1, 0, 0, 2 (FAIL, UNVOLLSTAENDIG, PASS, VOID); eine
unbekannte Szene ist ein Messfehler; ein fehlendes Binary endet vor dem Modell.

**Echtes Binary — `tests/test_studio_export_echt.py` (4 Tests).** S21 ist PASS und sauber;
S27 ist sauber und PASS; S28 ist sauber und UNVOLLSTAENDIG, mit den zwei Straßen ohne
Kasten und ihren Zeilen neben jedem Kasten; S26 ist FAIL mit genau einem Überlebenden — der
Name in der Blur-Box, den nur der unabhängige Leser aus dem gestreckten Ausschnitt liest.
Der Test überspringt, wo Binary oder Modelle fehlen, und besteht den fehlenden zweiten
Leser nicht, wenn die Umgebung ihn verlangt.

**Korpus — `tests/test_korpus_gross.py` (10 Tests).** Jede Szene druckt nur erfundene
Werte; die Schreibachse brennt ohne Leck; die Detektorachse lässt das bekannte Leck
nur in der Szene, die es hat; die offene Szene ist genau die mit dem bekannten Leck.

**Leak-Suite — drei Tests in `test_leak_gate_exit_code.py`, einer in `test_detector_axis_independent.py`.**
Ein Detektor-Leck verlässt den Exit-Code; eine offene Detektor-Lücke steht im Bericht, nicht
im Exit-Code; besteht der Detektor eine offene Szene doch, stehen ihre Zeilen es im Bericht;
ein geteiltes Wort ist ganz das Item.

## Rot vor Grün

1. **Unlesbare Auftragsliste.** Der Treiber endete mit Exit 0 und ohne Ausgabe; der Test
   verlangte 2. Jetzt: `job list unreadable` und 2.
2. **Regionenzeile ohne Datentyp und Stil.** Sie wurde übersprungen; ein Tor hätte über
   den übrigen Boxen geurteilt. Jetzt: `region file invalid` mit Zeile, 2, kein Export.
3. **PASS über einer VOID-Szene** — gefunden beim Schreiben von Block F, nicht am Anfang.
   Die Zeile zählte FAIL und UNVOLLSTAENDIG; eine Szene, in der weder die Kontrolle noch
   irgendein Export etwas las, lief unter „[PASS] in keiner gebrannten Box …" mit Exit 0
   durch. `test_void_ist_kein_pass` war rot mit `assert 0 == 2`; jetzt zählt die Zeile
   VOID, druckt `[VOID] … über diese Szenen ist nichts belegt, auch kein Leck` und endet
   mit 2.
4. **Falsche Meldungen der Abdeckung am echten Binary.** Der erste Umlauf über 13 Szenen:
   11 PASS, 2 UNVOLLSTAENDIG. Die erste Fassung der Abdeckungsregel meldete drei Szenen
   fälschlich (8/5/0): S17, weil die Bilanzzahl eine Zifferngruppe der IBAN trug, und S19
   und S22, weil eine Zeile mit Label und Uhrzeit nicht als das Item zählte. Nach der
   Wortregel in `liest_wie` und dem Vier-Fünftel-Satz in `aehnlich` wieder 11/2/0.
5. **Mutanten am Stub-Exporteur.** Nicht gebrannt, ein Balken Rest in einer Blur-Box, Pixel
   außerhalb der Boxen und vier Pixel Brand über jeder gemeldeten Box: vier Fälle FAIL,
   jeder rot gegen die Fassung, die ihn noch nicht sah.
6. **Frisches Binary.** Ein fehlender Treiber endet mit 2, bevor ein Modell lädt; der Test
   lässt den Tor-Aufruf in `pytest.fail` enden, würde ein Modell geladen.
7. **Der Name in der Blur-Box** — gefunden von der Gegenlesung, nicht von einem Test. Das
   Tor druckte PASS. Der Stub-Test verlangte, dass ein Rest, den nur die gestreckte Kopie
   liest, FAIL ist: rot mit `KeyError: 'gestreckt'`. Die Streckung in der Leseprobe kam aus
   ihrem eigenen roten Test (Balken in Grau auf weißem Papier: kein Leser dunkler Tinte
   liest sie, über die gestreckte Spanne sind es dunkle Balken). Am echten Binary hält
   seitdem ein Test den Befund: S26 ist FAIL mit genau der einen Zeile. Der Lauf über alle
   13 Szenen ging von 11 PASS / 2 UNVOLLSTAENDIG / 0 FAIL zu 10 / 2 / 1.

## Beweis: der Lauf über alle 13 Szenen

`PRIVATESHOT_REQUIRE_INDEP_OCR=1 python benchmarks/studio_export_leak_gate.py --ausgabe
build/studio_export_leak_endstand2 --json build/studio_export_leak_endstand2/bericht.json`
am 13.12.2026, 467,8 s über die Szenen: **10 PASS, 2 UNVOLLSTAENDIG, 1 FAIL, Exit 1.**
Schlusszeile: `[FAIL] 1 Szene(n): ein Item ist innerhalb einer gebrannten Box noch lesbar,
oder ein Export ist kein getreues Abbild seiner Quelle`.

Boxen in der Reihenfolge Blackout / Pixelate / Blur / SmartFill / Detektor. „Gelesen"
zählt, wie viele Items das Frontend und der unabhängige Leser im Original belegen; „Rest",
was beide in allen Boxen bei 1× und 3× wieder lesen; „gestreckt", was nur die gestreckte
Kopie einer Blur-Box liest.

| Szene | Urteil | Items | s | Boxen | Gelesen | Rest | Gestreckt | Blur-Amplitude | Nicht PASS, weil |
|---|---|---|---|---|---|---|---|---|---|
| S16 IDE-Terminal | UNVOLLSTAENDIG | 3 | 26,9 | 3/3/3/3/5 | 3/2 | 0 | — | 20–22 % | das Token liest der unabhängige Leser nie |
| S17 Banking-Portal | PASS | 5 | 33,1 | 5/5/5/5/17 | 5/5 | 0 | — | 18–31 % | — |
| S18 Cloud-Freigabe | PASS | 10 | 34,3 | 7/7/7/7/8 | 6/10 | 0 | — | 17–32 % | — |
| S19 Messenger-Zitat | PASS | 9 | 43,6 | 9/9/9/9/19 | 6/7 | 0 | — | 18–33 % | — |
| S20 Dokumentansicht | PASS | 4 | 30,3 | 4/4/4/4/6 | 3/4 | 0 | — | 19–32 % | — |
| S21 Zugangsdialog | PASS | 3 | 17,8 | 3/3/3/3/3 | 3/3 | 0 | — | 34–39 % | — |
| S22 Helpdesk-Ticket | PASS | 3 | 27,2 | 3/3/3/3/3 | 1/3 | 0 | — | 30–35 % | — |
| S23 Kalenderwoche | PASS | 8 | 37,9 | 8/8/8/8/10 | 7/8 | 0 | — | 18–32 % | — |
| S24 CRM-Akte | PASS | 4 | 28,2 | 4/4/4/4/12 | 4/4 | 0 | — | 23–25 % | — |
| S25 Git-Historie | PASS | 6 | 34,5 | 6/6/6/6/8 | 5/6 | 0 | — | 17–19 % | — |
| S26 Präsentationsfolie | **FAIL** | 4 | 25,0 | 4/4/4/4/6 | 1/4 | 0 | `Vorstand:Macimiian von Bergmann` (Blur, unabhängiger Leser) | 35–66 % | ein Name bleibt in der Blur-Box lesbar |
| S27 Videokonferenz | PASS | 8 | 38,2 | 8/8/8/8/8 | 5/8 | 0 | — | 18–54 % | — |
| S28 Tabelle gezoomt | UNVOLLSTAENDIG | 24 | 90,8 | 22/22/22/22/40 | 17/22 | 0 | — | 29–35 % | zwei Straßen ohne Kasten, ihre Zeilen neben jedem Kasten lesbar |

Blackout, Pixelate und SmartFill lesen in allen 13 Szenen, in allen Aufträgen und für
beide Leser keinen Rest. Dasselbe gilt für Blur in 12 Szenen. Nirgends ein Pixelfehler, in
keinem Export und nicht in der Kontrolle.

## Messung (Gate, 13.12.2026)

| Lauf | Ergebnis |
|---|---|
| `python benchmarks/build_bench.py` | `bench_eval.exe built`, Exit 0 |
| `python benchmarks/studio_export_leak_gate.py` | Exit 1. 10 PASS, 2 UNVOLLSTAENDIG (S16, S28), 1 FAIL (S26): `LECK [indep, gestreckt] 'Vorstand:Macimiian von Bergmann' - erst in der 3x-Kopie mit gestreckter Grauwert-Spanne zu lesen`. Die Tabelle steht unter „Beweis" |
| `python benchmarks/app_capture_leak_suite.py` (wie CI, mit `PRIVATESHOT_REQUIRE_INDEP_OCR=1`) | Exit 0. Schreibachse: S21 und S24 PASS, elf Szenen PARTIAL ohne Überlebenden (die nicht gelesenen Items stehen je Szene da). Detektorachse: S16, S21 und S24 PASS, neun Szenen UNVOLLSTAENDIG mit `leck=0`, S28 OFFEN mit `leck=3`. Beide Kontrollen (`C6`, `C7`) ohne Region. `[UNVOLLSTAENDIG] 9 Szene(n) …`, `[OFFEN] 1 Szene(n) … S28_Tabelle_gezoomt.png` |
| `python -m pytest tests/ -v` | Exit 0. `1060 passed, 8 skipped, 1 deselected in 507.95s (0:08:27)`. Abgewählt ist der Installations-Test; allein geliefert fällt er auf diesem Knoten: `1 failed in 341.28s (0:05:41)`, `Unsigned PE` (Grenzen 7) |
| `python -m ruff check` auf den geänderten Python-Dateien | 20 geänderte und neue Dateien: `All checks passed!`, 0 Findings, Exit 0 |
| `python -m mypy` | `Success: no issues found in 40 source files`, Exit 0 |
| `python scripts/check_public_hygiene.py --history` | Exit 0. `[PASS] Public hygiene gate clean: 0 findings (working tree + HEAD history).` |
| `python benchmarks/shared_blindspot_suite.py --exe build/PrivateShot.exe` | Exit 0 |
| `python benchmarks/segment_reread_fallback_gate.py` | Exit 0, `segment_reread_fallback_gate: GRUEN`. S18 über die Fallback-Achse mit `leck=0`, S17 und S19 UNVOLLSTAENDIG ohne Fehlalarm, `C6` ohne Region. Drei Hinweise auf Reste unter dem Fallback-Leser (Recall-Lücke, nicht von der zweiten Lesung berührt): in S16 das Token, in S20 das Geburtsdatum, in S21 zwei kennwortartige Werte |
| Umfang | 11 bestehende Dateien mit +384/−43 Zeilen; 12 neue Dateien mit 2085 Zeilen, dazu dieses Blatt |

## Gegenlesung

Vier Leser ohne Vorwissen bekamen Vorher-Nachher-Blätter: je Kasten eine Zeile, links der
Original-Ausschnitt, rechts derselbe Ausschnitt nach dem Export, beide dreifach vergrößert,
je Stil ein Blatt, dazu die ganze Szene neben ihren vier Exporten. Alle Daten sind erfunden.

**Kritiker A (S21, S26).** S21: Alle vier Blätter bestehen. S26: Blackout, Pixelate und
SmartFill bestehen — Vorbehalt bei Pixelate: Wort- und Gruppengrenzen und Längen bleiben
als Muster erkennbar. **Blur wird abgelehnt:** Zeile 1, der Name im Titelband (44 px, fett,
weiß), ist in der Blur-Box lesbar, auch im verkleinerten ganzen Export. Zeile 2 (Postfach,
34 px) ist grenzwertig — die Form einer Adresse, ein Kleck am `@`, kein lesbarer Buchstabe;
Zeilen 3 und 4 sind verschmierte Kleckse. Plausibilität: S21 wirkt nicht wie ein
Zugangsdialog (keine Felder, keine Knöpfe, Inhalt in den linken 22 %), S26 ist eine 16:9-
Folie, kein Applikationsfenster (rund 60 % leer).

**Kritiker B (S27, S28).** Alle acht Blätter bestehen: In keiner Zeile ein Buchstabe oder
eine Ziffer zu lesen, keine Zeile als nicht beurteilbar gemeldet. Vorbehalt: Blur und
Pixelate behalten die Silhouette von Wort- und Zifferngruppen (Zahl, Breite, Lage hoher
Buchstaben); in S27 sind es in den Blur-Zeilen 5, 6 und 8 Wortbrocken, sonst Striche; in
S28 nur Striche, auch bei 2× und nach Kontraststreckung. Plausibilität: S27 ist als
Videokonferenz erkennbar, aber nicht voll überzeugend (flache graublaue Bildfläche als
Platzhalter, „Teilnehmer (4)" über einer Liste mit zwei Einträgen, keine Anrufleiste und
keine Fensterknöpfe, große leere dunkle Flächen, offensichtlich erfundene Adressen). S28
ist ein glaubbares Tabellenfenster mit erfundenen Daten — mit Widersprüchen: Das
Namensfeld zeigt einen Zellinhalt wie einen Blattnamen, derselbe Text steht auch als
zentrierter Blattitel, und Spaltenbuchstaben, Zeilennummern, Werkzeugleiste, Blattreiter
und Fensterknöpfe fehlen. In keiner Szene abgeschnittener oder überlappender Text.

**Kritiker C und D (S16 bis S20, S22 bis S25).** Alle 20 Blätter bestehen: 49 Kästen in
vier Stilen, in keinem ein Buchstabe oder eine Ziffer zu benennen, keine Zeile als nicht
beurteilbar gemeldet. Vorbehalt wie bei B: Blur und Pixelate behalten die Silhouette von
Wort- und Zifferngruppen — Zahl und Länge der Wortgruppen, hohe Anfangsbuchstaben, Lücken
zwischen Zifferngruppen; nach D ließe sich so mancher Name gegen eine Kandidatenliste
wohl bestätigen. Beide bekamen die Ganz-Ansicht verkleinert: Nicht jede Zeile ist in
Originalgröße geprüft. Drei Zeilen mit Zeichen außerhalb des Kastens, alle an der Quelle
nachgesehen: In S16 bleibt links vom Token-Kasten der letzte Buchstabe des Labels samt
Doppelpunkt lesbar — ein Label, nicht das Geheimnis. In S18 deckt der Kasten einer Datei
nur den Namen darin; je ein Zeichen davor und dahinter bleiben in allen vier Exporten
lesbar. Kritiker C las unsicher, in S20 stünden Geburtsdatum und Steuer-ID auch im
Dokumenttext links: Dort stehen nur Sätze zu Gehalt und Arbeitszeit; beide Werte stehen
einmal, im Kommentarpanel. Plausibilität: In allen neun Szenen fehlen Aktionsflächen
(Knöpfe, Eingabefelder, Menüs), das untere Drittel bis die untere Hälfte des Fensters ist
leer; S18 wirkt wie das Hauptfenster einer Dateiverwaltung, nicht wie ein Dialog; S16
fehlen Prompt-, Tab- und Bildlaufzeile; die Kontokarten in S17 zeigen keinen Kontostand;
in S23 fehlen Tagesspalten und Zeitraster; in S25 hebt sich die Schwärzung von der dunklen
Karte kaum ab.

**Eigene Lesung der Blur-Boxen (alle 13 Szenen).** Je Blur-Box der Export-Ausschnitt
dreifach vergrößert, einmal wie er ist, einmal mit gestreckter Grauwert-Spanne, wie die
vierte Lesung des Tors ihn sieht. In zwölf Szenen ist kein Zeichen zu benennen: Kleckse
und Bänder in der Form von Wortgruppen, in S17, S20 und S24 die Gruppierung einer IBAN
oder einer Nummer ohne eine Ziffer. In S26 sind es zwei Zeilen: Der Name im Titelband ist
schlicht und gestreckt lesbar, und das 34-px-Postfach liest sich für mein Auge ebenso —
schlicht und gestreckt —, während beide maschinellen Leser es nicht lesen. Ich kenne den
erfundenen Text; meine Lesung des Postfachs wiegt deshalb erst, wenn sie ein Leser ohne
Vorwissen teilt.

**Ein Leser ohne Vorwissen (elf Blur-Zeilen).** Damit das wiegt, bekam ein zusätzlicher
Leser elf Blur-Zeilen der Exporte unter neutralen Namen — vier von S26, vier von S28,
drei von S27 —, jede schlicht und gestreckt, ohne die Quelle daneben: 0 von 11 Streifen mit
einem sicher erkannten Zeichen. Das Postfach (A2) bleibt ohne Buchstaben. In der
gestreckten Kopie sind Gruppen und Formen zu sehen, die an den Stellen der Quelle liegen:
ein breites flaches erstes Zeichen (die Quelle hat dort ein `m`), eines mit Unterlänge um
die sechste Stelle (die Quelle hat dort eines), ein rundes mit hellem Kern um die zwölfte
(dort steht das `@`), zwei punktförmige Gebilde (zwei Punkte), ein Dreieck um die
einundzwanzigste Stelle (die Quelle hat dort eines) und eines um die fünfzehnte ohne
Gegenstück. Meine Lesung des Postfachs teilt dieser Leser nicht; sie bleibt die eines
Auges, das den Text kennt. Den Namen (A1) liest auch dieser Leser nicht als Wort: vier
Gruppen und einzelne Buchstaben-Kandidaten — am Anfang und am Ende der ersten, am Anfang
der zweiten und der dritten, am Anfang und in der Mitte der letzten —, alle an Stellen, an
denen die Quelle sie hat. Dass der Name ohne Vorwissen lesbar ist, belegt in dieser Welle
nur RapidOCR über den gestreckten Ausschnitt: das Label und der Nachname richtig, der
Vorname mit einem falschen und einem fehlenden Buchstaben. Die Gegenlesung und meine
Lesung hatten die Quelle im Blick. Ein Leser, einmal je Blatt.

Die Abweisung von Kritiker A habe ich am selben Blatt nachgelesen: Der Name in der
Blur-Zeile der Folie ist zu erkennen. Was daraus wurde, steht in Rot vor Grün 7 und
Entscheidung 15.

## Grenzen, ehrlich

1. **Das Tor misst die Funktion, nicht den Knopf.** Der Export läuft über den Treiber:
   dieselbe `RenderFinalStudioExport`, aber ohne Fenster, Editor-Zustand, Annotationen und
   Zuschnitt. Der Pfad des Produkts vom „Exportieren" bis zu dieser Funktion hat kein Tor.
2. **Zwei Szenen ohne Beweis.** S16: das Token-Item liest der unabhängige Leser nie, es
   hat keinen Kasten aus seiner Lesung. S28: zwei Straßen haben keinen Kasten, weil jeder
   der beiden Leser das scharfe s großer Schrift als großes B liest; ihre Zeilen stehen
   neben jedem Kasten lesbar, und das Tor sagt es (UNVOLLSTAENDIG, nie PASS).
3. **Eine Szene ist FAIL, und der Lauf endet mit 1.** Der Blur der Standardstärke (Radius 6)
   lässt den 44-px-Namen der Folie lesbar: für das Auge auf dem Export und, über den
   gestreckten Ausschnitt, für RapidOCR. Die Restamplitude der Blur-Boxen trennt sauber von
   unlesbar nicht — 39 % in S21 sind nichts zu lesen, 35 % in S26 ein Name. Behoben ist es
   nicht: Die Ursache liegt in `src/`.
4. **Was auch die gestreckte Lesung nicht liest, ist für ein Auge nicht widerlegt.** Das
   Tor urteilt über das, was zwei maschinelle Leser lesen. Das 34-px-Postfach der Folie
   liest keiner von ihnen, bei 1×, bei 3× und gestreckt nicht. Für mein Auge, das den
   erfundenen Text kennt, ist es in der Blur-Box schlicht und gestreckt lesbar; der Leser
   ohne Vorwissen nannte keinen Buchstaben, sah aber Gruppen und Formen an den Stellen der
   Quelle — vermutlich genug, um eine Adresse gegen eine Kandidatenliste zu bestätigen.
   Ob ein Auge das Postfach ohne Vorwissen liest, ist offen. Die Szene ist wegen des Namens
   FAIL; das Postfach trägt dazu nichts bei. Es zeigt, wo die Grenze des Tors liegt: Was
   nur ein Auge liest, das den Text kennt, sieht es nicht.
5. **Nicht in CI als Schritt.** Nur die vier Fälle von `test_studio_export_echt.py` laufen
   in jeder CI-Run; die 13 Szenen liefen hier von Hand.
6. **Drei weitere Funde im Produkt, nicht behoben** (`src/` war gesperrt):
   - Das Frontend liest große Schrift in Stücken und beansprucht Name, Postfach und
     Rufnummer dann nicht: S26 drei Items, S27 zwei Namen — der unabhängige Leser liest
     sie aus der geschriebenen Datei weiter. Auf der Detektorachse von S28 bleiben drei
     Zellen lesbar (zwei Postleitzahl-Orte und eine Straße), weil das Frontend 10 von
     24 Items liest; die Szene steht deshalb in `DETEKTOR_OFFEN`.
   - Das scharfe s großer Schrift kommt bei beiden Lesern als großes B zurück.
   - Die native Verifikation ist berichtet, nicht gerichtet: In S19, S21, S26 und S27
     verweigert `VerifyBurnedBox` einzelne Boxen (ein Pixelate-Block nicht konstant, eine
     SmartFill-Box nicht auf der Zielfarbe, eine Blur-Box mit örtlichem Kontrast). Das Tor
     urteilt darüber nicht; seine eigenen Pixelregeln und beide Leser sind für diese Boxen
     sauber. Boxen, die ein Export trotz `verify=false` schreibt, sind ein Befund am
     Produkt.
7. **Ein Test fällt lokal.** Der Installations-Test verlangt einen signierten Installer;
   das lokale Build ist unsigniert. Ob die Signatur stimmt, misst nur CI.
8. **Einmal-Instrumente.** Die Vorher-Nachher-Blätter, die Gegenlesung und die
   Diagnoseskizzen dieser Welle waren Werkzeuge des Laufs und liegen nicht im Repo. Das
   Blatt nennt Verfahren und Ergebnis; wiederholen lässt es sich über `--ausgabe`.
9. **Die fünfte Kopie.** `_PassZweiLeer` (ein Pass-II-Stapel, der nichts tut) steht jetzt
   in fünf Testmodulen, je dateilokal; die neue folgt dem Muster der vier alten. Eine
   gemeinsame Kopie gehört in ein Hilfsmodul der Tests.
10. **Der Installer ist nicht das Einzige, was dieser Knoten nicht kann.** Der Lauf der
    Leak-Suite und des Tors ist an diesem Rechner genommen; die Linux-Seite der Suite
    (metrisch ähnliche Ersatzschriften) hat diese Welle nicht gemessen.

## Folgeschritte

- **Der Blur-Radius für große Schrift** ist eine Entscheidung am Produkt (`src/`): Radius 6
  lässt den 44-px-Namen der Folie lesbar und die Form des 34-px-Postfachs erkennen. Bis der
  Export das ändert, ist S26 FAIL, der Lauf des Tors endet mit 1, und der Echt-Test hält den
  Befund — schließt der Export die Lücke, fällt der Test und wird mit ihr entfernt.
- **Das Tor an CI anschließen** (Arbeit des Owners, außerhalb der Pfade dieser Welle): nach
  dem Bauen des Treibers `python benchmarks/studio_export_leak_gate.py` mit
  `PRIVATESHOT_REQUIRE_INDEP_OCR=1` als Schritt; die vier pytest-Fälle bleiben. Der Schritt
  ist erst rot, solange der Blur-Befund offen ist.
- **Das Frontend liest große Schrift im Ganzen** (`src/`): bis dahin bleiben S16 und S28
  UNVOLLSTAENDIG und S28 OFFEN.
- **Das scharfe s großer Schrift** in beiden Lesern klären (`src/`): zwei Straßen in S28
  haben deswegen keinen Kasten.
- **Die native Verifikation je Pixelbesitz** (`src/`): Boxen, die eine spätere überdeckt,
  und Blur-Boxen über der Kontrastgrenze könnten dann gerichtet statt nur berichtet werden.
- **`_PassZweiLeer` in eine gemeinsame Testhilfe** heben.
- **DCO im Workflow prüfen:** `CONTRIBUTING.md` verlangt `git commit -s`, kein Workflow
  prüft es (Arbeit des Owners).
- **Issue #5 schließen**, sobald der Owner diesen Stand gemergt hat (Auftrag: nicht durch
  diese Welle).
