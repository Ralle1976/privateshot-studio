"""Tests for Zero-PII Knowledge Pack validation and 16D (v3) -> 24D (v4) seed harmonization."""

from __future__ import annotations

import copy
import json
import math
import subprocess
import sys
from pathlib import Path
from typing import Any

import pytest

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "scripts" / "harmonize_seed_knowledge.py"
SEED_PACK = ROOT / "models" / "privateshot_seed_knowledge.json"

sys.path.insert(0, str(ROOT / "scripts"))
import harmonize_seed_knowledge as hsk


def _make_v3_pack(
    *,
    pack_version: int = 2,
    confidence: float = 0.65,
    delta_w: list[float] | None = None,
    grad_sq: list[float] | None = None,
    regexes: list[str] | None = None,
    **overrides: Any,
) -> dict[str, Any]:
    dw = (
        list(delta_w)
        if delta_w is not None
        else [
            0.60,
            -0.20,
            -0.10,
            0.80,
            0.05,
            0.10,
            0.00,
            0.12,
            0.04,
            0.10,
            0.20,
            0.08,
            -0.15,
            0.05,
            0.18,
            -0.12,
        ]
    )
    gsq = list(grad_sq) if grad_sq is not None else [0.25] * 16
    pack: dict[str, Any] = {
        "pack_format": "privateshot_knowledge_pack_v1",
        "pack_version": pack_version,
        "schema_version": 3,
        "privacy_guarantee": "ZERO_PII_NO_HASHES_NO_NAMES_NO_RAW_DIGITS",
        "s1_dim": 16,
        "s1_seed_confidence": confidence,
        "s1_delta_w": dw,
        "s1_grad_sq": gsq,
        "ner_sensitivity_bias": 0.08,
        "adj_gap_multiplier": 2.0,
        "min_name_letters": 2,
        "auto_promote_ambiguous_initials": True,
        "auto_promote_honorific_single": False,
        "auto_promote_truncated": False,
        "auto_promote_wide_gap": False,
        "custom_structural_regexes": list(regexes) if regexes is not None else ["#shape:Z:4,2,2,2"],
        "meta": {
            "training_samples": 40,
            "corpus_type": "legacy_v3_export",
        },
    }
    pack.update(overrides)
    return pack


def _make_v4_pack(
    *,
    pack_version: int = 3,
    confidence: float = 0.50,
    delta_w: list[float] | None = None,
    grad_sq: list[float] | None = None,
    regexes: list[str] | None = None,
    **overrides: Any,
) -> dict[str, Any]:
    dw = (
        list(delta_w)
        if delta_w is not None
        else [
            0.30,
            -0.10,
            -0.05,
            0.50,
            0.00,
            0.02,
            0.00,
            0.04,
            0.00,
            0.05,
            0.10,
            0.02,
            -0.10,
            0.02,
            0.10,
            -0.10,
            0.40,
            0.60,
            -0.10,
            0.15,
            -0.50,
            0.10,
            0.20,
            -0.30,
        ]
    )
    gsq = list(grad_sq) if grad_sq is not None else [0.30] * 24
    pack: dict[str, Any] = {
        "pack_format": "privateshot_knowledge_pack_v1",
        "pack_version": pack_version,
        "schema_version": 4,
        "privacy_guarantee": "ZERO_PII_NO_HASHES_NO_NAMES_NO_RAW_DIGITS",
        "s1_dim": 24,
        "s1_seed_confidence": confidence,
        "s1_delta_w": dw,
        "s1_grad_sq": gsq,
        "ner_sensitivity_bias": 0.04,
        "adj_gap_multiplier": 2.2,
        "min_name_letters": 3,
        "auto_promote_ambiguous_initials": False,
        "auto_promote_honorific_single": True,
        "auto_promote_truncated": False,
        "auto_promote_wide_gap": True,
        "custom_structural_regexes": (
            list(regexes) if regexes is not None else ["#shape:Z:4,2,2,2", r"^[A-Z]{2}-\d{4,8}$"]
        ),
        "meta": {
            "training_samples": 60,
            "corpus_type": "exported_layer_b",
        },
    }
    pack.update(overrides)
    return pack


def test_real_seed_knowledge_pack_validates_strictly() -> None:
    res = hsk.validate_knowledge_pack_file(SEED_PACK)
    assert res.valid is True, f"Unexpected validation errors: {res.errors}"
    assert res.schema_version == 4
    assert res.s1_dim == 24
    assert res.pack_version >= 1
    assert 0.0 < res.l2_norm <= 3.2


