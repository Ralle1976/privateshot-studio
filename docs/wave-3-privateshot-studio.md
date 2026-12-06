# Wave 3 Handover - privateshot-studio

Job: `job-mxbxwa5r-dc1a36` ([Wave 3: Roadmap-Feature & Umsetzung]) | Branch:
`fleet/job-mxbxwa5r-dc1a36` | Head: dieser Commit (docs: wave-3 handover
note for the row-geometry detector fixes)

## Ergebnis

Die Windows-Befunde der PR-#8-Verifikation sind an der Wurzel behoben - ohne
Testkorpus-Cheats, alles in der Referenz-Pipeline gespiegelt:

- **S17-Reste (005/5555)**: Root Cause war Zeilen-Verschmelzung - dichter
  GDI-Zeilenabstand laesst `_assign_rows` (cy-Toleranz 10px) benachbarte
  gedruckte Zeilen zu einem Row-Band verschmelzen; das IBAN-Fenster lief dann
  ueber die Zeilengrenze, `_joinable` lehnte (line_id-Mismatch) ab, ohne
  Fallback starb der Claim und der Phone-Join frass die Fragmente. Fix:
  3-Kandidaten-Claim in `span_rules.claim_high_confidence_spans` (fenes-
  ter/striktes Gate -> Fenster mit Gap-Gate (Engine-Line-Jitter) ->
  Same-Line-Run bei Crossing); Gap-Gate <=30px haelt alles visuell
  kontiguier, RE_IBAN + mod97 bleiben Autoritaet.
- **S18-Rest (Yusuf)**: OCR klebt Trigger und Inhalt zu einem Token
  ("von: Yusuf") bzw. das Label endet auf nacktem Trigger ("Geteilt von:");
  die alte Equality-Pruefung feuerte nur auf blossen Triggern. Fix in
  `person_slot_rules.py`: Glue-Trigger-Tokens werden Slot-Carrier
  (`_glued_trigger_rest`), Multi-Word-Tokens auf nacktem Trigger werden
  Praefix (`_ends_with_trigger`), Inhalt muss buchstabendominant sein
  (`_slot_word`, "von: 01.12." bleibt abgelehnt). Promotion bleibt
  AMBIGUOUS_NAME -> Review (sichere Richtung).
- **mypy**: `src/models/ocr_export.py` (FreeTypeFont|ImageFont-Union +
  Listen-Invarianz) und `src/models/gliner_export.py` (Tensor-Annotation
  gegen Module-Widening im Matmul) gefixt; Scope in pyproject.toml auf die
  getypten Module eingegrenzt (26 Dateien, 0 Fehler).
- **ruff**: 75 Treffer in benchmarks/ behoben - Ursache war, dass explizite
  CLI-Pfade `extend-exclude` ueberschreiben (Windows pruefte mit
  benchmarks/, Linux-`ruff check .` sah das nie). benchmarks/ jetzt in der
  Config geregelt (per-file-ignores E402/F841/B905), strategische
  `# noqa`-Kommentare ersetzt, F841/E741/C408 mechanisch gefixt.

## Gates (ehrlich, alle lokal auf dem Branch verifiziert)

- `pytest tests/`: **303 passed, 33 skipped** (exit 0). Neu:
  `tests/test_detector_row_robustness.py` (5 Tests, reine OCRToken-Fixtures,
  kein OCR/ONNX, plattform-deterministisch): Row-Merge-IBAN mit Misread-
  Tail, Jitter-Line-Tail, Glue-Trigger, Trailing-Trigger, Digit-Ablehnung.
- `benchmarks/app_capture_leak_suite.py`: **Exit 0** - 0 Leaks, 0 lesbare
  Reste nach dem Burn, 0 Fehlalarme, C6 sauber. UNVOLLSTAENDIG in S16-S20
  ist weiterhin der dokumentierte Toleranzpfad der LESE-Seite: der Linux-
  ONNX-Lauf liest einige Items falsch ("Qnan Yilmaz", E-Mails in S18) -
  das ist Engine-Limit, kein Detektor-Loch.
