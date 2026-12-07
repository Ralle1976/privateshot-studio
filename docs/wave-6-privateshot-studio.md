# Wave 6 Handover - privateshot-studio

Job: `job-mxcwfyug-53afe7` ([Wave 6: Roadmap-Feature & Umsetzung]) | Branch:
`fleet/job-mxcwfyug-53afe7`.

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

## Ergebnis 1: die angeklebte Kartennummer bleibt nicht mehr halb lesbar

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

## Ergebnis 2: die Schwester-Benchmarks teilen die eine Vergleichsform

Nach Wave 5 nutzten drei Korpus-Gates `text_compare.vergleichsnorm`, die beiden
Schwester-Benchmarks trugen je eine **eigene, ungefaltete** Kopie:

- `benchmarks/second_ocr.py` → `normalize`
- `benchmarks/presentation_30_torture_suite.py` → zwei Inlines in
  `check_post_redaction_ocr_leaks`

Genau die Drift, die in Wave 5 den Diakritika-Fehler ausgeloest hatte. `P15`
traegt `Yılmaz, Ayşe`; ein Frontend, das `Yılmaz` als `Yilmaz` liest, konnte dort
nie als Leck gemeldet werden. Beide benutzen jetzt die eine Norm;
`tests/test_gate_diakritika.py` prueft das mit (12 Tests in der Datei).

## Gemessen (nicht behauptet)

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

## Ehrliche Grenzen und offene Punkte

1. **Der Norm-Sync hebt die Abdeckung des Leak-Gates nicht.** Gemessen: vorher
   wie nachher `1/31` Szenen mit brauchbarer Zweit-OCR-Kontrolle. Die 30
   `void`-Szenen sind **keine** Norm-Folge, sondern ein Erkennungslimit — das
   Python-ONNX-Frontend liest auf diesen 1920-px-Szenen praktisch nichts
   (`P01` → `['l-', '`-d', 'l/', '-']`, `P04` → `['Zdo"khh#']`,
   `P15` → `['l', '.', '.', '.', ',.|', '-']`). Der Sync ist trotzdem richtig
   (echte Drift, am Test bewiesen), aber er ist **kein** Zugewinn fuer dieses
   Gate. Die `[PASS]`-Zeile des Leak-Gates trägt damit fast ausschliesslich das
   Pixel-Gate.
2. **Keine native Paritaet — kein Compiler auf diesem Knoten.** Die native
   Engine weist in `extrahiere_kartenziffern` jedes Nicht-Ziffern-Zeichen
   zurueck, erkennt eine angeklebte Beschriftung also **nicht**. Klebt
   `Windows.Media.Ocr` jemals eine Karte an ihr Label, bleibt sie in der
   **ausgelieferten Engine** lesbar. Der Referenz-Fix ist damit kein
   Produkt-Fix. Das ist die wichtigste offene Aufgabe fuer eine Welle mit MSVC.
3. **Acht Ziffern an einer Beschriftung ohne Nachbargruppe** bleiben
   unangetastet — dafuer gibt es keinen Karten-Beleg, und die ausgelieferte
   Engine beansprucht sie ebenfalls nicht.
4. **Die Torture-Suite konnte nicht laufen** (`cl.exe` fehlt). Die Aenderung an
   `check_post_redaction_ocr_leaks` ist am Unit-Test bewiesen, nicht an einem
   30-Szenen-Lauf. Der dokumentierte Stand (`93/93` Namenszeilen, `0`
   Fehlalarme, `0` Lecks) ist damit **nicht** neu gemessen.
5. **Kein Modul-Split.** `presentation_30_torture_suite.py` steht bei 799
   Zeilen (Block-Grenze), `pii_patterns.py` bei 349. Der Split wurde **nicht**
   gemacht: er ist ein ungeprueftes Refactoring eines gruenen Gates, das ich
   hier nicht laufen lassen kann (Punkt 4), und die harte Regel der Welle
   verlangt Produktfortschritt vor Kosmetik. Der Wave-5-Handover hat dieselbe
   Entscheidung aus demselben Grund getroffen.
6. **Kein Deploy, kein Tag, kein Merge nach `main`.** Die rote Linie gilt
   unveraendert; der `v3.1.0`-Tag bleibt ein Owner-Schritt.
