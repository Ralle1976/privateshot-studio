# SPEC_WALL_SESSION — Funktionswand der Editor-Sitzung

Die zweite Wand des Produkts. `docs/SPEC_WALL.md` beschreibt, wie ein Bild in den Editor
kommt (öffnen, aufnehmen, auswählen); diese Wand hier beschreibt, was in der Sitzung danach
geschieht: mehrere Bilder, prüfen und vergleichen, verschieben, Hilfe, Sprache. Es gilt
dasselbe wie dort: **Verhalten** (was Nutzer sehen und tun), keine Implementierung; fertig ist
ein Block erst, wenn er in `docs/ACCEPTANCE_TESTS.md` nachweisbar grün ist. Die übergreifenden
Regeln der ersten Wand (RAM only, 0 Netzwerk-DLLs, keine Pfade nach außen, ein Editor eine
Kette) gelten hier unverändert.

Stand: Wave 23 (Spec-Stufe, 2026-12-29). Block G ist gebaut (Welle 22) und steht hier zum
ersten Mal auf einer Wand. Die Blöcke J, K, L und M sind festgeschrieben und **noch nicht
gebaut**; der Rahmenplan dafür steht in `docs/wave-23-privateshot-studio.md`.

---

## G. Ablage, Prüfdurchlauf, Vergleichsblick *(gebaut, Welle 22)*

### Ablage — mehrere Bilder in einer Sitzung
| Situation | Verhalten |
| --- | --- |
| Ein Bild ist in Arbeit, eine neue Aufnahme oder Datei kommt | das bisherige Bild wandert in die Ablage, das neue liegt im Editor |
| 0 oder 1 Platz | nichts ändert sich — kein Pixel der Arbeitsfläche bewegt sich |
| ab 2 Plätzen | 64-px-Leiste über der Statuszeile: Karten mit 96 × 44-Vorschau und Kurzzeile (Uhrzeit • Herkunft, kein Pfad), Markierung offen ▲ / entschieden ■, hervorgehobene aktive Karte, „×“ zum Schließen; rechts „RAM-Ablage: N/5 • X MB“ und **Alle nullen** |
| Ein neuer Platz passt nicht | es wird in fester Reihenfolge geräumt: zuerst der älteste bereits exportierte Platz, dann der älteste inaktive. Ein Einzelbild größer als das ganze Budget räumt alle anderen und läuft allein |

- Budget: `min(5 Plätze, 15 % freier Arbeitsspeicher, 256 MiB)`. Unter 512 MiB freiem
  Arbeitsspeicher gibt es einen Platz — das Verhalten von vorher (das alte Bild wird vor der
  Aufnahme genullt).
- Vorschaubilder entstehen **nur** aus dem gebrannten Stand: ungeschwärzte Personendaten
  stehen nie in einer Karte.
- Jedes Räumen, Schließen, „Alle nullen“ und das Programmende überschreiben beide Puffer
  eines Platzes mit `0x00` und prüfen das.
- Der Wechsel ist verlustfrei: Regionen, Annotationen, Zuschnitt, Verlauf und Ansicht gehören
  zum Platz. Ein Hintergrund-Tiefenscan wird vor dem Wechsel entkoppelt — sein Ergebnis landet
  nie im falschen Platz.
- Export: **Speichern** schließt den Platz nach dem Schreiben; **F10** und **F11** markieren
  den Platz als exportiert, er bleibt bis zum Nullen. Alle drei laufen durch das Export-Tor.
- Offene Prüfkästen eines **anderen** Platzes werden beim Wechsel nicht erfragt — nur der
  Export fragt. Die Karte zeigt sie (▲). Ein Sammel-Export existiert nicht (Erweiterungshaken
  B-10).

### Prüfdurchlauf und Vergleich
Tasten im Editor-Tab, kein Textfeld offen, kein Wächter-Reiter:

