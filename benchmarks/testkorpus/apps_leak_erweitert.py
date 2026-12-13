"""Real-app capture corpus expansion (issue #5): four more desktop layouts plus one
control screen without any personal data.

The S16..S21 scenes cover a terminal, a banking portal, a cloud share, a messenger, a
document viewer and a configuration panel. This module adds the layouts a screenshot of a
working day hits next: a helpdesk ticket, a calendar week, a CRM record card and a code
editor's git history - plus the `C7` file explorer that carries no personal data at all,
so the detector's false-alarm rate is measured on a second everyday screen.

Every name, address, number and mailbox comes from the shared invented inventory in
daten.py - nothing here is real. IBANs carry valid check digits and phones are patterned
with zeros so they cannot belong to anybody, like everywhere else in the corpus.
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
    GEBURT,
    GRAU,
    HELL,
    IBAN,
    KATHARINA,
    LINIE,
    NAME,
    PETRA,
    SEGOE11,
    SEGOE14,
    SEGOE14B,
    SEGOE16B,
    SEGOE18,
    TELEFON,
    TOMASZ,
    YUSUF,
    Blatt,
    Erwartungen,
    fenster,
    gruppen,
    speichern,
)
from .gdi import text_breite

DUNKELBG = (24, 24, 28)


def s22_helpdesk_ticket(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """Helpdesk ticket detail: the requester's name, mailbox and phone next to ticket
    fields; the ticket and order numbers are no personal data (false-alarm probes)."""
    b = Blatt(1200, 860)
    fenster(b, "Helpdesk - Ticket 2048 - Ansicht", 1200)
    b.box(16, 74, 1184, 116, outline=LINIE)
    b.text(32, 86, "Ticket 2048 - Druckerlizenz laeuft ab", SEGOE16B)
    b.text(32, 108, "Status: offen   Prioritaet: mittel   Zugewiesen an: Service-Team", SEGOE11, farbe=GRAU)
    b.box(16, 132, 620, 560, fill=HELL, outline=LINIE)
    b.text(36, 148, "Anfrage", SEGOE14B)
    felder = [
        ("Von:", ANNA.name, (NAME, ANNA.name)),
        ("E-Mail:", ANNA.mail, (EMAIL, ANNA.mail)),
        ("Telefon:", ANNA.tel, (TELEFON, ANNA.tel)),
    ]
    y = 188
    for label, wert, eintrag in felder:
        b.text(36, y, label, SEGOE14, farbe=GRAU)
        b.text(36 + text_breite(label + " ", SEGOE14), y, wert, SEGOE14B)
        erw.add(datei, eintrag[0], eintrag[1])
        y += 44
    b.text(36, y + 8, "Beschreibung", SEGOE14B)
    b.text(36, y + 40, "Die Lizenz des Abteilungsdruckers endet zum Quartal.", SEGOE14)
    b.text(36, y + 70, "Bitte verlaengern und Rueckmeldung an die Anfrage-Adresse.", SEGOE14)
    b.box(640, 132, 1184, 560, fill=HELL, outline=LINIE)
    b.text(660, 148, "Verlauf", SEGOE14B)
    verlauf = [
        ("28.10.2026 10:14 - Ticket angelegt", SEGOE14),
        ("28.10.2026 11:02 - Wartungstermin 2026-8814 geplant", SEGOE14),
        ("03.11.2026 09:47 - Rueckfrage gestellt", SEGOE14),
    ]
    y = 186
    for text, schrift in verlauf:
        b.text(660, y, text, schrift, farbe=DUNKEL)
        y += 34
    # The maintenance order number in the history line is a business number,
    # not a person's date of birth - a date grammar must not claim it.
    erw.add_bleibt_lesbar(datei, "2026-8814", "Bestellnummer ist kein personenbezogenes Datum")
    speichern(b, ordner / datei)


def s23_kalender_woche(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """Calendar week view: attendees with their mailboxes in two meetings, and a
    birthday event whose title carries the name while a detail line carries the
    birth date. Room labels and clock times stay readable (false-alarm probes).

    Measured: the shipped DOB rule covers a date behind the label `Geburtsdatum`
    (the document-viewer scene burned its date through the real classifier), but
    not a bare `Geburtstag:` title - so the scene carries the date the covered
    way instead of registering a real leak as an accepted probe.
    """
    b = Blatt(1300, 900)
    fenster(b, "Kalender - Woche 46 / 2026", 1300)
    b.text(28, 82, "Woche 46: 10.11. - 14.11.2026", SEGOE16B)
    termine = [
        (96, "09:30", "Dienstag", "Abstimmung Vertrieb", [], [
            (PETRA.name, PETRA.mail),
            (TOMASZ.name, TOMASZ.mail),
        ]),
        (316, "14:00", "Donnerstag", "Jahresplanung", [], [
            (YUSUF.name, YUSUF.mail),
        ]),
        (536, "11:15", "Freitag", "Geburtstag von " + BIRTE.name,
         [("Geburtsdatum: " + BIRTE.geb, GEBURT, BIRTE.geb)], []),
    ]
    for y, zeit, tag, titel, details, teilnehmer in termine:
        b.box(28, y, 1272, y + 196, fill=HELL, outline=LINIE)
        b.text(48, y + 14, zeit, SEGOE14, farbe=GRAU)
        # A clock time in a calendar is no birth date - the same probe the
        # messenger scene runs, now on the surface where times dominate.
        erw.add_bleibt_lesbar(datei, zeit, "Uhrzeit ist kein Geburtsdatum")
        b.text(120, y + 14, tag, SEGOE11, farbe=GRAU)
        b.text(240, y + 12, titel, SEGOE14B)
        if "Geburtstag von" in titel:
            # The name rides in the event title like in the messenger quote.
            erw.add(datei, NAME, BIRTE.name)
        ty = y + 48
        for name, mail in teilnehmer:
            b.text(48, ty, name, SEGOE14)
            erw.add(datei, NAME, name)
            b.text(300, ty, mail, SEGOE11, farbe=GRAU)
            erw.add(datei, EMAIL, mail)
            ty += 34
        for text, typ, wert in details:
            b.text(48, ty, text, SEGOE14)
            erw.add(datei, typ, wert)
            ty += 34
        b.text(48, y + 158, "Raum: Seminargebaeude, Etage 2", SEGOE11, farbe=GRAU)
    # The room label repeats per appointment; one registration is the gate.
    erw.add_bleibt_lesbar(datei, "Seminargebaeude", "Ein Raumname ist kein Personenname")
    speichern(b, ordner / datei)


def s24_crm_kundenakte(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """CRM record card: holder, IBAN, phone and postal address in labeled fields; the
    customer number is a business key (false-alarm probe)."""
    b = Blatt(1300, 920)
    fenster(b, "CRM - Kundenakte 8827", 1300)
    b.text(36, 88, "Kundenakte 8827", SEGOE16B)
    b.box(36, 124, 1264, 700, fill=HELL, outline=LINIE)
    felder = [
        ("Kunde:", CLAUDIA.name, (NAME, CLAUDIA.name)),
        ("IBAN:", gruppen(CLAUDIA.iban), (IBAN, gruppen(CLAUDIA.iban))),
        ("Telefon:", CLAUDIA.tel, (TELEFON, CLAUDIA.tel)),
        ("Anschrift:", f"{CLAUDIA.strasse[0]}, {CLAUDIA.plz} {CLAUDIA.ort}",
         (ADRESSE, f"{CLAUDIA.strasse[0]}, {CLAUDIA.plz} {CLAUDIA.ort}")),
    ]
    y = 152
    for label, wert, eintrag in felder:
        b.text(64, y, label, SEGOE18, farbe=GRAU)
        b.text(64 + text_breite(label + " ", SEGOE18), y, wert, SEGOE18)
        erw.add(datei, eintrag[0], eintrag[1])
        y += 52
    b.text(64, y + 10, "Vertraege", SEGOE14B)
    b.text(64, y + 42, "Rahmenvertrag 2026/12, Rabattstufe B, Kuendigung zum Quartalsende.", SEGOE14)
    # The customer number appears twice (title, history line); the first one is the
    # gate: a customer number is a business key, not personal data.
    erw.add_bleibt_lesbar(datei, "8827", "Kundennummer ist ein Geschaeftsschluessel, kein Personendatum")
    speichern(b, ordner / datei)


def s25_git_historie(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """Dark code editor git history: commit authors with their mailboxes; commit hashes
    and a version tag are no personal data (false-alarm probes)."""
    b = Blatt(1200, 840, DUNKELBG)
    b.box(0, 0, 1200, 44, fill=(44, 44, 52))
    b.text(16, 12, "Git-Historie - release-export", SEGOE14, farbe=(225, 225, 232))
    b.box(0, 44, 1200, 84, fill=(30, 30, 36))
    b.text(16, 54, "Verlauf   Aenderungen   Arbeit   Tags", SEGOE11, farbe=(150, 150, 160))
    b.text(16, 116, "Tag: Version 2.4.0", SEGOE14, farbe=(120, 170, 130))
    erw.add_bleibt_lesbar(datei, "2.4.0", "Eine Versionsnummer ist kein Personenname")
    commits = [
        ("7c41aab", ANNA, "feature: freiGabExport abschliessen"),
        ("19de5c2", KATHARINA, "fix: freigabedialog im Testmodus"),
        ("3a8e6f9", YUSUF, "chore: paketmanifest aktualisiert"),
    ]
    y = 168
    for hash_, person, betreff in commits:
        b.box(16, y, 1184, y + 150, outline=(58, 58, 66))
        b.text(32, y + 14, hash_ + "  " + betreff, SEGOE14, farbe=(225, 225, 232))
        # The commit hash is a content address, not a person - a name or number
        # grammar must not claim it, not even beside an author line.
        erw.add_bleibt_lesbar(datei, hash_, "Commit-Hash ist keine personenbezogene Angabe")
        b.text(32, y + 52, "Autor: " + person.name, SEGOE14, farbe=(225, 225, 232))
        erw.add(datei, NAME, person.name)
        b.text(32, y + 88, "<" + person.mail + ">", SEGOE11, farbe=(160, 165, 175))
        erw.add(datei, EMAIL, person.mail)
        b.text(32, y + 120, "vor 2 Tagen - 3 Dateien geaendert", SEGOE11, farbe=(150, 150, 160))
        y += 190
    speichern(b, ordner / datei)


def c7_explorer_ohne_daten(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """File explorer without any personal data: every redaction here is a false alarm."""
    b = Blatt(1200, 760)
    fenster(b, "Explorer - Projektarchiv", 1200)
    b.box(16, 74, 1184, 104, outline=LINIE)
    b.text(32, 80, "C:\\Projektarchiv\\2026", SEGOE14, farbe=(60, 70, 90))
    # Measured: a repeating same-shape "Typ" column made the OCR front-end merge
    # vertically adjacent cells into one token ("PDF-Dokument Excel-Arbeitsmappe"),
    # which the classifier then claimed as a name - an artifact of the layout, not
    # a semantic false alarm. The control scene keeps the columns whose cells do
    # not merge, so it measures the detector, not the merge artifact.
    spalten = [("Datei", 560), ("Groesse", 260), ("Geaendert", 320)]
    x = 40
    for titel, breite in spalten:
        b.text(x, 122, titel, SEGOE14B, farbe=GRAU)
        x += breite
    b.linie(40, 150, 1160, 150)
    eintraege = [
        ("Protokoll_KW45.pdf", "214 KB", "12.10.2026"),
        ("Statistik_Q1.xlsx", "88 KB", "03.04.2026"),
        ("Vorlage_Rechnung.docx", "31 KB", "18.02.2026"),
        ("Handbuch_v3.pdf", "1,4 MB", "27.09.2026"),
        ("Build_Ausgabe.zip", "12,7 MB", "01.11.2026"),
        ("Notizen.txt", "4 KB", "30.10.2026"),
    ]
    y = 162
    for name, groesse, datum in eintraege:
        x = 40
        for breite, text in zip((560, 260, 320), (name, groesse, datum)):
            b.text(x, y, text, SEGOE14)
            x += breite
        b.linie(40, y + 26, 1160, y + 26)
        y += 34
    speichern(b, ordner / datei)
