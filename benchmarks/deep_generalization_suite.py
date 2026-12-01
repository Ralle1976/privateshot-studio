"""Deep Multi-Domain & Crop-Invariance Generalization Suite for PrivateShot.

Tests 12 diverse real-world colleague screenshot layouts (light & dark mode, split-panes,
tight sub-crops, 14-16 column booking/accounting tables, TreeViews with noun-surnames &
icon artifacts, Teams/Slack dark chat, Outlook split-pane, CRM Kanban cards, hospital
rosters, Jira tickets with CamelCase stacktraces, and pure distractor dashboards) against:
  1. Primary Native C++ Engine (`bench_eval.exe` -> `Windows.Media.Ocr` + Layout Graph + DistilBERT)
  2. Secondary `LiquidAI/d1-2B-ONNX` Deep-Scan (`lfm_d1_deepscan.py` via RAM pipe, verifying speed & recall)
"""

from __future__ import annotations

import json
import os
import shutil
import struct
import subprocess
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from build_native import find_toolchain, run_tool

OUT = ROOT / "build" / "bench_deep"
EXE = OUT / "bench_eval.exe"
FONT = os.path.join(os.environ.get("WINDIR", ""), "Fonts", "segoeui.ttf")
FONT_B = os.path.join(os.environ.get("WINDIR", ""), "Fonts", "segoeuib.ttf")
FONT_M = os.path.join(os.environ.get("WINDIR", ""), "Fonts", "consola.ttf")


class Scene:
    def __init__(self, name: str, w: int, h: int, bg=(248, 250, 252), fsize: int = 13):
        self.name = name
        self.img = Image.new("RGB", (w, h), bg)
        self.d = ImageDraw.Draw(self.img)
        self.fsize = fsize
        self.f = ImageFont.truetype(FONT, fsize)
        self.fb = ImageFont.truetype(FONT_B, fsize)
        self.fm = ImageFont.truetype(FONT_M, max(11, fsize - 1))
        self.words: list[tuple[float, float, float, float, str, str, str]] = []

    def put(self, x: int, y: int, s: str, labels: list[str] | str = "non", row_id: str = "", bold=False, mono=False, fill=(22, 26, 34)):
        import re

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


