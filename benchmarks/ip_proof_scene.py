"""Image proof of the opt-in IP protection layer: does every printed address reach the layer?

The token suites (ip_address_suite.py, tests/test_native_ip_address.py) hand the engine whole
tokens. A picture is harder: the text recognition cuts '192.0.2.5(Preferred)' into '192.', '@.',
'2' and '.5(Preferred)', reads a slashed zero as '@', or reads nothing behind '> ssh'. The sheet
of ip_proof_korpus.py (18 addresses, 5 decoys) runs through the layer at 1x and at 2x, and per
picture this counts:

- which occurrences the layer reached (an IP_ADDRESS region lying over every digit),
- what survives the export: as pixels (the share of the occurrence's ink left as it was) and as
  a reading of the product's own recognition of the exported picture,
- and that the decoys (versions, loopback, a numbered list) stay untouched with the layer on.

The front-end reader of the Studio gate is not used here: it reads no digit of this font.

The addresses run through the layer twice: with the picture handed over (img@) and the way the
product calls (imgtok@: the picture is recognised, and its tokens are classified right after that
without the picture). The export burns what the product's call produces, and the same tokens are
classified once more without a picture - the refresh of the editor - and must give the same redactions.

Usage:  python benchmarks/ip_proof_scene.py [--exe <bench_eval.exe>] [--scales 1 2] [--tokens] [--json <file>]
"""
from __future__ import annotations

import argparse
import json
import os
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import binary_spawn as bsp
import numpy as np
import phone_fixture_suite as pf
from ip_proof_korpus import adressen_im, zeichne
from PIL import Image

ALL_LAYERS = 63
IP_LAYER = 64
OUT = pf.ROOT / "build" / "ip_proof"
DECKUNG = 0.95   # share of an occurrence's width an IP_ADDRESS region has to lie over
GLEICH = 0.02    # share of an occurrence's ink pixels that may survive the export


def ip_regionen(bericht: dict) -> list[dict]:
    return [r for r in bericht["regions"] if r["type"] == "IP_ADDRESS" and r["action"] == "REDACT"]


def deckung(regionen: list[dict], kasten: tuple[int, int, int, int]) -> float:
    """How much of the box's width the regions lying over its line cover."""
    x0, y0, x1, y1 = kasten
    spalten = sorted((max(x0, r["x"]), min(x1, r["x"] + r["w"])) for r in regionen if r["y"] < y1 and r["y"] + r["h"] > y0)
    gedeckt, bis = 0, x0
    for a, b in spalten:
        if b > bis:
            gedeckt += b - max(a, bis)
            bis = b
    return gedeckt / max(1, x1 - x0)


def pixel_gleich(quelle: np.ndarray, export: np.ndarray, kaesten: list[tuple[int, int, int, int]]) -> float:
    """Share of the boxes' pixels the export left as they were."""
    gleich, alles = 0, 0
    for x0, y0, x1, y1 in kaesten:
        a, b = quelle[y0:y1, x0:x1], export[y0:y1, x0:x1]
        gleich += int(np.all(a == b, axis=2).sum())
        alles += a.shape[0] * a.shape[1]
    return gleich / max(1, alles)


def linientokens(tokens: list, kaesten: list[tuple[int, int, int, int]]) -> list:
    """What the recognition read over the boxes' lines, left to right: text, x, y, w, h, line, gap.

    The gap is the distance to the right edge of the previous token of the same recognition line -
    in a monospaced font a space is far wider than the gap inside one word.
    """
    treffer = sorted((t for t in tokens if any(t[1] < k[3] and t[1] + t[3] > k[1] for k in kaesten)), key=lambda t: t[0])
    ausgabe = []
    for t in treffer:
        rechts = [u[0] + u[2] for u in treffer if u is not t and u[4] == t[4] and u[0] + u[2] <= t[0]]
        ausgabe.append([t[6], t[0], t[1], t[2], t[3], t[4], t[0] - max(rechts) if rechts else -1])
    return ausgabe


def gelesen(tokens: list, kaesten: list[tuple[int, int, int, int]]) -> list[str]:
    """The address shapes a reading prints over the boxes, its pieces joined as they stand."""
    return adressen_im("".join(t[0] for t in linientokens(tokens, kaesten)), False)


