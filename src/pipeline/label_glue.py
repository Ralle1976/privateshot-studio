"""A label glued onto its value inside one OCR word.

Mirror of the shipped engine's rule (`src/native/label_glue.cpp`). The
recogniser hands a label glued onto its value back as ONE word ('Telefon:0176',
'Passwort.geheim123', 'NameAnna') and every rule that expects a label and a
value starts at the value word, so nothing gets claimed. The native splits such
a word into a label half and a value half before any rule runs, and folds the
resulting regions back onto the words the caller passed in, so boxes and token
ids stay in the caller's index space.

Byte honesty: the native folds and offsets UTF-8 BYTES ('StraßeKirchsteig'
splits at byte 7, which is character 6), so the fold below runs on the encoded
bytes and the reported split is a character offset, what a Python caller slices
with. `tests/test_label_glue_parity.py` holds the mirror to the native's own
self-test expectations.
"""

from __future__ import annotations

from dataclasses import replace
from typing import Callable, List, Sequence, Tuple

from src.pipeline.ocr_engine import OCRToken

# The label kinds the split knows, next to "no label at all".
NONE = 0
VALUE = 1
SECRET = 2
WORD = 3

# The native's label vocabulary, the table in `label_glue.cpp` (kLabels[]).
# The fold splits at the value start, so the order never decides anything; the
# parity test still compares the table as a set so a drifted entry fails loud.
_LABEL_TEXTS: Tuple[Tuple[str, int], ...] = (
    ("e-mail", SECRET), ("email", SECRET), ("mail", SECRET), ("benutzer", SECRET),
    ("benutzername", SECRET), ("username", SECRET), ("user-name", SECRET),
    ("user-id", SECRET), ("loginname", SECRET), ("kennung", SECRET),
    ("passwort", SECRET), ("password", SECRET), ("kennwort", SECRET),
    ("passphrase", SECRET), ("zugangsdaten", SECRET), ("api-key", SECRET),
    ("apikey", SECRET), ("accesstoken", SECRET), ("access-token", SECRET),
    ("refreshtoken", SECRET), ("refresh-token", SECRET), ("sessionkey", SECRET),
    ("session-key", SECRET), ("secretkey", SECRET), ("secret-key", SECRET),
    ("privatekey", SECRET), ("private-key", SECRET), ("clientsecret", SECRET),
    ("client-secret", SECRET), ("secret", SECRET), ("token", SECRET),
    ("pwd", SECRET), ("pin", SECRET), ("cvv", SECRET), ("cvc", SECRET),
    ("zugangscode", SECRET), ("sicherheitscode", SECRET),
    ("telefon", VALUE), ("telefonnummer", VALUE), ("telefonnr", VALUE),
    ("tel", VALUE), ("fon", VALUE), ("fax", VALUE), ("mobil", VALUE),
    ("mobilnummer", VALUE), ("handy", VALUE), ("durchwahl", VALUE),
    ("rufnummer", VALUE), ("geburtsdatum", VALUE), ("geburtstag", VALUE),
    ("geb", VALUE), ("steuer-id", VALUE), ("steuernummer", VALUE),
    ("steuernr", VALUE), ("steuer-nr", VALUE), ("iban", VALUE), ("konto", VALUE),
    ("kontoverbindung", VALUE), ("bankverbindung", VALUE), ("konto-nr", VALUE),
    ("kontonummer", VALUE), ("kontonr", VALUE), ("kto", VALUE),
    ("bic", VALUE), ("bankleitzahl", VALUE), ("blz", VALUE),
    ("ausweisnummer", VALUE), ("passnummer", VALUE), ("pass-nr", VALUE),
    ("sv-nummer", VALUE), ("sozialversicherungsnummer", VALUE),
    ("versicherungsnummer", VALUE), ("personalnummer", VALUE),
    ("kundennummer", VALUE), ("mitgliedsnummer", VALUE), ("plz", VALUE),
    ("postleitzahl", VALUE), ("str", VALUE),
    ("strasse", WORD), ("adresse", WORD), ("anschrift", WORD),
    ("name", WORD), ("vorname", WORD), ("nachname", WORD),
    ("hausnummer", WORD), ("familienname", WORD), ("kunde", WORD),
    ("kundin", WORD), ("patient", WORD),
    ("patientin", WORD), ("ansprechpartner", WORD),
    ("ansprechpartnerin", WORD), ("mitarbeiter", WORD), ("mitarbeiterin", WORD),
    ("inhaber", WORD), ("inhaberin", WORD), ("bearbeiter", WORD),
    ("sachbearbeiter", WORD), ("absender", WORD), ("empfaenger", WORD),
    ("verfasser", WORD), ("autor", WORD), ("kontaktperson", WORD),
    ("kontakt", WORD),
)

# Folded bytes -> kind, built once. The native scans the array; a dict answers
# the same exact-match question.
_LABEL_KINDS = {label.encode("utf-8"): kind for label, kind in _LABEL_TEXTS}


