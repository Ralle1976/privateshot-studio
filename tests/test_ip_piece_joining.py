"""Pieces of one literal that the text recognition printed apart: the token joining of the opt-in
IP protection layer.

The recognition cuts '192.0.2.5(Preferred)' into '192.', '@.', '2' and '.5(Preferred)', and prints
the rest of a literal behind the end of its line ('... admin@198.51.100.' / '7 ...'). With the
layer on, the engine reads such pieces as one word (IpPiecesKind in src/native/ip_detect.cpp,
ip_pieces_kind() in its Python twin), joins them over a space and over a line end only behind a
piece that starts a literal, and reads a stretch it could not read once more, alone and magnified.
That second reading needs the picture: the recognition keeps it until the first classification of
exactly those tokens, and its verdicts stand in for it from then on. What the rules reach on the
proof sheet of the layer is measured in test_ip_proof_scene.py.

All addresses are RFC 5737 / RFC 3849 documentation literals.
"""

from __future__ import annotations

import json
import subprocess
from pathlib import Path

import pytest

from src.pipeline.ip_literals import (
    IP_FAR,
    IP_SPACE,
    IP_TOUCH,
    ip_address_kind,
    ip_cut,
    ip_joined_runs,
    ip_piece,
    ip_piece_starts_literal,
    ip_pieces_kind,
    ip_token_kind,
)
from src.pipeline.pii_patterns import clean_word

REPO_ROOT = Path(__file__).resolve().parent.parent
BENCH_EXE = REPO_ROOT / "build" / "bench" / "bench_eval.exe"
IP_LAYER = 64
ALL_LAYERS = 63
IP_ON = ALL_LAYERS | IP_LAYER

# What lies between two tokens of a 9 px print, in pixels: nothing wider than a sign's breadth
# (pieces of one word), a space, and more than a space reaches.
ABSTAND = {IP_TOUCH: 6, IP_SPACE: 14, IP_FAR: 26}
ZEILE = 20   # lines 20 px apart: tokens 14 px high, as a terminal prints them

# One token line per case: (word, what lies behind it). The third element is what the Python twin
# joins over the line: (first, last, kind) of each run.
ZEILEN = [
    # ipconfig prints the address it works with; the recognition reads the zero as '@' and cuts
    # the literal into pieces.
    ("quad", [("192.", IP_TOUCH), ("@.", IP_TOUCH), ("2", IP_TOUCH), (".5(Preferred)", None)], [(0, 3, "IPv4")]),
    ("ipv6", [("ping6", IP_TOUCH), ("2001:", IP_TOUCH), ("db8:", IP_TOUCH), (":", IP_TOUCH), ("1", None)],
     [(1, 4, "IPv6")]),
    ("port", [("198.51.100.", IP_TOUCH), ("7:8443", None)], [(0, 1, "IPv4")]),
    # Over a space only behind a piece that starts a literal.
    ("space", [("admin@198.51.100.", IP_SPACE), ("7", IP_FAR), ("-i", None)], [(0, 1, "IPv4")]),
    # A URL the recognition cut behind its scheme: the pieces are joined where they touch.
    ("url", [("https:", IP_TOUCH), ("//192.0.2.5/admin", None)], [(0, 1, "IPv4")]),
    ("list", [("10.", IP_SPACE), ("20.", IP_SPACE), ("30.", IP_SPACE), ("40", None)], []),
    ("version", [("Version", IP_TOUCH), ("2.3.4.5", None)], []),
    # The label is not part of the box: the literal behind it is a token of its own.
    ("label", [("Host:", IP_TOUCH), ("192.0.2.5", None)], []),
]
# Literals printed over the end of a line: 'ssh admin@198.51.100.' / '7 -i ...', and a bracketed
# IPv6 endpoint with its port on the next line.
BRUECHE = {
    "bruch": [[("ssh", IP_TOUCH), ("admin@198.51.100.", None)], [("7", IP_FAR), ("-i", None)]],
    "bracket": [[("ping6", IP_TOUCH), ("[2001:db8::1]:", None)], [("443", IP_FAR), ("-c", None)]],
    "list": [[("Schritte", IP_TOUCH), ("10.", None)], [("20.", IP_FAR), ("-i", None)]],
    # A URL at the end of a line is a literal as it stands: the first word of the next line - the
    # label of a table, the prompt of a terminal, the path behind the host - is no part of it.
    "url_label": [[("curl", IP_TOUCH), ("https://192.0.2.5/admin", None)],
                  [("Server:", IP_FAR), ("203.0.113.9", IP_FAR)]],
    "url_prompt": [[("curl", IP_TOUCH), ("https://192.@.2.5/admin", None)], [("$", IP_FAR), ("net", IP_FAR)]],
    "url_path": [[("curl", IP_TOUCH), ("https://192.0.2.5", None)], [("/admin", IP_FAR), ("-s", None)]],
}


