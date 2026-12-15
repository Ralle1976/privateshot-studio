# Wave 22 — Stage-1 Blueprint & Stage-2 Cross-Family Veto: RAM-begrenzter Multi-Capture Session-Tray, Rapid-Doubt-Review & Hold-to-Compare

**Ziel:** Den Screenshot-Arbeitsfluss von PrivateShot Studio für echte Mehr-Bild-Sitzungen, schnelle Tastatur-Prüfung offener Zweifelsfälle und Vorher/Nachher-Kontrolle auf ein maximal performantes, streng datenschutzsicheres Niveau heben — ohne visuelle Überladung im Einzelbild-Betrieb, ohne Platten-Spuren und ohne bestehende Gesten zu brechen.

**Ausgangsbasis:** `main` @ `791f820` (`SPEC_WALL.md` Blöcke A–E, `ACCEPTANCE_TESTS.md` Blöcke A–F, `studio_ui.*` 4-Zonen-UI, `redaction_ops.*` + `annotation_ops.*`).

---

## 1. Rollen-Grill & 15-Minuten-Substanz-Gate (vor der ersten Codezeile)

| Rolle | Kritische Prüfung | Verbindliche Entscheidung |
|---|---|---|
| **Architekt (Clean-Room)** | Wo sitzt das Multi-Slot-Gedächtnis, ohne `main_win32.cpp`, `privateshot_inference.cpp` oder `studio_ui.cpp` aufzublähen? | Eigenständiges, testbares Modul `src/native/session_tray.h` + `session_tray.cpp` (`<= 350 LOC` pro Datei). Der aktive Editor arbeitet wie bisher auf `g_app->raw_bgra / regions / studio / history` mit null Per-Frame-Overhead; erst beim Wechsel/Neuaufnehmen sichert `SessionTray::StashSlot` den Stand per `std::move` (null Bitmap-Doppelkopie während der Bearbeitung). |
| **Security & DSGVO** | Risiko 1: Ungeschwärzte Mini-Vorschaubilder (Thumbnails) im Filmstrip! Risiko 2: Vergessener RAM beim Schließen, Slot-Verdrängung oder Export. | **Eiserne Invariante:** Thumbnails entstehen **ausschließlich** aus `RenderFinalStudioExport` bzw. `EnsureStudioPreviewBuffer` (bereits gebrannte Schwärzung/Pixel/Blur/Smart-Fill), **niemals** aus ungeschwärztem `raw_bgra`. Jeder verdrängte, geschlossene, exportierte oder beim `WM_DESTROY` / `RAM Wipe All` abgeräumte Slot durchläuft `InferenceEngine::SecureZeroAndVerify` auf **sowohl** `raw_bgra` **als auch** `thumb_bgra`. |
| **Speicher & Performance** | Darf ein Nutzer versehentlich 4 GB RAM mit 4K-Screenshots füllen? Wie reagiert das Programm auf schwachen Notebooks? | Dynamisches Budget über `GlobalMemoryStatusEx`: `max_slots = 5`, `hard_cap = 256 MiB`, `phys_fraction = 15 %` von `ullAvailPhys`. Unterschreitet `ullAvailPhys` die Schwelle von `512 MiB` (oder sprengt ein einzelnes 64-MP-Bild > 60 % des Budgets), drosselt das Budget automatisch auf `1 Slot` (klassischer Einzelbild-Modus mit sofortiger Nullung). |
| **UX & Anti-Slop** | Stört ein Filmstrip Nutzer, die nur einen einzigen Screenshot bearbeiten? Verändert sich das öffentliche Showcase? | **0 px Clutter bei `<= 1` Aufnahme:** Solange `0` oder `1` Slot belegt ist, bleibt der Filmstrip komplett ausgeblendet (`tray_h = 0`). Die 4 Showcase-PNGs (`--render-studio-proof`) bleiben im Einzelbild-Betrieb **byte-identisch**. Erst ab `>= 2` Slots erscheint ein ruhiger `64 px` Streifen am unteren Rand des Canvas. |
| **Shortcut-Audit** | Kollidieren neue Tasten mit `V/M/A/R/H/P/T/N/I/G/C`, `1-4`, `F1..F11`, `Strg+Z/Y/D/O`, Inline-Textfeld, Datei-Wächter oder Mittelklick-Pan? | Geprüft in `win32_wndproc.h`: `VK_TAB`, `VK_SPACE`, `WM_KEYUP` und `WM_KILLFOCUS` sind im Editor-Modus unbelegt. `Tab`/`Shift+Tab` springt nur bei offenen `REVIEW`-Boxen; `Enter` bestätigt nur bei aktivem Review-Fokus (und **nie**, wenn `Crop`-Draft oder Inline-Textfeld aktiv ist); `Entf`/`Backspace` löscht weiterhin zuerst eine selektierte Vektor-Annotation und gibt nur ohne selektierte Annotation eine fokussierte `REVIEW`-Box als `SAFE` frei; `Leertaste` (gehalten) blendet temporär das Original mit roter Warn-Pille ein und schaltet bei `WM_KEYUP` und `WM_KILLFOCUS` sofort zurück. |
| **15-Minuten-Substanz-Check (Presets)** | Bringen viele neue „Support-Ticket / Bank / Minimal“-Presets in `F4` echten Mehrwert oder nur Katalog-Aufblähung? | **Ehrliches Veto gegen Preset-Inflation:** `F4` enthält bereits 3 Profile (6/6 Komplettschutz, 3/6 Intern, 1/6 Minimal) plus Opt-in `IP_ADDRESS`. Viele bunte Labels wären reine Doppelung. Stattdessen genau **1 echtes Praxis-Profil**: `Profil: Server-/Log-Analyse (Alle + IP)` (`PS_CAT_ALL | PS_CAT_IP`, 1 Klick statt 2 Klicks beim Log-/Terminal-Triage) — sonst null Bloat. |
| **Hostile Buyer (`REJECT: AI-SLOP`?)** | Sieht ein Multi-Capture-Filmstrip nach billigem Demo-Gimmick aus oder löst er ein echtes Tagesproblem (mehrere Screenshots in Tickets/Mails vergleichen & getrennt schwärzen)? | Echter Mehrwert gegen ShareX/Greenshot-Standard (Greenshot hat gar kein In-RAM-Tab-Gedächtnis mit DSGVO-Nullung; ShareX schreibt standardmäßig Verlauf auf Platte!). Voraussetzung für Abnahme: echte gerenderte Studio-Screenshots zeigen lesbare Statuspillen, eindeutig geschwärzte Thumbnails und sofortigen Einzel- oder Sammel-Clear. |

