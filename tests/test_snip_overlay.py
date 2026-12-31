"""Tests for the capture overlay.

The overlay freezes the screen, darkens a second copy of it and lets the user
pick what to capture: drag a frame, click a window, double-click a monitor,
Enter for everything, Esc to cancel - with the mouse, or with the keyboard
(block I: arrows move a point, Shift+Arrow spans an area, the jump keys change
monitor). It is the one place where the whole screen sits in RAM as pixels, so
the native self-test proves the darkened copy is zeroed and every pick is cut
to the virtual desktop, and it drives the real window procedure through every
way a pick can end. The source guards keep the overlay in its own module, keep
the screen pixels out of every file, and keep the keyboard on the path of the
mouse: one hit test, one frame, one take-over.
"""

from __future__ import annotations

import re
import struct
import subprocess
from collections.abc import Callable
from pathlib import Path

import pytest

from tests.app_source import app_source

REPO_ROOT = Path(__file__).resolve().parent.parent
EXE = REPO_ROOT / "build" / "PrivateShot.exe"
NATIVE = REPO_ROOT / "src" / "native"
SKIP_LINE = "[SKIP] snip_overlay self-test: no interactive desktop in this session"
RUN_SIGNATURE = "bool RunInteractiveSnipOverlay("


PROOF_NAME = "privateshot_capture_overlay_keys.png"
PROOF_LINE = r"overlay keys proof: (\d+) x (\d+) px, narrow monitor (\d+) px, long key hints from (\d+) px"


@pytest.fixture(scope="module")
def snip_overlay_proof_dir(tmp_path_factory: pytest.TempPathFactory) -> Path:
    return tmp_path_factory.mktemp("overlay_proof")


@pytest.fixture(scope="module")
def snip_overlay_output(snip_overlay_proof_dir: Path) -> str:
    if not EXE.is_file():
        pytest.skip("PrivateShot.exe not built on this host (run build_native.py before pytest)")
    res = subprocess.run(
        [str(EXE), "--test-snip-overlay", str(snip_overlay_proof_dir)],
        cwd=str(REPO_ROOT),
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=120,
        check=False,
    )
    assert res.returncode == 0, f"--test-snip-overlay failed ({res.returncode}):\n{res.stdout}\n{res.stderr}"
    return res.stdout


