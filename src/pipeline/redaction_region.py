"""The region a rule claims: one box, one type, one action, one reason.

Pure data, no model and no geometry - every rule that claims something builds
one of these, and the write path burns the ones whose action says so. It lives
here rather than next to the classifier so that a rule module can build a region
without importing the classifier that runs it.

`pii_classifier` re-exports the name, so every existing
`from src.pipeline.pii_classifier import RedactionRegion` keeps working.
"""

from __future__ import annotations

from dataclasses import dataclass, field
from typing import List


@dataclass
class RedactionRegion:
    region_id: int
    x: int
    y: int
    w: int
    h: int
    text: str
    data_type: str
    confidence: float
    action: str  # "REDACT" | "REVIEW" | "SAFE"
    reason: str
    token_ids: List[int] = field(default_factory=list)
    user_overridden: bool = False
    # The region covers a part of its word (a name inside a file name). Its edges are
    # pixel anchors, not OCR estimates: the padding around a detected region would eat
    # the separator and the file name around it.
    sub_token: bool = False
