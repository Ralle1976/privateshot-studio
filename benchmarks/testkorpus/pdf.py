"""PDF documents for the file guard: invoice, employment contract, staff lists, a long contract, a scan-like
application, a photo of a letter, and a control without personal data."""
from __future__ import annotations

import io
from pathlib import Path

import fitz
import numpy as np
from PIL import Image, ImageFilter

from .daten import (
    ADRESSE,
    ANJA,
    BIRTE,
    EMAIL,
    FIRMEN,
    FIRMENADRESSE,
    FONTS,
    GEBURT,
    IBAN,
    MAX,
    NAME,
    PERSONEN,
    PETRA,
    STEUER_ID,
    TELEFON,
    TOMASZ,
    YUSUF,
    Erwartungen,
    gruppen,
    steuer_gruppen,
)

ZEILE = (0.7, 0.73, 0.78)


ARIAL, CALIBRI, TIMES = ("arial.ttf", "arialbd.ttf"), ("calibri.ttf", "calibrib.ttf"), ("times.ttf", "timesbd.ttf")


class PdfBlatt:
    """Single-column A4 pages with real (searchable) text in a Windows font."""

    def __init__(self, schrift: tuple = ARIAL) -> None:
        self.regular, self.fett = (str(FONTS / name) for name in schrift)
        self.doc = fitz.open()
        self.seite, self.y = None, 0.0

    def neue_seite(self) -> None:
        self.seite = self.doc.new_page(width=595, height=842)
        self.seite.insert_font(fontname="S", fontfile=self.regular)
        self.seite.insert_font(fontname="SB", fontfile=self.fett)
        self.y = 70

    def text(self, x: float, y: float, s: str, groesse: float = 10.5, fett: bool = False) -> None:
        self.seite.insert_text((x, y), s, fontname="SB" if fett else "S", fontsize=groesse)

    def zeile(self, s: str = "", groesse: float = 10.5, x: float = 56, abstand: float = 15.5, fett: bool = False) -> None:
        self.text(x, self.y, s, groesse, fett)
        self.y += abstand

    def linie(self, x0: float, y0: float, x1: float, y1: float) -> None:
        self.seite.draw_line((x0, y0), (x1, y1), color=ZEILE, width=0.7)

    def tabelle(self, x: float, spalten: list, zeilen: list, erw: Erwartungen, datei: str, groesse: float = 9.5, rh: float = 17) -> None:
        """Like daten.tabelle, with cells str / (type, text) / (type, text, shown text)."""
        kanten = [x + sum(b for b, _ in spalten[:n]) for n in range(len(spalten))]
        yy = self.y
        for kante, (_, titel) in zip(kanten, spalten):
            self.text(kante, yy, titel, groesse, fett=True)
        self.linie(x, yy + 4, kanten[-1] + spalten[-1][0], yy + 4)
        yy += rh
        for zeile in zeilen:
            for kante, zelle in zip(kanten, zeile):
                text = zelle
                if isinstance(zelle, tuple):
                    text = zelle[2] if len(zelle) > 2 else zelle[1]
                    erw.add(datei, zelle[0], zelle[1])
                self.text(kante, yy, text, groesse)
            yy += rh
        self.y = yy + 12

    def speichern(self, pfad: Path) -> None:
        self.doc.save(str(pfad), garbage=3, deflate=True)
        self.doc.close()


def _person(p, namensform: int) -> tuple:
    return (NAME, p.name, p.name if namensform == 0 else f"{p.nach}, {p.vor}")


