# Wave 6 Handover - privateshot-studio

Eine Welle, drei Jobs, zwei Seiten derselben Erkennung:

| Job | Rolle | Branch |
|---|---|---|
| `job-mxcwfyug-53afe7` | Roadmap-Feature, Python-Referenz | `fleet/job-mxcwfyug-53afe7` |
| `job-mxcx708l-1e5824` | Abnahme, ausgelieferte Engine (`docs/wave-6-abnahme-privateshot-studio.md`) | `fleet/job-mxcx708l-1e5824` |
| `job-mxd1hn26-dcbd28` | PR-Readiness, ausgelieferte Engine (Knoten mit MSVC), Basis `6642ca8` | `fleet/job-mxd1hn26-dcbd28` |

Die Abschnitte bis "Gemessen in Job 1" sind der Stand von Job 1; nur die zwei
Ueberschriften nennen jetzt die Seite. Danach kommt, was die Abnahme und der
PR-Readiness-Job daraus gemacht haben, dann der Stand der offenen Punkte und die
Restluecken fuer Wave 7.

## Ausgangslage: zwei der drei Auftraege waren bereits erledigt

Der Wave-6-Auftrag nannte drei Punkte. Zwei davon waren bei Start **nicht mehr
offen** — das war vor der Umsetzung zu messen, nicht aus dem Roadmap-Text zu
uebernehmen:

1. **„ONNX-Front-End-Erkennung (S17 Kartennummer-Verklebung)“** — der
   Roadmap-Absatz war **veraltet**. Commit `08ca925` (im Merge `b3b19eb`) hatte
   die Klebe-Regel in `src/pipeline/span_rules.py` bereits eingefuehrt. Am
   echten Detektor gemessen (`S17`, ONNX-Frontend):
   `REDACT CREDIT_CARD 'Guthabenkar1e55554444 3333 1111'` — die ganze Nummer
   inklusive der angeklebten Gruppen. **Die Regel hatte aber drei Loecher**,
   die erst in dieser Welle gefunden und geschlossen wurden (siehe unten).
2. **`v3.1.0` Release-Tag** — bleibt ein Owner-Schritt nach Tangos Go
   (`docs/RELEASE-CHECKLIST.md`). Nicht angefasst.

## Ergebnis 1 (Python-Referenz): die angeklebte Kartennummer bleibt nicht mehr halb lesbar

Die Klebe-Regel verlangte **genau** 16 Ziffern **und** eine gueltige
Luhn-Pruefziffer. Gemessen am echten Detektor blieben damit drei Loecher:

| Fall | Vorher (gemessen) | Nachher (gemessen) |
|---|---|---|
| 4x4-Block angeklebt, **Pruefziffer kaputt** | nur `PHONE_NUMBER '3333 1112'` — **die ersten 8 Ziffern lesbar** | `CREDIT_CARD` ueber die ganze Karte |
| **15-stellige** Karte angeklebt | **keine Region** — ganze Nummer lesbar | `CREDIT_CARD` ueber die ganze Karte |
| **Bindestrich** zwischen zwei Gruppen | keine Region | `CREDIT_CARD` ueber die ganze Karte |

**Die Ursache ist eine innere Inkonsistenz:** der **saubere** 4x4-Pfad derselben
Referenz (`RE_CC_FULL` → Strukturmerkmal 12) schwaerzt einen 16-stelligen
Viererblock **ohne** Pruefziffer — gemessen. Nur der **angeklebte** Pfad
verlangte sie. Ein OCR, der eine Ziffer entstellt, liess damit ausgerechnet die
angeklebte Haelfte lesbar.

**Die Regel entscheidet jetzt wie die ausgelieferte Engine**
(`src/native/privateshot_inference.cpp:5249-5261`): sechzehn Ziffern in
Vierergruppen sind eine Karte **der Form nach**; ein Lauf, der nicht 4x4 ist,
braucht die Pruefziffer und darf keine EAN-13-Artikelnummer sein. Die Form ist
der Beweis, die Pruefziffer bestaetigt ihn nur.

