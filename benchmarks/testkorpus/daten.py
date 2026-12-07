"""Invented people, fonts, drawing helpers and the expectation registry for the test corpus.

Every name, address, number and mailbox is invented. IBANs get valid check digits, tax ids follow the
German check-digit scheme and card numbers are the public Luhn test numbers, so that format validators
treat them like real values.
"""
from __future__ import annotations

import os
import random
import string
from collections import defaultdict
from pathlib import Path

from PIL import Image, ImageDraw

from .gdi import FAMILIEN, Schrift, text_zeichnen

FONTS = Path(os.environ.get("WINDIR", "")) / "Fonts"
WEISS, DUNKEL, GRAU = (255, 255, 255), (24, 28, 36), (90, 98, 112)
KOPF, LINIE, HELL = (232, 237, 245), (205, 213, 225), (246, 248, 251)

# types the program distinguishes (names as in src/native/privateshot_inference.cpp)
NAME = "FULL_NAME"
VORNAME = "SAFE_FIRST_NAME_ONLY"
TELEFON = "PHONE_NUMBER"
EMAIL = "EMAIL"
IBAN = "IBAN_ACCOUNT"
KARTE = "CREDIT_CARD"
STEUER_ID = "SSN_TAX_ID"
GEBURT = "DATE_OF_BIRTH"
ADRESSE = "STREET_ADDRESS"
SCHLUESSEL_TYP = "API_KEY_SECRET"

# Public Luhn test card numbers: valid checksums, not real accounts
# "visa" (four times the same group) is NOT used in the corpus: the Windows text recognition cannot read it at all.
KARTEN = {"visa": "4111111111111111", "visa2": "4012888888881881", "mastercard": "5555444433331111", "amex": "378282246310005"}
def ean13(praefix12: str) -> str:
    """Article number with a correct GS1 check digit, as real ones have."""
    pruef = (10 - sum(int(z) * (3 if k % 2 else 1) for k, z in enumerate(praefix12)) % 10) % 10
    return praefix12 + str(pruef)


FIRMENADRESSE = "Firmenanschrift: wird nach Regel mitgeschwärzt (kein Personendatum)"


def schrift(name: str, groesse: int) -> Schrift:
    """Font by its Windows file name (bold variants end in "b.ttf"); Windows draws it with font smoothing."""
    familie, fett = FAMILIEN[name]
    return Schrift(familie, groesse, fett)


SEGOE11, SEGOE12, SEGOE14, SEGOE14B, SEGOE16B = (schrift("segoeui.ttf", 11), schrift("segoeui.ttf", 12), schrift("segoeui.ttf", 14),
                                               schrift("segoeuib.ttf", 14), schrift("segoeuib.ttf", 16))
SEGOE22B = schrift("segoeuib.ttf", 22)
SEGOE18, SEGOE18B = schrift("segoeui.ttf", 18), schrift("segoeuib.ttf", 18)
CALIBRI15, CALIBRI15B, CALIBRI18B = schrift("calibri.ttf", 15), schrift("calibrib.ttf", 15), schrift("calibrib.ttf", 18)
ARIAL14, ARIAL14B, ARIAL16B = schrift("arial.ttf", 14), schrift("arialbd.ttf", 14), schrift("arialbd.ttf", 16)
MONO12 = schrift("consola.ttf", 12)


def gruppen(text: str, n: int = 4) -> str:
    return " ".join(text[i:i + n] for i in range(0, len(text), n))


def steuer_gruppen(steuer: str) -> str:
    """Tax id in its usual grouping: two, three, three, three digits."""
    return " ".join((steuer[:2], steuer[2:5], steuer[5:8], steuer[8:]))


def iban(bank: str, konto: str) -> str:
    """German IBAN with a correct mod-97 check sum (ISO 13616)."""
    bban = bank + konto
    return f"DE{98 - int(bban + '131400') % 97:02d}{bban}"


