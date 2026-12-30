"""Block N for a capture under way: what ends it when the world under it changes.

The rule stands once (session_messages.h) and every capture window asks it: the
overlay, the pill of the scroll capture and the countdown. The self-tests feed
the same tables to the overlay and the scroll pill; the editor answers a changed
monitor setup or scale with a new layout, clamped the way block D clamps it, and
writes a size only into a message that carries one.

Memory belongs to that world too: the screen is the largest picture the program
holds. The overlay ends on the unwinding of a throw as on every other way out,
and a capture without memory ends the capture - the window comes back and says
why - and not the program.
"""
from __future__ import annotations

from pathlib import Path

from tests.app_source import NATIVE, app_source

ROOT = Path(__file__).resolve().parent.parent
OVERLAY = (NATIVE / "snip_overlay.cpp").read_text(encoding="utf-8")
RULE = (NATIVE / "session_messages.h").read_text(encoding="utf-8")
SCROLL = (NATIVE / "scroll_capture_window.cpp").read_text(encoding="utf-8")
BUILD = (ROOT / "build_native.py").read_text(encoding="utf-8")
UNIT = (NATIVE / "main_win32.cpp").read_text(encoding="utf-8")
ENGINE = (NATIVE / "privateshot_inference.cpp").read_text(encoding="utf-8")


def _case(source: str, first: str, last: str) -> str:
    return source.split(first, 1)[1].split(last, 1)[0]


def test_the_rule_names_lock_logoff_a_cut_line_standby_and_the_monitors() -> None:
    body = _case(RULE, "inline bool EndsCapture(UINT msg, WPARAM wp) {", "\n}\n")
    for word in ("WTS_SESSION_LOCK", "WTS_SESSION_LOGOFF", "WTS_REMOTE_DISCONNECT", "PBT_APMSUSPEND"):
        assert word in body, word
    # The colour depth rides in wParam: a monitor change counts whatever it says.
    display = body.split("case WM_DISPLAYCHANGE:", 1)[1]
    assert display.split("return true;", 1)[0].count("wp") == 0, "the depth decides whether a monitor change counts"
    assert "case WM_DPICHANGED:" in display
    # What comes back is not in the rule.
    for word in ("WTS_SESSION_UNLOCK", "WTS_REMOTE_CONNECT", "PBT_APMRESUMEAUTOMATIC"):
        assert word not in body, word


def test_every_capture_window_asks_the_rule() -> None:
    assert OVERLAY.count("session::EndsCapture(msg, wParam)") == 1
    assert SCROLL.count("session::EndsCapture(msg, wParam)") == 1
    shell = app_source()
    assert shell.count("session::EndsCapture(msg, wParam)") == 1, "the countdown asks the rule"
    # Nowhere a second rule: the constants are named in the rule and in its tests only.
    for name in ("snip_overlay.cpp", "scroll_capture_window.cpp", "win32_countdown.h", "win32_capture.h"):
        assert "PBT_APMSUSPEND" not in (NATIVE / name).read_text(encoding="utf-8"), name


def test_the_overlay_ends_the_way_esc_ends() -> None:
    branch = _case(OVERLAY, "case WM_WTSSESSION_CHANGE:", "case WM_KEYDOWN:")
    for message in ("WM_POWERBROADCAST", "WM_DISPLAYCHANGE", "WM_DPICHANGED"):
        assert message in branch.split("{", 1)[0], message
    assert "CancelOverlay(hwnd, *w->shared);" in branch, "the capture does not end on the path of Esc"
    assert "st.done = true" not in branch and "accepted = false" not in branch, "a second cancel path"
    assert "WTSRegisterSessionNotification(hwnd, NOTIFY_FOR_THIS_SESSION);" in OVERLAY
    assert "WTSUnRegisterSessionNotification(hwnd);" in OVERLAY
    assert "wtsapi32.lib" in BUILD, "the link line misses the session notifications"


def test_the_overlay_zeroes_the_darkened_copy_after_every_end() -> None:
    run = _case(OVERLAY, "SelectionResult RunSelectionOverlay(", "\n}\n")
    # The run ends the overlay on no path of its own: its end is the scope's (the next
    # test reads where the scope is bound). Nothing between the loop and the return can
    # leave the loop with pixels in memory.
    assert "EndOverlay(" not in run, "the run ends an overlay on a path of its own"
    assert "SecureZeroAndVerify(" not in run, "the run zeroes the copy on a path of its own"
    after = run[run.index("while (!ov.done"):]
    assert after.index("return") == after.index("return result;")
    end = _case(OVERLAY, "void EndOverlay(OverlayState& st) {", "\n}\n")
    assert end.index("DestroyOverlayWindows(st);") < end.index("InferenceEngine::SecureZeroAndVerify(st.dim);")
    assert "return" not in end, "the end of an overlay has a way around the darkened copy"


