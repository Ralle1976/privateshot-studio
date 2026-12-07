# Wave 6 Abnahme & Test - privateshot-studio

Job: `job-mxcx708l-1e5824` ([Wave 6: Test, Visual-Proof & Käufer-Veto]) | Branch:
`fleet/job-mxcx708l-1e5824`.

Dieses Dokument ist die **Abnahme** der Wave 6, nicht deren Umsetzung. Die
Umsetzung selbst liegt im Branch und im Wave-6-Handover von
`job-mxcwfyug-53afe7` (`docs/wave-6-privateshot-studio.md`).

## Ausgangslage: die Umsetzung lag uncommitted im Arbeitsbaum

Der Branch war beim Start **nicht sauber**: sieben geaenderte und drei neue
Dateien lagen im Arbeitsverzeichnis, ohne Commit. Das war kein Muell, sondern
die **offene native Haelfte** der Wave 6 - der einzige Punkt, den der
Wave-6-Handover ausdruecklich als "die wichtigste offene Aufgabe fuer eine
Welle mit MSVC" benannt hatte:

> *"Die native Engine weist in `extrahiere_kartenziffern` jedes Nicht-Ziffern-Zeichen
> zurueck, erkennt eine angeklebte Beschriftung also **nicht**. Klebt
> `Windows.Media.Ocr` jemals eine Karte an ihr Label, bleibt sie in der
> **ausgelieferten Engine** lesbar. Der Referenz-Fix ist damit kein
> Produkt-Fix."*

Diese Aussage war bis dahin **aus dem Code gelesen, nie gemessen** - auf den
Knoten der letzten Wellen gab es keinen Compiler. Dieser Knoten hat MSVC
14.52.37025. Die Behauptung wurde deshalb **nachgemessen**, nicht geglaubt.

## Ergebnis 1: das Leck existierte, ist geschlossen und beidseitig belegt

**Die Szene.** Ein Formular rendert `Kartennummer:5555 4444 3333 1111` - das
Label **ohne** Leerzeichen vor der ersten Gruppe, wie es ein Formular mit
spaltenloser Beschriftung tatsaechlich zeichnet. GDI/ClearType, echte
Windows-OCR, echte Engine.

**Was `Windows.Media.Ocr` daraus macht** (gemessen, Token fuer Token):

| gelesenes Token | |
|---|---|
| `Kartennummer:5555` | Label und erste Gruppe **verschmolzen** |
| `4444`, `3333` | die beiden mittleren Gruppen sauber |
| `1`, `1`, `1`, `1` | die letzte Gruppe **zerschnitten** in vier Einzelziffern |

Die Kartenregel der Engine startete aber nur bei einem Wort, das **ausschliesslich**
Ziffern enthaelt. Ein angeklebtes Wort war damit kein Kartenanfang - die Regel
griff **nie**.

### Die Messung, beidseitig

Der Vorher-Zustand wurde **durch Rueckbau des Commits und Neubau** hergestellt,
nicht durch Behauptung: `git checkout HEAD -- <vier Dateien>`, neu bauen,
messen, zurueckbauen, neu bauen, messen.

| Zustand | Regionen der ausgelieferten Engine | Ergebnis in der **geschriebenen** Datei |
|---|---|---|
| **Vorher** (HEAD) | **0** | die komplette Kartennummer **lesbar** - 142 Spalten lesbare Tinte in der PNG, die die App geschrieben hat |
| **Nachher** | **1** (`REDACT`, x=37..275) | **0** Spalten lesbare Tinte - die ganze Zeile ist geschwaerzt |

Der visuelle Nachweis liegt als Bild vor: `out_before/A_red_crop.png` zeigt
`Kartennummer:5555 4444 3333 1111` **im Klartext** in der geschwaerzten Datei,
`out_after/A_red_crop.png` zeigt dieselbe Zeile als **geschwarzen Balken**. Das
ist der Leck-Beweis und der Fix-Beweis in einem Bild.

### Kein Fehlalarm, keine neue Schwaerzung

Drei Kontrollszenen, **vorher und nachher gemessen**:

| Szene | Vorher | Nachher |
|---|---|---|
| getrennte Karte `Kartennummer: 5555 ...` | geschaerzt x=41..279 | **identisch** x=41..279 |
| 13-stellige EAN-13-Artikelnummer | geschaerzt x=36..238 (Token-Klassifikator, **nicht** die Kartenregel) | **identisch** |
| vierstelliger Betrag am Label | nichts geschaerzt, lesbar | **identisch** |

Die Karte wird also **nicht** ueberbehaupt: die getrennte Form schwaerzt
weiterhin nur die Ziffern, eine Artikelnummer weiterhin nicht ueber die
Kartenregel, ein vierstelliger Betrag weiterhin gar nicht.

