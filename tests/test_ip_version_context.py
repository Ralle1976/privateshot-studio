"""A software version is not an address when the word in front of it ends in "version".

'Version 2.3.4.5' prints the cue word and the quad as two OCR words, so the literal rules alone
cannot tell them from an address. Switched on, the opt-in IP layer leaves such a quad alone - in
the native engine and in the Python pipeline alike. Nothing else counts as a cue: OCR reads a check
mark as 'v', a table cell can end in 'kernel', and a word behind the quad can name the host
('server 203.0.113.9 release'). Both engines read the same token boxes here and must agree on every
scene. The Python half is pinned on its own as well, because the native half needs bench_eval.exe.

All literals are RFC 5737 documentation addresses (192.0.2.0/24, 198.51.100.0/24, 203.0.113.0/24)
or RFC 3849 documentation prefixes, so the repository stays free of private network addresses.
"""

from __future__ import annotations

from pathlib import Path

import pytest

from src.pipeline.ip_literals import ip_token_kind
from src.pipeline.ocr_engine import OCRToken
from src.pipeline.pii_classifier import GLiNERLayoutPIIClassifier
from tests.test_native_ip_address import ALL_LAYERS, IP_LAYER, _make_tok_tsv, _run_bench_batch

ROOT = Path(__file__).resolve().parents[1]

# (name, words per line, does the IP layer redact an address when switched on?)
SCENES = [
    # The word right in front of the quad ends in "version": a software version.
    ("version_word", [["Version", "2.3.4.5"]], False),
    ("hyphenated_version_label", [["App-Version:", "2.3.4.5"]], False),
    ("german_compound_version", [["Programmversion:", "2.3.4.5"]], False),
    ("quoted_version_word", [["„Version“", "2.3.4.5"]], False),
    # Abbreviations and product words are no cue: OCR reads a check mark as 'v', and a table
    # cell can end in 'kernel'.
    ("bare_v", [["v", "2.3.4.5"]], True),
    ("abbreviated_rev", [["rev", "2.3.4.5"]], True),
    ("kernel_word", [["kernel", "5.15.0.56"]], True),
    ("firmware_word", [["Firmware", "2.4.1.0"]], True),
    # A word behind the quad is not read: it can name the host of a table row.
    ("trailing_release", [["the", "2.3.4.5", "release"]], True),
    ("host_with_environment", [["Server", "203.0.113.9", "release"]], True),
    # No cue word directly in front of the quad: it stays an address.
    ("bare_quad", [["2.3.4.5"]], True),
    ("cue_one_word_away", [["Version", "15", "of", "2.3.4.5"]], True),
    ("server_label", [["Server:", "203.0.113.9"]], True),
    ("host_named_release", [["release", "203.0.113.9"]], True),
    ("host_named_build", [["build", "203.0.113.9"]], True),
    ("label_on_the_line_above", [["Version:"], ["203.0.113.9"]], True),
    # A quad with a port is a service address, whatever is printed in front of it. So is the host
    # of a URL.
    ("quad_with_port", [["Version", "2.3.4.5:8443"]], True),
    ("url_host_behind_cue_word", [["Version", "https://5.15.0.56/"]], True),
    # A label printed without a space is the word in front of the literal, whether its separator
    # is glued to the label or to the word before it.
    ("glued_version_label", [["Version:5.15.0.56"]], False),
    ("glued_equals_label", [["version=5.15.0.56"]], False),
    ("equals_on_cue_word", [["Version=", "5.15.0.56"]], False),
    # A bracket around the version is punctuation. A port behind the closing bracket makes it a
    # service address.
    ("version_in_brackets", [["Version=[2.3.4.5]"]], False),
    ("bracketed_version_with_port", [["Version=[2.3.4.5]:80"]], True),
    ("glued_host_with_port", [["Host:192.0.2.5:443"]], True),
    ("glued_ipv6_label", [["Host:2001:db8::1"]], True),
    ("glued_bracketed_host", [["ip=[2001:db8::1]:443"]], True),
    ("glued_mail_label", [["mailto:192.0.2.5"]], True),
    # One label in front: a single letter or a second label hides the literal. An IPv6 literal that
    # starts with letters is read as a whole first.
    ("one_letter_label", [["x:192.0.2.5"]], False),
    ("two_labels", [["ab:cd:192.0.2.5"]], False),
    ("hex_letters_ipv6", [["dead:beef::1"]], True),
    # A digit belongs to a label of the IP layer, unlike in the engine's own label rule: behind the
    # label there must be an address. Two ASCII letters still name the label.
    ("label_with_digit", [["srv01:192.0.2.5"]], True),
    ("label_with_digit_and_port", [["srv01:192.0.2.5:443"]], True),
    ("address_family_label", [["IPv6:2001:db8::1"]], True),
    ("one_letter_and_digit_label", [["v4:192.0.2.5"]], False),
    # Both engines split a glued label in two before the IP layer runs, whatever the label says. A
    # character outside ASCII belongs to the label there; only ASCII letters are counted, and two
    # of them name a label.
    ("label_with_non_ascii_letter", [["Größe:198.51.100.7"]], True),
    ("non_ascii_sign_without_ascii_letters", [["Ö:192.0.2.5"]], False),
    # Behind a second separator the IP layer reads the label the same way.
    ("non_ascii_label_with_port", [["Größe:198.51.100.7:443"]], True),
    ("non_ascii_label_bracketed_host", [["Gerät=[2001:db8::1]:443"]], True),
    # A label with a character outside ASCII can still end in the version word.
    ("non_ascii_version_label", [["Größe-version=2.3.4.5"]], False),
    # The word in front of the quad is folded by both engines, and so is a glued label once the
    # engines have split it off: 'Versión 2.3.4.5' and 'versiøn:2.3.4.5' are versions. A login is
    # not split; its name is read in lower-case letters only, so a letter the text recognition
    # misread stays misread and the quad behind it is an address.
    ("accented_version_word", [["Versión", "2.3.4.5"]], False),
    ("folded_letter_glued_label", [["versiøn:2.3.4.5"]], False),
    ("folded_letter_login", [["versiøn@2.3.4.5"]], True),
]
SCENE_IDS = [scene[0] for scene in SCENES]


