"""Automated regression tests for System-1 24D EMA-RMSProp & Zero-PII Knowledge Pack Rollout."""

from __future__ import annotations

import json
import os
import re
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
EXE = ROOT / "build" / "PrivateShot.exe"
SEED_PACK = ROOT / "models" / "privateshot_seed_knowledge.json"


def _require_exe() -> Path:
    if not EXE.is_file():
        pytest.skip("PrivateShot.exe not built on this host (run build_native.py first)")
    return EXE


def test_shipped_seed_knowledge_pack_schema_and_zero_pii() -> None:
    assert SEED_PACK.is_file(), "models/privateshot_seed_knowledge.json must exist"
    raw = SEED_PACK.read_text(encoding="utf-8")
    data = json.loads(raw)

    assert data["pack_format"] == "privateshot_knowledge_pack_v1"
    assert data["pack_version"] >= 1
    assert data["privacy_guarantee"] == "ZERO_PII_NO_HASHES_NO_NAMES_NO_RAW_DIGITS"
    assert data["s1_dim"] == 24
    assert len(data["s1_delta_w"]) == 24
    assert len(data["s1_grad_sq"]) == 24
    assert 0.05 <= data["s1_seed_confidence"] <= 1.0
    assert -0.04 <= data["ner_sensitivity_bias"] <= 0.25
    assert 1.8 <= data["adj_gap_multiplier"] <= 2.35
    assert 2 <= data["min_name_letters"] <= 4

    # Strict Layer-A prohibition: zero hashes, zero DPAPI keys, zero emails
    forbidden_keys = {
        "learned_name_hashes",
        "learned_safe_hashes",
        "learned_pair_hashes",
        "legacy_name_hashes",
        "legacy_safe_hashes",
        "safe_dismiss_counts",
        "hash_key_dpapi",
        "hash_scheme",
    }
    assert forbidden_keys.isdisjoint(data.keys())
    assert not re.search(r"\bh_[0-9a-fA-F]{8,}\b", raw)
    assert "@" not in raw
    assert sum(w * w for w in data["s1_delta_w"]) ** 0.5 <= 3.2
    assert all(0.04 <= g <= 6.0 for g in data["s1_grad_sq"])


def test_inspect_resources_reports_embedded_seed_and_zero_network() -> None:
    exe = _require_exe()
    res = subprocess.run([str(exe), "--inspect-resources"], capture_output=True, text=True, check=True)
    info = json.loads(res.stdout)
    assert info["initialized"] is True
    assert info["zero_network_dlls"] is True
    assert info["seed_knowledge_loaded"] is True
    assert info["seed_knowledge_version"] >= 1
    assert info["seed_knowledge_bytes"] > 200


def test_native_knowledge_pack_selftest_passes() -> None:
    exe = _require_exe()
    res = subprocess.run(
        [str(exe), "--test-knowledge-pack"],
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=120,
        check=False,
    )
    assert res.returncode == 0, f"--test-knowledge-pack failed ({res.returncode}):\n{res.stdout}\n{res.stderr}"
    assert "[PASS] Zero-PII Knowledge Pack & 24D EMA-RMSProp verified" in res.stdout


