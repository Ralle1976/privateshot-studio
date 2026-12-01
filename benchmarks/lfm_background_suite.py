"""Background deep scan inside the real main window (`PrivateShot.exe --test-lfm-background`), real LFM-3 model.

The exe opens its normal window, loads a synthetic screenshot the way an accepted capture does and then plays
this script against the live message loop (isolated heuristics file, nothing from %APPDATA% is touched):

  1. right after the capture the open numbers are yellow doubts and the scan is running in the background
  2. a toolbar action issued while the scan runs goes through (nothing is blocked)
  3. a second capture arrives while the first scan is still running: the first is cancelled and its result
     discarded, the second scan runs to the end
  4. the surviving scan turns the doubts red (phone) or green (not a phone)

Usage:  python benchmarks/lfm_background_suite.py [--exe <PrivateShot.exe>]   (exit 2 = scan did not run)
"""
from __future__ import annotations

import json
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import lfm_number_deepscan_suite as ln  # noqa: E402

MAX_APPLIED_SCAN_S = 30.0


def main() -> int:
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    exe = Path(sys.argv[sys.argv.index("--exe") + 1]) if "--exe" in sys.argv else ln.DEFAULT_EXE
    if not exe.exists():
        raise SystemExit(f"{exe} fehlt")
    ln.OUT.mkdir(parents=True, exist_ok=True)
    png, js = ln.OUT / "numbers.png", ln.OUT / "background.json"
    ln.render(png)
    js.unlink(missing_ok=True)
    subprocess.run([str(exe.resolve()), "--test-lfm-background", str(png), str(js)], cwd=str(exe.resolve().parent), check=False)
    if not js.exists():
        print("Kein Ergebnis geschrieben")
        return 2
    r = json.loads(js.read_text(encoding="utf-8"))
    by_text = {x["text"]: x for x in r["regions"]}
    red = [p for p in ln.PHONES if by_text.get(p, {}).get("action") == "REDACT"]
    wrong_red = [p for p in ln.NOT_PHONES if by_text.get(p, {}).get("action") == "REDACT"]
    checks = [
        ("Scan läuft direkt nach der Aufnahme", r["scanning_right_after_capture"]),
        ("Zweifelsfälle sofort gelb", r["yellow_doubts_at_start"] >= 3),
        ("Aktion während des Scans geht durch", r["action_went_through_during_scan"]),
        ("Zweite Aufnahme: erster Scan abgebrochen", r["first_scan_cancel_requested"] and r["second_capture_queued"]),
        ("Zwei Scans beendet, einer verworfen", r["scans_finished"] == 2 and r["scans_discarded"] == 1),
        ("Kein Zeitüberlauf", not r["timed_out"]),
        (f"Gültiger Scan unter {MAX_APPLIED_SCAN_S:.0f} s", 0 < r["last_lfm_ms"] / 1000 <= MAX_APPLIED_SCAN_S),
        ("Mindestens 2 von 3 Telefonnummern rot", len(red) >= 2),
        ("Keine Nicht-Telefonnummer rot", not wrong_red),
    ]
    for name, ok in checks:
        print(f"{'OK  ' if ok else 'FAIL'} {name}")
    print(f"     gelb am Anfang: {r['yellow_doubts_at_start']}, rot am Ende: {len(red)}/{len(ln.PHONES)}, "
          f"gültiger Scan: {r['last_lfm_ms'] / 1000:.1f} s, gesamt: {r['total_seconds']:.1f} s")
    ok = all(c[1] for c in checks)
    print("-> PASS" if ok else "-> FAIL")
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
