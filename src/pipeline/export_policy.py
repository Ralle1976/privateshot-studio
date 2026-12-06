"""Export privacy policy: which detected regions may reach the exported pixels.

Only ``REDACT`` regions are burned into the image; ``REVIEW`` regions are "open
doubts" - nobody decided about them yet, so their pixels stay perfectly readable.
Every export path therefore has to resolve them first, and this module owns that
rule so that all paths behave identically.

Python mirror of the native engine (``src/native/export_policy.cpp``): both
implementations must agree on which regions are burned.
"""

from __future__ import annotations

from typing import List, Sequence

from src.pipeline.pii_classifier import RedactionRegion

ACTION_REDACT = "REDACT"
ACTION_REVIEW = "REVIEW"


def count_open_doubts(regions: Sequence[RedactionRegion]) -> int:
    """Number of regions whose action is still ``REVIEW`` (the open doubts)."""
    return sum(1 for r in regions if r.action == ACTION_REVIEW)


def promote_open_doubts_to_redact(regions: List[RedactionRegion]) -> int:
    """Promote every ``REVIEW`` region to ``REDACT`` and mark it as a user decision.

    Returns the number of promoted regions; 0 when there was nothing to decide.
    """
    promoted = 0
    for r in regions:
        if r.action != ACTION_REVIEW:
            continue
        r.action = ACTION_REDACT
        r.user_overridden = True
        promoted += 1
    return promoted