def test_the_overlay_ends_when_the_run_throws() -> None:
    """A memory that does not suffice throws out of the run. Windows and darkened copy go on
    that way as on every other: the end is bound to the run's scope before the run makes
    anything, and the scope's destructor is the one function that ends an overlay."""
    guard = _case(OVERLAY, "struct OverlayEnd {", "};")
    assert "~OverlayEnd() { EndOverlay(st); }" in guard, "the scope's end ends an overlay some other way"
    run = _case(OVERLAY, "SelectionResult RunSelectionOverlay(", "\n}\n")
    bound = run.index("const OverlayEnd end{ov};")
    assert run.count("OverlayEnd end{") == 1, "the run binds the end of the overlay more than once"
    assert bound < run.index("BuildDimmed(frozen, ov.dim);"), "the darkened copy is made before the end is bound"
    assert bound < run.index("CreateOverlayWindow(ov, surface, true);"), "a window is made before the end is bound"


def test_no_memory_ends_the_capture_not_the_program() -> None:
    """The capture of the screen throws when the memory does not suffice, and no window
    procedure takes a throw. The capture takes it where it began: the screen is wiped, the
    window comes back and says why - before anything of the editor was touched."""
    shell = app_source()
    run = _case(shell, "bool RunInteractiveSnipOverlay(", "\n}\n")
    taken = "} catch (const std::bad_alloc&) {"
    assert taken in run, "a throw out of the capture reaches the window procedure"
    capture = run.index("g_app->engine.CaptureRectToRAM(")
    overlay = run.index("snip::RunSelectionOverlay(")
    assert run.index("try {") < capture < overlay < run.index(taken), "the capture or the overlay runs outside the try"
    assert run.index(taken) < run.index("bool adopted = false;"), "the editor is touched before the throw is taken"
    back = run[run.index(taken):].split("return false;", 1)[0]
    steps = (
        "InferenceEngine::SecureZeroAndVerify(frozen);",
        "RestoreOwnerWindow(owner_hwnd);",
        "g_app->snipping_active = false;",
        "ShowAppToast(ui::Str(ui::UiKey::CaptureNoMemory), false, 4200);",
    )
    places = [back.find(step) for step in steps]
    assert -1 not in places, f"the way back from a capture without memory lacks: {[s for s, p in zip(steps, places) if p < 0]}"
    assert places == sorted(places), "the way back runs in another order"
    assert "throw" not in back, "the throw goes on after the capture took it"
    assert "#include <new>" in UNIT, "the unit takes an exception whose header it does not name"


def test_the_screen_is_asked_after_the_picture_has_memory() -> None:
    """The program goes on after the throw, so nothing the capture took may stay taken: the
    memory is laid out first - when that throws, the screen has not been asked yet."""
    capture = _case(ENGINE, "bool InferenceEngine::CaptureRectToRAM(", "\n}\n")
    assert capture.index("out_bgra.resize(") < capture.index("GetDC(nullptr);"), (
        "the screen is asked for its picture before the picture has its memory"
    )


def test_the_self_test_drives_the_end_of_the_overlay_and_ends_nothing_by_hand() -> None:
    """A self-test that zeroes the copy itself stays green when the run stops doing it."""
    check = _case(
        (NATIVE / "snip_overlay_selftest_session.cpp").read_text(encoding="utf-8"), "int CheckSessionEnds() {", "\n}\n"
    )
    assert "EndOverlay(ov.st);" in check, "the self-test does not end the overlay by the function the run ends it with"
    assert "SecureZeroAndVerify(" not in check and "DestroyOverlayWindows(" not in check, "the self-test ends by hand"
    assert "bool zero = !ov.st.dim.empty();" in check, "an emptied copy would pass the check"


def test_an_overlay_window_is_made_once() -> None:
    """Any local process can send WM_CREATE: one that finds the state set is refused before it is read."""
    create = _case(OVERLAY, "case WM_CREATE: {", "auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);")
    assert "if (w != nullptr || lParam == 0) return -1;" in create, "a second create is read as if it carried the state"


def test_the_scroll_pill_ends_like_cancel() -> None:
    branch = _case(SCROLL, "case WM_WTSSESSION_CHANGE:", "case WM_CLOSE:")
    assert "win->owner->session().Cancel();" in branch, "the strip does not end on the path of Cancel"
    assert "WTSRegisterSessionNotification(hwnd, NOTIFY_FOR_THIS_SESSION);" in SCROLL
    assert "WTSUnRegisterSessionNotification(hwnd);" in _case(SCROLL, "case WM_DESTROY:", "\n        }\n")


