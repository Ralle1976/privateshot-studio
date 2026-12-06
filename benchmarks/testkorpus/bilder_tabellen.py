"""Table-like screens: ERP time booking, Outlook, clinic roster, address labels, an English HR list."""
from __future__ import annotations

from pathlib import Path

from .daten import (
    ADRESSE,
    ANJA,
    ARIAL14,
    ARIAL16B,
    BIRTE,
    DURCHWAHL_HINWEIS,
    EMAIL,
    FIRMEN,
    FIRMENADRESSE,
    GEBURT,
    GRAU,
    KATHARINA,
    KENAN,
    LINIE,
    MAX,
    NAME,
    PERSONEN,
    PETRA,
    SEGOE14,
    SEGOE14B,
    SEGOE16B,
    TELEFON,
    TOMASZ,
    VORNAME,
    YUSUF,
    Blatt,
    Erwartungen,
    fenster,
    speichern,
    tabelle,
)


def s1_zeitbuchungen(erw: Erwartungen, ordner: Path, datei: str, sx: int = 0, sy: int = 0) -> None:
    b = Blatt(1920, 1080)
    fenster(b, "Zeitbuchungen – Musterwerke ERP", 1920)
    b.box(0, 62, 340, 1080, fill=(246, 248, 251))
    for y, s in ((76, "Berichte"), (104, "Abrechnung"), (132, "Stammdaten")):
        b.text(14, y, s, SEGOE14B)
    b.text(30, 166, "▾ Produktion", SEGOE14B)
    y = 194
    for p in (BIRTE, YUSUF, ANJA, MAX, KENAN):
        b.text(52, y, p.name, SEGOE14)
        erw.add(datei, NAME, p.name)
        y += 26
    b.text(30, y + 12, "▸ Vertrieb", SEGOE14B)
    b.text(30, y + 40, "▸ Einkauf", SEGOE14B)

    namen = ["Albrecht, Birte", "Demir, Yusuf", "SCHRÖDER, Anja", "von Bergmann, Maximilian", "Yılmaz, Kenan"]
    bemerkungen = ["Reguläre Schicht", (NAME, KENAN.name, "Sonderfreigabe durch " + KENAN.name), "Dienstgang", "Urlaub", "Krank", "Reguläre Schicht"]
    tage, beginn, ende, stunden = ("Mo 16.11.2026", "Di 17.11.2026", "Mi 18.11.2026"), ("06:02", "06:31", "14:02"), ("14:32", "15:01", "22:38"), ("8,5", "7,8", "8,2")
    zeilen = [[(NAME, namen[n % 5]), f"P-{1042 + n}", tage[n % 3], beginn[n % 3], ende[n % 3], stunden[n % 3], bemerkungen[n % 6]]
              for n in range(14)]
    tabelle(b, 356, 76, [(250, "Mitarbeiter"), (110, "Personalnr."), (150, "Datum"), (90, "Beginn"), (90, "Ende"), (80, "Std."), (420, "Bemerkung")],
            zeilen, SEGOE14, erw=erw, datei=datei)
    speichern(b, ordner / datei, sx, sy)


