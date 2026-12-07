"""30-Pattern Live-Presentation Torture & End-to-End Pixel-Redaction Validation Suite.

Generates 30 genuinely diverse, realistic UI & document screenshots across:
  - 6 Windows font families (Segoe UI, Tahoma, Arial, Calibri, Consolas, Verdana)
  - Font sizes from 10px compact lists to 26px 4K HiDPI cards
  - Real UI artifacts: bright-blue selected TreeView rows, hover bars, [+] / [-] tree boxes,
    16px scrollbars, 4-sided Excel gridlines, dark mode IDEs, modal popups, window title bars,
    JPEG quality=70 compression artifacts, and 125% non-integer DPI bilinear blur
  - 4 pure-distractor trap screens (isolated first names, German capitalized nouns, cities/brands,
    and CamelCase software architecture)

Validates EVERY pattern on THREE independent levels:
  1. Detection Recall & 0 False Positives against ground-truth word coordinates
  2. Actual Pixel Redaction: renders black REDACT boxes onto the PNG and re-runs Windows.Media.Ocr
     on the redacted image to prove ZERO personal name words remain readable in the output PNG!
  3. Visual Contact Sheet (`presentation_30_proof_grid.png`) for direct human/visual inspection.
"""

from __future__ import annotations

import io
import json
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from build_native import find_toolchain, run_tool
from src.pipeline.text_compare import vergleichsnorm

OUT = ROOT / "build" / "bench_30"
EXE = OUT / "bench_eval.exe"

FONTS = {
    "segoe": (os.path.join(os.environ.get("WINDIR", ""), "Fonts", "segoeui.ttf"), os.path.join(os.environ.get("WINDIR", ""), "Fonts", "segoeuib.ttf")),
    "tahoma": (os.path.join(os.environ.get("WINDIR", ""), "Fonts", "tahoma.ttf"), os.path.join(os.environ.get("WINDIR", ""), "Fonts", "tahomabd.ttf")),
    "arial": (os.path.join(os.environ.get("WINDIR", ""), "Fonts", "arial.ttf"), os.path.join(os.environ.get("WINDIR", ""), "Fonts", "arialbd.ttf")),
    "calibri": (os.path.join(os.environ.get("WINDIR", ""), "Fonts", "calibri.ttf"), os.path.join(os.environ.get("WINDIR", ""), "Fonts", "calibrib.ttf")),
    "consolas": (os.path.join(os.environ.get("WINDIR", ""), "Fonts", "consola.ttf"), os.path.join(os.environ.get("WINDIR", ""), "Fonts", "consolab.ttf")),
    "verdana": (os.path.join(os.environ.get("WINDIR", ""), "Fonts", "verdana.ttf"), os.path.join(os.environ.get("WINDIR", ""), "Fonts", "verdanab.ttf")),
}


class TortureScene:
    def __init__(
        self,
        code: str,
        w: int,
        h: int,
        bg=(248, 250, 252),
        family: str = "segoe",
        fsize: int = 13,
        expect_review_rows: set[str] | None = None,
    ):
        self.code = code
        self.img = Image.new("RGB", (w, h), bg)
        self.d = ImageDraw.Draw(self.img)
        reg_p, bold_p = FONTS[family]
        self.f = ImageFont.truetype(reg_p, fsize)
        self.fb = ImageFont.truetype(bold_p, fsize)
        self.fm = ImageFont.truetype(FONTS["consolas"][0], max(10, fsize - 1))
        self.words: list[tuple[float, float, float, float, str, str, str]] = []
        self.expect_review_rows = expect_review_rows or set()

    def put(
        self,
        x: int,
        y: int,
        s: str,
        labels: list[str] | str = "non",
        row_id: str = "",
        bold: bool = False,
        mono: bool = False,
        fill=(22, 26, 34),
    ) -> float:
        f = self.fm if mono else (self.fb if bold else self.f)
        matches = list(re.finditer(r"\S+", s))
        if isinstance(labels, str):
            lbs = [labels] * len(matches)
        else:
            lbs = list(labels) + ["non"] * max(0, len(matches) - len(labels))
        self.d.text((float(x), y), s, font=f, fill=fill)
        for m, lb in zip(matches, lbs):
            p = m.group(0)
            wx = float(x) + f.getlength(s[: m.start()])
            bb = f.getbbox(p)
            self.words.append((wx + bb[0], y + bb[1], wx + bb[2], y + bb[3], p, lb, row_id))
        return float(x) + f.getlength(s)

    def degrade_jpeg(self, quality: int = 70) -> "TortureScene":
        buf = io.BytesIO()
        self.img.save(buf, format="JPEG", quality=quality, subsampling=2)
        buf.seek(0)
        self.img = Image.open(buf).convert("RGB")
        self.d = ImageDraw.Draw(self.img)
        return self

    def degrade_non_integer_dpi(self, factor: float = 0.82) -> "TortureScene":
        w, h = self.img.size
        sw, sh = max(16, int(round(w * factor))), max(16, int(round(h * factor)))
        tmp = self.img.resize((sw, sh), Image.Resampling.BILINEAR)
        self.img = tmp.resize((w, h), Image.Resampling.BILINEAR)
        self.d = ImageDraw.Draw(self.img)
        return self


