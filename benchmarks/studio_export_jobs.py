"""The jobs of the Studio-export leak gate: which boxes go into the export, in which style.

The native export (`v3::RenderFinalStudioExport`) burns one effect box per REDACT
region. The gate hands it regions of two kinds, both built from what the two
recognisers read in the rendered scene:

- manual boxes, one export per style (BLACKOUT, PIXELATE, BLUR, smartfill): one box
  per line that carries an expected item, with the 4 px the product itself puts
  around detected text. That is the box of a user who draws carefully, and the
  export uses it exactly as drawn. Both readings go in because each is blind
  where the other reads: the front-end cuts large type into pieces and calls a
  26 px phone number "1", "23", "34"; RapidOCR reads the line whole. A line both
  of them read is one box.
- detected boxes (BLACKOUT): what a correct detector hands the export - one region
  per readable expected token, the corpus type stamped on it - including the bleed
  and ink growth the export applies to detected regions on its own.

A third job carries no region at all. It is the negative control: without a single
burn the same reading has to find the items again, or the gate judges nothing.

The manual boxes are only as good as the readings they come from, so `ungedeckt`
says what they do not cover: an item no reading locates, an item located only
through a line that does not read like it, and a line outside every box that reads
like an item although another line carries it.

Sidecar format, one region per line: `x y w h data_type style`, the style spelled
as the native `StyleToken` writes it. A gate over boxes other than the ones it
built would judge a geometry that never existed, so the driver refuses a malformed
sidecar instead of skipping the region.
"""
from __future__ import annotations

import sys
from dataclasses import dataclass
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from app_capture_schreib_achse import brennplan
from app_capture_unabhaengig import Kasten, Lesung, unabhaengiger_rest
from studio_export_lese_probe import ausserhalb, liest_wie

from src.pipeline.key_rescue import praefix_treffer
from src.pipeline.ocr_engine import OCRToken

# The styles of the editor, spelled as the native StyleToken reports them.
STILE = ("BLACKOUT", "PIXELATE", "BLUR", "smartfill")
MANUELL = "MANUAL_REDACTION"
# The bleed the product puts around detected text; a careful user draws it too.
RAND = 4


@dataclass(frozen=True)
class Region:
    """One line of the sidecar: the box as the editor holds it."""
    x: int
    y: int
    w: int
    h: int
    data_type: str
    style: str


@dataclass(frozen=True)
class Auftrag:
    """One export job: its output file stem, the axis it proves, its one style, its regions."""
    name: str
    achse: str
    stil: str
    regionen: tuple[Region, ...]


def zeilen_kaesten(lesung: Lesung, eintrag: dict) -> list[Kasten]:
    """The lines of one reading that carry the item, each with its box.

    A line carries an item under the rule of the independent gate
    (`unabhaengiger_rest`, the reading laid against itself): it is the item as a
    whole, or one of its pieces is one of its significant words. An anchored key
    is carried by every line that starts with its prefix again.
    """
    anker = eintrag.get("praefix_anker")
    if anker:
        return [kasten for kasten, zeile in lesung if praefix_treffer(zeile, anker)]
    getragen = unabhaengiger_rest(eintrag, lesung, lesung)
    return [kasten for kasten, zeile in lesung if zeile in getragen]


def _haengt_zusammen(a: Kasten, b: Kasten) -> bool:
    """Two read boxes lie on one line: they overlap by half of the flatter one and
    follow each other within three line heights."""
    ueberlapp = min(a[3], b[3]) - max(a[1], b[1])
    hoehe = min(a[3] - a[1], b[3] - b[1])
    luecke = max(a[0], b[0]) - min(a[2], b[2])
    return 2 * ueberlapp >= hoehe and luecke <= 3 * hoehe