| Taste | Ergebnis |
| --- | --- |
| **Tab / Umschalt+Tab** | springt zum nächsten / vorigen offenen Prüfkasten (mit Umlauf) und holt ihn in den sichtbaren Ausschnitt |
| **Eingabe** | ein laufender Zuschnitt-Entwurf wird zuerst übernommen; sonst Prüfkasten: schwärzen, Verlaufsschritt, weiter zum nächsten — am Ende „✓ Alle Prüffälle entschieden“ |
| **Entf / Rücktaste** | zuerst eine gewählte Vektor-Annotation löschen; sonst Prüfkasten: als ungefährlich freigeben, Verlaufsschritt, weiter |
| **Leertaste (halten)** | Vergleichsblick: das ungeschwärzte Original mit roter Pille „⚠ ORIGINAL-VORSCHAU (ungeschwärzt) — Leertaste loslassen“ |
| **Esc** | hebt Fokus, Auswahl, Zuschnitt-Entwurf und Vergleichsblick auf |

- Der Vergleichsblick endet mit dem Loslassen, bei Fokusverlust, Fensterwechsel, `Esc` und vor
  jedem Export. Er schreibt keinen Verlauf und verändert nie die exportierten Pixel.
- Nach Rückgängig/Wiederholen wird der Prüfkasten-Fokus gegen die Liste geprüft (sonst kein
  Fokus).

### Schutz-Ebene
Zusätzliches Profil im `F4`-Menü: **Server-/Log-Analyse (Alle + IP)** — alle Ebenen plus
IP-Ebene. Die Vorgabe ab Werk bleibt „alle Ebenen ohne IP“.

### Bekannte Grenzen
- Ausgelagerte RAM-Seiten (`DESIGN.md`, Reihe T6) gelten für die Ablage genauso; „Alle nullen“
  direkt nach der Arbeit ist der empfohlene Weg.
- Der Vergleichsblick ist für jeden sichtbar, der den Bildschirm sieht — das schließt Block J.

---

## J. Vergleichsblick unter Bildschirmübertragung *(V1, festgeschrieben — noch nicht gebaut)*

### Warum
Der Vergleichsblick zeigt das Original absichtlich. Auf einem geteilten Bildschirm sahen
bisher alle Zuschauer mit: der Export war geschützt, der Blick nicht.

### Verhalten
- Solange der Vergleichsblick aktiv ist, ist das Hauptfenster von der Bildschirmübertragung
  und von Aufnahmen anderer Programme **ausgeschlossen**. Die Zuschauer sehen an seiner Stelle
  Schwarz oder das, was dahinter liegt.
- Mit dem Ende des Vergleichsblicks (Loslassen, Fokusverlust, Fensterwechsel, `Esc`, Export,
  Platzwechsel, Platz schließen, „Alle nullen“) kehrt das Fenster auf **demselben Weg** in den
  normalen Zustand. Es gibt keinen Zustand, in dem der Ausschluss bestehen bleibt.
- Die rote Pille sagt, was gilt: geschützt → „⚠ ORIGINAL-VORSCHAU — nur auf Ihrem Bildschirm —
  Leertaste loslassen“; nicht geschützt → „⚠ ORIGINAL-VORSCHAU (für Zuschauer sichtbar) —
  Leertaste loslassen“.
- Was gilt, entscheidet das **Rücklesen** (`GetWindowDisplayAffinity`) unmittelbar nach dem
  Setzen — nie eine Vermutung über die Windows-Version.

### Wie der Ausschluss gesetzt wird (zwei Befehle, ein Wert)
- Es gibt genau zwei Befehle: **Beginn** (Vergleich an) und **Ende** (Vergleich aus). Jeder setzt
  das Zeichen „Vergleich aktiv“, den Schutz und die Pille in einem Zug. Das Zeichen wird nirgends
  sonst gesetzt — auch nicht vom Selbsttest oder vom Renderer der Beweisbilder.
- Der Schutz ist **ein** Wert: `SetWindowDisplayAffinity` mit `WDA_EXCLUDEFROMCAPTURE`. Das
  Programm fragt keine Windows-Version ab und macht keinen zweiten Versuch. Nach der
  Beschreibung von Microsoft verhält sich der Wert auf Windows vor 10 2004 wie `WDA_MONITOR` —
  das Fenster erscheint dort in Übertragungen schwarz; auch dort sieht niemand das Original.