- `src/pipeline/pii_patterns.py`: `ean13_ok` (Spiegel von `Ean13Ok`),
  `klebte_ziffern` toleriert Bindestriche im Ziffernlauf,
  `ziffern_gruppen` liefert die Gruppengroessen.
- `src/pipeline/span_rules.py`: `_ist_kartenblock` (der Vertrag),
  Bindestrich-Tokens gehoeren zur Spanne, ein abschliessender Bindestrich wird
  abgeschnitten.
- `tests/test_card_glue_recovery.py`: 12 Tests.

**Bewusst umgekehrter Test.** `test_prose_number_without_luhn_is_untouched`
schrieb fest, dass ein angeklebter 4x4-Block mit kaputter Pruefziffer lesbar
bleiben muss. Diese Praemisse ist am sauberen Pfad derselben Referenz messbar
falsch. Der Test wurde durch zwei ersetzt: der 4x4-Block mit kaputter
Pruefziffer **ist** eine Karte, und ein **nicht**-4x4-Lauf ohne Pruefziffer
bleibt unangetastet. Die Prosa-Schutzfunktion bleibt dort erhalten, wo die Form
nichts beweist.

**Bewusst nicht geaendert:** der saubere Pfad bleibt bei `REDACT`, waehrend die
native Engine dort `REVIEW` gibt. Die Referenz ist an dieser Stelle **strenger**
als das Produkt — eine Herabstufung waere eine Sicherheitsregression, keine
Paritaet.

## Ergebnis 2 (Python-Referenz): die Schwester-Benchmarks teilen die eine Vergleichsform

Nach Wave 5 nutzten drei Korpus-Gates `text_compare.vergleichsnorm`, die beiden
Schwester-Benchmarks trugen je eine **eigene, ungefaltete** Kopie:

- `benchmarks/second_ocr.py` → `normalize`
- `benchmarks/presentation_30_torture_suite.py` → zwei Inlines in
  `check_post_redaction_ocr_leaks`

Genau die Drift, die in Wave 5 den Diakritika-Fehler ausgeloest hatte. `P15`
traegt `Yılmaz, Ayşe`; ein Frontend, das `Yılmaz` als `Yilmaz` liest, konnte dort
nie als Leck gemeldet werden. Beide benutzen jetzt die eine Norm;
`tests/test_gate_diakritika.py` prueft das mit (12 Tests in der Datei).

## Gemessen in Job 1 (nicht behauptet)

| Pruefung | Ergebnis |
|---|---|
| `tests/test_card_glue_recovery.py` | **12 passed** |
| `tests/test_gate_diakritika.py` | **12 passed** |
| pytest (volle Suite) | **448 passed / 2 skipped / 5 failed / 1 error** |
| dieselben 5 Failures + 1 Error auf **sauberem HEAD** (Stash-Vergleich) | **identisch** — alle vorbestehend |
| ruff (ganzes Repo) | sauber |
| `check_public_hygiene.py` | FAIL, **nur** `git-log` — 2 vorbestehende `COMMIT_EMAIL`-Befunde in `bd60f5a1095a`; Working Tree ohne Befund |
| `leak_check_suite.py` vorher / nachher | **kein Unterschied**: `1/31` Kontrollen, Exit 0 |

**Die 5 vorbestehenden Failures** sind 4 native Tests (die lokale
`build/PrivateShot.exe` ist vom 3.12. und traegt die Wave-5/6-Commits nicht) plus
`test_repository_history_is_clean`. Sie fallen auf sauberem HEAD genauso aus und
sind nicht Teil dieser Welle.

**mypy konnte nicht laufen** — auf diesem Knoten nicht installiert.

Das war der Stand auf dem Knoten von Job 1. Auf dem Branch des
PR-Readiness-Jobs sind die fuenf Failures und der Error weg: die vier native
Tests laufen gegen die dort gebaute `build/PrivateShot.exe`, und das
Hygiene-Gate ist ueber die ganze History sauber (Tabelle unten). `mypy` laeuft
dort.

## Die Abnahme: das Leck in der ausgelieferten Engine, gemessen und geschlossen