def steuer_id(ziffern: str) -> str:
    """Appends the German tax-id check digit (ISO 7064 mod 11,10) to ten digits."""
    produkt = 10
    for z in ziffern:
        s = (int(z) + produkt) % 10
        produkt = (10 if s == 0 else s) * 2 % 11
    return ziffern + str((11 - produkt) % 10)


def luhn_ok(nummer: str) -> bool:
    summe = 0
    for i, z in enumerate(reversed(nummer)):
        w = int(z)
        if i % 2:
            w *= 2
            if w > 9:
                w -= 9
        summe += w
    return summe % 10 == 0


def beispiel_schluessel(zufall: random.Random) -> list[str]:
    """Key-shaped strings in the usual formats, built from random characters (they open nothing)."""
    zeichen = string.ascii_letters + string.digits
    return [
        "sk_live_" + "".join(zufall.choice(zeichen) for _ in range(24)),
        "ghp_" + "".join(zufall.choice(zeichen) for _ in range(36)),
        "AKIA" + "".join(zufall.choice(string.ascii_uppercase + string.digits) for _ in range(16)),
        "xoxb-" + str(zufall.randrange(10**11, 10**12)) + "-" + "".join(zufall.choice(zeichen) for _ in range(24)),
    ]


class Person:
    def __init__(self, vor: str, nach: str, mail: str, tel: str, geb: str, strasse: tuple, konto: str, steuer: str) -> None:
        self.vor, self.nach = vor, nach
        self.name = f"{vor} {nach}"
        self.mail, self.tel, self.geb = mail, tel, geb
        self.strasse, self.plz, self.ort = strasse
        self.iban = iban(konto[:8], konto[8:])
        self.steuer = steuer_id(steuer)


# Phone numbers are patterned (many zeros) so that they cannot belong to anybody.
# (first name, surname, mail, phone, date of birth, (street, postal code, town), bank + account, tax id digits)
PERSONEN = [
    Person("Birte", "Albrecht", "b.albrecht@musterfirma.example", "+49 160 000 0123", "14.03.1987", ("Beispielweg 12", "12345", "Musterstadt"), "1234567810000000001", "1215348860"),
    Person("Yusuf", "Demir", "yusuf.demir@musterfirma.example", "0176 000 1234", "02.11.1979", ("Probenweg 3", "98765", "Probefeld"), "1234567810000000002", "2298765432"),
    Person("Anja", "Schröder", "anja.schroeder@musterfirma.example", "040 000 12 345", "27.07.1991", ("Musterstraße 7", "54321", "Beispielburg"), "8765432110000000001", "3345678901"),
    Person("Maximilian", "von Bergmann", "m.bergmann@musterfirma.example", "0711 000 12 34", "18.05.1974", ("Ringallee 24", "45678", "Neumusterdorf"), "1234567810000000003", "4456789012"),
    Person("Petra", "Nowak", "petra.nowak@beispielhandel.example", "030 000 12 34", "09.01.1965", ("Gartenplatz 2", "67890", "Musterhausen"), "8765432110000000002", "5567890123"),
    Person("Tomasz", "Wiśniewski", "tomasz.wisniewski@beispielhandel.example", "+48 600 000 123", "22.05.1983", ("Kirchsteig 9", "23456", "Beispielrode"), "1234567810000000004", "6678901234"),
    Person("Claudia", "Zimmermann", "c.zimmermann@musterfirma.example", "089 000 12 34", "19.08.1990", ("Schulberg 15", "34567", "Musterfeld"), "8765432110000000003", "7789012345"),
    Person("Kenan", "Yılmaz", "kenan.yilmaz@musterfirma.example", "0151 000 12 345", "30.12.1972", ("Lindenhof 5", "78901", "Beispielheim"), "1234567810000000005", "8890123456"),
    Person("Anna-Lena", "Fuchs", "anna-lena.fuchs@beispielhandel.example", "0170 000 12 34", "03.10.1995", ("Uferweg 18", "13579", "Musterbrunn"), "8765432110000000004", "9901234567"),
    Person("Katharina", "Schulz", "k.schulz@musterklinik.example", "0761 000 12 3", "11.11.1982", ("Bergstraße 41", "24680", "Beispielstein"), "1234567810000000006", "9123456789"),
]
BIRTE, YUSUF, ANJA, MAX, PETRA, TOMASZ, CLAUDIA, KENAN, ANNA, KATHARINA = PERSONEN

