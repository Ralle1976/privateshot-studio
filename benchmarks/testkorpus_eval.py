"""Runs the engine over Testkorpus/ and reports, per file and type, what was found, missed or wrongly marked.

Headless: PDF pages and mail text are rasterised the way the file guard does it, every page goes through
build/bench/bench_eval.exe (Windows text recognition + rules + NER, without any learning memory) and the red
and yellow boxes are compared with ERWARTET.json. Every occurrence of an expected item is checked on its own:
an item only counts as found when all its occurrences are boxed. The web page, the .msg and the Office files
are not part of the automatic report; the learning pages (`_Lernen_`) are only listed, because their lower-case
names are meant to be recognised after the learning test by hand.
Usage: python benchmarks/testkorpus_eval.py [--max-seiten 12] [--exe build/bench/bench_eval_alt.exe]
"""
from __future__ import annotations

import argparse
import json
import sys
import time
import unicodedata
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from benchmarks.testkorpus.seiten import Seite, engine_bereit, engine_laufen, seiten_sammeln  # noqa: E402

VORNAME = "SAFE_FIRST_NAME_ONLY"
STAERKE = {"REDACT": 0, "REVIEW": 1, "SAFE": 2}  # a token in several boxes takes the strongest one
# outcome of one occurrence, from best to worst
RANG = {"rot": 0, "gelb": 1, "grün": 2, "nicht markiert": 3, "nicht gelesen": 4}
# words a box may include without being a false alarm: salutations and greetings around a name
NEUTRAL = {"herr", "herrn", "frau", "dr", "med", "prof", "hallo", "liebe", "lieber", "sehr", "geehrte", "geehrter", "damen", "herren"}
LERNSEITE = "_Lernen_"  # file name part of the pages that only the learning test (by hand) can recognise
UMSCHRIFT = str.maketrans({"ß": "ss", "ø": "o", "æ": "ae", "œ": "oe", "ł": "l", "đ": "d", "ı": "i"})


def normalisieren(s: str) -> str:
    """Lower case, diacritics folded, only letters and digits: what the box has to show regardless of OCR quirks."""
    s = unicodedata.normalize("NFKD", s.translate(UMSCHRIFT).lower())
    return "".join(c for c in s if c.isalnum())


def ein_zeichen_falsch(a: str, b: str) -> bool:
    """True when a and b differ by at most one inserted, deleted or changed character."""
    if abs(len(a) - len(b)) > 1:
        return False
    if len(a) == len(b):
        return sum(x != y for x, y in zip(a, b)) <= 1
    kurz, lang = (a, b) if len(a) < len(b) else (b, a)
    for i in range(len(kurz)):
        if kurz[i] != lang[i]:
            return kurz[i:] == lang[i + 1:]
    return True


def abweichung(a: str, b: str, grenze: int = 2) -> int:
    """Edit distance between a and b, cut off at grenze + 1 (only small misreads are of interest here)."""
    if abs(len(a) - len(b)) > grenze:
        return grenze + 1
    vorher = list(range(len(b) + 1))
    for i, ca in enumerate(a, 1):
        aktuell = [i]
        for j, cb in enumerate(b, 1):
            aktuell.append(min(vorher[j] + 1, aktuell[j - 1] + 1, vorher[j - 1] + (ca != cb)))
        if min(aktuell) > grenze:
            return grenze + 1
        vorher = aktuell
    return vorher[-1]


def nahe(w: str, soll_worte: set[str]) -> bool:
    """Is the box word an expected word, allowing one misread character (two for long words)?"""
    return any(len(s) >= 5 and ein_zeichen_falsch(w, s) or len(s) >= 9 and abweichung(w, s) <= 2 for s in soll_worte)


