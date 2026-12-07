"""Patterns P09-P16 of the 30-scene torture suite.

`put` labels every word: `name` must be redacted (or flagged for review on its row), `non` must stay."""

from __future__ import annotations

from .scene import TortureScene


def p09_email_reply_chain_coref() -> TortureScene:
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
    return s


def p10_teams_dark_roster_avatars() -> TortureScene:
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
    return s


def p11_sap_classic_beleg() -> TortureScene:
    # P11: SAP Classic Beleganzeige with Erfasser / Prüfer / Kreditor (Company SAFE!)
    s = TortureScene("P11_SAP_Classic_Beleg", 1080, 420, bg=(242, 244, 247), family="arial", fsize=13)
    s.d.rectangle([0, 0, 1080, 34], fill=(28, 63, 110))
    s.put(18, 8, "SAP Beleganzeige — Buchungskreis 1000", "non", bold=True, fill=(255, 255, 255))
    s.put(28, 58, "Belegnummer: 450091822          Buchungsdatum: 17.11.2026", "non")
    s.put(28, 94, "Kreditor: Hansa Schraubenwerk GmbH", "non")
    s.put(28, 130, "Bearbeiter: Ulrike Dombrowski", ["non", "name", "name"], row_id="sap_a")
    s.put(28, 166, "Prüfer: Kai-Uwe Meißner", ["non", "name", "name"], row_id="sap_b")
    s.put(28, 202, "Kostenstelle: Instandhaltung Nord", "non")
    return s


def p12_medical_lab_report() -> TortureScene:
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
    return s


def p13_jira_kanban_board() -> TortureScene:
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
    return s


def p14_helpdesk_ticket_form() -> TortureScene:
    # P14: ServiceNow IT Helpdesk Form (Antragsteller / Benutzer / Gerät / Standort)
    s = TortureScene("P14_Helpdesk_Ticket_Form", 1040, 420, bg=(255, 255, 255), family="segoe", fsize=14)
    s.put(24, 20, "IT-Störungsmeldung INC0089124", "non", bold=True)
    s.put(24, 68, "Antragsteller: Sönke Feddersen", ["non", "name", "name"], row_id="hd1")
    s.put(520, 68, "Benutzer: Daria Kovalenko", ["non", "name", "name"], row_id="hd2")
    s.put(24, 114, "Abteilung: Finanzbuchhaltung", "non")
    s.put(520, 114, "Standort: Campus Nord", "non")
    s.put(24, 160, "System: Windows Terminalserver West", "non")
    return s


def p15_zebra_crm_mixed_table() -> TortureScene:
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
    return s


def p16_stacked_vertical_form() -> TortureScene:
    # P16: Vertically stacked form fields (Vorname above Nachname)
    s = TortureScene("P16_Stacked_Vertical_Form", 680, 360, bg=(255, 255, 255), family="segoe", fsize=14)
    s.put(28, 22, "Mitarbeiter-Stammblatt", "non", bold=True)
    s.put(28, 70, "Vorname: Konstantin", ["non", "name"], row_id="vf1")
    s.put(28, 108, "Nachname: Vogelgesang", ["non", "name"], row_id="vf1")
    s.put(28, 154, "Eintrittsdatum: 01.04.2024", "non")
    s.put(28, 192, "Abteilung: Qualitätssicherung", "non")
    return s
