"""Post passes over the classifier's tokens: file names, garbled keys, label values.

Each pass sees only whole, not-yet-consumed tokens, appends its regions and marks
what it claimed in `consumed`, so a later pass never duplicates a claim. The rules
and their word lists stay the native engine's - this module only hosts them.
"""

from __future__ import annotations

from typing import Callable, List, Sequence

from src.pipeline.key_rescue import detect_garbled_secret_word
from src.pipeline.label_value import SECRET, values_behind_label
from src.pipeline.name_heuristics import is_name_shape_word
from src.pipeline.name_in_filename import (
    detect_sub_token_name,
    ohne_endung,
    segment_boxen,
    split_parts,
    sub_token_pixel_range,
)
from src.pipeline.ocr_engine import OCRToken
from src.pipeline.pii_patterns import clean_word, fold_german
from src.pipeline.redaction_region import RedactionRegion

# (token, the boxes between its measured separator bars) -> one list of readings per box
ZweitLesung = Callable[[OCRToken, Sequence[tuple[int, int]]], List[List[str]]]


def _beste_lesung(lesung: Sequence[str]) -> str:
    """The reading the rule judged: the first name-shaped one, else the first."""
    for text in lesung:
        if is_name_shape_word(ohne_endung(clean_word(text))):
            return ohne_endung(clean_word(text))
    return ohne_endung(clean_word(lesung[0])) if lesung else ""


def _zweit_lesung_region(index: int, tok: OCRToken, zweit_lesung: ZweitLesung) -> RedactionRegion | None:
    """The name a second reading finds in a word whose parts the page reading destroyed.

    The rule is the file-name rule, unchanged: a run of at least two consecutive
    name-shaped parts. New is only the reading of the parts - and it is taken per
    segment box, so the region stays anchored at the measured separators.

    The page reading stands wherever an isolated re-read confirms it: a document word
    the page and the crop agree on ('Bewerbung') can never become a name through a
    misread at another scale ('Bewerbunq'), which is what kept the file name in front
    of the name readable. Only where the isolated re-read CONTRADICTS the page part is
    that part destroyed, and only there do the further readings decide. A document
    name whose parts read as they are ('Protokoll', 'KW45') has no run of two and
    stays readable; a secret token with a bar in it has none either.
    """
    boxen = segment_boxen(tok.x, tok.w, tok.sep_bars)
    teile = [clean_word(part) for part, _start, _end in split_parts(tok.text)]
    if len(boxen) != len(teile):
        return None
    lesungen = zweit_lesung(tok, boxen)
    if len(lesungen) != len(boxen):
        return None
    texte: List[str] = []
    for teil, lesung in zip(teile, lesungen):
        isoliert = ohne_endung(clean_word(lesung[0])) if lesung else ""
        texte.append(teil if isoliert == teil else _beste_lesung(lesung))
    geformt = [is_name_shape_word(text) for text in texte]
    lauf: List[int] = []
    best: List[int] = []
    for position, shaped in enumerate([*geformt, False]):
        if shaped:
            lauf.append(position)
            continue
        if len(lauf) >= 2 and len(lauf) > len(best):
            best = lauf
        lauf = []
    if not best:
        return None
    links, rechts = boxen[best[0]][0], boxen[best[-1]][1]
    if rechts <= links:
        return None
    return RedactionRegion(
        region_id=-1,
        x=links,
        y=tok.y,
        w=max(1, rechts - links),
        h=max(1, tok.h),
        text="_".join(texte[position] for position in best),
        data_type="FULL_NAME",
        confidence=0.90,
        action="REDACT",
        reason="Personenname im Dateinamen (zweite Lesung der Segment-Boxen)",
        token_ids=[index],
        sub_token=True,
    )


def file_name_regions(
    tokens: List[OCRToken], consumed: set[int], zweit_lesung: ZweitLesung | None = None
) -> List[RedactionRegion]:
    """A person name inside a file name: 'Bewerbung_Anna-Lena_Fuchs.pdf'.

    For the OCR the whole file name is one word, so the name inside it stayed
    readable. The region covers the name only, anchored at the separators in the
    picture. When the anchors cannot be proven, the whole word is covered instead:
    too much is a cosmetic loss, a readable name is a data leak.

    `zweit_lesung` reads the boxes between the measured separators a second time.
    Without it the pass behaves exactly as before: a word whose parts the page
    reading destroyed is left alone.
    """
    regions: List[RedactionRegion] = []
    for index, tok in enumerate(tokens):
        if index in consumed or not tok.sep_bars:
            continue
        name = detect_sub_token_name(tok.text, is_name_shape_word)
        if name is None:
            if len(tok.sep_bars) > tok.text.count("_"):
                # The recogniser lost a separator: the picture shows more bars
                # than the text has underscores ('Bewerbung_Anna-Lena_Fuchs.pdf'
                # comes back as 'Baverbung/nna-Lena_Fuchs.pdf'), so the parts
                # cannot be trusted and the name rule cannot run. That is the same
                # unprovable position the geometry fails safe on - cover the whole
                # word, but only when it actually carries a name-shaped part, so a
                # plain document file name stays readable.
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
            # Picture and text agree on the separators, so every part sits in a box
            # of its own - only the reading of a part is destroyed. A second reading
            # of those boxes is the one thing that can tell a name from a document
            # name here; a text rule on the destroyed parts could not.
            if len(tok.sep_bars) < tok.text.count("_") or zweit_lesung is None:
                continue
            region = _zweit_lesung_region(index, tok, zweit_lesung)
            if region is not None:
                regions.append(region)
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