Job 1 hatte Punkt 2 unten "aus dem Code gelesen, nie gemessen". Die Abnahme
(`job-mxcx708l-1e5824`) hat es auf einem Knoten mit MSVC 14.52.37025 nachgemessen
und geschlossen (`src/native/card_glue.{h,cpp}`, Selbsttest 24): die Szene
`Kartennummer:5555 4444 3333 1111` hatte **0 Regionen** und **142 Spalten lesbare
Tinte** in der geschriebenen Datei, nach der Regel **1 Region** und **0 Spalten**.
Der Vorher-Zustand entstand durch Rueckbau des Commits und Neubau. Details,
Kontrollszenen und die Showcase-Befunde stehen in
`docs/wave-6-abnahme-privateshot-studio.md`.

## PR-Readiness auf dem MSVC-Knoten (`job-mxd1hn26-dcbd28`)

Fuenf Code-Commits und ein Doku-Commit auf `6642ca8`. Die Code-Commits sind am
echten Erkenner (`Windows.Media.Ocr`) und an der echten Engine gemessen:
`bench_eval.exe` fuer den Token-Pfad, `build/PrivateShot.exe` fuer die Gates.
Kein Tag, kein Merge, kein Deploy.

### Die Klebe-Regel gilt fuer jede Beschriftung, nicht nur fuer Karten (`bdabae2`, `b41029f`)

Die Abnahme behandelte die angeklebte **Karte**. Gemessen war aber mehr: klebt
**irgendeine** Beschriftung ohne Leerzeichen an ihrem Wert, kommt beides als
**ein** Wort zurueck (`Telefon:0176 12345678`, `IBAN:DE89 3704 ...`,
`Geburtsdatum:14.03.1968`; in kleinen Schriftarten `Tel.0176` oder ganz ohne
Trenner), und **jede Regel startete beim Wertwort** — keine Region fuer Telefon,
IBAN, Geburtsdatum, Mail, Steuer-ID, Strasse, Name, API-Schluessel.

- `src/native/label_glue.{h,cpp}` (Selbsttest 25) schneidet das Wort an seiner
  Beschriftung (`:`, `=`, ein Punkt hinter einer bekannten Beschriftung, gar kein
  Trenner) und fasst die Regionen wieder zum **ganzen gedruckten Wort**
  zusammen: das Bild hat keine Naht zwischen Label und Wert.
- Nichts angefasst bekommt, was eigene Trennstriche traegt
  (`https://example.com/path?q=1`, `2001:db8::1`, `Uhrzeit:12:30`) und was die
  gespeicherte Regex des Benutzers als Code nennt.
- **Regression der neuen Regel, vom Test gefangen und behoben:** der
  Wortreiniger trimmt `:` am Rand, `::ffff:203.0.113.9` las sich damit als Label
  mit Wert — mit IP-Ebene an meldete die Engine dasselbe Literal doppelt (IPv6
  und IPv4, identische Boxen). `tests/test_native_ip_address.py` fand es
  (`b41029f`, Selbsttest 45-47).
- Nachweis: `tests/test_native_label_split.py` (30 geklebt/getrennt-Paare,
  Geometrie des ganzen Worts, 19 Zeilen ohne Label, die gespeicherte Regex, der
  echte Erkenner in zwei Schriftgroessen).
- Differenz gegen `6642ca8` ueber **97 echte OCR-Tokenstroeme**, IP-Ebene aus
  und an: **keine Region entfernt, keine hinzugekommen.** Im Lauf ueber das
  Woerterbuch (1103 Zeilen) unterscheiden sich 12 Zeilen bei IP-Ebene aus und 14
  bei an — alle nur um zusaetzliche Regionen (`Telefon0176`, `Fax123`,
  `Handy123`, `Geb14.03.1968`, `Tel.0176,` ...); keine Region der Basis fehlt.

### Ein ausgedruckter Geheimwert hinter seiner Beschriftung bleibt nicht mehr lesbar (`a95b355`)

