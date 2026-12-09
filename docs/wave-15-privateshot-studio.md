# Wave 15 Handover — privateshot-studio

Wave 15 (`job-mxg8o05m-d7a5c7`) had one hard law: ship a real end-user feature, a
missing core function, or a verified functional fix — no meta-documentation wave.
It shipped **a verified leak fix in the shipped engine**, measured on the engine
binary, plus two user-facing defects in the help file.

The branch builds on `c675be5` (= `main`). No merge, no tag, no publish.

## 0. Rollen-Grill vor dem Coding (intern, ohne Rueckfragen)

| Rolle | Frage | Antwort / Entscheidung |
|---|---|---|
| **Produktleiter** | Was sieht der Nutzer im 15-Minuten-Test? | Er redactiert eine Dateiliste. Bei `Bewerbung_Anna-Lena_Fuchs.pdf` bleibt der Name geschwaerzt — ausser der OCR verliert einen Trenner: dann blieb **der Name lesbar**. Das ist kein Komfortthema, das ist das Produktversprechen. |
| **Architekt** | Welche Schicht besitzt den Fehler? | Die Engineschicht, und er war eine Paritaetsluecke: die Referenz (`post_passes.file_name_regions`) deckte das ganze Wort, die ausgelieferte Engine brach mit `continue` ab. Zweiter Befund: `RunFileNameNameSelfTest()` lief nur im GUI-`--selftest`, also nie auf einem headless Knoten — deshalb ueberlebte die Luecke. |
| **UX/Handling** | Was ist die richtige Bedienung? | Unveraendert. Die Hilfe nannte zwei Dinge falsch, die ein Nutzer sofort merkt: 40 statt 50 Undo-Schritte, und Auto-Maske auf `Strg+Z` (das ist Undo). |
| **Security/Zero-Leak** | Neue Angriffsflaeche? | Keine. Die Aenderung kann nur **mehr** abdecken, nie weniger. Kein Netzwerk, kein Dienst, keine Secrets, keine absoluten Pfade in Meldungen. |
| **QA** | Wie wird das bewiesen? | Gemessen, nicht gelesen: der Engine-Binary wurde mit und ohne Fix gebaut und ueber `tok`-Zeilen mit gemessenen Trennern gefahren. |

**Dokumenten-Befund:** `docs/SPEC_WALL.md` und `docs/ACCEPTANCE_TESTS.md` existieren
weiterhin nicht (wie in Wave 14); der Rahmenplan ist `ARCHITECTURE_NOTE.md`, die
Abnahmekriterien liegen als ausfuehrbare Tests vor. **Issues:** #1 und #5 sind laut
ROADMAP ausgeliefert, #4 (winget) wartet auf den CLA-Klick zu PR #500041. Schliessen
ist eine Owner-Aktion.

## 1. Der Leak: die Engine schwieg, wo die Referenz abdeckte

- **Befund:** `src/native/privateshot_inference.cpp` brach den Dateinamen-Durchlauf
  mit `if (!DetectFileNameName(...)) continue;` ab. Die Referenz hat an dieser
  Stelle einen Fail-Safe-Zweig: zeigt das Bild **mehr** Balken als der Text
  Unterstriche hat und traegt ein Teil eine Namensform, wird das **ganze Wort**
  gedeckt (`post_passes.py:42-57`).
- **Warum das ein Leak ist:** `Baverbung/nna-Lena_Fuchs.pdf` (die S18-Form) hat
  einen Unterstrich, das Bild zwei Balken. `DetectFileNameName` braucht zwei
  aufeinanderfolgende Namensformen und findet nur `Fuchs` — also `continue`.
  Die Engine lieferte **keine Region**; `Anna-Lena` und `Fuchs` blieben in der
  geschriebenen Datei lesbar.
- **Gemessen auf dem Engine-Binary (`build/bench/bench_eval.exe`):**

  | Fall | ohne Fix | mit Fix |
  |---|---|---|
  | `Baverbung/nna-Lena_Fuchs.pdf`, 2 Balken / 1 Unterstrich | `regs=0` — **Name lesbar** | `regs=1`, ganzes Wort `REDACT` |
  | `Protokoll_KW45.pdf`, 1 Balken / 1 Unterstrich | `regs=0` | `regs=0` (unveraendert) |
  | `Bewerbung_Anna-Lena_Fuchs.pdf`, 2 Balken / 2 Unterstriche | `regs=1`, `x=815 w=134` | `regs=1`, `x=815 w=134` (unveraendert) |

