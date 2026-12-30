# Stage-4-Cross-Audit — Wave 17 (EditorView Pan/Zoom/10 %-Einpass-Boden + native `segment_reread`-Fallback)

Unabhängiges Cross-Audit der Wellen-17-Kernfunktionen auf einem isolierten Windows-Arbeitskopie
des Standes `main` @ `19f8748`. **Null Produktcode geändert**; das einzige Artefakt dieses Audits
ist dieses Dokument. Sämtliche Zahlen unten sind **auf dem Audit-Knoten selbst gemessen** —
keine Zahl wurde aus dem Wellenprotokoll übernommen, ohne sie hier erneut zu erzeugen.

---

## 1. Messumfang und Methode

| Prüffeld | Werkzeug | Ergebnis |
|---|---|---|
| Zero-Leak-Hygiene | `python scripts/check_public_hygiene.py` | **PASS** — 0 Funde (Arbeitskopie + HEAD-Historie) |
| Commit-Adressen | `python scripts/commit_email_audit.py` | **PASS** — Exit 0, keine findings |
| Manueller Historie-Scan | `git log --all -S` / `git grep` | Siehe §2 |
| Native Build | `python scripts/fetch_models.py` + `python build_native.py` | **PASS** — Exit 0 (Details §3) |
| Vollständige Testsuite | `python -m pytest` (zweimal, s. §4) | **825 passed / 45 skipped / 0 failed** |
| S18-Fallback-Gate | `python benchmarks/segment_reread_fallback_gate.py` | **GRUEN** — Exit 0 (Details §5) |
| Editor-View-Selbsttest | `PrivateShot.exe --test-editor-view` | **PASS** — 41 Prüfschritte, 5 Beweisbilder (Details §6) |
| Firewall-0-Socket | `tests/test_hardening_infra.py::test_firewall_blocks_python_network_surface` | **PASSED** |
| Release-Gates | `release_checks.py`, `release_readiness.py`, `check_showcase_freshness.py` | **GO / PASS** (Details §7) |
| Lint & Typen | `ruff check .`, `mypy` | **0 Befunde** (40 Quelldateien) |
| CI unverändert | `git diff main -- .github/workflows/` | **leer** — keine Zeile berührt |
| Showcase frisch | 4 PNGs gegen das gebaute Binary | **4/4 byte-identisch** |

Arbeitsweise: isolierte Arbeitskopie auf eigenem Zweig, Qt-Tests mit `QT_QPA_PLATFORM=offscreen`;
der Win32-Selbsttest fährt sein eigenes unsichtbares Fenster und braucht keine Qt-Plattform.
Der Audit-Knoten ist ein echtes Windows mit Desktop-Sitzung — genau die Umgebung, die die
GUI-Selbsttests laut Wellenprotokoll brauchen.

---

## 2. Zero-Leak- und Hygiene-Vertiefung (über die Gate-Skripte hinaus)

- **Secrets:** Das Hygiene-Gate scannt Arbeitskopie + HEAD-Historie gegen acht
  Secret-Klassen (GitHub-Tokens, Stripe, OpenAI, AWS, Google, Slack, Private-Key-Blöcke) —
  0 Funde. Der Fallback-Gate-Lauf listet in S16 ein `ghp_`-Formateeispiel: das ist das
  **synthetische Test-Fixture** des Benchmark-Korpus (bewusst gelegt, um die Detektion zu messen),
  kein echtes Credential.
- **Absolute Pfade:** In verfolgten Dateien trägt nur `scripts/check_public_hygiene.py` selbst
  Pfad-Regexps — eindeutig markiert mit dem `hygiene: pattern-def`-Marker, den das Gate von
  Funden ausnimmt. In der `--all`-Historie: keine Einführung lokaler Nutzerpfade.
- **Hostnamen/Knotennamen:** Alle Muster-Treffer („Desktop-Hintergrund", „Desktop-Ursprung")
  sind deutsche Fachbegriffe, keine Rechnernamen. Kein Commit in der Historie führt einen
  `DESKTOP-*`-artigen Namen ein.
