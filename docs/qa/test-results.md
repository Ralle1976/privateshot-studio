# QA-Nachweis: Test-Ausführung (zero-leak-oss-hygiene)

## Auftrag
FLEET-AUFTRAG job-my1h6vdx-3f3ce0 — Modul-Rundgang

## Befehl
`python3 -m pytest tests/test_leak_check.py tests/test_leak_gate_exit_code.py tests/test_security_hardening.py tests/test_hardening_infra.py tests/test_public_hygiene.py tests/test_version_consistency.py tests/test_gate_exit_codes.py -q`

## Umgebung
Linux-Node (kein MSVC-Toolchain, keine `build/PrivateShot.exe`), Python 3.12

## Ergebnis
`100 passed, 5 skipped in 3.93s`

## Skips
5 skipped — Module, die native Windows-Binaries (`build/bench_eval.exe`, `build/PrivateShot.exe`, Setup-Exe) voraussetzen. Auf diesem Node fehlen die Binaries (umweltbedingt), kein Produktbug. Die zugehörigen `conftest.py`-Freshness-Guards fail loud, wenn eine binäre Datei stale wäre.

## Bestätigte Befunde (bereits als GitHub-Issues offen, keine Duplikate)
- #21 `qa-key:cli:version-label-lag`: Fenstertitel/About/About-Dialog und README-Captions sagen "v3.0", Release ist 3.1.0.
- #17 `qa-key:cli:switch-fallthrough-gui`: Unbekannte Switches starten still die GUI; kein `--help`/`--version`.

## Neuer Befund (Stufe 4, Issue-Formular ausstehend)
- Wiki-Sync: relative `.md`- und `blob/main/*`-Back-Links in `docs/wiki/` verstoßen gegen die Dual-Layer-Wiki-Sync-Regel. GitHub-Issue-Formular erstellt, wartet auf User-Submit.
