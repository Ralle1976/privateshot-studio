"""The shipped engine missed every value the OCR glued onto its label.

Measured on Windows.Media.Ocr (six fonts): a label printed without a space comes
back as ONE word ('Telefon:0176 12345678', 'IBAN:DE89 3704 0044 0532 0130 00',
'Geburtsdatum:14.03.1968'); in small fonts the colon is read as a dot ('Tel.0176')
or dropped ('API-Keysk-live-ABCDEFGH1234'). Every rule starts at the value word, so
the phone, the IBAN, the date of birth, the mail, the tax id, the street and the key
produced no region - the IBAN came back as a card REVIEW on its last four groups.

The shapes run through bench_eval.exe: the real classifier over synthetic token TSVs,
each glued form against the same form with the label apart; the last test goes
through the real recogniser.
"""

from __future__ import annotations

import json
import os
from pathlib import Path

import pytest

from tests.test_native_fixes import _make_tok_tsv, _run_bench_batch

IBAN_TAIL = ["3704", "0044", "0532", "0130", "00"]
PHONE = ["Telefon:", "0176", "12345678"]
DOB = ["Geburtsdatum:", "14.03.1968"]
MAIL = ["E-Mail:", "anna.mueller@acme.de"]

# the glued words, the same form with the label apart, the type, the value
TWINS: list[tuple[list[str], list[str], str, str]] = [
    (["IBAN:DE89", *IBAN_TAIL], ["IBAN:", "DE89", *IBAN_TAIL], "IBAN_ACCOUNT", "DE89 3704 0044 0532 0130 00"),
    (["IBANDE89", *IBAN_TAIL], ["IBAN:", "DE89", *IBAN_TAIL], "IBAN_ACCOUNT", "DE89 3704 0044 0532 0130 00"),
    (["iban=DE89", *IBAN_TAIL], ["iban:", "DE89", *IBAN_TAIL], "IBAN_ACCOUNT", "DE89 3704 0044 0532 0130 00"),
    (["IBAN:DE893704", "0044", "0532", "0130", "00"], ["IBAN:", "DE893704", "0044", "0532", "0130", "00"], "IBAN_ACCOUNT", "DE893704 0044 0532 0130 00"),
    (["Kontoverbindung:DE44", "5001", "0517", "5407", "3249", "31"], ["Kontoverbindung:", "DE44", "5001", "0517", "5407", "3249", "31"], "IBAN_ACCOUNT", "DE44 5001 0517 5407 3249 31"),
    (["Telefon:0176", "12345678"], PHONE, "PHONE_NUMBER", "0176 12345678"),
    (["Telefon0176", "12345678"], PHONE, "PHONE_NUMBER", "0176 12345678"),
    (["Telefon:+49", "176", "12345678"], ["Telefon:", "+49", "176", "12345678"], "PHONE_NUMBER", "+49 176 12345678"),
    (["Mobil:01761234567"], ["Mobil:", "01761234567"], "PHONE_NUMBER", "01761234567"),
    (["Tel.0176", "12345678"], ["Tel.", "0176", "12345678"], "PHONE_NUMBER", "0176 12345678"),
    (["Geburtsdatum:14.03.1968"], DOB, "DATE_OF_BIRTH", "14.03.1968"),
    (["Geburtsdatum14.03.1968"], DOB, "DATE_OF_BIRTH", "14.03.1968"),
    (["Geb.:14.03.1968"], ["Geb.:", "14.03.1968"], "DATE_OF_BIRTH", "14.03.1968"),
    (["Geb.14.03.1968"], ["Geb.:", "14.03.1968"], "DATE_OF_BIRTH", "14.03.1968"),
    (["E-Mail:anna.mueller@acme.de"], MAIL, "EMAIL", "anna.mueller@acme.de"),
    (["E-Mailanna.mueller@acme.de"], MAIL, "EMAIL", "anna.mueller@acme.de"),
    (["Kontakt:anna.mueller", "@", "acme.de"], ["Kontakt:", "anna.mueller", "@", "acme.de"], "EMAIL", "anna.mueller @ acme.de"),
    (["Steuer-ID:66", "789", "012", "345"], ["Steuer-ID:", "66", "789", "012", "345"], "SSN_TAX_ID", "66 789 012 345"),
    (["Steuer-ID.66", "789", "012", "345"], ["Steuer-ID:", "66", "789", "012", "345"], "SSN_TAX_ID", "66 789 012 345"),
    (["Steuernummer:12/345/67890"], ["Steuernummer:", "12/345/67890"], "SSN_TAX_ID", "12/345/67890"),
    (["Straße:Kirchsteig", "9"], ["Straße:", "Kirchsteig", "9"], "STREET_ADDRESS", "Kirchsteig 9"),
    (["StraßeKirchsteig", "9"], ["Straße:", "Kirchsteig", "9"], "STREET_ADDRESS", "Kirchsteig 9"),
    (["Adresse:Hauptstr.", "12"], ["Adresse:", "Hauptstr.", "12"], "STREET_ADDRESS", "Hauptstr. 12"),
    (["Name:Anna", "Müller"], ["Name:", "Anna", "Müller"], "FULL_NAME", "Anna Müller"),
    (["NameAnna", "Müller"], ["Name:", "Anna", "Müller"], "FULL_NAME", "Anna Müller"),
    (["Name.Anna", "Müller"], ["Name:", "Anna", "Müller"], "FULL_NAME", "Anna Müller"),
    (["API-Key:sk-live-ABCDEFGH1234"], ["API-Key:", "sk-live-ABCDEFGH1234"], "API_KEY_SECRET", "sk-live-ABCDEFGH1234"),
    (["API-Keysk-live-ABCDEFGH1234"], ["API-Key:", "sk-live-ABCDEFGH1234"], "API_KEY_SECRET", "sk-live-ABCDEFGH1234"),
    (["phone=0176", "12345678"], PHONE, "PHONE_NUMBER", "0176 12345678"),
    (["email=anna.mueller@acme.de"], MAIL, "EMAIL", "anna.mueller@acme.de"),
]

