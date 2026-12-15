# Wave 21: redaction_ops-Split + IP-Token-Vereinigung/Zweitlesung + Pixelbesitz + S16/S28

**Datum:** 2026-12-15
**Ziel:** Ralle1976/privateshot-studio (Windows, MSVC)

---

## 0. Was diese Welle liefert

1. **Verhaltensneutraler Split** von `src/native/redaction_ops.cpp` (683 LOC) in sieben
   fokussierte Module, das größte 246 LOC. Die Fassade als `.cpp` entfällt;
   `redaction_ops.h` ist der eine Include des Moduls.
2. **IP-Layer (Opt-in): Token-Vereinigung und Zweitlesung.** Die Beweisszene erreicht
   **18/18 bei 1×** und **17/18 bei 2×** (vorher 8/18 bzw. 13/18), bei 0 Fehlalarmen,
   unberührtem Werksdefault und 0 Netz-DLLs.
3. **Pixelbesitz in der Verifikation** (`VerifyBurnedBoxes`): eine spätere, überdeckende
   Box wird über die Pixel gerichtet, die sie noch besitzt (S19/S27).
4. **Großschrift-ß / Splitting (S16/S28):** zwei schmale Regeln. Die Studio-Export-Gate
   beweist den Schreibpfad jetzt auch für die beiden Straßen der gezoomten Tabelle; die
   Lücke der Produkt-Erkennung bleibt sichtbar — gemessen und vom Detektor-Achsen-Lauf
   der Korpus-Suite als offene Detektor-Lücke gemeldet.

---

## 1. Verhaltensneutraler Split

### Vorher

`src/native/redaction_ops.cpp` — 683 LOC, Brand-, Blur-, Verify-, Box-, Stil-, Verlauf- und
Hilfslogik in einer Datei (über der 500-Zeilen-Blockgrenze des Projekts).

### Nachher

| Modul | Datei | LOC | Verantwortung |
|-------|-------|-----|---------------|
| Pixel-Ops | `redaction_ops_pixel_ops.cpp` | 166 | FillBox, PixelateBox, BlurBox, BoxBlurPass, PixelateBlockSize, BlurRadius |
| Verifikation | `redaction_ops_verify.cpp` | 246 | VerifyBurnedBox, VerifyBurnedBoxes, MaxLocalGradient, Pixelbesitz |
| Box-Geometrie | `redaction_ops_box.cpp` | 216 | BuildEffectBoxes, GrowBoxToInk, ClipBox, BackgroundLuma, Column/RowHasInk |
| SmartFill | `redaction_ops_smartfill.cpp` | 79 | SampleSmartFillBorderArgb, MeanChannel, ChannelMedian |
| Stil | `redaction_ops_style.cpp` | 44 | StyleToken, StyleFromToken, StyleFromRegion |
| Verlauf | `redaction_ops_history.cpp` | 42 | EditorHistory |
| Hilfen | `redaction_ops_utils.cpp` | 23 | LumaAt, SameRegions |
| Typen | `redaction_ops_types.h` | 30 | gemeinsame Typen |
| Ein Include | `redaction_ops.h` | 36 | bindet die Modul-Header ein |

`build_native.py` baut die neuen Objekt-Stems; `scripts/release_tags.py` folgt den neuen
Pfaden (die Marker der Privacy-Fixes zeigen auf `redaction_ops_box.cpp` /
`redaction_ops_pixel_ops.cpp`).

### Beweis der Verhaltensneutralität

- `PrivateShot.exe --test-v2-workflow` — alle Checks PASS
- `PrivateShot.exe --test-blur-scale` — alle Checks PASS
- `--test-v3-annotations`, `--test-export-policy`, `--test-ink-growth`, `--test-image-file-io` — PASS
- PE-IAT der gebauten `PrivateShot.exe`: **0 Netz-DLLs** (`ws2_32`, `wininet`, `winhttp`, `mswsock` nicht importiert)

Am Burn/Blur wurde keine Zeile Verhalten geändert; der Split verschiebt nur Code zwischen
Übersetzungseinheiten.

---

## 2. IP-Layer: Token-Vereinigung und Zweitlesung

### Was die Texterkennung anrichtet

