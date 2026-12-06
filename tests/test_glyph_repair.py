"""Unit tests for the glyph-layer repairs (bar/caps-I rewriting, fused-run splitting).

Synthetic ink masks only - no screenshots, no ONNX model: the split arbiter is
driven with a stub classifier, so the tests measure the decision logic itself.
"""

from __future__ import annotations

import numpy as np

from src.models.features import _extract_glyph_feature
from src.pipeline.glyph_repair import (
    _glyph_tal_position,
    repair_bar_and_caps_i,
    split_wide_glyph_run,
)


def _two_glyph_ink(width: int = 14):
    """Two ink blobs joined by a hairline valley: a fused two-glyph run."""
    wd = np.zeros((11, width), dtype=np.float32)
    wd[2:9, 1:6] = 1.0
    wd[2:9, 7:13] = 1.0
    wd[5, 6] = 0.1  # valley residue
    return wd


def _stub(whole_conf: float, part_conf: float):
    calls = {"n": 1}

    def klass(_feat):
        conf = whole_conf if calls["n"] == 1 else part_conf
        calls["n"] += 1
        return 0, conf

    return klass


def test_repair_bar_becomes_l_next_to_lowercase():
    assert repair_bar_and_caps_i("C|audia") == "Claudia"


def test_repair_bar_between_capitals_becomes_I():
    assert repair_bar_and_caps_i("AB|CD") == "ABICD"


def test_repair_bar_next_to_digits_untouched():
    assert repair_bar_and_caps_i("4|7") == "4|7"


def test_repair_caps_i_only_in_pure_alpha_words():
    assert repair_bar_and_caps_i("YIlmaz") == "Yilmaz"
    assert repair_bar_and_caps_i("ID4") == "ID4"
    assert repair_bar_and_caps_i("GH9|2") == "GH9|2"


def test_valley_split_column_for_deep_valley():
    wd = _two_glyph_ink()
    tal = _glyph_tal_position((wd > 0.44).sum(axis=0).astype(float))
    assert tal in (6, 7)


def test_valley_none_for_flat_or_shallow_profile():
    assert _glyph_tal_position(np.array([4.0, 4.0, 4.0, 4.0])) is None
    assert _glyph_tal_position(np.array([10.0, 9.0, 4.0])) is None


def _split(word_diff, classify, ganz_conf=0.5):
    wd = word_diff
    cm = wd > 0.44
    run = (0, wd.shape[1])
    med = 5.0
    return split_wide_glyph_run(
        _extract_glyph_feature(wd, 0, 10, 0, 10), wd, cm, run,
        cm.sum(axis=0).astype(float), med, 0, 11, classify,
    )


def test_split_accepts_when_halves_read_better():
    ergebnis = _split(_two_glyph_ink(), _stub(0.5, 0.95))
    assert ergebnis is not None and len(ergebnis) == 2


def test_split_rejects_when_whole_reads_better():
    assert _split(_two_glyph_ink(), _stub(0.95, 0.4)) is None


def test_split_rejects_narrow_run():
    wd = _two_glyph_ink()[:, :5]
    cm = wd > 0.44
    run = (0, 5)
    med = 5.0
    assert split_wide_glyph_run(
        _extract_glyph_feature(wd, 0, 10, 0, 10), wd, cm, run,
        cm.sum(axis=0).astype(float), med, 0, 11, _stub(0.1, 0.95),
    ) is None  # width < MIN_SPLIT_WIDTH_PX and < factor * median
