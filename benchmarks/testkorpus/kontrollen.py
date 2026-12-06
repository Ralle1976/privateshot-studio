"""Controls for 04_Ohne_Personendaten: companies, articles, places, amounts, dates, ids — no personal data.
Every red or yellow box the program draws on these files is a false alarm."""
from __future__ import annotations

from pathlib import Path

from .daten import (
    FIRMEN,
    GRAU,
    LINIE,
    MONO12,
    SEGOE14,
    SEGOE16B,
    Blatt,
    Erwartungen,
    ean13,
    fenster,
    speichern,
    tabelle,
)


def c1_dashboard(erw: Erwartungen, ordner: Path, datei: str) -> None:
    b = Blatt(1600, 900)
    fenster(b, "Umsatzübersicht – Musterwerke CRM", 1600)
    for n, (titel, wert) in enumerate((("Umsatz YTD", "1.284.300 €"), ("Offene Aufträge", "1.204"), ("Neukunden", "38"), ("Reklamationsquote", "0,4 %"))):
        x = 24 + n * 390
        b.box(x, 76, x + 370, 176, fill=(246, 248, 251), outline=LINIE)
        b.text(x + 16, 90, titel, SEGOE14, farbe=GRAU)
        b.text(x + 16, 118, wert, SEGOE16B)
    b.text(24, 200, "Top-Kunden", SEGOE16B)
    for n, f in enumerate(FIRMEN):
        b.text(40, 236 + 28 * n, f, SEGOE14)
    orte = ("Musterstadt", "Beispielburg", "Probefeld")
    zeilen = [[f"ART-{48000 + n}", f"Musterteil M-{n + 1}", f"{12 + n},40 €", orte[n % 3], f"{250 + n} Stk"] for n in range(14)]
    tabelle(b, 560, 236, [(130, "Artikel"), (220, "Bezeichnung"), (120, "Preis"), (180, "Lagerort"), (120, "Bestand")], zeilen, SEGOE14, rh=32)
    b.text(24, 860, "Stand: 16.11.2026 08:00 · Werk 1000 · Mandant 001", SEGOE14, farbe=GRAU)
    speichern(b, ordner / datei)


def c2_artikelliste(erw: Erwartungen, ordner: Path, datei: str) -> None:
    b = Blatt(1700, 1000)
    fenster(b, "Artikelliste – Musterwerke ERP", 1700)
    b.text(24, 76, "Artikelliste (16)", SEGOE16B)
    zeilen = [[f"MT-04-{4700 + n}", f"Musterteil M-{n + 1}", ean13(f"4006381{n:05d}"), f"{3 + n},95 €", "1.250,00", FIRMEN[3], "Musterstadt"] for n in range(16)]
    tabelle(b, 24, 124, [(140, "Artikelnummer"), (240, "Bezeichnung"), (170, "EAN"), (110, "Preis"), (120, "Menge"), (240, "Lieferant"), (160, "Lagerort")],
            zeilen, SEGOE14, rh=32)
    speichern(b, ordner / datei)


def c4_sap(erw: Erwartungen, ordner: Path, datei: str) -> None:
    b = Blatt(1600, 900)
    fenster(b, "SAP Easy Access – Benutzer SYSTEM – Mandant 100", 1600)
    b.box(0, 62, 380, 900, fill=(246, 248, 251))
    for n, s in enumerate(("Office", "   Outlook", "Logistik", "   ▾ Materialwirtschaft", "      ME51N Bestellanforderung anlegen",
                           "      ME21N Bestellung anlegen", "      MMBE Bestandsübersicht", "   ▾ Vertrieb", "      VA03 Vertriebsbeleg anzeigen",
                           "   ▸ Produktion", "Controlling", "Personaladministration")):
        b.text(14, 76 + 26 * n, s, SEGOE14)
    b.text(400, 76, "Bestandsübersicht Werk 1000", SEGOE16B)
    zeilen = [[str(1000000 + 234 * n), "1000", f"MUS{n % 4 + 1}", str(250 + 10 * n), "ST", "16.11.2026", f"0{n % 8 + 1}:{n % 60:02d}:13"] for n in range(18)]
    tabelle(b, 400, 124, [(160, "Material"), (90, "Werk"), (140, "Lagerort"), (100, "Menge"), (90, "Einheit"), (160, "Buchungsdatum"), (140, "Uhrzeit")],
            zeilen, SEGOE14, rh=32)
    b.text(400, 760, "Schicht: Frühdienst 06:00 – 14:00 · Status: Reguläre Schicht", SEGOE14, farbe=GRAU)
    speichern(b, ordner / datei)


def c5_log(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """Dark log file: timestamps, ip-like addresses, session and token ids."""
    b = Blatt(1500, 900, (24, 26, 32))
    b.text(16, 14, "produktion.log – 16.11.2026", SEGOE14, farbe=(220, 224, 232))
    vorlagen = ["INFO   Job {n} gestartet auf WERK-1000 (192.0.2.16)", "INFO   Session {s} Benutzer SYSTEM Mandant 100",
                "WARN   Puffer 2048 Bytes, Wiederholung in 30 s", "INFO   Buchung 100000{n} Menge {m} ST Werk 1000",
                "DEBUG  Token 7f3a9c{s} abgelaufen, neu angefordert", "INFO   Zeitstempel 07:{m:02d}:13 synchronisiert"]
    for n in range(26):
        text = f"2026-11-16 07:{n % 60:02d}:{(n * 7) % 60:02d} " + vorlagen[n % 6].format(n=48100 + n, m=250 + n, s=f"{0x3a9f + n:08x}")
        b.text(16, 44 + 32 * n, text, MONO12, farbe=(190, 198, 212))
    speichern(b, ordner / datei)
