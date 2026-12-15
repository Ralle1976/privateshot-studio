"""IP literals for the opt-in IP protection layer: the Python twin of src/native/ip_detect.cpp.

The layer is off by default; `ip_token_kind` is called only while it is on (span_rules.py), so a
plain scan never invents an online identifier out of a version number. Both engines follow the
same syntax rules for the same literals: a port, the bracketed form, a URL, a path behind the
host, a login, the network path. The native engine is stricter by policy (IpDetectPolicy): it
leaves version-shaped quads and loopback addresses out, which this twin reports as addresses.
"""
from __future__ import annotations

import ipaddress
import re
import string
from typing import Optional

from src.pipeline.pii_patterns import CLEAN_STRIP_CHARS, fold_german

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
        return ip_address_kind(authority.rpartition("@")[2])
    host, colon, port = candidate.partition(":")
    if _is_quad(host):
        if colon and not _is_port(port):
            return None
        return "IPv4"
    if candidate.count(":") < 2:
        return None
    return "IPv6" if _is_ipv6(candidate) else None


def _looks_like_ip_fragment(text: str) -> bool:
    """Check if a token looks like an IP fragment (octets, hextets, dots, colons).

    This is used for joining adjacent tokens that form a complete IP address
    when combined (e.g., "192.0" + "2.5" -> "192.0.2.5").
    """
    if not text:
        return False
    # Allow digits, dots, colons, and zero lookalikes
    allowed = set(string.digits + ".:") | set(ZERO_LOOKALIKES)
    return all(ch in allowed for ch in text)


# Marks the native token cleaner (CleanWord in privateshot_inference.cpp) trims from every word
# while clean_word() keeps them: around the literal ("„192.0.2.5"") and on the word in front of a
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
    # clean_word() keeps both ("//192.0.2.5/admin", "„192.0.2.5"").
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


def ip_token_kind_with_reread(
    clean: str,
    raw_text: str,
    before: str,
    line_tokens: list[str],
    token_idx: int,
    reread_fn=None,
    bgra=None,
    img_w=0,
    img_h=0,
    token_x=0,
    token_y=0,
    token_w=0,
    token_h=0,
) -> Optional[str]:
    """Extended IP token kind that supports:

    1. Token joining: adjacent tokens across spaces/linebreaks that form a complete IP.
    2. Zweitlesung (isolated reread): when a token has unreadable characters (U+FFFD or
       zero-lookalikes in suspicious positions), attempt an isolated reread of the
       token's crop using segment_reread logic.

    Args:
        clean: clean_word() output for this token
        raw_text: printed text of this token
        before: word before this token on the same line
        line_tokens: all clean tokens on the same line
        token_idx: index of this token in line_tokens
        reread_fn: optional callback (crop_bgra, w, h) -> text for isolated reread
        bgra, img_w, img_h, token_x, token_y, token_w, token_h: image data for reread

    Returns:
        "IPv4"/"IPv6" if address detected, None otherwise.
    """
    # First try the standard single-token check
    kind = ip_token_kind(clean, raw_text, before)
    if kind is not None:
        return kind

    # Try joining with adjacent tokens on the same line
    # Look back up to 2 tokens and forward up to 2 tokens
    max_window = 3
    start = max(0, token_idx - max_window + 1)
    end = min(len(line_tokens), token_idx + max_window)
    window = line_tokens[start:end]

    # Find position of our token in the window
    rel_idx = token_idx - start

    # Try windows that include our token
    for ws in range(2, min(len(window), 5) + 1):
        for w_start in range(max(0, rel_idx - ws + 1), min(rel_idx + 1, len(window) - ws + 1)):
            w_end = w_start + ws
            candidate_tokens = window[w_start:w_end]
            # Check if all tokens in window look like IP fragments
            if not all(_looks_like_ip_fragment(t) for t in candidate_tokens):
                continue
            joined = "".join(candidate_tokens)
            kind = ip_address_kind(joined)
            if kind is not None:
                return kind

    # Try Zweitlesung (isolated reread) for tokens with unreadable chars
    if reread_fn is not None and bgra is not None:
        # Check if token has U+FFFD or suspicious zero-lookalikes
        has_unreadable = "\ufffd" in raw_text or any(
            ch in ZERO_LOOKALIKES for ch in raw_text
        )
        if has_unreadable:
            # Try isolated reread at 1x and 2x scale
            for scale in (1.0, 2.0):
                # Build a crop around the token (similar to segment_reread)
                # This is a simplified version - the full crop builder is in segment_reread
                x0 = max(0, token_x - 20)
                y0 = max(0, token_y - 2)
                x1 = min(img_w, token_x + token_w + 20)
                y1 = min(img_h, token_y + token_h + 2)
                if x1 > x0 and y1 > y0:
                    crop_w = x1 - x0
                    crop_h = y1 - y0
                    # Extract crop
                    crop = bgra[y0:y1, x0:x1].copy()
                    if scale != 1.0:
                        import cv2
                        crop = cv2.resize(crop, (int(crop_w * scale), int(crop_h * scale)),
                                         interpolation=cv2.INTER_LINEAR)
                    reread_text = reread_fn(crop, crop.shape[1], crop.shape[0])
                    if reread_text:
                        kind = ip_token_kind(reread_text, reread_text, before)
                        if kind is not None:
                            return kind
    return None
