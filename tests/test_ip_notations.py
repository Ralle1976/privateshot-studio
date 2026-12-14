"""An address the way tools print it: with a path, behind a login, as a network path.

A browser's address line drops the scheme ("192.0.2.5/admin"), a router prints a network
("192.0.2.0/24"), ipconfig prints the address it works with and its remark without a space in
between ("192.0.2.5(Preferred)"), ssh and scp name the host behind the login ("user@192.0.2.5",
"root@203.0.113.5:/etc/config"), and Windows prints a share as a network path
("\\\\192.0.2.5\\share"). Switched on, the opt-in IP layer reads the host out of each of them - in
the native engine and in the Python pipeline alike. The rules stay strict where the word is no
address: a URL is judged by its host only, a named host is no address, and the version word still
wins in front of a bare quad. Both engines read the same token boxes here and must agree on every
scene. The Python half is pinned on its own as well, because the native half needs bench_eval.exe;
the token rules of the Python twin on their own are in test_ip_notation_rules.py.

All literals are RFC 5737 documentation addresses (192.0.2.0/24, 198.51.100.0/24, 203.0.113.0/24)
or RFC 3849 documentation prefixes, so the repository stays free of private network addresses.
"""

from __future__ import annotations

from pathlib import Path

import pytest

from src.pipeline.pii_classifier import GLiNERLayoutPIIClassifier
from tests.test_ip_version_context import _native_ips, _python_ips, _tokens
from tests.test_native_ip_address import ALL_LAYERS, IP_LAYER, _make_tok_tsv, _run_bench_batch

ROOT = Path(__file__).resolve().parents[1]

