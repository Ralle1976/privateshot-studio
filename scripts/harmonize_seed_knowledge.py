"""Zero-PII Knowledge Pack validator and 16D (v3) -> 24D (v4) seed harmonizer.

Mirrors the Layer-B schema and anti-poisoning invariants from
`src/native/privateshot_inference.cpp` so anonymized knowledge packs from older
16D (`schema_version = 3`) and current 24D (`schema_version = 4`) builds can be
validated and deterministically harmonized with the 24D base seed.

Examples:
    python scripts/harmonize_seed_knowledge.py --validate-only models/privateshot_seed_knowledge.json
    python scripts/harmonize_seed_knowledge.py --base models/privateshot_seed_knowledge.json --pack p1.json --dry-run
    python scripts/harmonize_seed_knowledge.py --base models/privateshot_seed_knowledge.json --pack p1.json --out out.json
"""

from __future__ import annotations

import argparse
import json
import math
import re
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Sequence

PACK_FORMAT = "privateshot_knowledge_pack_v1"
PRIVACY_GUARANTEE = "ZERO_PII_NO_HASHES_NO_NAMES_NO_RAW_DIGITS"

S1_DIM_V3 = 16
S1_DIM_V4 = 24
S1_MAX_L2_NORM = 3.2
S1_GRAD_SQ_VALID_MIN = 0.01
S1_GRAD_SQ_VALID_MAX = 1000.0
S1_GRAD_SQ_HARMONIZED_MIN = 0.05
S1_GRAD_SQ_HARMONIZED_MAX = 4.0

MAX_PACK_BYTES = 262_144
MAX_CUSTOM_REGEXES = 256
MAX_CUSTOM_REGEX_LEN = 128

ALLOWED_TOP_KEYS = frozenset(
    {
        "pack_format",
        "pack_version",
        "schema_version",
        "privacy_guarantee",
        "s1_dim",
        "s1_seed_confidence",
        "s1_delta_w",
        "s1_grad_sq",
        "ner_sensitivity_bias",
        "adj_gap_multiplier",
        "min_name_letters",
        "auto_promote_ambiguous_initials",
        "auto_promote_honorific_single",
        "auto_promote_truncated",
        "auto_promote_wide_gap",
        "custom_structural_regexes",
        "meta",
    }
)

AUTO_PROMOTE_KEYS = (
    "auto_promote_ambiguous_initials",
    "auto_promote_honorific_single",
    "auto_promote_truncated",
    "auto_promote_wide_gap",
)

ALLOWED_META_STR_KEYS = frozenset({"corpus_type", "generator"})
ALLOWED_META_INT_KEYS = frozenset(
    {
        "training_samples",
        "harmonized_from_packs",
        "schema_migrations",
        "base_pack_version",
    }
)
ALLOWED_META_FLOAT_KEYS = frozenset({"benchmark_f1", "benchmark_precision", "benchmark_recall"})
ALLOWED_META_KEYS = ALLOWED_META_STR_KEYS | ALLOWED_META_INT_KEYS | ALLOWED_META_FLOAT_KEYS

FORBIDDEN_SUBSTRINGS = (
    "learned_name_hashes",
    "learned_safe_hashes",
    "learned_pair_hashes",
    "legacy_name_hashes",
    "legacy_safe_hashes",
    "safe_dismiss_counts",
    "hash_key_dpapi",
    "hash_scheme",
)

_RE_LEGACY_KEY = re.compile(r'"legacy_[A-Za-z0-9_]+"\s*:')
_RE_HASH_FP = re.compile(r"\bh_[0-9a-fA-F]{8,}\b")
_RE_WIN_ABS_PATH = re.compile(r"[A-Za-z]:(?:\\\\|\\|/)")
_RE_UNC_PATH = re.compile(r"\\\\\\\\|//|\\/")  # two backslashes once decoded; two forward slashes, as they stand or with the slash escaped, as the native gate takes it
_RE_UNIX_ABS_PATH = re.compile(r"/" + r"(?:home|Users)/")
_RE_SHAPE_STRICT = re.compile(r"^#shape:[PZN]:(\d{1,2})(?:,(\d{1,2})){1,7}$")
_RE_SAFE_META_STR = re.compile(r"^[a-z0-9_.\-]{1,48}$")
_RE_RAW_DIGITS4 = re.compile(r"\d{4,}")


