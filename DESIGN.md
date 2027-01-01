# DESIGN.md — PrivateShot Studio: Architektur-Blaupause (Stand Wave 24)

> Diese Datei ist die verbindliche Architektur-Blaupause. Angelegt in der Spec-Stufe Wave 17,
> in Wave 23 auf den Ist-Stand gebracht und um die Architektur der nächsten Kernfunktionen
> ergänzt, in Wave 24 (2027-01-01) um Rollenmatrix und sechs Bedrohungsreihen erweitert. Sie
> schreibt fest, **wie** die Wand-Blöcke gebaut werden, und hält die Sicherheits- und
> Datenklassen-Regeln als Rahmen für jede künftige Funktion.
> Die Tiefen-Doku bleibt `ARCHITECTURE_NOTE.md`; das Nutzer-verbindliche Verhalten steht auf
> `docs/SPEC_WALL.md` (Aufnahme und Öffnen), `docs/SPEC_WALL_SESSION.md` (Editor-Sitzung) und
> `docs/SPEC_WALL_GUARD.md` (Datei-Wächter), seine Abnahme in `docs/ACCEPTANCE_TESTS.md`; der
> Rahmenplan ist `ROADMAP.md`.
> Kein paralleler Ablageort: `studio_docs/` wird bewusst nicht angelegt — Architektur lebt hier
> und in `ARCHITECTURE_NOTE.md`, Nutzer-Doku in `docs/wiki/` und der Hilfe.

Stand: Wave 24 (2027-01-01). §1 und §2 sind umgesetzt (Welle 17) und bleiben als Muster stehen,
wie eine Kernfunktion hier festgeschrieben wird. §3 bis §5 gelten für jede künftige Umsetzung;
die Architektur von Block P (Dateien mit mehreren Bildern) steht im Protokoll der Welle 24, §6.

---

## 1. Editor-View-Modell — Bild verschieben und zoomen (Block D, umgesetzt)

### Ist-Zustand (aus dem Code gelesen, vor Welle 17; heute misst Block D der Abnahme)
- Das Bild steht immer mittig: kein gespeicherter Versatz, kein View-Ursprung, keine Laufleisten.
- Das Einpassen endet bei 10 %; ein ausdrücklicher Zoom ist auf mindestens 20 % begrenzt, der
  Zoom-Knopf auf 25 % — beide über der Einpass-Grenze.
- Das Mausrad über der Arbeitsfläche tut nichts (über der Seitenleiste scrollt es die Ebenen,
  über der Verzögerungspille ändert es die Sekunden).

### Ableitung der Grenze (neu gerechnet aus `ComputeStudioLayout`, `src/native/studio_ui.cpp`)
Arbeitsfläche = Fensterhöhe − 48 (Kopf) − 38 (Kontextleiste) − 28 (Status) → 686 px bei 800 px Fenster.
Innere Höhe = 686 − 18 (über dem Bild) − 18 (darunter) = 650 px; mit einem gezeigten Banner
(Wellen-16-Regel: 44 px Reserve) = 624 px. Ein Streifen passt beim Einpassen nur, wenn
innere Höhe ÷ Zeilen ≥ 0,10 — das heißt: ohne Banner bis 6 500 Zeilen, mit Banner bis
6 240 Zeilen. Die Scroll-Aufnahme setzt bis 12 000 Zeilen; jeder Streifen zwischen
6 240 und 12 000 Zeilen ist an seinen Enden unerreichbar (Fenster 1280 × 800).

### Ziel-Datenmodell (Spec, kein Code)
Ein einziger View-Zustand je geöffnetem Bild — `versatz_x`, `versatz_y`, `massstab`,
`anpass_modus` („einpassen" / „ausdrücklich"):

1. **Einpass-Modus heißt Versatz (0, 0).** Erst ein Nutzer-Eingriff verlässt den Einpass-Modus.
   Passt das Bild beim Boden von 10 % nicht in die Arbeitsfläche (Streifen zwischen 6 500 und
   12 000 Zeilen), ist der Einpass-Startzustand der Boden selbst: Maßstab 10 %, erste Bildzeile
   oben sichtbar — der Prüfdurchgang beginnt oben, nicht mittig in einem beschnittenen Bild.
2. **Der Maßstab hat die Untergrenze 10 %.** Darunter wird verschoben, nicht weiter verkleinert —
   bei 2 % ist eine einzelne Schwärzung nicht mehr zu erkennen, Verkleinern ist kein Ersatz.
3. **Zoom hält den gesehenen Ausschnitt.** Der Punkt unter dem Fokus (Zeiger über der
   Arbeitsfläche, sonst Bildmitte) bleibt beim Zoomen an derselben Bildschirmstelle.
4. **Verschieben kopiert nicht.** Der Zeichnen-Vorgang übersetzt die Quelle; es entsteht keine
   zweite Bitmap des Bildes (Privacy: der RAM wächst nicht je Verschiebung).
5. **Kein Bildinhalt verdeckt das Banner oder die Knöpfe des Wächters.** Die Wellen-16-Regel
   (Reservezeile, sobald ein Banner gezeigt wird) bleibt unverändert.