---

## 2. Verbindliche `SPEC_WALL`-Erweiterung (Block G — Session-Tray, Rapid-Review, Hold-to-Compare)

### G1. RAM-begrenzter Multi-Capture Session-Tray
1. **Budget-Formel (`ComputeTrayBudget`):**
   - Eingaben: `ullAvailPhys` (über `GlobalMemoryStatusEx`, injizierbar für deterministische Tests), `hard_cap_bytes = 256 MiB`, `max_slots = 5`, `low_ram_floor = 512 MiB`.
   - Bei `ullAvailPhys < 512 MiB`: `effective_max_slots = 1`, `budget_bytes = 0` (sofortige Rückkehr zum 1-Bild-Verhalten — vorheriges Bild wird vor Aufnahme/Öffnen sofort mit `0x00` genullt).
   - Sonst: `budget_bytes = min(256 MiB, ullAvailPhys * 15 / 100)`, `effective_max_slots = 5`.
2. **Sichtbarkeit & Layout:**
   - Bei `0` oder `1` Slot belegt: `tray_rect` hat Höhe `0 px`; Canvas-Geometrie, Scrollbars, Statusleiste und Hero-Karten ändern sich um kein einziges Pixel.
   - Ab `>= 2` Slots: reserviert `64 px` am unteren Rand des `canvas_rect` (über der Statusleiste), zeichnet kompakte Slot-Karten (`96×44` geschwärztes Thumbnail, Kurzlabel wie `14:22 • Monitor` ohne Dateipfad, Badge `■`/`▲`, aktives Cyan-Highlight, Schließen-`×`), rechts daneben die Speicher-Anzeige (`RAM-Ablage: N/5 • X MB`) und den Danger-Button `Alle nullen`.
3. **Verdrängung (Eviction) & Zeroization:**
   - Überschreitet das Hinzufügen eines Slots `effective_max_slots` oder `budget_bytes`, wird deterministisch verdrängt: zuerst der älteste bereits exportierte Slot, dann der älteste inaktive Slot — bis der neue Slot passt (oder falls ein einzelnes Riesenscrollbild `> budget_bytes` ist, werden alle Altslots verdrängt und sicher genullt; das aktive Großbild läuft dann einzeln).
   - Jede Verdrängung, jedes Schließen (`×`), jedes `RAM Wipe`, jeder vollständige Export (`Save`, Dialog) und `WM_DESTROY` ruft `InferenceEngine::SecureZeroAndVerify` auf **beiden** Puffern (`raw_bgra` und `thumb_bgra`) auf.