Die Erkennung zerlegt gedruckte Literale (`192.0.2.5(Preferred)` → `192.`, `@.`, `2`,
`.5(Preferred)`), liest die durchgestrichene Null als `@`, `O`, `o`, `e`, `ø` oder `Ø`, und
liefert bei großer Schrift für ein ganzes Literal einen einzigen Ink-Token.

### Regeln (Engine und Zwilling)

- `IpPiece` / `ip_piece` — ein Token als Stück eines Literals: Dot und Colon bleiben
  (`192.` bleibt `192.`), die Zeichen außen herum fallen weg.
- `IpPiecesKind` / `ip_pieces_kind` — die Stücke als ein Wort gelesen: nach Host, nach
  Login (`admin@` + `198.51.100.7`), nach Netzpfad (`\\192.0.2.5\share`), nach URL.
  Treffen drei Doppelpunkte aufeinander (`db8::` + `:1`), sind es zwei.
- `IpPieceStartsLiteral` / `ip_piece_starts_literal` — wo ein Literal beginnt: Schema,
  Login-`@` mit zwei Buchstaben davor, oder Punkt/Doppelpunkt hinter zwei Zifferngruppen.
  Die Nummer einer Liste (`10.`) beginnt keines.
- `ip_cut` — wo die Erkennung ein Literal geschnitten haben kann.

### Vier Pässe in der Engine (`privateshot_inference.cpp`)

1. **Zweitlesung** (`segment_reread.cpp`): ein Abschnitt, den die erste Lesung nicht lesen
   konnte (Ink-Token, oder Stücke, die ein Literal beginnen und keines ergeben), wird
   isoliert und über eine kurze Skalenleiter erneut gelesen (`1.0`, reduzierter Druck,
   `1.3`, `1.6`, `2.5`; begrenzt auf 64 Zweitlesungen pro Bild). Die erste Stufe, die ein
   Literal liefert, beendet die Leiter; ein vollständiger Abdruck, den nur die Ausschlüsse
   der Policy verhindern (Loopback, Version), beendet sie ebenfalls.
2. **Vereinigung über eine Zeile**: Stücke, die sich berühren oder über eine Lücke
   aneinanderhängen, wo ein Literal geschnitten sein kann.
3. **Vereinigung über das Zeilenende**: das letzte Stück einer Zeile, das ein Literal
   beginnt, mit dem ersten der nächsten Zeile.
4. **Einzel-Token-Regel** wie bisher.

Damit der Produktaufruf die Zweitlesung erreicht (das Produkt klassifiziert die Tokens
eines Bildes, ohne das Bild zu übergeben), hält `IpPicture` die Pixel der letzten
Erkennung bis zur ersten Klassifikation genau dieser Tokens; danach nur noch die
Verdikte je Abschnitt. Eine Auffrischung ohne Bild liefert damit dieselben Boxen.

### Messung auf der Beweisszene (`benchmarks/ip_proof_scene.py`)

18 gedruckte Adressen (RFC 5737 / RFC 3849) und 5 Köder (Versionen, Loopback, Liste),
in Cascadia Mono mit durchgestrichener Null, bei 1× und 2×.

| Messung | 1× | 2× |
|---------|----|----|
| Einzel-Token-Regel (Stand Wave 20)¹ | 4/18 | 5/18 |
| + Vereinigung, ohne Zweitlesung (`tok@`) | 6/18 | 8/18 |
| **+ Zweitlesung (Produktaufruf `imgtok@`)** | **18/18** | **17/18** |
| Köder unter einer IP-Region | 0 | 0 |
| IP-Regionen bei ausgeschalteter Ebene | 0 | 0 |
| Auffrischung ohne Bild | gleiche Boxen | gleiche Boxen |
| Im Export verbrannt | 18/18 | 17/18 |
| Nach dem Export noch adressenförmig lesbar | keines | keines |

¹ gemessen mit derselben Engine: die Tokens der ersten Erkennung werden 600 px
auseinandergezogen, sodass weder Vereinigung noch Zeilenend-Pass noch Zweitlesung
greifen können — übrig bleibt genau die Einzel-Token-Regel mit der Policy der Engine.

