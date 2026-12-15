"""The verdict over one box of an export follows pixel ownership.

The export burns its boxes one after another; where a later box covers an earlier one, the
covered pixels carry the later box's effect. `VerifyBurnedBoxes` judges every box over the
pixels it still owns: a box covered at an edge is no longer refused for the edge, and a box
whose own pixels are broken still is. The proof runs in the driver - mode `owncheck`, over
overlapping and tampered boxes of every style - and once over a real export, the way the
Studio leak gate reads it.
"""

from __future__ import annotations

import json
import subprocess
from pathlib import Path

import pytest
from PIL import Image

from tests.test_native_fixes import BENCH_EXE, REPO_ROOT

# What the driver proves, by name: a list that quietly lost a check fails here.
PRUEFUNGEN = {
    "a covered box passes",
    "the pixelate box owns its left half",
    "the blackout box owns all but the box inside it",
    "the last box owns everything it covers",
    "a broken pixel of the pixelate box refuses that box alone",
    "the same pixel refuses the box that owns it, not the one it was taken from",
    "a box another one burned over completely passes and owns nothing",
    "a box alone passes the single-box signature",
    "a box alone is still refused for a broken pixel",
    "the edge to the box that covers it is not the blur box's contrast",
    "contrast between two pixels of the blur box refuses it",
    "the smartfill box passes beside its covering box",
    "a pixel off the fill colour refuses the smartfill box",
}


def _lauf(jobs: Path) -> subprocess.CompletedProcess[str]:
    if not BENCH_EXE.is_file():
        pytest.skip(f"{BENCH_EXE} not built")
    return subprocess.run([str(BENCH_EXE), str(jobs)], cwd=str(REPO_ROOT), capture_output=True, text=True,
                          encoding="utf-8", timeout=120, check=False)


def test_owncheck_besteht_alle_pruefungen(tmp_path: Path) -> None:
    """The driver's own proof: every check passes and every check is still there."""
    out = tmp_path / "owncheck.json"
    jobs = tmp_path / "jobs.tsv"
    jobs.write_text(f"owncheck\t-\t{out}\n", encoding="utf-8")
    res = _lauf(jobs)
    assert res.returncode == 0, res.stderr
    bericht = json.loads(out.read_text(encoding="utf-8"))
    assert bericht["ok"] is True, [c for c in bericht["checks"] if not c["ok"]]
    assert {c["name"] for c in bericht["checks"]} == PRUEFUNGEN


def test_ueberdeckte_box_wird_ueber_ihre_eigenen_pixel_gerichtet(tmp_path: Path) -> None:
    """A PIXELATE box and a BLACKOUT box over its right half: the first passes and owns
    half of itself, the second passes and owns all of itself. Judged alone, the first was
    refused for the edge ('pixelate block is not constant') - the second box's doing."""
    quelle, ausgabe = tmp_path / "quelle.png", tmp_path / "export.png"
    with Image.new("RGBA", (60, 40), (255, 255, 255, 255)) as blatt:
        blatt.save(quelle)
    (tmp_path / "export.png.regions").write_text(
        "10 5 20 20 MANUAL_REDACTION PIXELATE\n20 5 20 20 MANUAL_REDACTION BLACKOUT\n", encoding="ascii", newline="\n")
    jobs = tmp_path / "jobs.tsv"
    jobs.write_text(f"export\t{quelle}\t{ausgabe}\n", encoding="utf-8")
    res = _lauf(jobs)
    assert res.returncode == 0, res.stderr
    boxen = json.loads((tmp_path / "export.png.json").read_text(encoding="utf-8"))["boxes"]
    assert [(b["style"], b["verify"], b["why"]) for b in boxen] == [("PIXELATE", True, ""), ("BLACKOUT", True, "")]
    assert boxen[0]["owned"] == pytest.approx(0.5)
    assert boxen[1]["owned"] == pytest.approx(1.0)
