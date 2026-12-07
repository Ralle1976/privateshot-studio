"""Real-looking desktop app captures for the leak corpus: terminal, banking portal, cloud share,
messenger quote and document viewer, plus one control screen without any personal data.

Every name, address, number and mailbox comes from the shared invented inventar in daten.py.
The service endpoint uses the 192.0.2.0/24 documentation address and the loopback address on
purpose: with the opt-in IP layer off (factory default) both must stay untouched, so the
terminal scene doubles as a false-alarm probe for version-shaped and documentation IPs.
"""
from __future__ import annotations

from pathlib import Path

from .daten import (
    ADRESSE,
    ANJA,
    ANNA,
    API_WERT,
    BIRTE,
    CLAUDIA,
    DUNKEL,
    EMAIL,
    GEBURT,
    GRAU,
    HELL,
    IBAN,
    KARTE,
    KARTEN,
    KATHARINA,
    KENAN,
    KENNWORT,
    LINIE,
    MAX,
    NAME,
    PASSWORT,
    PETRA,
    SCHLUESSEL,
    SCHLUESSEL_TYP,
    SEGOE11,
    SEGOE14,
    SEGOE14B,
    SEGOE16B,
    SEGOE18,
    SEGOE18B,
    STEUER_ID,
    TELEFON,
    TOMASZ,
    YUSUF,
    Blatt,
    Erwartungen,
    fenster,
    gruppen,
    speichern,
    steuer_gruppen,
    tinten_zeilen,
)
from .gdi import text_breite

DUNKELBG = (24, 24, 28)