**Vergleich zum dokumentierten Stand aus Wave 20** (Stage-4-Audit, Wegwerf-Szene):
13/18 bei 2× und 8/18 bei 1×. Die Wellen-21-Szene ist eine feste, im Repo liegende
Szene (`benchmarks/ip_proof_korpus.py`) und deutlich härter als die Wegwerf-Szene — mit
derselben Einzel-Token-Regel erreicht sie nur 5/18 bzw. 4/18. Beide Bezugsrahmen sind
deshalb in der Tabelle getrennt ausgewiesen.

### Restgrenze bei 2× — mit Messung belegt

`proxy` (`[::ffff:203.0.113.9]:8080`) wird bei 2× nicht erreicht. Ursache ist die
Texterkennung, nicht die Regel:

- Die erste Erkennung liefert über dem ganzen Literal **einen** Ink-Token (U+FFFD).
- Die Zweitlesung liest den Körper bei keiner Stufe: geprüft wurden `1.0`, `0.394`
  (die reduzierte Stufe der Leiter), `1.3`, zusätzlich `0.5` und `0.6` mit bilinearer,
  Box-, Nearest- und Lanczos-Skalierung — gelesen wird immer nur `http://[:`, bei
  `0.5`/`0.6` höchstens der Schwanz `:8080;`, nie der Körper `[::ffff:203.0.113.9]`.
- Bei 1× wird dieselbe Zeile erreicht (18/18).

### Zwillings-Parität

`src/pipeline/ip_literals.py` trägt dieselben Regeln (`ip_piece`, `ip_pieces_kind`,
`ip_piece_starts_literal`, `ip_cut`, `ip_joined_runs`); `tests/test_ip_piece_joining.py`
vergleicht Zwilling und Engine über Zeilen aus Tokens und über Zeilenumbrüche.
**Ehrliche Lücke:** die Python-Pipeline ruft die Stück-Regeln noch nicht auf —
`src/pipeline/span_rules.py` liegt außerhalb des Dateivertrags dieser Welle und bleibt
unverändert; die Pipeline liest dort weiterhin Einzel-Tokens. Der Zwilling ist also
paritätisch, die Pipeline-Verdrahtung ist offen.

### Gehaltene Invarianten

- Werksdefault `ip_protection_enabled = false`; `enable_ip_address = False` in
  `claim_high_confidence_spans` — unverändert.
- 0 `ws2_32.dll`/Netz-DLLs in der IAT der `PrivateShot.exe`.
- 0 Fehlalarme: Versionen (`2.3.4.5`, `2.4.1.0`, `1.2.3.4`), Loopback (`127.0.0.1`) und
  die Liste (`10. 20. 30. 40`) bleiben unberührt.

---

## 3. Pixelbesitz in der Verifikation (S19/S27)

Der Export brennt seine Boxen nacheinander; wo eine spätere Box eine frühere überdeckt,
tragen die Pixel die Wirkung der späteren. `VerifyBurnedBox` urteilte bisher über alle
Pixel einer Box und verweigerte eine Box, deren Rand eine spätere Box übermalt hatte.

Neu richtet `VerifyBurnedBoxes` jede Box über die Pixel, die sie **noch besitzt**
(`PixelOwners`): Blackout, SmartFill, Pixelate und Blur prüfen nur eigene Pixel; bei
Pixelate und Blur zählen Block-Referenz und Nachbarpaar nur, wo beide Pixel derselben
Box gehören. `BoxVerdict.owned` nennt den Anteil, den eine Box noch besitzt. Die
Einbox-Signatur `VerifyBurnedBox` bleibt unverändert.

Beweis: der Treiber-Modus `owncheck` (13 benannte Prüfungen über überlappende und
manipulierte Boxen aller Stile) und ein echter Export, in dem eine überdeckte Box
`verify = true` und `owned = 0.5` meldet.

---

## 4. Großschrift-ß und Splitting (S16/S28)

### Analyse

