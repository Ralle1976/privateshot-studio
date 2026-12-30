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
- **Datei-Wächter (`F9`) Ersetzen-Modus:** Standard ist **Kopie daneben** (`<Name>_geschwaerzt.*`); direktes Ersetzen (mit Beibehaltung der Zeitstempel) muss explizit aktiviert werden. Die geschwärzte Kopie prüft der Wächter kein zweites Mal, und eine unverändert erneut gemeldete Datei geht nicht erneut durch die Prüfung — ihr Eintrag behält „Kopie erstellt”. Am Namen entschieden: Jede Datei der Form `<Name>_geschwaerzt` (auch mit einer Zahl in Klammern oder einem Unterstrich und einer Zahl dahinter) gilt als Kopie und wird nie geprüft; umbenennen macht sie prüfbar.
- **Aufnahme-Verzögerung (`F7`):** Frei wählbar von **1 bis 120 Sekunden** (auch direkt per Mausrad über der Timer-Schaltfläche).
- **Globaler Aufnahme-Hotkey (`F8` → *Tasten & KI*):** Presets (`Strg+Shift+S`, `Strg+Alt+S`, `Strg+Shift+X`, `F10`) oder beliebige eigene Tastenkombination (inkl. Konfliktprüfung).
- **Schnellspeicher-Namensmuster:** Konfigurierbar mit Platzhaltern `%Y %m %d %H %M %S %n`.

---

## 3. Speicherorte & Portabler Modus

| Modus | Konfigurationsdatei | Lernspeicher |
|---|---|---|
| **Standard (Setup)** | `%APPDATA%\PrivateShot\privateshot_ui.cfg` (Schema v3) | `%APPDATA%\PrivateShot\privateshot_heuristics.json` |
| **Portabel (`portable.mode` neben `.exe`)** | `privateshot_ui.cfg` direkt im Programmordner | `privateshot_heuristics.json` direkt im Programmordner (0 Registry-/AppData-Spuren). Liegt dort schon ein Profil, wird es gelesen. Nur wenn dort keines liegt und der Ordner keine Datei annimmt (zum Beispiel eine nur lesbare Freigabe), liegt das Lernprofil unter `%APPDATA%\PrivateShot` — beim Lesen wie beim Speichern. das Profil im Programmordner gelesen. |

- **Konnte das Lernprofil nicht geschrieben werden, sagt das Programm es:** Das Gelernte liegt dann nur im Arbeitsspeicher und ist beim nächsten Start weg. Alle Lernwege sagen es („Gelernt im Arbeitsspeicher: die Lerndatei konnte nicht geschrieben werden“): der Lernschritt (Banner und Dialog mit den Zahlen), „Speichern unter“, „Ersetzen“, „Schnellspeichern“, die Scroll-Aufnahme, die geöffnete Datei und der Wechsel auf ein nächstes Bild; die Zeile des Zurücksetzens meldet entsprechend „Nur im Arbeitsspeicher zurückgesetzt: die Lerndatei konnte nicht geschrieben werden.“ Vorher meldete die Notiz von „Speichern unter“ eine gelernte Korrektur, die nirgends stand.

- **Diagnose-Pipe (`diag_pipe=0` ab Werk):** Opt-in für lokale Automatisierung/Self-Tests; geschützt durch `PIPE_REJECT_REMOTE_CLIENTS`, Benutzer-SDDL-DACL und 256-Bit-DPAPI-Token. Jede Antwort hält der Server vor dem Verlassen des Prozesses an eine Sperrliste: Felder mit erkanntem Text oder Grund, Pfad- und Bildfelder, Laufwerkspfade (ein Schema des Netzes ist keins), Wege zu einer Freigabe oder einem Gerät — der eigene Name der Pipe ausgenommen — und Bildsignaturen kommen nicht heraus. Was Antworten tragen, sind Zustands- und Messwerte — Koordinaten, Vertrauenswerte, Zähler, die Blattnamen von Dateien und beobachteten Ordnern, der Name der Pipe —, nie der Weg zu einer Datei. Der Selbsttest `--test-diag-pipe` misst jede Antwort des Laufs an dieser Liste.

---

## 4. Betriebsgrenzen der Sitzung