FIRMEN = ["Musterwerke GmbH", "Beispielhandel AG", "Musterlogistik GmbH & Co. KG", "Beispiel Stahl GmbH", "MusterKasse"]
SCHLUESSEL = beispiel_schluessel(random.Random(20261125))
LERNNAMEN = ["Rafael Vogel", "Lena Winkler", "Jonas Sommer", "Marie Voss", "Tim Brandt", "Nina Hartmann", "Oskar Winter", "Ida Rosenkranz"]
DURCHWAHL_HINWEIS = "Kurzwahl hinter dem Wort Durchwahl: darf gelb bleiben"

# Values behind a label that names a secret. They carry no structure of their own:
# only the label says what they are, so only a rule that reads the label finds them.
# Invented, like every other value in the corpus.
PASSWORT = "Sommer24"
KENNWORT = "geheim123"
API_WERT = "xK9#mQ2"


class Erwartungen:
    """Collects, per corpus file, every personal-data item a correct detector has to find."""

    def __init__(self) -> None:
        self.dateien: dict[str, list[dict]] = defaultdict(list)
        self.bleibt_lesbar: dict[str, list[dict]] = defaultdict(list)

    def add(self, datei: str, typ: str, text: str, hinweis: str = "", wird_gelesen: bool = True) -> None:
        eintrag = {"typ": typ, "text": text}
        if hinweis:
            eintrag["hinweis"] = hinweis
        if not wird_gelesen:
            eintrag["wird_nicht_gelesen"] = True  # in a zip attachment, an Office file, a web page ...
        self.dateien[datei].append(eintrag)

    def add_bleibt_lesbar(self, datei: str, text: str, hinweis: str = "") -> None:
        """Register a string that must survive the redaction untouched.

        These are the false-alarm controls: a redaction that covers one of them is a
        wrong redaction, not a found piece of personal data.
        """
        eintrag = {"text": text}
        if hinweis:
            eintrag["hinweis"] = hinweis
        self.bleibt_lesbar[datei].append(eintrag)

    def add_teil(
        self, datei: str, typ: str, text: str, teil: tuple[int, int, int, int],
        hinweis: str = "", praefix_anker: str = "",
    ) -> None:
        """Register an item that is only a PART of a printed word.

        A name inside a file name ('Anna-Lena_Fuchs' in 'Bewerbung_Anna-Lena_Fuchs.pdf')
        is one word for the OCR, so the item cannot be found by reading a word. The pixel
        box is measured with the same text engine that prints the scene, so the ground
        truth does not depend on the detector that has to be measured.

        With `praefix_anker` the item additionally names the provider prefix its OCR
        word starts with ('ghp_', 'sk_live_', ...). The OCR garbles random key bodies,
        so no token will ever carry the exact text: the anchor is the positive control
        (the front-end demonstrably saw the word) and the pixel box is the proof
        standard (a REDACT region covering the box plus no surviving ink there).
        """
        eintrag = {"typ": typ, "text": text, "teil": [int(wert) for wert in teil]}
        if hinweis:
            eintrag["hinweis"] = hinweis
        if praefix_anker:
            eintrag["praefix_anker"] = praefix_anker
        self.dateien[datei].append(eintrag)

    def add_bleibt_lesbar_teil(self, datei: str, text: str, teil: tuple[int, int, int, int], hinweis: str = "") -> None:
        """Register a part of a printed word that has to survive the redaction untouched."""
        eintrag = {"text": text, "teil": [int(wert) for wert in teil]}
        if hinweis:
            eintrag["hinweis"] = hinweis
        self.bleibt_lesbar[datei].append(eintrag)


