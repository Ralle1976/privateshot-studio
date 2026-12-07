"""Loader for the Zero-PII knowledge pack: the reference's mirror of the native pack path.

The engine embeds `models/privateshot_seed_knowledge.json` as `IDR_SEED_KNOWLEDGE`
(`RCDATA`), parses it at startup through `ParseAndValidateKnowledgePackJson`
(src/native/privateshot_inference.cpp) and merges the pack's
`custom_structural_regexes` into its rule bank behind a strict Zero-PII gate
(`IsZeroPiiKnowledgePackRegex`). The parsed rules do two things in
`ClassifyTokensInternal`: a word a rule fully matches is never cut by the glue
split (`keep_whole`), and a clean word a rule fully matches is claimed as
`CUSTOM_PATTERN_REGEX` (REDACT) before stage-2 runs.

The reference ran neither: no pack, no rules - the glue split's `keep_whole`
parameter existed for the day a pack loader lands. That day is this module.
Every parse and validation rule mirrors the native parser field by field
(allowed keys, required fields, integer/float ranges, weight clamps with their
1e-4 tolerance, grad_sq range, L2 ceiling, meta string rules, regex gate with
dedup and the 256 cap): a pack the engine refuses is refused here too - the
same file loads in both or neither.

Shape rules (`#shape:[PZN]:...`) load and validate like in the engine, but the
reference has no learned-shape number scanner to apply them. The shipped seed
pack carries none, so default-config parity is exact either way; a pack with
shape rules would redact on Windows and pass unredacted here, which the seed
pack's documentation and the handover note state honestly.

The user's own rule bank (`%APPDATA%/PrivateShot/privateshot_heuristics.json`)
stays native-only: it is a UI feature with no reference-side counterpart.
"""

from __future__ import annotations

import json
import math
import re
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, List

PACK_FORMAT = "privateshot_knowledge_pack_v1"
PRIVACY_GUARANTEE = "ZERO_PII_NO_HASHES_NO_NAMES_NO_RAW_DIGITS"
S1_FEATURE_DIM = 24            # kS1FeatureDim
GRAD_SQ_STORE_FLOOR = 0.04     # kS1GradSqFloorConst
GRAD_SQ_STORE_CEIL = 6.0       # kS1GradSqCeilConst
S1_MAX_L2_NORM = 3.2           # kS1MaxL2NormConst
GRAD_SQ_PARSE_MIN = 0.01       # parser accept range floor
GRAD_SQ_PARSE_MAX = 1000.0     # parser accept range ceiling
MAX_REGEXES = 256              # kMaxCustomStructuralRegexes
MAX_REGEX_LENGTH = 128         # kMaxCustomRegexLength
SHAPE_PREFIX = "#shape:"       # kShapeRulePrefix
PACK_FILE_NAME = "privateshot_seed_knowledge.json"

_ALLOWED_TOP_KEYS = frozenset({
    "pack_format", "pack_version", "schema_version", "privacy_guarantee",
    "s1_dim", "s1_seed_confidence", "s1_delta_w", "s1_grad_sq",
    "ner_sensitivity_bias", "adj_gap_multiplier", "min_name_letters",
    "auto_promote_ambiguous_initials", "auto_promote_honorific_single",
    "auto_promote_truncated", "auto_promote_wide_gap",
    "custom_structural_regexes", "meta",
})
_ALLOWED_META_KEYS = frozenset({
    "training_samples", "benchmark_f1", "benchmark_precision",
    "benchmark_recall", "corpus_type", "generator",
})
_RE_SHAPE_STRICT = re.compile(r"^#shape:[PZN]:(\d{1,2})(?:,(\d{1,2})){1,7}$")
_RE_SAFE_META_STR = re.compile(r"^[a-z0-9_.\-]{1,48}$")
_RE_RAW_DIGITS4 = re.compile(r"\d{4,}")


class KnowledgePackError(ValueError):
    """The pack violates a rule the native parser enforces; loading fails closed."""


def clamp_s1_weight(idx: int, v: float) -> float:
    """Mirror of `ClampS1WeightGlobal`: the anti-poisoning bounds per System-1 dimension."""
    if not math.isfinite(v):
        return 0.0
    lo, hi = -1.2, 1.2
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
    return max(lo, min(hi, v))