def seite_pruefen(ergebnis: dict, datei: str, soll_worte: set[str], soll_texte: dict) -> dict:
    """Everything one page contributes: action per OCR token, red/yellow text, false alarms."""
    tokens = ergebnis["tokens"]
    aktion: dict[int, str] = {}
    for r in ergebnis["regions"]:
        for tid in r["tok"]:
            if tid not in aktion or STAERKE[r["action"]] < STAERKE[aktion[tid]]:
                aktion[tid] = r["action"]
    ocr = "".join(normalisieren(t[6]) for t in tokens)
    rot_texte = [normalisieren(r["text"]) for r in ergebnis["regions"] if r["action"] == "REDACT"]
    gelb_texte = [normalisieren(r["text"]) for r in ergebnis["regions"] if r["action"] == "REVIEW"]
    rot, gelb = "".join(rot_texte), "".join(gelb_texte)
    fehler = []
    for r in ergebnis["regions"]:
        if r["action"] not in ("REDACT", "REVIEW"):
            continue
        kasten = normalisieren(r["text"])
        # a box that also covers one of the expected items simply reaches further than needed; a box that covers
        # most of an expected item is a partial hit of a number the recogniser did not read completely
        if any(len(s) >= 6 and (s in kasten or (len(kasten) >= 8 and kasten in s)) for s in soll_texte.get(datei, ())):
            continue
        frei = [w for w in (normalisieren(x) for x in r["text"].split())
                if len(w) >= 3 and w not in NEUTRAL and w not in soll_worte and not nahe(w, soll_worte)]
        if frei:
            fehler.append(r["text"])
    return {"tokens": tokens, "aktion": aktion, "rot": rot, "gelb": gelb, "rot_texte": rot_texte, "gelb_texte": gelb_texte,
            "ocr": ocr, "fehler": fehler}


def vorkommen(worte: list[str], tokens: list) -> list[list[int]]:
    """Token positions of every place where the item's words stand in order on one line
    (one other token may sit between two words, as a form label does)."""
    funde = []
    for start, t in enumerate(tokens):
        if normalisieren(t[6]) != worte[0]:
            continue
        positionen, pos, komplett = [start], start + 1, True
        for w in worte[1:]:
            kandidat = next((k for k in (pos, pos + 1) if k < len(tokens) and tokens[k][4] == t[4] and normalisieren(tokens[k][6]) == w), None)
            if kandidat is None:
                komplett = False
                break
            positionen.append(kandidat)
            pos = kandidat + 1
        if komplett:
            funde.append(positionen)
    return funde


def zustand_vorkommen(aktion: dict[int, str], positionen: list[int], typ: str) -> str:
    stufen = [aktion.get(tid) for tid in positionen]
    if all(s == "REDACT" for s in stufen):
        return "rot"
    if all(s in ("REDACT", "REVIEW") for s in stufen):
        return "gelb"
    if typ == VORNAME and any(s == "SAFE" for s in stufen):
        return "grün"
    return "nicht markiert"


