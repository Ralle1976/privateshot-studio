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
- reference ownership: the reference classifier (`classifier_fuer`, the leak
  gate's fixed start) claims the measured box by the detector axis's own area
  rule (`ueberlappt`).
- items without a measured box cannot be claimed by area, so their reference
  column stays '-' (not measurable) instead of guessing.

The suite stays report-only: this column explains the blind spot, it never
converts it into a burn verdict.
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
from app_capture_gatentechnik import ENTFERNT, ueberlappt
from PIL import Image

BESETZT_NATIV = ENTFERNT
BESETZT_REFERENZ = "REDACT"
NICHT_MESSBAR = "-"


def native_diagnose(exe: Path, png: Path, json_out: Path) -> dict:
    """One --dev-diag run with a fresh heuristics file, same hygiene as the leak gate.

    The heuristics DB is per-run fresh, so no learned state leaks across scenes or
    into the numbers; `leak_check_suite` applies the same hygiene to its engine runs.
    All paths are resolved first: the engine resolves its arguments against its own
    cwd (this module's caller passes a relative `--exe`/`--ausgabe` happily), and a
    relative argument would otherwise point inside the engine's cwd - the loader
    fails with exit 4 and an empty stderr, the classic silent misdial.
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
        raise SystemExit(f"--dev-diag failed ({proc.returncode}): {proc.stderr[-600:]}")
    return json.loads(json_out.read_text(encoding="utf-8"))


def referenz_besitz(eintraege: list[dict], regionen: list[Any]) -> dict[str, str]:
    """Which items the reference detector claims, by the detector axis's area rule."""
    redact = [r for r in regionen if r.action == "REDACT"]
    besitz: dict[str, str] = {}
    for eintrag in eintraege:
        teil = eintrag.get("teil")
        if not teil:
            # No measured box: the claim cannot be checked by area, and the
            # reading cannot serve either (that is why the item is here).
            besitz[str(eintrag["text"])] = NICHT_MESSBAR
            continue
        box = [int(wert) for wert in teil]
        claimed = any(ueberlappt(r, box) for r in redact)
        besitz[str(eintrag["text"])] = BESETZT_REFERENZ if claimed else NICHT_MESSBAR
    return besitz


def nativ_besitz(eintraege: list[dict], diag: dict, png: Path, redacted: Path) -> dict[str, str]:
    """Which items the shipped engine's own regions own, proven over surviving ink.

    Judged by the native gate's `befunde` on the diag JSON and the redacted PNG
    the diag run already wrote - no second engine run, no second verdict rule.
    """
    quelle = np.asarray(Image.open(png).convert("RGB"))
    geschrieben = np.asarray(Image.open(redacted).convert("RGB"))
    return {
        str(b["text"]): str(b["zustand"])
        for b in befunde(
            eintraege,
            diag.get("tokens", []),
            diag.get("stage1_regions", []),
            quelle,
            geschrieben,
        )
    }


def ohne_lesung_besitz(items: list[dict], keine_lesung: list[str], modelle: Path | None,
                       tokens_py: list[Any] | None, diag: dict | None,
                       png: Path | None, redacted: Path | None) -> list[dict]:
    """For each item no reader accounts for: what do the detectors own without reading?

    `nativ` is the shipped engine's verdict (None without an engine binary),
    `referenz` is the reference classifier's claim (None without weights).
    """
    eintraege = [e for e in items if str(e["text"]) in set(keine_lesung)]
    if not eintraege:
        return []
    referenz: dict[str, str] | None = None
    if modelle is not None and tokens_py is not None:
        # Imported here so unit tests and the no-weights path never load the
        # ONNX stack; the cache makes repeat scenes load it once.
        from app_capture_detector_axis import classifier_fuer

        referenz = referenz_besitz(eintraege, classifier_fuer(modelle).classify(tokens_py))
    nativ: dict[str, str] | None = None
    if diag is not None and png is not None and redacted is not None:
        nativ = nativ_besitz(eintraege, diag, png, redacted)
    bericht: list[dict] = []
    for eintrag in eintraege:
        text = str(eintrag["text"])
        bericht.append({
            "text": text,
            "nativ": nativ.get(text) if nativ else None,
            "referenz": referenz.get(text) if referenz else None,
        })
    return bericht


def drucke_besitz(bericht: list[dict]) -> None:
    """One line per no-reading item, both detectors' verdicts side by side."""
    for eintrag in bericht:
        nativ = eintrag["nativ"] if eintrag["nativ"] is not None else NICHT_MESSBAR
        referenz = eintrag["referenz"] if eintrag["referenz"] is not None else NICHT_MESSBAR
        print(f"   ohne-lesung-besitz {eintrag['text']!r}: nativ={nativ} referenz={referenz}")


def besitz_zusammenfassung(berichte: list[list[dict]], exe: Path | None, modelle: Path | None) -> str:
    """The closure line: how many no-reading items are detector-owned, how many are open.

    An item counts as open only when NEITHER detector claims it - that is the
    residual exposure the reading columns alone cannot answer.
    """
    eintraege = [e for b in berichte for e in b]
    total = len(eintraege)
    if not total:
        return ""
    nativ = sum(1 for e in eintraege if e["nativ"] == BESETZT_NATIV)
    referenz = sum(1 for e in eintraege if e["referenz"] == BESETZT_REFERENZ)
    offen = [e["text"] for e in eintraege
             if e["nativ"] != BESETZT_NATIV and e["referenz"] != BESETZT_REFERENZ]
    nativ_spalte = f"{nativ}/{total}" if exe is not None else f"-/{total} (kein Binary)"
    referenz_spalte = f"{referenz}/{total}" if modelle is not None else f"-/{total} (kein Classifier)"
    zeile = (f"[Ohne-Lesung-Besitz] {total} Items ohne Lesung: nativ {nativ_spalte} "
             f"(Engine-REDACT + Tinte weg), referenz {referenz_spalte} (Referenz-Detektor); "
             f"ohne jeden Besitz: {len(offen)}")
    if offen:
        zeile += f": {offen}"
    return zeile
