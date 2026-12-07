"""A printed secret behind the label that names it stayed readable.

Measured on the shipped engine before the rule (bench_eval.exe, token path, the category
layers of the product): of 78 pairings of thirteen secret labels with six values
('Passwort: geheim123', 'Token: abc', 'API-Key: xK9#mQ2') 20 had a region with the label
apart and 13 with it glued. The value carries no structure of its own, so no rule started
at it; only 'sk-live-...' did. A login name behind 'Benutzername:' was the same picture
(16 of 36, 14 of 36).

The rule reads the word behind the label instead. Pinned with it: what an interface says
about a secret stays readable, a value that carries its own type keeps that type, and a
value of two words is taken whole. The last test goes through the real recogniser.
"""

from __future__ import annotations

import os
from pathlib import Path

import pytest

from tests.test_native_fixes import _run_bench_batch

SECRET = ("API_KEY_SECRET", "REDACT")
LOGIN = ("AMBIGUOUS_NAME", "REVIEW")

# the words of the line, the words the region must cover, type and action
VALUES: list[tuple[list[str], list[str], tuple[str, str]]] = [
    (["Passwort:", "geheim123"], ["geheim123"], SECRET),
    (["Kennwort:", "Sommer2024"], ["Sommer2024"], SECRET),
    (["API-Key:", "f4a9c1e7b2d8"], ["f4a9c1e7b2d8"], SECRET),
    (["Zugangscode:", "4471"], ["4471"], SECRET),
    (["Client-Secret:", "xK9#mQ2"], ["xK9#mQ2"], SECRET),
    (["password", "=", "hunter2"], ["hunter2"], SECRET),
    # the scheme word of a header is not the secret; the word behind it is
    (["Authorization:", "Bearer", "dXNlcjpwYXNz"], ["dXNlcjpwYXNz"], SECRET),
    (["Passwort:", "'geheim'"], ["'geheim'"], SECRET),
    (["Passwort:", "Sommer", "2024"], ["Sommer", "2024"], SECRET),
    (["Passwort:", "geheim", "123"], ["geheim", "123"], SECRET),
    (["Benutzername:", "mmuster71"], ["mmuster71"], LOGIN),
    (["user:", "anna"], ["anna"], LOGIN),
]

# one printed word: the region covers it whole, there is no readable half
GLUED: list[tuple[str, tuple[str, str]]] = [
    ("Passwort:geheim123", SECRET),
    ("password=geheim123", SECRET),
    ("Token=abc123", SECRET),
    ("DB_PASSWORD=S3cret!", SECRET),
    ("api_key=xyz789", SECRET),
    ("otp=123456", SECRET),
    ("Passwort.abc123", SECRET),
    ("Passwort123", SECRET),
    ("PIN1234", SECRET),
    ("cvv:123", SECRET),
    ("Zugangscode:4471", SECRET),
    ("Benutzername=mmuster", LOGIN),
]

# what an interface says about a secret, and the measure of one: no region at all
INTERFACE: list[list[str]] = [
    ["Passwort:", "vergessen?"],
    ["Passwort:", "zurücksetzen"],
    ["Token:", "abgelaufen"],
    ["API-Key:", "erstellen"],
    ["Benutzer:", "anmelden"],
    ["Login:", "erforderlich"],
    ["Passwort:", "ändern"],
    ["Kennwort:", "eingeben"],
    ["Passwort:", "mindestens", "8", "Zeichen"],
    ["Passwort:", "muss", "gesetzt", "werden"],
    ["Passwort:", "6-stellig"],
    ["PIN:", "4-stellig"],
    ["Password:", "at", "least", "8", "characters"],
    ["Passwort:"],
    ["Passwort"],
]

# a value in a sentence or between two columns: only the value is covered
IN_TEXT: list[tuple[list[str], list[str]]] = [
    (["Das", "Passwort:", "abc123", "gilt", "nicht"], ["abc123"]),
    (["Passwort:", "geheim123", "ändern"], ["geheim123"]),
    (["Passwort:", "geheim123", "|", "Benutzer:", "admin"], ["geheim123", "admin"]),
]

