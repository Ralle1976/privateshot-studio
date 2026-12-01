# Testleitfaden – PrivateShot mit dem Testkorpus

Alle Namen, Anschriften, Konten, Nummern und Mailboxen in diesem Ordner sind **erfunden**. Jede Ähnlichkeit mit
realen Personen, Firmen oder Konten ist Zufall. IBANs und Steuer-IDs tragen gültige Prüfziffern, die Kartennummern
sind die öffentlichen Testnummern der Kartenfirmen.

## Was drin ist

| Ordner | Inhalt | Wofür |
|---|---|---|
| `01_Screenshots` | 15 gerenderte Programmfenster: ERP-Zeitbuchung, Outlook, Chat, Webformular, Klinik-Dienstplan, Kontaktkarte, Personalakte, Adressetiketten, JPEG-Bild, kleines Ticket, Namensliste in einem Satz, englische Mitarbeiterliste, zwei Bilder für den Lern-Test | Screenshot-Editor |
| `02_Webseite` | `kundenportal.html` mit fünf Ansichten (Kunden, E-Mail, Formular, Mitarbeiter, ohne Personendaten) | echte Screenshots aus dem Browser |
| `03_Dateien` | Rechnung, Arbeitsvertrag, Mitarbeiterliste (PDF), Scan-Bewerbung, Foto eines Briefs, zwei E-Mails, eine Outlook-Notiz, ein 60-Seiten-Vertrag | Datei-Wächter |
| `03_Dateien/Nicht_unterstuetzt_Word_Excel_Text` | Word, Excel, Text und CSV mit Personendaten | zeigt die Lücke: der Wächter liest sie nicht |
| `04_Ohne_Personendaten` | Dashboard, Artikelliste, SAP-Anzeige, Logdatei, Städteliste (PDF) – ohne Personendaten | Negativkontrolle: jeder Kasten hier ist ein Fehlalarm |
| `ERWARTET.json` | je Datei: jeder Fund, den eine korrekte Erkennung finden muss | zum Vergleichen |
| `BERICHT.md` | automatische Messung der Erkennung (nach `testkorpus_eval.py`) | Stand der Engine |

## 1. Automatisch messen (zwei Befehle)

```
python benchmarks\make_testkorpus.py      # baut den Ordner Testkorpus neu (löscht den alten)
python benchmarks\testkorpus_eval.py      # lässt die Erkennung über den Korpus laufen → Testkorpus\BERICHT.md
```