6. **Verschieben verliert das Bild nicht.** Der Versatz wird geklemmt: mindestens eine Bildzeile
   bleibt in der Arbeitsfläche sichtbar (Prüfen setzt Sichtbarkeit voraus).
7. **Ansicht ist kein Verlauf.** Verschieben und Zoomen erzeugen keinen Verlaufs-Eintrag; der
   Verlauf zählt nur Bildinhalte (Regionen, Ebenen, Zuschnitt).
8. **Ausdrückliche Ansicht übersteht den Bannerwechsel.** Der 26-px-Neuanpass der Wellen-16-Regel
   gilt im Einpass-Modus (dort ist Versatz 0 per Invariante 1); im ausdrücklichen Modus bleiben
   Maßstab und Versatz bestehen, der Versatz wird geklemmt.

### Bedienung (das Verhalten steht auf der Wand, Block D)
- Mausrad über der Arbeitsfläche: senkrecht verschieben.
- Ziehen mit gehaltener **mittlerer** Taste über dem Bild: frei verschieben (beide Achsen).
- Die bestehenden Zoom-Knöpfe: zoomen, ohne den gesehenen Ausschnitt zu verlieren.
- Der bestehende Maßstab-Knopf (Prozent-Anzeige zwischen „−" und „+") stellt Versatz (0, 0) und
  den Einpass-Modus wieder her.

**Die linke Taste bleibt Bearbeitung (Stage-2-Veto).** Das Standard-Werkzeug (Schwärzen) zeichnet
und vergrößert Regionen mit gehaltener linker Taste, das Auswahl-Werkzeug bewegt und vergrößert
Ebenen, Stift/Textmarker/Freistich/Zuschnitt/Pipette ziehen ebenfalls. Ein Pan über die linke
Taste hätte die Kernfunktion gebrochen; Verschieben ist ein eigener Eingang am selben Befehl —
gestensgleich mit dem Benchmark (ShareX verschiebt per Mittelmaus), ohne dass die linke Taste
ihre Bedeutung verliert.

### Offene Eigentümer-Entscheidung (markiert, mit Default)
- **Banner-Zeile immer frei halten oder nur bei Bedarf** (Wand Block D, bekannte Grenzen). Blueprint-Default:
  **bei Bedarf** — der 26-px-Neuanpass (~4 % der Fensterhöhe bei 1280 × 800) ist sichtbar,
  aber eine immer freie Zeile kostete bei jedem Bild ohne Banner Platz. Die Umkehrung ist
  eine Konstante im Layout; beide Varianten sind testbar (Neuanpass nur bei Bannerwechsel bzw. nie).

---

## 2. Zweite Lesung der Token-Box — nativer Spiegel (Block E, umgesetzt)

### Ist-Zustand
- Die Referenz liest seit der PR-Readiness-Etappe die Boxen **zwischen den gemessenen
  Trennbalken isoliert** (`src/pipeline/segment_reread.py`: eigener Hintergrund, eigene
  Grundlinie, einmal in eigener und einmal in doppelter Größe) und läuft die unveränderte
  Dateinamen-Regel über diese Lesungen. Gemessen (Wellen 15): die S18-Detektorachse ging von
  `entfernt=0` auf `entfernt=2` mit `rest=0` und **0** Fehlalarmen; keine andere Szene gewann
  eine Region.
- Der native Spiegel fehlt (`src/native/name_in_filename.cpp`, `privateshot_inference.cpp` —
  der ONNX-Fallback-Pfad des Engines). Auf der ausgelieferten Engine ist die Dateinamen-Lücke
  nach CI-Lauf 62 **kein** Leck (2/2 entfernt, Tinte weg); offen ist der Fallback. Maß ist ein
  Engine-Lauf, kein Schluss aus dem Text.

### Architektur (Spec)
- Die zweite Lesung ist ein **Schritt in der Inferenz-Kette des Fallback-Frontends**, kein Teil
  der Namen-Regel: Teil-Boxen zwischen den Trennbalken erzeugen → isoliert lesen (1× und 2×) →
  an die unveränderte Dateinamen-Regel übergeben.
- Die Seitenlesung bleibt, wo die isolierte Lesung sie bestätigt; nur wo sie widerspricht,
  entscheiden die weiteren Lesungen. Ein Dokumentwort (etwa `Vertrieb_Q4_2026.xlsx`) kann
  dadurch nie durch eine Fehllesung in anderer Größe zum Namen werden.
- Die Richtung der Parität bleibt die sichere: die Referenz darf **nie mehr** behaupten als das
  Produkt. Nach dem Portieren ist das Native wieder die Quelle der Wahrheit; der Paritätstest
  bleibt gegen die native Selbsttest-Tabelle gerichtet.
- Die isolierte Lesung ist als **Schritt** gebaut, nicht als private Methode der Namen-Regel —
  so können künftige Regeln (Label/Wert, Kartenzusammenwuchs) denselben Schritt aufrufen
  (Erweiterungshaken B-3).

### Messung (keine Behauptung ohne Lauf)
- Windows-Knoten oder CI-Läufer, Engine mit dem vorgewählten ONNX-Fallback: die S18-Szene muss
  `entfernt=2`, `rest=0` und 0 Fehlalarme zeigen; die übrigen Szenen dürfen keine neue Region
  gewinnen. Der Aufruf (Schalter, Szenenauswahl) nennt die Umsetzungswelle im Wellenprotokoll —
  die Spec fixiert nur das gemessene Ergebnis, nicht den Aufruf.
