"""Turns corpus files into pages and runs the headless engine over them (used by testkorpus_eval.py)."""
from __future__ import annotations

import email
import io
import json
import os
import subprocess
import sys
from dataclasses import dataclass
from email import policy
from pathlib import Path

import fitz
from PIL import Image, ImageDraw, ImageFont

try:  # imported as `benchmarks.testkorpus.seiten` (the corpus eval does it that way) ...
    from ..binary_spawn import pruefe, starte
except ImportError:  # ... or with benchmarks/ on sys.path
    from binary_spawn import pruefe, starte

ROOT = Path(__file__).resolve().parents[2]
BILD = (".png", ".jpg", ".jpeg")
# what the automatic report cannot read: no page image, or a type the guard does not read at all
OHNE_SEITE = (".html", ".msg", ".json", ".docx", ".xlsx", ".txt", ".csv")


@dataclass
class Seite:
    datei: str
    nr: int
    png: Path


def engine_bereit() -> Path:
    """Builds build/bench/bench_eval.exe when the one staleness rule says it is stale or absent.

    This module used to carry its own, weaker rule (one source file's timestamp) and
    a second auto-build. The builder is still the answer here - a corpus run may
    build - but the question is the shared one: the same plan, the same inputs.
    """
    exe = ROOT / "build" / "bench" / "bench_eval.exe"
    if pruefe(exe, ROOT):
        subprocess.run([sys.executable, str(ROOT / "benchmarks" / "build_bench.py")], cwd=ROOT, check=True)
    return exe


def mail_seiten(pfad: Path, arbeits: Path, rel: str) -> list[Path]:
    """Mail text laid out like the guard does (1240 px wide, Segoe UI 18 px, 56 lines per page), then image attachments."""
    nachricht = email.message_from_bytes(pfad.read_bytes(), policy=policy.default)
    koerper = nachricht.get_body(preferencelist=("plain",))
    zeilen = [f"Absender: {nachricht.get('From', '')}", f"Empfänger: {nachricht.get('To', '')}"]
    if nachricht.get("Cc"):
        zeilen.append(f"Kopie (Cc): {nachricht['Cc']}")
    zeilen += [f"Betreff: {nachricht.get('Subject', '')}", ""]
    for absatz in (koerper.get_content() if koerper else "").splitlines():
        while len(absatz) > 105:  # wrap at a word boundary, like the guard's own mail renderer
            bruch = absatz.rfind(" ", 0, 105)
            if bruch < 40:
                break
            zeilen.append(absatz[:bruch])
            absatz = absatz[bruch + 1:]
        zeilen.append(absatz)
    font = ImageFont.truetype(os.path.join(os.environ.get("WINDIR", ""), "Fonts", "segoeui.ttf"), 18)
    seiten = []
    for n, start in enumerate(range(0, max(1, len(zeilen)), 56), 1):
        blatt = Image.new("RGB", (1240, 1754), (255, 255, 255))
        for k, zeile in enumerate(zeilen[start:start + 56]):
            ImageDraw.Draw(blatt).text((60, 60 + 28 * k), zeile, font=font, fill=(0, 0, 0))
        png = arbeits / f"{rel.replace('/', '_')}_s{n:03d}.png"
        blatt.save(png)
        seiten.append(png)
    for k, anhang in enumerate(nachricht.iter_attachments(), 1):
        if anhang.get_content_maintype() == "image":
            png = arbeits / f"{rel.replace('/', '_')}_anhang{k}.png"
            Image.open(io.BytesIO(anhang.get_payload(decode=True))).convert("RGB").save(png)
            seiten.append(png)
    return seiten


def seiten_sammeln(korpus: Path, arbeits: Path, max_seiten: int) -> list[Seite]:
    seiten = []
    for pfad in sorted(korpus.rglob("*")):
        rel = pfad.relative_to(korpus).as_posix()
        if not pfad.is_file() or "Nicht_unterstuetzt_" in rel or pfad.suffix.lower() in OHNE_SEITE:
            continue
        if pfad.suffix.lower() in BILD:
            seiten.append(Seite(rel, 1, pfad))
        elif pfad.suffix.lower() == ".pdf":
            for n, page in enumerate(fitz.open(pfad)):
                if n >= max_seiten:
                    break
                png = arbeits / f"{rel.replace('/', '_')}_{n + 1:03d}.png"
                page.get_pixmap(dpi=180).save(png)   # the guard renders with 180 dpi too
                seiten.append(Seite(rel, n + 1, png))
        elif pfad.suffix.lower() == ".eml":
            seiten += [Seite(rel, n, png) for n, png in enumerate(mail_seiten(pfad, arbeits, rel), 1)]
    return seiten


def engine_laufen(exe: Path, seiten: list[Seite], arbeits: Path) -> list[dict]:
    """One engine process for all pages; returns the JSON with words and boxes for every page."""
    jobs = arbeits / "jobs.tsv"
    ausgabe = arbeits / "ergebnis"
    ausgabe.mkdir(exist_ok=True)
    with jobs.open("w", encoding="utf-8") as f:
        for n, s in enumerate(seiten):
            f.write(f"img\t{s.png}\t{ausgabe / (str(n) + '.json')}\n")
    starte(exe, jobs, bei_fehler="bench_eval img", root=ROOT)
    return [json.loads((ausgabe / f"{n}.json").read_text(encoding="utf-8")) for n in range(len(seiten))]