- **Schlägt der Aufruf fehl** (nach der Beschreibung vor allem, wenn das Fenster kein oberstes
  Fenster ist), ist der Blick nicht geschützt (Pille „für Zuschauer sichtbar“). Was gilt, sagt in
  jedem Fall das **Rücklesen** (`GetWindowDisplayAffinity`) unmittelbar nach dem Setzen.
- Aufgehoben wird über denselben Befehl mit `WDA_NONE`, auf jedem Weg, der den Vergleich
  beendet. **Das Aufheben hängt nicht vom Aufrufer ab:** Reicht der Aufrufer kein Fenster mit
  (Platzwechsel, Platz schließen, „Alle nullen“), nimmt der Befehl das Hauptfenster selbst.
  Sonst bliebe das Fenster nach dem Vergleich aus jeder Bildschirmfreigabe verschwunden.

### Bekannte Grenzen (bewusst akzeptiert; Hilfe und Release-Text nennen sie)
- Der Schutz gilt für die üblichen Wege: Bildschirmübertragung und Aufnahme durch andere
  Programme über die Windows-Zeichenfläche. Ein Programm, das Fensterinhalte auf anderem Weg
  ausliest (z. B. die Zeichnung des Fensters selbst anfordert), ein Prozess mit höheren
  Rechten oder eine Kamera vor dem Bildschirm sind nicht ausgeschlossen. Windows beschreibt
  die Funktion selbst ausdrücklich nicht als Sicherheitsgrenze.
- Er wirkt nur, solange Windows den Schreibtisch darstellt; auf den unterstützten
  Windows-Versionen ist das immer der Fall.
- Die öffentlichen Beweisbilder können den Ausschluss weder brechen noch beweisen: Der Renderer
  malt das Fenster in einen Speicher-DC und liest keinen Bildschirm. Der Beleg ist J5 (echter
  Bildschirm-Ausschnitt am echten Fenster) und der Spike S vor dem Bau
  (`docs/wave-23-privateshot-studio.md` §6.4 e).

---

## K. Im Editor mit der Tastatur verschieben *(V1, festgeschrieben — noch nicht gebaut)*

### Warum
Ein Streifen kann 12 000 Zeilen hoch sein. Wer kein Mausrad und keine mittlere Taste hat
(Tastatur, Touch, Bildschirmleser-Nutzer), kam bisher nur mit `Tab` von Prüfkasten zu
Prüfkasten — und nur, wo es Prüfkästen gab.

### Gesten
| Taste | Ergebnis |
| --- | --- |
| **Pfeiltasten** | die Ansicht um 44 px auf dem Bildschirm verschieben — genau eine Mausrad-Rastung (`Strg`: 440 px) |
| **Bild ↑ / Bild ↓** | eine Arbeitsflächen-Höhe nach oben / unten |
| **Pos1 / Ende** | zur ersten / letzten Bildzeile |

### Rangfolge der Tasten
Eine Taste hat genau einen Eigentümer. Von oben nach unten gewinnt die erste zutreffende Zeile:

1. Ein offenes Inline-Textfeld bekommt jede Taste.
2. Der Wächter-Reiter bekommt jede Taste.
3. Ein Zuschnitt-Entwurf: `Eingabe` übernimmt, `Esc` bricht ab (Block G).
4. **Eine gewählte Vektor-Annotation: die Pfeiltasten bewegen die Annotation** (1 px, `Strg`
   10 px) und schreiben einen Verlaufsschritt.
5. Sonst verschieben die Tasten aus der Tabelle die **Ansicht** (dieser Block).
6. Tab, Eingabe, Entf, Leertaste, Esc bleiben, wie Block G sie festlegt.