def _tokens(lines: list[list[str]]) -> list[OCRToken]:
    """The same token boxes `_make_tok_tsv` writes for the native engine."""
    out: list[OCRToken] = []
    for line_idx, words in enumerate(lines):
        x = 40
        for word in words:
            w = max(12, len(word) * 9)
            out.append(OCRToken(len(out), word, x, 40 + line_idx * 36, w, 14, 0.97, line_idx, 0))
            x += w + 6
    return out


def _native_ips(result: dict) -> list[dict]:
    return [r for r in result["regions"] if r["type"] == "IP_ADDRESS" and r["action"] == "REDACT"]


def _python_ips(regions: list) -> list:
    return [r for r in regions if r.data_type == "IP_ADDRESS" and r.action == "REDACT"]


@pytest.fixture(scope="module")
def native(tmp_path_factory: pytest.TempPathFactory) -> dict[str, dict]:
    tmp = tmp_path_factory.mktemp("ip_context")
    specs: dict[str, str] = {}
    for name, lines, _ in SCENES:
        tsv = tmp / f"{name}.tsv"
        _make_tok_tsv(tsv, lines)
        specs[f"{name}_off"] = f"tok@{ALL_LAYERS}\t{tsv}"
        specs[f"{name}_on"] = f"tok@{ALL_LAYERS | IP_LAYER}\t{tsv}"
    return _run_bench_batch(tmp, specs)


@pytest.fixture(scope="module")
def clf() -> GLiNERLayoutPIIClassifier:
    return GLiNERLayoutPIIClassifier(ROOT / "models", intra_op_threads=2)


@pytest.fixture(scope="module")
def python(clf: GLiNERLayoutPIIClassifier) -> dict[str, list]:
    out: dict[str, list] = {}
    for name, lines, _ in SCENES:
        out[f"{name}_off"] = clf.classify(_tokens(lines))
        out[f"{name}_on"] = clf.classify(_tokens(lines), enable_ip_address=True)
    return out


