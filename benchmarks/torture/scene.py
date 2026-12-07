"""The canvas of the torture suite: fonts, the labelled word list, the two degradations."""

from __future__ import annotations

import io
import os
import re
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

FONTS = {
    "segoe": (os.path.join(os.environ.get("WINDIR", ""), "Fonts", "segoeui.ttf"), os.path.join(os.environ.get("WINDIR", ""), "Fonts", "segoeuib.ttf")),
    "tahoma": (os.path.join(os.environ.get("WINDIR", ""), "Fonts", "tahoma.ttf"), os.path.join(os.environ.get("WINDIR", ""), "Fonts", "tahomabd.ttf")),
    "arial": (os.path.join(os.environ.get("WINDIR", ""), "Fonts", "arial.ttf"), os.path.join(os.environ.get("WINDIR", ""), "Fonts", "arialbd.ttf")),
    "calibri": (os.path.join(os.environ.get("WINDIR", ""), "Fonts", "calibrib.ttf"), os.path.join(os.environ.get("WINDIR", ""), "Fonts", "calibrib.ttf")),
    "consolas": (os.path.join(os.environ.get("WINDIR", ""), "Fonts", "consola.ttf"), os.path.join(os.environ.get("WINDIR", ""), "Fonts", "consolab.ttf")),
    "verdana": (os.path.join(os.environ.get("WINDIR", ""), "Fonts", "verdana.ttf"), os.path.join(os.environ.get("WINDIR", ""), "Fonts", "verdanab.ttf")),
}


def _font_fallbacks() -> dict[str, tuple[str, str]]:
    """The Windows fonts, or metric-similar open stand-ins off Windows.

    Without this the torture suite only exists on Windows: every other machine
    died with `OSError: cannot open resource` on the first scene, and the
    three gate tests that read these scenes failed with it. The corpus already
    solved the same problem (`benchmarks/testkorpus/gdi.py`); the stand-ins are
    the same ones, in the same order.
    """
    if os.name == "nt":
        return FONTS
    ordnung = [
        Path(os.environ.get("WINDIR", "")) / "Fonts",
        Path("/usr/share/fonts/truetype/dejavu"),
        Path("/usr/share/fonts/truetype/liberation"),
        Path("/usr/share/fonts/truetype/crosextra"),
        Path("/usr/share/fonts"),
    ]
    # Windows family -> the files that may stand in for it, regular and bold.
    dateien = {
        "segoe": (["segoeui.ttf", "DejaVuSans.ttf", "LiberationSans-Regular.ttf"],
                  ["segoeuib.ttf", "DejaVuSans-Bold.ttf", "LiberationSans-Bold.ttf"]),
        "tahoma": (["tahoma.ttf", "DejaVuSans.ttf", "LiberationSans-Regular.ttf"],
                   ["tahomabd.ttf", "DejaVuSans-Bold.ttf", "LiberationSans-Bold.ttf"]),
        "arial": (["arial.ttf", "LiberationSans-Regular.ttf", "DejaVuSans.ttf"],
                  ["arialbd.ttf", "LiberationSans-Bold.ttf", "DejaVuSans-Bold.ttf"]),
        "calibri": (["calibri.ttf", "Carlito-Regular.ttf", "DejaVuSans.ttf", "LiberationSans-Regular.ttf"],
                    ["calibrib.ttf", "Carlito-Bold.ttf", "DejaVuSans-Bold.ttf", "LiberationSans-Bold.ttf"]),
        "consolas": (["consola.ttf", "LiberationMono-Regular.ttf", "DejaVuSansMono.ttf"],
                     ["consolab.ttf", "LiberationMono-Bold.ttf", "DejaVuSansMono-Bold.ttf"]),
        "verdana": (["verdana.ttf", "DejaVuSans.ttf", "LiberationSans-Regular.ttf"],
                    ["verdanab.ttf", "DejaVuSans-Bold.ttf", "LiberationSans-Bold.ttf"]),
    }

    def _suche(kandidaten: list[str]) -> str:
        for name in kandidaten:
            for ordner in ordnung:
                pfad = ordner / name
                if pfad.is_file():
                    return str(pfad)
        raise RuntimeError(
            f"Keine Schriftdatei für {kandidaten[0]} gefunden - "
            "Paket fonts-dejavu-core installieren oder auf Windows ausführen."
        )

    return {
        familie: (_suche(dateien[familie][0]), _suche(dateien[familie][1]))
        for familie in dateien
    }


FONTS = _font_fallbacks()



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
