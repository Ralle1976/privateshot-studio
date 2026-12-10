# PrivateShot Studio — Anleitung (Deutsch)

Diese Seite richtet sich an deutschsprachige Anwenderinnen, IT-Administratoren und Datenschutzbeauftragte, die **PrivateShot Studio (`v3.1.0`)** ohne Programmierkenntnisse sicher im Alltag nutzen möchten.

> **Hinweis:** Quellcode, Issues und Pull Requests sind bewusst auf Englisch ([Home](Home.md), [Architecture-and-Code-Map](Architecture-and-Code-Map.md)).

---

## 1. Herunterladen & Starten

1. Öffne [**Releases**](https://github.com/Ralle1976/privateshot-studio/releases/latest) und lade entweder:
   - **`PrivateShot-Studio-v3.1.0-Setup.exe`** (Installation im Benutzerordner, keine Admin-Rechte nötig), oder
   - **`PrivateShot-Studio-v3.1.0-Portable-win64.zip`** (entpacken und `PrivateShot.exe` direkt starten — dank `portable.mode` keine Registry- oder `%APPDATA%`-Einträge).
2. Optional Prüfsumme gegen `SHA256SUMS.txt` vergleichen:
   ```powershell
   Get-FileHash .\PrivateShot-Studio-v3.1.0-Portable-win64.zip -Algorithm SHA256
   ```
3. Beim ersten Start auf einem neuen PC zeigt Windows SmartScreen ggf. einen Hinweis (selbstsigniertes Zertifikat) → *„Weitere Informationen“* → *„Trotzdem ausführen“*.

---

## 2. Typischer Arbeitsablauf in 30 Sekunden

1. **Aufnehmen (`Strg+Shift+S`):** Bereich, aktiven Monitor oder Timer-Aufnahme starten — das Rohbild liegt ausschließlich im Arbeitsspeicher (RAM).
   - **Fenster statt Rahmen:** Im Auswahl-Overlay nimmt ein **Klick ohne Ziehen** genau das Fenster unter dem Zeiger (Doppelklick = Monitor, `Enter`/`Leertaste` = alle Monitore). Das Ziel wird beim Überfahren unverdunkelt gezeigt.
   - **Scrollbereich:** „Mehr“ → „Scrollbereich aufnehmen …“, Bereich ziehen, scrollen, mit **Fertig** übernehmen. Der Streifen wird pixelgenau gesetzt (mind. 25 % Überlappung, feste Kopf-/Fußzeilen einmal, bei nicht zuordenbaren Bildern nichts) und endet bei 12 000 Zeilen / 64 MP. Zeilen, die sich in kurzen Abständen wiederholen (etwa eine Tabelle ohne laufende Nummer), können seltener im Streifen stehen als auf der Seite — lückenlos bleibt er trotzdem.
1b. **Oder eine Bilddatei öffnen:** Startseiten-Schaltfläche **„Bilddatei öffnen …“**, „Mehr“ → „Bilddatei öffnen …“ (`Strg+O`), Drag & Drop auf das Hauptfenster oder Startargument (`PrivateShot.exe bild.png`). PNG, JPEG, BMP, GIF, TIFF, WebP; EXIF-Ausrichtung wird angewandt, Transparenz über Weiß gelegt; Grenzen 12 000 px / 64 MP / 96 MB. Das Banner nennt nur den Dateinamen, der Pfad erscheint nirgends; alles bleibt im RAM.
2. **Automatische DSGVO-Prüfung prüfen:**
   - **Rot (`■ REDACT`):** Sicher erkannte Personendaten (Namen, E-Mails, Telefonnummern, IBANs, Adressen, Steuer-IDs, Secrets) — werden beim Export unumkehrbar geschwärzt.
   - **Gelb (`▲ REVIEW`):** Zweifelsfälle — vor dem Export kurz prüfen und per Klick bestätigen oder freigeben.
   - **Grün (`○ SAFE`):** Unkritische Treffer (z. B. Firmennamen, Abteilungen, isolierte Vornamen).
3. **Optional nachbearbeiten & annotieren (linke Werkzeugleiste):**
   - `M` Masken-Stil wählen (`Schwärzen`, `Pixelig`, `Weichzeichnen` oder **`Smart-Fill`** in Hintergrund-/Pipettenfarbe)
   - `A` Pfeile (gerade, gebogen, Doppelpfeil, Callout), `R` Formen, `H` Textmarker, `T` Text, `N` Schritt-Nummern `①②③`
   - `I` **Pipette** mit Live-9×9-Lupe & exaktem `#HEX`/`RGB`-Wert + HSV-Farb-Picker
   - `G` **Farbeimer** (Flood-Fill mit Toleranz oder Farb-Box), `C` **Zuschneiden**
   - **Ansicht verschieben & zoomen:** Mausrad über der Arbeitsfläche verschiebt senkrecht (44 px je Rasterung), Ziehen mit der **mittleren Maustaste** verschiebt frei auf beiden Achsen; die Zoom-Knöpfe bzw. `Strg`+Mausrad zoomen am Fokus (Zeiger bzw. Bildmitte), ohne den gesehenen Ausschnitt zu verlieren (Schritte ±20 %, Boden 10 %, Deckel 400 %). Der **Maßstab-Knopf** (Prozentanzeige) stellt das Einpassen samt Versatz (0, 0) wieder her; Streifen bis 12 000 Zeilen sind so an beiden Enden prüfbar. Die **linke Taste bleibt jede Bearbeitungs-Geste**; Ansicht-Befehle erzeugen keinen Verlaufs-Eintrag und keine Bildkopie.
4. **Exportieren (`F10` Kopieren / `F11` Schnell-PNG / `Speichern`):**
   - Zuerst brennen alle Datenschutz-Masken unumkehrbar in die Pixel ein (`Burn`), erst danach kommen Annotationen (`Annotate`) und Zuschnitt (`Crop`) — anschließend wird der Roh-RAM mit `0x00` überschrieben.
   - **Offene Prüfkästen werden vor jedem Export erfragt.** Gelbe Kisten (`▲ REVIEW`) bleiben lesbar, bis sich jemand entscheidet — deshalb fragt **jeder** Exportweg (Kopieren, Schnell-PNG, Speichern, Datei-Wächter) vorher nach:
     - `Ja` = Zweifelsfälle vorsorglich schwärzen (empfohlen),
     - `Nein` = so exportieren, die gelben Kisten bleiben sichtbar — die Erfolgsmeldung weist dann ausdrücklich darauf hin,
     - `Abbrechen` = zurück zum Bild.
   - Ohne offene Prüfkästen erscheint kein Dialog; der Ablauf bleibt unverändert.
   - `F10` legt das Bild zusätzlich **nicht** in der Windows-Zwischenablagen-Historie und **nicht** in einer Cloud-Zwischenablage ab.

---

## 3. Datei-Wächter (`F9`) & Lokales Lernen (`F5` / `F8`)

- **Datei-Wächter (`F9`):** Überwacht lokale Ordner auf Bilder, PDFs (max. 50 Seiten, Export als abgeflachtes Bild-PDF ohne versteckte Textschicht), Outlook-`.msg` und `.eml`. Standardmäßig bleibt die Originaldatei unverändert (`<Name>_geschwaerzt.*`).
- **Muster lernen (`F5`):** Wenn du fehlende Namen markierst oder Fehlalarme freigibst, lernt System-1 lokal dazu — ohne jemals Klartext-Namen zu speichern.
- **Zero-PII Wissens-Hub (`F8`):** Im Dialog *„Tasten & KI“* kannst du deinen rein numerischen Lernstand (0 Namen, 0 Hashes) per 1 Klick als `.json` exportieren und auf anderen Arbeitsplätzen wieder einspielen.

---

## 4. Optionales LFM-3-Modell (nicht nötig!)

PrivateShot arbeitet **komplett ohne zusätzliches LLM**. Wer optional den multimodalen Tiefenscan (`LiquidAI/d1-2B-ONNX`, ~1,95 GB, **LFM Open License v1.0**) für schwierigen Fließtext nachrüsten will, nutzt das separate SHA-256-geprüfte Skript:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\fetch_optional_lfm3.ps1
```

Dadurch bleibt `PrivateShot.exe` selbst physisch frei von jeder Netzwerk-Bibliothek (`0 Netzwerk-DLLs`).
