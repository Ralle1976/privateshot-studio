"""Regression for the --bench-only stale-object bug: a build that links a stale engine.

`benchmarks/build_bench.py` used to skip the engine objects entirely on
`--bench-only` and link whatever .obj files happened to sit in build/bench - so
an engine change left the benchmark reporting yesterday's engine, silently.
Now every target is rebuilt when an input is newer (or missing), and the link
line is built from the same module list, so a module can no longer be compiled
but forgotten at the link. The plan of targets and inputs lives in
benchmarks/binary_freshness.py; the test guard reads the same plan.
"""
from __future__ import annotations

import os
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

sys.path.insert(0, str(ROOT / "benchmarks"))
import binary_freshness
import build_bench


def _touch(path: Path, mtime: float) -> None:
    os.utime(path, (mtime, mtime))


@pytest.fixture()
def paths(tmp_path):
    src = tmp_path / "module.cpp"
    src.write_text("// source", encoding="utf-8")
    obj = tmp_path / "module.obj"
    return src, obj


def test_missing_object_is_stale(paths):
    src, obj = paths
    assert binary_freshness.stale(obj, src)


def test_object_older_than_source_is_stale(paths):
    src, obj = paths
    obj.write_bytes(b"")
    _touch(obj, 1000)
    _touch(src, 2000)
    assert binary_freshness.stale(obj, src)


def test_fresh_object_is_kept(paths):
    src, obj = paths
    obj.write_bytes(b"\x00\x01\x02\x03")  # non-empty object: a real .obj has content
    _touch(obj, 3000)
    _touch(src, 2000)
    assert not binary_freshness.stale(obj, src)


def test_equal_mtime_is_stale(paths):
    """Two writes inside one clock tick cannot be ordered; equal counts as stale.

    The cross-family audit (subq-savant-1.4, finding D) caught the strict `<`:
    it priced a false "fresh" below a false "stale", against the module's own
    doctrine. A recompile is cheap, a verdict over an unprovable binary is not.
    """
    src, obj = paths
    obj.write_bytes(b"")
    _touch(obj, 2000)
    _touch(src, 2000)
    assert binary_freshness.stale(obj, src)


def test_zero_byte_object_is_stale(paths):
    """A 0-byte .obj left behind by a failed cl.exe compile counts as stale.

    Linking it yields LNK1136 ("invalid or corrupt file"), so a zero-byte
    object must force a recompile even if its mtime is newer than the source.
    """
    src, obj = paths
    obj.write_bytes(b"")
    _touch(obj, 3000)  # younger than the source
    _touch(src, 2000)
    assert binary_freshness.stale(obj, src)


def _main_body() -> str:
    body = (ROOT / "benchmarks" / "build_bench.py").read_text(encoding="utf-8")
    return body[body.index("def main"):]


def test_link_line_is_built_from_the_module_list():
    """A module added to the compile loop cannot be forgotten at the link.

    The object names appear only once (in ENGINE_MODULES); a hard-coded link
    line like the old one would repeat them and fail here.
    """
    main_body = _main_body()
    for _, obj in build_bench.ENGINE_MODULES:
        assert main_body.count(obj) == 0, f"{obj} is hard-coded in main() again"


def test_main_compiles_the_plan_and_keeps_no_rule_of_its_own():
    """A second staleness rule in main() would drift from the one the test guard reads."""
    main_body = _main_body()
    assert "bench_plan(ROOT)" in main_body
    assert main_body.count("stale(") == 1
    assert main_body.count(build_bench.RESOURCE[1]) == 0


def test_every_object_is_planned_with_the_headers():
    """A header-only change recompiles: the builder used to be blind to it."""
    plan = build_bench.bench_plan(ROOT)
    assert [ziel.name for ziel, _ in plan] == [obj for _, obj in build_bench.ENGINE_MODULES] + ["bench_eval.obj", build_bench.RESOURCE[1]]
    kopfdateien = sorted((ROOT / "src" / "native").glob("*.h"))
    for ziel, eingaenge in plan[:-1]:
        assert eingaenge[0].is_file() and eingaenge[1:] == kopfdateien, ziel


def test_the_res_is_planned_with_what_it_embeds():
    """The .res the link eats is rebuilt with its script, its header and the models - not linked stale."""
    ziel, eingaenge = build_bench.bench_plan(ROOT)[-1]
    assert ziel == ROOT / "build" / build_bench.RESOURCE[1]
    assert ROOT / "src" / "native" / "resource.h" in eingaenge
    assert ROOT / "models" / "model_manifest.json" in eingaenge


def test_engine_modules_match_the_native_sources():
    """Every module in the list exists in src/native - a renamed file fails here."""
    for src, _ in build_bench.ENGINE_MODULES:
        assert (ROOT / "src" / "native" / src).exists(), src
    assert (ROOT / "src" / "native" / build_bench.RESOURCE[0]).exists()
