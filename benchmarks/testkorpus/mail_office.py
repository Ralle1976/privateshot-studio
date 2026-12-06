"""Mails and office files for the file guard: two .eml, one .msg, and files the guard does not read."""
from __future__ import annotations

import ctypes
import io
import zipfile
from ctypes import wintypes
from email import policy
from email.message import EmailMessage
from pathlib import Path
from xml.sax.saxutils import escape

from openpyxl import Workbook

from .daten import (
    ADRESSE,
    ANJA,
    BIRTE,
    CLAUDIA,
    EMAIL,
    FIRMEN,
    GEBURT,
    IBAN,
    KENAN,
    NAME,
    PERSONEN,
    PETRA,
    SEGOE14,
    SEGOE14B,
    STEUER_ID,
    TELEFON,
    TOMASZ,
    VORNAME,
    YUSUF,
    Blatt,
    Erwartungen,
    gruppen,
    steuer_gruppen,
)
from .gdi import text_zeichnen

NICHT_GELESEN = "Dateityp, den der Datei-Wächter nicht liest"


def _signatur_bild() -> bytes:
    """Signature image of the kind that gets appended to mails (text drawn by Windows, like in real ones)."""
    b = Blatt(620, 120)
    grau = (90, 98, 112)
    b.text(16, 14, "Mit freundlichen Grüßen", SEGOE14)
    b.text(16, 44, ANJA.name, SEGOE14B)
    b.text(16, 70, "Personalwesen · " + FIRMEN[0], SEGOE14, farbe=grau)
    b.text(16, 94, "Telefon " + ANJA.tel, SEGOE14, farbe=grau)
    puffer = io.BytesIO()
    text_zeichnen(b.im, b.texte).save(puffer, "JPEG", quality=88)
    return puffer.getvalue()