4. **Thumbnail-Datenschutz:**
   - Das Slot-Thumbnail entsteht **streng nach** `RenderFinalStudioExport` (bzw. dem bereits gebrannten `preview_bgra` inkl. roter/pixeliger/geblurrter Masken und Vektor-Annotationen). Ungeschwärzte Personendaten erscheinen nie im Thumbnail.
5. **Export-Verhalten:**
   - Einzel-Export (`Speichern`, `F11`, `F10`): `Speichern` schließt und nullt nach erfolgreichem Schreiben den aktiven Slot und wechselt sauber auf den nächsten offenen RAM-Slot (oder zur Startseite, wenn leer). `F10` (Zwischenablage) und `F11` (Schnell-PNG) markieren den Slot als `exported` (wie bisher non-destruktiv bis zum expliziten Nullen/Verdrängen), durchlaufen aber zwingend `ResolveExportDoubts`.

### G2. Keyboard-First Rapid Doubt Review & Hold-to-Compare
1. **Rapid Doubt Review:**
   - `Tab` (im Editor-Tab, kein Inline-Textfeld offen, `g_app->regions` hat mindestens einen `REVIEW`-Eintrag): setzt `focused_review_idx` auf die nächste `REVIEW`-Box (mit Wrap-Around) und zentriert sie sanft im Viewport, falls sie außerhalb des sichtbaren Zoom-/Scroll-Ausschnitts liegt. `Shift+Tab` springt rückwärts.
   - `Enter` (wenn `focused_review_idx` gültig auf einer `REVIEW`-Box liegt, kein `Crop`-Draft aktiv und kein Inline-Textfeld offen): setzt `action = "REDACT"`, `user_overridden = true`, vermerkt Verlaufsschritt (`PushRegionHistory`), markiert Vorschau als dirty und springt direkt zur nächsten offenen `REVIEW`-Box (oder Toast `✓ Alle Prüffälle entschieden`).
   - `Entf` / `Backspace` (wenn **keine** Vektor-Annotation selektiert ist und `focused_review_idx` gültig auf einer `REVIEW`-Box liegt): setzt `action = "SAFE"`, `user_overridden = true`, markiert Verlaufsschritt und springt weiter.
   - `Esc`: hebt `focused_review_idx`, `compare_peek_active`, Selektion und Crop-Draft sofort auf.
2. **Hold-to-Compare (`Leertaste`):**
   - Solange `Leertaste` (`VK_SPACE`, im Editor mit Bild, kein Inline-Textfeld, kein Guard-Tab) gedrückt gehalten wird, zeigt der Canvas das unverdeckte `raw_bgra` ohne gebrannte Masken, jedoch mit gut sichtbarer roter Sicherheits-Banner-Pille `⚠ ORIGINAL-VORSCHAU (ungeschwärzt) — Leertaste loslassen`.
   - `WM_KEYUP` (`VK_SPACE`), `WM_KILLFOCUS`, Export-Start oder Tab-Wechsel beenden den Vergleich sofort (`compare_peek_active = false`). Erzeugt **keinen** History-Eintrag und verändert **nie** die exportierten Pixel.

### G3. Server-/Log-Analyse-Preset (`F4`)
- Neuer Eintrag `Profil: Server-/Log-Analyse (Alle + IP)` (`3063`) im `F4`-Schutzmenü: setzt `PS_CAT_ALL | PS_CAT_IP`, speichert `privateshot_ui.cfg` (Schema v3) und stößt bei geladenem Bild sofort die Neuklassifikation inkl. Erhalt manueller Korrekturen an. Das Werks-Default (`PS_CAT_ALL` ohne `PS_CAT_IP`) bleibt unverändert **Aus**.

---

## 3. Threat-Matrix (Wave 22)

