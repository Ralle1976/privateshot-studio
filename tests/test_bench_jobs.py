"""The job file of bench_eval.exe: what the driver makes of it.

A mode it does not know is refused, not guessed. The export mode burns what the
sidecar of its output names - through the same `RenderFinalStudioExport` the product
runs - exactly that region, in the style the sidecar spells. A job list it cannot
read, or a region line without its type and its style, ends the run with 2 and
writes no export: the look of a clean run over nothing is the one outcome a gate
must never get.
"""

from __future__ import annotations

import json
import subprocess
from pathlib import Path

import pytest
from PIL import Image

from tests.test_native_fixes import BENCH_EXE, REPO_ROOT

WEISS, SCHWARZ = (255, 255, 255, 255), (0, 0, 0, 255)
TINTE = (25, 25, 25, 255)
STILE = ("BLACKOUT", "PIXELATE", "BLUR", "smartfill")
BERICHT = {"ok": True, "w": 40, "h": 30, "out_w": 40, "out_h": 30,
           "boxes": [{"x": 5, "y": 5, "w": 10, "h": 10, "style": "BLACKOUT", "verify": True, "why": "", "owned": 1}]}


def _lauf(jobs: Path) -> subprocess.CompletedProcess[str]:
    if not BENCH_EXE.is_file():
        pytest.skip(f"{BENCH_EXE} not built")
    return subprocess.run([str(BENCH_EXE), str(jobs)], cwd=str(REPO_ROOT), capture_output=True, text=True,
                          encoding="utf-8", timeout=120, check=False)


def _export(tmp_path: Path, region: str, mit_balken: bool = False,
            bild: Image.Image | None = None) -> tuple[Path, Path, subprocess.CompletedProcess]:
    """One export job: the source, the output, the run.

    Without `bild` the source is a white picture of 40 x 30; with `mit_balken` a black
    bar lies inside the region at (5, 5): ink a blur and a pixelate need, or they would
    turn white into white.
    """
    quelle, ausgabe = tmp_path / "quelle.png", tmp_path / "export.png"
    if bild is None:
        with Image.new("RGBA", (40, 30), WEISS) as blatt:
            if mit_balken:
                blatt.paste(SCHWARZ, (7, 8, 14, 12))
            blatt.save(quelle)
    else:
        bild.save(quelle)
    (tmp_path / "export.png.regions").write_text(region, encoding="ascii", newline="\n")
    jobs = tmp_path / "jobs.tsv"
    jobs.write_text(f"export\t{quelle}\t{ausgabe}\n", encoding="utf-8")
    return quelle, ausgabe, _lauf(jobs)


def test_unknown_job_mode_is_skipped(tmp_path: Path) -> None:
    """The layer mask belongs to 'tok' alone. Measured before the guard, a job written as
    'img@63' fell through to the token reader: with a real image behind it the process
    died (0xC0000409), with a missing one it wrote an empty result file that looked
    like a clean run."""
    jobs = tmp_path / "jobs.tsv"
    out = tmp_path / "never.json"
    # 'img@<mask>' became a real mode with the image proof of the IP layer; a mask on any
    # other word is still no mode.
    jobs.write_text(f"pic@63\t{tmp_path / 'scene.png'}\t{out}\n", encoding="utf-8")
    res = _lauf(jobs)
    assert res.returncode == 0, res.stderr
    assert "unknown mode 'pic@63'" in res.stderr
    assert not out.exists()


def test_known_modes_still_run(tmp_path: Path) -> None:
    """The guard must not eat a mode the header of bench_eval.cpp names."""
    tsv = tmp_path / "tok.tsv"
    tsv.write_text("40\t40\t60\t14\t0\t0\tAnna\n", encoding="utf-8")
    specs = [f"{mode}\t{tsv}" for mode in ("tok", "tok@63", "tok@0@127", "need", "s1dump_tok")]
    jobs = tmp_path / "jobs.tsv"
    lines, outs = [], []
    for i, spec in enumerate(specs):
        out = tmp_path / f"out{i}.json"
        lines.append(f"{spec}\t{out}\n")
        outs.append(out)
    jobs.write_text("".join(lines), encoding="utf-8")
    res = _lauf(jobs)
    assert res.returncode == 0, res.stderr
    assert "unknown mode" not in res.stderr
    assert all(out.is_file() for out in outs), res.stderr


