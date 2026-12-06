"""Deterministic generator for 50 held-out labeled 1280x800 enterprise screenshots.

Covers 10 realistic application UI templates (5 screenshots per template = 50 total):
  0-4:   Slack / Teams Engineering Chat
  5-9:   CRM Customer Profile & Split-Column Form
  10-14: Healthcare / Patient EHR Portal
  15-19: Banking & Wire Transfer Dashboard
  20-24: Email Client Inbox & Thread
  25-29: HR Employee Directory Table
  30-34: Jira / Linear Issue Tracker Board
  35-39: IDE / Terminal Crash Log & JSON Payload (dark mode)
  40-44: E-Commerce Order & Billing Invoice
  45-49: Legal / Contract Review Window

Every screenshot records exact word-level OCR boxes and labeled ground-truth
entities across three target actions: REDACT, REVIEW (ambiguous), and SAFE_FIRST_NAME_ONLY.
"""

from __future__ import annotations

import json
import os
from pathlib import Path
from typing import Dict, List

from PIL import Image, ImageDraw, ImageFont

FIRST_POOL = [
    "Sarah", "Alex", "Emma", "Lucas", "Priya", "Noah", "Liam", "Chloe",
    "Mia", "Hannah", "David", "Elena", "Marcus", "Oliver", "Sophia",
    "Daniel", "Ethan", "Maya", "Nina", "Felix", "Clara", "Julia",
    "Benjamin", "Samuel", "Charlotte", "Amelia", "Victoria", "Rachel",
    "Mateo", "Tariq", "Kenji", "Arjun", "Ananya", "Nadia", "Viktor",
]
LAST_POOL = [
    "Jenkins", "Weber", "Rostova", "Patel", "Vance", "Chen", "Lindqvist",
    "O'Connor", "Meyer", "Schmidt", "Schneider", "Fischer", "Mueller",
    "Becker", "Hoffmann", "Wagner", "Richter", "Klein", "Schmitz", "Novak",
    "Kim", "Tanaka", "Sharma", "Hassan", "Mitchell", "Carter", "Roberts",
]
DUAL_USE_PAIRS = [
    ("Jordan", "Woods"),
    ("Austin", "Waters"),
    ("Grace", "May"),
    ("Arthur", "Hall"),
    ("Taylor", "Brooks"),
]
HONORIFIC_SURNAMES = [
    ("Dr.", "Kowalski"),
    ("Mr.", "Patel"),
    ("Prof.", "Novak"),
    ("Ms.", "Richter"),
    ("Dr.", "Wagner"),
]
INITIAL_PAIRS = [
    ("Sarah", "J."),
    ("M.", "Vance"),
    ("Elena", "R."),
    ("K.", "Meyer"),
    ("David", "P."),
]
STREETS = [
    "742 Evergreen Terrace",
    "1280 Market St",
    "415 Mission Blvd",
    "88 Koenigsallee Rd",
    "310 Mercer Ave",
]
IBANS = [
    "DE89370400440532013000",
    "DE44500105175407324931",
    "FR1420041010050500013M02606",
    "NL91ABNA0417164300",
    "ES9121000418450200051332",
]
PHONES = [
    "+1-415-555-0192",
    "+49-30-5558-0142",
    "+1-212-555-0174",
    "+44-20-7946-0921",
    "+1-650-555-0183",
]
SSNS = [
    "123-45-6789",
    "492-18-3041",
    "817-29-5504",
    "TIN-884920114",
    "604-72-9183",
]
SECRETS = [
    "sk-live-" + "94f8a2b1c7d0e5f3",
    "ghp_" + "8K2mP9xQ4wR7vN1zT5cL",
    "AKIA" + "IOSFODNN7EXAMPLE",
    "sk-prod-" + "7a3d91e04b8c2219",
    "xoxb-" + "492019482019-abcdef12",
]


def _load_fonts() -> dict:
    fdir = Path(os.environ.get("WINDIR", "")) / "Fonts"
    return {
        "ui": ImageFont.truetype(str(fdir / "segoeui.ttf"), 16),
        "ui_bold": ImageFont.truetype(str(fdir / "segoeuib.ttf"), 17),
        "ui_sm": ImageFont.truetype(str(fdir / "segoeui.ttf"), 14),
        "mono": ImageFont.truetype(str(fdir / "consola.ttf"), 15),
    }


