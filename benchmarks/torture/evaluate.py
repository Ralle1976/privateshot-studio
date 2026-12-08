"""Builds the bench harness and judges one torture run (see presentation_30_torture_suite.py)."""

from __future__ import annotations

import subprocess
import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

from src.pipeline.text_compare import vergleichsnorm

from .scene import FONTS, TortureScene

try:  # imported as `benchmarks.torture.evaluate` (the suite does it that way) ...
    from ..binary_spawn import pruefe
except ImportError:  # ... or with benchmarks/ on sys.path
    from binary_spawn import pruefe

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT / "build" / "bench_30"
# The one bench binary. This suite used to compile its own copy and link it against
# build/*.obj, so a stale redaction_ops.obj was measured as today's product.
EXE = ROOT / "build" / "bench" / "bench_eval.exe"


def engine_bereit() -> Path:
    """The shared bench binary, rebuilt through the one builder when the shared rule says it is stale.

    The question is the same one `testkorpus/seiten.py` asks: the plan in
    `binary_freshness.py`, not a second copy of the build flags.
    """
    if pruefe(EXE, ROOT):
        subprocess.run([sys.executable, str(ROOT / "benchmarks" / "build_bench.py")], cwd=ROOT, check=True)
    return EXE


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
