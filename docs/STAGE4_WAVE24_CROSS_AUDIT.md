# Stage 4 — Gesamtabnahme, Selbst-Pentest und Gegen-Audit der Welle 3

> Abnahme der Welle 3 auf dem Stand `77accd4` plus die Arbeit dieses Laufs (2027-01-01). Der
> Stand enthält die Etappen der Blaupause und des Gegentests. **Ein erster Lauf dieser Abnahme am
> selben Tag** fand drei Mängel (das Schaufenster, der LFM3-Selbsttest, ein falscher Satz im
> Changelog), behob sie und wies Block P als „nicht gebaut" zurück in die Umsetzung; sein zweiter
> Gegenleser lieferte nicht. **Dieser Lauf baut den Kern der Scheibe A9a** — der Datei-Wächter
> zählt die Bilder einer Datei und schreibt nie über eine Datei mit mehreren Bildern — und nimmt
> ihn ab: gebaut, gemessen, selbst gepenntestet, von einem Gegenleser eines anderen Anbieters
> gelesen.

---

## 0. Ergebnis in einem Satz

**Der Kern von Block P steht im Produkt und ist gemessen:** GIF, TIFF, PNG mit Bildfolge und WebP
mit Bewegung werden gezählt — aus der Blockfolge der Datei, bei GIF und TIFF zusätzlich von GDI+
und WIC, die größte Zahl gilt —; der Wächter ersetzt keine solche Datei und schreibt keine Kopie;
der Speichern-Dialog des Editors überschreibt kein solches Ziel, auch nicht bei unbekannter Zahl
und nicht, wenn sich das Ziel nicht zählen lässt. Offen bleiben die Liste, die Zusammenfassung,
die vierte Ansicht, die Hinweiszeilen und die Messung an der JPEG (A9v, A9b, A9c, A9d, P15, P19).

| Teil | Auswirkung | Klassifikation | Stand |
| --- | --- | --- | --- |
| M1 — Schaufenster zeigte ein Altbild des Kopfbalkens; `release_readiness.py` meldete NO-GO | Release-Blocker | `local_patch` | **behoben** (erster Lauf), bleibt grün |
| M2 — `--test-lfm-native` meldete einen Qualitätsfehler ohne installiertes Modell | falsche Diagnose | `local_patch` | **behoben** (erster Lauf) |
| M3 — `CHANGELOG.md` nannte die Null-Prüfung von `WM_GETMINMAXINFO` als offen | falscher Satz | `local_patch` | **behoben** (erster Lauf) |
| M4 — Block P, Kern der Scheibe A9a: Zählung, Weigerung im Schritt, der schreibt, Tor im Speichern-Dialog | Kernfunktion | war `architectural_ripple` | **gebaut und abgenommen** (dieser Lauf) |
| M6 — Das Tor im Speichern-Dialog ließ ein Ziel durch, das sich nicht zählen ließ (über 512 MiB, gesperrt) | ein Bild ohne Zahl hätte als ein Bild gegolten | `local_patch` (Selbst-Pentest) | **behoben** |
| M7 — Der Puffer des Zählers im Speichern-Dialog wurde nicht genullt | Kopie der Datei im Arbeitsspeicher | `local_patch` (Selbst-Pentest) | **behoben** |
| M4b — Block P, Rest: A9v, A9b, A9c, A9d; P5 bis P8, P12, P15 bis P19, P24 | Liste, Zusammenfassung, Ansicht, Hinweise | `architectural_ripple` | offen — nächste Scheibe |
| M5 — keine Zeitmessungen (bereit bis bereit, Aufnahme bis erste Vorschlagsbox) | A1-Rest offen | `architectural_ripple` | offen (Messung, kein Code) |

---

## 1. Messumfang und Methode

Jede Zahl unten ist **auf diesem Knoten gemessen**, keine aus dem Wellenprotokoll übernommene.
Der Schlusslauf der Suite lief nach dem letzten Bau und ohne jede gleichzeitige Änderung an den
Quellen: `conftest.py` verweigert laut, wenn `PrivateShot.exe` älter ist als ihre Quellen.

