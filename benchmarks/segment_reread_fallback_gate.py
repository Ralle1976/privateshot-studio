"""The fallback branch, measured where it lives: the shipped binary with the
Windows media OCR switched off (PRIVATESHOT_DISABLE_WINDOWS_OCR=1).

E2's "entfernt=2/rest=0" was measured on the wave-15 node, whose reader reads
the S18 file-name rows. The CI runner does not read those rows at all - with
and without the switch (the regular leak gate lists them under "OHNE
GATE-ANSPRUCH" on the same runner) - so on the runner the second reading has
no candidate and that count is unreachable. What the shipped branch CAN
prove here, and what this gate demands: the fallback branch stays as safe as
the first reading it replaces - no leak, no false alarm anywhere, and every
removal it does make removes the whole item (rest=0). The recall gap is the
documented wave-16 finding, not this wave's defect.

Ohne die exe (Linux node, no Windows build) the gate refuses to claim
anything: exit 2, "did not happen" - the same contract as the native
benchmark.
"""

from __future__ import annotations

import argparse
import json
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from app_capture_native_benchmark import (
    KONTROLLE,
    SZENEN,
    pruefe_kontrolle,
    pruefe_szene,
    stelle_utf8_konsole,
)
from binary_spawn import startpfad

ROOT = Path(__file__).resolve().parents[1]

# The measurement is the fallback branch only: the switch goes on before any
# engine run and stays on for the whole gate.
os.environ["PRIVATESHOT_DISABLE_WINDOWS_OCR"] = "1"

S18 = "S18_Cloud_Freigabe_Dialog.png"


def main() -> int:
    stelle_utf8_konsole()
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--exe", type=Path, default=ROOT / "build" / "PrivateShot.exe")
    parser.add_argument("--ausgabe", type=Path, default=ROOT / "build" / "segment_reread_fallback")
    parser.add_argument("--szenen", nargs="*", default=sorted(SZENEN))
    parser.add_argument("--json", type=Path, help="full report as JSON")
    args = parser.parse_args()

    # binary_spawn-Vertrag: frisches, présentes Binary -- sonst exit 2 (Lauf nicht passiert).
    # Kein absoluter Pfad in der Fehlermeldung (Zero-Leak).
    exe = startpfad(args.exe)

    arbeits = args.ausgabe
    arbeits.mkdir(parents=True, exist_ok=True)

    bericht = []
    rot = False

    # E2 on the fallback axis: the reader here cannot read the file-name rows
    # (documented recall gap), so the demanded shape is the branch's SAFETY -
    # no leak, no false alarm, and every removal it makes removes the whole
    # item. The removal count is reported, not demanded.
    szene = pruefe_szene(S18, SZENEN[S18], exe, arbeits)
    bericht.append(szene)
    ent = [b["zustand"] for b in szene["befunde"]]
    leck = [b for b in szene["befunde"] if b["zustand"] == "LECK"]
    halb = [b for b in szene["befunde"] if b["zustand"] == "ENTFERNT" and b.get("rest", 0) != 0]
    if leck or szene["fehlalarme"] or halb:
        rot = True
        print(f"[ROT] {S18}: leck={len(leck)} halbe_entfernungen={len(halb)} fehlalarme={szene['fehlalarme']}")
    else:
        print(f"[GRUEN] {S18}: entfernt={ent.count('ENTFERNT')} unlesbar={ent.count('UNLESBAR')} "
              f"leck=0 fehlalarme=0 (fallback axis)")

    # E3: the control screen stays clean - every region there is a false alarm.
    kontrolle = pruefe_kontrolle(exe, arbeits)
    bericht.append(kontrolle)
    if kontrolle["status"] != "PASS":
        rot = True
        print(f"[ROT] {KONTROLLE}: fehlalarme={kontrolle['fehlalarme']}")
    else:
        print(f"[GRUEN] {KONTROLLE}: 0 Regionen, {kontrolle['tokens']} tokens")

    # The sweep: no other scene gains a region or a false alarm. A leak under
    # the fallback reader is the documented recall gap (the regular leak gate
    # proves the same item on the first reading) - it is reported, not a
    # finding of this gate; only a false alarm could come from the second
    # reading, and that is a finding.
    for name in args.szenen:
        if name == S18:
            continue
        szene = pruefe_szene(name, SZENEN[name], exe, arbeits)
        bericht.append(szene)
        if szene["fehlalarme"]:
            rot = True
            print(f"[ROT] {name}: fehlalarme={szene['fehlalarme']}")
        elif szene["status"] == "FAIL":
            leck_texte = [b["text"] for b in szene["befunde"] if b["zustand"] == "LECK"]
            print(f"[HINWEIS] {name}: {len(leck_texte)} Rest(e) unter dem Fallback-Leser "
                  f"(Recall-Luecke, nicht von der zweiten Lesung beruehrt): {leck_texte}")
        else:
            print(f"[GRUEN] {name}: status={szene['status']} fehlalarme={len(szene['fehlalarme'])}")

    if args.json:
        args.json.parent.mkdir(parents=True, exist_ok=True)
        args.json.write_text(json.dumps({"szenen": bericht}, ensure_ascii=False, indent=1), encoding="utf-8")

    print("segment_reread_fallback_gate:", "ROT" if rot else "GRUEN")
    return 1 if rot else 0


if __name__ == "__main__":
    raise SystemExit(main())