class ScreenCanvas:
    """Helper that draws UI text while tracking exact word boxes and GT spans."""

    def __init__(self, width: int = 1280, height: int = 800, bg=(244, 246, 250, 255)):
        self.img = Image.new("RGBA", (width, height), bg)
        self.draw = ImageDraw.Draw(self.img)
        self.tokens: List[dict] = []
        self.gt_regions: List[dict] = []
        self._line_counter = 0

    def rect(self, box, fill, outline=None, width=1):
        self.draw.rectangle(box, fill=fill, outline=outline, width=width)

    def draw_words_line(
        self,
        x: int,
        y: int,
        words: List[str],
        font: ImageFont.FreeTypeFont,
        fill=(25, 30, 40, 255),
        block_id: int = 0,
        space_px: int = 7,
        custom_gaps: Dict[int, int] | None = None,
        conf: float = 0.97,
    ) -> List[int]:
        lid = self._line_counter
        self._line_counter += 1
        cur_x = x
        tids = []
        for idx, w in enumerate(words):
            bbox = self.draw.textbbox((cur_x, y), w, font=font)
            self.draw.text((cur_x, y), w, fill=fill, font=font)
            tid = len(self.tokens)
            self.tokens.append(
                {
                    "token_id": tid,
                    "text": w,
                    "x": int(bbox[0]),
                    "y": int(bbox[1]),
                    "w": max(1, int(bbox[2] - bbox[0])),
                    "h": max(1, int(bbox[3] - bbox[1])),
                    "confidence": float(conf),
                    "line_id": lid,
                    "block_id": block_id,
                }
            )
            tids.append(tid)
            gap = custom_gaps.get(idx, space_px) if custom_gaps else space_px
            cur_x = int(bbox[2]) + gap
        return tids

    def add_gt(self, token_ids: List[int], data_type: str, action: str, note: str = ""):
        xs = [self.tokens[i]["x"] for i in token_ids]
        ys = [self.tokens[i]["y"] for i in token_ids]
        x2s = [self.tokens[i]["x"] + self.tokens[i]["w"] for i in token_ids]
        y2s = [self.tokens[i]["y"] + self.tokens[i]["h"] for i in token_ids]
        self.gt_regions.append(
            {
                "x": min(xs),
                "y": min(ys),
                "w": max(x2s) - min(xs),
                "h": max(y2s) - min(ys),
                "text": " ".join(self.tokens[i]["text"] for i in token_ids),
                "data_type": data_type,
                "action": action,
                "note": note,
            }
        )


