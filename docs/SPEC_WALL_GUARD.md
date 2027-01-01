# SPEC_WALL_GUARD — Funktionswand des Datei-Wächters

Die dritte Wand des Produkts. `docs/SPEC_WALL.md` beschreibt, wie ein Bild in den Editor
kommt, und `docs/SPEC_WALL_SESSION.md`, was in der Sitzung danach geschieht; diese Wand hier
beschreibt den Datei-Wächter (`F9`): die Urteile, die er über Dateien abgibt, die Leute
weitergeben, und was er mit ihnen schreibt oder nicht schreibt. Es gilt dasselbe wie dort:
**Verhalten** (was Nutzer sehen und tun), keine Implementierung; fertig ist ein Block erst,
wenn er in `docs/ACCEPTANCE_TESTS.md` nachweisbar grün ist. Die übergreifenden Regeln der
ersten Wand (RAM only, 0 Netzwerk-DLLs, keine Pfade nach außen, ein Editor eine Kette) gelten
hier unverändert.

Der Wächter antwortet in vier Klassen: **Fund** (etwas ist erkannt und steht in Boxen),
**sauber** (jede Bildseite der Datei war geprüft, auf keiner wurde etwas gefunden — Metadaten
und Daten hinter dem Bildende werden nie geprüft), **nicht vollständig geprüft** (ein Teil der
Datei war nie gelesen) und **nicht lesbar** (von einer Datei versprochener Art war nichts
geprüft — sie ließ sich nicht öffnen, oder dieser Rechner hat keinen Decoder für sie). Dateien
ohne jedes Urteil — übergangen oder von einer Endung außerhalb der versprochenen Formate —
stehen als Zahl in der Zusammenfassung. Ein „sauber“ über eine Datei, von der ein Teil nie
gelesen wurde, ist die gefährlichste Antwort des Programms: Der Nutzer gibt die Datei weiter,
weil er dem Urteil glaubt. Und eine Datei, die still übergangen wird, gilt als sauber — ohne
jedes Wort.

