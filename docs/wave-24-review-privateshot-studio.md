# Welle 24 — Kontextblinder Gegentest (Review-Protokoll)

Zwei Läufe von Lesern mit frischem Kontext, ohne Vorgeschichte und nur mit Lese-Rechten, am
2027-01-01. Gegenstand: die Spezifikation von Block P — `docs/SPEC_WALL_GUARD.md`, die
Abnahmezeilen P in `docs/ACCEPTANCE_TESTS.md`, §5 bis §7 von `docs/wave-24-privateshot-studio.md`
und die Rollenmatrix mit den Bedrohungsreihen T17 bis T24 in `DESIGN.md`. Diese Datei gehört zum
Wellenprotokoll und liegt getrennt. Kein Leser änderte eine Datei; jede Änderung ging über die
eigene Hand und ist unten mit Fundstelle genannt. Jeder Befund wurde am Quelltext von `d8b32bb`
nachgelesen, bevor er übernommen oder abgelehnt wurde.

## Teil 1 — Erster Lauf (erste Fassung, vor den Korrekturen)

### 1.1 Läufe

| Leser | Auftrag | Ausgang |
| --- | --- | --- |
| Logik | nur die Spezifikation lesen: die drei Wände, die Abnahmezeilen P, §6 des Protokolls; Widersprüche, Lücken, nicht Prüfbares | Bericht mit Befunden und einem Schlussurteil — **ohne seine ersten Zeilen**: der Anfang ging auf dem Transport verloren. Was von Befund 2 an übermittelt wurde, ist unten aufgelöst; war davor ein Befund, ist er hier nicht behandelt |
| Nutzerweg | derselbe Stoff, Frage nach den Wegen des Nutzers | **kein Befund**: kam nicht zum Lesen; nach fünfzehn Minuten ohne jede Anfrage gestoppt |
| ein zweiter Anbieter | dieselben Aufträge, andere Perspektive | auf diesem Knoten nicht verfügbar; kein Lauf |

Die übernommenen Befunde des ersten Laufs stammen aus einem Bericht. Was dieser nicht sah,
kam aus eigenem Nachlesen am Code (1.4).

### 1.2 Übernommen (Befund, Stelle am Code, Änderung)