| # | Bedrohung | Eintrittspfad | Technische Abwehr |
|---|---|---|---|
| **T1 (Neu)** | **Roh-PII-Leak im Tray-Thumbnail** | Ein Nutzer schaltet zwischen zwei sensiblen Screenshots um; die Miniaturansicht zeigt ungeschwärzten Text. | `BuildRedactedThumbnailBGRA` akzeptiert im Produktpfad ausschließlich den bereits geschwärzten Vorschaupuffer (`RenderFinalStudioExport` / `EnsureStudioPreviewBuffer`). Selbsttest vergleicht Quell-PII-Pixel vs. geschwärzten Thumbnail-Bereich. |
| **T2 (Neu)** | **Unkontrollierter RAM-Verbrauch / OOM bei Serien-Screenshots** | 10+ 4K-Screenshots oder 64-MP-Scrollstrips nacheinander aufgenommen. | Hartes Budget `min(5 Slots, 15 % ullAvailPhys, 256 MiB)` über `GlobalMemoryStatusEx`; bei `< 512 MiB` freiem RAM automatische Rückstufung auf 1 Slot; deterministische Eviction mit `SecureZeroAndVerify`. |
| **T3 (Neu)** | **Hängenbleibende Original-Vorschau beim Alt+Tab** | Nutzer hält `Leertaste` und wechselt Fenster oder öffnet Export. | `WM_KILLFOCUS`, `WM_ACTIVATE(WA_INACTIVE)`, jeder Export-Eintrag und `VK_ESCAPE` setzen `compare_peek_active = false`. |
| **T4 (Neu)** | **Shortcut-Kollision (`Enter`/`Entf` zerstört Crop oder Vektor-Annotation)** | Nutzer will im Zuschnitt bestätigen oder einen Pfeil löschen, stattdessen springt Review. | `Enter` prüft zuerst `active_tool == Crop && crop_draft.active`; `Entf`/`Backspace` prüft zuerst `selected_ann_idx >= 0`; Inline-Textfeld fängt alle Tasten ab, solange aktiv. |
| **T5 (Neu)** | **Fehlender Zweifel-Check beim Schließen/Verdrängen** | Offene gelbe Boxen in einem anderen Slot werden vergessen. | Export-Pfade (Speichern, `F10`, `F11`) laufen auch bei Multi-Slot weiter einzeln über `ResolveExportDoubts` auf dem exportierten Slot; nicht exportierte Slots bleiben beim Wechsel unberührt im RAM oder werden per explizitem Schließen/Wipe verworfen. |
| **T6 (Erweitert)** | **Windows Pagefile / Hibernation unter Multi-Slot-RAM-Last** | Bis zu 256 MiB gehaltene Bildpuffer können unter starker Systemlast in `pagefile.sys` / `hiberfil.sys` ausgelagert werden. | Ehrlich in Security-Doku & Tooltip kommuniziert: kein falscher `VirtualLock`-Claim; Enterprise-Empfehlung bleibt BitLocker + `RAM Wipe` / `Alle nullen` direkt nach Ticket-Erstellung. |

---

## 4. `ACCEPTANCE_TESTS` (Block G — Messbare Abnahme)

| # | Prüfung | Messbarer Beleg (`--test-session-tray` & `--render-tray-proof`) |
|---|---|---|
| **G1** | Budget-Rechnung unter Normal-RAM vs. Low-RAM | `16 GiB` frei → `5 Slots / 256 MiB`; `384 MiB` frei (`< 512 MiB`) → `1 Slot / 0 B` |
| **G2** | Verdrängung bevorzugt exportierte Slots & nullt `raw_bgra` + `thumb_bgra` | Nach Einfügen von Slot 6 wird der älteste exportierte Slot (sonst Slot 1) entfernt; `SecureZeroAndVerify` bestätigt alle Bytes == `0x00` |
| **G3** | Thumbnail enthält keine ungeschwärzten PII-Pixel | Rotes/klares Quell-Testmuster unter `REDACT`-Box → Thumbnail-Abtastung liefert nur schwarze Pixel (`<= 0x05` RGB) an der Maskenstelle |
| **G4** | Verlustfreier Slot-Wechsel inkl. eigener `regions`, `annotations`, `crop`, `history` | Wechsel 1 → 2 → 1 rekonstruiert exakt alle Regionen, Annotationen und Undo-Tiefe von Slot 1 |
| **G5** | `WipeAll` & `WM_DESTROY` räumen alle Slots komplett | Alle Puffer aller Slots genullt (`0x00`), Slot-Zähler `0` |
| **G6** | Rapid-Doubt-Review (`FindNextReviewIndex` + Zustandskippung) | Vorwärts/Rückwärts mit Wrap-Around über `REVIEW`-Indizes; `REDACT`/`SAFE`-Umschaltung überspringt `SAFE`/`REDACT`-Einträge |
| **G7** | Showcase im 1-Bild-Modus bleibt pixelgleich | `scripts/check_showcase_freshness.py` Exit `0` (4/4 PNGs byte-identisch); `--render-tray-proof` schreibt `privateshot_wave22_single_clean.png`, `privateshot_wave22_tray_multi.png`, `privateshot_wave22_rapid_review.png` und alle per `read_file` geprüft |
| **G8** | Offline- & Zero-Leak-Invarianten | `0` Netzwerk-DLLs in PE-IAT; `check_public_hygiene.py` & `commit_email_audit.py` Exit `0` |