@dataclass(frozen=True)
class ValidationResult:
    valid: bool
    errors: tuple[str, ...]
    pack: dict[str, Any] | None = None
    pack_version: int = 0
    schema_version: int = 0
    s1_dim: int = 0
    l2_norm: float = 0.0
    regex_count: int = 0
    s1_seed_confidence: float = 0.0


def _is_strict_int(value: Any) -> bool:
    return isinstance(value, int) and not isinstance(value, bool)


def _is_finite_number(value: Any) -> bool:
    return isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(float(value))


def clamp_s1_weight(idx: int, value: float) -> float:
    """Mirror `ClampS1WeightGlobal` from `src/native/privateshot_inference.cpp`."""
    if not math.isfinite(value):
        return 0.0
    lo = -1.2
    hi = 1.2
    if idx in (0, 3):
        lo = 0.0
    elif idx in (4, 7, 8, 9, 10, 11, 13, 14):
        lo = -0.05
    elif idx == 16:
        lo, hi = 0.0, 0.85
    elif idx == 17:
        lo, hi = 0.0, 0.90
    elif idx == 18:
        lo, hi = -0.60, 0.40
    elif idx == 19:
        lo, hi = -0.05, 0.55
    elif idx == 20:
        lo, hi = -1.20, 0.0
    elif idx == 21:
        lo, hi = -0.10, 0.50
    elif idx == 22:
        lo, hi = -0.05, 0.85
    elif idx == 23:
        lo, hi = -1.10, 0.0
    if idx in (9, 13):
        hi = 0.45
    return max(lo, min(hi, float(value)))


def l2_norm(values: Sequence[float]) -> float:
    return math.sqrt(sum(float(v) * float(v) for v in values))


def enforce_s1_norm_ceiling(
    weights: Sequence[float],
    max_l2: float = S1_MAX_L2_NORM,
) -> tuple[list[float], bool]:
    """Clamp per-dimension bounds and project L2 norm onto the `max_l2` ball."""
    clamped = [clamp_s1_weight(i, float(v)) for i, v in enumerate(weights)]
    norm = l2_norm(clamped)
    if norm > max_l2 and norm > 1e-9:
        scale = max_l2 / norm
        scaled = [clamp_s1_weight(i, w * scale) for i, w in enumerate(clamped)]
        return scaled, True
    return clamped, False


def has_nested_quantifier(pattern: str) -> bool:
    """Detect backtracking-prone nested quantifiers such as `(\\d+)+` or `(\\d{1,4})+`."""
    group_has_quant: list[bool] = []
    in_class = False
    i = 0
    n = len(pattern)
    while i < n:
        c = pattern[i]
        if c == "\\":
            i += 2
            continue
        if in_class:
            if c == "]":
                in_class = False
            i += 1
            continue
        if c == "[":
            in_class = True
            i += 1
            continue
        if c == "(":
            group_has_quant.append(False)
            i += 1
            continue
        if c == ")":
            had_inner_quant = group_has_quant.pop() if group_has_quant else False
            nxt = pattern[i + 1] if i + 1 < n else ""
            outer_quant = nxt in ("+", "*", "{")
            if had_inner_quant and outer_quant:
                return True
            if group_has_quant and (had_inner_quant or outer_quant):
                group_has_quant[-1] = True
            i += 1
            continue
        if c in ("+", "*") and group_has_quant:
            group_has_quant[-1] = True
        elif c == "{" and group_has_quant:
            rb = pattern.find("}", i + 1)
            if rb != -1:
                body = pattern[i + 1 : rb]
                if body and all(ch.isdigit() or ch == "," for ch in body):
                    group_has_quant[-1] = True
                    i = rb + 1
                    continue
        i += 1
    return False


