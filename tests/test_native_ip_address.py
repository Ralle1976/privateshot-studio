"""Integration tests for the opt-in IP protection layer (native C++ via bench_eval.exe).

The layer is opt-in: switched off, an IPv4/IPv6 literal is not detected at all (a plain scan must
not invent an online identifier out of a version number). Switched on, the literal is reported as
IP_ADDRESS and redacted. The native recogniser follows the Python pipeline's syntax rules; it is
additionally stricter about software versions and loopback addresses.

All literals are RFC 5737 documentation addresses (192.0.2.0/24, 198.51.100.0/24, 203.0.113.0/24)
or RFC 3849 documentation prefixes, so the repository stays free of private network addresses.
"""

from __future__ import annotations

import json
import os
import subprocess
from pathlib import Path

import pytest

from src.pipeline.ip_literals import ip_address_kind, ip_candidate, ip_token_kind
from src.pipeline.ocr_engine import OCRToken
from src.pipeline.pii_classifier import GLiNERLayoutPIIClassifier

REPO_ROOT = Path(__file__).resolve().parent.parent
BENCH_EXE = REPO_ROOT / "build" / "bench" / "bench_eval.exe"

IP_LAYER = 64
ALL_LAYERS = 63

# Literals the native layer deliberately does not report, although the Python pipeline recognises
# them: a dotted quad of four single-digit groups led by 0 or 1 is a software version, and loopback
# addresses name no remote host. Inside brackets and behind a glued label the rules apply to the
# literal, and both read the digits a misread zero decodes to.
NATIVE_EXCLUDED = {
    "1.2.3.4", "0.9.1.2", "127.0.0.1", "::1", "[1.2.3.4]:443", "[::1]:443", "Host:1.2.3.4:80",
    "srv01:1.2.3.4", "1.Ø.3.4", "1.e.3.4", "127.e.e.1",
}

DETECTED = [
    "203.0.113.9", "192.0.2.5", "198.51.100.7", "203.0.113.9:8443", "2001:db8::1", "::ffff:203.0.113.9",
    # Brackets are the usual way to print an IPv6 literal next to a port.
    "[2001:db8::1]:443", "[203.0.113.9]:443",
    # Spaces inside the brackets do not hide the host.
    "[ 203.0.113.9]:443",
    # The host of a URL, with userinfo, port and path printed around it.
    "https://192.0.2.5/admin", "http://203.0.113.9:8080/x", "https://[2001:db8::1]:443/admin",
    "https://user@192.0.2.5/",
    # A label printed without a space in front of the literal. A character outside ASCII belongs to
    # the label, as in the engine's own label rule.
    "Host:198.51.100.7:443", "Host:2001:db8::1", "ip=[2001:db8::1]:443", "mailto:192.0.2.5",
    "Größe:198.51.100.7:443", "Gerät=[2001:db8::1]:443",
    # A digit belongs to a label of the IP layer ("srv01:192.0.2.5"), although the engine's own
    # label rule refuses it: behind the label there must be an address.
    "srv01:192.0.2.5", "srv01:192.0.2.5:443", "IPv6:2001:db8::1",
    # The version shape (four single-digit groups led by 0 or 1) does not hide a quad built only
    # from 0 and 1 that ends in 1, nor one that repeats its first digit three times: the public
    # resolvers are printed that way. The reserved 0.0.0.0/8 literals stand in for them, because
    # no documentation range has a quad of that shape.
    "0.0.0.1", "0.0.0.5", "0.0.0.1:53", "[0.0.0.1]:443",
    # A port behind the closing bracket makes the literal a service address, whatever is printed in
    # front of it, and a path behind the port does not hide it.
    "Version=[2.3.4.5]:80", "[2001:db8::1]:443/x",
    # A probe of the Windows text recognition read "e", "ø" and "Ø" in Consolas, "@" in Cascadia
    # Mono, and "o" and "O" in Courier New, Segoe UI and Calibri, in place of a zero. Inside the
    # digit groups of the literal each counts as a zero, in a port and behind a login as well; in a
    # hextet all but "e" are.
    "192.Ø.2.5(Preferred)", "user@192.Ø.2.5", "192.e.2.5(Preferred)", "192.O.2.5",
    "198.51.1@@.7:443", "2@@1:db8::1", "user@2@3.@.113.5", "2001:db8::ø", "2001:db8::O%eth0",
    "[2@@1:db8::@]:443", "[2001:db8::e]:443", "@user@192.0.2.5", "admin@@203.0.113.5",
]
NOT_DETECTED = [
    "1.2.3.4", "0.9.1.2", "127.0.0.1", "::1", "999.1.1.1", "010.1.1.1", "1.2.3", "1.2.3.4.5",
    # Only a valid port may follow the closing bracket.
    "[2001:db8::1]:0", "[2001:db8::1]:65536",
    # The native rules for version shapes and loopback addresses apply to the host inside.
    "[1.2.3.4]:443", "[::1]:443",
    # Of a URL only the host counts, and the port rules still hold.
    "https://server/192.0.2.5", "https://192.0.2.5:0/",
    # One label in front: a single letter, no letter at all or a second label hides the literal.
    "x:192.0.2.5", "v4:192.0.2.5", "2026:192.0.2.5", "ab:cd:192.0.2.5", "ab:12:30",
    # Of a label with a character outside ASCII, only the ASCII letters count.
    "Ö:192.0.2.5",
    # The native rules for version shapes and the version word apply to the literal behind the label.
    "Version:5.15.0.56", "Host:1.2.3.4:80", "srv01:1.2.3.4",
    # A bracket around a version is punctuation, not part of an address.
    "Version=[2.3.4.5]", "App-Version=[5.15.0.56]",
    # A zero read as another sign does not turn a version or a loopback address into one that is
    # reported, and it counts inside the digit groups only: a leading zero stays invalid, and
    # inside a word it makes the word no label of the IP layer. An unreadable glyph is not
    # repaired. A port read with the lookalikes that turns out invalid hides the address as well.
    "1.Ø.3.4", "1.e.3.4", "127.e.e.1", "O2.11.3.4", "H@st:198.51.100.7:443", "192.\ufffd.2.5",
    "user@192.e.2.5:8@443", "198.51.1@@.7:@@",
]


