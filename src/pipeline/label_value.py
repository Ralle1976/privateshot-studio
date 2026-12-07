"""A printed value behind the label that names it.

Mirror of the shipped engine's rule (`src/native/label_value.cpp`). The native
engine redacts a value that carries no structure of its own when a label in
front of it names a secret ('Passwort: geheim123', 'password=hunter2',
'Authorization: Bearer eyJ...'), and asks the user about a login name behind
its label ('Benutzername: mmuster71').

The reference pipeline had no such rule, so every gate that judges through
Python saw a class of secrets the product removes as nothing at all. The word
lists come from the native source (`src/pipeline/label_vocabulary.py`,
generated), the logic below is the native's.

A printed word the recogniser glued together ('Passwort.geheim123') arrives
here already split: the label/value split of the shipped engine runs first
(`src/pipeline/label_glue.py`) and hands over the `origin` of every word. Label
and value out of one printed word prove their own boundary - they need no
separator of their own, exactly like the native (`ValuesBehindLabel`). Words
the split did not touch keep the separator rule: without it they are a heading
and the text under it. The reference therefore claims a subset of what the
native claims - it never claims more than the product does.
"""

from __future__ import annotations

from typing import Callable, Dict, List, Sequence, Tuple

from src.pipeline.label_vocabulary import (
    INTERFACE_WORDS_BEHIND_LABEL,
    LOGIN_LABEL_WORDS,
    SECRET_LABEL_WORDS,
)

# The two kinds of value a label can name.
SECRET = "secret"
LOGIN = "login"

# The separators that end a label: '-', '_', '/', ':', '.', '=' and the space.
_LABEL_SEPARATORS = "-_/:.= "

# The symbols that give a word secret substance.
_SECRET_SYMBOLS = set("!@#$%^&*+=?~\\|\"<>{}[]_")

_DIGITS = set("0123456789")


def _has_label_tail(low_clean: str, words: frozenset[str]) -> bool:
    """True when a tail of the label that starts at a word boundary is in `words`.

    'db_password' is 'password', 'API-Key' is 'api-key' and not the bare 'key',
    'passwordrequired' is none. The separators of the label become one '-', so
    the tail is cut at the word boundaries of the printed label.
    """
    norm: List[str] = []
    for ch in low_clean:
        if ch in _LABEL_SEPARATORS:
            if norm and norm[-1] != "-":
                norm.append("-")
        else:
            norm.append(ch)
    text = "".join(norm).rstrip("-")
    for start in range(len(text) - 1, -1, -1):
        if start > 0 and text[start - 1] != "-":
            continue
        if text[start:] in words:
            return True
    return False


def is_secret_label(low_clean: str) -> bool:
    """True when the label names a secret ('Passwort:', 'DB_PASSWORD=')."""
    return _has_label_tail(low_clean, SECRET_LABEL_WORDS)


def is_login_label(low_clean: str) -> bool:
    """True when the label names a login name ('Benutzername:', 'Login:')."""
    return _has_label_tail(low_clean, LOGIN_LABEL_WORDS)


def is_interface_word_behind_label(low_clean: str) -> bool:
    """True when the word behind the label is interface text, not a value.

    'Passwort: vergessen?', 'Token: abgelaufen' and 'API-Key: erstellen' say
    something about the secret instead of showing it. A measure of the secret is
    interface text too ('6-stellig', '8-zeichen').
    """
    if low_clean in INTERFACE_WORDS_BEHIND_LABEL:
        return True
    dash = low_clean.rfind("-")
    return (
        dash > 0
        and all(ch in _DIGITS for ch in low_clean[:dash])
        and low_clean[dash + 1 :] in INTERFACE_WORDS_BEHIND_LABEL
    )


def _is_label_word(low_clean: str) -> bool:
    """True when the word is itself a label - a label is no value."""
    return is_secret_label(low_clean) or is_login_label(low_clean)


def _is_scheme_word(low_clean: str) -> bool:
    """The scheme of an authorization header stands between label and secret."""
    return low_clean in {"bearer", "basic", "digest"}


def _is_separator_only(text: str) -> bool:
    """A word the recogniser gave a word of its own that is only a separator."""
    found = False
    for ch in text:
        if ch in "=:":
            found = True
        elif not ch.isspace():
            return False
    return found


def _substance(text: str) -> int:
    """Letters and digits, counted as characters: '1234' has four, '****' none."""
    return sum(
        1 for ch in text if (ch.isascii() and ch.isalnum()) or ord(ch) >= 0xC0
    )