---

## 5. Stage-2 Kontextblindes Cross-Family Veto (`subq-snap-latest`) & Nachschärfung

Unabhängige kalibrierte Prüfung über `subq-snap-latest` (`28.727` Input-Tokens über `docs/wave-22-privateshot-studio.md`, `src/native/win32_wndproc.h`, `src/native/studio_ui.h`; Latenz `550 ms`, Output `0` Tokens):

| Prüffeld | Ergebnis | Wahrscheinlichkeit / Konfidenz |
|---|---|---|
| `overall_verdict` | **`sharpen_and_pass`** | `0.8228` (`pass` `0.1462`, `reject_ai_slop` `0.0310`) |
| `ram_budget_soundness` | **Score 8–10 (Band 2)** | `0.9936` (`conf 0.989`) |
| `thumb_leak_risk_mitigated` | **JA** (`noul`) | `0.9955` |
| `single_capture_zero_ui_change` | **JA** (`noul`) | `0.9992` |
| `compare_peek_safe_release` | **JA** (`noul`) | `0.9992` |
| `shortcut_conflict_found` | **NEIN (konfliktfrei)** (`noul`) | `0.0018` |
| `preset_worth_keeping` | **`keep_single_server_log_preset`** | `0.9987` (`drop_all` `0.0011`, `add_more` `0.0002`) |

### Verbindliche Nachschärfungen vor Code-Start (auf Basis `sharpen_and_pass`)
1. **Verlustfreies Slot-Gedächtnis für Lernschritt & LFM-Schutz:** Jeder `SessionSlot` kapselt neben `raw_bgra`, `regions`, `annotations`, `crop`, `history` und `view` auch `initial_regions`, `last_tokens`, `has_uncommitted_learning`, `img_screen_x/y`, `img_from_screen`, `last_ms`, `last_learn_banner`, `guard_edit_uid/page` und `last_saved_path`. Vor jedem Slot-Wechsel bzw. Neu-Stash wird ein eventuell laufender Hintergrund-LFM-Scan über `InvalidateLfmJob()` entkoppelt, sodass Ergebnisse niemals in einen falschen Slot geschrieben werden.
2. **Strenge `compare_peek_active`-Rücksetzung:** `WM_KEYDOWN(VK_SPACE)` prüft Auto-Repeat-Bit (`(lParam & (1 << 30)) == 0`), `!inline_edit`, `!guard_tab` und `has_img`; `WM_KEYUP(VK_SPACE)`, `WM_KILLFOCUS`, `WM_ACTIVATE(WA_INACTIVE)`, `VK_ESCAPE`, `TriggerAction` und alle Export-Pfade setzen `compare_peek_active = false`.
3. **Eindeutige Radio-Markierung in `F4`:** `3060` (*Komplettschutz — Alle 6 Ebenen*) wird nur noch abgehakt, wenn `g_cat_mask == PS_CAT_ALL` (ohne IP-Bit); `3063` (*Profil: Server-/Log-Analyse (Alle + IP)*) setzt exakt `PS_CAT_ALL | PS_CAT_IP`, speichert die Konfiguration und stößt bei geladenem Bild sofort die Neuklassifikation an.
4. **Sichere `focused_review_idx`-Validierung:** Vor jedem `Enter`/`Entf`-Sprung und nach Undo/Redo (`Strg+Z`/`Strg+Y`) wird `focused_review_idx` gegen `regions.size()` und `action == "REVIEW"` validiert (andernfalls `-1`).
5. **Große Scroll-Bilder im Budget:** Überschreitet das Einzelbild bereits das gesamte Budget (z. B. `> 256 MiB` bei 64 MP), räumt `PushOrStash` zunächst alle übrigen Slots via `SecureZeroAndVerify` ab und hält das Großbild sicher allein aktiv (ohne Abbruch der laufenden Aufnahme).

**Stage-2-Urteil nach Nachschärfung:** **PASS** — Freigabe zur C++17-Umsetzung in Stage 3.