| Prüffeld | Werkzeug | Ergebnis |
| --- | --- | --- |
| Vollständige Testsuite | `python -m pytest -q` (mit gebauten Binaries) | **1623 passed / 186 skipped / 0 failed** (6 m 28 s) |
| Nativer Bau | `python build_native.py` | **PASS** — Exit 0; `PrivateShot.exe` 141 990 696 B; Setup 165 105 448 B; Bibliothek 18 209 318 B |
| Selbsttest des Wächters | `build/PrivateShot.exe --test-file-guard` | **56 × `[PASS] P`, 0 × `[FAIL]`** — 30 Prüfungen des Zählers, 26 des Wächters mit Dateien |
| Zähler ohne Windows | `tests/test_guard_multipicture.py::test_count_selftest_built_here` (übersprungen hier, gebaut und gelaufen am Standalone-Bau derselben vier Dateien) | 30 × PASS, Rückgabe 0 |
| Hand-Test an echten Dateien | Pillow-Dateien außerhalb des Baums, Zähler standalone | 16 Dateien, Zahlen unten in §2.2 |
| Offline-PE | Importtabelle des gebauten EXE | **15 importierte DLLs, 0 Netzwerk-DLLs** |
| Schaufenster-Frische | `python scripts/check_showcase_freshness.py` | **4/4 OK** |
| Release-Tore | `scripts/release_checks.py`, `scripts/release_readiness.py` | **„All release preconditions green“ / „GO“** (§1.1) |
| Null-Leak-Hygiene | `python scripts/check_public_hygiene.py` | **PASS** — 0 Funde über Arbeitsbaum und Historie |
| Commit-Adressen | `python scripts/commit_email_audit.py` | Exit 1 mit drei Funden — die gepinnten Plattform-Baselines (§8) |
| Lint / Typen | `ruff check .`, `mypy` | **0 Befunde**, 41 Quelldateien |
| Hilfe-Datei, Gerätematrix | Playwright (Chromium, `--mute-audio`), 6 Viewports × hell/dunkel | **kein waagerechter Überlauf** (§4) |

Ein Zwischenlauf dieser Suite auf demselben Bau meldete **einen** Fehler — keinen aus dem Produkt:
das Hygiene-Tor fand in vier Zeilen dieses Berichts und des Changelog-Eintrags den Namen der
Lesemaschinerie (`tests/test_public_hygiene.py`, Regel `internal_tooling`): öffentliche Dateien
nennen, **dass** gelesen wurde, nicht **womit**. Die Zeilen sind umformuliert; Tor und seine zwölf
Prüfungen sind grün.

### 1.1 Release-Tore

Gelaufen auf dem committeten Arbeitsbaum, nach dem Commit der Umsetzung (`9fa3ca4`) und dem
Commit dieses Berichts:

- `scripts/release_checks.py` — **„All release preconditions green“**: Arbeitsbaum sauber,
  Hygiene-Tor 0 Funde über Baum und Historie, `ruff` 0, `mypy` 0 in 41 Dateien, Release-Identität
  `v3.1.0` stimmig, Schaufenster 4/4 bytegleich, 13/13 native Selbsttests, Leak-Suite sauber,
  Offline-PE 15 importierte DLLs / 0 Netzwerk-DLLs.
- `scripts/release_readiness.py` — **„GO — every checked precondition holds“**, mit einer offenen
  Warnung, dem stehenden Eigentümer-Punkt: die zwei veröffentlichten Tags liefern noch das alte
  Verhalten. Merge, Tag und Release sind Hand-Schritte, nicht Teil dieser Welle.

---

## 2. Was der Wächter jetzt tut — und was nicht

### 2.1 Für den Nutzer

