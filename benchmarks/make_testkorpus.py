"""Builds Testkorpus/: a test corpus with invented data for PrivateShot.

  01_Screenshots/   rendered program windows for the screenshot editor
  02_Webseite/      one self-contained HTML page to open in a browser and capture for real
  03_Dateien/       files for the file guard (PDF, EML, MSG) incl. types the guard does not read
  04_Ohne_.../      files without any personal data: every hit here is a false alarm
  ERWARTET.json     per file: every personal-data item a correct detector has to find

Every name, address, number and mailbox is invented. IBANs carry valid check digits, tax ids follow the
German check-digit scheme and card numbers are the public Luhn test numbers.
Usage: python benchmarks/make_testkorpus.py            (Windows; needs Pillow, PyMuPDF, openpyxl)
"""
from __future__ import annotations

import json
import shutil
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from benchmarks.testkorpus import bilder, mail_office, pdf, webseite  # noqa: E402
from benchmarks.testkorpus.daten import Erwartungen  # noqa: E402

HINWEIS = ("Testkorpus für PrivateShot mit ausschließlich erfundenen Daten. "
           "Jede Übereinstimmung mit realen Personen, Firmen, Konten oder Anschriften ist Zufall. "
           "'items' listet je Datei, was eine korrekte Erkennung finden muss; 'wird_nicht_gelesen' markiert "
           "Daten in Dateien oder Anhängen, die der Datei-Wächter nicht liest.")


def main() -> None:
    basis = ROOT / "Testkorpus"
    if basis.exists():
        shutil.rmtree(basis)
    nicht = basis / "03_Dateien" / "Nicht_unterstuetzt_Word_Excel_Text"
    for ordner in (basis / "02_Webseite", basis / "03_Dateien", basis / "04_Ohne_Personendaten", nicht):
        ordner.mkdir(parents=True, exist_ok=True)
    erw = Erwartungen()
    bilder.alle_bilder(erw, basis)
    webseite.kundenportal(erw, basis, "02_Webseite/kundenportal.html")

    d = "03_Dateien/"
    rechnung = pdf.rechnung(erw, basis, d + "D1_Rechnung_2026_0815.pdf")
    pdf.arbeitsvertrag(erw, basis, d + "D2_Arbeitsvertrag.pdf")
    pdf.mitarbeiterliste(erw, basis, d + "D3_Mitarbeiterliste_Export.pdf")
    pdf.scan_bewerbung(erw, basis, d + "D4_Scan_Bewerbung.pdf")
    pdf.foto_brief(erw, basis, d + "D5_Foto_Brief.jpg")
    mail_office.mail_mit_anhang(erw, basis, d + "D6_E-Mail_mit_Anhang.eml", rechnung)
    mail_office.mail_einfach(erw, basis, d + "D7_E-Mail_einfach.eml")
    mail_office.outlook_notiz(erw, basis, d + "D8_Outlook_Notiz.msg")
    pdf.vertrag_60_seiten(erw, basis, d + "D9_Vertrag_60_Seiten.pdf")
    mail_office.nicht_unterstuetzte_dateien(erw, nicht, d + "Nicht_unterstuetzt_Word_Excel_Text")
    pdf.staedte_und_firmen(erw, basis, "04_Ohne_Personendaten/C3_Staedte_und_Firmen.pdf")

    (basis / "ERWARTET.json").write_text(json.dumps({"hinweis": HINWEIS, "dateien": dict(erw.dateien)}, ensure_ascii=False, indent=1), encoding="utf-8")
    shutil.copy(ROOT / "benchmarks" / "testkorpus" / "Testleitfaden.md", basis / "Testleitfaden.md")
    print(f"Testkorpus angelegt: {basis} ({sum(1 for f in basis.rglob('*') if f.is_file())} Dateien, "
          f"{sum(len(v) for v in erw.dateien.values())} erwartete Funde in {len(erw.dateien)} Dateien)")


if __name__ == "__main__":
    main()
