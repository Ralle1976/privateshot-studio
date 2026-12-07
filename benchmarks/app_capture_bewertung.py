"""The shipped engine's verdict on every ground-truth item of a corpus scene.

The native gate reads the engine's diag JSON, so its regions and tokens are
plain dicts. This module turns them into one state per ground-truth item:

  ENTFERNT - a REDACT region covers it and it is gone from the written file
  LECK     - something readable of the item survives the burn (a real leak)
  ZWEIFEL  - only a REVIEW region covers it (the app asks the user before exporting)
  UNLESBAR - the front-end reads nothing over the item, or nothing readable of the
             item survives the burn, so the gate makes no claim (never clean)

The proof is in pixels, not in an OCR re-read: a burned box is uniform, so any
stroke pixel that still differs from the fill colour carries readable detail.
"""

from __future__ import annotations

import sys
from pathlib import Path
from typing import Any, Dict, List

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from app_capture_gatentechnik import (
    ENTFERNT,
    LECK,
    UNLESBAR,
    ZWEIFEL,
    deckt,
    deckt_teil,
    item_wort_normen,
    norm,
    teil_tragende,
    traeger_einseitig,
    ueberlappt,
)
from app_capture_ink_gate import ueberlebende_ink

from src.pipeline.text_compare import (
    traeger_der_woerter,
    unerfasste_woerter,
)


def befunde(items: List[dict], tokens: List[dict], regionen: List[dict],
            source: np.ndarray, written: np.ndarray) -> List[Dict[str, Any]]:
    """One state per ground-truth item, judged by the shipped engine's own output."""
    redact = [r for r in regionen if r.get("action") == "REDACT"]
    review = [r for r in regionen if r.get("action") == "REVIEW"]
    ergebnis: List[Dict[str, Any]] = []
    for eintrag in items:
        text = str(eintrag["text"])
        teil = eintrag.get("teil")
        if teil:
            box = [int(wert) for wert in teil]
            anker = str(eintrag.get("praefix_anker", ""))
            treffer = teil_tragende(tokens, text, box[0], box[1], anker)
            if not treffer and anker:
                # The front-end could not read the word AT ALL: Windows.Media.Ocr
                # drops it when its glyphs defeat the binarisation (measured on the
                # corpus scene S16 - the API key came back as one unreadable token).
                # The anchor cannot serve as the positive control then, but the truth
                # box can: it is measured with the font metrics of the drawing engine,
                # and the destruction is proven over the surviving ink - engine
                # independent, no OCR re-measurement. A word the engine never
                # redacted leaves its ink standing and is a LECK, not a shrug.
                gedeckt = any(ueberlappt(r, box) for r in redact)
                zweifel = any(ueberlappt(r, box) for r in review)
                rest = ueberlebende_ink(source, written,
                                        {"x": box[0], "y": box[2],
                                         "w": box[1] - box[0], "h": box[3] - box[2]})
                if gedeckt and not rest:
                    zustand = ENTFERNT
                elif not gedeckt and zweifel and not rest:
                    zustand = ZWEIFEL
                else:
                    zustand = LECK
                ergebnis.append({"text": text, "zustand": zustand, "rest": rest})
                continue
            if not treffer:
                ergebnis.append({"text": text, "zustand": UNLESBAR})
                continue
            if anker:
                # Anchored: OCR token box and font-metric box are measured
                # independently - box arithmetic is not the proof standard,
                # surviving ink is.
                gedeckt = any(ueberlappt(r, box) for r in redact)
                zweifel = any(ueberlappt(r, box) for r in review)
            else:
                gedeckt = all(any(deckt(r, t) for r in redact) for t in treffer)
                zweifel = all(any(deckt(r, t) for r in review) for t in treffer)
            rest = sum(
                ueberlebende_ink(source, written,
                                 {"x": box[0], "y": box[2],
                                  "w": box[1] - box[0], "h": box[3] - box[2]})
                for t in treffer
            )
        else:
            normen = set(item_wort_normen(eintrag))
            # A token that is a MERGE of the item's words carries them all: the
            # recogniser merged two groups ("8765 4321" was read as "87654321").
            trager = {
                form
                for formen in traeger_der_woerter(normen, [norm(t["text"]) for t in tokens]).values()
                for form in formen
            }
            treffer = [t for t in tokens if norm(t["text"]) in trager]
            if not treffer:
                ergebnis.append({"text": text, "zustand": UNLESBAR})
                continue
            gelesen = [norm(t["text"]) for t in tokens]
            fehlend = unerfasste_woerter(item_wort_normen(eintrag), gelesen)
            if fehlend:
                # A word of the item the front-end did not read: the item is only
                # partly removed, and an item the gate cannot prove is never
                # counted as clean.
                ergebnis.append({"text": text, "zustand": UNLESBAR,
                                 "gelesen": [t["text"] for t in treffer],
                                 "nicht_gelesen": fehlend})
                continue
            gedeckt = all(any(deckt(r, t) for r in redact) for t in treffer)
            zweifel = all(any(deckt(r, t) for r in review) for t in treffer)
            rest = sum(
                ueberlebende_ink(source, written,
                                 {"x": t["x"], "y": t["y"], "w": t["w"], "h": t["h"]})
                for t in treffer
            )
        if gedeckt and not rest:
            zustand = ENTFERNT
        elif not gedeckt and zweifel and not rest:
            zustand = ZWEIFEL
        else:
            zustand = LECK
        ergebnis.append({"text": text, "zustand": zustand, "rest": rest})
    return ergebnis


def fehlalarme(bleibt_lesbar: List[dict], tokens: List[dict], regionen: List[dict]) -> List[str]:
    """Redactions that cover a string the corpus says has to stay readable."""
    treffer: List[str] = []
    for eintrag in bleibt_lesbar:
        teil = eintrag.get("teil")
        if teil:
            box = [int(wert) for wert in teil]
            for r in regionen:
                if r.get("action") in ("REDACT", "REVIEW") and deckt_teil(r, box):
                    treffer.append(f"{r.get('text')!r} deckt {eintrag['text']!r}")
            continue
        for t in tokens:
            if not traeger_einseitig(t, str(eintrag["text"])):
                continue
            for r in regionen:
                if r.get("action") in ("REDACT", "REVIEW") and deckt(r, t):
                    treffer.append(f"{r.get('text')!r} deckt {eintrag['text']!r}")
    return treffer
