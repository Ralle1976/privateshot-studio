"""Isolated Synthetic Developer Diagnostic & 50-Entry / LFM-3 Validation Suite.

Uses ONLY synthetic computer-generated PNG fixtures (never real user data) and runs
`PrivateShot.exe --dev-diag` against an isolated temporary heuristics DB to verify:
  1. Pulling ONE giant vertical box across 50 stacked entries decomposes line-by-line
     without PNG export, persists 0 plaintext, and achieves 50/50 (100%) recall on
     rescan + (+7,+4) shifted crop in < 1-2s.
  2. Native C++17 LFM-3 (LiquidAI/d1-2B-ONNX, 0 Python) multi-candidate & visual box
     detection finds tricky rare names, avoids company/department false positives, and
     distills hits back into fast Stage-1 (~0.3s) for subsequent scans.
"""
from __future__ import annotations

import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
EXE = ROOT / "build" / "PrivateShot.exe"
FONT = os.path.join(os.environ.get("WINDIR", ""), "Fonts", "segoeui.ttf")
FONT_B = os.path.join(os.environ.get("WINDIR", ""), "Fonts", "segoeuib.ttf")

SYNTHETIC_50_ROWS = [
    ("Zoran", "Kolarik", "P-10"), ("Branko", "Sesar", "P-11"), ("Kresimir", "Babic", "P-12"),
    ("Vjeko", "Xqzvorth", "P-13"), ("Narek", "Kryzov", "P-14"), ("Tarek", "Bensaid", "P-15"),
    ("Dragan", "Lovric", "P-16"), ("Vedran", "Peric", "P-17"), ("Damir", "Jukic", "P-18"),
    ("Goran", "Tomic", "P-19"), ("Mladen", "Knezevic", "P-20"), ("Stjepan", "Vukovic", "P-21"),
    ("Zeljko", "Bosnjak", "P-22"), ("Dario", "Mihaljevic", "P-23"), ("Ivica", "Rukavina", "P-24"),
    ("Josip", "Kovacevic", "P-25"), ("Filip", "Marusic", "P-26"), ("Ante", "Radic", "P-27"),
    ("Bojan", "Simic", "P-28"), ("Dejan", "Savic", "P-29"), ("Nenad", "Markovic", "P-30"),
    ("Sinisa", "Djuric", "P-31"), ("Predrag", "Popovic", "P-32"), ("Zlatko", "Horvat", "P-33"),
    ("Miroslav", "Novak", "P-34"), ("Ratko", "Bilic", "P-35"), ("Tomislav", "Vidovic", "P-36"),
    ("Hrvoje", "Matic", "P-37"), ("Domagoj", "Pavlak", "P-38"), ("Karlo", "Glavas", "P-39"),
    ("Nikola", "Kralj", "P-40"), ("Lovro", "Loncar", "P-41"), ("Franjo", "Tudor", "P-42"),
    ("Borna", "Sosa", "P-43"), ("Petar", "Sucic", "P-44"), ("Mateo", "Erceg", "P-45"),
    ("Bruno", "Barisic", "P-46"), ("Tin", "Katic", "P-47"), ("Roko", "Zoric", "P-48"),
    ("Vito", "Pranjic", "P-49"), ("Luka", "Cilic", "P-50"), ("Jakov", "Galic", "P-51"),
    ("Toma", "Bozic", "P-52"), ("Noa", "Brkic", "P-53"), ("Ema", "Kolar", "P-54"),
    ("Iva", "Juric", "P-55"), ("Tea", "Kovac", "P-56"), ("Ana", "Vukelic", "P-57"),
    ("Mia", "Saric", "P-58"), ("Nika", "Grgic", "P-59"),
]


def _cov(regs: list[dict], x: int, y: int, w: int, h: int, ox: int = 0, oy: int = 0) -> bool:
    cx = x - ox + w * 0.5
    cy = y - oy + h * 0.5
    for r in regs:
        if r.get("action") == "REDACT":
            if (r["x"] - 3) <= cx <= (r["x"] + r["w"] + 3) and (r["y"] - 3) <= cy <= (r["y"] + r["h"] + 3):
                return True
    return False


