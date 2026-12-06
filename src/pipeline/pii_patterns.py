"""PII pattern catalogue: anchored regexes plus structural validators.

Every regex here is applied to a single cleaned token (`^...$`), never to a whole
document, so matching stays linear and cannot backtrack catastrophically. Multi-token
joins (spaced IBAN, split phone numbers, street + house number) are handled by
`src/pipeline/span_rules.py` and validated structurally afterwards.
"""

from __future__ import annotations

import ipaddress
import re
from typing import List, Optional, Sequence, Tuple

# Words still seen after `_clean_word` must match one of these shapes.
RE_NAME_WORD = re.compile(r"^[^\W\d_](?:[^\W\d_]|['’\-]){1,28}$", re.UNICODE)
RE_INITIAL = re.compile(r"^[^\W\d_]\.?$", re.UNICODE)

RE_EMAIL = re.compile(
    r"^[\w.!#$%&'’*+/=?^`{|}~\-]{1,64}@(?:[\w](?:[\w\-]{0,61}[\w])?\.)+[^\W\d_]{2,24}$",
    re.UNICODE,
)
# German + international numbers: country code, optional "(0)", parenthesized
# area codes, slash/space/dash groups and multi-group tails.
RE_PHONE = re.compile(
    r"^(?:\+|00)?\d{0,3}[\s\-./]?(?:\(0\)[\s\-./]?)?"
    r"(?:\(?\d{2,5}\)?[\s\-./]?)?(?:\d{2,4}[\s\-./]?){1,4}$"
)
# Dates must never be swallowed by the (deliberately broad) phone grammar.
RE_DATE_LIKE = re.compile(
    r"^(?:\d{1,2}[./\-]\d{1,2}[./\-](?:\d{2}|\d{4})|\d{4}[./\-]\d{1,2}[./\-]\d{1,2})$"
)
RE_SSN = re.compile(r"^(?:\d{3}-\d{2}-\d{4}|TIN-\d{6,9}|\d{2}-\d{7}|\d{2,3}/\d{3}/\d{4,5})$")
RE_CC_FULL = re.compile(r"^(?:\d{4}[\s\-]?){3}\d{3,4}$")
RE_IBAN = re.compile(r"^[A-Z]{2}\d{2}[A-Z0-9]{10,28}$")
RE_IBAN_HEAD = re.compile(r"^[A-Z]{2}\d{2}$")
RE_IBAN_BODY = re.compile(r"^[A-Z0-9]{1,43}$")
RE_DOB = re.compile(r"^(?:\d{2}[/\-.]\d{2}[/\-.]\d{4}|\d{4}[/\-.]\d{2}[/\-.]\d{2})$")
VAT_PREFIXES = (
    "AT", "BE", "BG", "CH", "CY", "CZ", "DE", "DK", "EE", "EL", "ES", "FI",
    "FR", "GB", "GR", "HR", "HU", "IE", "IS", "IT", "LI", "LT", "LU", "LV",
    "MT", "NL", "NO", "PL", "PT", "RO", "SE", "SI", "SK",
)
RE_VAT_ID = re.compile(r"^(?:" + "|".join(VAT_PREFIXES) + r")\d{8,12}$")

# Secret material: classic provider prefixes, modern long-lived tokens and PEM headers.
API_SECRET_PATTERNS: Tuple[str, ...] = (
    r"sk-[A-Za-z0-9_\-]{12,}",
    r"(?:sk|pk|rk)_(?:live|test)_[A-Za-z0-9_\-]{10,}",
    r"(?:ghp|gho|ghu|ghs|ghr)_[A-Za-z0-9]{12,}",
    r"github_pat_[A-Za-z0-9_]{20,}",
    r"glpat-[A-Za-z0-9_\-]{16,}",
    r"xox[bpas]-[A-Za-z0-9\-]{10,}",
    r"(?:AKIA|ASIA)[0-9A-Z]{12,}",
    r"AIza[0-9A-Za-z_\-]{30,}",
    r"ya29\.[0-9A-Za-z_\-]{20,}",
    r"hf_[A-Za-z0-9]{30,}",
    r"npm_[A-Za-z0-9]{30,}",
    r"SG\.[A-Za-z0-9_\-]{16,}\.[A-Za-z0-9_\-]{16,}",
    r"shpat_[0-9a-f]{32}",
    r"eyJ[A-Za-z0-9_\-]{12,}\.[A-Za-z0-9_\-]{8,}",
    r"-----BEGIN [A-Z ]*PRIVATE KEY-----",
)
RE_API_SECRET = re.compile(r"^(?:" + r"|".join(API_SECRET_PATTERNS) + r")")

RE_IPV4 = re.compile(
    r"^(?:(?:25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)\.){3}"
    r"(?:25[0-5]|2[0-4]\d|1\d\d|[1-9]?\d)(?::\d{1,5})?$"
)
RE_HOUSE_NUMBER = re.compile(r"^\d{1,4}[a-zA-Z]?(?:[-/]\d{1,3}[a-zA-Z]?)?$")

