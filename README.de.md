# PrivateShot Studio (`v3.1.0`) — Deutsche Kurzanleitung

**[English README](README.md)** | **[Download v3.1.0 (Windows x64)](https://github.com/Ralle1976/privateshot-studio/releases/latest)** | **[GitHub Wiki (Handbuch)](https://github.com/Ralle1976/privateshot-studio/wiki/Anleitung-Deutsch)** | **[Erklärvideos (6 Kapitel)](https://ralle1976.github.io/privateshot-studio/)**

**100 % lokaler DSGVO-Screenshot-Datenschutz und modernes Annotations-Studio für Windows — nativ in C++17, vollständig im Arbeitsspeicher (RAM) und physisch ohne Netzwerk-DLLs.**

> **Hinweis für Entwickler:** Quellcode, Code-Kommentare, Issues und Pull Requests sind bewusst auf **Englisch** gehalten (`README.md`, `CONTRIBUTING.md`). Diese Datei erleichtert deutschsprachigen Anwenderinnen, Admins und Datenschutzbeauftragten den direkten Einstieg.

---

## Warum PrivateShot Studio?

- **Physisch offline (`0 Netzwerk-DLLs`):** `PrivateShot.exe` bindet weder `ws2_32.dll`, `wininet.dll` noch `winhttp.dll` ein. Selbst bei aktiver Windows-Firewall-Ausgangssperre arbeitet das Programm vollständig fehlerfrei (automatisch in jedem CI-Lauf geprüft).
- **Keine ungeschwärzten Dateien auf der Festplatte:** Aufnahmen verbleiben ausschließlich im flüchtigen RAM und werden nach dem Export bzw. Löschen per `RtlSecureZeroMemory` bytegenau mit `0x00` überschrieben.
- **Unveränderbare DSGVO-Reihenfolge (`Burn -> Annotate -> Crop`):** Beim Speichern oder Kopieren brennen zuerst alle Datenschutz-Masken unumkehrbar in die Pixel ein — erst danach werden Pfeile, Markierungen, Texte oder Schritt-Nummern darübergelegt. Keine Annotation kann geschwärzte Daten versehentlich wieder freilegen.
- **Ein Export-Gate für alle Exportwege (`F10`, `F11`, Speichern, Datei-Wächter):** Gelbe Prüfkästen (`▲ REVIEW`) bleiben lesbar, bis sich jemand entscheidet — deshalb fragt **jeder** Exportweg vorher nach: *Ja* schwärzt die Zweifelsfälle vorsorglich, *Nein* exportiert sie sichtbar (und die Erfolgsmeldung benennt das auch so), *Abbrechen* bricht ab. Ohne offene Prüfkästen ändert sich am Ablauf nichts.
- **Zwischenablage ohne Historie:** `F10` legt das geschwärzte Bild nicht in der Windows-Zwischenablagen-Historie und nicht in der Cloud-Zwischenablage ab.
- **Lokales Lernen ohne Klartext-Namen (`F5` & Wissens-Hub `F8`):** Eigene Korrekturen trainieren lokal einen 24D-Adapter; für Team-Rollouts lassen sich rein numerische **Zero-PII-Wissens-Packs** (0 Namen, 0 Hashes) direkt im Dialog `F8` exportieren und zusammenführen.

---

## Installation & Schnellstart (ohne Programmierkenntnisse)

Unter [**Releases**](https://github.com/Ralle1976/privateshot-studio/releases/latest) stehen zwei fertige Pakete für **Windows 10/11 (64-Bit)** bereit:

1. **Installer (`PrivateShot-Studio-v3.1.0-Setup.exe`):** Installiert im Benutzerverzeichnis — keine Administratorrechte nötig.
2. **Portable Edition (`PrivateShot-Studio-v3.1.0-Portable-win64.zip`):** Entpacken und `PrivateShot.exe` starten — dank `portable.mode` entstehen keinerlei Spuren in Registry oder `%APPDATA%`.
3. **Integrität prüfen:** Vor dem Start optional gegen `SHA256SUMS.txt` prüfen. *(Da das Zertifikat derzeit selbstsigniert ist, zeigt Windows SmartScreen beim ersten Start eine Standard-Warnung: „Weitere Informationen“ → „Trotzdem ausführen“.)*

---

## Die 11 Studio-Werkzeuge auf einen Blick

| Taste | Werkzeug | Zweck |
|---|---|---|
| `V` | **Auswahl / Transform** | Objekte verschieben, skalieren, Kurvenpunkte ziehen, `Entf` löschen, `Strg+D` duplizieren |
| `M` | **Datenschutz-Maske** | `Schwärzen` (`#000000`), `Pixelig`, `Weichzeichnen` (Blur) oder **`Smart-Fill`** (Hintergrundfarbe automatisch oder per Pipette) |
| `A` | **Pfeile & Linien** | Gerade, gebogene Bezier-Pfeile, Doppelpfeile, Linien & Callout-Pfeile mit Farbe, Stärke und Schatten |
| `R` | **Formen** | Rechteck, abgerundetes Rechteck, Ellipse, Spotlight (Rahmen oder Vollfläche) |
| `H` / `P` | **Marker & Stift** | Halbtransparenter Textmarker & geglätteter Freihand-Stift |
| `T` / `N` | **Text & Schritt-Badges** | Direkte Texteingabe im Bild & automatische Schritt-Nummern (`①`, `②`, `③`, …) für Anleitungen |
| `I` | **Pipette** | Live-**9×9-Pixel-Lupe** am Cursor mit exaktem `#RRGGBB` / `RGB(r,g,b)`-Wert & 1-Klick-Farbübernahme |
| `G` | **Farbeimer (Fill)** | Flächenfüllung (Flood-Fill mit Toleranz `0..64`) oder deckende Farb-Box mit Pipettenfarbe |
| `C` | **Zuschneiden (Crop)** | Non-destruktiver Bildausschnitt direkt vor dem Export |

**Weitere wichtige Tasten:** `Strg+Shift+S` (Aufnahme), `Strg+O` (Bilddatei öffnen), `Strg+Z` / `Strg+Y` (50 Schritte Undo/Redo), `F4` (6 Schutz-Ebenen + opt-in IP-Ebene für IPv4/IPv6-Literale), `F5` (Muster lernen), `F6` (Dark/Light & 5 Farbenblindheits-Profile), `F8` (Tasten, KI & Zero-PII Wissens-Hub), `F9` (Datei-Wächter für Bilder, PDFs, `.msg`, `.eml`), `F10` (Kopieren), `F11` (Schnell-PNG).

**Drei weitere Wege ins Bild (Wave 16):**
- **Bilddatei öffnen** über die Startseiten-Schaltfläche, „Mehr“ → „Bilddatei öffnen …“ (`Strg+O`), Drag & Drop oder als Startargument (`PrivateShot.exe bild.png`). PNG, JPEG, BMP, GIF, TIFF, WebP; EXIF-Ausrichtung wird angewandt, Transparenz über Weiß gelegt; Grenzen 12 000 px / 64 MP / 96 MB. Das Banner nennt nur den Dateinamen, nie den Pfad; geöffnet wird ausschließlich im RAM.
- **Fenster aufnehmen:** Im Aufnahme-Overlay nimmt ein **Klick ohne Ziehen** genau das Fenster unter dem Zeiger (Doppelklick = Monitor, `Enter` = alle Monitore). Minimierte, versteckte, „cloaked“ und klick-durchlässige Fenster sind kein Ziel; Fensterregionen werden respektiert, PrivateShot selbst nie getroffen.
- **Scrollbereich aufnehmen:** „Mehr“ → „Scrollbereich aufnehmen …“, Bereich ziehen, scrollen, mit **Fertig** übernehmen. Der Streifen wird pixelgenau gesetzt (mind. 25 % Überlappung, feste Kopf-/Fußzeilen einmal, bei nicht zuordenbaren Bildern nichts), endet bei 12 000 Zeilen / 64 MP und öffnet im Editor wie eine Datei — alles nur im RAM.

**Editor-Ansicht (Wave 17):** Mausrad über der Arbeitsfläche verschiebt senkrecht, Ziehen mit der **mittleren Maustaste** verschiebt frei; Zoom-Knöpfe bzw. `Strg`+Mausrad zoomen am Fokus (Zeiger bzw. Bildmitte), ohne den gesehenen Ausschnitt zu verlieren (Boden 10 %, Deckel 400 %). Der Maßstab-Knopf stellt das Einpassen wieder her; Streifen bis 12 000 Zeilen sind so an beiden Enden prüfbar (Versatz geklemmt, ≥ 1 Zeile sichtbar). Die **linke Taste bleibt jede Bearbeitungs-Geste**; Ansicht-Befehle erzeugen keinen Verlaufs-Eintrag und keine Bildkopie.

---

## Optionales LFM-3-Modell (`LiquidAI/d1-2B-ONNX`) — Nicht erforderlich!

**Wichtig:** PrivateShot funktioniert **vollständig ohne zusätzliches LLM**. Die fest eingebaute Offline-Engine (DistilBERT NER INT8 + Layout-MLP + 24D System-1) deckt Tabellen, Formulare, IBANs, E-Mails, Telefonnummern und Namen bereits lokal ab.

Wer optional den multimodalen zweiten Tiefenscan für schwierigen Fließtext aktivieren möchte:
- **Offizielle Quelle:** [`LiquidAI/d1-2B-ONNX`](https://huggingface.co/LiquidAI/d1-2B-ONNX) (~1,95 GB)
- **Lizenzhinweis:** Unterliegt der **LFM Open License v1.0** (kostenlose kommerzielle Nutzung unter 10 Mio. USD Jahresumsatz) und ist deshalb bewusst nicht im MIT-Paket enthalten.
- **Sicherer Download außerhalb der `.exe` (0 Netzwerk-DLLs bleiben gewahrt):**
  ```powershell
  powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\fetch_optional_lfm3.ps1
  ```
  Das Skript lädt ausschließlich von der offiziellen LiquidAI-Quelle, prüft alle gepinnten SHA-256-Prüfsummen und erzeugt die lokale Tokenizer-Tabelle (`lfm_bpe.bin`) automatisch im Modellordner.

---

## Ehrliche Grenzen & Mitwirken

- Automatisch erkannt wird **gedruckter Text** — keine Gesichter, Handschriften oder Stempel (dafür manuelle Maske `M` nutzen).
- Der Datei-Wächter (`F9`) prüft Bilder, PDFs (bis 50 Seiten, Export als abgeflachtes Bild-PDF ohne Textschicht), `.msg` und `.eml` — keine `.docx`/`.xlsx`/`.pptx` und keine Datei-Metadaten (EXIF).
- Fehler melden, Ideen teilen oder mitentwickeln: [**Issues**](https://github.com/Ralle1976/privateshot-studio/issues) · [**Discussions**](https://github.com/Ralle1976/privateshot-studio/discussions) · [**CONTRIBUTING.md**](CONTRIBUTING.md)
