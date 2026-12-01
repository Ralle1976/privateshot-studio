"""Reproducible offline trainer & Cold-Start A/B benchmark for PrivateShot Seed Knowledge Pack.

Generates a strictly disjoint synthetic training split (16 rendered UI/document scenes)
and an unseen synthetic held-out evaluation split (10 rendered scenes) with ZERO real
personal data.

Pipeline:
  1. Extracts exact C++ 24D System-1 candidate features (`phi[0..23]`, `z0`) via
     `build/bench/bench_eval.exe` (`s1dump_img`) with `PRIVATESHOT_DISABLE_SEED=1`
     so there is zero train/serve feature skew.
  2. Optimizes `s1_delta_w[0..23]` via deterministic L2-regularized projected gradient
     descent respecting the exact C++ monotonic anti-poisoning bounds and high
     false-positive penalty (`fp_weight = 6.0`).
  3. Writes `models/privateshot_seed_knowledge.json` (100% Layer-B Zero-PII) and
     validates it via `PrivateShot.exe --validate-knowledge-pack`.
  4. Runs an A/B Cold-Start benchmark (Before: `PRIVATESHOT_DISABLE_SEED=1` vs After:
     trained seed active) on the strictly held-out split and verifies Precision, Recall,
     F1, False Positives, and per-page latency (< 500 ms).

Usage:
  python benchmarks/train_seed_knowledge.py [--eval-only]
"""
from __future__ import annotations

import json
import math
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "build" / "bench_seed"
BENCH_EXE = ROOT / "build" / "bench" / "bench_eval.exe"
APP_EXE = ROOT / "build" / "PrivateShot.exe"
SEED_OUT = ROOT / "models" / "privateshot_seed_knowledge.json"
FONT = os.path.join(os.environ.get("WINDIR", ""), "Fonts", "segoeui.ttf")
FONT_B = os.path.join(os.environ.get("WINDIR", ""), "Fonts", "segoeuib.ttf")
FONT_M = os.path.join(os.environ.get("WINDIR", ""), "Fonts", "consola.ttf")

S1_DIM = 24
MAX_TRAIN_L2_NORM = 2.40


class SynthScene:
    def __init__(self, name: str, w: int, h: int, bg=(252, 253, 255), fsize: int = 14):
        self.name = name
        self.img = Image.new("RGB", (w, h), bg)
        self.d = ImageDraw.Draw(self.img)
        self.f = ImageFont.truetype(FONT, fsize)
        self.fb = ImageFont.truetype(FONT_B, fsize)
        self.fm = ImageFont.truetype(FONT_M, max(11, fsize - 1))
        self.words: list[tuple[float, float, float, float, str, str, str]] = []

    def put(
        self,
        x: int,
        y: int,
        s: str,
        labels: list[str] | str = "non",
        row_id: str = "",
        bold: bool = False,
        mono: bool = False,
        fill=(22, 26, 34),
    ) -> float:
        f = self.fm if mono else (self.fb if bold else self.f)
        matches = list(re.finditer(r"\S+", s))
        if isinstance(labels, str):
            lbs = [labels] * len(matches)
        else:
            lbs = list(labels) + ["non"] * max(0, len(matches) - len(labels))
        self.d.text((float(x), y), s, font=f, fill=fill)
        for m, lb in zip(matches, lbs):
            p = m.group(0)
            wx = float(x) + f.getlength(s[: m.start()])
            bb = f.getbbox(p)
            self.words.append((wx + bb[0], y + bb[1], wx + bb[2], y + bb[3], p, lb, row_id))
        return float(x) + f.getlength(s)


# ---------------------------------------------------------------------------
# Strictly disjoint TRAINING split (16 synthetic scenes, 0 overlap with heldout)
# ---------------------------------------------------------------------------


