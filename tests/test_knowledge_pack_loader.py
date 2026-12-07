"""Parity tests for the Python knowledge-pack loader (mirror of the native parser).

The seed pack must load successfully (0 regexes, dim 24), a pack the native
parser refuses must raise `KnowledgePackError` here too, the Zero-PII regex
gate must accept the same skeletons, and a pack rule must keep a glued word
whole across the glue split - measured, not asserted.
"""

import json
from pathlib import Path

import pytest

from src.pipeline.knowledge_pack import (
    KnowledgePack,
    KnowledgePackError,
    clamp_s1_weight,
    has_nested_quantifier,
    is_zero_pii_pack_regex,
    load_knowledge_pack,
    load_knowledge_pack_file,
)
from src.pipeline.label_glue import split_glued_label_tokens
from src.pipeline.ocr_engine import OCRToken
from src.pipeline.pack_rules import PackRules
from src.pipeline.pii_patterns import clean_word

ROOT = Path(__file__).resolve().parents[1]
SEED = ROOT / "models" / "privateshot_seed_knowledge.json"


def _seed_dict():
    return json.loads(SEED.read_text(encoding="utf-8"))


def _pack_json(**overrides):
    pack = _seed_dict()
    pack.update(overrides)
    return json.dumps(pack)


def _without(*keys):
    pack = _seed_dict()
    for key in keys:
        pack.pop(key)
    return json.dumps(pack)


def test_seed_pack_loads_like_the_engine():
    pack = load_knowledge_pack_file(ROOT / "models")
    assert pack.pack_version == 1
    assert pack.s1_dim == 24
    assert pack.schema_version == 4
    assert len(pack.s1_delta_w) == 24
    assert pack.custom_structural_regexes == []


def _rejects(packed_json):
    with pytest.raises(KnowledgePackError):
        load_knowledge_pack(packed_json)


def test_reject_wrong_pack_format():
    pack = _seed_dict()
    pack["pack_format"] = "privateshot_knowledge_pack_v2"
    _rejects(json.dumps(pack))


def test_reject_wrong_privacy_guarantee():
    pack = _seed_dict()
    pack["privacy_guarantee"] = "ZERO_PII_BUT_MAYBE_A_HASH"
    _rejects(json.dumps(pack))


def test_reject_pack_version_out_of_range():
    pack = _seed_dict()
    pack["pack_version"] = 0
    _rejects(json.dumps(pack))
    pack["pack_version"] = 100001
    _rejects(json.dumps(pack))


def test_reject_schema_version_out_of_range():
    pack = _seed_dict()
    pack["schema_version"] = 11
    _rejects(json.dumps(pack))


def test_reject_schema_version_floor():
    pack = _seed_dict()
    pack["schema_version"] = 2
    _rejects(json.dumps(pack))


def test_reject_s1_dim_20():
    pack = _seed_dict()
    pack["s1_dim"] = 20
    _rejects(json.dumps(pack))


def test_reject_unknown_key():
    pack = _seed_dict()
    pack["suspicious_key"] = 1
    _rejects(json.dumps(pack))


def test_reject_duplicate_key():
    first = json.dumps(_seed_dict())
    pos = first.index('"pack_format"')
    dup = first[:pos] + '"pack_format": "privateshot_knowledge_pack_v1",' + first[pos:]
    _rejects(dup)


def test_reject_bool_for_pack_version():
    pack = _seed_dict()
    pack["pack_version"] = True
    _rejects(json.dumps(pack))


def test_reject_missing_required_field():
    _rejects(json.dumps(_without("pack_version")))


def test_reject_weight_index_16_above_ceiling():
    pack = _seed_dict()
    pack["s1_delta_w"][16] = 0.9
    _rejects(json.dumps(pack))


def test_reject_grad_sq_out_of_range():
    pack = _seed_dict()
    pack["s1_grad_sq"][0] = 2000.0
    _rejects(json.dumps(pack))
    pack["s1_grad_sq"][0] = 0.005
    _rejects(json.dumps(pack))


def test_reject_l2_norm_above_ceiling():
    pack = _seed_dict()
    pack["s1_delta_w"] = [0.7] * 24
    _rejects(json.dumps(pack))


def test_reject_meta_unsafe_string():
    pack = _seed_dict()
    pack["meta"] = {"corpus_type": "Screenshots2026"}
    _rejects(json.dumps(pack))
    pack["meta"] = {"corpus_type": "Screenshots-2026"}
    _rejects(json.dumps(pack))


def test_reject_meta_unknown_key():
    pack = _seed_dict()
    pack["meta"] = {"notes": "hello"}
    _rejects(json.dumps(pack))


def test_reject_meta_string_number():
    pack = _seed_dict()
    pack["meta"] = {"training_samples": "many"}
    _rejects(json.dumps(pack))