| Situation | Was PrivateShot tut |
|---|---|
| Start „als Administrator” (erhöhte Rechte) | Startet nicht: Ein Hinweis erscheint, das Programm endet (Exit-Code 3), ehe ein Fenster oder eine Aufnahme entsteht. Nutzer-Installer und portables ZIP genügen — ein erhöhter Modus ist keine Option. Entscheidend ist das Token des Prozesses: Auch ein Konto, das stets erhöht läuft (eingebauter Administrator, abgeschaltete UAC), wird abgelehnt. |
| Zweiter Start bei laufendem Programm (dieselbe Windows-Sitzung) | Die zweite Instanz zeigt einen Hinweis und endet (Exit-Code 4). Es zählt die Sitzung, nicht das Konto. Globale Hotkeys und Einstellungsdatei haben genau einen Eigentümer. |
| Windows wird gesperrt oder abgemeldet, eine RDP-Sitzung getrennt, der Rechner in Standby versetzt | Eine laufende Aufnahme endet, und nichts geht aus ihr hervor: Das Auswahl-Overlay und der Countdown brechen ab wie mit `Esc`; eine Scroll-Aufnahme wird verworfen — `Esc` würde ihren Streifen noch in den Editor nehmen. Die Bildpuffer der Aufnahme (die abgedunkelte Bildschirmkopie, der Streifen, der zuletzt gelesene Rahmen) werden mit `0x00` überschrieben und zurückgelesen. Ein offenes Bild im Editor und die Ablage bleiben, wie sie sind. Nach dem Fortsetzen wird nichts weitergeführt. |
| Ein Monitor kommt dazu oder fällt weg, Auflösung oder Skalierung ändert sich | Während einer Aufnahme: endet wie in der Zeile darüber (Overlay wie `Esc`, Scroll-Aufnahme ohne Streifen). Im Editor: Die Ansicht wird neu geklemmt (mindestens eine Bildzeile bleibt sichtbar), der Einpass-Modus rechnet neu, die Ablage bleibt. |
| Die Einstellungsdatei ist beschädigt | Ein Wert außerhalb seiner Grenze kostet nur sein Feld den Standard. Ein Wert, der sich nicht lesen lässt, beendet das Lesen: Dieses Feld und alle folgenden behalten den Standard; was davor gelesen wurde, bleibt. Beim Speichern entsteht die neue Datei als ganze — es überlebt immer die alte oder die neue, nie eine halbe. |
| Ein Lernpaket wird importiert | Eine Prüfung steht vor dem Zusammenführen: Formatname, Gewichte in ihren Grenzen, Regeln, keine Worte der lokalen Schicht, keine Schlüssel einer anderen Installation. Ein abgelehntes Paket verändert die Lerndatei nicht — Byte für Byte. Scheitert nach einer bestandenen Prüfung das Speichern, wird auch das Paket nicht übernommen: Die Meldung sagt „nichts geändert”, die Lerndatei bleibt, wie sie war. |

**Grenzen, die das Programm nicht überschreibt:**

- Windows darf Prozessspeicher in die Auslagerungsdatei, in den Ruhezustand und in Absturzberichte schreiben (siehe [Sicherheit & DSGVO-Prüfung](Security-and-GDPR-Verification.md)). Auf verwalteten Arbeitsplätzen: Fehlerberichte für PrivateShot unterdrücken, Systemlaufwerk verschlüsseln.
- `F10` legt nur das geschwärzte Ergebnis in die Zwischenablage. Zwischenablage-Verlauf und Cloud-Zwischenablage sind Windows-Funktionen außerhalb des Programms — PrivateShot markiert sein Bild so, dass beide es nicht aufnehmen.
- Ein Lernpaket trägt keine Prüfsumme und nichts, das sagt, woher es kommt: Eine Änderung innerhalb seiner Grenzen gilt als gültiges Paket und wird übernommen. Pakete nur aus eigener Quelle importieren.
- Die Beobachtung des Wächters merkt sich, was sie zuletzt gelesen hat, für höchstens 4096 Pfade. Steht der 4097. dort, beginnt das Gedächtnis leer, und unveränderte Dateien können dann einmal erneut gelesen werden. Das Gedächtnis gilt nur für live beobachtete Dateien: Ein Ordnerscan (`F9`) bewertet immer neu; ein Neustart, ein anderes Schutzprofil, ein anderer Zustand der IP-Schicht, eine neue Engine, ein Lernschritt, ein importiertes Lernpaket oder ein Zurücksetzen des Lernens leert es.
- Sperren, Standby und ein echter Monitorwechsel lassen sich im Selbsttest nicht auslösen: Er übt deren Abbruchwege an den Fenstern, das Systemereignis selbst bleibt Hand-Test.
- Das Trennen einer Konsolensitzung ohne Sperrung (Schneller Benutzerwechsel) endet eine laufende Aufnahme nicht über diesen Weg: Das Programm hört auf Sperren, Abmelden, RDP-Trennung und Standby.
- Ein Konto, das stets erhöht läuft (eingebauter Administrator, abgeschaltete UAC), wird am Token erkannt und abgelehnt. An einem solchen Rechner wurde das nicht ausprobiert; der Selbsttest meldet nur, was das Token seines eigenen Laufs sagt.

---

## 5. Vollständige Tastenkürzel-Referenz

| Taste | Aktion |
|---|---|
| `Strg+Shift+S` | Globale Bereichs-/Fensteraufnahme starten (anpassbar unter `F8`) |
| `Strg+O` | Bilddatei öffnen (PNG, JPEG, BMP, GIF, TIFF, WebP) |
| `F1` | Offline-Handbuch öffnen (im Standardbrowser; fehlt die Datei, Meldung ohne Pfad) |
| Klick auf das Logo in der Kopfzeile | Info-Dialog *Über PrivateShot* öffnen (auch „Ansicht ▾“ → *Über PrivateShot*); darin die Schaltfläche „Handbuch öffnen“ |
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
