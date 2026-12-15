# Oberfläche & Werkzeuge — Studio-Führung

PrivateShot Studio nutzt eine ruhige **4-Zonen-Studio-Oberfläche** in reinem Win32/GDI+ ohne Browser-Engine und ohne Netzwerk-Bibliotheken. Diese Seite erklärt alle sichtbaren Elemente und Werkzeuge im Detail.

---

## 1. Die 4 Zonen des Hauptfensters

1. **Kopfzeile (48 px, einzeilig):**
   - **Links:** Programmschild und Modus-Umschalter **Screenshot-Editor** | **Datei-Wächter** (mit Zähler offener Befunde).
   - **Mitte (im Editor):**
     - Aufnahmegruppe **Bereich** | **Monitor** | **Verzögerung (`3s ▾`)**
     - Verlauf **Rückgängig (`Strg+Z`)** | **Wiederholen (`Strg+Y`)**
     - Zoom **`-` | `100%` (Einpassen) | `+`**
   - **Rechts:**
     - Exportgruppe **Kopieren (`F10`)** | **Schnell-PNG (`F11`)** | **Speichern**
     - Konfigurationsgruppe **Schutz ▾ (`F4`)** | **Tasten & KI (`F8`)** | **Ansicht ▾**
2. **Kontext-Eigenschaftsleiste (38 px unter der Kopfzeile):**
   - Passt sich automatisch dem aktuell gewählten Werkzeug an: zeigt links die **aktive Farbe** (klickbar für den HSV/Hex/RGB-Farbwähler), einen **Schnell-Pipette (`I`)**-Button und dahinter die werkzeugspezifischen Pills (z. B. Masken-Stil, Pfeilform, Linienbreite, Deckkraft, Toleranz).
   - Ganz rechts: Toggle **Seitenleiste ein-/ausblenden**.
3. **Linke Werkzeugleiste (54 px, 11 Werkzeuge):**
   - Vektor-Symbole mit Ein-Tasten-Kurzbefehl und Hover-Tooltip.
4. **Rechte Studio-Seitenleiste (310 px, einklappbar) & Statusleiste (28 px):**
   - **Oben (*DSGVO-Schutz*):** Zählkarten für **Schwärzen (`■`)**, **Prüfen (`▲`)**, **Sicher (`○`)** sowie 6 Schnellaktionen: **Auto-Maske**, **Prüffälle**, **Vornamen**, **LFM-Scan**, **Muster lernen (`F5`)** und **RAM Wipe** (sofortiges Nullen im Speicher).
   - **Unten (*Ebenen*):** Filter **Alle** | **Masken** | **Vektor**; jede Ebene hat ein Auge (Sichtbarkeit für Annotationen/Prüfung) und ein Löschen-Symbol.
   - **Statusleiste:** Auflösung, aktueller Zoom, aktives Werkzeug, Live-Farbwert unter dem Zeiger (`#HEX` / `RGB`), Offline-Status (`0 Netzwerk-DLLs`), RAM-Status und aktiver Aufnahme-Hotkey.

---

## 2. Alle 11 Studio-Werkzeuge im Überblick

| Taste | Werkzeug | Funktion & Optionen in der Eigenschaftsleiste |
|---|---|---|
| **`V`** | **Auswahl & Verschieben** | Vorhandene Masken und Vektor-Annotationen anklicken, verschieben, an Griffen skalieren, mit **`Strg+D`** duplizieren oder mit **`Entf` / `Backspace`** löschen. |
| **`M`** | **Datenschutz-Maske** | Rechteck über sensible Bereiche ziehen. Rechtsklick-Ziehen markiert einen Bereich sicher als freigegeben. Vier Stile (`1`–`4`): **Schwärzen** (Vollfläche), **Pixelig**, **Blur** (Radius passt sich proportional der Box-Höhe an) und **Smart-Fill** (*Auto-Farbe* aus dem Rahmen oder *Pipetten-Farbe*). |
| **`A`** | **Pfeile & Linien** | 5 Stile: **Gerade**, **Gebogen** (Bezier-Griff nachträglich ziehbar), **Doppel**, **Linie**, **Callout**; Strichstärken `2 / 4 / 6 / 10 px` und optionaler **Schatten**. |
| **`R`** | **Formen & Spotlight** | **Rechteck**, **Rund**, **Ellipse**, **Spotlight** (dunkelt Umgebung leicht ab, hebt Fokus hervor); Option **Gefüllt** + Strichstärke `2–10 px`. |
| **`H`** | **Textmarker** | Halbtransparenter Marker in Strichstärken `8 / 14 / 20 px` und Deckkraft `40% / 75% / 100%`. |
| **`P`** | **Freihand-Stift** | Freie Skizzen und Einkreisungen (`2–10 px`, Deckkraft `40% / 75% / 100%`). |
| **`T`** | **Textbox** | Inline-Texteingabe (`Enter` bestätigt, `Esc` bricht ab); Schriftgrößen `16 / 22 / 30 pt` und Option **Hintergrund-Pill** für Kontrast auf unruhigem Grund. |
| **`N`** | **Schritt-Nummern** | Automatisch hochzählende Kreis-Marken **`① ② ③ …`** (`16 / 22 / 30 pt`) mit Button **Zähler zurücksetzen**. |
| **`I`** | **Pipette** | Zeigt eine Live-**9×9-Pixel-Lupe** neben dem Zeiger, misst `#HEX` & `RGB` live und übernimmt die Farbe per Klick in die letzten Swatches (inkl. **HEX kopieren**). |
| **`G`** | **Farbeimer** | **Flood-Fill** (4K-sichere iterative Scanline-Füllung ohne Stack-Overflow, Toleranz `8 / 20 / 36 / 54`, Deckkraft `40–100%`) oder **Flächen-Box**. |
| **`C`** | **Zuschneiden** | Nicht-destruktiver Zuschnitt-Rahmen (`Enter` oder *Zuschneiden anwenden* aktivieren; erst beim Export angewandt, `Zurücksetzen` stellt volles Bild wieder her). |

