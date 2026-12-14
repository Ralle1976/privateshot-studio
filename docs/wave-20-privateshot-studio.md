# Wave 20 — Issue #5: Der Standard-Blur-Radius folgt der Höhe seiner Box

Diese Welle schließt den Befund, den das Tor der Welle 19 hielt
(`docs/wave-19-privateshot-studio.md`, „Beweis" und „Grenzen, ehrlich"): Der Blur der
Standardstärke lässt den 44-px-Namen der Präsentationsfolie (S26) in seiner 58-px-Box
lesbar — im gestreckten Ausschnitt für RapidOCR (`Vorstand:Macimiian von Bergmann`) und in
der 3×-Kopie für das Auge. Die Ursache ist eine Zeile: `kDefaultBlurRadius = 6` war der
Radius jeder Box, gleich welcher Höhe. Sechs Pixel sind der Blur einer Zeile
Nutzeroberflächen-Schrift mit ihrem Überstand; in einer Box von 58 px lässt er den
Buchstabenrhythmus eines 44-px-Namens stehen.

Die Korrektur: Der Standard-Radius ist die Hälfte der Höhe der Box, abgerundet und nie
unter 6 — 6 bis zu einer Box von 13 px, 7 ab 14 px. Der Name der Folie brennt mit Radius 29
statt 6. Das Tor über alle 13 Szenen geht von 10 PASS / 2 UNVOLLSTAENDIG / 1 FAIL (Exit 1)
zu 11 PASS / 2 UNVOLLSTAENDIG / 0 FAIL (Exit 0). Die zwei UNVOLLSTAENDIG sind dieselben wie
in Welle 19 und liegen an den Lesern und den Kästen, nicht am Blur.

Artefakte: `src/native/redaction_ops.cpp` und `.h` (die Regel und das erste Fenster einer
Blur-Linie), der Selbsttest `src/native/blur_scale_selftest.cpp` und `.h` mit dem Kopf-Modus
`--test-blur-scale` in `src/native/main_win32.cpp`, `build_native.py` (baut den Selbsttest
und fährt ihn), das Release-Tor (`scripts/release_checks.py`, `scripts/release_tags.py`),
Dokumentstrings in drei Modulen unter `benchmarks/`, vier Testmodule, Block F in
`docs/ACCEPTANCE_TESTS.md`, `docs/RELEASE-CHECKLIST.md`, der Code Map, eine Zeile im
`README.md`, der Eintrag im `CHANGELOG.md` und eine Zeile unter `docs/launch/`.
Ausgangsstand `main` @ `8d4f1a7`. Kein Merge, kein Tag, kein Publish (Auftrag). Der
Schreibzugriff auf den Knowledge-Hub entfällt auf diesem Runner planmäßig (Auftrag) — dieses
Blatt ist der Ort der Dokumentation.

ℹ️ Die Pfade dieser Welle sind `src/native/`, `build_native.py`, `scripts/release_*`, drei
Dokumentstrings unter `benchmarks/`, `tests/` und `docs/`. `.github/` ist unberührt
(Auftrag); CI bekommt den Selbsttest über `build_native.py`, das es ohnehin aufruft.

## Abweichung vom Wortlaut des Auftrags

1. **„0 FAILs across all 13 scenes" — erreicht, mit zwei Szenen, die nicht PASS sind.**
   S16 und S28 sind seit Welle 19 UNVOLLSTAENDIG und bleiben es: In S16 liest der
   unabhängige Leser das Token nie (ihm fehlt der Kasten), in S28 haben zwei Straßen
   keinen Kasten, weil jeder der beiden Leser das scharfe ß großer Schrift als großes B
   liest. Beides liegt an den Lesern und an den Kästen, nicht am Blur; das Tor sagt es in
   jedem Lauf (UNVOLLSTAENDIG, nie PASS), und Exit 0 heißt nur: kein Leck in einer Box.