def build_s01_erp_splitpane_full() -> Scene:
    """Left Employee TreeView (noun-surnames, umlauts, clipped) + Right 14-Col Zeitbuchungen Table."""
    s = Scene("S01_ERP_SplitPane_1920x1080", 1920, 1080, bg=(244, 246, 249), fsize=13)
    s.d.rectangle([0, 0, 1920, 34], fill=(185, 20, 32))
    s.put(18, 8, "ZEITERFASSUNG | DIGI-SOLUTION-ONE | Buchungsliste", "non", bold=True, fill=(255, 255, 255))
    s.put(18, 44, "Dashboard Aufträge Mitarbeiter Sonstiges Stammdaten Einstellungen Hilfe", "non", fill=(55, 65, 81))
    s.put(18, 70, "Anwesenheitsliste Tagesübersicht Buchungsliste Zeitplaner Urlaubsplaner Auswertungen", "non", fill=(55, 65, 81))

    # Left TreeView pane (x=12..276) + vertical splitter line at x=278
    s.d.rectangle([12, 102, 276, 1040], fill=(255, 255, 255), outline=(203, 213, 225))
    s.d.line([(278, 100), (278, 1045)], fill=(148, 163, 184), width=2)
    s.put(20, 110, "▾ Firmenstamm", "non", bold=True)
    s.put(30, 134, "▾ Fertigung & Montage", "non")

    employees = [
        ("Lücke, Thomas", "e1", True),
        ("Maagk, Lara", "e2", True),
        ("Molke, Matthias", "e3", True),
        ("Nelke, Alexander", "e4", True),
        ("Nißen, Melina", "e5", True),
        ("Nuhr, Klaus-Dieter", "e6", True),
        ("Ruck, Harald", "e7", True),
        ("Schreck, Liliane", "e8", True),
        ("Seesemann, Ina", "e9", True),
        ("Schlichting, Inka", "e10", True),
        ("Heck, Roland", "e11", True),
        ("Falter, Josef", "e12", True),
        ("Hölzner, Tom", "e13", True),
        ("Filzek, Peter", "e14", True),
        ("Mark-Peter Ja", "e15", True),
        ("Tst Testo", "e_dummy", False),
    ]
    ey = 160
    for txt, rid, is_p in employees:
        # Draw small blue person icon circle on left of each tree item (realistic icon noise!)
        s.d.ellipse([36, ey + 3, 45, ey + 12], fill=(59, 130, 246))
        s.put(50, ey, txt, "name" if is_p else "non", row_id=rid)
        ey += 26

    # Right 14-column Zeitbuchungen table (x=294..1900) - ZERO names, pure booking data!
    s.d.rectangle([292, 102, 1904, 1040], fill=(255, 255, 255), outline=(203, 213, 225))
    s.d.rectangle([292, 102, 1904, 130], fill=(30, 41, 59))
    headers = [
        (300, "Datum"), (395, "Tag"), (445, "Kommen"), (525, "Gehen"), (605, "Pause"),
        (680, "Soll"), (750, "Ist"), (820, "Saldo"), (900, "Kostenstelle"), (1025, "Abteilung"),
        (1150, "Zeitmodell"), (1330, "Status"), (1450, "Projekt"), (1620, "Bemerkung"),
    ]
    for hx, htxt in headers:
        s.put(hx, 108, htxt, "non", bold=True, fill=(248, 250, 252))

    days = ["Mo", "Di", "Mi", "Do", "Fr", "Mo", "Di", "Mi", "Do", "Fr", "Mo", "Di"]
    ry = 138
    for idx, wd in enumerate(days):
        dt = f"{idx + 2:02d}.11.2026"
        vals = [
            (300, dt), (395, wd), (445, "07:00"), (525, "15:45"), (605, "00:45"),
            (680, "08:00"), (750, "08:00"), (820, "+00:00"), (900, "KST-4100"), (1025, "Fertigung"),
            (1150, "Normalzeit"), (1330, "Genehmigt"), (1450, "Auftrag Nord"), (1620, "Reguläre Schicht"),
        ]
        for vx, vtxt in vals:
            s.put(vx, ry, vtxt, "non")
        ry += 28
    return s


def build_s02_treeview_tight_crop() -> Scene:
    """Tight 2px-margin crop of ONLY a TreeView (no commas on half the rows, testing crop invariance!)."""
    s = Scene("S02_TreeView_TightCrop_236x560", 236, 560, bg=(255, 255, 255), fsize=13)
    rows = [
        ("Molke Matthias", "c1", True),
        ("Nelke Alexander", "c2", True),
        ("Ruck Harald", "c3", True),
        ("Schreck Liliane", "c4", True),
        ("Heck Roland", "c5", True),
        ("Falter Josef", "c6", True),
        ("Hölzner Tom", "c7", True),
        ("Filzek Peter", "c8", True),
        ("Seesemann Ina", "c9", True),
        ("Maagk, Lara", "c10", True),
        ("Nißen, Melina", "c11", True),
        ("Mark-Peter Ja", "c12", True),
        ("Testo Tester", "c_dummy", False),
    ]
    y = 4
    for txt, rid, is_p in rows:
        s.put(3, y, txt, "name" if is_p else "non", row_id=rid)
        y += 28
    return s


