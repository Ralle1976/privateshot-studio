# SPEC_WALL — Funktionswand der Aufnahme- & Öffnen-Workflows

Diese Datei ist die verbindliche Verhaltensbeschreibung für die Workflows, die ein Bild in den
Editor bringen. Sie beschreibt **Verhalten** (was Nutzer sehen und tun), keine Implementierung.
`ROADMAP.md` ist der Rahmenplan (Vision, Non-Goals, Meilensteine); diese Wand hier hängt die
einzelnen Fach-Features daran auf. Jedes Feature gilt erst als fertig, wenn der zugehörige
Block in `docs/ACCEPTANCE_TESTS.md` nachweisbar grün ist.

Referenzprodukte für den Vergleich sind ShareX und Greenshot (Datenschutz-Edition als
PrivatShot-eigener Anspruch: alles bleibt im RAM, nichts wird geschrieben). Beschrieben wird
ausschließlich öffentlich sichtbares Verhalten.

Stand: Wave 17. Die Editor-Anzeige (Block D) und die zweite Token-Lesung (Block E) sind die
durch die Wave-17-Blaupause (`DESIGN.md`, `docs/wave-17-privateshot-studio.md`) festgelegten
Kernfunktionen der nächsten Umsetzungswelle. Ältere Module (Bereichsaufnahme, Monitor-Wähler,
Timer, Export) beschreibt diese Wand nicht nachträglich; sie werden ergänzt, sobald sie das
nächste Mal angefasst werden.

---

## A. Bilddatei öffnen

### Einstiege
| Einstieg | Erwartung |
| --- | --- |
| Startseite, flache Schaltfläche **„Bilddatei öffnen …“** (2. Reihe, links) | öffnet den Systemdialog |
| **„Mehr“-Menü → „Bilddatei öffnen … Strg+O“** | öffnet den Systemdialog |
| **Strg+O** im Editor | öffnet den Systemdialog |
| **Drag & Drop** einer Bilddatei auf das Hauptfenster | öffnet die Datei ohne Dialog |
| Datei als Startargument (`PrivateShot.exe "bild.png"` oder `--open-image bild.png`) | öffnet die Datei nach dem Start |

### Formate und Grenzen
- Unterstützt: PNG, JPEG, BMP, GIF, TIFF, WebP (je erste Seite / erstes Bild).
- Grenzen: höchstens 12 000 Pixel pro Seite, höchstens 64 Megapixel insgesamt, höchstens 96 MB
  pro Datei. Größeres wird abgelehnt, mit einer Meldung, die den Grund nennt.
- EXIF-Ausrichtung (Ausrichtungs-Tag 1–8) wird angewandt: ein Handy-Foto steht aufrecht.
- Transparente Pixel werden über Weiß gelegt; das Editor-Format bleibt opak (Alpha = 255).

### Verhalten nach dem Öffnen
1. Das Bild liegt ausschließlich im RAM. Es durchläuft dieselbe Kette wie eine Aufnahme:
   Schnellscan → Vorschlagsboxen → aktive Schutz-Ebene → optionaler Tiefenscan.
2. Das Banner nennt **nur den Dateinamen** („Datei geöffnet: ‚name.png‘ — Rahmen
   prüfen/anpassen.“), nie den Pfad.
3. Ausstehende Lernkorrekturen am bisherigen Bild werden vor dem Ersetzen übernommen — so wie
   vor einer neuen Aufnahme auch.
4. Die automatische Zone-Maske für Taskleiste/Adresszeile ist aus (keine 1:1-Abbildung des
   Bildschirms).

### Fehlerzustände
| Situation | Verhalten |
| --- | --- |
| Abbruch im Dialog | nichts ändert sich |
| Dateityp nicht unterstützt | Meldung mit der Liste der unterstützten Typen |
| leer, zu groß, über den Grenzen | Meldung nennt die Grenze |
| nicht lesbar / beschädigt | Meldung „Bild konnte nicht dekodiert werden …“ |

In jedem Fehlerfall behält der Editor sein bisheriges Bild mitsamt aller Markierungen.

### Datenschutz
- Kein Schreibzugriff: Öffnen legt keine Datei an und verändert die Quelle nicht.
- Keine „Zuletzt verwendet“-Spur: die Datei wird nicht der Windows-Liste „Zuletzt verwendet“
  hinzugefügt, und das Programm führt keine Liste zuletzt geöffneter Dateien.