`Passwort: geheim123`, `API-Key: xK9#mQ2`, `Token: 1234` — der Wert hat keine
eigene Struktur, also beanspruchte ihn keine Regel. Gemessen auf `6642ca8`: von
**78** Paarungen (dreizehn Geheimnis-Beschriftungen mal sechs Werte) hatten
**20** eine Region mit getrenntem Label, **13** mit verklebtem; ein Anmeldename
hinter `Benutzername:`: 16 von 36 bzw. 14 von 36. **Das Wort stand lesbar im
geschwaerzten Screenshot.**

`src/native/label_value.{h,cpp}` (Selbsttest 26) liest das Wort **hinter** der
Beschriftung: `REDACT` als `API_KEY_SECRET` fuer ein Geheimnis, `REVIEW` als
`AMBIGUOUS_NAME` fuer einen Anmeldenamen.

| Messung am Token-Pfad (Produkt-Ebenen, IP-Ebene an) | Auf `6642ca8` | Mit der Regel |
|---|---|---|
| Geheimwert, Label getrennt | 20 / 78 | **78 / 78** |
| Geheimwert, Label verklebt | 13 / 78 | **78 / 78** |
| Anmeldename hinter seinem Label | 16 / 36, 14 / 36 | **31 / 36** |
| Interface-Text hinter einer Beschriftung (`Passwort: 6-stellig`, `Password: at least 8 characters`) | keine Region | **0 von 34 mit Region** — die erste Fassung der Regel hatte 4 |

Die fuenf Anmeldenamen ohne Region sind `E-Mail:` mit einem Wert ohne
Adressstruktur — kein Anmeldename, und eine offene Kante (unten).

- Festgeschrieben in `tests/test_native_label_value.py` (7 Tests): ein Wert mit
  eigener Struktur behaelt seinen Typ (`Passwort: 01761234567` →
  `PHONE_NUMBER`); ein Wert aus zwei Woertern wird ganz genommen (`Passwort:
  Sommer 2024`), weil die Woerter nach dem ersten Geheimnis-Substanz brauchen
  (eine Ziffer, beide Faelle, ein Symbol) — `Passwort: abc123 gilt nicht`
  schwaerzt nur `abc123`.
- **Bewusste Vertragsaenderung:** der Wert von `Authorization: Bearer abc` hat
  jetzt eine Region. Der Klebe-Test hatte fuer diese Zeile "keine Region"
  festgeschrieben — die Traegheit der Klebe-Regel. Die Wert-Regel nimmt den Wert
  absichtlich; ihr eigener Test legt Label und Schema-Wort als den lesbaren Teil
  fest.
- **Was die Differenz nicht beweist:** die 97 echten OCR-Stroeme enthalten
  **keine** Geheimnis-Beschriftung mit Wert (zwei Zeilen mit `Benutzer:`). Dort
  belegt sie nur die Regressionsfreiheit. Die Trefferquote ist synthetisch und
  am echten Erkenner gemessen (PIL-Test in zwei Schriftgroessen).

### Die Torture-Suite ist ein Paket (`494e517`) — Punkt 5 von Job 1

`benchmarks/presentation_30_torture_suite.py` hatte **799** Zeilen (harte Grenze
der Dateigroessen-Regel: 500). Das Paket `benchmarks/torture/` traegt sie jetzt:
`scene`, `scenes_01_08` bis `scenes_25_30`, `catalogue`, `evaluate`. Der Eingang
bleibt, wo Gates und Doku ihn nennen, und exportiert dieselben drei Namen.
**Eingang 118 Zeilen, groesstes Modul 209.**

Verhaltensneutral, gemessen: ein Lauf vor und nach dem Split gibt eine
identische Standardausgabe und **123 identische Ausgabedateien** — **93/93
Namenszeilen, 0 Fehlalarme, 0 Lecks**.

### Die Doku nennt ihre Bilder richtig und zaehlt die Commits auf

`docs/wave-6-card-glue-proof/README.md` listete vier PNGs, als laegen sie im
Repository. Das tun sie nicht: `*.png` ist ignoriert, und das Hygiene-Gate
erlaubt Binaries nur unter `docs/screenshots/`. Die Seite nennt jetzt die
Messung und die Tests als den Beweis. `CHANGELOG.md` traegt die fuenf Commits
unter `[Unreleased]`, mit den gemessenen Zahlen.