| # | Befund | Am Code bestätigt an | Geändert |
| --- | --- | --- | --- |
| 1 | Die Art einer Datei wird nach der Endung entschieden — der Zähler könnte eine GIF mit drei Bildern unter einem anderen Namen übersehen | `file_guard_engine.cpp`: `ClassifyFileKind` entscheidet nach Endung; am Mail-Anhang entscheidet der MIME-Typ; der Decoder bekommt die Endung als Hinweis | Wand, „Woher die Zahl kommt": die Signatur sagt dem Zähler, was er liest; P22; Liste der Stellen im Protokoll §6.1 |
| 2 | Die Mail-Kopie verliert die übrigen Bilder eines Anhangs, ohne es je Anhang zu sagen | die virtuellen Seiten einer Mail tragen je Anhang eine Seite; die Hinweiszeile nennt Seiten und Anhänge, nicht Bilder | Wand: U ist die Summe (N − 1) aller Bildanhänge plus die Zahl der ungeprüften Anhänge; Hinweiszeile „Anhang ‚Name': 1 von N Bildern in der Kopie"; T17; P11 (b) |
| 3 | Der Schritt, der schreibt, urteilt über die Zahl vom Scan — zwischen Scan und Ersetzen kann die Datei ein andere geworden sein | `RedactAndReplaceFinding` vergleicht Größe, Schreibzeit und Fingerabdruck mit dem Scan; `truncated` nimmt die Zahlen der Prüfung | Wand: die Weigerung liest die Zahl der Datei, die sie gerade liest; P9 (Tausch gegen eine Datei gleicher Größe); T23; Entscheidung n |
| 4 | Der Editor ist ein zweiter Schreibweg: „Bearbeiten" öffnet das erste Bild, und das Speichern überschreibt die Ursprungsdatei mitsamt den übrigen Bildern | `ActionEditInScreenshotEditor` (`file_guard_ui.cpp`) öffnet den Lader; der Speichern-Dialog (`win32_action_dispatch.h`) fragt nur nach und überschreibt dann; das Banner der Sitzung (`win32_session_tray.h`, `ApplyGuardFindingPayload`) rät zum Ersetzen der Originaldatei | Wand: Speichern über eine vorhandene Datei mit mehreren Bildern ist verweigert; eine Zeile im Editor sagt, was geöffnet ist; P19, P20; B-16 ist mit A9a gebaut; S12; Entscheidungen l und m |
| 5 | Die Live-Beobachtung an einer teilgeprüften Datei ist nicht je Fall festgelegt | die Merkung der Beobachtung und des Ignorierens ist Größe und Schreibzeit (`IgnoreFindingsMatchingFilter`) | P12 nennt die vier Fälle; Regel 4 der Wand sagt den Begriff „geändert" genau |
| 6 | Die Zusammenfassung nannte eine Zahl, die es als Zeichenkette nicht gibt | die Zusammenfassung (`file_guard_ui.cpp`) hat zwei Zahlen | P7 mit dem genauen Text und einer festen Belegdatei, samt dem Fall „gemischt" und „ignoriert" |
| 7 | Die Vorarbeit benannte nicht, welche Datei sie teilt, und die Doku hatte keinen Eigentümer | `file_guard_engine.cpp` 5760 Zeilen, `file_guard_ui.cpp` 2813 | Tabelle der Teilen in §6.2 mit Naht je Datei; Scheibe A9d für Hilfe, Wiki, READMEs und CHANGELOG; Reihenfolge in A9a |
| 8 | Die Quelltext-Wächter waren eine Aufzählung, keine Liste: ein dritter Weg bliebe unbemerkt | zwei Stellen dekodieren ein fremdes Bild (der Bildzweig, der Bild-Anhang); zwei Wege können eine vorhandene Datei überschreiben (der Speichern-Dialog, das Ersetzen des Wächters) | geschlossene Listen im Abnahmetext; eine Stelle außerhalb der Liste ist rot, eine leere Liste auch |
| 9 | WebP wurde nur gezählt, wo ein Decoder ist; die Zahl kommt aber aus den Blöcken | die Blockfolge ist ohne Decoder lesbar | P3: gezählt auf jedem Knoten, dekodiert nur mit Decoder (`[SKIP]` mit Grund) |
| 10 | Der Zähler liest unbelesene Bytes — seine Puffer müssen genullt werden, und ein gebrochener Blocklauf darf nicht hängen | die Nullung des Wächters deckt rohe Bytes und dekodiertes Bild | P13 um die gelesenen Bytes des Zählers ergänzt; P21; T23 |
| 11 | Die Zahl für PNG war ein „Maximum" ohne Regel für den Bildsteuerungsblock hinter dem ersten Bilddatenblock | nicht am Code prüfbar — die Regel folgt dem Format | Wand: um eins mehr, wenn der erste Bildsteuerungsblock erst nach dem ersten Bilddatenblock kommt; P3 mit dem Fall |
| 12 | Ein TIFF aus einem Foto-Scan kann ein Vorschaubild in den Metadaten tragen; ob der Decoder es mitzählt, ist offen | am Linux-Knoten nicht messbar | Wand nennt es „nicht gemessen"; P2 und der Hand-Test messen es an einer echten Datei |
| 13 | Die Rollenmatrix kannte den Empfänger nicht als jemanden, der dem Urteil des Wächters glaubt | — | `DESIGN.md`: Zeile „Eine Datei aus fremder Hand", Empfängerzeile schärfer, T19 bis T22 mit Stand |
| 14 | Neue Zeichenketten und neue Dateien brauchten einen Wächter, der sie erzwingt | `tests/test_ui_string_catalog.py` hat zwei Listen (`BASELINE`, `CLEAN`); Dateien mit `selftest` im Namen sind ausgenommen | P14: jede neue Datei steht auf der Liste, eine fehlende ist ein Fehler |

### 1.3 Abgelehnt

| Vorschlag | Grund |
| --- | --- |
| Die Merkung des Ignorierens mit der Live-Beobachtung durch einen Inhaltshash vereinheitlichen | Die Merkung ist Größe und Schreibzeit (`IgnoreFindingsMatchingFilter`, `ComputeIgnoreMetadataHash`); ein Hash je Datei wäre ein neuer Lesevorgang im Überwachungspfad. Die Wand sagt jetzt genau den Begriff, der gilt (Regel 4), statt einen anderen zu versprechen |

### 1.4 Eigene Befunde beim Nachlesen (ohne Leser)