def is_zero_pii_knowledge_pack_regex(rx: str) -> bool:
    """Mirror `IsZeroPiiKnowledgePackRegex` from `src/native/privateshot_inference.cpp`."""
    if not isinstance(rx, str) or not rx or len(rx) > MAX_CUSTOM_REGEX_LEN:
        return False
    if has_nested_quantifier(rx):
        return False

    if rx.startswith("#shape:"):
        if not _RE_SHAPE_STRICT.match(rx):
            return False
        parts = rx.split(":", 2)[2].split(",")
        lengths: list[int] = []
        for token in parts:
            try:
                val = int(token)
            except ValueError:
                return False
            if val < 1 or val > 20 or str(val) != token:
                return False
            lengths.append(val)
        return 2 <= len(lengths) <= 8 and 4 <= sum(lengths) <= 24

    if len(rx) < 4 or not rx.startswith("^") or not rx.endswith("$"):
        return False
    if r"\d" not in rx:
        return False

    i = 1
    end = len(rx) - 1
    has_digit_class = False
    while i < end:
        if rx.startswith(r"\d", i):
            has_digit_class = True
            i += 2
        elif rx.startswith(("[A-Z]", "[a-z]", "[0-9]"), i):
            if rx.startswith("[0-9]", i):
                has_digit_class = True
            i += 5
        elif rx.startswith("[A-Za-z]", i):
            i += 8
        elif rx.startswith((r"\/", r"\.", r"\-"), i):
            i += 2
            continue
        elif rx[i] in ("-", "_", "/"):
            i += 1
            continue
        else:
            return False

        if i < end and rx[i] == "{":
            rb = rx.find("}", i + 1)
            if rb == -1 or rb >= end or rb == i + 1:
                return False
            q = rx[i + 1 : rb]
            if "," not in q:
                try:
                    n1 = int(q)
                except ValueError:
                    return False
                if n1 < 1 or n1 > 24 or str(n1) != q:
                    return False
            else:
                q_parts = q.split(",")
                if len(q_parts) != 2:
                    return False
                s1, s2 = q_parts
                try:
                    n1 = int(s1)
                    n2 = int(s2)
                except ValueError:
                    return False
                if n1 < 1 or n2 < n1 or n2 > 24 or str(n1) != s1 or str(n2) != s2:
                    return False
            i = rb + 1

    if not has_digit_class:
        return False
    try:
        re.compile(rx)
    except re.error:
        return False
    return True


def _reject_json_constant(token: str) -> Any:
    raise ValueError(f"Non-finite JSON constant rejected: {token}")