def test_reject_poisoned_regex_and_accept_dedup():
    poisoned = _seed_dict()
    poisoned["custom_structural_regexes"] = ["^Passwort\\d{4}$"]
    _rejects(json.dumps(poisoned))
    unanchored = _seed_dict()
    unanchored["custom_structural_regexes"] = ["^\\d{4}"]
    _rejects(json.dumps(unanchored))
    dup = _seed_dict()
    dup["custom_structural_regexes"] = ["^\\d{4}$", "^\\d{4}$"]
    kept = load_knowledge_pack(json.dumps(dup))
    assert kept.custom_structural_regexes == ["^\\d{4}$"]


def test_reject_regexes_over_cap():
    pack = _seed_dict()
    pack["custom_structural_regexes"] = [
        "^[A-Z]{%d}\\d{%d}$" % (k // 24 + 1, k % 24 + 1) for k in range(257)
    ]
    _rejects(json.dumps(pack))


@pytest.mark.parametrize("rx", [
    "^\\d{4}$", "^\\d{4}-\\d{4}$", "^\\d{4}\\/\\d{4}$", "^\\d{4}\\.\\d{4}$",
    "^\\d{4}_\\d{4}$", "^[A-Z]{2}\\d{20}$", "^[A-Za-z]{8}\\.[A-Za-z]{6}\\d{3}$",
    "^\\d{1,3}$", "^\\d{2,24}$", "^\\d{24}$",
])
def test_gate_accepts_zero_pii_skeletons(rx):
    assert is_zero_pii_pack_regex(rx)


@pytest.mark.parametrize("rx", [
    "^Passwort\\d{4}$", "^0000\\d{4}$", "^\\d{4}", "^\\d{25}$", "^\\d{04}$",
    "^\\d{2,1}$", "^\\d{2,25}$", "^\\d{04,12}$", "", "^[A-Z]{4}$", "^\\d{4}$ ",
    "^" + "\\d{2}" * 64 + "$",
])
def test_gate_rejects_everything_else(rx):
    assert not is_zero_pii_pack_regex(rx)


@pytest.mark.parametrize("rx, expected", [
    ("(\\d+)+", True), ("(\\d*)*", True), ("(\\d+)", False),
    ("\\d+", False), ("(\\d{4}){5}", False), ("[a+]", False),
])
def test_nested_quantifier_cases(rx, expected):
    assert has_nested_quantifier(rx) is expected


def test_clamp_s1_weight_bounds():
    assert clamp_s1_weight(0, -0.1) == 0.0
    assert clamp_s1_weight(16, 0.9) == 0.85
    assert clamp_s1_weight(16, 0.85) == 0.85
    assert clamp_s1_weight(9, 1.0) == 0.45
    assert clamp_s1_weight(20, 0.5) == 0.0
    assert clamp_s1_weight(18, 0.9) == 0.4
    assert clamp_s1_weight(5, 2.0) == 1.2
    assert clamp_s1_weight(16, float("nan")) == 0.0


def test_from_pack_gates_dedups_and_caps():
    rules = PackRules.from_pack(KnowledgePack(custom_structural_regexes=[
        "^\\d{4}$", "^Passwort\\d{4}$", "^\\d{4}$",
    ]))
    assert rules.keep_whole("1234")
    assert not rules.keep_whole("Passwort1234")
    big = PackRules(["^\\d{4}$"] * 300)
    assert len(big._compiled) == 256


def test_pack_rules_claim_skips_long_and_forced():
    word = "-".join(["9" * 24] * 4)
    tok = OCRToken(0, word, 40, 40, 90, 14, 0.95, 0, 0)
    meta = {0: {"forced_type": None, "reason": "x"}}
    PackRules(["^\\d{24}-\\d{24}-\\d{24}-\\d{24}$"]).claim_matches([tok], meta)
    assert meta[0]["forced_type"] is None
    meta[0]["forced_type"] = "EMAIL"
    tok2 = OCRToken(0, "1234-1234", 40, 40, 90, 14, 0.95, 0, 0)
    PackRules(["^\\d{4}-\\d{4}$"]).claim_matches([tok2], meta)
    assert meta[0]["forced_type"] == "EMAIL"


def test_pack_rule_keeps_glued_word_whole():
    rules = PackRules(["^[A-Za-z]{8}\\.[A-Za-z]{6}\\d{3}$"])
    tok = OCRToken(0, "Passwort.geheim123", 40, 40, 180, 14, 0.95, 0, 0)
    without, _ = split_glued_label_tokens([tok], clean_word)
    with_rules, _ = split_glued_label_tokens([tok], clean_word, keep_whole=rules.keep_whole)
    assert [t.text for t in without] == ["Passwort.", "geheim123"]
    assert [t.text for t in with_rules] == ["Passwort.geheim123"]
