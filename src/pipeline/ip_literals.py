"""IP literals for the opt-in IP protection layer: the Python twin of src/native/ip_detect.cpp.

The layer is off by default; `ip_token_kind` is called only while it is on (span_rules.py), so a
plain scan never invents an online identifier out of a version number. Both engines follow the
same syntax rules for the same literals: a port, the bracketed form, a URL, a path behind the
host, a login, the network path, and pieces of one literal that the text recognition printed
apart (ip_pieces_kind, ip_joined_runs). The native engine is stricter by policy (IpDetectPolicy):
it leaves version-shaped quads and loopback addresses out, which this twin reports as addresses.
The Python pipeline calls the piece rules nowhere yet; tests compare them with the engine.
"""

from __future__ import annotations

import ipaddress
import re
import string
from typing import Optional

from src.pipeline.pii_patterns import CLEAN_STRIP_CHARS, clean_word, fold_german

# Signs the text recognition read for a zero inside a digit group of a literal; the set comes from
# the probe described in src/native/ip_detect.cpp (ZeroLookalikeLength). Each counts as a zero
# inside an octet, a port and the dotted tail of an IPv6 literal, and nowhere else: in a hextet
# "e" is the hex digit it always was, and the "@" of a login stays a separator.
# U+FFFD is not among them: without a checksum, a digit put in its place would guess an address.
ZERO_LOOKALIKES = "eoO@øØ"
# str.translate looks its table up by code point.
_HEX_SIGNS_TO_ZERO = dict.fromkeys(map(ord, "oO@øØ"), "0")  # "e" is a hex digit in a hextet
_QUAD_TO_ZERO = dict.fromkeys(map(ord, ZERO_LOOKALIKES), "0")


def _read_digits(text: str) -> Optional[int]:
    """A digit group of a literal - an octet or a port - with a zero in place of each lookalike the
    text recognition read. None on any other sign and on nothing."""
    value = 0
    for ch in text:
        if ch in string.digits:
            value = value * 10 + int(ch)
        elif ch in ZERO_LOOKALIKES:
            value *= 10
        else:
            return None
    return value if text else None


def _is_octet(text: str) -> bool:
    """1-3 signs, no leading zero, value <= 255. "0" is valid, "00" and "010" are not."""
    value = _read_digits(text)
    return (
        value is not None
        and len(text) <= 3
        and value <= 255
        and not (len(text) > 1 and text[0] in "0" + ZERO_LOOKALIKES)
    )


def _is_quad(text: str) -> bool:
    groups = text.split(".")
    return len(groups) == 4 and all(_is_octet(group) for group in groups)


def _is_port(text: str) -> bool:
    value = _read_digits(text)
    return value is not None and len(text) <= 5 and 0 < value <= 65535


def _is_ipv6(text: str) -> bool:
    """An IPv6 literal as the ipaddress module reads it, with a zero in place of each lookalike
    inside its digit groups. The zone id behind "%" is not part of the address and is not read."""
    address, percent, zone = text.partition("%")
    head, colon, tail = address.rpartition(":")
    # The last group is a hextet, or the dotted quad at the end of "::ffff:203.0.113.9".
    tail = tail.translate(_QUAD_TO_ZERO if "." in tail else _HEX_SIGNS_TO_ZERO)
    try:
        ipaddress.ip_address(head.translate(_HEX_SIGNS_TO_ZERO) + colon + tail + percent + zone)
    except ValueError:
        return False
    return True


def ip_candidate(text: str) -> str:
    """Trim OCR punctuation from a raw token, but keep a leading '::' and a leading '['.

    `clean_word` strips ':' from both ends, which would destroy the IPv6 gap marker
    ("::ffff:203.0.113.9" -> "ffff:203.0.113.9"), and '[' from the front, which leaves the
    closing bracket in the middle of "[2001:db8::1]:443".
    """
    strip = CLEAN_STRIP_CHARS.replace(":", "")
    candidate = text.strip().lstrip(strip.replace("[", "")).rstrip(strip).rstrip(":")
    if candidate.startswith("::"):
        return candidate
    return candidate.lstrip(":")