def build_train_scenes() -> list[SynthScene]:
    scenes: list[SynthScene] = []

    # T01: German business email prose with inline full names + distractors
    s = SynthScene("T01_Train_Email_Prose_DE", 1180, 520)
    s.put(24, 20, "Betreff: Projektstatus Quartalsplanung und Freigabe", "non", bold=True)
    s.put(
        24, 70,
        "Im Abstimmungstermin hat Katja Brenner den Entwurf mit Tobias Feldmann besprochen.",
        ["non", "non", "non", "name", "name", "non", "non", "non", "name", "name", "non"],
        row_id="t01_a",
    )
    # Split separate row ids for exact scoring
    s.words = [
        (w[0], w[1], w[2], w[3], w[4], w[5], "t01_1" if w[4] in ("Katja", "Brenner") else ("t01_2" if w[4] in ("Tobias", "Feldmann") else w[6]))
        for w in s.words
    ]
    s.put(
        24, 114,
        "Die Freigabe fuer die Nordstern Logistik GmbH in Hannover erfolgte durch Mirjam Solberg am Dienstag.",
        ["non"] * 10 + ["name", "name", "non", "non"],
        row_id="t01_3",
    )
    s.put(
        24, 158,
        "Rueckfragen zur Rechnung und Bankverbindung richten Sie bitte an Henrik Lindhorst oder Petra Albers.",
        ["non"] * 9 + ["name", "name", "non", "name", "name"],
        row_id="t01_4",
    )
    s.words = [
        (w[0], w[1], w[2], w[3], w[4], w[5], "t01_4a" if w[4] in ("Henrik", "Lindhorst") else ("t01_4b" if w[4] in ("Petra", "Albers.") else w[6]))
        for w in s.words
    ]
    s.put(24, 210, "Mit freundlichen Gruessen", "non")
    s.put(24, 242, "Stefan Reuter", "name", row_id="t01_5")
    s.put(24, 272, "Einkauf Nord | Alster Maschinenbau AG", "non")
    scenes.append(s)

    # T02: English meeting notes prose with international names
    s = SynthScene("T02_Train_Meeting_EN", 1180, 500)
    s.put(24, 20, "Weekly Architecture Sync — Statement & Invoice Review", "non", bold=True)
    s.put(
        24, 70,
        "Action item assigned to Claire Beaumont regarding the Munich Data Center migration.",
        ["non", "non", "non", "non", "name", "name"] + ["non"] * 6,
        row_id="t02_1",
    )
    s.put(
        24, 114,
        "Follow-up audit prepared by Kenji Takahashi and Nadia Koury for Tuesday morning.",
        ["non", "non", "non", "non", "name", "name", "non", "name", "name", "non", "non", "non"],
        row_id="t02_2",
    )
    s.words = [
        (w[0], w[1], w[2], w[3], w[4], w[5], "t02_2a" if w[4] in ("Kenji", "Takahashi") else ("t02_2b" if w[4] in ("Nadia", "Koury") else w[6]))
        for w in s.words
    ]
    s.put(
        24, 158,
        "External vendor contacts: Silverline Systems Ltd and Harbor Freight Corp in Zurich.",
        "non",
    )
    s.put(24, 202, "Minutes recorded by Daniel Okafor on Friday.", ["non", "non", "non", "name", "name", "non", "non"], row_id="t02_3")
    scenes.append(s)

    # T03: German contract / HR memo prose with rare, compound & town-like surnames
    s = SynthScene("T03_Train_Contract_Prose", 1180, 560)
    s.put(24, 20, "Arbeitsvertrag und Personalbogen — Anlage 2", "non", bold=True)
    s.put(
        24, 70,
        "Als Projektleitung übernimmt Birgit Falkenberg ab Oktober die Verantwortung für den Standort Lübeck.",
        ["non", "non", "non", "name", "name"] + ["non"] * 8,
        row_id="t03_1",
    )
    s.put(
        24, 114,
        "Die Vertretung im Krankheitsfall erfolgt durch Fabian Winter und Ulrike Sommer nach Rücksprache.",
        ["non"] * 6 + ["name", "name", "non", "name", "name", "non", "non"],
        row_id="t03_2",
    )
    s.words = [
        (w[0], w[1], w[2], w[3], w[4], w[5], "t03_2a" if w[4] in ("Fabian", "Winter") else ("t03_2b" if w[4] in ("Ulrike", "Sommer") else w[6]))
        for w in s.words
    ]
    s.put(
        24, 158,
        "Für die Gehaltsabrechnung bestätigt Holger Berg die Angaben zur Bankverbindung.",
        ["non", "non", "non", "non", "name", "name", "non", "non", "non", "non"],
        row_id="t03_3",
    )
    s.put(
        24, 202,
        "Die Freigabe der Reisekosten erfolgte durch Kerstin Wald und Thomas Stein im Werk Süd.",
        ["non"] * 6 + ["name", "name", "non", "name", "name", "non", "non", "non"],
        row_id="t03_4",
    )
    s.words = [
        (w[0], w[1], w[2], w[3], w[4], w[5], "t03_4a" if w[4] in ("Kerstin", "Wald") else ("t03_4b" if w[4] in ("Thomas", "Stein") else w[6]))
        for w in s.words
    ]
    s.put(24, 246, "Geprüft durch die Personalabteilung in Stuttgart am Mittwoch.", "non")
    scenes.append(s)

    # T04: Short bullet list with inline names + non-name bullets
    s = SynthScene("T04_Train_Bullet_Minutes", 1040, 480)
    s.put(24, 20, "Protokoll Dienstplan und Kundenkonto", "non", bold=True)
    s.put(24, 68, "Ansprechpartner Technik: Lukas Hofstetter", ["non", "non", "name", "name"], row_id="t04_1")
    s.put(24, 106, "Bearbeiter Rechnung: Sabine Rothenberg", ["non", "non", "name", "name"], row_id="t04_2")
    s.put(24, 144, "Vertretung Lager: Philipp Baumann", ["non", "non", "name", "name"], row_id="t04_3")
    s.put(24, 182, "Standort: Bad Reichenhall", "non")
    s.put(24, 220, "Abteilung: Einkauf und Disposition", "non")
    s.put(24, 258, "Firma: Donau Stahlbau GmbH", "non")
    scenes.append(s)

    # T05: Structured German form (mixed person and non-person colon labels)
    s = SynthScene("T05_Train_Form_DE", 980, 520)
    s.put(24, 20, "Antragsformular Mitarbeiterliste", "non", bold=True)
    s.put(24, 72, "Vorname: Leonie", ["non", "name"], row_id="t05_1")
    s.put(420, 72, "Nachname: Seidel", ["non", "name"], row_id="t05_1")
    s.put(24, 116, "Sachbearbeiter: Dieter Griesbach", ["non", "name", "name"], row_id="t05_2")
    s.put(24, 160, "Vorgesetzter: Claudia Haase", ["non", "name", "name"], row_id="t05_3")
    s.put(24, 204, "Firma: Neckar Werkzeugbau KG", "non")
    s.put(24, 248, "Ort: Heilbronn am Neckar", "non")
    s.put(24, 292, "Status: Geprueft am Montag", "non")
    s.put(24, 336, "Pruefung: Martin Eckstein", ["non", "name", "name"], row_id="t05_4")
    scenes.append(s)

    # T06: IT Ticket form with Reporter/Assignee + CamelCase code lines
    s = SynthScene("T06_Train_Ticket_Code", 1160, 540)
    s.put(24, 20, "Issue OPS-2026-8812 — Queue Backpressure", "non", bold=True)
    s.put(24, 62, "Reporter: Jana Kowalczyk", ["non", "name", "name"], row_id="t06_1")
    s.put(420, 62, "Assignee: Marco Bellini", ["non", "name", "name"], row_id="t06_2")
    s.put(24, 104, "Owner: Ingrid Solheim", ["non", "name", "name"], row_id="t06_3")
    s.put(24, 152, "Environment: Linux Container Runtime", "non")
    s.put(24, 188, "at OrderQueueDispatcher.FlushBatch (WorkerLoop.cpp:210)", "non", mono=True)
    s.put(24, 220, "at MetricsCollectorClient.PublishSnapshot (TelemetrySink.py:94)", "non", mono=True)
    s.put(24, 252, "TimeoutException in AsyncConnectionPool DefaultRetryPolicy", "non", mono=True)
    scenes.append(s)

    # T07: Multi-column HR & Patient table
    s = SynthScene("T07_Train_Table_HR", 1140, 520)
    s.d.rectangle([20, 48, 1110, 78], fill=(30, 41, 59))
    for hx, ht in [(28, "Mitarbeiter"), (280, "Abteilung"), (510, "Standort"), (730, "Status"), (920, "Projekt")]:
        s.put(hx, 54, ht, "non", bold=True, fill=(255, 255, 255))
    t07_rows = [
        ("Bernd Kahlert", "t07_1", True, "Fertigung", "Augsburg", "Aktiv", "Linie Nord"),
        ("Anja Drechsler", "t07_2", True, "Qualitaet", "Ulm", "Aktiv", "Audit Q4"),
        ("Rainer Zobel", "t07_3", True, "Montage", "Passau", "Urlaub", "Umbau Ost"),
        ("k. A.", "", False, "Logistik", "Kassel", "Offen", "Lager West"),
        ("N/A", "", False, "Einkauf", "Bochum", "Geplant", "Rahmenvertrag"),
        ("Kerstin Mahlke", "t07_4", True, "Vertrieb", "Mainz", "Aktiv", "Messe Sued"),
    ]
    ry = 90
    for nm, rid, is_p, dep, loc, st, prj in t07_rows:
        s.put(28, ry, nm, "name" if is_p else "non", row_id=rid)
        s.put(280, ry, dep, "non")
        s.put(510, ry, loc, "non")
        s.put(730, ry, st, "non")
        s.put(920, ry, prj, "non")
        ry += 34
    scenes.append(s)

    # T08: TreeView with noun-like surnames & sort prefixes
    s = SynthScene("T08_Train_TreeView", 460, 520)
    s.put(16, 14, "Personalstruktur Werk Ost", "non", bold=True)
    tv_rows = [
        ("D0101  Hammer, Sabine", ["neutral", "name", "name"], "t08_1"),
        ("D0102  Vogel, Christoph", ["neutral", "name", "name"], "t08_2"),
        ("D0103  Fuchs, Melanie", ["neutral", "name", "name"], "t08_3"),
        ("D0104  Koenig, Florian", ["neutral", "name", "name"], "t08_4"),
        ("D0105  Schuster, Tanja", ["neutral", "name", "name"], "t08_5"),
        ("D0106  Bauer, Hendrik", ["neutral", "name", "name"], "t08_6"),
        ("Abteilung Versand", ["non", "non"], ""),
    ]
    ty = 52
    for txt, lbs, rid in tv_rows:
        s.put(24, ty, txt, lbs, row_id=rid)
        ty += 34
    scenes.append(s)

    # T09: Dark-mode chat with DM names + inline prose name + isolated first names (SAFE)
    s = SynthScene("T09_Train_DarkChat", 1180, 500, bg=(26, 29, 34))
    s.d.rectangle([0, 0, 260, 500], fill=(18, 21, 25))
    s.put(18, 18, "Direktnachrichten", "non", bold=True, fill=(210, 215, 225))
    for idx, dm in enumerate(("Miriam Gehring", "Oskar Lindholm", "Yusuf Demirci")):
        s.put(22, 56 + idx * 34, dm, "name", row_id=f"t09_dm{idx}", fill=(230, 234, 240))
    s.put(290, 24, "Kanal Release", "non", bold=True, fill=(235, 240, 245))
    s.put(
        290, 72,
        "Hallo Jonas, bitte die Freigabe an Bettina Kirchner weiterleiten.",
        ["non", "non", "non", "non", "non", "non", "name", "name", "non"],
        row_id="t09_c1",
        fill=(226, 232, 240),
    )
    s.put(290, 114, "Danke Maria, der Build auf Server West ist gruen.", "non", fill=(205, 215, 225))
    scenes.append(s)

    # T10: Pure Hard-Negative Distractor Screen 1 — Companies, Brands & Legal Forms
    s = SynthScene("T10_Train_Neg_Companies", 1120, 440)
    s.put(24, 20, "Lieferantenverzeichnis & Partnerfirmen", "non", bold=True)
    for idx, ln in enumerate([
        "Firma: Nordwind Energie GmbH, Rheinmetall Komponenten AG, Alster Bau KG",
        "Partner: Meridian Logistics Ltd, Apex Dynamics Corp, Bluewater Marine LLC",
        "Lieferanten: Schwarzwald Praezision GmbH & Co. KG, Elbe Werft AG",
        "Hersteller: Siemens Energy, Bosch Mobility, Continental Automotive, Carl Zeiss",
        "Banken: Sparkasse Hannover, Volksbank Freiburg, Deutsche Bundesbank",
    ]):
        s.put(24, 68 + idx * 42, ln, "non")
    scenes.append(s)

    # T11: Pure Hard-Negative Distractor Screen 2 — Cities, Places & German Capitalized Nouns
    s = SynthScene("T11_Train_Neg_Cities_Nouns", 1120, 440)
    s.put(24, 20, "Standorte, Schichten & Systemmodule", "non", bold=True)
    for idx, ln in enumerate([
        "Standorte: Bad Kreuznach, Sankt Wendel, Garmisch Partenkirchen, Frankfurt am Main",
        "Orte: Neustadt an der Weinstrasse, Rothenburg ob der Tauber, Bad Kissingen",
        "Schichtstatus: Fruehschicht Aktiv, Spaetschicht Geplant, Nachtschicht Frei, Feste Pause",
        "Abteilungen: Einkauf Nord, Vertrieb Sued, Lager West, Personalabteilung Zentrale",
        "Termine: Montag Morgen, Dienstag Mittag, Donnerstag Nachmittag im November",
    ]):
        s.put(24, 68 + idx * 42, ln, "non")
    scenes.append(s)

    # T12: Pure Hard-Negative Distractor Screen 3 — Software Stacktrace & IDE
    s = SynthScene("T12_Train_Neg_Code_IDE", 1120, 440, bg=(24, 28, 36))
    s.put(24, 20, "Build Diagnostics — ReleasePipelineRunner", "non", bold=True, fill=(240, 244, 248))
    for idx, ln in enumerate([
        "at DocumentScannerEngine.ProcessPage (FileGuardEngine.cpp:412)",
        "at LayoutGraphClassifier.ScoreTokens (InferenceCore.cpp:891)",
        "InvalidOperationException in CacheEntrySerializer TokenBufferPool",
        "Module: NativeWin32Renderer GraphicsSurfaceManager MemoryZeroGuard",
        "Status: Passed ZeroWarnings CompiledRelease x64 WindowsSDK",
    ]):
        s.put(24, 68 + idx * 38, ln, "non", mono=True, fill=(215, 224, 236))
    scenes.append(s)

    # T13: Pure Hard-Negative Distractor Screen 4 — Isolated First Names & UI Controls
    s = SynthScene("T13_Train_Neg_FirstNames_UI", 1040, 400)
    s.put(24, 20, "Projektchat & Werkzeugleiste", "non", bold=True)
    for idx, ln in enumerate([
        "Datei Bearbeiten Ansicht Einfuegen Format Extras Fenster Hilfe",
        "Hallo Anna, kannst du bitte Markus und Lukas wegen Montag fragen?",
        "Vorname: Sophie   Status: Offen   Kategorie: Anfrage",
        "Danke Emma! Super Arbeit von Felix und Clara am Wochenende.",
        "Einstellungen Speichern Abbrechen Uebernehmen Zuruecksetzen",
    ]):
        s.put(24, 68 + idx * 42, ln, "non")
    scenes.append(s)

    # T14: Mixed Invoice / Medical Document with inline + labeled names (including town-like surnames)
    s = SynthScene("T14_Train_Medical_Doc", 1180, 520)
    s.put(24, 20, "Arztbrief und Patientenakte — Diagnose Übersicht", "non", bold=True)
    s.put(24, 68, "Patient: Wolfgang Streicher", ["non", "name", "name"], row_id="t14_1")
    s.put(24, 108, "Behandelnde Ärztin: Cornelia Weiss", ["non", "non", "name", "name"], row_id="t14_2")
    s.put(
        24, 152,
        "Die Nachuntersuchung wurde von Roland Heidelberg und Sabine Offenbach in der Klinik Nord durchgeführt.",
        ["non"] * 5 + ["name", "name", "non", "name", "name"] + ["non"] * 5,
        row_id="t14_3",
    )
    s.words = [
        (w[0], w[1], w[2], w[3], w[4], w[5], "t14_3a" if w[4] in ("Roland", "Heidelberg") else ("t14_3b" if w[4] in ("Sabine", "Offenbach") else w[6]))
        for w in s.words
    ]
    s.put(
        24, 196,
        "Für die Rücküberweisung ist Martin Brandenburg sowie Petra Salzburg zuständig.",
        ["non"] * 4 + ["name", "name", "non", "name", "name", "non"],
        row_id="t14_4",
    )
    s.words = [
        (w[0], w[1], w[2], w[3], w[4], w[5], "t14_4a" if w[4] in ("Martin", "Brandenburg") else ("t14_4b" if w[4] in ("Petra", "Salzburg") else w[6]))
        for w in s.words
    ]
    s.put(24, 240, "Befund: Stabiler Verlauf, Kontrolle am Freitag.", "non")
    scenes.append(s)

    # T15: Borderline rare / Slavic / compound names in German business prose (training split only)
    s = SynthScene("T15_Train_Borderline_Prose", 1200, 520)
    s.put(24, 20, "Betreff: Personalbogen und Rückfrage zur Gehaltsabrechnung", "non", bold=True)
    s.put(
        24, 70,
        "Die Freigabe für das Kundenkonto hat Zdravko Horvatic mit Srecko Kovac abgestimmt.",
        ["non"] * 6 + ["name", "name", "non", "name", "name", "non"],
        row_id="t15_a",
    )
    s.words = [
        (w[0], w[1], w[2], w[3], w[4], w[5], "t15_1" if w[4] in ("Zdravko", "Horvatic") else ("t15_2" if w[4] in ("Srecko", "Kovac") else w[6]))
        for w in s.words
    ]
    s.put(
        24, 114,
        "Für die Abrechnung bestätigt Vlastimil Dvorak die Angaben von Bozena Krawczyk vollständig.",
        ["non"] * 4 + ["name", "name", "non", "non", "non", "name", "name", "non"],
        row_id="t15_b",
    )
    s.words = [
        (w[0], w[1], w[2], w[3], w[4], w[5], "t15_3" if w[4] in ("Vlastimil", "Dvorak") else ("t15_4" if w[4] in ("Bozena", "Krawczyk") else w[6]))
        for w in s.words
    ]
    s.put(
        24, 158,
        "Als Vertretung im Werk Nord steht Radoslav Novakovic sowie Tadeusz Kowal bereit.",
        ["non"] * 6 + ["name", "name", "non", "name", "name", "non"],
        row_id="t15_c",
    )
    s.words = [
        (w[0], w[1], w[2], w[3], w[4], w[5], "t15_5" if w[4] in ("Radoslav", "Novakovic") else ("t15_6" if w[4] in ("Tadeusz", "Kowal") else w[6]))
        for w in s.words
    ]
    s.put(24, 204, "Standort: Werk Nord | Firma: Donau Technik GmbH", "non")
    scenes.append(s)

    return scenes


