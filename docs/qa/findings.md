# QA-Befunde (zero-leak-oss-hygiene, Modul-Rundgang)

## Auftrag
FLEET-AUFTRAG job-my1h6vdx-3f3ce0

## Offen (bereits als GitHub-Issues mit Label `qa-audit` dokumentiert)
| # | Titel | Kurz-Status |
|---|-------|-------------|
| 21 | [qa-key:cli:version-label-lag] Version-Label-Lag (v3.0 vs 3.1.0) | Offen |
| 17 | [qa-key:cli:switch-fallthrough-gui] Unbekannte Switches starten still GUI | Offen |
| 20 | [qa-key:cli:file-guard-max-path] --test-file-guard exit 9 bei langem %TEMP% | Offen |
| 22 | [qa-key:cli:toolbar-overlap-min-size] Toolbar-Overlap < 1280 px | Offen |
| 23 | [qa-key:cli:guard-tab-emoji-tofu] Emoji als leere Boxen (GDI+) | Offen |
| 24 | [qa-key:cli:observations-bundle] Core-Command-Observations | Offen |
| 42 | [qa-key:bench:zero-byte-obj-stale-breaks-tests] Zero-byte-Buildprodukte | Offen |

## Neu identifiziert (dieser Audit-Lauf)
- Wiki-Sync: relative `.md`- und `blob/main/*`-Back-Links in `docs/wiki/` — GitHub-Issue-Formular erstellt, wartet auf User-Submit (Label `qa-audit`, Titel geplant: `[qa-key:wiki:relative-backlinks-break-sync] …`).

## Keine neuen Produkt-Bugs
Hygiene-Gate: 0 Findings. Tests: 100 passed / 5 skipped (umweltbedingt). Pfad-/IP-/KI-Artifact-Scan: sauber.