def rechnung(erw: Erwartungen, ordner: Path, datei: str) -> bytes:
    """Two-page invoice for a private customer; returns the PDF bytes (used again as a mail attachment)."""
    k = PdfBlatt()
    k.neue_seite()
    k.zeile(FIRMEN[0], 15, fett=True)
    k.zeile("Musterallee 1 · 14789 Musterwerk · USt-IdNr. DE123456789", 9.5, abstand=12)
    erw.add(datei, ADRESSE, "Musterallee 1", FIRMENADRESSE)
    erw.add(datei, ADRESSE, "14789 Musterwerk", FIRMENADRESSE)
    k.zeile()
    k.zeile("Rechnung Nr. RE-2026_0815", 12, fett=True)
    k.zeile("Datum: 16.11.2026 · Kundennummer: K-100234 · Zahlungsziel: 14 Tage", 9.5, abstand=13)
    k.zeile()
    k.zeile(BIRTE.name)
    erw.add(datei, NAME, BIRTE.name)
    k.zeile(BIRTE.strasse)
    erw.add(datei, ADRESSE, BIRTE.strasse)
    k.zeile(f"{BIRTE.plz} {BIRTE.ort}")
    erw.add(datei, ADRESSE, f"{BIRTE.plz} {BIRTE.ort}")
    k.zeile()
    k.zeile("Sehr geehrte Frau Albrecht,")
    erw.add(datei, NAME, "Albrecht", "Anrede + Nachname: zählt nur, wenn jedes Vorkommen rot ist")
    k.zeile("für Ihren Auftrag 77120 berechnen wir folgende Positionen:")
    k.zeile()
    positionen = [[str(n), f"Musterteil M-{n}", "12", f"{14 + n},90 €", f"{(14 + n) * 12},00 €"] for n in range(1, 11)]
    k.tabelle(56, [(36, "Pos."), (170, "Artikel"), (60, "Menge"), (100, "Einzelpreis"), (110, "Gesamt")], positionen, erw, datei, 9.5)
    k.zeile("Rechnungsbetrag (inkl. 19 % Umsatzsteuer):     2.268,00 €", 10.5, x=250, fett=True)
    k.zeile()
    k.zeile("Der Betrag wird per Lastschrift von Ihrem Konto eingezogen:", 10)
    k.zeile("IBAN: " + gruppen(BIRTE.iban))
    erw.add(datei, IBAN, gruppen(BIRTE.iban))
    k.zeile()
    k.zeile("Ihre Ansprechpartnerin: " + ANJA.name, 10)
    erw.add(datei, NAME, ANJA.name)
    k.zeile("Telefon " + ANJA.tel + " · E-Mail " + ANJA.mail, 10)
    erw.add(datei, TELEFON, ANJA.tel)
    erw.add(datei, EMAIL, ANJA.mail)

    k.neue_seite()
    k.zeile("Anlage zur Rechnung RE-2026_0815: Liefernachweis", 12, fett=True)
    k.zeile()
    k.zeile("Lieferanschrift:", 10, fett=True)
    k.zeile(MAX.name)
    erw.add(datei, NAME, MAX.name)
    k.zeile(MAX.strasse)
    erw.add(datei, ADRESSE, MAX.strasse)
    k.zeile(f"{MAX.plz} {MAX.ort}")
    erw.add(datei, ADRESSE, f"{MAX.plz} {MAX.ort}")
    k.zeile()
    k.zeile("Geliefert am 18.11.2026 durch die Musterlogistik GmbH & Co. KG.")
    k.zeile("Unterschrift (elektronisch): " + ANJA.name)
    erw.add(datei, NAME, ANJA.name)
    k.speichern(ordner / datei)
    return (ordner / datei).read_bytes()


def arbeitsvertrag(erw: Erwartungen, ordner: Path, datei: str) -> None:
    v = PdfBlatt(CALIBRI)
    v.neue_seite()
    v.zeile("Arbeitsvertrag", 16, fett=True)
    v.zeile()
    v.zeile("zwischen")
    v.zeile("der " + FIRMEN[0] + ", Musterallee 1, 11111 Musterstadt  – nachfolgend Arbeitgeber –", 10.5, abstand=13)
    v.zeile("und")
    v.zeile("Frau " + PETRA.name, 11, fett=True)
    erw.add(datei, NAME, PETRA.name)
    v.zeile(f"geboren am {PETRA.geb} in Probefeld", 10.5)
    erw.add(datei, GEBURT, PETRA.geb)
    v.zeile(PETRA.strasse, 10.5)
    erw.add(datei, ADRESSE, PETRA.strasse)
    v.zeile(f"{PETRA.plz} {PETRA.ort}", 10.5)
    erw.add(datei, ADRESSE, f"{PETRA.plz} {PETRA.ort}")
    v.zeile("– nachfolgend Arbeitnehmerin –", 10.5)
    v.zeile()
    for absatz in ("§ 1 Tätigkeit", "Die Arbeitnehmerin wird als Sachbearbeiterin im Einkauf beschäftigt.",
                   "§ 2 Beginn und Probezeit", "Das Arbeitsverhältnis beginnt am 01.12.2026. Die Probezeit beträgt drei Monate.",
                   "§ 3 Arbeitszeit", "Die regelmäßige wöchentliche Arbeitszeit beträgt 38 Stunden, verteilt auf fünf Tage.",
                   "§ 4 Vergütung", "Die Arbeitnehmerin erhält ein Jahresgehalt von 58.500 Euro brutto, zahlbar in zwölf Monatsraten."):
        v.zeile(absatz, 10.5, fett=absatz.startswith("§"))
    v.zeile()
    v.neue_seite()
    for n in range(1, 9):
        v.zeile(f"§ {4 + n} Mustertext", 10.5, fett=True)
        v.zeile("Diese Regelung ist ein Mustertext ohne Bezug zu einer Person. Fristen betragen zwei Wochen zum Monatsende.")
        v.zeile()
    v.neue_seite()
    v.zeile("Anlage A – Personalbogen", 13, fett=True)
    v.zeile()
    steuer = steuer_gruppen(PETRA.steuer)
    zeilen = [
        ["Name", (NAME, PETRA.name)],
        ["Anschrift", (ADRESSE, f"{PETRA.strasse}, {PETRA.plz} {PETRA.ort}")],
        ["Geburtsdatum", (GEBURT, PETRA.geb)],
        ["Steuer-ID", (STEUER_ID, steuer)],
        ["Bankverbindung (IBAN)", (IBAN, gruppen(PETRA.iban))],
        ["Private Telefonnummer", (TELEFON, PETRA.tel)],
        ["E-Mail-Adresse", (EMAIL, PETRA.mail)],
        ["Notfallkontakt", (NAME, TOMASZ.name, f"{TOMASZ.name}, Telefon {TOMASZ.tel}")],
    ]
    v.tabelle(56, [(175, "Feld"), (300, "Angabe")], zeilen, erw, datei, 10, 22)
    erw.add(datei, TELEFON, TOMASZ.tel)
    v.speichern(ordner / datei)


