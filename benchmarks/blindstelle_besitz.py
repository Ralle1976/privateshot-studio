"""Ownership, without reading, of the items no OCR reader can see.

`shared_blindspot_suite.py` quantifies the reading gap: some corpus items are
accounted for by no reader (fallback, native, independent). That finding used to
end at "no OCR gate can verify them". It does not end there: the items sit in
detector-owned territory - the shipped engine and the reference detector both
claim them by rules that do not need to read them. This module measures that
ownership with the gates' own verdict machinery, no new dialect:

- native ownership: the engine's `--dev-diag` run (its regions ARE the real
  detector's) is judged per item by `app_capture_bewertung.befunde`, with the
  surviving-ink proof over the redacted PNG that run already wrote. ENTFERNT
  means the shipped engine REDACTed over the measured box and no ink survives.
  LECK is the native gate's "not removed", and `befunde` issues it alike for ink
  standing in the written file and for a box no region reached that never
  carried ink. `tinte`, the surviving ink in px, keeps the two apart: only a
  LECK with ink measured standing is proven.
- reference ownership: the reference classifier (`classifier_fuer`, the leak
  gate's fixed start) claims the measured box by the detector axis's own area
  rule (`ueberlappt`). An area claim is not an ink proof: nothing is burned or
  re-read on this side.
- items without a measured box cannot be claimed by area, so their reference
  column stays '-' (not measurable) instead of guessing.

The closure line keeps four things apart, because they mean different things:
owned (the engine burned the box and no ink survives, or the reference detector
claims it), a native LECK with ink measured standing (named whatever the
reference says), open (the reference measured the box and claims nothing, and
the engine gave no verdict), and not measurable (no truth box, no binary, no
classifier). An item nothing measured is not an open one.

Only a LECK with ink measured standing is not report-only: no reader sees the
item, so no OCR gate can ever flag the survivor. The closure line names it and
the suite exits 1 on it. A LECK without ink is reported apart from it, as a
verdict without proof. (`app_capture_native_benchmark.py` judges the same items
over the same `befunde` and runs in CI; it fails a scene on every LECK.)

Items are keyed by text, and a scene can carry the same text twice (S19 does).
The readings are lists of texts, so "no reader sees it" is a statement about the
text; its ownership is that of its worst instance. A destroyed twin must not
hide a leaking one, a claimed one must not stand for an unclaimed one.

Without an engine binary the leak column says "not measurable" rather than 0: no
verdict was issued, so none may be counted. Everything else explains the blind
spot; it never converts it into a burn verdict.
"""
from __future__ import annotations

import json
import os
import subprocess
import sys
from pathlib import Path
from typing import Any

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import numpy as np
from app_capture_bewertung import befunde
from app_capture_gatentechnik import ENTFERNT, LECK, UNLESBAR, ZWEIFEL, ueberlappt
from PIL import Image

BESETZT_NATIV = ENTFERNT
BESETZT_REFERENZ = "REDACT"
# Measured, but no REDACT region reaches the box. Not the same as '-'.
NICHT_BEANSPRUCHT = "NEIN"
NICHT_MESSBAR = "-"

# Of one text's instances the least owned one stands for the text.
_RANG_NATIV = {ENTFERNT: 0, UNLESBAR: 1, ZWEIFEL: 2, LECK: 3}
_RANG_REFERENZ = {BESETZT_REFERENZ: 0, NICHT_MESSBAR: 1, NICHT_BEANSPRUCHT: 2}


def native_diagnose(exe: Path, png: Path, json_out: Path) -> dict:
    """One --dev-diag run with a fresh heuristics file, same hygiene as the leak gate.

    The heuristics DB is per-run fresh, so no learned state leaks across scenes or
    into the numbers; `leak_check_suite` applies the same hygiene to its engine runs.
    All paths are resolved first: the engine resolves its arguments against its own
    cwd (this module's caller passes a relative `--exe`/`--ausgabe` happily), and a
    relative argument would otherwise point inside the engine's cwd - the loader
    fails with exit 4 and an empty stderr, the classic silent misdial.

    A failed run raises. It is a measurement that did not happen, and an exit on
    its own would end the caller on whatever code it chose - the leak's, before.
    """
    exe, png, json_out = Path(exe).resolve(), Path(png).resolve(), Path(json_out).resolve()
    env = os.environ.copy()
    env["PRIVATESHOT_HEURISTICS_PATH"] = str(json_out.with_suffix(".heuristics.json"))
    redact_out = json_out.with_suffix(".redacted.png")
    proc = subprocess.run(
        [str(exe), "--dev-diag", str(png), str(json_out), "--redact-png", str(redact_out)],
        capture_output=True,
        text=True,
        cwd=str(exe.parent),
        env=env,
    )
    if proc.returncode != 0:
        raise RuntimeError(f"--dev-diag failed ({proc.returncode}): {proc.stderr[-600:]}")
    return json.loads(json_out.read_text(encoding="utf-8"))


