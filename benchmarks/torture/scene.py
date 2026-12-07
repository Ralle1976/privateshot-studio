"""The canvas of the torture suite: fonts, the labelled word list, the two degradations."""

from __future__ import annotations

import io
import os
import re

from PIL import Image, ImageDraw, ImageFont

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
