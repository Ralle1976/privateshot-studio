"""Block N for a capture under way: what ends it when the world under it changes.

The rule stands once (session_messages.h) and every capture window asks it: the
overlay, the pill of the scroll capture and the countdown. The self-tests feed
the same tables to the overlay and the scroll pill; the editor answers a changed
monitor setup or scale with a new layout, clamped the way block D clamps it.
"""
from __future__ import annotations

from pathlib import Path

from tests.app_source import NATIVE, app_source

ROOT = Path(__file__).resolve().parent.parent
OVERLAY = (NATIVE / "snip_overlay.cpp").read_text(encoding="utf-8")
RULE = (NATIVE / "session_messages.h").read_text(encoding="utf-8")
SCROLL = (NATIVE / "scroll_capture_window.cpp").read_text(encoding="utf-8")
BUILD = (ROOT / "build_native.py").read_text(encoding="utf-8")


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
    loop_end = run.index("DestroyOverlayWindows(ov);")
    assert run.index("while (!ov.done") < loop_end
    after = run[loop_end:]
    assert after.index("InferenceEngine::SecureZeroAndVerify(ov.dim);") < after.index("return result;")
    # Nothing stands between the two that could leave the loop with pixels in memory.
    assert "return" not in after[: after.index("InferenceEngine::SecureZeroAndVerify(ov.dim);")]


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
    assert "InitEdgeSliders(hwnd);" in branch and "InvalidateRect(hwnd, nullptr, FALSE);" in branch, "the layout is not computed again"
    # The way there: the paint lays out through the one function that clamps the view (D10).
    assert "LayoutUI(cw, ch);" in (NATIVE / "win32_main_window_paint.h").read_text(encoding="utf-8").split("void PaintMainWindow(", 1)[1][:200]
    layout = (NATIVE / "win32_editor_layout.h").read_text(encoding="utf-8")
    assert "v3::ComputeStudioLayout(in, g_app->studio, g_app->regions, g_app->studio_layout);" in _case(layout, "void LayoutUI(int cw, int ch) {", "\n}\n")
    studio = (ROOT / "src" / "native" / "studio_ui.cpp").read_text(encoding="utf-8")
    clamp = _case(studio, "void ComputeStudioLayout(", "\n}\n")
    assert "std::clamp(st.view.scale, kEditorMinZoom, kEditorMaxZoom)" in clamp
    assert "std::clamp(st.view.pan_x," in clamp and "std::clamp(st.view.pan_y," in clamp


def test_the_self_tests_feed_both_tables_to_both_windows_and_the_build_runs_them() -> None:
    session = (NATIVE / "snip_overlay_selftest_session.cpp").read_text(encoding="utf-8")
    scroll = (NATIVE / "scroll_capture_selftest.cpp").read_text(encoding="utf-8")
    for text in (session, scroll):
        assert "session::kEndMessages" in text and "session::kResumeMessages" in text, "a test feeds only half of the table"
    assert (NATIVE / "snip_overlay_selftest.cpp").read_text(encoding="utf-8").count("selftest::CheckSessionEnds();") == 1
    assert "snip_overlay_selftest_session" in BUILD
    # The build step of CI starts both; a red one stops the build there.
    assert BUILD.count('"--test-snip-overlay"') == 1 and BUILD.count('"--test-scroll-capture"') == 1