def test_harmonize_16d_v3_onto_24d_base_preserves_new_dimensions() -> None:
    base = json.loads(SEED_PACK.read_text(encoding="utf-8"))
    v3_pack = _make_v3_pack(pack_version=2, confidence=0.65)

    harmonized, report = hsk.harmonize_packs(base, [v3_pack])

    assert harmonized["schema_version"] == 4
    assert harmonized["s1_dim"] == 24
    assert len(harmonized["s1_delta_w"]) == 24
    assert len(harmonized["s1_grad_sq"]) == 24
    assert harmonized["pack_version"] == max(base["pack_version"], v3_pack["pack_version"]) + 1

    # Dimensions 0..15 must be confidence-weighted blends of base and v3 pack
    w_base = base["s1_seed_confidence"]
    w_v3 = v3_pack["s1_seed_confidence"]
    for j in range(16):
        expected = hsk.clamp_s1_weight(
            j,
            (w_base * base["s1_delta_w"][j] + w_v3 * v3_pack["s1_delta_w"][j]) / (w_base + w_v3),
        )
        assert harmonized["s1_delta_w"][j] == pytest.approx(expected, abs=1e-5)

    # Dimensions 16..23 must seamlessly adopt the calibrated 24D base seed without dilution
    for j in range(16, 24):
        assert harmonized["s1_delta_w"][j] == pytest.approx(base["s1_delta_w"][j], abs=1e-6)
        assert harmonized["s1_grad_sq"][j] == pytest.approx(base["s1_grad_sq"][j], abs=1e-6)

    assert all(math.isfinite(w) for w in harmonized["s1_delta_w"])
    assert all(0.05 <= g <= 4.0 for g in harmonized["s1_grad_sq"])
    assert hsk.l2_norm(harmonized["s1_delta_w"]) <= 3.2

    assert harmonized["meta"]["harmonized_from_packs"] == 1
    assert harmonized["meta"]["schema_migrations"] == 1
    assert harmonized["meta"]["base_pack_version"] == base["pack_version"]
    assert report["schema_migrations"] == 1

    # Harmonized output itself must pass strict validation
    check = hsk.validate_knowledge_pack_text(json.dumps(harmonized))
    assert check.valid is True, check.errors


def test_harmonize_mixed_v3_and_v4_packs_is_deterministic_and_deduplicates_regexes() -> None:
    base = json.loads(SEED_PACK.read_text(encoding="utf-8"))
    v3_pack = _make_v3_pack(
        pack_version=2,
        confidence=0.40,
        grad_sq=[0.01] * 16,  # tests lower clamp -> 0.05
        regexes=["#shape:Z:4,2,2,2", r"^\d{3}-\d{4}$"],
    )
    v4_pack = _make_v4_pack(
        pack_version=5,
        confidence=0.60,
        grad_sq=[50.0] * 24,  # tests upper clamp -> 4.0
        regexes=["#shape:Z:4,2,2,2", r"^[A-Z]{2}-\d{4,8}$"],
    )

    harm_ab, report_ab = hsk.harmonize_packs(base, [v3_pack, v4_pack])
    harm_ba, _ = hsk.harmonize_packs(base, [v4_pack, v3_pack])

    # Numeric harmonization must be order-independent and deterministic
    assert harm_ab["s1_delta_w"] == harm_ba["s1_delta_w"]
    assert harm_ab["s1_grad_sq"] == harm_ba["s1_grad_sq"]
    assert harm_ab["ner_sensitivity_bias"] == harm_ba["ner_sensitivity_bias"]
    assert harm_ab["adj_gap_multiplier"] == harm_ba["adj_gap_multiplier"]
    assert harm_ab["min_name_letters"] == 2
    assert harm_ab["pack_version"] == 6

    # Auto-promote flags use logical OR
    assert harm_ab["auto_promote_ambiguous_initials"] is True
    assert harm_ab["auto_promote_honorific_single"] is True
    assert harm_ab["auto_promote_truncated"] is False
    assert harm_ab["auto_promote_wide_gap"] is True

    # s1_grad_sq clamped strictly to [0.05, 4.0]
    assert all(0.05 <= g <= 4.0 for g in harm_ab["s1_grad_sq"])
    assert harm_ab["s1_grad_sq"][16] == pytest.approx(4.0, abs=1e-6)

    # Deduplicated structural regexes in deterministic order
    assert harm_ab["custom_structural_regexes"] == [
        "#shape:Z:4,2,2,2",
        r"^\d{3}-\d{4}$",
        r"^[A-Z]{2}-\d{4,8}$",
    ]
    assert report_ab["harmonized_from_packs"] == 2
    assert report_ab["schema_migrations"] == 1
    assert harm_ab["meta"]["training_samples"] == base["meta"]["training_samples"] + 40 + 60