### Der Code dahinter

`src/native/card_glue.{h,cpp}` - reine Zeichenkettenlogik, keine Win32- und
keine Netzwerk-DLLs, mit eigenem Selbsttest (`RunCardGlueSelfTest()`,
Rueckgabecode 24 im `--self-test`-Gate). Drei Funktionen:

- `ParseDigitRun` - ein Wort aus Ziffern und Bindestrichen, mit seinen
  gedruckten Gruppen (`4012-8888-8888-1881` -> `4012888888881881`, 4 4 4 4).
- `SplitGluedDigitRun` - trennt ein angeklebtes Label vom Ziffernlauf
  (`kartennummer:5555` -> `kartennummer:` / `5555`).
- `IsCardShape` - sechzehn Ziffern in Viererbloecken: die Gruppen werden
  **greedy** gelaufen, weil der Erkenner eine Gruppe zerschneidet und zwei
  verschmilzt. `{4,4,4,4}`, `{12,4}`, `{8,8}`, `{4,4,4,1,1,1,1}` sind Formen;
  `{16}`, `{4,4,4,5,1}` und `{2,4,4,4,2}` sind es nicht.

**Die Referenzseite zieht nach** (`src/pipeline/pii_patterns.py::klebte_ziffern`
mit `min_digits`, `src/pipeline/span_rules.py::_vierer_bloecke`): ein angeklebter
Lauf muss nicht mehr acht Ziffern tragen - **eine** angeklebte Gruppe reicht,
weil das Urteil ueber den ganzen Lauf faellt.

**Ehrliche Grenze:** klebt der Erkenner das Label an eine komplette Nummer
ohne Trenner (`Kartennummer:5555444433331111`), liest `Windows.Media.Ocr` das
ganze Feld als **ein unlesbares** Token (`U+FFFD`). Dann gibt es keine
Ziffern, die eine Regel fassen koennte - ein **Erkennungslimit**, keine
Regelluecke.

### Eine Behauptung im Kommentar, nachgemessen

`card_glue.cpp` begruendet `__declspec(noinline)` mit einem MSVC-Defekt
(19.52.37029): eine range-for, die einen Zaehler in einen Vektor schiebt,
liefert unter `/O2` und `/O1` **falschen** Code. Auf diesem Knoten
(14.52.37025) laesst sich der Defekt **nicht reproduzieren** - dieselbe
Quelle liefert mit und ohne das Attribut bei `/O1` und `/O2` das richtige
Ergebnis (Selbsttest rc=0 in allen vier Laeufen).

Das Attribut bleibt deshalb **als guenstige Versicherung**, nicht als
bewiesene Notwendigkeit: es kostet nichts Messbares, und bei falscher
Gruppengroesse waere das Urteil falsch. Der Kommentar sagt jetzt genau das,
statt eine Reproduktion zu behaupten, die dieser Knoten nicht liefert.

## Ergebnis 2: die drei Korpus-Gates teilen jetzt eine Vergleichstechnik

Jeder der drei Gates - Schreibachse (`app_capture_leak_suite`), Detektor-Achse
(`app_capture_detector_axis`) und ausgelieferte Engine
(`app_capture_native_benchmark`) - trug **seine eigene** Kopie der
Vergleichsprimitiven. Genau diese Dreifachkopie war die Ursache des
Diakritika-Fehlers aus Wave 5: drei Kopien sind drei Chancen zu driften.

- `benchmarks/app_capture_gatentechnik.py` (neu): die gemeinsamen Primitiven -
 /item-Wortnormen, Token- und Regions-Geometrie, die drei Match-Toleranzen,
  die Ortung eines Items, die Ziffernfragment-Regel. Die Gates arbeiten mit
  Regionen in zwei Formen (die `RedactionRegion`-Dataclass der Python-Gates,
  die Dicts des Diag-JSON der nativen Engine); die Helfer nehmen **beide** an.
- `benchmarks/app_capture_bewertung.py` (neu): das Urteil der ausgelieferten
  Engine - ein Zustand (`ENTFERNT`/`LECK`/`ZWEIFEL`/`UNLESBAR`) je Item.
- `benchmarks/app_capture_ink_gate.py`: die Tinte-Hilfen (eine Kopie statt
  zweier) plus die Brenn-Regionen der Schreibachse.

**Drei Toleranzen bleiben bewusst getrennt** und sind jetzt benannt statt
versteckt: `traeger` (Fehlalarme der Detektor-Achse, beide Richtungen, ab
sechs Zeichen), `traeger_einseitig` (Fehlalarme der ausgelieferten Engine,
eine Richtung, ab sechs Zeichen), `traeger_ohne_laengenschutz` (nur die Ortung
eines Teil-Wort-Items). Die strengere Regel findet mehr moegliche
Fehlalarme - keine darf eine andere ersetzen, ohne die Verdikte neu zu
messen.