def test_native_selftest_reports_all_guarantees(snip_overlay_output: str) -> None:
    out = snip_overlay_output
    assert "[FAIL]" not in out, out
    if SKIP_LINE in out:
        pytest.skip("the overlay needs an interactive desktop")
    procedure = [
        "overlay window registers itself with the overlay state",
        "pressing starts a frame",
        "moving while pressed moves the frame corner",
        "press and release without moving is a click that waits for the double-click time",
        "another timer does not end the wait",
        "moving the mouse leaves a waiting click on its target",
        "the end of the double-click time accepts the click",
        "the click takes the highlighted window, cut to the virtual desktop",
        "double-click ends the wait and chooses",
        "double-click takes the whole monitor under the pointer",
        "double-click takes the whole monitor wherever the desktop's origin lies",
        "pressing again cancels the waiting click",
        "Esc cancels a frame in progress",
        "Esc cancels a waiting click",
        "right click cancels",
        "losing the mouse ends a frame without choosing",
        "a dragged frame is taken at once",
        "a movement of 10 px is still a click",
        "a movement of 15 px is a frame",
        "Enter takes the whole virtual desktop",
        "Space takes the whole virtual desktop too",
        "destroying the overlay closes its windows",
    ]
    required = [
        "dimmed copy has the size of the frozen screen",
        "brightness 255, 200, 100, 30, 10 darkens to 107, 84, 42, 12, 4",
        "dimmed copy is opaque whatever the frozen alpha was",
        "area over the top-left corner is cut to the corner",
        "area over the bottom-right corner is cut to the corner",
        "area inside the virtual desktop is taken as it is",
        "area beside the virtual desktop is rejected",
        "area before the virtual desktop is rejected",
        "empty area is rejected",
        "a click over two windows takes the upper one",
        "a click inside one window takes it",
        "windows of the excluded process are never a target",
        "hover target is stored in virtual-desktop pixels",
        "the same point leaves the hover target as it is",
        "the hovered window is shown undimmed",
        "everything else is darkened",
        "the instruction bar is drawn on the primary monitor",
        "the instruction bar is left out on the other monitors",
        "the hovered window is shown undimmed on every monitor",
        "a frozen screen smaller than stated is refused",
        "snip_overlay self-test: all checks passed",
    ]
    required += ["scroll-area mode: " + line for line in procedure]
    # Block I, I1 to I8: the keyboard choice, printed once.
    required += [
        "an arrow moves the point by 1 px",
        "Ctrl and an arrow move the point by 10 px",
        "the four arrows move the point the way they point",
        "moving the point does not end the overlay; the key hints join the bar",
        "at the left edge of the virtual desktop the point stays",
        "at the right edge of the virtual desktop the point stays",
        "at the bottom edge of the virtual desktop the point stays",
        "without Ctrl a step is 1 px after all the steps of 10",
        "at the top edge of the virtual desktop the point stays",
        "before the first key the point is where the pointer is",
        "the target under the keyboard point is the one the mouse has at the same place, point for point",
        "Shift and an arrow begin an area at the point; the point becomes its anchor",
        "after that the arrows move the opposite corner; the anchor stays",
        "Shift on a running area moves the corner as well; the anchor stays and the overlay stays",
        "Enter takes the area the frame shows: the picture is the span",
        "the span is taken whichever corner is the anchor",
        "a span of 2 x 2 px is taken, with Space like Enter",
        "a span under 2 x 2 px is not taken: the note says so and the overlay stays",
        "the next key ends the note",
        "with a span Ctrl+Enter takes the span; Ctrl has no second meaning there",
        "Ctrl+Enter takes the window under the keyboard point, as a click would",
        "while the mouse drags the point keys wait",
        "Enter in the middle of a drag still takes everything, with or without Ctrl",
        "while a click waits the point keys wait",
        "Space during a waiting click still takes everything",
        "Esc ends the span; the overlay stays",
        "after Esc the point stays where it was",
        "the second Esc cancels the overlay",
        "losing the keyboard ends the span; the overlay and the point stay",
        "before the first key the instruction bar has the mouse hints only",
        "in the scroll-area mode the instruction bar keeps its own first words",
        "after a key press the instruction bar adds the key hints: the long version where they fit",
        "one pixel less than that: the short version",
        "the short version fits on narrower monitors than the long one",
        "both versions name all five keys; the jump keys are left to the help table",
        "the note on a span under 2 x 2 px reads Bereich zu klein",
        "the note lies under the instruction bar, inside the monitor",
        "Pos1 jumps to the middle of the leftmost monitor",
        "Ende jumps to the middle of the rightmost monitor",
        "Bild up or down with no monitor there: nothing changes",
        "Bild up jumps to the middle of the monitor above",
        "Bild down jumps to the middle of the monitor below",
        "of two monitors above, the one sharing more width wins",
        "of equally wide monitors above, the nearest one wins",
        "on one monitor Pos1 and Ende jump to its middle",
        "on one monitor Bild up and down change nothing",
        "among equally left monitors the one on the point's rows wins",
        "without monitors nothing is jumped",
        "with a span the jump keys move the area's point; the anchor stays",
        "an arrow key reaches the point through the window procedure",
        "the picture of the keyboard choice is written",
    ]
    missing = [line for line in required if line not in out]
    assert not missing, f"missing snip overlay guarantees: {missing}"
    # I7: the width between the long and the short key hints is measured, not guessed.
    assert re.search(r"key hints: the long version fits from (\d+) px monitor width, the short one from (\d+) px", out), out