def test_export_brennt_genau_seine_region(tmp_path: Path) -> None:
    """One BLACKOUT region of 10 x 10 at (5, 5): opaque black there, the source everywhere
    else, and a report that names the box and confirms the burn."""
    quelle, ausgabe, res = _export(tmp_path, "5 5 10 10 MANUAL_REDACTION BLACKOUT\n")
    assert res.returncode == 0, res.stderr
    with Image.open(quelle) as q, Image.open(ausgabe) as a:
        assert a.size == q.size == (40, 30)
        quelle_px, export_px = q.convert("RGBA").load(), a.convert("RGBA").load()
    assert {export_px[x, y] for x in range(5, 15) for y in range(5, 15)} == {SCHWARZ}
    assert all(export_px[x, y] == quelle_px[x, y]
               for x in range(40) for y in range(30) if not (5 <= x < 15 and 5 <= y < 15))
    assert json.loads((tmp_path / "export.png.json").read_text(encoding="utf-8")) == BERICHT


@pytest.mark.parametrize("stil", STILE)
def test_stil_brennt_nur_seine_region(stil: str, tmp_path: Path) -> None:
    """Every style of the editor, spelled as its token: the ink of the box is gone the
    style's own way, and the picture outside the box is the source, pixel for pixel."""
    quelle, ausgabe, res = _export(tmp_path, f"5 5 10 10 MANUAL_REDACTION {stil}\n", mit_balken=True)
    assert res.returncode == 0, res.stderr
    with Image.open(quelle) as q, Image.open(ausgabe) as a:
        quelle_px, export_px = q.convert("RGBA").load(), a.convert("RGBA").load()
    kasten = [export_px[x, y] for x in range(5, 15) for y in range(5, 15)]
    if stil == "BLACKOUT":
        assert set(kasten) == {SCHWARZ}
    else:
        # The bar is no longer solid black: smeared, averaged into blocks, or filled over.
        assert {export_px[x, y] for x in range(7, 14) for y in range(8, 12)} != {SCHWARZ}
    assert all(export_px[x, y] == quelle_px[x, y]
               for x in range(40) for y in range(30) if not (5 <= x < 15 and 5 <= y < 15))
    bericht = json.loads((tmp_path / "export.png.json").read_text(encoding="utf-8"))
    assert [b["style"] for b in bericht["boxes"]] == [stil]


def test_blur_einer_hohen_box_verwischt_die_balken(tmp_path: Path) -> None:
    """The default blur radius grows with the height of its box.

    Bars of 8 px every 32 px in a box of 58 px - the height of the box the 44 px name
    of a slide is burned in. At the fixed radius of 6 the blur left the rhythm of the
    bars standing, 119 grey levels from crest to trough, and the verifier of the
    burn refused the box. Through the real export the bars now leave a ripple of a few
    grey levels and the verifier passes.
    """
    x, y, w, h = 20, 20, 200, 58
    with Image.new("RGBA", (240, 100), WEISS) as bild:
        for bx in range(x + 14, x + w - 21, 32):
            bild.paste(TINTE, (bx, y + 7, bx + 8, y + h - 7))
        _quelle, ausgabe, res = _export(tmp_path, f"{x} {y} {w} {h} MANUAL_REDACTION BLUR\n", bild=bild)
    assert res.returncode == 0, res.stderr
    with Image.open(ausgabe) as a:
        grau = a.convert("L").load()
    zeile = [grau[i, y + h // 2] for i in range(x + 40, x + w - 40)]
    assert max(zeile) - min(zeile) <= 23, f"the rhythm of the bars is still in the blur: {max(zeile) - min(zeile)} grey levels"
    bericht = json.loads((tmp_path / "export.png.json").read_text(encoding="utf-8"))
    assert [(b["verify"], b["why"]) for b in bericht["boxes"]] == [(True, "")]


def test_unlesbare_jobliste_ist_kein_sauberer_lauf(tmp_path: Path) -> None:
    """No job list at all: the driver says so and leaves with 2, instead of ending
    with 0 over no job."""
    res = _lauf(tmp_path / "fehlt.tsv")
    assert res.returncode == 2
    assert "job list unreadable" in res.stderr


def test_regionenzeile_ohne_typ_und_stil_ist_verweigert(tmp_path: Path) -> None:
    """A sidecar line without its data type and its style is not skipped: the run ends
    with 2 and no export is written."""
    _quelle, ausgabe, res = _export(tmp_path, "5 5 10 10 MANUAL_REDACTION\n")
    assert res.returncode == 2
    assert "region file invalid: line 1: expected data_type and style" in res.stderr
    assert not ausgabe.exists()
