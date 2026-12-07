"""The pack's structural regexes as the classify path consumes them.

`from_pack` mirrors the engine's merge site: gate, dedup, and the 256 cap
(the parser already gated and deduped; the merge re-checks). The compile loop
mirrors `ClassifyTokensInternal`: shape rules belong to the number scanner
(native-only), over-long rules are skipped, a rule that fails to compile is
skipped. A word a compiled rule fully matches stays whole across the glue
split (`keep_whole`) and is claimed as `CUSTOM_PATTERN_REGEX` (`claim_matches`)
- both on the dash-normalized clean word, case-insensitive, like the engine.
"""

from __future__ import annotations

import re
from typing import Dict, List, Sequence

from src.pipeline.knowledge_pack import (
    MAX_REGEX_LENGTH,
    MAX_REGEXES,
    SHAPE_PREFIX,
    KnowledgePack,
    is_zero_pii_pack_regex,
)
from src.pipeline.label_glue import normalize_structural_dashes
from src.pipeline.ocr_engine import OCRToken
from src.pipeline.pii_patterns import clean_word
from src.pipeline.ui_vocabulary import UI_STOPWORDS

_CLAIM_TYPE = "CUSTOM_PATTERN_REGEX"
_CLAIM_REASON = "Gespeicherte Struktur-Regex (AppData-Regelbank)"


class PackRules:
    """Compiled pack rules plus the two consumers the engine wires them into."""

    def __init__(self, regexes: Sequence[str] = ()):
        self._compiled: List[re.Pattern[str]] = []
        for rx_s in regexes:
            if len(self._compiled) >= MAX_REGEXES:
                break
            if rx_s.startswith(SHAPE_PREFIX) or len(rx_s) > MAX_REGEX_LENGTH:
                continue
            try:
                self._compiled.append(re.compile(rx_s, re.IGNORECASE))
            except re.error:
                continue

    @classmethod
    def from_pack(cls, pack: KnowledgePack) -> "PackRules":
        kept: List[str] = []
        for rx in pack.custom_structural_regexes:
            if len(kept) >= MAX_REGEXES:
                break
            if is_zero_pii_pack_regex(rx) and rx not in kept:
                kept.append(rx)
        return cls(kept)

    def keep_whole(self, word: str) -> bool:
        """Would a pack rule keep this (clean) word whole across the glue split?"""
        if not self._compiled:
            return False
        norm = normalize_structural_dashes(word)
        return any(rx.fullmatch(norm) is not None for rx in self._compiled)

    def claim_matches(self, tokens: Sequence[OCRToken], meta_map: Dict[int, dict]) -> None:
        """Claim clean words a rule fully matches (mirror of the native forced-type pass)."""
        if not self._compiled:
            return
        for i, tok in enumerate(tokens):
            meta = meta_map.get(i)
            if meta is None or meta["forced_type"]:
                continue
            cw = clean_word(tok.text)
            if len(cw) > 64 or cw.lower() in UI_STOPWORDS:
                continue
            if any(rx.fullmatch(normalize_structural_dashes(cw)) for rx in self._compiled):
                meta["forced_type"] = _CLAIM_TYPE
                meta["reason"] = _CLAIM_REASON