### Ein unbekannter Job-Modus des Mess-Treibers wird abgewiesen (`dcc0902`)

`bench_eval.exe` kennt die Ebenenmaske nur hinter `tok` (`tok@63`). Ein als
`img@63` geschriebener Job fiel durch die Modus-Abfrage an den Token-Leser: mit
einem echten Bild dahinter endete der Prozess mit `0xC0000409`, mit einer
fehlenden Datei schrieb er **ein leeres Ergebnis, das wie ein sauberer Lauf
aussah**. Beides in diesem Arbeitsgang passiert und gemessen. Der Treiber meldet
jetzt den Modus und ueberspringt die Zeile; `tests/test_bench_jobs.py` haelt
beides fest.

### Die Gate-Szenen gegen die Basis: kein Unterschied

Die sechs Szenen der ClearType- und Leak-Gates (`S16`-`S20`, `C6`), Basis
`6642ca8` gegen diesen Stand: ueber den Token-Pfad in beiden Ebenen (63, 127)
und ueber den Bild-Pfad — gleiche Tokens, gleiche Regionen, **keine dazu, keine
weg.** Mit den 97 gespeicherten OCR-Stroemen und dem Woerterbuch aus den beiden
Abschnitten oben gilt: auf echten Szenen zieht dieser Branch keine Region
zurueck.

## Gemessen am Ende (nicht behauptet)

Stand `dcc0902` plus diese Doku, auf dem MSVC-Knoten. Jede Zeile ist ein Lauf
dieses Arbeitsgangs. Die neun Schritte des Verifikationslaufs enden mit Exit 0;
`release_readiness.py` endet mit Exit 1 (NO-GO, ein Grund). Die gebaute
`build/PrivateShot.exe` ist vom Stand `a95b355`; seither hat kein App-Quelltext
mehr geaendert (nur `benchmarks/bench_eval.cpp`).

| Pruefung | Ergebnis |
|---|---|
| pytest (volle Suite) | **475 passed / 2 skipped** |
| ruff (ganzes Repo) | **All checks passed** |
| mypy | **Success: no issues found in 30 source files** |
| `check_public_hygiene.py` | **PASS**, 0 Befunde (Working Tree + volle History) |
| ClearType-Gate (ausgelieferte Engine) | **S16-S20 PASS**, `C6` PASS mit 0 Regionen, kein Fehlalarm |
| `app_capture_leak_suite.py`, Detektor-Achse (Python) | `S16` PASS, `C6` PASS, `S17`-`S20` **UNVOLLSTAENDIG** — 0 Lecks, 0 Fehlalarme |
| `app_capture_leak_suite.py`, Schreibachse | 5x `PARTIAL`, 0 von 5 Szenen voll abgedeckt (`OHNE GATE-ANSPRUCH`); 0 lesbare Reste nach dem Burn |
| `leak_check_suite.py` (ausgelieferte Engine) | **PASS**, **1/31** brauchbare Zweit-OCR-Kontrolle, 30 `void` |
| `presentation_30_torture_suite.py` | **93/93 (100,0 %)**, 0 Fehlalarme, 0 Lecks |
| `check_showcase_freshness.py --render-only` | **PASS** (4/4 in der dokumentierten Groesse) |
| `check_showcase_freshness.py` (Byte-Vergleich) | **4x DRIFT** — Build-Version des Knotens, Befund der Abnahme |
| `release_readiness.py` | **NO-GO** auf diesem Knoten, ein Grund: der Showcase-Byte-Vergleich; neun weitere Checks PASS, 1 WARN (der einzige veroeffentlichte Tag `v3.0.0` traegt noch das alte Verhalten) |
| Offline-PE der gebauten `PrivateShot.exe` | **14 importierte DLLs, 0 Netzwerk-DLLs**; native Selbsttests 8/8 |
| Gate-Szenen gegen `6642ca8` | 6 Szenen, Token- und Bild-Pfad: **keine Region dazu, keine weg** |