def test_cli_validate_export_and_merge_roundtrip(tmp_path: Path) -> None:
    exe = _require_exe()

    # 1. Shipped seed validates cleanly via CLI
    val = subprocess.run(
        [str(exe), "--validate-knowledge-pack", str(SEED_PACK)],
        capture_output=True,
        text=True,
        encoding="utf-8",
        check=False,
    )
    assert val.returncode == 0, val.stdout + val.stderr
    vjson = json.loads(val.stdout)
    assert vjson["valid"] is True
    assert vjson["s1_dim"] == 24

    # 2. Export Layer-B pack from isolated local DB
    src_db = tmp_path / "src_heuristics.json"
    exp_pack = tmp_path / "exported_pack.json"
    env_src = dict(os.environ, PRIVATESHOT_HEURISTICS_PATH=str(src_db))
    exp = subprocess.run(
        [str(exe), "--export-knowledge-pack", str(exp_pack)],
        env=env_src,
        capture_output=True,
        text=True,
        encoding="utf-8",
        check=False,
    )
    assert exp.returncode == 0, exp.stdout + exp.stderr
    assert json.loads(exp.stdout)["ok"] is True
    assert exp_pack.is_file()

    # 3. Validate exported pack via CLI
    val2 = subprocess.run(
        [str(exe), "--validate-knowledge-pack", str(exp_pack)],
        capture_output=True,
        text=True,
        encoding="utf-8",
        check=False,
    )
    assert val2.returncode == 0, val2.stdout + val2.stderr
    assert json.loads(val2.stdout)["valid"] is True

    # 4. Merge into fresh isolated DB
    dst_db = tmp_path / "dst_heuristics.json"
    env_dst = dict(os.environ, PRIVATESHOT_HEURISTICS_PATH=str(dst_db))
    mrg = subprocess.run(
        [str(exe), "--merge-knowledge-pack", str(exp_pack)],
        env=env_dst,
        capture_output=True,
        text=True,
        encoding="utf-8",
        check=False,
    )
    assert mrg.returncode == 0, mrg.stdout + mrg.stderr
    assert json.loads(mrg.stdout)["ok"] is True
    assert dst_db.is_file()
    saved_dst = json.loads(dst_db.read_text(encoding="utf-8"))
    assert saved_dst["schema_version"] == 4
    assert saved_dst["s1_dim"] == 24
    assert len(saved_dst["s1_delta_w"]) == 24

    # 5. Tampered pack with Layer-A hash or raw digits MUST be rejected by BOTH --validate and --merge
    bad_pack = tmp_path / "bad_pack.json"
    bad_data = json.loads(exp_pack.read_text(encoding="utf-8"))
    bad_data["learned_name_hashes"] = ["h_0123456789abcdef"]
    bad_pack.write_text(json.dumps(bad_data), encoding="utf-8")

    bad_val = subprocess.run(
        [str(exe), "--validate-knowledge-pack", str(bad_pack)],
        capture_output=True,
        text=True,
        encoding="utf-8",
        check=False,
    )
    assert bad_val.returncode != 0
    assert json.loads(bad_val.stdout)["valid"] is False

    bad_mrg = subprocess.run(
        [str(exe), "--merge-knowledge-pack", str(bad_pack)],
        env=env_dst,
        capture_output=True,
        text=True,
        encoding="utf-8",
        check=False,
    )
    assert bad_mrg.returncode != 0
    assert json.loads(bad_mrg.stdout)["ok"] is False


def test_merge_into_own_profile_asks_before_writing() -> None:
    """Without PRIVATESHOT_HEURISTICS_PATH the merge names its target and waits for "Ja" first."""
    source = (ROOT / "src" / "native" / "main_win32.cpp").read_text(encoding="utf-8")
    parse_loop = source.split("for (int i = 1; i < argc; ++i) {", 1)[1].split("if (cli_yes && cli_merge_pack.empty())", 1)[0]
    assert 'L"--yes"' in parse_loop
    assert 'L"--merge-knowledge-pack"' in parse_loop
    merge_exec = source.split("if (!cli_merge_pack.empty()) {", 1)[1].split("HANDLE session_mutex", 1)[0]
    assert merge_exec.index("ConfirmMergeIntoOwnProfile()") < merge_exec.index("MergeKnowledgePackFile(")
    assert "!cli_yes" in merge_exec
    assert "PRIVATESHOT_HEURISTICS_PATH" in merge_exec
    # The question lives in the CLI part, which wmain reaches through the shared unit.
    cli = (ROOT / "src" / "native" / "win32_cli_devtools.h").read_text(encoding="utf-8")
    assert "bool ConfirmMergeIntoOwnProfile()" in cli
    assert "own learning profile" in cli


def test_merge_into_own_profile_declines_without_answer() -> None:
    """A closed stdin answers nothing: the command reports the cancellation and writes no profile."""
    exe = _require_exe()
    env = {k: v for k, v in os.environ.items() if k != "PRIVATESHOT_HEURISTICS_PATH"}
    res = subprocess.run(
        [str(exe), "--merge-knowledge-pack", str(SEED_PACK)],
        env=env,
        input="",
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=120,
        check=False,
    )
    assert res.returncode != 0
    assert json.loads(res.stdout)["error"] == "cancelled_before_write"
    assert "own learning profile" in res.stderr