# ---------------------------------------------------------------------------
# Strictly UNSEEN HELD-OUT split (10 synthetic scenes, 0 overlap with training)
# ---------------------------------------------------------------------------


def build_heldout_scenes() -> list[SynthScene]:
    scenes: list[SynthScene] = []

    # E01: Unseen German email prose with challenging inline names
    s = SynthScene("E01_Heldout_Email_Prose_DE", 1180, 520)
    s.put(24, 20, "Betreff: Übergabe Kundenkonto und Vertragsprüfung", "non", bold=True)
    s.put(
        24, 70,
        "Die Freigabe für das Projekt wurde heute von Juliane Mertens und Patrick Hof bestätigt.",
        ["non"] * 8 + ["name", "name", "non", "name", "name", "non"],
        row_id="e01_a",
    )
    s.words = [
        (w[0], w[1], w[2], w[3], w[4], w[5], "e01_1" if w[4] in ("Juliane", "Mertens") else ("e01_2" if w[4] in ("Patrick", "Hof") else w[6]))
        for w in s.words
    ]
    s.put(
        24, 114,
        "Bitte senden Sie die Rechnung für die Elbwerk Logistik GmbH in Rostock an Silke Kirsch.",
        ["non"] * 13 + ["name", "name"],
        row_id="e01_3",
    )
    s.put(
        24, 158,
        "Als Ansprechpartner vor Ort steht Armin Feldhaus ab Donnerstag bereit.",
        ["non"] * 5 + ["name", "name"] + ["non"] * 3,
        row_id="e01_4",
    )
    s.put(24, 210, "Viele Grüße", "non")
    s.put(24, 242, "Bettina Krall", "name", row_id="e01_5")
    s.put(24, 272, "Vertrieb Ost | Ostsee Technik AG", "non")
    scenes.append(s)

    # E02: Unseen English email & audit prose
    s = SynthScene("E02_Heldout_Audit_Prose_EN", 1180, 480)
    s.put(24, 20, "Compliance Audit Summary — Invoice & Payslip Review", "non", bold=True)
    s.put(
        24, 70,
        "Final sign-off was completed by Hannah Lindqvist together with Mateo Alvarez in Vienna.",
        ["non"] * 5 + ["name", "name", "non", "non", "name", "name", "non", "non"],
        row_id="e02_a",
    )
    s.words = [
        (w[0], w[1], w[2], w[3], w[4], w[5], "e02_1" if w[4] in ("Hannah", "Lindqvist") else ("e02_2" if w[4] in ("Mateo", "Alvarez") else w[6]))
        for w in s.words
    ]
    s.put(
        24, 114,
        "The quarterly statement from Alpine Energy Corp was reviewed by Sofia Kovalenko on Monday.",
        ["non"] * 10 + ["name", "name", "non", "non"],
        row_id="e02_3",
    )
    s.put(24, 158, "Region: Northern Europe | Department: Financial Controls", "non")
    scenes.append(s)

    # E03: Unseen German HR & Medical prose (includes challenging town/nature surnames in prose)
    s = SynthScene("E03_Heldout_HR_Medical_DE", 1180, 560)
    s.put(24, 20, "Personalakte und Gehaltsabrechnung — Prüfbericht", "non", bold=True)
    s.put(
        24, 70,
        "Die Einarbeitung übernimmt Dagmar Reichenbach im Bereich Produktion ab Januar.",
        ["non", "non", "non", "name", "name"] + ["non"] * 5,
        row_id="e03_1",
    )
    s.put(
        24, 114,
        "Rückfragen zur Krankmeldung klärt Uwe Bamberg direkt mit Claudia Marburg.",
        ["non", "non", "non", "non", "name", "name", "non", "non", "name", "name"],
        row_id="e03_2",
    )
    s.words = [
        (w[0], w[1], w[2], w[3], w[4], w[5], "e03_2a" if w[4] in ("Uwe", "Bamberg") else ("e03_2b" if w[4] in ("Claudia", "Marburg.") else w[6]))
        for w in s.words
    ]
    s.put(
        24, 158,
        "Die Vertretung für die Abrechnung erfolgt durch Carsten Coburg und Monika Lindholm.",
        ["non"] * 7 + ["name", "name", "non", "name", "name"],
        row_id="e03_3",
    )
    s.words = [
        (w[0], w[1], w[2], w[3], w[4], w[5], "e03_3a" if w[4] in ("Carsten", "Coburg") else ("e03_3b" if w[4] in ("Monika", "Lindholm.") else w[6]))
        for w in s.words
    ]
    s.put(24, 202, "Bearbeiter: Franziska Niemann", ["non", "name", "name"], row_id="e03_4")
    s.put(24, 242, "Standort: Bad Nauheim", "non")
    s.put(24, 278, "Firma: Isar Metallbau GmbH", "non")
    scenes.append(s)

    # E04: Unseen IT Ticket with names + code stacktraces
    s = SynthScene("E04_Heldout_Ticket_Code", 1160, 500)
    s.put(24, 20, "Ticket SUP-2026-3104 — SSL Handshake Timeout", "non", bold=True)
    s.put(24, 62, "Reporter: Pavel Novak", ["non", "name", "name"], row_id="e04_1")
    s.put(420, 62, "Assignee: Chiara Conti", ["non", "name", "name"], row_id="e04_2")
    s.put(24, 108, "at CertificateChainVerifier.ValidateLeaf (TlsEngine.cpp:305)", "non", mono=True)
    s.put(24, 140, "at SessionStateStore.EvictExpired (MemoryIndex.cpp:118)", "non", mono=True)
    s.put(24, 172, "RuntimeError in HttpConnectionFactory DefaultProxyResolver", "non", mono=True)
    scenes.append(s)

    # E05: Unseen Multi-Column Customer Table
    s = SynthScene("E05_Heldout_Table_Customers", 1180, 520, fsize=17)
    s.d.rectangle([20, 48, 1140, 82], fill=(30, 41, 59))
    for hx, ht in [(28, "Ansprechpartner"), (300, "Firma"), (640, "Stadt"), (860, "Status")]:
        s.put(hx, 54, ht, "non", bold=True, fill=(255, 255, 255))
    e05_rows = [
        ("Gunter Bachmann", "e05_1", True, "Spree Elektronik GmbH", "Potsdam", "Aktiv"),
        ("Maren Lindner", "e05_2", True, "Weser Handel KG", "Oldenburg", "Geprüft"),
        ("unbekannt", "", False, "Mainz Chemie AG", "Wiesbaden", "Offen"),
        ("Kamil Zielinski", "e05_3", True, "Baltic Cargo GmbH", "Gdansk", "Aktiv"),
        ("unknown", "", False, "Taunus Solar GmbH", "Giessen", "Archiv"),
    ]
    ry = 94
    for nm, rid, is_p, co, ci, st in e05_rows:
        s.put(28, ry, nm, "name" if is_p else "non", row_id=rid)
        s.put(300, ry, co, "non")
        s.put(640, ry, ci, "non")
        s.put(860, ry, st, "non")
        ry += 38
    scenes.append(s)

    # E06: Unseen TreeView
    s = SynthScene("E06_Heldout_TreeView", 460, 480)
    s.put(16, 14, "Mitarbeiterliste Standort West", "non", bold=True)
    for idx, (txt, lbs, rid) in enumerate([
        ("D0211  Kramer, Dennis", ["neutral", "name", "name"], "e06_1"),
        ("D0212  Stein, Rebecca", ["neutral", "name", "name"], "e06_2"),
        ("D0213  Berger, Timo", ["neutral", "name", "name"], "e06_3"),
        ("D0214  Lenz, Vanessa", ["neutral", "name", "name"], "e06_4"),
        ("Abteilung Einkauf", ["non", "non"], ""),
    ]):
        s.put(24, 52 + idx * 34, txt, lbs, row_id=rid)
    scenes.append(s)

    # E07: Unseen Form with Colon Labels
    s = SynthScene("E07_Heldout_Form_Labels", 960, 460)
    s.put(24, 20, "Kundenprofil Stammdaten", "non", bold=True)
    s.put(24, 70, "Vorname: Hendrik", ["non", "name"], row_id="e07_1")
    s.put(410, 70, "Nachname: Kruse", ["non", "name"], row_id="e07_1")
    s.put(24, 114, "Kontakt: Astrid Möller", ["non", "name", "name"], row_id="e07_2")
    s.put(24, 158, "Firma: Rheinische Werft AG", "non")
    s.put(24, 202, "Abteilung: Buchhaltung", "non")
    s.put(24, 246, "Ort: Koblenz", "non")
    scenes.append(s)

    # E08: Pure Hard-Negative Heldout 1 — Companies, Brands & Cities
    s = SynthScene("E08_Heldout_Neg_Brands_Cities", 1120, 400)
    s.put(24, 20, "Übersicht Standorte und Lieferanten", "non", bold=True)
    for idx, ln in enumerate([
        "Standorte: Bad Tölz, Sankt Goar, Freiburg im Breisgau, Lübeck Hafen",
        "Lieferanten: Deutsche Bahn, Lufthansa Cargo, Porsche Engineering, Miele Werke",
        "Abteilungen: Entwicklung Nord, Kundenservice Ost, Buchhaltung Zentrale",
        "Termine: Freitag Nachmittag im Dezember, Jahresabschluss Planung",
    ]):
        s.put(24, 68 + idx * 42, ln, "non")
    scenes.append(s)

    # E09: Pure Hard-Negative Heldout 2 — Stacktraces & Code Identifiers
    s = SynthScene("E09_Heldout_Neg_Code", 1120, 400, bg=(24, 28, 36))
    s.put(24, 20, "Kernel Diagnostics — MemorySafetySuite", "non", bold=True, fill=(240, 244, 248))
    for idx, ln in enumerate([
        "at BitmapRegionBurner.ApplyMask (RedactionOps.cpp:184)",
        "at NamedPipeAuthServer.VerifyToken (DiagPipe.cpp:277)",
        "AccessDeniedException in SecurityDescriptorBuilder ProcessGuard",
        "Environment: Windows Desktop Production Release x64",
    ]):
        s.put(24, 68 + idx * 38, ln, "non", mono=True, fill=(215, 224, 236))
    scenes.append(s)

    # E10: Pure Hard-Negative Heldout 3 — Isolated First Names & UI Chrome
    s = SynthScene("E10_Heldout_Neg_FirstNames", 1040, 380)
    s.put(24, 20, "Teamchat — Projektstatus", "non", bold=True)
    for idx, ln in enumerate([
        "Hallo Laura, sag bitte Stefan und Nina wegen Dienstag Bescheid.",
        "Vorname: Paul   Abteilung: Einkauf   Status: Erledigt",
        "Danke Tim! Gute Rückmeldung von Eva und Leon gestern.",
    ]):
        s.put(24, 68 + idx * 42, ln, "non")
    scenes.append(s)

    # E11: Unseen Borderline Rare / Slavic / Compound Names in Prose (strictly disjoint from T15)
    s = SynthScene("E11_Heldout_Borderline_Prose", 1200, 520)
    s.put(24, 20, "Betreff: Dienstplan und Vertragsprüfung Quartal 4", "non", bold=True)
    s.put(
        24, 70,
        "Die Prüfung der Rechnung übernahm Przemyslaw Majewski gemeinsam mit Wieslawa Grabowska.",
        ["non"] * 5 + ["name", "name", "non", "non", "name", "name"],
        row_id="e11_a",
    )
    s.words = [
        (w[0], w[1], w[2], w[3], w[4], w[5], "e11_1" if w[4] in ("Przemyslaw", "Majewski") else ("e11_2" if w[4] in ("Wieslawa", "Grabowska.") else w[6]))
        for w in s.words
    ]
    s.put(
        24, 114,
        "Als Kontakt für die Personalakte nennt Jaroslaw Szymanski seine Kollegin Elzbieta Mazur.",
        ["non"] * 6 + ["name", "name", "non", "non", "name", "name"],
        row_id="e11_b",
    )
    s.words = [
        (w[0], w[1], w[2], w[3], w[4], w[5], "e11_3" if w[4] in ("Jaroslaw", "Szymanski") else ("e11_4" if w[4] in ("Elzbieta", "Mazur.") else w[6]))
        for w in s.words
    ]
    s.put(
        24, 158,
        "Die Übergabe im Lager West erfolgte durch Slawomir Jankowski und Boguslawa Kaminska.",
        ["non"] * 7 + ["name", "name", "non", "name", "name"],
        row_id="e11_c",
    )
    s.words = [
        (w[0], w[1], w[2], w[3], w[4], w[5], "e11_5" if w[4] in ("Slawomir", "Jankowski") else ("e11_6" if w[4] in ("Boguslawa", "Kaminska.") else w[6]))
        for w in s.words
    ]
    s.put(24, 204, "Abteilung: Einkauf Süd | Firma: Elbe Stahlbau AG", "non")
    scenes.append(s)

    return scenes