def build_s03_treeview_lines_and_codes() -> Scene:
    """TreeView with ASCII/box-drawing connectors (├── / └──) and employee codes."""
    s = Scene("S03_TreeView_Connectors_380x520", 380, 520, bg=(252, 252, 254), fsize=14)
    s.put(14, 14, "Personalstruktur Standort Süd", "non", bold=True)
    items = [
        (24, "D0053  Markowski, Mia Lisann", ["neutral", "name", "name", "name"], "t1"),
        (24, "D0068  Paluszewska, Patrycja", ["neutral", "name", "name"], "t2"),
        (24, "D0055  Petersen, Lara-Christin", ["neutral", "name", "name"], "t3"),
        (24, "0022   Raschke Björn", ["neutral", "name", "name"], "t4"),
        (24, "D0057  Reincke Marina", ["neutral", "name", "name"], "t5"),
        (24, "0054   Serfling Birgit", ["neutral", "name", "name"], "t6"),
        (24, "D0054  Wüstenhagen Malin", ["neutral", "name", "name"], "t7"),
        (24, "0102   Jakoby Mark-Peter", ["neutral", "name", "name"], "t8"),
        (24, "Abteilung Logistik", ["non", "non"], ""),
    ]
    y = 52
    for x, txt, lbs, rid in items:
        # Draw tree connector lines (├──)
        s.d.line([(16, y - 6), (16, y + 14)], fill=(160, 168, 180), width=1)
        s.d.line([(16, y + 9), (22, y + 9)], fill=(160, 168, 180), width=1)
        s.put(x, y, txt, lbs, row_id=rid)
        y += 32
    return s


def build_s04_darkmode_chat() -> Scene:
    """Dark-mode collaboration client (Slack/Teams style) with DM list + chat messages."""
    s = Scene("S04_DarkMode_TeamsChat_1280x720", 1280, 720, bg=(26, 29, 33), fsize=14)
    s.d.rectangle([0, 0, 270, 720], fill=(18, 21, 25))
    s.put(18, 20, "Direktnachrichten", "non", bold=True, fill=(210, 215, 225))
    dms = [("Elena Rostova", "dm1"), ("Tariq Al-Mansoor", "dm2"), ("Sören Lindqvist", "dm3"), ("Maren Köhler", "dm4")]
    dy = 58
    for nm, rid in dms:
        s.put(24, dy, nm, "name", row_id=rid, fill=(230, 234, 240))
        dy += 34
    s.put(24, dy + 16, "Kanäle", "non", bold=True, fill=(180, 188, 200))
    s.put(24, dy + 48, "# release-planung", "non", fill=(170, 178, 190))
    s.put(24, dy + 78, "# vertrieb-nord", "non", fill=(170, 178, 190))

    # Chat pane
    s.put(305, 28, "Projektkanal Architektur", "non", bold=True, fill=(240, 244, 248))
    s.put(305, 78, "Hallo Sarah, bitte das Protokoll an Lukas Bergmann und m.koehler@firma.de senden.",
          ["non", "non", "non", "non", "non", "non", "name", "name", "non", "neutral"], row_id="ch1", fill=(226, 232, 240))
    s.put(305, 124, "Rückfrage wegen Server Migration in Frankfurt am Main ist erledigt.", "non", fill=(203, 213, 225))
    s.put(305, 170, "Kontakt vor Ort: Dr. Henrik Vestergaard", ["non", "non", "non", "neutral", "name", "name"], row_id="ch2", fill=(226, 232, 240))
    return s


