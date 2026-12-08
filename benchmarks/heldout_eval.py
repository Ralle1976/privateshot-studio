"""Held-out layouts (NOT part of the 8-variant PDF) to check that the engine is not overfit.

Generates 4 synthetic screenshots with PIL (Segoe UI) and exact word boxes:
  H1  English-header table (First Name | Last Name | Company | City | Phone) incl. N/A + company rows
  H2  Form sheet with 'Label: value' fields (Vorname:/Nachname:/Ansprechpartner:/Firma:/Ort:)
  H3  E-mail prose with salutation, inline names, signature, cities/weekdays as distractors
  H4  Header-less distractor list (companies, cities, products, departments) -> must stay clean
Standard row recall scoring (row recall over required name words; FP = non-name words covered).
"""
from __future__ import annotations

import json
import os
import sys
from pathlib import Path

import binary_spawn as bsp
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build" / "bench"
EXE = OUT / "bench_eval.exe"
FONT = os.path.join(os.environ.get("WINDIR", ""), "Fonts", "segoeui.ttf")
FONT_B = os.path.join(os.environ.get("WINDIR", ""), "Fonts", "segoeuib.ttf")


class Canvas:
    def __init__(self, w, h, size=17):
        self.img = Image.new("RGB", (w, h), (255, 255, 255))
        self.d = ImageDraw.Draw(self.img)
        self.f = ImageFont.truetype(FONT, size)
        self.fb = ImageFont.truetype(FONT_B, size)
        self.words = []  # (x0,y0,x1,y1,text,label,row)

    def text(self, x, y, s, labels=None, row=None, bold=False, fill=(25, 25, 30)):
        """labels: list per whitespace word: 'name' | 'neutral' | 'non' (default non)."""
        f = self.fb if bold else self.f
        parts = s.split(" ")
        labels = labels or ["non"] * len(parts)
        cx = x
        space = f.getlength(" ")
        for p, lb in zip(parts, labels):
            bb = f.getbbox(p)
            self.d.text((cx, y), p, font=f, fill=fill)
            self.words.append((cx + bb[0], y + bb[1], cx + bb[2], y + bb[3], p, lb, row))
            cx += f.getlength(p) + space
        return cx


def h1():
    c = Canvas(1100, 620)
    c.text(30, 20, "Customer contacts - export", bold=True)
    hdr = ["First Name", "Last Name", "Company", "City", "Phone"]
    xs = [30, 200, 380, 650, 840]
    c.d.rectangle([24, 62, 1070, 92], fill=(40, 60, 110))
    for x, hname in zip(xs, hdr):
        c.text(x, 66, hname, fill=(255, 255, 255))
    rows = [
        ("Lena", "Hoffmann", "Brandt Logistik GmbH", "Bremen", "+49 421 556677", True),
        ("Miguel", "Ortega", "Iberia Foods S.A.", "Valencia", "+34 961 223344", True),
        ("N/A", "N/A", "Nordlicht Media KG", "Kiel", "+49 431 998877", False),
        ("Priya", "Raman", "Lakeside Partners LLC", "Chicago", "+1 312 5550188", True),
        ("Sven", "Larsen", "Fjord Shipping AS", "Bergen", "+47 55 123456", True),
        ("Reception", "Desk", "Hotel Aurora Ltd.", "Dublin", "+353 1 4445566", False),
        ("Elif", "Demir", "Anatolia Textil A.S.", "Izmir", "+90 232 1112233", True),
        ("Tomás", "Herrera", "Andes Mining Corp.", "Lima", "+51 1 6667788", True),
        ("Ольга", "Смирнова", "Volga Trade OOO", "Kazan", "+7 843 2223344", True),
        ("unknown", "unknown", "Rhein Pharma AG", "Basel", "+41 61 7778899", False),
        ("Noah", "Fischer", "Alpen Solar GmbH", "Innsbruck", "+43 512 334455", True),
        ("Fatima", "Zahra", "Atlas Consulting SARL", "Rabat", "+212 537 112233", True),
    ]
    y = 104
    for k, (fn, ln, co, ci, ph, is_name) in enumerate(rows):
        lab = "name" if is_name else "non"
        c.text(xs[0], y, fn, [lab] * len(fn.split()), row=k)
        c.text(xs[1], y, ln, [lab] * len(ln.split()), row=k)
        c.text(xs[2], y, co, row=k)
        c.text(xs[3], y, ci, row=k)
        c.text(xs[4], y, ph, ["neutral"] * len(ph.split()), row=k)
        y += 38
    return c


