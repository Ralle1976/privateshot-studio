"""Free-form screens: chat, web form, contact card, HR file, small-font ticket and the learning pair."""
from __future__ import annotations

from pathlib import Path

from .daten import (
    ADRESSE,
    ANJA,
    ANNA,
    CALIBRI15,
    CALIBRI15B,
    CALIBRI18B,
    CLAUDIA,
    DURCHWAHL_HINWEIS,
    EMAIL,
    FIRMEN,
    FIRMENADRESSE,
    GEBURT,
    GRAU,
    IBAN,
    KARTE,
    KARTEN,
    KATHARINA,
    KENAN,
    LERNNAMEN,
    LINIE,
    MAX,
    NAME,
    SCHLUESSEL,
    SCHLUESSEL_TYP,
    SEGOE11,
    SEGOE14,
    SEGOE14B,
    SEGOE16B,
    SEGOE22B,
    STEUER_ID,
    TELEFON,
    TOMASZ,
    VORNAME,
    YUSUF,
    Blatt,
    Erwartungen,
    fenster,
    gruppen,
    speichern,
    steuer_gruppen,
)
from .gdi import text_breite


def s3_chat(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """Dark chat export: full names as senders, first names in greetings, a phone number in a sentence."""
    b = Blatt(1200, 900, (32, 32, 32))
    b.box(0, 0, 1200, 48, fill=(40, 40, 40))
    b.text(16, 14, "Verlauf – Personalwesen (4 Personen)", SEGOE14, farbe=(240, 240, 240))
    nachrichten = [
        (YUSUF, "08:12", "Hallo Anna-Lena, kannst du das Angebot für Beispielhandel AG gegenprüfen?", [(VORNAME, "Anna-Lena")]),
        (ANNA, "08:15", "Hallo Yusuf, mache ich. Ruf mich bitte unter " + ANNA.tel + " an.", [(VORNAME, "Yusuf"), (TELEFON, ANNA.tel)]),
        (KENAN, "08:19", "Die Liste von Frau Zimmermann liegt im Laufwerk AB unter Abrechnung.", [("NAME", "Zimmermann", "Anrede + Nachname")]),
        (ANNA, "08:24", "Danke Yusuf! Und danke an Tomasz Wiśniewski für die Zahlen.", [(VORNAME, "Yusuf"), (NAME, TOMASZ.name)]),
        (KATHARINA, "08:41", "Ich bin heute nur bis 14:00 in Musterfeld erreichbar, Telefon " + KATHARINA.tel + ".", [(TELEFON, KATHARINA.tel)]),
    ]
    y = 70
    for p, zeit, text, teile in nachrichten:
        b.text(16, y, p.name, SEGOE14B, farbe=(190, 202, 226))
        erw.add(datei, NAME, p.name)
        b.text(24 + text_breite(p.name, SEGOE14B), y + 1, zeit, SEGOE11, farbe=(160, 164, 172))
        b.text(16, y + 24, text, SEGOE14, farbe=(235, 235, 235))
        for eintrag in teile:
            erw.add(datei, *eintrag)
        y += 84
    speichern(b, ordner / datei)


def s4_kundenprofil(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """Filled web form in a browser frame: one value per field, labelled."""
    b = Blatt(1400, 1000)
    fenster(b, "Kundenprofil 88213 – Kundenportal", 1400)
    b.box(16, 74, 1384, 108, outline=LINIE)
    b.text(28, 82, "https://kundenportal.musterfirma.example/kunde/88213", SEGOE14, farbe=(60, 70, 90))
    b.text(40, 124, "Kundenprofil", SEGOE16B)
    steuer = steuer_gruppen(TOMASZ.steuer)
    felder = [
        [("Vorname", TOMASZ.vor, None), ("Nachname", TOMASZ.nach, None)],
        [("Firma", FIRMEN[1], None), ("Kundennummer", "K-88213", None)],
        [("Straße", TOMASZ.strasse, (ADRESSE, TOMASZ.strasse)), ("PLZ / Ort", f"{TOMASZ.plz}  {TOMASZ.ort}", (ADRESSE, f"{TOMASZ.plz} {TOMASZ.ort}"))],
        [("E-Mail", TOMASZ.mail, (EMAIL, TOMASZ.mail)), ("Telefon", TOMASZ.tel, (TELEFON, TOMASZ.tel))],
        [("Geburtsdatum", TOMASZ.geb, (GEBURT, TOMASZ.geb)), ("Steuernummer", steuer, (STEUER_ID, steuer))],
        [("IBAN", gruppen(TOMASZ.iban), (IBAN, gruppen(TOMASZ.iban))), ("Kreditkarte", gruppen(KARTEN["visa2"]), (KARTE, gruppen(KARTEN["visa2"])))],
        [("API-Schlüssel", SCHLUESSEL[2], (SCHLUESSEL_TYP, SCHLUESSEL[2])), ("Angelegt am", "12.02.2024", None)],
    ]
    erw.add(datei, NAME, TOMASZ.name)
    y = 170
    for zeile in felder:
        for n, (label, wert, eintrag) in enumerate(zeile):
            x = 40 + n * 680
            b.text(x, y + 6, label, SEGOE14, farbe=GRAU)
            b.box(x + 160, y, x + 660, y + 32, outline=LINIE)
            b.text(x + 172, y + 8, wert, SEGOE14)
            if eintrag:
                erw.add(datei, *eintrag)
        y += 50
    speichern(b, ordner / datei)


def s6_kontaktkarte(erw: Erwartungen, ordner: Path, datei: str) -> None:
    b = Blatt(900, 700)
    fenster(b, "Kontakt", 900)
    b.d.ellipse([60, 110, 160, 210], fill=(226, 232, 240))
    b.text(190, 120, "Claudia Zimmermann", SEGOE22B)
    erw.add(datei, NAME, "Claudia Zimmermann")
    b.text(190, 158, "Einkauf · " + FIRMEN[0], SEGOE14, farbe=GRAU)
    zeilen = [("Mobil", CLAUDIA.tel, (TELEFON, CLAUDIA.tel)), ("Telefon", "0761 000 12 3", (TELEFON, "0761 000 12 3")),
              ("E-Mail", CLAUDIA.mail, (EMAIL, CLAUDIA.mail)),
              ("Büro", f"{CLAUDIA.strasse}, {CLAUDIA.plz} {CLAUDIA.ort}", (ADRESSE, CLAUDIA.strasse)),
              ("Geburtstag", "19. August", None), ("Abteilung", "Einkauf", None)]
    y = 240
    for label, wert, eintrag in zeilen:
        b.text(60, y, label, SEGOE14, farbe=GRAU)
        b.text(190, y, wert, SEGOE14)
        if eintrag:
            erw.add(datei, *eintrag)
        y += 40
    erw.add(datei, ADRESSE, f"{CLAUDIA.plz} {CLAUDIA.ort}", FIRMENADRESSE)  # office location: boxed by the PLZ + town rule
    speichern(b, ordner / datei)


def s7_personalakte(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """Key/value sheet in Calibri, like an HR file with label and value side by side."""
    b = Blatt(1500, 1100)
    fenster(b, "Personalakte – Musterwerke HR", 1500)
    b.box(0, 62, 280, 1100, fill=(246, 248, 251))
    for n, s in enumerate(("Übersicht", "Stammdaten", "Abrechnung", "Urlaub", "Dokumente", "Notizen")):
        b.text(16, 78 + 28 * n, s, CALIBRI15)
    b.text(310, 80, "Personalakte", CALIBRI18B)
    b.text(310, 118, "Mitarbeiterin: Zimmermann, Claudia (Personalnr. P-2011)", CALIBRI15B)
    erw.add(datei, NAME, "Zimmermann, Claudia")
    steuer = steuer_gruppen(CLAUDIA.steuer)
    zeilen = [
        ("Anschrift", f"{CLAUDIA.strasse}, {CLAUDIA.plz} {CLAUDIA.ort}", [(ADRESSE, CLAUDIA.strasse), (ADRESSE, f"{CLAUDIA.plz} {CLAUDIA.ort}")]),
        ("Geburtsdatum", CLAUDIA.geb, [(GEBURT, CLAUDIA.geb)]),
        ("Steuer-ID", steuer, [(STEUER_ID, steuer)]),
        ("Bankverbindung (IBAN)", gruppen(CLAUDIA.iban), [(IBAN, gruppen(CLAUDIA.iban))]),
        ("Telefon privat", CLAUDIA.tel, [(TELEFON, CLAUDIA.tel)]),
        ("E-Mail privat", CLAUDIA.mail, [(EMAIL, CLAUDIA.mail)]),
        ("Krankenkasse", FIRMEN[4], []),
        ("Eintritt", "01.04.2019", []),
        ("Jahresgehalt", "68.400 €", []),
    ]
    y = 170
    for label, wert, teile in zeilen:
        b.text(310, y, label, CALIBRI15, farbe=GRAU)
        b.text(610, y, wert, CALIBRI15)
        b.linie(310, y + 26, 1460, y + 26)
        for eintrag in teile:
            erw.add(datei, *eintrag)
        y += 38
    b.text(310, y + 16, "Notiz: Eingearbeitet durch Maximilian von Bergmann (April 2019). Urlaubstage 2026: 12.", CALIBRI15)
    erw.add(datei, NAME, MAX.name)
    speichern(b, ordner / datei)


def s10_ticket(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """Small font (11 px), as in dense ticket systems."""
    b = Blatt(1100, 700)
    fenster(b, "Ticketsystem – Vorgang 48112", 1100)
    zeilen = [
        ("Ticket", "#48112 – Status: offen – Priorität: mittel", []),
        ("Kunde", f"{KENAN.name} (Kundennummer K-40021)", [(NAME, KENAN.name)]),
        ("Firma", FIRMEN[1], []),
        ("Telefon", "+49 151 000 12 345", [(TELEFON, "+49 151 000 12 345")]),
        ("E-Mail", KENAN.mail, [(EMAIL, KENAN.mail)]),
        ("Problem", "Lieferung 77120 nicht angekommen (Lieferschein vom 12.11.2026)", []),
        ("Versprochen", "Ersatzlieferung am 19.11.2026, Sendungsnummer 00340434160000001234567", []),
        ("Bearbeiter", f"{TOMASZ.name}, Durchwahl 4412", [(NAME, TOMASZ.name), (TELEFON, "4412", DURCHWAHL_HINWEIS)]),
    ]
    y = 84
    for label, wert, teile in zeilen:
        b.text(24, y, label, SEGOE11, farbe=GRAU)
        b.text(130, y, wert, SEGOE11)
        for eintrag in teile:
            erw.add(datei, *eintrag)
        y += 30
    speichern(b, ordner / datei)


def s11_namensliste(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """Mail with eight surnames that are also ordinary words, comma-separated in one sentence: names in a list."""
    b = Blatt(1000, 620)
    fenster(b, "E-Mail – Schulung Datenschutz", 1000)
    zeilen = ["Teilnahmebestätigung Schulung Datenschutz", "", "Liebe Kolleginnen und Kollegen,", "",
              "für die Schulung am 20.11.2026 sind angemeldet:", "", ", ".join(LERNNAMEN[:-1]) + " und " + LERNNAMEN[-1] + ".", "",
              "Treffpunkt: 9:00 Uhr, Raum Musterfeld, Dauer 3 Stunden.", "", "Viele Grüße", ANJA.name]
    y = 84
    for n, text in enumerate(zeilen):
        b.text(30, y, text, SEGOE14B if n == 0 else SEGOE14)
        y += 32
    for name in LERNNAMEN:
        erw.add(datei, NAME, name)
    erw.add(datei, NAME, ANJA.name)
    speichern(b, ordner / datei)


def s14_lernchat(erw: Erwartungen, ordner: Path, datei: str, sx: int = 0, sy: int = 0) -> None:
    """Chat whose senders write their names in lower case: without learning nothing is recognised (learning test, A = before, B = same, moved)."""
    b = Blatt(1000, 620)
    fenster(b, "Chat – Projekt", 1000)
    y = 84
    for k, name in enumerate(LERNNAMEN):
        sender = name.lower()
        b.text(30, y, sender, SEGOE14B)
        b.text(30 + text_breite(sender, SEGOE14B) + 10, y + 1, f"09:{10 + 6 * k:02d}", SEGOE11, farbe=(120, 120, 120))
        b.text(30, y + 24, "die Liste ist durch, ich melde mich heute noch.", SEGOE14)
        erw.add(datei, NAME, name)
        y += 66
    speichern(b, ordner / datei, sx, sy)
