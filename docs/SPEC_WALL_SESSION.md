# SPEC_WALL_SESSION — Funktionswand der Editor-Sitzung

Die zweite Wand des Produkts. `docs/SPEC_WALL.md` beschreibt, wie ein Bild in den Editor
kommt (öffnen, aufnehmen, auswählen); diese Wand hier beschreibt, was in der Sitzung danach
geschieht: mehrere Bilder, prüfen und vergleichen, verschieben, Hilfe, Sprache. Es gilt
dasselbe wie dort: **Verhalten** (was Nutzer sehen und tun), keine Implementierung; fertig ist
ein Block erst, wenn er in `docs/ACCEPTANCE_TESTS.md` nachweisbar grün ist. Die übergreifenden
Regeln der ersten Wand (RAM only, 0 Netzwerk-DLLs, keine Pfade nach außen, ein Editor eine
Kette) gelten hier unverändert.

Stand: Wave 24 (2027-01-01). Block G ist gebaut (Welle 22) und steht hier seit der Welle 23.
Gebaut sind weiter I (A5a), L (A3) und N bis auf N4 (A8); bei M laufen der Katalog und seine
Wächter, der Sprachschalter ist nicht gebaut (A7c). Die Blöcke J und K sowie N4 sind
festgeschrieben und **noch nicht gebaut**; der Rahmenplan steht in
`docs/wave-23-privateshot-studio.md`, das Protokoll der Umsetzung in
`docs/wave-23a-privateshot-studio.md`, die Nachlese vom 2027-01-01 in
`docs/wave-24-privateshot-studio.md`. Was der Datei-Wächter urteilt und schreibt, steht auf der
dritten Wand: `docs/SPEC_WALL_GUARD.md`.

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

## L. F1 öffnet das Handbuch *(V1, gebaut — A3)*

### Verhalten
- **F1** im Hauptfenster öffnet das Handbuch — die seit Jahrzehnten übliche Bedeutung der
  Taste, auch bei ShareX und Greenshot. Bis zur Umsetzung (A3) öffnete `F1` den Info-Dialog.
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

## M. Sprache der Oberfläche *(V1, festgeschrieben — Katalog und Wächter laufen, der Sprachschalter ist nicht gebaut)*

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

## N. Betriebsgrenzen der Sitzung *(V1, gebaut bis auf N4 — A8)*

### Warum
Der bisherige Umfang beschreibt die Sitzung am ruhigen Schreibtisch. Ein feindlicher
Enterprise-Käufer fragt zuerst die Ränder ab: Was geschieht bei Sitzungssperre, Monitorwechsel,
zweiter Instanz, erhöhtem Start — und wer darf die Diagnose-Pipe lesen? Dieser Block legt die
Antworten fest, bevor Code entsteht. Er stammt aus dem Stage-2-Gegenaudit der Welle 23
(`docs/wave-23-review-privateshot-studio.md`, Teil 3).