- **Fix:** der Fail-Safe-Zweig der Referenz ist 1:1 in die Engine gespiegelt,
  inklusive des `reason`-Textes. Er kann nur abdecken, nie weniger.

## 2. Die Engine ist jetzt headless pruefbar

- **Befund:** die Unter-Token-Geometrie war headless **nicht** fahrbar — die Balken
  kommen im Bildmodus aus den Pixeln, und `LoadTokTsv` konnte sie nicht uebergeben.
  `RunFileNameNameSelfTest()` lief nur aus `main_win32.cpp:7236` (`--selftest`).
- **Jetzt:** `benchmarks/bench_eval.cpp` liest ein optionales 7. Feld
  (`"l:r;l:r"`) als gemessene Balken — mit einem strikten Musterwaechter
  (`0123456789:;`), damit ein Textfeld nie als Balkenliste gelesen wird — und
  ruft `RunFileNameNameSelfTest()` bei jedem Lauf auf (Exit 4 bei Fehler).
- **Damit** ist der native Dateinamen-Pfad erstmals als Regressionstest gepinnt
  (`tests/test_name_in_filename.py`, drei Tests, `skip` ohne Binary).

## 3. Der Dateiendungs-Punkt ist gemessen — und bleibt offen

Der ROADMAP-Punkt „die Endung `.pdf` wird mitgedeckt" wurde in dieser Welle
**gemessen** statt weiter geraten, mit dem Ergebnis, dass er **ohne Fontmetriken
nicht schliessbar** ist:

- Auf dem echten 14-px-Segoe-UI-Rendering von `Bewerbung_Anna-Lena_Fuchs.pdf`
  traegt der Punkt (Spalten 183–185) keine Tinte ueber dem Basislinien-Band —
  aber **neun weitere Laeufe** im selben Wort tun dasselbe: die Bodenstriche von
  `u`, `c` und `s` sehen unter diesem Test identisch aus.
- Auf der Basislinie **verschmilzt** der Punkt mit seinen Nachbarn zu einem
  durchgehenden Lauf (Zeile 13: Spalten 181–188). Er ist also auch ueber freie
  Spalten nicht isolierbar.
- Eine Regel, die auf einem punktfoermigen Lauf endet, muesste sich daher auf eine
  Positions**schaetzung** stuetzen. Landet sie ein Zeichen zu weit links, bleibt
  der Nachname teilweise lesbar. Genau das verweigert dieser Pfad bewusst.

**Entscheidung:** nicht ausgeliefert. Ein erster Entwurf (Pixelbeweis + Anteilpruefung)
wurde implementiert, gemessen, als nicht belastbar verworfen und **vollstaendig
zurueckgenommen** — kein toter Code, kein halber Beweis. Der Befund steht in
`ROADMAP.md`, damit eine spaetere Welle nicht erneut eine undichte Heuristik baut.

## 4. Verhaltensaenderungen (bewusst)

1. **Die Engine deckt ein Dateiname-Wort ab, dessen Trenner der OCR verloren hat**
   (vorher: keine Region). Referenz und Engine sind an dieser Stelle jetzt gleich.
2. **`bench_eval.exe` fuehrt den Dateinamen-Selbsttest bei jedem Lauf aus** und
   nimmt optionale Balken im `tok`-Format an. Ein bestehendes 6-Feld-TSV ist
   unveraendert.
3. **Die Hilfe nennt 50 statt 40 Undo-Schritte** und dokumentiert Auto-Maske nicht
   mehr auf `Strg+Z` (das ist Undo; Auto-Maske ist die Schaltflaeche).

## 5. Verifiziert (auf diesem Knoten gemessen)

