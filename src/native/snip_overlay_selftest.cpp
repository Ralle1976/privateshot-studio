// Self-test of the region overlay, run by `PrivateShot.exe --test-snip-overlay`.
// The caller starts GDI+. Needs an interactive desktop: two practically
// invisible popups serve as click targets and a hidden overlay window is driven
// through its window procedure. The mouse is neither moved nor clicked for
// real, and nothing is captured from the screen.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "snip_overlay.h"

#include "selftest_desktop.h"

#include <algorithm>
#include <cstdio>
#include <vector>

namespace privateshot {
namespace snip {
namespace {

using selftest::InvisiblePopup;
using selftest::PumpMessages;

constexpr int kPaintW = 1280;
constexpr int kPaintH = 760;

void Check(bool ok, const char* text, int& failures) {
    printf(ok ? "[OK]   %s\n" : "[FAIL] %s\n", text);
    if (!ok) {
        ++failures;
    }
}

bool SameRect(const RECT& a, const RECT& b) {
    return EqualRect(&a, &b) != FALSE;
}

// What ClipToVirtual must give for an area: its part inside the virtual desktop.
RECT InsideVirtual(const RECT& area, const OverlayState& st) {
    RECT c = area;
    c.left = std::max<LONG>(0, c.left);
    c.top = std::max<LONG>(0, c.top);
    c.right = std::min<LONG>(st.vw, c.right);
    c.bottom = std::min<LONG>(st.vh, c.bottom);
    return c;
}

RECT FrameBetween(const POINT& a, const POINT& b) {
    const LONG x = std::min(a.x, b.x);
    const LONG y = std::min(a.y, b.y);
    return RECT{x, y, x + std::abs(a.x - b.x), y + std::abs(a.y - b.y)};
}

// 16 px blocks of flat colour: a probe well inside a block reads the same even
// if the sampling is off by a fraction of a pixel.
std::vector<uint8_t> MakeFrozen(int w, int h) {
    std::vector<uint8_t> bgra(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            uint8_t* px = &bgra[(static_cast<size_t>(y) * w + x) * 4];
            px[0] = static_cast<uint8_t>(40 + (x / 16) % 4 * 50);
            px[1] = static_cast<uint8_t>(60 + (y / 16) % 3 * 60);
            px[2] = static_cast<uint8_t>(200 - (x / 16) % 5 * 30);
            px[3] = 255;
        }
    }
    return bgra;
}

// The frozen pixel at x, y as GDI+ ARGB, darkened by `percent`.
DWORD ArgbAt(const std::vector<uint8_t>& frozen, int x, int y, int percent) {
    const uint8_t* px = &frozen[(static_cast<size_t>(y) * kPaintW + x) * 4];
    return Gdiplus::Color(
               255, static_cast<BYTE>(px[2] * percent / 100), static_cast<BYTE>(px[1] * percent / 100),
               static_cast<BYTE>(px[0] * percent / 100)
    )
        .GetValue();
}

int CheckDimming() {
    const uint8_t values[] = {255, 200, 100, 30, 10};
    const uint8_t darkened[] = {107, 84, 42, 12, 4};
    const char* names[] = {"255", "200", "100", "30", "10"};
    std::vector<uint8_t> frozen;
    for (uint8_t v : values) {
        frozen.insert(frozen.end(), {v, v, v, 0});
    }
    std::vector<uint8_t> dim;
    BuildDimmed(frozen, dim);
    int failures = 0;
    Check(dim.size() == frozen.size(), "dimmed copy has the size of the frozen screen", failures);
    bool darkened_ok = true;
    bool opaque = true;
    for (size_t i = 0; i < 5; ++i) {
        darkened_ok = darkened_ok && dim[i * 4] == darkened[i] && dim[i * 4 + 1] == darkened[i] &&
                      dim[i * 4 + 2] == darkened[i];
        opaque = opaque && dim[i * 4 + 3] == 255;
    }
    Check(darkened_ok, "brightness 255, 200, 100, 30, 10 darkens to 107, 84, 42, 12, 4", failures);
    Check(opaque, "dimmed copy is opaque whatever the frozen alpha was", failures);
    return failures;
}

int CheckClipping() {
    // The origin must not matter: areas are in virtual-desktop pixels.
    OverlayState st;
    st.vx = -1280;
    st.vy = -200;
    st.vw = 320;
    st.vh = 200;
    RECT out{};
    int failures = 0;
    Check(ClipToVirtual(RECT{-20, -20, 100, 100}, st, out) && SameRect(out, RECT{0, 0, 100, 100}),
          "area over the top-left corner is cut to the corner", failures);
    Check(ClipToVirtual(RECT{300, 150, 500, 400}, st, out) && SameRect(out, RECT{300, 150, 320, 200}),
          "area over the bottom-right corner is cut to the corner", failures);
    Check(ClipToVirtual(RECT{10, 20, 110, 90}, st, out) && SameRect(out, RECT{10, 20, 110, 90}),
          "area inside the virtual desktop is taken as it is", failures);
    Check(!ClipToVirtual(RECT{400, 400, 500, 500}, st, out), "area beside the virtual desktop is rejected", failures);
    Check(!ClipToVirtual(RECT{-90, -90, -10, -10}, st, out), "area before the virtual desktop is rejected", failures);
    Check(!ClipToVirtual(RECT{50, 50, 50, 90}, st, out), "empty area is rejected", failures);
    return failures;
}

int CheckHoverTargets(InvisiblePopup& popup_a, InvisiblePopup& popup_b) {
    int failures = 0;
    if (!popup_a.Create(60, 60, 300, 200) || !popup_b.Create(220, 180, 300, 200)) {
        printf("[FAIL] create test windows (error %lu)\n", GetLastError());
        return 1;
    }
    popup_a.KeepOnTop();
    popup_b.KeepOnTop();  // asserted last, so it ends up above popup_a
    PumpMessages(3);
    RECT bounds_a{};
    RECT bounds_b{};
    GetWindowRect(popup_a.hwnd(), &bounds_a);
    GetWindowRect(popup_b.hwnd(), &bounds_b);

    RECT target{};
    Check(ResolveHoverTarget(POINT{300, 220}, target, 0) && SameRect(target, bounds_b),
          "a click over two windows takes the upper one", failures);
    Check(ResolveHoverTarget(POINT{100, 100}, target, 0) && SameRect(target, bounds_a),
          "a click inside one window takes it", failures);
    Check(ResolveHoverTarget(POINT{300, 220}, target, GetCurrentProcessId()) && !IsRectEmpty(&target) &&
              !SameRect(target, bounds_a) && !SameRect(target, bounds_b),
          "windows of the excluded process are never a target", failures);

    OverlayState st;
    st.vx = 40;
    st.vy = 30;
    st.vw = 3200;
    st.vh = 1800;
    RECT screen_target{};
    ResolveHoverTarget(POINT{100, 100}, screen_target, GetCurrentProcessId());
    OffsetRect(&screen_target, -st.vx, -st.vy);
    Check(UpdateHover(st, POINT{100, 100}) && st.hover_valid && SameRect(st.hover, screen_target),
          "hover target is stored in virtual-desktop pixels", failures);
    Check(!UpdateHover(st, POINT{100, 100}), "the same point leaves the hover target as it is", failures);
    return failures;
}

// A hidden overlay window on a state that uses the real virtual desktop, so the
// cursor position the window procedure reads is in range.
struct HiddenOverlay {
    OverlayState st;
    HWND hwnd = nullptr;

