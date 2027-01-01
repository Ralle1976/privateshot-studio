# Stage 4 — Gesamtabnahme, Selbst-Pentest und Gegen-Audit der Welle 3

> Abnahme der Welle 3 (Auftrag `job-mycyf5qe-783a26`) auf dem Stand `77accd4` plus die
> Korrekturen dieses Berichts. Der Stand enthält die Etappen der Blaupause und des Gegentests
> bereits; dieser Bericht baut darauf auf und zieht die Abnahme. **Die Welle hat keinen Produktcode
> gebracht** — sie hat Block P festgeschrieben (Scheiben A9v bis A9d, Issue #65). Diese Abnahme sagt,
> was das trägt und was es nicht trägt, und behebt die drei Mängel, die sie selbst gefunden hat.

---

## 0. Ergebnis in einem Satz

**Die Spezifikation der Welle trägt (P1 bis P24 vollständig, widerspruchsfrei, vom Gegen-Audit
bestätigt); der Code trägt sie noch nicht — und der Release trug sie nie, weil das Schaufenster
des öffentlichen Repos seit dem Toolbar-Fix nicht neu gerendert wurde.** Dieser Bericht schließt
drei Mängel, von denen einer den Release blockierte, und weist den Rest der Welle zurück in die
Umsetzungsphase.

| Mangel | Auswirkung | Klassifikation | Stand |
| --- | --- | --- | --- |
| M1 — Schaufenster (`docs/screenshots/`) zeigt ein Altbild des Kopfbalkens; `release_readiness.py` meldet **NO-GO** | Release-Blocker, öffentliches Shop-Fenster falsch | `local_patch` | **behoben** |
| M2 — `--test-lfm-native` meldet einen Qualitätsfehler, obwohl das optionale Modell nicht installiert ist | falsche Diagnose an einem Quellbau | `local_patch` | **behoben** |
| M3 — `CHANGELOG.md` nennt die Null-Prüfung von `WM_GETMINMAXINFO` als offen; ein Quelltext-Wächter fehlt | falsche Aussage in einem öffentlichen Dokument | `local_patch` | **behoben** |
| M4 — Block P ist festgeschrieben, aber nicht gebaut | Kernfunktion fehlt (Dateien mit mehreren Bildern) | `architectural_ripple` | **zurück in die Umsetzung (A9v–A9d)** |
| M5 — keine Zeitmessungen (bereit bis bereit, Aufnahme bis erste Vorschlagsbox) | A1-Rest offen | `architectural_ripple` | offen (Messung, kein Code) |

---

## 1. Messumfang und Methode

Jede Zahl unten ist **auf diesem Knoten gemessen**, keine aus dem Wellenprotokoll übernommene.

| Prüffeld | Werkzeug | Ergebnis |
| --- | --- | --- |
| Vollständige Testsuite | `python -m pytest -q` (mit gebauten Binaries) | **1616 passed / 185 skipped / 0 failed** (6 m 09 s) |
| Testsuite ohne Binaries | `python -m pytest -q` (vor dem Bau) | 1565 passed / 231 skipped / 0 failed |
| Nativer Bau | `python scripts/fetch_models.py` + `python build_native.py` | **PASS** — Exit 0; `PrivateShot.exe` 141 941 544 B |
| Native Selbsttests | 19 `--test-*` Schalter, einzeln | **18 × PASS** (zwei davon mit ihrem Pflichtargument), 1 × ehrlicher SKIP (M2), 0 Fehler |
| Offline-PE | Importtabelle des gebauten EXE | **15 importierte DLLs, 0 Netzwerk-DLLs** |
| Schaufenster-Frische | `python scripts/check_showcase_freshness.py` | **vorher 1 DRIFT von 4, nachher 4/4 OK** |
| Release-Tore | `scripts/release_checks.py`, `scripts/release_readiness.py` | **vorher NO-GO (Schaufenster), nachher `All release preconditions green` / `GO — every checked precondition holds`** |
| Null-Leak-Hygiene | `python scripts/check_public_hygiene.py` | **PASS** — 0 Funde über Arbeitsbaum und Historie |
| Commit-Adressen | `python scripts/commit_email_audit.py` | **PASS** — Exit 0 |
| Lint / Typen | `ruff check .`, `mypy` | **0 Befunde**, 41 Quelldateien |
| Hilfe-Datei, Gerätematrix | Playwright (Chromium, `--mute-audio`), 6 Viewports | **kein waagerechter Überlauf**; 3 Ansichten einzeln angesehen |

Der native Bau brauchte die gepinnten Modellgewichte; `scripts/fetch_models.py` hat sie geholt und
SHA-256-geprüft (`ner_mbert_p0.bin`, `ner_mbert_p1.bin`, `ner_vocab.txt`).

---

## 2. Was die Welle gebracht hat — und was sie nicht bringt

Die Welle hat **Block P** festgeschrieben: der Datei-Wächter soll Dateien mit mehreren Bildern
nicht mehr nach dem ersten Bild beurteilen, sondern vier Urteilsklassen kennen (Fund, sauber,
**nicht vollständig geprüft**, **nicht lesbar**), die Bildzahl ins Urteil schreiben, eine vierte
Ansicht „Nicht geprüft“ führen und in der Zusammenfassung sechs Zahlen nennen, die aufgehen
(`docs/SPEC_WALL_GUARD.md`, `docs/ACCEPTANCE_TESTS.md`, `DESIGN.md`, `ROADMAP.md`).

Der unabhängige Gegenleser (Modell einer anderen Familie, §5) bestätigt: **P1 bis P24 sind
vorhanden, nicht doppelt, und ohne Lücke**; die Widerspruchsfreiheit zwischen Wand, Abnahme und
Blaupause hält. Die Umsetzung fehlt — das ist im Protokoll so festgehalten („festgeschrieben und
noch nicht gebaut“), also kein Fehler der Welle, sondern ihr Auftrag.

**Klassifikation: `architectural_ripple`.** Der Kern (Dateien mit mehreren Bildern korrekt
beurteilen) ist dem Käufer versprochen und fehlt. Er geht mit dem Blast-Radius der Scheiben
A9v (Trennung von Motor und Fenster vor der ersten Zeile), A9a (Zählen, Urteil, Schreiben),
A9b (Liste und Zusammenfassung), A9c (vierte Ansicht) und A9d (Nutzerdokumentation) zurück in
die Umsetzungsphase. Ein Rollback auf null ist nicht angezeigt: die Spezifikation ist vollständig
und der Bruch ist genau benannt.

---

## 3. Die drei Mängel dieser Abnahme

### M1 — Das Schaufenster zeigt nicht das ausgelieferte Produkt (`local_patch`, behoben)

**Befund.** `scripts/release_checks.py` und `scripts/release_readiness.py` meldeten auf diesem
Stand **NO-GO**: *„Showcase matches the binary“*. Drei der vier PNGs in `docs/screenshots/` wichen
vom ausgelieferten Binary ab.

**Beweis, dass es kein Rauschen der Schrift ist.** Der Renderer zeichnet mit ClearType, ein
anderer Windows-Stand rasterisiert anders — das Skript warnt davor. Der Vergleich widerlegt das
hier: die Unterschiede liegen in einem Rechteck von 376 × 33 Pixeln am Kopfbalken
(`411,8`–`787,41`), 0,19 % der Fläche, **965 stark abweichende Pixel**; **jedes andere Pixel ist
bytegleich**. Das vierte PNG (`privateshot_v3_knowledge_hub.png`, anderer Renderpfad) war schon
vorher bytegleich. Damit ist die Rasterisierung dieser Maschine identisch mit der, die den
committed Satz erzeugt hat, und die Abweichung ist **Geometrie, nicht Schrift**.

**Ursache.** `3de2b03` („toolbar overlap“, Issue #22) hat den Kopfbalken neu gerechnet
(`src/native/studio_ui.cpp`, Skalierung der Segmentbreiten, Überlappungswächter). Der
committed Satz stammt aus `a85023f`. Seitdem war der Kopfbalken im Bild nie neu gerendert —
das alte Bild zeigt die *reparierte* Kopfliste mit dem Rahmen um „Bereich | Monitor | 3s“, das
ausgelieferte Binary zeichnet sie ohne.

**Fix.** `python scripts/check_showcase_freshness.py --update` — der Renderer des ausgelieferten
Binary schreibt die vier PNGs selbst. **Determinismus belegt:** zwei unabhängige Läufe erzeugen
bytegleiche Dateien (SHA-256 je PNG identisch), alle vier PNGs haben ihre dokumentierte Größe,
das Tore ist grün. Der Kauf-Veto-Blick auf das Ergebnis: der neue Kopfbalken ist die reparierte
Fassung ohne Überlappung, kein Rückschritt.

**Gehört zum Ziel des Auftrags.** Die Roadmap führt „Showcase-PNGs regenerieren“ als die
fehlende Kernfunktion vor dem Release; dieses GO ist die Bedingung dafür. Das *Veröffentlichen*
des Releases bleibt Eigentümer-Go.

### M2 — Der LFM3-Selbsttest beschuldigt eine Qualität, die er nicht gemessen hat (`local_patch`, behoben)

**Befund.** `PrivateShot.exe --test-lfm-native` endete hier mit
`[FAIL] Native LFM3 classification mismatch (fk=1 nm=0 hotel_fp=0)`. Der Selbsttest misst das
optionale `d1-2B-ONNX`-Modell (`src/native/privateshot_inference.cpp`: der Ordner mit den
geprüften ONNX-Dateien wird gesucht). Ohne diese Dateien läuft der **eingebettete Kontrastiv-
Tiefenscan** — eine andere Schicht, eine andere Messung. Der Selbsttest verglich deren Kandidaten
mit den LFM3-Erwartungen und meldete einen Qualitätsfehler für ein Modell, das nie installiert war.

**Fix** (`src/native/win32_cli_devtools.h`): vor der Urteilszeile prüft der Selbsttest
`InferenceEngine::HasLocalD1ModelFiles()` — der **einzige** Ort, der die Modellorte kennt
(`src/native/privateshot_inference.h:271`, `FindLocalD1ModelDir()`). Fehlen die Dateien, endet
der Lauf mit `[SKIP] …` und Rückgabe 0 (so, wie `package_portable.py` es bei nicht gebündeltem
Modell ohnehin tut). Sind die Dateien **da** und werden nur nicht geladen, bleibt es ein lauter
Fehler (Rückgabe 5) — ein kaputter Einbau darf nicht als „übersprungen“ durchgehen.
**Wächter:** `tests/test_lfm_native_skip_guard.py` hält Reihenfolge, Rückgabewerte und die
Tatsache fest, dass die CLI den Modellort nicht selbst sucht.

### M3 — Eine falsche Aussage in einem öffentlichen Dokument (`local_patch`, behoben)

**Befund.** `CHANGELOG.md` (Welle 2, Abnahme, Stufe 4, „Grenzen, ehrlich“) nennt
`WM_GETMINMAXINFO` als offene Grenze: *„liest `lParam` weiter ohne Prüfung“*. Der Code prüft
die Null seit `1e1973f` (`src/native/win32_wndproc.h:157`, `if (lParam == 0) return 0;`), und
`docs/wave-24-privateshot-studio.md` führt den Satz selbst als offenen Rest („S4“ / „A1-Rest“).

**Fix.** Ein **neuer** Wächter (`tests/test_wndproc_pointer_guard.py`) hält die Null-Prüfung
vor dem Cast fest, und der CHANGELOG bekommt eine Korrekturzeile. Der historische Wellenabschnitt
wird **nicht** umgeschrieben: die Aussage war damals richtig und wird nicht rückdatierend falsch
geschrieben.

---

## 4. Selbst-Pentest (Stufe 3, streng lokal)

Nur eigene Ziele, kein fremder Host, kein Netzwerk.

**Stufe 1 — Zugriff, Rollen, Sitzung, Schreibwege.**
- **Sitzungs-Isolation:** `tests/test_session_limits.py` und der native Selbsttest
  `--test-session-limits` beweisen: der erste Prozess nimmt den Sitzungs-Mutex, ein zweiter
  hält nichts, nach dem Ende des ersten ist die Sitzung frei.
- **Ein Export-Tor:** alle Schreibwege (Speichern-Dialog, Ersetzen durch den Wächter, Zwischenablage,
  Schnellspeichern) laufen durch `ResolveExportDoubts`; die Wächter-Kopie schreibt unter den
  Suffix `_geschwaerzt` und überschreibt das Original nicht (Wächter `test_guard_own_output.py`,
  `test_export_policy.py`, native `--test-export-policy`, `--test-file-guard`).
- **Zeiger- und Pfadgrenzen:** die Fensterprozedur prüft `lParam` vor dem Cast (M3); der
  Datei-Wächter verweigert ein Bild an der Größe **im Kopf**, ehe GDI+ es dekodiert
  (`--test-image-file-io`); lange Pfade laufen über `\\?\`-Präfix
  (QA-Batch #20, `test_hardening_infra.py`).
- **Kopfschutz:** `--test-file-guard` und `--test-image-file-io` laufen grün; die Urteile sind
  fail-closed.

**Stufe 2 — Datenschutz, kein Upload, Speicher.**
- **Kein Netzwerk im Produkt:** Die Importtabelle des ausgelieferten EXE nennt 15 DLLs, **keine
  davon ist eine Netzwerk-DLL** (`ws2_32`, `wininet`, `winhttp` fehlen). Die einzigen Treffer auf
  diese Namen im Quelltext sind der Nachweis, dass sie *nicht* geladen sind
  (`src/native/privateshot_inference.cpp:8592`).
- **Kein Upload im Python-Lauf:** `src/pipeline/memory_guard.py` und `src/pipeline/lfm_protocol.py`
  importieren `socket`/`urllib`/`http.client` — beide, um sie zu **blockieren** (Prozess-Tür,
  `NetworkFirewallGuard`). Sie öffnen keine Verbindung.
- **RAM:** Die Selbsttests `--test-session-tray` (G1–G6) und `--test-blur-scale` beweisen die
  Nullung der Roh- und Daum Buffers und die Grenzen des Slots.
- **Keine Zwischenablage mit ungeschwärztem Bild** ohne Tor: `ResolveExportDoubts` gilt für alle
  Wege; die Wächter-Selbsttests decken den Kopierpfad ab.

**Stufe 3 — SAST und Zero-Leak.**
- `ruff check .` → 0 Befunde; `mypy` → 0 Befunde in 41 Quelldateien.
- `python scripts/check_public_hygiene.py` → **0 Funde** über Arbeitsbaum **und** vollständige
  Historie (acht Secret-Klassen, absolute Pfade, KI-Artefakte).
- `python scripts/commit_email_audit.py` → Exit 0; die gemeldeten Adressen sind die
  SHA-gepinnten Plattform-Baselines, die das Hygiene-Tor selbst ausnimmt.
- C/C++-Muster (`strcpy`/`sprintf`/`wcscat` ohne Prüfung), Python-Muster (`eval`/`exec`,
  `pickle`, `shell=True`): keine Funde im Produktpfad. Die einzigen `WriteFile`-/`ofstream`-Ziele
  im Wächter sind die eigene Kopie, die gelöschte Arbeitsdatei und die verworfene Bilddatei.

---

## 5. Zweite Lesart (die eigene Abnahme urteilt nicht über sich selbst)

Zwei unabhängige Leser haben den Stand gelesen, keiner von beiden ist der Bau dieser Abnahme:

1. **Ein Gegenleser eines anderen Anbieters** (über eine Schnittstelle, die den Arbeitsstand vor
   der Übergabe von Geheimnissen befreit): Fragestellung war der Block-P-Spezifikation und dem
   heutigen Motor gegenüber. **Ergebnis:** P1 bis P24 vorhanden und nicht doppelt; die Spezifikation
   ist in sich widerspruchsfrei; die Verheißungen, die der heutige Motor noch nicht einhält
   (Urteil je Bild, „nicht vollständig geprüft“, „nicht lesbar“, Bildzahl im Urteil, vierte
   Ansicht), sind **ausdrücklich** als „noch nicht gebaut“ gekennzeichnet — kein verdeckter
   Widerspruch, sondern die offene Umsetzung.
2. **Ein zweiter Prüfer** (ein anderes Sprachmodell, in einer getrennten Sitzung, nur lesend) für
   die Sicherheitsseite. Dieser Lauf lieferte **kein Ergebnis** — der Knoten zog den Lauf nicht nach
   (siehe „Grenzen“).

Der erste Leser trägt die Hauptaussage dieser Abnahme; die zweite Stimme fehlt, das ist hier
offengelegt und nicht als „bestanden“ verbucht.

---

## 6. Grenzen, ehrlich

- **Der Bau dieser Abnahme ist ein Quellbau ohne das optionale `d1-2B-ONNX`-Modell** (1,95 GB,
  eigene Lizenz). Der LFM3-Pfad ist damit **nicht** gemessen; gemessen ist der eingebettete
  Kontrastiv-Tiefenscan. Vor M2 stand dort eine falsche Fehlermeldung — jetzt ein ehrlicher
  SKIP. Die Klassifikation dieses Pfades bleibt offen, bis das Modell installiert ist.
- **Der Fremdprüfer hat nicht geliefert.** Ein zweiter Gegenleser (Security-Seite) wurde gestartet
  und blieb ohne Ergebnis. Die Sicherheitsaussagen dieses Berichts stammen aus den eigenen
  Werkzeugen des Repos (native Selbsttests, Leak-Tor, Hygiene-Tor, PE-Importtabelle) — nicht
  aus einer zweiten unabhängigen Lesart.
- **Die Zeitmessungen aus A1 fehlen** (bereit bis bereit, Aufnahme bis erste Vorschlagsbox). Sie
  brauchen 20 Läufe am Tisch und gehören in die Umsetzungswelle, nicht in eine Abnahme.
- **Block P ist nicht gebaut.** Der Käufer-Veto dieses Berichts gilt dem Stand, nicht dem Kern:
  eine Datei mit mehreren Bildern wird weiterhin nach ihrem ersten Bild beurteilt.
- **Die Schaufenster-Bytes** sind auf dieser Maschine erzeugt und hier byte-reproduzierbar
  belegt; auf der Release-Maschine muss `scripts/check_showcase_freshness.py` dasselbe Ergebnis
  liefern. Das Tore läuft dort ohnehin.
- **Ein Veröffentlichungs-Schritt fehlt weiterhin**: `v3.2.0`, `winget` (#500041), Wiki-Sync und
  die Video-Assets sind Eigentümer-Go.

---

## 7. Klassifikation dieser Welle

| Teil | Klassifikation | Begründung |
| --- | --- | --- |
| Block P, Spezifikation | **angenommen** | vollständig, widerspruchsfrei, vom Gegenleser bestätigt |
| Block P, Umsetzung (A9v–A9d) | **`architectural_ripple`** → zurück in die Umsetzung | Kernfunktion fehlt; Blast-Radius in `docs/wave-24-privateshot-studio.md`, §6.2 benannt |
| M1 Schaufenster | **`local_patch`** | behoben, Release-Tor grün |
| M2 LFM3-Selbsttest | **`local_patch`** | behoben, mit Wächter |
| M3 CHANGELOG + Wächter | **`local_patch`** | behoben, mit Wächter |
| A1-Zeitmessungen | offen | Messung am Tisch, kein Code |
| `v3.2.0` / `winget` / Wiki | Eigentümer-Go | nicht in dieser Welle |