- Der Pfad erscheint in keinem Banner, keinem Log, keiner Statuszeile.
- Dateibytes und das ersetzte Bild werden vor dem Freigeben mit `0x00` überschrieben und
  geprüft (`SecureZeroAndVerify`).
- Speichern läuft über das bestehende Export-Gate (offene Prüfkästen werden erfragt).

---

## B. Fenster aufnehmen

### Einstieg
Kein eigener Modus. Jede Bereichsaufnahme (Hotkey, Startkarte, Timer, Edge-Slider) kennt im
Auswahl-Overlay diese Gesten:

| Geste | Ergebnis |
| --- | --- |
| **Ziehen** | freier Bereich (unverändert) |
| **Klick ohne Ziehen** | genau das Fenster unter dem Zeiger |
| **Doppelklick** | ganzer Monitor unter dem Zeiger (unverändert) |
| **Enter / Leertaste** | alle Monitore (unverändert) |
| **Esc / Rechtsklick** | Abbruch, Overlay-Puffer wird genullt (unverändert) |

### Trefferregel
Gemeint ist das Fenster, das ein Klick an dieser Stelle treffen würde:
- das oberste **sichtbare** Fenster in Z-Ordnung,
- nicht minimiert, nicht „cloaked“ (z. B. auf einem anderen virtuellen Desktop),
- nicht klick-durchlässig,
- Fenster mit Fensterbereich (Region) zählt nur innerhalb seiner Region.
- Fenster von PrivateShot selbst (das Overlay) sind nie das Ziel.
- Zeigt der Zeiger auf den Desktop-Hintergrund, ist das Ziel der ganze Monitor.

Beim Überfahren mit der Zeiger wird das Ziel sofort sichtbar: der Ausschnitt wird aus dem
eingefrorenen Vollbild unverdunkelt gezeigt und mit einem Rahmen markiert. **Was beim Klick
erzeugt wird, ist genau das, was der Rahmen zeigt.**

### Grenzen und Ausrichtung
- Die Grenzen sind die sichtbaren Fensterrahmen (DWM-Rahmen ohne Unsichtbaren Rand), auf den
  virtuellen Desktop beschnitten. Ein maximiertes Fenster ergibt exakt den Monitor.
- Die Pixel stammen aus der Aufnahme, die **vor** dem Einblenden des Overlays entsteht — das
  Overlay selbst kommt nie ins Bild.
- Das Ergebnis läuft durch dieselbe Übernahme wie ein Bereich (Bildschirm-Ursprung bleibt
  erhalten; die automatische Zone-Maske bleibt funktionsfähig).

### Bekannte Grenzen (bewusst akzeptiert)
- Abgerundete Ecken (Windows 11): bis zu 8 Pixel dessen, was hinter dem Fenster liegt, stehen
  in den Ecken mit im Bild. Lesbarer Inhalt passt dort nicht hinein.
- Kontextmenüs anderer Programme schließen sich, sobald das Overlay den Vordergrund nimmt.
  Für Menüs bleibt der Timer (bestehende Funktion) der Weg.
- Ein Fenster aus einer anderen Sitzung/einem anderen virtuellen Desktop wird nicht als Ziel
  angeboten.

---

## C. Scrollbereich aufnehmen

### Ablauf
1. **Einstieg:** „Mehr“-Menü → **„Scrollbereich aufnehmen …“**.
2. **Bereich wählen:** das bekannte Auswahl-Overlay erscheint. Die Nutzer ziehen den Bereich
   auf, in dem gescrollt wird (ohne Bildlaufleisten, ohne feststehende Kopf-/Fußzeilen, wenn
   möglich).
3. **Scrollen:** Overlay verschwindet, ein 3-Pixel-Rahmen markiert den Bereich (im Inneren
   klick-durchlässig), direkt daneben eine Status-Leiste mit „Scrollen … erfasst: N px“ und den
   Schaltflächen **Fertig** und **Abbrechen**. Die Nutzer scrollen im markierten Bereich
   normal (Mausrad, Bildlaufleiste, Tasten).
4. **Fertig:** das zusammengesetzte Bild öffnet im Editor wie eine geöffnete Datei.

### Steuerung
| Aktion | Bedeutung |
| --- | --- |
| Schaltfläche **Fertig** | übernehmen |
| **Esc**, während der Zeiger im markierten Bereich steht | übernehmen |
| Schaltfläche **Abbrechen** | verwerfen, alles wird genullt |