def auswerten(seiten: list[Seite], ergebnisse: list[dict], erwartungen: dict) -> dict:
    """Per item: the state of every occurrence over all pages of its file. Per file: false alarms."""
    soll_worte = {d: {w for e in eintraege for w in (normalisieren(x) for x in e["text"].split()) if w}
                  for d, eintraege in erwartungen.items()}
    soll_texte = {d: tuple(normalisieren(e["text"]) for e in eintraege if not e.get("wird_nicht_gelesen")) for d, eintraege in erwartungen.items()}
    zustand: dict[tuple, dict[str, int]] = {}   # (file, item) -> how many occurrences per state
    ersatz: dict[tuple, str] = {}               # (file, item) -> best box-text state when no occurrence was matched
    fehler: dict[str, list[str]] = {}
    for seite, ergebnis in zip(seiten, ergebnisse):
        if LERNSEITE in seite.datei:
            continue  # without the learning memory these names are meant to stay unrecognised
        pruefung = seite_pruefen(ergebnis, seite.datei, soll_worte.get(seite.datei, set()), soll_texte)
        fehler.setdefault(seite.datei, []).extend(pruefung["fehler"])
        for n, eintrag in enumerate(erwartungen.get(seite.datei, [])):
            if eintrag.get("wird_nicht_gelesen"):
                continue
            norm = normalisieren(eintrag["text"])
            funde = vorkommen([normalisieren(w) for w in eintrag["text"].split()], pruefung["tokens"])
            if funde:
                stufen = [zustand_vorkommen(pruefung["aktion"], p, eintrag["typ"]) for p in funde]
                zaehler = zustand.setdefault((seite.datei, n), {})
            else:  # the recogniser split or merged the words differently: fall back to the box text of this page
                if norm in pruefung["rot"]:
                    stufen = ["rot"]
                elif norm in pruefung["gelb"]:
                    stufen = ["gelb"]
                elif any(len(t) >= 8 and abweichung(norm, t) <= 2 for t in pruefung["rot_texte"]):
                    stufen = ["rot"]  # boxed, although the recogniser misread up to two characters
                elif any(len(t) >= 8 and t in norm and len(t) * 10 >= len(norm) * 7 for t in pruefung["rot_texte"]):
                    stufen = ["rot"]  # at least 70 % of the item boxed: the rest was not readable
                elif norm in pruefung["ocr"]:
                    stufen = ["nicht markiert"]
                else:
                    stufen = ["nicht gelesen"]
                zaehler = {}
            for stufe in stufen:
                zaehler[stufe] = zaehler.get(stufe, 0) + 1
            if not funde:  # a multi-page file: only the page that shows the item decides
                schluessel = (seite.datei, n)
                ersatz[schluessel] = min((ersatz.get(schluessel, "nicht gelesen"), stufen[0]), key=lambda s: RANG[s])
    for schluessel, stufe in ersatz.items():
        if schluessel not in zustand:
            zustand[schluessel] = {stufe: 1}
    return {"zustand": zustand, "fehler": fehler}