# Street types that may follow the house number in number-first layouts.
STREET_SUFFIXES = {
    "st", "st.", "street", "ave", "ave.", "avenue", "blvd", "blvd.", "boulevard",
    "rd", "rd.", "road", "dr", "dr.", "drive", "ln", "ln.", "lane", "way",
    "ct", "ct.", "court", "pl", "plaza", "terrace", "pkwy", "str", "str.",
    "strasse", "straße", "platz", "allee", "weg", "apt", "suite", "ste",
}
# Street types that never stand alone and therefore identify street-first layouts.
DE_STREET_SUFFIXES = (
    "straße", "strasse", "str.", "str", "weg", "allee", "platz", "gasse",
    "ring", "damm", "ufer", "steig", "pfad", "chaussee", "graben",
)

CLEAN_STRIP_CHARS = " \t\r\n\u00a0\u202f\u200b\ufeff.,:;!?()[]{}\"'<>|¦"

# Characters an OCR engine may emit instead of '0' inside a numeric identifier:
# ø/Ø (small-font zero) and U+FFFD (unreadable glyph, e.g. monospace slashed zero).
_OCR_ZERO_LOOKALIKES = ("\u00f8", "\u00d8", "\ufffd")


def clean_word(text: str) -> str:
    """Trim OCR punctuation/border artifacts and invisible space variants."""
    return text.strip(CLEAN_STRIP_CHARS)


def ip_candidate(text: str) -> str:
    """Trim OCR punctuation from a raw token, but keep a leading '::'.

    `clean_word` strips ':' from both ends, which would destroy the IPv6 gap marker
    ("::ffff:203.0.113.9" -> "ffff:203.0.113.9").
    """
    candidate = text.strip().strip(CLEAN_STRIP_CHARS.replace(":", "")).rstrip(":")
    if candidate.startswith("::"):
        return candidate
    return candidate.lstrip(":")


def ip_address_kind(text: str) -> Optional[str]:
    """Return "IPv4"/"IPv6" if `text` is exactly an IP literal (port allowed for IPv4)."""
    candidate = text.strip()
    if not candidate:
        return None
    if RE_IPV4.match(candidate):
        _host, _, port = candidate.partition(":")
        if port and not (0 < int(port) <= 65535):
            return None
        return "IPv4"
    if candidate.count(":") < 2:
        return None
    try:
        ipaddress.ip_address(candidate)
    except ValueError:
        return None
    return "IPv6"


def is_phone_number(text: str) -> bool:
    """Phone-shaped token: at least 7 digits, separators/parens allowed, dates excluded."""
    candidate = text.strip()
    if sum(ch.isdigit() for ch in candidate) < 7:
        return False
    if RE_DATE_LIKE.match(candidate):
        return False
    return bool(RE_PHONE.match(candidate))


def normalize_iban_chunk(text: str) -> str:
    """Upper-case an IBAN chunk and repair OCR zero look-alikes (ø, Ø, U+FFFD)."""
    return "".join("0" if ch in _OCR_ZERO_LOOKALIKES else ch.upper() for ch in text)


def iban_mod97_ok(compact: str) -> bool:
    """ISO 7064 Mod-97 check (move the first four characters to the end)."""
    body = compact.replace(" ", "").upper()
    if not 15 <= len(body) <= 34 or not RE_IBAN.match(body):
        return False
    rearranged = body[4:] + body[:4]
    total = 0
    for ch in rearranged:
        if ch.isdigit():
            total = (total * 10 + ord(ch) - 48) % 97
        elif "A" <= ch <= "Z":
            total = (total * 100 + (ord(ch) - 55)) % 97
        else:
            return False
    return total == 1


def join_spaced_iban(words: Sequence[str], max_groups: int = 8) -> Optional[Tuple[str, int]]:
    """Join an IBAN printed as 4-character groups separated by spaces.

    Returns (compact_iban, consumed_tokens) for the *longest* structurally valid join so
    that trailing groups are never left readable (a partially redacted IBAN is still an
    IBAN). When a Mod-97-valid prefix exists it wins, otherwise the longest structural
    match is used - under-redaction is the dangerous failure mode here.
    """
    if len(words) < 2:
        return None
    head = normalize_iban_chunk(words[0])
    if not RE_IBAN_HEAD.match(head):
        return None

    joined = head
    consumed = 1
    best: Optional[Tuple[str, int]] = None
    best_mod97: Optional[Tuple[str, int]] = None
    for word in words[1 : 1 + max_groups]:
        group = normalize_iban_chunk(word)
        if not RE_IBAN_BODY.match(group) or len(group) > 4:
            break
        joined += group
        consumed += 1
        if len(joined) > 34:
            break
        if len(joined) >= 15 and RE_IBAN.match(joined) and sum(c.isdigit() for c in joined) >= 6:
            best = (joined, consumed)
            if iban_mod97_ok(joined):
                best_mod97 = (joined, consumed)
    if best_mod97 is not None:
        return best_mod97
    return best


def is_de_street_name(word: str) -> bool:
    low = word.lower()
    return any(low.endswith(suffix) and len(low) > len(suffix) + 2 for suffix in DE_STREET_SUFFIXES)


def de_street_span(words: Sequence[str], start: int) -> Optional[List[int]]:
    """German layout where the house number follows the street name."""
    if start + 1 >= len(words):
        return None
    if not is_de_street_name(words[start]):
        return None
    if not RE_HOUSE_NUMBER.match(words[start + 1]):
        return None
    return [start, start + 1]
