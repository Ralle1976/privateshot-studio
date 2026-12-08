"""The reading side of the blind-spot measurement: which reader accounted for which item.

`shared_blindspot_suite.py` renders each corpus stem and reads it with every reader
it has - the fallback reading, the shipped engine's own reading, the independent
front-end. This module holds the pure pieces of that comparison, so the suite is
orchestration and reporting and nothing here loads a model.

An item is "without reading" only when every reader that was present missed it.
One reader's own misses are that reader's number: printing them under the name of
a shared blind spot claims a measurement that was never made (the wave-8 finding,
and again the wave-12 one, where an item a third reader could read was listed as
unread).
"""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from app_capture_gatentechnik import MIN_WORT, norm

from src.pipeline.text_compare import traeger_der_woerter, unerfasste_woerter


def item_match(eintrag: dict, texte: list[str]) -> tuple[set[str], bool]:
    """The gate's item-to-reading match (`pruefe_szene`), as forms-plus-predicate.

    Anchor items are covered when an anchor-prefix token exists; word items are
    covered when every word has a read carrier and no word is missing. Using the
    gate's own matching rules keeps the blind-spot numbers on the same standard the
    leak gate applies - no second matching dialect. The returned forms are exactly
    what the item contributes to Pass II's known set.
    """
    anker = eintrag.get("praefix_anker")
    if anker:
        return set(), any(text.startswith(anker) for text in texte)
    wort_normen = [norm(w) for w in str(eintrag["text"]).split() if len(w) >= MIN_WORT]
    if not wort_normen:
        wort_normen = [norm(str(eintrag["text"]))]
    gelesen = [norm(t) for t in texte]
    trager = {
        form
        for formen in traeger_der_woerter(set(wort_normen), gelesen).values()
        for form in formen
    }
    fehlend = unerfasste_woerter(wort_normen, gelesen)
    return trager, bool(trager) and not fehlend


def unlesbar_fuer_alle(*lesungen: list[str] | None) -> list[str]:
    """The items every reader that was present missed - empty unless at least two read.

    A reader that did not run passes None and counts for nothing: its absence must
    not turn the remaining reader's own misses into a shared blind spot.
    """
    anwesend = [set(lesung) for lesung in lesungen if lesung is not None]
    if len(anwesend) < 2:
        return []
    return sorted(set.intersection(*anwesend))


def blindstellen_befund(exe: Path | None, py_total: int, geteilt_total: int, erwartet_total: int,
                        indep_liest: int | None = None) -> str:
    """The one line that says what was measured - and what was not.

    `indep_liest` is how many of the shared-blind items the independent reader
    still reads; None when there was no independent reading in the run.
    """
    if exe is None:
        return (
            f"[Befund] {py_total} von {erwartet_total} Items sind fuer die Fallback-Lesung "
            "unlesbar. Die GETEILTE Blindstelle ist ohne Engine-Binary nicht messbar: "
            "sie ist nur der Schnittpunkt zweier Lesungen."
        )
    if geteilt_total:
        zeile = (f"[Befund] {geteilt_total} von {erwartet_total} Items in der geteilten Blindstelle - "
                 "weder Fallback- noch Native-Lesung sieht sie")
        if indep_liest is None:
            return f"{zeile}; kein OCR-Gate kann sie verifizieren."
        return (f"{zeile}; davon liest der unabhaengige Leser {indep_liest}, "
                f"{geteilt_total - indep_liest} sieht keine verfuegbare Lesung.")
    return (
        f"[Befund] 0 von {erwartet_total} Items in der geteilten Blindstelle - "
        "die geteilten Gewichte fuehren auf diesem Korpus zu keiner gemeinsamen Leseluecke."
    )
