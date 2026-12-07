"""Post passes over the classifier's tokens: file names, garbled keys, label values.

Each pass sees only whole, not-yet-consumed tokens, appends its regions and marks
what it claimed in `consumed`, so a later pass never duplicates a claim. The rules
and their word lists stay the native engine's - this module only hosts them.
"""

from __future__ import annotations

from typing import List, Sequence

from src.pipeline.key_rescue import detect_garbled_secret_word
from src.pipeline.label_value import SECRET, values_behind_label
from src.pipeline.name_heuristics import is_name_shape_word
from src.pipeline.name_in_filename import detect_sub_token_name, split_parts, sub_token_pixel_range
from src.pipeline.ocr_engine import OCRToken
from src.pipeline.pii_patterns import clean_word, fold_german
from src.pipeline.redaction_region import RedactionRegion


def file_name_regions(tokens: List[OCRToken], consumed: set[int]) -> List[RedactionRegion]:
    """A person name inside a file name: 'Bewerbung_Anna-Lena_Fuchs.pdf'.

    For the OCR the whole file name is one word, so the name inside it stayed
    readable. The region covers the name only, anchored at the separators in the
    picture. When the anchors cannot be proven, the whole word is covered instead:
    too much is a cosmetic loss, a readable name is a data leak.
    """
    regions: List[RedactionRegion] = []
    for index, tok in enumerate(tokens):
        if index in consumed or not tok.sep_bars:
            continue
        name = detect_sub_token_name(tok.text, is_name_shape_word)
        if name is None:
            # The recogniser lost a separator: the picture shows more bars
            # than the text has underscores ('Bewerbung_Anna-Lena_Fuchs.pdf'
            # comes back as 'Baverbung/nna-Lena_Fuchs.pdf'), so the parts
            # cannot be trusted and the name rule cannot run. That is the same
            # unprovable position the geometry fails safe on - cover the whole
            # word, but only when it actually carries a name-shaped part, so a
            # plain document file name stays readable.
            if len(tok.sep_bars) <= tok.text.count("_"):
                continue
            if not any(is_name_shape_word(part) for part, _start, _end in split_parts(tok.text)):
                continue
            regions.append(
                RedactionRegion(
                    region_id=-1,
                    x=tok.x,
                    y=tok.y,
                    w=max(1, tok.w),
                    h=max(1, tok.h),
                    text=tok.text,
                    data_type="FULL_NAME",
                    confidence=0.90,
                    action="REDACT",
                    reason="Personenname im Dateinamen (Trenner vom OCR verloren, Wort gesichert geschwaerzt)",
                    token_ids=[index],
                    sub_token=False,
                )
            )
            continue
        span = sub_token_pixel_range(tok.text, name, tok.sep_bars, tok.x, tok.w)
        if span is None:
            x0, x1 = tok.x, tok.x + tok.w
            sub = False
        else:
            x0, x1 = span
            sub = True
        regions.append(
            RedactionRegion(
                region_id=-1,
                x=x0,
                y=tok.y,
                w=max(1, x1 - x0),
                h=max(1, tok.h),
                text=name.text,
                data_type="FULL_NAME",
                confidence=0.90,
                action="REDACT",
                reason=("Personenname im Dateinamen (Sub-Token-Region)" if sub
                        else "Personenname im Dateinamen (Wort gesichert geschwaerzt)"),
                token_ids=[index],
                sub_token=sub,
            )
        )
    return regions


def key_rescue_regions(tokens: List[OCRToken], consumed: set[int]) -> List[RedactionRegion]:
    """An API key the OCR read with a garbled body: the prefix came back exactly,
    the random body carries confusion glyphs, and the clean-read secret regex
    never matched - so the classifier produced no region and the key stayed
    readable. A word with a provider key prefix and a long, mostly token-charset
    body is a key: the whole word box is covered, too much is a cosmetic loss,
    a leaked credential is worse.
    """
    regions: List[RedactionRegion] = []
    for index, tok in enumerate(tokens):
        if index in consumed:
            continue
        if not detect_garbled_secret_word(tok.text):
            continue
        regions.append(
            RedactionRegion(
                region_id=-1,
                x=tok.x,
                y=tok.y,
                w=max(1, tok.w),
                h=max(1, tok.h),
                text=tok.text,
                data_type="API_KEY_SECRET",
                confidence=0.90,
                action="REDACT",
                reason="API-Schluessel mit entstelltem OCR-Text (Praefix-Anker)",
                token_ids=[index],
            )
        )
    return regions


def label_value_regions(
    tokens: List[OCRToken], consumed: set[int], origin: Sequence[int]
) -> List[RedactionRegion]:
    """A value behind the label that names it: a secret, and a login name.

    The shipped engine redacts a value that carries no structure of its own
    when a label in front of it names a secret ('Passwort: geheim123',
    'password=hunter2', 'Authorization: Bearer eyJ...'), and asks the user
    about a login name behind its label ('Benutzername: mmuster71'). The
    reference had no such rule, so every gate that judges through Python
    saw a class of secrets the product removes as nothing at all.

    The rule and its word lists are the native engine's
    (`src/pipeline/label_value.py`); `origin` proves which words the
    label/value split cut out of one printed word.
    """
    regions: List[RedactionRegion] = []
    low = [fold_german(clean_word(token.text)) for token in tokens]
    for value, _label, kind in values_behind_label(
        tokens, low, lambda index: index in consumed, origin
    ):
        token = tokens[value]
        if kind == SECRET:
            data_type, action, confidence = "API_KEY_SECRET", "REDACT", 0.90
            reason = (
                "Geheimwert hinter einer Geheimnis-Beschriftung "
                "(der Wert traegt keine eigene Struktur)"
            )
        else:
            data_type, action, confidence = "AMBIGUOUS_NAME", "REVIEW", 0.60
            reason = "Anmeldename hinter einer Anmelde-Beschriftung (Pruefung)"
        regions.append(
            RedactionRegion(
                region_id=-1,
                x=token.x,
                y=token.y,
                w=max(1, token.w),
                h=max(1, token.h),
                text=token.text,
                data_type=data_type,
                confidence=confidence,
                action=action,
                reason=reason,
                token_ids=[value],
            )
        )
        consumed.add(value)
    return regions