# a word that names no secret, and a label that is the value of another
NO_VALUE: dict[str, list[str]] = {
    "label_alone": ["Passwort"],
    "door_key": ["Schlüssel:", "rot"],
    "label_is_no_value": ["Benutzername:", "Passwort"],
}

# the label too far from its value, the value on the line under it, in another block
GEOMETRY: dict[str, list[tuple[list[str], dict]]] = {
    "far_apart": [(["Passwort:"], {}), (["geheim123"], {"x": 400})],
    "under_it": [(["Passwort:"], {}), (["geheim123"], {"line": 1})],
    "other_block": [(["Passwort:"], {}), (["geheim123"], {"block": 1})],
}

# a value that carries its own structure keeps its own type
TYPED: list[tuple[list[str], str]] = [
    (["Passwort:", "01761234567"], "PHONE_NUMBER"),
    (["Token:", "sk-live-ABCDEFGH1234"], "API_KEY_SECRET"),
    (["E-Mail:", "anna.mueller@acme.de"], "EMAIL"),
]

# the page of the real-OCR test: the line, type and action of the region or none, the
# words it must cover
PAGE: list[tuple[str, tuple[str, str] | None, list[str]]] = [
    ("Passwort: geheim123", SECRET, ["geheim123"]),
    ("Kennwort: Sommer2024", SECRET, ["Sommer2024"]),
    ("API-Key:xK9mQ2Lp", SECRET, ["xK9mQ2Lp"]),
    ("password=hunter2", SECRET, ["hunter2"]),
    ("PIN: 4471", SECRET, ["4471"]),
    ("Passwort: geheim 123", SECRET, ["geheim", "123"]),
    ("Benutzername: mmuster71", LOGIN, ["mmuster71"]),
    ("Passwort: vergessen?", None, []),
    ("Token: abgelaufen", None, []),
]

# a region of a line: type and action, the words of that line it covers, the region
Found = tuple[tuple[str, str], list[str], dict]


def _tok_rows(words: list[str], line: int, x: int = 40, block: int = 0) -> list[str]:
    rows = []
    for word in words:
        w = max(12, 10 * len(word))
        rows.append(f"{x}\t{40 + line * 36}\t{w}\t14\t{line}\t{block}\t{word}\n")
        x += w + 6
    return rows


@pytest.fixture(scope="module")
def sheet(tmp_path_factory: pytest.TempPathFactory) -> dict[str, list[Found]]:
    """Every line of the module on one sheet, per line the regions with the words of
    that line they cover."""
    cases: list[tuple[str, list[tuple[list[str], dict]]]] = []
    for i, (words, _cover, _kind) in enumerate(VALUES):
        cases.append((f"value{i}", [(words, {})]))
    for i, (word, _kind) in enumerate(GLUED):
        cases.append((f"glued{i}", [([word], {})]))
    for i, words in enumerate(INTERFACE):
        cases.append((f"interface{i}", [(words, {})]))
    for i, (words, _cover) in enumerate(IN_TEXT):
        cases.append((f"intext{i}", [(words, {})]))
    cases.extend((name, [(words, {})]) for name, words in NO_VALUE.items())
    cases.extend(GEOMETRY.items())
    for i, (words, _kind) in enumerate(TYPED):
        cases.append((f"typed{i}", [(words, {})]))

    rows: list[str] = []
    for n, (_name, parts) in enumerate(cases):
        for words, where in parts:
            rows.extend(_tok_rows(words, 3 * n + where.get("line", 0), x=where.get("x", 40), block=where.get("block", 0)))

    tmp = tmp_path_factory.mktemp("native_label_value")
    tsv = tmp / "sheet.tsv"
    tsv.write_text("".join(rows), encoding="utf-8")
    results, _ = _run_bench_batch(tmp, {"sheet": f"tok\t{tsv}"})
    data = results["sheet"]
    tokens = data["tokens"]
    by_line: dict[int, list[Found]] = {}
    for r in data["regions"]:
        for line in {tokens[t][4] for t in r["tok"]}:
            by_line.setdefault(line, []).append(((r["type"], r["action"]), [tokens[t][6] for t in r["tok"] if tokens[t][4] == line], r))
    return {name: by_line.get(3 * n, []) for n, (name, _parts) in enumerate(cases)}