def test_harmonize_multiple_packs_enforces_l2_ceiling_clamp() -> None:
    # Base 24D pack: valid L2 <= 3.2, with strong calibrated weights concentrated in dims 16..23
    base_dw = [0.0] * 16 + [0.80, 0.85, -0.50, 0.50, -1.10, 0.45, 0.80, -1.00]
    assert hsk.l2_norm(base_dw) <= 3.2
    base = _make_v4_pack(pack_version=1, confidence=0.05, delta_w=base_dw)

    # Two valid 16D packs: each has L2 <= 3.2 concentrated in dims 0..15.
    # Combining their dims 0..15 with base's dims 16..23 pushes pre-clamp L2 > 3.2!
    v3_dw = [
        1.10,
        -1.00,
        -0.95,
        1.10,
        0.90,
        0.90,
        0.85,
        0.85,
        0.80,
        0.40,
        0.80,
        0.75,
        -0.75,
        0.40,
        0.75,
        -0.75,
    ]
    # Scale v3_dw to be strictly valid (L2 ~ 3.10 <= 3.2)
    scale = 3.10 / hsk.l2_norm(v3_dw)
    v3_dw = [round(hsk.clamp_s1_weight(i, w * scale), 6) for i, w in enumerate(v3_dw)]
    assert hsk.l2_norm(v3_dw) <= 3.2

    pack_a = _make_v3_pack(pack_version=2, confidence=0.95, delta_w=v3_dw)
    pack_b = _make_v3_pack(pack_version=3, confidence=0.90, delta_w=v3_dw)

    harmonized, report = hsk.harmonize_packs(base, [pack_a, pack_b])

    assert report["pre_clamp_l2_norm"] > 3.2
    assert report["l2_clamped"] is True
    assert hsk.l2_norm(harmonized["s1_delta_w"]) <= 3.2 + 1e-9
    assert report["l2_norm"] <= 3.2
    assert hsk.validate_knowledge_pack_text(json.dumps(harmonized)).valid is True


@pytest.mark.parametrize(
    ("mutator", "expected_fragment"),
    [
        (
            lambda p: p.update({"learned_name_hashes": ["h_0123456789abcdef"]}),
            "learned_name_hashes",
        ),
        (
            lambda p: p.update({"learned_safe_hashes": ["h_fedcba9876543210"]}),
            "learned_safe_hashes",
        ),
        (
            lambda p: p.update({"hash_key_dpapi": "AQAAANCMnd8BFdER"}),
            "hash_key_dpapi",
        ),
        (
            lambda p: p.update({"legacy_custom_payload": [1, 2, 3]}),
            "legacy_",
        ),
        (
            lambda p: p["meta"].update({"generator": "h_0123456789abcdef"}),
            "h_<hex>",
        ),
        (
            lambda p: p.update({"custom_structural_regexes": [r"^Mueller-\d{4}$"]}),
            "regex validator rejected",
        ),
        (
            lambda p: p.update({"custom_structural_regexes": [r"^(\d+)+$"]}),
            "regex validator rejected",
        ),
        (
            lambda p: p.update({"custom_structural_regexes": [r"^(\d{1,3})+$"]}),
            "regex validator rejected",
        ),
        (
            lambda p: p.update({"custom_structural_regexes": ["#shape:X:4,4"]}),
            "regex validator rejected",
        ),
        (
            lambda p: p.update({"unexpected_field": 123}),
            "Unknown or disallowed key",
        ),
        (
            lambda p: p["meta"].update({"corpus_type": "user@example"}),
            "'@'",
        ),
        (
            lambda p: p["s1_delta_w"].__setitem__(1, 1.5),
            "out of bounds",
        ),
        (
            lambda p: p["s1_delta_w"].__setitem__(0, -0.5),
            "anti-poisoning bounds",
        ),
        (
            lambda p: p.update(
                {
                    "s1_delta_w": [
                        1.0,
                        1.0,
                        1.0,
                        1.0,
                        1.0,
                        1.0,
                        1.0,
                        1.0,
                        1.0,
                        0.4,
                        1.0,
                        1.0,
                        1.0,
                        0.4,
                        1.0,
                        1.0,
                    ]
                    + [0.0] * 8
                }
            ),
            "L2 norm exceeds",
        ),
    ],
)
def test_zero_pii_validator_rejects_poisoned_packs(mutator: Any, expected_fragment: str) -> None:
    pack = copy.deepcopy(_make_v4_pack())
    mutator(pack)
    raw = json.dumps(pack)
    res = hsk.validate_knowledge_pack_text(raw)
    assert res.valid is False
    assert any(expected_fragment in err for err in res.errors), f"Got errors: {res.errors}"