def referenz_besitz(eintraege: list[dict], regionen: list[Any]) -> dict[str, str]:
    """Which items the reference detector claims, by the detector axis's area rule.

    Text -> the verdict over the least claimed box that text has: one claimed box
    does not stand for a twin nobody claimed.
    """
    redact = [r for r in regionen if r.action == "REDACT"]
    besitz: dict[str, str] = {}
    for eintrag in eintraege:
        text = str(eintrag["text"])
        teil = eintrag.get("teil")
        if not teil:
            # No measured box: the claim cannot be checked by area, and the
            # reading cannot serve either (that is why the item is here).
            urteil = NICHT_MESSBAR
        else:
            box = [int(wert) for wert in teil]
            urteil = BESETZT_REFERENZ if any(ueberlappt(r, box) for r in redact) else NICHT_BEANSPRUCHT
        if text not in besitz or _RANG_REFERENZ[urteil] > _RANG_REFERENZ[besitz[text]]:
            besitz[text] = urteil
    return besitz


def nativ_besitz(eintraege: list[dict], diag: dict, png: Path,
                 redacted: Path) -> dict[str, tuple[str, int | None]]:
    """Which items the shipped engine's own regions own, with the ink that proves it.

    Judged by the native gate's `befunde` on the diag JSON and the redacted PNG
    the diag run already wrote - no second engine run, no second verdict rule.
    Text -> (verdict, surviving ink in px; None where `befunde` measured none).
    Of one text's instances the worst stands for the text, a LECK with more ink
    standing being worse than one with less.
    """
    quelle = np.asarray(Image.open(png).convert("RGB"))
    geschrieben = np.asarray(Image.open(redacted).convert("RGB"))
    urteile = befunde(eintraege, diag.get("tokens", []), diag.get("stage1_regions", []),
                      quelle, geschrieben)
    # Sorted so that the worst instance is written last and stands for the text.
    urteile.sort(key=lambda b: (_RANG_NATIV.get(str(b["zustand"]), 1), b.get("rest") or 0))
    return {str(b["text"]): (str(b["zustand"]), b.get("rest")) for b in urteile}


def ohne_lesung_besitz(items: list[dict], keine_lesung: list[str], modelle: Path | None,
                       tokens_py: list[Any] | None, diag: dict | None,
                       png: Path | None, redacted: Path | None,
                       zweit_lesung: Any | None = None) -> list[dict]:
    """For each item no reader accounts for: what do the detectors own without reading?

    `nativ` is the shipped engine's verdict (None without an engine binary) and
    `tinte` the surviving ink it was proven with; `referenz` is the reference
    classifier's claim (None without weights). `zweit_lesung` is the reader the
    file-name pass asks for a second reading of a segment box - the reference
    column is measured over the same program the gates run.
    """
    eintraege = [e for e in items if str(e["text"]) in set(keine_lesung)]
    if not eintraege:
        return []
    referenz: dict[str, str] | None = None
    if modelle is not None and tokens_py is not None:
        # Imported here so unit tests and the no-weights path never load the
        # ONNX stack; the cache makes repeat scenes load it once.
        from app_capture_detector_axis import classifier_fuer

        referenz = referenz_besitz(
            eintraege, classifier_fuer(modelle).classify(tokens_py, zweit_lesung=zweit_lesung)
        )
    nativ: dict[str, tuple[str, int | None]] | None = None
    if diag is not None and png is not None and redacted is not None:
        nativ = nativ_besitz(eintraege, diag, png, redacted)
    bericht: list[dict] = []
    # One row per text: the readings are keyed by text, and a scene can carry one twice.
    for text in dict.fromkeys(str(e["text"]) for e in eintraege):
        zustand, tinte = nativ[text] if nativ else (None, None)
        bericht.append({
            "text": text,
            "nativ": zustand,
            "tinte": tinte,
            "referenz": referenz.get(text) if referenz else None,
        })
    return bericht


