"""F1 opens the manual (block L, acceptance L1-L4).

Source guards. The behavior lives in one branch of the window procedure and in the
action dispatcher, and both are read here the way a reader of the code would.
"""

from __future__ import annotations

import re
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
NATIVE = ROOT / "src" / "native"


def text(name: str) -> str:
    return (ROOT / name).read_text(encoding="utf-8")


def f1_branch() -> str:
    """The WM_KEYDOWN code from the F1 test up to the next key the procedure tests."""
    keydown = text("src/native/win32_wndproc.h").split("case WM_KEYDOWN: {", 1)[1]
    return keydown.split("if (wParam == VK_F1) {", 1)[1].split("if (wParam == VK_", 1)[0]


def action_arm(button: str) -> str:
    dispatch = text("src/native/win32_action_dispatch.h")
    return dispatch.split(f"id == {button}) {{", 1)[1].split("}} else if (id ==", 1)[0]


def test_l1_f1_opens_the_manual() -> None:
    branch = f1_branch()
    assert "TriggerAction(hwnd, ID_BTN_HELP);" in branch, branch
    assert "RunAboutDialog" not in branch and "ID_BTN_ABOUT" not in branch, branch
    # The command F1 calls is the manual's own button command, and that one opens the manual.
    assert "OpenHelpHtml(hwnd);" in action_arm("ID_BTN_HELP")
    assert "RunAboutDialog(hwnd);" in action_arm("ID_BTN_ABOUT")


def test_l2_the_info_dialog_keeps_its_ways() -> None:
    wndproc = text("src/native/win32_wndproc.h")
    menus = text("src/native/win32_menus_dialogs.h")
    # The brand in the header, the system menu, the menu entry and the button command.
    assert "if (ContainsPoint(lo.brand_rect, fx, fy)) new_hdr = ID_BTN_ABOUT;" in wndproc
    assert "AppendMenuW(hSys, MF_STRING, IDM_SYS_ABOUT," in wndproc
    system_entry = wndproc.split("if ((wParam & 0xFFF0) == IDM_SYS_ABOUT) {", 1)[1].split("}", 1)[0]
    assert "RunAboutDialog(hwnd);" in system_entry
    assert "else if (cmd == 3043) { TriggerAction(hwnd, ID_BTN_ABOUT); return; }" in menus
    assert "RunAboutDialog(hwnd);" in action_arm("ID_BTN_ABOUT")


def test_l3_docs_name_f1_at_the_manual() -> None:
    menus = text("src/native/win32_menus_dialogs.h")
    manual_entry = re.search(r'AppendMenuW\(hMenu, MF_STRING, 3042, (L"[^"]*")\);', menus)
    about_entry = re.search(r'AppendMenuW\(hMenu, MF_STRING, 3043, (L"[^"]*")\);', menus)
    assert manual_entry and manual_entry.group(1).endswith('\\tF1"'), "the manual's menu entry does not name F1"
    assert about_entry and "\\tF1" not in about_entry.group(1), "the info dialog's menu entry still names F1"

    help_html = text("PrivateShot_Hilfe.html")
    manual_rows = [row for row in re.findall(r"<tr>(.*?)</tr>", help_html, re.S) if 'class="kbd">F1</span>' in row]
    assert len(manual_rows) == 1, f"{len(manual_rows)} rows of the help name F1"
    assert "Handbuch" in manual_rows[0] and "Über PrivateShot" not in manual_rows[0], manual_rows[0]

    wiki = text("docs/wiki/Einstellungen-und-Schutzebenen.md")
    wiki_row = re.search(r"^\| `F1` \|(.*?)\|$", wiki, re.M)
    assert wiki_row and "Handbuch" in wiki_row.group(1) and "Über PrivateShot" not in wiki_row.group(1)

    changelog = text("CHANGELOG.md").split("## [Unreleased]", 1)[1].split("\n## [", 1)[0]
    assert re.search(r"`F1`.*[Hh]andbuch", changelog), "the changelog does not say what F1 opens now"


def test_l4_missing_manual_opens_no_browser() -> None:
    """F1 ends in the opener that checks the file first - the same opener for every way."""
    paint = text("src/native/win32_main_window_paint.h")
    opener = paint.split("void OpenHelpHtml(HWND owner_hwnd) {", 1)[1].split("\n}\n", 1)[0]
    not_found = opener.split("if (attr == INVALID_FILE_ATTRIBUTES", 1)[1].split("return;", 1)[0]
    message = re.search(r'MessageBoxW\(owner_hwnd, (L"[^"]*")', not_found)
    assert message and "nicht neben der Anwendung gefunden" in message.group(1), not_found
    assert "ShellExecuteW" not in not_found
    assert "\\" not in message.group(1) and ":" not in message.group(1), "the message names a path"
    # And every check stands before the one call that could open a window.
    assert opener.index("GetFileAttributesW(") < opener.index("ShellExecuteW(")
    assert opener.count("ShellExecuteW(") == 1