def ip_address_kind(text: str) -> Optional[str]:
    """Return "IPv4"/"IPv6" if `text` is exactly an IP literal (port allowed for IPv4).

    A bracketed literal ("[2001:db8::1]:443") may carry a port for either family: brackets are
    the usual way to print an IPv6 endpoint, because the colon would otherwise read as part of
    the address. A URL ("https://192.0.2.5/admin") is judged by its host alone.
    """
    candidate = text.strip()
    if not candidate:
        return None
    if candidate.startswith("["):
        host, closed, tail = candidate[1:].partition("]")
        # Without a closing bracket the brackets in front are punctuation around the literal ("[::1").
        if not closed:
            return ip_address_kind(host.lstrip("[ \t\r\n"))
        port = tail[1:]
        if tail and not (tail.startswith(":") and _is_port(port)):
            return None
        return ip_address_kind(host)
    scheme = candidate.find("://")
    if scheme != -1:
        # The host stands right behind the scheme, without the userinfo ("user:pw@") and without
        # everything from the first slash, "?" or "#" on.
        authority = re.split(r"[/#?]", candidate[scheme + 3 :], maxsplit=1)[0]
        # What stands behind the last '@' is the host only when it is a literal: a zero the text
        # recognition read as '@' is no login ("https://192.@.2.5/admin"), and then the whole
        # authority stays the host.
        _login, at, host = authority.rpartition("@")
        if not at or ip_address_kind(host.strip()) is None:
            host = authority
        return ip_address_kind(host)
    host, colon, port = candidate.partition(":")
    if _is_quad(host):
        if colon and not _is_port(port):
            return None
        return "IPv4"
    if candidate.count(":") < 2:
        return None
    return "IPv6" if _is_ipv6(candidate) else None


# Marks the native token cleaner (CleanWord in privateshot_inference.cpp) trims from every word
# while clean_word() keeps them: around the literal ("„192.0.2.5“") and on the word in front of a
# quad, which ends in "version" without them.
NATIVE_EDGE_MARKS = "/+*#~" + "…„“”‘’‚«»▸▾►▼•·├└─│–—"

# "Host:192.0.2.5:443", "Version=2.3.4.5": a label printed without a space in front of a literal.
# It is read the way the engine's label rule reads it (label_glue.py): '-', '_' and '.' belong to
# it, a character outside ASCII counts as a letter, and two ASCII letters name the label. A digit
# belongs to the label here as well ("srv01:192.0.2.5"), unlike in the engine's rule: there the
# value behind a label need not be a literal, here it must be an address.
RE_GLUED_LABEL = re.compile(r"[A-Za-z0-9._\-\x80-\U0010ffff]*[:=]")
RE_TWO_LETTERS = re.compile(r"[A-Za-z].*[A-Za-z]")


def _behind_version_word(candidate: str, cue: str) -> bool:
    """A bare quad behind a word that ends in "version" is a software version.

    The cue is the word printed in front of the quad or the label glued to it, lower-cased by
    ip_token_kind(): the token in front and a glued label folded, the way the native engine hands
    them to its recognizer, the name of a login in lower-case letters only, the way that engine
    reads it from the token. Neither token cleaner trims '=', so the separator glued to the cue
    word is not part of it.
    """
    return ":" not in candidate and cue.strip(NATIVE_EDGE_MARKS + "=").endswith("version")


def _host_kind(text: str, cue: str) -> Optional[str]:
    """The verdict for a text that names a host at its start: the literal alone; the literal with
    a path behind it ("192.0.2.5/admin", "192.0.2.0/24"), as a browser's address line and a
    router's table print an address without its scheme; or the literal with a remark in brackets
    printed without a space behind it ("192.0.2.5(Preferred)"), the way ipconfig prints the
    address it works with. `cue` is the word printed in front of it.
    """
    kind = ip_address_kind(text)
    host = text
    if kind is None:
        cut = re.search(r"[/(]", text)
        if cut is None:
            return None
        host = text[: cut.start()]
        kind = ip_address_kind(host)
    return None if kind is not None and _behind_version_word(host, cue) else kind


def _login_kind(rest: str, user: str) -> Optional[str]:
    """The host of a login, the text behind an '@' with the login in front of it as the cue word
    of a bare quad."""
    kind = _host_kind(rest, user)
    if kind is not None:
        return kind
    # The host ends at its first colon or behind a closing bracket. What follows is a port
    # only when it is a number, read with the lookalikes like any digit group, and that number
    # was just found invalid ("0", "99999", "8@443"); anything else behind the colon is the
    # path of an scp command, the prompt of a shell or reading noise inside a port ("22a"),
    # and the host stays an address.
    end = rest.find("]") + 1 if rest.startswith("[") else rest.find(":")
    host, tail = (rest[:end], rest[end:]) if end > 0 else (rest, "")
    if tail and (tail[0] != ":" or (len(tail) > 1 and _read_digits(tail[1:]) is not None)):
        return None
    return _host_kind(host, user)