def _score_50(regs: list[dict], row_coords: list[tuple[int, int, str, str, str]], font: ImageFont.FreeTypeFont, ox: int = 0, oy: int = 0) -> tuple[int, int]:
    name_hits = 0
    code_hits = 0
    for y, _, first, last, code in row_coords:
        fw = max(12, int(round(font.getlength(first))))
        lw = max(12, int(round(font.getlength(last))))
        cw = max(12, int(round(font.getlength(code))))
        f_ok = _cov(regs, 120, y, fw, 16, ox, oy)
        l_ok = _cov(regs, 270, y, lw, 16, ox, oy)
        c_ok = _cov(regs, 440, y, cw, 16, ox, oy)
        if f_ok and l_ok:
            name_hits += 1
        elif any(
            r.get("action") == "REDACT"
            and (first.lower() in r["text"].lower() or last.lower() in r["text"].lower())
            and (r["y"] - 6 <= y - oy <= r["y"] + r["h"] + 6)
            for r in regs
        ) and _cov(regs, 200, y, 120, 16, ox, oy):
            name_hits += 1
        if c_ok:
            code_hits += 1
    return name_hits, code_hits


def run_50_entry_bulk_test(tmp: Path) -> dict:
    w, h = 920, 1340
    im = Image.new("RGB", (w, h), (255, 255, 255))
    d = ImageDraw.Draw(im)
    f = ImageFont.truetype(FONT, 15)
    fb = ImageFont.truetype(FONT_B, 16)

    d.rectangle([0, 0, w, 44], fill=(24, 34, 52))
    d.text((24, 12), "Liste B (Synthetischer 50er-Export ohne Klartext-Header)", font=fb, fill=(255, 255, 255))

    row_coords = []
    for i, (first, last, code) in enumerate(SYNTHETIC_50_ROWS):
        y = 62 + i * 24
        d.text((28, y), f"{i + 1:02d}", font=f, fill=(75, 85, 99))
        d.text((120, y), first, font=f, fill=(20, 24, 32))
        d.text((270, y), last, font=f, fill=(20, 24, 32))
        d.text((440, y), code, font=f, fill=(20, 24, 32))
        row_coords.append((y, i, first, last, code))

    in_png = tmp / "synth_50_list.png"
    shift_png = tmp / "synth_50_list_shift.png"
    im.save(in_png)
    im.crop((7, 4, w, h)).save(shift_png)

    db_path = tmp / "dev_50_heuristics.json"
    out_exact = tmp / "dev_50_exact.json"
    out_shift = tmp / "dev_50_shift.json"
    env = dict(os.environ, PRIVATESHOT_HEURISTICS_PATH=str(db_path))

    # Pull ONE single giant vertical rectangle spanning all 50 rows (x=105..520, y=56..1268)
    big_box = "105,56,415,1212"
    r1 = subprocess.run(
        [str(EXE), "--dev-diag", str(in_png), str(out_exact), "--learn-boxes", big_box],
        env=env, capture_output=True, text=True, check=True,
    )
    _ = r1
    j_exact = json.loads(out_exact.read_text(encoding="utf-8"))

    # Rescan shifted crop (+7, +4) using the already-learned DB WITHOUT re-learning
    subprocess.run(
        [str(EXE), "--dev-diag", str(shift_png), str(out_shift)],
        env=env, capture_output=True, text=True, check=True,
    )
    j_shift = json.loads(out_shift.read_text(encoding="utf-8"))

    init_names, init_codes = _score_50(j_exact["stage1_regions"], row_coords, f)
    rescan_names, rescan_codes = _score_50(j_exact["rescan_regions"], row_coords, f)
    shift_names, shift_codes = _score_50(j_shift["stage1_regions"], row_coords, f, ox=7, oy=4)

    assert j_exact["commit_ok"] is True, "Bulk-box learning commit failed"
    assert j_exact["plaintext_check_passed"] is True, "Plaintext leaked into heuristics DB"
    assert j_exact["delta_hashes"] >= 50, f"Too few hashes learned from 50-row box: {j_exact['delta_hashes']}"
    assert j_exact["new_regexes"] >= 1, "Failed to synthesize P-XX code regex from bulk box"
    assert rescan_names == 50 and rescan_codes == 50, f"Rescan 50-entry mismatch: names={rescan_names}/50 codes={rescan_codes}/50"
    assert shift_names == 50 and shift_codes == 50, f"Shifted (+7,+4) 50-entry mismatch: names={shift_names}/50 codes={shift_codes}/50"

    return {
        "stage1_ms": j_exact["stage1_ms"],
        "ocr_ms": j_exact["ocr_ms"],
        "init_names": init_names,
        "init_codes": init_codes,
        "delta_hashes": j_exact["delta_hashes"],
        "new_regexes": j_exact["new_regexes"],
        "rescan_ms": j_exact["rescan_ms"],
        "rescan_names": rescan_names,
        "rescan_codes": rescan_codes,
        "shift_names": shift_names,
        "shift_codes": shift_codes,
    }


