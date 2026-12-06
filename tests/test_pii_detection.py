"""PII detection regression tests: Unicode names, IP addresses, split IBANs, token formats.

These tests drive the Stage-2 classifier with synthetic OCR tokens (no screenshots), so
they exercise exactly the decision logic that decides what gets burned to #000000.
"""

from __future__ import annotations

import hashlib
import json
import math
import time
from pathlib import Path

import numpy as np
import pytest

from src.models.features import CLASS_LABELS, GLYPH_FEATURE_DIM, _extract_glyph_feature
from src.pipeline.ocr_engine import OCRToken
from src.pipeline.pii_classifier import GLiNERLayoutPIIClassifier

ROOT = Path(__file__).resolve().parents[1]
MODELS = ROOT / "models"


@pytest.fixture(scope="module")
def clf() -> GLiNERLayoutPIIClassifier:
    return GLiNERLayoutPIIClassifier(MODELS, intra_op_threads=2)


def _j(*parts: str) -> str:
    """Assemble synthetic fixtures so no literal PII pattern sits in the repository."""
    return "".join(parts)


def tokens_for_line(words, y: int = 40, x0: int = 40, char_w: int = 8, gap: int = 9):
    """Build one OCR line; widths are estimated per character like a real OCR pass."""
    out, x = [], x0
    for i, word in enumerate(words):
        width = max(8, char_w * len(word))
        out.append(OCRToken(i, word, x, y, width, 16, 0.97, 0, 0))
        x += width + gap
    return out


def classify_words(clf, words, enable_ip_address: bool = False):
    return clf.classify(tokens_for_line(words), enable_ip_address=enable_ip_address)


def actions(clf, words, enable_ip_address: bool = False):
    return [(r.text, r.data_type, r.action) for r in classify_words(clf, words, enable_ip_address)]


# --------------------------------------------------------------------------- Unicode names

@pytest.mark.parametrize(
    "words,expected",
    [
        (["Thomas", "Müller"], "Thomas Müller"),
        (["Jürgen", "Schmidt"], "Jürgen Schmidt"),
        (["Melina", "Nißen"], "Melina Nißen"),
        (["Katrin", "Schröder"], "Katrin Schröder"),
        (["Anna", "Weiß"], "Anna Weiß"),
        (["Karl-Heinz", "Krüger"], "Karl-Heinz Krüger"),
        (["Åsa", "Ødegård"], "Åsa Ødegård"),
        (["Jean-Luc", "Mélenchon"], "Jean-Luc Mélenchon"),
    ],
)
def test_unicode_full_names_are_redacted(clf, words, expected):
    regions = classify_words(clf, words)
    redacted = [r for r in regions if r.action == "REDACT" and r.data_type == "FULL_NAME"]
    assert redacted, f"no full-name redaction for {expected!r}: {actions(clf, words)}"
    assert " ".join(expected.split()) in redacted[0].text


def test_comma_inverted_unicode_name_is_redacted(clf):
    regions = classify_words(clf, ["Müller,", "Thomas"])
    assert any(r.action == "REDACT" and r.data_type == "FULL_NAME" for r in regions)


def test_ascii_name_semantics_unchanged(clf):
    """Guard against over-redaction while fixing the Unicode gap."""
    assert any(a == "REDACT" for _t, dt, a in actions(clf, ["Marcus", "Vance"]) if dt == "FULL_NAME")
    solo = actions(clf, ["Hi", "Sarah,"])
    assert any(a == "SAFE" for _t, _dt, a in solo)
    assert not any(a == "REDACT" for _t, _dt, a in solo)


# --------------------------------------------------------------------------- IP addresses

@pytest.mark.parametrize(
    "literal",
    [_j("192.168", ".10.42"), _j("10.0", ".0.7"), _j("203.0", ".113.9"),
     _j("203.0", ".113.9:", "8443"), _j("2001", ":db8::1"), _j("fe80", "::1ff:fe23:", "4567:890a")],
)
def test_ip_addresses_are_redacted(clf, literal):
    regions = classify_words(clf, [literal], enable_ip_address=True)
    assert any(r.action == "REDACT" and r.data_type == "IP_ADDRESS" for r in regions), actions(clf, [literal], True)


