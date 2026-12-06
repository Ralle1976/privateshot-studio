"""Row-geometry robustness of the detector: merged rows and jittered engine lines.

The leak suite's Windows-CI failures (S17 IBAN residues, die S18 person slot) trace
back to token geometry the Linux reads never produce: dense GDI line pitch merges
neighbouring printed lines into one row band (`_assign_rows` cy tolerance 10px),
and the OCR engine's line ids jitter inside a visual line. These tests pin the
detector's row-robust claim shapes with plain OCRToken fixtures (no screenshots,
no ONNX gate, deterministic on every platform).
"""

from __future__ import annotations

from src.pipeline.layout_graph import build_layout_graph
from src.pipeline.ocr_engine import OCRToken


def _tok(n: int, text: str, x: int, y: int, line: int, block: int = 1, w: int = 34, h: int = 10) -> OCRToken:
    return OCRToken(token_id=n, text=text, x=x, y=y, w=w, h=h, confidence=0.95, line_id=line, block_id=block)


def _meta(tokens):
    """meta_map after the full rule chain (no ONNX gate)."""
    _, _, meta_map = build_layout_graph(tokens, False)
    return meta_map


def _forced_types(tokens):
    """Return {text: forced_type} after the full rule chain (no ONNX gate)."""
    meta_map = _meta(tokens)
    return {t.text: meta_map[i]["forced_type"] for i, t in enumerate(tokens)}


def test_merged_rows_misread_tail_iban_claim():
    """x-disjoint bands in one 10px cy band: the raw window runs into the
    neighbour row, both join gates reject it, and the same-line run fallback
    claims the full printed IBAN - misread tail ('0O3' instead of '003')
    included."""
    tokens = [
        _tok(0, "IBAN", 65, 224, line=8),
        _tok(1, "DE71", 110, 252, line=8),
        _tok(2, "87654321", 150, 252, line=8, w=68),
        _tok(3, "1000", 226, 252, line=8),
        _tok(4, "0000", 266, 252, line=8),
        _tok(5, "0O3", 306, 252, line=8),
        _tok(6, "DE16", 725, 257, line=9),
        _tok(7, "1234", 765, 257, line=9),
        _tok(8, "5678", 805, 257, line=9),
        _tok(9, "1000", 845, 257, line=9),
        _tok(10, "0000", 885, 257, line=9),
        _tok(11, "005", 925, 257, line=9),
    ]
    meta = _meta(tokens)
    for idx in range(1, 6):
        assert meta[idx]["forced_type"] == "IBAN_ACCOUNT", meta[idx]
    for idx in range(6, 12):
        assert meta[idx]["forced_type"] == "IBAN_ACCOUNT", meta[idx]
    assert meta[1]["span_tokens"] == [1, 2, 3, 4, 5]
    assert meta[6]["span_tokens"] == [6, 7, 8, 9, 10, 11]
    assert meta[0]["forced_type"] is None


def test_jittered_engine_line_tail_iban_claim():
    """The tail group reads on a jittered engine line (different line_id, same
    10px cy band): the gap-gated full-window candidate keeps the tail inside
    the claimed span instead of dropping it as the Windows '005' residue."""
    tokens = [
        _tok(0, "DE16", 725, 257, line=9),
        _tok(1, "1234", 765, 257, line=9),
        _tok(2, "5678", 805, 257, line=9),
        _tok(3, "1000", 845, 257, line=9),
        _tok(4, "0000", 885, 257, line=9),
        _tok(5, "005", 925, 259, line=10),
    ]
    meta = _meta(tokens)
    for idx in range(6):
        assert meta[idx]["forced_type"] == "IBAN_ACCOUNT", meta[idx]
    assert meta[0]["span_tokens"] == [0, 1, 2, 3, 4, 5]


def test_person_slot_glued_trigger_token():
    """'von: Yusuf' glued into one token: the carrier itself becomes the slot
    and absorbs the following name word into the review span."""
    tokens = [
        _tok(0, "Geteilt", 40, 100, line=15),
        _tok(1, "von: Yusuf", 120, 100, line=15, w=70),
        _tok(2, "Demir", 200, 100, line=15),
    ]
    meta = _meta(tokens)
    assert meta[1]["forced_type"] == "AMBIGUOUS_NAME", meta[1]
    assert meta[1]["span_tokens"] == [1, 2]


def test_person_slot_trailing_trigger_token():
    """'Geteilt von:' one token ending in the bare trigger: the following name
    words become the slot."""
    tokens = [
        _tok(0, "Geteilt von:", 40, 100, line=15, w=78),
        _tok(1, "Yusuf", 130, 100, line=15),
        _tok(2, "Demir", 180, 100, line=15),
    ]
    meta = _meta(tokens)
    assert meta[1]["forced_type"] in ("AMBIGUOUS_NAME", "FULL_NAME"), meta[1]
    paired = meta[1].get("pair_with") == 2 or meta[2].get("pair_with") == 1
    assert paired or meta[2]["forced_type"] is not None, meta[2]


def test_person_slot_rejects_digit_content():
    """Digit-dominant glued content never becomes a person slot."""
    tokens = [
        _tok(0, "von: 01.12.", 40, 100, line=15, w=70),
        _tok(1, "faellig", 120, 100, line=15),
    ]
    meta = _meta(tokens)
    assert meta[0]["forced_type"] is None, meta[0]
    assert meta[1]["forced_type"] is None, meta[1]