def build_all_30_scenes() -> list[TortureScene]:
    scenes: list[TortureScene] = []

    # P01: ERP Split-Pane with BRIGHT BLUE SELECTED ROW, hover bar, scrollbar & 14-col Zeitbuchungen
    s = TortureScene("P01_ERP_BlueSelectedRow_SplitPane", 1920, 920, bg=(242, 245, 249), family="segoe", fsize=13)
    s.d.rectangle([0, 0, 1920, 32], fill=(175, 22, 36))
    s.put(16, 7, "DIGI-SOLUTION-ONE | Zeiterfassung & Buchungsjournal", "non", bold=True, fill=(255, 255, 255))
    s.d.rectangle([10, 46, 272, 890], fill=(255, 255, 255), outline=(195, 205, 218))
    # Scrollbar on right edge of TreeView (x=256..271)
    s.d.rectangle([256, 47, 271, 889], fill=(241, 245, 249), outline=(215, 222, 232))
    s.d.rectangle([258, 120, 269, 290], fill=(160, 174, 192))
    s.put(18, 54, "▾ Standort Süd", "non", bold=True)
    emps = [
        ("Lücke, Thomas", "e1", False, False),
        ("Maagk, Lara", "e2", False, True),      # Hover grey highlight!
        ("Molke, Matthias", "e3", True, False), # Bright blue active selection + white text!
        ("Nelke, Alexander", "e4", False, False),
        ("Ruck, Harald", "e5", False, False),
        ("Seesemann, Ina", "e6", False, False),
        ("Heck, Roland", "e7", False, False),
        ("Falter, Josef", "e8", False, False),
        ("Filzek, Peter", "e9", False, False),
        ("Mark-Peter Ja", "e10", False, False),
    ]
    ey = 84
    for txt, rid, sel, hov in emps:
        if sel:
            s.d.rectangle([12, ey - 2, 254, ey + 20], fill=(0, 120, 215))
        elif hov:
            s.d.rectangle([12, ey - 2, 254, ey + 20], fill=(226, 238, 252))
        s.d.ellipse([24, ey + 4, 32, ey + 12], fill=(255, 255, 255) if sel else (59, 130, 246))
        s.put(38, ey, txt, "name", row_id=rid, fill=(255, 255, 255) if sel else (20, 24, 32))
        ey += 26
    s.d.rectangle([288, 46, 1900, 890], fill=(255, 255, 255), outline=(195, 205, 218))
    s.d.rectangle([288, 46, 1900, 74], fill=(30, 41, 59))
    for hx, ht in [(298, "Datum"), (395, "Tag"), (445, "Kommen"), (525, "Gehen"), (605, "Pause"), (680, "Soll"),
                   (750, "Ist"), (820, "Saldo"), (900, "Kostenstelle"), (1030, "Abteilung"), (1160, "Zeitmodell"),
                   (1340, "Status"), (1470, "Projekt"), (1630, "Bemerkung")]:
        s.put(hx, 52, ht, "non", bold=True, fill=(248, 250, 252))
    ry = 84
    for i, wd in enumerate(["Mo", "Di", "Mi", "Do", "Fr", "Mo", "Di", "Mi"]):
        s.put(298, ry, f"{10+i:02d}.11.2026", "non")
        s.put(395, ry, wd, "non")
        s.put(445, ry, "07:02", "non")
        s.put(525, ry, "15:48", "non")
        s.put(605, ry, "00:45", "non")
        s.put(680, ry, "08:00", "non")
        s.put(750, ry, "08:01", "non")
        s.put(820, ry, "+00:01", "non")
        s.put(900, ry, "KST-420", "non")
        s.put(1030, ry, "Montage", "non")
        s.put(1160, ry, "Vollzeit 40h", "non")
        s.put(1340, ry, "Gebucht", "non")
        s.put(1470, ry, "PRJ-700", "non")
        s.put(1630, ry, "Reguläre Schicht", "non")
        ry += 28
    scenes.append(s)

    # P02: Legacy WinForms Tahoma 11px TreeView with boxed [+]/[-] squares & folder/person mix
    s = TortureScene("P02_WinForms_Tahoma11_BoxTree", 360, 480, bg=(240, 240, 240), family="tahoma", fsize=11)
    s.d.rectangle([8, 8, 352, 472], fill=(255, 255, 255), outline=(160, 160, 160))
    tree_nodes = [
        (18, "-", "Firmenstamm", ""),
        (32, "+", "Montage Nord", ""),
        (32, "-", "Fertigung West", ""),
        (50, "", "Ruck, Harald", "p2_1"),
        (50, "", "Falter, Josef", "p2_2"),
        (50, "", "Böttcher, Swetlana", "p2_3"),
        (50, "", "Krzyżanowski, Piotr", "p2_4"),
        (50, "", "Özdemir, Gökhan", "p2_5"),
        (50, "", "Maagk, Lara", "p2_6"),
        (32, "+", "Zentrallager Süd", ""),
    ]
    ty = 20
    for nx, sym, label, rid in tree_nodes:
        if sym:
            s.d.rectangle([nx, ty + 2, nx + 8, ty + 10], outline=(120, 120, 120))
            s.d.line([(nx + 2, ty + 6), (nx + 6, ty + 6)], fill=(40, 40, 40))
            if sym == "+":
                s.d.line([(nx + 4, ty + 4), (nx + 4, ty + 8)], fill=(40, 40, 40))
            s.put(nx + 14, ty, label, "non")
        else:
            s.d.line([(36, ty - 6), (36, ty + 8)], fill=(180, 180, 180))
            s.d.line([(36, ty + 7), (46, ty + 7)], fill=(180, 180, 180))
            s.put(nx, ty, label, "name" if rid else "non", row_id=rid)
        ty += 24
    scenes.append(s)

    # P03: JPEG quality=70 compressed remote-desktop Urlaubsplaner matrix
    s = TortureScene("P03_JPEG70_Urlaubsplaner", 1100, 440, bg=(255, 255, 255), family="arial", fsize=13)
    s.d.rectangle([16, 16, 1080, 44], fill=(23, 62, 110))
    for hx, ht in [(24, "Mitarbeiter"), (280, "Abteilung"), (450, "Mo"), (520, "Di"), (590, "Mi"), (660, "Do"), (730, "Fr"), (820, "Resturlaub")]:
        s.put(hx, 22, ht, "non", bold=True, fill=(255, 255, 255))
    u_rows = [
        ("Kästner, Tanja", "u1", "Buchhaltung"),
        ("Wagenknecht, Dirk", "u2", "Einkauf"),
        ("Lindqvist, Sören", "u3", "Technik"),
        ("Tst Testo", "", "verwaltung"),
    ]
    uy = 58
    for nm, rid, dept in u_rows:
        s.put(24, uy, nm, "name" if rid else "non", row_id=rid)
        s.put(280, uy, dept, "non")
        for cx, code in [(450, "U"), (520, "U"), (590, "A"), (660, "A"), (730, "G"), (820, "12 Tage")]:
            s.put(cx, uy, code, "non")
        uy += 32
    scenes.append(s.degrade_jpeg(70))

    # P04: 125% non-integer DPI bilinear blur HR web app with comboboxes
    s = TortureScene("P04_DPI125_Blur_HRWebApp", 1040, 420, bg=(249, 250, 251), family="segoe", fsize=14)
    s.put(24, 20, "Zeitkorrekturantrag — Webportal", "non", bold=True)
    s.d.rectangle([160, 62, 460, 92], fill=(255, 255, 255), outline=(180, 190, 205))
    s.put(24, 68, "Mitarbeiter:", "non", bold=True)
    s.put(170, 68, "Sabine Krämer", "name", row_id="w1")
    s.put(24, 118, "Vorgesetzter: Henner von Berg", ["non", "name", "name", "name"], row_id="w2")
    s.put(24, 162, "Vertreterin: Alena Šimková", ["non", "name", "name"], row_id="w3")
    s.put(24, 206, "Kostenstelle: Produktion Ost", "non")
    scenes.append(s.degrade_non_integer_dpi(0.84))

    # P05: Excel spreadsheet with full 4-sided 1px cell borders + column letters A..F
    s = TortureScene("P05_Excel_Gridlines_Payroll", 1180, 420, bg=(255, 255, 255), family="calibri", fsize=14)
    col_x = [50, 170, 360, 540, 740, 930, 1140]
    s.d.rectangle([0, 0, 1180, 28], fill=(230, 234, 238))
    for idx, let in enumerate(["A", "B", "C", "D", "E", "F"]):
        s.put((col_x[idx] + col_x[idx + 1]) // 2 - 4, 5, let, "non", bold=True)
    ex_rows = [
        ("PersNr", "Nachname", "Vorname", "Abteilung", "Auszahlung", "Status", ""),
        ("10041", "Schröder", "Matthias", "Fertigung", "3.410,00 EUR", "Freigegeben", "ex1"),
        ("10042", "Kowalska", "Agnieszka", "Qualität", "3.680,00 EUR", "Freigegeben", "ex2"),
        ("10043", "Al-Mansoor", "Tariq", "Entwicklung", "4.120,00 EUR", "Offen", "ex3"),
        ("10044", "unbekannt", "unbekannt", "Lager", "0,00 EUR", "Gesperrt", ""),
    ]
    for r_idx, row in enumerate(ex_rows):
        y0 = 28 + r_idx * 32
        s.d.rectangle([0, y0, 50, y0 + 32], fill=(238, 241, 245), outline=(200, 206, 214))
        s.put(16, y0 + 7, str(r_idx + 1), "non")
        for c_idx in range(6):
            s.d.rectangle([col_x[c_idx], y0, col_x[c_idx + 1], y0 + 32], outline=(205, 212, 220))
            val = row[c_idx]
            is_nm = bool(row[6]) and c_idx in (1, 2)
            s.put(col_x[c_idx] + 8, y0 + 7, val, "name" if is_nm else "non", row_id=row[6] if is_nm else "", bold=(r_idx == 0))
    scenes.append(s)

    # P06: Ultra-narrow tight crop (196x380) 2px from border with clipped surname/firstname
    s = TortureScene("P06_UltraTightCrop_196x380", 196, 380, bg=(255, 255, 255), family="segoe", fsize=13)
    tight_names = [
        ("Wüstenhagen, Malin", "tc1"),
        ("Hölzner, Tom", "tc2"),
        ("Nißen, Melina", "tc3"),
        ("Seesemann, Ina", "tc4"),
        ("Maagk, Lara", "tc5"),
        ("Molke, Matthias", "tc6"),
        ("Schreck, Liliane", "tc7"),
        ("Mark-Peter Ja", "tc8"),
    ]
    ty = 4
    for nm, rid in tight_names:
        s.put(3, ty, nm, "name", row_id=rid)
        ty += 28
    scenes.append(s)

    # P07: Dark-mode VS Code Git Blame / Terminal with Author + CamelCase identifiers
    s = TortureScene("P07_DarkIDE_GitBlame_Code", 1220, 440, bg=(24, 26, 31), family="consolas", fsize=13)
    s.put(20, 18, "git log -n 2 --stat src/engine/", "non", fill=(152, 195, 121))
    s.put(20, 54, "Author: Benedikt Schäfer <b.schaefer@firma.de>", ["non", "name", "name", "neutral"], row_id="git1", fill=(229, 192, 123))
    s.put(20, 84, "Reviewer: Katarzyna Nowak", ["non", "name", "name"], row_id="git2", fill=(229, 192, 123))
    for idx, cl in enumerate([
        "  DataFrameBuilder:: ValidateSchema (RecordBatchReader &stream)",
        "  HttpClientFactory::CreateRetryChannel (ServiceEndpointConfig cfg)",
        "  NullPointerException in TokenBucketLimiter::AcquireLease",
    ]):
        s.put(20, 130 + idx * 28, cl, "non", fill=(171, 178, 191))
    scenes.append(s)

    # P08: German formal invoice (company SAFE, recipient address block + Ansprechpartner REDACT)
    s = TortureScene("P08_German_Invoice_AddressBlock", 1020, 560, bg=(255, 255, 255), family="arial", fsize=13)
    s.put(40, 28, "Nordlicht Metallbau GmbH & Co. KG", "non", bold=True)
    s.put(40, 52, "Industriestraße 90 • 22761 Hamburg", "neutral")
    s.put(40, 118, "Herrn", "neutral")
    s.put(40, 142, "Thorsten Wagenknecht", "name", row_id="inv1")
    s.put(40, 166, "Lindenallee 18", "neutral")
    s.put(40, 190, "20148 Hamburg", "neutral")
    s.put(580, 118, "Rechnung Nr. RE-2026-8841", "non", bold=True)
    s.put(580, 146, "Datum: 17.11.2026", "non")
    s.put(580, 174, "Ansprechpartner: Miriam Kästner", ["non", "name", "name"], row_id="inv2")
    s.put(40, 260, "Pos   Artikelbeschreibung                    Menge     Einzelpreis     Gesamt", "non", bold=True)
    s.put(40, 292, "01    Edelstahlflansch DN80 DIN 2633         12 Stk     48,50 EUR      582,00 EUR", "non")
    scenes.append(s)

    # P09: Outlook Email Reply Chain with Honorific Coreference ('Herrn Halbritter')
    s = TortureScene("P09_Email_ReplyChain_Coref", 1180, 500, bg=(255, 255, 255), family="segoe", fsize=14)
    s.d.rectangle([16, 16, 1160, 116], fill=(241, 245, 249), outline=(210, 218, 228))
    s.put(28, 26, "Von: Dr. Gregor Halbritter", ["non", "neutral", "name", "name"], row_id="em_a")
    s.put(28, 54, "An: Katrin Möllers", ["non", "name", "name"], row_id="em_b")
    s.put(28, 82, "Betreff: Abnahme Prüfprotokoll Werk Süd", "non", bold=True)
    s.put(28, 142, "Hallo zusammen,", "non")
    s.put(28, 176, "wie gestern mit Herrn Halbritter abgestimmt, ist die Freigabe erteilt.",
          ["non", "non", "non", "neutral", "name", "non", "non", "non", "non", "non"], row_id="em_c")
    s.put(28, 212, "Die Lieferung geht direkt an das Zentrallager West in Mannheim.", "non")
    scenes.append(s)

    # P10: Dark-mode MS Teams Call Participant Roster with 2-letter avatar badges
    s = TortureScene("P10_Teams_DarkRoster_Avatars", 420, 460, bg=(31, 31, 35), family="segoe", fsize=14)
    s.put(20, 20, "Teilnehmer im Anruf (4)", "non", bold=True, fill=(242, 244, 248))
    parts = [
        ("JS", "Jana Stöcker", "tm1"),
        ("MK", "Mehmet Karaca", "tm2"),
        ("AL", "Anders Lindström", "tm3"),
        ("HV", "Henrik Vestergaard", "tm4"),
    ]
    py = 68
    for ini, full_nm, rid in parts:
        s.d.ellipse([20, py - 4, 48, py + 24], fill=(79, 70, 229))
        s.put(26, py + 1, ini, "neutral", bold=True, fill=(255, 255, 255))
        s.put(62, py, full_nm, "name", row_id=rid, fill=(235, 238, 245))
        py += 46
    scenes.append(s)

    # P11: SAP Classic Beleganzeige with Erfasser / Prüfer / Kreditor (Company SAFE!)
    s = TortureScene("P11_SAP_Classic_Beleg", 1080, 420, bg=(242, 244, 247), family="arial", fsize=13)
    s.d.rectangle([0, 0, 1080, 34], fill=(28, 63, 110))
    s.put(18, 8, "SAP Beleganzeige — Buchungskreis 1000", "non", bold=True, fill=(255, 255, 255))
    s.put(28, 58, "Belegnummer: 450091822          Buchungsdatum: 17.11.2026", "non")
    s.put(28, 94, "Kreditor: Hansa Schraubenwerk GmbH", "non")
    s.put(28, 130, "Bearbeiter: Ulrike Dombrowski", ["non", "name", "name"], row_id="sap_a")
    s.put(28, 166, "Prüfer: Kai-Uwe Meißner", ["non", "name", "name"], row_id="sap_b")
    s.put(28, 202, "Kostenstelle: Instandhaltung Nord", "non")
    scenes.append(s)

    # P12: Clinical Lab Report (Patientin + Arzt REDACT, medical lab values SAFE!)
    s = TortureScene("P12_Medical_Lab_Report", 1060, 480, bg=(255, 255, 255), family="segoe", fsize=13)
    s.put(24, 20, "Laborbefund Klinische Chemie", "non", bold=True)
    s.put(24, 56, "Patientin: Helga Brückner", ["non", "name", "name"], row_id="med1")
    s.put(440, 56, "Geburtsdatum: 14.03.1968", "neutral")
    s.put(24, 88, "Einsender: Prof. Dr. med. Clemens Achenbach", ["non", "neutral", "neutral", "neutral", "name", "name"], row_id="med2")
    s.d.line([(24, 122), (1020, 122)], fill=(180, 188, 198))
    for idx, ln in enumerate([
        "Parameter            Messwert      Einheit      Referenzbereich     Bewertung",
        "Hämoglobin           13,8          g/dl         12,0 - 16,0         Normalbefund",
        "Leukozyten           6,4           Tsd/ul       4,0 - 10,0          Unauffällig",
        "Kreatinin Serum      0,89          mg/dl        0,50 - 1,10         Normalbefund",
    ]):
        s.put(24, 136 + idx * 30, ln, "non", bold=(idx == 0))
    scenes.append(s)

    # P13: Jira Kanban Swimlanes with technical card titles + Assignees
    s = TortureScene("P13_Jira_Kanban_Board", 1240, 460, bg=(244, 245, 247), family="segoe", fsize=13)
    s.put(24, 18, "Sprint 48 — Backend Plattform", "non", bold=True)
    lanes = [
        (24, "OFFEN", "CORE-412", "Speicherleck im CacheManager", "Bearbeiter: Patryk Nowak", "jk1"),
        (424, "IN ARBEIT", "NET-809", "TLS Handshake Timeout", "Bearbeiter: Chiara Conti", "jk2"),
        (824, "ERLEDIGT", "DB-215", "Indexierung Buchungsjournal", "Bearbeiter: Sören Lindqvist", "jk3"),
    ]
    for lx, col_t, key, title, asg, rid in lanes:
        s.put(lx, 54, col_t, "non", bold=True, fill=(94, 108, 132))
        s.d.rectangle([lx, 82, lx + 370, 230], fill=(255, 255, 255), outline=(215, 220, 228))
        s.put(lx + 16, 98, key, "non", bold=True, fill=(0, 82, 204))
        s.put(lx + 16, 128, title, "non")
        s.put(lx + 16, 172, asg, ["non", "name", "name"], row_id=rid)
    scenes.append(s)

    # P14: ServiceNow IT Helpdesk Form (Antragsteller / Benutzer / Gerät / Standort)
    s = TortureScene("P14_Helpdesk_Ticket_Form", 1040, 420, bg=(255, 255, 255), family="segoe", fsize=14)
    s.put(24, 20, "IT-Störungsmeldung INC0089124", "non", bold=True)
    s.put(24, 68, "Antragsteller: Sönke Feddersen", ["non", "name", "name"], row_id="hd1")
    s.put(520, 68, "Benutzer: Daria Kovalenko", ["non", "name", "name"], row_id="hd2")
    s.put(24, 114, "Abteilung: Finanzbuchhaltung", "non")
    s.put(520, 114, "Standort: Campus Nord", "non")
    s.put(24, 160, "System: Windows Terminalserver West", "non")
    scenes.append(s)

    # P15: Zebra-striped wide CRM table mixing ALLCAPS, Turkish, Dutch particle & GmbH company
    s = TortureScene("P15_Zebra_CRM_MixedTable", 1360, 420, bg=(255, 255, 255), family="segoe", fsize=13)
    s.d.rectangle([20, 24, 1330, 54], fill=(15, 23, 42))
    for hx, ht in [(32, "Kd-Nr"), (140, "Kundenname"), (460, "Ort"), (680, "Umsatz"), (880, "Status")]:
        s.put(hx, 31, ht, "non", bold=True, fill=(255, 255, 255))
    crm_rows = [
        ("KD-801", "BERGER, Hans-Jürgen", ["name", "name"], "crm1", "44135 Dortmund", "18.400 EUR", "Aktiv"),
        ("KD-802", "Yılmaz, Ayşe", ["name", "name"], "crm2", "50667 Köln", "9.250 EUR", "Aktiv"),
        ("KD-803", "van den Berg, Pieter", ["neutral", "neutral", "name", "name"], "crm3", "48143 Münster", "24.900 EUR", "Geprüft"),
        ("KD-804", "Rheinmetall Logistik GmbH", ["non", "non", "non"], "", "40213 Düsseldorf", "142.000 EUR", "Aktiv"),
    ]
    cy = 62
    for idx, (knr, knm, klb, rid, ort, ums, st) in enumerate(crm_rows):
        if idx % 2 == 1:
            s.d.rectangle([20, cy - 4, 1330, cy + 24], fill=(241, 245, 249))
        s.put(32, cy, knr, "non")
        s.put(140, cy, knm, klb, row_id=rid)
        s.put(460, cy, ort, "neutral")
        s.put(680, cy, ums, "non")
        s.put(880, cy, st, "non")
        cy += 32
    scenes.append(s)

    # P16: Vertically stacked form fields (Vorname above Nachname)
    s = TortureScene("P16_Stacked_Vertical_Form", 680, 360, bg=(255, 255, 255), family="segoe", fsize=14)
    s.put(28, 22, "Mitarbeiter-Stammblatt", "non", bold=True)
    s.put(28, 70, "Vorname: Konstantin", ["non", "name"], row_id="vf1")
    s.put(28, 108, "Nachname: Vogelgesang", ["non", "name"], row_id="vf1")
    s.put(28, 154, "Eintrittsdatum: 01.04.2024", "non")
    s.put(28, 192, "Abteilung: Qualitätssicherung", "non")
    scenes.append(s)

    # P17: Privacy Rule Check — Isolated first names ONLY (MUST stay SAFE, 0 REDACT FPs!)
    s = TortureScene("P17_Isolated_FirstNames_SafeRule", 960, 300, bg=(255, 255, 255), family="segoe", fsize=14)
    s.put(24, 24, "Team-Retrospektive Sprint 12", "non", bold=True)
    s.put(24, 72, "Hi Sarah, danke an Markus und Julia für die schnelle Hilfe beim Release!", "non")
    s.put(24, 114, "Vorname: Lukas", "non")
    s.put(24, 156, "Status: Abgeschlossen", "non")
    scenes.append(s)

    # P18: Honorific + single surname WITHOUT coreference -> MUST be flagged as REVIEW (not missed!)
    s = TortureScene("P18_Honorific_SingleSurname_Review", 920, 280, bg=(255, 255, 255), family="segoe", fsize=14, expect_review_rows={"rev1"})
    s.put(24, 24, "Kundenanfrage Rückrufbitte", "non", bold=True)
    s.put(24, 74, "Sehr geehrte Frau Obermeier, wir senden Ihnen die Unterlagen morgen zu.",
          ["non", "non", "neutral", "name", "non", "non", "non", "non", "non", "non", "non"], row_id="rev1")
    s.put(24, 118, "Abteilung Kundenservice • Standort Süd", "non")
    scenes.append(s)

    # P19: International European Diacritics Roster (Polish, Croatian, French, Swedish, Spanish, Hungarian)
    s = TortureScene("P19_EU_Diacritics_Roster", 980, 440, bg=(255, 255, 255), family="segoe", fsize=14)
    s.d.rectangle([20, 20, 950, 50], fill=(30, 41, 59))
    s.put(32, 26, "Teilnehmer", "non", bold=True, fill=(255, 255, 255))
    s.put(420, 26, "Standort", "non", bold=True, fill=(255, 255, 255))
    s.put(680, 26, "Funktion", "non", bold=True, fill=(255, 255, 255))
    eu = [
        ("Łukasz Wójcik", "eu1", "Warschau", "Entwicklung"),
        ("Željko Horvat", "eu2", "Zagreb", "Logistik"),
        ("François-Xavier Lefèvre", "eu3", "Lyon", "Vertrieb"),
        ("Björn Åkesson", "eu4", "Malmö", "Technik"),
        ("Ángel Muñoz", "eu5", "Madrid", "Einkauf"),
        ("Csaba Szabó", "eu6", "Budapest", "Controlling"),
    ]
    ey = 64
    for nm, rid, city, fn in eu:
        s.put(32, ey, nm, "name", row_id=rid)
        s.put(420, ey, city, "non")
        s.put(680, ey, fn, "non")
        ey += 34
    scenes.append(s)

    # P20: 3-Level Mixed Org Tree (Locations -> Departments -> 8 Employees)
    s = TortureScene("P20_Mixed_3Level_OrgTree", 440, 560, bg=(255, 255, 255), family="segoe", fsize=13)
    s.put(16, 14, "▾ Standort München", "non", bold=True)
    s.put(32, 42, "▸ Abteilung Einkauf", "non")
    s.put(32, 70, "▾ Abteilung Qualität & Montage", "non", bold=True)
    org_p = [
        ("Gärtner, Silke", "op1"),
        ("Wagenknecht, Dirk", "op2"),
        ("Maagk, Lara", "op3"),
        ("Ruck, Harald", "op4"),
        ("Heck, Roland", "op5"),
        ("Seesemann, Ina", "op6"),
        ("Filzek, Peter", "op7"),
        ("Pfeiffer, Nadine", "op8"),
    ]
    oy = 100
    for nm, rid in org_p:
        s.put(54, oy, nm, "name", row_id=rid)
        oy += 26
    s.put(32, oy + 10, "▸ Abteilung Versand", "non")
    scenes.append(s)

    # P21: Employee Name in Window Title Bar + Bottom Status Bar
    s = TortureScene("P21_WindowTitle_And_StatusBar", 1060, 420, bg=(246, 248, 250), family="segoe", fsize=13)
    s.d.rectangle([0, 0, 1060, 32], fill=(15, 23, 42))
    s.put(14, 7, "Personalakte — Sabine Krämer — Modul Stammdaten", ["non", "non", "name", "name", "non", "non", "non"], row_id="wt1", fill=(248, 250, 252))
    s.put(28, 70, "Zeitmodell: Gleitzeit Vollzeit 40 Stunden", "non")
    s.put(28, 104, "Kostenstelle: 4410 Fertigung", "non")
    s.d.rectangle([0, 386, 1060, 420], fill=(226, 232, 240))
    s.put(14, 394, "Sachbearbeiter: Volker Huhn   |   Datenbank: PROD-DE-01   |   Status: Bereit",
          ["non", "name", "name", "non", "non", "non", "non", "non", "non"], row_id="wt2")
    scenes.append(s)

    # P22: ALL-CAPS Logistics / Shipping Manifest (Fahrer & Empfänger REDACT, Spedition GmbH SAFE)
    s = TortureScene("P22_AllCaps_Shipping_Manifest", 1040, 380, bg=(255, 255, 255), family="arial", fsize=13)
    s.put(24, 22, "VERSANDPROTOKOLL LIEFERSCHEIN LS-90412", "non", bold=True)
    s.put(24, 68, "SPEDITION: TRANS-EUROPA LOGISTIK GMBH", "non")
    s.put(24, 106, "EMPFÄNGER: SCHNEIDER, CLAUDIA", ["non", "name", "name"], row_id="sh1")
    s.put(24, 144, "KONTAKT: MAREK KOWALSKI", ["non", "name", "name"], row_id="sh2")
    s.put(24, 182, "ZIELORT: ZENTRALLAGER SÜD ULM", "non")
    scenes.append(s)

    # P23: Modal Confirmation Dialog Popup over UI
    s = TortureScene("P23_Modal_Dialog_Popup", 960, 440, bg=(190, 198, 210), family="segoe", fsize=14)
    s.d.rectangle([210, 100, 750, 320], fill=(255, 255, 255), outline=(100, 116, 139), width=2)
    s.d.rectangle([210, 100, 750, 142], fill=(30, 41, 59))
    s.put(230, 111, "Zeitbuchung bestätigen", "non", bold=True, fill=(255, 255, 255))
    s.put(230, 168, "Soll die Buchung für Mitarbeiterin Tanja Lindemann", ["non", "non", "non", "non", "non", "name", "name"], row_id="md1")
    s.put(230, 198, "wirklich in den Monatsabschluss übernommen werden?", "non")
    s.d.rectangle([490, 262, 600, 298], fill=(226, 232, 240))
    s.put(512, 270, "Abbrechen", "non")
    s.d.rectangle([616, 262, 726, 298], fill=(37, 99, 235))
    s.put(636, 270, "Speichern", "non", fill=(255, 255, 255))
    scenes.append(s)

    # P24: TRAP 1 — Pure German Capitalized Business Nouns (ZERO personal names -> MUST have 0 FPs!)
    s = TortureScene("P24_Trap_GermanCapitalNouns", 1120, 380, bg=(255, 255, 255), family="segoe", fsize=14)
    s.put(24, 24, "Monatsbericht Produktion & Qualitätsmanagement", "non", bold=True)
    for idx, ln in enumerate([
        "Die Überprüfung der Jahresabrechnung für Einkauf Nord und Vertrieb Süd ist abgeschlossen.",
        "Alle Schichtmodelle für Frühschicht, Spätschicht und Feste Pause wurden aktualisiert.",
        "Rückfragen zur Kostenstellenrechnung bitte direkt an die Abteilung Rechnungswesen.",
        "Nächste Wartung für Produktionslinie West und Lagerhalle Ost am Freitag.",
    ]):
        s.put(24, 72 + idx * 40, ln, "non")
    scenes.append(s)

    # P25: TRAP 2 — Pure Cities, Streets, Hotels & Industrial Brands (ZERO personal names -> MUST have 0 FPs!)
    s = TortureScene("P25_Trap_Cities_Hotels_Brands", 1160, 380, bg=(248, 250, 252), family="segoe", fsize=14)
    s.put(24, 24, "Standortverzeichnis & Lieferantenübersicht", "non", bold=True)
    for idx, ln in enumerate([
        "Standorte: Bad Homburg, Bad Nauheim, Sankt Augustin, Neustadt am Rübenberge, Hafen Kiel",
        "Tagungsorte: Hotel Vier Jahreszeiten, Klinikum Mitte, Bahnhof Altona, Schloss Bellevue",
        "Lieferanten: Bosch Rexroth, Lufthansa Technik, Rotkäppchen Sekt, Haribo Goldbären",
    ]):
        s.put(24, 76 + idx * 44, ln, "non")
    scenes.append(s)

    # P26: TRAP 3 — Pure Software Architecture & Cloud Infrastructure (ZERO personal names -> 0 FPs!)
    s = TortureScene("P26_Trap_SoftwareArchitecture", 1120, 360, bg=(255, 255, 255), family="consolas", fsize=13)
    s.put(24, 24, "System Health — Production Cluster West", "non", bold=True)
    for idx, ln in enumerate([
        "Service: AuthTokenValidator   Gateway: PaymentGatewayAdapter   Status: Healthy",
        "Worker: InvoiceBatchProcessor   Queue: RabbitMessageBroker    Node: Server Nord",
        "Cache: RedisSessionManager      Store: PostgresReadReplica    Latency: 12 ms",
    ]):
        s.put(24, 74 + idx * 40, ln, "non")
    scenes.append(s)

    # P27: Dense 16-Column Dienstplan Shift Matrix
    s = TortureScene("P27_Dense_16Col_ShiftMatrix", 1560, 420, bg=(255, 255, 255), family="segoe", fsize=13)
    s.d.rectangle([16, 20, 1540, 48], fill=(15, 23, 42))
    hdrs = [(24, "PersNr"), (110, "Name")] + [(340 + d * 70, f"T{d+1:02d}") for d in range(12)] + [(1200, "Soll"), (1290, "Ist")]
    for hx, ht in hdrs:
        s.put(hx, 26, ht, "non", bold=True, fill=(255, 255, 255))
    sh_emps = [
        ("0401", "Achenbach, Jens", "sm1"),
        ("0402", "Bäcker, Miriam", "sm2"),
        ("0403", "Döring, Kai", "sm3"),
        ("0404", "Kästner, Ute", "sm4"),
        ("0405", "Öztürk, Emre", "sm5"),
        ("0406", "Ziegler, Roman", "sm6"),
    ]
    sy = 60
    for pnr, nm, rid in sh_emps:
        s.put(24, sy, pnr, "non")
        s.put(110, sy, nm, "name", row_id=rid)
        for d in range(12):
            s.put(340 + d * 70, sy, ["F", "F", "S", "S", "N", "U"][d % 6], "non")
        s.put(1200, sy, "160:00", "non")
        s.put(1290, sy, "162:30", "non")
        sy += 30
    scenes.append(s)

    # P28: Banking Payment Approval Grid (Persons REDACT, GmbH & Finanzamt SAFE!)
    s = TortureScene("P28_Banking_Payment_Grid", 1380, 400, bg=(255, 255, 255), family="segoe", fsize=13)
    s.d.rectangle([20, 22, 1350, 52], fill=(22, 50, 92))
    for hx, ht in [(32, "Empfänger"), (360, "IBAN"), (680, "Verwendungszweck"), (980, "Betrag"), (1160, "Status")]:
        s.put(hx, 29, ht, "non", bold=True, fill=(255, 255, 255))
    b_rows = [
        ("Hartmann, Cordula", "bk1", "DE89370400440532013000", "Reisekostenabrechnung", "412,80 EUR", "Offen"),
        ("Dr. Philipp Steinmetz", "bk2", "DE12500105170648489890", "Honorar Gutachten", "1.850,00 EUR", "Geprüft"),
        ("Stadtwerke Bonn GmbH", "", "DE44500105175407324931", "Abschlag Strom Werk 2", "3.200,00 EUR", "Gebucht"),
    ]
    by = 64
    for emp, rid, iban, vz, amt, st in b_rows:
        lbs = (["neutral", "name", "name"] if emp.startswith("Dr.") else "name") if rid else "non"
        s.put(32, by, emp, lbs, row_id=rid)
        s.put(360, by, iban, "neutral")
        s.put(680, by, vz, "non")
        s.put(980, by, amt, "non")
        s.put(1160, by, st, "non")
        by += 34
    scenes.append(s)

    # P29: Tiny 10px Verdana Compact Employee List (tests automatic small-glyph OCR upscaling!)
    s = TortureScene("P29_Tiny10px_Verdana_List", 340, 320, bg=(255, 255, 255), family="verdana", fsize=10)
    s.put(14, 12, "Anwesenheitsliste Kompaktansicht", "non", bold=True)
    tiny_p = [
        ("Brandt, Henning", "tn1"),
        ("Cordes, Wiebke", "tn2"),
        ("Dreyer, Jochen", "tn3"),
        ("Eckhoff, Frauke", "tn4"),
        ("Finke, Torben", "tn5"),
        ("Groth, Annika", "tn6"),
    ]
    ty = 40
    for nm, rid in tiny_p:
        s.put(18, ty, nm, "name", row_id=rid)
        ty += 22
    scenes.append(s)

    # P30: HiDPI 26px 4K Executive Contact Card with Nobiliary Particle & Academic Title Chain
    s = TortureScene("P30_HiDPI_26px_4K_Card", 1480, 480, bg=(255, 255, 255), family="segoe", fsize=26)
    s.put(36, 28, "Projektsteckbrief Digitale Transformation", "non", bold=True)
    s.put(36, 108, "Verantwortlich: Prof. Dr. rer. nat. Viktoria Lindner",
          ["non", "neutral", "neutral", "neutral", "neutral", "name", "name"], row_id="hi1")
    s.put(36, 178, "Kontakt: Sebastian von der Heyde",
          ["non", "name", "neutral", "neutral", "name"], row_id="hi2")
    s.put(36, 248, "Standort: Frankfurt am Main", "non")
    scenes.append(s)

    return scenes


def ensure_bench_exe() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    shutil.copy2(ROOT / "build" / "onnxruntime.dll", OUT / "onnxruntime.dll")
    tc = find_toolchain()
    env = os.environ.copy()
    env["PATH"] = f"{tc['vc_bin']};{tc['sdk_bin']};{env.get('PATH', '')}"
    env["INCLUDE"] = ";".join([str(tc["vc_inc"]), str(tc["sdk_inc"] / "ucrt"), str(tc["sdk_inc"] / "um"), str(tc["sdk_inc"] / "shared")])
    env["LIB"] = ";".join([str(tc["vc_lib"]), str(tc["sdk_lib"] / "ucrt" / "x64"), str(tc["sdk_lib"] / "um" / "x64")])
    run_tool(
        [
            str(tc["vc_bin"] / "cl.exe"), "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/MT", "/utf-8",
            f"/I{ROOT / 'src' / 'native'}", f"/Fo{OUT / 'bench_eval.obj'}", str(ROOT / "benchmarks" / "bench_eval.cpp"),
        ],
        env,
        ROOT,
    )
    run_tool(
        [
            str(tc["vc_bin"] / "link.exe"), "/nologo", "/SUBSYSTEM:CONSOLE", f"/OUT:{EXE}",
            str(OUT / "bench_eval.obj"), str(ROOT / "build" / "redaction_ops.obj"),
            str(ROOT / "build" / "privateshot_inference.lib"), str(ROOT / "build" / "resources.res"),
            "kernel32.lib", "user32.lib", "gdi32.lib", "ole32.lib", "gdiplus.lib", "windowsapp.lib",
        ],
        env,
        ROOT,
    )


def eval_and_redact(sc: TortureScene, res: dict) -> tuple[int, int, list[str], list[str], Image.Image]:
    boxes = [
        (r["x"] - 2, r["y"] - 2, r["x"] + r["w"] + 2, r["y"] + r["h"] + 2, r)
        for r in res["regions"]
        if r["action"] in ("REDACT", "REVIEW")
    ]

    def cov(wd):
        cx, cy = (wd[0] + wd[2]) * 0.5, (wd[1] + wd[3]) * 0.5
        for b in boxes:
            if b[0] <= cx <= b[2] and b[1] <= cy <= b[3]:
                return b[4]
        return None

    req: dict[str, list[bool]] = {}
    fps: dict[int, dict] = {}
    for wd in sc.words:
        hit = cov(wd)
        if wd[5] == "name" and wd[6]:
            allowed = ("REDACT", "REVIEW") if wd[6] in sc.expect_review_rows else ("REDACT",)
            req.setdefault(wd[6], []).append(hit is not None and hit["action"] in allowed)
        elif wd[5] == "non" and hit is not None:
            fps[id(hit)] = hit

    hits = sum(1 for v in req.values() if all(v))
    missed = [
        " ".join(w[4] for w in sc.words if w[6] == rk and w[5] == "name")
        for rk, v in req.items()
        if not all(v)
    ]
    fp_list = [f"{r['text']} ({r['type']}/{r['action']}: {r['reason']})" for r in fps.values()]

    # Produce REAL redacted PNG image (solid black for REDACT; amber frame for REVIEW)
    red_img = sc.img.copy()
    rd = ImageDraw.Draw(red_img)
    for r in res["regions"]:
        if r["action"] == "REDACT":
            rd.rectangle([r["x"], r["y"], r["x"] + r["w"], r["y"] + r["h"]], fill=(8, 10, 14))
        elif r["action"] == "REVIEW":
            rd.rectangle([r["x"], r["y"], r["x"] + r["w"], r["y"] + r["h"]], outline=(245, 158, 11), width=2)

    return hits, len(req), fp_list, missed, red_img


def check_post_redaction_ocr_leaks(sc: TortureScene, post_res: dict) -> list[str]:
    """Verifies on the REDACTED output PNG that ZERO REDACT-required name words can still be read by OCR.

    Both sides go through the one shared comparison form
    (`src/pipeline/text_compare.py`). This suite used to carry its own un-folded
    copy, so a name the front-end transliterates ("Yılmaz, Ayşe" in P15) never
    matched the ground truth and could not have been reported as a leak.
    """
    name_words_norm = {
        vergleichsnorm(w[4])
        for w in sc.words
        if w[5] == "name" and w[6] not in sc.expect_review_rows and len(vergleichsnorm(w[4])) >= 3
    }
    leaks: list[str] = []
    for t in post_res.get("tokens", []):
        txt = t[6] if isinstance(t, list) else t.get("text", "")
        norm = vergleichsnorm(txt)
        if norm and norm in name_words_norm:
            leaks.append(str(txt))
    return leaks


def build_contact_sheet(redacted_pairs: list[tuple[str, Image.Image]], out_path: Path) -> None:
    cols = 5
    rows = (len(redacted_pairs) + cols - 1) // cols
    tw, th = 360, 210
    sheet = Image.new("RGB", (cols * tw, rows * (th + 26)), (15, 23, 42))
    sd = ImageDraw.Draw(sheet)
    lbl_f = ImageFont.truetype(FONTS["segoe"][1], 12)
    for idx, (code, rimg) in enumerate(redacted_pairs):
        gx = (idx % cols) * tw
        gy = (idx // cols) * (th + 26)
        sd.text((gx + 8, gy + 5), code[:34], font=lbl_f, fill=(226, 232, 240))
        thumb = rimg.copy()
        thumb.thumbnail((tw - 12, th - 8), Image.Resampling.LANCZOS)
        sheet.paste(thumb, (gx + 6, gy + 24))
    sheet.save(out_path)


def main() -> int:
    sys.stdout.reconfigure(encoding="utf-8")
    ensure_bench_exe()
    scenes = build_all_30_scenes()
    assert len(scenes) == 30, f"Expected 30 scenes, got {len(scenes)}"

    # Pass 1: Run C++ OCR + Inference on all 30 raw PNGs
    jobs1 = []
    for sc in scenes:
        raw_p = OUT / f"{sc.code}_raw.png"
        js1_p = OUT / f"{sc.code}_pass1.json"
        sc.img.save(raw_p)
        jobs1.append(f"img\t{raw_p}\t{js1_p}")
    tsv1 = OUT / "jobs_pass1.tsv"
    tsv1.write_text("\n".join(jobs1) + "\n", encoding="utf-8")
    subprocess.run([str(EXE), str(tsv1)], cwd=str(OUT), check=True)

    # Evaluate Pass 1 & write actual blacked-out redacted PNGs for Pass 2 leak verification
    jobs2 = []
    eval_cache = {}
    redacted_gallery: list[tuple[str, Image.Image]] = []
    for sc in scenes:
        res1 = json.loads((OUT / f"{sc.code}_pass1.json").read_text(encoding="utf-8"))
        hits, req, fps, missed, red_img = eval_and_redact(sc, res1)
        red_p = OUT / f"{sc.code}_redacted.png"
        js2_p = OUT / f"{sc.code}_pass2_leakcheck.json"
        red_img.save(red_p)
        redacted_gallery.append((sc.code, red_img))
        eval_cache[sc.code] = (hits, req, fps, missed)
        jobs2.append(f"img\t{red_p}\t{js2_p}")

    # Pass 2: Re-run Windows.Media.Ocr on the 30 REDACTED PNGs to prove 0 readable name leaks!
    tsv2 = OUT / "jobs_pass2.tsv"
    tsv2.write_text("\n".join(jobs2) + "\n", encoding="utf-8")
    subprocess.run([str(EXE), str(tsv2)], cwd=str(OUT), check=True)

    grid_path = OUT / "presentation_30_proof_grid.png"
    build_contact_sheet(redacted_gallery, grid_path)

    tot_hits, tot_req, tot_fps, tot_leaks = 0, 0, 0, 0
    print(f"\n{'# Pattern (30 Real-World Scenarios)':<40} {'Recall':>13} {'FPs':>5} {'OCR-Leaks':>10}")
    print("-" * 74)
    for sc in scenes:
        hits, req, fps, missed = eval_cache[sc.code]
        res2 = json.loads((OUT / f"{sc.code}_pass2_leakcheck.json").read_text(encoding="utf-8"))
        leaks = check_post_redaction_ocr_leaks(sc, res2)
        tot_hits += hits
        tot_req += req
        tot_fps += len(fps)
        tot_leaks += len(leaks)
        pct = 100.0 if req == 0 else (100.0 * hits / req)
        print(f"{sc.code:<40} {hits:>3}/{req:<3} ({pct:>5.1f}%) {len(fps):>4} {len(leaks):>9}")
        for m in missed:
            print(f"   [MISS] {m}")
        for f in fps:
            print(f"   [FP]   {f}")
        if leaks:
            print(f"   [LEAK IN REDACTED PNG!] {leaks}")

    overall = 100.0 * tot_hits / max(1, tot_req)
    print("-" * 74)
    print(f"{'TOTAL ACROSS ALL 30 PATTERNS':<40} {tot_hits:>3}/{tot_req:<3} ({overall:>5.1f}%) {tot_fps:>4} {tot_leaks:>9}")
    print(f"Visual proof grid saved to: {grid_path}")
    return 0 if (overall >= 98.0 and tot_fps == 0 and tot_leaks == 0) else 1


if __name__ == "__main__":
    raise SystemExit(main())