@pytest.mark.parametrize("literal", [_j("999", ".1.1.1"), _j("1", ".2.3"),
                                     _j("version", ".1.2.3.4.5"), _j("12.34", ".56.78.90")])
def test_invalid_ip_literals_are_not_ip_regions(clf, literal):
    regions = classify_words(clf, [literal], enable_ip_address=True)
    assert not any(r.data_type == "IP_ADDRESS" for r in regions)


@pytest.mark.parametrize("literal", [_j("::ffff:", "203.0.113.9"), _j("::ffff:", "192.0.2.5")])
def test_ipv4_mapped_ipv6_is_redacted(clf, literal):
    regions = classify_words(clf, [literal], enable_ip_address=True)
    assert any(r.action == "REDACT" and r.data_type == "IP_ADDRESS" for r in regions), actions(clf, [literal], True)


@pytest.mark.parametrize(
    "literal",
    [_j("192.168", ".10.42"), _j("203.0", ".113.9"), _j("2001", ":db8::1")],
)
def test_ip_layer_is_off_by_default(clf, literal):
    """The IP layer is opt-in: a build log full of addresses stays untouched.

    Same factory default as the native engine, so a version string or a
    documentation address in a terminal is not a false alarm.
    """
    regions = classify_words(clf, [literal])
    assert not any(r.data_type == "IP_ADDRESS" for r in regions), actions(clf, [literal])


def test_ip_candidate_keeps_the_ipv6_gap_marker():
    from src.pipeline.pii_patterns import ip_candidate

    assert ip_candidate(_j("::ffff:", "203.0.113.9")) == _j("::ffff:", "203.0.113.9")
    assert ip_candidate("  2001:db8::1, ") == "2001:db8::1"
    assert ip_candidate(":203.0.113.9") == "203.0.113.9"
    assert ip_candidate("203.0.113.9:") == "203.0.113.9"


# --------------------------------------------------------------------------- IBAN

def test_spaced_iban_is_redacted_as_one_complete_span(clf):
    words = [_j("DE", "89"), _j("370", "4"), _j("004", "4"), _j("053", "2"), _j("013", "0"), _j("0", "0")]
    regions = classify_words(clf, words)
    iban_regions = [r for r in regions if r.data_type == "IBAN_ACCOUNT" and r.action == "REDACT"]
    assert len(iban_regions) == 1, actions(clf, words)
    region = iban_regions[0]
    assert len(region.token_ids) == 6, "every IBAN group must be inside the redaction box"
    compact = region.text.replace(" ", "")
    assert compact == _j("DE89", "3704", "0044", "0532", "0130", "00")
    # No other region may sit on an already redacted IBAN group (partial redaction leaks).
    asserted = set(region.token_ids)
    for other in regions:
        if other is region:
            continue
        assert not (set(other.token_ids) & asserted), f"overlapping region {other.text!r}"


def test_compact_iban_is_redacted(clf):
    regions = classify_words(clf, [_j("DE89", "3704", "0044", "0532", "0130", "00")])
    assert any(r.data_type == "IBAN_ACCOUNT" and r.action == "REDACT" for r in regions)


def test_lowercase_iban_is_redacted(clf):
    regions = classify_words(clf, [_j("de89", "3704", "0044", "0532", "0130", "00")])
    assert any(r.data_type == "IBAN_ACCOUNT" for r in regions)


def test_spaced_iban_with_slashed_zero_trailing_tokens_is_fully_redacted(clf):
    for trailing in ("\ufffd\ufffd", "0\ufffd", "\u00f8\u00f8", "\u00d80"):
        words = [_j("DE", "89"), _j("370", "4"), _j("004", "4"), _j("053", "2"), _j("013", "0"), trailing]
        regions = classify_words(clf, words)
        iban_regions = [r for r in regions if r.data_type == "IBAN_ACCOUNT" and r.action == "REDACT"]
        assert len(iban_regions) == 1, (trailing, actions(clf, words))
        assert len(iban_regions[0].token_ids) == 6, (trailing, iban_regions[0])