def messe(exe: Path, massstab: int) -> dict:
    bild, eintraege = zeichne(massstab)
    png = OUT / f"ip_beweis_{massstab}x.png"
    bild.save(png)
    aus, an, produkt, exp, lesung = (OUT / f"{massstab}x_{n}" for n in
                                     ("aus.json", "an.json", "produkt.json", "export.png", "export_lesung.json"))
    db = OUT / f"{massstab}x_heuristics.json"
    db.unlink(missing_ok=True)
    env = {**os.environ, "PRIVATESHOT_HEURISTICS_PATH": str(db)}
    dauer = {}
    for name, modus, maske, ziel in (("aus", "img@", ALL_LAYERS, aus), ("an", "img@", ALL_LAYERS | IP_LAYER, an),
                                     ("produkt", "imgtok@", ALL_LAYERS | IP_LAYER, produkt)):
        jobs = OUT / f"{massstab}x_jobs_{name}.tsv"
        jobs.write_text(f"{modus}{maske}\t{png}\t{ziel}\n", encoding="utf-8")
        start = time.perf_counter()
        bsp.starte(exe, jobs, env=env, bei_fehler=f"IP-Bildbeweis ({name})", root=pf.ROOT)
        dauer[name] = round(time.perf_counter() - start, 2)
    bericht_aus, bericht_an, bericht_produkt = (json.loads(p.read_text(encoding="utf-8")) for p in (aus, an, produkt))
    # The export burns what the product burns with the layer on: every REDACT region of its own call, blackout.
    # Its picture is read once more without the layer: what the recognition still prints there.
    Path(f"{exp}.regions").write_text("".join(
        f"{r['x']} {r['y']} {r['w']} {r['h']} {r['data_type']} BLACKOUT\n"
        for r in bericht_produkt["regions"] if r["action"] == "REDACT"), encoding="utf-8")
    jobs = OUT / f"{massstab}x_export_jobs.tsv"
    jobs.write_text(f"export\t{png}\t{exp}\nimg\t{exp}\t{lesung}\n", encoding="utf-8")
    bsp.starte(exe, jobs, env=env, bei_fehler="IP-Bildbeweis-Export", root=pf.ROOT)
    export_bericht = json.loads(Path(f"{exp}.json").read_text(encoding="utf-8"))
    with Image.open(png) as q, Image.open(exp) as e:
        quelle, export = np.array(q.convert("RGB")), np.array(e.convert("RGB"))
    if quelle.shape != export.shape:
        raise SystemExit(f"[MESSFEHLER] export {export.shape} != source {quelle.shape}: pixels cannot be compared")

    regionen, regionen_aus = ip_regionen(bericht_produkt), ip_regionen(bericht_aus)
    regionen_bild = ip_regionen(bericht_an)
    for eintrag in eintraege:
        kaesten = eintrag["kaesten"]
        eintrag["deckung"] = round(min(deckung(regionen, k) for k in kaesten), 3)
        eintrag["erreicht"] = eintrag["deckung"] >= DECKUNG
        eintrag["gleich"] = round(pixel_gleich(quelle, export, kaesten), 4)
        eintrag["gelesen_vor"] = gelesen(bericht_an["tokens"], kaesten)
        eintrag["gelesen_nach"] = gelesen(json.loads(lesung.read_text(encoding="utf-8"))["tokens"], kaesten)

    adressen = [e for e in eintraege if e["art"] == "adresse"]
    dekos = [e for e in eintraege if e["art"] == "deko"]
    nicht_erreicht_bild = [e["id"] for e in adressen if min(deckung(regionen_bild, k) for k in e["kaesten"]) < DECKUNG]
    auffrischung = bericht_produkt.get("refresh") or {}
    tokens = sorted(bericht_produkt["tokens"], key=lambda t: t[0])
    fremde_aus = [r for r in bericht_aus["regions"] if r["action"] == "REDACT"]
    return {
        "massstab": massstab, "png": png.name, "tokens": len(tokens), "dauer_s": dauer,
        "ip_regionen_aus": len(regionen_aus), "ip_regionen_an": len(regionen), "ip_regionen_bild": len(regionen_bild),
        "andere_regionen_an": len([r for r in bericht_produkt["regions"] if r["action"] == "REDACT" and r["type"] != "IP_ADDRESS"]),
        "erreicht_bild": len(adressen) - len(nicht_erreicht_bild), "nicht_erreicht_bild": nicht_erreicht_bild,
        "auffrischung_gleich": auffrischung.get("same"), "ip_regionen_auffrischung": auffrischung.get("ip_regions"),
        "fremd_ueber_adressen_aus": [e["id"] for e in adressen if any(deckung(fremde_aus, k) > 0 for k in e["kaesten"])],
        "erreicht": len([e for e in adressen if e["erreicht"]]), "adressen": len(adressen),
        "nicht_erreicht": [e["id"] for e in adressen if not e["erreicht"]],
        "verbrannt": len([e for e in adressen if e["gleich"] < GLEICH]),
        "lesbar_nach": [e["id"] for e in adressen if e["gelesen_nach"]],
        "leser_blind": [e["id"] for e in adressen if not e["gelesen_vor"]],
        "deko_von_ip": [e["id"] for e in dekos if any(deckung(regionen, k) > 0 for k in e["kaesten"])],
        "deko_verbrannt": [e["id"] for e in dekos if e["gleich"] < 1.0 - GLEICH],
        "export_boxen": len(export_bericht["boxes"]),
        "export_nicht_verifiziert": [[b["x"], b["y"], b["w"], b["h"], b["style"], b["why"]] for b in export_bericht["boxes"] if not b["verify"]],
        "eintraege": eintraege, "zeilen_tokens": {e["id"]: linientokens(tokens, e["kaesten"]) for e in eintraege},
    }