def _make_tok_tsv(path: Path, lines: list[list[str]]) -> None:
    rows: list[str] = []
    for line_idx, words in enumerate(lines):
        x = 40
        y = 40 + line_idx * 36
        for word in words:
            w = max(12, len(word) * 9)
            rows.append(f"{x}\t{y}\t{w}\t14\t{line_idx}\t0\t{word}\n")
            x += w + 6
    path.write_text("".join(rows), encoding="utf-8")


def _run_bench_batch(tmp_path: Path, cases: dict[str, str]) -> dict[str, dict]:
    if not BENCH_EXE.is_file():
        pytest.skip(f"{BENCH_EXE} not built")
    jobs_path = tmp_path / "jobs.tsv"
    out_paths: dict[str, Path] = {}
    job_lines: list[str] = []
    for name, job_spec in cases.items():
        out_p = tmp_path / f"{name}.out.json"
        out_paths[name] = out_p
        job_lines.append(f"{job_spec}\t{out_p}\n")
    jobs_path.write_text("".join(job_lines), encoding="utf-8")
    env = os.environ.copy()
    res = subprocess.run(
        [str(BENCH_EXE), str(jobs_path)],
        cwd=str(REPO_ROOT),
        env=env,
        capture_output=True,
        text=True,
        encoding="utf-8",
        timeout=120,
        check=False,
    )
    assert res.returncode == 0, f"bench_eval failed ({res.returncode}): {res.stderr}"
    return {name: json.loads(p.read_text(encoding="utf-8")) for name, p in out_paths.items()}


@pytest.fixture(scope="module")
def ip_results(tmp_path_factory: pytest.TempPathFactory) -> dict[str, dict]:
    tmp = tmp_path_factory.mktemp("native_ip")
    specs: dict[str, str] = {}
    for name, literal in [("detected", DETECTED[0]), ("v6", DETECTED[4]), ("version", "1.2.3.4"),
                          ("bracket", "[2001:db8::1]:443"), ("url", "https://192.0.2.5/admin")]:
        tsv = tmp / f"{name}.tsv"
        _make_tok_tsv(tsv, [["IP-Adresse:", literal]])
        specs[f"{name}_off"] = f"tok@{ALL_LAYERS}\t{tsv}"
        specs[f"{name}_on"] = f"tok@{ALL_LAYERS | IP_LAYER}\t{tsv}"
    for index, literal in enumerate(DETECTED + NOT_DETECTED):
        tsv = tmp / f"lit{index}.tsv"
        _make_tok_tsv(tsv, [["IP-Adresse:", literal]])
        specs[f"lit{index}"] = f"tok@{ALL_LAYERS | IP_LAYER}\t{tsv}"
    return _run_bench_batch(tmp, specs)


def _ip_regions(result: dict) -> list[dict]:
    return [r for r in result["regions"] if r["type"] == "IP_ADDRESS"]


def test_layer_off_finds_no_address_at_all(ip_results: dict[str, dict]) -> None:
    for case in ("detected_off", "v6_off", "version_off", "bracket_off", "url_off"):
        assert not _ip_regions(ip_results[case]), (case, ip_results[case]["regions"])


def test_layer_on_redacts_ipv4_and_ipv6(ip_results: dict[str, dict]) -> None:
    v4 = _ip_regions(ip_results["detected_on"])
    assert len(v4) == 1, v4
    assert "203.0.113.9" in v4[0]["text"], v4
    assert v4[0]["action"] == "REDACT", v4

    v6 = _ip_regions(ip_results["v6_on"])
    assert len(v6) == 1, v6
    assert "2001:db8::1" in v6[0]["text"], v6
    assert v6[0]["action"] == "REDACT", v6


def test_version_shape_is_not_an_address(ip_results: dict[str, dict]) -> None:
    assert not _ip_regions(ip_results["version_on"]), ip_results["version_on"]["regions"]


