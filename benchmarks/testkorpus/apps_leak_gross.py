"""Large-type desktop layouts (issue #5): three screens whose personal data is set big.

The scenes S16..S25 print their names, mailboxes and numbers at 11 to 18 px - the
type of a form, a list or a terminal. A pixelate of 12 px blocks and a blur erase
that comfortably, which says nothing about the type a screenshot hits just as
often: a slide, a name tag under a video, a caption line, a spreadsheet at 200 %
zoom. There a letter is two to five times as tall, and a blur whose radius did not
grow with it left the slide's name legible - the reason the blur radius follows
the height of its box since wave 20. These three scenes are that case, for every
redaction style.

Every name, address, number and mailbox comes from the shared invented inventory in
daten.py - nothing here is real, nowhere else in the corpus is the type this large.
"""
from __future__ import annotations

from pathlib import Path

from .daten import (
    ADRESSE,
    ANJA,
    ANNA,
    BIRTE,
    CLAUDIA,
    DUNKEL,
    EMAIL,
    GRAU,
    HELL,
    IBAN,
    KATHARINA,
    KENAN,
    LINIE,
    MAX,
    NAME,
    PETRA,
    SEGOE11,
    SEGOE14,
    SEGOE14B,
    SEGOE18,
    TELEFON,
    TOMASZ,
    WEISS,
    YUSUF,
    Blatt,
    Erwartungen,
    fenster,
    gruppen,
    schrift,
    speichern,
)

SEGOE26, SEGOE28, SEGOE34 = schrift("segoeui.ttf", 26), schrift("segoeui.ttf", 28), schrift("segoeui.ttf", 34)
SEGOE26B, SEGOE30B, SEGOE44B, SEGOE66B = (schrift("segoeuib.ttf", 26), schrift("segoeuib.ttf", 30),
                                          schrift("segoeuib.ttf", 44), schrift("segoeuib.ttf", 66))
MONO30 = schrift("consola.ttf", 30)


