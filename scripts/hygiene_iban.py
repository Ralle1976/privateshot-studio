"""The IBAN rule of the public hygiene gate.

Demo data names an account only as one of the published documentation samples. A token of the IBAN
shape whose check digit holds could be a real account - an invented one holds by chance in one of
ninety-seven cases - so every other one is a finding, spaced as on paper or as one word. The
countries are those of the European payments area: an IBAN is one only in the length of its country.
"""

from __future__ import annotations

import re

# The samples the standard bodies and every IBAN article publish, spaced or as one word.
IBAN_DOCUMENTATION_SAMPLES = {
    "AT611904300234573201",
    "DE89370400440532013000",
    "ES9121000418450200051332",
    "FR1420041010050500013M02606",
    "NL91ABNA0417164300",
}

IBAN_LENGTHS = {
    "AT": 20, "BE": 16, "BG": 22, "CH": 21, "CY": 28, "CZ": 24, "DE": 22, "DK": 18, "EE": 20,
    "ES": 24, "FI": 18, "FR": 27, "GB": 22, "GR": 27, "HR": 21, "HU": 28, "IE": 22, "IS": 26,
    "IT": 27, "LI": 21, "LT": 20, "LU": 20, "LV": 21, "MT": 31, "NL": 18, "NO": 15, "PL": 28,
    "PT": 25, "RO": 24, "SE": 24, "SI": 19, "SK": 24,
}

# A country, two check digits, then groups of four and the rest.
IBAN_SHAPE = re.compile(r"\b[A-Z]{2}[0-9]{2}(?: ?[A-Z0-9]{4}){2,7}(?: ?[A-Z0-9]{1,3})?\b")


def check_digit_holds(compact: str) -> bool:
    """ISO 13616: the country and the check digits move to the end; the number divides by 97."""
    total = 0
    for ch in compact[4:] + compact[:4]:
        total = (total * (10 if ch.isdigit() else 100) + (int(ch) if ch.isdigit() else ord(ch) - 55)) % 97
    return total == 1


def invented_iban(line: str) -> str | None:
    """The first IBAN of the line that holds and is no published sample, or None."""
    for match in IBAN_SHAPE.finditer(line):
        compact = match.group(0).replace(" ", "")
        if (
            IBAN_LENGTHS.get(compact[:2]) == len(compact)
            and compact not in IBAN_DOCUMENTATION_SAMPLES
            and check_digit_holds(compact)
        ):
            return compact
    return None
