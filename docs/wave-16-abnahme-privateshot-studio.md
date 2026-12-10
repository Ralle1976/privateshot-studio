# Wave 16 Abnahme — privateshot-studio

Wave 16 hatte zwei Etappen: die Umsetzung (`job-mxgivs20-76fadc`, die drei Wege
ins Bild: Bilddatei öffnen, Fenster per Klick, Scrollbereich) und diese Abnahme
(`job-mxgvlr6n-6e1174`: Test, Gegen-Audit, Visual-Proof). Die Umsetzung steht auf
`0f589d7`; die Abnahme setzt auf ihm auf.

Die Abnahme hat die Welle nicht nur geprüft. Sie hat **fünf Mängel am Produkt
behoben, einen am Prüfweg** (das CI-Gate der Beweisbilder konnte nicht rot
werden) und **drei Mängel gefunden, die kein Log zeigte**: die Statuszeile der
Scroll-Aufnahme stand während der ganzen Aufnahme auf der Höhe des ersten
Bildes; im Ergebnisbild lag der Streifen über dem Statusbanner; und das Banner
des Datei-Wächters lag über seinen zwei Knöpfen. Die fünf Produkt-Fixes stehen
in Abschnitt 9: `a43ac1e`, `2286f51`, `1feb3e8`, `67a97d2` und `9be5356`.

Ein vierter Befund ist nicht behoben, sondern beschrieben: Der Editor kann ein
Bild nicht verschieben, und das Einpassen endet bei 10 % — die Enden eines
langen Streifens sind unerreichbar (`architectural_ripple`, Abschnitt 4b).

Branch: `fleet/job-mxgvlr6n-6e1174`. Kein Merge, kein Tag, kein Publish.

## 0. Rollen-Grill vor der Abnahme

| Rolle | Frage | Antwort |
|---|---|---|
| **Käufer** | Ich sehe ein Bild, keine Log-Zahl. Zeigt es die Funktion? | Sechs Bilder, alle angesehen. Drei zeigten einen Mangel: die Statuszeile der Scroll-Sitzung sagte „350 px“, während der Streifen auf das Sechsfache wuchs; im Ergebnisbild lag der Streifen über dem Banner; im Bild des Datei-Wächters lagen die Knöpfe unter dem Banner (Abschnitte 2, 2b, 2c). |
| **QA** | Kann jede Prüfung rot werden? | Vorher nein: das CI-Gate der Beweisbilder war grün, obwohl der Renderer nicht fertig wurde (Abschnitt 1.1), zwei Capture-Fixes hatten keinen roten Beweis (Abschnitt 1.2), und zwei Mängel am Layout hatten kein Bild, das sie zeigt (2b, 2c). Jede in Abschnitt 6c genannte Prüfung ist seitdem mindestens einmal rot gelaufen — bis auf die Timer-Härtung, die durch Lesen geschlossen ist. |
| **Architekt** | Hält der Stitcher, was die Wand verspricht? | Für die geprüften Fälle ja. Zwei Zusagen des Stitcher-Fixes hatten keine Prüfung hinter sich; fünf Prüfungen schließen das (`c5d12dc`). Die native zweite Token-Lesung und das Verschieben im Editor bleiben außerhalb der Welle (Abschnitt 4). |
| **Security / Zero-Leak** | Entsteht ein neuer Ausgang? | Nein. Die PE-Importtabelle führt weiter keine Netzwerk-DLL, die Firewall-Ausgangssperre ist grün, das Hygiene-Gate zählt 0 Funde. Die Beweisbilder sind synthetisch und liegen nicht im Repository (Abschnitt 5). |
| **Produkt** | Was bleibt offen? | Das Verschieben im Editor (4b), die Showcase-Bilder auf der Release-Maschine, Merge und Release (Abschnitt 8). |

## 1. Der Kernbefund: „Grün“ bewies zu wenig

### 1.1 Das CI-Gate der Beweisbilder konnte nicht rot werden

`2ced807` gab der Windows-CI einen Schritt, der die Beweisbilder rendert, und
einen, der sie hochlädt. Lauf #72 (`48497549359`) war **grün** — und der
Schritt hatte nichts geprüft:

- Er rief `.\build\PrivateShot.exe --render-capture-proof .\build\proofs` direkt
  auf, dann `if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }` und zählte die
  Dateien. Er druckte keine einzige Zeile. 5,6 Sekunden nach seinem Beginn lud
  der nächste Schritt **drei von fünf Bildern** hoch (107 310 Bytes); die zwei
  Scroll-Bilder fehlten.
- **Ursache** (aus der Semantik von PowerShell abgeleitet, auf Windows nicht
  nachgemessen): `PrivateShot.exe` ist ein Fensterprogramm. Ein bloßer Aufruf
  wartet nicht und setzt `$LASTEXITCODE` nicht; es bleibt `$null`. `$null -ne 0`
  ist wahr, `exit $null` beendet den Schritt mit 0 — vor der Zählung.
- **Fix** `6ca71f7`: `Start-Process … -Wait -PassThru -NoNewWindow`, Abbruch,
  wenn der Exit-Code fehlt, Ende mit ihm, wenn er nicht 0 ist, dann die Zählung.
  Seit `ebbc8ef` verlangt die Liste sechs Bilder.