2. **„Rebuild native binaries (… 0 compiler warnings, zero_network_dlls: true)" — ohne
   Signatur.** `python build_native.py` kompiliert und linkt mit 0 Warnungen und endet dann
   am Signatur-Schritt: In der Agenten-Shell dieses Knotens gibt es kein Zertifikat
   (`SignTool Error: No certificates were found that met all the given criteria.`). Die
   Signatur ist bewusst nicht umgangen. Die Schritte nach ihr — die Prüfung der
   Importtabelle und die 14 nativen Aufrufe des Baus — die Ressourcen-Anzeige und 13
   Selbsttests, den neuen mit eingeschlossen — sind von Hand wiederholt worden („Messung");
   ein Installer ist nicht gebaut, die Tests am Installer überspringen deshalb.
3. **„box height / text scale" — die Höhe der Box, keine geschätzte Textgröße.** Das
   Rechteck eines Lesers ist eine Schätzung (so steht es im Code), die Höhe der Box ist,
   was der Brand wirklich hat. Der Radius liest die Höhe der abgeschnittenen Box — die,
   die gebrannt wird („Entscheidungen" 2). Kein Stellenrad, keine zweite Regel.
4. **Mehr Dokumentation als die zwei genannten Dateien.** Der Auftrag nennt dieses Blatt
   und `docs/ACCEPTANCE_TESTS.md`. Dazu kamen die Dokumentstrings dreier Module unter
   `benchmarks/`, die den Stand nach der Korrektur beschreiben, ferner
   `docs/RELEASE-CHECKLIST.md` (bekannter Stand der veröffentlichten Tags, die menschlichen
   Schritte 3 und 4), `CHANGELOG.md`, eine Zeile im `README.md`, drei im Code Map und eine
   unter `docs/launch/`: Beide veröffentlichten Tags tragen den Befund, und das Release-Tor
   vergleicht die Version in `README.md` und `CHANGELOG.md` — die Texte nennen den neuen
   Stand, sonst sprächen sie von einem Release, der die Korrektur nicht hat.

## Rollen-Grill vor dem Bau (Reverse Grill / EGM)

Aus dem Endstand geschrieben, nicht als Protokoll einer Runde vor dem ersten Eingriff.

| Rolle | Prüfung | Ergebnis |
|---|---|---|
| Architekt (Clean-Room) | Wie würde ich es bauen, wenn ich nur das Verhalten kenne? | Ein Blur ist ein gleitender Mittelwert über 2r+1 Pixel. Drei Zeilen: Radius aus der Höhe, Boden 6, ein Aufrufer. Kein Texterkennen, kein Stellenrad |
| QA | Woran sieht ein Test, dass der Radius der Höhe folgt — ohne die Formel zu wiederholen? | Am Pixel: Eine Box von 13 px brennt pixelgleich wie mit 6; der Balkenrhythmus in einer 58-px-Box geht von 119 auf 3 Graustufen zurück; der Zwilling `PlainBlur` rechnet den Mittelwert selbst; am echten Export liest keiner der zwei Leser den Namen |
| Security / Zero-Leak | Kann das Tor PASS sagen, ohne dass etwas geprüft wurde? | Ja, an zwei Stellen. Die native Verifikation besteht Boxen, in denen die gestreckte Lesung bei Radius 6 den Namen las (21 Schriftarten: überall `verify=0`) — sie ist ein Bericht, das Urteil lesen die zwei Leser. Und die veröffentlichten Tags tragen das Leck — ein Tag ohne den vierten Marker blockiert das Release-Tor |
| Build / Release | Bekommt CI den Selbsttest, ohne dass `.github/` angefasst wird? | Ja: `build_native.py` baut und fährt ihn, das Release-Tor kennt ihn als 13. native Prüfung (vorher zwölf). Die Signatur geht aus der Agenten-Shell nicht; die Schritte danach sind von Hand wiederholt und als Grenze genannt |
| Maintainer | Wo liegt die Wahrheit, und wie viele Stellen muss man anfassen, um sie zu ändern? | Eine Funktion, eine Konstante. Der Selbsttest bekam ein eigenes Modul, weil `redaction_ops.cpp` schon über der Grenze liegt. Die Kosten des gleitenden Fensters waren ein Blind Spot — gemessen und geschlossen |
| Hostile Buyer | Was bleibt lesbar, und was kann ich gegen einen Käufer nicht behaupten? | Die Silhouette einer Wortgruppe bleibt (ein Blur verteilt Tinte, er löscht sie nicht); ein Kasten ohne Rand über einer Zeile ohne Unterlängen behält 8 bis 13 Graustufen; S16 und S28 sind nicht für jedes Item belegt |

## Reflexion (4 Linsen)

- **Experten-Linse:** Eine Funktion (`BlurRadius`) hält die Wahrheit, ein Aufrufer
  (`BlurBox`) liest sie. Die einfacheren Alternativen waren schlechter: die Textgröße des
  Detektors ist eine Schätzung, und die Tintenhöhe je Box kostet einen Lauf über die Box und
  versagt an einer Box ohne Tinte. Die Boxhöhe ist da, bevor gebrannt wird.
- **Blind-Spot-Scan:** (a) `box_height <= 0` ergibt 6, nie einen negativen Radius. (b) Der
  Radius liest die Höhe nach dem Abschneiden am Bildrand. (c) Die Kosten: Die Summe des
  ersten Fensters einer Linie lief über den Radius — gemessen (an der Box 20 × 12 000 px
  325–431 ms gegen 14–16 ms für Radius 6), geschlossen (geschlossene Form: 14–15 ms gegen
  14 ms), als pixelgleich bewiesen.
  (d) Die native Verifikation besteht nach der Korrektur mehr Boxen — ein Maß, das mit der
  Korrektur heilt, ist kein Beweis; deshalb lesen die Tests Pixel und das Tor zwei Leser.
  (e) Überlappende Boxen können die Verifikation an der Kante des Nachbarn verweigern
  (S19, Box 0) — bekannt, berichtet, vom Tor nicht gerichtet. (f) Signatur und Installer
  fehlen auf diesem Knoten. (g) `main_win32.cpp` wächst von 503 auf 512 Zeilen: Die neun
  Zeilen folgen dem Muster jedes anderen Selbsttest-Dispatches.
- **3D-Blick:** Nah — im Brandpfad sind es drei Zeilen (die Radiuszeile, die Hilfsfunktion,
  `BlurRadius`); der Rest ist Test und Tor. Mittel — `BlurRadius` hat einen Aufrufer; die
  Vorschau im Editor brennt über denselben `ApplyEffectInPlace`, Vorschau und Export
  stimmen; CI bekommt den Selbsttest über `build_native.py`. Fern — Exporte, die mit dem
  alten Radius geschrieben wurden, bleiben, wie sie sind; beide veröffentlichten Tags tragen
  das Leck, die Checkliste nennt sie; der Korpus wächst nicht, denn die 13 Szenen halten den
  Befund seit Welle 19.
- **Advocatus Diaboli:** „Die Regel verwischt eine enge Box über großer Schrift stärker als
  nötig und eine hohe Box über kleiner Schrift genauso — beides in die sichere Richtung. Ein
  Kasten ohne jeden Rand über einer Zeile ohne Unterlängen behält 8 bis 13 Graustufen Rest,
  und die Kalibrierungsgrenze ist 9. Die Silhouette einer Wortgruppe bleibt bei jedem
  Radius — gegen eine Kandidatenliste bestätigt sie einen Namen. Und das Tor beweist nur,
  was seine zwei Leser lesen."

## Ergebnis

**Die Regel** (`src/native/redaction_ops.cpp`): `BlurRadius(strength, box_height)` liefert
für die Standardstärke `max(6, Höhe / 2)` in ganzen Pixeln — die Hälfte der Höhe der Box,
abgerundet, nie unter 6. Eine ausdrückliche Stärke behält ihren Radius (3 bis 24), wie
zuvor. Bis zu einer Box von 13 px brennt alles pixelgleich wie mit Radius 6; die vier Boxen
der Folie (58, 51, 38 und 38 px hoch) bekommen 29, 25, 19 und 19. `BlurBox` — vier
Durchläufe, horizontal, vertikal, horizontal, vertikal — liest den Radius einmal je Box.

**Das erste Fenster.** Der gleitende Mittelwert braucht zu Beginn jeder Linie die Summe des
ersten Fensters. Sie lief in so vielen Schritten, wie der Radius breit ist; `FirstWindowSum`
rechnet sie in so vielen Schritten, wie die Linie lang ist — derselbe Wert, Beweis unten.

| Datei | Zeilen | Verantwortlichkeit |
|---|---|---|
| `src/native/redaction_ops.cpp` | 683 | `BlurRadius(strength, box_height)`: die Hälfte der Höhe, nie unter 6. `FirstWindowSum`: die Summe des ersten Fensters einer Linie in so vielen Schritten, wie die Linie lang ist, statt in so vielen, wie der Radius breit ist |
| `src/native/redaction_ops.h` | 123 | Die Signatur mit dem zweiten Parameter und seinem Grund |
| `src/native/blur_scale_selftest.cpp`, `.h` | 228, 13 | `RunBlurScaleSelfTest`: vier Fälle, zwölf Aussagen, dazu `PlainBlur`, der den Blur als plain average nachrechnet |
| `src/native/main_win32.cpp` | 512 | Der Kopf-Modus `--test-blur-scale` (503 Zeilen im Ausgangsstand) |
| `build_native.py` | 465 | Baut den Selbsttest in `PrivateShot.exe` und fährt ihn nach dem Ink-Growth-Test |
| `scripts/release_checks.py`, `scripts/release_tags.py` | 238, 151 | Der Selbsttest als 13. native Prüfung des Release-Tors (vorher zwölf); `BlurRadius(b.strength, b.h)` als vierter Privacy-Marker |
| `tests/test_blur_scale.py` | 97 | Vier Tests am echten Binary und an der Quelle |
| `tests/test_bench_jobs.py` | 161 | Ein Test mehr, am echten Treiber: der Rhythmus von Balken in einer hohen Box |
| `tests/test_studio_export_echt.py` | 101 | Der Fall zur Folie behauptet PASS statt FAIL |
| `tests/test_release_readiness.py` | 285 | Die Markertabelle trägt mehrere Marker je Datei; `4/4` |
| `benchmarks/studio_export_leak_gate.py`, `studio_export_lese_probe.py`, `testkorpus/apps_leak_gross.py` | 290, 202, 144 | Dokumentstrings: was die gestreckte Lesung fand und was sie seitdem hält |
| `docs/ACCEPTANCE_TESTS.md`, `docs/RELEASE-CHECKLIST.md`, `docs/wiki/Architecture-and-Code-Map.md`, `docs/launch/show-hn-and-reddit.md`, `README.md`, `CHANGELOG.md` | 217, 123, 56, 259, 193, 997 | Block F (F7, F10, F11 neu), Stand der Tags, Code Map, eine Zeile je Text |

**Tests, fünf neue, einer gedreht.** Neu: `tests/test_blur_scale.py` mit vier Tests — der
native Selbsttest besteht am echten Binary mit allen zwölf Aussagen und der Schlusszeile
(13 Zeilen mit `[PASS]`), eine `[FAIL]`-Zeile lässt ihn fallen; `BlurBox` liest
`BlurRadius(b.strength, b.h)`; die Regel steht mit Boden und Maß in der Quelle, die
ausdrückliche Stärke behält 3 bis 24, und die Signatur trägt den zweiten Parameter; Build
und Release-Tor rufen `--test-blur-scale`. `tests/test_bench_jobs.py` hat jetzt zehn Tests:
Balken von 8 px alle 32 px in einer 58 px hohen Box, gebrannt durch den echten Treiber,
bleiben unter 23 Graustufen — ein Zehntel der Spanne von 230 —, und die native Verifikation
besteht. Gedreht: In `tests/test_studio_export_echt.py` hieß der Fall zur Folie
`test_der_blur_der_folie_laesst_den_namen_lesbar` und hielt den Befund von Welle 19 fest
(`"FAIL" == "PASS"` und ein Überlebender); jetzt heißt er
`test_der_blur_der_folie_traegt_den_namen_nicht_mehr` und verlangt PASS, nichts ohne Kasten,
ungelesen oder daneben und einen sauberen Bericht — bei 1×, bei 3× und in der gestreckten
Kopie, von beiden Lesern, über alle fünf Aufträge. `tests/test_release_readiness.py`
(24 Tests): Die Markertabelle trägt mehrere Marker je Datei, ein Commit ohne die vier
Korrekturen blockiert (`the commit to be tagged lacks 4/4 privacy fix(es)`), und der
aktuelle Baum muss alle vier tragen.

**Der native Selbsttest** (`--test-blur-scale`, `src/native/blur_scale_selftest.cpp`): vier
Fälle, zwölf Aussagen.

- *Die Regel folgt der Höhe* (fünf): Eine Box von 13 px oder weniger behält Radius 6; eine
  von 14 px bekommt einen weiteren als eine von 13 px; die drei Text-Boxen der Folie (58, 51
  und 38 px) bekommen 29, 25 und 19; keine Box bekommt weniger als 6, und eine höhere Box
  nie einen engeren Radius (Höhen 1 bis 2000); eine ausdrückliche Stärke behält ihren Radius.
- *Kleine Schrift brennt wie zuvor* (eine): Die Zeile der Nutzeroberfläche (136 × 13 px)
  brennt pixelgleich wie mit Radius 6.
- *Große Schrift wird flach* (fünf): Die Namens-Box der Folie (772 × 58 px), Balken von 8 px
  alle 32 px, Tinte in den Zeilen 7 bis 50 — die native Verifikation lehnt nicht ab; die Box
  behält unter ein Zehntel des Buchstabenkontrasts (1 von 175); Radius 6 allein trägt diese
  Box nicht (örtlicher Kontrast 11, die Verifikation verweigert) und lässt mehr als zwei
  Fünftel des Kontrasts stehen (90 von 175); kein Pixel außerhalb der Box wird berührt.
- *Der Blur ist der plain average* (eine): Für sieben Kästen (37 × 23, 9 × 40, 48 × 6, 1 × 30,
  30 × 1, 60 × 58 und 136 × 13 px, fünf mit ausdrücklicher Stärke) rechnet der Zwilling
  `PlainBlur` denselben Mittelwert — auch für einen Radius, der breiter ist als die Box.

## Entscheidungen des Umbaus

| # | Entscheidung | Grund |
|---|---|---|
| 1 | Die Hälfte der Höhe der Box, am Pixel gemessen | Über 21 installierte Schriftarten (22 aufgerufen, Tahoma fehlt auf diesem Rechner): Ein Viertel lässt buchstabenfeinen Rest von 6 bis 14 Graustufen, ein Drittel 3 bis 7, die Hälfte überall 2. RapidOCR liest ab Radius 8 in keiner Schrift ein Fragment des Namens, bei Radius 6 in vier (Verdana, Arial Black, Trebuchet MS, Bahnschrift). Ein Drittel reicht für den Namen der Folie und lässt über einer Zeile ohne Unterlängen — ihre Box ist für dieselbe Schrift niedriger — Flecken von 18 bis 30 Graustufen stehen |
| 2 | Der Radius liest die Höhe der abgeschnittenen Box | `ApplyEffectInPlace` schneidet jede Box mit `ClipBox` am Bildrand, bevor sie brennt. Die Höhe, die gebrannt wird, ist die der abgeschnittenen Box — am Rand eines Bildes die einzig echte |
| 3 | Die Höhe der Box statt einer geschätzten Textgröße | Das Rechteck eines Lesers ist eine Schätzung; die Höhe der Box ist, was der Brand hat. Kein Stellenrad, keine zweite Regel, ein Aufrufer |
| 4 | 6 bleibt der Boden | Boxen bis 13 px — eine Zeile Nutzeroberflächen-Schrift mit Überstand — brennen pixelgleich wie vorher |
| 5 | Der Selbsttest bekam ein eigenes Modul | `redaction_ops.cpp` stand schon über der Grenze, die zum Block wird (683 Zeilen). Der Kopf-Modus in `main_win32.cpp` folgt dem Muster der anderen Selbsttest-Dispatches (neun Zeilen) |
| 6 | Ein Zwilling (`PlainBlur`) statt des Maßes des Brandes | Die native Verifikation bestand bei Radius 6 alle 21 Zeilen — auch die vier, die der gestreckte OCR las. Ein Maß, das den Leck-Fall besteht, taugt nicht als Beweis; der Zwilling rechnet den Mittelwert selbst |
| 7 | Die Summe des ersten Fensters in geschlossener Form | Sie lief in so vielen Schritten, wie der Radius breit ist — an der Box 20 × 12 000 px mit Radius 6000 das 22- bis 31-Fache der Zeit von Radius 6 (Tabelle unten). Jetzt pixelgleich, in so vielen Schritten, wie die Linie lang ist |
| 8 | Die Restamplitude bleibt ein Maß ohne Schwelle | S22 hält 11 bis 16 % und liest sich in keinem Auge; die Folie hielt in Welle 19 35 bis 66 % und war ein Name. Eine Schwelle dort hätte beides in einen Topf geworfen — was lesbar ist, sagen die Leser |
| 9 | Der Echt-Test der Folie behauptet PASS | Die Erwartung von Welle 19 (FAIL mit genau einem Überlebenden) war ein Platzhalter mit Ablaufdatum: Sie fiel, sobald der Export die Lücke schloss (Welle 19, „Folgeschritte") |
| 10 | Das Release-Tor lernt den Selbsttest und einen vierten Marker | Beide veröffentlichten Tags (`v3.0.0`, `v3.1.0`) tragen `kDefaultBlurRadius = 6`. Ein Commit ohne `BlurRadius(b.strength, b.h)` blockiert das Taggen; der Marker liest `HEAD` und wird erst mit dem Commit grün |
| 11 | Die Dokumentation folgt dem Stand | CHANGELOG, README, Release-Checkliste, Code Map und die Zeile unter `docs/launch/` nennen den neuen Stand. Das Release-Tor vergleicht die Version in README und CHANGELOG; ein Text, der den alten Stand beschriebe, spräche von einem Release, der die Korrektur nicht hat |

**Die Kosten des ersten Fensters.** Wegwerf-Maß auf dem Brandpfad des Produkts
(`RenderRedactedCopy`): die Summe des ersten Fensters in so vielen Schritten, wie der Radius
breit ist, gegen die geschlossene Form; dieselbe Sitzung, zwei Läufe je Stand, nebeneinander.
Je Zelle steht die Box mit dem Radius der Regel gegen dieselbe Box mit Radius 6.

| Box im Bild | Radius | Erste Fenster in Radius-Schritten | Geschlossene Form |
|---|---|---|---|
| 772 × 58 px in 1600 × 900 | 29 | 3,6–4,0 ms gegen 3,1–3,7 ms | 3,2–3,7 ms gegen 3,2–3,8 ms |
| 300 × 3000 px in 400 × 4000 | 1500 | 72–84 ms gegen 51–56 ms | 54–56 ms gegen 52–55 ms |
| 300 × 12 000 px in 340 × 12 000 | 6000 | 522–622 ms gegen 204–219 ms | 214–226 ms gegen 206–216 ms |
| 20 × 12 000 px in 60 × 12 000 | 6000 | 325–431 ms gegen 14–16 ms | 14–15 ms gegen 14 ms |

## Dauerwachen

**Regel und Selbsttest — `tests/test_blur_scale.py` (4 Tests).** Der Selbsttest am echten
Binary (zwölf Aussagen, Schlusszeile, keine `[FAIL]`-Zeile); der Aufrufer liest die Höhe
seiner Box; die Quelle trägt Boden, Maß, Formel, die ausdrückliche Stärke und die Signatur;
`build_native.py` und `scripts/release_checks.py` rufen `--test-blur-scale`.

**Pixel — `tests/test_bench_jobs.py` (10 Tests).** `test_blur_einer_hohen_box_verwischt_die_balken`
brennt durch den echten Treiber Balken von 8 px in einer 58 px hohen Box und verlangt auf der
mittleren Zeile unter 23 Graustufen — jetzt 3, bei Radius 6 waren es 119 (253 − 134) — und
`[(True, "")]` von der Verifikation.

**Echte Binärdatei — `tests/test_studio_export_echt.py` (4 Tests).** Der Zugangsdialog (S21)
und die Folie (S26) sind PASS und sauber: kein Pixelfehler, kein Rest bei 1×, bei 3× und in
der gestreckten Kopie, von beiden Lesern. Die Videokonferenz (S27) ist sauber PASS, die
gezoomte Tabelle (S28) sauber UNVOLLSTAENDIG — mit den zwei Straßen ohne Kasten und vier
Lesungen neben den Kästen, wie sie sind. Der Test überspringt, wo Binary oder Modelle fehlen;
mit `PRIVATESHOT_REQUIRE_INDEP_OCR=1` ist ein fehlender zweiter Leser ein Fehler.

**Release — `scripts/release_tags.py`, `tests/test_release_readiness.py` (24 Tests).** Der
vierte Privacy-Marker `BlurRadius(b.strength, b.h)` zeigt auf echten Code; ein Commit ohne
die vier Korrekturen blockiert; der aktuelle Baum muss alle vier tragen.

**Tor — `benchmarks/studio_export_leak_gate.py`.** Die vierte Lesung (die gestreckte Kopie
jeder Blur-Box) blieb, wie sie Welle 19 gebaut hat. Sie ist es, die die Folie in Welle 19
fiel und jetzt PASS sagt.

## Rot vor Grün

1. **Das Binary von Welle 19, die neuen Tests.** Vor dem Neubauen blieben zwei Tests rot
   (`2 failed in 26.72s`): Der Balken-Test fand den Rhythmus mit 119 Graustufen (253 − 134),
   und der Echt-Test der Folie las `FAIL` statt `PASS` (25,2 s).
2. **Die alte Regel zurück im Code.** Mit `BlurRadius` auf die feste 6 gesetzt fiel der
   Selbsttest mit vier Aussagen: die Grenze (`a box of 13 px gets a wider radius than one of
   12 px` — sie lag damals bei 12/13 px, jetzt bei 13/14), `the boxes of the slide (58, 51,
   38 px) get a radius of 29, 25 and 19`, `the blurred name box carries no local contrast the
   verifier refuses -- blur box still carries local contrast (11)` und `the name box keeps
   under a tenth of the letter contrast -- 90 of 175`. Am Ende der Welle noch einmal, als
   Mutation in der gebauten Binärdatei: `3 failed, 2 passed, 1 error in 27.43s` — der
   Formel-Wächter, der Balken-Test mit 119, der Echt-Test der Folie mit FAIL; die Wächter des
   Aufrufers und des Baus blieben grün, weil die Mutation nur die Formel traf.
3. **Die Kosten.** Vor dem Umbau des ersten Fensters brauchte die Box 20 × 12 000 px mit
   Radius 6000 das 22- bis 31-Fache von Radius 6 (325–431 ms gegen 14–16 ms); jetzt 14–15 ms
   gegen 14 ms.
4. **Der Zwilling am ersten Fenster.** Ein Mutante, der die drei ` + beyond * last[c]`-Glieder
   der geschlossenen Form verliert, fällt genau eine Aussage — `the blur is the plain average
   over its window, also for a radius wider than the box -- box 37 x 23, strength 24, row 0`
   —, Exit 1 gegen Exit 0. Der Fehler steht nur an Zeilen, die kürzer sind als ihr Radius;
   die elf anderen Aussagen bleiben grün.
5. **Grün.** Die volle Suite vor dem Commit: `1 failed, 1062 passed, 11 skipped`. Der eine
   ist der Marker, der `HEAD` liest — er wird mit dem Commit grün („Messung").

## Beweis: der Lauf über alle 13 Szenen

`PRIVATESHOT_REQUIRE_INDEP_OCR=1 python benchmarks/studio_export_leak_gate.py --ausgabe
build/studio_export_leak --json build/studio_export_leak.json` am 14.12.2026, 452,4 s über
die Szenen: **11 PASS, 2 UNVOLLSTAENDIG, 0 FAIL, Exit 0.** Schlusszeile:
`[UNVOLLSTAENDIG] 2 Szene(n) nicht fuer jedes Item belegt - kein zweiter Leser auf einem
Kasten, kein Kasten fuer ein Item oder nur ueber eine andere Zeile, eine Item-Zeile daneben;
0 lesbare Reste in gelesenen Kasten`.

Boxen in der Reihenfolge Blackout / Pixelate / Blur / SmartFill / Detektor. „Gelesen" zählt,
wie viele Items das Frontend und der unabhängige Leser im Original belegen; „Rest", was beide
in allen Boxen bei 1× und 3× wieder lesen; „gestreckt", was nur die gestreckte Kopie einer
Blur-Box liest. Die Amplitude ist gemessen, kein Urteil — am 13.12.2026 (Radius 6) und jetzt.

| Szene | Urteil | Items | s | Boxen | Gelesen | Rest | Gestreckt | Amplitude 13.12. → 14.12. | Nicht PASS, weil |
|---|---|---|---|---|---|---|---|---|---|
| S16 IDE-Terminal | UNVOLLSTAENDIG | 3 | 25,6 | 3/3/3/3/5 | 3/2 | 0 | — | 20–22 % → 7–11 % | das Token liest der unabhängige Leser nie |
| S17 Banking-Portal | PASS | 5 | 32,3 | 5/5/5/5/17 | 5/5 | 0 | — | 18–31 % → 6–11 % | — |
| S18 Cloud-Freigabe | PASS | 10 | 34,2 | 7/7/7/7/8 | 6/10 | 0 | — | 17–32 % → 6–14 % | — |
| S19 Messenger-Zitat | PASS | 9 | 43,1 | 9/9/9/9/19 | 6/7 | 0 | — | 18–33 % → 6–13 % | — |
| S20 Dokumentansicht | PASS | 4 | 29,4 | 4/4/4/4/6 | 3/4 | 0 | — | 19–32 % → 6–12 % | — |
| S21 Zugangsdialog | PASS | 3 | 16,4 | 3/3/3/3/3 | 3/3 | 0 | — | 34–39 % → 13–14 % | — |
| S22 Helpdesk-Ticket | PASS | 3 | 24,9 | 3/3/3/3/3 | 1/3 | 0 | — | 30–35 % → 11–16 % | — |
| S23 Kalenderwoche | PASS | 8 | 37,2 | 8/8/8/8/10 | 7/8 | 0 | — | 18–32 % → 5–12 % | — |
| S24 CRM-Akte | PASS | 4 | 27,0 | 4/4/4/4/12 | 4/4 | 0 | — | 23–25 % → 7–8 % | — |
| S25 Git-Historie | PASS | 6 | 31,3 | 6/6/6/6/8 | 5/6 | 0 | — | 17–19 % → 6–9 % | — |
| S26 Präsentationsfolie | **PASS** | 4 | 23,5 | 4/4/4/4/6 | 1/4 | 0 | — | 35–66 % → 8–14 % | — (13.12.: FAIL, `Vorstand:Macimiian von Bergmann` in der gestreckten Blur-Kopie) |
| S27 Videokonferenz | PASS | 8 | 36,4 | 8/8/8/8/8 | 5/8 | 0 | — | 18–54 % → 7–14 % | — |
| S28 Tabelle gezoomt | UNVOLLSTAENDIG | 24 | 91,1 | 22/22/22/22/40 | 17/22 | 0 | — | 29–35 % → 7–13 % | zwei Straßen ohne Kasten (`Bergstraße 41`, `Musterstraße 7`), ihre Zeilen neben jedem Kasten lesbar |

Kein Rest in keiner Box, in keinem Stil — auch nicht in der gestreckten Kopie einer
Blur-Box. Die Amplitude der Blur-Boxen ging von 17 bis 66 % auf 5 bis 16 % zurück, in der
Folie von 35–66 % auf 8–14 % (je Box 14, 8, 9 und 12 %). Die native Verifikation besteht in
S26 alle vier Blur-Boxen und jeden Export der fünf Aufträge.

Am Pixel (`manuell_blur.png` der Folie gegen ihre Quelle, 1600 × 900 px): 99 298 Pixel sind
verändert, keines außerhalb der vier Boxen; der größte Schritt zwischen Nachbarpixeln ist in
jeder der vier Boxen 1 Graustufe (Grenze der Verifikation: 8). Die Grauwert-Spanne der
Namens-Box fiel von 227/197/147 auf 33/28/21 (rot/grün/blau), die des Postfachs auf 8 %, die
der Rufnummer auf 9 %, die des Kontos auf 12 % der Quelle.

Der Blur-Export der Folie ist bytegleich in zwei Bauten: dem vor dem Umbau des ersten
Fensters und dem letzten — je sieben Dateien, das Messenger-Zitat genauso. Am Produkt
gemessen, rechnet die geschlossene Form pixelgleich. Dazu vier Läufe über alle 13 Szenen mit
der neuen Regel. Die drei mit Bericht auf der Platte — vor dem letzten Bau, über ihn hinweg
und ganz auf ihm — zeigen je 11 PASS, 2 UNVOLLSTAENDIG, 0 FAIL; die drei mit
Ausgabe-Ordner auf der Platte — zwei vor bzw. über den letzten Bau, einer auf ihm —
unterscheiden sich in keiner der 19 aufgehobenen Dateien (13 Quellkopien und die sechs
Exporte der letzten Szene).

## Messung (14.12.2026)

| Lauf | Ergebnis |
|---|---|
| `python build_native.py` | Exit 1 am Signatur-Schritt: `SignTool Error: No certificates were found that met all the given criteria.` Davor 54 Übersetzungseinheiten, 0 Warnungen, 0 Fehler. Kein Installer; die drei Tests, die ihn verlangen, überspringen |
| Die Schritte nach der Signatur, von Hand wiederholt (Wegwerf-Skript) | `PE IAT: clean (0 network DLLs)`; die 14 nativen Prüfungen der gebauten Binärdatei, jede mit Exit 0 — `GATES FAILED: 0 of 14` —, der Blur-Selbsttest mit 13 `[PASS]`-Zeilen |
| `python benchmarks/build_bench.py` | `bench_eval.exe built`, Exit 0 |
| `PRIVATESHOT_REQUIRE_INDEP_OCR=1 python benchmarks/studio_export_leak_gate.py --ausgabe build/studio_export_leak --json build/studio_export_leak.json` | Exit 0. 11 PASS, 2 UNVOLLSTAENDIG (S16, S28), 0 FAIL (Tabelle unter „Beweis") |
| `python benchmarks/app_capture_native_benchmark.py --json …` (wie CI) | Exit 0. S16 bis S21 `[PASS]`, `C6_Kreditrechner.png: regionen=0 tokens=54 fehlalarme=0` — `jedes erwartete Item wurde von der ausgelieferten Engine entfernt, kein Fehlalarm` |
| `python benchmarks/app_capture_leak_suite.py` (wie CI, `PRIVATESHOT_REQUIRE_INDEP_OCR=1`) | Exit 0, das Bild von Welle 19: Schreibachse S21 und S24 PASS, elf Szenen PARTIAL ohne Überlebenden; Detektorachse S28 `[OFFEN]`, neun Szenen `[UNVOLLSTAENDIG]`. Ein erster Aufruf mit `--json` war falsch (Exit 2) und ist verworfen |
| `python benchmarks/segment_reread_fallback_gate.py --json …` (wie CI) | Exit 0, `segment_reread_fallback_gate: GRUEN`; drei Hinweise auf Reste unter dem Fallback-Leser (S16, S20, S21), wie in Welle 19 |
| `python benchmarks/shared_blindspot_suite.py --exe build/PrivateShot.exe` (wie CI) | Exit 0. `[Befund] 4 von 91 Items` in der geteilten Blindstelle, `Engine-LECK, Tinte steht: 0` |
| `python scripts/check_showcase_freshness.py --render-only` (wie CI) | Vier `[OK]`, `[PASS] Showcase renderer produced all four PNGs in the documented size.` |
| `python -m pytest tests/ -q -rs` | Exit 1 vor dem Commit: `1 failed, 1062 passed, 11 skipped in 461.48s (0:07:41)` (1074 gesammelt). Der eine ist `tests/test_release_readiness.py::test_the_current_tree_carries_every_privacy_fix` — er liest `HEAD`, und `HEAD` trägt die Korrektur noch nicht. Die 11 Übersprungenen: vier in `tests/test_binary_spawn.py` (ein Shell-Skript ist nur außerhalb von Windows ausführbar), drei am fehlenden Installer (`tests/test_privateshot_suite.py`, `tests/test_security_hardening.py`), zwei, die das gebaute Programm selbst fährt (`tests/test_scroll_capture.py`, `tests/test_segment_reread.py`), `tests/test_ink_energy.py` (Windows rendert den Korpus durch ClearType) und der optionale Deep-Scan (`tests/test_privateshot_suite.py`). Nach dem Commit: `1063 passed, 11 skipped in 504.93s (0:08:24)`, Exit 0 |
| `python scripts/release_readiness.py` (nach dem Commit) | `GO - every checked precondition holds.` — `Release candidate: HEAD carries all 4 privacy fixes`, `Native gates 13/13 self-tests pass`, `Leak gate leak suite clean over PrivateShot.exe`, `Offline PE (0 network DLLs)`: 14 importierte, 0 Netzwerk-DLLs. Zwei offene Warnungen, beide bekannt: `2 of 2 published tag(s) still ship the old behaviour` und der nicht gebaute Installer |
| `python -m ruff check .` | `All checks passed!` |
| `python -m mypy` | `Success: no issues found in 40 source files` |
| `python scripts/check_public_hygiene.py --history` | `[PASS] Public hygiene gate clean: 0 findings (working tree + HEAD history).` |
| `python scripts/commit_email_audit.py` | Keine Ausgabe, Exit 0 |
| Umfang | 18 bestehende Dateien mit +172/−88 Zeilen; drei neue Dateien mit 338 Zeilen, dazu dieses Blatt |

## Gegenlesung

- **Der gestreckte Ausschnitt der Namens-Box** (3×, Grauwert-Spanne gestreckt): ein graues
  Band mit den Wellen der Wortgruppen, kein Buchstabe. Der Folientitel daneben
  („Jahresergebnis 2026") ist in demselben Ausschnitt scharf — die Positivkontrolle.
- **Die Kalibrierung des Restmaßes am Kaltlesen:** Zwölf Tafeln mit den zwei Text-Boxen der
  Folie (Radius 6, 12, 14, 17 und 19, gestreckt und ungestreckt), einem Leser ohne Kontext
  gezeigt. Bei 9 Graustufen Rest sah er etwas Schriftgroßes, bei 4 nichts — ein Leser, ein
  Blick (Grenzen 9).
- **21 Schriftarten** — alles, was dieser Rechner außer Tahoma installiert hat: Bei Radius 6
  liest der gestreckte OCR in vier Schriftarten ein Fragment des Namens, ab Radius 8 in
  keiner. Die native Verifikation bestand alle 21 Zeilen — auch die vier lesbaren.
- **Schärfen und Wiener-Filter:** Unsharp Mask (200 % und 500 %, zwei Stärken) holt den
  Namen nur bei Radius 6 zurück, ab Radius 10 nichts; das Postfach in keiner. Wiener nur
  bei Radius 6, kleinste Glättung, binär gelesen (`I Vonu`).
- **Die Kosten des ersten Fensters** nebeneinander gemessen, alte Schleife gegen geschlossene
  Form, zwei Läufe je Stand (Tabelle unter „Entscheidungen").

## Grenzen, ehrlich

1. **Keine Signatur, kein Installer.** `build_native.py` endet am Signatur-Schritt; die
   Schritte danach sind von Hand wiederholt. Drei der elf Übersprungenen verlangen den
   Installer; ob die Signatur stimmt, misst nur CI.
2. **Die Silhouette bleibt.** Ein Blur verteilt Tinte, er löscht sie nicht: Zahl und Länge
   der Wortgruppen stehen in jeder Blur-Box. Gegen eine Kandidatenliste bestätigt sie einen
   Namen — der Vorbehalt der Gegenleser von Welle 19 gilt weiter.
3. **Ein Kasten ohne Rand über einer Zeile ohne Unterlängen behält 8 bis 13 Graustufen**
   (mit 4 px Rand 2 bis 5). Die Grenze des Kaltlesens lag bei 9: Was ein Auge zwischen 9 und
   13 sieht, ist nicht gemessen. Die Boxen der Detektoren tragen Rand; ein eng gezogener
   manueller Kasten über Großbuchstaben ist der schwächste Fall der Regel.
4. **Die native Verifikation ist ein Bericht.** In Welle 19 verweigerte sie in vier Szenen
   (S19, S21, S26, S27), jetzt in zweien: in S19 je eine Pixelate-, Blur- und SmartFill-Box
   an der Kante der Nachbar-Box, die sie überdeckt, in S27 zwei Pixelate-Boxen. In S26
   besteht sie alle vier Blur-Boxen — ein Maß, das mit der Korrektur heilt, ist kein Beweis.
5. **Zwei Szenen ohne Beweis für jedes Item.** S16: Das Token liest der unabhängige Leser
   nie. S28: Zwei Straßen haben keinen Kasten, weil jeder Leser das scharfe ß großer Schrift
   als großes B liest. Beides liegt am Frontend (`src/`), nicht am Blur.
6. **Kein Byte-Vergleich gegen das Binary vor der Korrektur.** Es ist auf diesem Knoten
   nicht mehr da. Was dafür steht: der Blur-Export der Folie bytegleich in zwei Bauten, und der Diff des
   nativen Codes berührt nur `BlurRadius`, `BlurBox` und die zwei Durchläufe von
   `BoxBlurPass`.
7. **Die Kalibrierung brannte feste Radien** über einen Wegwerf-Treiber (der Stärke-Pfad des
   Produkts), nicht die Regel am Produkt. Am Produkt stand die Regel für die Folie nur mit
   29, 25 und 19 im Tor. Radien zwischen 8 und 28 an der Namens-Box der Folie sind nicht am
   Produkt gebrannt worden.
8. **Das Kaltlesen ist ein Leser, ein Blick** — eine Kalibrierung, keine Statistik.
9. **Dateigrößen.** `redaction_ops.cpp` hat 683 Zeilen (im Auftrag gepinnt, über der Grenze,
   die zum Block wird); `main_win32.cpp` wuchs von 503 auf 512.
10. **Wegwerf-Instrumente unter `build/`.** Die Zahlen stehen hier und in den Logs; die
    Instrumente sind nicht im Repo.
11. **Nicht released.** Beide veröffentlichten Tags tragen das Leck; README-Kopf und
    `APP_VERSION` stehen auf `v3.1.0` und werden beim Release angehoben
    (`docs/RELEASE-CHECKLIST.md`).
12. **CI und Linux nicht von hier.** Die Windows-Schritte der CI sind von Hand gespiegelt,
    die Linux-Seite mit denselben Befehlen lokal — kein Lauf auf dem Runner.
13. **Anti-Slop.** Diese Welle fasst keine Oberfläche an. Der visuelle Beweis sind die Pixel,
    die Byte-Gleichheit und die gestreckten Ausschnitte — kein frisch gerenderter
    Bildschirm.

## Folgeschritte

- **Release durch den Owner** (Arbeit des Owners): Merge, Version anheben, Tag, und der
  Release-Text nennt beide Tags, die das Leck tragen (`docs/RELEASE-CHECKLIST.md`).
- **Das Tor an CI anschließen** (Arbeit des Owners, `docs/wave-19-privateshot-studio.md`):
  Nach dem Bauen des Treibers `python benchmarks/studio_export_leak_gate.py` mit
  `PRIVATESHOT_REQUIRE_INDEP_OCR=1` als Schritt. Der Schritt ist jetzt grün.
- **`VerifyBurnedBox` je Pixelbesitz** (`src/`): Boxen, die eine spätere überdeckt, könnten
  dann gerichtet statt nur berichtet werden (S19, S27).
- **Das Frontend liest große Schrift im Ganzen** (`src/`): Bis dahin bleiben S16 und S28
  UNVOLLSTAENDIG und S28 OFFEN.
- **Das scharfe s großer Schrift in beiden Lesern klären** (`src/`): Zwei Straßen in S28
  haben deswegen keinen Kasten.
- **`redaction_ops.cpp` teilen** (`src/`): 683 Zeilen, beim nächsten Eingriff.
- **Issue #5 schließen**, sobald der Owner diesen Stand gemergt hat (Auftrag: nicht durch
  diese Welle).