| # | Befund | Stelle am Code | Folge |
| --- | --- | --- | --- |
| E1 | Eine Datei, die sich nicht öffnen lässt, verschwindet ohne Eintrag und ohne Zählung; der Zustand „Fehler" wird nie gesetzt | `ScanSingleFileInternal`: ein Schritt ohne Decoder oder abgebrochen endet ohne Eintrag; `ERROR_STATE` kommt in Aufzählung, Ansichten und Beschriftung vor und wird nirgends zugewiesen | vierte Klasse „nicht lesbar" (P16; Entscheidung o); S9 |
| E2 | Drei Lärmregeln überspringen ohne Meldung | `kMinGuardImageBytes` (2 KB), `IsTinyIconOrThumbnailDimensions` (schmaler als 120 px, flacher als 50 px oder quadratisch bis 128 px), `kMaxGuardFileBytes` (80 MB) | als Grenze benannt, nicht geändert — außer bei Dateien mit mehreren Bildern (P17; Entscheidung k); S10 |
| E3 | Die Liste geht per Tastatur, die Aktionen nur mit der Maus | `OnKeyDown` (`file_guard_ui.cpp`): Pfeiltasten, Bild ↑/↓, Pos1/Ende, Links/Rechts | Haken B-18; S11 |
| E4 | Verdeckte Inhalte werden nicht gelesen | kein Zähler für Daten hinter dem Bildende, keine Behandlung von PDF-Kommentaren gefunden | benannte Grenze; T24; Mess-Schritt B-17; S13 |
| E5 | Die Schnellspeicherung ist kein überschreibender Weg | `win32_studio_actions.h`: eindeutiger Name, Schreiben unter vorläufigem Namen, Umbenennen ohne Ersetzen | steht nicht auf der Liste der Schreibwege; W16 |
| E6 | Die Art einer Datei wird an drei Stellen entschieden, nicht an einer | `ClassifyFileKind` mit drei Aufrufern, die Prüfung auf eine Bild-Endung, die MIME-Zuordnung am Anhang | Liste im Protokoll §6.1 berichtigt; P22 nimmt den Fall, dass der Decoder wegen der Endung nicht öffnet: dann „nicht lesbar", nie „sauber" |

## Teil 2 — Zweiter Lauf (überarbeitete Fassung)

Der zweite Lauf las die Fassung mit den vier Klassen, der vierten Ansicht, der Zahl im Schritt,
der schreibt, und der Weigerung am Speicherziel.

### 2.1 Lauf

| Leser | Auftrag | Ausgang |
| --- | --- | --- |
| Logik, frischer Kontext | die überarbeitete Fassung ohne Quelltext: die Wächter-Wand, die Abnahmezeilen P und das Protokoll der Welle; Widersprüche, Lücken, nicht Prüfbares, Wege, die die Liste der Stellen nicht nennt | Bericht nach rund elf Minuten: acht Befunde (A1 bis A8), Schlussurteil „freigegeben mit Auflagen“ — sieben Auflagen vor der Auslieferung von A9a bis A9c |
| ein zweiter Anbieter | derselbe Auftrag, andere Perspektive | auf diesem Knoten nicht verfügbar; kein Lauf |

### 2.2 Befunde (Befund, Stelle am Code, Änderung)