def _is_alpha(c: int) -> bool:
    return 65 <= c <= 90 or 97 <= c <= 122


def _is_digit(c: int) -> bool:
    return 48 <= c <= 57


def _is_lower(c: int) -> bool:
    return 97 <= c <= 122


def _is_upper(c: int) -> bool:
    return 65 <= c <= 90


def _is_value_start(c: int) -> bool:
    return _is_alpha(c) or _is_digit(c) or c == 43 or c >= 0xC0  # 43 == '+'


def _starts_with_letter(s: bytes) -> bool:
    return bool(s) and (_is_alpha(s[0]) or s[0] >= 0xC0)


def _has_digit_or_at(s: bytes) -> bool:
    # The C-locale digit test: an ASCII digit, or the @ an e-mail carries.
    return any(48 <= c <= 57 or c == 64 for c in s)


def _find_first_of(data: bytes, set_: bytes, start: int = 0) -> int:
    for i in range(start, len(data)):
        if data[i] in set_:
            return i
    return -1


def _fold_label(data: bytes) -> Tuple[bytes, List[int]]:
    """Fold the word the way the native does, byte for byte.

    The sharp s (0xC3 0x9F) folds to 'ss', one character, two folded bytes, both
    pointing at the same character. The umlauts fold to their bare vowels, any
    other 0xC3 pair folds to the never-matching 0x01, and A-Z lowers. `raw_at`
    maps folded byte i to its byte offset in `data`.
    """
    folded = bytearray()
    raw_at: List[int] = []
    k = 0
    while k < len(data):
        c = data[k]
        step = 1
        f = c + 32 if 65 <= c <= 90 else c
        if c == 0xC3 and k + 1 < len(data):
            step = 2
            second = data[k + 1]
            if second == 0x9F:
                raw_at.append(k)
                folded.append(0x73)  # 's' — the second 's' of the fold
                f = 0x73
            elif second in (0xA4, 0x84):  # ä, Ä
                f = 0x61  # 'a'
            elif second in (0xB6, 0x96):  # ö, Ö
                f = 0x6F  # 'o'
            elif second in (0xBC, 0x9C):  # ü, Ü
                f = 0x75  # 'u'
            else:
                f = 0x01
        raw_at.append(k)
        folded.append(f)
        k += step
    return bytes(folded), raw_at


def _separator_glue(data: bytes) -> int:
    """A label glued behind a printed ':' or '=': 'Telefon:0176' -> 8."""
    sep = _find_first_of(data, b":=")
    if sep < 0 or sep + 1 >= len(data):
        return -1
    if _find_first_of(data, b":=", sep + 1) >= 0:
        return -1
    if not _is_value_start(data[sep + 1]):
        return -1
    letters = 0
    for k in range(sep):
        c = data[k]
        if _is_alpha(c):
            letters += 1
        elif c not in b"-_." and c < 0x80:
            return -1
    return sep + 1 if letters >= 2 else -1


def _exact_label(folded: bytes) -> int:
    return _LABEL_KINDS.get(folded, NONE)


def _dot_glue(data: bytes, folded: bytes, raw_at: List[int]) -> int:
    """A label glued behind a printed dot: 'Str.12' -> 4, 'Tel.0176' -> 4.

    The dot must be the last folded byte before it, so the label before the dot
    is an exact vocabulary word ('Steuer-ID.66' -> 10); '12.03.1968' is a date.
    """
    dot = data.find(b".")
    if dot <= 0 or dot + 1 >= len(data):
        return -1
    if not _is_value_start(data[dot + 1]):
        return -1
    j = 0
    while j < len(raw_at) and raw_at[j] < dot:
        j += 1
    if j >= len(raw_at) or raw_at[j] != dot:
        return -1
    return dot + 1 if _exact_label(folded[:j]) != NONE else -1


def _plain_glue(data: bytes, folded: bytes, raw_at: List[int]) -> int:
    """A label glued onto its value with nothing printed between ('NameAnna' -> 4).

    The longest vocabulary prefix decides the kind. After a secret label a
    lowercase continuation ('E-Mailanna@') needs a digit or an @ in the value;
    after a word label an upper one ('NameAnna') needs a digit in the value or
    the label to end in a lowercase letter of its own. Anything else is a plain
    compound ('Kundendienst', 'Namespace') and stays whole.
    """
    best = 0
    kind = NONE
    for label, k in _LABEL_TEXTS:
        encoded = label.encode("utf-8")
        if len(encoded) > best and folded.startswith(encoded):
            best = len(encoded)
            kind = k
    if best == 0 or best >= len(raw_at):
        return -1
    off = raw_at[best]
    rest = data[off:]
    if len(rest) < 2:
        return -1
    c0 = data[off]
    lower = _is_lower(c0)
    if lower and kind != SECRET:
        return -1
    if _is_upper(c0):
        if not _has_digit_or_at(rest) and (kind != WORD or not _is_lower(data[off - 1])):
            return -1
        return off
    if not _has_digit_or_at(rest):
        return -1
    if lower or _is_digit(c0) or c0 in b"+@" or c0 >= 0xC0:
        return off
    return -1


