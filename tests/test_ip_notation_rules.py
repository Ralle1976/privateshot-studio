"""Token rules of the Python twin of the IP recogniser, for an address the way tools print it.

The rules behind the scenes of test_ip_notations.py, token by token, for
src/pipeline/ip_literals.py alone, so they need no bench_eval.exe. The rules of the native engine
are pinned by the self-test of src/native/ip_detect.cpp (PrivateShot.exe --self-test), and both
engines are compared on every scene in test_ip_notations.py. The native engine is stricter by
policy: it leaves version-shaped quads and loopback addresses out, which the Python twin reports
as addresses.

All literals are RFC 5737 documentation addresses (192.0.2.0/24, 198.51.100.0/24, 203.0.113.0/24)
or RFC 3849 documentation prefixes, so the repository stays free of private network addresses.
"""

from __future__ import annotations

import pytest

from src.pipeline.ip_literals import ip_token_kind


@pytest.mark.parametrize(
    "token,kind",
    [
        ("192.0.2.5/admin", "IPv4"),
        ("192.0.2.5:8080/x", "IPv4"),
        ("//192.0.2.5/admin", "IPv4"),
        ("192.0.2.5/", "IPv4"),
        ("2001:db8::1/admin", "IPv6"),
        ("192.0.2.0/24", "IPv4"),
        ("Host=192.0.2.5/admin", "IPv4"),
        ("Host:192.0.2.5/admin", "IPv4"),
        # A remark in brackets printed without a space ends the address, as ipconfig prints it.
        ("192.0.2.5(Preferred)", "IPv4"),
        ("192.0.2.5(Preferred", "IPv4"),
        ("2001:db8::1(Preferred)", "IPv6"),
        ("Host:192.0.2.5(Preferred)", "IPv4"),
        # The version word still wins; Python has no rule for version-shaped quads, the native
        # engine leaves "1.2.3.4(x64)" alone.
        ("5.15.0.56(x64)", "IPv4"),
        # The native token cleaner cuts the opening bracket; the Python one keeps the word whole.
        ("[2001:db8::1]:443/x", "IPv6"),
        # Python has no rule for version-shaped quads; the native engine leaves this one alone.
        ("1.2.3.4/5", "IPv4"),
        # A URL is judged by its host only, and a path in front of the address names no host.
        ("https://server/192.0.2.5", None),
        ("https://server/2.3.4.5/x", None),
        ("server/192.0.2.5", None),
        ("lib/192.0.2.5/admin", None),
    ],
)
def test_path_behind_host(token: str, kind: str | None) -> None:
    assert ip_token_kind(token, token) == kind


def test_bracketed_endpoint_from_raw_text() -> None:
    # The token cleaner leaves the closing bracket in the middle of the word.
    assert ip_token_kind("2001:db8::1]:443/x", "[2001:db8::1]:443/x") == "IPv6"


@pytest.mark.parametrize("token", ["„192.0.2.5“", "•192.0.2.5", "192.0.2.5…", "192.0.2.5*", "#192.0.2.5"])
def test_marks_around_the_literal(token: str) -> None:
    # The native token cleaner trims these marks from the word; clean_word() keeps them.
    assert ip_token_kind(token, token) == "IPv4"