def has_nested_quantifier(rx: str) -> bool:
    """Mirror of `HasNestedQuantifier`: a quantified group ending in +/* blocks the UI thread."""
    depth = 0
    group_has_quantifier = False
    in_class = False
    i = 0
    while i < len(rx):
        c = rx[i]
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
            depth += 1
            group_has_quantifier = False
            i += 1
            continue
        if c == ")":
            if depth > 0:
                depth -= 1
            next_char = rx[i + 1] if i + 1 < len(rx) else ""
            if next_char in ("+", "*") and group_has_quantifier:
                return True
            i += 1
            continue
        if c in "+*" and depth > 0:
            group_has_quantifier = True
        i += 1
    return False


def is_zero_pii_pack_regex(rx: str) -> bool:
    """Mirror of `IsZeroPiiKnowledgePackRegex`: only #shape: rules or anchored digit skeletons.

    Mathematically impossible to carry names, emails, or raw digit sequences: the
    skeleton walk accepts exactly `\\d`, the four character classes, the escapes
    `\\/` `\\.` `\\-`, the literals `-` `_` `/`, and canonical quantifiers
    `{n}`/`{n,m}` with 1 <= n <= m <= 24, all behind `^...$`.
    """
    if not rx or len(rx) > MAX_REGEX_LENGTH:
        return False
    if has_nested_quantifier(rx):
        return False
    if rx.startswith(SHAPE_PREFIX):
        if _RE_SHAPE_STRICT.fullmatch(rx) is None:
            return False
        pos = rx.find(":", 7)
        if pos < 0:
            return False
        total = 0
        group_count = 0
        for part in rx[pos + 1:].split(","):
            try:
                n = int(part)
            except ValueError:
                return False
            if not 1 <= n <= 20:
                return False
            total += n
            group_count += 1
        return group_count in (2, 3, 4, 5, 6, 7, 8) and 4 <= total <= 24

    if len(rx) < 4 or not rx.startswith("^") or not rx.endswith("$"):
        return False
    if "\\d" not in rx:
        return False
    i = 1
    end = len(rx) - 1
    has_digit_class = False
    while i < end:
        if rx.startswith("\\d", i):
            has_digit_class = True
            i += 2
        elif rx.startswith(("[A-Z]", "[a-z]", "[0-9]"), i):
            if rx.startswith("[0-9]", i):
                has_digit_class = True
            i += 5
        elif rx.startswith("[A-Za-z]", i):
            i += 8
        elif rx.startswith(("\\/", "\\.", "\\-"), i):
            i += 2
            continue
        elif rx[i] in "-_/":
            i += 1
            continue
        else:
            return False
        if i < end and rx[i] == "{":
            rb = rx.find("}", i + 1)
            if rb == -1 or rb >= end or rb == i + 1:
                return False
            q = rx[i + 1:rb]
            comma = q.find(",")
            if comma == -1:
                if not _canonical_int(q, 1, 24):
                    return False
            else:
                first, second = q[:comma], q[comma + 1:]
                if not _canonical_int(first, 1, 24):
                    return False
                if not _canonical_int(second, 1, 24):
                    return False
                if int(first) > int(second):
                    return False
            i = rb + 1
    return has_digit_class


def _canonical_int(q: str, lo: int, hi: int) -> bool:
    """stoi/to_string round-trip: the canonical decimal form of an int in [lo, hi]."""
    try:
        n = int(q)
    except ValueError:
        return False
    return lo <= n <= hi and str(n) == q


@dataclass
class KnowledgePack:
    """The parsed pack, field by field the native `ParsedKnowledgePack` (same defaults)."""

    pack_version: int = 0
    schema_version: int = 4
    s1_dim: int = S1_FEATURE_DIM
    s1_seed_confidence: float = 0.35
    s1_delta_w: List[float] = field(default_factory=lambda: [0.0] * S1_FEATURE_DIM)
    s1_grad_sq: List[float] = field(default_factory=lambda: [0.15] * S1_FEATURE_DIM)
    ner_sensitivity_bias: float = 0.0
    adj_gap_multiplier: float = 2.1
    min_name_letters: int = 3
    auto_promote_ambiguous_initials: bool = False
    auto_promote_honorific_single: bool = False
    auto_promote_truncated: bool = False
    auto_promote_wide_gap: bool = False
    custom_structural_regexes: List[str] = field(default_factory=list)