- Die Detektor-Achse (`benchmarks/app_capture_detector_axis.py`) ist der Maßstab; der Lauf wird
  als Beleg ins Wellenprotokoll geschrieben.

---

## 3. Sicherheitsgrenzen & Bedrohungsmodell (Zero-Code Threat Model)

Das Programm hat keine Netzwerkfläche, keine Sitzungen und keine Rollen (Abnahme X1).
Das Enterprise-Vokabular wird deshalb ehrlich abgebildet, nicht behauptet:

| Enterprise-Linse | PrivateShot-Realität | Verbindliche Regel |
|---|---|---|
| Rollen / RBAC | ein lokaler Nutzer; keine Konten, keine Netz-Fläche | Keine Rollen erfinden. Der einzige Akteur ist der Nutzer am Desktop; alle Grenzen laufen gegen den Datenabfluss, nicht gegen Privilegien. |
| Mandanten-/Sitzungs-Isolation | Aufnahme-Sitzung, Wächter-Sitzung, Editordokument, Ablage-Platz (Welle 22) | Jede Sitzung nullt ihre Puffer (`SecureZeroAndVerify`), auch bei Abbruch; sitzungsübergreifender Zustand sind nur die lokalen Lernkorrekturen und das Rechteck der letzten Region (vier Ganzzahlen, nur für die Laufzeit des Programms). |
| Export-Scopes | 4 Exportwege: Speichern-Dialog, Wächter-Ersetzen, Zwischenablage (`F10`), Schnellspeichern (`F11`); zwei können eine vorhandene Datei überschreiben: Speichern-Dialog und Wächter-Ersetzen | Alle 4 stehen hinter der einen Pforte (`ResolveExportDoubts`). Ein neuer Exportweg wird erst erlaubt, wenn er dieselbe Pforte nimmt — das ist die Erweiterungsnaht, keine Ausnahme. An jedem Weg, der überschreiben kann, steht die Weigerung am Ziel für eine Datei mit mehreren Bildern (Block P). Die Ablage exportiert je Platz, nie gesammelt (B-10). |
| Tier 1/2/3 | Datenklassen der Erkennung | **Tier 1** Geheimnisse (Schlüssel, Passwörter hinter Labeln, Karten, IBAN): harte Schwärzung, kein Prüfkasten. **Tier 2** Personendaten (Namen, Adressen, opt-in IP): Schwärzung, Unsicherheiten als gelbe Prüfkästen. **Tier 3** Oberflächen-Chrome (UI-Wortlisten, Stoppwörter): wird nie geschwärzt. Jeder neue Detektor benennt beim Einbau seine Klasse. |
| Prozessrechte / Elevation | kein erhöhter Modus: Start „als Administrator" endet mit Meldung (Wand Block N) | Die Rechteprüfung liegt im Startpfad vor der Fenstererzeugung; alle Schreibpfade sind Benutzerpfade (Nutzer-Installer, portables ZIP, `%APPDATA%`). |
| Sitzungs- und Anzeige-Wechsel | Sperre, Abmeldung, RDP-Trennung, Standby, Monitor-Hotplug, DPI-Wechsel | Jede laufende Aufnahme bricht ab und nullt — dieselben Wege wie `Esc`; der Editor klemmt die Ansicht; die letzte Region folgt der H4-Regel; nichts wird fortgesetzt (Wand Block N). |
| Lokale IPC | Diagnose-Pipe (opt-in) | DACL auf die Benutzer-SID, `PIPE_REJECT_REMOTE_CLIENTS`, maschinengebundener Schlüssel; Antworten tragen Koordinaten und Vertrauenswerte, keinen OCR-Text, keine Bilder, keine Pfade (Wand Block N). |
| Absturzberichte | Windows darf Minidumps mit Prozessspeicher schreiben | Benannte Grenze neben T6 (T16); Betriebsempfehlung: Fehlerberichte für PrivateShot unterdrücken — steht in Hilfe und Release-Text (Wand Block N). |

### Rollenmatrix — wer darf was (gelesen am 2027-01-01)

Das Programm kennt kein Konto. Die Rollen sind die, die ein Windows-Arbeitsplatz kennt; für jede
Ressource sagt die Matrix, wer sie liest, wer sie schreibt und was die anderen draußen hält.

