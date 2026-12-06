"""Mailbox detection: the strict grammar and the recogniser-tolerant variant.

A mailbox is the one structured type that a text recogniser mangles most often:
the '@' glyph merges with its neighbours, the separator is read as a comma, and two
letters collapse into one symbol. The strict grammar decides every mailbox that was
read correctly; the tolerant path decides the ones the recogniser damaged.

The tolerant path repairs *only* positions where the token actually violates the
grammar - the separator, characters that cannot occur in a mailbox, and empty
domain labels. It never guesses a plausible address: if the repaired token still
does not look like a mailbox, it is not one. The stricter a rule stays, the fewer
false alarms a build log full of version strings produces.
"""

from __future__ import annotations

import re
from typing import Optional

RE_EMAIL = re.compile(
    r"^[\w.!#$%&'’*+/=?^`{|}~\-]{1,64}@(?:[\w](?:[\w\-]{0,61}[\w])?\.)+[^\W\d_]{2,24}$",
    re.UNICODE,
)
# The same mailbox shape, written out so a repaired token can be checked against it.
RE_MAIL_LOCAL = re.compile(r"^[\w.%+\-']{1,64}$", re.UNICODE)
RE_MAIL_LABEL = re.compile(r"^[\w\-]{1,63}$", re.UNICODE)

# The separator a recogniser may emit instead of '@'.
_MAIL_SEPARATOR = ","
# What two merged glyphs may look like instead of the character they swallowed.
_MAIL_REPAIR = {">": "-", "|": "l"}
# Characters that cannot occur in a mailbox and are therefore recogniser damage.
_MAIL_JUNK = "()<>\"`~;#"
# A digit the recogniser may have read for the letter it looks like.
_MAIL_DIGIT_LOOKALIKE = {
    "0": "o", "1": "l", "3": "e", "4": "a",
    "5": "s", "6": "b", "7": "t", "8": "b", "9": "g",
}


def _repair_mail_part(part: str) -> str:
    """Repair the recogniser damage in one half of a mailbox."""
    for zeichen, ersatz in _MAIL_REPAIR.items():
        part = part.replace(zeichen, ersatz)
    return "".join(ch for ch in part if ch not in _MAIL_JUNK)


def _repair_one_digit(label: str) -> str:
    """Replace at most one digit by the letter it looks like."""
    for index, ch in enumerate(label):
        ersatz = _MAIL_DIGIT_LOOKALIKE.get(ch)
        if ersatz is not None:
            return label[:index] + ersatz + label[index + 1:]
    return label


def _domain_beschaedigt(domain: str) -> bool:
    """Does the domain half show recogniser damage (empty label or illegal character)?

    Only a damaged domain justifies reading the separator as something else than
    '@'. Without that evidence, "Berlin,Mitte.Berlin" or "Notiert,Das.Paket" would
    be read as mailboxes - and a forced redaction of a non-mailbox is exactly the
    false alarm this suite has to rule out.
    """
    for label in domain.split("."):
        if not label:
            return True
        if any(ch in _MAIL_JUNK or ch in _MAIL_REPAIR for ch in label):
            return True
    return False


def email_candidate(text: str) -> Optional[str]:
    """Is this token a mailbox, tolerating the mistakes a text recogniser makes?

    The strict grammar (`RE_EMAIL`) is tried first and always wins. The tolerant
    path only runs when the strict one fails, and it may only repair positions where
    the token violates the grammar: the separator itself, characters that cannot
    occur in a mailbox, and empty domain labels.

    Two further guards keep the tolerant path from inventing mailboxes:
    the separator is only re-read when the domain half is damaged as well, and the
    last label must be alphabetic - a top level domain made of digits is a version
    number, not a mailbox.

    The returned mailbox is the repaired form and is only used to decide; the text
    that reaches the redaction receipt stays the text that was read.
    """
    raw = text.strip()
    if not raw or any(ch.isspace() for ch in raw):
        return None
    if RE_EMAIL.match(raw.strip("<>.,;:")):
        return raw

    if raw.count("@") == 1:
        local, domain = raw.split("@")
    elif raw.count("@") == 0 and raw.count(_MAIL_SEPARATOR) == 1:
        local, domain = raw.split(_MAIL_SEPARATOR)
        if not _domain_beschaedigt(domain):
            return None
    else:
        return None

    local = _repair_mail_part(local)
    if not RE_MAIL_LOCAL.match(local):
        return None

    labels = [label for label in domain.split(".") if label]
    if len(labels) < 2 or len(domain) < 6:
        return None
    repariert = [_repair_mail_part(label) for label in labels]
    # The top level domain stays alphabetic; every other label may carry one digit
    # that the recogniser read for the letter it looks like.
    repariert = [_repair_one_digit(label) for label in repariert[:-1]] + [repariert[-1]]
    if not all(RE_MAIL_LABEL.match(label) for label in repariert):
        return None
    endung = repariert[-1]
    if not 1 <= len(endung) <= 24 or not endung.isalpha():
        return None
    if len(repariert[-2]) < 3:
        return None
    return local + "@" + ".".join(repariert)