def test_the_keyboard_choice_has_its_picture(snip_overlay_proof_dir: Path, snip_overlay_output: str) -> None:
    """I7 names the picture privateshot_capture_overlay_keys.png: it has to exist and to be whole."""
    path = snip_overlay_proof_dir / PROOF_NAME
    assert path.is_file(), f"{PROOF_NAME} was not written"
    data = path.read_bytes()
    assert data[:8] == b"\x89PNG\r\n\x1a\n", "the proof is not a PNG"
    width, height = struct.unpack(">II", data[16:24])
    proof = re.search(PROOF_LINE, snip_overlay_output)
    assert proof, snip_overlay_output
    assert (width, height) == (int(proof.group(1)), int(proof.group(2))), "the picture on disk is not the one reported"
    # The narrow panel is narrower than the long key hints need: it shows the short version.
    assert int(proof.group(3)) < int(proof.group(4)), proof.group(0)


def _source(name: str) -> str:
    return (NATIVE / name).read_text(encoding="utf-8", errors="replace")


def _body(source: str, signature: str) -> str:
    """The text of one function, up to the closing brace at column 0."""
    return source.split(signature, 1)[1].split("\n}\n", 1)[0]


def _guard_create_refuses_a_missing_state(overlay: str) -> None:
    """WM_CREATE carries the window's state in its structure (#59).

    Any local process can send the message. A create whose structure carries
    no state is refused before the state is used.
    """
    create = overlay.split("case WM_CREATE:", 1)[1].split("case WM_ERASEBKGND:", 1)[0]
    assert "if (w != nullptr || lParam == 0) return -1;" in create, "a create without the structure is not refused"
    taken = "w = static_cast<OverlayWindow*>(cs->lpCreateParams);"
    refused = "if (!w) return -1;"
    assert taken in create, "the state does not come from the structure of the create"
    assert refused in create, "a create without the state is not refused"
    # The state is checked as soon as it is taken, before anything reads it or keeps it.
    assert create.index(taken) < create.index(refused)
    for use in ("SetWindowLongPtrW(hwnd, GWLP_USERDATA", "w->back_dc", "w->mon", "w->shared->windows.push_back"):
        assert create.index(refused) < create.index(use), f"the state is used before it is checked: {use}"


def _guard_proof_ends_its_overlay_on_every_path(proof: str) -> None:
    """The proof darkens a copy of the screen before it makes the window (#59).

    A window that does not come must not leave that copy in memory: the one end
    of an overlay runs on every path, outside every condition.
    """
    hover = _body(proof, "bool RenderWindowHoverProof(")
    assert "snip::BuildDimmed(frozen, st.dim);" in hover
    assert hover.count("snip::EndOverlay(st);") == 1, "the proof ends its overlay on more than one path, or on none"
    end = hover.index("snip::EndOverlay(st);")
    assert hover.index("snip::BuildDimmed(frozen, st.dim);") < end
    assert hover.index("snip::CreateOverlayWindow(st, mon, true);") < end
    # At the depth of the function body: no branch decides whether the darkened copy is zeroed.
    line_start = hover.rfind("\n", 0, end) + 1
    assert hover[line_start:end] == "    ", "the end of the overlay stands inside a condition"
    before = hover[:end]
    assert before.count("{") - before.count("}") == 1, "the end of the overlay stands inside a block"
    assert not re.search(r"\breturn\b", before), "the proof returns before the darkened copy is zeroed"
    assert "SecureZeroAndVerify(st.dim)" not in hover, "the proof zeroes the darkened copy by hand"


def test_the_overlay_refuses_a_create_without_its_state() -> None:
    _guard_create_refuses_a_missing_state(_source("snip_overlay.cpp"))


def test_the_window_proof_ends_its_overlay_when_no_window_came() -> None:
    _guard_proof_ends_its_overlay_on_every_path(_source("capture_proof.cpp"))


HARDENING_MUTATIONS = [
    # The check of the state is gone.
    ("snip_overlay.cpp", _guard_create_refuses_a_missing_state, "        if (!w) return -1;\n", ""),
    # The check comes after the state was kept and read.
    (
        "snip_overlay.cpp",
        _guard_create_refuses_a_missing_state,
        "        if (!w) return -1;\n        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(w));\n",
        "        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(w));\n        if (!w) return -1;\n",
    ),
    # The create that finds the state set, or comes without a structure, is read.
    ("snip_overlay.cpp", _guard_create_refuses_a_missing_state, "if (w != nullptr || lParam == 0) return -1;", ""),
    # The end of the overlay is gone from the proof.
    ("capture_proof.cpp", _guard_proof_ends_its_overlay_on_every_path, "    snip::EndOverlay(st);\n", ""),
    # The end of the overlay is back behind the window: no window, no end.
    (
        "capture_proof.cpp",
        _guard_proof_ends_its_overlay_on_every_path,
        "    snip::EndOverlay(st);\n",
        "    if (overlay != nullptr) snip::EndOverlay(st);\n",
    ),
    (
        "capture_proof.cpp",
        _guard_proof_ends_its_overlay_on_every_path,
        "    snip::EndOverlay(st);\n",
        "    if (overlay != nullptr) {\n    snip::EndOverlay(st);\n    }\n",
    ),
]


