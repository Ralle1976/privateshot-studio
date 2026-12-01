"""Candidate span construction for the d1-2B deep scan (tokens -> candidate boxes)."""

from __future__ import annotations

import re
from typing import Any

from PIL import Image

UI_CHROME_WORDS = frozenset(
    {
        "datei", "bearbeiten", "ansicht", "hilfe", "dashboard", "aufträge", "auftraege",
        "mitarbeiter", "sonstiges", "stammdaten", "einstellungen", "anlegen", "entfernen",
        "drucken", "filter", "suchen", "speichern", "abbrechen", "schließen", "schliessen",
        "auswertungen", "zeitplaner", "urlaubsplaner", "urlaubsanträge", "buchungsliste",
        "tagesübersicht", "anwesenheitsliste", "jahresabschluss", "monatsabschluss",
        "freigabemanager", "vorname", "nachname", "personalnummer", "geburtsdatum",
        "kürzel", "kuerzel", "einstelldatum", "abteilung", "abteilungen", "qualifikation",
        "zeitmodell", "status", "fertigung", "montage", "büro", "buero", "verwaltung",
        "vertrieb", "buchhaltung", "einkauf", "lager", "lagerhalle", "logistik", "zentrale",
        "personal", "kundenservice", "systemverwaltung", "schichtmodelle", "kostenstellen",
        "firmenstamm", "baumansicht", "hotel", "gmbh", "ag", "kg", "ohg", "gbr", "ug",
        "testo", "tester", "tst", "unbekannt", "muster", "musterfirma",
        "aktiv", "ausgeschieden", "inaktiv", "schüler", "schueler", "facharbeiter",
        "meister", "bürokraft", "buerokraft", "bauleiter", "inhaber", "küchenchef",
        "servicekraft", "auszubildender", "festanstellung", "woche", "wochen",
        "monatsmodell", "überstunden", "auszahlen", "zeiterfassung",
        "ordner", "gruppe", "gruppen", "alle", "gesamt", "übersicht", "uebersicht",
        "auftrag", "schicht", "reguläre", "regulaere", "genehmigt", "normalzeit",
        "gebucht", "offen", "geprüft", "geprueft", "frühschicht", "spätschicht",
        "nachtschicht", "feste", "pause", "cluster", "server", "production", "staging", "environment",
        "datum", "kommen", "gehen", "soll", "ist", "saldo", "bemerkung", "projekt",
        "mo", "di", "mi", "do", "fr", "sa", "so",
    }
)

TREE_GLYPHS = " \t\r\n▸▾►▼▹▿►•·‣⁃+|-–—│├└┌┐┘┤┬┴┼<>()[]{}«»„“”‚‘’\"'.,:;!?@#§*~"


def norm_tokens(raw_tokens: Any, max_tokens: int = 4000) -> list[dict[str, Any]]:
    """Normalize untrusted token payloads; malformed entries are skipped, not fatal."""
    out: list[dict[str, Any]] = []
    if not isinstance(raw_tokens, (list, tuple)):
        return out
    for idx, t in enumerate(raw_tokens[:max_tokens]):
        if isinstance(t, dict):
            try:
                out.append(
                    {
                        "id": int(t.get("id", idx)),
                        "x": max(0, int(t["x"])),
                        "y": max(0, int(t["y"])),
                        "w": max(0, int(t["w"])),
                        "h": max(0, int(t["h"])),
                        "line_id": int(t.get("line_id", 0)),
                        "block_id": int(t.get("block_id", 0)),
                        "text": str(t.get("text", "")),
                    }
                )
            except (KeyError, TypeError, ValueError):
                continue
        elif isinstance(t, (list, tuple)) and len(t) >= 7:
            try:
                out.append(
                    {
                        "id": idx,
                        "x": max(0, int(t[0])),
                        "y": max(0, int(t[1])),
                        "w": max(0, int(t[2])),
                        "h": max(0, int(t[3])),
                        "line_id": int(t[4]),
                        "block_id": int(t[5]),
                        "text": str(t[6]),
                    }
                )
            except (TypeError, ValueError):
                continue
    return out