def _zip_anhang() -> bytes:
    """Zip with a customer list inside: the guard counts it as not checked."""
    puffer = io.BytesIO()
    with zipfile.ZipFile(puffer, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("Kunden.csv", "Kunde;E-Mail;Telefon;IBAN\n" + "".join(f"{p.name};{p.mail};{p.tel};{p.iban}\n" for p in PERSONEN[:5]))
    return puffer.getvalue()


def mail_mit_anhang(erw: Erwartungen, ordner: Path, datei: str, rechnung_pdf: bytes) -> None:
    text = (
        "Hallo Claudia,\n\n"
        "anbei die Rechnung 2026_0815 für die Bestellung von Birte Albrecht. Bitte bis Freitag freigeben.\n"
        "Bei Fragen bin ich unter " + ANJA.tel + " erreichbar.\n\n"
        "Viele Grüße\n" + ANJA.name + "\nPersonalwesen · " + FIRMEN[0] + "\n"
        + f"{ANJA.strasse}, {ANJA.plz} {ANJA.ort}\nTelefon {ANJA.tel} · E-Mail {ANJA.mail}\n"
    )
    html = ("<html><body><p>Hallo Claudia,</p><p>anbei die Rechnung 2026_0815 f&uuml;r die Bestellung von Birte Albrecht. "
            "Bitte bis Freitag freigeben. Bei Fragen bin ich unter " + ANJA.tel + " erreichbar.</p><p>Viele Gr&uuml;&szlig;e<br>"
            + f"<b>{ANJA.name}</b><br>Personalwesen · {FIRMEN[0]}<br>{ANJA.strasse}, {ANJA.plz} {ANJA.ort}<br>"
            + f"Telefon {ANJA.tel} · E-Mail {ANJA.mail}</p></body></html>")
    msg = EmailMessage(policy=policy.SMTP)
    msg["From"] = f"{ANJA.name} <{ANJA.mail}>"
    msg["To"] = f"{CLAUDIA.name} <{CLAUDIA.mail}>"
    msg["Cc"] = f"{YUSUF.name} <{YUSUF.mail}>"
    msg["Subject"] = "Rechnung 2026_0815 zur Freigabe"
    msg["Date"] = "Mon, 16 Nov 2026 09:12:00 +0100"
    msg.set_content(text, cte="quoted-printable")
    msg.add_alternative(html, subtype="html", cte="quoted-printable")
    msg.add_attachment(rechnung_pdf, maintype="application", subtype="pdf", filename="Rechnung_2026_0815.pdf")
    msg.add_attachment(_signatur_bild(), maintype="image", subtype="jpeg", filename="Unterschrift.jpg")
    msg.add_attachment(_zip_anhang(), maintype="application", subtype="zip", filename="Anlagen.zip")
    (ordner / datei).write_bytes(msg.as_bytes())

    for p in (ANJA, CLAUDIA, YUSUF):  # Absender, Empfänger, Kopie
        erw.add(datei, NAME, p.name, "in der Kopfzeile der Mail")
        erw.add(datei, EMAIL, p.mail, "in der Kopfzeile der Mail")
    for typ, wert in ((VORNAME, "Claudia"), (NAME, BIRTE.name), (TELEFON, ANJA.tel), (NAME, ANJA.name), (ADRESSE, ANJA.strasse),
                      (ADRESSE, f"{ANJA.plz} {ANJA.ort}"), (TELEFON, ANJA.tel), (EMAIL, ANJA.mail)):
        erw.add(datei, typ, wert)
    for typ, wert in ((NAME, ANJA.name), (TELEFON, ANJA.tel)):
        erw.add(datei, typ, wert, "im Bild-Anhang Unterschrift.jpg")
    for p in PERSONEN[:5]:
        for typ, wert in ((NAME, p.name), (EMAIL, p.mail), (TELEFON, p.tel), (IBAN, p.iban)):
            erw.add(datei, typ, wert, "im ZIP-Anhang Anlagen.zip", wird_gelesen=False)
    erw.add(datei, NAME, BIRTE.name, "im PDF-Anhang: wird als eigene Datei (D1) geprüft", wird_gelesen=False)


def mail_einfach(erw: Erwartungen, ordner: Path, datei: str) -> None:
    text = (
        "Guten Tag Herr Wiśniewski,\n\n"
        "wie telefonisch besprochen erhalten Sie die Unterlagen nächste Woche.\n"
        "Petra Nowak vom Einkauf hat die Bestellung bereits bestätigt.\n\n"
        "Meine neue Durchwahl ist 4412, das Mobil ist " + KENAN.tel + ".\n"
        "Für die Rückerstattung: IBAN " + gruppen(KENAN.iban) + "\n\n"
        + KENAN.name + "\nLager · " + FIRMEN[0] + "\n"
    )
    html = ("<html><body><p>Guten Tag Herr Wiśniewski,</p><p>wie telefonisch besprochen erhalten Sie die Unterlagen nächste Woche.<br>"
            "Petra Nowak vom Einkauf hat die Bestellung bereits bestätigt.</p><p>Meine neue Durchwahl ist 4412, das Mobil ist "
            + KENAN.tel + ".<br>Für die Rückerstattung: IBAN " + gruppen(KENAN.iban) + "</p>"
            + f"<table><tr><td><b>{KENAN.name}</b></td></tr><tr><td>Lager · {FIRMEN[0]}</td></tr></table></body></html>")
    msg = EmailMessage(policy=policy.SMTP)
    msg["From"] = f"{KENAN.name} <{KENAN.mail}>"
    msg["To"] = f"{TOMASZ.name} <{TOMASZ.mail}>"
    msg["Subject"] = "Unterlagen und neue Durchwahl"
    msg["Date"] = "Mon, 16 Nov 2026 11:40:00 +0100"
    msg.set_content(text, cte="quoted-printable")
    msg.add_alternative(html, subtype="html", cte="base64")
    (ordner / datei).write_bytes(msg.as_bytes())
    for p in (KENAN, TOMASZ):
        erw.add(datei, NAME, p.name, "in der Kopfzeile der Mail")
        erw.add(datei, EMAIL, p.mail, "in der Kopfzeile der Mail")
    erw.add(datei, NAME, "Wiśniewski", "Anrede + Nachname: zählt nur, wenn jedes Vorkommen rot ist")
    for typ, wert, hinweis in ((NAME, PETRA.name, ""), (TELEFON, "4412", "Kurzwahl hinter dem Wort Durchwahl: darf gelb bleiben"),
                               (TELEFON, KENAN.tel, ""), (IBAN, gruppen(KENAN.iban), ""), (NAME, KENAN.name, "")):
        erw.add(datei, typ, wert, hinweis)


def _ole_datei(pfad: Path, streams: dict[str, str]) -> None:
    """Writes a compound file with one UTF-16 stream per entry through the Windows storage API
    (StgCreateDocfile + IStorage::CreateStream), the same way the program's own self-test does it."""
    ole32 = ctypes.OleDLL("ole32")
    ole32.StgCreateDocfile.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, ctypes.POINTER(ctypes.c_void_p)]
    eigen, freigeben, uebernehmen = 0x10, 0x2, 0x9  # STGM_SHARE_EXCLUSIVE; IUnknown::Release; IStorage::Commit
    modus = 0x1000 | 0x2 | eigen  # STGM_CREATE | STGM_READWRITE | STGM_SHARE_EXCLUSIVE

    def aufruf(objekt, index, ergebnis, *argumente):
        tabelle = ctypes.cast(objekt, ctypes.POINTER(ctypes.POINTER(ctypes.c_void_p))).contents
        funktion = ctypes.WINFUNCTYPE(ergebnis, ctypes.c_void_p, *[a[0] for a in argumente])(tabelle[index])
        return funktion(objekt, *[a[1] for a in argumente])

    speicher = ctypes.c_void_p()
    ole32.StgCreateDocfile(str(pfad), modus, 0, ctypes.byref(speicher))
    try:
        for name, text in streams.items():
            daten = ctypes.c_char_p((text + "\0").encode("utf-16-le"))
            strom = ctypes.c_void_p()
            fehler = aufruf(speicher, 3, ctypes.c_long, (wintypes.LPCWSTR, name), (wintypes.DWORD, modus), (wintypes.DWORD, 0),
                            (wintypes.DWORD, 0), (ctypes.POINTER(ctypes.c_void_p), ctypes.byref(strom)))
            if fehler < 0:
                raise OSError(f"IStorage::CreateStream failed for {name}: 0x{fehler & 0xFFFFFFFF:08X}")
            anzahl = wintypes.ULONG(0)
            fehler = aufruf(strom, 4, ctypes.c_long, (ctypes.c_void_p, daten), (wintypes.ULONG, len(daten.value)),
                            (ctypes.POINTER(wintypes.ULONG), ctypes.byref(anzahl)))
            aufruf(strom, freigeben, ctypes.c_ulong)
            if fehler < 0 or anzahl.value != len(daten.value):
                raise OSError(f"IStream::Write failed for {name}")
        aufruf(speicher, uebernehmen, ctypes.c_long, (wintypes.DWORD, 0))
    finally:
        aufruf(speicher, freigeben, ctypes.c_ulong)


