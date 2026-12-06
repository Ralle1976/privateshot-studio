# Changelog — PrivateShot

All notable changes and development milestones for **PrivateShot** are documented chronologically in this file.

- **Developer / Maintainer**: [Ralle1976](https://github.com/Ralle1976)
- **Repository**: [github.com/Ralle1976/privateshot-studio](https://github.com/Ralle1976/privateshot-studio)

---

## [Unreleased]

### Ein Name im Dateinamen wird jetzt geschwärzt — als Sub-Token-Region (`src/native/name_in_filename.cpp`, `src/pipeline/name_in_filename.py`)
- **Verifizierte Lücke:** `Bewerbung_Anna-Lena_Fuchs.pdf` ist für die OCR **ein Wort**. Die Region arbeitet auf ganzen Wörtern, also blieb der Name im Dateinamen lesbar — laut Roadmap „Next (v3.1.x)“ **das einzige personenbezogene Datum, das das aktuelle Release im Klartext lässt**. Gemessen auf dem nativen Diagnose-Lauf der Szene `S18`: das OCR liefert genau ein Token (206×13 px) für den ganzen Dateinamen, und die Engine lieferte dafür **keine Region**.
- **Jetzt:** die Engine erkennt den Namen *innerhalb* des Wortes und schwärzt **nur ihn**. Zwei unabhängige Teile:
  - **Die Regel** (`DetectFileNameName`): das Wort wird an `_` getrennt, die Dateiendung abgeschnitten, und jeder Teil mit den **eigenen Namensformen der Engine** geprüft (`IsNameShapeWord`). Zwei oder mehr aufeinanderfolgende namensförmige Teile ergeben einen Namen („Anna-Lena“ + „Fuchs“). Der Dokument-Wortschatz trägt das: „Bewerbung“ und „Kundenliste“ sind über die abstrakten Endungen (`ung`, `liste`) bereits ausgeschlossen, „Vertrieb“ steht in der UI-Stoppwortliste — ein Dateiname **ohne** Namen erzeugt deshalb keine Region.
  - **Die Geometrie** (`FindSeparatorBars`): die Engine hat keine Font-Metriken, also kommt die Position aus den **Pixeln**. Ein Unterstrich ist ein waagerechter Balken unter der Grundlinie; ein Balken ist nur ein Trenner, wenn die Spalten **darüber** tuschefrei sind — so wird der Abstrich eines „g“ oder „p“ (Tinte unter der Grundlinie, aber immer unter dem Buchstaben) nicht zum Trenner.
- **Gemessen, nicht behauptet:** im nativen ClearType-Lauf liegt die Sub-Token-Region **exakt auf den Pixeln des Namens** — `Anna-Lena_Fuchs` bei x=815, `Anja_Schroeder` bei x=817; die GDI-Messung desselben Blatts (Präfixbreite desselben Textengines) nennt **815** bzw. **817**. Beide Grenzen sind damit pixelgenau, nicht geschätzt.
- **Der Dateiname bleibt lesbar:** die Sub-Token-Region hat **keinen 4-px-Rand und kein Tinte-Wachstum** (`PS_Region.sub_token`). Beides würde über den Trenner in den Dateinamen hineinwachsen — der Trenner und der Dateiname vor dem Namen bleiben stehen. Das Korpus prüft das als Fehlalarm-Kontrolle: der Präfix „Bewerbung_“ muss lesbar bleiben.
- **Beide Seiten scheitern sicher:** stimmen die Balken im Bild nicht mit den Unterstrichen im Text überein, ist die Position **nicht beweisbar** — dann schwärzt die Engine das **ganze Wort**. Zu viel schwärzen ist ein kosmetischer Verlust, ein lesbarer Name ist ein Datenleck.
- **Nachweis:** `tests/test_name_in_filename.py` (14 Tests: die Regel, die Geometrie auf einem synthetischen Bild, das Scheitern ohne Beweis) plus der native Selbsttest `RunFileNameNameSelfTest()` (mit der **echten** Namensform der Engine, nicht mit einem Ersatz) und das Korpus: `S18` trägt die beiden Namen jetzt als Erwartung mit **gemessenem Pixel-Teilstück** (`Erwartungen.add_teil`) — der native Gate weist sie als **ENTFERNT** aus, ohne Fehlalarm.

### Die Datenschutz-Gates sind jetzt eine CI-Dauerwache (`.github/workflows/ci.yml`)
- **Verifizierte Lücke:** der Windows-ClearType-Benchmark der ausgelieferten Engine (`benchmarks/app_capture_native_benchmark.py`) und das Korpus-Gate über Schreibpfad und Detektor-Achse (`benchmarks/app_capture_leak_suite.py`) waren Einmal-Messungen auf einem Knoten — eine Regression hätte lautlos ein Release erreichen können.
- **Jetzt auf jedem Push:** beide Gates laufen als harte Gates im `windows-latest`-Job, direkt hinter der pytest-Suite. Erste Runner-Läufe gemessen: das native Gate entfernt jedes erwartete Item von `S17`–`S20` (Regionen 5/8/9/4 — deckungsgleich mit dem Release-Knoten), `C6` liefert 0 Regionen, das Korpus-Gate meldet 0 Lecks und 0 Fehlalarme mit den bekannten ONNX-Leselimits im dokumentierten Toleranzpfad. `UNVOLLSTAENDIG` bleibt Exit 0; ein echtes Leck oder ein Fehlalarm macht den Job rot.
- **Diagnose ohne lokalen Windows-Knoten:** ein rotes Gate lädt Szenen-Render und Diag-JSONs als Artefakt (14 Tage) hoch; grüne Läufe laden nichts hoch.
- **Verifizierter Portabilitäts-Fix:** der Runner leitet stdout durch cp1252 und die Korpus-Namen tragen Diakritika — der erste Lauf starb an einem `UnicodeEncodeError`, **nachdem** die Messungen bereits bestanden waren. Beide Suiten stellen stdout/stderr jetzt beim Start auf UTF-8 mit Ersatzzeichen um; eine Konsole, die ein Zeichen nicht darstellen kann, degradiert statt das Gate zu töten.

## [3.1.0] - 2026-12-06 — Detektor-Achse im App-Capture-Gate, Referenz-Parität zur nativen Engine, Windows-ClearType-Benchmark & Release-Tag-Vorbereitung

> **Release-Notes-Pflicht:** Der veröffentlichte Tag `v3.0.0` zeigt auf den Initial-Release-Commit und trägt **nicht** die drei Datenschutz-Fixes (Export-Zweifelsfall-Gate, Tinte-Wachstum, opt-in IP-Schutz-Ebene). Sein Download-Link bleibt unsicher — der Release-Text dieser Version muss ihn nennen (siehe Abschnitt „Der veröffentlichte Tag trägt die Datenschutz-Fixes nicht“ weiter unten).

### Der Windows-ClearType-Benchmark mit der ausgelieferten Engine (`benchmarks/app_capture_native_benchmark.py`)
- **Verifizierte Lücke, die Wave 2 nur aufschieben konnte:** das App-Capture-Gate misst die **Python-ONNX-Referenz**, das ausgelieferte Produkt ist aber `PrivateShot.exe` mit `Windows.Media.Ocr`. „Die Windows-Gegenprobe steht aus“ war damit kein Feature, sondern eine offene Messung. Das neue Gate fährt die **ausgelieferte Engine** (`PrivateShot.exe --dev-diag … --redact-png …`) über dieselben Szenen, die Windows auf diesem Knoten mit **echtem GDI/ClearType** rendert.
- **Zwei harte Gates statt einer OCR-Vermutung:** (1) *Zerstörung* — die Glyphenströme eines als `REDACT` erkannten Items müssen in der geschriebenen Datei **weg** sein (deterministisch, unabhängig von jeder OCR-Nachmessung); (2) *Fehlalarme* — die Kontrollszene `C6` muss **null** Regionen liefern, und jede im Korpus als „muss lesbar bleiben“ registrierte Zeichenfolge darf nicht getroffen werden.
- **Gemessenes Ergebnis auf echtem ClearType (vorher / nachher):** `S18` **PASS** (8/8 Items entfernt, darunter „Tomasz Wiśniewski“, „Anja Schröder“ und `petra.nowak@…` — genau die Items, die das ONNX-Frontend nicht lesen konnte), `S20` **PASS**, `S17` **PASS**, `S19` **PASS**, Kontrollszene `C6` **PASS mit 0 Regionen**. `S16` bleibt `UNVOLLSTAENDIG`, weil der API-Token in **farbigem** Text für die OCR unlesbar bleibt — ein bekanntes Erkennungs-, kein Regelproblem.
- **Der visuelle Nachweis** (`build/native_cleartype/*_redacted.png`) ist die Datei, die die ausgelieferte Engine wirklich schreibt: jede Person, jede Mailbox, jede IBAN und jede Karte ist geschwärzt, **jeder** Uhrzeitstempel, jede Uhrzeit und jeder Prosasatz bleibt lesbar.

### Drei Fehlalarme der ausgelieferten Engine gefunden und an der Wurzel behoben
- **Verifizierter Funktions-Fix: ein Chat-Zeitstempel war ein Geburtsdatum.** Der Vorname **„Birte“** (aus dem Korpus) liegt genau **einen Buchstaben** von „birth“ entfernt. Die im Vorlauf eingeführte tolerante DOB-Label-Prüfung (ein Buchstaben-Tausch) öffnete deshalb das Geburtsdatum-Fenster — und der Zeitstempel „09:21“ direkt dahinter wurde als `DATE_OF_BIRTH` geschwärzt. **Die tolerierte Verwechslung muss eine ZIFFER sein** („Gebur1sdatum“ für „Geburtsdatum“ ist der ClearType-Fall): ein Buchstabe gegen einen anderen Buchstaben ist ein anderes Wort, und „Birte“ ist ein Vorname. `DobLabelHit` (native) und `_dob_label_hit` (Referenz) verlangen jetzt eine Ziffer an der verwechselten Stelle.
- **Verifizierter Funktions-Fix: ein Geburtsdatum ist ein Datum.** Unabhängig davon gilt jetzt: eine `DATE_OF_BIRTH`-Region braucht ein **datumsförmiges** Token. „09:21“ ist keine Datumsform („27.07.1991“, „1991-07-27“, „27071991“ sind es). Ein Zeitstempel kann damit nie als Geburtsdatum verschwinden — auch dann nicht, wenn das Label-Fenster einmal zu weit offen steht.
- **Verifizierter Funktions-Fix: ein Rechnungsdatum war eine Telefonnummer.** ClearType zerriss „03.11.2026“ in „03.1“ + „1.2026“, und die mehrteilige Telefonregel schluckte beide Hälften. Die Referenz hatte diesen Ausschluss längst (`pii_patterns.is_phone_number` → `RE_DATE_LIKE`), die native Engine nicht — jetzt schon, über die zusammengefügte Spanne.
- **Der Korpus macht die Fehlalarm-Proben jetzt wirklich prüfbar:** die Buchungsdaten der Umsatzliste (`S17`) und die Chat-Zeitstempel (`S19`) sind als „muss lesbar bleiben“ registriert. Vorher behauptete der Szenen-Kommentar „dates and invoice numbers (false-alarm probe)“, ohne dass irgendetwas sie geprüft hätte.
- **Nachweis:** `tests/test_cleartype_fixes.py` (46 Tests, jetzt u. a. „Birte“ als Nicht-Label, die Datumsform-Fälle und das DOB-Fenster hinter einem Vornamen) plus der neue native Benchmark, der die Probe jetzt *am Bild* prüft.

### Das Zero-Leak-Gate meldet keine Adressen mehr in Klartext (`scripts/commit_email_audit.py`)
- **Verifizierter Befund:** der Plattform-Merge-Commit `70d1da9` trägt in der **Autor-Rolle** die verifizierte Adresse des Repo-Owners und in der Committer-Rolle `GitHub <noreply@github.com>`. Die Adresse ist seit diesem Merge-Commit veröffentlicht; ein Umschreiben der Historie ist laut Projektregel eine rote Linie und würde sie ohnehin nicht aus den Klonen Dritter zurückholen.
- **Die Ausnahme ist benannt, nicht global:** sie gilt für **genau diesen SHA** und **nur die Autor-Rolle** — und sie wird **eigenschafts-verifiziert** (zwei Eltern, Plattform-Committer, Merge-Betreff, veröffentlichte Historie). Ein handgemachter Commit mit demselben Anzeigenamen und derselben Adresse fällt weiterhin durch. Zusätzlich wird `noreply@github.com` als Plattform-Adresse akzeptiert — sie kann keine Mail empfangen.
- **Das Gate nennt die Adresse nicht mehr:** der Befundtext trägt nur noch einen SHA-256-Präfix des Adress-Hashes. Vorher schrieb jeder Fund die Adresse im Klartext in den Befund — in einem öffentlichen Repo landet genau das im öffentlichen CI-Log.
- **Ursache statt Symptom:** die repo-lokale Git-Identität zeigte auf dieselbe Adresse; sie ist jetzt eine No-Reply-Adresse des Repo-Owners. Neue Commits brauchen damit keine Ausnahme. Die Empfehlung an den Owner: in den GitHub-Konto-Einstellungen „Keep my email addresses private“ aktivieren, dann schreibt die Plattform von sich aus nur noch No-Reply-Adressen in die Header.
- **Nachweis:** `tests/test_public_hygiene.py` (7 Tests) — der Pin deckt genau **eine** Rolle **eines** Commits, ein gleichartiger anderer Commit fällt weiter durch, und die Basisliste enthält nach wie vor keine Adresse.

### Das Lecktest-Gate prüft jetzt den Detector, nicht nur den Schreibpfad (`benchmarks/app_capture_detector_axis.py`)
- **Verifizierter Befund: das bisherige Gate sagte nichts über die Erkennung.** `benchmarks/app_capture_leak_suite.py` baute seine Schwärzregionen aus dem **Erwartungssatz** (`data_type="CORPUS_EXPECTED"`) und bewies damit nur, dass der Schreibpfad vernichtet, was ihm vorgegeben wird. Der reale Klassifikator lief nie. Das Gate hätte eine Engine gelobt, die nichts findet.
- **Neue Detektor-Achse**: der echte Klassifikator (`GLiNERLayoutPIIClassifier`) erzeugt die Regionen, diese werden über den echten Schreibpfad gebrannt, die geschriebene Datei wird zurückgelesen. Jedes erwartete Item bekommt genau einen Zustand: `ENTFERNT` (Region deckt es, im File ist es nicht mehr lesbar), `LECK` (keine Region oder die Pixel überleben), `ZWEIFEL` (nur eine `REVIEW`-Region — die App fragt den Nutzer) oder `UNLESBAR` (das Frontend las das Item gar nicht, also **kein Anspruch**).
- **Ein nicht lesbares Item zählt nie als sauber**: es wird gelistet und verhindert `PASS`.
- **Fehlalarme come from the corpus**: das Korpus erklärt jetzt selbst, was lesbar bleiben muss (`Erwartungen.add_bleibt_lesbar`, in `S16` die drei IP-Adressen). Nur eine Schwärzung, die eine solche Zeichenfolge trifft, ist ein Fehlalarm. Die Kontrollszene `C6` (Kreditrechner ohne Personendaten) muss **gar keine** Schwärzung erzeugen.
- **Kein vakuumgrüner Lauf**: eine Szene mit lesbaren Items und null Regionen ist `FAIL`, nicht `PASS`.
- **Nachweis**: `tests/test_app_capture_leak_suite.py` (5 neue Tests, darunter zwei Mutanten — ein Detektor ohne Regionen und ein Brand, der ausbleibt, müssen beide `FAIL` ergeben). Der Lauf steht als eigener Block im Suite-Output, damit Schreibpfad-Nachweis und Erkennungs-Nachweis nebeneinander stehen und nicht verwechselt werden.

### Die Referenz-Pipeline entscheidet jetzt wie die ausgelieferte Engine (`src/pipeline/ui_vocabulary.py`, `scripts/gen_ui_vocabulary.py`)
- **Verifizierte Paritätslücke: die native Engine besitzt 838 UI-Stoppwörter, die Referenz 243 — und die Referenz hatte *keine* deutschen.** „Bearbeiten Ansicht“, „Kasse“, „Dauerauftrag“ waren in der Referenz Personennamen. Die native Liste ist jetzt die Quelle der Wahrheit: `scripts/gen_ui_vocabulary.py` erzeugt `src/pipeline/ui_vocabulary.py` daraus, `--check` schlägt fehl, sobald die beiden auseinanderlaufen.
- **Die Liste ist eine Vereinigung, kein Ersatz**: die 92 Wörter, die die Referenz zusätzlich ausschloss (u. a. `eur`, `user`, `row`), bleiben erhalten. Ohne das hätte der Port neue Fehlalarme erzeugt (zwei `EUR EUR`-Paare in `S17`).
- **Deutsche Faltung** (`fold_german`, Spiegel von `NormalizeUtf8German`): ä→ae, ö→oe, ü→ue, ß→ss, ı→i, ł→l, ś→s … Die native Wortliste ist ASCII-transliteriert geschrieben — ohne Faltung hätte der Port **nichts** bewirkt.
- **Namenspartikel** („Maximilian **von** Bergmann“): die native Engine spannt Vor- und Nachname über das Partikel; die Referenz kannte nur Einzelwörter und hat den Namen deshalb **nicht** erkannt. Die Partikel wirken nur *innerhalb* einer Namenskette, und nur in Kleinschreibung — sonst entstünde genau das Fehlalarm-Muster, das die Kette verhindern soll.
- **Software-Bezeichner** (`IsCamelCaseIdentifier`, Port der nativen Regel): „MuAerKasse“, „DauerauRrag“, „BiAe“ sind keine Personennamen. Die Prüfung ist zeichenadjacent, damit „Anna-Lena“ und „O'Brien“ Namen bleiben.
- **Nachweis**: `tests/test_ui_vocabulary_parity.py` — Generator-Sync, `native ⊆ wirksam`, keine Kollision mit einem Personennamen des Korpus, Faltungstabelle, Camel-Case-Regel, Partikelregel.

### Zwei echte Lecks und zwei Fehlalarme gefunden und behoben bzw. benannt
- **Verifizierter Funktions-Fix: ein IBAN-Kopf blieb ungeschwärzt.** Der Erkenner las „DE71 8765 4321 1000 0000 003“ als „DE71 **87654321** 1000 0000 003“. Die Gruppierungsregel brach bei einer Gruppe über 4 Zeichen ab, das IBAN wurde nicht erkannt, und die Telefonregel griff auf den Zahlenreste. `join_spaced_iban` zerlegt jetzt eine verschmolzene Gruppe zurück in ihre 4-Zeichen-Teile; die Mod-97-Prüfung entscheidet, ob die Zusammenführung gilt. `DE71` ist damit mitgeschwärzt.
- **Verifizierter Funktions-Fix: eine Rechnungsnummer war eine Telefonnummer.** „2026-0777“ erfüllte die Telefonform. Referenznummern (`Jahre` + `-` + Kurzzahl) sind jetzt ausgeschlossen.
- **Die IP-Ebene ist jetzt wie in der nativen Engine opt-in.** Die Referenz meldete IP-Adressen unbedingt, die native Engine nur bei aktivierter Ebene — ein Build-Log voller `1.2.3.4` war in der Referenz ein Fund und in der Engine nicht. Der Korpus nennt die drei Adressen in `S16` jetzt ausdrücklich als „muss lesbar bleiben“.
- **Das Zweifelsfall-Gate ist auch in der Referenz verdrahtet** (`commit_and_save_redacted_png(..., promote_doubts=True)`): offene gelbe Prüfkästen werden vor dem Brand zu `REDACT` hochgestuft, wie es die native Engine nach der Nutzerantwort tut. Die Referenz kannte das Modul `src/pipeline/export_policy.py`, hat es aber nie benutzt.
- **Mehrteilige E-Mail-Adressen** (`local @ domain` mit `@` als eigenem Token): Port der nativen Reparatur.

### Was der Lauf misst — und was nicht (ehrliche Reichweite)
- **Gemessen auf dem Linux-Fallback-Rendering** (metrisch ähnliche Open-Fonts statt GDI/ClearType) mit dem **Python-ONNX-Frontend** als Texterkennung. Das ist die *Referenz*-Implementierung; das ausgelieferte Produkt ist `PrivateShot.exe` mit `Windows.Media.Ocr`, `DistilBERT NER` und einem umfangreichen nativen Regelwerk.
- **Ergebnis der Detektor-Achse**: 10 Items entfernt, **9 Items lecken** (ein lesbarer Namens- oder Telefonrest blieb stehen), 12 Items vom Frontend gar nicht lesbar (kein Anspruch), **2 Fehlalarme** auf der Kontrollszene `C6` („Rate Zinsanteil“, „Sollzinssatz“ — vom Erkennner zerstört gelesene deutsche Wörter).
- **Die 9 Lecks sind kein Regel-, sondern ein Erkennungsproblem**: das Frontend las „Tomasz Wiśniewski“ als „`ma=` + „Wi4niewski“ und „Yusuf Demir“ als „&suf“ + „Demir“. Was nicht gelesen wurde, kann keine Regel finden. Der native Lauf mit `Windows.Media.Ocr` ist die maßgebliche Messung.
- **Der visuelle Nachweis** (`benchmarks/app_capture_visual_proof.py`) legt je Szene drei Bilder ab: Original, Prüf-Overlay (rot = `REDACT`, gelb = `REVIEW`) und die geschriebene Datei. Im Bild der Szene `S18` bleiben „Tomasz Wiśniewski“, „Yusuf Demir“ und „Anja Schröder“ sichtbar, während Fenstertitel und Menüwort geschwärzt werden — beide Fehlrichtungen sind damit bildlich belegt.

---

## [Unreleased] — Lecktest auf den echten Schreibpfad, Release-Identität, Export-Gate, Tinte-Wachstum, App-Capture-Korpus & Altlasten-Abbau

### Der veröffentlichte Tag trägt die Datenschutz-Fixes nicht (`scripts/release_checks.py`, `scripts/release_readiness.py`, `docs/RELEASE-CHECKLIST.md`)
- **Verifizierter Befund: der öffentliche Tag `v3.0.0` ist nicht sicher weiterzugeben.** Er zeigt auf den Initial-Release-Commit und damit **vor** drei Datenschutz-Fixes: dem Export-Zweifelsfall-Gate (die Zwischenablage und das Schnellspeichern schrieben offene gelbe Prüfkästen ungeschwärzt in die Datei und meldeten trotzdem „DSGVO-geschwärzt“), dem Tinte-Wachstum (die letzten Pixel eines Namens blieben lesbar) und der opt-in IP-Schutz-Ebene. Wer den Tag heute herunterlädt, bekommt ein Binary mit bekanntem Datenschutzdefekt.
- **Kein Gate hat das bisher gesehen.** Die vorhandenen Prüfungen fragen, ob der *aktuelle* Baum sauber ist — nicht, ob der *veröffentlichte* Stand den Datenschutz-Stand des Baums trägt. Das neue Gate trennt die beiden Fragen, die vorher vermischt waren: der **zu veröffentlichende Commit** muss die aktuellen Datenschutz-Fähigkeiten enthalten (`src/native/export_policy.cpp::PromoteOpenDoubtsToRedact` **und** `src/native/main_win32.cpp::ResolveExportDoubts`, `src/native/redaction_ops.cpp::GrowBoxToInk`, `src/native/ip_detect.cpp::IpLiteralKind`) — das **blockiert**; bereits veröffentlichte Tags, die das alte Verhalten ausliefern, können nicht zurückgezogen werden — das ist eine **Offenlegungspflicht** (Release-Notes nennen sie) und damit eine Warnung.
- **Neues Werkzeug `scripts/release_readiness.py`**: prüft alle Freigabe-Voraussetzungen mechanisch und liefert eine kompakte Checkliste mit GO/NO-GO — Arbeitsbaum, Zero-Leak-Hygiene, ruff, mypy, Release-Identität (PE-Ressourcen ↔ Paketversion ↔ README ↔ CHANGELOG), CHANGELOG, Showcase-Übereinstimmung, Release-Kandidat, veröffentlichte Tags, die acht nativen Selbsttests und die PE-Importtabelle (0 Netzwerk-DLLs).
- **Nachweis**: `tests/test_release_readiness.py` beweist an Wegwerf-Repositories, dass ein Commit ohne die Fixes die Freigabe blockiert, ein Commit mit den Fixes freigibt, ein veröffentlichter Tag ohne die Fixes nur gemeldet (aber nicht blockiert) wird und ein veralteter Tag ein korrektes Release **nicht** blockiert. Ein eigener Test prüft die Marker gegen die **echten** Repository-Dateien — ein Marker, der auf eine Datei zeigt, in der das Symbol nicht steht, würde die Fähigkeit für jeden Commit als fehlend melden und wäre von einem echten Rückschritt nicht zu unterscheiden.

### Der Datei-Wächter brennt jetzt mit derselben Geometrie wie der App-Pfad (`src/native/file_guard_engine.cpp`)
- **Verifizierter Funktions-Fix: der Datei-Wächter ließ genau den Namens-Rest lesbar, den die App korrigiert hatte.** Das Tinte-Wachstum saß nur in `v2::BuildEffectBoxes`. Der Wächter hatte einen **eigenen** Brennweg (`PaintBlackRedactionsInPlace`), der lediglich das OCR-Rechteck um 4 px aufpolsterte — also genau die Geometrie, deren Unzulänglichkeit die neue Funktion beheben sollte.
- **Betroffen war der Standardpfad**: der Sofort-Schwärzpfad des Wächters (`ActionInstantRedactAndReplace` übergibt keine Editor-Entscheidung) sowie **jede** PDF-Seite, die der Nutzer nicht im Editor entschieden hat. In der gemessenen Geometrie des CI-Falls (`'Groth,'`, 15 px lesbare Tinte) hätte der Wächter die Spalten 44–45 und das Komma 47–48 ungeschwärzt in die Datei geschrieben.
- **Lösung**: Der Wächter bezieht seine Boxen jetzt aus demselben Builder wie der App-Pfad (`v2::BuildEffectBoxes(regions, w, h, bgra)`) — 4-px-Rand **plus** Wachstum über die wirklich vorhandene Tinte. Die Boxen werden vor dem ersten geschriebenen Pixel berechnet, weil ein bereits geschwärztes Rechteck für die nächste Box wie Tinte aussieht.
- **Nachweis**: `tests/test_ink_growth.py` prüft die Verdrahtung (`file_guard_engine.cpp` nutzt den gemeinsamen Builder, die eigene `kRedactPadPx`-Geometrie ist entfernt); der native Gate `--test-file-guard` deckt den Wächter-Pfad end-to-end ab — der Re-Scan der geschwärzten Datei muss ohne Fund bleiben.

### Das Tinte-Wachstum springt nicht mehr über Textzeilen (`src/native/redaction_ops.cpp`)
- **Verifizierter Funktions-Fix: die Brandbox verschluckte ganze Nachbarzeilen.** Der vertikale Scan benutzte dieselbe lückentolerante Logik wie der horizontale. Da die Lücke bei jedem Tinten-Pixel zurückgesetzt wird, überbrückt er die Leerzeilen **zwischen zwei Textzeilen** — und dichte UI-Schrift lässt nur 1–3 Leerpixel dazwischen. Im gemessenen Fall umfasste die Box drei Zeilen statt einer; die nächste Listenzeile (u. U. der Name einer anderen Person) wurde mitgeschwärzt, also Inhalt zerstört, den der Nutzer behalten wollte.
- **Lösung**: Das vertikale Wachstum ist jetzt auf eine **feste Marge** von 2 px begrenzt — genau der Ascent/Descent, den es abdeckn soll. Die horizontale Toleranz bleibt unverändert, denn dort ist die Lücke zwischen zwei Wörtern breiter als die Toleranz.
- **Nachweis**: neues natives Gate `--test-ink-growth` mit einem Zwei-Zeilen-Bild (`the grown box does not swallow the next text line`, `no ink of the name survives the burn of the first line`, `the next text line is not burned`) plus der Quellwächter, dass im vertikalen Teil keine Lückentoleranz mehr steht.

### Bekannte Paritätslücke der Referenz-Pipeline (`src/pipeline/redactor.py`)
- **Die Python-Referenz kennt das Zweifelsfall-Gate nicht.** `src/pipeline/export_policy.py` (der Spiegel des nativen Moduls) wird von keinem Modul in `src/pipeline/` importiert: `RedactionPipeline.commit_and_save_redacted_png` schwärzt ausschließlich `REDACT`-Regionen und lässt `REVIEW`-Regionen **lesbar** in die Datei, ohne zu fragen — während die native App in derselben Lage nachfragt.
- **Auswirkung auf das ausgelieferte Produkt: keine.** Der ausgelieferte Client ist `PrivateShot.exe` (native C++); die Python-Pipeline ist die Referenz- und Benchmark-Implementierung und wird nur von `benchmarks/run_benchmarks.py` und den Tests benutzt. Der native Pfad ist geprüft und korrekt.
- **Bewusst nicht geändert in diesem Lauf**: eine Umstellung der Referenz-Pipeline auf das Gate würde die Semantik der Benchmark-Auswertung verändern (`SaveReceipt.review_remaining_count`) und gehört in einen eigenen, separat gemessenen Schritt. Der Punkt ist hier dokumentiert, statt ihn zu verschweigen.

### Showcase-Übereinstimmung wird geprüft (`scripts/check_showcase_freshness.py`, `tests/test_showcase_freshness.py`)- **Die vier Showcase-Screenshots sind das Schaufenster des Produkts** — und sie werden vom ausgelieferten Binary selbst erzeugt (`PrivateShot.exe --render-studio-proof`). Bisher konnte jede Änderung am Zeichenpfad die öffentlichen Screenshots still veralten lassen, ohne dass ein Gate es bemerkte.
- **Neues Gate**: `python scripts/check_showcase_freshness.py` rendert die vier PNGs mit dem ausgelieferten Binary und vergleicht sie **byteweise** mit `docs/screenshots/`. `--update` schreibt den frischen Stand zurück, `--render-only` beweist nur, dass der Renderer noch alle vier PNGs in der dokumentierten Größe liefert.
- **Der Bytevergleich ist bewusst lokal**: der Renderer zeichnet mit ClearType, eine andere Windows-Version rasterisiert die Glyphen anders — ein Bytevergleich über Maschinengrenzen hinweg würde einen falschen Drift melden. Auf der Maschine, die den committeten Stand erzeugt hat, ist der Render **byte-stabil** (nachgewiesen: das neu gebaute Binary rendert alle vier PNGs byteidentisch zum committeten Stand).
- **Nachweis**: `tests/test_showcase_freshness.py` prüft in jeder Umgebung strukturell (alle vier Dateien vorhanden, gültiges PNG, dokumentierte Größe, README verlinkt genau diese vier und keine tote Datei) und zusätzlich den Pixel-Claim, sobald ein Binary vorliegt.

### Brennboxen wachsen über die Tinte, die sie wirklich treffen müssen (`src/native/redaction_ops.*`, `src/native/ink_growth_selftest.*`)
- **Verifizierter Funktions-Fix: ein Rest-Pixel blieb lesbar.** Das Lecktest-Gate (`benchmarks/leak_check_suite.py`) schlug auf dem Windows-CI-Runner in `P29_Tiny10px_Verdana_List` fehl: `'Groth,'` — 15 Pixel Tinte überlebten den Brand, obwohl die Engine die Region als `REDACT` markiert hatte.
- **Ursache**: Die App liest eine **hochskalierte, neu gerenderte** Kopie des Bildschirms. Das von `Windows.Media.Ocr` gemeldete Wortrechteck ist damit eine *Schätzung* und endet bei kleiner Schrift mehrere Pixel vor den echten Glyphen. Der feste 4-px-Rand (`kDetectedBleedPx`) konnte diese Unterschätzung nicht auffangen: bei 10 px Verdana endete die Schätzung 5 px vor dem Komma, das 1 px hinter dem Namen klebt.
- **Lösung**: Erkannte Brennboxen wachsen jetzt über die **Tinte**, die im Bild wirklich vorhanden ist (`GrowBoxToInk`), über Lücken von höchstens 3 px. Der Nachweis liegt im gemessenen Bild: das Komma (1 px Lücke zum Namen) wird erfasst, das nächste Wort (5 px Lücke) nicht. Von Hand gezeichnete Masken bleiben unangetastet („genau so gezeichnet“); ohne Quellpixelpuffer bleibt die alte Rand-Geometrie.
- **Nachweis**: neues natives Gate `--test-ink-growth` mit der gemessenen Geometrie des CI-Falls (Namens-Tinte, angehängtes Komma, Nachbarwort) — in `build_native.py` verankert, plus `tests/test_ink_growth.py`. Das Lecktest-Gate bleibt grün, alle 31 Szenen unverändert bei 0 verbleibender Tinte.

### Einheitliches Export-Zweifelsfall-Gate (`src/native/export_policy.*`, `main_win32.cpp`, `file_guard_engine.cpp`, `v2_ui.cpp`)
- **Verifizierter Funktions-Fix: `F10` (Zwischenablage) und `F11` (Schnell-PNG) umgingen das Zweifelsfall-Gate.** Bisher fragten nur der Speichern-Dialog und der Datei-Wächter nach den offenen gelben Prüfkästen. `F10`/`F11` schrieben die gelben Kisten ungeschwärzt in die Zwischenablage bzw. auf die Platte — und meldeten trotzdem „✓ DSGVO-geschwärzt“. Jetzt läuft **jeder** Exportweg (Zwischenablage, Schnellspeichern, Speichern-Dialog, Wächter-Commit) durch **ein** Gate (`ResolveExportDoubts`): `Ja` schwärzt die Zweifelsfälle vorsorglich, `Nein` exportiert sie sichtbar, `Abbrechen` bricht ab. Ohne offene Zweifelsfälle bleibt der Weg unverändert (kein Dialog, gleicher Ablauf).
- **Ehrliche Erfolgsmeldung**: Bleiben Zweifelsfälle sichtbar, melden Toast und Dialog das nicht mehr als „DSGVO-geschwärzt“, sondern benennen den Zustand („Zweifelsfälle bleiben sichtbar“) und färben die Meldung als Warnung.
- **Verifizierter Funktions-Fix: der Datei-Wächter verschwieg seine eigene Zusage.** „Gelbe Prüfkästen auf den übrigen Seiten werden vorsorglich geschwärzt“ galt nur für Seiten, die im Moment der Export-Umwandlung neu klassifiziert wurden. Die bereits gescannten Seiten kamen aus dem Cache und behielten ihre gelben Kästchen — die geschwärzte Kopie enthielt lesbare Personendaten. Die Hochstufung auf `REDACT` gilt jetzt für **jede** Seite; nur die im Editor entschiedene Seite behält die Entscheidung des Nutzers.
- **Neue Policy-Module**: `src/native/export_policy.{h,cpp}` (rein, ohne Win32) und der Python-Spiegel `src/pipeline/export_policy.py` — beide zählen offene Zweifelsfälle und stufen sie auf `REDACT` hoch. Die Regel „nur `REDACT` wird gebrannt“ bleibt unverändert der eine Weg, über den Pixel ins Bild gelangen.
- **Zwischenablage bleibt nicht in der Windows-Historie**: `F10` setzt zusätzlich `CanIncludeInClipboardHistory = 0` und `ExcludeClipboardContentFromMonitorProcessing = 1`, damit das geschwärzte Bild weder in der Zwischenablagen-Historie noch in der Cloud-Zwischenablage landet.
- **Nachweis**: neues natives Gate `--test-export-policy` (Zähl-, Hochstufungs- und Brennregel inklusive Pixel-Beweis), in `build_native.py` verankert, plus `tests/test_export_policy.py` (Policy-Einheitstests, Selbsttest-Ausführung und Verdrahtungsprüfung, dass kein Exportweg ohne Gate zum Ziel gelangen kann).

### Lecktest auf den vom Programm geschriebenen Dateien (`benchmarks/leak_check_suite.py`, `benchmarks/second_ocr.py`)
- **Zwei Lücken des bisherigen Tests geschlossen**: `presentation_30_torture_suite.py` malte die schwarzen Boxen mit PIL statt über den Schreibpfad der App und las das Ergebnis mit **derselben** OCR-Engine zurück, die auch erkannt hatte — eine falsch segmentierte Zeile konnte so von keiner Seite gefunden werden. Der neue Test fährt die 30 adversarial Muster über den echten Brennweg (`PrivateShot.exe --dev-diag … --redact-png` → `ApplyRedactionsAndZero`) und liest die geschriebene Datei mit einem **zweiten, eigenständig segmentierenden OCR-Frontend** (`Stage1LayoutOCREngine`: polaritätsinvariante Kachel-Differenz, Randunterdrückung, räumliche Zeilen-/Spalten-/Wort-/Zeichen-Segmentierung — andere Vorverarbeitung als das native `Windows.Media.Ocr`).
- **Hartes Gate: Pixelzerstörung statt OCR-Zählung**: Für jeden als `REDACT` eingestuften Namen müssen die Glyphen-Striche des Originals im geschriebenen PNG verschwunden sein. Das ist deterministisch und lässt sich durch keine schwache OCR-Lesung erfüllen. **Negativkontrolle:** der Ink-Detektor muss im unveränderten Original überhaupt Striche finden — im Kontrolllauf `561–1558` überlebende Strich-Pixel je Name, in der von der App geschriebenen Datei `0`.
- **Ehrliche Reichweite statt grüner Zahl**: In den 30 adversarial Mustern (10 px, `JPEG-70`, Unschärfe) liest das zweite Frontend die Namen nicht. Dort ist sein Urteil deshalb **nicht aussagekräftig, sondern nicht sauber** — der Suite meldet das als `void` und stützt sich auf das Pixel-Gate. Der zusätzliche Kontrollsatz `X00_CrossEngineControl` (große, klare Schrift) belegt den Cross-Engine-Nachlesepfad end-to-end: Name vor der Schwärzung gelesen, danach `0` Lecks.
- **CI-Gate**: Der Lecktest läuft jetzt als Teil der pytest-Suite (`tests/test_leak_check.py`) und damit in jedem CI-Lauf mit — damit verhindert wird, dass die Kennzahlen des Benchmark-Berichts erneut unbemerkt veralten.

### Release-Identität (`src/native/resources.rc`, `src/native/installer.rc`, `build_native.py`, `src/native/diag_pipe.cpp`, `tests/test_version_consistency.py`)
- **Der ausgelieferte Bildschirm meldete eine falsche Version**: Die PE-Versionsressourcen von `PrivateShot.exe` und `PrivateShot-Setup.exe` trugen `FILEVERSION 2,0,0,0` / `ProductVersion 2.0.0`, während das Programm `v3.0.0` ist. Explorer, die UAC-Abfrage und die Taskleiste zeigten deshalb „2.0.0“, das Installationsprogramm registrierte „3.0.0“. Beide Ressourcen melden jetzt `3.0.0.0`.
- **Single Source of Truth**: `build_native.py` bezieht seine Deploy-Meldungen aus `package_portable.APP_VERSION` statt aus fest verdrahteten `v2.0.0`-Literalen; die Diagnose-Pipe meldet `3.0.0` statt `1.9.2`.
- **Regressionsschutz**: `tests/test_version_consistency.py` liest die `.rc`-Dateien, `installer_main.cpp` und `diag_pipe.cpp` und stellt sicher, dass Versionsangabe, PE-Ressource, Diagnose-Handshake, README und CHANGELOG zusammenpassen. Der bisherige Test prüfte nur `APP_VERSION` gegen README und CHANGELOG — genau deshalb konnte der Drift überleben.

### Benutzerdokumentation auf den Ist-Stand gebracht (`PrivateShot_Hilfe.html`, `README.md`, `docs/wiki/Home.md`, `ARCHITECTURE_NOTE.md`, `BENCHMARK_REPORT.md`)
- **Das Handbuch nannte einen entfernten Algorithmus**: „16D-AdaGrad-Adapter“ → tatsächlich 24D bounded EMA-RMSProp (ersetzt seit 2.1.0). Das Handbuch liegt als `RCDATA` im Installationsprogramm und wird an Datenschutzbeauftragte ausgeliefert.
- **Das Handbuch nannte eine Menüschaltfläche, die es nicht gibt**: „Ansicht & Mehr ▾“ (8 Fundstellen) → der Code rendert „Ansicht ▾“ (`src/native/studio_ui.cpp`). Zusätzlich fehlte der Abschnitt zu den **11 Studio-Werkzeugen** (`V M A R H P T N I G C`), obwohl der Seitentitel „Studio-Werkzeuge“ verspricht.
- **Falsche Kennzahl im README**: „`96.8 %` cold-start recall … (`BENCHMARK_REPORT.md`)“ — der Benchmark-Bericht enthält diese Zahl nicht und weist den Vergleich als nicht lauffähig aus. Die Zahl stammt aus `benchmarks/train_seed_knowledge.py` (`30/31`, Precision `100 %`, `0` Fehlalarme); README und Wiki nennen jetzt die richtige Quelle und die Einschränkung.
- **Zwei Dokumente widersprachen sich in der sicherheitsrelevanten Aussage**: `ARCHITECTURE_NOTE.md` nannte einen „Zweit-OCR-Lecktest“, den `BENCHMARK_REPORT.md` ausdrücklich zurückgezogen hatte. Der neue Lecktest macht die Aussage wahr, statt sie zu streichen — und `BENCHMARK_REPORT.md` benennt jetzt offen, was der Test **nicht** leistet (kein unabhängiges OCR-*Modell*).

### Altlasten abgebaut
- **`src/app/desktop_gui.py` (354 LOC) entfernt**: Die PySide6-Oberfläche wurde nie gebaut, nie paketiert und von keinem Laufzeitmodul importiert; ihr einziger Verweis war ein `pytest.importorskip("PySide6")`-Test, der ohne PySide6 (in keiner Anforderungsliste) nie laufen konnte. Sie war ein überholter Vorgänger der nativen 4-Zone-Studio-Oberfläche und wurde als zweite, nie ausgeführte Implementierung eines Datenschutzwerkzeugs gepflegt. Aus Git-Historie jederzeit wiederherstellbar.
- **`benchmarks/run_benchmarks.py`**: Das Skript importierte neun Namen, die es in `src/pipeline/pii_classifier.py` nicht gibt, und hätte bei einem Lauf `BENCHMARK_REPORT.md` mit einem anderssprachigen, anders aufgebauten Bericht überschrieben. Es beendet sich jetzt mit einem klaren Hinweis (fehlendes `dataset_50/`, fehlende Checkpoints, `torch` nicht in der CI) **bevor** es irgendetwas überschreibt.

## [Unreleased] — Opt-in IP-Schutz-Ebene (7. Ebene), CI-Hygiene-Baseline, Build-Split & App-Capture-Leak-Gate

### Opt-in IP-Schutz-Ebene (`src/native/ip_detect.*`, `privateshot_inference.*`, `main_win32.cpp`)
- **Strikte IPv4-/IPv6-Erkennung ohne Netzwerk-DLLs**: Neues reines String-Modul `IpLiteralKind()` (Dezimal-Oktett-Regel 1–3 Ziffern ohne führende Null, Port 1–65535, IPv6 mit `::`-Expansion, Zone-ID und IPv4-mapped-Tail). `PrivateShot.exe` linkt weiterhin **0 Netzwerk-DLLs** — `inet_pton`/`ws2_32` bleiben außen vor.
- **7. Schutz-Ebene im `F4`-Menü**: „IP-Adressen (IPv4/IPv6-Literale) — Opt-in“, Bit `PS_CAT_IP = 64`, **standardmäßig aus**. Ist die Ebene aus, wird eine Adresse gar nicht erst gesucht (kein zusätzlicher Fund, keine Fehlalarme in Build-Logs); ist sie an, wird das Literal als `IP_ADDRESS` gemeldet und geschwärzt.
- **Bewusste Strenge gegenüber der Python-Pipeline**: Die Syntaxregeln folgen `src/pipeline/pii_patterns.py::ip_address_kind`, zusätzlich werden Versionsformen (`1.2.3.4`, `0.9.1.2`) und Loopback-Adressen (`127.0.0.1`, `::1`) nicht gemeldet.
- **Persistenz & Start-Schalter**: `privateshot_ui.cfg` (Schema-Version 3, die Migration schaltet die neue Ebene nie ungefragt ein), CLI-Schalter `--enable-ip-address`, Fenster-Titel „Schutz-Ebenen (6/6 + IP)“, ein Profilwechsel behält die Wahl des Nutzers.
- **Nachweis**: `RunIpDetectSelfTest()` (26 Literal- plus 4 Policy-Fälle) im nativen `--self-test`-Gate, Engine-Selbsttest (aus → kein Fund, an → `IP_ADDRESS` + Policy-Maske), `benchmarks/ip_address_suite.py` und `tests/test_native_ip_address.py` (Parität zur Python-Pipeline).

### CI-Hygiene-Gate (`scripts/check_public_hygiene.py`, `tests/test_public_hygiene.py`)
- **SHA-gepinnte Legacy-Baseline**: Zwei Commits auf `main` hatte der Plattform-Rebase-Merge als Committer auf eine private Primäradresse gesetzt. Da die Adresse nicht ins Repository darf, ist die Ausnahme **an die Commit-SHA und ausschließlich an die Committer-Rolle** gepinnt — Autor-Rolle und alle anderen Commits bleiben streng geprüft, ein **neuer** Commit mit Nicht-Noreply-Adresse lässt das Gate weiterhin fehlschlagen.
- **Nachweis**: 7 Regressionstests in `tests/test_public_hygiene.py` (Baseline enthält keine Adresse, fremder Committer/Autor fällt durch, die Baseline deckt nur die Committer-Rolle, die Repository-Historie ist sauber).

### Build & Werkzeuge
- **`build_native.py` aufgeteilt**: MSVC-/SDK-Suche, Prozess-Runner und SHA-256-Code-Signierung liegen jetzt in `build_native_toolchain.py`; `build_native.py` re-exportiert die Namen weiter (`find_toolchain`, `run_tool`, …), bestehende Imports bleiben gültig.

### Testkorpus: echte App-Szenen & Cross-Platform-Leak-Gate (`benchmarks/testkorpus/apps_leak.py`, `benchmarks/app_capture_leak_suite.py`)
- **Fünf neue real gerenderte Programmfenster (`S16`–`S20`) + Fehlalarm-Kontrolle `C6`**: Dunkles IDE-Terminal mit Build-Log (Name, Mailbox, API-Schlüssel; Versions- und Dokumentations-IPs als bewusste Negativkontrolle für die opt-in IP-Ebene), Banking-Webportal mit Kontoinhabern, IBANs und Karte sowie reinen Betrags-Umsätzen, Cloud-Freigabe-Dialog mit Empfängerliste und personennamen Dateien, Messenger mit Zitat-Block (Telefonnummer im Zitat, Adresse mitten im Satz) und Dokument-Ansicht mit Kommentar-Spalte (Geburtsdatum, gruppierte Steuer-ID, Mailbox). Alle Daten 100 % erfunden aus dem gemeinsamen Inventar (`testkorpus/daten.py`).
- **Plattformunabhängiges Rendering**: `testkorpus/gdi.py` behält auf Windows den exakten GDI/ClearType-Pfad und fällt sonst auf metrisch ähnliche Open-TrueType-Schriften (DejaVu/Liberation/Carlito) zurück — Struktur-Checks und die Leak-Suite laufen damit auf jedem System, Windows-Korpusbilder bleiben unverändert.
- **Leak-Gate über den echten Companion-Schreibpfad**: `benchmarks/app_capture_leak_suite.py` liest jede Szene vor der Schwärzung **je erwartetem Item** mit dem Python-ONNX-Frontend (per-Item-Positivkontrolle — nichts lesbar ⇒ `VOID`, nicht „sauber“; nur teilweise lesbar ⇒ `PARTIAL` mit lautem `OHNE GATE-ANSPRUCH`-Vermerk für jedes ungelesene Item), schwärzt über `RedactionPipeline.commit_and_save_redacted_png` (Blackout-Burn + verifizierte RAM-Nullung) und verlangt auf der geschriebenen Datei doppelten Nachweis: jede gebrannte Box uniform schwarz und das Zweit-OCR-Rücklesen findet kein zuvor lesbares Wort wieder. Der Gate-Anspruch deckt genau die Items, die das Frontend nachweislich gelesen hat — nie die ungelesenen.
- **Nachweis**: 6 Regressionstests in `tests/test_app_capture_leak_suite.py`; Suite-Lauf 5/5 Szenen `PARTIAL` auf dem Linux-Fallback-Rendering (17/29 Items vom Frontend lesbar, jedes gelesene Item gebrannt: 0 lesbare Reste, Pixel-Gate 0 Fehler, RAM-Nullung verifiziert; ungelesene Items laut gelistet); Mutationstest ohne Schwärzung fällt wie gefordert auf `FAIL`. Die volle Abdeckungsaussage erhebt der Windows-GDI-Lauf mit demselben Gate.

---

## [3.0.0] - 2026-12-01 — 4-Zone Studio UI, Pro Annotation Tools, Pipette/Flood-Fill, Smart-Fill & Knowledge Hub

### Studio Annotation & Pixel Engine (`src/native/annotation_ops.*`, `src/native/redaction_ops.*`)
- **Unbreakable 3-Stage Export Pipeline (`Burn -> Annotate -> Crop`)**: `RenderFinalStudioExport` burns all DSGVO `REDACT` regions first (with pixel-level `VerifyBurnedBox` verification), composites vector/flood-fill annotations on top of the already-redacted image, and applies optional non-destructive crop last.
- **Smart-Fill Redaction (`RedactionStyle::SmartFill`)**: Fills redaction boxes using either an automatic 2 px surrounding border median color or the color sampled with the eyedropper, verified opaque and constant at the pixel level.
- **11 Studio Tools**: Select/Transform (`V`), Redaction Mask (`M`), Arrows & Lines (`A` — Straight, Curved Bezier with draggable control point, Double-Head, Line, Callout), Shapes (`R` — Rect, RoundedRect, Ellipse, Spotlight), Highlighter (`H`), Freehand Pen (`P`), Inline Text Box (`T`), Auto-Numbered Step Badges `①②③` (`N`, WCAG >= 4.5:1 contrast), Eyedropper (`I`), 4K-safe iterative scanline Flood-Fill + Fill-Box (`G`, tolerance `0..64`), and Non-Destructive Crop (`C`).
- **Unified `StudioHistory`**: 50-step Undo/Redo covering redaction regions, vector/fill annotations, and crop state.
- **Self-Test Gate (`--test-v3-annotations`)**: 70 native pixel, geometry, hit-test, and burn-before-annotate security assertions integrated into `build_native.py` and `tests/test_v3_annotations.py`.

### 4-Zone Studio GUI & Knowledge Hub (`src/native/studio_ui.*`, `src/native/main_win32.cpp`)
- **Modern 4-Zone Layout**: Replaced the multi-row 21-button wrap toolbar with a 48 px single-row header, 54 px left tool icon-rail (hand-drawn GDI+ vector icons), 38 px dynamic context property bar, collapsible 310 px DSGVO & Layers sidebar (`Alle` / `Masken` / `Vektor`), and 28 px status bar.
- **HSV/Hex/RGB Color Picker & Live Pipette Loupe**: Full 2D saturation/value square, hue bar, studio presets, recent pipette swatches, HEX copy button, and a live 9×9 magnified pixel loupe on canvas.
- **1-Click Zero-PII Knowledge Hub (`F8`) & Seed Harmonizer (`scripts/harmonize_seed_knowledge.py`)**: Direct GUI Export/Merge of Zero-PII knowledge packs inside the `Tasten & KI` dialog plus deterministic Python CLI harmonization across `schema_version 3` (`16D`) and `schema_version 4` (`24D`) packs (`20` pytest unit tests).

---

## [2.1.0] - 2026-12-01 — 24D System-1 EMA-RMSProp, Hard-Negative LFM-3 Distillation & Zero-PII Seed Knowledge Rollout

### System-1 Online-KI (`src/native/privateshot_inference.*`)
- **24D Feature-Vektor mit rückwärtskompatibler 16D→24D-Migration (`kS1Dim = 24`, `schema_version = 4`)**: Erweitert `phi[0..15]` um 8 zusätzliche Kontextmerkmale — Tabellen-/Spaltenkopf-Kontext (`phi[16]`), Doppelpunkt-Label-Nähe (`phi[17]`), OCR-Konfusions-/Rauschsignal inkl. Erholung OCR-verstümmelter Nachnamen (`phi[18]`), Nachbarzeilen-Kohärenz (`phi[19]`), UI-/Code-/Firmen-Fehlalarm-Bremse (`phi[20]`), Dokument-/DSGVO-Kontext (`phi[21]`), Mehrwort-/Komma-/Anrede-Struktur (`phi[22]`) und kontinuierliche Prosa-Dichte (`phi[23]`).
- **Bounded EMA-RMSProp + Confidence-Weighted Prior-Anchor + Anti-Poisoning**: Ersetzt kumulatives Diagonal-AdaGrad (das nach vielen Commits einfror) durch begrenztes EMA-RMSProp (`decay = 0,92`, `s1_grad_sq ∈ [0,04; 6,0]`), adaptive Schrittweite (`η ∈ [0,08; 0,24]`), Prior-Anchor-Regularisierung gegen `s1_prior_w`, monotone Vorzeichen-Schranken (`ClampS1Weight`), Trust-Region-Step-Clip und L2-Norm-Deckel (`<= 3,2`).
- **Geschärfte LFM-3 Teacher Distillation (Positiv + Hard-Negative)**: Destilliert neben positiven LFM-3-Treffern (kalibrierte Teacher-Konfidenz) nun auch explizite LFM-3-Ablehnungen (`SAFE`) und vom Nutzer überstimmte LFM-3-Fehlalarme als Hard-Negatives (`lfm_hard_negative_distillations`).
- **Präzisionsfix in der Namenszusatz-Regel**: Verhindert Fehlalarme bei abstrakten deutschen Nomen vor `von <Vorname>` (z. B. `Rückmeldung von Eva`).

### Zero-PII Wissens-Rollout & CLI (`src/native/privateshot_inference.*`, `main_win32.cpp`, `resources.rc`, `models/privateshot_seed_knowledge.json`)
- **Strikte 2-Schichten-Trennung**: Schicht A (lokale DPAPI-HMAC-Hashes & Abwahlen) bleibt strikt rechnergebunden; Schicht B (`privateshot_knowledge_pack_v1`) enthält ausschließlich 24D-Gewichte, moderate Start-Akkumulatoren, kalibrierte Schwellenwerte, strikt anonymisierte `#shape:`-/Zeichenklassen-`\d`-Regeln und synthetische Meta-Statistiken.
- **Eingebetteter PE-`RCDATA`-Seed (`IDR_SEED_KNOWLEDGE`) & Confidence-Weighted Startup-Merge**: Jede neue `PrivateShot.exe` startet direkt mit kalibriertem 24D-Wissen; bei bestehenden Installationen wird lokales Nutzer-Wissen gewichtet erhalten (`α_local = n / (n + 4·c_seed)`), ohne jemals Schicht-A-Hashes anzutasten.
- **CLI & Selbsttest**: Neue Befehle `--export-knowledge-pack <pfad>`, `--merge-knowledge-pack <pfad>`, `--validate-knowledge-pack <pfad>` (hartes Zero-PII-Schema-Gate, lehnt Hashes/Namen/Rohziffern/ReDoS/vergiftete Gewichte mit Exit `!= 0` ab) und `--test-knowledge-pack` (festes Build-Gate in `build_native.py`).

### Offline-Training, Benchmarks & Tests (`benchmarks/train_seed_knowledge.py`, `benchmarks/bench_eval.cpp`, `tests/test_knowledge_pack_and_s1.py`)
- Reproduzierbares Offline-Trainingsskript über strikt getrennte synthetische Train- (15 Szenen, 102 echte C++-24D-`s1dump`-Kandidaten + 10 Anker) und Heldout-Splits (11 ungesehene Szenen, 0 reale Personendaten): Cold-Start-Recall `29/31 (93,5 %) → 30/31 (96,8 %)`, Precision `100,0 %`, F1 `0,9667 → 0,9836`, `0` Fehlalarme, mittlere Latenz `~259 ms` (`< 500 ms`).
- 4 neue Pytest-Integrationstests in `tests/test_knowledge_pack_and_s1.py` (`174/174` Tests grün); fehlende `redaction_ops.obj`-Link-Abhängigkeit in `benchmarks/presentation_30_torture_suite.py` und `benchmarks/deep_generalization_suite.py` nachgezogen.

---

## [2.0.0] - 2026-11-26 — v2 Pro-Workflow: Blur/Pixelig, Auto-Maske, Clipboard & Multi-Monitor

### Neue Module (`src/native/`)
- **`redaction_ops.*`**: Eine Burn-Implementierung für alle Exportwege — opakes `#000000`, Pixelate (Blockmittelwert, 12 px) und gaußähnlicher Blur (zweifacher separabler Box-Filter). Deterministisch, GDI+-frei, mit Clipping negativer/übergroßer Boxen, 4-px-Bleed nur für erkannte Regionen und einem snapshot-basierten Undo/Redo-Stack (40 Schritte).
- **`monitor_geometry.*`**: Reine Geometrie für virtuelle Desktop-Grenzen mit negativen Monitor-Origins, Monitorauswahl nach Punkt/Index/Überlappung, Clipping, DPI-Skalierung und Kanten-Snapping.
- **`quick_export.*`**: Namensschema (`%Y %m %d %H %M %S %n`, `%%`), Dateinamen-Sanitisierung inkl. reservierter Gerätenamen, `CF_DIB`-Serialisierung (bottom-up) und die 1-Klick-Auto-Maske (Taskleiste + URL-Tokens im oberen Bildsechstel, mit Merge).
- **`v2_ui.*`**: Clipboard-Hand-off (`CF_DIB` + registriertes `PNG`, Retry bei belegter Zwischenablage), PNG-Export ohne Nullung des Editors und der nicht-blockierende Toast-Zustand.
- **`v2_selftest.*`**: `PrivateShot.exe --test-v2-workflow` beweist am Pixelbuffer: exakt opakes Schwarz, konstante Pixelate-Blöcke, **Nicht-Injektivität** (zwei verschiedene Originale → identisches Ergebnis), Blur-Hochfrequenz ≤ 8/255, unveränderte Pixel außerhalb, Clamping, Undo/Redo, negative Monitor-Origins, DPI-Skalierung, Namensschema, `CF_DIB`-Reihenfolge, Auto-Maske, Toast-Ablauf, PNG-Roundtrip und einen echten Clipboard-Roundtrip mit Wiederherstellung der vorherigen Zwischenablage.

### UI & Workflow (`main_win32.cpp`)
- Neue Werkzeugleiste: **Schwärzen / Pixelig / Weichzeichnen** (Tasten `1`/`2`/`3`), **Auto-Maske**, **Undo/Redo** (`Strg+Z`/`Strg+Y`), **Kopieren** (`F10`, `Strg+Shift+C`), **Schnellspeichern** (`F11`, `Strg+Shift+D`, Rechtsklick ändert das Schema) und **Aktiver Monitor**.
- Nicht-destruktive Effekt-Vorschau im Canvas für Pixelate/Blur-Boxen; Statusmeldungen laufen über Toast statt modaler Dialoge.
- **Auswahl-Overlay pro physischem Monitor** statt eines Fensters über den gesamten virtuellen Desktop: gemischte DPI-Skalierungen und negative Origins bleiben ohne Versatz; Zeigerkoordinaten kommen aus `GetCursorPos` (physische Pixel) und werden auf den virtuellen Ursprung abgebildet.
- Monitor-Wähler: **„Aktiver Monitor (Cursor)“** und Berechnung der virtuellen Grenzen über `monitor_geometry`.
- Speichern, Clipboard und Schnellspeichern nutzen denselben Burn-Pfad; die normale PNG-Speicherung nullt weiterhin RAM und Editor, Schnellspeichern/Kopieren bleiben nicht-destruktiv und nullen nur ihre Temp-Kopie.

### Tests, Build & Version
- Neuer pytest-Gate `tests/test_v2_workflow.py`: führt den nativen Self-Test aus, prüft die geforderten Garantien, den gemeinsamen Burn-Pfad (kein zweiter, ungeschwärzter Clipboard-Weg), die netzwerk-DLL-freie IAT und die Doku-Pflicht-Tokens.
- `build_native.py` kompiliert die fünf neuen Module, linkt sie in `PrivateShot.exe` und führt `--test-v2-workflow` als Build-Gate aus.
- Versionssprung auf **2.0.0** (Fenster, About-Dialog, PE-VERSIONINFO, Portable-Packager, Hilfe, README).

---

## [1.9.5] - 2026-11-26 — Finale Security-, IPC- & Pfad-Härtung
### Native C++ (`src/native/main_win32.cpp`, `diag_pipe.cpp`, `file_guard_engine.cpp`, `installer_main.cpp`, `privateshot_inference.cpp`)
- **Write-What-Where über `WM_DIAG_SNAPSHOT` (kritisch)**: Der Message-Handler interpretierte `lParam` als `EditorSnapshot*` und schrieb hinein. Jeder lokale Prozess konnte per `PostMessage` beliebige Adressen beschreiben (Heap-Korruption) und den Screenshot-Puffer auslesen. Die Übergabe zwischen Pipe-Thread und UI-Thread läuft jetzt über eine Request-ID im App-Zustand — aus Window-Messages wird **nie** ein Zeiger übernommen.
- **Arbitrary-Read + Arbitrary-Free über `WM_LFM_DONE` (kritisch)**: `OnLfmDeepScanDone` las den gemeldeten Zeiger **und gab ihn mit `delete` frei**. Das Ergebnis liegt jetzt im App-Zustand; die Message trägt nur noch die Generation. Eine Generationsprüfung verhindert, dass eine ältere Message das Ergebnis eines neueren Scans wegnimmt.
- **DLL-Search-Order-Hijack**: `LoadLibraryW(L"onnxruntime.dll")` lud im Fallback ohne Pfad (Arbeitsverzeichnis/PATH). Beide Ladevorgänge nutzen jetzt `LoadLibraryExW` mit `LOAD_LIBRARY_SEARCH_APPLICATION_DIR|SYSTEM32`; `shcore.dll` wird nur noch aus dem Systemverzeichnis geladen.
- **Diagnose-Pipe schreibt keine fremden Dateien mehr**: `out_png` muss ein absoluter lokaler Pfad in einem bereits existierenden Ordner sein; existierende Dateien werden nie überschrieben (kein `MOVEFILE_REPLACE_EXISTING`), die temporäre Datei trägt einen Zufallsnamen statt eines vorhersagbaren `.tmp`.
- **`scan_folder` per IPC**: Der Pfad wird kanonisiert und muss in einem überwachten Wurzelordner liegen — ein IPC-Client kann den Scanner nicht mehr auf beliebige Verzeichnisse richten.
- **Konfigurationsdatei ist Daten, keine Berechtigung**: `root=`-Einträge aus `privateshot_guard.cfg` durchlaufen dieselbe Prüfung wie interaktiv hinzugefügte Wurzeln (Ordner muss existieren, kein Laufwerks- oder Freigabe-Root). Der `\\?\`-Extended-Length-Prefix wird normalisiert, damit `\\?\C:\` nicht länger als `C:\` getarnt an den Root-Guards vorbeikommt.
- **Kein relativer Konfigurations-Fallback**: Fehlt `%APPDATA%`, wird nicht mehr ein bloßer Dateiname im Arbeitsverzeichnis aufgelöst, sondern `%LOCALAPPDATA%\PrivateShot\...` (bzw. gar nichts).
- **Installer**: `CreateProcessW` erhält den Pfad als `lpApplicationName` statt als quoting-anfälliges Kommandozeilen-Argument; Installationsordner mit unzulässigen Zeichen (`"`, `*`, `?`, `<`, `>`, `|`) werden abgelehnt; der Deinstallierer löscht nur noch in Ordnern, die tatsächlich eine PrivateShot-Installation enthalten; beendet wird nur noch, dessen Image-Pfad wirklich `PrivateShot.exe` ist.
- **Hilfe öffnet nur noch die app-eigene Datei**: `OpenHelpHtml` fällt nicht mehr auf einen relativen Pfad (Arbeitsverzeichnis) zurück, prüft Endung und Dateiart und meldet einen Shell-Fehler statt still zu scheitern.
- **`WM_SLIDER_ACTION`**: Es werden nur die bekannten Action-IDs ausgeführt.
- **Bounds-Guards**: `ApplyRedactionsAndZero` prüft Dimensionen und Regionsgrenzen vor dem Schreiben in den Pixelpuffer.
- **ReDoS-Schutz für gelernte Regexe**: Benutzerlernende Struktur-Regexe mit verschachtelten Quantifiern (z. B. `(\d+)+`) werden beim Laden abgelehnt — `std::regex` ist eine Backtracking-Engine und hätte den UI-Thread auf langen Ziffernfolgen blockiert.

### Python (`src/pipeline/model_manifest.py`, `ocr_engine.py`, `pii_classifier.py`)
- **CWE-22 im Model-Manifest**: Die aus `model_manifest.json` gelesenen Dateinamen (`file`, `weights_bin`, `vocab_file`) werden gegen das Model-Verzeichnis geklemmt — absolute Pfade, Laufwerks-relative Pfade, UNC-Pfade, `..`-Traversal und Symlink-Escape werden abgelehnt. Ein manipuliertes Manifest kann keine beliebige Datei mehr in ONNX Runtime laden.
- **Offline-Hilfe mit strikter CSP**: `PrivateShot_Hilfe.html` deklariert `default-src 'none'; script-src 'none'; object-src 'none'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'; connect-src 'none'` sowie `X-Content-Type-Options: nosniff` und `Referrer-Policy: no-referrer` (kein lokaler Pfad an Dritte). Es werden keine externen Ressourcen geladen.

### Tests (`tests/test_security_hardening.py`)
- **30 neue deterministische Offline-Tests**: Model-Manifest-Path-Traversal (Loader- und Helper-Ebene), CSP-Prüfung der Hilfe, Command-Allow-List zwischen Diagnose-Client und -Server, "kein Zeiger durch Window-Messages", kein unqualifizierter DLL-Load, native Self-Tests mit den neuen Pfad-Guards sowie Deinstallierer-/Installer-Verhalten (überspringen sauber ohne Build).
- **Native Self-Tests erweitert**: `--test-file-guard` prüft die Pfad-Guards (Extended-Length-Prefix, Drive-/Share-Root, vergiftete Konfiguration), `--test-diag-pipe` prüft die Ausgabepfad-Guards, `--self-test` prüft den ReDoS-Schutz für gelernte Regexe.
- **Build-Skript**: `subprocess.run` in `build_native.py` dekodiert Tool-Ausgaben jetzt mit `errors="replace"` — lokalisierte MSVC-Meldungen (cp1252) brachen den Build vorher mit einem UnicodeDecodeError ab.

## [1.9.5] - 2026-11-26 — Konsolidierung, native C++-Härtung & Testkorpus-Lückenschluss
### Native C++-Engine (`src/native/privateshot_inference.cpp`)
- **ORT-Tensor-Shape-Prüfung**: `VerifyOrtFloatTensorShape` prüft Elementtyp, Dimensionsanzahl, Elementanzahl und Erwartungs-Shape aller 5 ONNX-Ausgabepuffer (DistilBERT NER, GLiNER, OCR-Patch, LFM-Vision-Encoder & Decoder).
- **Gelernte Regex-Bank begrenzt**: `LoadHeuristics` und `CommitUserLearningAndSave` deckeln `custom_structural_regexes` auf `kMaxCustomStructuralRegexes = 256` und `kMaxCustomRegexLength = 128`; Token-Auswertung überspringt Wörter `> 64` Zeichen.
- **Karten-, Steuer-ID-, Straßen-, E-Mail- & IBAN-Detektion**: 4x4-/Amex-/Bindestrich-Kartennummern (`LuhnOk`, kein Eingriff des Telefon-Scanners); Nicht-Steuer-Label-Veto bei 11-stelligen Zahlen sowie `re_ssn`-Support für Schrägstrich-Steuernummern; abgekürzte Straßennamen (`Hauptstr. 12`, `Berliner Str. 4`, `Main St. 10`); `@`-getrennte 2-/3-Token-E-Mails; case-insensitive IBAN-Normalisierung (`ø`/`Ø` → `0`, `IbanMod97Ok`-Präferenz).
- **Layout- & Namenserkennung (Testkorpus-Lücken)**: Right-Pane-Splitter-Trimming für Split-Views (mit Guard für Tabellen mit nachfolgenden Spaltenköpfen), Schutz für 2-spaltige und vertikale Key-Value-Formulare (inkl. Präzisierung des `kunden*`-ID-Heuristik-Matches gegen UI-Überschriften wie `Kundenprofil`), `PLZ + Ort` in Nicht-ID-Tabellenzellen, `Notfallkontakt`- und doppelpunktlose Formularfeld-Paarung sowie robusterer DistilBERT-Mixed-Case-Anker im Fließtext.

### Tests, Lint & Typecheck (`tests/test_native_fixes.py`, `tests/test_pii_detection.py`, `tools/diag_client.py`, `pyproject.toml`)
- **8 native C++-Regressionstests** in `tests/test_native_fixes.py` (über `build/bench/bench_eval.exe`) für alle nativen C++-Fixes und Layout-Regressionen.
- `tests/test_pii_detection.py` mit kompakten Test-IDs (Windows-`PYTEST_CURRENT_TEST`-Limit), Import-Sortierung in `tools/diag_client.py`, Mypy `python_version = "3.12"`.

## [1.9.5-dev / QA-Hardening] - 2026-11-26 — PII/QA-Härtung der Python-Referenz-Pipeline, Offline-Guard & Build-Skripte
### Detektion (`src/pipeline/pii_patterns.py`, `name_heuristics.py`, `layout_graph.py`, `adjacency_rules.py`, `span_rules.py`)
- **Umlaute/ß in Namen wurden nicht erkannt.** Die Titlecase-Prüfung war ASCII-only; Nachnamen mit Umlaut, ß oder skandinavischen Buchstaben fielen aus der Namensform-Prüfung, sodass ein vollständiger Name mit solchem Nachnamen **gar nicht** geschwärzt (und auch nicht als SAFE gemeldet) wurde. Jetzt Unicode-basiert, inklusive Bindestrich-Doppelvornamen und Apostroph-Nachnamen.
- **IP-Adressen fehlten vollständig**: IPv4/IPv6 (optional mit Port, mit Oktett-/Port-Validierung) werden als neuer Regionstyp `IP_ADDRESS` geschwärzt – ohne das 12-Klassen-ONNX-Modell zu ändern (forced type).
- **IBAN im gedruckten 4er-Gruppenformat wurde nur teilweise geschwärzt**: eine Kartenregion über den mittleren 16 Ziffern ließ Länderkennzeichen und Restgruppe lesbar, die IBAN blieb rekonstruierbar. Der Join nimmt jetzt die längste strukturell gültige Gruppe (Mod-97-Präferenz, Mindestziffernzahl) und läuft **vor** der Kartenregel; Karten- und Telefonregeln überspringen bereits beanspruchte Tokens.
- **Moderne API-Tokens** (Stripe live/test, Google, GitLab, HuggingFace, npm, SendGrid, GitHub fine-grained, Shopify, OAuth, AWS-Präfixe, JWT, PEM-Header) werden erkannt; der unverankerte Präfix-Match ist behoben.
- **Deutsche Adressen** in Hausnummer-nach-Straße-Reihenfolge sowie deutsche Telefonformate (Schrägstrich, Klammer-Vorwahl, `(0)`, mehrteilige Nummern) werden gejoint; Datumsangaben sind explizit von der Telefon-Grammatik ausgenommen.
- **Steuernummer/USt-IdNr** (Schrägstrich-Gruppen bzw. EU-Präfix + 8–12 Ziffern) erkannt; die Klammerbereinigung (`clean_word`) zerstörte zuvor Vorwahlen in Klammern.
- **Overlap-/Prioritätsfix**: struktur-regex-belegte Tokens sind für Namens- und Telefonregeln reserviert, sodass keine Region eine andere überlappt und kein PII-Teil lesbar bleibt.
- **DoS-/Robustheitsgrenzen**: `MAX_TOKENS` (20000, O(n²)-Zeilenzuordnung), Konfidenzen werden auf endliche Werte in `[0,1]` geklemmt, Manifest-Fehler liefern klare `RuntimeError`s statt `KeyError`.

### Architektur & Tests
- `pii_classifier.py` (705 Z.) aufgeteilt in `pii_patterns`, `name_heuristics`, `layout_graph`, `adjacency_rules`, `span_rules`; `export_models.py` in `onnx_proto`, `gliner_export`, `ocr_export`, `features` (Runtime-Vertrag ohne Torch).
- **Torch-Entkopplung**: die Live-Pipeline (`pii_classifier`, `ocr_engine`, `redactor`) importiert die Trainings-Bibliothek nicht mehr; ein Test prüft per Subprozess, dass `torch` nicht geladen wird.
- **124 neue Regressionstests** (`tests/test_pii_detection.py`, `tests/test_hardening_infra.py`) inkl. ReDoS-Probes (100 000-Zeichen-Tokens), Overlap-Invariante und Manifest-Digest-Abgleich.
- **Lint/Typecheck**: `pyproject.toml` konfiguriert Ruff (`ruff check .`) und Mypy über die Runtime-Module; beide laufen lokal grün. Native Tests überspringen sauber, wenn `build/` auf dem Host nicht existiert (CI baut vorher).

### Sicherheit / Offline
- **PFX-Passwort-Leak im Build**: `run_tool` druckte `signtool … /p <Passwort>`; Argumente werden jetzt maskiert (`***`), und das selbstsignierte Zertifikat wird nur mit `PRIVATESHOT_TRUST_CERT=1` in `TrustedPublisher` importiert (vorher stillschweigend bei jedem Build). PowerShell-Pfade laufen über Umgebungsvariablen statt String-Interpolation; die Zertifikatsauswahl ist auf das PrivateShot-Subject gefiltert; fremde EXEs in `build/` werden nicht mehr mit dem Produktzertifikat signiert; Timestamping ist opt-in.
- **Offline-Guard** deckt nun `socket.SocketType`, `create_server`, `socketpair`, `fromfd`, `gethostbyname(_ex)`, `gethostbyaddr`, `ssl.wrap_socket`, `urlretrieve` ab und wird bei `psutil.AccessDenied` **fail-closed** (vorher wurde „0 Sockets" gemeldet). Der Generator-Bug (`except ImportError` um ein `yield`) ist behoben.
- **Deep-Scan-Worker**: der 12-Byte-Header wird vor jeder Allokation validiert (`FrameError` + JSON-Fehlerantwort, Exit 2), Pixel- und OCR-Metadaten-Puffer werden im `finally` genullt (auch im Fehlerfall), OCR-Text wird für den Prompt von Steuerzeichen befreit und auf 120 Zeichen gekappt (Prompt-Injection), Kalibrierwerte/Modell-Shape/Token-Schema werden validiert, und `max_pixels` skaliert bei degenerierten Seitenverhältnissen nicht mehr hoch. Bildbytes werden erst **innerhalb** des Offline-Locks gelesen.
- **Speichern**: Dateinamen werden bereinigt (reservierte Windows-Gerätenamen, illegale Zeichen, Endpunkte/Leerzeichen, `.png`-Suffix), Regionen werden auf Bildgrenzen geklemmt, 3-Kanal-Puffer unterstützt, und der Rohpuffer wird **auch bei Schreibfehlern** genullt.
- **GDI-Capture**: Handle-Prüfungen (`GetDC`/`CreateCompatibleDC`/`Bitmap`/`BitBlt`/`GetDIBits`) und `try/finally`-Freigabe beheben Lecks auf Fehlerpfaden.
- `package_portable.py` löschte per Glob **jedes** `PrivateShot_Portable_v*`-Verzeichnis (inkl. Junction-Folgen); jetzt exakt das eigene Ziel, mit Reparse-Point-Ablehnung. `desktop_gui.py` startet nicht mehr hart bei defektem Manifest und nutzt den Puffer-Stride statt `w*c`.

## [1.9.4] - 2026-11-25 — Namenslisten richtig getrennt, Lern-Test über den echten Speicherweg, keine Fehlalarme mehr am Testkorpus; Detektoren für Geburtsdatum, Steuer-ID und Kartennummer

Das Tag `v1.9.3` und das Portable-Paket 1.9.3 enthalten diese Änderungen nicht (erst ab 1.9.4).

### Erkennung (`src/native/privateshot_inference.cpp`, `src/native/name_list.*`)
- **Testkorpus gemessen, dann gezielt ergänzt**: Auf demselben Korpus vorher 614 von 782 Vorkommen rot (79 %) und 22 Fehlalarme, nach den Detektoren 723 von 782 (92 %) und 7 Fehlalarme, nach den Korrekturen für Namenslisten und Fehlalarme 726 von 773 (94 %) und 0 Fehlalarme. Der Korpus hat dabei zwei Lern-Bilder verloren und zwei andere bekommen (782 → 773 Vorkommen).
- **Geburtsdatum unter einer Spaltenüberschrift** („Geburtsdatum", „Date of birth"): 7 von 42 → 42 von 42. Bisher sah das Layout-Netz nur die Wörter links vom Datum in derselben Zeile.
- **Deutsche Steuer-ID**: elf Ziffern, Prüfziffer nach ISO 7064 mod 11,10; ohne passende Prüfziffer nur hinter einer Beschriftung wie „Steuer-ID". 0 von 23 → 23 von 23.
- **Kartennummer in vier Gruppen**: Luhn-Prüfziffer; ohne passende Prüfziffer wird die vierergruppen-Form gelb (Prüfkasten).
- **13-stellige Artikelnummern** mit gültiger GS1-Prüfziffer und Kartennummern mit gültiger Luhn-Ziffer fallen nicht mehr unter die Telefonregel.
- **IBAN in längeren Stücken**: Der Detektor nimmt Stücke bis 9 Zeichen und nutzt den längsten Anfang, der eine vollständige IBAN ist.
- **Mail-Listen**: Neben einer Betreff-Spalte gilt die Spalte „Von" als Personenspalte.
- **Straßen**: zusätzliche Endungen wie „-berg", „-hof", „-graben"; API-Schlüssel der Form `AKIA…` auch mit klein gelesenen Buchstaben.
- **Namen in Aufzählungen** („Rafael Vogel, Lena Winkler, Jonas Sommer"): Das Sprachmodell markierte alle Wörter der Liste als Person (1,00), aber die Regel-Schicht klebte sie verschoben zusammen („Vogel, Lena", „Sommer, Marie") und ließ die echten Nachnamen offen. Neu ist die reine Funktion `FindNameListSpans` in `src/native/name_list.cpp` (Pass B0): Mindestens zwei durch Komma oder „und" getrennte Stücke mit je zwei benachbarten Personenwörtern bilden die Namen. Dazu drei Sperren: Die Komma-Umkehr „Nachname, Vorname" greift nicht, wenn vor dem Nachnamen schon ein Personenwort steht; „Vorname Nachname," wird auch gepaart, wenn ein Name folgt; und die Komma-Vervollständigung am Ende (Schritt 8d) zieht Namen nicht über ein trennendes Komma zusammen.
- **Lernen verschlechtert die Erkennung nicht mehr**: Mit geladenem Lernspeicher klebte Schritt 8d die Liste über gelernte Einzelwörter wieder zusammen, und ein falsch gelesener Vorname („Tim" → „Tm") blieb neben dem gelernten Nachnamen offen. Beides ist behoben; ein Großbuchstaben-Fragment von ein bis zwei Buchstaben direkt vor einem gelernten Wort gehört jetzt mit in den Kasten.
- **Lern-Test über den echten Speicherweg** (`PrivateShot.exe --dev-diag … --learn-boxes … --rescan`, `CommitUserLearningAndSave`): Acht klein geschriebene Chat-Namen, vorher 0 von 8 erkannt; nach acht handgezogenen Kästchen und dem Speichern 32 Fingerabdrücke ohne Klartext, und auf dem verschobenen zweiten Bild alle acht Namen rot. Voraussetzung war, dass die Wörter nicht schon von einer anderen Regel verbraucht sind, was vor der Korrektur der Namenslisten der Fall war.
- **Empfindlichkeit**: Jedes Speichern mit nachgezogenem Namen erhöht `ner_sensitivity_bias` um 0,04 (höchstens 0,25). Am Korpus mit dem Wert am Maximum gemessen: 727 von 773 Vorkommen rot, 0 Fehlalarme (ohne Lernspeicher 726 und 0).
- **Fehlalarme** (7 → 0 am Korpus): Fenstertitel wie „Zeiterfassung — Musterwerke ERP" (die Abfolge Sortierpräfix und abgekürzter Nachname am Zeilenende ging dem Modell voran); „Liebe Kolleginnen und Kollegen" (Plural-Anrede); „Danke Yusuf! Und danke" (Ausrufezeichen beendet den Namen; galt in vier Regeln); Spaltenkopf „E-Mail" als Adresse; Schlussformel „Viele Grüße" und Anredezeile „Hallo Claudia," als Einträge einer Personenliste; ein drittes Namenwort nach einem Punkt („Birte Albrecht. Bitte …").

### Testkorpus und Bericht (`benchmarks/make_testkorpus.py`, `benchmarks/testkorpus/`, `benchmarks/testkorpus_eval.py`)
- **Korpus mit erfundenen Daten**: 15 mit Windows-Schrift gerenderte Programmfenster, eine Webseite für den Browser, Rechnung, Arbeitsvertrag, Mitarbeiterliste, Scan, Foto eines Briefs, zwei E-Mails, eine Outlook-Notiz, ein 60-Seiten-Vertrag, Dateien ohne Personendaten als Negativkontrolle.
- **Lern-Bilder**: `S14_Lernen_Chat_klein_A.png` und `S15_Lernen_Chat_klein_B_verschoben.png` zeigen einen Chat mit acht klein geschriebenen Namen. Klein geschriebene Wörter erkennt das Programm nicht als Namen (gemessen 0 von 8; groß geschrieben 7 bis 8 von 8, auch bei erfundenen seltenen Namen), deshalb eignen sie sich für den Lern-Test. Die bisherigen Lern-Bilder sind jetzt `S11_Namensliste_im_Satz.png` (9 von 9 ohne Lernen).
- **`ERWARTET.json`** listet je Datei jeden Fund, den eine korrekte Erkennung finden muss; `Testleitfaden.md` erklärt das Durchtesten von Hand inklusive Lern-Test in vier Schritten.
- **Automatischer Bericht** je Datei und Typ; jedes Vorkommen wird einzeln geprüft. Die Lern-Bilder werden nur aufgezählt, weil sie ohne Lernspeicher absichtlich nicht erkannt werden.
- `benchmarks/build_bench.py`: Compiler-Ausgabe wird auch bei Meldungen mit Umlauten gelesen (vorher brach der Bau der Mess-Exe ab).
- Selbsttest `--self-test` prüft die Namenslisten-Aufteilung (`RunNameListSelfTest`, acht Fälle).

### Offen (gemessen)
- Namen in Sätzen und im Lesebereich von Mailprogrammen: Outlook-Lesebereich 8 Funde, Arbeitsvertrag 5, Kundenprofil 2, E-Mail mit Anhang 1.
- Stark komprimiertes JPEG (Texterkennung liest nichts, 13 Funde), Foto eines Briefs (3), Schrift in 11 px (3), eine IBAN in einem kleinen Feld (1).
- Klein geschriebene Namen nur nach dem Lernen.

## [1.9.3] - 2026-11-25 — Datei-Wächter: Kopie statt Überschreiben, nichts Ungeprüftes wird vernichtet; offene Prüfkästen fragen immer nach; Vornamen zählen; Doku-Korrektur nach Code-Review
### Datei-Wächter: sicheres Schreiben (`src/native/file_guard.h`, `src/native/file_guard_engine.cpp`, `src/native/file_guard_ui.*`)
- **Geschwärzte Kopie als Standard (`GuardReplaceMode`, `FindFreeRedactedCopyPath`, `GuardItemStatus::COPY_CREATED`)**:
  - „Sofort schwärzen“ und die Editor-Übergabe schreiben `<Name>_geschwaerzt.<Endung>` (PDF `.pdf`, WebP `.png`) neben das Original; ist der Name vergeben, folgt ` (2)`, ` (3)` … Vorhandene Dateien werden nie überschrieben. Das Original bleibt unverändert, der Eintrag zeigt „Kopie erstellt“, und eine Nachfrage bietet an, das Original in den Papierkorb zu verschieben.
  - Originale ersetzen (bisheriges Verhalten inkl. exaktem `FILETIME`-Erhalt) ist eine Option unter „Ansicht & Mehr → Datei-Wächter: Originale direkt ersetzen“ (`replace_mode=1` in `privateshot_guard.cfg`).
- **Änderungsprüfung vor jedem Schreiben (`QuickContentFingerprint`, `FileWriteGuard`)**: Größe, Änderungszeit und ein FNV-1a-Fingerabdruck des Dateiinhalts werden mit den Werten vom Scan verglichen; bei Abweichung wird abgebrochen. `FileWriteGuard` hält die Datei während des Vorgangs ohne Schreib- und Löschfreigabe offen. Bisher wurden die Kästen der geprüften Fassung auch auf eine zwischenzeitlich geänderte Datei gebrannt.
- **Nichts Ungeprüftes wird vernichtet (`pages_not_checked`, `export_complete`, `StreamDocumentPages`)**:
  - Der Scan führt, wie viele Seiten und Anhänge er nicht geprüft hat: PDF-Seiten über 50, Anhänge über 24, Anhänge, die weder Bild noch PDF sind, unlesbare PDF-Anhänge und gekürzte Mail-Texte. Die Liste zeigt „50 Seiten geprüft, 1 nicht geprüft“.
  - Solche Dateien werden im Ersetz-Modus abgelehnt (stattdessen Kopie mit den geprüften Seiten), solche Mails nach dem PDF-Export nie gelöscht, und vor dem Löschen des Originals warnt ein eigener Dialog. Bisher wurde ein PDF mit mehr als 50 Seiten beim Ersetzen stillschweigend auf 50 Seiten gekürzt.
- **Gelbe Prüfkästen fragen nach (`ConfirmRedactAction`, `redact_review_regions`)**: „Sofort schwärzen“ fragt bei offenen Prüfkästen, ob sie vorsorglich geschwärzt werden sollen; bei der Editor-Übergabe werden sie auf den nicht bearbeiteten Seiten vorsorglich geschwärzt. Bisher blieben sie in der Ausgabedatei lesbar. E-Mails mit unvollständigem Export bieten das Löschen des Originals nicht an.
- **Fehlerkorrekturen**: Hängender Zeiger in `ActionOpenDeleteMenu` und `ActionInstantRedactAndReplace` (ein Zeiger in die Trefferliste wurde erst nach dem modalen Dialog gelesen, während ein laufender Scan die Liste neu belegt). Gemeinsame Sperre `InferenceEngine::Impl::state_mu` serialisiert `ClassifyTokens` gegen `CommitUserLearningAndSave` und `ResetHeuristics` (Datei-Scan-Thread und UI-Thread teilen eine Engine).
- **Selbsttest `--test-file-guard`** um Kopie-Standard, zweite Kopie als ` (2)`, Ablehnung einer geänderten Datei (bei identischer Größe und Zeit), Ersetz-Modus, 51-Seiten-PDF, E-Mail mit ZIP-Anhang und persistierten Ersetz-Modus erweitert.
### Screenshot-Editor (`src/native/main_win32.cpp`)
- **Rückfrage bei offenen Prüfkästen bei jedem Export (`AskAboutOpenDoubts`)**: Beim PNG-Speichern und beim Übernehmen einer Datei aus dem Editor wird gefragt, ob offene gelbe Kästen vorsorglich geschwärzt werden sollen. Bisher geschah das nur, während der Tiefenscan lief; ohne installiertes Tiefenscan-Modell wurden sie ungeschwärzt gespeichert.
- **Isolierte Vornamen gezählt und per Klick schwärzbar (`ID_BTN_REDACT_FIRSTNAMES`)**: Neue Schaltfläche „Vornamen [○] — N schwärzen“ neben „Prüffälle [▲]“; die Seitenleiste zeigt „davon N Vornamen“. Die Regel selbst (isolierte Vornamen = `SAFE`) bleibt.
- **Hinweis bei fehlender Texterkennung**: Hat die Texterkennung keinen Text gelesen, steht das in der Seitenleiste statt „Keine personenbezogenen Daten automatisch erkannt“.
### Dokumentation nach Code-Review
- `BENCHMARK_REPORT.md`: Die Angabe „F1 1,000“ für die produktive Engine stammte aus einer Messung mit Ground-Truth-Tokens ohne OCR in der Python-Pipeline und ist zurückgezogen. Alle Trefferquoten sind als synthetisch gekennzeichnet; Modellnamen und Gewichtsgröße des Tiefenscans (1,94 GB) sind korrigiert.
- `README.md`, `ARCHITECTURE_NOTE.md`, `PrivateShot_Hilfe.html`: Das 748-KB-Layout-Netz wird nicht mehr als GLiNER2.5-Modell geführt. Lizenzgrenze der LFM Open License v1.0 (10 Mio. USD Jahresumsatz) aufgenommen. Grenzen des Datei-Wächters (keine Office-Formate, 50-Seiten-Limit, keine Metadaten, keine Gesichter oder Handschrift, keine Prüfsummen) und die selbstsignierte Signatur sind ausgewiesen; Abschnitt „Bekannte Grenzen“ in der README.
- Version `1.9.3` (`resources.rc`, `installer.rc`, `installer_main.cpp`, `main_win32.cpp`, `build_native.py`, `package_portable.py`).

## [1.9.2] - 2026-11-19 — Ganzdatei-DSGVO-Kontextprüfung im Datei-Wächter, 3-Stufen-Live-Filterleiste ohne Neu-Scan & 1-Klick-Ordner-Ausschluss
### Datei-Wächter-Präzision & Kontext-Steuerung (`src/native/file_guard.h`, `src/native/file_guard_engine.cpp`, `src/native/file_guard_ui.*`, `src/native/diag_pipe.cpp`, `src/native/main_win32.cpp`)
- **Ganzdatei-DSGVO-Kontextprüfung über alle Seiten & Bereiche (`TokensContainDocumentKeywords`, `RecomputeFindingCountsAndSanitize`, `0` Klartext auf Platte)**:
  - Bewertet Bilder, mehrseitige PDFs (Seite `1..N` gemeinsam) sowie `.msg`- und `.eml`-E-Mails (inkl. Bild-/PDF-Anhängen) unabhängig vom räumlichen Abstand auf der Seite nach ihrem **gesamten Dateikontext**: Echte Dokumente mit harten Personendaten (`IBAN`, `E-Mail`, `Telefon`, `Adresse`, `Geburtsdatum`, `Kreditkarte`, `Steuer-ID`, `Secret`), E-Mail-Dateien oder Personennamen in Verbindung mit Dokument-/Beleg-/Vertrags-/HR-/Finanz-/Medizin-Begriffen (`Rechnung`, `Gehaltsabrechnung`, `Arbeitsvertrag`, `Personalnummer`, `Geburtsdatum`, `Diagnose` u. v. m.) werden zuverlässig als DSGVO-relevant erkannt, während isolierte Einzelnamen auf Spiele-Screenshots oder Video-Captures ohne Dokumentbezug (`> 93 %` Fehlalarm-Reduktion) herausgefiltert werden. Sämtliche Vollseiten-OCR-Tokens werden weiterhin unmittelbar vor Verlassen des Seiten-Scans im RAM per `RtlSecureZeroMemory` genullt.
- **Interaktive 3-Stufen-Live-Filterleiste ohne Neu-Scan & Kontext-Badges (`FileGuardView`, `GuardFilterMode`)**:
  - Neue 3-Pillen-Filterleiste direkt über der `Trefferliste` mit Live-Zählern pro Modus und synchronisiertem Kopfleisten-Reiter-Badge: **`🎯 DSGVO-Kontext`** (Standard, `CONTEXT_GDPR`), **`💳 Harte Daten`** (`HARD_PII_ONLY`) und **`📋 Alle`** (`ALL_FINDINGS`, inkl. isolierter Einzelnamen). Das Umschalten filtert bereits gescannte Treffer verzögerungsfrei ohne erneuten Datei-Scan; **`Alle ignorieren`** wirkt gezielt auf die aktuell gewählte Filteransicht.
  - Jede Trefferkarte (sowie die Metadaten-Karte rechts) zeigt ein prägnantes Kontext-Badge (`Ganzdatei-DSGVO`, `Bank/Kontakt`, `Beleg-Kontext` bzw. `Nur Einzelname`), sodass sofort erkennbar ist, warum eine Datei gemeldet wurde.
- **1-Klick-Ordner-Ausschluss & Ausschluss-Verwaltung (`🚫 Ordner ausschließen`, `privateshot_guard.cfg`, Version `1.9.2`)**:
  - Neue Schaltfläche **`🚫 Ordner ausschließen`** rechts in der Entscheidungs-Zentrale blendet den übergeordneten Ordner der gewählten Datei (samt Unterordnern) nach Sicherheitsrückfrage sofort dauerhaft aus der Bestands- und Live-Überwachung aus (mit Schutzhinweis bei direkten Laufwerkswurzeln wie `C:\`).
  - Unter **`Überwachte Ziele`** in der linken Spalte zeigt der neue Abschnitt **`🚫 Ausgeschlossene Ordner (<N>)`** sämtliche aktiven Ausschlüsse mit **`[×]`**-Schaltfläche zum jederzeitigen Aufheben; einheitliche Versionsanhebung auf **`1.9.2`** (`1,9,2,0`).

## [1.9.1] - 2026-11-19 — Lesbare Datei-Wächter-Prüfvorschau (`Prüfmodus` ↔ `Geschwärzt testen`), Ziehbarer `12 px`-Scrollbalken + `Alle ignorieren`, Persistente Diagnose-Pipe & Fehlalarm-Präzision
### Datei-Wächter-Bedienbarkeit & Erkennungspräzision (`src/native/file_guard_ui.*`, `src/native/main_win32.cpp`, `src/native/file_guard_engine.cpp`, `src/native/privateshot_inference.cpp`)
- **Lesbare Original-Prüfvorschau im `Datei-Wächter` statt Vorab-Schwärzung (`LoadPreviewForSelection`, `Paint`)**:
  - Entfernt das direkte schwarze Übermalen in `preview_bgra_`: Die ausgewählte Dokumentseite wird scharf skaliert und standardmäßig mit einem **halbtransparenten Prüf-Rahmen** (`Alpha 42` + kräftiger `2,0 px`-Rahmen) dargestellt, sodass der Nutzer auf seinen eigenen Dateien sofort lesen kann, was erkannt wurde.
  - Neuer Direkt-Umschalter **`👁 Vorschau: Prüfmodus (lesbar)`** ↔ **`👁 Vorschau: Geschwärzt testen`** oben rechts über der Vorschau zur sofortigen Endkontrolle der `#000000`-Schwärzung sowie einzeilige Fundstellen-Übersicht direkt unter der Vorschau (`Gefunden: „…“ (Name) • …`). Vollauflösungs-Puffer werden weiterhin sofort nach dem Skalieren und `preview_bgra_` samt `preview_regions_` bei jedem Auswahl-/Reiterwechsel sowie beim Schließen per `RtlSecureZeroMemory` (`0x00`) genullt.
- **Echter, per Maus ziehbarer `12 px`-Scrollbalken, Tastatursprünge & `Alle ignorieren` bei 200+ Treffern (`FileGuardView`, `MainWndProc`)**:
  - Ersetzt den bisherigen `4 px`-Indikatorstrich in der `Trefferliste` (sowie in der Pfadliste `Überwachte Pfade`) durch einen griffigen **`12 px` breiten Scrollbalken** mit sichtbarem Track, hervorgehobenem Thumb (`min_h = 32 px`, Hover-/Drag-Highlighting in `primary_bg`), Direkt-Sprung bei Track-Klick und flüssigem Maus-Ziehen (`SetCapture` / `OnLButtonUp`).
  - Ergänzt `Bild ↑` (`VK_PRIOR`), `Bild ↓` (`VK_NEXT`), `Pos1` (`VK_HOME`) und `Ende` (`VK_END`) inklusive automatischem Mitscrollen der ausgewählten Karte sowie den neuen Sammel-Button **„Alle ignorieren“** (mit Sicherheitsabfrage) neben „Erledigte ausblenden“.
- **Persistenter Status der lokalen Diagnose-Pipe & Version `1.9.1` (`privateshot_ui.cfg`, `resources.rc`, `installer.rc`, `package_portable.py`, `build_native.py`)**:
  - Speichert den Schalterzustand **`🟢 Lokale Diagnose-Pipe: AKTIV`** als `diag_pipe=1` (`0` als Standard bei Neuinstallation und `portable.mode`) in `privateshot_ui.cfg`, sodass eine eingeschaltete Diagnose-Pipe auch nach einem Update-Neustart aktiv bleibt, bis der Nutzer sie wieder ausschaltet; einheitliche Versionsanhebung auf **`1.9.1`** (`1,9,1,0`).

## [1.9.0] - 2026-11-19 — 3-Schichten-gesicherte Lokale Diagnose-Pipe (`SID + DPAPI`), `tools/diag_client.py` & Datei-Wächter Laufwerks-Tuning
### Lokale Sicherheits-Diagnose & Scanner-Optimierung (`src/native/diag_pipe.h`, `src/native/diag_pipe.cpp`, `src/native/file_guard_ui.*`, `src/native/file_guard_engine.cpp`, `src/native/main_win32.cpp`, `tools/diag_client.py`)
- **3-Schichten-gesicherter lokaler Diagnose-Kanal (`SecureDiagPipeServer`, `0` Netzwerk-DLLs)**:
  - Reine Win32 Named Pipe (`\\.\pipe\PrivateShot_Diag_<SID>`) mit `PIPE_REJECT_REMOTE_CLIENTS` (harte Kernel-Sperre gegen Remote-/SMB-Zugriffe), strikter Benutzer-SDDL-DACL `D:P(A;;GA;;;<UserSID>)` sowie pro Sitzung via `BCryptGenRandom` erzeugtem 256-Bit-Token (`64` Hex-Zeichen), das ausschließlich DPAPI-verschlüsselt (`CryptProtectData` / `CRYPTPROTECT_UI_FORBIDDEN`) in `<config_dir>\diag_session.dpapi` abgelegt, zeitkonstant verglichen und beim Beenden sofort gelöscht wird.
  - **Standardmäßig AUS + transparenter UI-Sicherheitsschalter**: Sichtbarer Umschalter **`🔒 Lokale Diagnose-Pipe: AUS`** / **`🟢 Lokale Diagnose-Pipe: AKTIV (SID+DPAPI)`** (inkl. Live-Zähler `Anfragen: N`) unten links im `Datei-Wächter` sowie CLI-Option `--enable-diag-pipe` (`--guard-tab`). Race-freie Hauptthread-Synchronisation des Editor-Snapshots über `WM_DIAG_SNAPSHOT` (`WM_APP + 46`) und sofortige Nullung temporärer Diagnose-Pixelkopien via `InferenceEngine::SecureZeroAndVerify`.
- **Abhängigkeitsfreies Python-Diagnose-CLI (`tools/diag_client.py`)**:
  - 100 % Python-Standardbibliothek + `ctypes` (`crypt32.CryptUnprotectData` & `kernel32.CreateFileW`), unterstützt `status`, `findings`, `inspect-finding` (inkl. halbtransparentem Diagnose-PNG), `inspect-editor` und `control` (`start_scan`, `stop_scan`, `scan_folder`) mit sauberer UTF-8-JSON-Ausgabe.
- **Laufwerks-Scanner-Tuning & Selbsttest (`file_guard_engine.cpp`, `--test-diag-pipe`, `build_native.py`, `package_portable.py`)**:
  - Überspringt bei großen Laufwerks-Scans automatisch Entwickler-, Paket-, Cache- und Spiele-Verzeichnisse sowie winzige Icons/Sprites (`< 2048` Bytes, `< 120×50 px` oder quadratische Mini-Icons `<= 128 px`).
  - Neuer End-to-End-Selbsttest `PrivateShot.exe --test-diag-pipe` (prüft u. a. Token-Ablehnung `unauthorized`, DPAPI-Roundtrip, Live-Scan, Diagnose-PNG-Erzeugung & Bereinigung) fest in `build_native.py` und `package_portable.py` integriert; Versionsanhebung auf **`1.9.0`** (`1,9,0,0`).

## [1.8.0] - 2026-11-19 — Integrierter Offline-`Datei-Wächter` (`F9`) für Bilder, mehrseitige PDFs, Outlook `.msg` & `.eml` mit Zeitstempel-Erhalt
### Bestands- & Echtzeitschutz lokaler Dateien (`src/native/file_guard.h`, `src/native/file_guard_engine.cpp`, `src/native/file_guard_ui.h`, `src/native/file_guard_ui.cpp`, `src/native/main_win32.cpp`)
- **Neuer Modus / Kopfleisten-Reiter `Datei-Wächter` (`F9`) direkt in `PrivateShot.exe` (0 Netzwerk-DLLs)**:
  - Prominenter Reiter-Umschalter **`Screenshot-Editor` ↔ `Datei-Wächter`** mit farbigem Zähler-Badge offener Treffer in der Kopfleiste bei vollständig unverändertem `Screenshot-Editor`-Workflow.
  - **Linke Spalte (Laufwerke & Überwachung)**: Schnellwahl erkannter Laufwerke (`ListAvailableDrives`), Ordnerauswahl (`+ Ordner wählen…`), Pfadliste mit `[×]`-Entfernen, Echtzeit-Watcher (`ReadDirectoryChangesW` mit Debounce & Selbst-Trigger-Sperre) sowie `Bestand jetzt prüfen` / `Scan stoppen` mit Live-Fortschrittsanzeige.
  - **Mittlere Spalte (Trefferliste)** & **Rechte Spalte (Vorschau & Entscheidungs-Zentrale)**: Prüft Bilder (`.png`, `.jpg`, `.jpeg`, `.bmp`, `.tif`, `.tiff`, `.gif`, `.webp`), mehrseitige `.pdf`-Dokumente (`Windows.Data.Pdf`) sowie gespeicherte Outlook-`.msg`- (`StgOpenStorage`) und `.eml`-Nachrichten inkl. Bild-/PDF-Anhängen rein im RAM (`RtlSecureZeroMemory` nach jeder Seite, `0` Klartext auf Platte; in `privateshot_guard.cfg` liegen nur Ordnerpfade & SHA-256-Metadaten-Fingerprints).
  - **4 Entscheidungs-Aktionen inkl. Editor-Brücke & 1:1-Zeitstempel-Erhalt**:
    1. *Im Editor bearbeiten & schwärzen* (übergibt jede beliebige Dokument-/Anhangseite in den `Screenshot-Editor` mit Direktaktion **`Originaldatei geschwärzt ersetzen (Zeitstempel behalten)`**),
    2. *Sofort schwärzen & Original ersetzen* (atomare Ersetzung mit Wiederherstellung von `ftCreate`/`ftAccess`/`ftWrite` via `SetFileTime`; PDFs & `_geschwaerzt.pdf`-Mail-Exporte als Flattened Image-PDF ohne kopierbaren Text-Layer),
    3. *Datei löschen…* (Papierkorb oder physisches `0x00`-Überschreiben & Löschen),
    4. *Unbedenklich / Ignorieren* + *Erledigte ausblenden*.
- **Selbsttest & Build-Pipeline (`--test-file-guard`, `build_native.py`, `package_portable.py`)**:
  - End-to-End-Selbsttest `PrivateShot.exe --test-file-guard` (synthetisches `.png` mit historischem Zeitstempel, `.eml` & OLE2 `.msg`, Flattened-PDF-Export, `0x00`-Wipe & Live-Watcher) fest in `build_native.py` und `package_portable.py` integriert; Versionsanhebung auf **`1.8.0`** (`1,8,0,0`).

## [1.7.4] - 2026-11-19 — Rechtsklick-Sammelfreigabe (ganze Spalten mit einem Zug freigeben) & Portables Komplettpaket
### Interaktive Steuerung & Paketierung (`src/native/main_win32.cpp`, `package_portable.py`)
- **Grüner Sammel-Freigaberahmen per Rechtsklick-Ziehen (`dragging_safe`)**:
  - Mit gedrückter **rechter Maustaste** lässt sich jetzt analog zum Linksklick-Schwärzungsrahmen ein grüner Auswahlrahmen über eine komplette Tabellenspalte oder einen Bereich ziehen: Alle überlappten Boxen werden auf einen Schlag auf `SAFE` (Grün / lesbar) gesetzt bzw. manuelle Boxen darin entfernt. Ein kurzer Rechtsklick ohne Ziehen gibt wie gewohnt eine einzelne Box frei.
- **Portables Komplettpaket (`PrivateShot_Portable_v1.7.4` + `.zip`)** aktualisiert und selbstverifiziert.

## [1.7.3] - 2026-11-19 — Überlappendes Kachel-OCR (`> 4096 px`), Adaptive RDP-Nachschärfung, Unschärfe-Blatt-Rettung & Spaltensperre (`Auftrag`/`Leistung`)
### 1440p / 4K / Remote-Desktop TreeView-Erkennung (`src/native/privateshot_inference.cpp`)
- **Überlappendes High-Res Kachel-OCR (`RunWindowsMediaOcr`) & Adaptive Unsharp-Maske**:
  - Umgeht das harte `4096`-Pixel-Limit (`MaxImageDimension`) von `Windows.Media.Ocr` auf `1920×1080`-, `2560×1440`-, `4K`- und Multi-Monitor-Screenshots durch überlappende Kacheln mit Naht-Deduplizierung, sodass kleine 8–11px-TreeView-Schriften stets die volle `2,5–3,25×`-Skalierung erhalten (statt `1,58×` auf `2560×1440`).
  - Eine kantenschonende 3×3-Nachschärfung greift gezielt nur bei unscharfen/komprimierten Aufnahmen (`avg_edge_jump < 82`, z. B. Remote-Desktop/AnyDesk/Citrix), während scharfe native ClearType-Screenshots unverändert bleiben.
- **TreeView-Blatt-Rettung bei teilweiser Unlesbarkeit (`Step 8b.3`, `Step 8d`, `IsSortOrCodeToken`, `CleanLfmAlphaToken`)**:
  - Vervollständigt 2–3-teilige Mitarbeiterzeilen in bestätigten Personen-Stapeln auch dann, wenn eine Hälfte wegen starker Kompressionsunschärfe als `InkToken` (`U+FFFD`) oder OCR-Fragment vorliegt, schließt 3-Wort-Zeilen (`Nachname, Vorname Zweitname` inkl. verlesenem Endzeichen wie `'Hadda4'`) lückenlos zusammen und verhindert Punkt-verstümmelte Fehl-Regexes (`^[A-Z][a-z]{4}\d[a-z]\.[a-z]$`).
- **Tabellen- & Ordnerschutz (`header_kind`, `UIStopwords`)**:
  - Ergänzt `Auftrag`, `Leistung`, `Beginndatum`, `Enddatum`, `Von`, `Bis`, `Gerätetyp` in `COL_ATOMIC` sowie Schicht-/Gruppenkürzel (`Mo-Fr`, `Woe`, `Objektleitung`, `Putzkraft`, `Manuell verändert`, `Abholung`), wodurch Fehl-Schwärzungen in Buchungstabellen von `30` auf `0` sinken.

## [1.7.2] - 2026-11-18 — Atomare `Nachname, Vorname`-Vervollständigung, TreeView-Ordnerschutz, Split-Pane-Sperre & System-1-Adapter-Begrenzung
### Erkennungsqualität & Schutz vor Fehl-Schwärzungen nach `F5` (`src/native/privateshot_inference.cpp`)
- **Atomare `Nachname, Vorname [Zweitname]`-Vereinheitlichung (`Step 8d`) & erweiterte Namensformen (`IsCamelCaseIdentifier`, `IsTwoUpperPrefixName`)**:
  - Nach `Step 8c` vereinheitlicht ein neuer Abschluss-Pass jede kompakte `Nachname, Vorname`- (und 3-Wort-`Nachname, Vorname Zweitname`-)Zeile zu einer vollständigen `FULL_NAME`-Box, sobald mindestens ein Wort der Zeile bestätigt ist — halbe Schwärzungen (nur Nachname oder nur Vorname geschwärzt) werden vollständig verhindert.
  - `IsCamelCaseIdentifier` lässt ERP-Nachnamen mit einzelnem Großbuchstaben am Wortende (z. B. `DiljiR`) zu, und `IsTwoUpperPrefixName` akzeptiert 2-Großbuchstaben-Präfixnamen (z. B. `GAvdylaj`, `ADilji`) in Komma-Listen und TreeViews.
- **TreeView-Komma-Stapel, Ordnerschutz & Split-Pane-Lückensperre (`Step 2`, `Step 8b.3`)**:
  - `aligned_comma_stack` erfasst eingerückte `Nachname, Vorname`-Zeilen über benachbarte TreeView-Ebenen hinweg (`±48 px` / `3× Zeilenhöhe`) inkl. nicht-deutscher Namen in dichten Personen-Stapeln (`>= 4` Zeilen).
  - In überwiegend kommagetrennten TreeViews (`>= 60 %` bestätigte Geschwister mit Komma) werden ordnerartige Zeilen ohne Komma (`MW3 MA (Mo-Fr)`, `Weber Güglingen`, `Objektleitung`, `Springer`) nicht mehr fälschlich mitgeschwärzt.
  - Verschärfte Block-Lückengrenzen (`<= max(64, 4× Zeilenhöhe)`) und `adj_gap_multiplier <= 2,35` verhindern horizontale Fehlmischungen über den Split-Pane-Trenner hinweg (z. B. linker TreeView in rechte `Tagessaldo`-Box).
- **Gebremster System-1-Adapter & korrigierte Alt-Regex-Bereinigung (`Step 8c`, `ClampS1Weight`, `LoadHeuristics`)**:
  - Spalten-Gewichte (`s1_delta_w[9]`, `[13]`) sind auf `<= 0,45` begrenzt; die 1-Wort- und 2-Wort-Adapter-Promotions verlangen nun echtes NER-Personensignal (`PER >= 0,35` bzw. `>= 0,25`), sodass wiederholte `F5`-Klicks niemals UI-/Tabellenfelder (`Pause`, `Arbeitsbeginn`, `Abholung`, `Manuell verändert`, `Zeitbuchungen`) als Personennamen schwärzen.
  - `looks_like_garbled_name_rx` ignoriert `'-'` innerhalb von Zeichenklassen (`[A-Z]`, `[a-z]`) und räumt veraltete OCR-Fehl-Regexes beim Start zuverlässig auf.

## [1.7.1] - 2026-11-18 — TreeView-Icon- & OCR-Bereinigung, grafische Baum-Präfixe, Splitter-Schutz & Lern-Ausbreitung
### TreeView-Namenserkennung & Lernen (`src/native/privateshot_inference.cpp`, `src/native/main_win32.cpp`)
- **Angeklebte TreeView-Icons & OCR-Zifferndreher bereinigt (`CleanWord`, `CleanLfmAlphaToken`, `SynthesizeAnonymizedCodeRegex`)**:
  - Entfernt führende Baum-/Benutzer-Icon-Buchstaben (`OMüller`, `DSchmidt`, `vMüller`) sowie nachgestellte/innere OCR-Zifferndreher (`Meier1`, `Müll3r1`), verhindert falsche Mini-Regex-Generierung (`^[A-Z]{2}[a-z]{3}\d$`) aus verlesenen Namen und räumt entsprechende Altlasten in `LoadHeuristics` beim Laden automatisch auf (`healed_poisoned`). `RunWindowsMediaOcr` trennt auch `01Weber,Hannah` am Komma, solange beidseitig `>= 2` Buchstaben stehen.
- **Grafische TreeView-Icons (`U+FFFD`), Multi-Level-Einrückung & Splitter-Schutz (`Step 8b.3`, Tabellenerkennung)**:
  - Behandelt `InkToken`-Icons und gefaltete/bereinigte Wortanfänge sauber als `tr.has_prefix = true`, verhindert mit `-1` bei `CountUtf8Letters` das Überspringen leicht verlesener Namen als Baum-Glyphe, schützt linke TreeViews vor `>= 2`-spaltigen Tabellen rechts des Splitters (`min_allowed_table_x`) und breitet gelernte TreeView-Knoten (`learned_siblings >= 1`) über benachbarte Einrückungsebenen hinweg auf Geschwisterknoten aus.

## [1.7.0] - 2026-11-18 — Zuverlässiges `F5`/Rescan-Lernen, Box-Stretch- & TreeView-Vervollständigung, Selbstheilung, 6 Schutz-Ebenen (`F4`) & Voll-Nummern-Scanner
### Zuverlässigeres Musterlernen, TreeView-Namen & Version `1.7.0` (`src/native/privateshot_inference.cpp`, `src/native/main_win32.cpp`)
- **Box-Strecken über ein 2. Wort & Schutz gegen angekratzte Nachbarzeilen (`CommitUserLearningAndSave`)**:
  - `collect_covered` erfasst aufgezogene oder verschobene Boxen bereits ab `25 %` horizontaler Überdeckung (`vx >= 0,25`) sicher auf dem 2. Wort und entfernt alte Token-Bindungen sauber beim Verkleinern. Gleichzeitig filtert die Einzeilen-Prüfung (`single_line_box`, `< 55 %` Höhenüberlappung) versehentlich angekratzte Nachbarzeilen zuverlässig aus, und jede `>= 2`-Zeilen-Auswahl wird strikt zeilenweise zerlegt (`process_slice`), damit sich Nachbarzeilen nie in Paar-Hashes vermischen.
- **Selbstheilende KI-Gewichte & Hysterese gegen Negativ-Vergiftung (`LoadHeuristics`, `CommitUserLearningAndSave`)**:
  - Begrenzt `ner_sensitivity_bias` auf `[-0.04, +0.25]` (vorher `-0.20`) und schützt positive Personengewichte (`s1_delta_w[0]` NER-PER, `s1_delta_w[3]` PER-Kontrastmarge `>= 0.0`) sowie `#shape:`-Regeln über Neustarts hinweg. Bereits vergiftete lokale Profildaten (`-0.16`) heilen beim Laden selbstständig aus; Abwahlen senken den Bias erst nach `2×`-Hysterese und niemals für Tokens, die weiterhin durch andere rote Boxen abgedeckt sind. Vergrößerte rote Boxen (`user_overridden`) aktualisieren nun ebenfalls `adj_gap_multiplier` (bis `3.8×`) und `ner_sensitivity_bias`.
- **`Step 8a` Umlaut-/OCR-Fehlertoleranz & `Step 8b.3` Bidirektionale TreeView-Vervollständigung**:
  - `FoldedNameLookupKeys` + erweitertes `OcrConfusionAlphaKey` (ab 3 Buchstaben inkl. internem `I`/`1`→`l`, `ä/a`, `ö/o`, `ü/u`, `ß/ss`) sichern gelernte Namen & Wortpaare gegen kleine Scan-/Crop-Schwankungen. Ein einzelner bestätigter `FULL_NAME`-Treffer blockiert in `Step 8a` keine gelernte Paar-Verknüpfung mehr; `Step 8b.3` vervollständigt in TreeViews nun ab `>= 2` Geschwisterzeilen bidirektional (`[links + FULL_NAME]` und `[FULL_NAME + rechts]`).
- **6 Schutz-Ebenen (`F4` `Schutz-Ebenen ▾`), 3-Pass-Telefonstapel & `2× Grün`-Einzelkontakt-Freigabe** (Details siehe unten).

## [1.6.10] - 2026-11-18 — Whole-Number Phone Detection, Shape Learning & Number Question for the LFM-3 Deep Scan
### Detection, Learning & Deep Scan (`src/native/privateshot_inference.cpp`, `src/native/privateshot_inference.h`, `src/native/main_win32.cpp`, `benchmarks/`)
- **Line/cell-level phone scanner** replaces the single-token regex (`re_phone`), the 4-token span limit and the blanket table veto. A number is one run of adjacent digit groups and separators, bounded by line, block and table cell. Handles en dash, no-break space, OCR `O` for zero, `(0)` and extensions. Phone columns (header or majority of cells) and left-aligned stacks act as evidence.
  - Root cause of missed `+49 …` numbers: `CleanWord` strips `+` and `(`, so the old `cw[0] == '+'` check never matched.
  - `benchmarks/phone_fixture_suite.py`: 9/28 → 28/28 numbers fully redacted as `PHONE_NUMBER`, false positives 3 → 0 (the old code redacted `Auftrags-Nr. 0815 4711 2026` as a phone number).
  - Snapshot over 74 existing benchmark inputs: no region removed, 234 added, all `PHONE_NUMBER` in phone columns.
- **Shape learning for multi-group numbers** (`#shape:<head>:<group lengths>` in `custom_structural_regexes`): one anonymized rule per marked run instead of one regex per token. Before, marking `711 123456` taught `^\d{6}$`, which redacted half the number and every 6-digit personnel number.
  - `benchmarks/number_learning_suite.py`: 0/3 → 3/3 after learning, 0 false positives, no marked digit group in the heuristics file.
- **LFM-3 deep scan asks a second, number-specific question.** Until now the model was asked about person names only and never saw a digit. Hits are typed (`PS_DeepScanHit::data_type`), confident ones (`p >= 0.48`) are redacted as `PHONE_NUMBER` and distilled into shape rules on commit.
  - `benchmarks/lfm_number_deepscan_suite.py` (real model): 2/3 unusual phone formats answered yes, 0/4 non-phone numbers; hits are re-found by the fast scan afterwards.
- **Test tooling**: `bench_eval.exe` gets a `learn` mode that refuses to run unless `PRIVATESHOT_HEURISTICS_PATH` points to an isolated file.
- **Protection layers and profiles** (`PS_Category`, `ApplyCategoryPolicy`, dedicated toolbar button `Schutz-Ebenen ▾` / `F4` + synchronized `Ansicht & Mehr` submenu): six independently switchable layers (`PS_CAT_ALL = 63`: Names, Phone, E-Mail, Finance/Secrets, Addresses/DOB, Custom Learned Patterns `PS_CAT_CUSTOM = 32`) and three preset profiles (`Komplettschutz 6/6`, `Intern: Namen, Finanzen & Eigene Codes 3/6`, `Minimal: Nur Namen 1/6`). When any layer is disabled, the button switches to a high-contrast amber warning **`Schutz: Angepasst ⚠`** and the window title warns as well. Persisted with seamless `v1`→`v2` config migration (`31 → 63`) in `privateshot_ui.cfg`. Detection always runs for everything; disabled findings park their verdict as `SAFE`, survive `F5` re-classification when overridden via 1-click exception, and restore cleanly when re-enabled. `benchmarks/category_policy_suite.py` verifies all 6 layers and 3 profiles.
- **Per-contact 2× Green keyed whitelisting, stacked phone siblings & short extension `REVIEW`**:
  - Extending `CommitUserLearningAndSave` / `ClassifyTokens` / `RunNativeLfmDeepScan`, dismissing a specific `PHONE_NUMBER` or `EMAIL` twice hashes only its canonical contact key (`CanonicalPhoneHashInput` normalizing `+49 (0)` / `0049` / `0`, `CanonicalEmailHashInput` lowercased) with the DPAPI-wrapped installation HMAC-SHA-256 (`NameHash`), leaving all other phones/emails `REDACT` (immediately revoked on toggling back to `REDACT`).
  - Stacked phone coherence now promotes siblings below or above a single strict head (`aligned_adj >= 1`, left or right aligned) on compact contact rows; added OCR `'I'`/`'l'→'1'` normalization when `>= 2` real digits are present, `Kostenstelle` identifier veto (`-1`), and 3–5 digit labeled phone extensions (`Durchwahl: 4412`) flagged as `REVIEW` instead of silently dropped.
- **Keyed name fingerprints** (`hash_scheme: 2`): HMAC-SHA-256 under a random per-installation key stored only DPAPI-wrapped for the current Windows user, replacing unkeyed 64-bit FNV that could be tested against a name list by anyone holding the file. Older entries stay recognisable and are re-keyed when the word is seen again. Learned names no longer travel with the file to another user or machine. `benchmarks/hash_hardening_suite.py`: 10/10.
- **Fix found by the new layer test**: a digit sequence cut by a table column border (an IBAN directly under a phone column) left a tail like `0130 00` that was accepted as a phone number. Runs whose neighbour across the border is another digit group are now rejected; added as scene `s09` (phone suite 31/31, 0 false positives; 74-input snapshot unchanged).
- **Open finding, not fixed**: an IBAN written directly under a table is not detected as IBAN in that layout (same before this release).
- **Known limits**: numbers without `+`/`0` start outside phone columns and without a phone label are left to the deep scan or to one-time marking; the deep scan missed one invented format (`85 / 302 / 7716`).
- **Automatic deep scan on open questions** (`AssessDeepScanNeed`, `MaybeAutoTriggerLfmFallback`): after an accepted capture the deep scan starts by itself, once, when the fast scan left REVIEW regions or undecided multi-group numbers (>= 7 digits, not redacted, not behind an ID label) and the local model is installed. New checkbox in `Ansicht & Mehr` (default on, stored as the last field of `privateshot_ui.cfg`). `benchmarks/deepscan_trigger_suite.py`: 8/8 decisions correct (2 must start, 6 must not).
- **Deep scan as a real background job** (`StartLfmDeepScan`, `WM_LFM_DONE`): nothing in the window is blocked while it runs (before, every toolbar action returned early for the whole scan). One job at a time, the newest capture wins: a new capture, rescan, save or RAM clear cancels the running scan between model calls and its result is discarded. No queue of raw images is kept. The job's private image copy is zeroed after the model has seen it.
- **Doubts are yellow at once**: open multi-group numbers are shown as REVIEW regions of type `PHONE_NUMBER` right after the fast scan; the deep scan turns them red or green. A decision the user made meanwhile stands. Saving while the scan runs and doubts are open asks first (redact them / save as is / wait).
- **Ask only what is open, numbers without image tokens** (`PS_DeepScanOptions`): measured on CPU, model load 10-13 s (once per process), name question 14-17 s, number question with image 12-20 s, extra visual box search 24-32 s. The automatic run skips what is not needed and asks the number question text-only: about 5 s with a warm model, and 3/3 instead of 2/3 phone formats in the test. The manual button still runs the full scan.
- **Tests**: `--test-lfm-background` / `benchmarks/lfm_background_suite.py` play capture, action during scan and a second capture inside the real main window (9/9 checks). Not covered by a test: the save question dialog and mouse-driven edits during a scan.

## [1.6.9] - 2026-11-17 — Instant Pattern Learning (`Muster lernen` / `F5`), Auto-Learn on Rescan & Millimeter Crop-Shift OCR Invariance
### Immediate/Automatic Learning & Cross-Crop Stability (`src/native/main_win32.cpp`, `src/native/privateshot_inference.cpp`, `PrivateShot_Hilfe.html`)
- **Explicit Instant Learning Without PNG Export (`ID_BTN_LEARN_NOW` / `Muster lernen` / `F5` / `Ctrl+L`) & Automatic Multi-Row Bulk-Box Decomposition**:
  - Added a dedicated toolbar button (`Muster lernen`, shortcut `F5` or `Ctrl+L`) that commits all manual boxes and `REDACT`/`SAFE` overrides directly into `privateshot_heuristics.json` without saving a PNG, immediately re-runs `ClassifyTokens` on the open image so matching occurrences update live, and shows an explicit confirmation banner.
  - Replaced the single-box size rejection with **automatic line-by-line decomposition**: dragging one tall box down over an entire 50-row list automatically extracts each non-prose row into individual hashes, `P-XX` structural regexes, and System-1 weights (still skipping multi-word prose sentences).
- **Calibrated Native `LiquidAI/d1-2B-ONNX` DeepScan, Multi-Core Execution & Isolated `--dev-diag` Interface**:
  - Updated `RunNativeLfmDeepScan` to match Liquid AI's official `d1-2B` specification: untempered (`T=1.0`) logits before `CalibrateLfmMultiple`/`CalibrateLfmFoundBoxes` (as `Choice(multiple=True)` and `Boxes` are typed readouts), exact colon `slot_positions`, `question_ids = 1`, honorific-aware deduplicated candidate batching (`64` max candidates, `896x896` crisp vision grid), dedicated multi-core ORT `SessionOptions`, and official visual `Boxes` (`0..999`) fallback.
  - Disabled automatic slow `d1-2B-ONNX` escalation after normal screenshots (`MaybeAutoTriggerLfmFallback`) so normal captures always finish in `< 0.5s` (DeepScan runs explicitly via **LFM Tiefenscan** or `--dev-diag --run-lfm`).
  - Added isolated synthetic developer diagnostic CLI (`PrivateShot.exe --dev-diag`, using temporary isolated heuristics DB & 0 real user data) alongside `benchmarks/dev_50_entries_validation.py`.
- **Automatic Learn-on-Rescan Without Export**:
  - Launching a new snip or monitor capture (`RunInteractiveSnipOverlay`, `RunVisualMonitorPicker`) now automatically commits uncommitted user edits from the active screen before wiping/replacing `raw_bgra`, while `RAM löschen` (`ID_BTN_WIPE`) continues to discard without learning.
- **Millimeter Crop-Shift OCR Invariance (`RunWindowsMediaOcr`, Step `8b.3`)**:
  - Padded small/medium snips generously (`16 px` for `<1100 px`, `10 px` otherwise) with per-coordinate `left_bg`/`right_bg`/`top_bg`/`bot_bg` edge-strip medians (handling dark/light split layouts cleanly).
  - Filtered vertical-only border contrast edges out of row-band height estimation, lowered the band threshold from `>=3` to `>=1` (1–2 line snips no longer fall back to crop-area scaling), and quantized `desired_scale` to `0.25f` steps in `[1.50f, 3.25f]`.
  - Widened Step `8b.3` TreeView sibling indentation tolerance to `28 px` and enabled `small_prefixed_crop` support on 2–3 row snippets.
- **Stronger Cross-Column Hash & Short-Code Learning (`Step 8a`, `CommitUserLearningAndSave`, `SynthesizeAnonymizedCodeRegex`)**:
  - Removed the `block_id` veto on learned pair matching, widened horizontal column gap tolerance, added `CleanLfmAlphaToken` normalization fallback (`00001-Müller` / `OMüller`), added `OcrConfusionAlphaKey` strictly on `learned_name_hashes` (catching Windows OCR digit glitches like `"Hrv'0je"` → `"hrvoje"` on shifted crops), allowed 1-token middle separator/initial skips (`|`, `A.`), and indexed bidirectional `(p, q)` pairs across 2–4 token spans (plus lowercase non-prose manual tokens).
  - Extended `SynthesizeAnonymizedCodeRegex` to support 4-character mixed codes (e.g. `P-42`), pure 6–14 digit IDs, and `/` or `.` separators when paired with letters/hyphens and digits.
  - Note: Native `C++17` ONNX `LiquidAI/d1-2B-ONNX` DeepScan requires zero external Python runtime in portable bundles.
- **Accuracy, `F5` Edit Preservation, Live LFM-3 Context Hints & `v1.6.9` Consistency (`main_win32.cpp`, `privateshot_inference.cpp`, `PrivateShot_Hilfe.html`, PE `VERSIONINFO`, Docs)**:
  - Fixed `F5` (`Muster lernen`) in `CommitActiveScreenLearning` via `PreserveUserEditsOnReclassify`: fixed denominator bug (`frac_of_target` against `old_r`'s own area + bulk-token check so wide manual boxes over an existing `REDACT` sub-box are never discarded), preserved `user_overridden` `SAFE->REDACT` / `REVIEW->REDACT` toggles and resized/moved boxes, and verified in `--test-learning`.
  - Extended `RunNativeLfmDeepScan` (`is_person_redacted` + `emit_span`) so user-drawn boxes (`MANUAL_REDACTION` / `user_overridden`) provide live `[tree/list peer]` in-context hints to frozen `d1-2B-ONNX` weights while skipping permanently whitelisted `learned_safe_hashes`.
  - Fixed multi-scan COM/WinRT teardown stability in `RunWindowsMediaOcr` via `s_ocr_mtx` serialization and `winrt::clear_factory_cache()` prior to `winrt::uninit_apartment()`.
  - Added left-column sibling completion in `Step 8b.3`, majority-PER comma-stack coherence (`aligned_comma_stack`, fixing blue-highlighted ERP rows like `Seesemann, Ina`), blurry colon form-label matching (`IsColonPersonTriggerLabel`, fixing `125%`-blur `Vertretenn: Alena Šimková`), and German dossier nouns in `UIStopwords()` (`personalakte`, `patientenakte`, `mitarbeiterakte`, `stammblatt`, etc. — preventing false spans like `Personalakte Sabine Krämer`).
  - Streamlined the top toolbar from 17 to 10 core workflow buttons via **`Ansicht & Mehr ▾`** (`ID_BTN_MORE_MENU`, bundling theme/CVD profiles, safe-frame visibility, zoom, compact edge-slider toggle, demo loader, Help & About), added a contextual **`Ungelernte Korrekturen bereit -> Jetzt Muster lernen [F5]`** action card at the top of the right sidebar alongside dynamic green highlighting on `Muster lernen`, and added an explicit native learning confirmation dialog (`RunLearnStepDialog`) showing imported edits, `+Hashes`/`+Regex`, live page hits, and a 1-click **`Jetzt neu scannen (Test)`** button (plus enhanced save-time learning confirmation).
  - Unified version metadata (`1.6.9` / `1.6.9.0`) across `resources.rc`, `installer.rc`, `main_win32.cpp`, `installer_main.cpp`, `package_portable.py`, `PrivateShot_Hilfe.html` (also aligning Section 2/4/5 with multi-row decomposition, `F5` preservation, native C++17 LFM-3, and `--dev-diag`), `README.md`, `ARCHITECTURE_NOTE.md`, and `BENCHMARK_REPORT.md`.

---

## [1.6.8] - 2026-11-17 — Configurable Global Hotkeys (Conflict Protection), Graphical "Tasten & KI" Learning Center (`F8`) & Closed LFM-3 → System-1 Teacher-Student Distillation
### Shortcuts, Usability & Closed-Loop AI Learning (`src/native/main_win32.cpp`, `src/native/privateshot_inference.h`, `src/native/privateshot_inference.cpp`, `PrivateShot_Hilfe.html`)
- **User-Configurable Global Capture Hotkey with Live Conflict Detection (`ApplyGlobalCaptureHotkey`, Persisted in `privateshot_ui.cfg`)**:
  - Replaced the hardcoded `Ctrl+Shift+S` registration with a persistent, user-configurable hotkey engine supporting 1-click presets (`Strg+Shift+S`, `Strg+Alt+S`, `Strg+Shift+X`, `Alt+Druck`, `F9`), interactive key-recording (`⌨ Eigene Taste drücken...`), and complete deactivation (`⊘ Hotkey Aus`) to avoid collisions with third-party applications.
  - Automatically checks `RegisterHotKey` return status and displays a clear visual conflict warning if another Windows application blocks the chosen shortcut.
- **Closed 3-Stage Learning Loop (`System-1 KI ↔ LFM-3 Second Brain ↔ User Commit`)**:
  - Extended `CommitUserLearningAndSave` so that hits discovered or promoted by the multimodal `LiquidAI/d1-2B-ONNX` ("Second Brain") and confirmed by the user on Save are distilled directly into the fast C++17 System-1 adapter (`s1_delta_w`, 64-bit one-way token & pair hashes, `\d` structural regexes, `ner_sensitivity_bias`, `adj_gap_multiplier`, tracked via `lfm_teacher_distillations`). On the next screenshot, System-1 (`~0.3s`) recognizes the pattern immediately without needing LFM-3 again.
  - Added negative feedback distillation when the user overrides an LFM-3 proposal to `○ SICHER` (Green, guarded by 2-commit hysteresis).
- **Graphical "Tasten & KI" Learning & Shortcut Center (`ID_BTN_SHORTCUTS_AI` / `F8` / Clickable Status Bar)**:
  - Self-explanatory 3-card enterprise dialog visualizing: (1) Hotkey presets, custom key recorder & conflict status, (2) 3-stage flow diagram of the System-1 / LFM-3 / User learning chain, and (3) live measurable KPI tiles, bipolar weight bars (`Δw_PER`, `Δw_Margin`, `Δw_Col`, `Δw_Prose`), 1-click in-RAM **Live 2-Scan Learning Verification**, and heuristics reset.

---

## [1.6.7] - 2026-11-17 — Multi-Resolution Windows Icon, PE `VERSIONINFO`, In-App "Program by Ralle1976" Info Dialog & Zero-Footprint Portable Package
### Branding, Icon, Program Info & Portable Bundle (`src/native/privateshot.ico`, `resources.rc`, `installer.rc`, `main_win32.cpp`, `privateshot_inference.cpp`)
- **Multi-Resolution Enterprise Application Icon (`16px`–`256px` `privateshot.ico`) & PE `VERSIONINFO`**:
  - Embedded `IDI_APP_ICON` / `IDI_SETUP_ICON` and full Windows `VS_VERSION_INFO` (`ProductName = "PrivateShot by Ralle1976"`, `CompanyName = "Ralle1976"`, `FileVersion = "1.6.7.0"`) into both `PrivateShot.exe` and `PrivateShot-Setup.exe`, and registered `hIcon`/`hIconSm` on Win32 window classes for Explorer, Taskbar, Title Bar, and `Alt+Tab`.
- **In-App Program Info / About Dialog (`Info` Button, `F1`, Clickable Brand Badge & Title-Bar System Menu)**:
  - Added native GDI+ `Über PrivateShot` dialog (`Program by Ralle1976`, `https://github.com/Ralle1976/PrivateShot`, live ONNX Runtime version, active Portable/Desktop mode indicator, offline/RAM/SHA-256 guarantees, 1-click manual launcher & offline clipboard copy).
- **Zero-Footprint Portable Mode (`portable.mode`) & Ready-to-Copy Portable Package**:
  - When `portable.mode` sits next to `PrivateShot.exe`, both `privateshot_ui.cfg` and `privateshot_heuristics.json` stay inside the portable directory (0 `%APPDATA%` or Registry traces, with automatic read-only network-share fallback).

---

## [1.6.6] - 2026-11-17 — Dynamic User-Configurable Capture Delay (`1–120 s`), Slider/Numeric Dialog & Live Countdown Controls
### Capture Timer & UX (`src/native/main_win32.cpp`, `PrivateShot_Hilfe.html`)
- **Freely Adjustable Capture Delay (`1–120` Seconds, Persisted in `privateshot_ui.cfg`)**:
  - Replaced the fixed `3s` delay across the Main Toolbar (`▾` split button), Hero Card, Visual Multi-Monitor Picker, and Top-Edge Slider with a dynamic user-configurable timer (`1s..120s`).
  - Adjustable via **Mouse-Wheel scroll** directly over any Timer button (`±1s`), **Popup Menu** (`1s, 2s, 3s, 5s, 8s, 10s, 15s, 20s, 30s, 45s, 60s` via `▾`, right-click, or `F7`), or the native **Custom Delay Dialog** (`PrivateShotDelayDialog`) featuring direct keyboard number entry, `[-5s]/[-1s]/[+1s]/[+5s]` steppers, and a smooth draggable slider.
- **Live Non-Activating Countdown Controls (`RunNonActivatingCountdown`)**:
  - Upgraded the floating `WS_EX_NOACTIVATE` countdown pill to exact `steady_clock` timing with a live progress bar and non-focus-stealing **`+5s`**, **`Sofort`**, and **`✕` (Cancel)** buttons while counting down.

---

## [1.6.5] - 2026-11-17 — Enterprise Neutral Color Overhaul & 5 Dedicated Color-Blindness Accessibility Profiles
### Visual Appearance & Accessibility (`src/native/main_win32.cpp`, `src/native/installer_main.cpp`, `PrivateShot_Hilfe.html`)
- **Eliminated "AI Vibe-Coding" Neon Rainbow Styling (Zero Layout Changes)**:
  - Replaced dark blue-slate (`#0F172A`) + neon emerald/cyan/indigo/purple rainbow buttons across the main window, Multi-Monitor Picker, Snip Overlay, Edge-Slider, Setup Wizard, and Offline HTML Manual with a calm, Windows-native **Enterprise Business Neutral** color system (**`Business Hell`** `#F3F4F6` / `#FFFFFF` / Corporate Navy `#1E3A5F` as default, plus optional **`Business Graphit`** `#18191C` / `#202226` true neutral charcoal).
- **5 Separate Color-Vision Deficiency (CVD) Schemas + Non-Color Redundancy (`Darstellung` / `F6`)**:
  - Added dedicated, per-user persisted (`privateshot_ui.cfg`) schemas tailored to each cone confusion axis: **Standard**, **Protanopie / Rot-Schwäche** (`#005AB5` Sapphire / `#C88A00` Gold), **Deuteranopie / Grün-Schwäche** (Okabe-Ito `#D55E00` Vermilion / `#0072B2` Cobalt), **Tritanopie / Blau-Gelb-Schwäche** (`#C81E1E` Carmine / `#007A87` Deep Petrol), and **Monochrom / Achromatopsie** (pure luminance + geometry).
  - Added toggleable **45° diagonal hatching + solid square marker (`■`)** for `SCHWÄRZEN`, **dashed border + triangle marker (`▲`)** for `PRÜFEN`, and **dotted border + circle (`○`)** for `SICHER` (WCAG 1.4.1 / DIN EN ISO 9241).

---

## [1.6.4] - 2026-11-17 — Native Win32 GUI Setup & Uninstaller Wizard, Smart LFM3 Auto-Fallback & End-to-End Commit-Learning Verification
### Installer, LFM3 Escalation & Verified User Learning
- **Professional Native GDI+ Setup & Uninstaller (`src/native/installer_main.cpp`)**: Upgraded `PrivateShot-Setup.exe` (`/SUBSYSTEM:WINDOWS`) to an interactive DPI-aware wizard with folder picker, Desktop/Start-Menu `.lnk` shortcuts, `HKCU\...\Uninstall\PrivateShot` registration, `Uninstall-PrivateShot.exe`, and silent CLI flags (`/S`, `/DIR=...`, `/UNINSTALL`).
- **Smart Automatic `LFM3` Fallback (`MaybeAutoTriggerLfmFallback`)**: Automatically escalates to local `LiquidAI/d1-2B-ONNX` only when Stage 1 (`~0.3s`) yields `0` `REDACT` hits on text-bearing captures.
- **Verified Commit-Learning (`--test-learning`)**: Fixed JSON bracket parsing for `[A-Z]` regexes in `LoadHeuristics()`, added order-independent 2-token span hashes, and added automated pytest verification (`6/6 PASSED`).

---

## [1.6.3] - 2026-11-17 — SHA-256 Authenticode Signing, 30-Pattern Torture & Leak Suite, and Verifiable DSGVO Documentation
### Security, Signing & Live Audit Documentation
- **End-to-End `SHA-256` Authenticode Code Signing (`build_native.py`)**:
  - Automatically signs `PrivateShot.exe` (prior to installer packaging so extracted copies remain signed), `PrivateShot-Setup.exe`, and build helpers via Microsoft `signtool.exe /fd SHA256` (`RSA-4096`), while preserving Microsoft Corporation's valid commercial `SHA-256` signature on `onnxruntime.dll`. Supports custom enterprise/commercial certificates via `PRIVATESHOT_PFX_PATH` / `PRIVATESHOT_CERT_THUMBPRINT`.
- **30-Pattern Live-Presentation Torture & Post-Redaction OCR Leak Suite (`benchmarks/presentation_30_torture_suite.py`)**:
  - Added 30 multi-font (`10px–26px`), `JPEG-70`, `125%`-blur, blue-selected TreeView, Excel-gridline, modal-popup, window-title, and distractor-trap scenarios with **Pass-2 OCR Leak Verification** directly on the blacked-out PNGs (**93/93 = 100.0% recall, 0 FP, 0 OCR leaks**).
  - Hardened TreeView parent-folder handling (`▸ Abteilung …`), comma-inverted ALL-CAPS labels (`EMPFÄNGER: SCHNEIDER, CLAUDIA`), honorific lowercase-verb boundaries, German compound-noun compass directions (`Produktionslinie West`), and multi-first-name prose sentences.
- **Updated Offline Help & Verifiable Privacy Specification (`PrivateShot_Hilfe.html`, `ARCHITECTURE_NOTE.md`, `README.md`, `BENCHMARK_REPORT.md`)**:
  - Expanded the in-app offline manual (now also bundled inside `PrivateShot-Setup.exe`) and technical docs with concrete, self-verifiable PowerShell/CLI security checks proving 0 network DLLs, 0 temp files, `RtlSecureZeroMemory` byte verification, `#000000` pixel destruction, 0 stored plaintext names, and `SHA-256` binary integrity.

---

## [1.6.1] - 2026-11-17 — Crop-Size Invariance, Split-Pane Isolation, Non-Blocking LFM3 Deep-Scan (`<1.5 GB` RAM) & 13-Scenario Multi-Domain Suite
### Primary C++ Engine (`src/native/privateshot_inference.cpp`)
- **Crop-Size & Multi-DPI Invariance (`RunWindowsMediaOcr` + Form Pairing)**:
  - Replaced total-image-area upscaling (`sqrt(16e6 / (w*h))`) with **glyph-band height estimation (`est_text_h`)** (`fscale = clamp(33.0f / est_text_h, 1.25f, 3.5f)`) plus perimeter-median border padding (`14px` horizontal, `6px` vertical) so narrow TreeView sub-crops (`~236x560 px`) recognize identically to full-screen (`1920x1080`) captures.
  - Made `Vorname:` / `Nachname:` / `First Name:` / `Last Name:` form pairing scale-invariant via `med_h` across small crops (`11px`) through 4K HiDPI (`22px+`).
- **Split-Pane Table Isolation (Left TreeView + Right 14+ Column `Zeitbuchungen` Grid)**:
  - Prevented right-hand `4+` column tables from bleeding across `>130px` gutters into left-pane TreeViews (`min_allowed_table_x` & left-gutter header trimming), added `Zeitbuchungen` / accounting column vocabulary (`Kommen`, `Gehen`, `Pause`, `Soll`, `Ist`, `Saldo`, `Differenz`, `Normalzeit`, `Gleitzeit`, `Belegnr`, etc.), and guarded untyped column promotion (`col_looks_like_person_words`).
- **TreeView Sibling Stack Completion, Same-Document Coreference & Anti-FP Guards**:
  - Added dominant person-stack completion (`Step 8b.3`), German noun-surname TreeView support (`Molke`, `Nelke`, `Ruck`, `Schreck`, `Heck`, `Falter`, `Filzek`, `Hölzner`), 1-char tree-connector skipping, **Same-Document Surname Coreference** (`Step 8b.4`: `Frau Weinert` -> `REDACT` when `Claudia Weinert` appears in the same screenshot), `IsCamelCaseIdentifier` (`UserSessionManager`, `NullPointerException` -> `0 FP`), `IsCityOrPlacePrefix` (`Bad Homburg`, `Sankt Augustin` -> `0 FP`), and Stage-2b tiny punctuation-ink filtering (`k. A.`).

### Non-Blocking `LFM Tiefenscan` (`src/native/main_win32.cpp`, `src/pipeline/lfm_d1_deepscan.py`)
- **Zero UI Freeze & `8x` Faster Single-Pass Inference (`~6–13s`, `<1.5 GB` RAM)**:
  - Moved anonymous RAM-pipe IO onto background threads with a responsive `PeekMessageW` UI pump and live elapsed timer (eliminating `"Keine Rückmeldung"`).
  - Replaced multi-thousand-token `state_text` dumps with compact per-candidate structural hints (`[tree/list peer of N persons]`), text deduplication across repeated table cells, `<=40` prioritized candidates in **1 single forward pass**, and `512x512` active-region auto-cropping.
- **On-Canvas Visual Proof Banner ("Nachweis")**:
  - Displays a permanent violet proof banner (`✓ LFM3 d1-2B-ONNX Nachweis: X.X s • N Kandidaten geprüft • +M geschwärzt/aktualisiert (Max XX%) • 0 Sockets`) directly above the image after each Deep-Scan.

---

## [1.6.0] - 2026-11-17 — Hybrid Two-Tier System-1 Architecture: Embedded DistilBERT + Optional Liquid AI LFM3 (`d1-2B-ONNX`) Deep-Scan & Stage-3 Learn-on-Commit Adapter
### Two-Tier Multimodal System-1 Architecture
- **Primary Fast Layer (~0.2s, Always Active)**: Keeps the embedded C++17 Layout Graph + Multilingual DistilBERT INT8 ONNX classifier (`CPUExecutionProvider`, 0 external dependencies) as the instant primary layer, enhanced with 17+ column ERP header support, wide-row baseline merging, structural column-pair completion (`Pass B.6`), TreeView sort-prefix rules (`00001`..), and dummy/placeholder vetoes (`Tst Testo`, `Tester`).
- **Optional Secondary Multimodal Deep-Scan (`LFM Tiefenscan` / `LiquidAI/d1-2B-ONNX`)**:
  - Added toolbar action **`LFM Tiefenscan (d1-2B Multimodal)`** connecting `PrivateShot.exe` via anonymous Win32 RAM pipes (`CreatePipe` + `CreateProcessW` `stdin`/`stdout`, **0 temp files, 0 network sockets**) to `src/pipeline/lfm_d1_deepscan.py` running `LiquidAI/d1-2B-ONNX` (`vision_encoder_q8.onnx` + `decoder_q4.onnx`) locally on `CPUExecutionProvider`.
  - Uses `d1-2B` single-pass System-1 slot readout (`output_tokens = 0`) with piecewise probability calibration (`calibration.json`) and visual `Boxes` thousandths fallback (`0..999`) for deeply nested TreeViews, wide ERP masks, and ambiguous layouts.
- **Stage-3 System-1 Reinforcement Learning ("Learn-on-Commit" Diagonal-AdaGrad Residual-Logit Adapter)**:
  - Added `CommitUserLearningAndSave(initial_regions, final_regions, tokens, ...)` with **Prior-Anchored Diagonal-AdaGrad** over a 16D scale-invariant structural + contrastive NER feature vector (`s1_delta_w`, `s1_grad_sq` in `%APPDATA%\PrivateShot\privateshot_heuristics.json`, schema v3, **0 plaintext names stored**).
  - **Learn-on-Commit Only**: Intermediate box moves, edge resizes, right-click deletions, and toggles stay purely in RAM and only train weights upon final `PNG speichern` (`M_init` vs `M_final` diff).
  - **Anti-Bulk-Brush-Guard & Dismissal Hysteresis**: Giant multi-row blackout rectangles (`> 6` tokens or `> 2` lines) redact pixels cleanly without polluting System-1 weights or hashes; `safe_dismiss_counts >= 2` hysteresis protects against accidental single-click blindness.

---

## [1.5.0] - 2026-11-16 — Universal Two-Stage Detection Engine (Layout Graph + Contrastive DistilBERT NER + Fail-Closed Ink Fallback)
### Universal Two-Stage Architecture (Zero Test Overfitting)
- **Stage 1 — Layout Graph & Dynamic Column Geometry**:
  - Automatic table header classification (`COL_PERSON_FULL`, `COL_PERSON_FIRST`, `COL_PERSON_LAST`, `COL_FREE_TEXT`, `COL_ATOMIC`, `COL_ID`) with OCR-noise-tolerant header normalization (`rn -> m`, stripped table-border pipes `I`/`l`/`1`/`|`, handling low-res white-on-navy header distortions like `Kurdennurnrner`, `Nacmame`, `Vomame`, `puz`, `lott`, `IE-Mail`), symmetric `COL_PERSON_FIRST` <-> `COL_PERSON_LAST` pairing, content-stat `PLZ -> Ort` atomic column locking (`0` `STREET_ADDRESS` false positives on `PLZ + Ort` table columns across all display widths), and cell-level email span completion in email columns.
  - Left-edge column intervals, anchor-column row pitch banding, pitch-aware wrapped-line cell continuation (`Maschinenbau Kern / GmbH`, `Rückruf bei Rami / Jamil`), vertical jump splitting inside `RunWindowsMediaOcr`, and data-row X-cluster grid fallback.
  - **Fail-Closed Ink Fallback (`AppendUnreadableInkTokens`)**: Connected-component ink projection detects non-Latin glyph runs (CJK/Hangul/Kana) silently dropped by `Windows.Media.Ocr` (`de-DE`) and redacts them strictly when situated inside structurally confirmed person slots (with repeated-placeholder veto for identical `N/A | N/A` ink pairs). Smart OCR upscaling raised to `3.5x` for captures up to `2.2 MP` (covering full-page screenshots such as `953x1348` at `100%` recall).
  - **Compact Date & Domain-Fragment Disambiguation**: Excluded dotless `DDMMYYYY` dates (`06022003`) from `PHONE_NUMBER` and excluded `@domain.tld` fragments (from CJK/Hangul local-part emails like `승.서@example.com`) from social `@handle` `SAFE` classification.
  - **Lossless Unicode & Diacritic Folding**: Replaced lossy byte-skipping `NormalizeUtf8German` with UTF-16 `LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE)` + Latin diacritic folding (`ł->l`, `đ->d`, `ø->o`, `ä/ö/ü/ß`) while preserving Cyrillic/Greek/CJK/Hangul/Arabic codepoints and backward-compatible `LegacyNormalizeKey` hash lookup.
- **Stage 2 — Contrastive DistilBERT NER (`PER` vs `ORG`/`LOC`) & Row Coherence**:
  - Extended `ComputeDistilBertScores` to return `{per, org, loc}` contrastively (`0=O, 1/2=DATE, 3/4=PER, 5/6=ORG, 7/8=LOC`), separating cells with `;` instead of `.` and stripping typed noise (`COL_ID`, `COL_ATOMIC`, emails, phones, dates, IDs) from the row context.
  - Closed-class vetoes (legal forms `GmbH`, `AG`, `KG`, `e.K.`, `S.p.A.`, `Ltd.`, `&`, placeholders `k. A.`, `unbekannt`, `N/A`, `null`, `NN`, digits, and organization/department function nouns) paired with **Row Coherence** (vetoing one half of a paired `Vorname`/`Nachname` row vetoes its partner unless `p_per >= 0.80`) and **Same-Row Coreference** (`Rückruf bei <Name>` in free-text `Notiz` columns).
  - Structural leak fixes: explicit `.` required for initials (`J.`, `J.-P.`, never bare OCR border pipe `I`); Pass B.2 comma-inversion rejects parenthesized/multi-comma prose enumerations; full `(SALUTATION|TITLE)+` chain stripping (`Dr. med.`, `Prof. Dr. rer. nat.`, standalone `Frau Doktor` / `Herr Professor` -> `NONE`, `Dr. Pepper` rejected by contrastive NER); Stage-2 `gliner25_pii_layout.onnx` blocked from unconstrained name predictions; line-by-line bounding boxes for wrapped spans.
  - Verified strong recall and 0 false positives across multilingual layout variants and the held-out generalization suite (`benchmarks/heldout_eval.py`).

---

## [1.4.0] - 2026-11-16 — Local Decision AI (DistilBERT NER), One-Way Hash DB, Multi-Monitor Slider & PerMonitorV2
### Security & Privacy Architecture
- **100% Removal of Plaintext Name Lists**: Completely removed any static `FirstNames` / `LastNames` / short-name lookup lists from both the native C++ inference engine (`src/native/privateshot_inference.cpp`) and Python classifier (`src/pipeline/pii_classifier.py`).
- **Integrated System-1 AI Decision Model (Multilingual DistilBERT NER INT8)**: Embedded `Xenova/distilbert-base-multilingual-cased-ner-hrl` (quantized INT8 ONNX + WordPiece vocabulary, split into PE `RCDATA` resources `ner_mbert_p0.bin`, `ner_mbert_p1.bin`, `ner_vocab.txt`, ~135 MB) directly into `PrivateShot.exe`. Runs purely as a non-generative CPU decision classifier (`B-PER`/`I-PER`) alongside layout heuristics to reliably detect German and international names (`MÜLLER, Stefan`, `Şahin, Mehmet`, `Łukasz Kowalczyk`, `Kovács, Eszter`, `Tanaka Kenji`) even across wide, multi-column tables.
- **Update-Resilient Zero-PII One-Way Hash & Heuristic DB (`%APPDATA%\PrivateShot\privateshot_heuristics.json`)**: Every user card toggle (Red/Amber/Green), `Alle Gelben schwärzen`, and manual box (`MANUAL_REDACTION`) immediately persists irreversible salted 64-bit hashes (`h_<hex>` in `learned_name_hashes` / `learned_safe_hashes`), calibrated rule thresholds (`auto_promote_*`, `min_name_letters`, `adj_gap_multiplier`), and anonymized digit/code regexes (`^[A-Z]{3}-\d{4}$`) outside the EXE directory — strictly storing zero plaintext personal names across EXE updates.
- **Per-Monitor DPI V2 Multi-Monitor Fixes**: Upgraded `PrivateShot.exe` and `CaptureRectToRAM` to `DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2` with smart `2x` OCR upscaling (`RunWindowsMediaOcr`) so mixed-DPI monitors (`100%` / `150%` / `200%`) capture 100% full screen coordinates cleanly.
- **Improved Structural Rules (German & International)**:
  - Comma-inversion recognition (`Last, First`, `ALLCAPS, First`, mixed OCR capitalization like `ADler, Amit` or `AD..., Amit`, including OCR trailing low-quote normalization).
  - Structural multi-token name sequences (`Vorname [von/van/de/zu] Nachname`, horizontal and line-wrapped) guarded against 4+ token UI titles/menu strips and German abstract UI suffixes (`-ung`, `-heit`, `-keit`, `-schaft`, `-tion`, `-plan`, `-zeit`, `-liste`, etc.).
  - Shift-schedule and UI stopwords (preventing false positives such as `"Feste Pa"` / `"Feste Pause"`).
  - Context-aware IBAN label recognition (`IBAN:` + chunk grouping tolerant to small-font OCR digit/letter ambiguities).

### Desktop UI & Capture Workflow
- **Separated Capture & Editor Workflow**: Added non-activating (`WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED`) Multi-Monitor Top-Edge Sliders on every connected monitor (`EnumDisplayMonitors`), featuring a 6-dot drag handle so each slider can be freely repositioned horizontally along the top monitor edge (including cross-monitor movement).
- **Compact Mode (`Nur Slider`)**: Minimizes/hides the main editor window while keeping the compact hover-triggered slide-out bar (`Bereich`, `3s Timer`, `Monitore`, `Editor`, `Hilfe`) ready at every monitor's top edge; completing any capture automatically restores the Editor with the analyzed screenshot.
- **Explicit Save Confirmation**: Added `OFN_NOCHANGEDIR`, default Windows Pictures directory lookup, full saved path confirmation dialog (`MessageBoxW`), and bottom status bar path display after `ApplyRedactionsAndZero`.
- **Standalone HTML Documentation (`PrivateShot_Hilfe.html`)**: Styled dark-slate manual covering capture modes, color states (`RED` / `AMBER` / `GREEN`), irreversible `#000000` redaction, RAM zeroization, zero-name-list architecture, and keyboard shortcuts.

---

## [1.3.0] - 2026-11-16 — Windows.Media.Ocr (`de-DE`) & Multi-Monitor Picker
- Replaced patch-based Latin-only fallback OCR path with WinRT `Windows.Media.Ocr` (`de-DE` primary) operating directly on RAM `SoftwareBitmap` buffers with immediate `RtlSecureZeroMemory` cleanup.
- Preserved native `OcrLine` ordering and merged co-linear non-overlapping table columns on the same horizontal row.
- Added visual 1:1 Multi-Monitor Layout Picker (`Monitor wählen`) supporting mixed orientations, high-DPI scaling, and non-activating 3-second countdown (`WS_EX_NOACTIVATE`) for capturing context menus.

---

## [1.2.0] - 2026-11-16 — Dark GDI+ UI, Dynamic UI Zoom & Interactive Snip Overlay
- Replaced basic Win32 controls with double-buffered GDI+ dark UI, vector icons, scrollable findings sidebar, click-to-toggle redaction cards, manual drag-to-redact boxes, and persisted `UI -` / `UI +` scaling (`90%–220%` in `privateshot_ui.cfg`).
- Added global capture hotkey (`Ctrl+Shift+S`) and interactive virtual-screen snip overlay with monitor double-click capture.

---

## [1.1.0] - 2026-11-16 — Native C++17 Static Inference Core & PE-Embedded ONNX
- Compiled static C++17 library (`privateshot_inference.lib`), native GUI (`PrivateShot.exe`), and silent installer (`PrivateShot-Setup.exe`) via MSVC + Windows SDK (`build_native.py`).
- Embedded `gliner25_pii_layout.onnx`, `ocr_patch_recognizer.onnx`, `ocr_patch_weights.bin`, and `model_manifest.json` directly into Win32 `RCDATA` resources with runtime SHA-256 verification and CPU-locked ONNX Runtime (`onnxruntime.dll`).
- Enforced automated PE Import Address Table checks guaranteeing zero network DLLs (`ws2_32.dll`, `wininet.dll`, `winhttp.dll`, `mswsock.dll`).

---

## [1.0.0] - 2026-11-16 — Initial Prototype & Offline Architecture
- Designed zero-disk, zero-cloud screenshot pipeline (`src/pipeline/`), synthetic ONNX model exporter (`src/models/export_models.py`), 50-screen benchmark suite (`benchmarks/`), and automated verification suite (`tests/test_privateshot_suite.py`).