Beide Python-Erkenner lesen das scharfe S großer Schrift als großes B (`BergstraBe 41`
für `Bergstraße 41`); keine Faltung macht daraus das Wort. Der Frontend-Leser schneidet
außerdem den Schlüssel der IDE-Zeile ab und liefert dessen Präfix ein Glyph daneben
(`ghR_` für `ghp_`), während ein Zeilenleser den Schlüssel hinter seinem Label liest
(`Artefakt-Schluessel: ghp_…`).

### Zwei schmale Regeln

1. **Scharfes S als B trägt sein Wort** — für den unabhängigen Leser, der beurteilt, was
   ein Leser noch liest. Nur ein Wort, das das Glyph trägt, hat eine solche Druckform;
   ein zweites Zeichen daneben wird nicht verziehen.
2. **Ein Schlüssel wird über den Anker des Produkts geortet** — die Zeile druckt das
   Präfix wieder, am Anfang (wie der Frontend-Leser) oder hinter dem Label (wie ein
   Zeilenleser).

Die Schreibachse bleibt streng: sie brennt die Straße nicht, wenn die Erkennung sie als
`BergstraBe` druckt.

### Ergebnis: S28 schließt im Schreibpfad — die Produkt-Lücke bleibt gemeldet

Mit Regel 1 sind die Straßen für die Leser geortet; die manuelle Achse beweist, dass eine
Box über ihnen sie verbrennt. Die Studio-Export-Gate meldet S28 damit `PASS`: ihr Anspruch
ist der Schreibpfad, und der ist für die beiden Straßen jetzt bewiesen. Die gepinnte
Erwartung in `tests/test_studio_export_echt.py` folgt dem gemessenen Zustand
(`ohne_kasten`, `ungelesen`, `daneben` leer; beide Straßen in der Kontrolle gelesen, nach
dem Brand von keinem Leser mehr).

**Was bleibt, ist eine Lücke der Produkt-Erkennung — und sie bleibt sichtbar.** Die
Schreibachse brennt die Druckform nicht; im erkannten Export bleiben beide Straßen lesbar:

```
frontend  erkannt.png   'BergstraBe', 'MusterstraBe'
indep     erkannt.png   'BergstraBe 41', 'MusterstraBe 7'
```

Diese Lücke ist an drei Stellen festgehalten:

- `test_die_strasse_mit_b_brennt_nicht` pinnt, dass die Schreibachse die Druckform
  ungedeckt lässt.
- Die Detektor-Achse der Korpus-Suite (`benchmarks/app_capture_leak_suite.py`) meldet
  S28 als `[OFFEN]` — bekannte Detektor-Lücke außerhalb des Exit-Codes — und nennt beide
  Straßen unter den Items, die der Detektor nie beansprucht.
- Dieses Wellenblatt nennt sie hier.

Gemessen auf den vier Szenen, die `tests/test_studio_export_echt.py` am echten Binary fährt:
S21, S26, S27 und S28 melden in der Studio-Export-Gate `PASS`. Die Korpus-Suite meldet für
S28 `[OFFEN]` (bekannte Detektor-Lücke außerhalb des Exit-Codes) und für S27
`[UNVOLLSTAENDIG]` (drei unlesbare Items).

**Ein verworfener Weg.** Naheliegend wäre, den erkannten Export über alle Items prüfen zu
lassen, statt nur über die, die keine Lesung ortet. Gemessen: das kippt S26 und S27 auf
`UNVOLLSTAENDIG` — beide sind bewusst als `PASS` gepinnt, weil die Erinnerungslücke eines
Detektors ausdrücklich nicht der Anspruch dieser Gate ist (dieselbe Eigenschaft tragen die
drei Items, die die Schreibachse in S26 und S27 ungedeckt lässt). Die Änderung wurde
zurückgenommen; die Regel bleibt, die Lücke bleibt gemeldet.

---

## 5. Geänderte und neue Dateien

### Neu

```
src/native/redaction_ops_box.cpp / .h
src/native/redaction_ops_history.cpp / .h
src/native/redaction_ops_pixel_ops.cpp / .h
src/native/redaction_ops_smartfill.cpp / .h
src/native/redaction_ops_style.cpp / .h
src/native/redaction_ops_types.h
src/native/redaction_ops_utils.cpp / .h
src/native/redaction_ops_verify.cpp / .h
benchmarks/ip_proof_korpus.py
benchmarks/ip_proof_scene.py
tests/test_gate_grossschrift.py
tests/test_ip_piece_joining.py
tests/test_ip_proof_scene.py
tests/test_verify_burned_box_ownership.py
```