def h2():
    c = Canvas(1000, 560)
    c.text(30, 20, "Antragsformular Kundenkonto", bold=True)
    c.text(30, 80, "Vorname: Jonas", ["non", "name"], row=0)
    c.text(420, 80, "Nachname: Becker", ["non", "name"], row=0)
    c.text(30, 130, "Ansprechpartner: Dr. Katrin Vogel", ["non", "neutral", "name", "name"], row=1)
    c.text(30, 180, "Firma: Seeblick Immobilien GmbH")
    c.text(30, 230, "Ort: Freiburg im Breisgau")
    c.text(30, 280, "Abteilung: Rechnungsprüfung")
    c.text(30, 330, "Bearbeiter: Anton Weißgerber", ["non", "name", "name"], row=2)
    c.text(30, 380, "Status: genehmigt am Dienstag")
    c.text(30, 430, "Kontakt: Marta Nowicka, Tel. 0761 2345678", ["non", "name", "name", "non", "neutral", "neutral"], row=3)
    return c


def h3():
    c = Canvas(1100, 520)
    c.text(30, 20, "Re: Terminbestätigung Projekt Nordstern", bold=True)
    c.text(30, 70, "Sehr geehrte Frau Schneider,", ["non", "non", "neutral", "name"], row=0)
    c.text(30, 110, "vielen Dank für Ihre Nachricht. Der Termin mit Herrn Dr. Jonas Becker findet am Montag in Hamburg statt.",
           ["non"] * 8 + ["neutral", "neutral", "name", "name"] + ["non"] * 6, row=1)
    c.text(30, 150, "Bitte bringen Sie die Unterlagen der Stadtwerke München und den Bericht von Anna Lindgren mit.",
           ["non"] * 12 + ["name", "name", "non"], row=2)
    c.text(30, 190, "Die Lieferung erfolgt über Kühne Logistik und das Lager Süd.")
    c.text(30, 260, "Mit freundlichen Grüßen")
    c.text(30, 300, "Katrin Vogel", ["name", "name"], row=3)
    c.text(30, 330, "Vertrieb Nord | Musterfirma AG")
    return c


def h4():
    c = Canvas(900, 600)
    c.text(30, 60, "Nachricht: Bitte Unterlagen an Bosch Rexroth, Kiel Hafen, Vertrieb Nord,")
    c.text(30, 100, "Rotkäppchen Sekt, Hamburg Süd, Haribo Goldbären und Lufthansa Technik senden.")
    c.text(30, 140, "Standorte: Bad Homburg, Sankt Augustin, Rügenwalder Mühle, Wiener Neustadt.")
    c.text(30, 180, "Termine: Samstag im Oktober sowie Montag Morgen (Marketing Team).")
    return c


def score(c, res):
    boxes = [(r["x"] - 2, r["y"] - 2, r["x"] + r["w"] + 2, r["y"] + r["h"] + 2, r) for r in res["regions"] if r["action"] in ("REDACT", "REVIEW")]

    def cov(wd):
        cx, cy = (wd[0] + wd[2]) / 2, (wd[1] + wd[3]) / 2
        for b in boxes:
            if b[0] <= cx <= b[2] and b[1] <= cy <= b[3]:
                return b[4]
        return None
    req, fps = {}, {}
    for wd in c.words:
        hit = cov(wd)
        if wd[5] == "name":
            req.setdefault(wd[6], []).append(hit is not None)
        elif wd[5] == "non" and hit is not None:
            fps[id(hit)] = hit
    hits = sum(1 for v in req.values() if all(v))
    missed = [" ".join(w[4] for w in c.words if w[6] == rk and w[5] == "name") for rk, v in req.items() if not all(v)]
    return hits, len(req), [f"{r['text']} [{r['type']}: {r['reason']}]" for r in fps.values()], missed


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    exe = bsp.verlange_frisch(EXE, ROOT)
    cases = {"H1": h1(), "H2": h2(), "H3": h3(), "H4": h4()}
    jobs = []
    for k, c in cases.items():
        p = OUT / f"heldout_{k}.png"
        c.img.save(p)
        jobs.append(f"img\t{p}\t{OUT / f'heldout_{k}.json'}")
    (OUT / "heldout_jobs.tsv").write_text("\n".join(jobs) + "\n", encoding="utf-8")
    bsp.starte(exe, OUT / "heldout_jobs.tsv", bei_fehler="bench_eval img", root=ROOT)
    for k, c in cases.items():
        res = json.loads((OUT / f"heldout_{k}.json").read_text(encoding="utf-8"))
        hits, tot, fps, missed = score(c, res)
        print(f"{k}: recall {hits}/{tot}  FP regions {len(fps)}")
        for m in missed:
            print("   MISS:", m)
        for f in fps:
            print("   FP  :", f)


if __name__ == "__main__":
    main()