**Der Split ist messbar verhaltensneutral.** Vorher/Nachher-Lauf desselben
Zustands:

| Gate | Vergleich |
|---|---|
| ClearType-Gate (JSON-Bericht) | **identisch** (ohne die schwankende `ocr_ms`-Zeit) |
| Leak-Suite (Ausgabe) | **byte-gleich** |

Dateigroessen: `app_capture_leak_suite.py` 332 -> 289,
`app_capture_detector_axis.py` 400 -> 265, `app_capture_native_benchmark.py`
451 -> 234 Zeilen.

**Ein echter Fehler fiel dabei auf:** das Verschieben von `brenn_regionen`
riss den `norm`-Import mit - `ruff` fand die undefinierte Name sofort. Der
Fund ist der Grund, warum der Split am **gruenen** Gate mit `ruff`, pytest
und einem Vorher/Nachher-Lauf der Verdikte gekoppelt war.

## Ergebnis 3: die Torture-Suite laeuft wieder

Die Suite baut ihr eigenes `bench_eval.exe` und braucht MSVC - auf den Knoten
der letzten beiden Wellen fehlte `cl.exe`, deshalb stand ihr Lauf aus und ihr
 dokumentierter Stand `93/93` war **nie neu gemessen**. Auf diesem Knoten:

- **93/93 Namenszeilen (100,0 %)**, **0 Lecks**, **0 Fehlalarme**, Exit 0.
- Der visuelle Nachweis liegt als Kontaktbogen vor:
  `build/bench_30/presentation_30_proof_grid.png` - alle 30 Muster mit
  geschwaerzten Namen, die vier echten Fehlalarm-Fallen (`P17`, `P24`, `P25`,
  `P26`) **unangetastet**.

## Befund: die Showcase-Abweichung ist die Windows-Build-Version, kein Rueckgang

`check_showcase_freshness.py` meldet **DRIFT** fuer alle vier oeffentlichen
Screenshots. Das ist **keine** Folge dieser Aenderung:

- Der Render **vor** der Aenderung (HEAD-Build) und der Render **nach** der
  Aenderung sind **byte-gleich** - alle vier PNGs. Die Aenderung fasst die
  Studio-Ansicht nicht an.
- Die Abweichung zu den committeten PNGs ist **Rasterisation**: 0,09 % bis
  1,00 % abweichende Pixel, heruntergebrochen auf 1/4 und 1/8 sind es
  **0,04 bis 0,26 Graustufen von 255** - das Layout ist identisch, nur die
  ClearType-Fransen des anderen Windows-Builds unterscheiden sich.
- Die committeten PNGs wurden laut Roadmap auf dem **Release-Knoten**
  neu erzeugt (dort 4/4 byte-gleich). Sie zu ueberschreiben wuerde die
  Release-Knoten-Herkunft zerstoeren und dort die Pruefung rot machen.

**Konsequenz:** `--update` wurde **nicht** ausgefuehrt. Die CI prueft
ohnehin nur `--render-only` (Renderer laeuft, alle vier PNGs in der
dokumentierten Groesse) - und das ist **PASS**. Wer die Screenshots auf
diesem Knoten neu erzeugt, muss die Aenderung auf dem Release-Knoten tun, auf
dem die Engine gebaut wird.

## Gemessen (nicht behauptet)

| Pruefung | Ergebnis |
|---|---|
| `python build_native.py` (MSVC 14.52.37025) | **Exit 0**, Selbsttest 8/8 |
| pytest (volle Suite) | **460 passed / 2 skipped** |
| ruff (ganzes Repo) | **All checks passed** |
| mypy | **Success: no issues found in 30 source files** |
| `check_public_hygiene.py` | **PASS**, 0 findings (Working Tree + volle History) |
| ClearType-Gate (ausgelieferte Engine) | **S16-S20 PASS**, `C6` PASS mit **0** Regionen, Exit 0 |
| `app_capture_leak_suite.py` | **0 Lecks, 0 Fehlalarme**, Exit 0, 4 Szenen `UNVOLLSTAENDIG` |
| `leak_check_suite.py` (Schreibpfad der Engine) | **PASS**, Exit 0, `1/31` brauchbare Zweit-OCR-Kontrolle |
| `presentation_30_torture_suite.py` | **93/93 (100,0 %)**, 0 Lecks, 0 Fehlalarme, Exit 0 |
| `check_showcase_freshness.py --render-only` | **PASS** (4/4 in der dokumentierten Groesse) |
| `check_showcase_freshness.py` (Byte-Vergleich) | **DRIFT** - als Build-Version erklaert, s. o. |
| `release_readiness.py` | **NO-GO**: Working Tree (behoben durch diesen Commit) + Showcase-Byte-Vergleich; alle uebrigen Checks PASS |
| Angeklebte Karte, vorher/nachher | **0 Regionen / 142 Spalten lesbar** -> **1 Region / 0 Spalten lesbar** |
| Showcase-Render vorher/nachher | **byte-gleich** (alle vier PNGs) |