@pytest.mark.parametrize(
    "before",
    ["Version", "VERSION", "App-Version", "Firmware-Version", "Programmversion", "„Version“", "Version…",
     # Both engines fold the word in front of the quad.
     "Versión", "versiØn", "Vèrsion"],
)
def test_cue_word_in_front(before: str) -> None:
    assert ip_token_kind("2.3.4.5", "2.3.4.5", before) is None


@pytest.mark.parametrize(
    "token,kind",
    [
        ("Version@2.3.4.5", None),
        # A glued label is folded like the word in front of it.
        ("versiøn:2.3.4.5", None),
        # The name of a login is read in lower-case letters only, as the native engine reads it.
        ("versiøn@2.3.4.5", "IPv4"),
    ],
)
def test_cue_inside_the_token(token: str, kind: str | None) -> None:
    assert ip_token_kind(token, token) == kind


@pytest.mark.parametrize("before", ["", "v", "ver", "rev", "kernel", "Firmware", "release", "build", "of"])
def test_no_other_word_is_a_cue(before: str) -> None:
    assert ip_token_kind("203.0.113.9", "203.0.113.9", before) == "IPv4"


def test_quad_with_port_behind_cue_word() -> None:
    assert ip_token_kind("2.3.4.5:8443", "2.3.4.5:8443", "Version") == "IPv4"


@pytest.mark.parametrize("before", ["Version=", "App-Version=", "version="])
def test_separator_glued_to_cue_word(before: str) -> None:
    # The token cleaners trim ':' and '.', but leave '=' on the word in front.
    assert ip_token_kind("5.15.0.56", "5.15.0.56", before) is None


@pytest.mark.parametrize(
    "token,kind",
    [
        # A label glued in front of the literal is the word in front of it.
        ("Version:5.15.0.56", None),
        ("version=5.15.0.56", None),
        # A bracket around the version is punctuation.
        ("Version=[2.3.4.5]", None),
        ("Version=[2.3.4.5", None),
        ("App-Version=[5.15.0.56]", None),
        ("Version=[2.3.4.5]:80", "IPv4"),
        ("Host:198.51.100.7:443", "IPv4"),
        ("Host:2001:db8::1", "IPv6"),
        # An IPv6 literal that starts with letters is read as a whole first.
        ("dead:beef::1", "IPv6"),
        ("ab::1", "IPv6"),
        # One label in front: a single letter or a second label hides the literal.
        ("x:192.0.2.5", None),
        ("ab:cd:192.0.2.5", None),
        # A digit belongs to a label of the IP layer; two ASCII letters still name it.
        ("srv01:192.0.2.5", "IPv4"),
        ("srv01:192.0.2.5:443", "IPv4"),
        ("IPv6:2001:db8::1", "IPv6"),
        ("v4:192.0.2.5", None),
        ("2026:192.0.2.5", None),
        # A character outside ASCII belongs to the label; only ASCII letters are counted.
        ("Größe:198.51.100.7:443", "IPv4"),
        ("Gerät=[2001:db8::1]:443", "IPv6"),
        ("Ö:192.0.2.5", None),
    ],
)
def test_label_glued_in_front(token: str, kind: str | None) -> None:
    assert ip_token_kind(token, token) == kind


@pytest.mark.parametrize("name,lines,is_address", SCENES, ids=SCENE_IDS)
def test_python_scene(python: dict, name: str, lines: list, is_address: bool) -> None:
    assert bool(_python_ips(python[f"{name}_on"])) is is_address, _python_ips(python[f"{name}_on"])
    assert not _python_ips(python[f"{name}_off"]), (name, python[f"{name}_off"])


@pytest.mark.parametrize("name,lines,is_address", SCENES, ids=SCENE_IDS)
def test_native_scene_matches_python(native: dict, python: dict, name: str, lines: list, is_address: bool) -> None:
    assert bool(_native_ips(native[f"{name}_on"])) is is_address, native[f"{name}_on"]["regions"]
    assert not _native_ips(native[f"{name}_off"]), (name, native[f"{name}_off"]["regions"])
    assert bool(_native_ips(native[f"{name}_on"])) is bool(_python_ips(python[f"{name}_on"])), name