def _no_duplicate_keys_hook(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
    out: dict[str, Any] = {}
    for k, v in pairs:
        if k in out:
            raise ValueError(f"Duplicate JSON key: {k}")
        out[k] = v
    return out


def _prescan_raw_json(raw_text: str) -> list[str]:
    errors: list[str] = []
    encoded_size = len(raw_text.encode("utf-8"))
    if encoded_size == 0 or encoded_size > MAX_PACK_BYTES:
        errors.append("Knowledge pack is empty or exceeds 256 KB size limit.")
        return errors

    for forb in FORBIDDEN_SUBSTRINGS:
        if forb in raw_text:
            errors.append(f"Zero-PII violation: forbidden Layer-A token detected: {forb}")
    if _RE_LEGACY_KEY.search(raw_text):
        errors.append("Zero-PII violation: forbidden legacy_* key detected in knowledge pack.")
    if _RE_WIN_ABS_PATH.search(raw_text) or _RE_UNC_PATH.search(raw_text) or _RE_UNIX_ABS_PATH.search(raw_text):
        errors.append("Zero-PII violation: absolute filesystem path detected in knowledge pack.")
    if _RE_HASH_FP.search(raw_text):
        errors.append("Zero-PII violation: hash fingerprint token (h_<hex>) found in knowledge pack.")
    if "@" in raw_text:
        errors.append("Zero-PII violation: '@' character (email/handle) is forbidden in knowledge pack.")
    return errors


def validate_knowledge_pack_dict(data: Any) -> ValidationResult:
    """Validate an already-parsed knowledge pack dictionary against Layer-B invariants."""
    if not isinstance(data, dict) or not data:
        return ValidationResult(valid=False, errors=("Knowledge pack must be a non-empty JSON object.",))

    errors: list[str] = []
    for key in data:
        if key.startswith("legacy_"):
            errors.append(f"Zero-PII violation: forbidden legacy_* key in knowledge pack: {key}")
        elif key not in ALLOWED_TOP_KEYS:
            errors.append(f"Unknown or disallowed key in knowledge pack: {key}")

    for req in ("pack_format", "pack_version", "s1_delta_w", "s1_grad_sq"):
        if req not in data:
            errors.append(f"Missing required field: {req}")

    if "pack_format" in data and data["pack_format"] != PACK_FORMAT:
        errors.append(f"Invalid pack_format (expected {PACK_FORMAT}).")

    if "privacy_guarantee" in data and data["privacy_guarantee"] != PRIVACY_GUARANTEE:
        errors.append("Invalid privacy_guarantee string.")

    pack_version = 0
    if "pack_version" in data:
        pv = data["pack_version"]
        if not _is_strict_int(pv) or pv < 1 or pv > 100_000:
            errors.append("pack_version must be an integer in [1, 100000].")
        else:
            pack_version = pv

    dw_raw = data.get("s1_delta_w")
    gsq_raw = data.get("s1_grad_sq")
    dw_clean: list[float] = []
    gsq_clean: list[float] = []
    eff_dim = 0

    if not isinstance(dw_raw, list) or len(dw_raw) not in (S1_DIM_V3, S1_DIM_V4):
        errors.append("s1_delta_w must be a numeric array of length 16 or 24.")
    else:
        eff_dim = len(dw_raw)
        for idx, val in enumerate(dw_raw):
            if not _is_finite_number(val):
                errors.append(f"s1_delta_w[{idx}] must be a finite number.")
                continue
            fv = float(val)
            if fv < -1.2 - 1e-4 or fv > 1.2 + 1e-4:
                errors.append(f"s1_delta_w[{idx}] out of bounds [-1.2, 1.2]: {fv}")
                continue
            cw = clamp_s1_weight(idx, fv)
            if abs(fv - cw) > 1e-4:
                errors.append(f"s1_delta_w[{idx}] violates anti-poisoning bounds: {fv}")
                continue
            dw_clean.append(cw)

    if not isinstance(gsq_raw, list) or (eff_dim and len(gsq_raw) != eff_dim):
        errors.append("s1_grad_sq must be a numeric array matching s1_delta_w length.")
    else:
        for idx, val in enumerate(gsq_raw):
            if not _is_finite_number(val):
                errors.append(f"s1_grad_sq[{idx}] must be a finite number.")
                continue
            gv = float(val)
            if gv < S1_GRAD_SQ_VALID_MIN or gv > S1_GRAD_SQ_VALID_MAX:
                errors.append(
                    f"s1_grad_sq[{idx}] out of valid range [{S1_GRAD_SQ_VALID_MIN}, {S1_GRAD_SQ_VALID_MAX}]: {gv}"
                )
                continue
            gsq_clean.append(gv)

    norm = l2_norm(dw_clean) if len(dw_clean) == eff_dim and eff_dim > 0 else 0.0
    if len(dw_clean) == eff_dim and eff_dim > 0 and norm > S1_MAX_L2_NORM + 1e-6:
        errors.append(f"s1_delta_w L2 norm exceeds safe ceiling ({S1_MAX_L2_NORM}): {norm:.6f}")

    if "s1_dim" in data:
        sd = data["s1_dim"]
        if not _is_strict_int(sd) or sd not in (S1_DIM_V3, S1_DIM_V4):
            errors.append("s1_dim must be 16 or 24.")
        elif eff_dim and sd != eff_dim:
            errors.append(f"s1_dim ({sd}) does not match s1_delta_w length ({eff_dim}).")

    schema_version = 3 if eff_dim == S1_DIM_V3 else 4
    if "schema_version" in data:
        sv = data["schema_version"]
        if not _is_strict_int(sv) or sv < 3 or sv > 10:
            errors.append("schema_version must be an integer in [3, 10].")
        else:
            schema_version = sv

    s1_seed_confidence = 0.35
    if "s1_seed_confidence" in data:
        sc = data["s1_seed_confidence"]
        if not _is_finite_number(sc) or not (0.05 <= float(sc) <= 1.0):
            errors.append("s1_seed_confidence must be a finite number in [0.05, 1.0].")
        else:
            s1_seed_confidence = float(sc)

    ner_sensitivity_bias = 0.0
    if "ner_sensitivity_bias" in data:
        nb = data["ner_sensitivity_bias"]
        if not _is_finite_number(nb) or not (-0.04 <= float(nb) <= 0.25):
            errors.append("ner_sensitivity_bias out of safe bounds [-0.04, 0.25].")
        else:
            ner_sensitivity_bias = float(nb)

    adj_gap_multiplier = 2.1
    if "adj_gap_multiplier" in data:
        ag = data["adj_gap_multiplier"]
        if not _is_finite_number(ag) or not (1.8 <= float(ag) <= 2.35):
            errors.append("adj_gap_multiplier out of safe bounds [1.8, 2.35].")
        else:
            adj_gap_multiplier = float(ag)

    min_name_letters = 3
    if "min_name_letters" in data:
        mnl = data["min_name_letters"]
        if not _is_strict_int(mnl) or not (2 <= mnl <= 4):
            errors.append("min_name_letters must be an integer in [2, 4].")
        else:
            min_name_letters = mnl

    auto_promotes: dict[str, bool] = {}
    for ap_key in AUTO_PROMOTE_KEYS:
        if ap_key in data:
            if not isinstance(data[ap_key], bool):
                errors.append(f"Expected boolean for key: {ap_key}")
            else:
                auto_promotes[ap_key] = data[ap_key]
        else:
            auto_promotes[ap_key] = False

    clean_regexes: list[str] = []
    if "custom_structural_regexes" in data:
        rxs = data["custom_structural_regexes"]
        if not isinstance(rxs, list):
            errors.append("custom_structural_regexes must be an array of strings.")
        elif len(rxs) > MAX_CUSTOM_REGEXES:
            errors.append(f"custom_structural_regexes exceeds maximum count ({MAX_CUSTOM_REGEXES}).")
        else:
            seen_rx: set[str] = set()
            for rx in rxs:
                if not isinstance(rx, str) or not is_zero_pii_knowledge_pack_regex(rx):
                    errors.append(f"Zero-PII regex validator rejected rule: {rx!r}")
                    continue
                if rx not in seen_rx:
                    seen_rx.add(rx)
                    clean_regexes.append(rx)

    clean_meta: dict[str, Any] = {}
    if "meta" in data:
        meta = data["meta"]
        if not isinstance(meta, dict):
            errors.append("meta must be a JSON object.")
        else:
            for mk, mv in meta.items():
                if mk.startswith("legacy_") or mk not in ALLOWED_META_KEYS:
                    errors.append(f"Unknown or disallowed key in meta: {mk}")
                    continue
                if mk in ALLOWED_META_STR_KEYS:
                    if (
                        not isinstance(mv, str)
                        or not _RE_SAFE_META_STR.match(mv)
                        or _RE_RAW_DIGITS4.search(mv)
                    ):
                        errors.append(f"Unsafe string value in meta.{mk}")
                        continue
                    clean_meta[mk] = mv
                elif mk in ALLOWED_META_INT_KEYS:
                    if not _is_strict_int(mv) or mv < 0:
                        errors.append(f"Expected non-negative integer for meta.{mk}")
                        continue
                    clean_meta[mk] = mv
                elif mk in ALLOWED_META_FLOAT_KEYS:
                    if not _is_finite_number(mv) or not (0.0 <= float(mv) <= 1.0):
                        errors.append(f"Expected finite number in [0.0, 1.0] for meta.{mk}")
                        continue
                    clean_meta[mk] = float(mv)

    if errors:
        return ValidationResult(valid=False, errors=tuple(errors))

    normalized: dict[str, Any] = {
        "pack_format": PACK_FORMAT,
        "pack_version": pack_version,
        "schema_version": schema_version,
        "privacy_guarantee": PRIVACY_GUARANTEE,
        "s1_dim": eff_dim,
        "s1_seed_confidence": s1_seed_confidence,
        "s1_delta_w": dw_clean,
        "s1_grad_sq": gsq_clean,
        "ner_sensitivity_bias": ner_sensitivity_bias,
        "adj_gap_multiplier": adj_gap_multiplier,
        "min_name_letters": min_name_letters,
        "auto_promote_ambiguous_initials": auto_promotes["auto_promote_ambiguous_initials"],
        "auto_promote_honorific_single": auto_promotes["auto_promote_honorific_single"],
        "auto_promote_truncated": auto_promotes["auto_promote_truncated"],
        "auto_promote_wide_gap": auto_promotes["auto_promote_wide_gap"],
        "custom_structural_regexes": clean_regexes,
        "meta": clean_meta,
    }
    return ValidationResult(
        valid=True,
        errors=(),
        pack=normalized,
        pack_version=pack_version,
        schema_version=schema_version,
        s1_dim=eff_dim,
        l2_norm=round(norm, 6),
        regex_count=len(clean_regexes),
        s1_seed_confidence=s1_seed_confidence,
    )


def validate_knowledge_pack_text(raw_text: str) -> ValidationResult:
    """Strictly parse and validate raw JSON text as a Zero-PII Layer-B Knowledge Pack."""
    pre_errors = _prescan_raw_json(raw_text)
    if pre_errors:
        return ValidationResult(valid=False, errors=tuple(pre_errors))

    try:
        parsed = json.loads(
            raw_text,
            parse_constant=_reject_json_constant,
            object_pairs_hook=_no_duplicate_keys_hook,
        )
    except (json.JSONDecodeError, ValueError) as exc:
        return ValidationResult(valid=False, errors=(f"Malformed or unsafe JSON: {exc}",))

    return validate_knowledge_pack_dict(parsed)


def validate_knowledge_pack_file(path: Path) -> ValidationResult:
    """Read and strictly validate a Knowledge Pack JSON file."""
    if not path.is_file():
        return ValidationResult(valid=False, errors=(f"File not found: {path.name}",))
    try:
        raw_text = path.read_text(encoding="utf-8")
    except OSError as exc:
        return ValidationResult(valid=False, errors=(f"Could not read file {path.name}: {exc}",))
    return validate_knowledge_pack_text(raw_text)


def _clamp(value: float, lo: float, hi: float) -> float:
    return max(lo, min(hi, value))


def harmonize_packs(
    base_pack: dict[str, Any],
    packs: Sequence[dict[str, Any]],
) -> tuple[dict[str, Any], dict[str, Any]]:
    """Deterministically harmonize 16D (v3) and 24D (v4) packs onto a 24D (v4) base seed.

    For dimensions `0..15`, all packs blend confidence-weighted with the base seed.
    For dimensions `16..23`, 16D (v3) packs do not dilute the base seed: if no 24D
    pack contributes, the calibrated 24D base-seed values are preserved seamlessly.
    """
    base_res = validate_knowledge_pack_dict(base_pack)
    if not base_res.valid or base_res.pack is None:
        raise ValueError(f"Invalid base pack: {'; '.join(base_res.errors)}")
    base = base_res.pack

    validated_packs: list[dict[str, Any]] = []
    for idx, raw_pack in enumerate(packs):
        res = validate_knowledge_pack_dict(raw_pack)
        if not res.valid or res.pack is None:
            raise ValueError(f"Invalid input pack #{idx + 1}: {'; '.join(res.errors)}")
        validated_packs.append(res.pack)

    base_migrated = base["s1_dim"] < S1_DIM_V4 or base["schema_version"] < 4
    base_dw = list(base["s1_delta_w"]) + [0.0] * (S1_DIM_V4 - base["s1_dim"])
    base_gsq = list(base["s1_grad_sq"]) + [0.15] * (S1_DIM_V4 - base["s1_dim"])
    w_base = float(base["s1_seed_confidence"])

    schema_migrations = int(base_migrated) + sum(
        1 for p in validated_packs if p["s1_dim"] < S1_DIM_V4 or p["schema_version"] < 4
    )

    blended_w: list[float] = []
    blended_g: list[float] = []
    for j in range(S1_DIM_V4):
        contributors = [p for p in validated_packs if j < p["s1_dim"]]
        if not contributors:
            w_j = clamp_s1_weight(j, base_dw[j])
            g_j = _clamp(base_gsq[j], S1_GRAD_SQ_HARMONIZED_MIN, S1_GRAD_SQ_HARMONIZED_MAX)
        else:
            total_w = w_base + sum(float(p["s1_seed_confidence"]) for p in contributors)
            w_num = w_base * base_dw[j] + sum(
                float(p["s1_seed_confidence"]) * p["s1_delta_w"][j] for p in contributors
            )
            g_num = w_base * base_gsq[j] + sum(
                float(p["s1_seed_confidence"]) * p["s1_grad_sq"][j] for p in contributors
            )
            w_j = clamp_s1_weight(j, w_num / total_w)
            g_j = _clamp(g_num / total_w, S1_GRAD_SQ_HARMONIZED_MIN, S1_GRAD_SQ_HARMONIZED_MAX)
        blended_w.append(w_j)
        blended_g.append(g_j)

    pre_clamp_l2 = l2_norm(blended_w)
    clamped_w, l2_clamped = enforce_s1_norm_ceiling(blended_w, S1_MAX_L2_NORM)
    final_w = [round(clamp_s1_weight(i, v), 6) for i, v in enumerate(clamped_w)]
    while l2_norm(final_w) > S1_MAX_L2_NORM:
        scale = (S1_MAX_L2_NORM - 5e-6) / l2_norm(final_w)
        final_w = [round(clamp_s1_weight(i, v * scale), 6) for i, v in enumerate(final_w)]
        l2_clamped = True

    final_g = [
        round(_clamp(g, S1_GRAD_SQ_HARMONIZED_MIN, S1_GRAD_SQ_HARMONIZED_MAX), 6)
        for g in blended_g
    ]

    all_sources = [base, *validated_packs]
    total_conf_w = sum(float(src["s1_seed_confidence"]) for src in all_sources)

    ner_bias = round(
        _clamp(
            sum(float(s["s1_seed_confidence"]) * float(s["ner_sensitivity_bias"]) for s in all_sources) / total_conf_w,
            -0.04,
            0.25,
        ),
        6,
    )
    adj_gap = round(
        _clamp(
            sum(float(s["s1_seed_confidence"]) * float(s["adj_gap_multiplier"]) for s in all_sources) / total_conf_w,
            1.8,
            2.35,
        ),
        6,
    )
    min_name_letters = max(2, min(4, min(int(s["min_name_letters"]) for s in all_sources)))
    seed_conf = round(_clamp(total_conf_w / len(all_sources), 0.05, 1.0), 4)

    auto_promotes = {
        key: any(bool(src[key]) for src in all_sources)
        for key in AUTO_PROMOTE_KEYS
    }

    dedup_regexes: list[str] = []
    seen_regexes: set[str] = set()
    for src in all_sources:
        for rx in src["custom_structural_regexes"]:
            if len(dedup_regexes) >= MAX_CUSTOM_REGEXES:
                break
            if rx not in seen_regexes:
                seen_regexes.add(rx)
                dedup_regexes.append(rx)

    max_pack_version = max(int(s["pack_version"]) for s in all_sources)
    increment = 1 if (validated_packs or base_migrated) else 0
    next_pack_version = min(100_000, max_pack_version + increment)

    meta: dict[str, Any] = {}
    base_meta = base.get("meta", {})
    total_samples = sum(
        int(src.get("meta", {}).get("training_samples", 0))
        for src in all_sources
        if _is_strict_int(src.get("meta", {}).get("training_samples"))
    )
    if total_samples > 0:
        meta["training_samples"] = total_samples
    for metric_key in ("benchmark_f1", "benchmark_precision", "benchmark_recall"):
        if metric_key in base_meta:
            meta[metric_key] = base_meta[metric_key]
    meta["harmonized_from_packs"] = len(validated_packs)
    meta["schema_migrations"] = schema_migrations
    meta["base_pack_version"] = int(base["pack_version"])
    meta["corpus_type"] = "harmonized_layer_b"
    meta["generator"] = "harmonize_seed_knowledge_v1"

    harmonized: dict[str, Any] = {
        "pack_format": PACK_FORMAT,
        "pack_version": next_pack_version,
        "schema_version": 4,
        "privacy_guarantee": PRIVACY_GUARANTEE,
        "s1_dim": S1_DIM_V4,
        "s1_seed_confidence": seed_conf,
        "s1_delta_w": final_w,
        "s1_grad_sq": final_g,
        "ner_sensitivity_bias": ner_bias,
        "adj_gap_multiplier": adj_gap,
        "min_name_letters": min_name_letters,
        **auto_promotes,
        "custom_structural_regexes": dedup_regexes,
        "meta": meta,
    }

    serialized = json.dumps(harmonized, indent=2, ensure_ascii=True, allow_nan=False) + "\n"
    self_check = validate_knowledge_pack_text(serialized)
    if not self_check.valid:
        raise RuntimeError(f"Internal self-validation failed: {'; '.join(self_check.errors)}")

    report = {
        "pack_version": next_pack_version,
        "base_pack_version": int(base["pack_version"]),
        "schema_version": 4,
        "s1_dim": S1_DIM_V4,
        "harmonized_from_packs": len(validated_packs),
        "schema_migrations": schema_migrations,
        "pre_clamp_l2_norm": round(pre_clamp_l2, 6),
        "l2_norm": self_check.l2_norm,
        "l2_clamped": l2_clamped,
        "regex_count": len(dedup_regexes),
        "s1_seed_confidence": seed_conf,
    }
    return harmonized, report


def _build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Validate and deterministically harmonize Zero-PII PrivateShot Knowledge Packs."
    )
    parser.add_argument(
        "--validate-only",
        type=Path,
        default=None,
        help="Strictly validate a single Knowledge Pack JSON file and exit 0 (valid) or 1 (invalid).",
    )
    parser.add_argument(
        "--base",
        type=Path,
        default=Path("models/privateshot_seed_knowledge.json"),
        help="Path to the base seed knowledge pack (default: models/privateshot_seed_knowledge.json).",
    )
    parser.add_argument(
        "--pack",
        dest="packs",
        action="append",
        type=Path,
        default=[],
        help="Path to an additional Knowledge Pack to harmonize (may be specified multiple times).",
    )
    parser.add_argument(
        "--out",
        type=Path,
        default=None,
        help="Output path for the harmonized Knowledge Pack JSON (omitted = dry-run report only).",
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="Validate and compute harmonization report without writing --out.",
    )
    return parser


