"""Patterns P01-P08 of the 30-scene torture suite.

`put` labels every word: `name` must be redacted (or flagged for review on its row), `non` must stay."""

from __future__ import annotations

from .scene import TortureScene


def p01_erp_blue_selected_row_split_pane() -> TortureScene:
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
    return s


def p02_winforms_tahoma11_box_tree() -> TortureScene:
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
    return s


def p03_jpeg70_urlaubsplaner() -> TortureScene:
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
    return s.degrade_jpeg(70)


def p04_dpi125_blur_hr_web_app() -> TortureScene:
    # P04: 125% non-integer DPI bilinear blur HR web app with comboboxes
    s = TortureScene("P04_DPI125_Blur_HRWebApp", 1040, 420, bg=(249, 250, 251), family="segoe", fsize=14)
    s.put(24, 20, "Zeitkorrekturantrag — Webportal", "non", bold=True)
    s.d.rectangle([160, 62, 460, 92], fill=(255, 255, 255), outline=(180, 190, 205))
    s.put(24, 68, "Mitarbeiter:", "non", bold=True)
    s.put(170, 68, "Sabine Krämer", "name", row_id="w1")
    s.put(24, 118, "Vorgesetzter: Henner von Berg", ["non", "name", "name", "name"], row_id="w2")
    s.put(24, 162, "Vertreterin: Alena Šimková", ["non", "name", "name"], row_id="w3")
    s.put(24, 206, "Kostenstelle: Produktion Ost", "non")
    return s.degrade_non_integer_dpi(0.84)


def p05_excel_gridlines_payroll() -> TortureScene:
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
    return s


def p06_ultra_tight_crop_196x380() -> TortureScene:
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
    return s


def p07_dark_ide_git_blame_code() -> TortureScene:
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
    return s


def p08_german_invoice_address_block() -> TortureScene:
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
    return s