def test_compact_iban_with_slashed_zero_is_redacted(clf):
    regions = classify_words(clf, [_j("DE89", "3704", "0044", "0532", "0130", "\ufffd\ufffd")])
    assert any(r.data_type == "IBAN_ACCOUNT" and r.action == "REDACT" for r in regions)


# --------------------------------------------------------------------------- provider tokens

def _tok(*parts: str) -> str:
    """Assemble synthetic tokens so no literal provider-secret pattern sits in the repo."""
    return "".join(parts)


SYNTHETIC_SECRETS = [
    _tok("sk_", "live_", "51HxQwErTy1234567890"),
    _tok("sk_", "test_", "51HxQwErTy1234567890"),
    _tok("pk_", "live_", "51HxQwErTy1234567890"),
    _tok("ghp_", "1234567890abcdefghij"),
    _tok("github_", "pat_11ABCDEFG0123456789_abcdefghijklmnop"),
    _tok("glpat-", "AbCdEf1234567890xyz"),
    _tok("xoxb-", "123456789012-abcdefghij"),
    _tok("AKIA", "ABCDEFGHIJKLMNOP"),
    _tok("AIza", "SyD-1234567890abcdefghijklmnopqrstu"),
    _tok("ya29.", "a0AfH6SMBx1234567890abcdefghijklm"),
    _tok("hf_", "AbCdEfGhIjKlMnOpQrStUvWxYz012345"),
    _tok("npm_", "AbCdEfGhIjKlMnOpQrStUvWxYz0123456789"),
    _tok("SG.", "AbCdEfGhIjKlMnOp.", "QrStUvWxYz012345"),
    _tok("shpat_", ("abcdef" * 6)[:32]),  # hex-only, so the fixture holds no digit run
    _tok("eyJhbGciOiJIUzI1NiJ9", ".", "eyJzdWIiOiIxMjM0NTY3ODkwIn0"),
]


@pytest.mark.parametrize("secret", SYNTHETIC_SECRETS)
def test_provider_api_tokens_are_redacted(clf, secret):
    regions = classify_words(clf, [secret])
    assert any(r.action == "REDACT" and r.data_type == "API_KEY_SECRET" for r in regions), actions(clf, [secret])


@pytest.mark.parametrize("benign", ["sk-short", "AIza", "hf_", "Order-1234567", "Hauptstrasse"])
def test_benign_lookalikes_are_not_secrets(clf, benign):
    regions = classify_words(clf, [benign])
    assert not any(r.data_type == "API_KEY_SECRET" for r in regions), actions(clf, [benign])


# --------------------------------------------------------------------------- phones

@pytest.mark.parametrize(
    "words,expected_digits",
    [
        ([_j("030", "/", "123", "45678")], 11),
        ([_j("+", "49"), _j("(0)", "171"), _j("123", "4567")], 13),
        ([_j("00", "49"), _j("171"), _j("123", "4567")], 14),
        ([_j("030"), _j("123", "45678")], 11),
        ([_j("(0", "711)"), _j("12"), _j("34"), _j("56")], 10),
    ],
)
def test_german_phone_variants_are_redacted(clf, words, expected_digits):
    regions = classify_words(clf, words)
    phone = [r for r in regions if r.action == "REDACT" and r.data_type == "PHONE_NUMBER"]
    assert phone, actions(clf, words)
    covered = sum(1 for _c in "".join(r.text for r in phone) if _c.isdigit())
    assert covered >= expected_digits - 2, f"only {covered}/{expected_digits} digits redacted"


def test_card_block_is_one_region_and_not_phones(clf):
    regions = classify_words(clf, [_j("4111"), _j("1111"), _j("1111"), _j("1111")])
    cards = [r for r in regions if r.data_type == "CREDIT_CARD"]
    phones = [r for r in regions if r.data_type == "PHONE_NUMBER"]
    assert len(cards) == 1 and len(cards[0].token_ids) == 4, actions(clf, [_j("4111"), _j("1111"), _j("1111"), _j("1111")])
    assert not phones


