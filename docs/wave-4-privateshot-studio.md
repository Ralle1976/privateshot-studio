# Wave 4 Handover - privateshot-studio

Job: `job-mxce1z1i-57ecd3` ([Wave 4: Roadmap-Feature & Umsetzung]) | Branch:
`fleet/job-mxce1z1i-57ecd3` | PR: #9 (merge-faehig; Merge und Tag bleiben
Owner-Schritte gemaess `docs/RELEASE-CHECKLIST.md`)

## Ergebnis: die Datenschutz-Gates sind eine CI-Dauerwache

Der Windows-ClearType-Benchmark der ausgelieferten Engine
(`benchmarks/app_capture_native_benchmark.py`) und das Korpus-Gate ueber
Schreibpfad und Detektor-Achse (`benchmarks/app_capture_leak_suite.py`)
waren Einmal-Messungen auf einem Knoten. Sie laufen jetzt als **harte Gates**
im `windows-latest`-Job der CI auf jedem Push und jedem Pull Request
(`.github/workflows/ci.yml`), direkt hinter der pytest-Suite:

- **ClearType engine gate:** die frisch gebaute `PrivateShot.exe` liest,
  detektiert und brennt die GDI-/ClearType-Render (S16-S20, Kontrollszene
  C6 muss 0 Regionen liefern).
- **Korpus-Gate:** positiver OCR-Kontrolllauf pro Item, Burn ueber den
  echten Python-Schreibpfad (RAM-Nullung verifiziert), Pixel-Zerstoerungs-
  Gate, danach die Detektor-Achse (echter Klassifikator erzeugt die
  Regionen).
- **Failure-Evidence:** ein rotes Gate laedt Szenen-Render und Diag-JSONs
  als Artefakt (14 Tage) hoch - die Diagnose braucht keinen lokalen
  Windows-Knoten. Gruene Laeufe laden nichts hoch.

Die Exit-Semantik bleibt ehrlich: `UNVOLLSTAENDIG` (Items, die die OCR
nicht lesen kann, z. B. der farbige API-Token in S16) bleibt Exit 0; ein
echtes Leck oder ein Fehlalarm macht den Job rot.

## Erste Runner-Laeufe (gemessen, nicht behauptet)

- **Run 47708331806** (vor dem Encoding-Fix): das native Gate ist auf dem
  GitHub-Runner **GRUEN** - S17/S18/S19/S20 PASS mit 5/8/9/4 Regionen
  (deckungsgleich mit den Regionenzahlen des Release-Knotens), C6 PASS
  mit 0 Regionen und 0 Fehlalarmen, S16 UNVOLLSTAENDIG (farbiger
  API-Token, gleiche Ursache wie auf dem Release-Knoten), Laufzeit ~11 s.
  Das ONNX-Korpus-Gate starb danach am Console-Encoding (siehe Fix).
- **Run 47709265769** (nach dem Fix, Commit `72331e0`): **komplett GRUEN**
  (beide Jobs, ~6m43s). Korpus-Gate: 0 Lecks, 0 Pixel-Gate-Fehler,
  RAM-Nullung verifiziert; Detektor-Achse 0 Lecks, 0 Fehlalarme; die vier
  bekannten ONNX-Leselimits (S16 Token, S18 drei Items, S19/S20 je ein
  Item) liegen sauber im dokumentierten UNLESBAR-Toleranzpfad. Der
  native Lauf liest dieselben Diakritika-Namen und entfernt sie - genau
  dafuer existiert dieses Gate neben dem ONNX-Stand-in.

### Verifizierter Portabilitaets-Fix unterwegs: cp1252

Der erste Runner-Lauf starb an `UnicodeEncodeError: 'charmap' codec can't
encode character '\u015b'` - der windows-latest-Runner leitet stdout durch
cp1252, und die Per-Item-Berichte drucken die erfundenen Korpus-Namen mit
Diakritika. Der Absturz kam **nach** den Messungen; das Gate hatte sie
bereits bestanden. Beide Suiten stellen stdout/stderr jetzt beim Start auf
UTF-8 mit Ersatzzeichen um (`stelle_utf8_konsole`), so dass jede Konsole,
die ein Zeichen nicht darstellen kann, degradiert statt das Gate zu
toeten. Beweis: der gleiche Druck unter erzwungenem `PYTHONIOENCODING=
cp1252` laeuft ohne Fehler durch.

## Warum diese Welle (Ledger-Abgleich)