def _render_sample(idx: int, fonts: dict) -> tuple[Image.Image, dict]:
    cat_idx = idx // 5
    v = idx % 5
    fn1 = FIRST_POOL[(idx * 3) % len(FIRST_POOL)]
    fn2 = FIRST_POOL[(idx * 3 + 7) % len(FIRST_POOL)]
    fn3 = FIRST_POOL[(idx * 3 + 13) % len(FIRST_POOL)]
    ln1 = LAST_POOL[(idx * 2 + 1) % len(LAST_POOL)]
    ln2 = LAST_POOL[(idx * 2 + 5) % len(LAST_POOL)]
    dual_f, dual_l = DUAL_USE_PAIRS[v]
    hon, hon_ln = HONORIFIC_SURNAMES[v]
    init_a, init_b = INITIAL_PAIRS[v]
    email = f"{fn1.lower()}.{ln1.lower()}@acme-corp.io"
    phone = PHONES[v]
    ssn = SSNS[v]
    iban = IBANS[v]
    secret = SECRETS[v]
    street_parts = STREETS[v].split()

    ui = fonts["ui"]
    bold = fonts["ui_bold"]
    mono = fonts["mono"]

    if cat_idx == 0:
        category = "slack_chat"
        c = ScreenCanvas(bg=(248, 249, 252, 255))
        c.rect([0, 0, 240, 800], fill=(42, 30, 56, 255))
        c.rect([240, 0, 1280, 56], fill=(255, 255, 255, 255), outline=(225, 229, 235, 255))
        c.draw_words_line(26, 22, ["#eng-incidents"], bold, fill=(240, 240, 248, 255), block_id=0)
        c.draw_words_line(270, 18, ["Thread", "in", "#eng-incidents", "2026-11-16"], bold, block_id=1)

        t1 = c.draw_words_line(270, 90, ["Hey", f"{fn1},", "please", "verify", "deploy", "logs"], ui, block_id=1)
        c.add_gt([t1[1]], "SAFE_FIRST_NAME_ONLY", "SAFE", "Greeting + isolated first name")

        t2 = c.draw_words_line(270, 130, ["Assigned", "to:", fn2, ln1, "for", "triage"], ui, block_id=1)
        c.add_gt([t2[2], t2[3]], "FULL_NAME", "REDACT", "Adjacent First + Last Name")

        t3 = c.draw_words_line(270, 170, ["Contact:", email, "or", phone], ui, block_id=1)
        c.add_gt([t3[1]], "EMAIL", "REDACT")
        c.add_gt([t3[3]], "PHONE_NUMBER", "REDACT")

        t4 = c.draw_words_line(270, 210, ["Ping", f"@{fn3.lower()}", "when", "ready"], ui, block_id=1)
        c.add_gt([t4[1]], "SAFE_FIRST_NAME_ONLY", "SAFE", "@handle without surname")

        t5 = c.draw_words_line(270, 250, ["Reviewer:", init_a, init_b], ui, block_id=1)
        c.add_gt([t5[1], t5[2]], "AMBIGUOUS_NAME", "REVIEW", "First + Initial or Initial + Last")

        t6 = c.draw_words_line(270, 290, ["Token:", secret], mono, block_id=1)
        c.add_gt([t6[1]], "API_KEY_SECRET", "REDACT")

    elif cat_idx == 1:
        category = "crm_form"
        c = ScreenCanvas(bg=(242, 245, 249, 255))
        c.rect([40, 40, 1200, 420], fill=(255, 255, 255, 255), outline=(210, 216, 224, 255))
        c.draw_words_line(70, 65, ["CRM", "Customer", "Record", "Editor"], bold, block_id=0)

        t1a = c.draw_words_line(70, 120, ["First", "Name:", fn1], ui, block_id=0)
        t1b = c.draw_words_line(420, 120, ["Last", "Name:", ln1], ui, block_id=1)
        c.add_gt([t1a[2]], "FULL_NAME", "REDACT", "Split form field paired with Last Name")
        c.add_gt([t1b[2]], "FULL_NAME", "REDACT", "Split form field paired with First Name")

        t2 = c.draw_words_line(70, 175, ["Phone:", phone, "Email:", email], ui, block_id=0)
        c.add_gt([t2[1]], "PHONE_NUMBER", "REDACT")
        c.add_gt([t2[3]], "EMAIL", "REDACT")

        t3 = c.draw_words_line(70, 225, ["Address:", *street_parts], ui, block_id=0)
        c.add_gt(t3[1:], "STREET_ADDRESS", "REDACT")

        c.rect([40, 450, 1200, 680], fill=(255, 255, 255, 255), outline=(210, 216, 224, 255))
        c.draw_words_line(70, 475, ["Draft", "Guest", "Lead", "(Incomplete)"], bold, block_id=0)
        t4 = c.draw_words_line(70, 525, ["First", "Name:", fn2], ui, block_id=0)
        c.draw_words_line(420, 525, ["Last", "Name:", "-"], ui, block_id=1)
        c.add_gt([t4[2]], "SAFE_FIRST_NAME_ONLY", "SAFE", "Isolated First Name field with blank Last Name")

    elif cat_idx == 2:
        category = "healthcare_ehr"
        c = ScreenCanvas(bg=(245, 249, 252, 255))
        c.rect([30, 30, 1240, 740], fill=(255, 255, 255, 255), outline=(198, 212, 226, 255))
        c.draw_words_line(60, 55, ["Clinical", "Patient", "Portal", "Summary"], bold, block_id=0)

        t1 = c.draw_words_line(60, 110, ["Patient:", fn1, ln1], ui, block_id=0)
        c.add_gt([t1[1], t1[2]], "FULL_NAME", "REDACT")

        t2 = c.draw_words_line(60, 155, ["DOB:", "14/05/1988", "SSN:", ssn], ui, block_id=0)
        c.add_gt([t2[1]], "DATE_OF_BIRTH", "REDACT")
        c.add_gt([t2[3]], "SSN_TAX_ID", "REDACT")

        t3 = c.draw_words_line(60, 200, ["Attending:", hon, hon_ln], ui, block_id=0)
        c.add_gt([t3[1], t3[2]], "AMBIGUOUS_NAME", "REVIEW", "Honorific + single surname")

        t4 = c.draw_words_line(60, 245, ["Intake", "Nurse:", fn3], ui, block_id=0)
        c.add_gt([t4[2]], "SAFE_FIRST_NAME_ONLY", "SAFE", "Role prefix + first name only")

        c.draw_words_line(60, 300, ["Chart", "Updated:", "2026-11-16", "Status:", "Open"], ui, block_id=0)

    elif cat_idx == 3:
        category = "banking_wire"
        c = ScreenCanvas(bg=(244, 246, 249, 255))
        c.rect([40, 40, 1220, 720], fill=(255, 255, 255, 255), outline=(210, 214, 220, 255))
        c.draw_words_line(70, 65, ["Treasury", "Wire", "Approval", "Console"], bold, block_id=0)

        t1 = c.draw_words_line(70, 120, ["Sender:", fn1, ln1], ui, block_id=0)
        c.add_gt([t1[1], t1[2]], "FULL_NAME", "REDACT")

        t2 = c.draw_words_line(70, 165, ["IBAN:", iban], mono, block_id=0)
        c.add_gt([t2[1]], "IBAN_ACCOUNT", "REDACT")

        t3 = c.draw_words_line(70, 210, ["Card:", "4532", "8810", "2931", "0042"], mono, block_id=0)
        c.add_gt(t3[1:], "CREDIT_CARD", "REDACT")

        t4 = c.draw_words_line(70, 255, ["Beneficiary:", dual_f, dual_l], ui, block_id=0)
        c.add_gt([t4[1], t4[2]], "AMBIGUOUS_NAME", "REVIEW", "Dual-use ambiguous name/noun")

        t5 = c.draw_words_line(70, 300, ["Hi", f"{fn2},", "please", "approve", "wire"], ui, block_id=0)
        c.add_gt([t5[1]], "SAFE_FIRST_NAME_ONLY", "SAFE")

    elif cat_idx == 4:
        category = "email_thread"
        c = ScreenCanvas(bg=(250, 251, 253, 255))
        c.rect([40, 30, 1220, 740], fill=(255, 255, 255, 255), outline=(215, 220, 228, 255))
        t1 = c.draw_words_line(70, 65, ["From:", fn1, ln1, email], ui, block_id=0)
        c.add_gt([t1[1], t1[2]], "FULL_NAME", "REDACT")
        c.add_gt([t1[3]], "EMAIL", "REDACT")

        t2 = c.draw_words_line(70, 120, ["Hi", f"{fn1},"], ui, block_id=0)
        c.add_gt([t2[1]], "SAFE_FIRST_NAME_ONLY", "SAFE")

        c.draw_words_line(70, 165, ["Please", "review", "the", "attached", "quarterly", "audit."], ui, block_id=0)

        t3 = c.draw_words_line(70, 225, ["Call", "me", "at", phone], ui, block_id=0)
        c.add_gt([t3[3]], "PHONE_NUMBER", "REDACT")

        t4 = c.draw_words_line(70, 285, ["Best,", init_a, init_b], ui, block_id=0)
        c.add_gt([t4[1], t4[2]], "AMBIGUOUS_NAME", "REVIEW")

    elif cat_idx == 5:
        category = "hr_directory"
        c = ScreenCanvas(bg=(246, 248, 252, 255))
        c.rect([40, 40, 1220, 720], fill=(255, 255, 255, 255), outline=(210, 215, 225, 255))
        c.draw_words_line(70, 65, ["HR", "Employee", "Directory"], bold, block_id=0)
        c.draw_words_line(70, 120, ["Given", "Name", "Family", "Name", "Work", "Email"], bold, block_id=0, custom_gaps={1: 110, 3: 110})

        t1a = c.draw_words_line(70, 165, [fn1], ui, block_id=0)
        t1b = c.draw_words_line(240, 165, [ln1], ui, block_id=1)
        t1c = c.draw_words_line(430, 165, [email], ui, block_id=2)
        c.add_gt([t1a[0]], "FULL_NAME", "REDACT", "Table column paired")
        c.add_gt([t1b[0]], "FULL_NAME", "REDACT", "Table column paired")
        c.add_gt([t1c[0]], "EMAIL", "REDACT")

        t2 = c.draw_words_line(70, 210, [fn2], ui, block_id=0)
        c.draw_words_line(240, 210, ["-"], ui, block_id=1)
        c.add_gt([t2[0]], "SAFE_FIRST_NAME_ONLY", "SAFE", "Table row with empty Family Name")

        t3 = c.draw_words_line(70, 310, [fn3, ln2], ui, block_id=0, custom_gaps={0: 75})
        c.add_gt([t3[0], t3[1]], "AMBIGUOUS_NAME", "REVIEW", "Wide unlabelled gap 75px")

    elif cat_idx == 6:
        category = "issue_tracker"
        c = ScreenCanvas(bg=(243, 245, 248, 255))
        c.rect([50, 50, 500, 340], fill=(255, 255, 255, 255), outline=(205, 212, 222, 255))
        c.draw_words_line(75, 75, ["Ticket", f"ENG-{120+v}", "Status:", "Open"], bold, block_id=0)
        tw1 = c.draw_words_line(75, 130, [fn1], ui, block_id=0)
        tw2 = c.draw_words_line(75, 155, [ln1], ui, block_id=0)
        c.add_gt([tw1[0], tw2[0]], "FULL_NAME", "REDACT", "Line-wrapped container name")

        t_safe = c.draw_words_line(75, 215, [fn2, "commented", "4m", "ago"], ui, block_id=0)
        c.add_gt([t_safe[0]], "SAFE_FIRST_NAME_ONLY", "SAFE")

        t_trunc = c.draw_words_line(75, 265, ["Reviewer:", fn3, "K..."], ui, block_id=0)
        c.add_gt([t_trunc[1], t_trunc[2]], "AMBIGUOUS_NAME", "REVIEW", "Truncated surname")

    elif cat_idx == 7:
        category = "terminal_json"
        c = ScreenCanvas(bg=(24, 28, 36, 255))
        fg = (225, 232, 242, 255)
        c.draw_words_line(50, 45, ["Console", "Payload", "Inspector"], bold, fill=fg, block_id=0)
        t1 = c.draw_words_line(50, 100, ['"first_name"', fn1], mono, fill=fg, block_id=0)
        c.add_gt([t1[1]], "SAFE_FIRST_NAME_ONLY", "SAFE", "Standalone first_name JSON field")

        c.draw_words_line(50, 155, ["Record", "2", "Payload:"], mono, fill=fg, block_id=0)
        t2a = c.draw_words_line(70, 190, ['"first_name"', fn2], mono, fill=fg, block_id=0)
        t2b = c.draw_words_line(70, 220, ['"last_name"', ln1], mono, fill=fg, block_id=0)
        c.add_gt([t2a[1]], "FULL_NAME", "REDACT", "Paired JSON first_name + last_name")
        c.add_gt([t2b[1]], "FULL_NAME", "REDACT", "Paired JSON first_name + last_name")

        t3 = c.draw_words_line(50, 275, ["Authorization:", "Bearer", secret], mono, fill=fg, block_id=0)
        c.add_gt([t3[2]], "API_KEY_SECRET", "REDACT")
        c.draw_words_line(50, 320, ["Build", "Date:", "2026-11-01"], mono, fill=fg, block_id=0)

    elif cat_idx == 8:
        category = "ecommerce_invoice"
        c = ScreenCanvas(bg=(249, 250, 252, 255))
        c.rect([40, 40, 1220, 720], fill=(255, 255, 255, 255), outline=(212, 218, 226, 255))
        c.draw_words_line(70, 65, ["Order", "Billing", "Invoice", f"#INV-{880+v}"], bold, block_id=0)

        t1 = c.draw_words_line(70, 120, ["Bill", "To:", f"{ln1},", fn1], ui, block_id=0)
        c.add_gt([t1[2], t1[3]], "FULL_NAME", "REDACT", "Comma-inverted Last, First")

        t2 = c.draw_words_line(70, 165, ["Shipping:", *street_parts], ui, block_id=0)
        c.add_gt(t2[1:], "STREET_ADDRESS", "REDACT")

        t3 = c.draw_words_line(70, 210, ["Agent:", fn2], ui, block_id=0)
        c.add_gt([t3[1]], "SAFE_FIRST_NAME_ONLY", "SAFE")

        t4 = c.draw_words_line(70, 255, ["Signed:", init_a, init_b], ui, block_id=0)
        c.add_gt([t4[1], t4[2]], "AMBIGUOUS_NAME", "REVIEW")

    else:
        category = "legal_contract"
        c = ScreenCanvas(bg=(250, 250, 248, 255))
        c.rect([40, 40, 1220, 720], fill=(255, 255, 255, 255), outline=(205, 205, 200, 255))
        c.draw_words_line(70, 65, ["Master", "Services", "Agreement", "Section", "4"], bold, block_id=0)

        t1 = c.draw_words_line(70, 120, ["Dear", f"{fn1},"], ui, block_id=0)
        c.add_gt([t1[1]], "SAFE_FIRST_NAME_ONLY", "SAFE")

        t2 = c.draw_words_line(70, 165, ["Signatory:", fn2, ln1], ui, block_id=0)
        c.add_gt([t2[1], t2[2]], "FULL_NAME", "REDACT")

        t3 = c.draw_words_line(70, 210, ["Tax", "ID:", ssn], ui, block_id=0)
        c.add_gt([t3[2]], "SSN_TAX_ID", "REDACT")

        t4 = c.draw_words_line(70, 255, ["Witness:", dual_f, dual_l], ui, block_id=0)
        c.add_gt([t4[1], t4[2]], "AMBIGUOUS_NAME", "REVIEW", "Dual-use witness name")

    record = {
        "id": idx,
        "filename": f"shot_{idx:02d}.png",
        "category": category,
        "width": 1280,
        "height": 800,
        "tokens": c.tokens,
        "ground_truth": c.gt_regions,
    }
    return c.img, record


