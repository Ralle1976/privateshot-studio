"""Regression for the --bench-only stale-object bug: a build that links a stale engine.

`benchmarks/build_bench.py` used to skip the engine objects entirely on
`--bench-only` and link whatever .obj files happened to sit in build/bench - so
an engine change left the benchmark reporting yesterday's engine, silently.
Now every object is rebuilt when its source is newer (or missing), and the
link line is built from the same module list, so a module can no longer be
compiled but forgotten at the link.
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
    assert build_bench._stale(obj, src)


def test_object_older_than_source_is_stale(paths):
    src, obj = paths
    obj.write_bytes(b"")
    _touch(obj, 1000)
    _touch(src, 2000)
    assert build_bench._stale(obj, src)


def test_fresh_object_is_kept(paths):
    src, obj = paths
    obj.write_bytes(b"")
    _touch(obj, 3000)
    _touch(src, 2000)
    assert not build_bench._stale(obj, src)


def test_link_line_is_built_from_the_module_list():
    """A module added to the compile loop cannot be forgotten at the link.

    The object names appear only once (in ENGINE_MODULES); a hard-coded link
    line like the old one would repeat them and fail here.
    """
    body = (ROOT / "benchmarks" / "build_bench.py").read_text(encoding="utf-8")
    main_body = body[body.index("def main"):]
    for _, obj in build_bench.ENGINE_MODULES:
        assert main_body.count(obj) == 0, f"{obj} is hard-coded in main() again"


def test_resource_res_gets_the_stale_treatment():
    """The .res the link eats is rebuilt with its source, not linked stale.

    The resource name appears only once (in RESOURCE); a hard-coded path in
    the link line like the old one would bypass the staleness check.
    """
    body = (ROOT / "benchmarks" / "build_bench.py").read_text(encoding="utf-8")
    main_body = body[body.index("def main"):]
    assert main_body.count(build_bench.RESOURCE[1]) == 0
    assert "_stale(res," in main_body


def test_engine_modules_match_the_native_sources():
    """Every module in the list exists in src/native - a renamed file fails here."""
    for src, _ in build_bench.ENGINE_MODULES:
        assert (ROOT / "src" / "native" / src).exists(), src
    assert (ROOT / "src" / "native" / build_bench.RESOURCE[0]).exists()