### Regeln
- Die Verschiebung läuft über denselben Befehl wie Mausrad und Mitteltaste (Erweiterungshaken
  B-1): kein Verlauf, keine Kopie, dieselbe Klemmung (mindestens eine Bildzeile bleibt
  sichtbar), der Einpass-Modus wird verlassen wie beim Rad.
- Ohne Bild tun die Tasten nichts.
- Ein gehaltener Prüfkasten-Fokus (Tab) bleibt beim Verschieben erhalten.

### Bekannte Grenzen (bewusst akzeptiert)
- Keine Tastaturwahl von Annotationen (die Auswahl bleibt Maus-Sache).
- `Umschalt`+Rad (waagerecht) bleibt Erweiterungshaken.

---

## L. F1 öffnet das Handbuch *(V1, festgeschrieben — noch nicht gebaut)*

### Verhalten
- **F1** im Hauptfenster öffnet das Handbuch — die seit Jahrzehnten übliche Bedeutung der
  Taste, auch bei ShareX und Greenshot. Heute öffnet F1 den Info-Dialog.
- Der Info-Dialog („Über PrivateShot“) bleibt an seinen heutigen Wegen: Klick auf die Marke in
  der Kopfzeile und auf der Startseite, Eintrag im Systemmenü, `ID_BTN_ABOUT`.
- Das Handbuch bleibt an seinen heutigen Wegen: Karte „Hilfe“ auf der Startseite, Eintrag im
  Menü „Ansicht ▾“ (ab jetzt mit der Angabe „F1“), Schaltfläche im Info-Dialog.
- In eigenen Dialogen (Info, Wissens-Hub, Hotkey) ändert sich nichts.

### Fehlerzustand
| Situation | Verhalten |
| --- | --- |
| Die Handbuchdatei fehlt neben dem Programm (unvollständige Installation, portables ZIP ohne die Datei) | die bestehende Meldung „… wurde nicht neben der Anwendung gefunden“; es öffnet sich kein Browser-Fenster, die Meldung nennt keinen Pfad — an allen Wegen, auch an `F1` |

### Bekannte Grenzen
- Das Handbuch öffnet sich im Standardbrowser wie bisher; eine Hilfe je Kontext (Taste direkt
  zum passenden Abschnitt) ist nicht geplant.

---

## M. Sprache der Oberfläche *(V1, festgeschrieben — noch nicht gebaut)*

### Verhalten
- Die Oberfläche gibt es auf Deutsch und Englisch. **Was im Bild steht, wird nie übersetzt**:
  Erkennung, Wortlisten und Regeln sind Inhalts-Vokabular, keine Oberfläche.
- Die Übersetzung kommt in einem Stück. Solange ein Bereich deutsch ist, bleibt alles deutsch
  — eine gemischte Sprache wird nicht ausgeliefert.
- Vorgabe: Steht `lang=` in der Einstellungsdatei, gilt sie. Fehlt die Zeile in einer
  vorhandenen Datei, bleibt es bei Deutsch — Bestandsnutzer erleben nach einem Update keine
  Überraschung. Gibt es noch keine Datei, folgt das Programm der Windows-Anzeigesprache
  (`de*` → Deutsch, sonst Englisch). Die Vorgabe hängt nur an diesen Angaben (Steht die Zeile
  in der Datei? Gibt es eine Datei? Welche Anzeigesprache?) und nirgends sonst; der Test prüft
  sie deshalb mit beiden Sprachen, unabhängig vom Rechner, auf dem er läuft.
- Wahl unter **„Ansicht ▾“ → „Sprache“** (Deutsch / English), sofort wirksam ohne Neustart,
  gespeichert als zusätzliche `lang=`-Zeile in der bestehenden Einstellungsdatei. Sprachdateien
  von der Platte werden nie geladen.
- **Die Zeile überlebt jedes spätere Speichern.** Die Einstellungsdatei entsteht bei jedem
  Speichern neu (Theme, Verzögerung, Hotkeys), deshalb schreibt das Programm die geltende
  Sprache jedes Mal mit — auch die aus der Anzeigesprache gefolgerte. Bliebe sie beim ersten
  Speichern weg, stünde beim nächsten Start eine Datei ohne `lang=` da, und ein englisches
  Windows wäre auf Deutsch.
