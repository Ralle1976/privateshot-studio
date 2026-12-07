"""API-key rescue: a key the OCR read with a garbled body still gets redacted.

The corpus scene S16 measured it: the provider prefix ('ghp_') comes back exactly,
the random body carries recognition confusions ('(' for 'O', '#' for 'Y'), and the
clean-read secret regex never matches then - so the classifier produced no region
and the key stayed readable in the redacted screenshot. That is the one credential
shape the release leaves in the clear.

The rule is structural and deterministic: a word that STARTS with an industry
provider key prefix and still carries a long, mostly token-charset body is a key.
The prefix is the positive control (the OCR demonstrably saw the word), the charset
ratio tolerates the recogniser's confusion glyphs. The caller covers the whole word
box: too much is a cosmetic loss, a leaked credential is worse.

The prefix families mirror the shipped engine's secret scope
(`re_secret` in src/native/privateshot_inference.cpp), widened to the full GitHub
and Slack prefix sets that the clean-read reference catalogue already knows.
Mirror of src/native/key_rescue.cpp.
"""

from __future__ import annotations

from typing import Tuple

# (prefix, minimum body length, allowed body characters) - case sensitive, the
# prefixes are provider-standard spellings.
KEY_RESCUE_PREFIXES: Tuple[Tuple[str, int, str], ...] = (
    ("sk-", 12, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-"),
    ("ghp_", 12, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"),
    ("gho_", 12, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"),
    ("ghu_", 12, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"),
    ("ghs_", 12, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"),
    ("ghr_", 12, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"),
    ("AKIA", 12, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"),
    ("ASIA", 12, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"),
    ("xoxb-", 10, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-"),
    ("xoxp-", 10, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-"),
    ("xoxa-", 10, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-"),
    ("xoxs-", 10, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-"),
)

# How much of the body must still be token charset. The S16 measurement reads a
# 36-character body with 4 confusion glyphs - about 0.89. Hyphenated prose after a
# prefix ('sk-natural-language') would pass this - that is what the digit rule below
# is for.
MIN_BODY_CHARSET_RATIO = 0.6


def detect_garbled_secret_word(text: str) -> bool:
    """True when the word starts with a known key prefix, its body is long enough,
    still mostly token charset AND carries at least one digit.

    The digit is what separates keys from the rare hyphenated prose word that
    starts like a prefix ('sk-delegation'): random key bodies of the required
    length carry a digit with overwhelming probability, prose words almost never
    do. A 12+ character body without a digit opens nothing in practice.
    """
    for praefix, min_laenge, zeichenvorrat in KEY_RESCUE_PREFIXES:
        if not text.startswith(praefix):
            continue
        body = text[len(praefix):]
        if len(body) < min_laenge:
            continue
        erlaubt = sum(1 for zeichen in body if zeichen in zeichenvorrat)
        if erlaubt / len(body) >= MIN_BODY_CHARSET_RATIO and any(z.isdigit() for z in body):
            return True
    return False