# Words whose colon, dot or digits are no label: no region before the rule, none after it.
NO_LABEL: dict[str, list[str]] = {
    "url": ["https://example.com/path?q=1"],
    "host_port": ["www.example.com:443"],
    "ipv6": ["2001:db8::1"],
    "testnet_port": ["192.0.2.10:443"],
    "drive": ["C:", "Users", "Public"],
    "ratio": ["16:9"],
    "verse": ["Joh3:16"],
    "utc_offset": ["UTC+01:00"],
    "query": ["index.html?key=1"],
    "smiley": ["Smile:)"],
    "time": ["Treffen", "12:30", "-", "17:00", "Uhr"],
    "time_glued": ["Uhrzeit:12:30"],
    "bearer": ["Authorization:", "Bearer", "abc"],
    "compound_kundendienst": ["Kundendienst", "24"],
    "compound_namespace": ["Namespace", "X"],
    "compound_telegramm": ["Telegramm2024"],
    "date_alone": ["12.03.1968"],
    "label_alone": ["Telefon:"],
    "label_only": ["Telefon"],
    "street_abbreviation": ["Str."],
}

# the page of the real-OCR test: text, type, what the recogniser must have read for the claim
PAGE = [
    ("Telefon:0176 12345678", "PHONE_NUMBER", ("0176 12345678",)),
    ("IBAN:DE89 3704 0044 0532 0130 00", "IBAN_ACCOUNT", ("DE89", "3704 0044 0532 0130")),
    ("Geburtsdatum:14.03.1968", "DATE_OF_BIRTH", ("14.03.1968",)),
    ("E-Mail:anna.mueller@acme.de", "EMAIL", ("anna.mueller@acme.de",)),
    ("Steuer-ID:66 789 012 345", "SSN_TAX_ID", ("66 789 012 345",)),
    ("Straße:Kirchsteig 9", "STREET_ADDRESS", ("Kirchsteig 9",)),
    ("API-Key:sk-live-ABCDEFGH1234", "API_KEY_SECRET", ("sk-live-ABCDEFGH1234",)),
    ("Treffen 12:30 - 17:00 Uhr", None, ()),
    ("https://example.com/path?q=1", None, ()),
]


@pytest.fixture(scope="module")
def regions(tmp_path_factory: pytest.TempPathFactory) -> dict[str, list[dict]]:
    tmp = tmp_path_factory.mktemp("native_label_glue")
    specs: dict[str, str] = {}
    for i, (glued, apart, _kind, _value) in enumerate(TWINS):
        for tag, words in (("glued", glued), ("apart", apart)):
            tsv = tmp / f"{tag}{i}.tsv"
            _make_tok_tsv(tsv, [words])
            specs[f"{tag}{i}"] = f"tok\t{tsv}"
    for name, words in NO_LABEL.items():
        tsv = tmp / f"{name}.tsv"
        _make_tok_tsv(tsv, [words])
        specs[name] = f"tok\t{tsv}"
    results, _ = _run_bench_batch(tmp, specs)
    return {name: result["regions"] for name, result in results.items()}


def _kinds(regs: list[dict]) -> list[tuple[str, str]]:
    return sorted((r["type"], r["action"]) for r in regs)


