"""The proof sheet of the opt-in IP protection layer, on the product's own call: the picture is
recognised, and its tokens are classified right after that without the picture
(benchmarks/ip_proof_scene.py). The rules the sheet exercises are tested piece by piece in
test_ip_piece_joining.py; this file measures what they reach.

All addresses are RFC 5737 / RFC 3849 documentation literals.
"""

from __future__ import annotations

import json
import os
import subprocess
import sys
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parent.parent
BENCH_EXE = REPO_ROOT / "build" / "bench" / "bench_eval.exe"
IP_LAYER = 64
ALL_LAYERS = 63
IP_ON = ALL_LAYERS | IP_LAYER


def _ohne_bild(tmp: Path, tsv: Path) -> dict:
    """The tokens of the first recognition, classified without any picture: what the string rules
    alone read (tok@), without a second reading."""
    jobs = tmp / "zeichen_jobs.tsv"
    ziel = tmp / "zeichen.json"
    jobs.write_text(f"tok@{IP_ON}\t{tsv}\t{ziel}\n", encoding="utf-8")
    res = subprocess.run(
        [str(BENCH_EXE), str(jobs)],
        cwd=str(REPO_ROOT),
        capture_output=True,
        text=True,
        encoding="utf-8",
        timeout=120,
        check=False,
    )
    assert res.returncode == 0, f"bench_eval failed ({res.returncode}): {res.stderr}"
    return json.loads(ziel.read_text(encoding="utf-8"))


@pytest.fixture(scope="module")
def szene(tmp_path_factory: pytest.TempPathFactory) -> dict[int, dict]:
    pytest.importorskip("PIL")
    pytest.importorskip("numpy")
    if not BENCH_EXE.is_file():
        pytest.skip(f"{BENCH_EXE} not built")
    if not (Path(os.environ.get("WINDIR", "")) / "Fonts" / "CascadiaMono.ttf").is_file():
        pytest.skip("Cascadia Mono not installed")
    sys.path.insert(0, str(REPO_ROOT / "benchmarks"))
    import ip_proof_scene as beweis

    beweis.OUT = tmp_path_factory.mktemp("ip_proof")
    tmp = tmp_path_factory.mktemp("ip_proof_zeichen")
    laeufe: dict[int, dict] = {}
    for massstab in (1, 2):
        lauf = beweis.messe(BENCH_EXE, massstab)
        bericht = json.loads((beweis.OUT / f"{massstab}x_produkt.json").read_text(encoding="utf-8"))
        tsv = tmp / f"{massstab}x_stuecke.tsv"
        tsv.write_text(
            "".join(f"{x}\t{y}\t{w}\t{h}\t{line}\t{block}\t{text}\n" for x, y, w, h, line, block, text in bericht["tokens"]),
            encoding="utf-8",
        )
        lauf["nur_zeichen"] = _ohne_bild(tmp, tsv)
        laeufe[massstab] = lauf
    return laeufe


def test_layer_off_and_the_decoys(szene: dict[int, dict]) -> None:
    for massstab, lauf in szene.items():
        assert lauf["ip_regionen_aus"] == 0, (massstab, lauf["fremd_ueber_adressen_aus"])
        assert lauf["deko_von_ip"] == [], (massstab, lauf["deko_von_ip"])


def test_refresh_without_the_picture_keeps_the_regions(szene: dict[int, dict]) -> None:
    for massstab, lauf in szene.items():
        assert lauf["auffrischung_gleich"] is True, massstab
        assert lauf["ip_regionen_auffrischung"] == lauf["ip_regionen_an"], massstab


def test_product_call_reaches_at_least_the_string_rules(szene: dict[int, dict]) -> None:
    """What the string rules read out of the first recognition's tokens alone, without any picture,
    the product's call must reach too; what only the second reading reaches comes on top."""
    from ip_proof_scene import DECKUNG, deckung, ip_regionen

    for massstab, lauf in szene.items():
        regionen = ip_regionen(lauf["nur_zeichen"])
        adressen = [e for e in lauf["eintraege"] if e["art"] == "adresse"]
        erreicht = {e["id"] for e in adressen if e["erreicht"]}
        nur_zeichen = {e["id"] for e in adressen if min(deckung(regionen, k) for k in e["kaesten"]) >= DECKUNG}
        assert nur_zeichen <= erreicht, (massstab, sorted(nur_zeichen - erreicht))