# --------------------------------------------------------------------------- addresses & tax ids

@pytest.mark.parametrize(
    "words",
    [
        [_j("Haupt", "straße"), _j("12")],
        [_j("Haupt", "str."), _j("12a")],
        [_j("Linden", "weg"), _j("3")],
        [_j("Bahnhofs", "allee"), _j("27b")],
        [_j("Markt", "platz"), _j("5-7")],
    ],
)
def test_german_addresses_are_redacted(clf, words):
    regions = classify_words(clf, words)
    street = [r for r in regions if r.action == "REDACT" and r.data_type == "STREET_ADDRESS"]
    assert street, actions(clf, words)
    assert len(street[0].token_ids) == 2


@pytest.mark.parametrize("words", [[_j("Haupt", "straße")], [_j("Linden", "weg")], [_j("Markt", "platz")]])
def test_street_without_house_number_is_not_redacted(clf, words):
    regions = classify_words(clf, words)
    assert not any(r.data_type == "STREET_ADDRESS" and r.action == "REDACT" for r in regions), actions(clf, words)


@pytest.mark.parametrize("value", [_j("12", "/", "345", "/", "67890"), _j("078", "-", "05", "-", "1120"),
                                   _j("DE", "123", "456", "789")])
def test_tax_and_vat_ids_are_redacted(clf, value):
    regions = classify_words(clf, [value])
    assert any(r.action == "REDACT" and r.data_type == "SSN_TAX_ID" for r in regions), actions(clf, [value])


# --------------------------------------------------------------------------- emails

@pytest.mark.parametrize(
    "address",
    [
        _j("hannah.o'connor", "@", "acme-corp.io"),
        _j("jürgen.müller", "@", "beispiel.de"),
        _j("o'brien", "@", "example.co.uk"),
        _j("a_b+c-d", "@", "sub.domain.example"),
    ],
)
def test_email_variants_are_redacted(clf, address):
    regions = classify_words(clf, [address])
    assert any(r.action == "REDACT" and r.data_type == "EMAIL" for r in regions), actions(clf, [address])


@pytest.mark.parametrize("value", [_j("@", "example.com"), _j("no-at-sign", ".example.com"), _j("user", "@invalid")])
def test_invalid_emails_are_not_email_regions(clf, value):
    regions = classify_words(clf, [value])
    assert not any(r.data_type == "EMAIL" and r.action == "REDACT" for r in regions), actions(clf, [value])


# --------------------------------------------------------------------------- structural guarantees

def test_regions_never_share_tokens(clf):
    words = ["Müller,", "Thomas", _j("030", "/", "123", "45678"), _j("DE", "89"), _j("370", "4"), _j("004", "4"),
             _j("053", "2"), _j("013", "0"), _j("0", "0"), _j("192.168", ".0.5")]
    regions = classify_words(clf, words)
    seen: set[int] = set()
    for r in regions:
        overlap = seen & set(r.token_ids)
        assert not overlap, f"token(s) {overlap} claimed twice"
        seen |= set(r.token_ids)


def test_confidence_is_finite_and_bounded(clf):
    regions = classify_words(clf, ["Thomas", "Müller", _j("192.168", ".0.5"), _j("4111"), _j("1111"), _j("1111"), _j("1111")])
    assert regions
    for r in regions:
        assert math.isfinite(r.confidence)
        assert 0.0 <= r.confidence <= 1.0


def test_token_limit_is_enforced():
    from src.pipeline.layout_graph import MAX_TOKENS

    tokens = [OCRToken(i, "Wort", 10, 10, 30, 12, 0.9, 0, 0) for i in range(MAX_TOKENS + 1)]
    with pytest.raises(ValueError, match="limit"):
        from src.pipeline.layout_graph import build_layout_graph

        build_layout_graph(tokens)