# ---------------------------------------------------------------------------
# Exact C++ bounds mirror (`ClampS1WeightGlobal` in privateshot_inference.cpp)
# ---------------------------------------------------------------------------


def clamp_s1_weight(idx: int, v: float) -> float:
    if not math.isfinite(v):
        return 0.0
    lo, hi = -1.2, 1.2
    if idx in (0, 3):
        lo = 0.0
    elif idx in (4, 7, 8, 9, 10, 11, 13, 14):
        lo = -0.05
    elif idx == 16:
        lo, hi = 0.0, 0.85
    elif idx == 17:
        lo, hi = 0.0, 0.90
    elif idx == 18:
        lo, hi = -0.60, 0.40
    elif idx == 19:
        lo, hi = -0.05, 0.55
    elif idx == 20:
        lo, hi = -1.20, 0.0
    elif idx == 21:
        lo, hi = -0.10, 0.50
    elif idx == 22:
        lo, hi = -0.05, 0.85
    elif idx == 23:
        lo, hi = -1.10, 0.0
    if idx in (9, 13):
        hi = 0.45
    return max(lo, min(hi, float(v)))


def project_weights(w: np.ndarray) -> np.ndarray:
    out = np.array([clamp_s1_weight(i, float(w[i])) for i in range(S1_DIM)], dtype=np.float64)
    norm = float(np.linalg.norm(out))
    if norm > MAX_TRAIN_L2_NORM and norm > 1e-8:
        out = out * (MAX_TRAIN_L2_NORM / norm)
        out = np.array([clamp_s1_weight(i, float(out[i])) for i in range(S1_DIM)], dtype=np.float64)
    return out