@pytest.mark.parametrize(
    "name,guard,old,new",
    HARDENING_MUTATIONS,
    ids=[f"{name}:{index}" for index, (name, _, _, _) in enumerate(HARDENING_MUTATIONS)],
)
def test_the_hardening_guards_catch_the_mutation(name: str, guard: Callable[[str], None], old: str, new: str) -> None:
    """Taking a check away, or moving it behind what it guards, makes its guard red."""
    source = _source(name)
    assert old in source, f"the mutation does not fit the source any more: {old.strip()[:60]}"
    with pytest.raises(AssertionError):
        guard(source.replace(old, new, 1))


def test_the_overlay_lives_in_its_own_module() -> None:
    """The editor file only starts and finish a capture; picking is the overlay's job."""
    main = app_source()
    assert "SnipWndProc" not in main
    assert "SnipState" not in main
    run = _body(main, RUN_SIGNATURE)
    assert "snip::RunSelectionOverlay(frozen, vx, vy, vw, vh, out_region != nullptr)" in run


def test_the_screen_pixels_are_zeroed_after_the_pick() -> None:
    """Both copies hold the whole screen; neither may outlive the capture."""
    overlay = _body(_source("snip_overlay.cpp"), "SelectionResult RunSelectionOverlay(")
    assert "EndOverlay(ov);" in overlay, "the overlay does not end by the one function that zeroes the darkened copy"
    run = _body(app_source(), RUN_SIGNATURE)
    zeroed = run.index("InferenceEngine::SecureZeroAndVerify(frozen);")
    assert zeroed < run.index("FinishScreenCapture(owner_hwnd, adopted);")
    assert zeroed < run.rindex("return true;")


def test_the_capture_path_writes_no_file() -> None:
    """A screenshot tool that stores nothing has to stay that way while the screen is in RAM."""
    run = _body(app_source(), RUN_SIGNATURE)
    for name in ("snip_overlay.cpp", "snip_overlay_target.cpp", "snip_overlay_paint.cpp"):
        for writer in ("SaveBgraToPng", "CreateFileW", "std::ofstream", "DeleteFileW"):
            assert writer not in _source(name), f"{name} writes to disk: {writer}"
            assert writer not in run, f"the capture path writes to disk: {writer}"


def test_a_click_waits_for_the_double_click_time() -> None:
    """A click takes a window and a double-click takes a monitor. They start with the same press."""
    overlay = _source("snip_overlay.cpp")
    assert "SetTimer(hwnd, kClickTimer, GetDoubleClickTime(), nullptr)" in overlay
    assert "constexpr int kMinDragPx = 15;" in overlay
    # The second click ends the wait and takes the monitor instead of the window.
    double_click = overlay.split("case WM_LBUTTONDBLCLK:", 1)[1].split("return 0;", 1)[0]
    assert "ClearClickPending(hwnd, *ov);" in double_click
    assert "AcceptMonitorAt(*ov, CursorScreen());" in double_click


