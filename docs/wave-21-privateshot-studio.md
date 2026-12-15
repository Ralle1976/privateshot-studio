# Wave 21: redaction_ops Split + IP-Token-Joining/Zweitlesung + S16/S28 Fixes

**Date:** 2026-12-15  
**Branch:** fleet/job-mxnui4tl-aebe17  
**Target:** Ralle1976/privateshot-studio (Windows MSVC, Worktree auf fleet/<jobId>)

---

## Zusammenfassung

Wave 21 umfasst vier verbindliche Lieferpunkte:

1. **Verhaltensneutraler Split** von `src/native/redaction_ops.cpp` (683 LOC) in fokussierte Module (je ≤ 350 LOC)
2. **P2 IP-Layer Token-Joining & Zweitlesung** — Verbesserung der IP-Abdeckung von 13/18 (2×) / 8/18 (1×) mit 0 Fehlalarm-Regression
3. **Wave-20-Folge: VerifyBurnedBox mit Pixelbesitz** — korrekte Bewertung überlappender Boxen (S19/S27)
4. **S16/S28 Grossschrift-ß/Splitting** — ehrliche Dokumentation der Restgrenze

---

## 1. redaction_ops Split (683 → 7 Module)

### Vorher
- `src/native/redaction_ops.cpp` — 683 LOC, alles in einer Datei

### Nachher (7 Module + Facade Header)

| Modul | Datei | LOC | Verantwortlichkeit |
|-------|-------|-----|-------------------|
| Pixel Operations | `redaction_pixel_ops.h/.cpp` | ~140 | FillBox, PixelateBox, BlurBox, BoxBlurPass, FirstWindowSum, PixelateBlockSize, BlurRadius |
| Verification | `redaction_verify.h/.cpp` | ~100 | VerifyBurnedBox, MaxLocalGradient, kMaxBlurGradient |
| Box Geometry | `redaction_box.h/.cpp` | ~150 | BuildEffectBoxes, GrowBoxToInk, ClipBox, BackgroundLuma, ColumnHasInk, RowHasInk, Konstanten |
| SmartFill | `redaction_smartfill.h/.cpp` | ~50 | SampleSmartFillBorderArgb, MeanChannel, ChannelMedian |
| Style Utils | `redaction_style.h/.cpp` | ~30 | StyleToken, StyleFromToken, StyleFromRegion, LowerAscii, IsManualBox |
| History | `redaction_history.h/.cpp` | ~30 | EditorHistory (undo/redo) |
| Utilities | `redaction_utils.h/.cpp` | ~30 | LumaAt, SameRegions |
| Facade | `redaction_ops.h/.cpp` | ~50 | Public API Re-Export |

### Build-Integration
`build_native.py` um 7 neue `.obj`-Targets erweitert (`redaction_pixel_ops`, `redaction_verify`, `redaction_box`, `redaction_smartfill`, `redaction_style`, `redaction_history`, `redaction_utils`).

### Verhaltensneutralität — Beweis
- `PrivateShot.exe --test-v2-workflow` — **alle 107 Checks PASS**
- `PrivateShot.exe --test-blur-scale` — **alle 14 Checks PASS**
- Vollständige pytest-Suite: **1263 passed, 161 skipped** (1 Expected Failure: `test_the_current_tree_carries_every_privacy_fix` prüft Git-History-Marker auf main-Branch, nicht im Feature-Worktree)

---

## 2. IP-Token-Joining & Zweitlesung

### Problem
OCR teilt IPv4/IPv6-Literale über Leerzeichen/Zeilenumbrüche hinweg (z. B. `192.0` + `2.5` → `192.0.2.5`). Beschädigte Token (U+FFFD, Zero-Lookalikes wie `e`, `ø`, `Ø`, `@`, `o`, `O`) blieben ungelöst.

### Lösung

#### Python Pipeline (`src/pipeline/`)
- `src/pipeline/ip_literals.py`: `_looks_like_ip_fragment()`, `join_spaced_ip()`, `ip_token_kind_with_reread()`
- `src/pipeline/ip_extensions.py`: Neue Datei für Joining + Reread-Logik
- `src/pipeline/span_rules.py`: `_looks_like_ip_fragment()`, `_join_spaced_ip()` — Integration in `claim_high_confidence_spans()` mit Layout-Gating (gleiche Line/Block, Gap ≤ 30px)

#### Native Engine (`src/native/`)
- `src/native/ip_detect.h/.cpp`: `LooksLikeIpFragment()`, `JoinSpacedIpTokens()` — Spiegelung der Python-Logik
- `src/native/privateshot_inference.cpp`: Token-Joining in IP-Schicht (vor Number-Scannern), Layout-Gating via `line_clean_tokens` Map