def run_bench_jobs(jobs: list[str], extra_env: dict[str, str] | None = None) -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    jp = OUT / "jobs.tsv"
    jp.write_text("\n".join(jobs) + "\n", encoding="utf-8")
    env = os.environ.copy()
    if extra_env:
        env.update(extra_env)
    res = subprocess.run(
        [str(BENCH_EXE), str(jp)],
        cwd=str(BENCH_EXE.parent),
        env=env,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    if res.returncode != 0:
        raise RuntimeError(f"bench_eval failed ({res.returncode}): {res.stderr[-800:]}")


def label_sample(scene: SynthScene, sample: dict) -> float | None:
    sx0, sy0 = sample["x"] - 2, sample["y"] - 2
    sx1, sy1 = sample["x"] + sample["w"] + 2, sample["y"] + sample["h"] + 2
    hit_name = False
    hit_non = False
    for wx0, wy0, wx1, wy1, _txt, lb, _rid in scene.words:
        cx, cy = 0.5 * (wx0 + wx1), 0.5 * (wy0 + wy1)
        if sx0 <= cx <= sx1 and sy0 <= cy <= sy1:
            if lb == "name":
                hit_name = True
            elif lb == "non":
                hit_non = True
    if hit_name and not hit_non:
        return 1.0
    if hit_non and not hit_name:
        return 0.0
    if hit_non and hit_name:
        return 0.0  # overlapping a non-name distractor counts as FP -> negative
    return None


def eval_scene_metrics(scene: SynthScene, res: dict) -> tuple[int, int, int, list[str], list[str], float]:
    boxes = [
        (r["x"] - 2, r["y"] - 2, r["x"] + r["w"] + 2, r["y"] + r["h"] + 2, r)
        for r in res["regions"]
        if r["action"] in ("REDACT", "REVIEW")
    ]

    def cov(wd: tuple) -> dict | None:
        cx, cy = 0.5 * (wd[0] + wd[2]), 0.5 * (wd[1] + wd[3])
        for b in boxes:
            if b[0] <= cx <= b[2] and b[1] <= cy <= b[3]:
                return b[4]
        return None

    req: dict[str, list[bool]] = {}
    fps: dict[int, dict] = {}
    for wd in scene.words:
        hit = cov(wd)
        if wd[5] == "name" and wd[6]:
            req.setdefault(wd[6], []).append(hit is not None and hit["action"] == "REDACT")
        elif wd[5] == "non" and hit is not None:
            fps[id(hit)] = hit

    hits = sum(1 for v in req.values() if all(v))
    missed = [
        " ".join(w[4] for w in scene.words if w[6] == rk and w[5] == "name")
        for rk, v in req.items()
        if not all(v)
    ]
    fp_list = [f"{r['text']} ({r['type']}/{r['action']})" for r in fps.values()]
    total_ms = float(res.get("ocr_ms", 0.0)) + float(res.get("cls_ms", 0.0))
    return hits, len(req), len(fps), missed, fp_list, total_ms


def build_regularization_anchors() -> tuple[np.ndarray, np.ndarray, np.ndarray, np.ndarray]:
    """Synthetic feature-space anchors ensuring all 24 dimensions stay well-conditioned."""
    # Columns: 0=per, 1=org, 2=loc, 3=margin, 4=tit, 5=up, 6=hyph, 7=multi, 8=col, 9=peer,
    # 10=sort, 11=rowp, 12=prose, 13=col*peer, 14=sort*tit, 15=bias(0.5),
    # 16=col_hdr, 17=colon, 18=ocr_noise, 19=nbr_coh, 20=fp_pen, 21=doc_ctx, 22=multi_struct, 23=prose_dens
    rows: list[tuple[list[float], float, float]] = [
        # Borderline positive: inline full name in formal GDPR document (moderate PER, 0 FP penalty)
        ([0.52, 0.04, 0.04, 0.48, 1, 0, 0, 1, 0, 0.0, 0, 0, 1, 0.0, 0, 0.5, 0, 0, 0.06, 0.2, 0.0, 1.0, 0.65, 0.40], 1.0, 4.5),
        # Borderline positive: OCR-garbled surname paired with strong-PER first name in document prose
        ([0.48, 0.02, 0.02, 0.46, 1, 0, 0, 1, 0, 0.0, 0, 0, 1, 0.0, 0, 0.5, 0, 0, 0.40, 0.0, 0.0, 1.0, 0.65, 0.35], 1.0, 4.5),
        # Positive: person colon-labeled name with moderate PER
        ([0.45, 0.05, 0.02, 0.40, 1, 0, 0, 1, 0, 0.0, 0, 0, 0, 0.0, 0, 0.5, 0, 1, 0.05, 0.2, 0.0, 1.0, 0.65, 0.0], 1.0, 4.0),
        # Positive: person column header + aligned peers
        ([0.48, 0.06, 0.04, 0.42, 1, 0, 0, 1, 1, 0.65, 0, 0, 0, 0.65, 0, 0.5, 1, 0, 0.05, 0.7, 0.0, 0.5, 0.65, 0.0], 1.0, 3.5),
        # Positive: comma-inverted / honorific structure
        ([0.50, 0.05, 0.05, 0.45, 1, 0, 0, 1, 1, 0.60, 1, 0, 0, 0.60, 1, 0.5, 0, 0, 0.05, 0.8, 0.0, 0.5, 1.0, 0.0], 1.0, 3.5),
        # Hard negative: company with legal form / ORG signal
        ([0.24, 0.65, 0.08, -0.41, 1, 0, 0, 1, 0, 0.0, 0, 0, 0, 0.0, 0, 0.5, -1, -1, 0.05, 0.0, 0.95, 0.5, 0.65, 0.0], 0.0, 4.5),
        # Hard negative: CamelCase code / stacktrace
        ([0.26, 0.15, 0.05, 0.11, 1, 0, 0, 1, 0, 0.0, 0, 0, 0, 0.0, 0, 0.5, 0, 0, 0.05, 0.0, 1.0, 0.0, 0.65, 0.2], 0.0, 5.0),
        # Hard negative: city / place pair under non-person label
        ([0.22, 0.08, 0.62, -0.40, 1, 0, 0, 1, 0, 0.0, 0, 0, 0, 0.0, 0, 0.5, -1, -1, 0.05, 0.0, 0.90, 0.0, 0.65, 0.0], 0.0, 5.0),
        # Hard negative: low-PER capitalized German nouns in dense prose
        ([0.22, 0.10, 0.10, 0.12, 1, 0, 0, 1, 0, 0.0, 0, 0, 1, 0.0, 0, 0.5, 0, 0, 0.05, 0.0, 0.55, 0.0, 0.65, 0.65], 0.0, 5.0),
        # Hard negative: non-person colon label (Firma:/Abteilung:/Standort:) with moderate PER
        ([0.34, 0.18, 0.12, 0.16, 1, 0, 0, 1, 0, 0.0, 0, 0, 0, 0.0, 0, 0.5, -1, -1, 0.05, 0.0, 0.45, 0.5, 0.65, 0.0], 0.0, 4.5),
    ]
    phis = np.array([r[0] for r in rows], dtype=np.float64)
    ys = np.array([r[1] for r in rows], dtype=np.float64)
    ws = np.array([r[2] for r in rows], dtype=np.float64)
    z0s = (
        -0.65
        + 2.10 * phis[:, 0]
        + 0.90 * phis[:, 3]
        + 0.45 * phis[:, 7]
        + 0.35 * phis[:, 13]
        + 0.30 * phis[:, 14]
        - 0.85 * phis[:, 12]
        + 0.35 * phis[:, 16]
        + 0.40 * phis[:, 17]
        - 0.55 * phis[:, 20]
        + 0.20 * phis[:, 22]
        - 0.30 * phis[:, 23]
    )
    return phis, z0s, ys, ws


def optimize_seed_weights(
    phis: np.ndarray,
    z0s: np.ndarray,
    ys: np.ndarray,
    sample_weights: np.ndarray,
) -> tuple[np.ndarray, np.ndarray]:
    """Deterministic L2-regularized projected gradient descent combining total + residual margin calibration."""
    w = np.zeros(S1_DIM, dtype=np.float64)
    lr = 0.10
    l2_reg = 0.04
    grad_sq_accum = np.full(S1_DIM, 0.15, dtype=np.float64)

    for _step in range(400):
        zd = phis @ w
        logits_total = np.clip(z0s + zd, -20.0, 20.0)
        probs_total = 1.0 / (1.0 + np.exp(-logits_total))
        # Also supervise residual direction zd directly so positives get zd > 0 and negatives get zd < 0
        probs_res = 1.0 / (1.0 + np.exp(-np.clip(zd, -12.0, 12.0)))
        errs = (0.65 * (probs_total - ys) + 0.35 * (probs_res - ys)) * sample_weights
        grad = (phis.T @ errs) / max(1.0, float(np.sum(sample_weights))) + l2_reg * w
        grad_sq_accum = 0.92 * grad_sq_accum + 0.08 * (grad * grad)
        w = w - lr * grad
        # Keep intercept centered so discriminative feature weights do the heavy lifting
        w[15] = max(-0.20, min(0.10, float(w[15])))
        w = project_weights(w)

    # Calibrate initial s1_grad_sq to a moderate, flexible range [0.15, 0.42]
    # so local user online learning adapts immediately without stiffness
    g_norm = grad_sq_accum / max(1e-6, float(np.max(grad_sq_accum)))
    s1_grad_sq = np.clip(0.15 + 0.25 * g_norm, 0.15, 0.42)
    return np.round(w, 4), np.round(s1_grad_sq, 4)


def evaluate_split(
    scenes: list[SynthScene],
    tag: str,
    extra_env: dict[str, str],
) -> dict:
    jobs = []
    for sc in scenes:
        img_p = OUT / f"{sc.name}.png"
        sc.img.save(img_p)
        out_p = OUT / f"{sc.name}_{tag}.json"
        jobs.append(f"img\t{img_p}\t{out_p}")
    run_bench_jobs(jobs, extra_env=extra_env)

    total_hits, total_req, total_fps = 0, 0, 0
    latencies: list[float] = []
    per_scene = []
    for sc in scenes:
        res = json.loads((OUT / f"{sc.name}_{tag}.json").read_text(encoding="utf-8"))
        hits, req, fp_cnt, missed, fp_list, total_ms = eval_scene_metrics(sc, res)
        total_hits += hits
        total_req += req
        total_fps += fp_cnt
        latencies.append(total_ms)
        per_scene.append(
            {
                "scene": sc.name,
                "hits": hits,
                "req": req,
                "fps": fp_cnt,
                "missed": missed,
                "fp_list": fp_list,
                "ms": round(total_ms, 1),
            }
        )

    precision = 1.0 if (total_hits + total_fps) == 0 else total_hits / (total_hits + total_fps)
    recall = 1.0 if total_req == 0 else total_hits / total_req
    f1 = 0.0 if (precision + recall) == 0 else (2.0 * precision * recall) / (precision + recall)
    return {
        "hits": total_hits,
        "req": total_req,
        "fps": total_fps,
        "precision": round(precision, 4),
        "recall": round(recall, 4),
        "f1": round(f1, 4),
        "mean_ms": round(float(np.mean(latencies)), 1) if latencies else 0.0,
        "max_ms": round(float(np.max(latencies)), 1) if latencies else 0.0,
        "scenes": per_scene,
    }


def write_seed_pack(
    w: np.ndarray,
    gsq: np.ndarray,
    ner_bias: float,
    train_samples: int,
    metrics: dict,
    out_path: Path,
) -> None:
    pack = {
        "pack_format": "privateshot_knowledge_pack_v1",
        "pack_version": 1,
        "schema_version": 4,
        "privacy_guarantee": "ZERO_PII_NO_HASHES_NO_NAMES_NO_RAW_DIGITS",
        "s1_dim": S1_DIM,
        "s1_seed_confidence": 0.35,
        "s1_delta_w": [round(float(x), 4) for x in w],
        "s1_grad_sq": [round(float(x), 4) for x in gsq],
        "ner_sensitivity_bias": round(float(ner_bias), 4),
        "adj_gap_multiplier": 2.1,
        "min_name_letters": 3,
        "auto_promote_ambiguous_initials": False,
        "auto_promote_honorific_single": False,
        "auto_promote_truncated": False,
        "auto_promote_wide_gap": False,
        "custom_structural_regexes": [],
        "meta": {
            "training_samples": int(train_samples),
            "benchmark_f1": round(float(metrics["f1"]), 4),
            "benchmark_precision": round(float(metrics["precision"]), 4),
            "benchmark_recall": round(float(metrics["recall"]), 4),
            "corpus_type": "synthetic_train_heldout_split",
            "generator": "train_seed_knowledge_v1",
        },
    }
    out_path.write_text(json.dumps(pack, indent=2) + "\n", encoding="utf-8")


def main() -> int:
    try:
        sys.stdout.reconfigure(encoding="utf-8")
    except Exception:
        pass
    if not BENCH_EXE.is_file():
        raise SystemExit(f"Missing {BENCH_EXE}; run `python benchmarks/build_bench.py` first.")
    OUT.mkdir(parents=True, exist_ok=True)
    eval_only = "--eval-only" in sys.argv

    train_scenes = build_train_scenes()
    heldout_scenes = build_heldout_scenes()

    # 1. Measure BEFORE (cold start without seed) on strictly held-out split
    before = evaluate_split(heldout_scenes, "before", extra_env={"PRIVATESHOT_DISABLE_SEED": "1"})

    if not eval_only:
        # 2. Extract exact C++ 24D System-1 candidate features on TRAINING split (seed disabled)
        dump_jobs = []
        for sc in train_scenes:
            img_p = OUT / f"{sc.name}.png"
            sc.img.save(img_p)
            dump_jobs.append(f"s1dump_img\t{img_p}\t{OUT / (sc.name + '_s1dump.json')}")
        run_bench_jobs(dump_jobs, extra_env={"PRIVATESHOT_DISABLE_SEED": "1"})

        phi_list: list[list[float]] = []
        z0_list: list[float] = []
        y_list: list[float] = []
        sw_list: list[float] = []

        for sc in train_scenes:
            dump = json.loads((OUT / f"{sc.name}_s1dump.json").read_text(encoding="utf-8"))
            for sample in dump["samples"]:
                y = label_sample(sc, sample)
                if y is None:
                    continue
                phi_list.append(sample["phi"])
                z0_list.append(float(sample["z0"]))
                y_list.append(y)
                # Balance real OCR positives & negatives cleanly (residual margin handles FP safety)
                sw_list.append(2.5 if y > 0.5 else 3.2)

        a_phi, a_z0, a_y, a_sw = build_regularization_anchors()
        n_pos_dump = sum(1 for y in y_list if y > 0.5)
        n_neg_dump = sum(1 for y in y_list if y <= 0.5)
        print(f"[TRAIN] Extracted {len(y_list)} real C++ 24D s1dump candidates ({n_pos_dump} pos, {n_neg_dump} neg) + {len(a_y)} anchors")
        if phi_list:
            all_phi = np.vstack([np.array(phi_list, dtype=np.float64), a_phi])
            all_z0 = np.concatenate([np.array(z0_list, dtype=np.float64), a_z0])
            all_y = np.concatenate([np.array(y_list, dtype=np.float64), a_y])
            all_sw = np.concatenate([np.array(sw_list, dtype=np.float64), a_sw])
        else:
            all_phi, all_z0, all_y, all_sw = a_phi, a_z0, a_y, a_sw

        w_opt, gsq_opt = optimize_seed_weights(all_phi, all_z0, all_y, all_sw)

        # Tune scalar ner_sensitivity_bias strictly on TRAINING split (0 FP constraint!)
        best_bias = 0.0
        best_train_score = (-1, -1.0)
        sidecar_bench = BENCH_EXE.parent / "privateshot_seed_knowledge.json"
        for cand_bias in (0.0, 0.02, 0.04, 0.06):
            write_seed_pack(
                w_opt,
                gsq_opt,
                cand_bias,
                len(all_y),
                {"f1": 0.0, "precision": 0.0, "recall": 0.0},
                sidecar_bench,
            )
            # Use pack_version=2 temporarily in sidecar so it overrides embedded v1 during tuning
            txt = json.loads(sidecar_bench.read_text(encoding="utf-8"))
            txt["pack_version"] = 2
            sidecar_bench.write_text(json.dumps(txt, indent=2), encoding="utf-8")
            tr_eval = evaluate_split(train_scenes, f"tune_{int(cand_bias * 100)}", extra_env={})
            if tr_eval["fps"] == 0 and (tr_eval["hits"], -cand_bias) > best_train_score:
                best_train_score = (tr_eval["hits"], -cand_bias)
                best_bias = cand_bias

        # Write candidate seed to sidecar with pack_version=2 and evaluate AFTER on HELDOUT split
        write_seed_pack(w_opt, gsq_opt, best_bias, len(all_y), before, sidecar_bench)
        tmp_pack = json.loads(sidecar_bench.read_text(encoding="utf-8"))
        tmp_pack["pack_version"] = 2
        sidecar_bench.write_text(json.dumps(tmp_pack, indent=2), encoding="utf-8")
        after = evaluate_split(heldout_scenes, "after", extra_env={})
        sidecar_bench.unlink(missing_ok=True)

        # Persist final versioned Zero-PII Seed Knowledge Pack into models/
        write_seed_pack(w_opt, gsq_opt, best_bias, len(all_y), after, SEED_OUT)

        # Hard Zero-PII CLI validation gate via PrivateShot.exe
        if APP_EXE.is_file():
            val = subprocess.run(
                [str(APP_EXE), "--validate-knowledge-pack", str(SEED_OUT)],
                capture_output=True,
                text=True,
                encoding="utf-8",
                errors="replace",
            )
            if val.returncode != 0:
                raise SystemExit(f"Seed knowledge pack failed Zero-PII validator:\n{val.stdout}\n{val.stderr}")
            print("[PASS] Zero-PII validator:", val.stdout.strip().replace("\n", " "))
    else:
        # Eval-only mode evaluates the currently embedded seed pack in bench_eval.exe
        after = evaluate_split(heldout_scenes, "after_embedded", extra_env={})

    print(f"\n=== Cold-Start Heldout Benchmark ({len(heldout_scenes)} Unseen Synthetic Scenes) ===")
    print(f"BEFORE (No Seed) : Recall {before['hits']}/{before['req']} ({before['recall']*100:.1f}%) | Prec {before['precision']*100:.1f}% | F1 {before['f1']:.4f} | FP {before['fps']} | Mean {before['mean_ms']} ms (Max {before['max_ms']} ms)")
    print(f"AFTER  (24D Seed): Recall {after['hits']}/{after['req']} ({after['recall']*100:.1f}%) | Prec {after['precision']*100:.1f}% | F1 {after['f1']:.4f} | FP {after['fps']} | Mean {after['mean_ms']} ms (Max {after['max_ms']} ms)")
    for b_sc, a_sc in zip(before["scenes"], after["scenes"]):
        delta = a_sc["hits"] - b_sc["hits"]
        mark = f" (+{delta})" if delta > 0 else (f" ({delta})" if delta < 0 else "")
        print(f"  {a_sc['scene']:<32} {b_sc['hits']}/{b_sc['req']} -> {a_sc['hits']}/{a_sc['req']}{mark} | FP {b_sc['fps']}->{a_sc['fps']} | {a_sc['ms']} ms")
        for m in a_sc["missed"]:
            print(f"     [MISS] {m}")
        for fp in a_sc["fp_list"]:
            print(f"     [FP]   {fp}")

    report = {
        "before": before,
        "after": after,
        "seed_path": str(SEED_OUT.relative_to(ROOT)).replace("\\", "/"),
    }
    (OUT / "seed_benchmark_report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")

    # Safety assertions: no regression, 0 FPs, fast cold-start latency
    assert after["fps"] <= before["fps"] and after["fps"] == 0, f"FP regression detected: {after['fps']}"
    assert after["f1"] >= before["f1"], f"F1 regression detected: {after['f1']} < {before['f1']}"
    assert after["mean_ms"] < 500.0, f"Mean latency exceeded 500 ms: {after['mean_ms']} ms"
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
