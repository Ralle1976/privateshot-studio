"""Patterns P25-P30 of the 30-scene torture suite.

`put` labels every word: `name` must be redacted (or flagged for review on its row), `non` must stay."""

from __future__ import annotations

from .scene import TortureScene


def p25_trap_cities_hotels_brands() -> TortureScene:
    # P25: TRAP 2 — Pure Cities, Streets, Hotels & Industrial Brands (ZERO personal names -> MUST have 0 FPs!)
    s = TortureScene("P25_Trap_Cities_Hotels_Brands", 1160, 380, bg=(248, 250, 252), family="segoe", fsize=14)
    s.put(24, 24, "Standortverzeichnis & Lieferantenübersicht", "non", bold=True)
    for idx, ln in enumerate([
        "Standorte: Bad Homburg, Bad Nauheim, Sankt Augustin, Neustadt am Rübenberge, Hafen Kiel",
        "Tagungsorte: Hotel Vier Jahreszeiten, Klinikum Mitte, Bahnhof Altona, Schloss Bellevue",
        "Lieferanten: Bosch Rexroth, Lufthansa Technik, Rotkäppchen Sekt, Haribo Goldbären",
    ]):
        s.put(24, 76 + idx * 44, ln, "non")
    return s


def p26_trap_software_architecture() -> TortureScene:
    # P26: TRAP 3 — Pure Software Architecture & Cloud Infrastructure (ZERO personal names -> 0 FPs!)
    s = TortureScene("P26_Trap_SoftwareArchitecture", 1120, 360, bg=(255, 255, 255), family="consolas", fsize=13)
    s.put(24, 24, "System Health — Production Cluster West", "non", bold=True)
    for idx, ln in enumerate([
        "Service: AuthTokenValidator   Gateway: PaymentGatewayAdapter   Status: Healthy",
        "Worker: InvoiceBatchProcessor   Queue: RabbitMessageBroker    Node: Server Nord",
        "Cache: RedisSessionManager      Store: PostgresReadReplica    Latency: 12 ms",
    ]):
        s.put(24, 74 + idx * 40, ln, "non")
    return s


def p27_dense_16col_shift_matrix() -> TortureScene:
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
    return s


def p28_banking_payment_grid() -> TortureScene:
    # P28: Banking Payment Approval Grid (Persons REDACT, GmbH & Finanzamt SAFE!)
    s = TortureScene("P28_Banking_Payment_Grid", 1380, 400, bg=(255, 255, 255), family="segoe", fsize=13)
    s.d.rectangle([20, 22, 1350, 52], fill=(22, 50, 92))
    for hx, ht in [(32, "Empfänger"), (360, "IBAN"), (680, "Verwendungszweck"), (980, "Betrag"), (1160, "Status")]:
        s.put(hx, 29, ht, "non", bold=True, fill=(255, 255, 255))
    b_rows = [
        ("Hartmann, Cordula", "bk1", "DE89370400440532013000", "Reisekostenabrechnung", "412,80 EUR", "Offen"),
        ("Dr. Philipp Steinmetz", "bk2", "NL91ABNA0417164300", "Honorar Gutachten", "1.850,00 EUR", "Geprüft"),
        ("Stadtwerke Bonn GmbH", "", "FR1420041010050500013M02606", "Abschlag Strom Werk 2", "3.200,00 EUR", "Gebucht"),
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
    return s


def p29_tiny10px_verdana_list() -> TortureScene:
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
    return s


def p30_hidpi_26px_4k_card() -> TortureScene:
    # P30: HiDPI 26px 4K Executive Contact Card with Nobiliary Particle & Academic Title Chain
    s = TortureScene("P30_HiDPI_26px_4K_Card", 1480, 480, bg=(255, 255, 255), family="segoe", fsize=26)
    s.put(36, 28, "Projektsteckbrief Digitale Transformation", "non", bold=True)
    s.put(36, 108, "Verantwortlich: Prof. Dr. rer. nat. Viktoria Lindner",
          ["non", "neutral", "neutral", "neutral", "neutral", "name", "name"], row_id="hi1")
    s.put(36, 178, "Kontakt: Sebastian von der Heyde",
          ["non", "name", "neutral", "neutral", "name"], row_id="hi2")
    s.put(36, 248, "Standort: Frankfurt am Main", "non")
    return s