- **Auftrags-Kennungen:** Die Wellen-Dokumente tragen Auftrags-IDs als Spur-Vermerk
  (Projekt-Konvention seit Wave 10). Das ist vom eigenen Hygiene-Gate bewusst akzeptiert:
  die IDs sind nicht-rückrechenbare interne Bezeichner, kein Secret, keine Person. Dieses
  Audit-Dokument trägt selbst keine.
- **E-Mail-Audit:** Jede Autor-/Committer-Adresse in der Historie ist GitHub-No-Reply oder
  schmal, SHA-gepinnt und eigenschaftsverifiziert ausgenommen (drei Plattform-Commits). Exit 0.

---

## 3. Native Build (C++ `segment_reread` im ausgelieferten Binary)

Erstlauf des Builds schlug **ehrlich** fehl: `Missing required model files: ner_mbert_p0.bin,
ner_mbert_p1.bin, ner_vocab.txt` — korrektes Verhalten, die drei Dateien sind absichtlich
nicht in Git (`.gitignore` Z. 21–23) und werden SHA-256-gepinnt geladen. Nach
`python scripts/fetch_models.py` (135.359.829 B Modell + 995.526 B Vokabular, beides
Digest-verifiziert) lief der Build sauber durch:

- **Exit 0**; alle eingebauten Selbsttests grün, darunter der scroll-capture-Selbsttest
  (23 [OK]-Zeilen im Log-Ausschnitt) und der Segment-Reread-Kompilatweg
  (`segment_reread.obj` → statische Bibliothek → Binary, siehe `build_native.py` Z. 124–233).
- Artefaktgrößen: Bibliothek 17.099.718 B, `PrivateShot.exe` 141.571.368 B,
  Setup 164.657.960 B, onnxruntime-DLL 22.668.600 B.
- **Offline-Nachweis:** 14 importierte DLLs, **0 Netz-DLLs** (kernel32, user32, gdi32, comdlg32,
  ole32, shell32, shlwapi, advapi32, bcrypt, crypt32, gdiplus, oleaut32, zwei winrt-API-Sets).

Die C++-Zweitlesung ist reiner C++-Code ohne Windows-Header (`segment_reread.cpp`, 533 Zeilen;
Spiegel von `src/pipeline/segment_reread.py`) und hängt in der Engine an der gemeinsamen
Token-Klassifizierungs-Naht (`privateshot_inference.cpp` inkludiert `segment_reread.h`) —
somit auf beiden Frontends live, wie im Wellenprotokoll behauptet. Querverifiziert.

---

## 4. Vollständige Testsuite (Windows, exakte Zahlen)

Zwei Läufe, um die exe-Abhängigkeit ehrlich zu beziffern:

| Lauf | Voraussetzung | Ergebnis |
|---|---|---|
| Vor dem Native-Build | `build/PrivateShot.exe` fehlt | **800 passed / 70 skipped / 0 failed** (39,6 s) |
| Nach dem Native-Build | exe gebaut | **825 passed / 45 skipped / 0 failed** (147,1 s) |

Die 25 Tests, die von skip auf pass kippen, sind genau die Binary-abhängigen Prüfungen —
im Kern die Editor-View-Tests. Kernpunkte:

- `tests/test_editor_view.py::test_native_selftest_passes` — **PASSED**
- `tests/test_editor_view.py::test_proof_pictures_written` — **PASSED**
- `tests/test_hardening_infra.py::test_firewall_blocks_python_network_surface` — **PASSED**
  (Socket-Erzeugung, `create_connection`, `getaddrinfo`, `gethostbyname`, `socketpair` und
  SSL-Wrap werden durch die Offline-Policy blockiert — der 0-Socket-Check greift real.)