### Setz-Regeln (pro Bildwechsel)
- Nur senkrechtes Scrollen. Zwei aufeinanderfolgende Bilder werden über ihre
  Zeilen-Signaturen zur Deckung gebracht; die Verschiebung wird pixelgenau nachgeprüft.
- Mindestens 25 % des Bildes müssen sich mit dem Ende des bisherigen Streifens überlappen.
- Nach unten gescrollt: neue Zeilen kommen unten an. Nach oben gescrollt: oben.
- Feststehende Kopf- und Fußzeilen werden als unverändert erkannt: sie stehen nicht
  wiederholt im Streifen, und der Streifen beginnt und endet mit Inhalt.
- Nicht zuordenbar (zu weit gescrollt, Inhalt geändert): **nichts** wird gesetzt. Die
  Status-Leiste zeigt „Zu schnell gescrollt — etwas zurückscrollen“, bis die Überlappung wieder
  stimmt; danach geht es nahtlos weiter.
- Ende bei 12 000 Zeilen oder 64 Megapixel: die Aufnahme endet von selbst, das Banner im
  Editor weist darauf hin.

### Bekannte Grenzen (bewusst akzeptiert)
- Waagerechtes Scrollen wird nicht gesetzt.
- Füllt eine einheitliche Fläche (ohne jedes Merkmal) das ganze Bild, ist die Scrollweite nicht
  messbar: diese Bilder werden übersprungen, der Streifen wächst dann nicht. Große leere
  Zwischenräume (etwa zwischen zwei PDF-Seiten) können dadurch kürzer ausfallen.
- Periodisch wiederholender Inhalt (identische Tabellenzeilen ohne jeden Unterschied) kann
  eine Periode doppelt oder gar nicht enthalten.
- Animierter Inhalt (Videos, blinkende Textmarker) kann die Nachprüfung verschlechtern; die
  Toleranz ist 95 % gleiche Pixel.

### Datenschutz
- Alle Einzelbilder und der Streifen liegen nur im RAM und werden am Ende genullt — auch bei
  Abbruch und bei Fenstern, die während der Aufnahme erscheinen.
- Es wird nichts geschrieben.

---

## D. Im Editor verschieben und zoomen

### Warum
Der Nutzer soll jede Schwärzung prüfen, bevor er speichert. Ein Streifen, der höher als die
Arbeitsfläche ist (Fenster 1280 × 800: über 6 240 Zeilen mit Banner, über 6 500 ohne), wird
beim Einpassen größer als die Fläche gezeichnet — seine Enden sind unerreichbar. Die
Scroll-Aufnahme setzt bis 12 000 Zeilen. Die Herleitung der Zahlen steht in `DESIGN.md` §1.

### Gesten
| Geste | Ergebnis |
| --- | --- |
| **Mausrad über der Arbeitsfläche** | das Bild verschiebt sich senkrecht (über der Seitenleiste und der Verzögerungspille bleibt das bisherige Verhalten) |
| **Ziehen mit gehaltener mittlerer Taste über dem Bild** | frei verschieben, beide Achsen |
| **Zoom-Knöpfe** | zoomen; der gesehene Ausschnitt bleibt stehen |
| **Maßstab-Knopf** (die Prozent-Anzeige zwischen „−" und „+", bestehend) | zurück zur Übersicht: Versatz (0, 0) und Einpass-Modus wiederherstellen |