| Rolle ↓ / Ressource → | Bildschirm, Aufnahme | Bild im Editor, Ablage | Einstellungsdatei, Lernprofil | Diagnose-Pipe | Originale im Ordner | Export |
|---|---|---|---|---|---|---|
| Nutzer am Desktop (eigener Prozess) | liest, was er aufnimmt | liest und ändert; genullt beim Verlassen | schreibt im eigenen Profil | aus, bis er sie einschaltet | liest; ersetzt nur mit ausdrücklichem Schalter — nie eine Datei mit mehreren Bildern, mit ungeprüften Teilen oder nicht lesbar (Block P) | speichert nie über eine vorhandene Datei mit mehreren Bildern; sonst nur durch das Tor |
| Anderer Prozess desselben Kontos | sieht den Bildschirm mit (T7) | lesbar mit den Rechten des Kontos — die Nullung verkürzt die Zeit, nicht das Recht | kann die Dateien ändern und löschen | erreichbar, wenn eingeschaltet; Antworten ohne Inhalt | kann Dateien ändern — der Wächter verweigert am Fingerabdruck | kein Weg |
| Administrator der Maschine | jeder Zugriff, den Windows erlaubt | ebenso | ebenso | ebenso | ebenso | ebenso |
| Anderes Konto ohne Administratorrechte | kein Zugang zur Sitzung | kein Zugang | eigenes Profil | DACL auf die Benutzer-SID | Dateirechte von Windows | Dateirechte von Windows |
| Ferne Rechner | kein Zugang | kein Zugang | kein Zugang | `PIPE_REJECT_REMOTE_CLIENTS` | kein Zugang | kein Zugang |
| Empfänger einer exportierten oder weitergegebenen Datei | — | — | — | — | — | liest nur, was das Tor geschrieben hat — oder was der Nutzer weitergibt; ein Urteil des Wächters steht dafür, deshalb Block P |
| Eine Datei aus fremder Hand (Anhang, Download, Ordner) | — | — | — | — | nur lesend; ersetzt nur mit Schalter, nie mit ungeprüften Teilen | der Zähler liest sie als unbelesene Bytes (T23) |
| Eigentümer (Release-Maschine) | — | — | — | — | — | baut, signiert, taggt — außerhalb des Programms |

Die Grenze, die das Programm zieht, ist das **Konto** — nicht der Prozess, nicht das Programm:
Ein Prozess desselben Kontos sieht den Bildschirm und kann den Arbeitsspeicher lesen. Rollen,
Richtliniendatei und Mandanten gibt es nicht (bewusst, §5); ein Administrator eines verwalteten
Arbeitsplatzes stellt das Verhalten nur über die Einstellungsdatei eines Nutzers ein. Schnittstellen und ihre Versionsregeln: Protokoll der Welle 24, §5.

### Bedrohungstabelle (bestehende Abwehr, offener Rest)

| Bedrohung | Gegenmaßnahme (bestehend) | Offener Rest |
|---|---|---|
| T1 Export enthält lesbare Personendaten | Export-Gate auf allen 4 Wegen; Leck-Gates über den echten Schreibpfad | Die Enden langer Streifen waren nicht prüfbar — geschlossen durch Block D (Welle 17). |
| T2 Personendaten bleiben im RAM | Nullung aller Puffer — auch beider Puffer jedes Ablage-Platzes | Verschieben darf keine Kopie anlegen (Invariant 4); gilt auch für den Tastatur-Eingang (Block K). |
| T3 Netzwerk-Ausgang | PE-IAT ohne Netzwerk-DLL; Firewall-Ausgangssperre in CI | Kein neues. |
| T4 Pfad leakt (Banner, Log) | Nur Dateinamen, nie Pfade | Kein neues. Die letzte Region speichert keinen Pfad und keinen Titel. |
| T5 Undetektierte Personendaten (OCR-Blinde Stelle) | Zweite Lesung, Pass II, unabhängiger Leser | Der Fallback-Zweig der zweiten Lesung — geschlossen durch Block E (Welle 21). |
| T6 Ausgelagerte RAM-Seiten: Windows darf Prozess-Seiten in die Auslagerungsdatei bzw. den Ruhezustand schreiben | Keine Maßnahme — bewusste, benannte Grenze. Das Programm hält die Regel „nichts aktiv schreiben, Puffer genullt vor dem Freigeben"; ohne Kernel-Rechte ist Auslagerung nicht verhinderbar | Dokumentiertes Restrisiko; gilt stärker für die Ablage (bis 256 MiB gehaltene Bildpuffer). „RAM only" heißt damit präzise: kein Schreiben durch das Programm — nicht „kein Byte je auf der Platte" |

### Bedrohungsreihen der Welle 22 (gebaut), der Welle 23 und der Welle 24 (festgeschrieben und benannt)

