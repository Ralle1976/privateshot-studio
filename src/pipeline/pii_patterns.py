"""PII pattern catalogue: anchored regexes plus structural validators.

Every regex here is applied to a single cleaned token (`^...$`), never to a whole
document, so matching stays linear and cannot backtrack catastrophically. Multi-token
joins (spaced IBAN, split phone numbers, street + house number) are handled by
`src/pipeline/span_rules.py` and validated structurally afterwards.
"""

from __future__ import annotations

import ipaddress
import re
import unicodedata
from typing import List, Optional, Sequence, Tuple

# Words still seen after `_clean_word` must match one of these shapes.
RE_NAME_WORD = re.compile(r"^[^\W\d_](?:[^\W\d_]|['’\-]){1,28}$", re.UNICODE)
RE_INITIAL = re.compile(r"^[^\W\d_]\.?$", re.UNICODE)

# area codes, slash/space/dash groups and multi-group tails. A trailing "," is
# part of the grammar because German sentence punctuation glues to the last
# digit group ("... unter 040 000 12 345, bitte rufen Sie ...").
RE_PHONE = re.compile(
    r"^(?:\+|00)?\d{0,3}[\s\-./,]?(?:\(0\)[\s\-./,]?)?"
    r"(?:\(?\d{2,5}\)?[\s\-./,]?)?(?:\d{2,4}[\s\-./,]?){1,4}$"
)
# Dates must never be swallowed by the (deliberately broad) phone grammar.
RE_DATE_LIKE = re.compile(
    r"^(?:\d{1,2}[./\-]\d{1,2}[./\-](?:\d{2}|\d{4})|\d{4}[./\-]\d{1,2}[./\-]\d{1,2})$"
)
# German money ("24.205,57 EUR", "25.000,00"): thousands dots plus a decimal
# comma is an amount shape, and the trailing-comma phone tolerance above would
# otherwise read it as a phone number.
RE_MONEY_LIKE = re.compile(r"^\d{1,3}(?:\.\d{3})+(?:,\d{1,2})?$")
# A document or invoice reference ("Rechnung 2026-0777"): a year, a dash and a short
# number. A German dial code never starts with a plain year, so this shape is a
# reference number and not a phone number.
RE_REFERENCE_NUMBER = re.compile(r"^(?:19|20)\d{2}-\d{2,5}$")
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
    # the native engine's list (src/native/privateshot_inference.cpp StreetSuffixes)
    "chaussee", "damm", "gasse", "ring", "ufer",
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


# Diacritics the native engine folds to ASCII before it compares a word against a
# closed-class list (mirror of `NormalizeUtf8German` in
# src/native/privateshot_inference.cpp). The native word lists are written in ASCII
# transliteration ("geschaeftsfuehrung"), so a reference that only lowercases can
# never match them.
_FOLD_SPECIAL = {
    "ä": "ae",   # ä
    "ö": "oe",   # ö
    "ü": "ue",   # ü
    "ß": "ss",   # ß
    "æ": "ae",   # æ
    "œ": "oe",   # œ
    "ø": "o",    # ø
    "ł": "l",    # ł
    "đ": "d",    # đ
    "ð": "d",    # ð
    "þ": "th",   # þ
    "ı": "i",    # ı (Turkish dotless i)
}


def fold_german(text: str) -> str:
    """Lowercase and fold Latin diacritics to ASCII, like the native engine does.

    Python mirror of `NormalizeUtf8German` (src/native/privateshot_inference.cpp):
    ä->ae, ö->oe, ü->ue, ß->ss, æ->ae, œ->oe, ø->o, ł->l, đ->d, ð->d, þ->th,
    ı->i, then the remaining Latin-Extended letters are decomposed to their base
    letter. Scripts without a case distinction stay lowercased, never dropped.

    Only use this for closed-class lookups (word lists). The text that ends up in a
    redaction receipt must stay the text that was actually read.
    """
    lowered = text.lower()
    if lowered.isascii():
        return lowered
    out: List[str] = []
    for ch in lowered:
        special = _FOLD_SPECIAL.get(ch)
        if special is not None:
            out.append(special)
            continue
        cp = ord(ch)
        if (0x00C0 <= cp <= 0x024F) or (0x1E00 <= cp <= 0x1EFF):
            base = unicodedata.normalize("NFD", ch)
            out.append("".join(c for c in base if not 0x0300 <= ord(c) <= 0x036F))
            continue
        if 0x0300 <= cp <= 0x036F:
            continue  # stray combining mark
        out.append(ch)
    return "".join(out)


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


# A date of birth is a date. The shapes are the ones the engine treats as a date
# everywhere else: '27.07.1991', '1991-07-27' and the compact '27071991'.
# A clock time ('09:21') is not a date - it must never become a date-of-birth region.
RE_DATE_SHAPE = re.compile(r"^(?:\d{2}[./\-]\d{2}[./\-]\d{4}|\d{4}[./\-]\d{2}[./\-]\d{2}|\d{8})$")