- `tests/test_segment_reread.py::test_selftest_reports_complete` — **SKIPPED auf Windows,
  ausdrücklich per Design**: die Skip-Zeile nennt den Grund („on Windows the built
  PrivateShot.exe runs these checks"); der C++-Selbsttest dieser Schicht baut mit g++ und
  läuft im Linux-CI-Job. Die Windows-äquivalente Messung derselben Funktion ist das
  Fallback-Gate (§5) — beide Schienen sind im CI verdrahtet, keine Lücke.

---

## 5. S18-Fallback-Gate (Block E, auf dem frisch gebauten Binary gemessen)

`PRIVATESHOT_DISABLE_WINDOWS_OCR=1` zwingt den ONNX-Fallback-Zweig; das Gate läuft gegen
`build/PrivateShot.exe`:

```
[GRUEN] S18_Cloud_Freigabe_Dialog.png: entfernt=3 unlesbar=7 leck=0 fehlalarme=0 (fallback axis)
[GRUEN] C6_Kreditrechner.png: 0 Regionen, 54 tokens
[HINWEIS] S16: 1 Rest  (dokumentierte Fallback-Recall-Lücke, nicht von der Zweitlesung berührt)
[GRUEN] S17: status=UNVOLLSTAENDIG fehlalarme=0
[GRUEN] S19: status=UNVOLLSTAENDIG fehlalarme=0
[HINWEIS] S20: 1 Rest  (Recall-Lücke)
[HINWEIS] S21: 2 Reste (Recall-Lücke)
segment_reread_fallback_gate: GRUEN   (Exit 0)
```

**Keine Abschwächung gefunden — das Gate fordert genau die im Wellenprotokoll versprochene
Sicherheits-Achse** und deckt den Unterschied zwischen Fordern und Berichten offen im Code auf:
rot wird es bei `leck > 0`, `fehlalarme > 0` oder einer Entfernung mit `rest != 0`
(halbe Entfernungen); die entfernte Zahl selbst wird **berichtet, nicht gefordert** —
weil der Läufer die S18-Dateinamenzeilen generell nicht liest (dokumentierte Recall-Lücke
aus Wave 16). E2s `entfernt=2` vom Wellen-15-Messknoten ist auf dem Läufer unerreichbar;
lokal auf dem Audit-Knoten misst die Schiene `entfernt=3` — konsistent mit der Angabe im
Wellenprotokoll für den CI-Läufer. Jeder `[HINWEIS]`-Rest ist ein dokumentierter
Wellen-16-Stand (Recall), kein Neubefund dieser Welle.

---

## 6. EditorView-Selbsttest und Beweisbilder (Block D)

- Direkter Lauf: `[PASS] editor view complete`, Exit 0.
- **41 `check()`-Assertions** im Selbsttest (`src/native/main_win32.cpp`, Abschnitt
  `--test-editor-view`), gefahren über die echten Befehle (`StudioPanBy`, `StudioZoomAt`,
  `SCMD_ZOOM_RESET`, `PushRegionHistory`).
- Stichproben der Assertions zeigen Substanz, keine Hohl-Checks:
  Einpass-Boden `canvas_scale == 0.10` (Toleranz 0,0005), erste Streifenzeile 18 px unter
  dem Canvas-Anfang, Streifen zentriert, Invariante 1 (Versatz (0,0) beim Einpass),
  Banner-Neu-Ankerung (44 px), **Pixel-Rücklesung** (`gray_at(512,106) == 30` für die erste
  Zeile, `gray_at(512,300) == 127` für den Streifenkörper) — das D6-Vergleichsbild wird gegen
  die Quellpixel gelesen, nicht gegen eine Behauptung.
- Alle **5 Beweisbilder** wurden geschrieben und technisch verifiziert: je 1280 × 800 px,
  40.803 – 44.207 B (`editor_strip_open`, `editor_zoom_anchor`, `editor_d6_scale100`,
  `editor_pan_bottom`, `editor_pan_top`). Die bildliche Sichtung selbst bleibt der
  Master-Sichtung vorbehalten (Audit-Knoten-Konvention); die Dateigrößen und -maße
  widersprechen keiner Behauptung aus `docs/wave-17-privateshot-studio.md`.

**Red-before-green bleibt nachvollziehbar:** die beiden Probe-Commits des Wellenprotokolls
(Zoom-Anker-Entzug → genau 4 rote D3-Halte-Checks; Einpass-Austritt+Anker-Entzug → 15 rote
Checks) sind in der Historie vorhanden, und der Baum des geprüften Standes ist der
wiederhergestellte Baseline-Zustand — `git diff main` ist leer, der Selbsttest trägt die
aus dem Probe-Befund entstandenen Zusatz-Checks (darunter die `CleanWordAscii`-Prüfschritte
21/22 aus den B-Proben).

---

## 7. Release- und Showcase-Gates

- `python scripts/release_checks.py` — **Exit 0**.
- `python scripts/release_readiness.py` — **GO**, alle Kernposten PASS:
  Arbeitskopie sauber, Hygiene 0 Funde, ruff/mypy sauber, Release-Identität v3.1.0 konsistent,
  CHANGELOG dokumentiert, **Showcase 4/4 PNGs byte-identisch zum gebauten Binary**,
  Release-Kandidat trägt alle 3 Privacy-Fixes, Binaries jünger als ihre Quellen,
  **Native-Gates 12/12 Selbsttests**, Leck-Gate sauber über das exe, **0 Netz-DLLs**.
  Ein `[WARN]` (bekannt, dokumentiert): das veröffentlichte Tag `v3.0.0` liefert noch das
  alte Verhalten — Release-Notes-Nachtrag bleibt Owner-Posten.
- `python scripts/check_showcase_freshness.py` — **PASS** (4/4 PNGs byte-identisch).

---

## 8. CI- und Abschwächungs-Prüfung

- `.github/workflows/ci.yml` ist **byte-identisch mit `main`** (leerer Diff); dieser Audit
  ändert ausschließlich `docs/`.
- Der Linux-CI-Job ruft `pytest tests/test_segment_reread.py` **ohne `-k`-Filter** auf
  (Fix im Kopf-Commit dieses Standes — der Filter hätte den Selbsttest stumm geschaltet).
- Der Windows-CI-Job fährt die volle Suite, das Fallback-Gate als eigener Schritt
  (mit JSON-Bericht als Artefakt) und rendert die Editor-View-Beweisbilder ins Artefakt.
- Test-Assertions gegen die Wand (`docs/SPEC_WALL.md` Block D/E) abgeglichen: D1–D12 und
  E1–E5 tragen Rücklese-Maßstäbe im Selbsttest bzw. im Gate; nichts wurde abgeschwächt,
  keine Behauptung entfernt, keine Schwelle gesenkt. Die einzige „Lockerung" des Standes —
  das Gate **fordert** statt `entfernt=2` nur die Sicherheits-Achse — ist im Wellenprotokoll
  begründet, im Gate-Kommentar dokumentiert und messbar richtig (siehe §5).

---

## 9. Unabhängige 3D-Reflexion & Anti-Slop-Check

**Nah (Code):** Der View-Zustand ist eine minimale Struktur (`pan_x`, `pan_y`, `scale`,
0 = Einpass) in `studio_ui.*` — kein Konfigurationspfad, keine Scrollbars, keine
Vorrats-Hooks; die fünf Erweiterungshaken der Blaupause bleiben Haken, nichts wurde auf
Vorrat gebaut. Assertions lesen Pixel und Layout zurück statt Mocks. Anti-Slop: keine
Wrapper-Ketten, keine leeren try/catch-Blöcke im geprüften Neuland; die Datenklammer
`kBannerRowH` ist eine benannte Layout-Konstante (Haken B-2), wie spezifiziert.

**Mittel (Architektur):** Die Zweitlesung als aufrufbarer *Schritt* mit injiziertem Leser
(Haken B-3) hält die Regel austauschbar und auf beiden Frontends live — die sichere
Paritätsrichtung (Referenz nie mehr als Produkt) ist querverifiziert. Der Selbsttest liegt
bewusst in derselben Übersetzungseinheit wie `g_app`/`ProofApp` — im Wellenprotokoll
begründet; alternativ wäre eine künstliche Naht entstanden. Nachvollzogen und akzeptiert.

**Fern (System/Wartung/Business):**
- **P2 — Release-Schuld (bekannt, Owner-Posten):** alles nach `v3.1.0` ist unveröffentlicht;
  der `v3.0.0`-Warn des Readiness-Gates bleibt. Kein Scope dieser Welle, aber der einzige
  Posten, der den Nutzen der gebauten Funktionen aktuell dem Publikum vorenthält.
- **P2 — `main_win32.cpp` wächst:** 9.557 Zeilen (Wellen-16-Stand: 9.260) — +297 Zeilen
  stammen aus dem Editor-View-Selbsttest an der dokumentierten Naht. Die im Wellenprotokoll
  versprochene eigene Teilungs-Architektur-Step bleibt fällig und sollte nicht weiter
  aufgeschoben werden; der Selbsttest allein wird mit jeder D-Welle weiter wachsen.
  *Nachtrag Wave 18 (2026-12-13):* der Posten ist erledigt — die Schale liegt in 21 Teilen
  (`win32_*.h`) neben einer Einheit von 503 Zeilen, byteweise umgezogen und auf Zeilen-,
  Objekt- und Bildebene nachgemessen; Maße, Beweise und Grenzen stehen in
  `docs/wave-18-privateshot-studio.md`. Dieser Nachtrag ändert kein Urteil des Audits.
  Wo dieses Blatt die eine Datei als Ort nennt, gilt seit dieser Welle der Teil: die 41
  `check()`-Assertions des Editor-View-Selbsttests (Abschnitt oben) liegen in
  `win32_proofs.h`; die in §10 als Owner-Posten geführte Teilung ist als Arbeitspaket
  erledigt, Merge und Release bleiben dort.
- **P3 — `segment_reread.cpp` (533 Zeilen)** liegt leicht über der Teilungs-Schwelle des
  300-Zeilen-Signals, aber unter der harten Grenze; Spiegel-Charakter (1:1 zur
  Pipeline-Referenz) ist ein legitimer Grund, sie zusammenzuhalten — beim Andocken von
  Haken B-3-Regeln erneut prüfen.
- **P3 — Doppel-Lauf im Bildtest:** `test_proof_pictures_written` startet das exe ein
  zweites Mal (eigenes Ausgabeverzeichnis). Verzehnfacht nichts, kostet ~doppelte
  Renderzeit pro CI-Lauf; unkritisch, aber ein bekannter Hebel.
- **Doku-vs-Code:** Alle geprüften Behauptungen des Wellenprotokolls decken sich mit der
  Messung auf diesem Knoten — inklusive der ehrlich umgestellten E2-Sicherheits-Achse und
  der Grenzen (Rad-Routing als Handler-Struktur, Windows-OCR-abhängige Zeilen unverändert).
- **Windows-Laufzeitgrenzen, ehrlich:** GUI-Selbsttests brauchten und nutzten eine echte
  Desktop-Sitzung (hier vorhanden); auf Kopfless-Läufern melden sie `[SKIP]`. Der
  g++-Selbsttest der Zweitlesung ist Linux-Schiene. Der Abgleich mit dem zentralen Wissensbestand
  entfällt auf diesem Bau-Knoten planmäßig (Auftrag) — im Wellenprotokoll dokumentiert, kein
  Fehler. Die Bildsichtung der 5 Beweisbilder ist technisch verifiziert (Maße/Größen/
  Format), die visuelle Abnahme bleibt der Master-Sichtung — dies ist die einzige
  Prüfschritt-Verlagerung dieses Audits und ist als solche benannt.

**Advocatus Diaboli gegen das Audit selbst:** „Zu viel vom CI-Lauf übernommen?" — Nein:
Build, Suite, Gates, Bilder sind hier lokal neu erzeugt; aus dem Wellenprotokoll wurden nur
die Probe-Run-Nummern als Historie zitiert. „Windows-Ergebnisse sind knotenabhängig?" —
deshalb nennt der Bericht Knoten-Kontext (echte Desktop-Sitzung) und hält Zahlen
laufgebunden, nie als Schwellen. „Voreingenommen, weil dieselbe Werkstatt?" — der
Prüfauftrag war zero-code; die Prüfung hätte jedes Ergebnis rot machen können und hat die
P2/P3-Posten unabhängig benannt.

---

## 10. Urteil

Alle Prüffelder sind auf dem Audit-Knoten gemessen und grün; die drei bekannten
Owner-Posten (Merge/Release, Showcase-Publishing, `main_win32.cpp`-Teilung) sind im
Wellenprotokoll und hier ehrlich verzeichnet und verletzen keine Zusage dieser Welle.
Kein Leak, kein Abschwächungsbefund, keine CI-Änderung, kein Code in diesem Audit.

**VERDICT: PASS**

*Geprüft auf isolierter Windows-Arbeitskopie von `main` @ `19f8748`; Audit-Artefakt: nur dieses Dokument.*
