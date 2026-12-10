#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "snip_overlay.h"

#include "monitor_geometry.h"
#include "privateshot_inference.h"

#include <algorithm>

namespace privateshot {
namespace snip {

namespace {

constexpr wchar_t kOverlayClass[] = L"PrivateShotSnipOverlay";
// Below this size in either direction a pressed-and-released mouse is a click.
constexpr int kMinDragPx = 15;

struct OverlayWindow {
    OverlayState* shared = nullptr;
    MonitorSurface mon;
    HDC back_dc = nullptr;
    HBITMAP back_bmp = nullptr;
    HGDIOBJ old_bmp = nullptr;
};

LRESULT CALLBACK OverlayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

void ApplyPerMonitorDpi(HWND hwnd) {
    using Fn = BOOL(WINAPI*)(HWND, DPI_AWARENESS_CONTEXT);
    static HMODULE hUser = GetModuleHandleW(L"user32.dll");
    static auto p = hUser ? reinterpret_cast<Fn>(GetProcAddress(hUser, "SetWindowDpiAwarenessContext")) : nullptr;
    if (p) p(hwnd, reinterpret_cast<DPI_AWARENESS_CONTEXT>(-4));
}

void RegisterOverlayClass() {
    static bool registered = false;
    if (registered) return;
    WNDCLASSW wc{};
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = OverlayWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kOverlayClass;
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32515));
    RegisterClassW(&wc);
    registered = true;
}

POINT CursorScreen() {
    POINT pt{};
    GetCursorPos(&pt);
    return pt;
}

POINT CursorVirtual(const OverlayState& st) {
    const POINT pt = CursorScreen();
    // GetCursorPos returns physical screen pixels under per-monitor V2; the
    // virtual desktop origin can be negative, so clamp after subtracting it.
    const long long x = std::max<long long>(0, std::min<long long>(st.vw, static_cast<long long>(pt.x) - st.vx));
    const long long y = std::max<long long>(0, std::min<long long>(st.vh, static_cast<long long>(pt.y) - st.vy));
    return POINT{static_cast<LONG>(x), static_cast<LONG>(y)};
}

void InvalidateAll(const OverlayState& st) {
    for (HWND h : st.windows) {
        if (IsWindow(h)) InvalidateRect(h, nullptr, FALSE);
    }
}

// Ends the wait for a second click.
void ClearClickPending(HWND hwnd, OverlayState& st) {
    st.click_pending = false;
    KillTimer(hwnd, kClickTimer);
}

void CancelOverlay(HWND hwnd, OverlayState& st) {
    ClearClickPending(hwnd, st);
    st.accepted = false;
    st.done = true;
}

// Takes the highlighted target of a waiting click.
void AcceptHover(HWND hwnd, OverlayState& st) {
    ClearClickPending(hwnd, st);
    RECT clipped{};
    if (st.hover_valid && ClipToVirtual(st.hover, st, clipped)) {
        st.sel = clipped;
        st.accepted = true;
    }
    st.done = true;
}

// Takes the whole monitor under the pointer.
void AcceptMonitorAt(OverlayState& st, POINT screen_pt) {
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    RECT clipped{};
    if (!GetMonitorInfoW(MonitorFromPoint(screen_pt, MONITOR_DEFAULTTONEAREST), &mi)) {
        clipped = RECT{0, 0, st.vw, st.vh};
    } else {
        // The monitor is named in screen pixels; the pick is in pixels of the
        // frozen screen, which starts at the desktop's origin.
        OffsetRect(&mi.rcMonitor, -st.vx, -st.vy);
        if (!ClipToVirtual(mi.rcMonitor, st, clipped)) clipped = RECT{0, 0, st.vw, st.vh};
    }
    st.sel = clipped;
    st.accepted = clipped.right > clipped.left && clipped.bottom > clipped.top;
    st.done = true;
}

LRESULT CALLBACK OverlayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* w = reinterpret_cast<OverlayWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        w = static_cast<OverlayWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(w));
        ApplyPerMonitorDpi(hwnd);
        HDC hdc = GetDC(hwnd);
        // The DC of this window reports the DPI of the monitor it lies on.
        const int dpi = GetDeviceCaps(hdc, LOGPIXELSX);
        w->back_dc = CreateCompatibleDC(hdc);
        w->back_bmp = CreateCompatibleBitmap(hdc, w->mon.w, w->mon.h);
        w->old_bmp = SelectObject(w->back_dc, w->back_bmp);
        ReleaseDC(hwnd, hdc);
        if (dpi > 0) w->mon.dpi = static_cast<float>(dpi) / 96.0f;
        if (w->shared) w->shared->windows.push_back(hwnd);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        if (w && w->back_dc) {
            {
                Gdiplus::Graphics gr(w->back_dc);
                PaintOverlay(gr, *w->shared, w->mon);
            }
            BitBlt(hdc, 0, 0, w->mon.w, w->mon.h, w->back_dc, 0, 0, SRCCOPY);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN:
        if (w && w->shared) {
            OverlayState* ov = w->shared;
            ClearClickPending(hwnd, *ov);
            ov->dragging = true;
            ov->p_start = CursorVirtual(*ov);
            ov->p_end = ov->p_start;
            SetCapture(hwnd);
            InvalidateAll(*ov);
        }
        return 0;
    case WM_MOUSEMOVE:
        if (w && w->shared && !w->shared->click_pending) {
            OverlayState* ov = w->shared;
            bool changed = false;
            if (ov->dragging) {
                ov->p_end = CursorVirtual(*ov);
                changed = true;
            } else {
                // Recomputed on every move: the target is an area, so staying
                // inside the same window costs a compare, nothing more.
                changed = UpdateHover(*ov, CursorScreen());
            }
            if (changed) InvalidateAll(*ov);
        }
        return 0;
    case WM_LBUTTONUP:
        if (w && w->shared && w->shared->dragging) {
            OverlayState* ov = w->shared;
            ReleaseCapture();
            ov->dragging = false;
            ov->p_end = CursorVirtual(*ov);
            const v2::Rect sel = v2::NormalizeRect(ov->p_start.x, ov->p_start.y, ov->p_end.x, ov->p_end.y);
            RECT clipped{};
            if (sel.w >= kMinDragPx && sel.h >= kMinDragPx &&
                ClipToVirtual(RECT{sel.x, sel.y, sel.x + sel.w, sel.y + sel.h}, *ov, clipped)) {
                ov->sel = clipped;
                ov->accepted = true;
                ov->done = true;
            } else {
                // A click takes what is under the pointer. It is accepted once a
                // second click can no longer turn this into a double click,
                // because that means the whole monitor.
                UpdateHover(*ov, CursorScreen());
                ov->click_pending = true;
                InvalidateAll(*ov);
                SetTimer(hwnd, kClickTimer, GetDoubleClickTime(), nullptr);
            }
        }
        return 0;
    case WM_LBUTTONDBLCLK:
        if (w && w->shared) {
            OverlayState* ov = w->shared;
            if (ov->dragging) ReleaseCapture();
            ov->dragging = false;
            ClearClickPending(hwnd, *ov);
            AcceptMonitorAt(*ov, CursorScreen());
        }
        return 0;
    case WM_TIMER:
        if (w && w->shared && w->shared->click_pending && wParam == kClickTimer) {
            AcceptHover(hwnd, *w->shared);
        }
        return 0;
    case WM_CAPTURECHANGED:
        // Another window took the mouse in the middle of a drag: show the hover
        // state again instead of a frame that can no longer be finished.
        if (w && w->shared && w->shared->dragging) {
            w->shared->dragging = false;
            InvalidateAll(*w->shared);
        }
        return 0;
    case WM_RBUTTONDOWN:
        if (w && w->shared) {
            if (w->shared->dragging) ReleaseCapture();
            CancelOverlay(hwnd, *w->shared);
        }
        return 0;
    case WM_KEYDOWN:
        if (w && w->shared) {
            OverlayState* ov = w->shared;
            if (wParam == VK_ESCAPE) {
                if (ov->dragging) ReleaseCapture();
                CancelOverlay(hwnd, *ov);
            } else if (wParam == VK_RETURN || wParam == VK_SPACE) {
                if (ov->dragging) ReleaseCapture();
                ClearClickPending(hwnd, *ov);
                ov->sel = RECT{0, 0, ov->vw, ov->vh};
                ov->accepted = ov->vw > 0 && ov->vh > 0;
                ov->done = true;
            }
        }
        return 0;
    case WM_DESTROY: {
        if (w) {
            if (w->back_dc) {
                SelectObject(w->back_dc, w->old_bmp);
                DeleteObject(w->back_bmp);
                DeleteDC(w->back_dc);
                w->back_dc = nullptr;
                w->back_bmp = nullptr;
            }
            if (w->shared) w->shared->done = true;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            delete w;
        }
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

HWND CreateOverlayWindow(OverlayState& st, const MonitorSurface& mon, bool visible) {
    RegisterOverlayClass();
    auto* ctx = new OverlayWindow();
    ctx->shared = &st;
    ctx->mon = mon;
    const HWND hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        kOverlayClass,
        L"PrivateShot Region Selection",
        WS_POPUP | (visible ? WS_VISIBLE : 0),
        mon.left, mon.top, mon.w, mon.h,
        nullptr, nullptr, GetModuleHandleW(nullptr), ctx
    );
    if (hwnd == nullptr) delete ctx;
    return hwnd;
}

void DestroyOverlayWindows(OverlayState& st) {
    const std::vector<HWND> windows = st.windows;
    st.windows.clear();
    for (HWND h : windows) {
        if (IsWindow(h)) DestroyWindow(h);
    }
}

SelectionResult RunSelectionOverlay(
    const std::vector<uint8_t>& frozen, int vx, int vy, int vw, int vh, bool region_only
) {
    SelectionResult result;
    if (vw <= 0 || vh <= 0 || frozen.size() < static_cast<size_t>(vw) * static_cast<size_t>(vh) * 4) {
        return result;
    }
    OverlayState ov;
    ov.vx = vx;
    ov.vy = vy;
    ov.vw = vw;
    ov.vh = vh;
    ov.frozen = &frozen;
    ov.region_only = region_only;
    BuildDimmed(frozen, ov.dim);

    HWND focus_hwnd = nullptr;
    for (const MonitorSurface& surface : MonitorSurfaces(vx, vy, vw, vh)) {
        const HWND hwnd = CreateOverlayWindow(ov, surface, true);
        if (hwnd != nullptr && (focus_hwnd == nullptr || surface.primary)) focus_hwnd = hwnd;
    }
    if (focus_hwnd != nullptr) {
        SetForegroundWindow(focus_hwnd);
        SetFocus(focus_hwnd);
        MSG msg{};
        BOOL got = 0;
        while (!ov.done && (got = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        // A quit message that arrived meanwhile was meant for the caller's loop.
        if (got == 0) PostQuitMessage(0);
    }
    DestroyOverlayWindows(ov);
    if (ov.accepted) {
        result.accepted = true;
        result.rect = ov.sel;
    }
    // The darkened copy holds screen pixels just like the frozen screen itself.
    InferenceEngine::SecureZeroAndVerify(ov.dim);
    return result;
}

} // namespace snip
} // namespace privateshot