def test_glued_value_is_redacted(regions: dict[str, list[dict]]) -> None:
    for i, (glued, _apart, kind, value) in enumerate(TWINS):
        hit = [r for r in regions[f"glued{i}"] if r["type"] == kind and r["action"] == "REDACT"]
        assert len(hit) == 1, (glued, regions[f"glued{i}"])
        assert hit[0]["text"] == " ".join(glued) and hit[0]["text"].endswith(value), (glued, hit[0])
        assert any(r["type"] == kind and r["action"] == "REDACT" for r in regions[f"apart{i}"]), (glued, regions[f"apart{i}"])
        assert _kinds(regions[f"glued{i}"]) == _kinds(regions[f"apart{i}"]), (glued, regions[f"glued{i}"], regions[f"apart{i}"])


def test_region_covers_the_whole_word(regions: dict[str, list[dict]]) -> None:
    """The picture has no seam between the label and its value: a region that
    covers one half of the word is a region with a readable half."""
    for i, (glued, _apart, kind, _value) in enumerate(TWINS):
        widths = [max(12, 10 * len(word)) for word in glued]
        hit = next(r for r in regions[f"glued{i}"] if r["type"] == kind)
        assert hit["tok"] == list(range(len(glued))), (glued, hit)
        assert (hit["x"], hit["y"], hit["w"], hit["h"]) == (40, 40, sum(widths) + 6 * (len(glued) - 1), 14), (glued, hit)


def test_no_label_no_region(regions: dict[str, list[dict]]) -> None:
    for name in NO_LABEL:
        assert regions[name] == [], (name, regions[name])


def test_stored_structural_code_is_not_cut(tmp_path: Path) -> None:
    """A word the user's own structural regex names is that code, not a label
    with a value behind it."""
    tsv = tmp_path / "code.tsv"
    _make_tok_tsv(tsv, [["Telefon:01761234567"]])
    heuristics = tmp_path / "heuristics.json"
    heuristics.write_text(
        json.dumps({"custom_structural_regexes": [r"^Telefon:\d{11}$"], "learned_regexes": []}),
        encoding="utf-8",
    )
    stored, _ = _run_bench_batch(
        tmp_path,
        {"stored": f"tok\t{tsv}"},
        extra_env={"PRIVATESHOT_HEURISTICS_PATH": str(heuristics), "PRIVATESHOT_BENCH_LOAD_HEURISTICS": "1"},
    )
    plain, _ = _run_bench_batch(tmp_path, {"plain": f"tok\t{tsv}"})

    cut = plain["plain"]["regions"]
    assert [r["type"] for r in cut] == ["PHONE_NUMBER"], cut
    code = stored["stored"]["regions"]
    assert [(r["type"], r["text"], r["tok"]) for r in code] == [("CUSTOM_PATTERN_REGEX", "Telefon:01761234567", [0])], code


@pytest.mark.parametrize(("font_file", "size"), [("segoeui.ttf", 14), ("segoeui.ttf", 16)])
def test_real_ocr_glued_labels(tmp_path: Path, font_file: str, size: int) -> None:
    """The recogniser itself: a value it read correctly behind its label is
    redacted, whichever way it glued the two."""
    from PIL import Image, ImageDraw, ImageFont

    pytest.importorskip("PIL")
    font_path = Path(os.environ.get("WINDIR", "")) / "Fonts" / font_file
    if not font_path.is_file():
        pytest.skip(f"{font_file} not installed")
    top, row_h = 10, 45
    img = Image.new("RGB", (900, row_h * len(PAGE) + 20), (255, 255, 255))
    draw = ImageDraw.Draw(img)
    face = ImageFont.truetype(str(font_path), size)
    for i, (text, _kind, _read) in enumerate(PAGE):
        draw.text((20, top + i * row_h), text, font=face, fill=(0, 0, 0))
    png = tmp_path / "page.png"
    img.save(png)

    results, _ = _run_bench_batch(tmp_path, {"page": f"img\t{png}"})
    result = results["page"]
    if not result.get("tokens"):
        pytest.skip("Windows.Media.Ocr returned no tokens")

    def on_line(i: int, cy: int) -> bool:
        return top + i * row_h - 8 <= cy <= top + i * row_h + size + 8

    words = [[t[-1] for t in result["tokens"] if on_line(i, t[1] + t[3] // 2)] for i in range(len(PAGE))]
    glued = [w for ws in words for w in ws if ":" in w and any(ch.isdigit() for ch in w.rsplit(":", 1)[-1])]
    if not glued:
        pytest.skip("the recogniser kept label and value apart on every line")

    redacted = 0
    for i, (text, kind, read) in enumerate(PAGE):
        regs = [r for r in result["regions"] if on_line(i, r["y"] + r["h"] // 2)]
        if kind is None:
            assert all(set(r["text"].split()) <= set(words[i]) for r in regs), (text, regs)
        elif all(part in " ".join(words[i]) for part in read):
            hit = [r for r in regs if r["type"] == kind and r["action"] == "REDACT" and all(part in r["text"] for part in read)]
            assert hit, (text, words[i], regs)
            redacted += 1
    assert redacted >= 4, words