def norm_regions(raw_regions: Any, max_regions: int = 500) -> list[dict[str, Any]]:
    """Normalize untrusted region payloads; entries without usable geometry are skipped."""
    out: list[dict[str, Any]] = []
    if not isinstance(raw_regions, (list, tuple)):
        return out
    for r in raw_regions[:max_regions]:
        if not isinstance(r, dict):
            continue
        try:
            out.append(
                {
                    "x": int(r["x"]),
                    "y": int(r["y"]),
                    "w": int(r["w"]),
                    "h": int(r["h"]),
                    "text": str(r.get("text", "")),
                    "action": str(r.get("action", "")),
                    "data_type": str(r.get("data_type", "")),
                }
            )
        except (KeyError, TypeError, ValueError):
            continue
    return out


def clean_alpha_token(raw: str) -> str:
    """Strips tree glyphs, glued icon digits/letters ('8Müller' -> 'Müller'), and sort prefixes."""
    s = raw.strip(TREE_GLYPHS)
    s = re.sub(r"^\d{1,6}[-_./]*", "", s).strip(TREE_GLYPHS)
    # If OCR glued a single uppercase icon char ('O', 'Q', 'B', 'I', 'L') onto a TitleCase word ('OMüller' -> 'Müller')
    if len(s) >= 4 and s[0].isupper() and s[1].isupper() and s[2:].islower() and s[0] in "OQBILTF":
        s = s[1:]
    return s


