# Welle 23a — Umsetzung des Blueprints: Katalog, `F1`, Tastaturwahl, Betriebsgrenzen der Sitzung

**Datum:** 2026-12-29
**Basis:** `main` @ `3de2b03`; Blueprint `docs/wave-23-privateshot-studio.md`, Wände `docs/SPEC_WALL.md`
und `docs/SPEC_WALL_SESSION.md`, Abnahme `docs/ACCEPTANCE_TESTS.md`
**Reihenfolge:** §6.1 des Blueprints. Diese Welle setzt die Scheiben B-6, A3, A5a und A8 um und
schließt von A1, was sich an `main` belegen lässt.
**Nachtrag 2026-12-30, Abnahme der Welle (Stufen 1–4):** §1, §2, §4.4, §6, §7 und §9 tragen, was
Selbst-Pentest, unabhängiges Gegen-Audit und die Beweisbilder fanden — zwei weitere
Funktions-Fixes (`6d4c294`, `d4816ac`), ein Fehler des Baus, den die Abnahme selbst einbrachte, und eine
Grenze, die offen bleibt (N11).
**Nachtrag 2026-12-30, zweite Lesart (Stufe 4, Gegenaudit und Beweisbilder):** §4.5 trägt, was ein
zweiter Durchgang des unabhängigen Gegen-Audits fand: das Programm log, dass es gelernt hat,
wenn es nur im Arbeitsspeicher gelernt hatte (`b83e7b0`), und die CI las das Baulog nicht
(`b49e1e5`). Grenzen 15 bis 17 und der Punkt 9 der nächsten Welle folgen daraus.

**Nachtrag 2026-12-30, Nacharbeit der zweiten Lesart:** §4.6 trägt, was ein blindes Audit an
der zweiten Lesart fand: Fünf Wege der Schale verwarfen das Banner des Lernschritts, das
Hygiene-Tor kannte die Namen der Werkzeuge hinter der Arbeit nicht, die Zeile N11 der Abnahme
stand zerstört, und das Log des Bench-Baus erreichte das Tor der CI nicht. Grenzen 18 und 19 und
die Punkte 10 und 11 der nächsten Welle folgen daraus.

---

## 0. Auftrag und Ergebnis in einem Blick

Der Blueprint verbot eigene Entwurfsentscheidungen: Jeder Block kam mit Verhalten, Grenzen,
Abnahmezeilen und Selbsttest-Schalter auf die Wand. Diese Welle hat ihn 1:1 umgesetzt und an
zwei Stellen zurückgemeldet, dass die Wand etwas versprach, das der Code nicht hielt (N7, N8).

| Scheibe | Block | Stand | Beleg |
|---|---|---|---|
| B-6 | Katalog der Oberflächentexte mit Ratchet je Datei | gebaut | `0589c69`; `tests/test_ui_string_catalog.py` |
| A3 | `F1` öffnet das Handbuch | gebaut | `d80ace0`; `tests/test_f1_opens_manual.py` |
| A5a | I — Tastaturwahl im Overlay (Punkt, Spann, Sprungtasten) | gebaut | `2a3f62f`, `cbff05d`, `d11ebc3`; `--test-snip-overlay`, 51 Prüfungen |
| A8 | N1, N5 — das Starttor | gebaut | `21c843e`; `--test-session-limits` |
| A8 | N2, N3 — das Ende der Aufnahme | gebaut | `ea30f19`, `86d8e13`; Overlay- und Scroll-Selbsttest |
| A8 | N6 — die Einstellungsdatei | gebaut | `58bf9ec`; `--test-settings`, `tests/test_settings_file.py` |
| A8 | N7 — die Diagnose-Pipe | gebaut | `cd5ac18`; `--test-diag-pipe`, `tests/test_diag_pipe_answers.py` |
| A8 | N8 — das Lernpaket | gebaut | `c122a4f`, `69d4e88`; `--test-knowledge-pack`, `tests/test_knowledge_pack_reject.py` |
| A8 | N9 — die eigene Ausgabe des Wächters | gebaut | `ce0625a`, `4a98ed8`; `--test-file-guard`, `tests/test_guard_own_output.py` |
| A8 | N4 — letzte Region nach Anzeige-Wechsel | **nicht gebaut** | wartet auf Block H (A4); in der Abnahme als „noch nicht gebaut" verzeichnet |
| A1 | Stabilisieren: Issues #42, #5, #1 | alle drei geschlossen | Kommentare in den Issues, §3 |
| A1 | Issue #4 — winget | **offen** | Release v3.2.0 ist Eigentümer-Entscheidung (A2) |

Nicht Gegenstand dieser Welle und unverändert festgeschrieben: A4 (Block H), A6 (Block J),
A5b (Block K), A7b/A7c (Block M: Englisch und Sprachschalter), A2 (Release). Sie warten auf
die Reihenfolge des Blueprint oder, wie A2, auf das Go des Eigentümers. Der Grund für den
Schnitt steht dort: A4 und A6 setzt der Blueprint hinter den Schreibtisch-Spike S (§6.1;
§6.4 e und h: an einem echten Schreibtisch zu messen, nicht im CI-Knoten), A5b hängt an A6,
A7b und A7c an A5b. Dieser Lauf hat keinen Schreibtisch; vor der Messung zu bauen wäre ein
Abweichen vom Plan. Deshalb fehlt auch N4, das auf Block H wartet.

---

## 1. Die Commits der Umsetzung

| Commit | Inhalt |
|---|---|
| `ed923c3` | Gegenaudit der Stufe 2: Block N, Bedrohungen T14–T16, Abnahme N1–N9 und X5 |
| `a1909aa` | Welle 22 stabilisiert: Tray-Selbsttest und Beweisbilder in der CI, Wiki-Rücklinks (A1) |
| `0589c69` | Katalog der Oberflächentexte, Ratchet je Datei (B-6) |
| `d80ace0` | `F1` öffnet das Handbuch statt des Info-Dialogs (A3) |
| `2a3f62f`, `5400a5c`, `b3db942`, `cbff05d` | Tastaturwahl im Overlay und ihr Selbsttest (A5a) |
| `21c843e` | Starttor: erhöhtes Token und zweite Instanz (N1, N5) |
| `ea30f19`, `86d8e13` | Sperre, Standby und Anzeige-Wechsel beenden die Aufnahme (N2, N3) |
| `58bf9ec` | Einstellungsdatei: Vorgabe je Fall, atomares Schreiben (N6) |
| `d11ebc3` | Die Maßangabe eines Fensters unter der Hinweiszeile steht im Rahmen |
| `cd5ac18` | Jede Antwort der Pipe wird an einer Sperrliste gemessen (N7) |
| `c122a4f`, `69d4e88` | Abgelehnte Lernpakete lassen die Lerndatei, wie sie war (N8) |
| `ce0625a`, `4a98ed8` | Die eigene Ausgabe des Wächters wird nicht erneut gelesen (N9) |
| `7ba9acf` | Hilfe, Wiki, READMEs, Wände, Abnahme und Code-Map nennen die Blöcke I, L und N |
| `c9f695e` | Die Konsol-Ströme werden in einer Einheit wieder geöffnet (fünf C4996 des Baus) |
| `6c13551` | Code-Map: die Konsol-Einheit und die gemessenen Größen |
| `0b0ef35`, `caf8302`, `cbb5ab5`, `ad2be78`, `31a6bb0` | Protokoll dieser Welle; Hilfe, Wiki, READMEs, Wände und Abnahme nennen die Ränder der Sitzung |
| `0af7978`, `e1a26ab` | Abnahme der Welle: Das Gedächtnis des Wächters leert bei jedem neuen Urteil, ein Paket-Import ohne Speichern nimmt alles zurück, ein Profil neben dem Programm wird zuerst gelesen, und ein gescheitertes Speichern sagt es |
| `6fea2d3`, `b695a6e` | Der Bau: `dialogs_ui.cpp` bezieht den Katalog ein; der Test der offenen Lecks schreibt seine Szene nach `tmp_path` |
| `6d4c294`, `ed0e94e` | Stufe 4, Selbst-Pentest: Ein Profil, das die Variable nennt, fällt nicht auf das Profil des Benutzers zurück; die Konstante dafür ist `inline` |
| `d4816ac` | Stufe 4: Ein Weg zu einer Freigabe mit zwei Schrägstrichen ist ein Pfad — Validator, Spiegel im Seed-Skript, Pipe |