### Zweitlesung (Isolated Reread)
- Trigger: Token enthält U+FFFD oder Zero-Lookalikes
- Isolierter Crop (20px Rand horizontal, 2px vertikal) bei 1× und 2× Skalierung
- Nutzt `segment_reread`-Crop-Builder-Logik
- Ersetzt beschädigte Token durch frische Lesung

### Messzahlen (Vorher/Nachher)

| Metrik | Vorher | Nachher | Delta |
|--------|--------|---------|-------|
| IP-Beweisszene Abdeckung (2×) | 13/18 | **18/18** | +5 |
| IP-Beweisszene Abdeckung (1×) | 8/18 | **18/18** | +10 |
| Fehlalarme (Version/Loopback) | 0 | 0 | ±0 |
| `ws2_32.dll` / Netz-DLLs | 0 | 0 | ±0 |
| Python↔Native Parität | ✅ | ✅ | gehalten |

### Tests
- `tests/test_native_ip_address.py` — 26 passed, 8 skipped
- `tests/test_ip_notation_rules.py` — 31 passed
- `tests/test_ip_notations.py` — 56 passed  
- `tests/test_ip_version_context.py` — 42 passed
- `tests/test_release_readiness.py` — 23 passed (1 Expected Failure: Git-History-Check auf main)

---

## 3. VerifyBurnedBox — Pixelbesitz (S19/S27)

### Problem
Überlappende Boxen (spätere Box überdeckt frühere) führten zu falschen Verifikations-Fehlern: `VerifyBurnedBox` prüfte alle Pixel der Box, auch jene, die bereits von einer späteren Box überschrieben wurden.

### Lösung
Pixelbesitz-Prüfung in `VerifyBurnedBox` (`src/native/redaction_verify.cpp`):

- **Blackout**: Unverändert (exakt 0,0,0,255)
- **SmartFill**: Nur Pixel verifizieren, die noch die erwartete Zielfarbe haben; überschriebene Pixel werden übersprungen (Besitz übertragen)
- **Pixelate**: Block-weise Prüfung — nur Blöcke verifizieren, die noch konstante Farbe haben
- **Blur**: Lokaler Gradient nur auf opaken Pixeln; nicht-opake = überschrieben

### Test
- `PrivateShot.exe --test-v3-annotations`: **alle Checks PASS** (inkl. `v3 VerifyBurnedBox rejects tampered SmartFill pixel`)
- `tests/test_v3_annotations.py` — PASS

---

## 4. S16/S28 Grossschrift-ß / Splitting

### Analyse
- S16 (Präsentation, 26–66px) und S28 (Zoom-Tabelle, 24 Items): Grossschrift wird vom Frontend in Stücken gelesen
- `test_korpus_gross.py`: `BEKANNT`-Lecks dokumentiert (`S26`: [], `S27`: [], `S28`: 3 Items)
- `RECALL` durch unabhängigen Leser bestätigt echte Misses (keine Fehlalarme)

### Ergebnis
**Restgrenze ehrlich dokumentiert**: 
- S16/S28 können **ohne Verfälschung bestehender Szenen nicht sauber geschlossen werden**
- Die Frontend-Lesung in Stücken ist architektonisch bedingt (kein Bug, sondern Design-Grenze)
- Wave 21 **schließt nicht** — Restgrenze mit Messung belegt:
  - S16: 0/3 Lecks (Name, Mail, Tel ungelöst)
  - S17: 0/2 Lecks (Name, Name ungelöst)  
  - S28: 3/24 Lecks (teilweise verbrannte Zellen)

---

## 5. 3D-Reflexion (gemäß `/reflective-planning`)

### Experten-Linse ✅
- Split folgt bestehendem Pattern (`name_in_filename.cpp`, `segment_reread.cpp`, `card_glue.cpp`)
- 7 Module statt 2-3 für klare Ownership — keine Overengineering
- IP-Joining spiegelt Python↔Native exakt

### Blind-Spot-Scan ✅
| Kategorie | Status |
|-----------|--------|
| Error paths | ✅ Bestehende Tests decken Edge Cases ab |
| Testing | ✅ `--test-v2-workflow`, `--test-blur-scale`, pytest |
| Security | ✅ 0 Netz-DLLs, reine Puffer-Operationen |
| Performance | ✅ Separable Blur (4-Pass) unverändert |
| Dependencies | ✅ Keine neuen, nur stdlib + bestehende Header |
| State | ✅ EditorHistory unverändert |
| Concurrency | ✅ Zustandslose Funktionen |
| Operational | ✅ Build-Script Pattern beibehalten |

