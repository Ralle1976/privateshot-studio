"""The sheet of the IP protection proof: 18 printed addresses next to five decoys.

The scene prints the addresses the way tools print them - ipconfig, ssh, curl, a route, a
share, a server table - in a monospaced font with a slashed zero, at 1x and at 2x. Every
entry comes back with its ink box, measured from the rendered sheet itself, so a coverage
statement is about digits and not about font metrics. What is measured over it lives in
ip_proof_scene.py.
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np
from PIL import Image, ImageDraw
from testkorpus.gdi import Schrift, text_breite, text_zeichnen

MONO = "Cascadia Mono"
BREITE, KOPF, REITER, RAND_X, ZEILE, SCHRIFT = 1100, 44, 40, 20, 26, 16
HINTERGRUND, TITEL, LEISE, TEXT, GRUEN = (24, 24, 28), (225, 225, 232), (150, 150, 160), (200, 205, 215), (140, 200, 150)

# One line of the terminal per entry: what lies in front of the address, the address as the tool
# prints it, what follows. The last one is wrapped by the sheet the way a terminal wraps a long
# line at its window edge - the break sits inside the literal.
ADRESSEN = [
    ("ipconfig", "   IPv4-Adresse . . . . . . . . . : ", "192.0.2.5(Preferred)", "", GRUEN),
    ("gateway", "   Standardgateway . . . . . . . . : ", "198.51.100.7", "", GRUEN),
    ("dns", "   DNS-Server . . . . . . . . . . . . : ", "203.0.113.9", "", GRUEN),
    ("ssh", "> ssh ", "user@192.0.2.5", "", TEXT),
    ("scp", "$ scp ", "root@203.0.113.5:/etc/config", " ./backup/etc-config-2026-12-14.tar.gz", TEXT),
    ("ping6", "$ ping -6 ", "2001:db8::1", "", TEXT),
    ("listen", "listen = ", "[2001:db8::1]:443", "", TEXT),
    ("route_cidr", "$ route add ", "192.0.2.0/24", " via 198.51.100.7", TEXT),
    ("route_via", "$ route add 192.0.2.0/24 via ", "198.51.100.7", "", TEXT),
    ("url", "$ curl https://", "192.0.2.5", "/admin", TEXT),
    ("freigabe", "$ net use Z: \\\\", "192.0.2.5", "\\share", TEXT),
    ("host", "Host: ", "198.51.100.7:443", "", TEXT),
    ("label", "", "srv01:192.0.2.5:443", "", TEXT),
    ("tabelle", "Server   ", "192.0.2.44", "   release", TEXT),
    ("url6", "$ curl -g \"https://", "[2001:db8::1]:443", "/admin\"", TEXT),
    ("proxy", "proxy_pass http://", "[::ffff:203.0.113.9]:8080", ";", TEXT),
    ("zelle", "dienst-a   ", "192.0.2.5", "   aktiv", TEXT),
]
UMBRUCH = ("umbruch", "$ ssh -p 2222 -o ConnectTimeout=10 admin@", "198.51.100.7", " -i ~/.ssh/id_admin", TEXT)

# Printed next to them: shapes that look like an address and must stay readable with the layer on.
DEKOS = [
    ("version", "Version: ", "2.3.4.5", "", LEISE),
    ("app_version", "App-Version: ", "2.4.1.0", "", LEISE),
    ("build", "Build ", "1.2.3.4", " (Build 22621), Dauer 41 s", LEISE),
    ("loopback", "Build-Server: ", "127.0.0.1", " (lokaler Testlauf)", LEISE),
    ("liste", "Schritte: ", "10. 20. 30. 40", "", LEISE),
]

# What a reader may print for a zero, and the shapes read as an address: a dotted quad, an IPv6
# literal, and a piece of either (two dotted groups) for a literal printed over two lines.
NULL_STATT = str.maketrans({"O": "0", "o": "0", "ø": "0", "Ø": "0", "@": "0"})
VIERER = re.compile(r"(?<![\d.e])(?:[\de]{1,3}\.){3}[\de]{1,3}(?![\d.e])")
STUECK = re.compile(r"(?<![\d.])(?:[\de]{1,3}\.){2,}[\de]{0,3}(?![\d.])")
SECHSER = re.compile(r"(?<![\da-f:])(?:[\da-f]{0,4}:){2,7}[\da-f]{0,4}(?![\da-f:])")


def adressen_im(text: str, ganz: bool) -> list[str]:
    """The address-shaped pieces of a reading; `ganz` asks for whole dotted literals only."""
    t = text.translate(NULL_STATT)
    fund = [m.group(0).replace("e", "0") for m in (VIERER if ganz else STUECK).finditer(t)]
    return sorted(set(fund) | {m.group(0) for m in SECHSER.finditer(t)})


def tintenkasten(px: np.ndarray, x0: int, x1: int, y0: int, y1: int) -> tuple[int, int, int, int]:
    """Where the ink lies inside a strip of the sheet: anything clearly brighter than the background."""
    links = max(0, x0 - 1)
    hell = (px[y0:y1, links:x1 + 1] - HINTERGRUND).max(axis=2) > 60
    reihen, spalten = np.where(hell)
    if len(spalten) == 0:
        raise ValueError(f"no ink in the strip x={x0}..{x1} y={y0}..{y1}")
    return links + int(spalten.min()), y0 + int(reihen.min()), links + int(spalten.max()) + 1, y0 + int(reihen.max()) + 1


def zeichne(massstab: int) -> tuple[Image.Image, list[dict]]:
    """The sheet at `massstab` (1 = 100 %, 2 = 200 %), drawn by Windows; every entry with its ink boxes."""
    s = massstab
    f, klein = Schrift(MONO, SCHRIFT * s), Schrift("Segoe UI", 14 * s)
    eintraege: list[dict] = []
    zeilen: list[tuple[str, tuple[int, int, int], dict | None, int, int]] = []

    def zeile(text: str, farbe: tuple[int, int, int], eintrag: dict | None = None, ab: int = 0, bis: int = 0) -> None:
        zeilen.append((text, farbe, eintrag, ab, bis))

    def eintrag_fuer(art: str, name: str, literals: str) -> dict:
        eintrag = {"id": name, "art": art, "text": literals, "kaesten": []}
        eintraege.append(eintrag)
        return eintrag

    zeile("$ ipconfig /all", TEXT)
    for name, vor, literals, nach, farbe in ADRESSEN:
        zeile(vor + literals + nach, farbe, eintrag_fuer("adresse", name, literals), len(vor), len(vor) + len(literals))
    name, vor, literals, nach, farbe = UMBRUCH
    eintrag = eintrag_fuer("adresse", name, literals)
    bruch = literals.rindex(".") + 1
    zeile(vor + literals[:bruch], farbe, eintrag, len(vor), len(vor) + bruch)
    zeile(literals[bruch:] + nach, farbe, eintrag, 0, len(literals) - bruch)
    for name, vor, literals, nach, farbe in DEKOS:
        zeile(vor + literals + nach, farbe, eintrag_fuer("deko", name, literals), len(vor), len(vor) + len(literals))

    bild = Image.new("RGB", (BREITE * s, (KOPF + REITER + len(zeilen) * ZEILE + 20) * s), HINTERGRUND)
    d = ImageDraw.Draw(bild)
    d.rectangle([0, 0, BREITE * s, KOPF * s], fill=(44, 44, 52))
    d.rectangle([0, KOPF * s, BREITE * s, (KOPF + REITER) * s], fill=(30, 30, 36))
    texte = [(16 * s, 12 * s, "Terminal - netzwerk.txt", klein, TITEL),
             (16 * s, 54 * s, "netzwerk.txt   dienste.log   route.txt", klein, LEISE)]
    for i, (text, farbe, _, _, _) in enumerate(zeilen):
        texte.append((RAND_X * s, (KOPF + REITER + i * ZEILE) * s, text, f, farbe))
    bild = text_zeichnen(bild, texte)
    px = np.asarray(bild).astype(np.int16)
    for i, (text, _, eintrag, ab, bis) in enumerate(zeilen):
        if eintrag is not None:
            y = (KOPF + REITER + i * ZEILE) * s
            x0 = RAND_X * s + text_breite(text[:ab], f)
            eintrag["kaesten"].append(tintenkasten(px, x0, x0 + text_breite(text[ab:bis], f), y, y + ZEILE * s))
    return bild, eintraege