def build_s05_outlook_splitpane() -> Scene:
    """Email client split-pane: message list on left, email body + signature on right."""
    s = Scene("S05_Outlook_Email_1360x760", 1360, 760, bg=(255, 255, 255), fsize=14)
    s.d.rectangle([0, 0, 340, 760], fill=(243, 246, 250), outline=(215, 220, 228))
    s.put(16, 18, "Posteingang", "non", bold=True)
    inbox = [
        ("Claudia Weinert", "in1", "Angebot Wartungsvertrag"),
        ("Karl-Heinz Krüger", "in2", "Freigabe Quartalsbericht"),
        ("Stadtwerke Ulm GmbH", "", "Zählerstand Ablesung"),
    ]
    iy = 58
    for sender, rid, subj in inbox:
        s.put(18, iy, sender, "name" if rid else "non", row_id=rid, bold=True)
        s.put(18, iy + 22, subj, "non", fill=(90, 100, 115))
        iy += 60

    s.put(370, 28, "Betreff: Freigabe Quartalsbericht Q4", "non", bold=True)
    s.put(370, 68, "Sehr geehrte Frau Weinert,", ["non", "non", "neutral", "name"], row_id="em1")
    s.put(370, 104, "anbei erhalten Sie die Auswertung für die Nordmetall AG in Bremen.", "non")
    s.put(370, 140, "Rückfragen beantwortet Ihnen unser Kollege Bastian Sommerfeld gern.",
          ["non", "non", "non", "non", "non", "name", "name", "non"], row_id="em2")
    s.put(370, 200, "Mit freundlichen Grüßen", "non")
    s.put(370, 232, "Karl-Heinz Krüger", "name", row_id="em3")
    s.put(370, 260, "Hauptstraße 42", "neutral")
    s.put(370, 286, "28195 Bremen", "neutral")
    return s


def build_s06_crm_kanban() -> Scene:
    """CRM Kanban cards with company titles (SAFE) and account owners/contacts (REDACT)."""
    s = Scene("S06_CRM_Kanban_1200x640", 1200, 640, bg=(241, 245, 249), fsize=14)
    s.put(24, 18, "Sales Pipeline — Q4 Deals", "non", bold=True)
    cards = [
        (30, 70, "Alpenland Logistik GmbH", "Kontakt: Veronika Stadler", "k1", "42.000 EUR"),
        (410, 70, "Rheinische Technik AG", "Bearbeiter: Jean-Luc Moreau", "k2", "118.500 EUR"),
        (790, 70, "Baltic Shipping Oy", "Owner: Mikko Virtanen", "k3", "64.200 EUR"),
    ]
    for cx, cy, comp, cont, rid, val in cards:
        s.d.rectangle([cx, cy, cx + 350, cy + 160], fill=(255, 255, 255), outline=(203, 213, 225))
        s.put(cx + 16, cy + 16, comp, "non", bold=True)
        s.put(cx + 16, cy + 54, cont, ["non", "name", "name"], row_id=rid)
        s.put(cx + 16, cy + 92, f"Volumen: {val}", "non")
        s.put(cx + 16, cy + 122, "Status: Verhandlung", "non")
    return s


def build_s07_hospital_roster() -> Scene:
    """Clinical shift roster with shift stopwords (Frühdienst, Feste Pause) + doctors/patients."""
    s = Scene("S07_Hospital_Roster_1150x560", 1150, 560, bg=(255, 255, 255), fsize=14)
    s.put(24, 18, "Dienstplan Station Innere Medizin", "non", bold=True)
    s.d.rectangle([24, 54, 1120, 84], fill=(15, 23, 42))
    for hx, htxt in [(32, "Mitarbeiter"), (320, "Qualifikation"), (540, "Schicht"), (760, "Pause"), (940, "Bereich")]:
        s.put(hx, 60, htxt, "non", bold=True, fill=(255, 255, 255))
    rows = [
        ("Dr. med. Amir Rahimi", ["neutral", "neutral", "name", "name"], "h1", "Oberarzt", "Frühdienst", "Feste Pause", "Station Ost"),
        ("Svetlana Petrova", ["name", "name"], "h2", "Pflegefachkraft", "Spätdienst", "Feste Pause", "Notaufnahme"),
        ("Thorsten Bäcker", ["name", "name"], "h3", "Pflege", "Nachtdienst", "Bereitschaft", "Labor"),
        ("unbekannt", ["non"], "", "Aushilfe", "Tagdienst", "Keine", "Zentrale"),
    ]
    ry = 96
    for ptxt, plbs, rid, qual, sh, pa, ber in rows:
        s.put(32, ry, ptxt, plbs, row_id=rid)
        s.put(320, ry, qual, "non")
        s.put(540, ry, sh, "non")
        s.put(760, ry, pa, "non")
        s.put(940, ry, ber, "non")
        ry += 34
    return s


