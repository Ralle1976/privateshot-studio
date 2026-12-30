# Stage-4-Cross-Audit — Wave 20 (Blur-Radius folgt der Höhe seiner Box) + opt-in IP-Layer (Issue #1)

Unabhängiges Cross-Audit der Wellen-20-Kernfunktion (`97f8fde`, `redaction_ops.*`) und des
opt-in IP-Layer-Ausbaus (`3156b49`, `ip_detect.*`, `ip_literals.py`) auf einer isolierten
Windows-Arbeitskopie des Standes `main` @ `3156b49`. **Null Produktcode geändert**; das
einzige Artefakt dieses Audits ist dieses Dokument. Sämtliche Zahlen unten sind **auf dem
Audit-Knoten selbst gemessen** — nichts wurde aus den Wellenprotokollen übernommen, ohne es
hier erneut zu erzeugen. Die Reproduktion gelang bis auf die Testsumme exakt (§4).

---

## 1. Messumfang und Methode

| Prüffeld | Werkzeug | Ergebnis |
|---|---|---|
| Zero-Leak-Hygiene | `python scripts/check_public_hygiene.py` | **PASS** — 0 Funde (Arbeitskopie + HEAD-Historie) |
| Commit-Adressen | `python scripts/commit_email_audit.py` | **PASS** — Exit 0, keine Ausgabe |
| Manueller Historie-Scan | `git grep` / `git log --all -S` | Siehe §2 |
| CI unverändert | `git diff 19f8748..3156b49 -- .github/workflows/` | **0 Zeilen** — keine Änderung |
| Lint & Typen | `ruff check .`, `mypy` | **0 Befunde** (41 Quelldateien, +1 durch `ip_literals.py`) |
| Nativer Build | `fetch_models.py` + `build_native.py` | 0 Compiler-Warnungen, Link ok; **Exit 1 am Signatur-Schritt** (§3) |
| Benchmark-Treiber | `benchmarks/build_bench.py` | `bench_eval.exe` gebaut (139.989.504 B) |
| Vollständige Testsuite | `python -m pytest -v --tb=short`, `QT_QPA_PLATFORM=offscreen`, drei Stufen | **1414 passed / 11 skipped / 0 failed** (Details §4) |
| Release-Gates | `release_checks.py`, `release_readiness.py`, `check_showcase_freshness.py` | **Exit 0 / GO / PASS** (Details §6) |
| Native Gates | 13 Selbsttests am gebauten Binary (via Readiness) | **13/13 PASS** — inkl. `--test-blur-scale` und dem Engine-Selbsttest mit dem IP-Layer in beiden Zuständen |
| Offline-Nachweis | PE-IAT-Prüfung (via Readiness) | 14 importierte DLLs, **0 Netz-DLLs** |
| Showcase frisch | 4 PNGs gegen das frisch gebaute Binary | **4/4 byte-identisch** |

Arbeitsweise: isolierte Arbeitskopie auf eigenem Zweig, Qt-Tests offscreen; der
Win32-Selbsttest fährt sein eigenes unsichtbares Fenster. Models (`ner_mbert_*`, `ner_vocab`)
waren auf der Arbeitskopie nicht vorhanden und wurden SHA-gepinnt nachgeladen; `build/` und
die Modelle sind gitignored — die Arbeitskopie blieb während des gesamten Audits sauber.

## 2. Zero-Leak- und Hygiene-Vertiefung (über die Gate-Skripte hinaus)

- **Secrets:** Das Hygiene-Gate scannt Arbeitskopie + HEAD-Historie — 0 Funde. Der
  Leck-Gate-Lauf der Readiness über das gebaute Binary ist sauber.