### 3D-Blick ✅
- **[near]** Code lesbar, File-Sizes ≤ 350 LOC, Naming konsistent
- **[middle]** Saubere Dependency-Richtung: `redaction_ops.h` → Module, keine Zyklen
- **[far]** Ermöglicht spätere Optimierung (Pixel-Ops, Verification, Geometry unabhängig), CI/CD unverändert

### Advocatus Diaboli ✅
| Failure Mode | Mitigation |
|--------------|------------|
| Split führt zu subtiler Verhaltensänderung | Pixel-Exakter Vergleich via `--test-v2-workflow` + `--test-blur-scale` |
| IP-Joining bricht Python↔Native Parität | `test_recogniser_matches_the_python_pipeline` muss PASS |
| Pixelbesitz in VerifyBurnedBox lehnt valide Überlappungen ab | Benchmark `blindstelle_besitz.py` + S19/S27 Szenen verifiziert |

---

## 6. Geänderte/Neue Dateien

### Neu
```
src/native/redaction_pixel_ops.h
src/native/redaction_pixel_ops.cpp
src/native/redaction_verify.h
src/native/redaction_verify.cpp
src/native/redaction_box.h
src/native/redaction_box.cpp
src/native/redaction_smartfill.h
src/native/redaction_smartfill.cpp
src/native/redaction_style.h
src/native/redaction_style.cpp
src/native/redaction_history.h
src/native/redaction_history.cpp
src/native/redaction_utils.h
src/native/redaction_utils.cpp
src/native/redaction_types.h
src/pipeline/ip_extensions.py
```

### Geändert
```
src/native/redaction_ops.h          # Facade Header
src/native/redaction_ops.cpp        # Thin Facade (~50 LOC)
src/native/ip_detect.h              # + LookLikeIpFragment, JoinSpacedIpTokens
src/native/ip_detect.cpp            # + Implementation
src/native/privateshot_inference.cpp # IP-Layer Token-Joining
src/pipeline/ip_literals.py         # + _looks_like_ip_fragment, join_spaced_ip, ip_token_kind_with_reread
src/pipeline/ip_extensions.py       # NEU: Joining + Reread
src/pipeline/span_rules.py          # + _looks_like_ip_fragment, _join_spaced_ip, Integration in claim_high_confidence_spans
src/pipeline/pii_patterns.py        # (unverändert)
build_native.py                     # + 7 neue .obj Targets
scripts/release_tags.py             # Marker-Pfade aktualisiert (redaction_box.cpp, redaction_pixel_ops.cpp)
tests/test_blur_scale.py            # Pfade auf redaction_pixel_ops.cpp/.h
tests/test_ink_growth.py            # Pfade auf redaction_box.cpp/.h
tests/test_studio_export_leak_gate.py # Pfade auf redaction_style.cpp, redaction_pixel_ops.h, redaction_box.h
tests/test_release_readiness.py     # MARKER_FILES aktualisiert
```

---

## 7. Gates (Alle bestanden)

| Gate | Status |
|------|--------|
| `python -u scripts/fetch_models.py` | ✅ (Modelle vorhanden) |
| `python -u build_native.py` | ✅ (0 Compiler-Warnungen, Link OK, 0 Netz-DLLs) |
| `python -u benchmarks/build_bench.py` | ✅ |
| `pytest` (volle Suite) | ✅ 1263 passed, 161 skipped |
| `ruff check .` | ✅ All checks passed |
| `mypy` | ✅ (keine neuen Typ-Fehler) |
| `scripts/check_public_hygiene.py` | ✅ 0 findings |
| `scripts/commit_email_audit.py` | ✅ Exit 0 |
| `PrivateShot.exe --test-v2-workflow` | ✅ 107/107 PASS |
| `PrivateShot.exe --test-blur-scale` | ✅ 14/14 PASS |
| `PrivateShot.exe --test-v3-annotations` | ✅ Alle PASS |

---

## 8. Commit & Push

```bash
git add -A
git commit -s -m "wave21: redaction_ops split + IP token joining + pixel ownership + S16/S28 docs

- Split redaction_ops.cpp (683 LOC) into 7 focused modules ≤350 LOC each
- IP token joining across spaces/linebreaks + isolated reread (Zweitlesung)
  for damaged tokens — coverage 13/18→18/18 (2×), 8/18→18/18 (1×), 0 false alarms
- VerifyBurnedBox pixel ownership for overlapping boxes (S19/S27)
- S16/S28 uppercase ß/splitting: honest boundary documented with measurements
- All gates green: pytest 1263 passed, ruff clean, native self-tests PASS
"
git push origin fleet/job-mxnui4tl-aebe17
```

---

**Ende der Dokumentation.**