Wer „Original ersetzen" oder „Sofort schwärzen & Kopie erstellen" an einer GIF mit drei Bildern,
an einem mehrseitigen TIFF, an einem PNG mit Bildfolge oder an einem WebP mit Bewegung ruft, bekommt
**nichts geschrieben** und einen Satz aus dem Katalog: „Diese Datei hat 3 Bilder." — bei nicht
bestimmbarer Zahl: „Die Zahl der Bilder dieser Datei ist nicht bestimmbar." Das Original bleibt
Byte für Byte. Dasselbe gilt, wenn das erste Bild dieser Datei im Editor geöffnet und über die
Datei gespeichert werden soll: der Speichern-Dialog verweigert, bevor das Lernprofil geschrieben
und bevor das Bild gespeichert wird; unter einem neuen Namen speichert er wie bisher. Eine Datei
mit genau einem Bild bekommt ihre Kopie wie bisher. Löschen bleibt erlaubt.

### 2.2 Woher die Zahl kommt — gemessen

Drei Lesarten, die größte gilt. „eigen" ist der Lauf über die Blockfolge der Datei, gebaut in
`src/native/image_decode_count.cpp`; er dekodiert kein Pixel und läuft auf jedem Knoten.

| Datei (Pillow, außerhalb des Baums gebaut) | eigen | GDI+ | WIC | Zahl |
| --- | --- | --- | --- | --- |
| GIF, 3 Bilder / 51 Bilder | 3 / 51 | 3 / 51 | 3 / 51 | 3 / 51 |
| TIFF, 3 Seiten RGB (Deflate) / 51 Seiten | 3 / 51 | 3 / 51 | 3 / 51 | 3 / 51 |
| TIFF, 3 Seiten Fax (G4) / 51 Seiten | 3 / 51 | 3 / 51 | 3 / 51 | 3 / 51 |
| PNG mit Bildfolge, 3 / 51 Bilder | 3 / 51 | 0 / 0 | 0 / 0 | 3 / 51 |
| WebP mit Bewegung, 3 / 51 Bilder | 3 / 51 | 0 / 0 | 0 / 0 | 3 / 51 |
| GIF, JPEG, PNG mit je einem Bild | 1 | 1 / 0 / 0 | 1 / 0 / 0 | 1 |
| dieselbe GIF mit drei Bildern, `tiff3` und `apng3` unter falschem Namen | 3 | — | — | 3 |

