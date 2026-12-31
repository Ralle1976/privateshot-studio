# PrivateShot Studio — Anleitung (Deutsch)

Diese Seite begleitet Anwenderinnen, IT-Teams und Datenschutzbeauftragte von der Installation bis zum sicheren Export — abgestimmt auf den aktuellen Code-Stand (Release `v3.1.0` plus Waves 16–20 und opt-in IP-Schutzebene auf `main`).

> **Weiterführende Detailseiten:**
> - Alle Buttons, Zonen & 11 Zeichenwerkzeuge: [Oberflaeche-und-Werkzeuge](Oberflaeche-und-Werkzeuge.md)
> - Alle Menüs, 6+1 Schutzebenen (`F4`), Hotkeys & `privateshot_ui.cfg`: [Einstellungen-und-Schutzebenen](Einstellungen-und-Schutzebenen.md)

---

## 1. Herunterladen & Starten

1. Öffne [**Releases**](https://github.com/Ralle1976/privateshot-studio/releases/latest) und lade entweder:
   - **`PrivateShot-Studio-v3.1.0-Setup.exe`** (Installation im Benutzerordner, ohne Admin-Rechte), oder
   - **`PrivateShot-Studio-v3.1.0-Portable-win64.zip`** (entpacken und `PrivateShot.exe` direkt starten — dank `portable.mode` im Programmordner werden keine Registry- oder `%APPDATA%`-Einträge geschrieben).
2. Optional Prüfsumme gegen `SHA256SUMS.txt` prüfen:
   ```powershell
   Get-FileHash .\PrivateShot-Studio-v3.1.0-Portable-win64.zip -Algorithm SHA256
   ```
3. Beim ersten Start auf einem neuen PC zeigt Windows SmartScreen ggf. einen Hinweis (kein kostenpflichtiges EV-Zertifikat hinterlegt) → *„Weitere Informationen“* → *„Trotzdem ausführen“*.

> **Wichtiger Versionshinweis:** Der ältere Tag `v3.0.0` sollte nicht mehr verteilt werden (er liegt vor dem Export-Gate für gelbe Zweifelsfälle, dem Ink-Growth-Fix für Satzzeichen am Namensende und der IP-Schutzebene). Zudem ist der Fix für den höhenabhängigen Weichzeichner-Radius (`Blur`) erst ab dem Stand nach `v3.1.0` enthalten — für sensible Daten standardmäßig **Schwärzen** oder **Smart-Fill** wählen.

---

## 2. Vier Wege in den Editor (alles bleibt im RAM)

Du kannst jedes Bild über einen der vier integrierten Wege direkt in den Arbeitsspeicher laden:

1. **Bereich oder Fenster direkt aufnehmen (`Strg+Shift+S` oder Kopfzeile *„Bereich“*):**
   - **Ziehen:** freien Rechteck-Ausschnitt wählen.
   - **Einfachklick ohne Ziehen:** fängt exakt das sichtbare Fenster unter dem Mauszeiger (ohne DWM-Schattenrand und ohne andere virtuelle Desktops).
   - **Doppelklick:** kompletter Monitor unter dem Zeiger.
   - **Mit der Tastatur:** `Pfeiltasten` bewegen einen Punkt, der dort startet, wo der Zeiger steht (`Strg` = 10 px); das Ziel darunter ist sofort markiert. `Umschalt` + `Pfeil` spannt daraus einen Bereich auf (der Punkt wird zur wandernden Ecke), `Enter` / `Leertaste` übernimmt ihn ab 2 × 2 px — darunter meldet das Overlay „Bereich zu klein“ und bleibt offen. `Bild ↑` / `Bild ↓` springen in die Mitte des Monitors darüber bzw. darunter, `Pos1` / `Ende` in die des ganz links bzw. ganz rechts liegenden Monitors; `Strg` + `Enter` nimmt das Fenster unter dem Punkt wie ein Klick.
   - **Enter / Leertaste:** alle Monitore, solange kein Tastatur-Bereich gespannt ist; **Esc / Rechtsklick:** Abbruch und sofortiges Nullen des Overlay-Puffers. Ein gespannter Tastatur-Bereich wird mit `Esc` zuerst nur zurückgenommen.
   - Über den Timer (`F7` / Kopfzeile `3s ▾`) lässt sich eine Verzögerung von **1 bis 120 Sekunden** für Menüs und Popups einstellen; unter *„Monitor“* wählst du alle Bildschirme in 1:1-Anordnung.
2. **Scrollbereich aufnehmen (*„Ansicht ▾“ → „Scrollbereich aufnehmen…“*):**
   - Bereich aufziehen (ohne feste Kopf-/Fußzeilen wenn möglich), normal vertikal scrollen — PrivateShot setzt den Streifen bis **12.000 Zeilen oder 64 Megapixel** lückenlos im RAM zusammen, entfernt starre Kopf-/Fußzeilen und warnt bei zu schnellem Scrollen (*„Zu schnell gescrollt — etwas zurückscrollen“*).
   - Mit **Fertig** (oder `Esc` im Bereich) in den Editor übernehmen, mit **Abbrechen** komplett verwerfen und nullen.
3. **Bilddatei öffnen (`Strg+O`, Startseiten-Button *„Bilddatei öffnen …“* oder Drag & Drop):**
   - Unterstützt **PNG, JPEG, BMP, GIF, TIFF und WebP** (je erstes Bild/erste Seite, bis **12.000 px** Kantenlänge / **64 MP** / **96 MB**).
   - EXIF-Ausrichtung (Handy-Fotos) wird automatisch gedreht, Transparenz auf Weiß gelegt.
   - Die Originaldatei bleibt unangetastet; es gibt keine *„Zuletzt verwendet“*-Historie und im Banner erscheint ausschließlich der Dateiname, nie der lokale Ordnerpfad.
4. **Demo-Beispiel laden:** Lädt einen synthetischen Test-Screenshot ohne reale Personendaten direkt in den RAM.

**Mehrere Bilder in einer Sitzung (RAM-Ablage, seit Wave 22):** Keiner dieser Wege verwirft das Bild in Arbeit — es wandert in die Ablage (bis zu 5 Plätze, höchstens 15 % des freien Arbeitsspeichers und 256 MiB; Vorschauen entstehen nur aus dem gebrannten Stand). Ab zwei Plätzen erscheint die Ablage-Leiste über der Statuszeile: Karte anklicken wechselt verlustfrei (Regionen, Annotationen, Zuschnitt, Verlauf und Ansicht gehören zum Platz), „×“ schließt einen Platz und nullt ihn, **Alle nullen** räumt die ganze Ablage mit `0x00`. Details: [Oberfläche & Werkzeuge](Oberflaeche-und-Werkzeuge.md), Abschnitt 5.

---

## 3. Arbeitsablauf in 30 Sekunden

1. **Automatische DSGVO-Prüfung sichten:**
   - **Rot (`■ REDACT`):** Sicher erkannte Personendaten (Namen, E-Mails, Telefonnummern, IBANs, Adressen, Secrets, optional IP-Adressen) — werden beim Export unumkehrbar zerstört.
   - **Gelb (`▲ REVIEW`):** Zweifelsfälle — vor dem Export kurz per Klick oder rechts in der Seitenleiste freigeben oder zur Schwärzung bestätigen.
   - **Grün (`○ SAFE`):** Unkritische Treffer (z. B. Firmennamen, Abteilungen, isolierte Vornamen — per Button *„Vornamen“* bei Bedarf ebenfalls mit einem Klick schwärzbar).
   - *Hinweis für hohe Scroll-Bilder:* Das **Mausrad** über der Arbeitsfläche verschiebt das Bild vertikal, **Ziehen mit der mittleren Maustaste** verschiebt frei in beide Achsen und **`Strg` + Mausrad** (oder `-` / `+` oben) zoomt bis **400 %** am Zeiger. Mit Klick auf die Prozentanzeige (z. B. `68%`) springst du wieder auf Einpassen zurück.
   - **Prüfdurchlauf mit der Tastatur (kein Textfeld offen, Datei-Wächter-Reiter zu):** `Tab` / `Umschalt+Tab` springt zum nächsten / vorigen offenen Prüfkasten und holt ihn in den sichtbaren Ausschnitt; `Enter` schwärzt ihn und springt weiter (am Ende „✓ Alle Prüffälle entschieden“); `Entf` / `Rücktaste` gibt ihn als ungefährlich frei. **`Leertaste` halten** zeigt das ungeschwärzte Original zum Vergleich (rote Pille „⚠ ORIGINAL-VORSCHAU (ungeschwärzt) — Leertaste loslassen“); der Vergleich endet beim Loslassen, bei Fokusverlust, Fensterwechsel, `Esc` und vor jedem Export und ist für jeden sichtbar, der den Bildschirm sieht.
2. **Nachbearbeiten & Annotieren (linke Werkzeugleiste):**
   - `M` Masken-Stil wählen (`1` Schwärzen, `2` Pixelig, `3` Blur, `4` Smart-Fill in Hintergrund- oder Pipettenfarbe). Linksklick-Ziehen markiert manuell zum Schwärzen; Rechtsklick-Ziehen gibt einen Bereich sicher frei.
   - `A` Pfeile (Gerade, Gebogen, Doppel, Linie, Callout), `R` Formen/Spotlight, `H` Textmarker, `P` Freihand, `T` Textbox, `N` Schritt-Nummern `①②③`.
   - `I` **Pipette** mit Live-9×9-Lupe & `#HEX`/`RGB`-Kopie; `G` **Farbeimer** (Flood-Fill mit Toleranz 8–54 oder Flächen-Box); `C` **Zuschneiden**.
3. **Sicher exportieren (`F10` / `F11` / *„Speichern“*):**
   - Zuerst brennt PrivateShot alle Masken unumkehrbar in die Pixel (`Burn`), erst danach werden Pfeile, Texte und Farbflächen gerendert (`Annotate`) und zugeschnitten (`Crop`). Danach wird der Rohbild-RAM mit `RtlSecureZeroMemory` auf `0x00` überschrieben und byteweise geprüft.
   - **Einheitliches Export-Gate:** Stehen noch gelbe `▲ REVIEW`-Boxen offen, fragen **alle vier Exportwege** (`F10` Zwischenablage, `F11` Schnell-PNG, *„Speichern“*, `F9` Datei-Wächter) vorab:
     - **Ja** = Zweifelsfälle vorsorglich mitschwärzen (empfohlen),
     - **Nein** = unverdeckt exportieren (die Erfolgsmeldung weist ausdrücklich auf die weiterhin lesbaren gelben Boxen hin),
     - **Abbrechen** = zurück in den Editor.
   - `F10` schließt Windows-Zwischenablagen-Verlauf und Cloud-Sync aktiv aus.

---

## 4. Datei-Wächter (`F9`) & Lokales Lernen (`F5` / `F8`)

- **Datei-Wächter (`F9`):** Prüft lokale Ordner auf Bilder (mehrbildige Dateien wie mehrseitige TIFFs oder animierte GIFs: ein Bild pro Seite, die Kopie ist ein PDF), PDFs (max. 50 Seiten; Export als abgeflachtes Bild-PDF ohne versteckte Textschicht), Outlook-`.msg` und `.eml`. Standardmäßig schreibt der Wächter eine sichere Kopie (`<Name>_geschwaerzt.*`) und lässt das Original unangetastet; direktes Ersetzen ist opt-in. Die geschwärzte Kopie (`<Name>_geschwaerzt.*`) prüft der Wächter kein zweites Mal — jede Datei in dieser Form gilt als seine Kopie.
- **Betriebsgrenzen:** PrivateShot braucht keine Administratorrechte — ein Start mit erhöhten Rechten wird mit einem Hinweis abgelehnt. Ein zweiter Start in derselben Windows-Sitzung endet mit einem Hinweis. Sperren, Abmelden, Standby oder ein Anzeige-Wechsel beendet eine laufende Aufnahme — das Auswahl-Overlay wie `Esc`, eine Scroll-Aufnahme ohne ihren Streifen — und überschreibt die Bildpuffer der Aufnahme mit `0x00`; ein offenes Bild im Editor bleibt. Ein Wert der Einstellungsdatei außerhalb seiner Grenze kostet nur sein Feld den Standardwert, ein unlesbarer beendet das Lesen. Die Tabelle mit allem Verhalten und den Grenzen steht unter [Einstellungen & Schutzebenen](Einstellungen-und-Schutzebenen.md).
- **Muster lernen (`F5` / `Strg+L`):** Korrekturen am aktuellen Bild (manuelle Masken oder Freigaben) fließen rein lokal in 64-Bit-DPAPI-HMAC-Hashes und 24D-System-1-Gewichte ein — null Klartext-Namen auf der Festplatte.
- **Zero-PII Wissens-Hub (`F8`):** Exportiert/importiert ausschließlich anonyme numerische 24D-Gewichte und `\d`-Formregeln als `.json` fürs Team. Details in [Optional-LFM3-and-Knowledge-Hub](Optional-LFM3-and-Knowledge-Hub.md).