def is_date_shape(text: str) -> bool:
    """Does this token carry a date? Mirror of the native IstDatumsform."""
    return bool(RE_DATE_SHAPE.match(text.strip()))


def is_phone_number(text: str) -> bool:
    """Phone-shaped token: at least 7 digits, separators/parens allowed, dates excluded."""
    candidate = text.strip()
    if sum(ch.isdigit() for ch in candidate) < 7:
        return False
    if RE_DATE_LIKE.match(candidate):
        return False
    if RE_REFERENCE_NUMBER.match(candidate):
        return False
    if RE_MONEY_LIKE.match(candidate):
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
    IBAN). A recogniser may merge two printed groups into one token ("87654321"), so a
    group of up to 8 characters is split back into its 4-character parts - the returned
    token count stays the number of tokens that were joined. When a Mod-97-valid prefix
    exists it wins, otherwise the longest structural match is used - under-redaction is
    the dangerous failure mode here.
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
        chunk = normalize_iban_chunk(word)
        if not RE_IBAN_BODY.match(chunk) or len(chunk) > 8:
            break
        teile = [chunk[i : i + 4] for i in range(0, len(chunk), 4)]
        if any(not RE_IBAN_BODY.match(teil) for teil in teile):
            break
        kandidat = joined + "".join(teile)
        if len(kandidat) > 34:
            break
        joined = kandidat
        consumed += 1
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


def luhn_ok(ziffern: str) -> bool:
    """Luhn checksum of a digit string (mirror of the native `LuhnOk`)."""
    if not ziffern:
        return False
    summe = 0
    verdoppeln = False
    for ch in reversed(ziffern):
        if not ch.isdigit():
            return False
        wert = int(ch)
        if verdoppeln:
            wert *= 2
            if wert > 9:
                wert -= 9
        summe += wert
        verdoppeln = not verdoppeln
    return summe % 10 == 0


def ean13_ok(ziffern: str) -> bool:
    """EAN-13 article number check digit (mirror of the native `Ean13Ok`).

    A 13-digit article number satisfies the Luhn-style weighted sum often enough to
    be mistaken for a card; the shipped engine excludes it explicitly, so the
    reference has to exclude it too or the two disagree about what a card is.
    """
    if len(ziffern) != 13 or not ziffern.isdigit():
        return False
    summe = sum(int(ziffern[k]) * (3 if k % 2 else 1) for k in range(12))
    return (10 - summe % 10) % 10 == int(ziffern[12])


def klebte_ziffern(text: str, min_digits: int = 8) -> Optional[Tuple[str, str]]:
    """Split a word the recogniser glued onto a digit run: ('Guthabenkar1e', '55554444').

    The label must carry at least one letter - ASCII or an umlaut, the same
    requirement the shipped engine has (`SplitGluedDigitRun`, card_glue.cpp: one
    digit and one letter are enough). A pure number is a number, not a glue: its
    checksum decides over the whole run instead. The OCR garbles letters into
    digits ('Guthabenkarte' -> 'Guthabenkar1e'), so the label part may contain
    digits itself. Hyphens inside the run belong to it: a card printed as
    '5555-4444' behind its label is the same glue, and the shipped engine accepts
    the hyphen between card groups as well.

    A single card group glued to its label is four digits ('Kartennummer:5555' one
    pixel ahead of the card, measured on Windows.Media.Ocr); the card rule lowers
    `min_digits` for that case, because its verdict over the whole run decides.
    The engine needs no minimum run length - `min_digits` is the reference's own
    guard on top, so the reference stays a subset of what the engine splits.
    """
    ziffern = ""
    rest = text
    while rest and (rest[-1].isdigit() or rest[-1] == "-"):
        ziffern = rest[-1] + ziffern
        rest = rest[:-1]
    lauf = ziffern.replace("-", "")
    if not rest or not lauf:
        return None
    if len(lauf) < min_digits:
        return None
    if not any((ch.isascii() and ch.isalpha()) or ord(ch) >= 0xC0 for ch in rest):
        return None
    return rest, ziffern


def ziffern_gruppen(lauf: str) -> List[int]:
    """The group sizes of a digit run: '5555-4444' -> [4, 4], '55554444' -> [8]."""
    return [len(teil) for teil in lauf.split("-") if teil]


def de_street_span(words: Sequence[str], start: int) -> Optional[List[int]]:
    """German layout where the house number follows the street name."""
    if start + 1 >= len(words):
        return None
    if not is_de_street_name(words[start]):
        return None
    if not RE_HOUSE_NUMBER.match(words[start + 1]):
        return None
    return [start, start + 1]