def build_s08_sap_accounting() -> Scene:
    """SAP-style accounting grid with companies (SAFE), IBANs (neutral PII), and clerk column (REDACT)."""
    s = Scene("S08_SAP_Accounting_1440x540", 1440, 540, bg=(255, 255, 255), fsize=13)
    s.d.rectangle([20, 40, 1410, 68], fill=(30, 58, 138))
    cols = [(28, "Belegnr"), (150, "Datum"), (270, "Firma"), (560, "Sachbearbeiter"), (800, "IBAN"), (1090, "Betrag"), (1230, "Status")]
    for cx, ct in cols:
        s.put(cx, 46, ct, "non", bold=True, fill=(255, 255, 255))
    data = [
        ("BEL-90012", "14.11.2026", "Maschinenbau Kern GmbH", "Torsten Jäger", "sap1", "DE89370400440532013000", "1.420,00", "Gebucht"),
        ("BEL-90013", "15.11.2026", "Elektro Große & Söhne KG", "Nadine Pfeiffer", "sap2", "DE12500105170648489890", "890,50", "Offen"),
        ("BEL-90014", "16.11.2026", "Bäckerei Süd GmbH", "k. A.", "", "DE44500105175407324931", "215,00", "Geprüft"),
    ]
    ry = 80
    for bel, dt, co, sb, rid, iban, amt, st in data:
        s.put(28, ry, bel, "non")
        s.put(150, ry, dt, "non")
        s.put(270, ry, co, "non")
        s.put(560, ry, sb, "name" if rid else "non", row_id=rid)
        s.put(800, ry, iban, "neutral")
        s.put(1090, ry, amt, "non")
        s.put(1230, ry, st, "non")
        ry += 32
    return s


def build_s09_hr_form(font_sz: int, w: int, h: int, suffix: str) -> Scene:
    """HR form tested at multiple scales to verify scale invariance."""
    s = Scene(f"S09_HR_Form_{suffix}", w, h, bg=(255, 255, 255), fsize=font_sz)
    step = int(round(font_sz * 2.5))
    x2 = int(round(w * 0.48))
    s.put(20, 16, "Personalbogen Stammdaten", "non", bold=True)
    s.put(20, 16 + step, "Vorname: Maximilian", ["non", "name"], row_id="f1")
    s.put(x2, 16 + step, "Nachname: Lindemann", ["non", "name"], row_id="f1")
    s.put(20, 16 + step * 2, "Vorgesetzter: Dr. Carsten Voigt", ["non", "neutral", "name", "name"], row_id="f2")
    s.put(20, 16 + step * 3, "Abteilung: Qualitätssicherung", "non")
    s.put(20, 16 + step * 4, "Standort: Bad Homburg", "non")
    return s


def build_s10_jira_code_stacktrace() -> Scene:
    """IT ticket with Assignee/Reporter names + CamelCase code identifiers (MUST NOT FP!)."""
    s = Scene("S10_IT_Ticket_CamelCase_1200x600", 1200, 600, bg=(255, 255, 255), fsize=14)
    s.put(24, 20, "Ticket INC-2026-4419 — Timeout in Payment Worker", "non", bold=True)
    s.put(24, 62, "Reporter: Agnieszka Kowalska", ["non", "name", "name"], row_id="j1")
    s.put(420, 62, "Assignee: Matteo Rossi", ["non", "name", "name"], row_id="j2")
    s.put(24, 110, "Stacktrace & Systemkomponenten:", "non", bold=True)
    code_lines = [
        "at UserSessionManager.HandleRequest (HttpRetryHandler.cpp:142)",
        "at PaymentGatewayAdapter.ProcessBatch (TransactionContext.cpp:88)",
        "NullPointerException in DefaultTokenValidator ServiceBusClient",
        "Environment: Windows Server Production Cluster West",
    ]
    cy = 144
    for cl in code_lines:
        s.put(32, cy, cl, "non", mono=True)
        cy += 28
    return s


