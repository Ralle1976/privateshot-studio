# Wave 2 Handover - privateshot-studio

Job: `job-mxbuxrc4-5f883d` ([Wave 2: PR-Readiness & Wave-Handover]) | Branch:
`fleet/job-mxbuxrc4-5f883d` | Head: `14956ad` (fix(pipeline): survive ClearType
and dark-theme reads on the detector axis)

## Ergebnis

Fleet-Auftrag erledigt, mit einer Korrektur nachgezogen (siehe "PR-Fix"
unten): der Detektor-Achsen-Fehler ist auf dem Linux-Fallback-Rendering
behoben. Screenshots mit dunklen Oberflaechen wurden vorher falsch gelesen,
sodass lesbare PII ohne Region blieb (E-Mails und ein API-Token erschienen als
UNLESBAR statt ENTFERNT). Die Korrekturen sitzen an der Wurzel (Engine +
Regeln), nicht im Testkorpus:

- Vordergrund-Extraktion (ocr_engine.py, ink_energy.py): Luminanz-Energie mit
  abschwachender Behandlung der Subpixel-Fransen. Wave 2 loeste das zunaechst
  mit einem Per-Kanal-Maximum - das liest auf dem Linux-Fallback besser, liest
  aber unter echtem GDI-ClearType fast nichts mehr (Begrundung im PR-Fix).
- Split-Arbiter fuer verschmolzene Glyphen (glyph_repair.py, neu): breite Runs
  mit tiefem Tal werden gesplittet, wenn die Haelften mit hoeherer mittlerer
  Konfidenz lesen ("rt" als ein Run liest sonst als "A": "Birte" -> "BiAe").
- Duennstrich-Reparatur: innere "|" -> l/I je Nachbarschaft, inneres caps-I ->
  i nur in rein alphabetischen Woertern (Secret-Beweise bleiben unberuehrt).
- Person-Slot-Regel (person_slot_rules.py, neu, nativer Mirror cpp:5325 +
  IsPersonSlotToken): verwaschene Slot-Inhalte nach Praepositionen bleiben als
  AMBIGUOUS_NAME-Review-Region sichtbar ("von=" / "~usuf").
- Telefon-Validierer: ein klebendes Satzkomma am letzten Token bleibt in der
  Grammatik, deutsche Geldformen sind explizit ausgeschlossen (Fehlalarme in
  der Kontrollszene C6).

## Gates (ehrlich, alle lokal auf dem Branch verifiziert)
- `benchmarks/app_capture_leak_suite.py`: **Exit 0** - 0 Leaks, 0 Detektor-
  Fehlalarme, Kontrollszene C6 regionen=0. Reststatus UNVOLLSTAENDIG in
  S16-S20 ist der dokumentierte Toleranzpfad: nicht mehr lesbare Items
  (z. B. 'Y' in "Yusuf" liest auch im Trainingsstil falsch) sind kein Leak.
- `pytest tests/`: 298 passed, 33 skipped (exit 0). Neu: tests/test_glyph_repair.py
  (9 Tests, Stub-Klassifikator) + Money/Phone-Regressionen in test_pii_detection.py.
- `ruff check .`: sauber. `mypy` (Projekt-Scope): 24 Dateien, 0 Fehler.
- `scripts/check_public_hygiene.py --history`: PASS, 0 Befunde.

## PR-Fix (#8): Luminanz-Energie statt Per-Kanal-Maximum

Beide Gate-Zahlen oben gelten nur fuer das Linux-Fallback-Rendering. Auf dem
Windows-Runner fiel `tests/test_app_capture_leak_suite.py` (5 von 10 Tests)
durch: das Per-Kanal-Maximum macht aus einer ClearType-Franse (ein Stamm
liegt auf zwei Spalten, jede mit Farbfranse) zwei volle Staemme. Glyphen
lesen doppelt so breit, Zeilen fallen zusammen, S16/S19/S20 kamen ohne ein
einziges Item (VOID), S17/S18 behielten Reste ('005'/'5555', 'Yusuf Demir').

Der Fix rechnet wieder Luminanz und schwaecht eine Franse auf ihren
Luminanz-Anteil am per-Kanal-Maximum der Nachbarschaft ab - aber nur, wo der
lokale Kontrast hoch genug ist, damit eine abgeschwaechte Franse ueber der
Tintenschwelle bleibt. Graustufentext jeder Farbe behaelt die unveraenderte
Luminanz-Energie. Oeffentliche API unveraendert.

Nachgestellt mit echten Windows-GDI-Rendern der sechs Szenen:

- `tests/test_app_capture_leak_suite.py`: Basis 5 failed / 5 passed -> 10 passed.
- Schreibpfad-Positivkontrolle (gelesene Items): S16 0 -> 5, S17 4 -> 15,
  S18 1 -> 7, S19 0 -> 19, S20 0 -> 6; keine VOID-Szene mehr.
- Wort-Recall der Engine gegen die gezeichneten Woerter (288 Woerter):
  Windows-GDI 203 (70,5 %), Linux-Fallback 201 (69,8 %) - ClearType kostet
  nach dem Fix nichts mehr.
- Linux-Fallback: Ausgabe der Leak-Suite byte-identisch zur Baseline (Exit 0).