Zwei Dinge zeigt die Tabelle: **GDI+ und WIC sehen die Bilder einer PNG mit Bildfolge und einer
WebP nicht** (0) — ohne den eigenen Lauf würden diese Dateien als ein Bild gelten —, und die
Signatur entscheidet, nicht der Name. Im Selbsttest zählt GDI+ eine selbst gebaute minimale GIF
mit drei Bildern als 1 (sie liest den handgebauten LZW-Strom nicht), WIC als 3: auch deshalb gilt
die größte Zahl. GDI+ und WIC öffnen auf diesem Knoten keine WebP (beide 0) — der Wächter
findet in einer solchen Datei hier keinen Fund (A9b: „nicht lesbar", Grund Dekoder).

Grenzen des Zählers, gepinnt: eine GIF ohne Schlusszeichen, ein TIFF mit gebrochener oder
zurückzeigender Kette, ein PNG ohne Endblock oder mit einer Länge über das Dateiende, eine
WebP, deren RIFF-Größe nicht am Dateiende endet — jeweils **keine Zahl** (0), nie 1. Eine
erklärte Zahl im Bildfolge-Block über der Zahl der Steuerungsblöcke oder 0: keine Zahl; eine
erklärte Zahl **unter** der Zahl der Steuerungsblöcke: die Steuerungsblöcke gelten. Buchstaben
der Blocknamen innerhalb der Bilddaten zählen nichts — die Kette wird über ihre Längen gelesen,
nicht durchsucht.

### 2.3 Abnahmezeilen von Block P — ehrlich je Zeile

| Zeile | Stand | Was gemessen oder gepinnt ist — was fehlt |
| --- | --- | --- |
| P1 | Zählung gebaut und gemessen | eigen 3, GDI+ 1, WIC 3 → 3; ohne Schlusszeichen → nicht bestimmbar. Das Urteil in der Liste („3 / 2") ist A9b |
| P2 | gebaut; ein Teil offen | zwei Seiten 2/2/2; eine Seite bleibt ein gewöhnliches Bild. Ein Foto-Scan-TIFF mit Vorschaubild in den Metadaten ist nicht gemessen — keine solche Datei am Knoten |
| P3 | Zählung gebaut und gemessen | `acTL` 3 + 3 `fcTL` → 3; `acTL` 2 + 2 `fcTL` hinter dem ersten `IDAT` → 3; `fcTL` ohne `acTL` → 2; WebP mit Bewegungs- und drei Bildblöcken → 3. Der Farbtest (rotes erstes Bild auf magentafarbener Fläche) ist nicht gefahren |
| P4 | gebaut und gepinnt | `fcTL`- und `acTL`-Bytes im Bilddatenblock einer gewöhnlichen PNG → 1 Bild |
| P5 bis P8 | offen (A9b) | Liste, Kennzeichnung „Nicht geprüft", Zusammenfassung mit sechs Zahlen |
| P9 | gebaut und gemessen | verweigert im Kopie-Modus und im Ersetzen-Modus, auch über den Weg des Editors; Bytes vor = nach. Der Zeitstempel ist nicht verglichen. Der Tausch der Datei zwischen Scan und Ersetzen ist am Quelltext gepinnt (ein Lesen unter dem Schreibschutz), nicht gefahren |
| P10 | im Schritt gebaut; der Knopf ist nicht ausgegraut (A9c) | Ordnerinhalt vor = nach; der Grund nennt die Zahl. Kein Beweisbild |
| P11 | teilweise | je Bildanhang gezählt; ein Anhang ohne Zahl oder mit mehreren Bildern macht die Mail unvollständig (Quelltext-Wächter). Die Hinweiszeile je Anhang in der Kopie fehlt |
| P12 | offen (A9b) | Live-Beobachtung und Ignorieren an einer teilgeprüften Datei |
| P13 | gebaut | der Zähler liest den Puffer des Wächters mit — kein eigener Puffer im Schritt (Quelltext-Wächter); der eigene Puffer des Speichern-Dialogs wird auf dem einen Ausweg genullt (M7) |
| P14 | gebaut | `tests/test_ui_string_catalog.py` führt die neuen Dateien mit ihrer Zahl |
| P15 | offen | JPEG zählt nach Signatur 1; ein zweites Bild im Dateikörper (MPF, Bewegtes Foto) wird nicht gesehen — der Wächter behandelt eine solche Datei wie ein Bild |
| P16 bis P18 | offen (A9b, A9c) | nicht lesbare Dateien in der Liste, Lärmregeln mit mehreren Bildern, die vierte Ansicht |
| P19 | offen | die Hinweiszeile im Editor („Datei mit N Bildern") ist nicht gebaut |
| P20 | gebaut und gepinnt | das Tor im Speichern-Dialog: verweigert bei mehreren Bildern, bei nicht bestimmbarer Zahl und bei einem Ziel, das sich nicht zählen lässt; ein neuer Name wird geschrieben. Der Dialog selbst ist nicht automatisiert gefahren — sein Text kommt aus dem Katalog und ist dort geprüft |
| P21 | gebaut und gemessen | 30 Prüfungen des Zählers; 96 Dateien Rausch in 7 bis 19 ms; ein Blocksturm von 8 MB in 165 bis 205 ms (Grenze 2 s je Datei) |
| P22 | gebaut und gemessen | eine GIF mit drei Bildern unter dem Namen `.png` zählt 3. Die Endungsfälle der Liste sind A9b |
| P23 | unverändert erlaubt | Löschen aus dem Menü des Wächters bleibt erlaubt; die Zahl in der Rückfrage fehlt (A9c) |
| P24 | offen (A9b) | eine ignorierte, nicht lesbare Datei kommt zurück, sobald sie sich öffnen lässt |

**Nicht gebaut ist auch die Vorarbeit A9v:** `src/native/file_guard_engine.cpp` hat 5 780 Zeilen.
Der Zähler bekam eigene Dateien (360 Zeilen, Kopf 53); die Engine gewann rund zweiundzwanzig
Zeilen für die Weigerung und die Zählung der Mail-Anhänge, mit Kopf, Aufruf und Tor des
Speichern-Dialogs zusammen zweiundvierzig.

---

## 3. Selbst-Pentest (Stufe 3 — nur eigene Ziele, lokal)

### 3.1 Stufe 1 — Zutritt, Rollen, Sitzung

Keine Web-Anwendung: IDOR, Rollen und API-Bereiche haben keinen Ort. Was am Produkt entspricht:

- **Sitzungstrennung** (`--test-session-limits`), **Ausgabe-Tor** (`ResolveExportDoubts` für jeden
  Weg) und **das Lernprofil**: die Weigerung des Speichern-Dialogs steht vor
  `CommitUserLearningAndSave(` — ein verweigertes Speichern schreibt nichts ins Profil.
- **Kein Netzwerk:** 15 importierte DLLs, keine Netzwerk-DLL; der Zähler importiert nichts Neues
  (GDI+, WIC, `shlwapi` waren schon geladen).

### 3.2 Stufe 2 — Datenschutz, kein Upload, Speicher

- **Fund M6, behoben:** Das Tor im Speichern-Dialog verweigerte nur, wenn der Zähler eine Zahl
  brachte. Über der Lesegrenze von 512 MiB, gesperrt oder während des Lesens geschrumpft, gab
  der Zähler „nicht gelesen" zurück — und das Tor ließ das Ziel durch: ein TIFF mit drei Bildern
  und 513 MiB hätte als ein Bild gegolten. Die Wand verlangt das Gegenteil (P, Zeile „Speichern
  des Editors": verweigert „auch bei nicht bestimmbarer Zahl"). Jetzt liest der Zähler über der
  Grenze nur die Signatur (12 Bytes): ein Bild ohne Zahl ist nie ein Bild — die Weigerung nennt
  „nicht bestimmbar"; eine Datei ohne Bildsignatur ist kein Bild. Ein Ziel, das sich gar nicht
  öffnen lässt, wird verweigert. Gepinnt mit vier Prüfungen an einer sparsamen Datei von
  512 MiB + 1 Byte (nichts wird geschrieben) und zwei Quelltext-Wächtern.
- **Fund M7, behoben:** Der Puffer, in den der Zähler die Zieldatei des Speichern-Dialogs liest,
  wurde ohne Nullung frei gegeben. Er wird jetzt auf dem einen Ausweg mit
  `RtlSecureZeroMemory` genullt — das Idiom der Engine; ein Quelltext-Wächter hält die Reihenfolge
  (Zählen, Nullen, Zurückkehren).
- **Bewusst in Kauf genommen (benannt):** Zwischen dem Zählen im Speichern-Dialog und dem
  Schreiben liegt kein offenes Handle — die Zieldatei wird gezählt, geschlossen, danach
  geschrieben. Ein Prozess, der im selben Augenblick Schreibrecht im Ordner hat, könnte die
  Zieldatei dazwischen tauschen. Der Weg über die Liste des Wächters hält die Sperre (ein Lesen
  unter dem Schreibschutz); der Weg über den Editor nicht. Fenster: Millisekunden, braucht ein
  gleichzeitiges Schreibrecht. Klassifikation: `architectural_ripple`, klein — Ziel öffnen,
  Schreiben anderen verweigren, zählen, schreiben.
- **Benannte Grenze P15:** Eine JPEG gilt nach Signatur als ein Bild. Ein angehängtes zweites
  Bild (MPF, Bewegtes Foto) wird nicht gesehen — der Wächter ersetzt oder kopiert eine solche
  Datei wie ein Bild. Ein Billig-Fix („Bytes hinter dem Bildende → nicht bestimmbar") würde
  gewöhnliche Fotos mit Anhängseln verweigern; die Messung an echten Dateien ist P15.
- **Kaufsichtbare Folge des Fail-Closed:** Ein vorhandenes Bild ohne Zahl — eine GIF ohne
  Schlusszeichen, ein TIFF mit gebrochener Kette, eine Datei über 512 MiB — wird als Ziel des
  Speichern-Dialogs mit „nicht bestimmbar" verweigert. Der Nutzer speichert unter neuem Namen.

### 3.3 Stufe 3 — Parser, SAST, Zero-Leak

- **Parser, Zeile für Zeile:** Jede Differenz `n − p` wird erst gebildet, nachdem `p ≤ n` steht;
  die Oder-Ketten (`data_at + 4 > n || len > n − data_at − 4`) schließen kurz und fangen den
  `size_t`-Umbruch; jede Schleife verbraucht je Durchlauf mindestens ein Byte; die TIFF-Kette
  muss streng vorwärts laufen (`next <= prev → 0`); eine erklärte PNG-Zahl über ihren
  Steuerungsblöcken gibt keine Zahl; ein WebP-Füllbyte über das Ende gibt keine Zahl.
- **Robustheit:** 96 Dateien gültige Signatur über Rausch in 7 bis 19 ms; ein Blocksturm von 8 MB
  (ein Bild) in 165 bis 205 ms; kein Absturz, kein Hängen, keine Zahl über 2 s.
- `ruff check .` → 0 Befunde; `mypy` → 0 Befunde in 41 Quelldateien.
- `python scripts/check_public_hygiene.py` → **0 Funde** über Arbeitsbaum **und** Historie.
- C/C++-Muster (`strcpy`/`sprintf`/`wcscat` ohne Prüfung), Python-Muster (`eval`/`exec`,
  `pickle`, `shell=True`): keine Funde im Produktpfad; die neuen Dateien lesen über
  `std::vector`-Grenzen, die jeder Lauf vorher prüft.

---

## 4. Visuelle Prüfung

- **Hilfe-Datei** (`PrivateShot_Hilfe.html`, der Kasten „Was der Datei-Wächter nicht prüft"):
  mit Chromium gemessen (`--mute-audio`), sechs Viewports der Gerätematrix × hell und dunkel —
  12 Messungen: **waagerechter Überlauf 0 in allen 12**, der Kasten liegt ganz im Viewport, die
  Navigationsglieder sind auf den Tast-Geräten ≥ 44 px hoch, Schrift 16 px, Zeile 26,4 px.
  Angesehen mit dem Bildleser: Telefon hochkant (393 × 852), Tablet hochkant (820 × 1180),
  Schreibtisch (1920 × 1080 und 2560 × 1440), je Viewport und Kastausschnitt — lesbar, nichts
  abgeschnitten, nichts überlagert. `tests/test_hilfe_responsive.py` (7 Viewports × hell/dunkel)
  läuft in der Suite.
- **Produkt:** Die vier Schaufenster-Bilder (`docs/screenshots/`) werden vom Renderer des
  gebauten Programms geschrieben und sind bytefrisch (4/4); sechs Aufnahme-Beweise aus dieser
  Sitzung angesehen. Käufer-Veto: **PASS** — keine Platzhalter, kein Deko-Gradient, keine
  doppelte Karte.
- **Nicht als Bild belegt:** der Verweigungs-Dialog selbst. Er entsteht zur Laufzeit aus dem
  Katalog; sein Wortlaut ist im Selbsttest und im Katalog-Test geprüft (P20).

---

## 5. Zweite Lesart (die eigene Abnahme urteilt nicht über sich selbst)

Zwei Gegenleser eines anderen Anbieters als der Bau, beide über eine Schnittstelle, die
den Arbeitsstand vor der Übergabe von Geheimnissen befreit; beide lasen die echten Dateien
(Zähler, Tor, Engine, Selbsttests, Abnahme-Test, Wand).

1. **Der Tiefleser** (4-M-Kontext, mit Denkschritt) wurde zweimal gerufen — mit zwölf Dateien
   und niedriger Denkanstrengung, dann mit acht Dateien und minimaler. **Beide Läufe endeten ohne
   Inhalt:** das Budget war im Denkschritt erschöpft — mit gleicher Einstellung nicht
   wiederholbar. Das ist hier offengelegt, nicht als „bestanden" verbucht.
2. **Der Erstantworter** (kalibrierte Ja/Nein-Antworten ohne Denkschritt, 384-K-Kontext)
   lieferte beim ersten gültigen Aufruf: acht Dateien, 97 406 Eingabe-Tokens, zwei zuvor
   zurückgewiesene Anträge (Schema, ohne Modellaufruf).

| Frage (Antwort 0 = nein, 1 = ja) | Antwort | Erwartung |
| --- | --- | --- |
| Gibt es im Tor des Speichern-Dialogs einen Weg zu `CommitUserLearningAndSave(` oder `SaveBgraToPng(`, während das Ziel existiert und mehrere Bilder oder keine Zahl hat (auch nicht zählbar: über 512 MiB, gesperrt)? | 0,0005 | 0 |
| Verweigert das Tor einen neuen Dateinamen? | 0,0027 | 0 |
| Erreicht im Schritt des Wächters eine Datei, die nicht genau ein Bild ist, `AtomicReplaceFileWithTimestamps(` oder `PublishRedactedCopy(`? | 0,0003 | 0 |
| Setzt der Mail-Pfad für einen Bildanhang ohne Zahl `incomplete`? | 0,998 | 1 |
| Wand, Zeile GIF: Müll hinter dem Schlusszeichen wird nicht gezählt | 0,9997 | 1 |
| Wand, Zeile PNG: `acTL` 3 + drei `fcTL` vor dem ersten `IDAT` → genau 3 | 0,9945 | 1 |
| Wand, Zeile WebP: RIFF-Größe ungleich Dateilänge → keine Zahl | 0,9995 | 1 |
| Liest einer der fünf Läufe für irgendeine Eingabe über den Puffer? | 0,020 | 0 |
| Schlingert einer der fünf Läufe für irgendeine Eingabe endlos? | 0,043 | 0 |
| AI-Slop in den neuen Dateien (Hüllen, toter Code, was-Kommentare)? | 0,019 | 0 |
| Lassen die Selbsttests eine Lücke offen, die ein Käufer treffen kann — eine Datei mit mehreren Bildern, die als ein Bild gilt? | **0,254** | 0 |
| Freigabe allein wegen der fehlenden Hinweiszeile (P19) halten? | 0,002 | 0 |
| Irgendetwas am gebauten Code hält die Freigabe auf? | 0,0034 | 0 |

Gesamturteil auf einer Skala von neun Ankern (2 „hält nicht" bis 10 „hält vollständig"):
Mittel 5,9 auf dem Index 0 bis 8, häufigster Anker **„8 — hält; die offenen Punkte sind benannte
Grenzen (JPEG-Zweitbild, Hinweiszeile, Liste), keine Löcher" mit 82,7 %**; „hält nicht" 1,4 %.

**Gelesen:** Der eine nennenswerte Rest — 25 % für eine ungetestete Lücke — ist genau die
benannte Grenze P15: eine JPEG gilt nach Signatur als ein Bild; der Zähler hat für sie keinen
Lauf und der Selbsttest keinen Fall. Kein neues Loch, aber der Punkt, den die nächste Scheibe
als Erstes misst. **Was diese Lesart nicht ist:** ein Beweis Zeile für Zeile. Die Antworten sind
kalibrierte Erstantworten über den echten Quelltext; der Zeilenbeweis steht in §3.3 und in den
56 Prüfungen.

---

## 6. Grenzen, ehrlich

- **Block P ist zur Hälfte gebaut.** Der Wächter schreibt nie über eine Datei mit mehreren
  Bildern — aber eine solche Datei, deren erstes Bild sauber ist, steht weiter in keiner Liste
  (A9b), die Zusammenfassung kennt weiter zwei Zahlen, und der Editor sagt nicht, dass die Datei
  mehr hat (P19). Der Käufer bemerkt die Grenze am Verweigern, nicht an der Liste.
- **Der Knopf „Sofort schwärzen & Kopie erstellen" ist nicht ausgegraut** (P10, A9c): der
  Nutzer klickt und bekommt die Weigerung.
- **A9v ist nicht getan:** die Engine hat 5 780 Zeilen.
- **P15:** eine JPEG mit einem zweiten Bild im Dateikörper gilt als ein Bild (§3.2).
- **Fenster im Speichern-Dialog** zwischen Zählen und Schreiben (§3.2), bewusst in Kauf genommen.
- **Nicht gefahren:** der Speichern-Dialog selbst, der Farbtest der animierten WebP (P3), der
  Tausch einer Datei zwischen Scan und Ersetzen (P9), ein Foto-Scan-TIFF mit Vorschaubild (P2).
- **Der Tiefleser hat nicht geliefert** (zwei Läufe ohne Inhalt). Die zweite Stimme ist ein
  Erstantworter; §5 sagt, was sie trägt.
- **Der Bau ist ein Quellbau ohne das optionale `d1-2B-ONNX`-Modell.** Der LFM3-Pfad ist nicht
  gemessen; gemessen ist der eingebettete Kontrastiv-Tiefenscan.
- **Die Zeitmessungen aus A1 fehlen** (bereit bis bereit, Aufnahme bis erste Vorschlagsbox).
- **Die Schaufenster-Bytes** sind auf dieser Maschine erzeugt; auf der Release-Maschine muss
  `scripts/check_showcase_freshness.py` dasselbe liefern.
- **Ein Veröffentlichungs-Schritt fehlt weiterhin:** `v3.2.0`, `winget` (#500041), Wiki-Sync und
  die Video-Assets sind Eigentümer-Go.

---

## 7. Klassifikation dieser Welle

| Teil | Klassifikation | Begründung |
| --- | --- | --- |
| Block P, Kern (A9a) | **angenommen** | gebaut, 56 Prüfungen grün, 16 echte Dateien gemessen, zwei eigene Funds behoben, Gegenleser ohne „hält nicht" |
| M6 Tor bei nicht zählbarem Ziel, M7 Nullung | **`local_patch`** | behoben, mit Prüfungen und Quelltext-Wächtern |
| Block P, Rest (A9v, A9b, A9c, A9d, P15, P19) | **`architectural_ripple`** → nächste Scheibe | Liste, Zusammenfassung, vierte Ansicht, Hinweiszeilen; Blast-Radius in `docs/wave-24-privateshot-studio.md`, §6.2 |
| Fenster im Speichern-Dialog | **`architectural_ripple`**, klein | Ziel offen halten beim Zählen |
| M1, M2, M3 | **`local_patch`** | behoben im ersten Lauf, Tore weiter grün |
| A1-Zeitmessungen | offen | Messung am Tisch, kein Code |
| `v3.2.0` / `winget` / Wiki | Eigentümer-Go | nicht in dieser Welle |

Kein Rollback: kein `REJECT`, kein `AI-SLOP` (Gegenleser 0,019; die neuen Dateien sind der
Zähler mit 360 Zeilen und sein Kopf mit 53; der Selbsttest ist in Teilen unter 500 Zeilen).

---

## 8. Korrektur des ersten Laufs: die Commit-Adressen

Der erste Lauf dieser Abnahme schrieb, `python scripts/commit_email_audit.py` sei mit Exit 0
gelaufen. **Das stimmt nicht:** das Skript endet auf diesem Baum mit Exit 1 und drei Funden —
und das immer. Sein Alleingang (`main()`) übergibt leere Freilisten; die SHA-gepinnten
Plattform-Baselines, um die es geht, kennt nur das Hygiene-Tor
(`scripts/check_public_hygiene.py`, sechs gepinnte Commits: Plattform-Rebases, die den
Committer umschrieben, und Plattform-Merge-Commits mit der Adresse des Eigentümers in der
Autorenrolle). Die drei gemeldeten Commits sind allesamt Vorfahren von `77accd4`. **Das Tor der
Öffentlichkeit ist das Hygiene-Tor** (0 Funde über Baum und Historie); das Skript bleibt, wie es
ist — seine Freilisten zu ändern wäre kein Bereich dieser Welle. Korrigiert hier und im
Changelog-Eintrag des ersten Laufs.