- **Rot nachgewiesen** mit einer Probe, die der nächste Commit wieder
  zurücknahm (`6fc7969`, Lauf #74 `48501216106`, dann `99d636b`): Der Renderer
  bekam ein Ziel, in das er nicht schreiben kann, und die Liste verlangte ein
  sechstes Bild. Ergebnis: `PROBE exit code of a renderer that cannot save: 1`,
  `not rendered: never_rendered`, `Process completed with exit code 1`.

### 1.2 Zwei Capture-Fixes hatten keinen roten Beweis

`2286f51` (die Monitorwahl folgt dem Ursprung des Desktops; eine leere
Fensterregion ist kein Ziel) hat Prüfungen, die einen Desktop brauchen. Der
Windows-Knoten der Flotte war von einem fremden Job belegt, die eigenen
Knoten-Jobs wurden abgebrochen. Die Probe lief deshalb in der CI (`07edf3e`,
Lauf #75 `48502396951`, dann `5075808`): ein Schritt baute die zwei
Produktdateien auf den Stand vor dem Fix zurück, ließ die Prüfungen stehen und
baute.

| Aufruf | Mit zurückgebautem Fix |
|---|---|
| `build_native.py` | Exit 1 — er bricht beim eingebauten `--test-window-capture` ab |
| `--test-window-capture` | Exit 1, 2 rote Prüfungen (Fenster mit leerer Region) |
| `--test-snip-overlay` | Exit 1, 2 rote Prüfungen (Doppelklick bei verschobenem Desktop-Ursprung, einfach und im Scrollbereich-Modus) |

Die beiden pytest-Quelltext-Wachen (`tests/test_snip_overlay.py`,
`tests/test_window_capture.py`) wurden in dieser Probe mit zurückgebaut und
nicht gemessen.

## 2. Am Bild gefunden: die Statuszeile blieb auf dem ersten Bild stehen

Das Bild `privateshot_capture_scroll_session.png` von Lauf #73 (`48501088050`,
grün) zeigte „Scrollen … erfasst: 350 px“ — die Höhe des ersten Bildes. Der
Streifen derselben Sitzung endete bei 2 270 px. Kein Log und keine Prüfung
hatte es gemeldet: das Rücklesen liest sieben Punkte am Bildrand und die Ränder
jeder Streifenzeile, nicht die Pille.

- **Ursache** (`scroll_capture_window.cpp`): `State::Poll` ließ die Pille nur
  neu zeichnen, wenn der Hinweis „Zu schnell gescrollt“ kam oder ging. Die Zahl
  war vom ersten Bild an eingefroren; die Aufnahme sah aus, als nähme sie
  nichts.
- **Prüfung zuerst, allein** (`a8a0c66`): Der Beweis liest die Statuszeile
  zweimal — im Bild nach 1,5 s und auf dem Bildschirm, unmittelbar bevor
  `Fertig` gedrückt wird — und verlangt, dass der Streifen dazwischen gewachsen
  ist und die beiden Lesungen sich in mindestens 8 Pixeln unterscheiden. In der
  Statusbox liegt nur die Zeile selbst: links die `Fertig`-Schaltfläche, erst
  darunter der Hinweis.
- **Rot**: Lauf #76 (`48506244216`) endete mit `status line did not change with
  the strip (1150 px at the picture, 2190 px at Done, 0 pixels differ)`. Das
  Bild dieses Laufs ist byte-identisch zu dem von Lauf #73.
- **Fix** `67a97d2`: Die Pille wird neu gezeichnet, wenn der Hinweis wechselt
  oder der Streifen gewachsen ist.
- **Grün**: Lauf #77 (`48508624635`) endete mit `[proof] scroll session: the
  status line showed 1150 px when the picture was taken, 2270 px at Done; the
  strip ended at 2270 px.`

Im Bild von Lauf #77 steht in der Pille „Scrollen … erfasst: 1.150 px“, im
Banner des Ergebnisbilds „600 × 2.270 px“, in der Statusleiste „600 × 2270 px“ —
drei Lesungen derselben Sitzung, die zusammenpassen. Vier der fünf Bilder sind
byte-identisch zu denen der Läufe #73 bis #75; nur das Bild der Sitzung ist
anders, und nur in der Pille. 859 pytest-Prüfungen bestanden, 8 wurden
übersprungen; fünf Bilder wurden hochgeladen (176 176 Bytes).

## 2b. Am Bild gefunden: der Streifen lag über dem Statusbanner

Im selben Lauf #77 zeigte `privateshot_capture_scroll_result.png` das Banner
„Scrollbereich aufgenommen: 600 × 2.270 px — Rahmen prüfen/a“: Der Text brach
ab, weil der Streifen über dem unteren Teil des Banners lag. Kein Log zeigte
es; die Prüfung las den Rand des Bildes und die Zeilen des Streifens.

- **Gemessen am Bild:** Das Banner beginnt bei y = 94 (Rahmen), seine Fläche
  reicht bis y = 119. Der Streifen deckt die Spalten 426 bis 601 ab Zeile 114.
- **Ursache** (`ComputeStudioLayout` in `studio_ui.cpp`): Das Layout hält am
  oberen Rand der Arbeitsfläche 44 px frei, wenn der Datei-Wächter bearbeitet
  wird, sonst 18 px. Das Statusbanner aber liegt 8 px bis 34 px unter dem Rand
  — und es wird gezeichnet, bevor das Bild kommt. Ein Bild, das der Höhe nach
  eingepasst wird, beginnt bei 18 px und deckt die Zeilen 18 bis 34 des
  Banners. Die Beispieldatei (960 × 600 px) ist der Breite nach eingepasst und
  beginnt tiefer; deshalb fiel es nur beim Streifen auf.
- **Entscheidung:** Das Layout hält die Zeile frei, sobald ein Banner gezeigt
  wird; das Bild weicht aus. Nicht das Banner über das Bild: ein
  Datenschutz-Programm darf Bildinhalt nicht verdecken, auch nicht vorübergehend.
- **Prüfung zuerst, allein** (`d5da85a`): Der Beweis liest aus den Editor-Bildern
  mit Banner (Datei geöffnet, Scroll-Ergebnis) die fünf Zeilen unter dem
  Banner-Text — frei von beiden runden Ecken — und verlangt von einem Ende zum
  anderen die Farbe des Banners, Zeile für Zeile gegen den ersten Pixel der
  Zeile (das Topic der Farbe und die gezeichnete Farbe unterscheiden sich um
  bis zu 2). Die Lage des Banners kommt aus dem Layout — eine Zahl für das
  Zeichnen und für die Prüfung.
- **Rot**: Lauf #78 (`48513085853`) — `the scroll-result picture lies over the
  status banner (banner at 70, 94, 884 x 26; first pixel of another colour at
  426, 114)`, dann `the scroll result picture failed`. Die Datei-geöffnet-
  Prüfung bestand. Ein Python-Abbild derselben Lesung auf dem Bild von Lauf #77
  nannte denselben Pixel.
- **Fix** `9be5356`: `StudioLayoutInput` bekommt `canvas_banner`; das Layout
  hält für jede gezeigte Zeile am oberen Rand 36 px frei. Der Streifen von
  2 270 px wird im Fenster von 1280 × 800 px jetzt mit 624 px innerer Höhe
  eingepasst, vorher mit 650: Maßstab 0,2749, im Kopf „27 %“ (vorher
  „29 %“), der Streifen rund 165 × 624 px, sein Rahmen von Zeile 130 an —
  zehn Zeilen unter dem Banner.
- **Grün**: Lauf #80 (`48516522472`, `ebbc8ef`), beide Jobs. Die Lesung, die
  Lauf #78 rot machte, besteht jetzt für alle drei Editor-Bilder; dasselbe
  in Python auf den Bildern des Laufs gerechnet: 0 von 5 Bannerzeilen mit
  fremder Farbe, in jedem der drei Bilder (Abschnitt 6d).

## 2c. Im Layout gelesen, am Bild belegt: das Banner des Datei-Wächters lag über seinen Knöpfen

Für den Fix in 2b gelesen, und seit dem Wurzel-Commit (`64e44c9`) so: Wer aus
dem Datei-Wächter ein Bild zur Bearbeitung öffnet, bekommt zwei Knöpfe
(„Originaldatei geschwärzt ersetzen“, „Zurück zum Wächter“) und ein Banner, das
sagt: „… & oben ‚Originaldatei geschwärzt ersetzen‘ klicken.“ Beide liegen in
derselben Zeile der Arbeitsfläche, 8 px unter dem Rand; das Banner über die
ganze Breite. Es wird nach den Knöpfen gezeichnet — es lag also über ihnen,
solange es stand.

- **Prüfung zuerst, allein** (`5d91ba7`): ein sechstes Bild,
  `privateshot_capture_guard_edit.png`. Es setzt die Felder, die der Eintritt
  aus einem Fund setzt (Kennung des Wächters, Seite, Bannertext), und zeigt, was
  das Zeichnen mit ihnen tut; der Eintritt selbst braucht einen ausgelesenen
  Ordner mit einem Fund und wird nicht durchlaufen. Gelesen werden die vier
  Zeilen unter der Beschriftung eines jeden Knopfes; sie müssen die Farbe des
  Knopfes haben.
- **Rot**: Lauf #79 (`48514453938`) — `the guard-edit picture lies over the
  replace button (button at 70, 94, 234 x 28; first pixel of another colour at
  82, 116)`, dann `the guard-edit picture failed`. Der Zurück-Knopf wird nach
  dem ersten nicht mehr gelesen (die Prüfung bricht beim ersten ab), und das
  Scroll-Ergebnis war wie in Lauf #78 rot. Der Linux-Job war grün.
- **Fix** `9be5356`: Unter den Knöpfen des Wächters nimmt das Banner die zweite
  Zeile; das Bild beginnt unter beiden.
- **Grün**: Lauf #80 — die Knöpfe in den Zeilen 94 bis 121, das Banner in den
  Zeilen 130 bis 155, das Bild mit seinem Rahmen von Zeile 185 an; beide
  Knöpfe und das Banner bestehen das Rücklesen (Abschnitt 6d).

## 3. Kleinere Befunde (behoben)

| Befund | Beleg | Commit |
|---|---|---|
| Vier Rück-Mutationen des Stitchers machten den Selbsttest rot, zwei nicht: „Was sich bewegt, darf nicht überwiegen“ und „eine Folge gleicher Zeilen ist eine Zeile Evidenz“ hatten keine Prüfung hinter sich | sechs Rück-Mutationen jetzt mit 5, 14, 2, 2, 4 und 1 roten Prüfungen | `c5d12dc` |
| Die WebP-Prüfung war auf dem CI-Läufer rot (Lauf #69 `48483344388`, `[FAIL] WebP decodes pixel exact`): der Skip-Weg wartete auf einen einzigen WIC-Code | Lauf #70 `48485312505` grün, die Zeile sagt jetzt, was dieses Windows antwortete | `9d4476c` |
| Die Hilfe versprach einen pixelgenau gesetzten Streifen. Inhalt, der sich in kurzen gleichen Schritten wiederholt, kann seltener im Streifen stehen als auf der Seite | Hilfe, Übersicht, Anleitung und Abnahme-Liste nennen es | `fe6076c` |
| Zwei Zusagen des Editor-Fixes `1feb3e8` — eine Datei ersetzt das Bild nur, wenn sie dekodiert; eine fehlgeschlagene Öffnung braucht ein Fenster | Produktteil zurückgebaut, Prüfungen behalten: `tests/test_image_file_io.py` 2 failed, 9 passed, 2 skipped; unverändert 11 passed, 2 skipped | — (gemessen) |
| Der Beweis konnte ein zweites Mal `Fertig` drücken, wenn sein Thread zu beiden Timern zu spät kam | Rot nicht erreicht: dafür müsste der Thread 3,4 s vor dem ersten Aufruf eingefroren haben. Durch Lesen geschlossen: der Pass, der das Bild nimmt, entfernt zuerst beide Timer | `c3f7e6b` |

## 4. Zwei Restbefunde der Klasse `architectural_ripple`

### 4a. Die native zweite Token-Lesung

Die Lücke aus Wave 15 (ein Dateiname, dessen OCR einen Namensteil zerstört
hat) bleibt, wie dort gemessen und begründet: Sie braucht **keine Textregel auf
zerstörtem Text**, sondern eine **zweite Lesung der Token-Box** — ein zweites
Frontend oder eine Erkennung, die im Bild arbeitet. Die Referenz
(`src/pipeline/segment_reread.py`) hat sie seit der PR-Readiness-Etappe; der
**native Spiegel fehlt** (`name_in_filename.cpp`).

Auf der ausgelieferten Engine ist die Dateinamen-Lücke nach CI-Lauf 62 **kein**
Leck (2/2 mit Tinte entfernt). Offen ist der ONNX-Fallback; er braucht einen
Engine-Lauf, nicht einen Schluss aus dem Text. Diese Abnahme hat daran nichts
geändert und misst ihn nicht neu.

### 4b. Kein Verschieben im Editor, und das Einpassen endet bei 10 %

Aus dem Fix in 2b entstanden (das Bild weicht aus und wird dadurch kleiner).
Aus dem Code gelesen (`ComputeStudioLayout`, der `WM_MOUSEWHEEL`-Zweig des
Hauptfensters, die Zoom-Knöpfe) und von Modell B gegengelesen (Abschnitt 5a,
dritte Runde):

- **Der Editor kann das Bild nicht verschieben.** Das Mausrad ohne `Strg` über
  der Arbeitsfläche tut nichts — über der Seitenleiste scrollt es die Ebenen,
  über der Verzögerung ändert es die Sekunden. Laufleisten gibt es nicht, einen
  view-Ursprung auch nicht: das Bild steht immer mittig.
- **Das Einpassen endet bei 10 %.** Ein Bild, das auch bei 10 % höher ist als
  die Arbeitsfläche, wird größer gezeichnet als die Fläche; oben und unten
  ragt es hinaus, und die Enden sind nicht erreichbar. Im Fenster von
  1280 × 800 px (Arbeitsfläche 686 px hoch, mit Banner 624 px innerer Höhe)
  sind das Streifen über 6 240 Zeilen. Die Scroll-Aufnahme setzt bis 12 000
  Zeilen.
- **Hineinzoomen macht es nicht besser.** Ein ausdrücklicher Zoom wird auf
  mindestens 20 % begrenzt, der Zoom-Knopf auf 25 % — beide über der
  Einpass-Grenze. Ist das Bild höher als die Fläche, sind beide Enden
  abgeschnitten.

Für ein Programm, bei dem der Nutzer jede Schwärzung prüfen soll, bevor er
speichert, heißt das: Zeilen eines langen Streifens, die er nicht sehen kann,
kann er nicht prüfen. Modell B stufte das in die Klasse „der Nutzer kann nicht
prüfen, was er speichert, wenn ein Streifen lang ist“ (Wert 1,98 auf einer
Skala von 0 bis 3, 97,5 % der Masse).

Nicht halb gebaut: Ein Verschieben ist ein neues, interaktives Bedienelement,
das auf einem Desktop geprüft werden muss, und wie es sich verhält ist eine
Entscheidung des Eigentümers. Die 10-%-Grenze allein zu senken wäre kein
Ersatz: Bei 2 % ist eine einzelne Schwärzung nicht mehr zu erkennen. Der
Vorschlag steht in Abschnitt 8.

## 5. Gegen-Audit (Modell B != A) und Self-Pentest

### 5a. Gegen-Audit

Das Gegen-Audit lief über SubQ, ein Modell einer anderen Familie als der
Builder — nicht als Eigenabnahme.

**Erste Runde** (der Wellen-Diff mit den Stitcher-, Capture- und Editor-Fixes):
28 kalibrierte Ja/Nein-Gates über `subq-snap-latest`, beantwortet mit 0,9988 bis
0,9998 in der geprüften Richtung. Ein absichtlich falsch gestelltes Gate
antwortete 0,116 und nach dem Umdrehen 0,99966 — das Gate kann also nein sagen.
**Ein Befund, kein Code-Defekt:** die Hilfe versprach einen pixelgenauen
Streifen (→ Abschnitt 3, `fe6076c`). Die freie Gegenlesung (`subq-savant-1.4`,
tiefe Begründung) lief in ein Time-out; dieser Teil der Runde ist nicht
gemessen.

**Zweite Runde** (der Rest-Diff `2ced807` … `67a97d2`: der CI-Schritt, die
Aufteilung des Beweises, die Statuszeilen-Prüfung, der Pillen-Fix): 12 Gates.
Zehn waren eindeutig (0,972 bis 0,9995 in der geprüften Richtung, 0,001 bis
0,085 bei den verneinenden). Zwei blieben unentschlossen — 0,35 auf „die Prüfung
kann aus der Szene heraus falsch grün werden“ und 0,66 auf „die Prüfung kann
falsch rot werden, obwohl das Produkt richtig ist“ — und der Schweregrad-Score
lag bei 4,1 mit seinem häufigsten Wert auf „eine echte, aber unwahrscheinliche
Lücke in einer Prüfung“.

Das wurde nicht als „wahrscheinlich in Ordnung“ verbucht, sondern einzeln
nachgelesen:

- **Falsch grün aus der Szene: nein.** In der Statusbox liegt nur die Zahl.
  Gemessen: 0 veränderte Pixel bei einem Streifen, der um 1 040 px wuchs.
- **Falsch rot: ein echter Fall.** Sind beide Timer abgelaufen, bevor der
  Proof-Thread zur Nachrichtenschleife kommt, hängt die Reihenfolge der beiden
  Timernachrichten vom System ab. Kommt die für `Fertig` zuerst, macht der
  Beweis das Bild und drückt im nächsten Takt `Fertig`: Streifen und Zeile sind
  dann gleich, der Beweis ist rot, obwohl das Produkt richtig ist. Der Pass, der
  das Bild nimmt, entfernt jetzt zuerst beide Timer (`c3f7e6b`).
- **Keine Fehler:** sechs weitere Punkte der Gegenlesung trifft der Code nicht
  — die Pille wird vor beiden Lesungen neu gezeichnet gelesen, der zweite
  Zweig ist durch `picture_taken` geschützt, `g_shot` wird nach der Sitzung
  freigegeben, `CaptureScreen` liefert genau das Rechteck, auf dem gleichen
  Thread läuft zwischen den Lesungen kein Poll, und die Pille bewegt sich nur
  durch einen Klick, den der Beweis nicht macht. Ein Punkt traf ein Kürzel im
  vorgelegten Auszug, nicht den Code.

**Dritte Runde** (die Lesung aus Abschnitt 4b): sieben Gates über
`subq-snap-latest`, diesmal mit dem vollständigen Code der vier Stellen im
Kontext (Layout, Zoom-Knöpfe, der `WM_MOUSEWHEEL`-Zweig, die zweite
Rad-Behandlung), nicht mit einem Auszug. Sechs Ja/Nein-Gates antworteten 0,9986
bis 0,9997: das Bild wird ohne jeden gespeicherten Versatz mittig gesetzt; die
Einpass-Grenze ist 0,10; die Zoom-Grenzen liegen darüber; das Rad verschiebt
das Bild nicht; die Enden eines 7 000-Zeilen-Streifens sind unerreichbar; die
Rechnung (625 px, 6 250 Zeilen, 0,275) stimmt. Der Schweregrad-Score lag bei
1,98 (drittes von vier Feldern, 97,5 %). Die Runde bestätigt die Lesung; sie
ersetzt kein Bild und keinen Lauf — auf einem Streifen dieser Länge wurde es
nicht gerendert.

**Eine Einschränkung dazu:** Die Zahlen, die Modell B vorgelegt wurden, lagen
um 1 px daneben — die Arbeitsfläche ist 686 px hoch, nicht 687; am Bild von
Lauf #80 nachgemessen sind es 624 px innere Höhe und 6 240 Zeilen (Abschnitt
6d). Modell B hat die vorgelegte Rechnung bestätigt, nicht die Welt: Ein Gate
prüft, was im Kontext steht. Am Befund — die Enden sind unerreichbar — ändert
das nichts; die Schwelle liegt bei 6 240 statt bei 6 250 Zeilen.

### 5b. Self-Pentest (Stufe 3, nur eigene Ziele)

| Stufe | Prüfung | Ergebnis |
|---|---|---|
| 1 | IDOR, Rollen-Bypass, Session-Isolation, API-Scopes, CSP/TLS/Header | **Nicht anwendbar**: das Programm hat keine Netzwerkfläche, keine Sitzungen und keine Rollen. Gemessen: `[PASS] PE IAT verified clean (0 network DLLs)`, Firewall-Prüfung `0 network sockets` und Ausgangssperre grün (CI). |
| 2 | Privacy, kein Upload, Speicher löschen, CSP | Kein neuer Schreib-, Netzwerk- oder Pfadausgang in dieser Etappe. Die vom Bildschirm gelesenen Puffer des Beweises (Bild, Statuszeile, die zwei Editor-Bilder und das Wächter-Bild) und der Streifen werden mit `SecureZeroAndVerify` genullt. Die Bilder enthalten nur die synthetische Szene, liegen außerhalb des Repositories und werden drei Tage als CI-Artefakt gehalten. |
| 3 | Leichter SAST / Zero-Leak | Hygiene-Gate 0 Funde (Arbeitsbaum und Historie); kein Secret, kein absoluter lokaler Pfad, keine private Adresse in Diffs, Docs und Commits dieser Etappe. |

## 6. Verifiziert

### 6a. Windows-CI (`windows-latest`, je Lauf per `workflow_dispatch` gestartet)

| Lauf | Commit | Ergebnis | Gelesen |
|---|---|---|---|
| #69 `48483344388` | `1feb3e8` | **Rot** | `[FAIL] WebP decodes pixel exact` auf dem Läufer (→ Abschnitt 3) |
| #70 `48485312505` | `9d4476c` | Grün | WebP `[SKIP]`; die Zeile nennt die Antwort dieses Windows |
| #71 `48495008362` | `c5d12dc` | Grün | Selbsttests 26 OK + 1 SKIP, 26, 64, 59 und 62; pytest 859 bestanden, 8 übersprungen |
| #72 `48497549359` | `2ced807` | Grün — ohne zu prüfen | 3 von 5 Bildern, 107 310 Bytes (Abschnitt 1.1) |
| #73 `48501088050` | `6ca71f7` | Grün | 5 Bilder; im Bild der Sitzung steht die Statuszeile auf 350 px (Abschnitt 2) |
| #74 `48501216106` | `6fc7969` | **Rot** (beabsichtigt) | `PROBE exit code of a renderer that cannot save: 1`, `not rendered: never_rendered` |
| #75 `48502396951` | `07edf3e` | Grün | Probe: Build Exit 1, je 2 rote Prüfungen (Abschnitt 1.2) |
| #76 `48506244216` | `a8a0c66` | **Rot** | `status line did not change with the strip (1150 px at the picture, 2190 px at Done, 0 pixels differ)` |
| #77 `48508624635` | `67a97d2` | Grün | 859 bestanden, 8 übersprungen; 5 Bilder, 176 176 Bytes |
| #78 `48513085853` | `d5da85a` | **Rot** | `the scroll-result picture lies over the status banner` — erster fremder Pixel bei 426, 114 |
| #79 `48514453938` | `5d91ba7` | **Rot** | `the guard-edit picture lies over the replace button` — erster fremder Pixel bei 82, 116 |
| #80 `48516522472` | `ebbc8ef` | **Grün** | 859 bestanden, 8 übersprungen (288,70 s); 237 OK + 1 SKIP; 6 Bilder, 226 063 Bytes |

Lauf #80 im Einzelnen (der letzte Lauf auf einem Code-Commit dieser Etappe).
Der Linux-Job (09:37:59 bis 09:38:30 UTC): Hygiene-Gate 0 Funde (Arbeitsbaum
und Historie), ruff ohne Beanstandung, der Stitcher-Selbsttest mit `g++`
(1 passed, 3 deselected). Der Windows-Job (09:38:33 bis 09:50:06 UTC):
Hygiene-Gate 0 Funde, `[PASS] PE IAT verified clean (0 network DLLs)`,
`0 network sockets`, die Ausgangssperre grün; die Selbsttests `image_file_io`
26 OK + 1 SKIP, `window_capture` 26, `snip_overlay` 64, `scroll_stitch` 59,
`scroll_capture` 62 — zusammen 237 OK und 1 SKIP; pytest 859 bestanden,
8 übersprungen; der Proof-Schritt `[proof] scroll session: the status line
showed 1150 px when the picture was taken, 2270 px at Done; the strip ended at
2270 px.` und `[PASS] Rendered the capture proofs cleanly.`; der
Artefakt-Schritt sechs Dateien mit 226 063 Bytes.

### 6b. Linux-Knoten

| Prüfung | Ergebnis |
|---|---|
| pytest (voll, `.venv`) | 801 bestanden, 66 übersprungen |
| ruff | `All checks passed!` |
| mypy | `Success: no issues found in 40 source files` |
| Hygiene-Gate (Arbeitsbaum und Historie) | 0 Funde |
| Syntaxprüfung der 21 in dieser Etappe geänderten `.cpp`-Dateien mit MinGW (`-fsyntax-only -Wall -Wextra`) | 18 Dateien ohne Fehler; `main_win32.cpp` 26 Meldungen, `image_file_io.cpp` und `image_file_io_selftest.cpp` je 2 — dieselben Meldungen wie am Stand `0f589d7` vor der Etappe (Dateiströme mit breitem Pfad und `make_preferred`, zwei Erweiterungen des MSVC) |

Der Linux-Knoten baut die Windows-Dateien nicht (kein MSVC, kein Desktop): Die
Syntaxprüfung ersetzt keinen Build. Das Verhalten messen die Selbsttests und
der Beweis auf dem CI-Läufer.

### 6c. Rot vor Grün

| Prüfung | Alt-Zustand, hergestellt durch | Rot? |
|---|---|---|
| CI-Gate der Beweisbilder | Renderer kann nicht speichern, sechstes Bild gefordert (Lauf #74) | **Ja** — Exit 1, `not rendered: never_rendered` |
| Monitorwahl und leere Fensterregion (`2286f51`) | Produktdateien zurückgebaut (Lauf #75) | **Ja** — Build Exit 1, je 2 rote Prüfungen |
| Editor: Datei ersetzt das Bild nur beim Dekodieren, fehlgeschlagene Öffnung braucht ein Fenster (`1feb3e8`) | Produktteil zurückgebaut, Prüfungen behalten (Kopie des Baums) | **Ja** — 2 failed, 9 passed, 2 skipped |
| Stitcher-Fixes (`a43ac1e`), sechs Rück-Mutationen | jede einzeln zurückgebaut (Kopie, `g++`) | zuerst **4 von 6**; nach `c5d12dc` **6 von 6** |
| Statuszeile folgt dem Streifen | Fix nicht im Build (Lauf #76) | **Ja** — 0 Pixel Unterschied bei 1 040 px Wachstum |
| Kein Bild liegt über dem Statusbanner | Prüfung allein im Build (Lauf #78) | **Ja** — erster fremder Pixel bei 426, 114 |
| Kein Banner liegt über den Knöpfen des Datei-Wächters | Prüfung allein im Build (Lauf #79) | **Ja** — erster fremder Pixel bei 82, 116 (der Zurück-Knopf wird nach dem ersten nicht mehr gelesen) |
| Timer-Reihenfolge des Scroll-Beweises | — | **Nein** — der Fall braucht ein Einfrieren von 3,4 s; durch Lesen geschlossen (Abschnitt 3) |

### 6d. Die sechs Bilder

Alle sechs Bilder von Lauf #80 wurden angesehen (Artefakt `capture-proofs`,
außerhalb des Repositories): Sie zeigen nur die synthetische Szene und den
Editor — kein fremdes Fenster, kein fremder Desktop.

| Bild | Zeigt | Gemessen am Bild | sha256 |
|---|---|---|---|
| `privateshot_capture_hero.png` | die Startseite mit den drei Wegen ins Bild | byte-identisch zu Lauf #77 | `ef5f3661` |
| `privateshot_capture_file_opened.png` | Editor mit geöffneter Datei; Banner „Datei geöffnet: ‚privateshot_proof_sample.png‘ — Rahmen prüfen/anpassen.“ ganz; 92 % | 0 von 5 Bannerzeilen mit fremder Farbe; Bild 880 × 550 px zwischen den Rahmenlinien x = 72 und 952, y = 167 und 717; anders als in Lauf #77 | `f517ac3a` |
| `privateshot_capture_guard_edit.png` | Bearbeitung aus dem Datei-Wächter: erste Zeile die zwei Knöpfe „Originaldatei geschwärzt ersetzen“ und „Zurück zum Wächter“, zweite Zeile das Banner „Datei-Wächter: ‚Beispiel-Bericht.png‘ (Seite 1) — Rahmen prüfen/anpassen & oben ‚Originaldatei geschwärzt ersetzen‘ klicken.“, darunter das Bild; 92 % | beide Knöpfe heil (kein fremder Pixel in den vier Zeilen unter der Beschriftung); 0 von 5 Bannerzeilen; Rahmenlinien y = 185 und 735; in dieser Etappe neu | `b134b04c` |
| `privateshot_capture_window_hover.png` | Overlay: das Fenster der Szene unverdunkelt, sein Rahmen, die Hinweiszeile | byte-identisch zu Lauf #77 | `e838fa2c` |
| `privateshot_capture_scroll_session.png` | Scroll-Aufnahme: Rahmen, Statuszeile „Scrollen … erfasst: 1.150 px“, `Fertig` | byte-identisch zu Lauf #77 | `7b0f7323` |
| `privateshot_capture_scroll_result.png` | Editor: Banner „Scrollbereich aufgenommen: 600 × 2.270 px — Rahmen prüfen/anpassen.“ ganz, der Streifen darunter; 27 % | 0 von 5 Bannerzeilen; Rahmenlinien x = 430 und 595, y = 130 und 754; 57 von 57 Streifenzeilen passen zur Liste; anders als in Lauf #77 (dort 29 %, Rahmen von y = 104 an) | `952f739a` |

Gemessen am Bild der Scroll-Sitzung (Lauf #73, 760 × 624 px): Der Rahmen ist
3 px breit — links bei x = 77 ein dunkler Pixel (28, 30, 34), bei x = 78–79 zwei
helle (248, 250, 252), der Bereich beginnt bei x = 80; rechts bei x = 680–681
hell, bei x = 682 dunkel; oben bei y = 171 dunkel, bei y = 172–173 hell, der
Bereich beginnt bei y = 174; unten bei y = 524–525 hell, bei y = 526 dunkel.

Die Höhe des Streifens folgt der Uhr der Szene: Höhe des Bereichs (350 px) plus
80 px je Schritt, ein Schritt alle 140 ms, `Fertig` nach 3 400 ms. 2 270 px sind
24 Schritte, 2 190 px sind 23.

**Am Bild von Lauf #80 nachgemessen** — dieselben Lesungen wie im Renderer,
in Python auf den PNGs gerechnet:

- **Banner:** In allen drei Editor-Bildern sind die fünf Zeilen unter dem
  Banner-Text (y = 114 … 118, im Wächter-Bild y = 150 … 154) von x = 80 bis
  x = 944 durchgehend in der Bannerfarbe — 0 von 5 Zeilen mit fremder Farbe.
- **Knöpfe:** In den vier Zeilen unter der Beschriftung eines jeden Knopfes
  steht kein Pixel einer anderen Farbe — der ersetzte Knopf in (52, 211, 153),
  der Zurück-Knopf in (35, 40, 51).
- **Der Streifen liegt unter dem Banner.** Das Banner endet mit y = 119; die
  Rahmenlinien des Streifens liegen bei y = 130 und y = 754, bei x = 430 und
  x = 595 — das Bild ist 624 Zeilen hoch: Die Arbeitsfläche ist 686 Zeilen hoch
  (800 − 48 − 38 − 28), mit 44 px über und 18 px unter dem Bild bleiben 624;
  2 270 px werden mit 0,2749 eingepasst, im Kopf steht „27 %“. In Lauf #77
  waren es 650 px innere Höhe, „29 %“ im Kopf und ein Rahmen von y = 104 an —
  über den Zeilen 114 bis 119 des Banners.
- **Die zwei anderen Bildlagen, aus dem Layout gerechnet:** Datei geöffnet:
  86 + 44 + (624 − 550) / 2 = 167; Wächter: 86 + 80 + (588 − 550) / 2 = 185.
  Die oberen Rahmenlinien im Bild liegen in genau diesen Zeilen.
- **Die Erwartung „28 %“, die vor Lauf #80 aufgestellt wurde, war falsch** —
  um 1 px: Sie rechnete mit einer Arbeitsfläche von 687 Zeilen und 625 px
  innerer Höhe. Das Bild zeigte 27 %; nachgerechnet am Layout ist 686 die
  richtige Höhe. Das Layout war richtig, die Erwartung nicht.
- **Der Streifen beginnt mit der fünften Listenzeile.** Alle 57 Streifenzeilen
  (40 px je Zeile im Streifen, 11 px im Bild) passen zu den Listenzeilen 5 bis
  61 — Hintergrund, Abschnittszeile bei 16, 36 und 56, Balkenbeginn innerhalb
  von 4 px. Das ist keine Lücke am Anfang: Die Szene ist ein eigener Prozess
  und scrollt, sobald ihre Fenster sichtbar sind; die Aufnahme nahm ihr erstes
  Bild auf diesem Läufer zwei Schritte (160 px) später.

## 7. Grenzen (bewusst, ehrlich)

1. **Alle Windows-Messungen dieser Etappe stammen vom CI-Läufer**, nicht vom
   Windows-Knoten der Welle: der war von einem fremden Job belegt. Die zwei
   Rechner sind nicht dasselbe — der Knoten maß einen 600 × 2 366 px Streifen,
   der Läufer 600 × 2 270 px (Läufe #73, #77, #80) und 600 × 2 190 px (#76).
   Die 2 366 px wurden nicht reproduziert.
2. **WebP ist nie byteweise dekodiert worden**, wo ein Decoder da war: der
   CI-Läufer hat keinen (die Zeile heißt dort `[SKIP]` und nennt die Antwort
   dieses Windows).
3. **Die pytest-Wachen der Win32-Teile sind Textprüfungen.** Sie lesen den
   Quelltext, nicht das Verhalten; das Verhalten messen die Selbsttests und der
   Beweis auf einem Desktop.
4. **Das Rücklesen ist eine Stichprobe.** Ein Fenster über der Mitte der Szene
   fällt nicht auf, deshalb werden die Bilder angesehen. Die zweite Lesung der
   Statuszeile liest den Bildschirm: Ein fremdes Fenster über der Zeile bei
   `Fertig` würde sie „verändern“. Die Lesung des Banners prüft fünf Zeilen
   unter seinem Text und die der Knöpfe vier Zeilen unter ihrer Beschriftung —
   nicht deren Text.
5. **Der Mechanismus des Fehl-Grün (Abschnitt 1.1) ist abgeleitet, nicht
   nachgemessen.** Gemessen ist das Ergebnis: keine Ausgabe, drei von fünf
   Bildern, grün.
6. **Die Timer-Härtung (`c3f7e6b`) hat keinen roten Lauf.** Der Fall braucht ein
   Einfrieren von 3,4 s vor dem ersten Aufruf; kein Lauf tat das.
7. **Die freie Gegenlesung der ersten Runde fehlt** (Time-out); die zweite
   Runde hat sie.
8. **Die Bilder liegen nicht im Repository** (es ist öffentlich). Sie sind
   drei Tage als Artefakt des jeweiligen Laufs vorhanden und werden mit dem
   ausgelieferten Programm neu erzeugt; was sie zeigen müssen, steht in
   `docs/wave-16-capture-proof/README.md`.
9. **`scroll_capture_window.cpp` hat 376 Zeilen** — über der Grenze, ab der
   eine Datei beim nächsten Anlass geteilt wird.
10. **Das Bild des Datei-Wächters setzt seinen Zustand direkt.** Es zeigt, was
    das Zeichnen mit den Feldern tut, die der Eintritt aus einem Fund setzt.
    Der Eintritt selbst — Fund in der Liste, Öffnen, Zurück — wurde in dieser
    Etappe auf keinem Rechner durchlaufen.
11. **Das Bild passt sich neu ein, wenn ein Banner erscheint oder verschwindet**
    (26 px, im 1280-×-800-Fenster rund 4 % der Höhe). Das ist die Folge der
    Entscheidung in 2b. Eine immer freigehaltene Zeile würde das Springen
    verhindern, kostete aber bei jedem Bild ohne Banner Platz; das ist eine
    Design-Entscheidung des Eigentümers.
12. **`main_win32.cpp` hat 9 260 Zeilen** — weit über der Grenze, ab der eine
    Datei geteilt werden muss. Diese Etappe hat dort 51 Zeilen hinzugetan und
    17 entfernt (Layout-Eingang, die Rücklesungen, das Wächter-Bild), weil die
    Beweis-Szenen den Zustand des Editors brauchen, der in dieser Datei lebt.
    Die Aufteilung ist ein eigener Architektur-Schritt.

## 8. Offene Punkte

- **Bild im Editor verschieben** (Abschnitt 4b): Mausrad über der Arbeitsfläche
  verschiebt senkrecht, Ziehen mit gehaltener Taste frei, Zoom hält den
  gesehenen Ausschnitt fest; erst danach ist die 10-%-Grenze harmlos. Zu
  prüfen mit einem Bild: ein Streifen jenseits der Fensterhöhe, oben und unten
  hingeschoben, und ein Zoom, der den gesehenen Ausschnitt hält.
- **Freie Zeile für das Banner immer halten oder nur bei Bedarf** (Abschnitt 7,
  Punkt 11) — Entscheidung des Eigentümers.
- **Merge und Release** bleiben die Entscheidung des Eigentümers; Show HN /
  Reddit / Scoop und der winget-CLA-Klick warten weiter auf ihn.
- **Die Showcase-Bilder** werden auf der Release-Maschine neu gerendert
  (Owner-Aktion).
- **Der native Spiegel der zweiten Token-Lesung** (`segment_reread` in
  `src/native`): `architectural_ripple`, mit einem Engine-Lauf für den
  ONNX-Fallback zu messen (Abschnitt 4a).
- **Der Eintritt in die Bearbeitung aus dem Datei-Wächter** auf einem Windows
  mit Desktop durchlaufen und ansehen (Abschnitt 7, Punkt 10).
- **WebP** byteweise auf einem Windows mit Decoder laufen lassen.
- **Die 600 × 2 366 px des Knotens** auf einem freien Windows-Knoten
  nachmessen.

## 9. Branch und Commits

Alles liegt auf `fleet/job-mxgvlr6n-6e1174` (aufgesetzt auf `0f589d7`):

| Commit | Inhalt |
|---|---|
| `a43ac1e` | `fix(scroll)`: der Stitcher liest eine ruhende Seite dort, wo der Streifen endet, eine Seite weiter oben und bewegte Balken richtig |
| `2286f51` | `fix(capture)`: die Monitorwahl folgt dem Desktop-Ursprung; eine leere Fensterregion ist kein Ziel |
| `1feb3e8` | `fix(editor)`: eine Datei ersetzt das Bild nur, wenn sie dekodiert; WebP wird im Selbsttest dekodiert |
| `9d4476c` | `test(image-io)`: eine WebP-Prüfung, die nicht besteht, sagt, was dieses Windows geantwortet hat |
| `fe6076c` | `docs`: die Hilfe sagt, dass sich wiederholende Zeilen seltener im Streifen stehen können als auf der Seite |
| `c5d12dc` | `test(scroll)`: fünf Stitcher-Prüfungen, die eine Rück-Mutation grün ließ |
| `2ced807` | `ci`: die Beweisbilder werden in jedem Lauf gerendert und drei Tage gehalten |
| `6ca71f7` | `fix(ci)`: der Proof-Schritt wartet auf den Renderer und liest seinen Exit-Code |
| `6fc7969`, `99d636b` | Probe „das Gate wird rot“ und ihre Rücknahme |
| `07edf3e`, `5075808` | Probe „beide Capture-Fixes werden rot zurückgebaut“ und ihre Rücknahme |
| `a8a0c66` | `test(capture)`: der Scroll-Beweis liest, ob die Statuszeile dem Streifen folgt |
| `67a97d2` | `fix(scroll)`: die Pille wird neu gezeichnet, wenn der Streifen wächst |
| `c3f7e6b` | `test(capture)`: der Scroll-Beweis drückt `Fertig` einmal, 1,9 s nach dem Bild |
| `d5da85a` | `test(capture)`: die Editor-Bilder werden auf das Statusbanner zurückgelesen |
| `5d91ba7` | `test(capture)`: das Wächter-Bild wird auf seine zwei Knöpfe zurückgelesen |
| `9be5356` | `fix(editor)`: ein Bild liegt unter dem Statusbanner und den Knöpfen des Wächters, nicht unter ihnen |
| `ebbc8ef` | `ci`: das sechste Bild wird verlangt |
| dieser Commit | `docs`: diese Abnahme und die fortgeschriebenen Listen |

Nichts gemergt, nichts getaggt, nichts publiziert.
(Dies beschrieb den Stand der Abnahme. Übergabe-Etappe 2026-12-10: die
Wellen-Zweige sind auf `main` `bc09193` gemergt; die Übergabe-Gates und die
Wave-17-Discovery stehen im Handover-Blatt, Abschnitt „Übergabe“.)