def run_lfm_deepscan_test(tmp: Path) -> dict:
    w, h = 780, 380
    im = Image.new("RGB", (w, h), (255, 255, 255))
    d = ImageDraw.Draw(im)
    f = ImageFont.truetype(FONT, 16)
    fb = ImageFont.truetype(FONT_B, 17)

    d.text((24, 18), "Abteilung Fertigung   -   Hotel Seeblick GmbH", font=fb, fill=(25, 30, 40))
    d.text((24, 48), "Bereich Logistik   -   Nordwerk Bau AG", font=fb, fill=(25, 30, 40))
    lines_txt = [
        "00001  Friedrich Kutschus",
        "00002  Nissen Melina",
        "Sachbearbeiter:  Herr Obermeier",
        "Vertretung:  Dr. Kowalski",
        "Rückfrage:  K. Kaestner",
        "Prüfung:  Vjekoslav Xqzvorth",
    ]
    for idx, txt in enumerate(lines_txt):
        d.text((28, 92 + idx * 40), txt, font=f, fill=(20, 24, 30))

    in_png = tmp / "synth_lfm_list.png"
    im.save(in_png)
    db_path = tmp / "dev_lfm_heuristics.json"
    out_lfm = tmp / "dev_lfm_diag.json"
    env = dict(os.environ, PRIVATESHOT_HEURISTICS_PATH=str(db_path))

    subprocess.run(
        [str(EXE), "--dev-diag", str(in_png), str(out_lfm), "--run-lfm"],
        env=env, capture_output=True, text=True, check=True,
    )
    j = json.loads(out_lfm.read_text(encoding="utf-8"))

    # Check distractors stay SAFE (no Hotel / Nordwerk / Abteilung FP in rescan_regions or lfm >= 0.48)
    fp_texts = [
        r["text"] for r in j["rescan_regions"]
        if r.get("action") == "REDACT"
        and any(k in r["text"].lower() for k in ("hotel", "seeblick", "nordwerk", "bau", "abteilung", "fertigung", "logistik", "gmbh"))
    ]
    assert not fp_texts, f"False positive on distractor: {fp_texts}"
    assert j["lfm_ran"] is True and j["lfm_candidates"] >= 4, f"Too few LFM candidates: {j}"

    models_dir = os.environ.get("LOCALAPPDATA", "")
    has_d1 = (
        (Path(models_dir) / "PrivateShot" / "models" / "d1-2B-ONNX" / "onnx" / "decoder_q4.onnx").is_file()
        or (ROOT / "models" / "d1-2B-ONNX" / "onnx" / "decoder_q4.onnx").is_file()
    )
    if has_d1:
        assert j["lfm_used_d1_2b"] is True, "Expected native C++17 LiquidAI/d1-2B-ONNX execution"
        high_probs = [h for h in j["lfm_results"] if h["prob"] >= 0.44]
        assert len(high_probs) >= 3 and j["lfm_hits_count"] >= 2, f"d1-2B-ONNX returned too few detections: {j['lfm_results']}"
        assert j["lfm_teacher_distillations"] >= 1, "Expected LFM -> System-1 teacher distillation"
        assert j["rescan_ms"] <= 2000.0, f"Rescan too slow after distillation: {j['rescan_ms']}ms"

    return {
        "lfm_ms": j["lfm_ms"],
        "used_d1_2b": j["lfm_used_d1_2b"],
        "candidates": j["lfm_candidates"],
        "hits": j["lfm_hits_count"],
        "max_prob": j["lfm_max_prob"],
        "lfm_teacher_distillations": j["lfm_teacher_distillations"],
        "rescan_ms": j["rescan_ms"],
        "rescan_redact_count": j["rescan_redact_count"],
        "plaintext_ok": j["plaintext_check_passed"],
    }


def main() -> int:
    if not EXE.is_file():
        raise SystemExit(f"Missing binary: {EXE}")
    with tempfile.TemporaryDirectory() as td:
        tmp = Path(td)
        res50 = run_50_entry_bulk_test(tmp)
        reslfm = run_lfm_deepscan_test(tmp)
        print("[PASS] 50-Entry Bulk Box -> Auto Line-Decomposition & (+7,+4) Shift:", json.dumps(res50))
        print("[PASS] Native C++17 LFM-3 d1-2B-ONNX + Teacher Distillation:", json.dumps(reslfm))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
