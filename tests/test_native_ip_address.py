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
import sys
from pathlib import Path

import pytest

REPO_ROOT = Path(__file__).resolve().parent.parent
BENCH_EXE = REPO_ROOT / "build" / "bench" / "bench_eval.exe"
sys.path.insert(0, str(REPO_ROOT / "src" / "pipeline"))

from pii_patterns import ip_address_kind

IP_LAYER = 64
ALL_LAYERS = 63

# Literals the native layer deliberately does not report, although the Python pipeline recognises
# them: a dotted quad with single-digit groups is a software version, and loopback addresses name
# no remote host.
VERSION_LIKE = {"1.2.3.4", "0.9.1.2"}
LOOPBACK = {"127.0.0.1", "::1"}

DETECTED = ["203.0.113.9", "192.0.2.5", "198.51.100.7", "203.0.113.9:8443", "2001:db8::1", "::ffff:203.0.113.9"]
NOT_DETECTED = ["1.2.3.4", "0.9.1.2", "127.0.0.1", "::1", "999.1.1.1", "010.1.1.1", "1.2.3", "1.2.3.4.5"]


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
    for name, literal in [("detected", DETECTED[0]), ("v6", DETECTED[4]), ("version", "1.2.3.4")]:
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
    for case in ("detected_off", "v6_off", "version_off"):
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


def test_recogniser_matches_the_python_pipeline(ip_results: dict[str, dict]) -> None:
    literals = DETECTED + NOT_DETECTED
    for index, literal in enumerate(literals):
        regions = _ip_regions(ip_results[f"lit{index}"])
        python_kind = ip_address_kind(literal)
        policy_excluded = literal in VERSION_LIKE or literal in LOOPBACK
        if python_kind and not policy_excluded:
            assert len(regions) == 1, (literal, regions)
            assert literal in regions[0]["text"], (literal, regions)
        else:
            assert not regions, (literal, regions, python_kind)


def test_address_is_never_reported_as_a_phone_number(ip_results: dict[str, dict]) -> None:
    for index, literal in enumerate(DETECTED):
        regions = ip_results[f"lit{index}"]["regions"]
        assert not any(r["type"] == "PHONE_NUMBER" for r in regions), (literal, regions)