def build_s11_distractor_dashboard() -> Scene:
    """Pure distractor KPI dashboard: brands, cities, German capitalized nouns, weekdays (0 names!)."""
    s = Scene("S11_Pure_Distractor_Dashboard_1200x600", 1200, 600, bg=(248, 250, 252), fsize=14)
    s.put(24, 20, "Logistik Kennzahlen & Standorte Übersicht", "non", bold=True)
    lines = [
        "Lieferanten: Bosch Rexroth, Lufthansa Technik, Rotkäppchen Sekt, Haribo Goldbären",
        "Standorte: Bad Homburg, Sankt Augustin, Wiener Neustadt, Frankfurt am Main, Kiel Hafen",
        "Abteilungen: Einkauf Nord, Vertrieb Süd, Forschung & Entwicklung, Zentrallager West",
        "Schichtstatus: Frühschicht Aktiv, Spätschicht Geplant, Feste Pause, Jahresabschluss",
        "Systemmodule: Auftragsverwaltung, Rechnungsprüfung, Qualitätskontrolle, Kundenservice",
    ]
    y = 70
    for ln in lines:
        s.put(28, y, ln, "non")
        y += 42
    return s


def eval_scene(s: Scene, res: dict) -> tuple[int, int, list[str], list[str]]:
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
    for wd in s.words:
        hit = cov(wd)
        if wd[5] == "name" and wd[6]:
            req.setdefault(wd[6], []).append(hit is not None and hit["action"] == "REDACT")
        elif wd[5] == "non" and hit is not None:
            fps[id(hit)] = hit

    hits = sum(1 for v in req.values() if all(v))
    missed = [
        " ".join(w[4] for w in s.words if w[6] == rk and w[5] == "name")
        for rk, v in req.items()
        if not all(v)
    ]
    fp_list = [f"{r['text']} ({r['type']}/{r['action']}: {r['reason']})" for r in fps.values()]
    return hits, len(req), fp_list, missed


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