def test_the_countdown_is_called_off_by_the_same_messages() -> None:
    shell = app_source()
    proc = _case(shell, "LRESULT CALLBACK CountdownWndProc(", "\nbool RunNonActivatingCountdown(")
    branch = proc.split("if (st && session::EndsCapture(msg, wParam)) {", 1)[1].split("    }", 1)[0]
    assert "st->cancelled = true;" in branch, "a second way to end the countdown"
    run = _case(shell, "bool RunNonActivatingCountdown(", "\n}\n")
    assert "WTSRegisterSessionNotification(cd_hwnd, NOTIFY_FOR_THIS_SESSION);" in run
    assert run.index("WTSUnRegisterSessionNotification(cd_hwnd);") < run.index("DestroyWindow(cd_hwnd);")


def test_the_editor_takes_the_new_scale_and_lays_out_again() -> None:
    shell = app_source()
    branch = _case(shell, "case WM_DISPLAYCHANGE:\n    case WM_DPICHANGED: {", "\n    }\n")
    assert "reinterpret_cast<const RECT*>(lParam)" in branch and "SetWindowPos(hwnd," in branch, "the window ignores the size the new scale suggests"
    # Any local process can post the message: the rectangle is read only when it came.
    guard = "if (msg == WM_DPICHANGED && lParam != 0) {"
    assert guard in branch, "the size is read from a message that carries none"
    assert branch.index(guard) < branch.index("reinterpret_cast<const RECT*>(lParam)") < branch.index("SetWindowPos(hwnd,"), (
        "the rectangle is read outside the guard"
    )
    assert "InitEdgeSliders(hwnd);" in branch and "InvalidateRect(hwnd, nullptr, FALSE);" in branch, "the layout is not computed again"
    # The way there: the paint lays out through the one function that clamps the view (D10).
    assert "LayoutUI(cw, ch);" in (NATIVE / "win32_main_window_paint.h").read_text(encoding="utf-8").split("void PaintMainWindow(", 1)[1][:200]
    layout = (NATIVE / "win32_editor_layout.h").read_text(encoding="utf-8")
    assert "v3::ComputeStudioLayout(in, g_app->studio, g_app->regions, g_app->studio_layout);" in _case(layout, "void LayoutUI(int cw, int ch) {", "\n}\n")
    studio = (ROOT / "src" / "native" / "studio_ui.cpp").read_text(encoding="utf-8")
    clamp = _case(studio, "void ComputeStudioLayout(", "\n}\n")
    assert "std::clamp(st.view.scale, kEditorMinZoom, kEditorMaxZoom)" in clamp
    assert "std::clamp(st.view.pan_x," in clamp and "std::clamp(st.view.pan_y," in clamp


def test_a_size_message_without_a_size_writes_nothing() -> None:
    """Any local process can post WM_GETMINMAXINFO. The tracked size is written through the
    pointer the message carries: one that carries none is answered, and nothing is written."""
    shell = app_source()
    branch = _case(shell, "case WM_GETMINMAXINFO: {", "\n    }\n")
    guard = "if (lParam == 0) return 0;"
    assert guard in branch, "the size is written through a pointer the message did not carry"
    assert branch.index(guard) < branch.index("reinterpret_cast<MINMAXINFO*>(lParam)"), "the pointer is read outside the guard"
    # The default procedure writes through the pointer too: the case answers for itself.
    assert "DefWindowProcW" not in branch, "the case hands a message without a size to the default procedure"
    assert branch.rstrip().endswith("return 0;"), "the case falls through to the default procedure"


def test_the_self_tests_feed_both_tables_to_both_windows_and_the_build_runs_them() -> None:
    session = (NATIVE / "snip_overlay_selftest_session.cpp").read_text(encoding="utf-8")
    scroll = (NATIVE / "scroll_capture_selftest.cpp").read_text(encoding="utf-8")
    for text in (session, scroll):
        assert "session::kEndMessages" in text and "session::kResumeMessages" in text, "a test feeds only half of the table"
    assert (NATIVE / "snip_overlay_selftest.cpp").read_text(encoding="utf-8").count("selftest::CheckSessionEnds();") == 1
    assert "snip_overlay_selftest_session" in BUILD
    # The build step of CI starts both; a red one stops the build there.
    assert BUILD.count('"--test-snip-overlay"') == 1 and BUILD.count('"--test-scroll-capture"') == 1