### Geändert

```
src/native/redaction_ops.h              # ein Include statt Fassade
src/native/ip_detect.cpp / .h           # IpPiece, IpPiecesKind, IpPieceStartsLiteral, TailKind
src/native/ip_detect_selftest.cpp       # Selbsttest der Stück-Regeln
src/native/privateshot_inference.cpp    # Zweitlesung, Vereinigung, IpPicture
src/pipeline/ip_literals.py             # Zwilling der Stück-Regeln
build_native.py                         # neue Objekt-Stems
scripts/release_tags.py                 # Marker-Pfade folgen dem Split
benchmarks/bench_eval.cpp               # Modus owncheck, owned im Exportbericht
benchmarks/studio_export_leak_gate.py   # erkannt_ungedeckt, Statusregel
benchmarks/studio_export_lese_probe.py  # Anker hinter dem Label
benchmarks/app_capture_gatentechnik.py  # scharfes_s_als_b
benchmarks/app_capture_unabhaengig.py   # Druckform im unabhängigen Rest
benchmarks/app_capture_schreib_achse.py # Anker-Ortung
benchmarks/app_capture_ink_gate.py      # Anker-Regionen
benchmarks/studio_export_lese_probe.py  # traegt_anker
benchmarks/binary_freshness.py          # Modulliste des Treibers
tests/test_bench_jobs.py
tests/test_blur_scale.py
tests/test_ink_growth.py
tests/test_release_readiness.py
tests/test_studio_export_leak_gate.py
tests/test_studio_export_echt.py
```

### Entfernt

```
src/native/redaction_ops.cpp            # Fassade ohne Inhalt
src/native/redaction_box.cpp / .h       # umbenannt
src/native/redaction_history.cpp / .h   # umbenannt
src/native/redaction_pixel_ops.cpp / .h # umbenannt
src/native/redaction_smartfill.cpp / .h # umbenannt
src/native/redaction_style.cpp / .h     # umbenannt
src/native/redaction_types.h            # umbenannt
src/native/redaction_utils.cpp / .h     # umbenannt
src/native/redaction_verify.cpp / .h    # umbenannt
```

`src/pipeline/span_rules.py` ist gegenüber `main` unverändert.

---

## 6. Gates

| Gate | Ergebnis |
|------|----------|
| `python -u build_native.py` | Kompilierung 0 Warnungen, Link ok, IAT 0 Netz-DLLs; **SignTool bricht ab** — auf diesem Knoten liegt kein Zertifikat mit dem konfigurierten SHA-1 (`SignTool Error: No certificates were found that met all the given criteria`). Nicht umgangen; `PrivateShot.exe` und ihre Selbsttests wurden direkt geprüft. |
| `python -u benchmarks/build_bench.py` | ok |
| `PrivateShot.exe --test-v2-workflow` | PASS |
| `PrivateShot.exe --test-blur-scale` | PASS |
| `PrivateShot.exe --test-v3-annotations`, `--test-export-policy`, `--test-ink-growth`, `--test-image-file-io` | PASS |
| `python -u benchmarks/ip_proof_scene.py` | PASS (Werkdefault und Köder sauber), 18/18 bei 1×, 17/18 bei 2× |
| `pytest` (volle Suite, auf dem committeten Stand) | **1491 passed, 11 skipped, 0 failed** (471 s) |
| `ruff check .` | All checks passed |
| `mypy` | Success: no issues found in 41 source files |
| `scripts/check_public_hygiene.py` | 0 findings |
| `scripts/commit_email_audit.py` | Exit 0 |

---

## 7. 3D-Reflexion

### Experten-Linse

Der Split folgt dem Muster des Projekts (`segment_reread.cpp`, `card_glue.cpp`,
`label_glue.cpp`): eine Datei, eine Verantwortung, ein Include. Sieben Module statt zwei
oder drei, weil die Verantwortungen im Bestand bereits getrennt waren — nicht, um
künstlich zu zerlegen. Die IP-Schicht liest Stücke statt Tokens und nutzt die vorhandene
Zweitlesung (`segment_reread.cpp`) wieder, statt eine eigene zu bauen.