def _carries_secret_substance(text: str) -> bool:
    """A word after the first that belongs to the same value: 'Sommer 2024'.

    Only a word that carries secret substance: a digit, both cases, a symbol.
    Plain words behind the value are the sentence around it ('gilt nicht').
    """
    upper = False
    lower = False
    for ch in text:
        if ch in _DIGITS:
            return True
        if ch.isascii() and ch.isupper():
            upper = True
        elif ch.isascii() and ch.islower():
            lower = True
        if ch in _SECRET_SYMBOLS:
            return True
    return upper and lower


def _last_printed(text: str) -> str:
    """The last character that was printed, skipping the space."""
    for ch in reversed(text):
        if not ch.isspace():
            return ch
    return ""


def values_behind_label(
    tokens: Sequence,
    low_clean: Sequence[str],
    claimed: Callable[[int], bool],
    origin: Sequence[int] | None = None,
) -> List[Tuple[int, int, str]]:
    """The printed words that stand directly behind their label.

    Returns `(value token, label token, kind)` for every value found. A secret
    takes up to two more words of secret substance behind it; a login name is
    one word, and several plain words behind the label are a sentence, to every
    rule.

    `origin` is the owner of every word the label/value split produced (identity
    when None): two words it cut out of one printed word waive the separator
    rule, like the native's glued rule does.
    """
    out: List[Tuple[int, int, str]] = []
    if len(low_clean) != len(tokens):
        return out
    if origin is not None and len(origin) != len(tokens):
        return out
    own = origin if origin is not None else range(len(tokens))

    lines: Dict[int, List[int]] = {}
    for index, token in enumerate(tokens):
        lines.setdefault(token.line_id, []).append(index)

    for row in lines.values():
        row.sort(key=lambda index: tokens[index].x)
        for pos in range(1, len(row)):
            index = row[pos]
            value = tokens[index]
            if claimed(index) or _substance(low_clean[index]) < 2:
                continue
            # A label is no value: in 'Benutzername: Passwort: x' only the last
            # word has one.
            if _last_printed(value.text) == ":" or _is_label_word(low_clean[index]):
                continue
            if _is_scheme_word(low_clean[index]) or is_interface_word_behind_label(
                low_clean[index]
            ):
                continue

            # The label in front, over a separator the recogniser gave a word of
            # its own and over the scheme of an authorization header.
            back = pos - 1
            in_between = False
            for _ in range(3):
                if back < 0:
                    break
                if not _is_separator_only(tokens[row[back]].text) and not _is_scheme_word(
                    low_clean[row[back]]
                ):
                    break
                in_between = True
                back -= 1
            if back < 0:
                continue

            label = tokens[row[back]]
            label_low = low_clean[row[back]]
            if label.block_id != value.block_id:
                continue
            secret = is_secret_label(label_low)
            if not secret and not is_login_label(label_low):
                continue
            # Two words need the separator: without it they are a heading and
            # the text under it. Label and value the split cut out of one
            # printed word prove their own boundary (the native's glued rule).
            glued = own[row[back]] == own[index]
            if not glued and not in_between and _last_printed(label.text) not in (":", "="):
                continue
            gap = value.x - (label.x + label.w)
            if gap < -label.h or gap > max(24, 6 * label.h):
                continue
            if abs(value.cy - label.cy) > label.h:
                continue

            label_index = row[back]
            out.append((index, label_index, SECRET if secret else LOGIN))

            # The words of a value that consists of more than one, at most two
            # more. A login name is one word.
            first = len(out)
            if not secret:
                continue
            previous = value
            for next_pos in range(pos + 1, len(row)):
                if len(out) >= first + 2:
                    break
                next_index = row[next_pos]
                following = tokens[next_index]
                if claimed(next_index) or following.block_id != value.block_id:
                    break
                if (
                    _substance(low_clean[next_index]) < 2
                    or _last_printed(following.text) == ":"
                ):
                    break
                if _is_label_word(low_clean[next_index]) or is_interface_word_behind_label(
                    low_clean[next_index]
                ):
                    break
                if not _carries_secret_substance(following.text):
                    break
                if following.x - (previous.x + previous.w) > max(24, 2 * following.h):
                    break
                if abs(following.cy - previous.cy) > following.h:
                    break
                out.append((next_index, label_index, SECRET))
                previous = following
    return out


__all__ = [
    "LOGIN",
    "SECRET",
    "is_interface_word_behind_label",
    "is_login_label",
    "is_secret_label",
    "values_behind_label",
]