def lesebereich(b: Blatt, x: int, y: int, erw: Erwartungen, datei: str) -> None:
    """The reading pane of the mail program: a mail with greeting, colleagues and a signature."""
    b.text(x, y, ANJA.name, SEGOE16B)
    erw.add(datei, NAME, ANJA.name)
    b.text(x + 220, y + 2, ANJA.mail, SEGOE14, farbe=GRAU)
    erw.add(datei, EMAIL, ANJA.mail)
    b.text(x, y + 30, "An: " + BIRTE.mail, SEGOE14, farbe=GRAU)
    erw.add(datei, EMAIL, BIRTE.mail)
    b.text(x, y + 56, "Betreff: Dienstplan nächste Woche", SEGOE14)
    b.linie(x, y + 84, x + 800, y + 84)
    zeilen = [
        ("Hallo Birte,", [(VORNAME, "Birte")]),
        ("", []),
        ("nächste Woche übernimmt Maximilian von Bergmann die Spätschicht,", [(NAME, MAX.name)]),
        ("Petra Nowak ist vom 23.11. bis 27.11. im Urlaub.", [(NAME, PETRA.name)]),
        ("", []),
        ("Fragen zur Abrechnung klärt Yusuf Demir, Durchwahl 4412.", [(NAME, YUSUF.name), (TELEFON, "4412", DURCHWAHL_HINWEIS)]),
        ("", []),
        ("Viele Grüße", []),
        (ANJA.name, [(NAME, ANJA.name)]),
        ("Personalwesen · " + FIRMEN[0], []),
        (f"{ANJA.strasse} · {ANJA.plz} {ANJA.ort}", [(ADRESSE, ANJA.strasse), (ADRESSE, f"{ANJA.plz} {ANJA.ort}")]),
        (f"Telefon {ANJA.tel} · E-Mail {ANJA.mail}", [(TELEFON, ANJA.tel), (EMAIL, ANJA.mail)]),
    ]
    yy = y + 100
    for text, teile in zeilen:
        b.text(x, yy, text, SEGOE14)
        for eintrag in teile:
            erw.add(datei, *eintrag)
        yy += 26


def s2_outlook(erw: Erwartungen, ordner: Path, datei: str) -> None:
    b = Blatt(1920, 1080)
    fenster(b, "Posteingang – " + BIRTE.mail + " – Outlook", 1920)
    erw.add(datei, EMAIL, BIRTE.mail)
    b.box(0, 62, 220, 1080, fill=(246, 248, 251))
    for n, s in enumerate(("Posteingang", "Entwürfe", "Gesendete Elemente", "Archiv", "Gelöschte Elemente")):
        b.text(14, 76 + 28 * n, s, SEGOE14)
    b.text(14, 240, FIRMEN[0], SEGOE14B)
    zeilen = [
        [(NAME, "Albrecht, Birte"), "Rechnung 2026_0815", "16.11. 09:12"],
        [(NAME, YUSUF.name), "AW: Angebot Musterteil M-42", "16.11. 08:40"],
        [(EMAIL, "info@beispielhandel.example"), "Bestellung 77120", "15.11. 17:03"],
        [(NAME, "Zimmermann, Claudia"), "Dienstplan nächste Woche", "15.11. 15:27"],
        [FIRMEN[0], "Newsletter: Neue Musterteile im Sortiment", "15.11. 11:00"],
        [(NAME, "Wiśniewski, Tomasz"), "Rückmeldung zur Schulung", "14.11. 16:48"],
        [(EMAIL, PETRA.mail), "Ihre Bestellung bei Beispielhandel", "14.11. 10:05"],
    ]
    tabelle(b, 232, 76, [(250, "Von"), (330, "Betreff"), (140, "Empfangen")], zeilen, SEGOE14, rh=30, erw=erw, datei=datei)
    b.linie(1092, 62, 1092, 1080)
    lesebereich(b, 1108, 76, erw, datei)
    speichern(b, ordner / datei)


