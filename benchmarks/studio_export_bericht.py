"""What the Studio-export leak gate prints: one headline per scene, the evidence indented.

A scene report is judged by its status and understood by its lines: which reader
still read what inside which export, which pixel rule broke, what lies readable
beside every box. Everything that keeps a scene from PASS is printed with it, so
nobody has to open the JSON to learn why.
"""
from __future__ import annotations


def drucke_szene(bericht: dict) -> None:
    print(f"[{bericht['status']}] {bericht['szene']}: items={bericht['items']} ohne_kasten={len(bericht['ohne_kasten'])} "
          f"({bericht['dauer_s']} s)")
    for e in bericht["exporte"]:
        spalten = " | ".join(
            f"{name}: gelesen={len(b['gelesen'])} ueberlebt={len(b['ueberlebt'])} verschmiert={len(b['verschmiert'])}"
            + (f" ({b['ausschnitte']} Ausschnitte)" if b["ausschnitte"] else "")
            for name, b in e["leser"].items())
        print(f"   {e['job']:<17} boxen={e['boxen']:<3} pixel={len(e['pixel'])} "
              f"native={sum(e['native_verify'])}/{e['boxen']}  {spalten}")
        for text in e["pixel"]:
            print(f"      PIXEL: {text}")
        if e["native_warum"]:
            print(f"      (nativ nicht bestaetigt: {e['native_warum']})")
        if e["restamplitude"]:
            print(f"      (BLUR: Restamplitude {min(e['restamplitude'])}-{max(e['restamplitude'])} % der Grauwert-Spanne "
                  "der Quelle je Kasten - gemessen, kein Urteil)")
        for name, b in e["leser"].items():
            for zeile in b["ueberlebt"]:
                print(f"      LECK [{name}] {zeile!r}")
            for zeile in b["verschmiert"]:
                print(f"      VERSCHMIERT [{name}] {zeile!r}")
            for zeile in b["gestreckt"]:
                print(f"      LECK [{name}, gestreckt] {zeile!r} - erst in der 3x-Kopie mit gestreckter "
                      "Grauwert-Spanne zu lesen")
        for name, text, zeile in e["ohne_kasten_gelesen"]:
            print(f"      (ausserhalb jedes Kastens noch zu lesen [{name}] {zeile!r} - "
                  f"aehnelt dem Item ohne Kasten {text!r}; ein Befund, kein Leck)")
    for text in bericht["negativ_pixel"]:
        print(f"   KONTROLLE PIXEL: {text}")
    if bericht["ohne_kasten"]:
        print(f"   (kein Kasten, nicht gebrannt: {bericht['ohne_kasten']})")
    if bericht["indirekt_geortet"]:
        print(f"   (nur ueber eine andere Zeile geortet, keine Lesung der eigenen: {bericht['indirekt_geortet']})")
    for name, text, zeile in bericht["daneben"]:
        print(f"   (ausserhalb jedes Kastens zu lesen [{name}] {zeile!r} - liest sich wie das Item {text!r}, "
              "und kein Kasten deckt diese Zeile: ein Befund ueber die Kasten, kein Leck in einer Box)")
    if bericht["ungelesen"]:
        print(f"   (vom unabhaengigen Leser nie gelesen: {bericht['ungelesen']})")