## Ehrliche Grenzen und offene Punkte

1. **`release_readiness.py` bleibt auf diesem Knoten NO-GO.** Zwei Punkte: der
   Working Tree (durch diesen Commit behoben) und der Showcase-Byte-Vergleich
   (Build-Version, s. o.). **Der `v3.1.0`-Tag bleibt ein Owner-Schritt** nach
   Tangos Go (`docs/RELEASE-CHECKLIST.md`) - hier wurde kein Tag gesetzt, kein
   Deploy gemacht und nichts veroeffentlicht.
2. **Die Szene `Kartennummer:5555444433331111` ohne jeden Trenner** bleibt
   unlesbar - nicht geschwaerzt, weil `Windows.Media.Ocr` das ganze Feld als
   ein unlesbares Token liest. Kein Regelproblem, ein Erkennungslimit.
3. **Die 30 `void`-Szenen des Leak-Gates** bleiben `void` - das ONNX-Frontend
   liest auf diesen 1920-px-Szenen praktisch nichts. Unveraendert, und keine
   Folge dieser Welle.
4. **Vier Szenen bleiben `UNVOLLSTAENDIG`**, weil das ONNX-Frontend Items nicht
   als Ganzes liest (`Anja Schroe der`, `Tomasz Wisniewski`, die Mailboxen,
   `kenan.yilmaz@musterfirma.example`). Ehrlich als `UNLESBAR` gemeldet, nicht
   als sauber zertifiziert.
5. **Keine native Paritaet fuer den 15-stelligen Amex-Lauf** wurde neu
   gemessen - die Regel deckt ihn ueber die Form ab (`{12,4}` ist eine Form),
   der Test `test_glued_amex` laeuft ueber `bench_eval.exe`, aber nicht
   ueber eine gerenderte Szene.
6. **Kein weiterer Modul-Split.** `presentation_30_torture_suite.py` (799),
   `train_seed_knowledge.py` (1047), `apps_leak.py` (345) und
   `src/pipeline/ui_vocabulary.py` (1040) stehen weiterhin ueber 300 Zeilen.
   Sie sind **nicht** die vom Wave-Handover benannten Anlaesse, und ein
   Split eines gruenen Gates gehoert nicht in eine Welle, die ein echtes Leck
   schliesst. Der dritte benannte Anlass (`pii_classifier.py`, 345 Zeilen,
   Kern der Erkennung) wurde bewusst **nicht** angefasst - ein Split im
   herzstueck des Klassifikators waere ein Risiko ohne Ertrag.

## Nachtrag: PR-Readiness auf diesem Stand (2026-12-07)

Der Branch `fleet/job-mxd1hn26-dcbd28` setzt auf dieser Abnahme auf. Vier ihrer
Aussagen sind dadurch ueberholt oder erweitert; alles Weitere steht im Handover
(`docs/wave-6-privateshot-studio.md`).

- **Punkt 6 (kein weiterer Modul-Split) gilt fuer die Torture-Suite nicht mehr.**
  `presentation_30_torture_suite.py` ist ein Eingang von 118 Zeilen vor dem Paket
  `benchmarks/torture/` (groesstes Modul 209), verhaltensneutral gemessen: vor
  und nach dem Split **93/93, 0 Fehlalarme, 0 Lecks**.
- **Die Klebe-Regel der Karte gilt jetzt fuer jede Beschriftung**
  (`src/native/label_glue.{h,cpp}`, Selbsttest 25), und ein Geheimwert hinter
  seiner Beschriftung wird geschwaerzt (`src/native/label_value.{h,cpp}`,
  Selbsttest 26).
- **Die Bildseite `docs/wave-6-card-glue-proof/README.md` nennt ihre vier PNGs
  jetzt richtig:** sie liegen nicht im Repository. Die Messung oben bleibt, wie
  sie war.
- **Die sechs Szenen dieser Gates sind gegen `6642ca8` unveraendert:** gleiche
  Tokens, gleiche Regionen auf `S16`-`S20` und `C6`, im Token- wie im Bild-Pfad.

Die Punkte 2 (Karte ohne jeden Trenner), 3 (30 `void`), 4 (vier
`UNVOLLSTAENDIG`) und 5 (Amex am gerenderten Lauf) gelten weiter. Der
Showcase-`DRIFT` ist auf diesem Knoten derselbe (viermal), `--render-only` PASS.