def outlook_notiz(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """Minimal .msg with the streams the guard's Outlook parser reads (subject, sender, body)."""
    p = CLAUDIA
    steuer = steuer_gruppen(p.steuer)
    text = (f"Zur Personalakte: {p.name}\r\nGeburtsdatum: {p.geb}\r\nSteuer-ID: {steuer}\r\nBankverbindung: {gruppen(p.iban)}\r\n"
            f"Telefon: {p.tel}\r\nE-Mail: {p.mail}\r\n")
    _ole_datei(ordner / datei, {
        "__substg1.0_0037001F": f"Personalakte {p.nach}", "__substg1.0_0C1A001F": ANJA.name,
        "__substg1.0_0C1F001F": ANJA.mail, "__substg1.0_1000001F": text,
    })
    for typ, wert in ((NAME, ANJA.name), (EMAIL, ANJA.mail), (NAME, p.name), (GEBURT, p.geb), (STEUER_ID, steuer), (IBAN, gruppen(p.iban)),
                      (TELEFON, p.tel), (EMAIL, p.mail)):
        erw.add(datei, typ, wert)


def _docx(pfad: Path, absaetze: list[str]) -> None:
    dokument = ('<?xml version="1.0" encoding="UTF-8" standalone="yes"?>'
                '<w:document xmlns:w="http://schemas.openxmlformats.org/wordprocessingml/2006/main"><w:body>'
                + "".join(f'<w:p><w:r><w:t xml:space="preserve">{escape(a)}</w:t></w:r></w:p>' for a in absaetze)
                + "<w:sectPr/></w:body></w:document>")
    with zipfile.ZipFile(pfad, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("[Content_Types].xml",
                   '<?xml version="1.0" encoding="UTF-8"?><Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'
                   '<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>'
                   '<Default Extension="xml" ContentType="application/xml"/><Override PartName="/word/document.xml" '
                   'ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"/></Types>')
        z.writestr("_rels/.rels",
                   '<?xml version="1.0" encoding="UTF-8"?><Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">'
                   '<Relationship Id="rId1" Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument" '
                   'Target="word/document.xml"/></Relationships>')
        z.writestr("word/document.xml", dokument)


def nicht_unterstuetzte_dateien(erw: Erwartungen, ordner: Path, praefix: str) -> None:
    """Word, Excel, text and csv with personal data: the guard does not read them at all."""
    k = PETRA
    name_docx = f"{praefix}/Angebot_fuer_Petra_Nowak.docx"
    _docx(ordner / "Angebot_fuer_Petra_Nowak.docx", ["Angebot 77001 der Beispielhandel AG",
           f"Sehr geehrte Frau {k.nach},", f"wie besprochen liefern wir an {k.name}, {k.strasse}, {k.plz} {k.ort}.",
           f"Für Rückfragen: {k.tel} oder {k.mail}. Zahlung bitte an " + gruppen(k.iban) + "."])
    for typ, wert in ((NAME, k.name), (ADRESSE, k.strasse), (ADRESSE, f"{k.plz} {k.ort}"), (TELEFON, k.tel), (EMAIL, k.mail), (IBAN, gruppen(k.iban))):
        erw.add(name_docx, typ, wert, NICHT_GELESEN, wird_gelesen=False)

    name_xlsx = f"{praefix}/Kundenliste.xlsx"
    wb = Workbook()
    ws = wb.active
    ws.title = "Kunden"
    ws.append(["Kunde", "E-Mail", "Telefon", "IBAN", "Geburtsdatum"])
    for p in PERSONEN:
        ws.append([p.name, p.mail, p.tel, gruppen(p.iban), p.geb])
    wb.save(ordner / "Kundenliste.xlsx")
    for p in PERSONEN:
        for typ, wert in ((NAME, p.name), (EMAIL, p.mail), (TELEFON, p.tel), (IBAN, gruppen(p.iban)), (GEBURT, p.geb)):
            erw.add(name_xlsx, typ, wert, NICHT_GELESEN, wird_gelesen=False)

    name_txt = f"{praefix}/Notizen.txt"
    (ordner / "Notizen.txt").write_text(f"Wichtig: {YUSUF.name} anrufen ({YUSUF.tel}).\nSeine Adresse: {YUSUF.strasse}, {YUSUF.plz} {YUSUF.ort}.\n", encoding="utf-8")
    for typ, wert in ((NAME, YUSUF.name), (TELEFON, YUSUF.tel), (ADRESSE, YUSUF.strasse)):
        erw.add(name_txt, typ, wert, NICHT_GELESEN, wird_gelesen=False)

    name_csv = f"{praefix}/Kundendaten.csv"
    (ordner / "Kundendaten.csv").write_text("Kunde;E-Mail;Telefon\n" + "".join(f"{p.name};{p.mail};{p.tel}\n" for p in PERSONEN), encoding="utf-8")
    for p in PERSONEN:
        for typ, wert in ((NAME, p.name), (EMAIL, p.mail), (TELEFON, p.tel)):
            erw.add(name_csv, typ, wert, NICHT_GELESEN, wird_gelesen=False)
