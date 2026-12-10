// Self-test of the window hit-test, run by `PrivateShot.exe --test-window-capture`.
// Creates three practically invisible top-level popups for about two seconds and
// checks which of them a click at given points would reach. Nothing is captured.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "window_capture.h"

#include "selftest_desktop.h"

#include <cstdio>

namespace privateshot {
namespace winpick {
namespace {

using selftest::InvisiblePopup;
using selftest::PumpMessages;

constexpr int kPopupWidth = 300;
constexpr int kPopupHeight = 200;

void Check(bool ok, const char* text, int& failures) {
    printf(ok ? "[OK]   %s\n" : "[FAIL] %s\n", text);
    if (!ok) {
        ++failures;
    }
}

// Like Check, but a miss names the window that really covered the point.
void CheckHit(POINT pt, HWND expected, const char* text, int& failures) {
    WindowTarget target;
    if (FindWindowAt(pt, 0, target) && target.hwnd == expected) {
        Check(true, text, failures);
        return;
    }
    ++failures;
    if (target.hwnd == nullptr) {
        printf("[FAIL] %s (found nothing)\n", text);
        return;
    }
    wchar_t class_name[64] = {};
    GetClassNameW(target.hwnd, class_name, 64);
    printf("[FAIL] %s (found \"%ls\")\n", text, class_name);
}

// Cuts a window-relative hole out of the full-window region of hwnd.
bool ApplyRegionHole(HWND hwnd, const RECT& hole) {
    HRGN region = CreateRectRgn(0, 0, kPopupWidth, kPopupHeight);
    HRGN punch = CreateRectRgn(hole.left, hole.top, hole.right, hole.bottom);
    const bool applied = region != nullptr && punch != nullptr &&
        CombineRgn(region, region, punch, RGN_DIFF) != ERROR && SetWindowRgn(hwnd, region, TRUE) != 0;
    if (punch != nullptr) {
        DeleteObject(punch);
    }
    // After a successful SetWindowRgn the system owns the region.
    if (!applied && region != nullptr) {
        DeleteObject(region);
    }
    return applied;
}

int RunChecks(InvisiblePopup& popup_a, InvisiblePopup& popup_b, InvisiblePopup& popup_c) {
    int failures = 0;
    if (!popup_a.Create(60, 60, kPopupWidth, kPopupHeight) ||
        !popup_b.Create(220, 180, kPopupWidth, kPopupHeight)) {
        printf("[FAIL] create test windows (error %lu)\n", GetLastError());
        return 1;
    }
    const HWND hwnd_a = popup_a.hwnd();
    const HWND hwnd_b = popup_b.hwnd();
    const POINT overlap = {300, 220}; // inside both popups
    const POINT inside_a_only = {100, 100};
    const POINT inside_b_only = {450, 300};

    popup_a.KeepOnTop();
    popup_b.KeepOnTop(); // asserted last, so it ends up above popup_a
    PumpMessages(3);

    // 1: the upper window wins the overlap and the target carries its bounds.
    WindowTarget target;
    const bool found = FindWindowAt(overlap, 0, target) && target.hwnd == hwnd_b;
    Check(found, "overlap point resolves to the upper window", failures);
    RECT bounds_b = {};
    const bool carries_bounds = found && GetWindowTargetBounds(hwnd_b, bounds_b) &&
        EqualRect(&target.bounds, &bounds_b) != FALSE;
    Check(carries_bounds, "resolved target carries the window bounds", failures);

    // 2.
    CheckHit(inside_a_only, hwnd_a, "point inside the lower window only resolves to it", failures);

    // 3: a hole in the window region over the overlap point.
    const RECT hole = {60, 30, 110, 60};
    Check(ApplyRegionHole(hwnd_b, hole), "set window region with a hole", failures);
    PumpMessages(3);
    CheckHit(overlap, hwnd_a, "hole in the window region lets the click fall through", failures);
    CheckHit(inside_b_only, hwnd_b, "window region keeps the rest of the window hit-testable", failures);

    // An empty region shows nothing of the window: nothing of it is a target.
    HRGN empty = CreateRectRgn(0, 0, 0, 0);
    const bool empty_set = empty != nullptr && SetWindowRgn(hwnd_b, empty, TRUE) != 0;
    // After a successful SetWindowRgn the system owns the region.
    if (!empty_set && empty != nullptr) DeleteObject(empty);
    Check(empty_set, "set an empty window region", failures);
    PumpMessages(3);
    WindowTarget through;
    Check(!(FindWindowAt(inside_b_only, 0, through) && through.hwnd == hwnd_b),
          "window with an empty region is not a target", failures);
    CheckHit(overlap, hwnd_a, "empty window region lets the click fall through", failures);
    Check(SetWindowRgn(hwnd_b, nullptr, TRUE) != 0, "reset window region", failures);
    PumpMessages(3);
    CheckHit(overlap, hwnd_b, "hit returns after the window region reset", failures);

    // 4.
    ShowWindow(hwnd_b, SW_MINIMIZE);
    PumpMessages(3);
    CheckHit(overlap, hwnd_a, "minimized window is skipped", failures);
    ShowWindow(hwnd_b, SW_SHOWNOACTIVATE);
    popup_b.KeepOnTop();
    PumpMessages(3);
    CheckHit(overlap, hwnd_b, "restored window is on top again", failures);

    // 5: PrivateShot's own windows (the overlay itself) are never a target.
    WindowTarget excluded;
    const bool own_window = FindWindowAt(overlap, GetCurrentProcessId(), excluded) &&
        (excluded.hwnd == hwnd_a || excluded.hwnd == hwnd_b);
    Check(!own_window, "excluded process id never resolves to own windows", failures);

    // 6.
    ShowWindow(hwnd_b, SW_HIDE);
    PumpMessages(3);
    CheckHit(overlap, hwnd_a, "hidden window is skipped", failures);
    ShowWindow(hwnd_b, SW_SHOWNOACTIVATE);
    popup_b.KeepOnTop();
    PumpMessages(3);
    CheckHit(overlap, hwnd_b, "re-shown window is on top again", failures);

    // 7.
    const LONG_PTR ex_style = GetWindowLongPtrW(hwnd_b, GWL_EXSTYLE);
    SetWindowLongPtrW(hwnd_b, GWL_EXSTYLE, ex_style | WS_EX_TRANSPARENT);
    PumpMessages(3);
    CheckHit(overlap, hwnd_a, "click-through layered window is skipped", failures);
    SetWindowLongPtrW(hwnd_b, GWL_EXSTYLE, ex_style);
    PumpMessages(3);
    CheckHit(overlap, hwnd_b, "hit returns after removing WS_EX_TRANSPARENT", failures);

    // 8: a fully transparent layered window is not a target either.
    Check(SetLayeredWindowAttributes(hwnd_b, 0, 0, LWA_ALPHA) != 0, "set test window alpha to zero", failures);
    PumpMessages(3);
    Check(!IsWindowCapturable(hwnd_b, 0), "window with alpha 0 is not capturable", failures);
    SetLayeredWindowAttributes(hwnd_b, 0, 1, LWA_ALPHA);
    PumpMessages(3);
    Check(IsWindowCapturable(hwnd_b, 0), "window with alpha above 0 is capturable again", failures);

    // 9.
    const HWND desktop = FindWindowW(L"Progman", nullptr);
    if (desktop == nullptr) {
        printf("[SKIP] desktop window not found; desktop check skipped\n");
    } else {
        Check(!IsWindowCapturable(desktop, 0), "desktop window is not capturable", failures);
    }

    // 10.
    RECT rect_b = {};
    const bool bounds_match = GetWindowRect(hwnd_b, &rect_b) &&
        GetWindowTargetBounds(hwnd_b, bounds_b) && EqualRect(&bounds_b, &rect_b) != FALSE;
    Check(bounds_match, "borderless popup bounds equal its window rect", failures);

    const int virtual_left = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int virtual_top = GetSystemMetrics(SM_YVIRTUALSCREEN);
    popup_c.Create(virtual_left - 100, virtual_top + 400, kPopupWidth, kPopupHeight);
    RECT rect_c = {};
    const bool placed = popup_c.hwnd() != nullptr && GetWindowRect(popup_c.hwnd(), &rect_c) &&
        rect_c.left == virtual_left - 100;
    Check(placed, "third popup sits 100 px left of the virtual desktop", failures);
    RECT bounds_c = {};
    const bool clipped = popup_c.hwnd() != nullptr && GetWindowTargetBounds(popup_c.hwnd(), bounds_c) &&
        bounds_c.left == virtual_left && bounds_c.right - bounds_c.left == kPopupWidth - 100;
    Check(clipped, "bounds are clipped to the virtual desktop left edge", failures);
    popup_c.Destroy();

    // 11.
    ShowWindow(hwnd_b, SW_HIDE);
    PumpMessages(3);
    RECT hidden_bounds = {};
    Check(GetWindowTargetBounds(hwnd_b, hidden_bounds) && !IsRectEmpty(&hidden_bounds),
          "hidden window still has bounds", failures);
    ShowWindow(hwnd_b, SW_SHOWNOACTIVATE);
    return failures;
}

} // namespace

int RunWindowCaptureSelfTest() {
    if (!selftest::HasInteractiveDesktop()) {
        printf("[SKIP] window_capture self-test: no interactive desktop in this session\n");
        return 0;
    }
    // Destroyed on every exit path, so no popup outlives the test.
    InvisiblePopup popup_a;
    InvisiblePopup popup_b;
    InvisiblePopup popup_c;
    const int failures = RunChecks(popup_a, popup_b, popup_c);
    printf(failures == 0 ? "window_capture self-test: all checks passed\n"
                         : "window_capture self-test: FAILURES\n");
    return failures == 0 ? 0 : 1;
}

} // namespace winpick
} // namespace privateshot