def _blatt(path: Path, zeilen: list[list[tuple[str, int | None]]]) -> None:
    """A token sheet for the bench: per line (word, what lies behind it)."""
    rows = []
    for nr, woerter in enumerate(zeilen):
        x, y = 40, 40 + nr * ZEILE
        for wort, danach in woerter:
            b = max(12, len(wort) * 9)
            rows.append(f"{x}\t{y}\t{b}\t14\t{nr}\t0\t{wort}\n")
            x += b + (ABSTAND[danach] if danach is not None else 0)
    path.write_text("".join(rows), encoding="utf-8")


def _bench(tmp: Path, faelle: dict[str, str]) -> dict[str, dict]:
    if not BENCH_EXE.is_file():
        pytest.skip(f"{BENCH_EXE} not built")
    jobs = tmp / "jobs.tsv"
    ziele = {name: tmp / f"{name}.json" for name in faelle}
    jobs.write_text("".join(f"{fall}\t{ziele[name]}\n" for name, fall in faelle.items()), encoding="utf-8")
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
    return {name: json.loads(p.read_text(encoding="utf-8")) for name, p in ziele.items()}


def _luecken(woerter: list[tuple[str, int | None]]) -> list[int]:
    return [0] + [g for _, g in woerter[:-1]]


def _vom_zwilling(woerter: list[tuple[str, int | None]]) -> list[tuple[tuple[int, ...], str]]:
    """What the Python twin reads over one token line: the joined runs and, between them, the
    single tokens."""
    stuecke = [ip_piece(w) for w, _ in woerter]
    laufen = [([*range(a, b + 1)], art) for a, b, art in ip_joined_runs(stuecke, _luecken(woerter))]
    belegt = {i for ids, _ in laufen for i in ids}
    for i, (wort, _) in enumerate(woerter):
        if i in belegt:
            continue
        davor = clean_word(woerter[i - 1][0]) if i else ""
        art = ip_token_kind(clean_word(wort), wort, davor)
        if art is not None:
            laufen.append(([i], art))
    return sorted((tuple(ids), art) for ids, art in laufen)


def _ip_regionen(bericht: dict) -> list[tuple[tuple[int, ...], str]]:
    funde = []
    for r in bericht["regions"]:
        if r["type"] != "IP_ADDRESS":
            continue
        assert r["action"] == "REDACT", r
        funde.append((tuple(sorted(r.get("tok", []))), "IPv6" if "IPv6" in r["reason"] else "IPv4"))
    return sorted(funde)


@pytest.mark.parametrize(("raw", "piece"), [(" .5(Preferred) ", ".5(Preferred"), (" 2.5: ", "2.5:"), ("(192.", "192."), (" , ", "")])
def test_piece_keeps_its_dot_and_colon(raw: str, piece: str) -> None:
    """The dot and the colon stay. What the recognition printed behind the literal stays too: the
    verdict cuts a remark in brackets where it judges the host (ip_pieces_kind)."""
    assert ip_piece(raw) == piece


@pytest.mark.parametrize(
    ("pieces", "before", "kind"),
    [
        (["192.", "@.", "2", ".5(Preferred)"], "", "IPv4"),
        (["192.", "@.", " 2.5:", "8443"], "", "IPv4"),
        # The gap marker of an IPv6 literal, cut in two by the recognition.
        (["2001:", "db8:", ":", "1"], "", "IPv6"),
        (["2@@1:db8::", "::", ":1"], "", "IPv6"),
        # A login and a share are read from the pieces as from one word.
        (["admin@", "198.51.100.7"], "", "IPv4"),
        (["root@", "203.0.113.5:", "etc", "config"], "", "IPv4"),
        (["\\\\192.0.2.5\\", "share"], "", "IPv4"),
        (["https:", "//192.0.2.5/admin"], "", "IPv4"),
        # A label in front of the literal is not part of it, and a version stays one.
        (["Host:", "192.0.2.5"], "", None),
        (["Version", "2.3.4.5"], "", None),
        (["2.Ø.3.4"], "version", None),
        (["2.Ø.3.4"], "server", "IPv4"),
        (["2.Ø.3.4:443"], "version", "IPv4"),
    ],
)
def test_pieces_are_read_as_one_word(pieces: list[str], before: str, kind: str | None) -> None:
    assert ip_pieces_kind(pieces, before) == kind


@pytest.mark.parametrize(
    ("piece", "startet"),
    [
        # A URL cut behind its scheme starts none: a scheme alone reads like a label, and the
        # pieces are joined only where they touch.
        ("https:", False),
        ("//192.", False),
        ("admin@", True),
        ("198.51.100.", True),
        ("2001:db8::", True),
        ("2.5:", True),
        # '1@' is what the recognition prints for '10.'; a list item starts no literal.
        ("1@", False),
        ("@", False),
        ("a@", False),
        ("admin", False),
        ("192.", False),
        ("10.", False),
        ("db8:", False),
        ("Version:", False),
        ("", False),
    ],
)
def test_where_a_literal_starts(piece: str, startet: bool) -> None:
    assert ip_piece_starts_literal(piece) is startet