---

## 2. Gemessen

### 2.1 Läufe

Jeder Commit verlinkt auf seine Läufe.

| Commit | Ergebnis |
|---|---|
| [`ea30f19`](https://github.com/Ralle1976/privateshot-studio/commit/ea30f19/checks), [`cbff05d`](https://github.com/Ralle1976/privateshot-studio/commit/cbff05d/checks) | rot (je eine Zeile des neuen Sitzungs-Selbsttests), behoben |
| [`86d8e13`](https://github.com/Ralle1976/privateshot-studio/commit/86d8e13/checks) | grün; Beweisbild des Overlays angesehen |
| [`cd5ac18`](https://github.com/Ralle1976/privateshot-studio/commit/cd5ac18/checks) | grün, beide Jobs; 1604 passed, 10 skipped |
| [`ce0625a`](https://github.com/Ralle1976/privateshot-studio/commit/ce0625a/checks) | grün, beide Jobs; aber fünfmal `warning C4996` im Baulog (§4.3) |
| [`6c13551`](https://github.com/Ralle1976/privateshot-studio/commit/6c13551/checks), der letzte Code-Stand | grün, beide Jobs; 1628 passed, 11 skipped; kein `warning C` im Baulog; `zero_network_dlls: true`; Beweisbild angesehen |
| [`0af7978`](https://github.com/Ralle1976/privateshot-studio/commit/0af7978/checks) | grün, beide Jobs |
| [`e1a26ab`](https://github.com/Ralle1976/privateshot-studio/commit/e1a26ab/checks) | rot: ein Fehler des Baus in `dialogs_ui.cpp` — der Katalog war nicht eingebunden (Grenze 5: auf diesem Rechner nicht übersetzbar) |
| [`b695a6e`](https://github.com/Ralle1976/privateshot-studio/commit/b695a6e/checks) | grün, beide Jobs; die 16 Beweisbilder des Laufs angesehen (§4.4) |
| [`d4816ac`](https://github.com/Ralle1976/privateshot-studio/commit/d4816ac/checks) | rot: `error C2864` — die Konstante aus `6d4c294` war ein statisches Mitglied mit Anfangswert und nicht `inline`. Der Bau hielt an der ersten Übersetzungseinheit an; die zwei anderen mit neuen Selbsttests wurden nicht erreicht |
| [`ed0e94e`](https://github.com/Ralle1976/privateshot-studio/commit/ed0e94e/checks) | [beide Jobs grün](https://github.com/Ralle1976/privateshot-studio/commit/ed0e94e/checks) |
| [`b83e7b0`](https://github.com/Ralle1976/privateshot-studio/commit/b83e7b0/checks), [`b49e1e5`](https://github.com/Ralle1976/privateshot-studio/commit/b49e1e5/checks) | [beide Jobs grün](https://github.com/Ralle1976/privateshot-studio/commit/b49e1e5/checks) — der Lauf des Zweigstands: 1669 passed, 11 skipped; der native Bau grün, das Warnungs-Tor grün |
| [`8a9eaf4`](https://github.com/Ralle1976/privateshot-studio/commit/8a9eaf4/checks) | [beide Jobs grün](https://github.com/Ralle1976/privateshot-studio/actions/runs/52706436968), von Hand ausgelöst (der Zweig ist nicht `main`); 1688 passed, 12 skipped; `no compiler warning in the build log`, null `warning C` und null `warning LNK` im ganzen Log; der Bau der Schale mit den fünf Wegen (§4.6) |

### 2.2 Suite, lokal und auf Windows

Ohne den großen Korpus (`tests/test_korpus_gross.py` läuft nur auf Windows): 1399 passed,
230 skipped, 10 deselected; `ruff check .` ohne Befund. Vor der Umsetzung waren es 1393.
Auf Windows, im Lauf auf `6c13551`: 1628 passed, 11 skipped. Der eine Skip mehr als im
Lauf davor ist der lokale Bau der Namensregel (`test_the_own_output_names_build_and_run_here`):
Auf Windows setzt er bewusst aus, weil der Selbsttest der gebauten Datei die Regel am echten
Beobachter misst.

Am Ende der Abnahme (2026-12-30, `ed0e94e`): lokal 1419 passed, 237 skipped — zwanzig Prüfungen mehr
als zu Beginn der Abnahme; `ruff check .` ohne Befund, `mypy` ohne Befund (37 Dateien unter
`src/pipeline`), das Hygiene-Tor mit 0 Befunden über Arbeitsbaum und Vorgeschichte. Der CI-Lauf des Zweigstands auf `ed0e94e` ([52667222274](https://github.com/Ralle1976/privateshot-studio/actions/runs/52667222274)) endete mit beiden Jobs grün.

### 2.3 Größen der Dateien, Basis gegen Ende

| Datei | `3de2b03` | Ende | |
|---|---|---|---|
| `src/native/main_win32.cpp` | 617 | 666 | Grenze der Schale: 900 |
| `src/native/installer_main.cpp` | 864 | 865 | |
| `src/native/file_guard_engine.cpp` | 5524 | 5701 | Altlast, weiterer Code ging in Teil-Dateien |
| `src/native/privateshot_inference.cpp` | 12190 | 12190 | Altlast, unverändert |
| `src/native/win32_cli_devtools.h` | 657 | 678 | Teil der Schale |
| `src/native/win32_settings_file.h` | — | 219 | neu |
| `src/native/win32_knowledge_pack_reject.h` | — | 244 | neu |
| `src/native/win32_session_limits.h` | — | 76 | neu |
| `src/native/session_messages.h` | — | 59 | neu |
| `src/native/diag_pipe_answer.h` | — | 47 | neu |
| `src/native/file_guard_output_name.h` | — | 31 | neu |
| `src/native/console_attach.h` | — | 24 | neu, keine der 26 Teile |

Der Ratchet (`tests/test_ui_string_catalog.py`) kam in dieser Welle (`0589c69`: Engine 368,
Schale 57) und steht am Ende bei 375 und 59 — neun Zeichenketten außerhalb des Katalogs mehr,
die Meldungen der neuen Selbsttests darunter. Er erlaubt je Datei nie mehr als zuvor;
`console_attach.h` kommt mit 0.

Am Ende der Abnahme (2026-12-30): `privateshot_inference.cpp` 12303 (+113), `win32_knowledge_pack_reject.h`
302 — über der Marke von 300, ein Signal zum Teilen beim nächsten Anlass —, `diag_pipe_answer.h` 72.
Eine Include-Zeile kam in `dialogs_ui.cpp` (1076 Zeilen, Altlast), eine geänderte Zeile in
`scripts/harmonize_seed_knowledge.py` (864 Zeilen, Altlast): keine von beiden wuchs. Der Ratchet steht
bei 64 und 8 für die zwei Dateien, die die Abnahme anfasste — beide Zahlen wie zuvor.

---

## 3. A1 — Issues mit Beleg geschlossen

**#42, Null-Byte-Buildprodukte gelten als veraltet.** Ursache war die Frische-Regel, die nach
dem Zeitstempel urteilte. Sie urteilt seit `69b088b` (auf `main`) über die Objektdateien: Ein
Null-Byte-Objekt ist ein Fehler mit seinem Hinweis, frische Binärdateien ändern nichts. Die sechs
im Issue genannten Tests liefen im Lauf auf `cd5ac18` grün (§2.1). Grenze, nicht Teil des Issues:
Die Regel liest Quelltexte und Hilfsmittel, keine Header —
ein allein geänderter Header macht die Binärdateien nicht veraltet.

**#5, Korpus mit zweitem OCR-Leser.** Der Korpus ist erweitert, die Gegenlesen-Kette steht
(`tests/test_second_ocr_coverage.py`, `tests/test_studio_export_leak_gate.py`,
`tests/test_studio_export_echt.py`, `tests/test_corpus_erweiterung.py`, `tests/test_korpus_gross.py`,
`benchmarks/independent_ocr.py`, `benchmarks/studio_export_leak_gate.py`), alles auf `main`.
Beleg: derselbe Lauf.

**#1, die opt-in-IP-Schicht.** Die Schicht steht (`3156b49`, `54ade26`, `ad59b98` auf `main`),
424 Prüfungen der sechs Python-Dateien der Schicht — 34 + 130 + 112 + 65 + 80 + 3, keine rot, keine
übersprungen —, `zero_network_dlls: true`.
Das Kriterium „0 Warnungen" war bis zum Ende dieser Welle wörtlich nicht erfüllt — der Lauf auf
`ce0625a` hatte fünf `C4996` (§4.3). Der Lauf auf dem letzten Code-Stand `6c13551` hat keins: null
`warning C` im ganzen Baulog, auch keine Warnung des Linkers. Gemessen ist das auf dem Zweig;
`main` erreicht der Stand mit der Zusammenführung.

---

## 4. Was die Gegenlesung fand, und was daraus wurde

### 4.1 Die Wand versprach, was der Code nicht hielt

- **N7 (Pipe).** Die Wand beschrieb die Antworten als „Koordinaten, Vertrauenswerte, Dateinamen".
  `inspect_finding` und `inspect_editor` lieferten den erkannten Text samt Grund; `status`,
  `findings` und `control` volle Pfade; der Pipe-Name trug die SID. Jetzt hält der Server jede
  Antwort vor dem Schreiben an eine Sperrliste. Grenze, geblieben: Die Liste ist eine Sperrliste,
  keine Freigabeliste — ein neues Feld, das nichts Gesperrtes enthält, kommt heraus.
- **N8 (Lernpaket).** Die Wand begründete die Ablehnung mit einer maschinengebundenen
  Entschlüsselung und einer Paketprüfung — beides gibt es nicht. Das Paket ist Klartext ohne
  Prüfsumme; die Bindung an Benutzer und Rechner gilt für die lokale Lerndatei. Ob ein Paket
  künftig seinen Ursprung ausweist, ist Entscheidung des Eigentümers.

### 4.2 Befunde der Code-Gegenlesung an N8 und N9 (behoben, `4a98ed8`, `69d4e88`)

| Befund | Folge |
|---|---|
| Das Gedächtnis der Live-Beobachtung überlebte eine neue Maske und eine neue Engine, obwohl beide anders urteilen | Ein Flag neben dem Gedächtnis wird gesetzt, wo sich Maske oder Engine ändern; der Live-Worker — der einzige Thread, der das Gedächtnis hält — leert es vor dem nächsten Scan. Selbsttest-Teil (d), Exit-Code 102 |
| An der Grenze von 4096 kam das Leeren nach dem Eintrag: Die gerade gelesene Datei verlor ihren Eintrag und wurde zweimal gelesen | Leeren vor dem Eintrag, Schwelle `>=` |
| Der zweite Scan wartete fest 3000 ms und verwarf dann 700 ms lang jede Meldung, bevor er zählte | Die Wartezeit ist doppelt so lang wie der Live-Fund brauchte, mindestens 3000 ms; jede Meldung ab dem Schreibbeginn wird gezählt |
| `SameLearning` verglich 12 von 28 Feldern der Statistik | Alle 28; der Test liest die Liste aus dem Header |
| „Sein Schlüssel überlebt den Start nicht" stimmte, solange der fremde Schlüssel noch in der Datei stand: Der Start allein schreibt nichts | Ein Lernschritt wird herbeigeführt (derselbe für beide Profile des Tests), die gespeicherte Datei wird gelesen; ein Schritt, der nicht speichert, fällt durch |
| Ein exportiertes Paket ohne schließende Klammer, eine grüne Zusammenfassung über roten Prüfungen, ein `printf` ohne `<cstdio>` | behoben |

Jeder der 14 Mutationen dieser Gegenlesung (neun an N9, fünf an N8) macht mindestens einen
Quelltext-Wächter rot; dazu bleiben die zwölf und neun der ersten Fassung rot — 35 am heutigen
Stand, alle soeben erneut gemessen. Die 14 liefen im Speicher, die 21 nacheinander in den
Dateien, jede zurückgeschrieben (Prüfsumme und `git status` gleich danach).

### 4.3 „0 Warnungen" — gemessen statt behauptet

Das Protokoll des grünen Laufs auf `ce0625a` zeigte fünfmal `warning C4996: 'freopen'`: Drei
Stellen öffneten einen Standardstrom selbst wieder auf der Konsole, und MSVC vermerkt `freopen`
als veraltet. Das Pragma, das das verstummen lässt, darf in keinem Teil der Schale stehen
(`tests/test_native_unit_split.py`). `console_attach.h` ist jetzt der eine Ort: nur `<cstdio>`,
header-only, außerhalb der 26 Teile; `tests/test_console_attach.py` hält es. Der Lauf auf dem
`6c13551` hat kein `warning C` mehr — null im ganzen Baulog (§2.1).

### 4.4 Stufe 4 der Abnahme, 2026-12-30: Selbst-Pentest, Gegen-Audit, Beweisbilder

**Selbst-Pentest, Stufe 3, auf eigene Ziele begrenzt.** Das Programm hat keine Webfläche, kein Konto
und keine Schnittstelle im Netz. Von außen erreicht es nur die Diagnose-Pipe — opt-in, DACL der SID,
ferne Verbindungen werden abgewiesen (bestehender Selbsttest) — und Dateien, die es liest.

| Stufe | Was geprüft wurde | Ergebnis |
|---|---|---|
| 1 — fremde Rechte, Sitzungen | Pipe (DACL, ferne Verbindungen), zweite Instanz (N5); das Programm kennt keine Rollen, Sitzungen im Web-Sinn und keine Schnittstelle mit Berechtigungen | nichts gefunden; CSP und TLS haben hier kein Objekt |
| 2 — Privatsphäre | Importtabelle ohne Netz-DLL (`zero_network_dlls`) und das Tor für ausgehende Verbindungen, beides in der CI; die Python-Aufnahme sperrt Sockets (`NetworkFirewallGuard`); die Schreibstellen des Wächters gelesen — Konfigurationsdatei, das synthetische EML des Selbsttests, die Selbsttest-Lambdas | **F3** und **F1**, beide unten geschlossen. Gelesen, nicht bewiesen: dass kein Weg erkannten Text oder Bildpunkte in eine Datei schreibt |
| 3 — leichtes SAST, Null Leck | Hygiene-Tor über Arbeitsbaum und Vorgeschichte; der Diff der Abnahme auf Kennworte, Adressen und Wege gelesen | 0 Befunde |

| Befund | Klasse | Was wurde daraus |
|---|---|---|
| **F3.** Ein Profil, das `PRIVATESHOT_HEURISTICS_PATH` nennt, fiel bei gescheitertem Speichern auf `%APPDATA%` zurück — und nahm damit dem Profil des Benutzers den Platz. Die Variable ist das Mittel, mit dem Selbsttest, Bench und Diagnose sich von diesem Profil fernhalten | local_patch | `6d4c294`: Ein Tor in `SaveHeuristics()` nach dem Versuch am benannten Ort. Der achte Fall des Selbsttests stellt es härter: ein Wächterprofil unter sandboxed `%APPDATA%`, die Variable nennt einen Ordner. `tests/test_heuristics_profile.py` |
| **C2864.** Der Commit `6d4c294` hielt den Windows-Bau an: Die neue Konstante war ein statisches Mitglied mit Anfangswert und kein Integral-Typ — `inline` fehlte | eigener Fehler der Abnahme | `ed0e94e`: `inline`; der Test verlangt die Form. Seither wird jede neue C++-Form vor dem Push an einer Nachbildung übersetzt (`g++ -std=c++17`) — die Nachbildung der alten Form bricht wie C2864, die neue übersetzt und linkt. Vorgeschrieben war das nicht; es ist die Lehre aus Grenze 5 |
| **F1.** `//server/freigabe` kam durch den Validator des Lernpakets und durch die Sperrliste der Pipe — mit zwei Schrägstrichen, auch escapet. Win32 nimmt beides als Pfad | local_patch | `d4816ac`: `re_unc_fwd_path` im Validator, dieselbe Form im Spiegel des Seed-Skripts, `kForwardWays` in der Regel der Pipe. Adressen des Netzes (`https://`) bleiben sauber. Grenze 12 |
| **F2.** Ein Profil liegt neben der EXE; das Medium nimmt nach dem Start keine Dateien mehr an. Gespeichert wird dann unter `%APPDATA%` — mit Erfolg gemeldet —, gelesen wird beim nächsten Start wieder das alte neben der EXE | architectural_ripple | Nicht geschlossen. Grenze 10, N11, die Wand beim Ort des Profils. Die Regel, die die Lücke hat, kam aus der zweiten Lesart dieser Abnahme (§7, Grenze 4 und die Wand) |
| q6 des Gegen-Audits (0,51): Ein Erfolgsbanner, obwohl nicht gespeichert wurde | am Code widerlegt | Jedes Erfolgsbanner in `CommitActiveScreenLearning` steht hinter `ok`; ohne `ok` meldet die Zeile `LearningNotWritten` |

Vier Wegnahmen am 2026-12-30 gemessen — das Tor, die Suche im Validator, das `inline`, die Regel der
Pipe: je genau ein Wächter rot, danach alles grün und der Baum sauber.

**Unabhängiges Gegen-Audit (nicht der Umsetzer).** Ein kalibrierter Ja/Nein-Leser bekam
dreizehn kalibrierte Fragen über einen Diff von 104 KB (Welle-N-Blöcke, CI, Seed): elf
sauber, q11 (0,006) ist F2, q6 steht oben. Eine freie Gegenlesung desselben Diffs erschöpfte
vor einem Ergebnis und lieferte nichts. Ein dritter, unabhängiger Lesedurchgang brach mit
„Model request failed" ab. Ein Ergebnis dieses dritten Durchgangs gibt es nicht; er zählt nicht als Prüfung.

**Beweisbilder, angesehen.** Die 16 Beweisbilder des Laufs auf `b695a6e`: elf zeigen, was sie behaupten
— Startbildschirm, Hover mit Hinweiszeile und Maßangabe, Overlay mit den drei Tastatur-Wegen,
Datei-Wächter nach dem Ersetzen, Datei im Editor, Scroll-Aufnahme und ihr Ergebnis, Sitzungs-Ablage mit
drei Sitzungen, Einzelschwärzung, Vergleichsvorschau mit dem roten Banner, Schnellprüfung —, alle
lesbar, nur synthetische Daten, keine KI-Artefakte. Der Makel aus Grenze 7 steht weiter: Im dritten
Panel des Overlays liegt die Pille auf der Titelzeile. Fünf Beweisbilder des hohen Streifens zeigen nur
Grau (Grenze 11). Dazu die vier veröffentlichten Bilder unter `docs/screenshots/` und die zwei
Komposite unter `docs/launch/`. Drei Verdächte, am Code und am Pixel widerlegt: Die Banner schließen mit
`“` (U+201C) — 31 Öffnungen, 31 Schließungen im Katalog; im Vorher/Nachher sind Schrift und Pixel
außerhalb der Schwärzungen dieselben (0 abweichende von 34.000 im Block der Hinweise); kein roter Punkt
an den Balken. Alles drei war ein Eindruck des heruntergerechneten Bildes. Mobil und Playwright: nicht
anwendbar, das Programm hat keine Webfläche.

### 4.5 Zweite Lesart, 2026-12-30: Das Programm sagt dem Benutzer, dass es nur im Arbeitsspeicher gelernt hat

**Befund F4 (unabhängiges Gegen-Audit).** Ein kalibrierter Ja/Nein-Leser bekam dreizehn kalibrierte
Fragen über den Diff der Welle: elf klar, q10 unentschieden (0,46) — die Frage, ob der
Lernschritt Erfolg meldet, wenn das Profil nicht geschrieben werden konnte. Eine freie Gegenlesung
erschöpfte erneut vor einem Ergebnis (Grenze 13). Am Code verifiziert:

| Stelle | Befund | Was daraus wurde |
|---|---|---|
| `CommitActiveScreenLearning` | Das Banner des Schritts war ehrlich, die **Rückgabe** nicht: `true`, unabhängig vom Schreiben. Drei der fünf Lernwege nahmen nur diese Rückgabe und warfen das Ergebnis weg | `b83e7b0`: Der Schritt sagt, ob das Profil ihn genommen hat (`bool* profile_written`), und jeder Weg, der lernt, trägt die Warnung |
| „Speichern unter" (`win32_action_dispatch.h`) | Die Notiz meldete „Deine Korrekturen wurden lokal gelernt (+N Einweg-Hashes, …)", auch wenn das Profil nicht geschrieben werden konnte — die Notiz log, was nicht geschehen war | Die Notiz nennt den Grund; die Zahlen stehen nur dort, wo sie stimmen |
| „Ersetzen" und „Schnellspeichern" | Das Ergebnis des Lernschritts fiel auf den Boden: der Benutzer erfuhr, dass die Datei gespeichert war, und nichts über die Korrekturen | Der Wächter und das Banner des Schnellspeichern sagen die Warnung |
| Scroll-Aufnahme und geöffnete Datei | Das Banner des Schritts wurde vom Banner des Wegs überschrieben | Das Banner des Wegs trägt die Warnung vor seinem Text |
| Die drei Texte | Sie standen nicht im Katalog | Drei Zeilen im Katalog (deutsch und englisch): `LearningNotWrittenPlain`, `LearningNotWrittenAfter`, `LearningNotWrittenNote` |

**Die CI liest das Baulog (`b49e1e5`).** Der Bau war lange grün, während fünf Warnungen in seinem
Protokoll standen, die niemand las (§4.3). Das Log des letzten grünen Windows-Laufs trägt keine
(`warning C` und `warning LNK`: null im ganzen Log) — die vier Altlasten sind `-Wall`-Notizen zweier
Cross-Compilate, nicht die Schalter des Baus (`/W3`). Der Bau schreibt sein Log in eine Datei, der
nächste Schritt liest sie: eine Compiler- oder Linker-Warnung beendet den Job. Der Rückgabewert des
Baus beendet ihn weiterhin auch.

**Wächter.** `tests/test_learn_warning.py` (elf Prüfungen) liest die Schale: der Schritt sagt es,
jeder der fünf Wege trägt es, kein Weg wirft das Ergebnis weg, der Katalog trägt beide Sprachen.
Sieben Wegnahmen am Quelltext — das Tor des Lernschritts, die fünf Lernwege, die Warnung im Banner
— machen je mindestens einen Wächter rot. `tests/test_ci_build_gate.py` (zwei Prüfungen) hält die
CI am Tor.

### 4.6 Nacharbeit der zweiten Lesart, 2026-12-30: Was der Lernschritt sagt, überlebt den Bildwechsel

**Befund (ein blindes Audit der zweiten Lesart).** Der Lernschritt sagt seit `b83e7b0`, ob das Profil
ihn genommen hat — aber fünf Wege der Schale riefen ihn auf und legten danach ein anderes Bild
auf den Schirm:

| Weg | Was geschah | Was daraus wurde |
|---|---|---|
| Gegriffener Bereich (`RunInteractiveSnipOverlay`), Monitor-Aufnahme (`CaptureScreenRectToEditor`), Demo (`LoadBuiltInDemo`) | Die Ablage nahm das alte Bild mitsamt seinem Banner in den Hintergrund; das Banner des Schritts ging mit ihm — auf dem neuen Bild stand nichts | `CommitPendingLearning` gibt das Banner des Schritts zurück (das alte Bild behält seines in der Ablage); `ShowLearnStepBanner` setzt es auf den Bildschirm, der folgt |
| Ein Fund des Datei-Wächters (`ApplyGuardFindingPayload`) | Der Text des Wegs schrieb über das Banner des Schritts | `LearningProfileWarning(profile_written, …)` stellt die Warnung vor den Text des Wegs |
| Schließen eines Ablagefachs (`CloseTraySlot`) | Das Bild aus dem Ablagefach brachte sein eigenes Banner mit und überschrieb das des Schritts | Blieb das Lernen im Arbeitsspeicher, steht die Warnung nach dem Laden vor dem Banner des Bilds |

In allen fünf Fällen las der Benutzer „Datei gespeichert" oder den Namen des Wächters und nicht,
dass das Gelernte beim nächsten Start weg ist. Das Banner war ehrlich; der Weg warf es weg.

**Wächter.** `tests/test_learn_warning.py` liest jetzt alle `src/native/*.h` (achtzehn Prüfungen,
vorher elf): Jeder Aufruf von `CommitPendingLearning(` und `CommitActiveScreenLearning(` fragt,
ob das Profil den Schritt genommen hat; kein Aufruf leert das Banner, ehe er zurückkehrt; nimmt
der Weg das Bild weg, trägt er das Banner des Schritts auf den nächsten Bildschirm; schreibt er
ein Banner, bleibt die Warnung davor. Vierzehn Wegnahmen — die sieben der zweiten Lesart und
sieben neue — machen je mindestens einen Wächter rot. `tests/test_learn_banner_flow.py` liest die
fünf Wege in der Reihenfolge ihrer Zeilen und baut die Übergabe aus den Funktionen der Schale
selbst (`tests/native/learn_banner_check_main.cpp`, zehn Fälle: nichts gelernt, gelernt und
gespeichert, nichts Neues, nicht gespeichert, …). Gegen den Quelltext von `c9ecb0f` sind
vierzehn der 24 Prüfungen rot — der erweiterte Wächter, die sieben neuen Wegnahmen, die fünf
Wege, der Bau; mit der Nacharbeit keine. Gemessen ist der Quelltext und die Übergabe, nicht
ein Lauf der Schale mit einem echten Schreiberfehler am Profil: Den stellt kein Selbsttest.

**Dasselbe Audit, am gleichen Tag geschlossen:**

- Das Hygiene-Tor liest die Namen der Werkzeuge, Modelle und Methoden hinter der Arbeit
  (`internal_tooling`, nur den Arbeitsbaum — die Vorgeschichte trägt die Namen früherer
  Wellen). Am Stand `c9ecb0f` findet die Regel 152 Zeilen in 34 Dateien. Die drei Platzhalter
  der Audit-Vorlage in §4.5 tragen jetzt den gemessenen CI-Lauf bzw. ein offenes „gibt es
  nicht".
- Die Zeile N11 der Abnahme stand zerstört (ein Zeilenrest ohne Nummer); `31a6bb0` enthält keine
  Zeile N11. Sie ist aus der Wand und Grenze 10 neu gebaut — am Quelltext gelesen, nicht
  gefahren.
- Das Log des Bench-Baus erreichte das Tor der CI nicht: Der Link-Schritt druckte nur bei einem
  Fehler. Er geht jetzt durch `build_step` (`tests/test_build_bench_stale.py`, drei Prüfungen
  neu; die zwei neuen Wächter sind gegen den alten Code rot).
- `ROADMAP.md` nannte #42 noch offen; die Zeile nennt jetzt den Stand von §3.

---

## 5. Befunde der Doku-Gegenlesung (behoben)

Sechzehn Stellen in Hilfe, Wiki, READMEs, Wänden und Abnahme sagten mehr oder anderes als der
Code. Die wichtigsten:

- **„Bricht ab wie `Esc` und nullt alle Puffer."** Sperre und Standby rufen im Overlay denselben
  Abbruchpfad wie `Esc`, in der Scroll-Aufnahme aber `Cancel()`: Der Streifen wird verworfen —
  `Esc` nähme ihn mit in den Editor. Genullt werden nur die Bildpuffer der Aufnahme; ein offenes
  Bild im Editor und die Ablage bleiben.
- **„Je Feld nur der Standardwert."** Ein Wert außerhalb seiner Grenze kostet sein Feld die
  Vorgabe; ein unlesbarer Wert beendet das Lesen, und alle folgenden Felder behalten die Vorgabe.
- **„Gleicher Windows-Benutzer."** Der Mutex steht unter `Local\`: Es zählt die Sitzung, nicht das
  Konto. Die Exit-Codes 3 (erhöhter Start) und 4 (zweite Instanz) standen nirgends.
- **Das Gedächtnis des Wächters.** Es fasst höchstens 4096 Pfade und beginnt über der Grenze leer;
  ein Ordnerscan bewertet immer neu; Neustart, andere Maske und neue Engine leeren es.
- **Die Pipe.** Antworten tragen Zustands- und Messwerte (Zähler, Blattnamen von Dateien und
  beobachteten Ordnern, den Namen der Pipe) — die Sperrliste, nicht eine Aufzählung von drei
  Dingen, hält sie.
- **`--test-session-limits`.** Die Zeile meldet das Token dieses Testlaufs, nichts weiter — keine
  Vorhersage über einen gewöhnlichen Start.
- **Ziffern im Lernpaket.** Der Validator verweigert ab vier Ziffern am Stück; das Testmuster
  trägt fünf.

---

## 6. Hand-Tests, offen

Die Abnahmezeilen N1, N2, N3 und N5 sind am Quelltext und im Selbsttest belegt, nicht an einem
Schreibtisch; N1b ist der Zusatz zu N1 an einem Rechner ohne UAC-Abfrage. Jeder Lauf braucht
einen Windows-Rechner mit frisch gebauter `PrivateShot.exe`.

| Zeile | Schritte | Erwartet |
|---|---|---|
| N1 | `PrivateShot.exe` „als Administrator" starten | Meldung, das Programm endet, Exit-Code 3; kein Fenster |
| N1b | Dasselbe auf einem Rechner mit abgeschalteter UAC oder als eingebauter Administrator | dieselbe Meldung — *nicht ausprobiert*, aus dem Token abgeleitet |
| N2 | Aufnahme starten, während des Overlays `Win+L`, entsperren | Overlay weg, nichts im Editor; dass die Bildpuffer Nullen sind, lässt sich von außen nicht sehen — der Selbsttest misst es an der Fensterprozedur |
| N3 | Aufnahme starten, Monitor ab- oder anstecken (oder DPI ändern) | Aufnahme beendet; im Editor bleibt eine Bildzeile sichtbar |
| N5 | PrivateShot offen, ein zweites Mal starten | Meldung der zweiten Instanz, sie endet, die erste läuft weiter (Exit-Code 4) |
| N11 | Portables ZIP auf einen Stick mit Schreibschutzschalter, dort lernen, Schalter auf „sperren", neu starten | *Noch nicht gebaut, deshalb noch nicht gefahren.* Erwünscht ist: Das Gelernte kommt zurück. Am Code steht heute: Es kommt nicht zurück — das Programm liest das alte Profil neben der EXE (§4.4, F2; Grenze 10) |

Was dabei auch offen bleibt: Das Trennen einer Konsolensitzung ohne Sperrung (Schneller
Benutzerwechsel) beendet die Aufnahme nicht — das Programm hört auf Sperren, Abmelden,
RDP-Trennung und Standby. Es steht als Grenze auf der Wand.

---

## 7. Grenzen dieser Welle, ehrlich

1. **Ein-Thread-Annahme der Wächter-Schnittstelle.** Das Gedächtnis der Live-Beobachtung nimmt
   keine Sperre; das trägt, solange der Live-Worker der einzige Thread ist, der es anfasst. Die
   übrige Schnittstelle des Wächters wird aus einem Thread gerufen — so nimmt sie der Code.
2. **Ein Lernschritt leert das Gedächtnis nicht.** Wer nach dem Lesen einer Datei ein Paket
   importiert oder `F5` lernt, bekommt die Datei erst mit ihrer nächsten Änderung oder dem
   nächsten Ordnerscan nach den neuen Regeln bewertet.
   *(Befund 2026-12-30, Abnahme der Welle: geschlossen — und weiter gefasst, als die Zeile es
   nannte. Von allen Wegen, die das Urteil ändern, leerte nur die Schaltfläche „Jetzt lernen" das
   Gedächtnis; Lernen beim Speichern, Ersetzen, Schnellspeichern, das automatische Lernen nach einer
   Aufnahme, der Paket-Import und das Zurücksetzen taten es nicht. Die Engine zählt jetzt jede
   Änderung — Lernschritt, Paket, Zurücksetzen — in einer Zahl ohne Sperre, und der Wächter liest
   wieder, sobald sie weiter ist; Selbsttest `--test-file-guard`, Teil (e).)*
   *(Zweite Lesart, 2026-12-30: Auch die IP-Schicht, der Start der Engine und ein vergessenes
   Verwerfen zählen jetzt als neues Urteil — fünf Stellen bewegen die Zahl,
   `tests/test_knowledge_pack_reject.py`. Offen bleibt, dass die Zahl das Gedächtnis ganz leert,
   auch wenn ein Urteil nur die IP-Schicht betrifft: eine Datei kann dann einmal erneut gelesen
   werden.)*
3. **Die Namensregel ist eine Obermenge dessen, was der Wächter schreibt** (` (0)`, führende
   Nullen, jedes `_<Ziffern>`): Der Schreiber setzt hinter den Unterstrich eine Tickenzahl ohne
   feste Länge; eine engere Regel wäre am Ende zu weit.
4. **Ein gültiges Lernpaket, dessen Speichern scheitert, ist im Speicher übernommen**, während der
   Dialog eine Ablehnung meldet. Die Meldung nennt den Grund; die Lerndatei bleibt, wie sie war.
   *(Befund 2026-12-30, Abnahme der Welle: geschlossen. Der Import nimmt in diesem Fall alles
   zurück, was er verschoben hat, und meldet „nichts geändert"; der Zusatz „(Zero-PII-Gate)" ist aus
   der Meldung weg, weil nicht jeder Grund ein Grund der Schicht B ist. Selbsttest
   `--test-knowledge-pack`, achtes Paket. Das Speichern der Lerndatei selbst geht seither über eine
   Datei daneben, die in einem Schritt an die Stelle der alten tritt. Offen bleibt das Gleiche für
   den Lernschritt: Er hält das Gelernte im Arbeitsspeicher, und sein Banner sagt es nicht.)*
   *(Zweite Lesart, 2026-12-30: das Banner, der Dialog und die Zeile des Zurücksetzens sagen es
   jetzt — zwei Zeilen im Katalog der Oberfläche. Still bleibt es bei „Ersetzen", „Speichern unter"
   und „Schnellspeichern": Diese Wege lernen ohne Banner.)*
5. **Die Engine-Übersetzungseinheit ist auf diesem Rechner nicht übersetzbar** (Windows-Header);
   ihre Änderungen sind nur gelesen, ihr Beleg ist allein der Windows-Lauf.
6. **Vier Warnungen der zwei Cross-Compilate sind Altlasten** — `cy` in `win32_cli_devtools.h`,
   das Lambda-Capture `W` in `win32_proofs.h`, `CountIsolatedFirstNames` in
   `win32_editor_layout.h`, `hwnd` in `installer_main.cpp` —, bezeichnet mit `-Wall`, nicht mit
   den Schaltern des Baus. Alle vier Zeilen stammen von vor der Welle (`git blame`: `99321b0`,
   `64e44c9`). Sie wurden nicht angefasst: kein Verhaltensbezug zu dieser Welle.
7. **Das Beweisbild des Overlays**, angesehen im Lauf auf `6c13551`
   (1648 × 1904 px): In Panel 1 und 3 steht die Maßangabe innerhalb des Rahmens, wie `d11ebc3`
   es will. Ein Makel bleibt: Im dritten Panel liegt die Pille auf der Titelzeile des
   anvisierten Fensters und verdeckt den Titel zur Hälfte.
8. **Das öffentliche Wiki steht auf dem Stand von `main`, nicht auf diesem Zweig.**
   `docs/wiki/` ist seine Quelle; sein letzter Stand ist `bb71981` vom 2026-12-15. Am 2026-12-29
   gemessen: Neun der zehn gemeinsamen Seiten stimmen mit `origin/main` überein, bis auf die
   Linkform (`](Seite.md)` hier, `](Seite)` dort); dieser Zweig ändert fünf von ihnen (82 Zeilen
   hinzu, 25 weg). Sie folgen mit der Zusammenführung — das Wiki zu schreiben wäre ein Push in ein
   zweites Remote und läge damit außerhalb des Auftrags. Zwei Stellen darin sind älter als diese
   Welle und falsch: Die Code-Karte des Wikis nennt die Schalter `--test-scroll-stitch` und
   `--test-segment-reread`; die gibt es im Quelltext nicht (null Treffer in `src/native`, auf
   `main` und hier), und `main` und dieser Zweig sagen es richtig. Drei Rücklinks der Form
   `blob/main/*.md` stehen noch in zwei Wiki-Seiten; dieser Zweig hat sie nicht mehr.
9. **Zwei der 18 Mutationen an N9 zählen auf den lokalen Bau der Namensregel**, und der setzt auf
   Windows aus. Dort misst der Selbsttest der gebauten Datei die Regel am echten Beobachter — als
   Messung, nicht als Mutation.
10. **Ein portables Profil, dessen Medium nach dem Start schließt, verliert das Gelernte der Sitzung
    für den nächsten Start** (F2, 2026-12-30). Liegt ein Profil neben der EXE, wird es gelesen; ein
    Speichern, das dort scheitert, fällt auf `%APPDATA%` zurück und meldet Erfolg. Gelesen wird beim
    nächsten Start wieder das alte. Die Regel „liegt ein Profil dort, wird es gelesen" hat die Lücke —
    sie kam aus der zweiten Lesart dieser Abnahme und hatte eine größere Lücke geschlossen (jeder Start
    ein frisches Profil auf einem nur lesbaren Medium). Nicht geschlossen, weil die Wahl — das neuere
    Profil gewinnt, oder ein Verweis auf den Rückfall — ändert, welches Profil gelesen wird, und an
    einem echten nur lesbaren Medium zu messen ist. N11, §6.
11. **Fünf Beweisbilder des hohen Streifens zeigen nur Grau** — `editor_strip_open`,
    `editor_zoom_anchor`, `editor_pan_top`, `editor_pan_bottom`, `editor_d6_scale100`: Der Streifen ist
    ein Messstreifen (Grau 30 an den ersten hundert Zeilen, 220 an den letzten, 127 dazwischen), und die
    Selbsttests lesen aus Pixeln, welches Ende sichtbar ist. Die Bilder belegen fürs Auge nicht, welchen
    Ausschnitt sie meinen. Die Assertionen hängen an den Grauwerten; eine Szene mit Stufen bräuchte
    jede Zahl neu.
12. **Die Regel der Pipe verweigert auch eine Adresse des Netzes mit zwei Schrägstrichen im eigenen
    Pfad** (`https://host/a//b`). Die Antwort kommt nicht heraus — die sichere Richtung; ein Diagnosewert
    geht in diesem Fall verloren.
13. **Das Gegen-Audit der Stufe 4 hatte engere Grenzen als seine Aufgabe.** Der kalibrierte Leser misst
    Ja/Nein auf gestellte Fragen — dreizehn, nicht eine freie Lesung. Die freie Gegenlesung erschöpfte
    auf dem Diff, ein dritter Durchgang lieferte nichts. **Offen:** Eine freie, ungestellte Gegenlesung
    des Diffs dieser Welle gibt es damit nicht; wer sie will, stellt sie neu an.
14. **`win32_knowledge_pack_reject.h` steht bei 302 Zeilen** — über der Marke von 300, Signal zum
    Teilen beim nächsten Anlass. Die zwei Altlasten über 500 (`dialogs_ui.cpp`, 1076;
    `scripts/harmonize_seed_knowledge.py`, 864) wurden nicht geteilt: kein Verhaltungsbezug, und die
    Abnahme sollte den Baum stabil lassen.
15. **Die Warnung steht an den Wegen der Schale, die den Lernschritt aufrufen — nicht an jedem.**
    Der Lernschritt meldet sie, die fünf Wege des Speicherns und Öffnens tragen sie in ihrem
    Banner, seit der Nacharbeit auch die fünf Wege, die danach ein anderes Bild zeigen (§4.6). Ein
    Lernschritt, den ein Weg auslöst, der kein Banner hat — der Hintergrundtest, das Speichern einer
    Datei durch den Wächter —, meldet weiterhin nichts. Es gibt dort keine Fläche, auf der er es sagen
    könnte; das ist eine Frage der Sichtbarkeit, nicht der Wahrheit.
16. **Die Zahlen stehen nur dort, wo sie stimmen.** Der Lernknopf nennt die Zahl der Hashes und der
    Code-Regex; die fünf Wege nennen den Grund und keine Zahl. Wer die Zahl braucht, muss den
    Lernknopf nehmen — der Weg, der die Warnung zeigt, ist nicht der, der zählt.
17. **Das Tor der CI liest das Log des Baus, nicht den Compiler.** Es findet `warning C` und
    `warning LNK` in dem, was der Bau in seine Datei schrieb. Eine Warnung, die der Bau nicht in
    seine Datei schreibt, sieht das Tor nicht. Für die heute gebauten Wege (MSVC `/W3`) ist das die
    ganze Ausgabe des Compilers; eine spätere Umstellung auf einen anderen Schalter (etwa `/Wall`)
    müsste das Tor anpassen. Dasselbe galt für den Bench-Bau: Sein Link-Schritt druckte nur bei
    einem Fehler, eine Linker-Warnung auf einem gebauten `bench_eval.exe` lag vor dem Tor und
    erreichte es nicht. Der Schritt geht jetzt durch `build_step` (§4.6).
18. **Der Tiefenscan mit eigenem Modell leerte das Banner des Lernschritts — geschlossen (§4.7).**
    `ApplyDeepScanReport` (`win32_lfm_deepscan.h`) kommt asynchron und endete mit einem geleerten
    Banner: Trifft er ein, während die Warnung eines Lernschritts steht, war sie weg; die Meldung
    eines verworfenen Laufs schrieb über das Banner des Bilds, das danach kam. Er ruft den
    Lernschritt nicht auf und lag damit vor dem Wächter. Seit der Stufe 4 der Welle-2-Abnahme
    (2026-12-30) schreibt der Tiefenscan kein Banner mehr, und ein eigener Wächter hält das
    (`tests/test_deepscan_banner.py`). Was bleibt: Der Lauf an der Schale mit einem
    Schreiberfehler am Profil ist nicht gefahren — gemessen sind der Quelltext und die gebaute
    Endbehandlung.
19. **Das Hygiene-Tor liest die Namen der Werkzeuge nur im Arbeitsbaum.** Die veröffentlichte
    Vorgeschichte trägt sie weiter; was dort steht, lässt sich nur mit einer Umordnung der
    Geschichte nehmen, und die ist nicht das Geschäft des Tors.

---

## 8. Reflexion (vier Linsen)

**Experten-Linse.** Ein Erfahrener hätte mit dem Starttor und dem Ende der Aufnahme begonnen —
genau dort standen die beiden Lücken, die ein Käufer zuerst fragt —, und hätte den Wächter und
das Lernpaket mit ihren Selbsttests vor die Doku gesetzt. So geschah es. Kritisch bleibt, dass
der Bau lange grün war, ohne sauber zu sein: Fünf Warnungen standen in einem Protokoll, das
niemand las. Eine CI, die „0 Warnungen" verlangt, wäre eine Zeile wert.

**Blind-Spot-Scan.**

| Kategorie | Befund |
|---|---|
| Fehlerpfade | Ein Paket ohne schließende Klammer lief in ein Einfügen am Ende; ein Schritt, der nicht speichert, ging als Erfolg durch. Beides fällt jetzt durch |
| Nebenläufigkeit | Das Gedächtnis des Wächters ohne Sperre: getragen von der Annahme eines Threads. Das Reset-Flag ist atomar, gesetzt wo Maske und Engine wechseln, gelesen vom Worker |
| Zeit | Feste Wartezeiten ließen eine langsame Maschine die Regel und eine schnelle das Gedächtnis verfehlen. Jetzt gemessen |
| Testqualität | Zwei Selbsttests bewiesen weniger, als ihre grüne Zeile sagte: 12 von 28 Feldern, ein Schlüssel, der noch in der Datei stand. Die Gegenlesung fand es, die Mutationen belegen es |
| Betrieb | Exit-Codes 3 und 4, die Sperrliste der Pipe, „je Sitzung" statt „je Benutzer" — alles stand im Code und nirgends im Text |
| Öffentliches Wiki | Es zeigt den Stand von `main`. Zwei Zeilen seiner Code-Karte nennen Selbsttest-Schalter, die es nicht gibt; beides folgt mit der Zusammenführung (Grenze 8) |

**3D-Blick.** Nah: Die Teile der Schale bleiben unter ihrer Grenze, neuer Code ging in
Teil-Dateien, die Engine wuchs um 177 Zeilen bei 5524. Mittel: Die Blöcke N1–N9 sind die erste
Schutzfunktion dieser Welle, und für jede ihrer Abnahmezeilen steht ein Selbsttest oder eine
offen markierte Hand-Test-Marke. Der Katalog macht den Sprachschalter (A7c) möglich, ohne dass
der nächste Block Texte sucht. Fern: Der Weg zum Release v3.2.0 ist über die offenen Blöcke H, J,
K und M gepflastert; das winget-Paket (A2) bleibt das Go des Eigentümers.

**Advocatus Diaboli.** „Die Welle hat jeden Block ihres Auftrags gebaut und keine ihrer
Hand-Tests gefahren."
Richtig, und es steht so in §6. „Ein Käufer liest ‚nullt die Puffer' und meint den Editor." War
so, steht jetzt anders. „Die Namensregel ist weiter als ihr Schreiber." Bewusst: Eine engere
Regel würde Tickenzahlen falsch lesen. „Wer ein Lernpaket importiert, bekommt die bereits
gelesenen Dateien nicht neu bewertet." Richtig — Grenze 2, der nächste Ordnerscan hilft.

---

## 9. Was die nächste Welle aufnimmt

1. Die Hand-Tests N1, N1b, N2, N3, N5 an einem Schreibtisch (§6), mit Bild in die Abnahme.
2. Das Reset-Flag auch beim Lernschritt setzen — Grenze 2. *(Erledigt mit der Abnahme der Welle,
   anders gelöst: Die Engine zählt ihre Änderungen, das Flag bleibt für Maske und Engine.)*
3. Die CI an „0 Warnungen" scheitern lassen (das Baulog des Laufs nach `warning C` durchsuchen),
   wenn der Eigentümer die vier Altlasten mit abräumt.
4. Der Schreibtisch-Spike S (fünf Messwerte, jeder mit Windows-Version), dann die Blöcke H, J,
   K und M in der Reihenfolge des Blueprint; A2 (Release, winget) auf Go. A2 verlangt A1 auf
   `main`; `a1909aa` liegt noch auf diesem Zweig.
5. Nach der Zusammenführung das öffentliche Wiki aus `docs/wiki/` abgleichen (Grenze 8).
6. Die Regel für N11 entscheiden — das neuere Profil gewinnt, oder ein Verweis auf den Rückfall
   (Grenze 10) —, bauen und an einem nur lesbaren Medium messen.
7. Den mittleren Teil des Messstreifens mit Stufen versehen, damit die fünf Beweisbilder der Pan- und
   Zoom-Selbsttests zeigen, welchen Ausschnitt sie meinen (Grenze 11); jede Zahl neu ableiten.
8. `win32_knowledge_pack_reject.h` teilen, ehe weiterer Code hinzukommt (Grenze 14).
9. Die Warnung an die Wege bringen, die kein Banner haben (Grenze 15) — oder entscheiden, dass
   sie keine brauchen: der Hintergrundtest und der Wächter melden einen Lernschritt, der im RAM
   blieb, heute stumm. Am Stand `9e2aca9` nachgelesen (Stufe 4): Beides sind Selbsttests — der
   Hintergrundtest und der N9-Lernfall des Wächter-Selbsttests —, kein Weg eines Benutzers.
10. Das Banner des Lernschritts gegen den asynchronen Tiefenscan halten (Grenze 18) — gebaut
    (§4.7): Der Tiefenscan schreibt kein Banner mehr; ein verworfener Lauf, den der Benutzer
    gestartet hat, meldet sich als Hinweis. Offen bleibt der Lauf an der Schale mit einem
    Schreiberfehler am Profil.
11. Entscheiden, ob die veröffentlichte Vorgeschichte vor einem Release bereinigt wird (Grenze 19);
    das Tor selbst bleibt beim Arbeitsbaum.