Stand: Wave 24 (Spec-Stufe, 2027-01-01), am selben Tag nach dem dritten Lauf des Gegentests
geschärft — neuen Lesern ohne Quelltext, die die Fassung nicht mitverfasst haben
(`docs/wave-24-review-privateshot-studio.md`, Teil 3). **Gebaut und abgenommen ist der Kern der
Scheibe A9a** (Umsetzung am 2027-01-01, `docs/wave-24-privateshot-studio.md`, §6.2; Issue #65):
die Zahl der Bilder (`src/native/image_decode_count.*`, Abschnitt „Woher die Zahl kommt"), die
Weigerung im Schritt, der schreibt (P9, P10 im Schritt selbst, P13, P21, P22), und die Weigerung
des Speichern-Dialogs (P20 — auch bei nicht bestimmbarer Zahl und bei einem Ziel, das sich nicht
zählen lässt). **Nicht gebaut** sind Liste, Zusammenfassung und vierte Ansicht (P5 bis P8, P12,
P16 bis P18, P24), die Hinweiszeilen (P19; P11 nur die Zählung), und P15 bleibt die benannte
Grenze; die Vorarbeit A9v ist nicht getan. Je Zeile: `docs/ACCEPTANCE_TESTS.md`, Abschnitt P;
gemessen: `docs/STAGE4_WAVE24_CROSS_AUDIT.md`. Der Vorbestand unten grenzt ab, was der Wächter vor
Block P tat — am Quelltext gelesen, nicht neu abgenommen; seine Belege stehen in den genannten
Abnahmezeilen, im Selbsttest und in der Hilfe.

---

## Vorbestand — Abgrenzung, gelesen am 2027-01-01

| Was der Wächter heute tut | Beleg |
| --- | --- |
| Er prüft Bilder (PNG, JPEG, BMP, GIF, TIFF, WebP mit Decoder), PDF bis 50 Seiten, `.msg` und `.eml`; welche Art eine Datei hat, sagt ihre Endung | Block A der ersten Wand (A1, A9); die bekannten Grenzen in beiden READMEs |
| Vorgabe ist die geschwärzte Kopie neben dem Original; das Original zu ersetzen schaltet der Nutzer ausdrücklich ein | `--test-file-guard` |
| Seiten über 50 und Anhänge, die weder Bild noch PDF sind, gelten als ungeprüft: Das Original wird nicht ersetzt, die Mail nicht gelöscht; die Kopie trägt die geprüften Teile, die Hinweiszeile nennt, was fehlt | `--test-file-guard`, der Fall mit 51 Seiten und der mit dem ZIP-Anhang |
| Die eigene Ausgabe wird nie erneut geprüft; eine unveränderte Datei nicht zweimal | N9 |
| Ein fremdes oder verändertes Lernpaket wird abgelehnt, ohne zu schreiben | N8, N10 |
| Die Liste geht mit der Tastatur (Pfeiltasten, Bild ↑/↓, Pos1/Ende; Links/Rechts wechseln die Seite); die Aktionen an einem Eintrag sind nur mit der Maus erreichbar | am Quelltext gelesen |
| Er überspringt ohne Eintrag und ohne Zählung: Bilder unter 2 KB; Bilder schmaler als 120 px **oder** flacher als 50 px **oder** quadratisch bis 128 px; alles über 80 MB | am Quelltext gelesen; **Block P ändert diese Zeile teilweise** (80 MB werden die Klasse „nicht lesbar“, die übrigen bleiben und werden gezählt) |
| **Dateien mit einer Endung außerhalb der versprochenen Formate nimmt der Scan nicht an** — ohne Eintrag, ohne Zählung | am Quelltext gelesen; **Block P zählt sie** |
| **Eine Datei, die sich nicht öffnen lässt, steht nirgends** — nicht in der Liste, nicht in der Zählung. Der Zustand „Fehler" ist in Aufzählung, Ansichten und Beschriftung vorhanden und wird nie gesetzt | Ist-Zustand; **Block P ändert diese Zeile** |
| **In der Liste stehen nur Dateien mit einem Fund in einem geprüften Teil.** Dateien, deren geprüfte Teile sauber sind, stehen in keiner Liste und in keiner der drei Ansichten — auch nicht, wenn ein Teil ungeprüft blieb | Ist-Zustand; **Block P ändert diese Zeile** |
| **Ein Bild gilt immer als ein Bild.** Der Wächter liest von einer GIF- oder TIFF-Datei das erste Bild, urteilt über die ganze Datei und schreibt eine Kopie mit genau diesem einen Bild | Ist-Zustand; **Block P ändert diese Zeile — im Schritt, der schreibt, gebaut:** die Zahl kommt aus dem Zähler, und der Wächter ersetzt eine Datei mit mehreren Bildern oder ohne Zahl nicht und schreibt keine Kopie; Urteil und Liste (A9b) folgen |
| Die Zusammenfassung des Ordner-Scans nennt zwei Zahlen: „Geprüft“ — ein Zähler des Ordner-Scans, der jede angenommene Datei nimmt, auch eine, die sich nicht öffnen ließ — und „Treffer“ je gewählter Ansicht: die offenen Einträge mit Fund | am Quelltext gelesen; **Block P ändert „Geprüft“**: eine nicht lesbare Datei zählt dort nicht mehr |

---

## P. Dateien mit mehreren Bildern — und alles, was nicht geprüft war *(Kern der Scheibe A9a gebaut; Liste, Zusammenfassung, Ansicht und Hinweiszeilen offen — A9)*

*N* nennt im Folgenden die Zahl der Bilder einer Datei insgesamt, *U* die Zahl der ungeprüften.
Ist die Zahl nicht zu bestimmen, bleibt sie leer.

### Worüber geurteilt wird

| Datei | Urteil über die Datei |
| --- | --- |
| PNG ohne Bildfolge, JPEG, BMP, WebP ohne Bewegung, GIF oder TIFF mit genau einem Bild | wie bisher: ganz geprüft |
| GIF mit mehreren Bildern, TIFF mit mehreren Seiten, PNG mit Bildfolge, WebP mit Bewegung | **teilgeprüft**: das erste Bild ist geprüft, die übrigen nicht; U = N − 1 |
| Die Zahl lässt sich nicht bestimmen, obwohl das erste Bild dekodiert | **teilgeprüft mit unbekannter Zahl** — nie „sauber“; jede Regel einer Datei mit mehreren Bildern gilt auch hier |
| Eine Datei versprochener Art, von der nichts geprüft wurde: beschädigt, von einem anderen Programm gesperrt oder nicht verfügbar, leer (0 Bytes — ein leeres Bild fällt unter die Regel „unter 2 KB“), geschützt, größer als 80 MB (83 886 080 Bytes), ohne Decoder auf diesem Rechner, Prüfung des ersten Bildes abgebrochen | **nicht lesbar**: nichts geprüft — mit Grund |

### Woher die Zahl kommt

| Format | Zahl N | Zusatzregel |
| --- | --- | --- |
| GIF | aus drei Zahlen, die größte gilt: der eigene Lauf über die Blockfolge (er zählt die Bildbeschreibungen am Blockanfang; fehlt das Schlusszeichen, gibt er keine Zahl) und die Zahl von GDI+ wie von WIC — jeder Leser für sich gefragt, keiner als Ersatz für den anderen. Gibt der eigene Lauf keine Zahl und nennen auch beide Leser keine: nicht bestimmbar | eine Endlos-Schleife mit einem Bild ist ein Bild; Müll hinter dem Schlusszeichen zählt nicht |
| TIFF | aus drei Zahlen, die größte gilt: der eigene Lauf über die Kette der Verzeichnisse (bei einem gebrochenen Verweis gibt er keine Zahl) und die Zahl von GDI+ wie von WIC, jeder für sich gefragt | ein Vorschaubild nur in den Metadaten steht nicht in der Kette: der eigene Lauf zählt es nicht, ein Leser vielleicht — zählt er mehr, gilt seine Zahl; was er zählt, ist nicht gemessen (P2, der Hand-Test) |
| PNG | aus der Blockfolge der Datei: das Größere aus der Zahl im Bildfolge-Block (`acTL`) und der Zahl der Bildsteuerungsblöcke (`fcTL`) | kommt der erste Bildsteuerungsblock erst nach dem ersten Bilddatenblock (`IDAT`), ist das Vorbild ein eigenes Bild — um eins mehr. Bildsteuerungsblöcke ohne Bildfolge-Block werden gezählt wie mit. Die Zahl 0, eine erklärte Zahl über der Zahl der Bildsteuerungsblöcke und ein Blocklauf an falscher Länge gelten als nicht bestimmbar |
| WebP | mit Bewegungsblock: die Zahl der Bildblöcke; ohne: eins | gezählt wird ohne Decoder; dekodiert nur, wo dieser Windows einen WebP-Decoder hat — fehlt er, ist das Urteil „nicht lesbar“ mit diesem Grund |
| JPEG, BMP | eins | ein zweites Bild im Dateikörper einer JPEG wird nicht gezählt — benannte Grenze bis zur Messung (P15); der Wächter behandelt eine solche Datei wie ein Bild |
| jede Art | die Signatur der Datei sagt dem Zähler, was er liest — nicht ihre Endung | |

Warum der eigene Lauf bei GIF und TIFF: GDI+ und WIC sind getrennte Stapel mit eigenen Lesern,
doch eine Zusicherung, dass sie nichts gemeinsam lesen, gibt es nicht — und der Decoder des
Programms fragt heute nur einen von beiden (den zweiten erst, wenn der erste scheitert). Nur der
eigene Lauf läuft auf jedem Knoten, nicht nur mit Windows; er ist der Teil der Zahl, der am
Linux-Knoten geprüft wird.

### Was Nutzer sehen

| Situation | Verhalten |
| --- | --- |
| Ordner-Scan oder Live-Beobachtung trifft eine teilgeprüfte Datei, das erste Bild hat Fundstellen | Eintrag in der Liste wie bei jedem Fund: Boxen des ersten Bildes; hinter dem Dateinamen „(1 Bild geprüft, U nicht geprüft ⚠)“ |
| Dasselbe, das erste Bild ist sauber | **steht gleichwohl in der Liste**: ohne Boxen, mit der Kennzeichnung „Nicht geprüft“ anstelle eines Funds, mit derselben Klammer und der Hinweiszeile |
| Die Zahl ist nicht bestimmbar | Klammer „(1 Bild geprüft, Zahl nicht bestimmbar ⚠)“; die Hinweiszeile sagt: „⚠ Nicht geprüft: die Zahl der weiteren Bilder ist nicht bestimmbar. Der Wächter prüft nur das erste Bild dieser Datei — die übrigen sind ungeprüft und könnten Personendaten tragen.“ |
| Hinweiszeile eines Eintrags mit ungeprüften Bildern | „⚠ Nicht geprüft: U weitere Bilder. Der Wächter prüft nur das erste Bild dieser Datei — die übrigen sind ungeprüft und könnten Personendaten tragen.“ (bei einem: „1 weiteres Bild“) |
| PDF mit Seiten über dem Prüflimit, Mail mit ungeprüftem Anhang — mit oder ohne Fund in den geprüften Teilen | stehen in der Liste; Klammer und Hinweiszeile wie bisher („(50 Seiten geprüft, 1 nicht geprüft ⚠)“); die Kopie der geprüften Teile bleibt erlaubt |
| Eine Datei lässt sich nicht öffnen, oder die Prüfung ihres ersten Bildes bricht ab | Eintrag mit der Kennzeichnung „Nicht lesbar“ und dem Grund („Bild konnte nicht dekodiert werden“, „von einem anderen Programm gesperrt oder nicht verfügbar“, „Datei ist leer“, „kein WebP-Decoder auf diesem Rechner“, „größer als 80 MB“, „Dokument ist geschützt oder beschädigt“, „Prüfung des ersten Bildes abgebrochen“); ohne Vorschau, ohne Klammer; die einzige Aktion ist „Ignorieren“ — und die endet, sobald sich die Datei öffnen lässt |
| Eine nicht vollständig geprüfte oder nicht lesbare Datei kommt neu in den Ordner | die Live-Beobachtung meldet sie einmal: „Nicht vollständig geprüft: ‚Name‘“ oder „Nicht lesbar: ‚Name‘“ — nie als Fund. Mit anderem Inhalt kommt die Meldung erneut, mit gleichem Inhalt nicht |
| Zusammenfassung des Ordner-Scans | „Geprüft: N Dateien • Treffer: M • Nicht vollständig geprüft: K • Nicht lesbar: A • Ohne Urteil: X • Ignoriert: Q“. „Geprüft“ zählt die Dateien, von denen etwas geprüft wurde — die nicht vollständig geprüften mitgerechnet; nicht lesbare zählt nur ihre eigene Zahl. „Treffer“, „Nicht vollständig geprüft“ und „Nicht lesbar“ zählen die offenen Einträge der gewählten Ansicht: eine Datei mit Fund und ungeprüften Teilen steht bei „Treffer“ und bei „Nicht vollständig geprüft“; ein Eintrag ohne Fund ist nie ein Treffer. „Ohne Urteil“ zählt über alle Ansichten die Dateien, die keinen Eintrag bekamen: die Lärmregeln und die Endungen außerhalb der versprochenen Formate. „Ignoriert“ zählt die Dateien des Scans, die ignoriert sind — sie stehen in keiner Liste, aber in dieser Zahl. „Geprüft“, „Ohne Urteil“ und „Ignoriert“ sind Zahlen des letzten Ordner-Scans und ändern sich erst mit dem nächsten; die drei Zahlen der Einträge folgen der Liste sofort. **Die Zahlen lassen sich nachrechnen:** unmittelbar nach einem abgeschlossenen Ordner-Scan gilt Geprüft + Nicht lesbar + Ohne Urteil + Ignoriert = Zahl der Dateien, die der Scan angetroffen hat, Unterordner eingerechnet — ohne die eigene Ausgabe des Programms (`_geschwaerzt`; sie wird nie geprüft, N9) und ohne Dateien aus ausgeschlossenen Ordnern (sie gehören nicht zum Scan). Ein abgebrochener Scan trägt bis zum nächsten den Zusatz „— Scan abgebrochen“; die Rechnung gilt dann für die erreichten Dateien. Was die Live-Beobachtung nach dem Scan meldet, kommt zu den drei Zahlen der Einträge |
| Die drei Ansichten (DSGVO-Kontext, Harte Daten, Alle) | zeigen jeden nicht vollständig geprüften und jeden nicht lesbaren Eintrag — in allen dreien. Die Kennzeichnung „Nicht geprüft“ oder „Nicht lesbar“ steht immer; Boxen zeigt der Eintrag nur in der Ansicht seiner Fundklasse und in „Alle“; in der anderen Fundklasse steht statt ihrer der Vermerk „Fund in ‚Harte Daten‘“ oder „Fund in ‚DSGVO-Kontext‘“ |
| Die vierte Ansicht „Nicht geprüft“ | zeigt nur diese Einträge; „Ignorieren“ fasst hier genau sie zusammen — nach einer Rückfrage, die nicht „als unbedenklich“ sagt, denn geprüft wurde nichts: „%d Einträge in der Ansicht ‚Nicht geprüft‘ ignorieren? Davon %d mit Fund im ersten Bild, %d nicht lesbar. Nicht geprüfte Bilder bleiben ungeprüft; ignorierte Dateien stehen in keiner Liste mehr — die Zahl ‚Ignoriert‘ führt sie weiter.“ Voreinstellung „Nein“. In den drei anderen Ansichten fasst „Ignorieren“ nur Einträge mit Fund zusammen. Ihre Rückfrage bleibt die heutige — „Alle %d aktuell angezeigten offenen Einträge in der Ansicht „%s“ als unbedenklich ignorieren?“ und „(Es werden nur SHA-256 Metadaten-Hashes gemerkt — 0 Klartext auf der Festplatte.)“ — und bekommt einen mittleren Satz, sobald einer der Einträge ungeprüfte Teile hat: „Davon %d mit Bildern oder Teilen, die nie geprüft wurden — sie bleiben ungeprüft; die Dateien stehen danach in keiner Liste mehr, die Zahl ‚Ignoriert‘ führt sie weiter.“ Ohne solchen Eintrag bleibt der Wortlaut der heutige. Voreinstellung „Nein“. In „Alle“ stehen dieselben Einträge ebenfalls |
| „Ignorieren“ an einem solchen Eintrag | gilt für die ganze Datei — auch für ihre ungeprüften Teile. Sie verlässt sofort jede Ansicht und jede Zahl der Einträge; in „Geprüft“ bleibt sie bis zum nächsten Ordner-Scan gezählt, danach steht sie in „Ignoriert“ — wie bei jedem Fund. Ein neuer Blick auf die ungeprüften Bilder kommt erst, wenn die Datei sich ändert. **Ausnahme die nicht lesbare Datei:** sie öffnet der Wächter bei jedem Ordner-Scan einmal erneut. Bleibt sie unlesbar, bleibt sie ignoriert — ohne Eintrag, ohne Meldung. Lässt sie sich öffnen, endet das Ignorieren auch bei gleicher Größe und gleichem Schreibzeitpunkt, und die Datei tritt mit ihrem neuen Urteil an |
| Die Datei wird später lesbar oder vollständig — sie wurde neu geschrieben oder ersetzt | bei der nächsten Prüfung tritt ihr neues Urteil an die Stelle des Eintrags: Fund, sauber oder weg |

### Was der Wächter schreibt — und was nicht

| Aktion | Verhalten |
| --- | --- |
| „Original ersetzen“ — aus der Liste oder aus dem Editor gerufen, und auch wenn das Ersetzen eingeschaltet ist; beides geht durch denselben Schritt | **nie** an einer Datei mit mehreren Bildern oder ungeprüften Teilen, und nie an einer nicht lesbaren. Das Original bleibt Byte für Byte, mit seinem Zeitstempel |
| „Sofort schwärzen & Kopie erstellen“ an einer Bilddatei mit mehreren Bildern | **nichts.** Die Schaltfläche ist ausgegraut; die Zeile daneben sagt: „Diese Datei hat N Bilder. Der Wächter schwärzt nur das erste und schreibt deshalb keine Kopie — eine Kopie hätte nur dieses eine Bild.“ Bei nicht bestimmbarer Zahl: „Die Zahl der Bilder dieser Datei ist nicht bestimmbar. Der Wächter schwärzt nur das erste und schreibt deshalb keine Kopie.“ Keine Datei entsteht, auch keine vorläufige |
| Wird einer der Wege dennoch gerufen (Tastatur, Selbsttest, ein anderer Aufrufer) | der Wächter verweigert mit derselben Begründung. Die Weigerung sitzt im Schritt, der schreibt, und liest die Zahl der Datei, die er gerade liest — nicht die vom Scan. Zahl und Abdruck kommen aus diesem einen Lesen, und die Datei ist von diesem Lesen an bis zum Schreiben gegen Ändern und Tauschen gesperrt; ein zweites Lesen für die Zahl gibt es nicht. Beim Scan gilt dasselbe: der Zähler liest den Stand, aus dem das erste Bild dekodiert wird |
| „Löschen“ aus dem Menü des Wächters an einer Datei mit mehreren Bildern (Papierkorb oder sicheres Überschreiben) | **bleibt erlaubt** — es ist der Entschluss des Nutzers, die ganze Datei zu vernichten, kein Schritt, der etwas als sauber zurückließe. Die Rückfrage sagt es: „Diese Datei hat N Bilder, U davon wurden nie geprüft. Die ganze Datei wird gelöscht — auch die ungeprüften Bilder.“ Voreinstellung „Nein“. Die Nachfrage „Original jetzt in den Papierkorb“, die nach einer erstellten Kopie steht — der zweite Aufrufer desselben Schritts —, erscheint an einer solchen Datei nie: es gibt keine Kopie. Ihr Wortlaut, wo sie steht — der heutige, Voreinstellung „Nein“: „Geschwärzte Kopie erstellt: ‚Pfad‘. Das Original ‚Name‘ ist unverändert und enthält weiterhin personenbezogene Daten. Ja = Original jetzt in den Papierkorb verschieben. Nein = Original behalten (Eintrag bleibt in der Liste).“ Auch an einer PDF mit Seiten über dem Prüflimit und an einer Mail mit ungeprüftem Anhang erscheint sie nie: die Kopie ist unvollständig, und statt ihrer steht die Meldung „Kopie erstellt (unvollständig)“ mit allein „OK“. An einem nicht lesbaren Eintrag ist das Menü nicht erreichbar |
| PDF mit Seiten über dem Prüflimit, Mail mit ungeprüftem Anhang | die Kopie der geprüften Teile ist erlaubt, wie bisher; Ersetzen und Löschen sind verweigert |
| „Bearbeiten“ an einer Datei mit mehreren Bildern | öffnet das erste Bild im Editor. Eine Zeile sagt: „Datei mit N Bildern — geöffnet ist das erste. Der Wächter ersetzt diese Datei nicht und schreibt keine Kopie. Wer nur dieses Bild braucht, speichert es unter eigenem Namen.“ Dasselbe gilt für Öffnen und Ablegen einer solchen Datei im Editor |
| Speichern des Editors auf eine vorhandene Datei mit mehreren Bildern — auch auf die, aus der das Bild stammt, und auch bei nicht bestimmbarer Zahl | **verweigert** mit derselben Begründung; Bytes vor = nach |
| Mail mit Bild-Anhängen | U ist die Summe (N − 1) aller Bildanhänge plus die Zahl der ungeprüften Anhänge. Die Mail gilt als nicht vollständig geprüft: „Original löschen“ nie; die Kopie ist das abgeflachte PDF; die Hinweiszeile nennt je Anhang: „Anhang ‚Name‘: 1 von N Bildern in der Kopie“ |

### Harte Regeln (gelten für jede Dateiart)

1. **Kein „sauber“ über Ungelesenes.** War ein Teil der Datei nie gelesen, lautet das Urteil
   „nicht vollständig geprüft“ — in der Liste, in der Zusammenfassung und in jeder Meldung.
   (P1, P5, P6, P8, P16)
2. **Ungeprüft zerstört nichts — und nichts Überlebendes gilt als sauber.** Der Wächter ersetzt
   nie eine Datei mit ungeprüften Teilen und löscht nie ein Original, das ungeprüfte Teile hat —
   auch nicht nach einer Kopie der geprüften Teile; und kein Speichern des Programms
   überschreibt eine vorhandene Datei mit mehreren Bildern. „Löschen“ aus dem Menü ist der
   Entschluss des Nutzers, die ganze Datei zu vernichten — erlaubt, mit der Zahl in der
   Rückfrage. (P9, P10, P19, P20, P23)
3. **Ungeprüft schreibt nichts Überraschendes.** Was eine Kopie verlöre, sagt die Hinweiszeile,
   bevor geschrieben wird; bei einer Bilddatei mit mehreren Bildern wird deshalb gar keine
   Kopie geschrieben, bei einer Mail steht je Anhang dar, was fehlt. (P8, P10, P11)
4. **Ohne Urteil ist nicht sauber.** Was sich nicht öffnen ließ, steht mit seinem Grund in der
   Liste; was übergangen wurde, steht als Zahl in der Zusammenfassung. (P16, P17)
5. **Das erste Bild bleibt geprüft.** Ein Fund im ersten Bild steht in Boxen, wie bisher. (P5)
6. **Jede Zahl am Selbsttest ist gemessen.** Jede Abnahmezeile von Block P nennt ihre Datei,
   ihre Zahl und was geschrieben wurde oder nicht — und jede Zeile des Selbsttests, die ein
   Urteil oder ein Schreiben belegt, ebenso (Datei, Zahl, `written=`). Ein Feld, das fehlt, ist
   rot; ein `[SKIP]` mit Grund ist kein Beleg. (P1 bis P24, gelesen an den Zeilen des Selbsttests)

### Bekannte Grenzen (bewusst akzeptiert für A9)

- **Keine Schwärzung über alle Bilder.** Der Wächter prüft und schwärzt ein Bild; was eine GIF-,
  TIFF-, PNG- oder WebP-Datei darüber enthält, bleibt ungeprüft und ungeschwärzt. Jede Datei
  dieser Art trägt das im Urteil. Wer alle Bilder braucht, bekommt sie in diesem Block nicht:
  ein mehrseitiges Fax bleibt ein Eintrag, bearbeitbar ist das erste Bild („Bearbeiten“, dann
  Speichern unter eigenem Namen). Alle Bilder prüfen und exportieren ist Haken B-15.
- **Verdeckte Inhalte** werden nicht gelesen und nicht gezählt: Daten hinter dem Bildende (hinter
  dem Schluss einer GIF, hinter `IEND`, nach `EOI`), Metadaten und Vorschaubilder; in einer PDF
  Kommentare, Formulare, ausgeblendete Ebenen und eingebettete Dateien. Ob der Renderer von
  Windows Kommentare anzeigt, ist nicht gemessen. Die Kopien des Wächters tragen nichts davon —
  sie entstehen aus Pixeln oder als neue PDF. Mess-Schritt: Haken B-17.
- **Nicht gezählt:** ein zweites Bild im Dateikörper einer JPEG (bis zur Messung, P15); ein
  Vorschaubild in den Metadaten eines TIFF, das kein Leser mitzählt.
- **Welches Bild einer animierten WebP geprüft ist, ist nicht gemessen** — der erste Bildblock
  oder die Zeichenfläche der Datei. „Sauber“ ist eine solche Datei nie; P3 misst es am
  Windows-Knoten (Zeichenfläche magenta, erster Bildblock rot — geprüft muss rot sein).
- **Platzhalter einer Cloud-Synchronisierung** („Dateien bei Bedarf“) erkennt der Wächter
  nicht. Öffnet er eine, lädt der Synchronisierungsclient sie nach — der Wächter selbst lädt
  nichts, er hat keine Netzwerkbibliothek. Offline gelingt das Öffnen nicht; die Datei steht
  dann als „nicht lesbar“ mit dem Grund „gesperrt oder nicht verfügbar“. Nicht gemessen;
  Haken B-19.
- **Übergangen ohne Eintrag, gezählt als „Ohne Urteil“:** Bilder unter 2 KB — vor jedem Lesen,
  auch bei mehreren Bildern; Bilder schmaler als 120 px **oder** flacher als 50 px **oder**
  quadratisch bis 128 px — bei einer Datei mit mehreren Bildern greift diese Regel nicht;
  Dateien mit einer Endung außerhalb der versprochenen Formate — auch wenn ihr Inhalt ein Bild
  ist (HEIC, AVIF und andere hat dieser Wächter nicht versprochen).
- **Ignoriert heißt fort:** eine ignorierte Datei steht in keiner Ansicht, bis sie sich ändert —
  wie bei jedem Fund. Die Zahl „Ignoriert“ der Zusammenfassung führt sie weiter; eine im Zustand
  „nicht lesbar“ ignorierte Datei kehrt zurück, sobald sie sich öffnen lässt. Eine Liste der
  ignorierten Dateien gibt es nicht (Haken B-20).
- **Die Aktionen der Wächter-Liste** (Kopie, Ersetzen, Ignorieren, Bearbeiten, Löschen) sind nur
  mit der Maus erreichbar; die Liste selbst geht per Tastatur (Haken B-18).

### Übergreifende Regeln des Wächters

1. **Ein Urteil je Datei, aus drei Zahlen.** Geprüft, ungeprüft und gefunden sind Zahlen einer
   Datei; keine davon wird aus einer anderen geschlossen. (P1, P2, P3, P7, P16, P17)
2. **Ein Schritt des Schreibens.** Kopie wie Ersetzen gehen durch denselben Schritt — aus der
   Liste gerufen wie aus dem Editor; dort steht die Weigerung, und zwar für jede Datei mit
   ungeprüften Teilen — die Zählung gehört zum Urteil, nicht zur Dateiart. Wege, die eine
   vorhandene Datei überschreiben oder löschen können, sind vier: der Speichern-Dialog des
   Editors und das Ersetzen des Wächters — es ersetzt das Original durch die Kopie und löscht
   bei einer Mail das Original nach der erstellten PDF; an beiden steht die Weigerung: im
   Speichern-Dialog am Ziel, im Ersetzen im Schritt selbst —, das Löschen aus dem Menü des
   Wächters — dort steht die Zahl in der Rückfrage — und die Nachfrage nach einer erstellten
   Kopie („Original jetzt in den Papierkorb“) — sie ruft denselben Schritt wie das Menü und
   steht an einer Datei mit ungeprüften Teilen nie. Der löschende Schritt hat außer dem
   Selbsttest genau diese zwei Aufrufer. Nicht auf der Liste: die Schnellspeicherung
   (eindeutiger Name, Schreiben unter vorläufigem Namen, Umbenennen ohne Ersetzen), das Löschen
   einer vorläufigen Datei nach einem fehlgeschlagenen Schreiben, das Ersetzen der eigenen
   Dateien des Programms (Einstellungen, Lernprofil, Lernpaket) und das Ziel einer Kopie — ist
   der Name `Name_geschwaerzt` vergeben, nimmt sie ` (2)`, ` (3)` …: eine vorhandene Datei wird
   dort nie überschrieben. Sie schreiben nie über eine Datei des Nutzers. (P9, P10, P19, P20, P23)
3. **Jede Datei, die der Wächter schreibt, ist entweder ganz geprüft, oder ihre Hinweiszeile
   nennt genau, was ihr fehlt.** (P8, P10, P11)
4. **„Geändert“ hat je Vorgang seinen festen Begriff.** Das Ignorieren endet an anderer Größe
   oder anderem Schreibzeitpunkt — das Ignorieren einer nicht lesbaren Datei schon, wenn sie
   sich öffnen lässt. Die Live-Beobachtung meldet eine Datei mit gleichem Inhalt nicht erneut.
   Der Schritt, der schreibt, verlangt vom Ziel gleichen Inhalt, gleiche Größe und gleichen
   Schreibzeitpunkt wie bei der Prüfung — sonst verweigert er. (P12, P24)
5. **Ein Lesen für Zahl und Bild.** Der Zähler liest denselben gelesenen Stand, aus dem das
   erste Bild dekodiert wird — beim Scan wie im Schritt, der schreibt. (P9, P13)

Jede nummerierte Regel beider Listen nennt in Klammern die Abnahmezeilen, die sie prüfen
(`docs/ACCEPTANCE_TESTS.md`, Tabelle P); ein Test liest die Wand danach — eine Regel ohne
Verweis ist rot, ein Verweis auf eine Zeile, die es nicht gibt, auch.
