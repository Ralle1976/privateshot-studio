"""The printed report of the app-capture corpus gate.

`app_capture_leak_suite.py` decides and exits; this module formats. The write
axis reports one line per scene plus a summary over the second front-end's
columns (Pass II, the independent reader), the detector axis reports one
indented block per scene, and the control scene closes the run.
"""
from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from app_capture_gatentechnik import ENTFERNT, LECK, UNLESBAR, ZWEIFEL


def schreib_zeile(bericht: dict) -> str:
    """The one-line verdict of the write axis, evidence appended where it exists."""
    extras = "" if not bericht.get("leaks") else f" LEAKS: {bericht['leaks']}"
    extras += "" if not bericht.get("pixel_gate_fehler") else f" PIXEL-GATE: {bericht['pixel_gate_fehler']}"
    extras += "" if not bericht.get("indep_leaks") else f" INDEP-LEAKS: {bericht['indep_leaks']}"
    extras += "" if not bericht.get("mbert_leaks") else f" PASS-II-LEAKS: {bericht['mbert_leaks']}"
    extras += "" if not bericht.get("ungedeckt") else \
        f" OHNE GATE-ANSPRUCH (Frontend liest das Item nicht als Ganzes): {bericht['ungedeckt']}"
    return (f"[{bericht['status']}] {bericht['szene']}: erwartet={bericht['erwartet']} "
            f"lesbar_vor={bericht['gelesen_vor']} regionen={bericht['regionen']}{extras}")


def drucke_schreib_zusammenfassung(berichte: list[dict], pass2_ran: bool) -> None:
    """The write axis's cross-columns summary: coverage, Pass II, the independent reader."""
    teil = sum(1 for b in berichte if b["status"] == "PARTIAL")
    print(f"{sum(1 for b in berichte if b['status'] == 'PASS')} von {len(berichte)} Szenen voll abgedeckt"
          + (f", {teil} nur fuer die gelesenen Items bewiesen (siehe OHNE GATE-ANSPRUCH)" if teil else "")
          + ": 0 lesbare Reste nach dem Burn, RAM-Nullung verifiziert")
    if not pass2_ran:
        print("Pass II (NER) nicht gelaufen - Gewichte nicht geholt (`python scripts/fetch_models.py`).")
    pass2_funde = [(b["szene"], wort, prob) for b in berichte for wort, prob in b.get("mbert_funde", [])]
    if pass2_funde:
        print("Pass II Funde (person-aehnlich ohne Lesbar-vor-Treffer, Beleg statt Verdict):")
        for szene, wort, prob in pass2_funde:
            print(f"   {szene}: {wort!r} (per={prob})")
    indep_funde = [(b["szene"], wort) for b in berichte for wort in b.get("indep_funde", [])]
    if indep_funde:
        print("Unabhaengige Lesung liest diese ungebrannten erwarteten Formen weiterhin aus der "
              "geschriebenen Datei - Beleg fuer die Fallback-Recall-Luecke, kein Write-Path-Versagen:")
        for szene, wort in indep_funde:
            print(f"   {szene}: {wort!r}")
    if not any(b.get("indep_verfuegbar") for b in berichte):
        print("Leseunabhaengige Spalte nicht gelaufen (Schreib- und Detektor-Achse) - "
              "rapidocr-onnxruntime fehlt (`python -m pip install -r requirements-dev.txt`).")


def drucke_detektor_befund(name: str, befund: dict) -> None:
    """One indented block: what the real detector did with every item of the scene.

    The scene's name comes from the caller - the detector axis's report carries
    the verdicts, the corpus index carries the name."""
    zustaende = [b["zustand"] for b in befund["befunde"]]
    entfernt = sum(1 for z in zustaende if z == ENTFERNT)
    lecks = [b["text"] for b in befund["befunde"] if b["zustand"] == LECK]
    unlesbar = [b["text"] for b in befund["befunde"] if b["zustand"] == UNLESBAR]
    zweifel = [b["text"] for b in befund["befunde"] if b["zustand"] == ZWEIFEL]
    print(f"  [{befund['status']}] {name}: entfernt={entfernt} leck={len(lecks)} "
          f"zweifel={len(zweifel)} unlesbar={len(unlesbar)} "
          f"regionen={befund['regionen']} fehlalarme={len(befund['fehlalarme'])}")
    for b in befund["befunde"]:
        if b["zustand"] != ENTFERNT:
            lesbar = (f"  Lesbar-Rest (Frontend): "
                      f"{b['rest_lesbar']}") if b.get("rest_lesbar") else ""
            print(f"      {b['zustand']:<9} {b['text']!r}"
                  + (f"  Rest: {b['rest']}" if b.get("rest") else "")
                  + (f"  Anker: {b['anker']}" if b.get("anker") else "")
                  + (f"  Lese: {b['gelesen']}" if b.get("gelesen") else "")
                  + lesbar)
    if befund.get("indep_recall"):
        print("      (unabhaengig lesbar, vom Detektor nie beansprucht - Recall-Beleg, "
              f"kein Burn-Versagen): {befund['indep_recall']}")
    for treffer in befund["fehlalarme"]:
        print(f"      FEHLALARM {treffer!r}")
    for treffer in befund["unzugeordnet"]:
        print(f"      (keinem Item zugeordnet) {treffer!r}")


def drucke_kontrolle(kontrolle: dict, datei: str) -> None:
    """The control scene's line: every redaction there is a false alarm."""
    print(f"  [{kontrolle['status']}] {datei}: regionen={kontrolle['regionen']} "
          f"fehlalarme={len(kontrolle['fehlalarme'])}")
    for treffer in kontrolle["fehlalarme"]:
        print(f"      FEHLALARM {treffer!r}")