def generate_dataset(out_dir: Path, save_images: bool = True) -> dict:
    out_dir.mkdir(parents=True, exist_ok=True)
    fonts = _load_fonts()
    records = []
    for idx in range(50):
        img, rec = _render_sample(idx, fonts)
        if save_images:
            img.save(str(out_dir / rec["filename"]), format="PNG")
        records.append(rec)

    summary = {
        "num_screenshots": len(records),
        "total_tokens": sum(len(r["tokens"]) for r in records),
        "total_gt_redact": sum(1 for r in records for g in r["ground_truth"] if g["action"] == "REDACT"),
        "total_gt_review": sum(1 for r in records for g in r["ground_truth"] if g["action"] == "REVIEW"),
        "total_gt_safe_first_name": sum(1 for r in records for g in r["ground_truth"] if g["action"] == "SAFE"),
        "screenshots": records,
    }
    (out_dir / "ground_truth.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    return summary


if __name__ == "__main__":
    root = Path(__file__).resolve().parents[1]
    ds = generate_dataset(root / "benchmarks" / "dataset_50", save_images=True)
    print(
        f"Generated {ds['num_screenshots']} held-out screenshots: "
        f"REDACT={ds['total_gt_redact']}, REVIEW={ds['total_gt_review']}, "
        f"SAFE_FIRST_NAME_ONLY={ds['total_gt_safe_first_name']}"
    )