def test_zero_pii_validator_rejects_nan_inf_and_abs_paths() -> None:
    base_pack = _make_v4_pack()

    # Non-finite JSON constants (NaN / Infinity)
    nan_json = json.dumps(base_pack).replace("0.3,", "NaN,", 1)
    res_nan = hsk.validate_knowledge_pack_text(nan_json)
    assert res_nan.valid is False

    inf_json = json.dumps(base_pack).replace("0.3,", "Infinity,", 1)
    res_inf = hsk.validate_knowledge_pack_text(inf_json)
    assert res_inf.valid is False

    # Absolute path embedded in JSON
    abs_pack = copy.deepcopy(base_pack)
    abs_pack["meta"]["corpus_type"] = "/" + "home/" + "sample_dir"
    res_path = hsk.validate_knowledge_pack_text(json.dumps(abs_pack))
    assert res_path.valid is False
    assert any("absolute filesystem path" in err for err in res_path.errors)


def test_cli_validate_dry_run_and_write_roundtrip(tmp_path: Path) -> None:
    # 1. --validate-only on real base seed
    val_res = subprocess.run(
        [sys.executable, str(SCRIPT), "--validate-only", str(SEED_PACK)],
        capture_output=True,
        text=True,
        encoding="utf-8",
        check=False,
    )
    assert val_res.returncode == 0, val_res.stdout + val_res.stderr
    val_json = json.loads(val_res.stdout)
    assert val_json["valid"] is True
    assert val_json["s1_dim"] == 24

    # Prepare synthetic v3 and v4 packs in tmp_path
    v3_path = tmp_path / "pack_v3.json"
    v4_path = tmp_path / "pack_v4.json"
    v3_path.write_text(json.dumps(_make_v3_pack()), encoding="utf-8")
    v4_path.write_text(json.dumps(_make_v4_pack()), encoding="utf-8")

    # 2. --dry-run must NOT write --out even when --out is given
    dry_out = tmp_path / "should_not_exist.json"
    dry_res = subprocess.run(
        [
            sys.executable,
            str(SCRIPT),
            "--base",
            str(SEED_PACK),
            "--pack",
            str(v3_path),
            "--pack",
            str(v4_path),
            "--out",
            str(dry_out),
            "--dry-run",
        ],
        capture_output=True,
        text=True,
        encoding="utf-8",
        check=False,
    )
    assert dry_res.returncode == 0, dry_res.stdout + dry_res.stderr
    dry_json = json.loads(dry_res.stdout)
    assert dry_json["ok"] is True
    assert dry_json["dry_run"] is True
    assert dry_json["written"] is False
    assert dry_json["harmonized_from_packs"] == 2
    assert dry_json["schema_migrations"] == 1
    assert "harmonized_pack" in dry_json
    assert not dry_out.exists()

    # 3. --out writes harmonized pack that passes --validate-only
    out_path = tmp_path / "harmonized_seed.json"
    write_res = subprocess.run(
        [
            sys.executable,
            str(SCRIPT),
            "--base",
            str(SEED_PACK),
            "--pack",
            str(v3_path),
            "--pack",
            str(v4_path),
            "--out",
            str(out_path),
        ],
        capture_output=True,
        text=True,
        encoding="utf-8",
        check=False,
    )
    assert write_res.returncode == 0, write_res.stdout + write_res.stderr
    write_json = json.loads(write_res.stdout)
    assert write_json["ok"] is True
    assert write_json["written"] is True
    assert write_json["dry_run"] is False
    assert out_path.is_file()

    reval_res = subprocess.run(
        [sys.executable, str(SCRIPT), "--validate-only", str(out_path)],
        capture_output=True,
        text=True,
        encoding="utf-8",
        check=False,
    )
    assert reval_res.returncode == 0, reval_res.stdout + reval_res.stderr
    assert json.loads(reval_res.stdout)["valid"] is True

    # 4. Poisoned pack fails CLI with exit code 1 and does not create output file
    bad_path = tmp_path / "poisoned_pack.json"
    bad_pack = _make_v4_pack()
    bad_pack["learned_name_hashes"] = ["h_0123456789abcdef"]
    bad_path.write_text(json.dumps(bad_pack), encoding="utf-8")

    bad_out = tmp_path / "never_written.json"
    bad_res = subprocess.run(
        [
            sys.executable,
            str(SCRIPT),
            "--base",
            str(SEED_PACK),
            "--pack",
            str(bad_path),
            "--out",
            str(bad_out),
        ],
        capture_output=True,
        text=True,
        encoding="utf-8",
        check=False,
    )
    assert bad_res.returncode == 1
    assert json.loads(bad_res.stdout)["ok"] is False
    assert not bad_out.exists()