# (name, words per line, does the IP layer redact an address when switched on?)
SCENES = [
    # A browser's address line drops the scheme: the path follows the host directly.
    ("path_behind_quad", [["192.0.2.5/admin"]], True),
    ("port_and_path", [["192.0.2.5:8080/x"]], True),
    ("scheme_less_host", [["//192.0.2.5/admin"]], True),
    ("trailing_slash", [["192.0.2.5/"]], True),
    ("ipv6_with_path", [["2001:db8::1/admin"]], True),
    # A router prints a network in CIDR notation: the address comes first.
    ("network_in_cidr", [["192.0.2.0/24"]], True),
    # The bracketed endpoint keeps its brackets when a path follows the port.
    ("bracketed_endpoint_with_path", [["[2001:db8::1]:443/x"]], True),
    # Behind a glued label the host in front of the path counts as well.
    ("label_with_path", [["Host=192.0.2.5/admin"]], True),
    # The version word still wins in front of a bare quad, path or not.
    ("version_word_with_path", [["Version", "5.15.0.56/x64"]], False),
    ("glued_version_with_path", [["Version=5.15.0.56/x64"]], False),
    # ipconfig prints a remark in brackets right behind the address, without a space.
    ("remark_in_brackets", [["192.0.2.5(Preferred)"]], True),
    ("ipv6_remark_in_brackets", [["2001:db8::1(Preferred)"]], True),
    ("label_and_remark_in_brackets", [["Host:192.0.2.5(Preferred)"]], True),
    # A probe of the Windows text recognition (14 December 2026, 12 to 32 px, light and dark sheets)
    # read "e", "ø" and "Ø" in Consolas, "@" in Cascadia Mono, and "o" and "O" in Courier New, Segoe
    # UI and Calibri, in place of a zero. Inside the digit groups of the literal each counts as a
    # zero, in a port and behind a login as well; in a hextet all but "e" are. The "@" between a
    # login and its host stays the separator, whichever "@" of the word it is.
    ("zero_read_as_stroked_o", [["192.Ø.2.5(Preferred)"]], True),
    ("zero_read_as_stroked_o_login", [["user@192.ø.2.5"]], True),
    ("zero_read_as_e", [["192.e.2.5(Preferred)"]], True),
    ("zero_read_as_o", [["192.O.2.5"]], True),
    ("zero_read_as_at", [["2@3.@.113.5"]], True),
    ("zero_read_as_at_login", [["user@2@3.@.113.5"]], True),
    ("zero_read_as_at_login_path", [["root@2@3.@.113.5:/etc/config"]], True),
    ("zero_read_as_at_port", [["198.51.1@@.7:443"]], True),
    ("zero_read_as_at_ipv6", [["2@@1:db8::1"]], True),
    # The last group of an IPv6 literal is read the same way. In a hextet "e" is the hex digit it
    # always was.
    ("zero_read_as_stroked_o_last_group", [["2001:db8::ø"]], True),
    ("zero_read_as_at_last_group", [["[2@@1:db8::@]:443"]], True),
    ("e_in_a_hextet", [["[2001:db8::e]:443"]], True),
    # The name of a login is not read: with the sign inside it, it is still no version word.
    ("zero_sign_inside_login", [["versi@n@2.3.4.5"]], True),
    # The sign counts inside the digit groups only: inside a word it makes the word no label of the
    # IP layer, and the literal behind the word is not read. An unreadable glyph is not a digit.
    ("letter_before_at_sign", [["H@st:198.51.100.7:443"]], False),
    ("unreadable_glyph", [["192.\ufffd.2.5"]], False),
    # The version word still wins in front of a bare quad, bracketed remark or not.
    ("version_word_and_remark_in_brackets", [["Version", "5.15.0.56(x64)"]], False),
    # Marks around the literal: the native token cleaner trims them, clean_word() keeps them.
    ("quotes_around_literal", [["„192.0.2.5“"]], True),
    # A URL is judged by its host only: an address in its path names no host.
    ("address_in_url_path", [["https://server/192.0.2.5"]], False),
    # A login names its host behind the '@': the target of ssh and scp, with a port, with the path
    # of a copied file and behind a shell prompt.
    ("login_host", [["user@192.0.2.5"]], True),
    ("login_bracketed_ipv6", [["user@[2001:db8::1]"]], True),
    ("login_ipv6_with_port", [["user@[2001:db8::1]:22"]], True),
    ("login_quad_with_port", [["user@192.0.2.5:22"]], True),
    ("scp_target", [["scp", "datei.txt", "root@203.0.113.5:/etc/config"]], True),
    ("shell_prompt", [["user@192.0.2.5:~$"]], True),
    ("prompt_in_brackets", [["[user@203.0.113.5", "~]$"]], True),
    ("login_behind_label", [["Host:admin@198.51.100.7"]], True),
    # The prompt of a shell follows a bracketed IPv6 host as well.
    ("prompt_behind_bracketed_ipv6", [["user@[2001:db8::1]:~"]], True),
    # Windows prints a share as a network path: the host follows the two backslashes.
    ("network_path", [["\\\\192.0.2.5\\share"]], True),
    ("network_path_host_only", [["\\\\192.0.2.5"]], True),
    # A named host is no address, in a login as in a network path; an e-mail address with a named
    # domain keeps its own layer.
    ("login_named_host", [["user@server"]], False),
    ("network_path_named_host", [["\\\\server\\share"]], False),
    ("mail_with_named_domain", [["name@192.0.2.5.example"]], False),
    # A number behind the colon is a port and must be valid.
    ("login_with_port_zero", [["user@192.0.2.5:0"]], False),
    ("login_with_port_out_of_range", [["user@192.0.2.5:99999"]], False),
    # Anything else behind the colon is a path, a prompt or reading noise inside the port: the
    # host stays an address.
    ("login_with_noise_in_port", [["user@192.0.2.5:22a"]], True),
    # A port read with the lookalikes that turns out invalid hides the address as well. A sign that
    # is no digit at all behind the colon is reading noise inside the port.
    ("login_with_lookalike_port_out_of_range", [["user@192.e.2.5:8@443"]], False),
    ("lookalike_port_out_of_range", [["192.e.2.5:8@443"]], False),
    ("lookalike_port_zero", [["198.51.1@@.7:@@"]], False),
    ("login_with_sign_behind_colon", [["user@192.0.2.5:²"]], True),
    # A word that starts with "@" still names its host behind a later one, as does a doubled separator.
    ("word_starting_with_at", [["@user@192.0.2.5"]], True),
    ("word_starting_with_at_lookalike", [["@2@3.@.113.5"]], True),
    ("doubled_at", [["admin@@203.0.113.5"]], True),
    # Not read: the English possessive of ssh.
    ("possessive_after_login", [["root@203.0.113.5's"]], False),
]
SCENE_IDS = [scene[0] for scene in SCENES]


@pytest.fixture(scope="module")
def native(tmp_path_factory: pytest.TempPathFactory) -> dict[str, dict]:
    tmp = tmp_path_factory.mktemp("ip_notations")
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


@pytest.mark.parametrize("name,lines,is_address", SCENES, ids=SCENE_IDS)
def test_python_scene(python: dict, name: str, lines: list, is_address: bool) -> None:
    assert bool(_python_ips(python[f"{name}_on"])) is is_address, _python_ips(python[f"{name}_on"])
    assert not _python_ips(python[f"{name}_off"]), (name, python[f"{name}_off"])


@pytest.mark.parametrize("name,lines,is_address", SCENES, ids=SCENE_IDS)
def test_native_scene_matches_python(native: dict, python: dict, name: str, lines: list, is_address: bool) -> None:
    assert bool(_native_ips(native[f"{name}_on"])) is is_address, native[f"{name}_on"]["regions"]
    assert not _native_ips(native[f"{name}_off"]), (name, native[f"{name}_off"]["regions"])
    assert bool(_native_ips(native[f"{name}_on"])) is bool(_python_ips(python[f"{name}_on"])), name