def ip_token_kind(clean: str, raw_text: str, before: str = "") -> Optional[str]:
    """The IP layer's verdict for one OCR token: "IPv4"/"IPv6", or None when it is no address.

    `clean` is what `clean_word()` left of the token, `raw_text` its printed text and `before`
    the word printed right in front of it on its line. A bare dotted quad behind a word that
    ends in "version" is a software version; one with a port is a service address. Nothing else
    is a cue: abbreviations, product words and the word behind the quad can all name a host.
    A label printed without a space in front of the literal counts as the word in front of it,
    and a literal with a path or a bracketed remark behind it is judged by the host. A login
    names its host behind the '@' ("user@192.0.2.5", "root@203.0.113.5:/etc/config") and a
    Windows share behind two backslashes ("\\\\192.0.2.5\\share"). A zero that the text
    recognition read as another sign counts as a zero inside the digit groups of the literal
    (ZERO_LOOKALIKES), not in the text around it.
    """
    # The native engine folds a word in front of the literal (NormalizeUtf8German) before its
    # recognizer compares it with "version": the token in front of it, and a label printed without
    # a space once the engine has split it off. So 'Versión 2.3.4.5' and 'versiøn:2.3.4.5'
    # are versions in both engines. A login is not split - the '@' is no label separator - and its
    # name is read from the token itself in lower-case letters only: a letter the text recognition
    # misread stays misread ('versiøn@2.3.4.5' is an address in both engines).
    before = fold_german(before)
    # The native token cleaner trims a leading slash and the marks of NATIVE_EDGE_MARKS;
    # clean_word() keeps both ("//192.0.2.5/admin", "„192.0.2.5“").
    text = clean.lstrip("/")
    for candidate in (text, text.strip(NATIVE_EDGE_MARKS), ip_candidate(raw_text)):
        kind = _host_kind(candidate, before)
        if kind is not None:
            return kind
    # Not a literal as a whole: read the literal behind a glued label. The whole word comes
    # first, so that an IPv6 literal starting with letters is not cut ("dead:beef::1").
    glued = RE_GLUED_LABEL.match(text)
    if glued is not None:
        label = text[: glued.end() - 1]
        if RE_TWO_LETTERS.search(label):
            kind = _host_kind(text[glued.end():], fold_german(label))
            if kind is not None:
                return kind
    # "user@192.0.2.5", "root@203.0.113.5:/etc/config", "user@192.0.2.5:~$": ssh and scp name
    # their host behind the login, and a shell prompt prints it the same way. The '@' separates
    # the two, and the login is the cue word of a bare quad ("version@2.3.4.5"). Every '@' of the
    # word except one at its start is tried in turn: in Cascadia Mono the text recognition reads
    # a zero as '@' ("user@2@3.@.113.5"), so the separator can be the first of several. A URL
    # stays with the rule above, which reads its host without the userinfo.
    if "://" not in text:
        for at, sign in enumerate(text):
            if sign == "@" and at > 0:
                kind = _login_kind(text[at + 1 :], text[:at].lower())
                if kind is not None:
                    return kind
    # Windows prints a share as a network path: the host follows the two backslashes up to the
    # next one, and no word is printed in front of it.
    if text.startswith("\\\\"):
        host, _sep, _tail = text[2:].partition("\\")
        return _host_kind(host, "")
    return None


def _login_tail_kind(text: str) -> Optional[str]:
    """The rest of the verdict over a word that names no host at its start: the host of a login and
    of a Windows network path, read as ip_token_kind() reads them (TailKind in ip_detect.cpp)."""
    if "://" not in text:
        for at, sign in enumerate(text):
            if sign == "@" and at > 0:
                kind = _login_kind(text[at + 1 :], text[:at].lower())
                if kind is not None:
                    return kind
    if text.startswith("\\\\"):
        host, _sep, _tail = text[2:].partition("\\")
        return _host_kind(host, "")
    return None