| # | Bedrohung | Gegenmaßnahme | Stand / Beleg |
|---|---|---|---|
| T11 | Rohdaten in der Ablage-Vorschau: die Karte eines anderen Bildes zeigt ungeschwärzten Text | Vorschaubild nur aus dem gebrannten Stand (`RenderFinalStudioExport`) | gebaut; G3 |
| T12 | Arbeitsspeicher läuft bei Serienaufnahmen über | Budget `min(5 Plätze, 15 % frei, 256 MiB)`; unter 512 MiB ein Platz; Räumen nullt | gebaut; G1, G2; Auslagerung = T6 |
| T13 | Vergleichsblick bleibt hängen (Fensterwechsel, Export) | Loslassen, Fokusverlust, Fensterwechsel, `Esc`, Export beenden ihn | gebaut; `ClearComparePeek` auf allen Wegen |
| T7 | Vergleichsblick zeigt das Original auf einem geteilten Bildschirm | Fenster für die Dauer des Vergleichs von Aufnahmen ausgeschlossen (`SetWindowDisplayAffinity`, `WDA_EXCLUDEFROMCAPTURE`; Windows stuft vor 10 2004 von selbst auf `WDA_MONITOR` herab — schwarz statt abwesend; schlägt der Aufruf fehl, sagt das Rücklesen es — kein zweiter Versuch); aufgehoben auf demselben Weg, der den Vergleich beendet, auch wo der Aufrufer kein Fenster mitgibt; der Pillentext folgt dem Rücklesen, nicht einer Versionsvermutung | Block J; Spike vor dem Bau (echter Bildschirm-Ausschnitt am echten Fenster, Abnahme J5) |
| T8 | Gespeicherte „letzte Region“ wird zur Spur oder nimmt etwas anderes als erwartet | Nur vier Ganzzahlen, die Herkunft und ein Gültigkeitszeichen im RAM, nie Fenstertitel, auf den virtuellen Desktop geklemmt, Banner „Rahmen prüfen“ | Block H |
| T9 | Lokalisierung übersetzt Erkennungs-Wortlisten mit oder bricht Format-Platzhalter | Katalog nur für Oberflächentext; Wortlisten sind Inhalts-Vokabular; Platzhalter-Parität je Zeichenkette als Test; keine Sprachdateien von der Platte | Block M |
| T10 | Neue Tasten rangeln mit Inline-Textfeld, Zuschnitt, gewählter Annotation, Wächter-Reiter | Rangfolge festgeschrieben: Textfeld > Wächter-Reiter > Zuschnitt-Entwurf > gewählte Annotation > Ansicht; Fokusverlust und `Esc` beenden jeden Tastatur-Span | Blöcke I, K |
| T14 | Erhöhter Prozess erreicht Bilddaten und Schreibpfade über den nötigen Bedarf hinaus | Start mit erhöhten Rechten wird abgelehnt (Meldung, Ende); kein erhöhter Modus | Block N; Abnahme N1 |
| T15 | Sperre, Standby, Abmeldung oder RDP-Trennung lässt Aufnahme- und Sitzungszustand weiterlaufen | `WM_WTSSESSION_CHANGE` und `WM_POWERBROADCAST` rufen denselben Abbruch- und Nullungspfad wie `Esc`; nach dem Fortsetzen wird nichts fortgesetzt | Block N; Abnahme N2 |
| T16 | Absturzberichte (WER/Minidumps) schreiben ungeschwärzten Prozessspeicher auf die Platte — Erweiterung von T6 | benannte Grenze; Betriebsempfehlung (WER-Dumps für PrivateShot unterdrücken) in Hilfe und Release-Text | Block N; bekannte Grenzen |
| T17 | „Sauber“ über eine Datei mit mehreren Bildern: Nur das erste war gelesen; wer das Original weitergibt, gibt die übrigen mit — und eine Kopie oder ein Speichern des Editors darüber hätte sie stille verloren | Zahl der Bilder im Urteil; nie „sauber“; kein Ersetzen, keine Kopie der Bilddatei, kein Speichern über eine solche Datei; ein Mail-Anhang zählt, die PDF-Kopie sagt je Anhang „1 von N Bildern in der Kopie“ | Block P; Scheibe A9a; Issue #65 |
| T18 | Ungeprüfte Teile ohne Fund (Seiten über dem Prüflimit, Anhänge, die weder Bild noch PDF sind, weitere Bilder) und Dateien, die sich nicht öffnen ließen: Die Datei steht in keiner Liste und gilt als sauber | nicht vollständig geprüfte und nicht lesbare Dateien stehen in der Liste, in jeder Ansicht und in der Zusammenfassung; „Ignorieren“ ist ein ausdrücklicher Entscheid, nie Stille | Block P; Scheiben A9b und A9c |
| T19 | Fensternachrichten mit Null-Zeiger | `WM_GETMINMAXINFO` prüft den Zeiger seit `1e1973f`; das Handle von `WM_DROPFILES` wird nicht geprüft | teilweise gebaut; Quelltext-Wächter fehlt (A1-Rest) |
| T20 | Schnellspeichern fällt auf einen Ordner unter dem Temporären zurück, wenn der gewählte Ordner nicht schreibt | das Tor läuft auch dort; der Ort ist nicht der gewählte | benannte Grenze (Welle 23a), akzeptiert bis zur Entscheidung des Eigentümers (`docs/wave-24-privateshot-studio.md`, §6.4 f) |
| T21 | Ein Prozess derselben Sitzung belegt den benannten Mutex: Das Programm startet nicht | keine Daten fließen; Meldung der zweiten Instanz (N5) | benannte Grenze |
| T22 | Lernpaket ohne Prüfsumme und Ursprung: Eine Änderung innerhalb der Grenzen wird übernommen | Validator; die Grenze ist gemessen (N8, N10) | benannte Grenze; Eigentümer |
| T23 | Der Zähler liest unbelesene Bytes: eine abgebrochene Blockfolge, eine Länge über das Dateiende, ein Zählfeld von vier Milliarden | begrenzter Lauf über die Blockfolge, jede Länge gegen die Dateigröße; das Ergebnis ist eine Zahl oder „unbekannt“ — kein Absturz, kein Hängen; ein unversehrtes Bild wird nie zu niedrig gezählt | Block P; Scheibe A9a; Abnahme P21 |
| T24 | Verdeckte Inhalte: Daten hinter dem Bildende, Metadaten und Vorschaubilder; in einer PDF Kommentare, Formulare, ausgeblendete Ebenen, eingebettete Dateien | nicht gelesen, nicht gezählt, als Grenze benannt; die Kopien des Wächters entstehen aus Pixeln oder als neue PDF und tragen nichts davon | benannte Grenze; Mess-Schritt B-17 |
| T25 | „Löschen“ aus dem Menü des Wächters an einer Datei mit mehreren Bildern: der Nutzer löscht die ganze Datei, und keine Zeile sagt, dass Bilder darunter nie geprüft wurden | erlaubt — es ist sein Entschluss; die Rückfrage nennt die Zahl (N Bilder, U davon nie geprüft), Voreinstellung „Nein“; an einem nicht lesbaren Eintrag bleibt „Ignorieren“ die einzige Aktion; die Nachfrage „Original jetzt in den Papierkorb“ nach einer erstellten Kopie — der zweite Aufrufer des löschenden Schritts — steht als vierter Weg auf der geschlossenen Liste und erscheint an solchen Dateien nie | Block P; Scheibe A9a; Abnahme P23 |
| T26 | Eine nicht lesbare Datei wird ignoriert — dort die einzige Aktion — und ist später lesbar (Sperre frei, Decoder nachinstalliert), ohne andere Größe oder Schreibzeit: sie bleibt ignoriert und wird nie geprüft | bei jedem Ordner-Scan öffnet der Wächter eine im Zustand „nicht lesbar“ ignorierte Datei einmal erneut; lässt sie sich öffnen, endet das Ignorieren | Block P; Scheibe A9b; Abnahme P24 |
| T27 | Die Zusammenfassung lässt sich nicht nachrechnen: ignorierte Dateien stehen in keiner Zahl, die eigene Ausgabe und die Unterordner sind nicht zugeordnet, ein abgebrochener Scan sieht wie ein vollständiger aus — „Ohne Urteil: 0“ über einem Ordner mit ungeprüften Dateien | sechs Zahlen mit Rechenvorschrift: Geprüft + Nicht lesbar + Ohne Urteil + Ignoriert = angetroffene Dateien; „Ignoriert“ neu, der Pipe-Schlüssel `files_ignored` dazu; Zusatz „— Scan abgebrochen“ | Block P; Scheibe A9b; Abnahme P7 |
| T28 | Der Ordner-Scan öffnet eine Datei, die ein Synchronisierungsclient nur als Platzhalter hält, und löst ihr Nachladen aus — Datenverkehr, den niemand gemeint hat; offline ist die Datei nicht lesbar | benannte Grenze: der Wächter lädt selbst nichts (keine Netzwerkbibliothek, X1); Platzhalter erkennt er nicht | Haken B-19; bekannte Grenzen der Wächter-Wand |
| T29 | „Ignorieren“ in „DSGVO-Kontext“, „Harte Daten“ und „Alle“ fasst auch Dateien mit Fund im ersten Bild und nie geprüften weiteren Bildern: die heutige Rückfrage nennt alles „unbedenklich“, und die Warnung vor den ungeprüften Bildern verschwindet mit ihr ohne ein Wort | die Rückfrage trägt einen Satz, sobald ungeprüfte Teile darunter sind — die Zahl dieser Einträge und „sie bleiben ungeprüft“; ohne solchen Eintrag bleibt ihr Wortlaut; Voreinstellung „Nein“ | Block P; Scheibe A9c; Abnahme P18 |