def mitarbeiterliste(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """HR export: the staff twice, once as 'First Last', once as 'Last, First'."""
    m = PdfBlatt()
    m.neue_seite()
    m.zeile("Mitarbeiterliste (Export 16.11.2026)", 12, fett=True)
    m.zeile()
    for durchlauf in range(2):
        zeilen = [[_person(p, durchlauf), (GEBURT, p.geb), (TELEFON, p.tel), (EMAIL, p.mail), (STEUER_ID, steuer_gruppen(p.steuer))] for p in PERSONEN]
        m.tabelle(36, [(118, "Name"), (66, "Geburtsdatum"), (80, "Telefon"), (175, "E-Mail"), (78, "Steuer-ID")], zeilen, erw, datei, 8.8, 15.5)
    m.neue_seite()
    m.zeile("Bankverbindungen (Export 16.11.2026)", 12, fett=True)
    m.zeile()
    zeilen = [[(NAME, p.name), (IBAN, gruppen(p.iban))] for p in PERSONEN]
    m.tabelle(56, [(180, "Name"), (160, "IBAN")], zeilen, erw, datei, 9.5, 18)
    m.speichern(ordner / datei)


def vertrag_60_seiten(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """Personal data on page 1 only; pages 51 to 60 lie beyond the 50-page scan limit of the file guard."""
    v = PdfBlatt(TIMES)
    v.neue_seite()
    v.zeile("Rahmenvertrag über Lieferungen", 14, fett=True)
    v.zeile()
    v.zeile("zwischen", abstand=20)
    v.zeile(FIRMEN[1] + ", vertreten durch Herrn " + YUSUF.name, 11, fett=True)
    erw.add(datei, NAME, YUSUF.name)
    v.zeile("Einkauf · " + YUSUF.strasse + " · " + f"{YUSUF.plz} {YUSUF.ort}", 10.5)
    erw.add(datei, ADRESSE, YUSUF.strasse)
    erw.add(datei, ADRESSE, f"{YUSUF.plz} {YUSUF.ort}", FIRMENADRESSE)
    v.zeile("Telefon " + YUSUF.tel + " · E-Mail " + YUSUF.mail, 10.5)
    erw.add(datei, TELEFON, YUSUF.tel)
    erw.add(datei, EMAIL, YUSUF.mail)
    v.zeile()
    v.zeile("und", abstand=20)
    v.zeile(FIRMEN[0] + ", vertreten durch Herrn Maximilian von Bergmann", 11, fett=True)
    erw.add(datei, NAME, MAX.name)
    v.zeile("Verkauf · Ringallee 24 · 45678 Neumusterdorf", 10.5)
    erw.add(datei, ADRESSE, MAX.strasse)
    erw.add(datei, ADRESSE, "45678 Neumusterdorf", FIRMENADRESSE)
    v.zeile("Telefon 0711 000 12 34", 10.5)
    erw.add(datei, TELEFON, MAX.tel)
    v.text(420, 810, "Seite 1 von 60", 9)
    for n in range(2, 61):
        v.neue_seite()
        v.zeile(f"§ {n} Mustertext", 11, fett=True)
        for _ in range(30):
            v.zeile("Die Vertragsparteien regeln hier Lieferfristen, Mengen, Preise und Gewährleistung nach den Mustervorgaben.", 10)
        v.text(420, 810, f"Seite {n} von 60", 9)
    v.speichern(ordner / datei)


def _bewerbung(erw: Erwartungen, datei: str) -> PdfBlatt:
    ANNA = PERSONEN[8]
    b = PdfBlatt()
    b.neue_seite()
    b.zeile(ANNA.name, 12, fett=True)
    erw.add(datei, NAME, ANNA.name)
    b.zeile(ANNA.strasse, 10, abstand=14)
    erw.add(datei, ADRESSE, ANNA.strasse)
    b.zeile(f"{ANNA.plz} {ANNA.ort}", 10, abstand=14)
    erw.add(datei, ADRESSE, f"{ANNA.plz} {ANNA.ort}")
    b.zeile(ANNA.mail, 10, abstand=14)
    erw.add(datei, EMAIL, ANNA.mail)
    b.zeile()
    b.zeile(FIRMEN[0], 11, fett=True)
    b.zeile("Personalwesen · Musterallee 1 · 11111 Musterstadt")
    b.zeile()
    b.zeile("Musterbrunn, 16.11.2026")
    b.zeile()
    b.zeile("Bewerbung als Fachinformatikerin", 12, fett=True)
    b.zeile()
    b.zeile("Sehr geehrte Damen und Herren,")
    b.zeile(f"geboren am {ANNA.geb} in Musterbrunn, bewerbe ich mich um die ausgeschriebene Stelle.")
    erw.add(datei, GEBURT, ANNA.geb)
    b.zeile("Nach meiner Ausbildung an der Musterschule habe ich drei Jahre Erfahrung im First-Level-Support gesammelt.")
    b.zeile("Erreichbar bin ich unter " + ANNA.tel + " oder per E-Mail.")
    erw.add(datei, TELEFON, ANNA.tel)
    b.zeile()
    b.zeile("Mit freundlichen Grüßen")
    b.zeile()
    b.zeile(ANNA.name)
    erw.add(datei, NAME, ANNA.name)
    return b


def scan_bewerbung(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """The letter as a 150-dpi scan: slightly crooked, greyish, noise, JPEG artefacts."""
    pix = _bewerbung(erw, datei).seite.get_pixmap(dpi=150)
    im = Image.open(io.BytesIO(pix.tobytes("png"))).convert("RGB").rotate(-0.6, resample=Image.BICUBIC, fillcolor=(250, 248, 242))
    arr = np.asarray(im).astype(np.int16) + np.random.default_rng(7).normal(0, 7, im.size[::-1])[..., None] - 10
    im = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(0.5))
    puffer = io.BytesIO()
    im.save(puffer, "JPEG", quality=72)
    doc = fitz.open()
    seite = doc.new_page(width=595, height=842)
    seite.insert_image(seite.rect, stream=puffer.getvalue())
    doc.save(str(ordner / datei), garbage=3, deflate=True)


def foto_brief(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """The same letter as a phone photo: paper on a desk, tilted, uneven light, blur, noise."""
    pix = _bewerbung(erw, datei).seite.get_pixmap(dpi=100)
    papier = Image.open(io.BytesIO(pix.tobytes("png"))).convert("RGB").rotate(-1.6, resample=Image.BICUBIC, fillcolor=(78, 62, 50))
    foto = Image.new("RGB", (1800, 1350), (78, 62, 50))
    foto.paste(papier, (480, 80))
    arr = np.asarray(foto).astype(np.float32)
    _, xx = np.mgrid[0:1350, 0:1800]
    arr *= (1.14 - 0.30 * xx / 1800)[..., None]
    arr[..., 2] *= 0.96
    arr += np.random.default_rng(11).normal(0, 5, arr.shape)
    im = Image.fromarray(np.clip(arr, 0, 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(0.8))
    im.save(ordner / datei, "JPEG", quality=74)


def staedte_und_firmen(erw: Erwartungen, ordner: Path, datei: str) -> None:
    """Control: places, companies, amounts and dates only."""
    k = PdfBlatt()
    k.neue_seite()
    k.zeile("Standorte und Lieferanten – Übersicht 2026", 12, fett=True)
    k.zeile()
    orte = ("Musterstadt", "Beispielburg", "Probefeld", "Neumusterdorf", "Musterhausen", "Beispielrode", "Musterfeld", "Beispielheim", "Musterbrunn", "Beispielstein")
    zeilen = [[orte[n % 10], FIRMEN[n % 4], f"{n % 12 + 1}/2026", f"{1200 + 350 * n} €"] for n in range(30)]
    k.tabelle(56, [(140, "Ort"), (200, "Unternehmen"), (80, "Berichtsmonat"), (90, "Umsatz")], zeilen, erw, datei, 9.5, 17)
    k.speichern(ordner / datei)
