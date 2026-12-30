"""The path rules of the pack validator on the Python side, one to one with the engine's.

The engine refuses any pack whose JSON text carries two backslashes once decoded - a
way to a share or a device, wherever it stands - or two forward slashes, which Win32
takes the same way: as they stand or with the slash escaped, a backslash before it in
the text. The Python mirror knew the drive letter and the Unix home only, so a pack it
called clean could be one the engine refuses. This runs the mirror's rules against the
text form the engine reads.
"""
from __future__ import annotations

import copy
import json
import sys
from pathlib import Path

import pytest

from tests.app_source import NATIVE

ROOT = Path(__file__).resolve().parents[1]
SEED_PACK = ROOT / "models" / "privateshot_seed_knowledge.json"
ENGINE = (NATIVE / "privateshot_inference.cpp").read_text(encoding="utf-8")

sys.path.insert(0, str(ROOT / "scripts"))
import harmonize_seed_knowledge as hsk


def _seed_text_with(text: str) -> str:
    pack = copy.deepcopy(json.loads(SEED_PACK.read_text(encoding="utf-8")))
    pack["meta"]["corpus_type"] = text
    return json.dumps(pack)


def test_the_seed_pack_is_clean():
    if not SEED_PACK.is_file():
        pytest.skip(f"{SEED_PACK} missing - the seed pack is not in this checkout")
    assert hsk.validate_knowledge_pack_text(SEED_PACK.read_text(encoding="utf-8")).valid is True


@pytest.mark.parametrize(
    "text",
    [
        pytest.param("notes of " + "D:" + "\\x", id="drive"),
        pytest.param("reach " + "\\\\" + "server/share", id="share in the middle of a text"),
        pytest.param("//fileserver/share", id="share with two forward slashes"),
        pytest.param("/" + "Users/" + "someone", id="unix home"),
    ],
)
def test_a_way_is_refused_wherever_it_stands(text: str):
    if not SEED_PACK.is_file():
        pytest.skip(f"{SEED_PACK} missing - the seed pack is not in this checkout")
    result = hsk.validate_knowledge_pack_text(_seed_text_with(text))
    assert result.valid is False
    assert any("absolute filesystem path" in err for err in result.errors)


def test_a_way_with_the_slash_escaped_is_refused():
    """A pack is read as its text, and a slash may stand escaped in JSON. json.dumps would
    double the backslash of the test's own text, so the way goes into the text as it is."""
    if not SEED_PACK.is_file():
        pytest.skip(f"{SEED_PACK} missing - the seed pack is not in this checkout")
    text = _seed_text_with("reach ESCAPED").replace("ESCAPED", r"\/\/srv")
    result = hsk.validate_knowledge_pack_text(text)
    assert result.valid is False
    assert any("absolute filesystem path" in err for err in result.errors)


@pytest.mark.parametrize(
    "escaped",
    [
        pytest.param("C:" + r"\/" + "sample", id="drive"),
        pytest.param(r"\/" + "home" + r"\/" + "sample", id="unix home"),
    ],
)
def test_any_escaped_slash_is_a_way_too(escaped: str):
    """A writer of JSON may escape every slash, not only the second of a pair: a way with each
    of its slashes escaped is no other way. The engine's rule takes an escaped slash as a slash."""
    if not SEED_PACK.is_file():
        pytest.skip(f"{SEED_PACK} missing - the seed pack is not in this checkout")
    result = hsk.validate_knowledge_pack_text(_seed_text_with("reach ESCAPED").replace("ESCAPED", escaped))
    assert result.valid is False
    assert any("absolute filesystem path" in err for err in result.errors)


@pytest.mark.parametrize("text", ["12/03/1968", "a/b"])
def test_a_single_slash_is_no_way(text: str):
    """The rule takes a pair and an escaped slash, not every slash: a date in a note is no path.
    The meta field refuses the text for a reason of its own; the path rule stays out of it."""
    if not SEED_PACK.is_file():
        pytest.skip(f"{SEED_PACK} missing - the seed pack is not in this checkout")
    result = hsk.validate_knowledge_pack_text(_seed_text_with(text))
    assert not any("absolute filesystem path" in err for err in result.errors)


def test_mirror_and_engine_share_the_rule():
    """Read from the source, never typed. The shipped rule had one backslash before the slash,
    and an escaped slash is a slash in the grammar: it was the pair a second time, and a share
    written escaped went through. Measure before you change it."""
    line = next(row for row in ENGINE.splitlines() if "re_unc_fwd_path(R" in row)
    rule = line[line.index('R"(') + 3:line.rindex(')"')]
    assert rule == "//|" + "\\" * 2 + "/", "the engine's rule is loosened or tightened"
    assert hsk._RE_UNC_PATH.pattern.endswith("|" + rule)
