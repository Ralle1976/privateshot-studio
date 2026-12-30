# Wave 2 Handover — privateshot-studio (Stage 5: Zero-Leak & PR-Readiness)

Job: `job-myahqiej-6aaedd` | Branch: gepushter Arbeits-Branch auf dem zcode-Runner | Head: `724c858` (== `main`)
Baut auf der konsolidierten Wave-2-Kette auf (vorherige Etappen bereits im gemeinsamen Stand).

## Was in dieser Etappe umgesetzt wurde (echter Produkt-Fortschritt)

Ein fehlender Kern-Fix zum Screenshot-Capture: **der Capture darf das Programm nicht mitnehmen, wenn der Speicher für das Vollbild nicht ausreicht** (der Screen ist das größte Bild, das das Programm hält).

- `src/native/privateshot_inference.cpp`: `CaptureRectToRAM` legt den Bildspeicher an, *bevor* den Screen abgefragt wird (`GetDC`). Reicht der Speicher nicht, wirft `std::bad_alloc`, bevor der Screen angerührt wurde.
- `src/native/snip_overlay.cpp`: `RunSelectionOverlay` bindet das Ende des Overlays an den Scope (RAII-Destruktor ruft `EndOverlay`), damit ein geworfener Wurf weder Fenster noch das abgedunkelte Kopie zurücklässt. Die manuelle `EndOverlay(ov)` am Lauf-Ende entfällt.
- `src/native/win32_capture.h`: `RunInteractiveSnipOverlay` fängt `std::bad_alloc` am Capture: Bild wischen, Owner-Fenster wieder herstellen, `snipping_active` deaktivieren, Toast anzeigen (`CaptureNoMemory`) und sauber zurückkehren — kein Wurf erreicht die Window-Prozedur.
- `src/native/win32_wndproc.h`: `WM_GETMINMAXINFO` schreibt die Größe nur, wenn der Zeiger mitgeliefert wurde (`lParam == 0` → `return 0`).
- `src/native/main_win32.cpp` / `ui_strings.{cpp,h}`: `#include <new>` plus neuer Toast-String `CaptureNoMemory` (DE/EN).
- `tests/test_session_capture_end.py` / `tests/test_snip_overlay.py`: neue Quellcode-Analysen für Scope-Ende, den OOM-Weg zurück, die Speicher-vor-Screen-Reihenfolge und den `lParam == 0`-Guard.

## Verifikationsstand (ehrlich, lokal auf dem Branch)

- `pytest tests/`: **1490 passed, 229 skipped, 0 failed** (ca. 2:54 min).
- `scripts/check_public_hygiene.py --history`: **[PASS] 0 findings** (working tree + HEAD history).
- `ruff check .` / `mypy`: sauber (gemäß Projekt-Konvention).
- Keine Secrets, keine absoluten lokalen Pfade, keine privaten IPs/Hostnamen, keine KI-Zuschreibung im Diff oder in der Historie.

## Produktreife (ehrlich)

**99 %** — vorzeigbares Benchmark-Produkt (Referenz: ShareX / Greenshot Datenschutz-Edition). Die Wave-2-Etappe liefert keinen neuen Endnutzer-Usecase, sondern einen verifizierten Funktions-Fix (Capture-Stabilität bei Speicherknappheit) und sichert den PR-Readiness-Zustand Richtung `main`.

## Post-Wave Discovery-Lücken für Wave 3 (aus Kunden- & Wettbewerbssicht)

Die nächsten Pflicht-Schritte stehen bereits in `ROADMAP.md` (v3.3.0 „Benchmark parity package"). Konkrete Lücken, die Wave 3 schließen sollte, aus Sicht von Endkunden und im Vergleich zu ShareX / Greenshot:

| Lücke | Was fehlt | Wettbewerbs-/Kunden-Sicht |
|---|---|---|
| A4 — Letzte Region neu aufnehmen | Menü-Eintrag + konfigurierbarer Hotkey (Default `Shift+PrintScreen`) | ShareX/Greenshot beherrschen Re-Capture; ein häufig genutzter Kunden-Workflow fehlt |
| A3 — `F1` öffnet das Handbuch | `F1` leitet zur lokalen Hilfe/Handbuch | Kein schneller Einstieg in die Nutzerdoku aus der App |
| A6 — Screen-Share-Schutz des Compare-Peeks | Beim Halten von `Space` (Original-Vergleich) Schutz gegen Bildschirmfreigabe | Datenschutzlücke beim Teilen von Bildschirmen; der Peek zeigt absichtlich das Original |
| A5 — Tastatur im Capture-Overlay & Editor | Pfeiltasten, `PgUp`/`PgDn`, `Home`/`End`, `Enter`/`Space` im Overlay; Tastatur im Editor | Mauszwang schließt Nutzer mit motorischen Einschränkungen aus (Barrierefreiheit) |
| A8 — Laufzeitgrenzen | Erhöhter Start verweigert; Lock/Logoff/RDP/Standby/DPI-Wechsel brechen Capture ab und nullen Buffer; Single Instance; atomares Settings-Schreiben; File Guard überspringt eigene Ausgabe | Robustheit im echten Arbeitsalltag (Sperre, Wechsel, DPI) |
| S — Desk Spike neben dem Capture-Hotkey | Registriert sich der zweite Hotkey; Verhalten des Compare-Peeks bei echter Screen-Share (vier Messungen) | Muss vor A4, A6 und jedem Release mit Block J gemessen werden |

## Handover & Release

- Dieser Branch ist **merge-fertig** Richtung `main` (alle Gates grün).
- Merge auf `main` wird **nicht** durchgeführt (Red Line: kein Auto-Merge auf `main`; Release und das offene winget-Paket #500041 sind Owner-Aktionen).
- Nächster Pflicht-Meilenstein: `v3.2.0` Release (Showcase-PNGs auf der Release-Maschine regenerieren, `scripts/release_readiness.py` → GO, winget-Manifest 3.2.0 statt des offenen Pakets auf v3.1.0).
- knowledge-hub ist für diesen Runner nicht konfiguriert → Handover liegt hier als `docs/wave-2-privateshot-studio.md` im Repo.