def _require_int(value: Any, lo: int, hi: int, key: str, error: str) -> int:
    """Native `parse_number(..., is_i)` + range: an int literal in [lo, hi], never a bool."""
    if type(value) is not int or not lo <= value <= hi:
        raise KnowledgePackError(f"{error}: {key}")
    return value


def _require_float(value: Any, lo: float, hi: float, key: str, error: str) -> float:
    """Native `parse_number`: a finite number in [lo, hi], never a bool.

    Python's json accepts NaN/Infinity tokens the native tokenizer never
    produces; the isfinite check closes that gap.
    """
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise KnowledgePackError(f"{error}: {key}")
    fv = float(value)
    if not math.isfinite(fv) or not lo <= fv <= hi:
        raise KnowledgePackError(f"{error}: {key}")
    return fv


def _no_duplicate_keys(pairs: list) -> dict:
    """json object_pairs_hook: the native parser rejects duplicate keys, so do we."""
    out: dict = {}
    for key, value in pairs:
        if key in out:
            raise KnowledgePackError(f"Duplicate key in knowledge pack: {key}")
        out[key] = value
    return out


def load_knowledge_pack(text: str) -> KnowledgePack:
    """Parse and validate a knowledge pack (the Python mirror of `ParseAndValidateKnowledgePackJson`).

    Raises `KnowledgePackError` with the native error wording whenever the native
    parser would set `report.error` - fail closed, the caller keeps running
    without the pack, like the engine does.
    """
    try:
        data = json.loads(text, object_pairs_hook=_no_duplicate_keys)
    except (ValueError, TypeError) as exc:
        raise KnowledgePackError(f"Invalid JSON: {exc}") from exc
    if not isinstance(data, dict):
        raise KnowledgePackError("Invalid JSON: expected top-level object.")
    if not data:
        raise KnowledgePackError("Empty knowledge pack object.")

    pack = KnowledgePack()
    dw: List[Any] = []
    gsq: List[Any] = []
    has_format = has_version = has_dw = has_gsq = False
    for key, value in data.items():
        if key not in _ALLOWED_TOP_KEYS:
            raise KnowledgePackError(f"Unknown or disallowed key in knowledge pack: {key}")
        if key == "pack_format":
            if not isinstance(value, str) or value != PACK_FORMAT:
                raise KnowledgePackError("Invalid pack_format (expected privateshot_knowledge_pack_v1).")
            has_format = True
        elif key == "privacy_guarantee":
            if not isinstance(value, str) or value != PRIVACY_GUARANTEE:
                raise KnowledgePackError("Invalid privacy_guarantee string.")
        elif key in ("pack_version", "schema_version", "s1_dim", "min_name_letters"):
            if key == "pack_version":
                pack.pack_version = _require_int(value, 1, 100000, key, "pack_version out of range [1, 100000]")
                has_version = True
            elif key == "schema_version":
                pack.schema_version = _require_int(value, 3, 10, key, "schema_version out of range")
            elif key == "s1_dim":
                if type(value) is not int or value not in (16, 24):
                    raise KnowledgePackError(f"s1_dim must be 16 or 24: {key}")
                pack.s1_dim = value
            else:
                pack.min_name_letters = _require_int(value, 2, 4, key, "min_name_letters out of range")
        elif key in ("s1_seed_confidence", "ner_sensitivity_bias", "adj_gap_multiplier"):
            if key == "s1_seed_confidence":
                pack.s1_seed_confidence = _require_float(value, 0.05, 1.0, key, "s1_seed_confidence out of range [0.05, 1.0]")
            elif key == "ner_sensitivity_bias":
                pack.ner_sensitivity_bias = _require_float(value, -0.04, 0.25, key, "ner_sensitivity_bias out of safe bounds [-0.04, 0.25]")
            else:
                pack.adj_gap_multiplier = _require_float(value, 1.8, 2.35, key, "adj_gap_multiplier out of safe bounds [1.8, 2.35]")
        elif key in ("auto_promote_ambiguous_initials", "auto_promote_honorific_single",
                     "auto_promote_truncated", "auto_promote_wide_gap"):
            if not isinstance(value, bool):
                raise KnowledgePackError(f"Expected boolean for key: {key}")
            if key == "auto_promote_ambiguous_initials":
                pack.auto_promote_ambiguous_initials = value
            elif key == "auto_promote_honorific_single":
                pack.auto_promote_honorific_single = value
            elif key == "auto_promote_truncated":
                pack.auto_promote_truncated = value
            else:
                pack.auto_promote_wide_gap = value
        elif key == "s1_delta_w" or key == "s1_grad_sq":
            if not isinstance(value, list):
                raise KnowledgePackError(f"Malformed {key} float array.")
            (dw if key == "s1_delta_w" else gsq).extend(value)
            if key == "s1_delta_w":
                has_dw = True
            else:
                has_gsq = True
        elif key == "custom_structural_regexes":
            if not isinstance(value, list):
                raise KnowledgePackError("Expected array for custom_structural_regexes.")
            for rx in value:
                if not isinstance(rx, str):
                    raise KnowledgePackError("Malformed string in custom_structural_regexes.")
                if len(pack.custom_structural_regexes) >= MAX_REGEXES:
                    raise KnowledgePackError("custom_structural_regexes exceeds maximum count.")
                if not is_zero_pii_pack_regex(rx):
                    raise KnowledgePackError(f"Zero-PII regex validator rejected rule: {rx}")
                if rx not in pack.custom_structural_regexes:
                    pack.custom_structural_regexes.append(rx)
        elif key == "meta":
            _parse_meta(value, pack)
    return _finalize_pack(pack, dw, gsq, has_format, has_version, has_dw, has_gsq)