- Der Installer fragt die Sprache auf seiner ersten Seite. Seine Antwort schreibt er als
  `lang=`-Zeile in dieselbe Datei, die das Programm zuerst liest (`privateshot_ui.cfg` im
  Installationsordner). Ist dort eine vorhanden, ist die Sprache vorbesetzt und weicht nur, wenn
  jemand eine andere Sprache wählt.

### Umfang
| Bereich | gehört zur Übersetzung |
| --- | --- |
| Startseite, Auswahl-Overlay, Monitor-Wähler, Verzögerung, Countdown | ja |
| Editor: Kopfzeile, Werkzeugnamen, Kontextleiste, Statuszeile, Seitenleiste, Ablage-Leiste | ja |
| Export-Texte und Export-Tor, Meldungen, Banner, Kurzmeldungen | ja |
| Datei-Wächter, Wissens-Hub, Lernen, Info-Dialog, Hotkey-Dialog | ja |
| Installer, Hilfe-Datei (Englisch als eigene Datei), README | ja |
| Erkennungs-Wortlisten, Muster, Diagnose-Ausgaben der Selbsttests | **nein** |

### Regeln
- Jede sichtbare Zeichenkette kommt aus **einem** Katalog mit Deutsch und Englisch nebeneinander
  im Quelltext. Ein Test schlägt an, wenn eine neue Zeichenkette direkt im Zeichen- oder
  Dialog-Code steht.
- Format-Platzhalter sind je Zeichenkette gleich (Test). Sobald es den Sprachschalter gibt,
  ist eine fehlende Übersetzung ein Fehler beim Build, kein stummer Rückfall. Vorher ist die
  Zahl der Einträge ohne Englisch eine Zahl, die nur sinken darf.
- Symbolzeichen (✓ ⚠ ▾ …) laufen weiterhin über die Zeichennaht der Welle 14.
- Zahlen in Oberflächentexten gehen durch eine Formatfunktion der Sprache (Dezimaltrennzeichen
  Komma im Deutschen, Punkt im Englischen). Einheiten (`px`, `MiB`, `%`) und Uhrzeiten bleiben,
  wie sie sind.
- Auch der Installer nimmt seine Texte aus dem Katalog; es gibt keine zweite Übersetzung und
  keine übersetzten Ressourcen.
- Kein Text ragt in sein Nachbarfeld: die Beweisbilder (Showcase, Aufnahme, Ablage) werden mit
  beiden Sprachen gerendert und verglichen; ein Layout-Test gehört zur Umsetzung.

### Bekannte Grenzen (bewusst akzeptiert)
- Mehr als zwei Sprachen sind nicht geplant.
- Die Texte der Erkennungs-Diagnose (Techniker-Ausgaben) bleiben deutsch.

---

## Übergreifende Regeln der Sitzung

1. **Jeder Platz ist eine Sitzung.** Bild, Vorschau, Regionen, Verlauf und Ansicht gehören zum
   Platz; nichts davon läuft in einen anderen Platz.
2. **Genullt, nicht freigegeben.** Jeder Puffer, der die Sitzung verlässt, wird mit `0x00`
   überschrieben und geprüft.
3. **Tasten haben genau einen Eigentümer.** Die Rangfolge in Block K gilt für jede neue Taste;
   sie wird in die Liste eingereiht, bevor sie gebaut wird.
4. **Kein neuer Exportweg.** Exportiert wird nur durch das Tor (`ResolveExportDoubts`).
5. **Oberflächentext ist kein Inhalt.** Was im Bild steht, wird erkannt und nie übersetzt; was
   das Programm sagt, kommt aus dem Katalog.
6. **Neue Zeilen der Einstellungsdatei gehören in Leser und Schreiber.** Die Datei wird bei
   jedem Speichern komplett neu geschrieben; eine Zeile, die nur gelesen wird, überlebt die
   nächste Einstellungsänderung nicht.