@pytest.mark.parametrize(
    ("davor", "danach", "schnitt"),
    [("192.", "@.", True), ("2", ".5", True), ("db8:", ":", True), ("ssh", "admin@", False), ("", "", False)],
)
def test_where_a_literal_can_be_cut(davor: str, danach: str, schnitt: bool) -> None:
    assert ip_cut(davor, danach) is schnitt


@pytest.mark.parametrize(
    ("text", "kind"),
    [
        ("https://192.@.2.5/admin", "IPv4"),
        ("https://user:pw@192.0.2.5/", "IPv4"),
        ("https://user@[2001:db8::1]:443/", "IPv6"),
        ("https://server/192.0.2.5", None),
    ],
)
def test_url_host_behind_a_misread_zero(text: str, kind: str | None) -> None:
    assert ip_address_kind(text) == kind


@pytest.mark.parametrize(("woerter", "laeuft"), [(c[1], c[2]) for c in ZEILEN], ids=[c[0] for c in ZEILEN])
def test_runs_of_one_line(woerter: list[tuple[str, int | None]], laeuft: list[tuple[int, int, str]]) -> None:
    assert ip_joined_runs([ip_piece(w) for w, _ in woerter], _luecken(woerter)) == laeuft


def test_rest_behind_the_end_of_the_line() -> None:
    letzter, erster = BRUECHE["bruch"][0][-1][0], BRUECHE["bruch"][1][0][0]
    assert ip_piece_starts_literal(ip_piece(letzter))
    assert ip_pieces_kind([letzter, erster], "ssh") == "IPv4"
    # The item of a numbered list at the end of a line is not continued with the next line's number.
    assert not ip_piece_starts_literal("10.")
    assert ip_pieces_kind(["10.", "20"], "Schritte") is None
    # Joined, a URL and the first word of the next line still read as the URL - the host ends at
    # its first slash. So the pieces say nothing against this join; the rule has to: the literal
    # is not cut there, and the last piece of the line is a literal as it stands.
    url = "https://192.0.2.5/admin"
    assert ip_pieces_kind([url], "curl") == "IPv4" and ip_pieces_kind([url, "Server:"], "curl") == "IPv4"
    assert not ip_cut(url, "Server:") and not ip_cut(url, "$")
    # The path of the next line is cut like a rest would be; the host behind it is complete.
    assert ip_cut("https://192.0.2.5", "/admin") and ip_pieces_kind(["https://192.0.2.5"], "curl") == "IPv4"


@pytest.fixture(scope="module")
def blaetter(tmp_path_factory: pytest.TempPathFactory) -> dict[str, dict]:
    tmp = tmp_path_factory.mktemp("ip_join")
    faelle: dict[str, str] = {}
    for name, woerter, _ in ZEILEN:
        tsv = tmp / f"{name}.tsv"
        _blatt(tsv, [woerter])
        faelle[name] = f"tok@{IP_ON}\t{tsv}"
    for name, zeilen in BRUECHE.items():
        tsv = tmp / f"{name}_bruch.tsv"
        _blatt(tsv, zeilen)
        faelle[name] = f"tok@{IP_ON}\t{tsv}"
    faelle["aus"] = f"tok@{ALL_LAYERS}\t{tmp / 'quad.tsv'}"
    return _bench(tmp, faelle)


@pytest.mark.parametrize(("name", "woerter", "_"), ZEILEN, ids=[c[0] for c in ZEILEN])
def test_engine_reads_a_line_like_the_twin(
    blaetter: dict[str, dict], name: str, woerter: list[tuple[str, int | None]], _: object
) -> None:
    assert _ip_regionen(blaetter[name]) == _vom_zwilling(woerter), blaetter[name]["regions"]


@pytest.mark.parametrize(
    ("name", "abgedeckt"),
    [
        ("bruch", {1: "IPv4", 2: "IPv4"}),
        # The port behind the bracket belongs to the endpoint, although the piece in front of it is
        # a literal on its own.
        ("bracket", {1: "IPv6", 2: "IPv6"}),
        # The item of a numbered list at the end of a line is not continued with the next line's number.
        ("list", {}),
        ("url_label", {1: "IPv4", 3: "IPv4"}),
        ("url_prompt", {1: "IPv4"}),
        ("url_path", {1: "IPv4"}),
    ],
)
def test_engine_joins_over_the_end_of_the_line(blaetter: dict[str, dict], name: str, abgedeckt: dict[int, str]) -> None:
    """One box per text line: the engine never draws one box over a line end, so a literal it joined
    over the end of a line comes out as one box per line, each with the verdict of the literal."""
    abdeckt = {i: art for ids, art in _ip_regionen(blaetter[name]) for i in ids}
    assert abdeckt == abgedeckt, blaetter[name]["regions"]


def test_layer_off_joins_nothing(blaetter: dict[str, dict]) -> None:
    assert not _ip_regionen(blaetter["aus"]), blaetter["aus"]["regions"]