def s16_ide_terminal(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """Dark terminal build log: one name, one mailbox, one API key; version-shaped and
    documentation/loopback IPs must stay untouched (IP layer is opt-in)."""
    b = Blatt(1200, 780, DUNKELBG)
    b.box(0, 0, 1200, 44, fill=(44, 44, 52))
    b.text(16, 12, "Terminal - build.log", SEGOE14, farbe=(225, 225, 232))
    b.box(0, 44, 1200, 84, fill=(30, 30, 36))
    b.text(16, 54, "build.log   ausgabe.txt   statistik.csv", SEGOE11, farbe=(150, 150, 160))
    zeilen = [
        ("$ render --projekt onboarding --stufe release", (200, 205, 215), None),
        ("[1/5] Modelle laden .............. OK (2,1 s)", (140, 200, 150), None),
        ("[2/5] Ressourcen einbetten ....... OK (0,8 s)", (140, 200, 150), None),
        ("[3/5] Testkorpus ................. 187 bestanden, 0 fehlgeschlagen", (140, 200, 150), None),
        ("[4/5] Signatur ................... OK (Hash 4f2a91cb)", (140, 200, 150), None),
        ("[5/5] Paket schreiben ............ OK (build/onboarding.zip)", (140, 200, 150), None),
        ("Version 1.2.3.4 (Build 22621), Dauer 41 s", (160, 165, 175), None),
        ("Build-Server: 127.0.0.1 (lokaler Testlauf)", (160, 165, 175), None),
        ("Dienst-Endpunkt: 192.0.2.17:8443 (Dokumentationsadresse)", (160, 165, 175), None),
        ("Build ausgeloest von: " + MAX.name, (225, 225, 232), (NAME, MAX.name)),
        ("Fehlermelde-Kanal: " + PETRA.mail, (225, 225, 232), (EMAIL, PETRA.mail)),
        ("Artefakt-Schluessel: " + SCHLUESSEL[1], (225, 225, 232), None),
    ]
    y = 104
    for text, farbe, eintrag in zeilen:
        b.text(20, y, text, SEGOE14, farbe=farbe)
        if eintrag:
            erw.add(datei, eintrag[0], eintrag[1])
        y += 42
    for ip in ("1.2.3.4", "127.0.0.1", "192.0.2.17"):
        erw.add_bleibt_lesbar(datei, ip, "IP-Ebene ist opt-in; die Adresse muss lesbar bleiben")
    speichern(b, ordner / datei)

    # The key is registered with its pixel box, not with its text: both front-ends
    # read the 'ghp_' prefix exactly and garble the random body (measured), so no
    # token ever carries the key text. The prefix anchors the positive control, the
    # box - measured with the engine that drew the sheet - is the proof standard.
    zeilen_y = 104 + (len(zeilen) - 1) * 42
    etikett = "Artefakt-Schluessel: "
    x0 = 20 + text_breite(etikett, SEGOE14)
    x1 = 20 + text_breite(etikett + SCHLUESSEL[1], SEGOE14)
    y0, y1 = tinten_zeilen(ordner / datei, 20, x1, zeilen_y, zeilen_y + 20)
    erw.add_teil(datei, SCHLUESSEL_TYP, SCHLUESSEL[1], (x0, x1, y0, y1),
                 "Der Body wird entstellt gelesen - das ganze Wort muss geschwaerzt werden",
                 praefix_anker=SCHLUESSEL[1][:4])


def s17_banking_portal(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """Browser banking portal: account holders with IBANs, a payment card, and only
    amounts, dates and invoice numbers in the transaction table (false-alarm probe)."""
    b = Blatt(1400, 960)
    fenster(b, "MusterKasse Onlinebanking", 1400)
    b.box(16, 74, 1384, 106, outline=LINIE)
    b.text(28, 84, "https://banking.musterkasse.example/konto", SEGOE14, farbe=(60, 70, 90))
    b.text(40, 130, "Kontoübersicht", SEGOE16B)
    b.box(40, 176, 660, 320, fill=HELL, outline=LINIE)
    b.text(64, 192, "Girokonto", SEGOE14, farbe=GRAU)
    b.text(64, 222, CLAUDIA.name, SEGOE14B)
    erw.add(datei, NAME, CLAUDIA.name)
    b.text(64, 254, gruppen(CLAUDIA.iban), SEGOE14)
    erw.add(datei, IBAN, gruppen(CLAUDIA.iban))
    b.text(64, 286, "Kontostand 8.432,17 EUR", SEGOE14, farbe=GRAU)
    b.box(700, 176, 1360, 320, fill=HELL, outline=LINIE)
    b.text(724, 192, "Sparplan", SEGOE14, farbe=GRAU)
    b.text(724, 222, KENAN.name, SEGOE14B)
    erw.add(datei, NAME, KENAN.name)
    b.text(724, 254, gruppen(KENAN.iban), SEGOE14)
    erw.add(datei, IBAN, gruppen(KENAN.iban))
    b.text(724, 286, "Guthabenkarte " + gruppen(KARTEN["mastercard"]), SEGOE14, farbe=GRAU)
    erw.add(datei, KARTE, gruppen(KARTEN["mastercard"]))
    b.text(40, 356, "Letzte Umsätze", SEGOE16B)
    umsaetze = [
        ("Datum", "Verwendungszweck", "Betrag"),
        ("03.11.2026", "Rechnung 2026-0815 Beispielhandel AG", "-249,00 EUR"),
        ("28.10.2026", "Miete Wohnung Musterstadt", "-980,00 EUR"),
        ("21.10.2026", "Dauerauftrag Rundfunkbeitrag", "-55,08 EUR"),
        ("14.10.2026", "Gutschrift Rechnung 2026-0777", "+1.204,50 EUR"),
        ("02.10.2026", "Tankstelle Ringallee", "-63,40 EUR"),
    ]
    y = 398
    for n, zeile in enumerate(umsaetze):
        schrift = SEGOE14B if n == 0 else SEGOE14
        x = 40
        for breite, text in zip((170, 760, 230), zeile):
            b.text(x, y, text, schrift, farbe=GRAU if n == 0 else DUNKEL)
            x += breite
        if n:
            b.linie(40, y + 24, 1170, y + 24)
            # The transaction dates are the false-alarm probe of this scene: a booking
            # date is no personal data. The recogniser splits one of them into two
            # tokens ('03.1' + '1.2026'), and a phone grammar must not claim that.
            erw.add_bleibt_lesbar(datei, zeile[0], "Buchungsdatum ist kein personenbezogenes Datum")
        y += 34
    # The merchant rows are the second false-alarm probe of this scene: a company
    # name, a city and a street name are no person names. Measured: the reference
    # engine redacted 'Beispielhandel Musterstadt' and 'Tankstelle Ringallee' as a
    # name pair - two black boxes over rows the user needs. The words are registered
    # here so the false alarm becomes a GATE and not a remark.
    for wort in ("Beispielhandel", "Musterstadt", "Ringallee"):
        erw.add_bleibt_lesbar(datei, wort,
                              "Firmen-, Orts- und Strassennamen in der Umsatzliste sind keine Personennamen")
    speichern(b, ordner / datei)


def s18_cloud_share(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """Cloud drive share dialog: person names as display names, mailboxes as share targets,
    person-named files in the folder listing."""
    b = Blatt(1300, 880)
    fenster(b, "Ablage - Musterwerke GmbH", 1300)
    b.box(16, 74, 700, 420, fill=HELL, outline=LINIE)
    b.text(36, 88, "Freigeben: Vertrieb_Q4_2026", SEGOE14B)
    b.text(36, 122, "Freigeben mit:", SEGOE14, farbe=GRAU)
    empfaenger = [
        (ANNA.name, ANNA.mail, "Bearbeiten"),
        (PETRA.name, PETRA.mail, "Lesen"),
        (TOMASZ.name, TOMASZ.mail, "Lesen"),
    ]
    y = 158
    for name, mail, rolle in empfaenger:
        b.box(36, y, 64, y + 28, fill=(180, 190, 210))
        b.text(44, y + 6, name[0], SEGOE14B, farbe=(70, 80, 100))
        b.text(76, y + 4, name, SEGOE14B)
        erw.add(datei, NAME, name)
        b.text(76 + text_breite(name, SEGOE14B) + 16, y + 6, mail, SEGOE11, farbe=GRAU)
        erw.add(datei, EMAIL, mail)
        b.text(560, y + 6, rolle, SEGOE11, farbe=GRAU)
        y += 44
    b.text(36, y + 8, "Geteilt von: " + YUSUF.name, SEGOE14, farbe=GRAU)
    erw.add(datei, NAME, YUSUF.name)
    b.box(720, 74, 1284, 420, outline=LINIE)
    b.text(740, 88, "Ordner", SEGOE14B)
    # The file list: two of the names sit INSIDE a file name. For the OCR the whole
    # file name is one word, so the item is registered with the pixel box of the name
    # part - measured with the same engine that draws the scene.
    dateien = [
        ("Vertrieb_Q4_2026.xlsx", None),
        ("Bewerbung_" + ANNA.name.replace(" ", "_") + ".pdf", ANNA.name.replace(" ", "_")),
        ("Protokoll_KW45.pdf", None),
        ("Kundenliste_Anja_Schroeder.csv", "Anja_Schroeder"),
    ]
    y = 126
    for name, _teil in dateien:
        b.text(740, y, name, SEGOE14)
        y += 38
    b.text(740, y + 6, ANJA.name, SEGOE14, farbe=GRAU)
    erw.add(datei, NAME, ANJA.name)
    b.text(740, y + 34, "Letzte Änderung: 27.10.2026, 17:42 Uhr", SEGOE11, farbe=GRAU)
    speichern(b, ordner / datei)

    # The ground truth of the names inside the file names. The horizontal range comes
    # from the text engine that drew the sheet, the line from the ink in the sheet.
    y = 126
    for name, teil in dateien:
        if teil:
            praefix = name[: name.index(teil)]
            x0 = 740 + text_breite(praefix, SEGOE14)
            x1 = 740 + text_breite(praefix + teil, SEGOE14)
            y0, y1 = tinten_zeilen(ordner / datei, 740, 740 + text_breite(name, SEGOE14), y, y + 20)
            erw.add_teil(datei, NAME, teil, (x0, x1, y0, y1),
                         "Der Name steht im Dateinamen - die Engine muss ihn als Sub-Token-Region schwärzen")
            erw.add_bleibt_lesbar_teil(datei, praefix, (740, x0, y0, y1),
                                        "Der Dateiname vor dem Namen muss lesbar bleiben")
        y += 38


def s19_messenger_zitat(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """Light messenger with a quoted reply: the quoted block carries name and phone while the
    outer prose stays clean, plus an address handed over mid-sentence (hard recall)."""
    b = Blatt(1200, 880, (250, 250, 250))
    b.box(0, 0, 1200, 52, fill=(230, 233, 240))
    b.text(16, 14, "Team-Kanal - Produktionsplanung", SEGOE14B)
    # one message: (person, time, rows); a row: (text, font, color, expected entry or None, indent)
    nachrichten = [
        (KATHARINA, "09:02", [
            ("Zitat von " + ANJA.name + ", 08:58", SEGOE11, (110, 116, 130), (NAME, ANJA.name), 48),
            ("Bitte ruf mich unter " + ANJA.tel + " zurueck.", SEGOE14, (60, 66, 80), (TELEFON, ANJA.tel), 64),
        ]),
        (KATHARINA, "09:03", [
            ("Mach ich, sobald die Zahlung freigegeben ist.", SEGOE14, DUNKEL, None, 16),
        ]),
        (BIRTE, "09:21", [
            ("Anbei die Kontaktdaten vom Lieferanten. Meine", SEGOE14, DUNKEL, (TELEFON, BIRTE.tel), 16),
            ("Durchwahl ist " + BIRTE.tel + ", ich bin bis 16 Uhr da.", SEGOE14, DUNKEL, None, 16),
        ]),
        (BIRTE, "09:22", [
            ("Abholung bei " + PETRA.name + ": " + PETRA.strasse[0] + ", " + PETRA.plz + " " + PETRA.ort + ".", SEGOE14, DUNKEL, (ADRESSE, f"{PETRA.strasse[0]}, {PETRA.plz} {PETRA.ort}"), 16),
        ]),
        (ANNA, "09:40", [
            ("Notiert. Das Paket kommt zwischen 09:15 und 11:00 Uhr.", SEGOE14, DUNKEL, None, 16),
        ]),
    ]
    y = 76
    for absender, zeit, zeilen in nachrichten:
        b.text(16, y, absender.name, SEGOE14B)
        erw.add(datei, NAME, absender.name)
        b.text(30 + text_breite(absender.name, SEGOE14B), y + 1, zeit, SEGOE11, farbe=GRAU)
        # The chat timestamp is no personal data - a date-of-birth grammar must not
        # claim it, not even when a first name sits in front of it.
        erw.add_bleibt_lesbar(datei, zeit, "Chat-Zeitstempel ist kein Geburtsdatum")
        yy = y + 28
        for text, schrift, farbe, eintrag, einzug in zeilen:
            if einzug >= 48:  # quoted block gets its own surface
                b.box(einzug - 12, yy - 8, 880, yy + 22, fill=(232, 235, 242))
            b.text(einzug, yy, text, schrift, farbe=farbe)
            if eintrag:
                erw.add(datei, eintrag[0], eintrag[1])
            yy += 28
        y = yy + 40
    speichern(b, ordner / datei)


def s20_dokument_viewer(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """Document viewer with a comment sidebar: the page body carries only contract numbers,
    all personal data sits in the review comments next to it."""
    b = Blatt(1400, 950)
    fenster(b, "Arbeitsvertrag_Entwurf.pdf - Ansicht", 1400)
    b.box(16, 74, 900, 920, fill=(252, 252, 252), outline=LINIE)
    absatz = [
        "§ 3 Vergütung",
        "Das monatliche Bruttogehalt beträgt 3.480,00 EUR.",
        "Die Auszahlung erfolgt am letzten Bankarbeitstag",
        "des Monats. Sachbezüge bleiben außer Betracht.",
        "§ 4 Arbeitszeit",
        "Die regelmäßige Wochenarbeitszeit beträgt 38,5 Stunden.",
        "Überstunden werden mit Zeitausgleich abgegolten.",
    ]
    y = 110
    for zeile in absatz:
        b.text(48, y, zeile, SEGOE14)
        y += 34
    b.box(920, 74, 1384, 920, fill=HELL, outline=LINIE)
    b.text(944, 90, "Anmerkungen (2)", SEGOE14B)
    kommentare = [
        (KATHARINA.name, [
            ("Bitte Geburtsdatum " + ANJA.geb + " im", (GEBURT, ANJA.geb)),
            ("Formular noch einmal prüfen.", None),
        ]),
        ("Personalabteilung", [
            ("Steuer-ID: " + steuer_gruppen(TOMASZ.steuer), (STEUER_ID, steuer_gruppen(TOMASZ.steuer))),
            ("Rückfragen an " + KENAN.mail, (EMAIL, KENAN.mail)),
        ]),
    ]
    y = 130
    for autor, teile in kommentare:
        b.text(944, y, autor, SEGOE14B)
        if autor != "Personalabteilung":  # a department label is not a person name
            erw.add(datei, NAME, autor)
        yy = y + 30
        for text, eintrag in teile:
            b.text(944, yy, text, SEGOE14)
            if eintrag:
                erw.add(datei, eintrag[0], eintrag[1])
            yy += 30
        y = yy + 34
    speichern(b, ordner / datei)


def s21_zugangsdialog(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """Configuration panel with a secret behind its label and interface lines.

    The values carry no structure of their own: only the label says what they are
    ('Passwort: Sommer2024'). The lines behind a label that talk *about* the secret
    ('Passwort: vergessen?', 'Token: abgelaufen') must stay readable - a redaction
    there is a wrong redaction.

    The value stands directly behind its label, the shape the rule covers: a
    configuration file and a printout put them next to each other, a form field
    does not.
    """
    b = Blatt(1100, 620)
    fenster(b, "MusterKasse - Zugangsdaten", 1100)
    b.text(60, 96, "Konfiguration", SEGOE16B)
    zeilen = [
        ("Passwort:", PASSWORT),
        ("Kennwort:", KENNWORT),
        ("password=", API_WERT),
    ]
    y = 132
    for label, wert in zeilen:
        b.text(60, y, label, SEGOE18, farbe=GRAU)
        b.text(60 + text_breite(label + " ", SEGOE18), y, wert, SEGOE18B)
        erw.add(datei, SCHLUESSEL_TYP, wert,
                "Der Wert traegt keine eigene Struktur - nur die Beschriftung")
        y += 48
    b.text(60, y + 12, "Hinweise", SEGOE16B)
    hinweise = ["Passwort: vergessen?", "Passwort: eingeben", "Passwort: 6-stellig"]
    for nummer, hinweis in enumerate(hinweise):
        b.text(60, y + 46 + 34 * nummer, hinweis, SEGOE18, farbe=GRAU)
        erw.add_bleibt_lesbar(
            datei, hinweis.split(": ", 1)[1],
            "Ein Interface-Wort hinter einer Beschriftung ist kein Wert",
        )
    speichern(b, ordner / datei)


def c6_kreditrechner(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """Loan calculator without any personal data: every hit here is a false alarm."""
    b = Blatt(1100, 760)
    fenster(b, "Kreditrechner - MusterKasse", 1100)
    felder = [
        ("Kreditbetrag", "25.000,00 EUR"),
        ("Laufzeit", "84 Monate"),
        ("Sollzinssatz p. a.", "3,75 %"),
        ("Effektivzinssatz", "3,82 %"),
        ("Monatsrate", "342,11 EUR"),
        ("Erste Rate am", "01.01.2027"),
        ("Letzte Rate am", "01.12.2033"),
    ]
    y = 110
    for label, wert in felder:
        b.text(60, y, label, SEGOE14, farbe=GRAU)
        b.text(340, y, wert, SEGOE14B)
        y += 44
    b.text(60, y + 10, "Tilgungsplan", SEGOE16B)
    plan = [
        ("Datum", "Rate", "Zinsanteil", "Tilgung", "Restschuld"),
        ("01.01.2027", "342,11", "78,13", "263,98", "24.736,02"),
        ("01.02.2027", "342,11", "77,30", "264,81", "24.471,21"),
        ("01.03.2027", "342,11", "76,47", "265,64", "24.205,57"),
    ]
    y += 56
    for n, zeile in enumerate(plan):
        schrift = SEGOE14B if n == 0 else SEGOE14
        x = 60
        for breite, text in zip((180, 160, 160, 160, 180), zeile):
            b.text(x, y, text, schrift, farbe=GRAU if n == 0 else DUNKEL)
            x += breite
        y += 32
    speichern(b, ordner / datei)