# What a line prints around a piece of a literal. The dot, the colon, the brackets and the slashes
# stay: they are part of the literal, and the token cleaner would take the ones at its end away.
PIECE_AROUND = " \t\r\n,;!?(){}\"'<>|+*#~"


def ip_piece(raw: str) -> str:
    """One token as a piece of a literal: its printed text without the signs around it
    (' 2.5: ' -> '2.5:', '(192.' -> '192.')."""
    return raw.strip(PIECE_AROUND)


def ip_pieces_kind(pieces: list[str], before: str = "") -> Optional[str]:
    """The verdict over pieces of one literal that the text recognition printed apart
    ("192.", "@.", "2", ".5(Preferred)" -> "IPv4"): read as one word, by the host it names, by a
    login and by a network path. `before` is the word printed in front of the first piece. Where
    the recognition cut the gap marker of an IPv6 literal in two ("db8::" + ":1"), the colons that
    meet are one "::" - three colons in a row are in no literal."""
    text = ""
    for raw in pieces:
        piece = ip_piece(raw)
        colons = len(text) - len(text.rstrip(":")) + len(piece) - len(piece.lstrip(":"))
        if colons > 2:
            piece = piece[colons - 2 :]
        text += piece
    kind = _host_kind(text, fold_german(before))
    return kind if kind is not None else _login_tail_kind(text)


def ip_piece_starts_literal(piece: str) -> bool:
    """Where a piece starts a literal, as the engine reads it before it joins pieces over a space or
    the end of a line: a URL, a login ("admin@" has two letters in front of its "@", "1@" - read for
    "10." - has none), or a piece that ends in a dot or a colon behind two digit groups
    ("198.51.100.", "2001:db8:"). The item of a numbered list ("10.") starts none."""
    if "://" in piece:
        return True
    if piece.endswith("@"):
        return sum(ch in string.ascii_letters for ch in piece[:-1]) >= 2
    if not piece.endswith((".", ":")):
        return False
    return len(re.findall(r"(?<![0-9])[0-9]", piece)) >= 2


_CUT_BEFORE = ".:@[/\\"
_CUT_AFTER = ".:]/\\"


def ip_cut(before: str, after: str) -> bool:
    """Where the text recognition may have cut a literal: behind a dot, a colon, an "@", a bracket
    or a slash, or in front of a dot, a colon, a closing bracket or a slash."""
    return bool(before and before[-1] in _CUT_BEFORE) or bool(after and after[0] in _CUT_AFTER)


# What lies between two pieces of a line: nothing wider than a sign's breadth (pieces of one
# word), a space, or more than a space reaches.
IP_TOUCH, IP_SPACE, IP_FAR = 0, 1, 2
IP_MAX_RUN = 9   # pieces one run counts at most


def ip_joined_runs(pieces: list[str], gaps: list[int], before: str = "") -> list[tuple[int, int, str]]:
    """The literals the engine joins over the pieces of one line, from left to right: (first, last,
    kind) of the pieces of each. `pieces` are the tokens of the line as ip_piece() leaves them,
    `gaps[i]` what lies between piece i - 1 and piece i (IP_TOUCH, IP_SPACE, IP_FAR) and `before`
    the word printed in front of the first piece; a run that starts later takes the piece in front
    of it as the word in front. A run continues where a literal can be cut (ip_cut()) without a
    space in between; over a space only behind a piece that starts a literal
    (ip_piece_starts_literal()), so the items of a numbered list are not read as one number. The
    longest run that is a literal wins, and the pieces of a run found are not read a second time.

    This is the pass over what the first recognition printed. Reading a stretch again that stayed
    unreadable needs the text recognition itself and stays with the engine (segment_reread.cpp).
    """
    found: list[tuple[int, int, str]] = []
    p = 0
    while p < len(pieces):
        best = p
        kind: Optional[str] = None
        for q in range(p + 1, min(len(pieces), p + IP_MAX_RUN)):
            if not pieces[q] or gaps[q] == IP_FAR or not ip_cut(pieces[q - 1], pieces[q]):
                break
            if gaps[q] == IP_SPACE and not ip_piece_starts_literal(pieces[q - 1]):
                break
            cue = before if p == 0 else clean_word(pieces[p - 1])
            run_kind = ip_pieces_kind(pieces[p : q + 1], cue)
            if run_kind is not None:
                best, kind = q, run_kind
        if kind is None:
            p += 1
        else:
            found.append((p, best, kind))
            p = best + 1
    return found