@pytest.mark.parametrize(
    "token,kind",
    [
        # A probe of the Windows text recognition read "e", "ø" and "Ø" (Consolas), "@" (Cascadia
        # Mono) and "o" and "O" (Courier New, Segoe UI, Calibri) in place of a zero. Inside the
        # digit groups of the literal each counts as a zero; in a hextet all but "e" are.
        ("192.Ø.2.5", "IPv4"),
        ("192.ø.2.1", "IPv4"),
        ("192.e.2.5", "IPv4"),
        ("192.O.2.5", "IPv4"),
        ("2@3.@.113.5", "IPv4"),
        ("198.51.1@@.7:443", "IPv4"),
        ("198.51.1@@.7:@@", None),
        ("192.e.2.5:8@443", None),
        ("2@@1:db8::1", "IPv6"),
        # The last group of an IPv6 literal is read the same way, with or without a zone id.
        ("2001:db8::ø", "IPv6"),
        ("2001:db8::O%eth0", "IPv6"),
        ("[2@@1:db8::@]:443", "IPv6"),
        ("[2001:db8::e]:443", "IPv6"),
        # The sign counts inside the digit groups only: a leading zero stays invalid, and inside a
        # word it makes the word no label of the IP layer.
        ("O2.11.3.4", None),
        ("H@st:198.51.100.7:443", None),
        # An unreadable glyph is not a digit: nothing checks a digit put in its place.
        ("192.\ufffd.2.5", None),
    ],
)
def test_zero_read_as_another_sign(token: str, kind: str | None) -> None:
    assert ip_token_kind(token, token) == kind


@pytest.mark.parametrize("before", ["Version", "App-Version", "version="])
def test_version_word_before_a_path(before: str) -> None:
    assert ip_token_kind("5.15.0.56/x64", "5.15.0.56/x64", before) is None


@pytest.mark.parametrize(
    "token,kind",
    [
        ("user@192.0.2.5", "IPv4"),
        ("user@2001:db8::1", "IPv6"),
        ("user@[2001:db8::1]", "IPv6"),
        ("user@[2001:db8::1]:22", "IPv6"),
        ("user@192.0.2.5:22", "IPv4"),
        # The path of an scp command and the prompt of a shell follow the host after a colon, also
        # behind the closing bracket of an IPv6 literal.
        ("root@203.0.113.5:/etc/config", "IPv4"),
        ("user@192.0.2.5:~$", "IPv4"),
        ("user@192.0.2.5:", "IPv4"),
        ("user@[2001:db8::1]:~", "IPv6"),
        ("user@[2001:db8::1]:~/src", "IPv6"),
        ("Host:admin@198.51.100.7", "IPv4"),
        # The '@' separates the login from the host, and every '@' of the word except one at its
        # start is tried in turn: the text recognition reads a zero as '@' in Cascadia Mono, and
        # the name of the login is not read.
        ("user.name+tag@192.0.2.5", "IPv4"),
        ("user@2@3.@.113.5", "IPv4"),
        ("root@2@3.@.113.5:/etc/config", "IPv4"),
        ("versi@n@2.3.4.5", "IPv4"),
        ("version@5.15.0.56", None),
        ("@user@192.0.2.5", "IPv4"),
        ("admin@@203.0.113.5", "IPv4"),
        # A login needs a name. Python has no rule for version-shaped quads; the native engine
        # leaves this one alone.
        ("@192.0.2.5", None),
        ("pkg@1.2.3.4", "IPv4"),
        # A pure number behind the colon is a port and must be valid, read with the lookalikes.
        ("user@192.0.2.5:0", None),
        ("user@192.0.2.5:99999", None),
        ("user@192.0.2.5:8@443", None),
        ("user@192.e.2.5:8@443", None),
        # Anything else behind the colon is a path, a prompt or reading noise inside the port:
        # the host stays an address.
        ("user@192.0.2.5:22a", "IPv4"),
        ("user@192.0.2.5:²", "IPv4"),
        # A named host is no address, and a URL is judged by its host alone.
        ("user@server", None),
        ("user@server:/etc/config", None),
        ("name@192.0.2.5.example", None),
        ("https://user@192.0.2.5:0/", None),
        # Windows prints a share as a network path.
        ("\\\\192.0.2.5\\share", "IPv4"),
        ("\\\\192.0.2.5", "IPv4"),
        ("\\\\server\\share", None),
        # Behind the closing bracket only a colon may follow, and an unclosed bracket is no host.
        # Not read either: the English possessive of ssh.
        ("user@[2001:db8::1]x", None),
        ("user@[192.0.2.5:abc", None),
        ("root@203.0.113.5's", None),
    ],
)
def test_login_and_network_path(token: str, kind: str | None) -> None:
    assert ip_token_kind(token, token) == kind