@pytest.mark.parametrize(
    "payload",
    ["@@" * 50_000, "1" * 100_000, "a@" * 50_000, "-" * 100_000],
    ids=["at_100k", "digit_100k", "a_at_100k", "dash_100k"],
)
def test_pathological_tokens_do_not_hang(clf, payload):
    """Regexes must stay linear on adversarial single tokens (ReDoS guard)."""
    started = time.perf_counter()
    clf.classify(tokens_for_line([payload]))
    assert time.perf_counter() - started < 5.0


def test_missing_manifest_raises_clear_error(tmp_path: Path):
    with pytest.raises(RuntimeError, match="manifest"):
        GLiNERLayoutPIIClassifier(tmp_path)


def test_tampered_model_is_rejected(tmp_path: Path):
    manifest = {
        "models": {
            "gliner25_layout_pii": {
                "file": "gliner25_pii_layout.onnx",
                "sha256": "0" * 64,
            }
        }
    }
    (tmp_path / "model_manifest.json").write_text(json.dumps(manifest), encoding="utf-8")
    (tmp_path / "gliner25_pii_layout.onnx").write_bytes(b"not a real model")
    with pytest.raises(RuntimeError, match="integrity"):
        GLiNERLayoutPIIClassifier(tmp_path)


def test_committed_manifest_matches_model_files():
    """The shipped app refuses to start if manifest digests drift from the embedded files."""
    manifest = json.loads((MODELS / "model_manifest.json").read_text(encoding="utf-8"))
    gliner = manifest["models"]["gliner25_layout_pii"]
    ocr = manifest["models"]["paddleocr_vl_stage1"]
    for entry in (gliner, ocr):
        path = MODELS / entry["file"]
        assert path.is_file(), f"missing model file {path}"
        assert hashlib.sha256(path.read_bytes()).hexdigest() == entry["sha256"]
    weights = MODELS / ocr["weights_bin"]
    assert hashlib.sha256(weights.read_bytes()).hexdigest() == ocr["weights_bin_sha256"]


def test_runtime_import_graph_does_not_pull_torch():
    """The live pipeline must not depend on the training stack (torch)."""
    import subprocess
    import sys

    code = (
        "import sys;"
        "import src.pipeline.pii_classifier, src.pipeline.redactor, src.pipeline.ocr_engine;"
        "print('torch' in sys.modules)"
    )
    result = subprocess.run(
        [sys.executable, "-c", code], cwd=str(ROOT), capture_output=True, text=True, check=True
    )
    assert result.stdout.strip() == "False", result.stdout


def test_feature_contract_is_stable():
    assert CLASS_LABELS[0] == "NONE"
    assert CLASS_LABELS.index("IP_ADDRESS") if "IP_ADDRESS" in CLASS_LABELS else True
    assert GLYPH_FEATURE_DIM == 262
    with pytest.raises(ValueError):
        _extract_glyph_feature(np.zeros((0, 0)), line_top=0, line_bot=10, crop_y0=0, crop_y1=0)


def test_german_money_amounts_are_not_read_as_phones():
    """Regression (C6 control scene): the trailing-comma phone tolerance must not
    swallow German money shapes - "24.205,57" has 7 digits and would otherwise
    create a phone region in a scene that must stay region-free."""
    from src.pipeline.pii_patterns import is_phone_number

    for betrag in ("24.205,57", "24.471,21", "24.736,02", "25.000,00", "1.234.567,89"):
        assert not is_phone_number(betrag), betrag


def test_glued_sentence_comma_keeps_phones_valid():
    """German sentence punctuation glues to the last digit group ("... 345, bitte").
    The join validator sees raw token texts, so the trailing comma must stay inside
    the phone grammar - and dates/references stay excluded."""
    from src.pipeline.pii_patterns import is_phone_number

    for nummer in ("+49 160 000 0123,", "040 000 12 345", "(0711) 12 34 56"):
        assert is_phone_number(nummer)
    for andere in ("2026-07-14", "2026-0777", "01.01.2027"):
        assert not is_phone_number(andere)