---

## 4. Benchmark-Positionierung (ShareX / Greenshot, Datenschutz-Edition)

- **Tischnummer:** beide Benchmark-Editoren verschieben das Bild und zoomen stufenlos, ohne den
  gesehenen Ausschnitt zu verlieren (ShareX: Rad-Zoom und Verschieben per Mittelmaus; Greenshot:
  einfacherer Editor, ebenfalls mit Zoom). Öffentliche Vergleiche bestätigen es
  (getgreenshot.app-Guide „Greenshot vs ShareX"; TipsMake-Vergleich). Block D übernimmt genau
  diese Geste (mittlere Taste) und lässt die linke Taste dem Schwärzen — Umgang-kompatibel mit
  beiden Benchmarks, ohne das eigene Versprechen zu opfern.
- **Vorsprung, nicht Lücke:** das Export-Gate über alle vier Wege, die zweite Lesung plus
  Pass II und der unabhängige Leser, die leere PE-IAT ohne Netzwerk-DLL, die RAM-Nullung und der
  „Redaktion zuerst"-Fluss sind Punkte, die ShareX/Greenshot so nicht bieten. Sie gehören in
  das Show-HN-/Reddit-Erzähl (Owner-Aktion), nicht in den Code einer Welle.
- **15-Minuten-OSS-Substitutionscheck (erneut am 2026-12-29 und am 2027-01-01):** Kein
  etabliertes Open-Source-Bildschirmwerkzeug der Benchmark-Klasse erkennt Personendaten
  automatisch. Die Differenzierung besteht; der Benchmark bleibt ShareX/Greenshot — für
  Aufnahme- und Editor-Qualität.
- **Dateien mit mehreren Bildern (Welle 24):** Kein Benchmark urteilt über eine Datei. ShareX
  hat Werkzeuge für die Einzelbilder einer animierten GIF, keine Schwärzung über alle Bilder.
  Die Lücke ist das eigene Versprechen (GIF und TIFF sind versprochene Formate), kein
  Paritätsmaß — Block P, `docs/SPEC_WALL_GUARD.md`.
- **Gemessene Lücken (Welle 23, aus dem Quelltext):** keine erneute Aufnahme der letzten Region
  (Block H), keine Pfeiltasten im Overlay oder Editor (I, K), `F1` öffnet den Info-Dialog statt
  des Handbuchs (L), Oberfläche nur deutsch (M). Der vollständige Vergleich steht im
  Wellenprotokoll 23 (§2).

---

## 5. Vorbereitete Erweiterungshaken — andockbar ohne Umbau

1. **Eingangsnaht Verschieben (B-1):** Rad, Mitteltasten-Ziehen und die Zoom-Knöpfe rufen denselben
   Verschiebe-/Zoom-Befehl mit dem Fokuspunkt auf. `Strg`+Rad-Zoom ist angebaut; Tastatur
   (Pfeiltasten, Bild auf/ab, Pos1/Ende — Block K) und `Umschalt`+Rad (waagerecht) docken an
   denselben Befehl an — kein neuer Code-Pfad.
2. **Layout-Konstante Banner-Zeile (B-2):** die Reserve steht als benannte Konstante; die
   Eigentümer-Entscheidung (§1) wird ein Ein-Zeilen-Flip, kein Umbau.
3. **Isolierte Lesung als Schritt (B-3):** sie ist für künftige Regeln aufrufbar (Label/Wert,
   Kartenzusammenwuchs), nicht Privatsache der Dateinamen-Regel (§2).
4. **Messachse Fallback (B-4):** die Detektor-Achse misst auch den nativen Fallback-Zweig —
   künftige Erkennungsänderungen werden auf derselben Achse gemessen.
5. **View-Zustand als eigene Struktur (B-5):** Versatz, Maßstab und Modus leben getrennt vom Zeichnen
   und gehören seit Welle 22 zum Ablage-Platz; eine Miniaturkarte oder Laufleiste dockt an
   dieselbe Struktur an.
6. **Zeichen-Naht (B-6):** `ui::Str(UiKey, …)` in `src/native/ui_strings.*`; ein Eintrag je
   Zeichenkette — Deutsch ab dem Bau des Katalogs, Englisch je Bereich mit der Übersetzung
   (Block M), beide im Quelltext; ein Ratchet-Test gegen neue literale
   Zeichenketten. Die Zeichennaht für Symbolzeichen der Welle 14 (`ui_text`) bleibt darunter
   liegen. Der Installer bindet denselben Katalog — es gibt genau eine Übersetzung. Abgelehnt:
   `STRINGTABLE` in den Ressourcen (kein im Quelltext prüfbarer Platzhalter-
   Vergleich, der Installer hat eine eigene Ressourcen-Datei) und Sprachdateien von der Platte
   (neuer Lesepfad, neue Dateien im Installationsordner).
7. **Zustand „letzte Region“ (B-7):** `struct LastRegion { int x, y, w, h; Origin origin; bool valid; }`
   im App-Zustand — vier Ganzzahlen, die Herkunft als Aufzählung, ein Gültigkeitszeichen, genau
   das, was die Wand Block H verlangt; Befehl `StartLastRegionCapture()` in `win32_capture.h`,
   der den bestehenden Aufnahmepfad mit einem Rechteck aufruft. Geschrieben wird er von jeder
   vollendeten Overlay-Auswahl (Maus und Tastatur) und vom gewählten Bereich einer
   Scroll-Aufnahme. Dockt an: benannte Bereiche, Region je Monitor, „Erneut“ aus der Ablage.
8. **Bedienungshilfen-Naht (B-8):** die Treffer-Rechtecke der Kopfzeile und Werkzeugleiste sind
   bereits eine Tabelle (`ComputeStudioLayout`); ein künftiger Anbieter für
   Benutzeroberflächen-Automatisierung liest daraus. Die Tastaturwege (I, K) sind bis dahin die
   Brücke.
9. **Export-Format (B-9):** PNG ist die Invariante „geschriebene Datei = geprüfter Puffer“. Ein
   anderer Weg (JPEG) wird nur als **neue Achse** der Leck-Gates angebaut (geschriebene Datei
   wird zurückgelesen), nie als Parameter des bestehenden Wegs.
10. **Sammel-Export (B-10):** kein fünfter Exportweg. Export mehrerer Plätze hieße: jeder Platz
    einzeln durch `ResolveExportDoubts`.
11. **Zeiger und Stempel (B-11):** keine Bilddaten außerhalb der Kette. Ein wählbarer Mauszeiger,
    ein Bild-Stempel oder ein Wasserzeichen wäre ein neuer Schritt in der Kette nach dem Brennen
    und vor dem Zuschnitt — mit eigener Leck-Messung.
12. **Zwischenablage-Einlesung (B-12):** der Loader `LoadImageFileIntoEditor` ist der eine
    Einweg. Ein eingefügtes Bild aus der Zwischenablage ginge über denselben Loader-Pfad
    (RAM-only, dieselbe Kette), nie um sie herum.
13. **Lupe im Overlay (B-13):** Zeichnung des Overlays (`snip_overlay_paint.cpp`).
14. **Touch-Verschieben (B-14):** Befehl View-Verschieben (B-1).
15. **Bildzählung (B-15):** Der Leser, der eine Datei öffnet, sagt, wie viele Bilder sie hat
    (`src/native/image_decode_count.*`). Block P zählt: GIF und TIFF aus drei Zahlen — der eigene
    Lauf über die Blockfolge und die Zahl je Leser (GDI+, WIC) —, PNG und WebP aus der Blockfolge.
    Ein Loop über die Bilder ruft je Bild dieselbe
    Kette — Lesen, Boxen, Schwärzen — und dockt an denselben Leser an; der Mehrbild-Export (Encoder für GIF und TIFF, Speicherbudget je Bild) kommt nach einem Spike dazu.
16. **Hinweis im Editor (B-16): mit A9a gebaut** — dieselbe Zähl-Funktion im einen Einweg `LoadImageFileIntoEditor`, eine Zeile „Datei mit N Bildern — geöffnet ist das erste.“, und der Speichern-Dialog verweigert eine vorhandene Datei mit mehreren Bildern als Ziel.
17. **Verdeckte Inhalte messen (B-17):** ein Mess-Schritt ohne Verhalten — Daten hinter dem Bildende, ein TIFF mit Vorschaubild, eine PDF mit Kommentar, Formular, ausgeblendeter Ebene oder eingebetteter Datei: was der Zähler sieht, was die Kopie trägt, was der Renderer anzeigt. Erst das Ergebnis entscheidet über einen Hinweis (T24).
18. **Tastatur für die Aktionen der Wächter-Liste (B-18):** die Liste geht per Tastatur, die Aktionen an einem Eintrag nur mit der Maus; ein Tastenbefehl je Aktion ruft denselben Befehl wie die Maus — in der Rangfolge der Blöcke I und K.
19. **Cloud-Platzhalter erkennen (B-19):** der Wächter unterscheidet eine Datei, die ein
    Synchronisierungsclient nur als Platzhalter hält, von einer lokalen — und öffnet sie nicht,
    statt den Client nachladen zu lassen (T28). Ein Mess-Schritt an einem Rechner mit „Dateien bei
    Bedarf“ steht davor: das Attribut für Platzhalter bleibt auch nach dem Laden gesetzt, am
    Attribut allein ist der Zustand nicht ablesbar.
20. **Ignorierte Dateien wiederfinden (B-20):** die Zahl „Ignoriert“ der Zusammenfassung zählt
    sie (Block P); eine Ansicht „Ignoriert“ mit „Zurückholen“ wäre ein eigener Schnitt an der
    Liste und an der Merkung.

Nicht vorbereitet werden (bewusst, YAGNI): Richtlinienschalter als neue Datei (die
Einstellungsdatei nimmt weitere `schlüssel=wert`-Zeilen auf, wie `diag_pipe=` und
`quick_pattern=`), Rollen- oder Mandanten-Modell (keine Fläche), Speichern des View-Zustands
oder der letzten Region über das Programmende hinaus (RAM-only-Grundsatz).

---

## 6. Verboten in diesem Repo (gilt für jede Umsetzung dieser Blaupause)

- Keine Netzwerk-DLL in der Importtabelle, kein Cloud-Aufruf, kein Telemetrie-Handshake
  (`ROADMAP.md`, Explicit Non-Goals).
- Kein Schreiben von Bildern oder Personendaten auf die Platte außer durch das Export-Gate.
- Keine Kopie des Bildpuffers beim Verschieben; Puffer werden genullt, nie nur freigegeben.
- Keine Region, die nicht beweisbar gezeichnet ist, außer dem fail-safe „das ganze Wort" —
  zu viel deckt ein kosmetischer Verlust, ein lesbarer Name ist ein Leck.
- Keine Schwärzung von Oberflächen-Chrome (Tier 3) — Fehlalarme sind für ein
  Schwärzungsprogramm so schlimm wie Lecks.
- Kein zweiter Code-Pfad für dieselbe Geste: Tastatur, Maus und Touch rufen dieselben Befehle
  auf (Blöcke I, K).
- Kein Fenstertitel, kein Pfad und keine Bilddaten in einem gespeicherten Zustand (Block H).
- Keine Sprachdatei von der Platte, kein übersetztes Erkennungs-Vokabular (Block M).
- Kein Exportweg, der nicht durch `ResolveExportDoubts` geht — auch nicht für die Ablage.
- Kein „sauber“ über einen Teil, der nie gelesen wurde — und keine Stille über eine Datei, die
  sich nicht öffnen ließ: Ungelesenes heißt ungeprüft, in der Liste, in jeder Ansicht, in der Zusammenfassung und vor jedem Schreiben; kein Schreibweg des Programms überschreibt eine vorhandene Datei mit mehreren Bildern (Block P, `docs/SPEC_WALL_GUARD.md`).