def test_bracketed_literal_is_redacted(ip_results: dict[str, dict]) -> None:
    # The token cleaner leaves the closing bracket in the middle of the word, so the literal is
    # read from the printed text.
    regions = _ip_regions(ip_results["bracket_on"])
    assert len(regions) == 1, regions
    assert "[2001:db8::1]:443" in regions[0]["text"], regions
    assert regions[0]["action"] == "REDACT", regions


def test_url_host_is_redacted(ip_results: dict[str, dict]) -> None:
    # The URL is one word: the address is only reachable through the scheme.
    regions = _ip_regions(ip_results["url_on"])
    assert len(regions) == 1, regions
    assert "https://192.0.2.5/admin" in regions[0]["text"], regions
    assert regions[0]["action"] == "REDACT", regions


@pytest.mark.parametrize(
    "literal,kind",
    [
        ("[2001:db8::1]:443", "IPv6"),
        ("[203.0.113.9]:443", "IPv4"),
        ("[::ffff:203.0.113.9]:443", "IPv6"),
        ("[2001:db8::1]", "IPv6"),
        # A bracket without its closing one is punctuation around the literal.
        ("[203.0.113.9", "IPv4"),
        # Only a valid port may follow the closing bracket.
        ("[2001:db8::1]:0", None),
        ("[2001:db8::1]:65536", None),
        ("[2001:db8::1]:443/x", None),
        # Spaces inside the brackets do not hide the host.
        ("[ 203.0.113.9]:443", "IPv4"),
    ],
)
def test_bracketed_literal_kind(literal: str, kind: str | None) -> None:
    assert ip_address_kind(literal) == kind


@pytest.mark.parametrize(
    "text,kind",
    [
        ("https://192.0.2.5/admin", "IPv4"),
        ("http://203.0.113.9:8080/x", "IPv4"),
        ("https://user:pw@192.0.2.5/", "IPv4"),
        ("https://[2001:db8::1]:443/admin", "IPv6"),
        ("https://192.0.2.5", "IPv4"),
        ("https://192.0.2.5?x=1", "IPv4"),
        # Only the host counts, and the port rules still hold.
        ("https://server/192.0.2.5", None),
        ("https://192.0.2.5:0/", None),
        ("https://192.0.2.5:65536/", None),
        ("https://", None),
        ("//192.0.2.5/admin", None),
        ("user@192.0.2.5", None),
    ],
)
def test_url_host_kind(text: str, kind: str | None) -> None:
    assert ip_address_kind(text) == kind


def test_ip_candidate_keeps_the_bracket() -> None:
    assert ip_candidate(" ([2001:db8::1]:443, ") == "[2001:db8::1]:443"
    assert ip_token_kind("2001:db8::1]:443", "[2001:db8::1]:443") == "IPv6"
    assert ip_token_kind("203.0.113.9]:443", "[203.0.113.9]:443") == "IPv4"


@pytest.fixture(scope="module")
def clf() -> GLiNERLayoutPIIClassifier:
    return GLiNERLayoutPIIClassifier(REPO_ROOT / "models", intra_op_threads=2)


@pytest.mark.parametrize(
    "literal",
    [
        "[2001:db8::1]:443",
        "[203.0.113.9]:443",
        "https://192.0.2.5/admin",
        "https://[2001:db8::1]:443/admin",
    ],
)
def test_printed_endpoint_in_pipeline(clf: GLiNERLayoutPIIClassifier, literal: str) -> None:
    tokens = [OCRToken(0, literal, 40, 40, max(12, len(literal) * 9), 14, 0.97, 0, 0)]
    off = clf.classify(tokens)
    on = clf.classify(tokens, enable_ip_address=True)
    assert not any(r.data_type == "IP_ADDRESS" for r in off), [(r.text, r.data_type) for r in off]
    assert any(r.data_type == "IP_ADDRESS" and r.action == "REDACT" for r in on), [
        (r.text, r.data_type, r.action) for r in on
    ]


def test_every_detected_literal_is_redacted(ip_results: dict[str, dict]) -> None:
    for index, literal in enumerate(DETECTED):
        regions = _ip_regions(ip_results[f"lit{index}"])
        assert len(regions) == 1 and literal in regions[0]["text"], (literal, regions)
        assert regions[0]["action"] == "REDACT", (literal, regions)


def test_recogniser_matches_the_python_pipeline(ip_results: dict[str, dict]) -> None:
    literals = DETECTED + NOT_DETECTED
    for index, literal in enumerate(literals):
        regions = _ip_regions(ip_results[f"lit{index}"])
        python_kind = ip_token_kind(literal, literal)
        if python_kind and literal not in NATIVE_EXCLUDED:
            assert len(regions) == 1, (literal, regions)
            assert literal in regions[0]["text"], (literal, regions)
        else:
            assert not regions, (literal, regions, python_kind)


def test_address_is_never_reported_as_a_phone_number(ip_results: dict[str, dict]) -> None:
    for index, literal in enumerate(DETECTED):
        regions = ip_results[f"lit{index}"]["regions"]
        assert not any(r["type"] == "PHONE_NUMBER" for r in regions), (literal, regions)