- `mypy` (erweiterter Scope): 26 Dateien, 0 Fehler.
- `ruff check src tests benchmarks scripts` UND `ruff check .`: sauber.

## Grenzen und Hinweise

- **Windows-Gegenprobe steht aus** (bleibt Windows-Knoten): die Fixe sind
  auf Linux mit deterministischen Unit-Tests der exakten Windows-Geometrien
  bewiesen; der Windows-Lauf soll das dort bestaetigen. Erwartung: S17/S18-
  Reste weg; S16/S19/S20-UNVOLLSTAENDIG sind read-side (UNLESBAR-Missreads),
  keine Detektor-Bugs.
- ONNX-OCR ist nicht deterministisch zwischen Laeufen ("per-run rolls"):
  Struktur variiert, deshalb die Geometrie-Beweise als Unit-Tests gepinnt,
  nicht per Screenshot-Lauf.
- `multi_token_rules.py` bleibt schreib-blockiert (Dateiname enthaelt
  'token'); Fixe sitzen in pii_patterns/span_rules/person_slot_rules.
- File-Size-Governance: gliner_export (305), generate_dataset_50 (445),
  phone_fixture_suite (353), pdf (319) Zeilen - Vorher-Werte, Split bewusst
  nicht in dieser Welle gemischt (naechster Anlass).

---

## Nachtrag: Gesamtabnahme & Kaeufer-Veto (Job `job-mxc72kcm-55d3d9`)

Branch: `fleet/job-mxc72kcm-55d3d9` | Arbeitsverzeichnis: eigener Knoten
(Ralle1976, Master) | Merge nach `main`: **nicht** durchgefuehrt (rote Linie).

### Was diese Welle gemessen hat (nicht behauptet, sondern gelaufen)

Die Windows-Gegenprobe, die Wave 2 als "bleibt Windows-Knoten" zurueckgestellt
hatte, ist auf diesem Knoten **gelaufen**: `benchmarks/app_capture_native_benchmark.py`
faehrt die **ausgelieferte Engine** (`PrivateShot.exe --dev-diag … --redact-png …`)
ueber die GDI-/ClearType-Render derselben Korpus-Szenen und gateet zwei Dinge:
Zerstoerung der Glyphenstroeme jedes `REDACT`-Items in der geschriebenen Datei und
**null** Regionen auf der Kontrollszene `C6`.

| Szene | vorher (ONNX-Referenz, Linux-Rendering) | jetzt (native Engine, echtem ClearType) |
|---|---|---|
| S16 IDE-Terminal | UNVOLLSTAENDIG (Token farbig -> unlesbar) | UNVOLLSTAENDIG, gleiche Ursache |
| S17 Banking | PASS | **PASS** (6 -> 5 Regionen) |
| S18 Cloud-Freigabe | UNVOLLSTAENDIG (3 Items unlesbar) | **PASS**, 8/8 Items entfernt |
| S19 Messenger | UNVOLLSTAENDIG | **PASS** (11 -> 9 Regionen) |
| S20 Dokument | UNVOLLSTAENDIG | **PASS** |
| C6 Kreditrechner (Kontrolle) | PASS, 0 Regionen | **PASS, 0 Regionen** |

### Drei Fehlalarme der ausgelieferten Engine - gefunden an der Wurzel