def main() -> int:
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except AttributeError:
        pass
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--exe", type=Path, default=pf.DEFAULT_EXE)
    parser.add_argument("--scales", nargs="*", type=int, default=[1, 2])
    parser.add_argument("--tokens", action="store_true", help="print what the recognition read per line")
    parser.add_argument("--json", type=Path)
    args = parser.parse_args()
    exe = bsp.startpfad(args.exe, root=pf.ROOT)
    OUT.mkdir(parents=True, exist_ok=True)

    bericht = {"laeufe": []}
    for massstab in args.scales:
        lauf = messe(exe, massstab)
        bericht["laeufe"].append(lauf)
        print(f"--- {massstab}x: {lauf['tokens']} Token | Ebene aus: {lauf['ip_regionen_aus']} IP-Region, "
              f"fremd ueber Adressen: {lauf['fremd_ueber_adressen_aus'] or 'keine'} | Produkt (imgtok@): {lauf['ip_regionen_an']} "
              f"IP-Region, {lauf['andere_regionen_an']} anderer Typ | Dauer aus/an/produkt: {lauf['dauer_s']['aus']}/"
              f"{lauf['dauer_s']['an']}/{lauf['dauer_s']['produkt']} s")
        print(f"    erreicht: {lauf['erreicht']}/{lauf['adressen']}   im Export verbrannt: {lauf['verbrannt']}/{lauf['adressen']}"
              f"   nach dem Export noch adressenfoermig lesbar: {lauf['lesbar_nach'] or 'keines'}"
              f"   im Original von der Erkennung nicht als Adresse gelesen: {lauf['leser_blind'] or 'keines'}")
        print(f"    Bild uebergeben (img@): {lauf['erreicht_bild']}/{lauf['adressen']}, nicht erreicht: {lauf['nicht_erreicht_bild'] or 'keines'}"
              f"   Auffrischung ohne Bild: {lauf['ip_regionen_auffrischung']} IP-Regionen, "
              f"{'die gleichen Boxen' if lauf['auffrischung_gleich'] else 'ANDERE BOXEN'}")
        print(f"    Koefer unter einer IP-Region: {lauf['deko_von_ip'] or 'keiner'}   Koefer verbrannt: "
              f"{lauf['deko_verbrannt'] or 'keiner'}   Export: {lauf['export_boxen']} Boxen, "
              f"{len(lauf['export_nicht_verifiziert'])} nicht verifiziert")
        for e in lauf["eintraege"]:
            print(f"    {e['art']:7} {e['id']:11} {e['text']:28} erreicht={e['erreicht']!s:5} gleich={e['gleich']:.3f}"
                  f"  vor={e['gelesen_vor']} nach={e['gelesen_nach']}")
            if args.tokens:
                print("             " + " ".join(
                    f"{text!r}[x={x} y={y} w={w} h={h} l={line} luecke={luecke}]"
                    for text, x, y, w, h, line, luecke in lauf["zeilen_tokens"][e["id"]]))
    if args.json:
        args.json.parent.mkdir(parents=True, exist_ok=True)
        args.json.write_text(json.dumps(bericht, ensure_ascii=False, indent=1), encoding="utf-8")
    fehler = [lauf["massstab"] for lauf in bericht["laeufe"]
              if lauf["ip_regionen_aus"] or lauf["deko_von_ip"] or not lauf["auffrischung_gleich"]]
    print("-> " + (f"FEHLER (die ausgeschaltete Ebene meldet eine Adresse, ein Koefer steht unter einer IP-Region, "
                   f"oder die Auffrischung ohne Bild aendert die Boxen): {fehler}"
                   if fehler else "PASS (Werkdefault und Koeder sauber)"))
    return 1 if fehler else 0


if __name__ == "__main__":
    raise SystemExit(main())
