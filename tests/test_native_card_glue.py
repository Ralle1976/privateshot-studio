"""The shipped engine claims a card number the OCR glued onto its label.

Measured on Windows.Media.Ocr: 'Kartennummer:' one pixel ahead of the card, or
printed without a space, comes back as ONE word ('Kartennummer:4012'). The card
rule started at a word that is only digits, so it produced no region and the whole
number stayed readable in the redacted screenshot. The same recogniser splits a
group ('1882' as '188 2' or as four single digits) and merges two
('401288888888 1882'); the four-groups-of-four test then handed the decision to the
checksum alone, and one garbled digit leaked the card.

The shapes run through bench_eval.exe: the real classifier over synthetic token TSVs.
"""

from __future__ import annotations

import pytest

from tests.test_native_fixes import _make_tok_tsv, _run_bench_batch

CARD = "4012888888881881"
AMEX = "378282246310005"
BAD = CARD[:-1] + "2"  # the same card, check digit broken
G1, G2, G3 = CARD[:4], CARD[4:8], CARD[8:12]

CASES: dict[str, list[list[str]]] = {
    "glued_valid": [["Kartennummer:" + G1, G2, G3, CARD[12:]]],
    "glued_amex": [["Kartennummer:3782", "822463", "10005"]],
    "glued_bad_luhn": [["Kartennummer:" + G1, G2, G3, BAD[12:]]],
    "glued_split_bad_luhn": [["Kartennummer:" + G1, G2, G3, *BAD[12:]]],
    "split_bad_luhn": [[G1, G2, G3, BAD[12:15], BAD[15]]],
    "merged_bad_luhn": [[CARD[:12], BAD[12:]]],
    "glued_ean": [["Artikelnummer:4006381333931"]],
    "glued_amount": [["Rechnung:1234", "bezahlt"]],
    "glued_phone": [["Telefon:0176", "55554444"]],
}


@pytest.fixture(scope="module")
def regions(tmp_path_factory: pytest.TempPathFactory) -> dict[str, list[dict]]:
    tmp = tmp_path_factory.mktemp("native_card_glue")
    specs: dict[str, str] = {}
    for name, lines in CASES.items():
        tsv = tmp / f"{name}.tsv"
        _make_tok_tsv(tsv, lines)
        specs[name] = f"tok\t{tsv}"
    results, _ = _run_bench_batch(tmp, specs)
    return {name: result["regions"] for name, result in results.items()}


def _digits(regs: list[dict], action: str) -> str:
    """The digits inside the card regions of one action."""
    return "".join(
        ch for r in regs if r["type"] == "CREDIT_CARD" and r["action"] == action for ch in r["text"] if ch.isdigit()
    )


def test_glued_card_is_redacted_over_all_groups(regions: dict[str, list[dict]]) -> None:
    for case, ziffern in (("glued_valid", CARD), ("glued_amex", AMEX)):
        assert _digits(regions[case], "REDACT") == ziffern, (case, regions[case])
        assert not any(r["type"] == "PHONE_NUMBER" for r in regions[case]), (case, regions[case])


def test_split_or_merged_groups_do_not_hang_on_the_checksum(regions: dict[str, list[dict]]) -> None:
    """Sixteen digits in blocks of four are a card by shape; a garbled digit costs
    the clean redaction, never the claim."""
    for case in ("glued_bad_luhn", "glued_split_bad_luhn", "split_bad_luhn", "merged_bad_luhn"):
        assert _digits(regions[case], "REVIEW") == BAD, (case, regions[case])
        assert not any(r["type"] == "PHONE_NUMBER" for r in regions[case]), (case, regions[case])


def test_glued_digits_that_are_no_card_stay_untouched(regions: dict[str, list[dict]]) -> None:
    """The card rule must not claim these. The token classifier labels a glued article
    number as a card on its own (measured before this rule existed) - that is its
    own behaviour, not the card contract."""
    for case in ("glued_ean", "glued_amount", "glued_phone"):
        regel = [r for r in regions[case] if r["type"] == "CREDIT_CARD" and r["reason"].startswith("Kartennummer")]
        assert not regel, (case, regions[case])