def drucke_besitz(bericht: list[dict]) -> None:
    """One line per no-reading item, both detectors' verdicts side by side."""
    for eintrag in bericht:
        nativ = eintrag["nativ"] if eintrag["nativ"] is not None else NICHT_MESSBAR
        tinte = eintrag["tinte"] if eintrag["tinte"] is not None else NICHT_MESSBAR
        referenz = eintrag["referenz"] if eintrag["referenz"] is not None else NICHT_MESSBAR
        print(f"   ohne-lesung-besitz {eintrag['text']!r}: nativ={nativ} tinte={tinte} referenz={referenz}")


def native_lecks(berichte: list[list[dict]]) -> list[str]:
    """No-reading items whose ink the shipped engine left standing - measured, not read.

    A LECK with no ink measured standing is not among them: `besitz_zusammenfassung`
    reports it apart, because `befunde` issues the same state for a box no region
    reached that never carried ink.
    """
    return [e["text"] for b in berichte for e in b if e["nativ"] == LECK and e["tinte"]]


def besitz_zusammenfassung(berichte: list[list[dict]], exe: Path | None, modelle: Path | None) -> str:
    """The closure line: which no-reading items are owned, which are open, which leak.

    The counts are kept apart because they mean different things. A reference
    claim does not settle a native LECK: the reference detector is not what the
    user runs, and no reader sees the item, so nothing but the engine's own burn
    can remove it. An item nothing could measure is not an open one either.
    """
    eintraege = [e for b in berichte for e in b]
    total = len(eintraege)
    if not total:
        return ""
    nativ = sum(1 for e in eintraege if e["nativ"] == BESETZT_NATIV)
    referenz = sum(1 for e in eintraege if e["referenz"] == BESETZT_REFERENZ)
    lecks = native_lecks(berichte)
    # LECK without ink: not fully covered, and nothing measured standing. A verdict
    # without proof - named, but not the finding the exit code stands for.
    ohne_tinte = [e["text"] for e in eintraege if e["nativ"] == LECK and not e["tinte"]]
    zweifel = [e["text"] for e in eintraege if e["nativ"] == ZWEIFEL]
    uebrig = [e for e in eintraege
              if e["nativ"] not in (BESETZT_NATIV, LECK, ZWEIFEL) and e["referenz"] != BESETZT_REFERENZ]
    # No truth box, no classifier: the reference side could not say no, so nothing
    # says the item is unclaimed.
    ungemessen = [e["text"] for e in uebrig if e["referenz"] != NICHT_BEANSPRUCHT]
    offen = [e["text"] for e in uebrig if e["referenz"] == NICHT_BEANSPRUCHT]
    # A column nobody filled explains nothing: "Engine-REDACT + Tinte weg" next to
    # "kein Binary" would name a verdict no engine issued.
    nativ_spalte = (f"{nativ}/{total} (Engine-REDACT + Tinte weg)" if exe is not None
                    else f"-/{total} (kein Binary)")
    referenz_spalte = (f"{referenz}/{total} (Flaechen-Claim des Referenz-Detektors, kein Tinte-Nachweis)"
                       if modelle is not None else f"-/{total} (kein Classifier)")
    zeile = (f"[Ohne-Lesung-Besitz] {total} Items ohne Lesung: nativ {nativ_spalte}, "
             f"referenz {referenz_spalte}; ohne jeden Besitz: {len(offen)}")
    if offen:
        zeile += f": {offen}"
    if ungemessen:
        zeile += f"; nicht messbar: {ungemessen}"
    if zweifel:
        zeile += f"; nur per Zweifel entfernt (Tinte weg): {zweifel}"
    if exe is None:
        # No engine ran, so no native verdict exists. "0 leaks" here would be a
        # clean bill nobody issued - the same relabelling the open/not-measurable
        # split above exists to prevent.
        zeile += "; Engine-LECK: nicht messbar (kein Binary)"
        return zeile
    zeile += f"; Engine-LECK, Tinte steht: {len(lecks)}"
    if lecks:
        zeile += f": {lecks}"
    if ohne_tinte:
        zeile += (f"; Engine-LECK ohne Tinte-Nachweis (nicht voll abgedeckt, keine stehende Tinte "
                  f"gemessen; nur Bericht): {ohne_tinte}")
    return zeile