| Pruefung | Ergebnis |
|---|---|
| Volle Suite, Python 3.12 | **795 gruen, 23 uebersprungen** (vorher 759/56 — der Bench-Binary existiert jetzt, 33 native Tests laufen statt zu skippen, plus 3 neue) |
| `tests/test_name_in_filename.py` | **19 gruen**, davon 3 neue Engine-Tests |
| Engine-Binary mit/ohne Fix | Tabelle in Abschnitt 1 — der Leak ist gemessen, nicht behauptet |
| `mypy` | sauber (39 Dateien) |
| `ruff` | **nicht ausfuehrbar auf diesem Knoten** — `ruff 0.7.4` kennt `UP045` nicht, `pyproject.toml` ist unveraendert. Mit dem Regelsatz des Projekts isoliert geprueft: **keine neuen Fehler** (die 2 `E402` sind der `sys.path`-Bootstrap und auf HEAD identisch) |
| Hygiene-Gate | **PASS, 0 Funde** (Arbeitsbaum + HEAD-Historie) |
| `bench_eval.exe` | neu gebaut, Dateinamen-Selbsttest laeuft und ist gruen |

## 6. Grenzen (bewusst, ehrlich)

- **`PrivateShot.exe` konnte auf diesem Knoten nicht gebaut werden.**
  `build_native.py` bricht in `ensure_sha256_code_signing` ab:
  `New-SelfSignedCertificate` scheitert mit `0x8007007b ERROR_INVALID_NAME` — auch
  fuer ein minimales Zertifikat ohne Provider-Angabe. Das ist eine Umgebungsgrenze
  dieses Knotens, kein Codefehler. **Es wurde nicht mit dem persoenlichen Zertifikat
  des Owners (`CN=Ralf Arnold`) signiert, um das zu umgehen.** Verifiziert wurde
  deshalb ueber `benchmarks/build_bench.py` → `build/bench/bench_eval.exe`, das
  dieselbe Engine linkt und nicht signiert.
- **Daraus folgt fuer die naechsten Wellen:** die drei wirklich fehlenden
  Endnutzer-Funktionen — **Bilddatei in den Editor oeffnen**, **Scrolling-Capture**,
  **Window-Capture** — liegen alle in `main_win32.cpp` und sind auf einem Knoten ohne
  App-Build **nicht verifizierbar**. Sie wurden deshalb bewusst nicht angefasst;
  ein unkompilierter 9000-Zeilen-UI-Eingriff waere schlechter als keiner.
- **Die Hilfe-Korrekturen sind gegen den Code geprueft, nicht gerendert** (kein
  App-Binary, kein Screenshot).
- **Der Endungs-Punkt bleibt offen** (Abschnitt 3) — gemessen, nicht geraten.
- **Die Showcase-PNGs sind unberuehrt**: die Showcase-Szenen benutzen synthetische
  `add_reg(...)`-Regionen und enthalten keinen Dateinamen, der Gate konnte hier
  mangels App-Binary aber nicht gefahren werden.
- **Kein Merge, kein Tag, kein Publish.** Show HN / Reddit / Scoop, winget-PR
  (#500041, CLA) und `v3.1.0` bleiben `waiting_go` beim Owner.

## 7. Offene Punkte fuer die naechste Welle

- **App-Build-Umgebung klaeren** (Owner): auf diesem Knoten laesst sich kein
  Code-Signing-Zertifikat erzeugen. Solange das so ist, bleibt jede UI-Aenderung
  unverifizierbar — und damit auch die drei fehlenden Kernfunktionen.
- **Bilddatei oeffnen / Scrolling-Capture / Window-Capture** — die groessten
  echten Luecken gegen ShareX/Greenshot, alle unverifizierbar ohne App-Build.
- **CI auf dem naechsten `main`-Commit beobachten** (nach Merge dieses Branches):
  erwartet wird ein gruener Windows-Job inklusive JUnit-Artefakt.
- **v3.1.0:** Tag, Release-Notes inklusive der `v3.0.0`-Offenlegung, Show HN /
  Reddit / Scoop und der winget-PR bleiben `waiting_go`.

## 8. Branch und Commits

Alles liegt auf `fleet/job-mxg8o05m-d7a5c7` (aufgesetzt auf `c675be5` = `main`):
der Engine-Fail-Safe, der headless-fahrbare `tok`-Modus mit Selbsttest, drei
Engine-Regressionstests, die zwei Hilfe-Korrekturen und die ROADMAP-Notiz.
Nichts gemergt, nichts getaggt, nichts publiziert.