### Blind-Spot-Scan

| Kategorie | Befund |
|-----------|--------|
| Fehlerpfade | Die Zweitlesung bricht ab, wo der Ausschnitt nicht gebaut werden kann; ein vollständiger Abdruck hinter den Policy-Ausschlüssen beendet die Leiter. |
| Tests | Stück-Regeln einzeln, Engine gegen Zwilling, Beweisszene am echten Treiber, Pixelbesitz am echten Export. |
| Security | 0 Netz-DLLs; der Bildspeicher wird nach der Klassifikation gelöscht. |
| Performance | 64 Zweitlesungen pro Bild als Obergrenze; die Szene läuft in ~2 s pro Aufruf. |
| State | Die Auffrischung ohne Bild replayt die Verdikte — gemessen: gleiche Boxen. |
| Concurrency | Eigener Mutex für den Bildspeicher; die Klassifikation liest unter ihm. |
| Betrieb | Build- und Release-Marker folgen den neuen Pfaden; ein vergessener Pfad fällt als Test auf. |

### 3D-Blick

- **Nah:** jede Datei unter 350 LOC, keine Fassade ohne Inhalt, kein Debug-Code im Baum.
- **Mittel:** `redaction_ops.h` ist die einzige Abhängigkeit der Engine; die Module hängen
  voneinander nur über ihre Header ab. Der IP-Layer steht vor den Nummern-Scannern und
  reserviert seine Tokens.
- **Fern:** Der Split macht die Verifikation unabhängig von den Pixel-Ops; die
  Beweisszene ist jetzt eine feste Szene im Repo statt eines Wegwerf-Skripts, ihre
  Zahlen sind wiederholbar.

### Advocatus Diaboli

| Scheiterungsart | Gegenmaßnahme |
|-----------------|---------------|
| Der Split ändert unbemerkt das Brennen | Selbsttests am echten Binary, IAT-Prüfung, volle Suite. |
| Die Vereinigung erfindet Adressen | Köder (Versionen, Loopback, Liste) in der Szene; 0 Treffer. |
| Die Zweitlesung kostet Zeit | Obergrenze pro Bild, Leiter endet beim ersten Literal. |
| Die Großschrift-Regel überdeckt einen echten Rest | Gemessen: die Produkt-Erkennung brennt die Druckform nicht; die Lücke bleibt in Test, Korpus-Suite und Wellenblatt benannt (§4). |
| Der Zwilling und die Engine driften auseinander | Tests vergleichen beide über dieselben Zeilen. |

---

## 8. Bekannte Grenzen

1. **IP-Layer 2×:** `proxy` (`[::ffff:203.0.113.9]:8080`) wird nicht erreicht — die
   Texterkennung liest den Körper bei keiner Skalierung (§2).
2. **Pipeline-Verdrahtung:** `span_rules.py` ruft die Stück-Regeln nicht auf; die
   Python-Pipeline liest weiterhin Einzel-Tokens (§2).
3. **S28, Produkt-Erkennung:** Die Schreibachse brennt die Druckform des scharfen S nicht;
   im erkannten Export bleiben beide Straßen lesbar. Die Studio-Export-Gate prüft den
   Schreibpfad und meldet die Szene `PASS`, die Detektor-Achse der Korpus-Suite meldet sie
   als offene Detektor-Lücke (§4).
   *Nachtrag 15.12.2026:* Die Straßenregel der nativen Engine liest die Druckform jetzt als
   ihr Wort (`StreetWordAsPrinted`, Zwilling `street_word_as_printed`). Am Binary gemessen
   verbrennt die Fallback-Lesung des Produkts beide Straßen mit ihrer Hausnummer
   (`tests/test_strasse_scharfes_s.py`, CHANGELOG unter `[Unreleased]`). Die Schreibachse
   und die Detektor-Achse gelten unverändert.
4. **SignTool:** Auf diesem Knoten fehlt das Zertifikat; die Binärdatei ist unsigniert
   gebaut und geprüft, aber nicht signiert (§6).
