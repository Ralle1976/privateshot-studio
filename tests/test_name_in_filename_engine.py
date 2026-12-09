"""The shipped engine's file-name rule: the regions it produces for one token.

The sub-token geometry comes from the pixels, so a token file has to carry the
measured separator bars (an optional 7th field, "l:r;l:r"). These tests drive the
real engine binary - without it they skip.
"""
from __future__ import annotations

import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))
if str(ROOT / "benchmarks") not in sys.path:
    sys.path.insert(0, str(ROOT / "benchmarks"))


# --------------------------------------------------------------------------- the shipped engine

def _engine_regions(tmp_path: Path, text: str, bars: str) -> list[dict]:
    """The regions the SHIPPED engine produces for one token with measured bars.

    The bars come from pixels in the image modes, so a token file has to carry them
    (an optional 7th field, "l:r;l:r") - without that the sub-token geometry cannot
    be driven headlessly at all.
    """
    import json
    import subprocess

    exe = ROOT / "build" / "bench" / "bench_eval.exe"
    if not exe.is_file():
        pytest.skip("bench_eval.exe not built")
    tok = tmp_path / "tok.tsv"
    tok.write_text(f"741\t169\t206\t13\t0\t0\t{text}\t{bars}\n", encoding="utf-8")
    out = tmp_path / "out.json"
    jobs = tmp_path / "jobs.tsv"
    jobs.write_text(f"tok\t{tok}\t{out}\n", encoding="utf-8")
    proc = subprocess.run([str(exe), str(jobs)], capture_output=True, text=True,
                          encoding="utf-8", errors="replace", timeout=300, cwd=str(exe.parent))
    assert proc.returncode == 0, proc.stderr
    return json.loads(out.read_text(encoding="utf-8"))["regions"]


def test_the_engine_redacts_a_file_name_whose_separator_the_ocr_lost(tmp_path: Path):
    """The shipped engine has to fail safe where the reference does.

    The recogniser read the first '_' as '/', so the name rule cannot run and the
    geometry has nothing to anchor. The engine used to return NO region at all here,
    which left 'Anna-Lena' and 'Fuchs' readable in the written file - the reference
    covered the whole word, the shipped engine did not.
    """
    regionen = _engine_regions(tmp_path, "Baverbung/nna-Lena_Fuchs.pdf", "808:814;882:887")
    assert len(regionen) == 1, regionen
    r = regionen[0]
    assert r["action"] == "REDACT" and r["data_type"] == "FULL_NAME"
    assert (r["x"], r["w"]) == (741, 206), "das ganze Wort muss gedeckt sein"


def test_the_engine_leaves_a_plain_document_file_name_readable(tmp_path: Path):
    """The fail-safe needs the picture to disagree with the text - and a name part."""
    assert _engine_regions(tmp_path, "Protokoll_KW45.pdf", "170:176") == []


def test_the_engine_still_places_a_consistent_file_name_between_its_separators(tmp_path: Path):
    """The unchanged path: two bars, two underscores, the name sits between them."""
    regionen = _engine_regions(tmp_path, "Bewerbung_Anna-Lena_Fuchs.pdf", "808:814;882:887")
    assert len(regionen) == 1, regionen
    assert regionen[0]["text"] == "Anna-Lena_Fuchs"
    assert regionen[0]["x"] == 815


def test_bench_eval_reports_a_broken_bar_field_instead_of_crashing(tmp_path: Path):
    """A malformed 7th field is a MEASUREMENT error, not a crash.

    The parser used std::stoi on the pieces: '12:' threw, the exception escaped
    main and the process died with exit code 3 - neither a finding nor a
    measurement. The run has to end with exit 2 and a message that names the
    problem.
    """
    import subprocess

    exe = ROOT / "build" / "bench" / "bench_eval.exe"
    if not exe.is_file():
        pytest.skip("bench_eval.exe not built")
    tok = tmp_path / "tok.tsv"
    tok.write_text("741\t169\t206\t13\t0\t0\tBewerbung_Anna-Lena_Fuchs.pdf\t12:\n", encoding="utf-8")
    out = tmp_path / "out.json"
    jobs = tmp_path / "jobs.tsv"
    jobs.write_text(f"tok\t{tok}\t{out}\n", encoding="utf-8")
    proc = subprocess.run([str(exe), str(jobs)], capture_output=True, text=True,
                          encoding="utf-8", errors="replace", timeout=300, cwd=str(exe.parent))
    assert proc.returncode == 2, (proc.returncode, proc.stderr[-400:])
    assert "token file invalid" in proc.stderr, proc.stderr[-400:]
