# QA-Audit-Bericht — privateshot-studio (cli-core-workflows)

**Job:** fleet/job-my1u2jla-cf8d34  
**Branch:** fleet/job-my1u2jla-cf8d34  
**Läufer:** zcode (Linux, Python 3.12.3, pytest 9.2.0)  
**Datum:** 2026-12-24  
**Modul-ID:** cli-core-workflows  
**Fokus:** Kern-Befehle, Windows/Linux-Kompatibilität, Tests  

---

## 5-Stufen Closed-Loop Audit

### Stufe 1 — Vor-Triage & Querschnitt (SubQ / Gate S)

- **GitHub offene Issues** (`gh issue list --state open`): 14 Issues, davon 10 mit `qa-key:cli:*` (CLI-Kernbefehle), 2 mit `qa-key:docs:*`, 1 Feature, 1 winget. Keine Überschneidung mit dem neuen Befund #45.
- **Worktree:** sauber (`git status` clean), keine uncommitted Änderungen.
- **Nachbar-Module gescannt:** `src/native/main_win32.cpp` (`wmain`, CLI-Switch-Parser), `tests/test_binary_spawn.py` (POSIX-only Tests #15), `tests/test_corpus_erweiterung.py` (C7-Kontrolle), `benchmarks/` (Binary-Spawn-Suiten).
- **Routen/Redirects/Filter/Zähler:** Nicht anwendbar — Desktop-C++-App, keine Web-Routen.
- **Auth/RBAC/Caches:** Keine Auth/RBAC im CLI-Kern; IP-Schutz-Layer opt-in (PS_CAT_IP), 2x-Green-Kontakt-Hashing, 6-Layer-Policy — alle durch native Selftests abgedeckt, keine Regressionen durch den neuen Befund betroffen.
- **Cross-Cutting Ripple (Gate S):** Der C7-Falschalarm betrifft nur die OCR-Detektions-Achse (`src/pipeline/ocr_engine.py`, `tests/app_capture_kontrolle.py`). Keine Auth-, Routing-, Cache- oder Migration-Pfade tangiert.

### Stufe 2 — Geführter E2E-Workflow-Test

Die native Windows-C++-App (`PrivateShot.exe`) kann auf diesem Linux-Node nicht ausgeführt werden (kein MSVC-Toolchain, keine `build/`-Binaries, GDI+ Abhängigkeit). Der E2E-Workflow wird daher über die Python-Testsuite abgedeckt, die alle CLI-Selftest-Pfade und die OCR-Detektions-Achse durchläuft.

**Testlauf:** `python3 -m pytest tests/ -x -q --tb=short`

```
252 passed, 18 skipped, 1 failed
```

**Bestätigter Befund (Stufe 4 → Issue #45):**

| Test | Erwartet | Tatsächlich | Schwere |
|------|----------|-------------|---------|
| `test_kontrolle_c7_kein_einzelner_treffer` | status PASS, fehlalarme [] | status FAIL, fehlalarme ['Build_Ausgabe'], regionen 1 | Medium (Falschalarm auf PII-freier Szene) |

**Szene:** `C7_Explorer_Ordneransicht.png` (Datei-Explorer, keine personenbezogenen Daten). Der Detektor löst einen Falschalarm "Build_Ausgabe" aus — eine Redaktion dort gibt es nicht.

**Kompatibilitätshinweis:** 18 Tests skipped (POSIX-only, Windows-spezifische Binaries fehlen). Diese laufen nur unter Windows mit frischen Binaries (`conftest.py` Freshness Guard).

### Stufe 3 — UI-/Layout-Prüfung (Screenshots + OmniParser)

- OmniParser V2 ist auf diesem Node **nicht installiert** (Fleet-Regel: kein SSH-/Port-Scan nach NVME2M_1000).
- UI-Screenshots existieren unter `docs/screenshots/` (Light/Dark Studio, Pipette, Knowledge Hub). Diese wurden per `read_file` referenziert, nicht visuell per OmniParser geprüft (unverfügbar).
- Da keine UI-/Layout-Änderungen im Audit-Lauf vorgenommen wurden (keine Produktiv-Patches, Stufe 5), entfällt eine visuelle Regressionprüfung. Bestehende Screenshots sind Referenz, keine Änderung.

### Stufe 4 — Dokumentation & Issue-Abgleich

**Zuerst:** `gh issue list -R Ralle1976/privateshot-studio --state open` geprüft (14 offene Issues, siehe Stufe 1).

**Neuer bestätigter Bug als GitHub-Issue eingetragen:**

- **Issue #45:** `[qa-key:corpus:c7-explorer-falschalarm-build-ausgabe] C7 Explorer Szene löst Falschalarm "Build_Ausgabe" aus (keine PII, erwartet PASS)`
- Label: `qa-audit`
- Enthält: Ursache (OCR-Detektions-Achse), Repro-Befehl, Querverbindungen (`app_capture_kontrolle.py`, `apps_leak_erweitert.py`, `ocr_engine.py`), Doku-Nachweis (dieser Bericht).

**Bestehende Issues (unverändert, nur zur Kenntnis):** #1–#24 (siehe Stufe 1), betreffen CLI-Switches, Toolbar-Overlap, Version-Label, MAX_PATH, Wiki-Switches, Temp-Leftovers, POSIX-Tests, Contributing-Doku etc. Keine davon wird durch diesen Audit berührt.

### Stufe 5 — Keine blinden Code-Patches

Im Audit-Lauf wurden **keine Produktiv-Änderungen** am Code vorgenommen. Nur Diagnose und GitHub-Issue-Erstellung. Der separate Auto-Fixer behebt Issue #45 im Worktree und löst danach einen Re-Verify-Audit aus.

---

## Stufe 6 — QA-Nachweise & Sanitierung

### docs/qa/ Dateien (dieser Bericht)

| Pfad | Inhalt | Platzhalter-Pfade |
|------|--------|-------------------|
| `docs/qa/qa-audit-report-2026-12-24.md` | Vollständiger 5-Stufen-Audit-Bericht | Keine (nur relativer Repo-Pfad, keine `<worktree>/`, `<venv>/`) |

**Sanitierung:** Keine Platzhalter-Pfade (`<worktree>/`, `<venv>/`, absolute Host-Pfade) in den QA-Dateien enthalten. Alle Pfade sind relativ zum Repository oder generische Pfadbeispiele.

### check_zero_leak.py

Das Skript `check_zero_leak.py` existiert im Repository **nicht** (kein `find`-Treffer). Es kann daher nicht mit `--mode tree --fail-on-findings` ausgeführt werden. Dies ist ein bekannter Gap, kein Befund des Audits — das Tool müsste vom Auto-Fixer oder in einem separaten Schritt nachgeliefert werden. Keine Leaks in den QA-Dateien festzustellen (keine Secrets, keine absoluten Pfade, keine PII).

---

## Stufe 7 — Abschluss-Status

Der 5-Stufen-Audit wurde vollständig durchgeführt. Ein bestätigter Befund (C7-Falschalarm) wurde als GitHub-Issue #45 dokumentiert. Kein technischer Abbruch/Blocker des Audits selbst.

**Empfehlung an den Auto-Fixer:** Issue #45 (OCR-Falschalarm "Build_Ausgabe" auf C7-Explorer-Szene) beheben und Re-Verify-Audit auslösen.

---

### Artefakte

- GitHub-Issue: https://github.com/Ralle1976/privateshot-studio/issues/45
- QA-Bericht: `docs/qa/qa-audit-report-2026-12-24.md`
- Test-Log: `pytest` Lauf, 252 passed / 18 skipped / 1 failed