def test_every_pick_is_cut_to_the_virtual_desktop() -> None:
    """A frame dragged over the edge would read past the frozen screen's last row."""
    overlay = _source("snip_overlay.cpp")
    # A frame dragged or spanned, a clicked window and a double-clicked monitor:
    # each one clipped.
    assert overlay.count("sel = clipped;") == 3, "a pick no longer goes through ClipToVirtual"
    assert "clipped = RECT{0, 0, st.vw, st.vh};" in overlay
    # Enter and Space are the only picks that need no clipping: the whole virtual desktop.
    assert overlay.count("sel = RECT{") == 1, "a pick takes a rectangle that was never cut to the desktop"
    assert "st.sel = RECT{0, 0, st.vw, st.vh};" in _body(overlay, "bool HandleKey(")
    # A monitor is found in screen pixels. It is the frozen screen's pixels that
    # are picked, and a desktop may start anywhere.
    monitor = _body(overlay, "void AcceptMonitorAt(")
    assert monitor.index("OffsetRect(&mi.rcMonitor, -st.vx, -st.vy);") < monitor.index(
        "ClipToVirtual(mi.rcMonitor, st, clipped)"
    )
    main = app_source()
    assert "AdoptScreenGrab(frozen, vw, picked.rect, vx, vy);" in _body(main, RUN_SIGNATURE)


def test_the_keyboard_choice_stays_on_the_path_of_the_mouse() -> None:
    """Block I: the keys set only the point or a corner. Hit test, frame and take-over are the mouse's."""
    overlay = _source("snip_overlay.cpp")
    # No second hit test: the point is marked by the function of WM_MOUSEMOVE.
    for second in ("ResolveHoverTarget", "FindWindowAt", "WindowFromPoint"):
        assert second not in overlay, f"the overlay window procedure hit-tests on its own: {second}"
    assert "UpdateHover(st, VirtualToScreen(st, pt));" in _body(overlay, "void MoveKeyPoint(")
    # A keyboard span and a dragged frame end in the same function; the window under
    # the point is taken the way a click takes it.
    keys = _body(overlay, "bool HandleKey(")
    assert "TakeFrame(st, st.anchor, st.key_point)" in keys
    assert "AcceptHover(hwnd, st);" in keys
    # Esc comes first, then the keys of the table.
    keydown = overlay.split("case WM_KEYDOWN:", 1)[1].split("case WM_KILLFOCUS:", 1)[0]
    assert keydown.index("wParam == VK_ESCAPE") < keydown.index("HandleKey(hwnd, *ov,")
    # Losing the keyboard ends the span and nothing else.
    focus = overlay.split("case WM_KILLFOCUS:", 1)[1].split("case WM_DESTROY:", 1)[0]
    assert "spanning = false;" in focus and "done = true" not in focus
    paint = _source("snip_overlay_paint.cpp")
    both = "if (st.dragging || st.spanning) {"
    assert both in paint, "the keyboard span no longer uses the frame of the drag"


def test_the_key_hints_wait_for_the_first_key_and_come_from_the_catalog() -> None:
    """Block I, mouse first: the instruction bar stays as it is until a key was used."""
    paint = _source("snip_overlay_paint.cpp")
    banner = _body(paint, "std::wstring BannerText(")
    assert "if (!st.keys_used) return text;" in banner
    assert "ui::Str(ui::UiKey::OverlayHintKeysLong)" in banner
    assert "ui::Str(ui::UiKey::OverlayHintKeysShort)" in banner
    # The width between the two versions is the text width of the long one at 9 px.
    assert "BarTextWidth(gr, text + kBarSep + keys, 9.0f * mon.dpi) > BarTextRoom(mon)" in banner
    # A span under 2 x 2 px is refused with the note of the catalog, and the overlay stays.
    assert "ui::Str(ui::UiKey::OverlaySpanTooSmall)" in paint
    assert "constexpr int kMinSpanPx = 2;" in _source("snip_overlay.h")
    assert "st.span_too_small = true;" in _body(_source("snip_overlay.cpp"), "bool HandleKey(")


def test_ci_runs_the_overlay_selftest_and_looks_for_the_keyboard_picture() -> None:
    """The self-test with its output directory is its own CI step; the picture of I7 is looked for by name."""
    ci = (REPO_ROOT / ".github" / "workflows" / "ci.yml").read_text(encoding="utf-8")
    assert 'ArgumentList "--test-snip-overlay", "build/proofs"' in ci
    step = ci.split('"--test-snip-overlay", "build/proofs"', 1)[1].split("Keep the capture proofs", 1)[0]
    assert PROOF_NAME in step