def _vereinige(kaesten: list[Kasten]) -> list[Kasten]:
    """The boxes on one line as one box: the same line read by two recognisers, a
    name a recogniser read as two tokens, the postcode and the town of one address."""
    gruppen: list[Kasten] = []
    for kasten in sorted(kaesten, key=lambda k: ((k[1] + k[3]) // 2, k[0])):
        for i, gruppe in enumerate(gruppen):
            if _haengt_zusammen(gruppe, kasten):
                gruppen[i] = (min(gruppe[0], kasten[0]), min(gruppe[1], kasten[1]),
                              max(gruppe[2], kasten[2]), max(gruppe[3], kasten[3]))
                break
        else:
            gruppen.append(kasten)
    return gruppen


def vorkommen(lesungen: list[Lesung], eintrag: dict) -> list[Kasten]:
    """One box (x0, y0, x1, y1) per occurrence of the item in the readings, without the bleed.

    Every reading contributes the lines that carry the item. A measured part (a
    name inside a file name) is burned at its measured box instead.
    """
    teil = eintrag.get("teil")
    if teil and not eintrag.get("praefix_anker"):
        x0, x1, y0, y1 = (int(w) for w in teil)
        return [(x0, y0, x1, y1)]
    return _vereinige([kasten for lesung in lesungen for kasten in zeilen_kaesten(lesung, eintrag)])


def manuell_auftraege(lesungen: list[Lesung], eintraege: list[dict], stile=STILE) -> list[Auftrag]:
    """One export per style over the same manual boxes."""
    kaesten = _vereinige([kasten for eintrag in eintraege for kasten in vorkommen(lesungen, eintrag)])
    return [
        Auftrag(f"manuell_{stil.lower()}", "manuell", stil, tuple(
            Region(x0 - RAND, y0 - RAND, x1 - x0 + 2 * RAND, y1 - y0 + 2 * RAND, MANUELL, stil)
            for x0, y0, x1, y1 in kaesten
        ))
        for stil in stile
    ]


def _nur_fremd_getragen(lesungen: list[Lesung], eintrag: dict) -> bool:
    """Located through lines that do not read like it alone: the surname inside its mailbox.

    Nothing then says where the item's own line lies, or whether a reading missed it.
    An anchored key and a measured part are located by their own rule.
    """
    if eintrag.get("praefix_anker") or eintrag.get("teil"):
        return False
    traeger = {zeile for lesung in lesungen for zeile in unabhaengiger_rest(eintrag, lesung, lesung)}
    return bool(traeger) and not any(liest_wie(zeile, eintrag) for zeile in traeger)


def ungedeckt(lesungen: dict[str, Lesung], eintraege: list[dict], auftraege: list[Auftrag]
              ) -> tuple[list[dict], list[dict], list[tuple[str, str, str]]]:
    """What the manual boxes do not cover: the items without a box, the items located
    only through a line that does not read like them, and - per reader - the lines
    outside every box that read like an item.

    An item counts as boxed where any line carries it, and a line carries it through
    one significant word. Where that is only another line - the surname inside its
    mailbox - the box covers that line, and no reading says where the item's own
    line lies (`indirekt`). Where both misread it, that line lies beside every box
    (`daneben`) and would stand readable under a PASS.
    """
    alle = list(lesungen.values())
    ohne, indirekt = [], []
    for eintrag in eintraege:
        if not vorkommen(alle, eintrag):
            ohne.append(eintrag)
        elif _nur_fremd_getragen(alle, eintrag):
            indirekt.append(eintrag)
    boxen = [(r.x, r.y, r.x + r.w, r.y + r.h) for a in auftraege if a.achse == "manuell" for r in a.regionen]
    daneben = sorted({(name, text, zeile) for name, lesung in lesungen.items()
                      for text, zeile in ausserhalb(eintraege, lesung, boxen)})
    return ohne, indirekt, daneben


def erkannt_auftrag(tokens: list[OCRToken], eintraege: list[dict]) -> Auftrag:
    """The regions the write axis burns: what a correct detector hands the export."""
    return Auftrag("erkannt", "erkannt", "BLACKOUT", tuple(
        Region(r.x, r.y, r.w, r.h, r.data_type, "BLACKOUT")
        for r in brennplan(tokens, eintraege)["regionen"]
    ))


def negativ_auftrag() -> Auftrag:
    """The same source without a single region: the control that keeps the readers honest."""
    return Auftrag("negativ", "negativ", "-",())


def schreibe(arbeits: Path, quelle: Path, auftraege: list[Auftrag]) -> Path:
    """The sidecars and the job list of one run; the driver works with absolute paths.

    The driver starts in its own directory, not in the caller's, so the path of the job
    list is absolute whatever the caller passed for `arbeits`.
    """
    arbeits = arbeits.resolve()
    arbeits.mkdir(parents=True, exist_ok=True)
    zeilen = []
    for auftrag in auftraege:
        ausgabe = arbeits / f"{auftrag.name}.png"
        (arbeits / f"{auftrag.name}.png.regions").write_text(
            "".join(f"{r.x} {r.y} {r.w} {r.h} {r.data_type} {r.style}\n" for r in auftrag.regionen),
            encoding="ascii", newline="\n",
        )
        zeilen.append(f"export\t{quelle.resolve()}\t{ausgabe}\n")
    tsv = arbeits / "studio_export_jobs.tsv"
    tsv.write_text("".join(zeilen), encoding="utf-8", newline="\n")
    return tsv