def build_candidates_from_tokens_and_regions(
    tokens: list[dict[str, Any]],
    existing_regions: list[dict[str, Any]],
    max_candidates: int = 40,
) -> list[dict[str, Any]]:
    """Builds prioritized candidate spans with compact sibling/row hints so 1 single forward pass (~5s) covers the screen."""
    seen_boxes: set[tuple[int, int, int, int]] = set()
    cid = 0

    redacted_boxes = [
        (r["x"] - 2, r["y"] - 2, r["x"] + r["w"] + 2, r["y"] + r["h"] + 2, r.get("data_type", ""))
        for r in existing_regions
        if r.get("action") == "REDACT"
    ]

    def is_redacted(x: int, y: int, w: int, h: int) -> bool:
        cx, cy = x + w * 0.5, y + h * 0.5
        return any(bx0 <= cx <= bx1 and by0 <= cy <= by1 for bx0, by0, bx1, by1, _ in redacted_boxes)

    def is_person_redacted(x: int, y: int, w: int, h: int) -> bool:
        cx, cy = x + w * 0.5, y + h * 0.5
        return any(bx0 <= cx <= bx1 and by0 <= cy <= by1 and dt == "FULL_NAME" for bx0, by0, bx1, by1, dt in redacted_boxes)

    by_line: dict[int, list[dict[str, Any]]] = {}
    for t in tokens:
        by_line.setdefault(int(t["line_id"]), []).append(t)

    line_summary: dict[int, str] = {}
    line_first_alpha_x: dict[int, int] = {}
    line_has_person: dict[int, bool] = {}
    all_alpha_xs: list[tuple[int, int]] = []

    for lid, ltoks in by_line.items():
        ltoks.sort(key=lambda z: int(z["x"]))
        s_txt = " ".join(str(x.get("text", "")).strip() for x in ltoks if str(x.get("text", "")).strip() != "\ufffd")
        line_summary[lid] = s_txt[:68]
        line_has_person[lid] = any(is_person_redacted(int(t["x"]), int(t["y"]), int(t["w"]), int(t["h"])) for t in ltoks)
        for t in ltoks:
            raw = str(t.get("text", "")).strip()
            cl = clean_alpha_token(raw)
            # Ignore 1-letter non-initial tree-line/icon OCR noise ('L', 'T', 'F', 'v', 'o')
            if len(cl) >= 2 and sum(1 for c in cl if c.isalpha()) >= 2 and sum(1 for c in cl if c.isdigit()) == 0:
                if lid not in line_first_alpha_x:
                    line_first_alpha_x[lid] = int(t["x"])
                if cl[0].isupper():
                    all_alpha_xs.append((lid, int(t["x"])))

    def peer_stats(lid: int, x: int) -> tuple[bool, int]:
        fx = line_first_alpha_x.get(lid, x)
        tok_peers = {ol for ol, ox in all_alpha_xs if ol != lid and abs(ox - x) <= 26}
        line_peers = {ol for ol, ox in line_first_alpha_x.items() if ol != lid and abs(ox - fx) <= 26}
        person_peers = sum(1 for ol in (tok_peers | line_peers) if line_has_person.get(ol, False))
        aligned = (len(tok_peers) >= 2) or (len(line_peers) >= 2)
        return aligned, person_peers

    review_cands: list[dict[str, Any]] = []
    for idx, r in enumerate(existing_regions):
        if r.get("action") == "REVIEW" and r.get("text"):
            bx = (int(r["x"]), int(r["y"]), int(r["w"]), int(r["h"]))
            seen_boxes.add(bx)
            review_cands.append(
                {
                    "id": f"rev_{idx}",
                    "reg_idx": idx,
                    "x": bx[0],
                    "y": bx[1],
                    "w": bx[2],
                    "h": bx[3],
                    "text": str(r["text"]),
                    "ctx": "",
                    "kind": "review",
                    "prio": 100,
                }
            )

    unmarked_cands: list[dict[str, Any]] = []
    ordered_lids = sorted(by_line, key=lambda line_key: min(int(x["y"]) for x in by_line[line_key]))

    for lid in ordered_lids:
        ltoks = by_line[lid]
        word_items: list[dict[str, Any]] = []
        had_sort_prefix = False
        for t in ltoks:
            raw = str(t.get("text", "")).strip()
            if not raw or raw == "\ufffd":
                continue
            if "@" in raw or "http" in raw.lower() or raw.endswith(":"):
                had_sort_prefix = False
                word_items.append({"sep": True})
                continue
            digits = sum(1 for c in raw if c.isdigit())
            alphas = sum(1 for c in raw if c.isalpha())
            if alphas == 0 and digits == 0:
                if any(p in raw for p in ("(", ")", "[", "]", "|", "/")):
                    word_items.append({"sep": True})
                continue
            if digits >= 2 and alphas <= 2 and len(raw) <= 8:
                had_sort_prefix = True
                word_items.append({"sep": True})
                continue
            cl = clean_alpha_token(raw)
            cl_alphas = sum(1 for c in cl if c.isalpha())
            cl_digits = sum(1 for c in cl if c.isdigit())
            # Skip 1-char tree-line/icon OCR noise ('L', 'T', 'F', 'v', '8') while preserving had_sort_prefix!
            if cl_alphas < 2 or cl_digits > 0:
                if len(raw) > 2:
                    had_sort_prefix = False
                    word_items.append({"sep": True})
                continue
            red = is_redacted(int(t["x"]), int(t["y"]), int(t["w"]), int(t["h"]))
            word_items.append(
                {
                    "sep": False,
                    "tok": t,
                    "clean": cl,
                    "red": red,
                    "pref": had_sort_prefix,
                    "has_paren": "(" in raw or ")" in raw,
                    "has_comma": "," in raw,
                }
            )
            had_sort_prefix = False
            if raw.endswith(")") or raw.endswith("]"):
                word_items.append({"sep": True})

        groups: list[list[dict[str, Any]]] = []
        for wi in word_items:
            if wi.get("sep"):
                if groups and groups[-1]:
                    groups.append([])
                continue
            if not groups or not groups[-1]:
                if not groups:
                    groups.append([wi])
                else:
                    groups[-1].append(wi)
            else:
                prev_t = groups[-1][-1]["tok"]
                cur_t = wi["tok"]
                gap = int(cur_t["x"]) - (int(prev_t["x"]) + int(prev_t["w"]))
                max_g = max(38, int(max(int(prev_t["h"]), int(cur_t["h"])) * 2.8))
                if 0 <= gap <= max_g and not wi["has_paren"]:
                    groups[-1].append(wi)
                else:
                    groups.append([wi])

        def emit_span(items: list[dict[str, Any]], lid: int, line_tokens: list[dict[str, Any]]) -> None:
            nonlocal cid
            if not items or all(it["red"] for it in items):
                return
            words = [it["clean"] for it in items]
            if not any(w and w[0].isupper() for w in words):
                return
            if any(w.lower() in UI_CHROME_WORDS for w in words):
                return
            t0 = items[0]["tok"]
            aligned, p_peers = peer_stats(lid, int(t0["x"]))
            had_pref = any(it["pref"] for it in items)
            has_comma = any(it["has_comma"] for it in items)
            is_comp = any(("-" in w or "_" in w) and len(w) >= 5 for w in words)

            if len(items) == 1 and not (is_comp or had_pref or aligned):
                return

            x0 = min(int(it["tok"]["x"]) for it in items)
            y0 = min(int(it["tok"]["y"]) for it in items)
            x1 = max(int(it["tok"]["x"]) + int(it["tok"]["w"]) for it in items)
            y1 = max(int(it["tok"]["y"]) + int(it["tok"]["h"]) for it in items)
            bx = (x0, y0, x1 - x0, y1 - y0)
            if bx in seen_boxes:
                return
            seen_boxes.add(bx)

            prio = (
                (40 if p_peers >= 1 else 0)
                + min(20, p_peers * 5)
                + (20 if len(items) >= 2 else 0)
                + (15 if had_pref else 0)
                + (12 if has_comma else 0)
                + (10 if aligned else 0)
            )
            hints: list[str] = []
            if p_peers >= 1:
                hints.append(f"tree/list peer of {p_peers} persons")
            elif had_pref:
                hints.append("code-prefixed node")
            elif len(line_tokens) > len(items) + 1 and line_summary.get(lid):
                hints.append(f"row: '{line_summary[lid][:42]}'")
            ctx = f"[{'; '.join(hints)}]" if hints else ""

            unmarked_cands.append(
                {
                    "id": f"new_{cid}",
                    "x": bx[0],
                    "y": bx[1],
                    "w": bx[2],
                    "h": bx[3],
                    "text": ", ".join(words[:2]) if (has_comma and len(words) == 2 and items[0]["has_comma"]) else " ".join(words),
                    "ctx": ctx,
                    "kind": "unmarked",
                    "prio": prio,
                }
            )
            cid += 1

        for grp in groups:
            if not grp:
                continue
            if len(grp) <= 3:
                if len(grp) == 3 and grp[2]["clean"].lower() in UI_CHROME_WORDS:
                    emit_span(grp[:2], lid, ltoks)
                elif len(grp) == 3 and grp[0]["clean"].lower() in UI_CHROME_WORDS:
                    emit_span(grp[1:], lid, ltoks)
                else:
                    emit_span(grp, lid, ltoks)
            else:
                for k in range(len(grp) - 1):
                    w_a, w_b = grp[k]["clean"], grp[k + 1]["clean"]
                    if w_a[0].isupper() and w_b[0].isupper() and w_a.lower() not in UI_CHROME_WORDS and w_b.lower() not in UI_CHROME_WORDS:
                        emit_span([grp[k], grp[k + 1]], lid, ltoks)

    # Sort unmarked candidates by structural priority (preserving reading order on ties) and cap so 1 single pass runs in ~5s!
    unmarked_cands.sort(key=lambda c: (-int(c["prio"]), int(c["y"]), int(c["x"])))
    keep_n = max(0, max_candidates - len(review_cands))
    chosen = review_cands + sorted(unmarked_cands[:keep_n], key=lambda c: (int(c["y"]), int(c["x"])))
    return chosen[:max_candidates]


def crop_to_active_region(rgb: Image.Image, cands: list[dict[str, Any]]) -> Image.Image:
    if not cands:
        return rgb
    w, h = rgb.size
    if w * h < 600 * 600:
        return rgb
    x0 = max(0, min(int(c["x"]) for c in cands) - 80)
    y0 = max(0, min(int(c["y"]) for c in cands) - 80)
    x1 = min(w, max(int(c["x"]) + int(c["w"]) for c in cands) + 80)
    y1 = min(h, max(int(c["y"]) + int(c["h"]) for c in cands) + 80)
    crop_area = (x1 - x0) * (y1 - y0)
    if crop_area > 0 and crop_area <= 0.60 * (w * h):
        return rgb.crop((x0, y0, x1, y1))
    return rgb