def s26_praesentation_folie(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """Full-screen slide: the board member's name in the title band, white and 44 px bold,
    the contact block and the donation account below at 34 px. The slide title and the
    time of the press conference stay readable (false-alarm probes)."""
    b = Blatt(1600, 900, (250, 251, 254))
    b.box(0, 0, 1600, 380, fill=(28, 58, 108))
    b.text(80, 84, "Jahresergebnis 2026", SEGOE66B, farbe=WEISS)
    erw.add_bleibt_lesbar(datei, "Jahresergebnis 2026", "Ein Folientitel ist kein Personendatum")
    b.text(80, 288, "Vorstand: " + MAX.name, SEGOE44B, farbe=WEISS)
    erw.add(datei, NAME, MAX.name)
    b.text(80, 500, MAX.mail, SEGOE34, farbe=DUNKEL)
    erw.add(datei, EMAIL, MAX.mail)
    b.text(80, 560, MAX.tel, SEGOE34, farbe=DUNKEL)
    erw.add(datei, TELEFON, MAX.tel)
    b.text(80, 664, "Spendenkonto", SEGOE28, farbe=GRAU)
    b.text(80, 708, gruppen(MAX.iban), MONO30)
    erw.add(datei, IBAN, gruppen(MAX.iban))
    b.text(80, 836, "Q4 2026   Bilanzpressekonferenz   14:30 Uhr", SEGOE18, farbe=GRAU)
    erw.add_bleibt_lesbar(datei, "14:30", "Eine Uhrzeit ist kein Geburtsdatum")
    speichern(b, ordner / datei)


def s27_videokonferenz(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """Video call on a dark theme: the speaker's name tag in 30 px bold white over the
    picture, a caption line of 28 px naming the sender and spelling out a mailbox. The
    participant list and the chat carry two more people at their normal size."""
    b = Blatt(1400, 880, (26, 28, 32))
    b.box(0, 0, 1400, 40, fill=(44, 46, 52))
    b.text(16, 10, "Teamcall - Abstimmung Projekt Nord", SEGOE14, farbe=(228, 228, 232))
    b.box(16, 56, 1016, 636, fill=(74, 82, 94))
    b.box(32, 568, 1016, 622, fill=(18, 18, 22))
    b.text(48, 578, ANNA.name, SEGOE30B, farbe=WEISS)
    erw.add(datei, NAME, ANNA.name)
    b.box(16, 648, 1016, 768, fill=(18, 18, 22))
    b.text(32, 660, KENAN.name + ": Die Unterlagen gehen an", SEGOE28, farbe=WEISS)
    erw.add(datei, NAME, KENAN.name)
    b.text(32, 710, KENAN.mail, SEGOE28, farbe=WEISS)
    erw.add(datei, EMAIL, KENAN.mail)
    b.box(1032, 56, 1384, 636, fill=(36, 38, 44))
    b.text(1050, 68, "Teilnehmer (4)", SEGOE14B, farbe=(228, 228, 232))
    y = 104
    for person in (BIRTE, KATHARINA):
        b.text(1050, y, person.name, SEGOE14, farbe=(228, 228, 232))
        erw.add(datei, NAME, person.name)
        b.text(1050, y + 24, person.mail, SEGOE11, farbe=(160, 165, 175))
        erw.add(datei, EMAIL, person.mail)
        y += 64
    b.box(1032, 652, 1384, 864, fill=(36, 38, 44))
    b.text(1050, 664, "Chat", SEGOE14B, farbe=(228, 228, 232))
    b.text(1050, 700, TOMASZ.name + ":", SEGOE14B, farbe=(228, 228, 232))
    erw.add(datei, NAME, TOMASZ.name)
    b.text(1050, 724, "Ich lade die Dateien gleich hoch.", SEGOE14, farbe=(228, 228, 232))
    b.text(1050, 780, "Aufnahme laeuft seit 14:32 Uhr", SEGOE11, farbe=(150, 150, 160))
    erw.add_bleibt_lesbar(datei, "14:32", "Ein Zeitstempel der Aufnahme ist kein Geburtsdatum")
    speichern(b, ordner / datei)


def s28_tabelle_gezoomt(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """Spreadsheet at 200 % zoom: six rows of names, streets, postcodes, towns and phone
    numbers in 26 px. Postcode and town are two cells of one address item."""
    b = Blatt(1600, 900)
    fenster(b, "Tabellenkalkulation - Adressen.xlsx - Zoom 200 %", 1600)
    b.box(16, 74, 1584, 110, outline=LINIE)
    b.text(30, 82, "B7", SEGOE14, farbe=GRAU)
    b.text(120, 80, "Adressen Projekt Nord", SEGOE26)
    spalten = [(400, "Name"), (400, "Strasse"), (150, "PLZ"), (280, "Ort"), (300, "Telefon")]
    x = 50
    for breite, titel in spalten:
        b.text(x, 128, titel, SEGOE26B, farbe=GRAU)
        x += breite
    b.linie(40, 170, 1570, 170)
    y = 180
    for person in (PETRA, TOMASZ, CLAUDIA, KATHARINA, ANJA, YUSUF):
        erw.add(datei, NAME, person.name)
        erw.add(datei, ADRESSE, person.strasse)
        erw.add(datei, ADRESSE, f"{person.plz} {person.ort}")
        erw.add(datei, TELEFON, person.tel)
        x = 50
        for (breite, _titel), text in zip(spalten, (person.name, person.strasse, person.plz, person.ort, person.tel)):
            b.text(x, y + 22, text, SEGOE26)
            x += breite
        b.linie(40, y + 78, 1570, y + 78)
        y += 84
    b.box(0, 862, 1600, 900, fill=HELL)
    b.text(20, 872, "Zoom: 200 %    Blatt 1 von 3", SEGOE14, farbe=GRAU)
    erw.add_bleibt_lesbar(datei, "200 %", "Eine Zoomstufe ist kein personenbezogenes Datum")
    speichern(b, ordner / datei)