Braucht Python mit Pillow, PyMuPDF und openpyxl sowie ein gebautes `build\` (`python build_native.py`).
Der Bericht misst die Schnellerkennung ohne Lernspeicher und ohne Tiefenscan, jede Seite für sich.

So liest du den Bericht: Ein Fund zählt nur als gefunden, wenn **alle** seine Vorkommen rot sind.
Ein gelber Kasten ist ein Prüfkasten. Grün gibt es nur bei isolierten Vornamen (hebt absichtlich nicht ab).
„Nicht markiert" heißt, die Texterkennung hat das Wort gelesen, aber kein Kasten wurde gesetzt.
„Nicht gelesen" heißt, die Texterkennung hat das Wort anders gelesen (zu klein, unscharf, Artefakte).

## 2. Screenshot-Editor prüfen

1. Öffne ein Bild aus `01_Screenshots` in einem Bildbetrachter bei 100 % (nicht verkleinert).
2. Nimm es mit PrivateShot auf (`Strg+Umschalt+S` oder „Monitor wählen").
3. Vergleiche die Kästen mit dem Abschnitt zu dieser Datei in `BERICHT.md` und mit `ERWARTET.json`.
4. Bei gelben Kästen: einmal speichern. Es muss gefragt werden, ob sie vorsorglich geschwärzt werden sollen.

Tipp: Das JPEG `S9_E-Mail_Signatur.jpg` ist so stark komprimiert, dass die Texterkennung nichts daraus lesen
kann. In der Seitenleiste muss dann „Die Texterkennung hat keinen Text gelesen" stehen. Steht dort „Keine
personenbezogenen Daten automatisch erkannt", ist etwas nicht in Ordnung.

## 3. Webseite im Browser prüfen

Öffne `02_Webseite\kundenportal.html` im Browser (kein Internet nötig) und wechsle mit der Leiste oben zwischen
den Ansichten. Nimm jede Ansicht einzeln auf. Die Ansicht „Ohne Personendaten" darf keinen roten Kasten bekommen.
Diese Ansichten sind nicht Teil des automatischen Berichts.

## 4. Datei-Wächter prüfen

1. `F9` → Ordner `Testkorpus\03_Dateien` als überwachtes Ziel hinzufügen → „Bestand jetzt prüfen".
2. Vergleiche, welche Dateien in der Liste stehen:
   - Die Dateien unter `Nicht_unterstuetzt_Word_Excel_Text` erscheinen **nicht**, obwohl sie Personendaten
     enthalten. Das ist die bekannte Lücke des Wächters.
   - Der 60-Seiten-Vertrag muss „50 Seiten geprüft, 10 nicht geprüft" zeigen.
   - Die Mail mit ZIP-Anhang: beim Schwärzen wird das Löschen des Originals nicht angeboten.
3. Markiere eine Datei und schaue in die Vorschau: stimmen die Kästen mit `BERICHT.md`?
4. „2. Sofort schwärzen": es muss eine Kopie `…_geschwaerzt…` neben dem Original geben, das Original bleibt.
5. Menü „Ansicht & Mehr → Datei-Wächter: Originale direkt ersetzen", dann noch einmal schwärzen: jetzt wird
   gefragt, ob das Original überschrieben werden soll.
6. Öffne eine Datei mit „1. Im Editor bearbeiten", verschiebe einen Kasten und übernimm ihn.

## 5. Lern-Test in vier Schritten

Dafür sind `S14_Lernen_Chat_klein_A.png` und `S15_Lernen_Chat_klein_B_verschoben.png` da: gleicher Inhalt,
das zweite Bild ist um ein paar Pixel verschoben, wie ein zweiter Screenshot derselben Stelle. Die acht
Absender stehen klein geschrieben da (`rafael vogel`, `lena winkler` …). Klein geschriebene Wörter kann das
Programm nicht als Name erkennen, deshalb bekommt vor dem Lernen **keiner** der acht einen Kasten.

1. Öffne `S14…A.png` und nimm es auf: kein Name hat einen Kasten.
2. Ziehe einen roten Rahmen um einen der Namen (Vor- und Nachname zusammen) und drücke `F5` (Muster lernen).
   Es sind auch mehrere Rahmen auf einmal erlaubt: das Programm merkt sich alle.
3. Öffne `S15…B.png` und nimm es auf: genau dieser Name muss jetzt von selbst einen roten Kasten haben,
   die anderen nicht.
4. Öffne `F8` → Lernspeicher zurücksetzen, damit der Test beim nächsten Mal wieder gleich beginnt.

Im Portabel-Modus landet der Lernspeicher im Programmordner, sonst unter `%APPDATA%\PrivateShot`.
Zum Kontrollieren: die Datei `privateshot_heuristics.json` darf keinen der Namen als Klartext enthalten.

Automatisch nachgemessen über den Speicherweg des Programms (`PrivateShot.exe --dev-diag` mit acht Kästchen
auf Bild A und Bild B als zweitem Bild): Danach waren auf Bild B alle acht Namen rot, und die Regeldatei
enthielt keinen der Namen als Klartext.

Was das Lernen sonst noch bewirkt: Jedes Speichern, bei dem du einen Namen nachgezogen hast, stellt die
Erkennung ein Stück empfindlicher (höchstens bis 0,25). Am Korpus gemessen, mit dem Wert am Maximum:
727 von 773 Vorkommen rot und 0 Fehlalarme, gegenüber 726 und 0 ohne Lernspeicher.

## 6. Was der Korpus nicht abdeckt

- Echte Screenshots, echte Dokumente, Handschrift, Gesichter, Stempel.
- Word, Excel und PowerPoint im Datei-Wächter.
- Tiefenscan und Lernspeicher (im automatischen Bericht abgeschaltet).
- Die `.msg`-Datei und die Webseite nur von Hand.