def glued_label_value_start(word: str) -> int:
    """The character offset of the value start inside `word`, or -1.

    'Telefon:0176' -> 8, 'Passwort.geheim123' -> 9, 'StraßeKirchsteig' -> 6
    (byte 7, character 6), 'Kundendienst' -> -1.
    """
    data = word.encode("utf-8")
    if len(data) < 3:
        return -1
    sep = _separator_glue(data)
    if sep >= 0:
        return _byte_to_char(word, sep)
    if _find_first_of(data, b":=") >= 0:
        return -1
    folded, raw_at = _fold_label(data)
    dot = _dot_glue(data, folded, raw_at)
    if dot >= 0:
        return _byte_to_char(word, dot)
    return _byte_to_char(word, _plain_glue(data, folded, raw_at))


def _byte_to_char(word: str, off: int) -> int:
    if off < 0:
        return -1
    return len(word.encode("utf-8")[:off].decode("utf-8"))


def normalize_structural_dashes(word: str) -> str:
    """Replace the en/em dashes with the ASCII hyphen (the native's `NormalizeStructuralDashes`).

    A dash the recogniser reads as a Unicode dash must compare like the ASCII '-'
    the structural regexes and the label search are written with.
    """
    out = word
    for dash in ("\u2013", "\u2014"):
        out = out.replace(dash, "-")
    return out


def split_glued_label_tokens(
    tokens: Sequence[OCRToken],
    clean: Callable[[str], str],
    keep_whole: Callable[[str], bool] | None = None,
) -> Tuple[List[OCRToken], List[int]]:
    """Split the words a label was glued onto (the native's `SplitGluedLabelTokens`).

    Returns the token list the rules run over and the `origin` of every token:
    two tokens with the same owner were one printed word. A token the caller
    anchored itself (sep_bars), a word the caller keeps whole, and a word whose
    printed separator does not sit exactly where the split cuts stay untouched.
    """
    out: List[OCRToken] = []
    origin: List[int] = []
    for i, tok in enumerate(tokens):
        out.append(tok)
        origin.append(i)
        if tok.sep_bars:
            continue
        data = tok.text.encode("utf-8")
        if _find_first_of(data, b":=") < 0 and not _starts_with_letter(data):
            continue
        word = clean(tok.text)
        off = glued_label_value_start(word)
        if off < 0:
            continue
        at = tok.text.find(word)
        if at < 0:
            continue
        if keep_whole is not None and keep_whole(word):
            continue
        printed_sep = _find_first_of(data, b":=")
        split_at = at + off
        if printed_sep >= 0 and (
            _byte_to_char(tok.text, printed_sep) != split_at - 1
            or _find_first_of(data, b":=", printed_sep + 1) >= 0
        ):
            continue
        total = max(1, len(tok.text))
        label_w = (tok.w * len(tok.text[:split_at]) + total // 2) // total
        label_w = max(1, min(label_w, tok.w - 1))
        value = replace(
            tok, text=tok.text[split_at:], x=tok.x + label_w, w=max(1, tok.w - label_w)
        )
        out[-1] = replace(tok, text=tok.text[:split_at], w=label_w)
        out.append(value)
        origin.append(i)
    return out, origin


def fold_glued_label_regions(regions, tokens: Sequence[OCRToken], origin: Sequence[int]) -> None:
    """Fold the regions onto the words the caller passed in (the native's `FoldGluedLabelRegions`).

    A region whose words the split invented points at half words; its token ids
    map back to the owner words, and a region over a glued word gets the box and
    text of the whole printed word. With no split at all there is nothing to
    fold, the ids are already the caller's.
    """
    if len(origin) == len(tokens):
        return
    split: List[bool] = [False] * len(tokens)
    for j in range(len(origin) - 1):
        if origin[j] == origin[j + 1]:
            split[origin[j]] = True
    for r in regions:
        if not r.token_ids:
            continue
        source_ids: List[int] = []
        glued = False
        for sid in r.token_ids:
            if sid < 0 or sid >= len(origin):
                continue
            rid = origin[sid]
            if rid in source_ids:
                continue
            source_ids.append(rid)
            glued = glued or split[rid]
        r.token_ids = source_ids
        if not glued:
            continue
        x1, y1 = r.x, r.y
        x2, y2 = r.x + r.w, r.y + r.h
        texts = []
        for rid in source_ids:
            tok = tokens[rid]
            x1 = min(x1, tok.x)
            y1 = min(y1, tok.y)
            x2 = max(x2, tok.x2)
            y2 = max(y2, tok.y2)
            texts.append(tok.text)
        r.x, r.y = x1, y1
        r.w, r.h = max(1, x2 - x1), max(1, y2 - y1)
        r.text = " ".join(texts)


__all__ = [
    "glued_label_value_start",
    "normalize_structural_dashes",
    "split_glued_label_tokens",
    "fold_glued_label_regions",
]