    explicit HiddenOverlay(bool region_only) {
        st.vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
        st.vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
        st.vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        st.vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        st.region_only = region_only;
        hwnd = CreateOverlayWindow(st, MonitorSurface{40, 40, 400, 300, 1.0f, true}, false);
    }

    ~HiddenOverlay() {
        ReleaseCapture();
        DestroyOverlayWindows(st);
    }

    HiddenOverlay(const HiddenOverlay&) = delete;
    HiddenOverlay& operator=(const HiddenOverlay&) = delete;

    POINT cursor() const {
        POINT pt{};
        GetCursorPos(&pt);
        pt.x = std::max<LONG>(0, std::min<LONG>(st.vw, pt.x - st.vx));
        pt.y = std::max<LONG>(0, std::min<LONG>(st.vh, pt.y - st.vy));
        return pt;
    }

    // Where a frame of the given size has to start so that it begins at the
    // cursor and still lies inside the virtual desktop.
    POINT frame_start(int w, int h) const {
        const POINT c = cursor();
        return POINT{c.x + w <= st.vw ? c.x + w : c.x - w, c.y + h <= st.vh ? c.y + h : c.y - h};
    }
};

void Press(HWND hwnd) {
    SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, 0);
}

void Release(HWND hwnd) {
    SendMessageW(hwnd, WM_LBUTTONUP, 0, 0);
}

void Click(HWND hwnd) {
    Press(hwnd);
    Release(hwnd);
}

void CheckWindowProcedure(bool region_only, int& failures) {
    const char* tag = region_only ? "scroll-area mode: " : "";
    auto CheckMode = [&](bool ok, const char* text) {
        printf(ok ? "[OK]   %s%s\n" : "[FAIL] %s%s\n", tag, text);
        if (!ok) {
            ++failures;
        }
    };

    {
        HiddenOverlay ov(region_only);
        CheckMode(ov.hwnd != nullptr && ov.st.windows.size() == 1, "overlay window registers itself with the overlay state");
        if (ov.hwnd == nullptr) return;
        Press(ov.hwnd);
        CheckMode(ov.st.dragging && !ov.st.done, "pressing starts a frame");
        SendMessageW(ov.hwnd, WM_MOUSEMOVE, MK_LBUTTON, 0);
        const POINT c = ov.cursor();
        CheckMode(ov.st.dragging && ov.st.p_end.x == c.x && ov.st.p_end.y == c.y, "moving while pressed moves the frame corner");
        Release(ov.hwnd);
        CheckMode(!ov.st.dragging && ov.st.click_pending && ov.st.hover_valid && !ov.st.done && !ov.st.accepted,
                  "press and release without moving is a click that waits for the double-click time");
        SendMessageW(ov.hwnd, WM_TIMER, kClickTimer + 1, 0);
        CheckMode(ov.st.click_pending && !ov.st.done, "another timer does not end the wait");
        const RECT target = ov.st.hover;
        SendMessageW(ov.hwnd, WM_MOUSEMOVE, 0, 0);
        CheckMode(SameRect(ov.st.hover, target), "moving the mouse leaves a waiting click on its target");
        SendMessageW(ov.hwnd, WM_TIMER, kClickTimer, 0);
        const RECT want = InsideVirtual(target, ov.st);
        CheckMode(ov.st.done && ov.st.accepted && !ov.st.click_pending, "the end of the double-click time accepts the click");
        CheckMode(!IsRectEmpty(&want) && SameRect(ov.st.sel, want), "the click takes the highlighted window, cut to the virtual desktop");
    }
    // The monitor is found in screen pixels and taken in pixels of the frozen
    // screen. The two differ on every desktop that does not start at its
    // primary monitor, so the origin is moved for the second double-click.
    const POINT shifts[] = {POINT{0, 0}, POINT{300, 120}};
    for (const POINT& shift : shifts) {
        HiddenOverlay ov(region_only);
        if (ov.hwnd == nullptr) {
            CheckMode(false, "overlay window can be created");
            return;
        }
        ov.st.vx += shift.x;
        ov.st.vy += shift.y;
        Click(ov.hwnd);
        SendMessageW(ov.hwnd, WM_LBUTTONDBLCLK, MK_LBUTTON, 0);
        POINT screen_pt{};
        GetCursorPos(&screen_pt);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        GetMonitorInfoW(MonitorFromPoint(screen_pt, MONITOR_DEFAULTTONEAREST), &mi);
        OffsetRect(&mi.rcMonitor, -ov.st.vx, -ov.st.vy);
        const RECT want = InsideVirtual(mi.rcMonitor, ov.st);
        if (shift.x == 0 && shift.y == 0) {
            CheckMode(ov.st.done && ov.st.accepted && !ov.st.click_pending, "double-click ends the wait and chooses");
            CheckMode(SameRect(ov.st.sel, want), "double-click takes the whole monitor under the pointer");
        } else {
            CheckMode(ov.st.done && ov.st.accepted && SameRect(ov.st.sel, want),
                      "double-click takes the whole monitor wherever the desktop's origin lies");
        }
    }
    {
        HiddenOverlay ov(region_only);
        if (ov.hwnd == nullptr) return;
        Click(ov.hwnd);
        Press(ov.hwnd);
        CheckMode(!ov.st.click_pending && ov.st.dragging && !ov.st.done, "pressing again cancels the waiting click");
        SendMessageW(ov.hwnd, WM_KEYDOWN, VK_ESCAPE, 0);
        CheckMode(ov.st.done && !ov.st.accepted && !ov.st.dragging, "Esc cancels a frame in progress");
    }
    {
        HiddenOverlay ov(region_only);
        if (ov.hwnd == nullptr) return;
        Click(ov.hwnd);
        SendMessageW(ov.hwnd, WM_KEYDOWN, VK_ESCAPE, 0);
        CheckMode(ov.st.done && !ov.st.accepted && !ov.st.click_pending, "Esc cancels a waiting click");
    }
    {
        HiddenOverlay ov(region_only);
        if (ov.hwnd == nullptr) return;
        SendMessageW(ov.hwnd, WM_RBUTTONDOWN, MK_RBUTTON, 0);
        CheckMode(ov.st.done && !ov.st.accepted, "right click cancels");
    }
    {
        HiddenOverlay ov(region_only);
        if (ov.hwnd == nullptr) return;
        Press(ov.hwnd);
        SendMessageW(ov.hwnd, WM_CAPTURECHANGED, 0, 0);
        CheckMode(!ov.st.dragging && !ov.st.done && !ov.st.accepted, "losing the mouse ends a frame without choosing");
        SendMessageW(ov.hwnd, WM_KEYDOWN, VK_ESCAPE, 0);
    }
    {
        HiddenOverlay ov(region_only);
        if (ov.hwnd == nullptr) return;
        Press(ov.hwnd);
        ov.st.p_start = ov.frame_start(120, 90);
        Release(ov.hwnd);
        const RECT want = InsideVirtual(FrameBetween(ov.st.p_start, ov.st.p_end), ov.st);
        CheckMode(ov.st.done && ov.st.accepted && !ov.st.click_pending && SameRect(ov.st.sel, want),
                  "a dragged frame is taken at once");
    }
    {
        HiddenOverlay ov(region_only);
        if (ov.hwnd == nullptr) return;
        Press(ov.hwnd);
        ov.st.p_start = ov.frame_start(10, 10);
        Release(ov.hwnd);
        CheckMode(ov.st.click_pending && !ov.st.done, "a movement of 10 px is still a click");
    }
    {
        HiddenOverlay ov(region_only);
        if (ov.hwnd == nullptr) return;
        Press(ov.hwnd);
        ov.st.p_start = ov.frame_start(15, 15);
        Release(ov.hwnd);
        CheckMode(ov.st.done && ov.st.accepted, "a movement of 15 px is a frame");
    }
    {
        HiddenOverlay ov(region_only);
        if (ov.hwnd == nullptr) return;
        SendMessageW(ov.hwnd, WM_KEYDOWN, VK_RETURN, 0);
        CheckMode(ov.st.done && ov.st.accepted && SameRect(ov.st.sel, RECT{0, 0, ov.st.vw, ov.st.vh}),
                  "Enter takes the whole virtual desktop");
    }
    {
        HiddenOverlay ov(region_only);
        if (ov.hwnd == nullptr) return;
        SendMessageW(ov.hwnd, WM_KEYDOWN, VK_SPACE, 0);
        CheckMode(ov.st.done && ov.st.accepted, "Space takes the whole virtual desktop too");
    }
    {
        HiddenOverlay ov(region_only);
        if (ov.hwnd == nullptr) return;
        const HWND hwnd = ov.hwnd;
        DestroyOverlayWindows(ov.st);
        CheckMode(!IsWindow(hwnd) && ov.st.windows.empty(), "destroying the overlay closes its windows");
    }
}

int CheckPainting() {
    const std::vector<uint8_t> frozen = MakeFrozen(kPaintW, kPaintH);
    OverlayState st;
    st.vw = kPaintW;
    st.vh = kPaintH;
    st.frozen = &frozen;
    BuildDimmed(frozen, st.dim);
    st.hover = RECT{100, 80, 500, 400};
    st.hover_valid = true;

    Gdiplus::Bitmap primary(kPaintW, kPaintH, PixelFormat32bppARGB);
    Gdiplus::Bitmap other(kPaintW, kPaintH, PixelFormat32bppARGB);
    {
        Gdiplus::Graphics g1(&primary);
        PaintOverlay(g1, st, MonitorSurface{0, 0, kPaintW, kPaintH, 1.0f, true});
        Gdiplus::Graphics g2(&other);
        PaintOverlay(g2, st, MonitorSurface{0, 0, kPaintW, kPaintH, 1.0f, false});
    }
    int failures = 0;
    Gdiplus::Color c;
    primary.GetPixel(200, 160, &c);
    Check(c.GetValue() == ArgbAt(frozen, 200, 160, 100), "the hovered window is shown undimmed", failures);
    primary.GetPixel(20, 20, &c);
    Check(c.GetValue() == ArgbAt(frozen, 20, 20, 42), "everything else is darkened", failures);
    primary.GetPixel(640, 23, &c);
    Check(c.GetValue() == Gdiplus::Color(255, 28, 30, 34).GetValue(), "the instruction bar is drawn on the primary monitor", failures);
    other.GetPixel(640, 23, &c);
    Check(c.GetValue() == ArgbAt(frozen, 640, 23, 42), "the instruction bar is left out on the other monitors", failures);
    other.GetPixel(200, 160, &c);
    Check(c.GetValue() == ArgbAt(frozen, 200, 160, 100), "the hovered window is shown undimmed on every monitor", failures);
    return failures;
}

int RunChecks(InvisiblePopup& popup_a, InvisiblePopup& popup_b) {
    int failures = CheckDimming();
    failures += CheckClipping();
    failures += CheckHoverTargets(popup_a, popup_b);
    CheckWindowProcedure(false, failures);
    CheckWindowProcedure(true, failures);
    failures += CheckPainting();
    // Too few pixels for the stated size: nothing is shown and nothing chosen.
    const SelectionResult guard = RunSelectionOverlay(std::vector<uint8_t>{1, 2, 3, 4, 5, 6, 7, 8}, 0, 0, 320, 200, false);
    Check(!guard.accepted && IsRectEmpty(&guard.rect), "a frozen screen smaller than stated is refused", failures);
    return failures;
}

} // namespace

int RunSnipOverlaySelfTest() {
    if (!selftest::HasInteractiveDesktop()) {
        printf("[SKIP] snip_overlay self-test: no interactive desktop in this session\n");
        return 0;
    }
    // Destroyed on every exit path, so no popup outlives the test.
    InvisiblePopup popup_a;
    InvisiblePopup popup_b;
    const int failures = RunChecks(popup_a, popup_b);
    printf(failures == 0 ? "snip_overlay self-test: all checks passed\n" : "snip_overlay self-test: FAILURES\n");
    return failures == 0 ? 0 : 1;
}

} // namespace snip
} // namespace privateshot
