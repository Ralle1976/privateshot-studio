"""The fallback branch, measured where it lives: the shipped binary with the
Windows media OCR switched off (PRIVATESHOT_DISABLE_WINDOWS_OCR=1).

The Python reference measured the S18 axis in wave 15 (entfernt=2, rest=0,
0 false alarms, no other scene gains a region) on the ONNX reference
front-end. This gate measures the same corpus against the SHIPPED binary,
so the branch the second reading was ported for is measured where it ships
(Block E of ACCEPTANCE_TESTS.md).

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

    if not args.exe.is_file():
        print(f"segment_reread_fallback_gate: keine exe unter {args.exe} - der Lauf ist nicht passiert")
        return 2
    arbeits = args.ausgabe
    arbeits.mkdir(parents=True, exist_ok=True)

    bericht = []
    rot = False

    # E2: the destroyed names come back behind the separators.
    szene = pruefe_szene(S18, SZENEN[S18], args.exe, arbeits)
    bericht.append(szene)
    ent = [b["zustand"] for b in szene["befunde"]]
    if szene["status"] != "PASS" or any(z != "ENTFERNT" for z in ent) or szene["fehlalarme"]:
        rot = True
        print(f"[ROT] {S18}: status={szene['status']} zustaende={ent} fehlalarme={szene['fehlalarme']}")
    else:
        print(f"[GRUEN] {S18}: entfernt={ent.count('ENTFERNT')} fehlalarme={len(szene['fehlalarme'])}")

    # E3: the control screen stays clean - every region there is a false alarm.
    kontrolle = pruefe_kontrolle(args.exe, arbeits)
    bericht.append(kontrolle)
    if kontrolle["status"] != "PASS":
        rot = True
        print(f"[ROT] {KONTROLLE}: fehlalarme={kontrolle['fehlalarme']}")
    else:
        print(f"[GRUEN] {KONTROLLE}: 0 Regionen, {kontrolle['tokens']} tokens")

    # The sweep: no other scene gains a region or a false alarm. The fallback
    # reader is weaker than the Windows one - UNVOLLSTAENDIG (unreadable items)
    # is not a finding, FAIL (a leak or a false alarm) is.
    for name in args.szenen:
        if name == S18:
            continue
        szene = pruefe_szene(name, SZENEN[name], args.exe, arbeits)
        bericht.append(szene)
        if szene["status"] == "FAIL" or szene["fehlalarme"]:
            rot = True
            print(f"[ROT] {name}: status={szene['status']} fehlalarme={szene['fehlalarme']}")
        else:
            print(f"[GRUEN] {name}: status={szene['status']} fehlalarme={len(szene['fehlalarme'])}")

    if args.json:
        args.json.parent.mkdir(parents=True, exist_ok=True)
        args.json.write_text(json.dumps({"szenen": bericht}, ensure_ascii=False, indent=1), encoding="utf-8")

    print("segment_reread_fallback_gate:", "ROT" if rot else "GRUEN")
    return 1 if rot else 0


if __name__ == "__main__":
    raise SystemExit(main())