def main() -> int:
    sys.stdout.reconfigure(encoding="utf-8")
    ensure_bench_exe()
    scenes = [
        build_s01_erp_splitpane_full(),
        build_s02_treeview_tight_crop(),
        build_s03_treeview_lines_and_codes(),
        build_s04_darkmode_chat(),
        build_s05_outlook_splitpane(),
        build_s06_crm_kanban(),
        build_s07_hospital_roster(),
        build_s08_sap_accounting(),
        build_s09_hr_form(11, 520, 260, "SmallCrop_11px"),
        build_s09_hr_form(15, 960, 440, "Normal_15px"),
        build_s09_hr_form(22, 1440, 660, "HiDPI_22px"),
        build_s10_jira_code_stacktrace(),
        build_s11_distractor_dashboard(),
    ]
    jobs = []
    for sc in scenes:
        img_p = OUT / f"{sc.name}.png"
        js_p = OUT / f"{sc.name}.json"
        sc.img.save(img_p)
        jobs.append(f"img\t{img_p}\t{js_p}")
    jobs_tsv = OUT / "deep_jobs.tsv"
    jobs_tsv.write_text("\n".join(jobs) + "\n", encoding="utf-8")
    subprocess.run([str(EXE), str(jobs_tsv)], cwd=str(OUT), check=True)

    total_hits, total_req, total_fps = 0, 0, 0
    print(f"\n{'Scenario':<38} {'REDACT Recall':>15} {'FPs':>6}")
    print("-" * 64)
    for sc in scenes:
        res = json.loads((OUT / f"{sc.name}.json").read_text(encoding="utf-8"))
        hits, req, fps, missed = eval_scene(sc, res)
        total_hits += hits
        total_req += req
        total_fps += len(fps)
        pct = 100.0 if req == 0 else (100.0 * hits / req)
        print(f"{sc.name:<38} {hits:>4}/{req:<4} ({pct:>5.1f}%) {len(fps):>5}")
        for m in missed:
            print(f"   [MISS] {m}")
        for f in fps:
            print(f"   [FP]   {f}")

    overall_pct = 100.0 * total_hits / max(1, total_req)
    print("-" * 64)
    print(f"{'TOTAL ACROSS ALL 13 SCENARIOS':<38} {total_hits:>4}/{total_req:<4} ({overall_pct:>5.1f}%) {total_fps:>5}")

    # Explicit Crop-Invariance & Multi-DPI Invariance assertions
    s01_res = eval_scene(scenes[0], json.loads((OUT / f"{scenes[0].name}.json").read_text(encoding="utf-8")))
    s02_res = eval_scene(scenes[1], json.loads((OUT / f"{scenes[1].name}.json").read_text(encoding="utf-8")))
    s09_lo = eval_scene(scenes[8], json.loads((OUT / f"{scenes[8].name}.json").read_text(encoding="utf-8")))
    s09_hi = eval_scene(scenes[10], json.loads((OUT / f"{scenes[10].name}.json").read_text(encoding="utf-8")))
    crop_inv_ok = (s02_res[0] == s02_res[1]) and (s01_res[0] == s01_res[1]) and (s09_lo[0] == s09_lo[1]) and (s09_hi[0] == s09_hi[1])
    print(f"[INVARIANCE] TightCrop S02={s02_res[0]}/{s02_res[1]} vs FullScreen S01={s01_res[0]}/{s01_res[1]} | Small11px={s09_lo[0]}/{s09_lo[1]} vs HiDPI22px={s09_hi[0]}/{s09_hi[1]} -> {'PASS' if crop_inv_ok else 'FAIL'}")

    # Also test LFM3 d1-2B Deep-Scan speed & accuracy on S01 (1920x1080 split-pane!) and S02 (236x560 tight crop!)
    worker = ROOT / "src" / "pipeline" / "lfm_d1_deepscan.py"
    for sc in (scenes[0], scenes[1]):
        res = json.loads((OUT / f"{sc.name}.json").read_text(encoding="utf-8"))
        rgba = np.asarray(sc.img.convert("RGBA"), dtype=np.uint8)
        h, w = rgba.shape[:2]
        bgra = rgba[:, :, [2, 1, 0, 3]].tobytes()
        # Simulate primary layer only catching 2 names so LFM must recover the rest in 1 fast pass!
        sim_regs = [
            {"x": r["x"], "y": r["y"], "w": r["w"], "h": r["h"], "data_type": r["type"], "action": r["action"], "text": r["text"]}
            for r in res["regions"][:2]
        ]
        meta_b = json.dumps({"tokens": res["tokens"], "regions": sim_regs}, ensure_ascii=False).encode("utf-8")
        frame = struct.pack("<III", w, h, len(meta_b)) + bgra + meta_b
        p = subprocess.run([sys.executable, str(worker)], input=frame, capture_output=True, check=True)
        out = json.loads(p.stdout.decode("utf-8"))
        red_cnt = sum(1 for x in out["results"] if float(x["prob"]) >= 0.48)
        print(f"[LFM3 d1-2B] {sc.name}: {out['ms']} ms ({out['candidates']} cands, max_prob={out['max_prob']}) -> +{red_cnt} REDACT hits")

    return 0 if (overall_pct >= 95.0 and total_fps == 0) else 1


if __name__ == "__main__":
    raise SystemExit(main())