def _kinds(found: list[Found]) -> set[tuple[str, str]]:
    return {kind for kind, _words, _r in found}


def _covered(found: list[Found]) -> set[str]:
    return {word for _kind, words, _r in found for word in words}


def test_value_behind_the_label(sheet: dict[str, list[Found]]) -> None:
    """With the label apart the region is the value's box alone: the label stays
    readable."""
    for i, (words, cover, kind) in enumerate(VALUES):
        found = sheet[f"value{i}"]
        assert _kinds(found) == {kind}, (words, found)
        assert _covered(found) == set(cover), (words, found)


def test_glued_word_is_covered_whole(sheet: dict[str, list[Found]]) -> None:
    """The picture has no seam between the label and its value: a region that covers
    one half of the word is a region with a readable half."""
    for i, (word, kind) in enumerate(GLUED):
        found = sheet[f"glued{i}"]
        assert _kinds(found) == {kind}, (word, found)
        region = found[0][2]
        assert region["text"] == word, (word, region)
        assert (region["x"], region["y"], region["w"], region["h"]) == (40, 40 + 3 * (len(VALUES) + i) * 36, max(12, 10 * len(word)), 14), (word, region)


def test_interface_text_stays_readable(sheet: dict[str, list[Found]]) -> None:
    for i, words in enumerate(INTERFACE):
        assert sheet[f"interface{i}"] == [], (words, sheet[f"interface{i}"])
    for name in (*NO_VALUE, *GEOMETRY):
        assert sheet[name] == [], (name, sheet[name])


def test_value_in_a_sentence(sheet: dict[str, list[Found]]) -> None:
    for i, (words, cover) in enumerate(IN_TEXT):
        found = sheet[f"intext{i}"]
        assert _covered(found) == set(cover), (words, found)


def test_value_with_its_own_type_keeps_it(sheet: dict[str, list[Found]]) -> None:
    for i, (words, kind) in enumerate(TYPED):
        value = words[-1]
        found = sheet[f"typed{i}"]
        assert {k[0] for k, ws, _r in found if value in ws} == {kind}, (words, found)
        assert value in _covered(found), (words, found)


@pytest.mark.parametrize(("font_file", "size"), [("segoeui.ttf", 14), ("segoeui.ttf", 16)])
def test_real_ocr_value_behind_label(tmp_path: Path, font_file: str, size: int) -> None:
    """The recogniser itself: a value it read correctly behind the label that names it
    is redacted, whichever way it glued the two."""
    pytest.importorskip("PIL")
    from PIL import Image, ImageDraw, ImageFont

    font_path = Path(os.environ.get("WINDIR", "")) / "Fonts" / font_file
    if not font_path.is_file():
        pytest.skip(f"{font_file} not installed")
    top, row_h = 10, 45
    img = Image.new("RGB", (900, row_h * len(PAGE) + 20), (255, 255, 255))
    draw = ImageDraw.Draw(img)
    face = ImageFont.truetype(str(font_path), size)
    for i, (text, _kind, _cover) in enumerate(PAGE):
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
    covered = 0
    for i, (text, kind, cover) in enumerate(PAGE):
        regs = [r for r in result["regions"] if on_line(i, r["y"] + r["h"] // 2)]
        if kind is None:
            assert all(r["type"] not in {SECRET[0], LOGIN[0]} for r in regs), (text, words[i], regs)
        elif all(word in words[i] for word in cover):
            # a value of two words is two boxes, one per word
            hit = [(r, word) for r in regs for word in cover if (r["type"], r["action"]) == kind and word in r["text"]]
            assert {word for _r, word in hit} == set(cover), (text, words[i], regs)
            covered += 1
    assert covered >= 4, words