### Verhalten
| Situation | Verhalten |
| --- | --- |
| Programmstart mit erhöhten Rechten („als Administrator") | startet nicht: Meldung, Programm endet (Exit-Code 3). Entscheidend ist das Token des Prozesses: Auch ein Konto, das stets erhöht läuft (eingebauter Administrator, abgeschaltete UAC), wird abgelehnt. PrivateShot braucht keine Adminrechte (Nutzer-Installer, portables ZIP); Drag & Drop in erhöhte Fenster blockiert Windows ohnehin |
| Sitzung wird gesperrt, abgemeldet, RDP getrennt oder in Standby versetzt | laufende Aufnahmen enden, und nichts geht aus ihnen hervor: Das Overlay bricht über den Weg ab, den auch `Esc` nimmt; die Scroll-Aufnahme wird verworfen — `Esc` nähme ihren Streifen mit in den Editor. Genullt und geprüft werden die Bildpuffer der Aufnahme (abgedunkelte Bildschirmkopie, Streifen, zuletzt gelesener Rahmen); ein offenes Bild im Editor und die Ablage bleiben. Nach dem Fortsetzen wird nichts fortgesetzt: keine angefangene Aufnahme, kein Vergleichsblick, kein offener Spann. *(Befund 2026-12-29: „alle Puffer genullt" und „dieselben Wege wie `Esc`" stimmten für zwei Dinge nicht — genullt werden nur die Puffer der Aufnahme, und die Scroll-Aufnahme endet hier ohne ihren Streifen.)* |
| Monitor wechselt oder DPI ändert sich, während das Auswahl-Overlay oder eine Scroll-Aufnahme läuft | die Aufnahme endet wie in der Zeile darüber (Overlay wie `Esc`, Scroll-Aufnahme ohne Streifen) und nullt die Bildpuffer der Aufnahme |
| Monitor wechselt oder DPI ändert sich im Editor | die Ansicht wird geklemmt (mindestens eine Bildzeile sichtbar, wie Block D), der Einpass-Modus rechnet neu; die Ablage bleibt |
| Monitor wechselt mit gespeicherter letzter Region | dieselbe Klemm-Regel wie Block H (≥ 50 % Fläche, ≥ 2 × 2 px) |
| Zweite Instanz startet (dieselbe Windows-Sitzung) | die zweite Instanz zeigt eine Meldung und endet (Exit-Code 4). Es zählt die Sitzung, nicht das Konto. Hotkeys und die Einstellungsdatei haben genau einen Eigentümer |
| Die Einstellungsdatei fehlt, ist beschädigt oder enthält unplausible Werte | ein Wert außerhalb seiner Grenze kostet sein Feld die Vorgabe; ein Wert, der sich nicht lesen lässt, beendet das Lesen, und die Felder von dort an behalten die Vorgabe. Was davor gelesen wurde, bleibt (heutiges Verhalten, jetzt Wandtext); die Datei wird erst beim nächsten Speichern neu geschrieben |
| Das Programm wird beim Schreiben der Einstellungsdatei beendet | das Schreiben ist atomar: es überlebt entweder die alte oder die neue Datei — nie eine halbe |
| Ein fremdes oder verändertes Lernpaket wird importiert | es wird abgelehnt: der eine Validator des Programms hält es an (Angaben der lokalen Schicht, Hash-Fingerabdrücke, `@`, absolute Pfade, Werte außerhalb ihrer Grenzen, unbekannte Felder, fremder Formatname) — Meldung, kein Schreiben: die Lerndatei bleibt, Byte für Byte, wie sie war. Die Zusammenführung läuft nur über die bestehenden Wege (§6.4 g des Protokolls). *(Befund 2026-12-29: die Zeile nannte zwei Dinge, die es nicht gibt — eine maschinengebundene Entschlüsselung und eine Prüfung an einer Prüfsumme. Das Lernpaket ist Klartext ohne Prüfsumme; die Bindung an Benutzer und Rechner (DPAPI) gilt nur für die lokale Lerndatei. Abgelehnt und nicht geschrieben hat die Engine schon zuvor — gemessen war es an dem Weg nicht, den der Dialog und der Schalter nehmen. Mit N8 misst der Selbsttest `--test-knowledge-pack` genau dort: sieben abgelehnte Pakete, nach jedem die Lerndatei zurückgelesen und jedes Feld der Zahlen verglichen, mit einer Kontrolle davor, die beweist, dass dieser Weg schreibt.)* *(Befund 2026-12-30, Abnahme der Welle: die Zeile endete hier mit einer Grenze — ein gültiges Paket, dessen Speichern scheitert, sei im Speicher übernommen, während der Dialog eine Ablehnung meldet. So war es am Code: die Zusammenführung stand, die Lerndatei nicht. Jetzt nimmt der Import in diesem Fall alles zurück, was er verschoben hat — vierzehn Größen; die Liste hält ein Test gegen die Zusammenführung —, und meldet „nichts geändert". Der Selbsttest misst es als achtes abgelehntes Paket, mit beiden Orten eines Speicherns auf einen Ordner ohne Blatt gesetzt, damit der Fehlversuch kein Profil eines Benutzers schreibt. Das Speichern der Lerndatei selbst geht seitdem über eine Datei daneben, die in einem Schritt an die Stelle der alten tritt: ein Abbruch mitten im Schreiben lässt die alte Datei, nie eine halbe. Bleibt als Grenze: ein Lernschritt — kein Paket —, dessen Speichern scheitert, hält das Gelernte im Arbeitsspeicher, für diese Sitzung; die Meldung der Schaltfläche sagt es nicht.)* *(Dritte Lesart, 2026-12-30, Stufe 4 der Abnahme: der achte Fall steht jetzt härter — unter einem sandboxed `%APPDATA%` liegt ein echtes Profil eines Benutzers, und `PRIVATESHOT_HEURISTICS_PATH` nennt einen Ordner, an den kein neues Profil hin kann. Am Code gefunden: `SaveHeuristics()` fiel auch für ein Profil, das die Variable nannte, auf `%APPDATA%` zurück — dabei ist die Variable das Mittel, mit dem Selbsttest, Bench und Diagnose sich von dem Profil des Benutzers fernhalten. Der Rückfall gilt seither nur für das Profil, das das Programm selbst gewählt hat; N10 in der Abnahme.)* |
| Ein anderer Benutzer oder ein ferner Rechner verbindet sich zur Diagnose-Pipe | wird abgewiesen. Jede Antwort hält der Server vor dem Verlassen des Prozesses an eine Sperrliste (Felder mit erkanntem Text oder Grund, Pfad- und Bildfelder, Laufwerkspfade, Wege zu einer Freigabe — mit zwei Rückstrichen oder zwei Schrägstrichen, stehend oder escapet —, Bildsignaturen). Was herauskommt, sind Zustands- und Messwerte: Koordinaten, Vertrauenswerte, Zähler, die Blattnamen von Dateien und beobachteten Ordnern, der Name der Pipe — kein OCR-Text, keine Bilder, kein Weg zu einer Datei. Die Pipe ist opt-in. *(Befund 2026-12-29: diese Zeile nannte das „heutigen Vertrag". Das stimmte nicht — `inspect_finding` und `inspect_editor` lieferten den erkannten Text samt Grund, `status`, `findings` und `control` volle Pfade; das Gegenaudit der Welle 23 hatte nur `status` und `findings` gelesen. Die Zeile gilt, wie festgeschrieben: mit N7 wird jede Antwort, ehe sie den Prozess verlässt, an dieser Regel gemessen, und eine die etwas davon trägt, kommt nicht heraus.)* *(Befund 2026-12-30, Stufe 4: ein Weg zu einer Freigabe mit zwei Schrägstrichen (`//server/freigabe`, auch mit escapetem Schrägstrich) kam durch die Liste — Win32 nimmt ihn als Pfad. Jetzt verweigert ihn die Liste und, mit derselben Form, der Validator des Lernpakets; Adressen des Netzes (`https://`) bleiben sauber. Grenze, bewusst: Eine Adresse mit zwei Schrägstrichen im eigenen Pfad verweigert die Pipe ebenfalls — die Antwort kommt nicht heraus, es leckt nichts.)* |
| Der Wächter hat eine Datei geschwärzt | seine eigene Kopie wird nicht erneut verarbeitet: ein Dateiname der Form `<Name>_geschwaerzt`, mit einer Zahl in Klammern (` (2)`, ` (3)` …) oder `_<Zahl>` dahinter, geht durch keinen Scan — weder durch die Beobachtung noch durch das Prüfen eines Ordners. Eine beobachtete Datei geht in unveränderter Fassung nicht zweimal durch einen Scan: die Beobachtung merkt sich je Pfad, was sie zuletzt gelesen hat, und liest wieder, sobald die Datei sich ändert oder ein neues Urteil ansteht (andere Maske, andere Engine, ein Lernschritt, ein importiertes Paket, ein Zurücksetzen). *(Befund 2026-12-29: gebaut war eine Unterdrückung der Kopie, des Originals und der Temporärdatei für acht Sekunden. Was später gemeldet wurde — ein Synchronisierer, der die Kopie berührt — lief erneut durch den Scanner, und ein unverändert erneut gemeldetes Original wurde erneut gescannt: der Eintrag in der Liste wurde dabei ersetzt, sein „Kopie erstellt" ging verloren. Jetzt gilt die Regel ohne Zeitfenster, am Namen und am gelesenen Inhalt.)* *(Befund 2026-12-30, Abnahme der Welle: „ein neues Urteil" löste in der Beobachtung nur eines von beiden aus — die Maske und eine neue Engine. Von den Wegen, die das Urteil ändern, leerte allein die Schaltfläche „Jetzt lernen" das Gedächtnis; Lernen beim Speichern, Ersetzen, Schnellspeichern, das automatische Lernen nach einer Aufnahme, der Paket-Import und das Zurücksetzen taten es nicht: Eine unveränderte Datei blieb unter ihrem alten Eintrag und wurde nicht erneut gelesen. Jetzt zählt die Engine jede Änderung des Urteils — Lernschritt, Paket, Zurücksetzen — in einer Zahl ohne Sperre, und der Wächter liest wieder, sobald sie weiter ist; gemessen als Teil (e) von `--test-file-guard`, mit einem Lernschritt zwischen zwei Meldungen derselben Datei. Eine Datei, die sich während des Lesens ändert, trägt den Fingerabdruck von vor dem Lesen und kommt mit ihrer nächsten Meldung wieder.)* |

### Einstellungsdatei — Vertrag
- Ort: portables ZIP → neben der EXE; installiert → `%APPDATA%\PrivateShot\privateshot_ui.cfg`.
  Jeder Windows-Benutzer hat seine eigene Datei. *(Befund 2026-12-30: am Code gefragt ist die Regel
  diese: Das Programm liest und schreibt zuerst die Datei neben der EXE — in jedem Modus — und weicht
  auf `%APPDATA%` aus, wenn sie dort nicht zu öffnen oder zu ersetzen ist und der Modus nicht portabel
  ist. Eine Installation in einem Ordner, den niemand schreibt, landet damit genau dort, wo die Zeile
  es sagt. Ein Programmordner, den jeder Benutzer schreiben kann, teilt die Datei — die eine Abweichung
  vom eigenen Datei je Benutzer. Am Code nicht verändert: Ein Umstellen nähme den Benutzern ihre
  bisherige Datei.)*
- Format: Zahlenwerte in fester Reihenfolge (Maßstab, Dunkel, CVD, Muster, Verzögerung,
  Aufnahme-Hotkey, Auto-Tiefenscan, Kategorien, Kategorien-Version), gefolgt von
  `schlüssel=wert`-Zeilen (`diag_pipe=`, `quick_pattern=`; in V1: `lang=` und der zweite
  Hotkey). Kein anderes Format, keine Sprachdatei, keine neue Datei.
- Unbekannte `schlüssel=wert`-Zeilen werden gelesen und ignoriert; beim Schreiben gehen sie
  verloren (bewusst akzeptiert — die Datei gehört dem Programm). Die Diagnose-Pipe schaltet nur
  ihre eigene Zeile (`diag_pipe=1`, `diag_pipe=0`). *(Befund 2026-12-30: der Leser nahm bis dahin
  auch eine nackte `1` für „an" — eine Zeile, die kein Schreiber dieser Datei schreibt.)*
- Leser und Schreiber ändern sich nur zusammen (Regel 6 dieser Wand).

### Bekannte Grenzen (bewusst akzeptiert; Hilfe und Release-Text nennen sie)
- Windows darf Prozessspeicher in die Auslagerungsdatei, den Ruhezustand und in
  Absturzberichte (WER/Minidumps) schreiben (`DESIGN.md`, T6 und T16). Für verwaltete
  Arbeitsplätze gilt die Betriebsempfehlung, Fehlerberichte für PrivateShot zu unterdrücken.
- Die Zwischenablage (`F10`) nimmt nur das Ergebnis des Export-Tors; der
  Zwischenablage-Verlauf und die Cloudbereitstellung der Zwischenablage sind
  Betriebssystem-Verhalten außerhalb des Programms.
- Ein erhöhter Modus ist keine Option — der erhöhte Start wird abgelehnt, nicht unterstützt. Ein Konto, das
  stets erhöht läuft (eingebauter Administrator, abgeschaltete UAC), endet deshalb an derselben Sperre; an
  einem solchen Rechner nicht ausprobiert, `--test-session-limits` meldet nur das Token seines eigenen Laufs.
- Das Trennen einer Konsolensitzung ohne Sperrung (Schneller Benutzerwechsel) beendet eine laufende
  Aufnahme nicht: Das Programm hört auf Sperren, Abmelden, RDP-Trennung und Standby.
- Ein Lernpaket hat keine Prüfsumme und nichts, das sagt, woher es kommt: eine Änderung
  innerhalb seiner Grenzen ist ein gültiges Paket und wird übernommen. Der Selbsttest misst
  diese Grenze (`--test-knowledge-pack`), statt sie zu verbergen. Ob ein Paket künftig seinen
  Ursprung ausweisen soll, ist eine Eigentümer-Entscheidung.
- Beim Wächter entscheidet der Name: Eine Datei in der Form seiner Ausgabe wird nie geprüft,
  auch wenn sie von anderswo kommt — umbenennen macht sie prüfbar. Die Regel nimmt mehr, als der
  Wächter schreibt (` (0)`, führende Nullen, jedes `_<Ziffern>`): Der Schreiber setzt hinter den
  Unterstrich eine Tickenzahl ohne feste Länge, eine engere Regel wäre am Ende zu weit. Das
  Gedächtnis der Beobachtung fasst höchstens 4096 Pfade; steht der 4097. dort, beginnt es leer, und
  unveränderte Dateien können dann einmal erneut gelesen werden. Ein Ordnerscan bewertet immer neu;
  ein Neustart, eine andere Maske, ein anderer Zustand der IP-Schicht, eine neue Engine, ein
  Lernschritt, ein importiertes Paket oder ein Zurücksetzen leert es. *(Befund 2026-12-30: von den
  letzten vieren leerte vor der Abnahme der Welle keiner; gemessen und geschlossen, siehe die Zeile
  des Wächters oben.)*
- Ein Lernschritt, ein Zurücksetzen oder ein Import, deren Speichern scheitert (kein Platz, ein
  Ordner ohne Schreibrecht), halten die Änderung im Arbeitsspeicher: Sie gilt für diese Sitzung und
  ist nach einem Neustart weg. Der Import meldet es („nichts geändert", und er nimmt die Änderung
  zurück); das Banner des Lernschritts, sein Dialog und die Zeile des Zurücksetzens sagen es:
  „Gelernt im Arbeitsspeicher: die Lerndatei konnte nicht geschrieben werden", zwei Zeilen im
  Katalog der Oberfläche. *(Befund 2026-12-30, am Code: bis dahin nannte das Banner den Schritt als
  ausgeführt, und die Zeile des Zurücksetzens meldete Erfolg in der Farbe eines Erfolgs; in der
  Abnahme der Welle geändert.)
  *(Zweite Lesart, 2026-12-30, Stufe 4: „Ersetzen", „Speichern unter" und „Schnellspeichern"
  lernten ohne Banner — und die Notiz von „Speichern unter" meldete „Deine Korrekturen wurden
  lokal gelernt", auch wenn das Profil nicht geschrieben werden konnte. Der Lernschritt sagt jetzt,
  ob das Profil ihn genommen hat, und jeder dieser Wege trägt die Warnung: der Wächter und das
  Banner des Schnellspeichern sagen sie, die Notiz von „Speichern unter" sagt sie anstelle der
  gelernten Zahlen, und das Banner der Scroll-Aufnahme und der geöffneten Datei trägt sie vor
  seinem Text. Drei Zeilen kamen in den Katalog der Oberfläche. Ein Lernschritt, den ein Weg ohne
  Banner auslöst — der Hintergrundtest, das Speichern einer Datei durch den Wächter —, meldet es
  weiterhin nicht: dort gibt es keine Fläche, auf der er es sagen könnte.)*
- Das Lernprofil liegt neben der EXE, wenn das Programm portabel läuft (Datei `portable.mode` oder
  ein Profil daneben). Liegt dort schon eines, wird es gelesen, was das Medium auch erlaubt; nur
  wenn dort keines liegt, wird der Ordner — einmal, mit den Schritten des Speicherns: anlegen, an
  die Stelle der alten Datei treten, wegnehmen — gefragt, ob er Dateien annimmt. Sonst liegt das
  Profil unter `%APPDATA%\PrivateShot`, und ein Speichern, das an seinem Ort scheitert, fällt
  dorthin zurück. Ein portables Programm auf einem Medium ohne Schreibrecht (eine nur lesbare
  Freigabe) führt sein Profil deshalb unter `%APPDATA%` — lesen und schreiben. *(Befund 2026-12-30,
  zweite Lesart: bis dahin fragte der Ordner vor dem Lesen — eine Kopie auf einem Medium ohne
  Schreibrecht las bei jedem Start ein frisches Profil —, die Frage prüfte nur das Anlegen, und ein
  Ordner, der anlegen, aber nicht ersetzen lässt, verweigerte jedes Speichern.)*
  *(Befund 2026-12-30, Stufe 4, Gegen-Audit: „Lesen und schreiben unter `%APPDATA%`" gilt nur, solange
  kein Profil neben der EXE liegt. Liegt dort eines und der Ordner nimmt nach dem Start keine Dateien
  mehr an — Schreibschutz geschaltet, eine Freigabe nur noch lesbar —, liest das Programm es weiter von
  dort; ein Speichern fällt auf `%APPDATA%` zurück und meldet Erfolg, und beim nächsten Start steht
  wieder das alte Profil neben der EXE. Das unter `%APPDATA%` Gespeicherte wird nicht gelesen. Die Lücke
  steckt in der Regel darüber — „liegt ein Profil dort, wird es gelesen" —, die aus der zweiten Lesart
  kam. Nicht geschlossen in dieser Welle: Ob das neuere Profil gewinnt oder ein Verweis auf den Rückfall
  führt, ändert, welches Profil gelesen wird — Entscheidung des Eigentümers. N11, Hand-Test offen.)*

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