**Die linke Taste bleibt Bearbeitung.** Sie behält jede bestehende Geste unverändert: eine
Schwärzungs-Region neu aufziehen, ziehen und an den Kanten vergrößern (Standard-Werkzeug),
eine Ebene bewegen und vergrößern (Werkzeug „Auswählen"), Stift, Textmarker, Freistich,
Zuschnitt, Farb-Pipette. Verschieben läuft nie über die linke Taste — die Schwärzung ist das
Produkt; Verschieben ist ein eigener Eingang (Rad, mittlere Taste) am selben Befehl.

### Regeln
- Beim Öffnen steht ein Bild, das einpasst, mittig (Versatz 0). Ist es höher als die
  Arbeitsfläche beim Maßstab 10 % (Einpass läge darunter — Streifen über 6 500 Zeilen), steht
  es mit Maßstab 10 % und Versatz (0, 0) so, dass die erste Bildzeile oben sichtbar ist:
  der Prüfdurchgang beginnt oben, der Rest wird durch Verschieben erreicht.
- Der Maßstab hat die Untergrenze 10 %. Weiter verkleinern geht nicht — verschoben wird stattdessen.
- Zoom hält den gesehenen Ausschnitt fest: der Punkt unter dem Fokus (Zeiger über der
  Arbeitsfläche, sonst Bildmitte) bleibt an derselben Bildschirmstelle.
- Verschieben kann das Bild nicht verlieren: der Versatz wird geklemmt, mindestens eine
  Bildzeile bleibt in der Arbeitsfläche sichtbar.
- Verschieben kopiert das Bild nicht: die Zeichenlage wird übersetzt, es entsteht keine zweite Bitmap.
- Verschieben und Zoomen erzeugen keinen Verlaufs-Eintrag; der Verlauf zählt nur Bildinhalte
  (Regionen, Ebenen, Zuschnitt).
- Nach einer Fenstergrößen-Änderung gilt dieselbe Regel wie beim Öffnen: im Einpass-Modus wird
  neu eingepasst, bei ausdrücklichem Maßstab bleibt der Maßstab; der Versatz wird geklemmt.
- Nach einem Bannerwechsel gilt der Einpass-Zustand nur im Einpass-Modus (dort ist Versatz 0 —
  Wellen-16-Regel); eine einmal ausdrücklich verschobene Ansicht bleibt bestehen, geklemmt.
- Das Bild verdeckt nie das Banner oder die Knöpfe des Datei-Wächters (Wellen-16-Regel bleibt).

### Bekannte Grenzen (bis entschieden)
- Tastatur-Verschiebung (Pfeiltasten, Bild auf/ab), `Strg`+Rad-Zoom und `Umschalt`+Rad
  (waagerecht) sind Erweiterungshaken (B-1), kein Umfang dieser Stufe.
- Der 26-px-Neuanpass, wenn ein Banner erscheint oder verschwindet, bleibt — die
  Eigentümer-Entscheidung über die immer freie Zeile steht aus; der Blueprint-Default ist
  „bei Bedarf" (`DESIGN.md` §1).

---

## E. Zweite Lesung der Token-Box (Dateinamen, Fallback-Zweig)

### Verhalten (Schutz-Versprechen)
Ein Dateilisten-Eintrag, dessen Namensbestandteil die Texterkennung zerstört hat
(z. B. `Bewerbung_Anna-Lena_Fuchs.pdf` als `Baverbung/nna-Lena_Fuchs.pdf` gelesen), wird
trotzdem geschwärzt: die Box wird zwischen ihren gemessenen Trennbalken **isoliert ein zweites
Mal gelesen** — eigener Hintergrund, eigene Grundlinie, einmal in eigener und einmal in
doppelter Größe — und die unveränderte Dateinamen-Regel läuft über diese Lesungen. Das gilt
für den Fallback-Zweig der Erkennung; das Windows-OCR-Frontend hat die Lücke nicht (CI-Lauf 62:
2/2 mit Tinte entfernt).

### Regeln
- Die Seitenlesung bleibt, wo die isolierte Lesung sie bestätigt. Ein Dokumentwort
  (etwa `Vertrieb_Q4_2026.xlsx`) wird dadurch nie zum Namen: nur wo die isolierte Lesung der
  Seitenlesung widerspricht, entscheiden die weiteren Lesungen.
- Nicht beweisbar gezeichnete Grenzen werden fail-safe über das ganze Wort geschwärzt
  (bestehende Regel bleibt unverändert).
- Die isolierte Lesung ist ein Schritt der Inferenz-Kette, den künftige Regeln ebenfalls
  aufrufen können (Erweiterungshaken B-3).

### Bekannte Grenzen
- Geschlossen ist das Verhalten erst mit einem Engine-Lauf auf Windows (vorgewählter
  Fallback): S18 `entfernt=2`, `rest=0`, 0 Fehlalarme; keine andere Szene gewinnt eine Region.

---

## Übergreifende Regeln (PrivateShot-Edition)

1. **RAM only.** Keiner dieser Workflows schreibt eine Datei, außer über das bestehende
   Export-Gate.
2. **0 Netzwerk-DLLs.** Kein Workflow lädt eine Netzwerkbibliothek; der PE-Import-Tabelle-Check
   bleibt der Nachweis.
3. **Keine Pfade nach außen.** Dateinamen ja, Pfade nein — nicht im Banner, nicht im Log.
4. **Ein Editor, eine Kette.** Ob Aufnahme, Datei oder Scrollbild: immer dieselbe Übernahme
   (Scan → Boxen → Schutz-Ebene → Export-Gate).