Die Detektor-Achse ist reines Python (`Stage1LayoutOCREngine`, GLiNER,
Python-Schreibpfad) — dieser Branch fasst sie nicht an. Die nativen Regeln sind
an denselben Szenen gegen die Basis gemessen (letzte Zeile).

## Stand der offenen Punkte von Job 1

| Nr. | Punkt | Stand |
|---|---|---|
| 1 | Leak-Gate `1/31`, 30 `void` | **offen** — unveraendert, erste Restluecke fuer Wave 7 |
| 2 | Keine native Paritaet | **erledigt** — Abnahme: `card_glue` fuer die Karte; hier: `label_glue` fuer jede Beschriftung |
| 3 | Acht Ziffern ohne Nachbargruppe | **bewusst unangetastet** — dafuer gibt es keinen Karten-Beleg. Die Abnahme hat die Schwelle gesenkt, sodass eine angeklebte Gruppe mit Nachbargruppen zaehlt |
| 4 | Torture-Suite lief nicht | **erledigt** — Abnahme 93/93; hier vor und nach dem Split 93/93 |
| 5 | Kein Modul-Split | **erledigt** fuer die Torture-Suite (799 → 118 / 209). Die uebrigen Module ueber 300 Zeilen: unten |
| 6 | Kein Deploy, kein Tag, kein Merge | **gilt weiter** — `v3.1.0` bleibt ein Owner-Schritt nach Tangos Go |

## Restluecken fuer Wave 7

1. **Das ONNX-Front-End liest auf den 1920-px-Szenen praktisch nichts.** Darum
   hat das Leak-Gate nur `1/31` brauchbare Zweit-OCR-Kontrollen und 30 `void`,
   und die Detektor-Achse meldet `S17`-`S20` als `UNVOLLSTAENDIG`. Die neue
   Regeln aendern daran nichts: sie sitzen in der nativen Engine, die zweite
   Lesung des Gates macht das Python-Front-End. Erster Ansatz: Front-End auf
   grossen Szenen messen. Es ist kein Textzeilen-Detektor, dessen Skalierung
   man aufdrehen koennte, sondern eine pixelnative Projektionszerlegung
   (`src/pipeline/ocr_engine.py`: Vordergrundmaske ab Energie 0,34, Zeilen 5
   bis 48 px hoch, Block-, Wort- und Zeichenlaeufe) mit einem
   Glyphen-Klassifikator; das Bild wird nicht skaliert. Die Ursache ist nicht
   gemessen. Erst danach die 30 `void` als echte Kontrollen werten.

   > **Korrektur aus Wave 7 (`docs/wave-7-privateshot-studio.md`):** die
   > Ursache war gemessen und sie ist nicht die Aufloesung. `benchmarks/second_ocr.py`
   > rief das Front-End mit `max_chars = 8` - acht Glyphen fuer das **ganze
   > Bild**, nicht fuer ein Wort. Die `1920-px`-Hypothese ist widerlegt: mit dem
   > Budget der ausgelieferten Engine (`4500`) liest das Front-End dieselbe
   > Szene bei `900`, `1200` und `1920` px **identisch** (47 Zeichen,
   > `benchmarks/second_ocr_coverage_suite.py`). Die Detektor-Achse war vom
   > Cap nie betroffen (sie nutzte das Default-Budget) - ihr `UNVOLLSTAENDIG`
   > kommt aus dem Erkennungslimit des Front-Ends, nicht aus dem Budget.
2. **Kein Korpus fuer "Geheimwert hinter Label".** Weder das Leak-Gate noch die
   30 Muster haben eine Zeile wie `Passwort: geheim123`. Fuer `a95b355` ist die
   Trefferquote deshalb nur synthetisch belegt. Szenen nachziehen: getrennt,
   verklebt, `password=...`, `Authorization: Bearer ...`, zwei Woerter, und
   Interface-Zeilen als Fehlalarm-Fallen — in beide Achsen.