| # | Befund | Am Code bestätigt an | Geändert |
| --- | --- | --- | --- |
| A1 | „Ersetzen“ im Editor könnte ein dritter Schreibweg sein, den die geschlossene Liste nicht nennt | **nicht bestätigt:** `CommitEditorSessionAndReplace` (`file_guard_ui.cpp`) ruft nach der Rückfrage `RedactAndReplaceFinding` — denselben Schritt wie die Liste | keine neue Stelle; die Wand sagt ausdrücklich „aus der Liste oder aus dem Editor gerufen … beides geht durch denselben Schritt“; Protokoll §6.1 nennt den Aufruf |
| A2 | 80 MB ist in P16 die Klasse „nicht lesbar“, in Entscheidung k eine Lärmregel; für eine Datei mit mehreren Bildern unter 2 KB stand nichts fest | `kMaxGuardFileBytes` an der Aufzählung der Dateien und am Einzelschritt; `kMinGuardImageBytes` vor jedem Lesen | Entscheidung k neu gefasst; unter 2 KB gilt für jede Datei, vor jedem Lesen — gezählt in „Ohne Urteil“ (P17) |
| A3 | „sauber“ versprach mehr als geprüft wird: Metadaten, Daten hinter dem Bildende, ein zweites Bild im Dateikörper einer JPEG | kein Zähler für Bytes hinter dem Bildende; `DecodeImageBytesToBGRA` liest genau ein Bild | Einleitung und Vorbestand der Wand definieren „sauber“ (jede Bildseite); JPEG und TIFF als benannte Grenzen; P15 mit Entscheidungsregel; Entscheidung q |
| A4 | Die PNG-Regel ließ Fälle offen (Steuerungsblöcke hinter dem ersten Datenblock, erklärte Zahl 0, erklärte Zahl über der Blockzahl) — und die PNG-Datei von P3 war nach dem Format unzulässig gebaut | nicht am Code prüfbar — die Regel folgt dem Format | das Größere aus Bildfolge-Block und Bildsteuerungsblöcken, plus eins, wenn der erste Steuerungsblock hinter dem ersten Datenblock kommt; Steuerungsblöcke ohne Bildfolge-Block zählen; 0, zu große erklärte Zahl, falsche Länge: nicht bestimmbar; P3 neu gebaut; P21 nimmt die Zahlen |
| A5 | „Je gewählter Ansicht“ stimmte für „Geprüft“ nicht; ignorierte und gemischte Dateien hatten in der Zusammenfassung keinen festen Stand | `files_checked_` ist ein Zähler des Ordner-Scans und steht vor dem Dekodieren; `files_flagged` entsteht aus der offenen Liste je Ansicht; das Ignorieren prüft vor dem Zählen | Wand: zwei Zahlen aus dem Scan, drei aus der Liste; P7 mit dem Stand nach dem Ignorieren und nach dem nächsten Scan; `files_checked` als bewusste Änderung; Entscheidung s; Grenze 12 |
| A6 | Dateien ohne jedes Urteil (Lärmregeln, Endung außerhalb der versprochenen Formate) standen in keiner Zahl; der fünfte Grund fehlte | die Aufzählung nimmt solche Dateien nicht an (`ClassifyFileKind` auf den Namen, Größenschranken); `!ok_stream` endet ohne Eintrag | die Zahl „Ohne Urteil“; der Grund „Prüfung des ersten Bildes abgebrochen“; P17 nennt die Regel über die Maße als „oder“; Entscheidungen k und p; W18 |
| A7 | „Geändert“ hatte in P12 (b) eine andere Bedeutung als Regel 4 versprach | `ComputeIgnoreMetadataHash` (Pfad, Größe, Schreibzeit), `QuickContentFingerprint` (Inhaltsabdruck der Live-Beobachtung), `RedactAndReplaceFinding` (alle drei) | Regel 4 nennt drei Begriffe; P12 (e); Protokoll §6.1 zählt die drei Stellen; Entscheidung r — „Ignorieren“ gilt für die ganze Datei |
| A8 | Kleineres: die Mail-Zeile („wie viele fehlen“), zwei Leser bei GIF und TIFF, das WebP-Urteil ohne Decoder, P11 (c) und P22 nicht entscheidbar, `fcTL` in P4, die Zeitgrenze von P21, die Klammern von P8 | die Leser von Windows sind am Linux-Knoten nicht messbar; der Bild-Anhang wird eine virtuelle Seite | Zeile „Anhang ‚Name‘: 1 von N Bildern in der Kopie“; „die größere Zahl gilt“ in P2 und P21 (zwei Stummeln); `[SKIP]` mit Grund in P3 und P16; P11 (c) und P22 sagen, was grün ist; P4 nimmt `fcTL` im Datenblock; P21: kein Lauf über 2 s; P8 mit genauen Klammern |

### 2.3 Abgelehnt oder nicht bestätigt

| Vorschlag | Grund |
| --- | --- |
| „Ersetzen“ im Editor als dritte Stelle in die Liste der Schreibwege aufnehmen (A1) | am Code nicht bestätigt — es ist ein Aufruf derselben Funktion; eine dritte Stelle in der Liste wäre eine Stelle ohne eigenen Code. Die Wand benennt den Weg ausdrücklich, damit die Prüfung im Quelltext-Wächter ihn findet |
| Übergangene Dateien einzeln melden (die Alternative zu Entscheidung p) | 300 Fotos einer fremden Endung neben drei PNG ergäben 300 Einträge — der Lärm, den die Lärmregeln vermeiden wollen. Die Zahl sagt es |

### 2.4 Advocatus Diaboli des zweiten Laufs

Der Leser fand den Alltagsfall, der bis dahin fehlte: Ein Fax mit fünf Seiten bleibt nach Block P
ein Eintrag — die Lücke steht in der Liste, geschlossen ist sie nicht. Antwort: Das steht jetzt
in den bekannten Grenzen der Wand, im Haken B-15 und im Rahmenplan; Block P verspricht das
Zählen und die Weigerung, nicht die Schwärzung aller Bilder. Die weiteren Punkte („Geprüft: 3 •
Treffer: 0“ neben 300 Dateien ohne Urteil; „Geprüft: 8 • Nicht lesbar: 1“; ignorierte Dateien
sind nicht wiederzufinden) stehen in §10 und §11 des Protokolls.

### 2.5 Schlussurteil

**Freigegeben mit Auflagen — die Auflagen sind eingezogen.** Die Fassung nach dem zweiten Lauf hat
kein Leser mit frischem Kontext gelesen; ein dritter Lauf steht aus und gehört an einen Knoten,
an dem die Messungen von P1 bis P3 und P15 laufen können.