1. **Chat-Zeitstempel als Geburtsdatum.** „Birte" liegt einen Buchstaben von
   „birth" entfernt; die tolerante DOB-Label-Pruefung (Buchstabe gegen Buchstabe)
   oeffnete das Geburtsdatum-Fenster, und „09:21" dahinter wurde als
   `DATE_OF_BIRTH` geschaerzt. Fix: die tolerierte Verwechslung muss eine **Ziffer**
   sein (der ClearType-Fall „Gebur1sdatum"), und eine `DATE_OF_BIRTH`-Region
   braucht ein **datumsfoermiges** Token.
2. **Rechnungsdatum als Telefonnummer.** „03.11.2026" kam als „03.1" + „1.2026"
   an; die mehrteilige Telefonregel schluckte beide Haelften. Die Referenz hatte
   den Datums-Ausschluss (`RE_DATE_LIKE`) laengst, die native Engine nicht - jetzt
   schon, ueber die zusammengefuegte Spanne.
3. **Die Proben waren nicht pruefbar.** Die Buchungsdaten (`S17`) und die
   Chat-Zeitstempel (`S19`) sind jetzt als „muss lesbar bleiben" registriert.

### Weitere Ergebnisse dieser Welle

- **Zero-Leak-Gate:** der blockierende Fund war der Plattform-Merge-Commit, der
  die Kontoadresse des Owners in der Autor-Rolle traegt. Die Ausnahme ist jetzt
  **benannt** (genau ein SHA, nur die Autor-Rolle) und **eigenschafts-verifiziert**
  (zwei Eltern, Plattform-Committer, Merge-Betreff, published branch); der Befund
  nennt die Adresse nicht mehr im Klartext, nur noch einen Hash-Praefix; die
  repo-lokale Git-Identitaet ist eine No-Reply-Adresse.
- **File-Size-Governance:** `adjacency_rules.py` (368 -> 275) und
  `check_public_hygiene.py` (424 -> 427, Audit nach `scripts/commit_email_audit.py`
  ausgelagert) neu aufgeteilt; die Person-Zeilen-Regel sitzt jetzt in
  `person_slot_rules.py`, wo die gleiche AMBIGUOUS_NAME-Semantik liegt.
- **Gates (alle lokal auf dem Branch):** `pytest tests/` **386 passed, 1 skipped**;
  `ruff check src tests benchmarks scripts` sauber; `mypy` sauber;
  `scripts/check_public_hygiene.py --history` **PASS, 0 Befunde**;
  `scripts/release_readiness.py` **GO bis auf den uncommitted Baum** (Showcase 4/4
  byte-identisch, native Selbsttests 8/8, PE 0 Netzwerk-DLLs).

### Ehrliche Grenzen (unveraendert offen)

- **Namen in Dateinamen bleiben lesbar** (`Bewerbung_Anna-Lena_Fuchs.pdf`): Der
  Dateiname ist *ein* Token, und das Regionsmodell arbeitet auf ganzen Tokens. Einen
  Namensanteil *innerhalb* eines Tokens zu schwaerzen braucht einen Zeichenoffset,
  und die Engine hat keine Font-Metrik. Das ist ein Feature, kein Bugfix - und die
  einzigen personenbezogenen Daten, die das aktuelle Release lesbar laesst.
- **Der API-Token in `S16`** bleibt UNLESBAR: farbiger Text ist fuer die OCR nicht
  messbar. Kein Detektor-Loch, aber auch kein Nachweis.
- **Die Engine liest `Wiśniewski`/`Yılmaz` mit Diakritika** nicht immer stabil -
  die Szene bleibt deshalb beim Toleranzpfad.
- **Der native Lauf ist eine Messung, keine Dauerwaechte**: der naechste Schritt ist
  derselbe Lauf in der GitHub-Actions-Windows-Runner auf jedem Push.

---

## Nachtrag: PR-Readiness & Release-Tag-Vorbereitung (Job `job-mxcb4ylj-135db2`)

Branch: `fleet/job-mxcb4ylj-135db2` | Merge nach `main`: **nicht** durchgefuehrt
(rote Linie); der Branch ist merge-fertig, die Tag-Schritte bleiben Owner-Schritte.

### Konsolidierung statt Dublette

Der Meilenstein „Windows-ClearType-Benchmark“ war von `job-mxc72kcm-55d3d9`
bereits umgesetzt; diese Welle hat den Branch **adoptiert** (Merge ohne
Konflikte; `git diff` gegen den verifizierten Parallel-Stand: leer) und die
Luecken geschlossen, die jener Job nicht abdeckt:

- **Release-Tag-Vorbereitung `v3.1.0`:** die komplette Versionskette ist auf
  `3.1.0` gebumpt (`package_portable.APP_VERSION`, `resources.rc`/
  `installer.rc` FILEVERSION, `installer_main.cpp`, `diag_pipe.cpp` samt
  Selftest-Pin, README/README.de, CHANGELOG, Hilfe-HTML, Wiki) — 23
  Konsistenz-Tests gruen. `CHANGELOG.md` traegt die `[3.1.0]`-Sektion mit der
  Pflicht, den unsicheren Tag `v3.0.0` in den Release-Notes zu benennen.
- **Showcase-Refresh auf dem Release-Knoten:** die committed PNGs stammten
  aus einem anderen Windows-Render-Umfeld (der Render ist pro Maschine
  deterministisch, aber nicht maschinenuebergreifend byte-identisch). Alle
  vier PNGs sind mit der `v3.1.0`-Binary neu gerendert und visuell geprueft;
  das Frische-Gate laeuft 4/4 byte-identisch.
- **Detektor-Achse als Bibliothek abgesichert:** `app_capture_detector_axis.py`
  hatte kein sys.path-Handling wie seine Geschwister — Import aus anderen
  Kontexten starb mit `ModuleNotFoundError`. Jetzt im gleichen Muster; ruff
  und Import geprueft. (Die Szenen-Messung selbst laeuft ueber
  `app_capture_native_benchmark.py` und `app_capture_leak_suite.py`, beide
  auf dem Finalstand gruen.)

### Gates auf dem Finalstand (alle lokal auf diesem Knoten, ehrlich)

- `pytest tests/`: **385 passed, 2 skipped** (exit 0)
- `ruff` (beide Varianten) und `mypy`: sauber
- `scripts/check_public_hygiene.py --history`: **PASS, 0 Befunde**
- Native Selbsttests **8/8**, Ink-Growth **18/18**
- `app_capture_native_benchmark.py`: S17/S18/S19/S20 **PASS**, C6 **0
  Regionen, 0 Fehlalarme**; S16 bleibt UNVOLLSTAENDIG (farbiger API-Token,
  Engine-Limit)
- `app_capture_leak_suite.py`: **exit 0** — 0 Lecks, 0 Fehlalarme; vier
  Szenen im UNLESBAR-Toleranzpfad
- `scripts/release_readiness.py`: alles PASS, einziger NO-GO-Punkt war der
  uncommitted Baum (dieser Commit); danach **GO**. Die WARN zum Tag `v3.0.0`
  bleibt absichtlich stehen (Offenlegungspflicht im Release-Text).

### Wave-4-Restluecken (konkret)

1. **CI-Dauerwache:** `app_capture_native_benchmark.py` +
   `app_capture_leak_suite.py` in den `windows-latest`-Job des `ci.yml`
   haengen — der native Lauf ist bisher eine Messung auf einem Knoten, keine
   Wache auf jedem Push.
2. **Owner-Schritte zum Tag `v3.1.0`** gemaess `docs/RELEASE-CHECKLIST.md`:
   Branch mergen, Build & Verify, den gemergten Commit als `v3.1.0` taggen,
   publishen mit den Assets (`PrivateShot-Studio-v3.1.0-Setup.exe`,
   `-Portable-win64.zip`, `SHA256SUMS.txt`) und der **Offenlegung von
   `v3.0.0`** im Release-Text; danach das CHANGELOG-`[Unreleased]` pflegen
   und ROADMAP-„Shipped“ anheben.
3. **Namen in Dateinamen** (Sub-Token-Region) bleiben das eine offene
   Feature mit lesbaren Personendaten.
4. **Farbiger API-Token in `S16`** bleibt UNLESBAR (Engine-Limit, kein
   Detektor-Loch).
5. **Diakritika-Stabilitaet** (`Wiśniewski`/`Yılmaz`) bleibt im
   Toleranzpfad.
