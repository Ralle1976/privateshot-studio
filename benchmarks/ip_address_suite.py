"""Opt-in IP protection layer (native C++), token level.

An IPv4/IPv6 literal is an online identifier (GDPR Art. 4(1)), but the same shape is a software
version in a build log. The layer is therefore off by default: switched off, no address is found
at all. Switched on, the literal is reported as IP_ADDRESS and redacted - also behind a label printed
without a space ("Host:198.51.100.7:443") or as the host of a URL - while version shapes, loopback
addresses and a version printed right behind a word that ends in "version" stay untouched.

The Python pipeline (src/pipeline/ip_literals.py) has no rule for version shapes and loopback
addresses: it reports them as addresses, which the parity tests allow for.

Usage:  python benchmarks/ip_address_suite.py [--exe <bench_eval.exe>]
"""
from __future__ import annotations

import json
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import binary_spawn as bsp
import phone_fixture_suite as pf

OUT = pf.ROOT / "build" / "bench_ip"
ALL_LAYERS = 63
IP_LAYER = 64

# RFC 5737 documentation addresses - the only IPv4 literals the repository may carry. The bracketed
# form is how a URL prints an IPv6 endpoint next to its port; the last rows are URLs themselves.
ADDRESSES = [
    "203.0.113.9", "192.0.2.5", "198.51.100.7", "203.0.113.9:8443", "[203.0.113.9]:443",
    "https://192.0.2.5/admin",
]
IPV6 = ["2001:db8::1", "::ffff:203.0.113.9", "[2001:db8::1]:443", "https://[2001:db8::1]:443/admin"]
# A label printed without a space in front of the literal.
GLUED = ["Host:198.51.100.7:443", "ip=[2001:db8::1]:443", "srv01:192.0.2.5:443"]
VERSIONS = ["1.2.3.4", "0.9.1.2"]
LOOPBACK = ["127.0.0.1"]
INVALID = ["999.1.1.1", "010.1.1.1", "1.2.3"]
# A version right behind a word that ends in "version": the bare quad would pass as an address.
CUED_VERSIONS = [("Version", "2.3.4.5"), ("App-Version:", "2.3.4.5"), ("Firmware-Version:", "2.4.1.0")]
GLUED_VERSIONS = ["version=5.15.0.56"]
# A server table row: the word behind the quad must not turn its address into a version.
HOST_ROWS = [("Server", "192.0.2.44", "release")]


def ip_scene() -> pf.Scene:
    s = pf.Scene("ip_layer")
    y = 30
    rows = [("Server:", lit) for lit in ADDRESSES + IPV6 + GLUED + VERSIONS + LOOPBACK + INVALID + GLUED_VERSIONS]
    for label, literal in rows + CUED_VERSIONS:
        s.put(30, y, label, "any")
        s.put(140, y, literal, "any")
        y += 26
    for label, literal, word in HOST_ROWS:
        s.put(30, y, label, "any")
        s.put(140, y, literal, "any")
        s.put(300, y, word, "any")
        y += 26
    return s


def main() -> int:
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    exe = bsp.startpfad(pf.DEFAULT_EXE, root=pf.ROOT)
    OUT.mkdir(parents=True, exist_ok=True)
    db = OUT / "ip_heuristics.json"
    db.unlink(missing_ok=True)

    s = ip_scene()
    tsv = OUT / f"{s.name}.tsv"
    s.write_tsv(tsv)
    modes = {"off": f"tok@{ALL_LAYERS}", "on": f"tok@{ALL_LAYERS | IP_LAYER}"}
    (OUT / "jobs.tsv").write_text(
        "\n".join(f"{m}\t{tsv}\t{OUT / (k + '.json')}" for k, m in modes.items()) + "\n", encoding="utf-8"
    )
    env = os.environ.copy()
    env["PRIVATESHOT_HEURISTICS_PATH"] = str(db)
    bsp.starte(exe, OUT / "jobs.tsv", env=env, bei_fehler="bench_eval", root=pf.ROOT)
    res = {k: json.loads((OUT / f"{k}.json").read_text(encoding="utf-8"))["regions"] for k in modes}

    def ip_texts(regs):
        return sorted(r["text"].strip() for r in regs if r["type"] == "IP_ADDRESS" and r["action"] == "REDACT")

    def other_types(regs):
        return sorted(r["type"] for r in regs if r["type"] != "IP_ADDRESS")

    off_ips = ip_texts(res["off"])
    on_ips = ip_texts(res["on"])
    expected = sorted(ADDRESSES + IPV6 + GLUED + [literal for _, literal, _ in HOST_ROWS])
    checks = [
        ("Ebene aus: keine IP-Adresse gefunden", off_ips == []),
        ("Ebene aus: übrige Ebenen unverändert", other_types(res["off"]) == other_types(res["on"])),
        ("Ebene an: alle IPv4-/IPv6-Literale geschwärzt", on_ips == expected),
        ("Ebene an: keine Versionsnummer als Adresse", not any(v in t for v in VERSIONS for t in on_ips)),
        ("Ebene an: Version hinter einem Wort auf -version keine Adresse",
         not any(quad in t for _, quad in CUED_VERSIONS for t in on_ips)),
        ("Ebene an: Version hinter einem angeklebten Versions-Wort keine Adresse",
         not any(v in t for v in GLUED_VERSIONS for t in on_ips)),
        ("Ebene an: kein Loopback als Adresse", not any(v in t for v in LOOPBACK for t in on_ips)),
        ("Ebene an: ungültige Literale verworfen", not any(v in t for v in INVALID for t in on_ips)),
    ]
    db.unlink(missing_ok=True)
    for name, ok in checks:
        print(f"{'OK  ' if ok else 'FAIL'} {name}")
    if on_ips != expected:
        print(f"     gefunden: {on_ips}")
        print(f"     erwartet: {expected}")
    print("-> PASS" if all(c[1] for c in checks) else "-> FAIL")
    return 0 if all(c[1] for c in checks) else 1


if __name__ == "__main__":
    raise SystemExit(main())
