# Einstellungen, Schutzebenen (`F4`) & Tastenkürzel

PrivateShot Studio speichert nur reine UI-Präferenzen und Schutzmasken-Bits — niemals Screenshots, Dateipfade oder Klartext-Namen.

---

## 1. Schutzebenen & Profile (`F4` oder Kopfzeile *„Schutz ▾“*)

### Vier Schnellprofile (`F4`)
1. **Komplettschutz — Alle 6 Standard-Ebenen (Standard / Extern):** Aktiviert alle 6 Standard-Kategorien für externe Weitergabe, Tickets und Dokus (`g_cat_mask == PS_CAT_ALL`).
2. **Intern — Namen, Finanzen & Eigene Codes (3/6):** Schützt Personennamen, Finanzen/IBAN/Secrets und eigene gelernte Muster; lässt interne E-Mails/Adressen frei.
3. **Minimal — Nur Personennamen (1/6):** Maskiert ausschließlich erkannte Personennamen.
4. **Profil: Server-/Log-Analyse — Alle 6 Ebenen + IP-Adressen (`3063`):** Aktiviert alle 6 Standard-Ebenen gemeinsam mit der Opt-in-Schicht `IP_ADDRESS` per 1-Klick für Terminal-, Nginx- und Incident-Logs. Das Werks-Default bleibt weiterhin bei **Aus** für `IP_ADDRESS`.

### Die 6 Standard-Ebenen + 1 Opt-in-Ebene
| Bit / Ebene | Inhalt | Ab Werk |
|---|---|---|
| **Personennamen** | Vor-/Nachnamen & Kontext-Prüffälle (inkl. Listen & Dateinamen-Anker) | Ein |
| **Telefon-, Mobil- & Faxnummern** | Internationale und nationale Rufnummernformate | Ein |
| **E-Mail-Adressen** | Lokaler Teil + Domain inkl. OCR-Trennzeichen | Ein |
| **Finanzen, IBAN, Steuer-ID & API-Secrets** | IBAN (inkl. U+FFFD-Nullen-Erholung), BIC, Steuer-IDs, Keys/Tokens | Ein |
| **Adressen & Geburtsdaten** | Straßen, Hausnummern, PLZ/Ort, Geburtsdaten | Ein |
| **Eigene gelernte Muster & Kennnummern** | Per `F5` gelernte DPAPI-HMAC-Hashes & System-1-Strukturregeln | Ein |
| **IP-Adressen (`IP_ADDRESS`) — Opt-in** | Strikte IPv4/IPv6-Literale (DSGVO Art. 4 Abs. 1 Online-Kennung), z. B. `[2001:db8::1]:443`, `[203.0.113.9]:443` — reine String-Logik ohne `ws2_32` | **Aus** |

> **Warum ist `IP_ADDRESS` ab Werk ausgeschaltet?** Ein Ausdruck wie `1.2.3.4` ist in einem Build-Log eine Software-Version, in einem Server-Log aber eine IP-Adresse. Deshalb bleibt die 7. Ebene ab Werk deaktiviert (auch bestehende `privateshot_ui.cfg`-Dateien schalten sie beim Update nie stillschweigend ein). Aktiviert wird sie bewusst über `F4` (oder einmalig per CLI `--enable-ip-address`). Version-Kontext (`Version 2.3.4.5`) und Loopback-Adressen bleiben geschont.

---

## 2. Ansicht-, Skalierungs- & Betriebs-Einstellungen (*Ansicht ▾*)