def tinten_zeilen(pfad: Path, x0: int, x1: int, y0: int, y1: int) -> tuple[int, int]:
    """The rows that carry ink in a box of the rendered sheet.

    An item that is only a part of a word needs its line as well: without it, a
    redaction on another line with the same x range would look as if it covered the
    item. The measurement is taken from the drawn sheet, not from a detector.
    """
    import numpy as np
    from PIL import Image

    im = np.asarray(Image.open(pfad).convert("RGB")).astype(np.int16)
    oben, links = max(0, y0), max(0, x0)
    box = im[oben:y1, links:x1]
    if box.size == 0:
        return (y0, y1)
    hintergrund = np.median(box.reshape(-1, 3), axis=0)
    tinten = np.abs(box - hintergrund).max(axis=2) > 40
    zeilen = np.where(tinten.any(axis=1))[0]
    if not len(zeilen):
        return (y0, y1)
    return (oben + int(zeilen[0]), oben + int(zeilen[-1]) + 1)


class Blatt:
    """A screen: shapes go through PIL at once, text is collected and drawn by Windows when the sheet is saved."""
    def __init__(self, breite: int, hoehe: int, hintergrund=WEISS) -> None:
        self.im = Image.new("RGB", (breite, hoehe), hintergrund)
        self.d = ImageDraw.Draw(self.im)
        self.texte: list = []

    def text(self, x, y, s, f: Schrift, farbe=DUNKEL) -> None:
        self.texte.append((x, y, s, f, farbe))

    def box(self, x0, y0, x1, y1, fill=None, outline=None) -> None:
        self.d.rectangle([x0, y0, x1, y1], fill=fill, outline=outline)

    def linie(self, x0, y0, x1, y1, farbe=LINIE, breite: int = 1) -> None:
        self.d.line([x0, y0, x1, y1], fill=farbe, width=breite)


def speichern(b: Blatt, pfad: Path, sx: int = 0, sy: int = 0) -> None:
    """Writes the sheet; (sx, sy) shifts the whole content for the "same screen, slightly moved" pair."""
    im = text_zeichnen(b.im, b.texte) if b.texte else b.im
    if sx or sy:
        verschoben = Image.new("RGB", b.im.size, WEISS)
        verschoben.paste(im, (sx, sy))
        im = verschoben
    if pfad.suffix.lower() == ".jpg":
        im.save(pfad, "JPEG", quality=55)
    else:
        im.save(pfad)


def fenster(b: Blatt, titel: str, breite: int) -> None:
    """Window frame with title bar and menu line, like a business program on a light theme."""
    b.box(0, 0, breite, 34, fill=(240, 243, 248))
    b.text(14, 8, titel, SEGOE14, farbe=(40, 46, 58))
    b.box(0, 34, breite, 62, fill=WEISS)
    b.text(16, 42, "Datei   Bearbeiten   Ansicht   Extras   Hilfe", SEGOE14, farbe=(40, 46, 58))
    b.linie(0, 62, breite, 62)


def tabelle(b: Blatt, x: int, y: int, spalten: list[tuple[int, str]], zeilen: list[list], f, rh: int = 28,
            erw: Erwartungen | None = None, datei: str = "", farbe=DUNKEL) -> int:
    """Draws a table. A cell is a str, a (type, text) pair or a (type, text, shown text) triple; typed cells
    are registered as expected for `text` (what has to be found) while the cell shows `shown text`."""
    for n, (_breite, titel) in enumerate(spalten):
        b.text(x + sum(b for b, _ in spalten[:n]) + 10, y + 7, titel, f, farbe=farbe)
    yy = y + rh
    for zeile in zeilen:
        cx = x
        for (breite, _), zelle in zip(spalten, zeile):
            text = zelle
            if isinstance(zelle, tuple):
                text = zelle[2] if len(zelle) > 2 else zelle[1]
                if erw is not None:
                    erw.add(datei, zelle[0], zelle[1])
            b.text(cx + 10, yy + 7, text, f, farbe=farbe)
            cx += breite
        b.linie(x, yy + rh - 4, x + sum(b for b, _ in spalten), yy + rh - 4)
        yy += rh
    return yy