def main(argv: Sequence[str] | None = None) -> int:
    parser = _build_arg_parser()
    args = parser.parse_args(argv)

    if args.validate_only is not None:
        res = validate_knowledge_pack_file(args.validate_only)
        payload = {
            "mode": "validate",
            "valid": res.valid,
            "pack_version": res.pack_version,
            "schema_version": res.schema_version,
            "s1_dim": res.s1_dim,
            "l2_norm": res.l2_norm,
            "regex_count": res.regex_count,
            "s1_seed_confidence": res.s1_seed_confidence,
            "errors": list(res.errors),
        }
        print(json.dumps(payload, indent=2, ensure_ascii=True))
        return 0 if res.valid else 1

    base_res = validate_knowledge_pack_file(args.base)
    if not base_res.valid or base_res.pack is None:
        print(
            json.dumps(
                {
                    "mode": "harmonize",
                    "ok": False,
                    "written": False,
                    "errors": [f"base: {err}" for err in base_res.errors],
                },
                indent=2,
                ensure_ascii=True,
            )
        )
        return 1

    loaded_packs: list[dict[str, Any]] = []
    pack_errors: list[str] = []
    for idx, pack_path in enumerate(args.packs, 1):
        res = validate_knowledge_pack_file(pack_path)
        if not res.valid or res.pack is None:
            for err in res.errors:
                pack_errors.append(f"pack[{idx}]: {err}")
        else:
            loaded_packs.append(res.pack)

    if pack_errors:
        print(
            json.dumps(
                {
                    "mode": "harmonize",
                    "ok": False,
                    "written": False,
                    "errors": pack_errors,
                },
                indent=2,
                ensure_ascii=True,
            )
        )
        return 1

    harmonized, report = harmonize_packs(base_res.pack, loaded_packs)
    should_write = args.out is not None and not args.dry_run
    if should_write:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        serialized = json.dumps(harmonized, indent=2, ensure_ascii=True, allow_nan=False) + "\n"
        args.out.write_text(serialized, encoding="utf-8")

    output_report: dict[str, Any] = {
        "mode": "harmonize",
        "ok": True,
        "written": should_write,
        "dry_run": not should_write,
        **report,
    }
    if not should_write:
        output_report["harmonized_pack"] = harmonized
    print(json.dumps(output_report, indent=2, ensure_ascii=True))
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