def _parse_meta(value: Any, pack: KnowledgePack) -> None:
    """Mirror of the native meta block: allowed keys only, safe strings, finite numbers."""
    if not isinstance(value, dict):
        raise KnowledgePackError("Expected object for meta.")
    for mkey, mval in value.items():
        if mkey not in _ALLOWED_META_KEYS:
            raise KnowledgePackError(f"Unknown or disallowed key in meta: {mkey}")
        if mkey in ("corpus_type", "generator"):
            if not isinstance(mval, str) or not _RE_SAFE_META_STR.fullmatch(mval) \
                    or _RE_RAW_DIGITS4.search(mval):
                raise KnowledgePackError(f"Unsafe string value in meta.{mkey}")
        elif isinstance(mval, bool) or not isinstance(mval, (int, float)) \
                or not math.isfinite(float(mval)):
            raise KnowledgePackError(f"Expected number for meta.{mkey}")


def _finalize_pack(pack: KnowledgePack, dw: List[Any], gsq: List[Any], has_format: bool,
                   has_version: bool, has_dw: bool, has_gsq: bool) -> KnowledgePack:
    """Mirror of the native tail: required fields, array shapes, weight clamps, L2 ceiling."""
    if not (has_format and has_version and has_dw and has_gsq):
        raise KnowledgePackError(
            "Missing required fields (pack_format, pack_version, s1_delta_w, s1_grad_sq).")
    if len(dw) not in (16, 24) or len(gsq) != len(dw):
        raise KnowledgePackError("s1_delta_w and s1_grad_sq must have matching length 16 or 24.")
    pack.s1_dim = len(dw)
    l2sq = 0.0
    for j, (w, g) in enumerate(zip(dw, gsq)):
        w = float(w)
        g = float(g)
        if not math.isfinite(w) or abs(w - clamp_s1_weight(j, w)) > 1e-4:
            raise KnowledgePackError(f"s1_delta_w[{j}] violates anti-poisoning bounds.")
        if not math.isfinite(g) or not GRAD_SQ_PARSE_MIN <= g <= GRAD_SQ_PARSE_MAX:
            raise KnowledgePackError(f"s1_grad_sq[{j}] out of valid range [0.01, 1000.0].")
        pack.s1_delta_w[j] = clamp_s1_weight(j, w)
        pack.s1_grad_sq[j] = min(GRAD_SQ_STORE_CEIL, max(GRAD_SQ_STORE_FLOOR, g))
        l2sq += pack.s1_delta_w[j] * pack.s1_delta_w[j]
    if math.sqrt(l2sq) > S1_MAX_L2_NORM + 1e-3:
        raise KnowledgePackError("s1_delta_w L2 norm exceeds safe ceiling (3.2).")
    return pack


def load_knowledge_pack_file(models_dir: Path) -> KnowledgePack:
    """Read and parse the seed pack from a models directory (the native `LoadEmbeddedResource` + parse)."""
    return load_knowledge_pack(
        (Path(models_dir) / PACK_FILE_NAME).read_text(encoding="utf-8")
    )
