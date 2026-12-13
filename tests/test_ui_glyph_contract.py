"""The UI must not depend on GDI+ font linking for its status marks.

Segoe UI carries none of the marks the UI prefixes to status lines (measured
against segoeui.ttf: U+2713, U+2715, U+26A0, U+26A1, U+2298, U+2328,
U+21E7/U+21E9, U+21BA/U+21BB, U+21B6/U+21B7, U+25B6/U+25C0/U+25BE/U+25B8/U+25C2,
U+2460-U+2462 are absent; only seguisym.ttf has them). A `DrawString` with the primary family therefore
resolves them through font linking, and the glyph depends on the installed font
set: on the release node U+2298 drew the slashed circle, on the wave-14 node at
12 px bold it drew a keyboard - which is what `check_showcase_freshness.py`
reported as drift over all four public PNGs.

The contract: a string that uses such a mark is drawn through
`privateshot::ui::DrawText` (same size/style in "Segoe UI Symbol"), and no
`DrawString` call receives a mark-bearing literal. The first test is the
regression guard for the literal case, the second pins the runtime carriers
(status banner, badge labels, hotkey pills, toast, status bar, knowledge-hub
message) that no source scan can see.
"""
from __future__ import annotations

import re
from pathlib import Path

from tests.app_source import app_source

REPO_ROOT = Path(__file__).resolve().parent.parent
NATIVE = REPO_ROOT / "src" / "native"

# The measured gap between segoeui.ttf and seguisym.ttf (ui_text.cpp).
MARKS = {
    0x21B6, 0x21B7, 0x21E7, 0x21E9, 0x21BA, 0x21BB, 0x2298, 0x2328,
    0x2460, 0x2461, 0x2462,
    0x25B6, 0x25B8, 0x25C0, 0x25C2, 0x25BE,
    0x26A0, 0x26A1, 0x2713, 0x2715,
}
ESC = re.compile(r"\\u([0-9A-Fa-f]{4})")
CALL = re.compile(r"\bDrawString\s*\(")


def _first_argument(text: str, start: int) -> str:
    """The text of a call's first argument; string literals are opaque."""
    depth = 1
    out = []
    i = start
    while i < len(text):
        ch = text[i]
        if ch == '"':
            j = i + 1
            while j < len(text) and text[j] != '"':
                j += 2 if text[j] == "\\" else 1
            out.append(text[i:j + 1])
            i = j + 1
            continue
        if ch in "([{":
            depth += 1
        elif ch in ")]}":
            depth -= 1
            if depth == 0:
                break
        elif ch == "," and depth == 1:
            break
        out.append(ch)
        i += 1
    return "".join(out)


def _mark_literals(path: Path) -> list[tuple[int, list[int]]]:
    """(line number, linked marks) for every DrawString call whose first argument carries one."""
    text = path.read_text(encoding="utf-8", errors="replace")
    found = []
    for match in CALL.finditer(text):
        arg = _first_argument(text, match.end())
        marks = [int(h, 16) for h in ESC.findall(arg) if int(h, 16) in MARKS]
        if marks:
            found.append((text.count("\n", 0, match.start()) + 1, marks))
    return found


def test_no_drawstring_call_receives_a_font_linked_mark():
    offenders = []
    # The app shell's drawing code lies in its part headers (win32_*.h).
    for path in sorted(NATIVE.glob("*.cpp")) + sorted(NATIVE.glob("*.h")):
        for line, marks in _mark_literals(path):
            offenders.append(f"{path.name}:{line} ({', '.join(f'U+{m:04X}' for m in marks)})")
    assert not offenders, (
        "these DrawString calls hand a mark Segoe UI lacks to font linking; "
        "draw them through ui::DrawText instead: " + "; ".join(offenders)
    )


def test_the_runtime_mark_carriers_use_the_symbol_family():
    """Strings built at runtime cannot be found by the literal scan; pin the carriers."""
    cases = {
        "file_guard_ui.cpp": [
            "status_banner_.c_str()",
            "StatusBadgeLabel(f.status)",
            "title_line.c_str()",  # "(2 Seiten geprüft, 1 nicht geprüft ⚠)"
        ],
        "dialogs_ui.cpp": [
            "status_txt.c_str()",
            "presets[i].label",
            "kh_msg.c_str()",
            "bottom_line.c_str()",  # isolated-learning verdict starts with ✓/⚠
        ],
        "main_win32.cpp": [
            "g_app->toast.text.c_str()",
            "g_app->last_learn_banner.c_str()",
            "sb.label.c_str()",  # status bar carries the hotkey-conflict ⚠
            "hc.badge.c_str()",  # hero card badge carries the hotkey ⚠
        ],
        "studio_ui.cpp": [
            "hovered_rb->tooltip",  # "Schritt-Nummern ①②③ (N)"
            "title.c_str()",  # layer row "Schritt ③"
            "b.label.c_str()",  # header buttons carry "Ansicht ▾"/"Schutz ▾"
            "tog_lbl",  # sidebar toggle "Ebenen ▸"/"◂ Ebenen"
            "cp.label.c_str()",  # context pills carry "Nächster Schritt: ①②③"
        ],
    }
    # The shell's carriers lie in its parts, so its unit is read with them in place.
    sources = {name: (NATIVE / name).read_text(encoding="utf-8", errors="replace") for name in cases}
    sources["main_win32.cpp"] = app_source()
    missing = []
    for name, carriers in cases.items():
        for carrier in carriers:
            marker = re.compile(r"ui::DrawText\(\s*gr,\s*" + re.escape(carrier))
            if not marker.search(sources[name]):
                missing.append(f"{name}: {carrier} is not drawn through ui::DrawText")
    assert not missing, "; ".join(missing)


def test_the_symbol_set_is_the_measured_font_gap():
    """The decision set is data, not a guess: every case value is in the measured gap."""
    source = (NATIVE / "ui_text.cpp").read_text(encoding="utf-8")
    cases = {int(h, 16) for h in re.findall(r"case\s+0x([0-9A-Fa-f]{4})", source)}
    assert cases == MARKS