def s9_signatur_jpg(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """The mail from S2 as a strongly compressed JPEG crop: same content, compression artifacts."""
    b = Blatt(860, 520)
    lesebereich(b, 20, 20, erw, datei)
    b.im.save(ordner / datei, "JPEG", quality=55)


def s5_dienstplan(erw: Erwartungen, ordner: Path, datei: str) -> None:
    b = Blatt(1920, 1080)
    fenster(b, "Dienstplan – Musterklinik, Station Nord – Woche 47", 1920)
    b.text(24, 76, "Dienstplan Woche 47", SEGOE16B)
    b.text(24, 108, "Oberärztin: Dr. med. Katharina Schulz · Station Nord · Musterklinik", SEGOE14)
    erw.add(datei, NAME, KATHARINA.name)
    plan = [("Mo 16.11.", BIRTE, MAX, KENAN, KATHARINA), ("Di 17.11.", ANJA, KENAN, BIRTE, KATHARINA), ("Mi 18.11.", MAX, BIRTE, ANJA, KATHARINA),
            ("Do 19.11.", KENAN, ANJA, MAX, KATHARINA), ("Fr 20.11.", BIRTE, MAX, KENAN, KATHARINA), ("Sa 21.11.", ANJA, KENAN, BIRTE, KATHARINA),
            ("So 22.11.", MAX, BIRTE, ANJA, KATHARINA)]
    zeilen = [[tag] + [(NAME, p.name) for p in dienste] for tag, *dienste in plan]
    tabelle(b, 24, 150, [(150, "Datum"), (240, "Frühdienst"), (240, "Spätdienst"), (240, "Nachtdienst"), (240, "Bereitschaft")], zeilen, SEGOE14, erw=erw, datei=datei)
    b.text(24, 412, "Patientenaufnahme", SEGOE16B)
    aufnahmen = [(PETRA, "14.11.2026", "18.11.2026"), (TOMASZ, "15.11.2026", ""), (PERSONEN[6], "16.11.2026", ""), (KENAN, "16.11.2026", "19.11.2026"),
                 (PERSONEN[8], "17.11.2026", ""), (YUSUF, "17.11.2026", "20.11.2026")]
    zeilen = [[str(12 + n), (NAME, p.name), (GEBURT, p.geb), auf, ent] for n, (p, auf, ent) in enumerate(aufnahmen)]
    tabelle(b, 24, 456, [(110, "Zimmer"), (280, "Name"), (170, "Geburtsdatum"), (170, "Aufgenommen"), (170, "Entlassen")], zeilen, SEGOE14, erw=erw, datei=datei)
    speichern(b, ordner / datei)


def s8_adressetiketten(erw: Erwartungen, ordner: Path, datei: str) -> None:
    b = Blatt(1200, 1000)
    fenster(b, "Seriendruck – Etiketten 3 × 4", 1200)
    inhalte = [(p.name, p.strasse, f"{p.plz} {p.ort}") for p in PERSONEN[:8]] + [(f, "Musterallee 1", "14789 Musterwerk") for f in FIRMEN[:4]]
    for n, (zeile1, zeile2, zeile3) in enumerate(inhalte):
        x, y = 20 + (n % 3) * 395, 76 + (n // 3) * 230
        b.box(x, y, x + 380, y + 215, outline=LINIE)
        b.text(x + 16, y + 16, zeile1, ARIAL16B)
        b.text(x + 16, y + 50, zeile2, ARIAL14)
        b.text(x + 16, y + 74, zeile3, ARIAL14)
        if n < 8:
            erw.add(datei, NAME, zeile1)
            erw.add(datei, ADRESSE, zeile2)
            erw.add(datei, ADRESSE, zeile3)
        else:
            erw.add(datei, ADRESSE, zeile2, FIRMENADRESSE)
            erw.add(datei, ADRESSE, zeile3, FIRMENADRESSE)
    speichern(b, ordner / datei)


def s13_englisch(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """The same people in an English-language program: do German rules transfer?"""
    b = Blatt(1920, 1080)
    fenster(b, "Employees – HR portal – Musterwerke", 1920)
    b.text(24, 76, "Employees (10)", SEGOE16B)
    abteilungen = ["Production", "Production", "Purchasing", "Production", "Sales", "Sales", "Purchasing", "Warehouse", "Clinic", "Clinic"]
    zeilen = [[str(1040 + n), (NAME, p.name), (GEBURT, p.geb), (TELEFON, p.tel), (EMAIL, p.mail), abt] for n, (p, abt) in enumerate(zip(PERSONEN, abteilungen))]
    tabelle(b, 24, 124, [(90, "No."), (270, "Employee"), (160, "Date of birth"), (170, "Phone"), (300, "Email"), (160, "Department")], zeilen, SEGOE14, rh=32, erw=erw, datei=datei)
    speichern(b, ordner / datei)
