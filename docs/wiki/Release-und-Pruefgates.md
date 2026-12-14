# Release & Prüfgates (Checkliste & Nachweise)

Vor jedem öffentlichen Release-Tag durchläuft PrivateShot Studio eine rein mechanische Prüfkette — ergänzt um ehrliche Offenlegungspflichten für ältere Tags.

---

## 1. Release-Gate ausführen

```bash
python scripts/release_readiness.py             # vollständiges Gate inkl. nativer Selbsttests
python scripts/release_readiness.py --json      # maschinenlesbare Ausgabe
python scripts/release_readiness.py --skip-slow # ohne langlaufende native Selbsttests
```

Exit-Code `0` = **GO**, `1` = **NO-GO**.

---

## 2. Was `release_readiness.py` und die Einzel-Gates prüfen

| Prüfpunkt | Bedeutung bei Fehler / Inhalt |
|---|---|
| **Working Tree** | Keine uncommitteten Änderungen; Tag nur auf geprüften `main`-Commit |
| **Zero-Leak-Hygiene** | `scripts/check_public_hygiene.py` scannt Arbeitsbaum und vollständige `git log`-Historie auf Secrets, absolute Pfade, private IPs und KI-Spuren |
| **E-Mail-Audit** | `scripts/commit_email_audit.py` prüft alle Commit-Autor/Committer-Adressen (nur die eine SHA-gepinnte Plattform-Ausnahme erlaubt) |
| **Lint & Typen** | `ruff check .` (0 Findings) und `mypy` (0 Errors) |
| **Release-Identität & `CHANGELOG.md`** | PE-Version, `APP_VERSION`, Installer, Diagnose-Pipe, READMEs und `CHANGELOG.md` stimmen überein |
| **Showcase-Frische** | `scripts/check_showcase_freshness.py` prüft die 4 öffentlichen PNGs byteweise gegen `PrivateShot.exe --render-studio-proof` |
| **Release-Kandidat (Blocker)** | Stellt sicher, dass alle bekannten Datenschutz-Fixes (Export-Gate, Ink-Growth, IP-Layer, Wave-20-Blur-Fix) im Ziel-Commit enthalten sind |
| **Veröffentlichte Alt-Tags (Warnung)** | Erzwingt Offenlegung in den Release Notes, falls frühere Tags bekannte Lücken tragen |
| **Native Gates** | Führt alle eingebauten C++-Selbsttests auf der frisch gebauten `PrivateShot.exe` aus (`13/13` PASS im Stage-4 Cross-Audit) |
| **Offline-PE-Check** | Prüft die PE Import Address Table auf `0` Netzwerk-DLLs |

---

## 3. Native ClearType- & Export-Reread-Gates (Windows)

Da Windows-GDI-Text glättungsabhängig gerastert wird, laufen die realen Engine-Gates auf Windows gegen das gebaute `PrivateShot.exe`:

```powershell
# Reale App-Szenen (S17–S20, C6) gegen gebaute Engine
python benchmarks/app_capture_native_benchmark.py

# Wave 19: Studio-Export über echten Brennpfad + zweite unabhängige OCR-Prüfung
$env:PRIVATESHOT_REQUIRE_INDEP_OCR = "1"
python benchmarks/studio_export_leak_gate.py

# Wave 17: Zweite Segment-Lesung auf ONNX-Fallback
$env:PRIVATESHOT_DISABLE_WINDOWS_OCR = "1"
python benchmarks/segment_reread_fallback_gate.py
```

---

## 4. Bekannter Stand veröffentlichter Tags (Disclosure-Pflicht)

- **`v3.0.0`:** Nicht mehr weiterverteilen — der Initial-Release liegt vor dem Export-Doubt-Gate (`F10`/`F11`), dem Ink-Growth-Fix (Komma-/Endzeichen-Reste), der opt-in IP-Schutzebene und dem Wave-20-Blur-Fix.
- **`v3.1.0`:** Enthält Export-Gate, Ink-Growth-Fix und den Showcase-Stand `v3.1`, liegt aber zeitlich **vor** Wave 20 (`97f8fde`: höhenabhängiger Blur-Radius) und dem vollständigen Ausbau der opt-in IP-Schutzebene (`3156b49`).
- **Pflicht bei `v3.2.0`+:** Beim nächsten Tag werden die Showcase-PNGs auf der Release-Maschine per `python scripts/check_showcase_freshness.py --update` frisch mit dem Ziel-Binary erzeugt und beide Vorgänger-Tags (`v3.0.0` und `v3.1.0`) ehrlich in den Release Notes mit ihren jeweiligen Grenzen genannt.

---

## 5. Ablauf für ein Release auf der Release-Maschine

1. `python scripts/fetch_models.py` (SHA-gepinnte Modelle laden)
2. `python build_native.py` & `python benchmarks/build_bench.py`
3. `python -m pytest -v` (volle Suite: `0 failed`)
4. `python scripts/check_showcase_freshness.py` (bzw. `--update` bei UI-Änderungen)
5. `python scripts/release_readiness.py` → Exit `0` (**GO**)
6. Annotierten Tag auf den gemergten `main`-Commit setzen und Release-Assets (`PrivateShot.exe`, `PrivateShot-Setup.exe`, `PrivateShot-Portable-win64.zip`, `SHA256SUMS.txt`) veröffentlichen; danach `CHANGELOG.md` aktualisieren.