def bericht(seiten: list[Seite], erwartungen: dict, bewertung: dict, max_seiten: int) -> str:
    zustand, fehler = bewertung["zustand"], bewertung["fehler"]
    ergebnis: dict[str, list] = {}   # file -> [(item, worst state, states of all occurrences)]
    for (datei, n), zaehler in sorted(zustand.items()):
        eintrag = erwartungen[datei][n]
        ergebnis.setdefault(datei, []).append((eintrag, max(zaehler, key=lambda s: RANG[s]), zaehler))
    typen: dict[str, dict[str, int]] = {}
    for eintraege in ergebnis.values():
        for eintrag, schlechtester, _ in eintraege:
            zaehler = typen.setdefault(eintrag["typ"], {})
            zaehler[schlechtester] = zaehler.get(schlechtester, 0) + 1
    seitenzahl = {d: len({s.nr for s in seiten if s.datei == d}) for d in ergebnis}
    gesamt = sum(sum(z.values()) for z in typen.values())
    vorkommen_gesamt = sum(sum(z.values()) for z in zustand.values())
    vorkommen_rot = sum(z.get("rot", 0) for z in zustand.values())
    fehler_gesamt = sum(len(v) for v in fehler.values())

    z = [f"# Testkorpus-Bericht ({time.strftime('%d.%m.%Y %H:%M')})", "",
         "Engine: `build/bench/bench_eval.exe` (Windows-Texterkennung + Regeln + NER, ohne Lernspeicher und ohne Tiefenscan). ",
         f"{sum(LERNSEITE not in s.datei for s in seiten)} ausgewertete Seiten, {gesamt} erwartete Funde in {vorkommen_gesamt} Vorkommen. Je PDF höchstens {max_seiten} Seiten.", "",
         f"**Rot: {vorkommen_rot} von {vorkommen_gesamt} Vorkommen ({100 * vorkommen_rot / max(1, vorkommen_gesamt):.0f} %). "
         f"Nicht rot: {vorkommen_gesamt - vorkommen_rot}. Fehlalarme: {fehler_gesamt} Kästen ohne erwarteten Inhalt.**", "",
         "Ein Fund zählt nur dann als gefunden, wenn alle seine Vorkommen rot sind. Ein gelber Kasten ist ein Prüfkasten, "
         "grün (nur Vornamen) hebt absichtlich nicht ab, nicht markiert heißt erkannt, aber gar nicht eingepackt, "
         "nicht gelesen heißt die Texterkennung hat die Wörter anders gelesen.", "",
         "## Gesamtergebnis je Typ (Fund = alle Vorkommen)", "", "| Typ | erwartet | rot | gelb | grün | nicht markiert | nicht gelesen |", "|---|---:|---:|---:|---:|---:|---:|"]
    for typ in sorted(typen):
        z.append(f"| {typ} | {sum(typen[typ].values())} | {typen[typ].get('rot', 0)} | {typen[typ].get('gelb', 0)} | {typen[typ].get('grün', 0)} | "
                 f"{typen[typ].get('nicht markiert', 0)} | {typen[typ].get('nicht gelesen', 0)} |")
    z += ["", "## Dateien", "", "| Datei | Seiten | erwartet | rot | gelb | verpasst | Fehlalarme |", "|---|---:|---:|---:|---:|---:|---:|"]
    for datei in sorted(ergebnis):
        stufen = [s for _, s, _ in ergebnis[datei]]
        z.append(f"| {datei} | {seitenzahl[datei]} | {len(stufen)} | {stufen.count('rot')} | {stufen.count('gelb')} | "
                 f"{len(stufen) - stufen.count('rot') - stufen.count('gelb')} | {len(fehler.get(datei, []))} |")
    z += ["", "## Verpasste Funde", ""]
    for datei in sorted(ergebnis):
        zeilen = [f"- {e['text']} ({e['typ']}): " + ", ".join(f"{n} {s}" for s, n in sorted(z_.items(), key=lambda kv: RANG[kv[0]]))
                  for e, schlechtester, z_ in ergebnis[datei] if schlechtester not in ("rot", "grün") and not (schlechtester == "gelb" and e.get("hinweis"))]
        if zeilen:
            z += [f"**{datei}**", ""] + zeilen + [""]
    z += ["## Fehlalarme", ""]
    for datei in sorted(fehler):
        if fehler[datei]:
            z.append(f"- **{datei}**: " + "; ".join(sorted(set(fehler[datei]))[:25]))
    z += ["", "## Nicht im automatischen Bericht", "",
          "- `02_Webseite/kundenportal.html`: im Browser öffnen und per Screenshot prüfen (Anleitung im Testleitfaden).",
          "- `03_Dateien/D8_Outlook_Notiz.msg` und die Dateien unter `Nicht_unterstuetzt_Word_Excel_Text`: nur im Datei-Wächter der Anwendung sichtbar.",
          "- Lernspeicher und Tiefenscan sind abgeschaltet: Der Bericht misst die Schnellerkennung ohne Gelerntes."]
    lernseiten = sorted({s.datei for s in seiten if LERNSEITE in s.datei})
    if lernseiten:
        z.append("- Lern-Test von Hand (Testleitfaden, Abschnitt 5), hier nicht bewertet: die klein geschriebenen Namen in "
                 + ", ".join(f"`{d}`" for d in lernseiten) + " werden erst nach dem Lernen erkannt.")
    return "\n".join(z) + "\n"


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--max-seiten", type=int, default=12)
    parser.add_argument("--exe", default="", help="another bench_eval.exe (e.g. built from an older engine) instead of build/bench")
    args = parser.parse_args()
    korpus = ROOT / "Testkorpus"
    erwartungen = json.loads((korpus / "ERWARTET.json").read_text(encoding="utf-8"))["dateien"]
    arbeits = ROOT / "build" / "testkorpus_seiten"
    if arbeits.exists():
        for alt in arbeits.rglob("*"):
            if alt.is_file():
                alt.unlink()
    arbeits.mkdir(parents=True, exist_ok=True)
    seiten = seiten_sammeln(korpus, arbeits, args.max_seiten)
    print(f"{len(seiten)} Seiten, Engine läuft ...", flush=True)
    ergebnisse = engine_laufen(Path(args.exe).resolve() if args.exe else engine_bereit(), seiten, arbeits)
    text = bericht(seiten, erwartungen, auswerten(seiten, ergebnisse, erwartungen), args.max_seiten)
    (korpus / "BERICHT.md").write_text(text, encoding="utf-8")
    print(text)


if __name__ == "__main__":
    main()