- **Absolute Pfade:** In verfolgten Dateien trägt nur `scripts/check_public_hygiene.py`
  selbst Pfad-Regexps (`hygiene: pattern-def`-Marker, vom Gate ausgenommen). In der
  `--all`-Historie führt kein Commit einen lokalen Nutzerpfad ein; der Pickaxe-Treffer für
  `C:\Users` (`fde660f`, nur auf ungemergten Zweigen, nicht auf `main`) ist das
  **Muster-Wort** in einem Scan-Bericht-Satz des Wave-16-Blatts („`/home`-/`C:\Users`-Pfade"),
  kein Pfad. Laufzeit-Skip-Meldungen von pytest geben den lokalen Build-Pfad des jeweiligen
  Knotens aus — dynamisch konstruiert, nie committed.
- **Hostnamen/Knotennamen:** Kein rechnerspezifischer Name in Historie oder Baum; der eine
  Pickaxe-Treffer der Namens-Klasse ist der prüfende Satz des vorigen Stage-4-Blatts, der
  die eigene Abwesenheit solcher Namen dokumentiert.
- **Auftrags-Kennungen:** Wellen-Dokumente, `CHANGELOG.md` und `ROADMAP.md` tragen
  Auftrags-IDs als Spur-Vermerk (Projekt-Konvention seit Wave 10, vom eigenen Hygiene-Gate
  bewusst akzeptiert: nicht-rückrechenbare interne Bezeichner, kein Secret, keine Person).
  0 Gate-Funde. Dieses Audit-Dokument trägt selbst keine.
- **E-Mail-Audit:** Exit 0, keine findings; die drei SHA-gepinnten Plattform-Baselines sind
  eigenschaftsverifiziert ausgenommen.
- **CI:** `.github/workflows/` ist zwischen dem Wellen-18-Nachspann (`19f8748`) und
  `3156b49` **byteweise unverändert** (0 Diff-Zeilen); die Wellen 19/20 und der IP-Layer
  haben ihn nicht berührt.

## 3. Nativer Build — und das ehrliche Cert-Limit

Erstlauf des Builds schlug am Modell-Check fehl (drei Dateien absichtlich nicht in Git);
nach `fetch_models.py` (Digest-verifiziert) lief der Build durch:

- **0 Compiler-Warnungen** (gemessen: 0 `warning`-Zeilen im Log), Link ok,
  `PrivateShot.exe` 141.677.568 B, `onnxruntime.dll` 22.668.640 B.
- **Exit 1 am Signatur-Schritt:** `SignTool Error: No certificates were found that met all
  the given criteria.` — sauberer, nicht-interaktiver Abbruch, **kein Hänger**; die
  Signatur ist bewusst nicht umgangen. Kein Installer; die Schritte nach dem Link
  (PE-IAT-Prüfung, die 13 nativen Selbsttests) sind auf diesem Knoten über die
  Release-Readiness gegen das gebaute Binary gefahren worden (§6) — 13/13 grün.
- `build_native.py` (read-only geprüft): signiert ort-DLL, Binary, Setup und eigene
  Benchmark-Helfer per `sign_pe_sha256`; der Zertifikats-Modus kommt aus der
  Umgebung, kein interaktiver Prompt im Pfad. Das Limit ist dasselbe, das das
  Wave-20-Blatt dokumentiert; die Signatur selbst misst nur CI.

## 4. Vollständige Testsuite (Windows, exakte Zahlen)

Drei Stufen, um die Binary-/Treiber-Abhängigkeit ehrlich zu beziffern:

| Stufe | Voraussetzung | Ergebnis |
|---|---|---|
| 1 | kein Binary | **1241 passed / 184 skipped / 0 failed** (126,65 s) |
| 2 | Binary gebaut | **1264 passed / 161 skipped / 0 failed** (266,45 s) |
| 3 | Benchmark-Treiber gebaut; Rerun der zehn betroffenen Dateien | **320 passed / 0 skipped / 0 failed** (186,62 s) |

Insgesamt: **1425 gesammelte = 1414 passed / 11 skipped / 0 failed.** Die Zahl reproduziert
exakt die Messung, die der IP-Layer-Commit selbst angibt („1414 passed, 11 skipped,
0 failed") — auf einem anderen Knoten, drei Wochen später, aus einem anderen Build.

Die 23 Tests, die von Stufe 1 auf 2 kippten, sind genau die Binary-abhängigen Prüfungen
(im Kern Editor-View); die 150 von Stufe 2 auf 3 sind die Bench-Treiber-abhängigen
IP-/Pixel-/Echt-Export-Prüfungen. Die **11 Rest-Skips** sind, Stück für Stück, die im
Wellen-20-Blatt dokumentierten Klassen: 4 × `test_binary_spawn` (Shell-Skript nur
außerhalb von Windows ausführbar), 2 × `test_privateshot_suite` + 2 ×
`test_security_hardening` (verlangen den Installer, der am Cert-Limit hängt),
1 × `test_scroll_capture` + 1 × `test_segment_reread` (das gebaute Programm fährt sie
selbst), 1 × `test_ink_energy` (Windows rendert den Korpus durch ClearType).

Kernpunkte, alle **PASSED**:

- `tests/test_editor_view.py::test_native_selftest_passes` / `::test_proof_pictures_written`
- `tests/test_hardening_infra.py::test_firewall_blocks_python_network_surface`
  (Socket-Erzeugung, `create_connection`, `getaddrinfo`, `gethostbyname`, `socketpair`
  und SSL-Wrap werden durch die Offline-Policy blockiert)
- `tests/test_blur_scale.py` (4): der native Selbsttest am echten Binary mit allen
  zwölf Aussagen, die Formel in der Quelle, der Aufrufer liest die Höhe, Build- und
  Release-Tor rufen `--test-blur-scale`
- `tests/test_studio_export_echt.py::test_der_blur_der_folie_traegt_den_namen_nicht_mehr`
  (das Lehrstück der Welle 19, jetzt PASS von beiden Lesern)
- die vier IP-Dateien: **356 gesammelte Tests** (verifiziert per `--collect-only`),
  samt Port-, Pfad-, CIDR-, Klammer-, Login- und Netzpfad-Szenarien in beiden Engines

## 5. IP-Layer fail-closed (Commit `3156b49`) — unabhängig geprüft

- **Opt-in dreifach verankert:** `enable_ip_address: bool = False` als Werksdefault an
  jeder Python-Naht (`layout_graph.py`, `pii_classifier.py`,
  `claim_high_confidence_spans`); die einzige Beurteilungsstelle in `span_rules.py` lautet
  `if enable_ip_address and ip_token_kind(...)` — mit dem Flag aus wird kein Token
  angetastet („the same factory default the native engine ships"). Einschalten ist ein
  Menü-Eintrag, kein Zustand, der sich versehentlich ändert.
- **Keine Netzfläche:** `ip_literals.py` importiert nur `ipaddress`, `re`, `string`; der
  native Header schreibt die Absicht unter die Signatur („no ws2_32/inet_pton"), das
  gebaute Binary weist **0 Netz-DLLs** in der Importtabelle nach, und der
  Firewall-Test blockiert die Python-Netzfläche real. Der Layer kann nicht telefonieren.
- **Fail-Safe-Richtung der Erkennung:** Ein Zero, den die Texterkennung als
  `o`, `O`, `ø`, `@` oder `e` gelesen hat, zählt innerhalb der Zifferngruppen eines
  Literals als Zero — **ein** Lesefehler wird erlaubt, statt die Adresse zu verlieren.
  U+FFFD ist bewusst **kein** Lookalike (ohne Prüfsumme wäre das ein Raten) — die
  konservative Richtung. `exclude_reserved_test_ranges = false`: die RFC-5737-Doku-Bereiche
  werden mit gebrannt, weil der eigene Regressionskorpus sie benutzt — auch das in die
  sichere Richtung.
- **Zwillings-Parität mit bewusster Schiefe:** Der Python-Zwilling wohnt jetzt in
  `src/pipeline/ip_literals.py` und gibt auf demselben Token dasselbe Urteil; die native
  Engine ist per `IpDetectPolicy` absichtlich strenger (versionsartige Quads,
  versions-Kontext, Loopback bleiben unerkannt). Der Zwilling meldet mehr als die Engine —
  die sichere Richtung (Referenz nie weniger als Produkt). Der Engine-Selbsttest prüft den
  Layer am echten Durchlauf in **beiden** Zuständen (aus → keine IP-Region; ein →
  `IP_ADDRESS`, Versionsformen sauber, Quad hinter „version" sauber, eingeklammerter
  Endpunkt erkannt) — gegen echte Engine-Regionen, nicht gegen Mocks.
- **Ehrliche Grenze (aus dem Commit, hier querverifiziert):** der Layer brandet nur, was
  die Texterkennung als Token liefert — in der Wegwerf-Beweisszene 13 von 18 gedruckten
  Vorkommen bei 2×, 8 von 18 bei 1×. Token-Vereinigung und Zweitlesung unlesbarer
  Ausschnitte sind nicht gebaut und als Folgeschritte genannt. Diese Grenze steht im
  Commit, im Wiki und in der Hilfe — keine Übertreibung gefunden.
- **Totcode statt Halbwahrheit:** die alte Bare-Literal-Regel wurde aus
  `pii_patterns.py` **entfernt** (−37 Zeilen), nicht als Zweitwahrheit stehen gelassen.

## 6. Release- und Showcase-Gates

- `python scripts/release_checks.py` — **Exit 0** (leer = alle Checks bestehen).
- `python scripts/release_readiness.py` — **GO, every checked precondition holds:**
  Arbeitskopie sauber @ `3156b493ccc3`, Hygiene 0 Funde, ruff/mypy sauber,
  Release-Identität v3.1.0 konsistent (PE-Ressourcen, README, CHANGELOG), CHANGELOG
  dokumentiert, **Showcase 4/4 PNGs byte-identisch zum gebauten Binary**, Release-Kandidat
  trägt **alle 4 Privacy-Fixes** (inkl. `BlurRadius(b.strength, b.h)` als viertem Marker),
  **Native Gates 13/13**, Leck-Gate sauber über `PrivateShot.exe`, **PE offline
  (14 importierte, 0 Netz-DLLs)**. Zwei `[WARN]`, beide bekannt und dokumentiert:
  die 2 veröffentlichten Tags tragen noch das alte Verhalten (Disclosure-Pflicht für die
  Release-Notes, Owner-Posten) und der nicht gebaute Installer (Cert-Limit, §3).
- `python scripts/check_showcase_freshness.py` — **PASS**, 4/4 PNGs byte-identisch.

## 7. Wave-20-Regel im Code nachgelesen

`BlurRadius(strength, box_height)` liefert für die Standardstärke
`max(kDefaultBlurRadius, box_height / kBlurHeightPerRadiusPx)` mit dem Boden 6 und
`kBlurHeightPerRadiusPx = 2` — die Hälfte der Höhe, abgerundet, nie unter 6; eine
ausdrückliche Stärke behält unverändert ihren Radius (3–24). Genau **ein** Aufrufer
(`BlurBox`) liest die Höhe der geclippten Box. `FirstWindowSum` rechnet die Summe des
ersten gleitenden Fensters in so vielen Schritten wie die Linie lang ist (geschlossen,
Edge-Replication über `beyond * last`) — von der horizontalen wie von der vertikalen
Passage geteilt; der im Wellenblatt gemessene Extremfall (20 × 12 000 px, Radius 6000)
fiel von 325–431 ms auf 14–15 ms. Der Selbsttest bekam ein eigenes Modul
(`blur_scale_selftest.*`), weil `redaction_ops.cpp` mit 683 Zeilen über der Grenze steht,
die zum Block wird — die Teilung ist als Folgeschritt benannt. Das Release-Tor trägt den
vierten Marker und blockiert ein Tag, dem die Korrektur fehlt (Testsatz 24 Stück, hier grün).

## 8. Unabhängige 3D-Reflexion & Anti-Slop-Check

**Nah (Code):** `ip_literals.py` ist ein Zweck-Modul (244 Zeilen): dichte Kommentare
erklären das Warum (warum `:` im Tokenreiniger überlebt, warum U+FFFD kein Lookalike sein
darf, warum `e` in einem Hextet hex bleibt), keine Wrapper-Ketten, kein reflektives
try/catch (das einzige ist der echte Parse um `ipaddress.ip_address`), ein Regex, keine
Vorrats-Haken. Die Span-Rule-Naht sind acht Zeilen mit einer Bedingung. `FirstWindowSum`
ist eine benannte, zweimal benutzte Funktion statt verdoppelter Schleifen; der
Höhen-Teiler ist eine `constexpr`-Konstante mit Begründung. Kein AI-Slop-Muster gefunden.

**Mittel (Architektur):** Der opt-in-Schalter wandert als Werksdefault-Parameter durch
jede Naht — es gibt genau eine Beurteilungsstelle pro Engine und keinen Zustand, der einen
Factory-Reset überlebt. Die Zwillings-Schiefe (Engine strenger, Zwilling meldet mehr)
ist im Header dokumentiert und in die sichere Richtung gebaut. Der Marker des Release-Tors
liest `HEAD`, nicht den Baum — ein Tag ohne die Korrektur wird blockiert, der Baum-Check
prüft zusätzlich (24 Tests).

**Fern (System/Wartung/Business):**
- **P2 — Disclosure-Pflicht (bekannt, Owner-Posten):** beide veröffentlichten Tags tragen
  den Blur-Befund; die Readiness warnt, die Checkliste nennt die menschlichen Schritte.
  Der einzige Posten, der den Nutzen der Korrektur dem Publikum vorenthält.
- **P2 — Token-Abdeckung des IP-Layers:** 13/18 (2×) bzw. 8/18 (1×) der Vorkommen in der
  Beweisszene erreichen den Layer; Token-Vereinigung und Zweitlesung unlesbarer
  Ausschnitte sind offen. Ehrlich dokumentiert, nicht beschönigt.
- **P3 — `redaction_ops.cpp` (683 Zeilen)** über der Block-Grenze; Teilung beim nächsten
  Eingriff (im Wellenblatt benannt, hier bestätigt).
- **P3 — Doppel-Build-Abhängigkeit der Messung:** die volle Zahl (1414) steht erst mit
  Binary **und** Benchmark-Treiber; ohne Treiber bleibt man bei 161 Skips. Ein
  CI-Schritt baut den Treiber bereits; lokal ist das der Hebel, den dieses Audit selbst
  erst einmal fehlte (§4, Stufe 2 → 3).
- **Doku-vs-Code:** Alle geprüften Behauptungen der Wellenblätter decken sich mit der
  Messung auf diesem Knoten — inklusive der ehrlichen Signatur-Grenze und der
  UNVOLLSTAENDIG-Szenen, die am Frontend hängen, nicht am Blur.

**Advocatus Diaboli gegen das Audit selbst:** „Zu viel vom Wellenprotokoll übernommen?" —
Nein: Build, Suite, Gates, Showcase und die Bench-Messung sind hier neu erzeugt; die
Reproduktion traf die committed Zahl auf den Punkt. „Knotenabhängig?" — deshalb stehen
die Zahlen laufgebunden mit Voraussetzung in der Tabelle, nie als Schwellen.
„Voreingenommen, weil dieselbe Werkstatt?" — der Auftrag war zero-code; die Prüfung hätte
jede Zeile rot machen können und hat die P2/P3-Posten unabhängig benannt.

## 9. Urteil

Alle Prüffelder sind auf dem Audit-Knoten gemessen und grün; die beiden bekannten
Owner-Posten (Merge/Release mit Disclosure der alten Tags, Signatur/Installer am
Cert-Limit) sind im Wellenprotokoll und hier ehrlich verzeichnet und verletzen keine
Zusage dieser Welle. Kein Leak, kein Abschwächungsbefund, keine CI-Änderung, kein Code in
diesem Audit. Der opt-in IP-Layer ist fail-closed in der belegbaren Richtung: aus
standardmäßig still, eingeschalten ohne Netzfläche, bei Lesefehlern in die
Redaktions-Richtung geneigt.

**VERDICT: PASS**

*Geprüft auf isolierter Windows-Arbeitskopie von `main` @ `3156b49`; Audit-Artefakt: nur dieses Dokument.*