3. **Paritaet zwischen Python-Referenz und Engine.** Die Referenz kennt das
   Kleben nur fuer Karten (`pii_patterns.klebte_ziffern`) und hat eine
   Nachbarschaftsregel nur mit englischen Labeln (`adjacency_rules.py`). Fuer
   `Passwort:`, `Kennwort:`, den Anmeldenamen hinter seinem Label und das
   verklebte Nicht-Karten-Label gibt es dort keine Regel — jedes Gate, das ueber
   Python urteilt, unterschaetzt diese Klassen.
4. **Offene Kanten der Wert-Regel:** `E-Mail:` mit einem Wert ohne
   Adressstruktur (5 von 36); ein Wert ohne Trenner hinter der Beschriftung
   (`Passwort Sommer2024`); ein zweites Wort ohne Substanz (`Passwort: anna
   mueller` → nur `anna`); ein Label mit Punkt und Leerzeichen (`Passwort.
   geheim123`) ist am echten Erkenner ungemessen; ein Anmeldename-Label klebt
   nicht (`Login.anna`, bewusst — sonst zerlegt die Regel `login.py`); nicht
   abgedeckt sind verklebte Beschriftungen mit IPv6-Wert, kompakte Steuer-ID,
   Ausweis-, SV- und Kontonummer und die PLZ allein. Die Vokabulare sind
   deutsch und englisch; weitere Sprachen sind ungemessen.
5. **`build_bench.py --bench-only` kompiliert die Modul-Objekte nicht.** Nach
   einer Aenderung an `src/native/*.cpp` entsteht stillschweigend ein veralteter
   `bench_eval.exe` — in dieser Welle passiert und erst durch einen Vollbau
   bemerkt. Ausserdem fuehrt der Bench-Bau keine Modul-Selbsttests aus, nur der
   App-Bau (`--self-test`). Kleine Korrektur, grosse Wirkung: ein stale Bench
   macht jede Messung danach wertlos.
6. **Module ueber der Block-Grenze (500 Zeilen):**
   `src/native/privateshot_inference.cpp` 11 684, `main_win32.cpp` 9 267,
   `file_guard_engine.cpp` 5 436, `file_guard_ui.cpp` 2 791, `diag_pipe.cpp`
   2 362, `studio_ui.cpp` 2 141, `annotation_ops.cpp` 1 348, `v2_selftest.cpp`
   1 292, `dialogs_ui.cpp` 1 069, `benchmarks/train_seed_knowledge.py` 1 047,
   `src/pipeline/ui_vocabulary.py` 1 040, `scripts/harmonize_seed_knowledge.py`
   863, `installer_main.cpp` 795. Die naechste klare Naht zeigt die Engine
   selbst: `card_glue`, `label_glue` und `label_value` sind reine
   Zeichenkettenmodule mit eigenem Selbsttest — das Muster laesst sich auf die
   anderen Regel-Paesse der Erkennung uebertragen. Zwischen 300 und 500 (Signal,
   kein Block): `label_glue.cpp` 448, `build_native.py` 435,
   `check_public_hygiene.py` 426, `label_value.cpp` 377, `pii_patterns.py` 353,
   `pii_classifier.py` 345.
7. **Showcase-Bytes.** Auf diesem Knoten meldet `check_showcase_freshness.py`
   viermal `DRIFT` (Rasterisation des Windows-Builds, Befund der Abnahme);
   `--render-only` ist PASS. Die vier PNGs muessen auf dem Release-Knoten neu
   entstehen, sonst bleibt `release_readiness.py` dort NO-GO, wo sie diesen
   Branch baut.
8. **Amex-Lauf am gerenderten Bild.** Die 15-stellige Karte ist ueber die Form
   abgedeckt und ueber `bench_eval.exe` getestet, aber nicht an einer
   gerenderten Szene gemessen (Punkt 5 der Abnahme).
9. **Release.** `v3.1.0`-Tag und Release-Notes nach Tangos Go
   (`docs/RELEASE-CHECKLIST.md`); der Merge nach `main` ist der Schritt des
   Owners. Dieser Branch ist dafuer vorbereitet, nicht veroeffentlicht.