- **Oberfläche:** *Business Hell* (Standard) oder *Business Graphit* (Neutral Dunkel).
- **Farbschema (CVD) & Schraffur:** 5 Profile (Standard, Protanopie, Deuteranopie, Tritanopie, Monochrom) sowie Ein/Aus für Formsymbole (`■ / ▲`) im Bild.
- **Grüne Vornamen-Rahmen (`○ SICHER`) einblenden:** Zeigt optional erkannte isolierte Vornamen im Canvas zur Ein-Klick-Nachschwärzung.
- **UI-Skalierung (`Strg+Plus` / `Strg+Minus` / Zurücksetzen):** Stufenlose Skalierung der Oberfläche (wenn kein Bild geladen ist, ändert `Strg`+Mausrad ebenfalls die UI-Skalierung; mit Bild zoomt es das Bild).
- **Kompaktmodus:** Blendet das Hauptfenster aus und zeigt dezente Bildschirmrand-Leisten für sofortige 1-Klick-Aufnahmen.
- **LFM-Tiefenscan bei Zweifelsfällen automatisch starten:** Nur aktiv, wenn das optionale `LiquidAI/d1-2B-ONNX`-Modell lokal per `fetch_optional_lfm3.ps1` installiert wurde.
- **Datei-Wächter (`F9`) Ersetzen-Modus:** Standard ist **Kopie daneben** (`<Name>_geschwaerzt.*`); direktes Ersetzen (mit Beibehaltung der Zeitstempel) muss explizit aktiviert werden.
- **Aufnahme-Verzögerung (`F7`):** Frei wählbar von **1 bis 120 Sekunden** (auch direkt per Mausrad über der Timer-Schaltfläche).
- **Globaler Aufnahme-Hotkey (`F8` → *Tasten & KI*):** Presets (`Strg+Shift+S`, `Strg+Alt+S`, `Strg+Shift+X`, `F10`) oder beliebige eigene Tastenkombination (inkl. Konfliktprüfung).
- **Schnellspeicher-Namensmuster:** Konfigurierbar mit Platzhaltern `%Y %m %d %H %M %S %n`.

---

## 3. Speicherorte & Portabler Modus

| Modus | Konfigurationsdatei | Lernspeicher |
|---|---|---|
| **Standard (Setup)** | `%APPDATA%\PrivateShot\privateshot_ui.cfg` (Schema v3) | `%APPDATA%\PrivateShot\privateshot_heuristics.json` |
| **Portabel (`portable.mode` neben `.exe`)** | `privateshot_ui.cfg` direkt im Programmordner | `privateshot_heuristics.json` direkt im Programmordner (0 Registry-/AppData-Spuren) |

- **Diagnose-Pipe (`diag_pipe=0` ab Werk):** Opt-in für lokale Automatisierung/Self-Tests; geschützt durch `PIPE_REJECT_REMOTE_CLIENTS`, Benutzer-SDDL-DACL und 256-Bit-DPAPI-Token.

---

## 4. Vollständige Tastenkürzel-Referenz

| Taste | Aktion |
|---|---|
| `Strg+Shift+S` | Globale Bereichs-/Fensteraufnahme starten (anpassbar unter `F8`) |
| `Strg+O` | Bilddatei öffnen (PNG, JPEG, BMP, GIF, TIFF, WebP) |
| `F1` | Über PrivateShot (`About` & Offline-Handbuch) |
| `F4` | Schutz-Ebenen & Profile öffnen |
| `F5` / `Strg+L` | Aktuelle Korrekturen sofort lokal lernen (Zero-PII) |
| `F6` | Theme & Farbenblindheits-Schema (CVD) öffnen |
| `F7` | Aufnahme-Verzögerung (`1–120 s`) einstellen |
| `F8` | Tastenkürzel & Zero-PII Wissens-Hub |
| `F9` | Zwischen Screenshot-Editor und Datei-Wächter umschalten |
| `F10` / `Strg+Shift+C` | Geschwärztes Bild in Zwischenablage kopieren (ohne Cloud-Verlauf) |
| `F11` / `Strg+Shift+D` | Schnell-PNG speichern & Roh-RAM nullen |
| `Strg+Z` / `Strg+Y` | Rückgängig / Wiederholen (bis 50 Schritte) |
| `Strg+D` | Ausgewählte Annotation duplizieren |
| `Tab` / `Shift+Tab` | Im Editor zwischen offenen `▲ REVIEW`-Prüffällen springen (Rapid Doubt Review) |
| `Entf` / `Backspace` | Ausgewählte Annotation löschen; sonst fokussierten `▲ REVIEW`-Prüffall als `SAFE` freigeben |
| `Leertaste` (halten) | Hold-to-Compare: Original vorübergehend ungeschwärzt prüfen (mit rotem Warnbanner) |
| `1` / `2` / `3` / `4` | Masken-Stil: Schwärzen / Pixelig / Blur / Smart-Fill |
| `V / M / A / R / H / P / T / N / I / G / C` | Alle 11 Studio-Werkzeuge direkt wählen |
| `Enter` / `Esc` | Zuschnitt anwenden (`C`) bzw. fokussierten `REVIEW`-Fall schwärzen / Fokus & Popover schließen |
