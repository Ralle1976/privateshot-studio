"""Patterns P17-P24 of the 30-scene torture suite.

`put` labels every word: `name` must be redacted (or flagged for review on its row), `non` must stay."""

from __future__ import annotations

from .scene import TortureScene


def p17_isolated_first_names_safe_rule() -> TortureScene:
    # P17: Privacy Rule Check — Isolated first names ONLY (MUST stay SAFE, 0 REDACT FPs!)
    s = TortureScene("P17_Isolated_FirstNames_SafeRule", 960, 300, bg=(255, 255, 255), family="segoe", fsize=14)
    s.put(24, 24, "Team-Retrospektive Sprint 12", "non", bold=True)
    s.put(24, 72, "Hi Sarah, danke an Markus und Julia für die schnelle Hilfe beim Release!", "non")
    s.put(24, 114, "Vorname: Lukas", "non")
    s.put(24, 156, "Status: Abgeschlossen", "non")
    return s


def p18_honorific_single_surname_review() -> TortureScene:
    # P18: Honorific + single surname WITHOUT coreference -> MUST be flagged as REVIEW (not missed!)
    s = TortureScene("P18_Honorific_SingleSurname_Review", 920, 280, bg=(255, 255, 255), family="segoe", fsize=14, expect_review_rows={"rev1"})
    s.put(24, 24, "Kundenanfrage Rückrufbitte", "non", bold=True)
    s.put(24, 74, "Sehr geehrte Frau Obermeier, wir senden Ihnen die Unterlagen morgen zu.",
          ["non", "non", "neutral", "name", "non", "non", "non", "non", "non", "non", "non"], row_id="rev1")
    s.put(24, 118, "Abteilung Kundenservice • Standort Süd", "non")
    return s


def p19_eu_diacritics_roster() -> TortureScene:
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
    return s


def p20_mixed_3level_org_tree() -> TortureScene:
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
    return s


def p21_window_title_and_status_bar() -> TortureScene:
    # P21: Employee Name in Window Title Bar + Bottom Status Bar
    s = TortureScene("P21_WindowTitle_And_StatusBar", 1060, 420, bg=(246, 248, 250), family="segoe", fsize=13)
    s.d.rectangle([0, 0, 1060, 32], fill=(15, 23, 42))
    s.put(14, 7, "Personalakte — Sabine Krämer — Modul Stammdaten", ["non", "non", "name", "name", "non", "non", "non"], row_id="wt1", fill=(248, 250, 252))
    s.put(28, 70, "Zeitmodell: Gleitzeit Vollzeit 40 Stunden", "non")
    s.put(28, 104, "Kostenstelle: 4410 Fertigung", "non")
    s.d.rectangle([0, 386, 1060, 420], fill=(226, 232, 240))
    s.put(14, 394, "Sachbearbeiter: Volker Huhn   |   Datenbank: PROD-DE-01   |   Status: Bereit",
          ["non", "name", "name", "non", "non", "non", "non", "non", "non"], row_id="wt2")
    return s


def p22_all_caps_shipping_manifest() -> TortureScene:
    # P22: ALL-CAPS Logistics / Shipping Manifest (Fahrer & Empfänger REDACT, Spedition GmbH SAFE)
    s = TortureScene("P22_AllCaps_Shipping_Manifest", 1040, 380, bg=(255, 255, 255), family="arial", fsize=13)
    s.put(24, 22, "VERSANDPROTOKOLL LIEFERSCHEIN LS-90412", "non", bold=True)
    s.put(24, 68, "SPEDITION: TRANS-EUROPA LOGISTIK GMBH", "non")
    s.put(24, 106, "EMPFÄNGER: SCHNEIDER, CLAUDIA", ["non", "name", "name"], row_id="sh1")
    s.put(24, 144, "KONTAKT: MAREK KOWALSKI", ["non", "name", "name"], row_id="sh2")
    s.put(24, 182, "ZIELORT: ZENTRALLAGER SÜD ULM", "non")
    return s


def p23_modal_dialog_popup() -> TortureScene:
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
    return s


def p24_trap_german_capital_nouns() -> TortureScene:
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
    return s