---

## 3. Navigation, Pan & Zoom im Editor

Für lange Scroll-Captures (bis 12.000 px Höhe) und feine Textprüfung:
- **Mausrad über dem Bild:** Verschiebt das Bild vertikal (über der Seitenleiste scrollt es die Ebenenliste; über der Timer-Pille ändert es die Verzögerungssekunden).
- **Mittlere Maustaste ziehen:** Verschiebt das Bild frei in beide Achsen.
- **`Strg` + Mausrad (oder `-` / `+`):** Zoomt zwischen **10 % und 400 %** — der Bildpunkt unter dem Zeiger (bzw. der Bildmitte) bleibt dabei an derselben Bildschirmstelle fixiert.
- **Klick auf Prozentanzeige (z. B. `42%`):** Stellt den Einpass-Modus mit Versatz `(0, 0)` wieder her. Bei extrem langen Streifen (über ~6.500 px) öffnet die Übersicht automatisch bei **10 %** an der ersten Bildzeile oben.
- **Schutz gegen Verlieren:** Der Versatz wird automatisch so geklemmt, dass immer mindestens eine Bildzeile und eine Bildspalte in der Arbeitsfläche sichtbar bleiben. Pan & Zoom erzeugen keinen Undo-Verlaufsschritt.

---

## 4. Farbenblindheit (CVD) & Barrierefreiheit

Über **Ansicht ▾** (oder `F6`) stehen neben **Business Hell** und **Business Graphit (Dunkel)** fünf geprüfte Paletten bereit — jede kombiniert Farbe eindeutig mit **Formsymbol + Linientyp** (`■` + Diagonal-Schraffur = Schwärzen, `▲` + gestrichelt = Prüfen, `○` + gepunktet = Sicher):
- **Standard** (Rot / Ocker / Grün)
- **Protanopie / Rot-Schwäche** (Saphirblau / Goldgelb / Schiefer)
- **Deuteranopie / Grün-Schwäche** (Okabe-Ito Zinnober / Kobaltblau / Grau)
- **Tritanopie / Blau-Gelb-Schwäche** (Karminrot / Tief-Petrol / Graphit)
- **Monochrom / Hochkontrast** (reine Kontraststufen + Schraffur/Muster)

---

## 5. Multi-Capture RAM-Ablage (Session-Tray), Rapid-Doubt-Review & Hold-to-Compare

Seit Wave 22 hält PrivateShot Studio mehrere Screenshots einer Arbeitssitzung verlustfrei und ohne Datenträger-Spuren im Arbeitsspeicher:

- **Kein Clutter bei 0 oder 1 Aufnahme (`0 px`):** Solange höchstens eine Aufnahme geöffnet ist, bleibt der untere Filmstreifen komplett ausgeblendet — Canvas-Fläche, Scrollbars und Statusleiste ändern sich um kein Pixel.
- **Dynamischer Filmstreifen ab 2 Aufnahmen (`64 px`):** Zeigt je Slot ein **streng aus der bereits gebrannten Vorschau erzeugtes Thumbnail** (`96×44 px`, niemals Roh-PII), Zeitstempel + Herkunftskürzel, `■` / `▲` / `✓`-Statusabzeichen, ein Einzel-Schließen-`×` sowie rechts den Live-Zähler (`RAM: N/5 • X MB`) und den Sofort-Löschbutton **`Alle nullen`**.
- **Dynamisches RAM-Budget (`GlobalMemoryStatusEx`):** Begrenzt auf maximal **5 Slots** und höchstens das Minimum aus **256 MiB** oder **15 % des aktuell freien physischen RAMs**. Sinkt `ullAvailPhys` unter **512 MiB** (oder sprengt ein großes 64-MP-Scrollbild das Budget), schaltet PrivateShot automatisch in den klassischen 1-Slot-Modus mit sofortiger `0x00`-Nullung zurück. Bei Slot-Verdrängung (zuerst älteste bereits exportierte Slots), `×`, Export oder Programmende werden sowohl `raw_bgra` als auch `thumb_bgra` per `RtlSecureZeroMemory` genullt.
- **Tastatur-geführter Rapid-Doubt-Review (`Tab` / `Shift+Tab`, `Enter`, `Entf`):** `Tab` springt im Editor mit Cyan-Fokusrahmen und kompakter Aktionspille (`Enter: Schwärzen | Entf: Frei`) gezielt zum nächsten gelben `▲ REVIEW`-Prüffall und zentriert ihn im Zoom-Viewport; `Enter` schwärzt ihn (außer bei aktivem `Crop`-Entwurf) und `Entf` / `Backspace` gibt ihn als `SAFE` frei (sofern keine Vektor-Annotation ausgewählt ist).
- **Hold-to-Compare (`Leertaste` halten):** Zeigt während des Haltens temporär das ungeschwärzte Original im Canvas gemeinsam mit der roten Warnpille `⚠ ORIGINAL-VORSCHAU (ungeschwärzt) — Leertaste loslassen`; Loslassen, Fokusverlust, `Esc` und jeder Exportpfad beenden die Vorschau sofort.
