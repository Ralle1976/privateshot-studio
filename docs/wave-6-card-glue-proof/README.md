# Visual proof: a card glued to its label

The rendered scene, a form field with the card number **without** a space
between the label and the first group - exactly how a form with a column-less
label draws it. GDI with ClearType, read by `Windows.Media.Ocr`.

| Datei | Was sie zeigt |
|---|---|
| `szene-vorher.png` | die gerenderte Szene (Eingangsbild) |
| `szene-nachher.png` | dieselbe Szene (identisch - der Unterschied steckt in der **geschriebenen** Datei) |
| `karte-geklebt-vorher.png` | die Datei, die die App **vor** der Regel geschrieben hat: die Kartennummer **im Klartext** |
| `karte-geklebt-nachher.png` | die Datei, die die App **nach** der Regel geschrieben hat: die Zeile **geschwaerzt** |

## Was `Windows.Media.Ocr` daraus liest

| Token | |
|---|---|
| `Kartennummer:5555` | Label und erste Gruppe **verschmolzen** |
| `4444`, `3333` | die mittleren Gruppen |
| `1`, `1`, `1`, `1` | die letzte Gruppe **zerschnitten** |

Die Kartenregel startete nur bei einem Wort, das **ausschliesslich** Ziffern
enthaelt - ein angeklebtes Wort war kein Kartenanfang, die Regel griff nie.

## Die Messung

Der Vorher-Zustand wurde durch **Rueckbau des Commits und Neubau** hergestellt
(`git checkout HEAD -- <vier Dateien>`, `python build_native.py`), nicht
behauptet. Beide Zustaende sind dieselbe gerenderte Szene, dieselbe Engine,
derselbe Erkennungsweg.

| | Regionen | Ergebnis in der geschriebenen Datei |
|---|---|---|
| **vorher** | **0** | die komplette Kartennummer lesbar - 142 Spalten lesbare Tinte |
| **nachher** | **1** (`REDACT`) | 0 Spalten lesbare Tinte - die ganze Zeile ist geschwaerzt |

## Die Kontrollen

Drei Kontrollszenen, **vorher und nachher gemessen, unveraendert**: die
getrennte Karte (`Kartennummer: 5555 ...`) wird weiterhin nur ueber die Ziffern
geschwaerzt, die 13-stellige EAN-13-Artikelnummer weiterhin vom
Token-Klassifikator und **nicht** von der Kartenregel beansprucht, ein
vierstelliger Betrag an einem Label weiterhin gar nicht.

Die Kartennummer `5555 4444 3333 1111` stammt aus dem erfundenen Inventar des
Testkorpus (`benchmarks/testkorpus/daten.py`) - es sind keine echten Daten.