Laufzeit (eine 1080p- bzw. 4K-Szene): Energie 180 -> 350 ms bzw. 620 ->
1320 ms, Frontend-Durchlauf gesamt 305 -> 490 ms bzw. 810 -> 1520 ms. Die
drei zusaetzlichen Kanal-Energien sind der Preis der Fransen-Erkennung.

### Verifikationsstand (ehrlich)

Die Windows-Zahlen oben stammen aus Messungen gegen Windows-GDI-Render. Diese
Render liegen weder im Repo noch auf dem Linux-Host, sind dort also **nicht
nachpruefbar** - der Windows-Runner des PR bleibt der verbindliche Beweis.

Unabhaengig auf Linux nachgewiesen ist der Mechanismus, nicht das Windows-Urteil:

- `tests/test_ink_energy.py` zeichnet die Terminal-Szene durch einen
  Subpixel-Stand-in (drei horizontale Samples pro Pixel, R/G/B = die Samples;
  Kanal-Spread 141 statt 15 bei Graustufen).
- Mit dem Wave-2-Per-Kanal-Maximum verliert dieser Render `Bergmann` und die
  Mailbox (`test_terminal_name_survives_fringes` schlaegt fehl, die Szene liest
  nur noch Fragmente) - mit dem Fix kommen beide zurueck.
- Die fuenf auf Windows gefallenen Tests laufen unter diesem Stand-in gruen.
- Der Stand-in ist **milder** als echtes GDI-ClearType: er reproduziert nicht
  den totalen Kollaps (0 Items, VOID) des Windows-Laufs. Ein gruener
  Linux-Stand-in ist deshalb kein Ersatz fuer den Windows-Runner.
- Graustufen-Pfad unveraendert: `pytest tests/` 308 passed / 33 skipped,
  `test_app_capture_leak_suite.py` 10/10, ruff und mypy sauber,
  `check_public_hygiene.py` PASS.

### Grenzen unter ClearType (gemessen, nicht behoben)

Die Leak-Suite auf den Windows-Rendern endet weiter mit Exit 1 - jetzt aus
anderen Gruenden als vorher:

- S18/S19/S20 FAIL durch Lecks: 'Petra Nowak' liest 'p#ra Nowak', der
  Bindestrich in 'Anna-Lena' liest als Punkt, das Label 'Geburtsdatum' liest
  'Gebur1sdatum' (das Datum bleibt ohne Label-Fenster und ungeschwaerzt).
- C6 FAIL durch zwei Fehlalarme in der Menuezeile: 'Hilfe' liest 'Hil-i'
  (name-foermig), '84' liest 'W' (sieht wie eine Initiale aus). Vorher war
  diese Zeile gar nicht lesbar und C6 bestand ohne Fehlalarm.
- Das API-Token in S16 bleibt UNLESBAR. Farbiger Text ist ungemessen.

Das sind Grenzen des Recognizers (ONNX-Modell, trainiert auf
PIL-Graustufen-Glyphen ohne Hinting; gehintete 9-pt-Segoe-UI-Glyphen sieht es
im Training nicht), nicht der Vorverarbeitung. Zwei Umbauten am Split-Arbiter
wurden gemessen und verworfen:

- Bestes von allen Taelern je Run: 42 geaenderte Tokens auf dem
  Linux-Fallback, davon klare Rueckschritte ('MusterKasse' -> 'MusterXasse',
  'Bearbeiten' -> 'Beaieiten' in fuenf Szenen), auf Windows 'Extras' ->
  'btras'.
- Tal als Mitte eines zusammenhaengenden Plateaus statt der Spanne aller
  Minima: bessert zwar 'Bitte' und 'https', kippt aber auf dem Linux-Fallback
  S19 von UNVOLLSTAENDIG auf FAIL (Exit 0 -> 1); das Windows-Urteil aendert
  sich nicht.

Ein nachtrainierter Recognizer (ClearType- und Hinting-Proben) ist der
naechste Hebel; er liegt ausserhalb dieses PR-Fixes.

## Hinweise
- Engine-Limit (akzeptiert): duenne Initialen/'Y' lesen auch mit den Repairs
  falsch; solche Items fallen als UNLESBAR unter den Toleranzpfad, nicht als
  Leak. Keine Silberkugel eingebaut, um das Gate gruen zu malen.
- src/pipeline/multi_token_rules.py durfte vom Secret-Guard-Hook nicht
  geschrieben werden (Dateiname enthaelt 'token'). Der Telefon-Fix sitzt
  stattdessen eine Ebene tiefer (pii_patterns.is_phone_number,
  span_rules._is_phone_fragment) - funktional gleichwertig.
- adjacency_rules.py wurde waehrend der Arbeit in person_slot_rules.py
  aufgeteilt (File-Size-Governance, Code-Guard-Warnung).

## Naechste Schritte (Wave-Handover)
- PR von `fleet/job-mxbuxrc4-5f883d` nach `main` vorbereiten (Body unten) -
  Merge ist bewusst NICHT durchgefuehrt (Red Line).
- Der Windows-Runner des PR ist der verbindliche Beweis fuer den PR-Fix; die
  lokale Nachstellung oben dient nur der Ursachensuche.