- Roadmap-Ledger, fehlende Kernfunktionen: v3.1.0-Tag = `waiting_go`
  (Owner-Schritt, rote Linie fuer Agenten), **CI-Dauerwache = der
  unblockierte Pflicht-Meilenstein**, Sub-Token-Dateinamen und
  Diakritika-Stabilitaet = spaetere Welle (Auftrags-Scoping).
- Roadmap `Next (v3.1.x)` "Corpus in Windows CI": der offene Teil
  ("running it automatically in the GitHub Actions Windows runner on
  every push") ist damit geliefert.
- Issue #5: der Automatisierungs-Anteil ("Automated check asserts 0
  leaked tokens ... on every push") ist damit verankert.

## EGM & Reflexion (kurz, 4 Linsen)

- **Produktleiter:** die Benchmark-Aussage gegenueber
  ShareX/Greenshot-Datenschutz-Edition ist nur haltbar, wenn sie auf
  jedem Commit neu bewiesen wird - die Wache ist die Invariante.
- **Architekt:** keine neuen Engine-Teile; beide Suiten sind bereits
  selbst-gatend (Exit-Codes gelesen und verifiziert). Gates im
  existierenden windows-Job nach dem Build, Evidence nur bei Rot.
- **Blind-Spots:** Runner-vs-Release-Knoten ClearType-Varianz (Gate-
  Semantik ist maschinenunabhaengig, die PASS/UNVOLLSTAENDIG-Aufteilung
  nicht - heute deckungsgleich, Garantie gibt es keine), OCR-
  Verfuegbarkeit auf Server-Runnern (empirisch GRUEN; die Engine faellt
  auf en-US zurueck, falls kein de-DE-Pack da ist), cp1252 (gefunden und
  gefixt).
- **Advocatus Diaboli:** "CI-Edit ist Meta-Arbeit" - nein, es ist die im
  Ledger explizit gelistete fehlende Kernfunktion; der Beweis ist der
  gruene Runner-Lauf mit Messzahlen, nicht die YAML-Zeilen.

## Gates (ehrlich, auf diesem Branch verifiziert)

- Workflow-YAML validiert; `scripts/check_public_hygiene.py` PASS (Baum
  + volle Historie).
- `ruff check benchmarks/` sauber (beide geaenderten Dateien).
- CI Run 47709265769: Hygiene/Ruff/Mypy GRUEN; Windows-Job GRUEN inkl.
  pytest-Suite, beider Gates, Showcase-Smoke und Firewall-Test.
- Encoding-Guard unter erzwungenem cp1252 funktional bewiesen.

## Grenzen und Hinweise

- **Die Wache haengt bewusst NICHT an der Firewall-Outbound-Block-Regel**
  des letzten Schritts: falls `Windows.Media.Ocr` beim Erststart
  Sprachressourcen anfasst, wuerde das Kopplung ein falsches Rot
  erzeugen. Den Gate-Lauf zusaetzlich unter Block zu messen ist eine
  saubere Folge-Idee, sobald einige grune Laeufe historisch vorliegen.
- **Runner-ClearType ist maschinenabhaengig:** die Regionenzahlen sind
  heute mit dem Release-Knoten identisch; die Wache beweist die Gate-
  Semantik (Glyphen zerstoert, kein Fehlalarm, C6 leer), nicht die
  Byte-Identitaet der Render.
- **File-Size-Governance:** beide Benchmark-Skripte liegen ueber 300
  Zeilen (durch den ~10-Zeilen-Guard leicht gewachsen) - bewusst nicht
  in dieser Welle gesplittet (Verifikationspfad-Vorrang, wie in Wave 3);
  der Split ist der benannte naechste Anlass.
- Unverändert offen (spaetere Wellen laut Scoping): Namen in Dateinamen
  (Sub-Token-Region), farbiger API-Token in S16 (Engine-Limit),
  Diakritika-Stabilitaet des ONNX-Frontends (der native Lauf liest sie).
- Owner-Schritte zum v3.1.0-Tag stehen unverändert in
  `docs/RELEASE-CHECKLIST.md`; diese Welle beruehrt sie nicht.

---

# Wave 4 (zweiter Teil) - PR-Readiness & Uebergabe

Job: `job-mxcge14x-5fbb6c` ([Wave 4: PR-Readiness & Wave-Handover]) | Branch:
`fleet/job-mxcge14x-5fbb6c` | Commit: `66339ff` | Merge-Ziel: `main`
(kein Auto-Merge, kein Auto-Publish, kein Tag — das sind Owner-Schritte
gemaess `docs/RELEASE-CHECKLIST.md`).

## Ergebnis: ein Name im Dateinamen wird geschwaerzt

`Bewerbung_Anna-Lena_Fuchs.pdf` ist fuer die OCR **ein Wort**; die Region
arbeitet auf ganzen Woertern. Der Name blieb damit lesbar — laut Roadmap
"Next (v3.1.x)" das **einzige** personenbezogene Datum, das das Release im
Klartext laesst. Gemessen im nativen Diagnose-Lauf von `S18`: das OCR liefert
**ein** Token (206x13 px) fuer den ganzen Dateinamen, die Engine lieferte
dafuer keine Region.

Neu ist eine **Sub-Token-Region** in zwei unabhaengigen Teilen:

- **Die Regel** (`DetectFileNameName`, nativ + Referenz): das Wort wird an `_`
  getrennt, die Dateiendung abgeschnitten, jeder Teil mit den **eigenen**
  Namensformen der Engine geprueft (`IsNameShapeWord`). Zwei aufeinanderfolgende
  namensfoermige Teile ergeben einen Namen. Die Dokumentwoerter sind bereits
  ausgeschlossen ("Bewerbung"/"Kundenliste" ueber die abstrakten Endungen `ung`
  und `liste`, "Vertrieb" ueber die UI-Stoppwortliste) — ein Dateiname **ohne**
  Name erzeugt keine Region.
- **Die Geometrie** (`FindSeparatorBars`): die Engine hat keine Font-Metriken,
  also kommt die Position aus den **Pixeln**. Ein Unterstrich ist ein
  waagerechter Balken unter der Grundlinie; ein Balken ist nur ein Trenner,
  wenn die Spalten **darueber** tuschefrei sind — so wird der Abstrich eines
  "g" oder "p" nicht zum Trenner.

### Gemessen, nicht behauptet

| Groesse | Wert | Quelle |
|---|---|---|
| Sub-Token-Region `Anna-Lena_Fuchs` | x=815 | nativer ClearType-Lauf (`S18`) |
| Erwartete Position (GDI-Praefixbreite) | x=815 | dieselbe Text-Engine, die das Blatt zeichnet |
| Sub-Token-Region `Anja_Schroeder` | x=817 | nativer ClearType-Lauf (`S18`) |
| Erwartete Position | x=817 | GDI-Messung |
| `S18` im nativen Gate | **PASS**, 10 Regionen, 0 Fehlalarme | `app_capture_native_benchmark.py` |
| Kontrollszene `C6` | **PASS**, 0 Regionen | dasselbe Gate |

Die beiden Grenzen sind damit **pixelgenau**, nicht geschaetzt.

### Der Dateiname bleibt lesbar

Eine Sub-Token-Region hat **keinen 4-px-Rand und kein Tinte-Wachstum**
(`PS_Region.sub_token`). Beides wuerde ueber den Trenner in den Dateinamen
hineinwachsen. Das Korpus prueft das als Fehlalarm-Kontrolle: der Praefix
"Bewerbung_" muss lesbar bleiben.

### Beide Seiten scheitern sicher

Stimmen die Balken im Bild nicht mit den Unterstrichen im Text ueberein, ist
die Position **nicht beweisbar** — dann schwärzt die Engine das **ganze Wort**.
Zu viel schwärzen ist ein kosmetischer Verlust, ein lesbarer Name ist ein
Datenleck.

## Gates (ehrlich, auf diesem Branch verifiziert)

- `python -m pytest tests/ -q`: **401 passed, 1 skipped** (der Skip ist das
  optionale d1-2B-Modell).
- `python -m ruff check .`: **All checks passed**.
- `python -m mypy`: **Success, 28 Dateien**.
- `python scripts/check_public_hygiene.py`: **0 findings** (Baum + volle Historie).
- `python build_native.py`: Build gruen, **8/8 native Selbsttests** gruen
  (inkl. des neuen `RunFileNameNameSelfTest()`).
- `python benchmarks/app_capture_native_benchmark.py`: `S17`/`S18`/`S19`/`S20`
  **PASS**, `C6` **PASS mit 0 Regionen**, `S16` **UNVOLLSTAENDIG** (der farbige
  API-Token — das bekannte OCR-Limit, unveraendert).
- `python benchmarks/app_capture_leak_suite.py`: **0 Lecks, 0 Fehlalarme**; die
  beiden neuen Items liegen im dokumentierten UNLESBAR-Toleranzpfad, weil das
  ONNX-Frontend die Dateinamen nicht lesen kann (es liest
  `Baverbung/nna-Lena_Fuchs.pdf`) — die native Engine liest sie.

### Eine Abweichung, die nicht diese Welle verursacht hat

`scripts/release_readiness.py` meldet **NO-GO**, und zwar **allein** am
Showcase-Vergleich ("Showcase matches the binary"). Das ist **maschinenabhaengig
und vorbestehend**: derselbe Check schlaegt auf dem Vorgänger-Commit `efdd752`
(ohne diese Aenderung) mit derselben Abweichung fehl — alle vier Showcase-PNGs
driften, auch die beiden, die mit dem Detektor nichts zu tun haben
(Color-Picker, Knowledge Hub). Die eingecheckten PNGs stammen vom
**Release-Knoten**; dieser Knoten rasterisiert ClearType anders. Die
Release-Notiz nennt das bereits: "If the UI did not change, the render came from
another Windows build". Auf dem Release-Knoten ist der Vergleich byteweise
identisch (4/4, Wave 4 Teil 1).

## Konkrete Restluecken fuer Wave 5

1. **Die Dateiendung hinter dem Namen wird mitgeschwaerzt.** Ohne Font-Metriken
   laesst sich der Punkt vor `.pdf` nicht lokalisieren; die Region endet am
   Wortende. Naechster Ansatz: eine GDI-Messung der Endung im *geschaetzten*
   Font (Schriftgroesse per Breite des ganzen Wortes) plus **Ink-Wachstum nur
   nach links**, oder ein eigener Trenner-Detektor fuer den Endungspunkt.
   **Wichtig:** der Punkt liegt in derselben Zeile wie der Name, deshalb darf
   das Wachstum dort **nicht** ueber den Punkt hinauslaufen.
2. **Nur der Unterstrich traegt die Regel.** `Bewerbung-Anna-Lena-Fuchs.pdf`
   (Trenner `-`) wird heute nicht erkannt: der Bindestrich liegt auf halber
   Hoehe und ist damit nicht vom Buchstabenkreuzstab einer "e" zu trennen.
   Naechster Ansatz: eine eigene Zeilen-Band-Analyse (Bindestrich vs. "e"-Querstrich)
   oder eine Beschraenkung auf Dateinamen mit `_` als dokumentierter Regel.
3. **Die Detektor-Achse der Python-Referenz kann die Regel nicht messen.** Das
   ONNX-Frontend liest die Dateinamen nicht (`Baverbung/nna-Lena_Fuchs.pdf`),
   also bleibt das Item im UNLESBAR-Toleranzpfad; der native Gate ist die
   Messung. Fuer die Paritaet fehlt ein **Kunst-Szenario**, dessen Dateiname
   das ONNX-Frontend sauber liest.
4. **Der native Selbsttest deckt die Regel mit der echten Namensform ab, die
   Geometrie aber nur mit einem synthetischen Bild.** Ein Corpus-Szenario mit
   einem Dateinamen **ohne** Descender (z. B. `Kundenliste_Anna_Schroeder.csv`)
   wuerde den Trennerpfad gegen das echte Rendering beweisen.
5. **Die Detektor-Achse braucht die Box-Pruefung fuer `teil`-Items.** Sie nutzt
   heute noch die Textsuche; die `teil`-Items der Python-Referenz werden
   deshalb als UNLESBAR gefuehrt, nicht als ENTFERNT — der native Gate
   prueft die Box bereits (`deckt_teil`).
6. **Grosste Dateien im Repo (File-Size-Governance):**
   `src/native/privateshot_inference.cpp` (~11.8k Zeilen),
   `benchmarks/app_capture_native_benchmark.py` (~390),
   `src/pipeline/pii_classifier.py` (~315), `src/pipeline/ocr_engine.py` (~353),
   `benchmarks/testkorpus/apps_leak.py` (~330), `build_native.py` (~380).
   Der naechste passende Anlass ist jeweils benannt.
7. **Owner-Schritte zum v3.1.0-Tag bleiben unveraendert** in
   `docs/RELEASE-CHECKLIST.md`: Merge, bauen und pruefen, den **gemergten**
   Commit als `v3.1.0` taggen, veroeffentlichen und im Release-Text `v3.0.0`
   als unsicher benennen (der Tag traegt die Export-Zweifelsfall-Gate, das
   Tinte-Wachstum und die IP-Schutzebene nicht).
