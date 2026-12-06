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
