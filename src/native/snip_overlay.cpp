#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "snip_overlay.h"

#include "monitor_geometry.h"
#include "privateshot_inference.h"
#include "session_messages.h"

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

// Takes the frame between two corners, cut to the virtual desktop. The dragged
// frame of the mouse and the span of the keyboard both end here.
bool TakeFrame(OverlayState& st, POINT a, POINT b) {
    const v2::Rect sel = v2::NormalizeRect(a.x, a.y, b.x, b.y);
    RECT clipped{};
    if (!ClipToVirtual(RECT{sel.x, sel.y, sel.x + sel.w, sel.y + sel.h}, st, clipped)) return false;
    st.sel = clipped;
    st.accepted = true;
    st.done = true;
    return true;
}

POINT VirtualToScreen(const OverlayState& st, POINT pt) {
    return POINT{pt.x + st.vx, pt.y + st.vy};
}

// The keyboard point; before the first key it is where the pointer is.
POINT KeyPoint(const OverlayState& st) {
    return st.key_point_valid ? st.key_point : CursorVirtual(st);
}

// Moves the keyboard point inside the virtual desktop and marks what lies under
// it. A move ends the note "Bereich zu klein".
void MoveKeyPoint(OverlayState& st, POINT pt) {
    pt.x = std::clamp<LONG>(pt.x, 0, st.vw);
    pt.y = std::clamp<LONG>(pt.y, 0, st.vh);
    st.key_point = pt;
    st.key_point_valid = true;
    st.span_too_small = false;
    UpdateHover(st, VirtualToScreen(st, pt));
}

LRESULT CALLBACK OverlayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* w = reinterpret_cast<OverlayWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE: {
        // Sent while the window is made, with its structure. A message from anywhere else
        // finds the window's state set already, or comes without the structure: refused.
        if (w != nullptr || lParam == 0) return -1;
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
        // Lock, logoff and a cut line reach the window as WM_WTSSESSION_CHANGE (block N).
        WTSRegisterSessionNotification(hwnd, NOTIFY_FOR_THIS_SESSION);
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
            // The mouse takes over from the keyboard; the point stays where it is.
            ov->spanning = false;
            ov->span_too_small = false;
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
                // The keyboard point follows the pointer, and with a span its
                // moving corner does: the anchor stays.
                ov->key_point = CursorVirtual(*ov);
                ov->key_point_valid = true;
                ov->span_too_small = false;
                // Recomputed on every move: the target is an area, so staying
                // inside the same window costs a compare, nothing more.
                changed = ov->spanning || UpdateHover(*ov, CursorScreen());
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
            if (sel.w >= kMinDragPx && sel.h >= kMinDragPx && TakeFrame(*ov, ov->p_start, ov->p_end)) return 0;
            // A click takes what is under the pointer. It is accepted once a
            // second click can no longer turn this into a double click,
            // because that means the whole monitor.
            UpdateHover(*ov, CursorScreen());
            ov->click_pending = true;
            InvalidateAll(*ov);
            SetTimer(hwnd, kClickTimer, GetDoubleClickTime(), nullptr);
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
    case WM_WTSSESSION_CHANGE:
    case WM_POWERBROADCAST:
    case WM_DISPLAYCHANGE:
    case WM_DPICHANGED:
        // The session goes away, the computer sleeps or the monitors change
        // under the capture: it ends the way Esc ends it (block N).
        if (w && w->shared && session::EndsCapture(msg, wParam)) {
            if (w->shared->dragging) ReleaseCapture();
            CancelOverlay(hwnd, *w->shared);
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    case WM_KEYDOWN:
        if (w && w->shared) {
            OverlayState* ov = w->shared;
            if (wParam == VK_ESCAPE) {
                // Esc comes first. A keyboard span goes back and the point stays;
                // everything else is the cancel of the mouse.
                if (ov->dragging) ReleaseCapture();
                if (ov->spanning) {
                    ov->spanning = false;
                    ov->span_too_small = false;
                    InvalidateAll(*ov);
                } else {
                    CancelOverlay(hwnd, *ov);
                }
            } else {
                const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                if (HandleKey(hwnd, *ov, static_cast<int>(wParam), ctrl, shift)) InvalidateAll(*ov);
            }
        }
        return 0;
    case WM_KILLFOCUS:
        // Losing the keyboard ends a span; the point stays where it is.
        if (w && w->shared && w->shared->spanning) {
            w->shared->spanning = false;
            w->shared->span_too_small = false;
            InvalidateAll(*w->shared);
        }
        return 0;
    case WM_DESTROY: {
        if (w) {
            WTSUnRegisterSessionNotification(hwnd);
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

void EndOverlay(OverlayState& st) {
    DestroyOverlayWindows(st);
    InferenceEngine::SecureZeroAndVerify(st.dim);
}

namespace {

// Ends an overlay on every way out of a scope, the unwinding of a throw included:
// a run that runs out of memory leaves neither a window open nor the darkened
// copy in memory.
struct OverlayEnd {
    OverlayState& st;
    ~OverlayEnd() { EndOverlay(st); }
};

} // namespace

bool HandleKey(HWND hwnd, OverlayState& st, int key, bool ctrl, bool shift) {
    // While a mouse action is under way the point keys wait; Enter and Space
    // keep their first meaning, everything.
    const bool mouse_busy = st.dragging || st.click_pending;
    const int step = ctrl ? 10 : 1;
    bool changed = false;
    switch (key) {
    case VK_LEFT:
    case VK_RIGHT:
    case VK_UP:
    case VK_DOWN: {
        if (mouse_busy) break;
        POINT pt = KeyPoint(st);
        // Shift+Arrow begins an area where the point is: the point becomes its anchor.
        if (shift && !st.spanning) {
            st.spanning = true;
            st.anchor = pt;
        }
        if (key == VK_LEFT) pt.x -= step;
        if (key == VK_RIGHT) pt.x += step;
        if (key == VK_UP) pt.y -= step;
        if (key == VK_DOWN) pt.y += step;
        MoveKeyPoint(st, pt);
        changed = true;
        break;
    }
    case VK_PRIOR:
    case VK_NEXT:
    case VK_HOME:
    case VK_END: {
        if (mouse_busy) break;
        JumpKey jump = JumpKey::Up;
        if (key == VK_NEXT) jump = JumpKey::Down;
        if (key == VK_HOME) jump = JumpKey::LeftEdge;
        if (key == VK_END) jump = JumpKey::RightEdge;
        POINT pt = KeyPoint(st);
        // No monitor in that direction: nothing moves.
        if (JumpCenter(MonitorSurfaces(st.vx, st.vy, st.vw, st.vh), VirtualToScreen(st, pt), jump, pt)) {
            MoveKeyPoint(st, POINT{pt.x - st.vx, pt.y - st.vy});
            changed = true;
        }
        break;
    }
    case VK_RETURN:
    case VK_SPACE: {
        if (!mouse_busy && st.spanning) {
            // What the frame shows, from 2 x 2 px on; under that the overlay stays.
            const v2::Rect sel = v2::NormalizeRect(st.anchor.x, st.anchor.y, st.key_point.x, st.key_point.y);
            const bool taken = sel.w >= kMinSpanPx && sel.h >= kMinSpanPx && TakeFrame(st, st.anchor, st.key_point);
            if (!taken) st.span_too_small = true;
            changed = true;
            break;
        }
        if (!mouse_busy && ctrl && key == VK_RETURN) {
            // The window under the point, the way a click takes it.
            UpdateHover(st, VirtualToScreen(st, KeyPoint(st)));
            AcceptHover(hwnd, st);
            changed = true;
            break;
        }
        // Everything, also in the middle of a drag or of a waiting click.
        if (st.dragging) ReleaseCapture();
        ClearClickPending(hwnd, st);
        st.sel = RECT{0, 0, st.vw, st.vh};
        st.accepted = st.vw > 0 && st.vh > 0;
        st.done = true;
        changed = true;
        break;
    }
    default:
        break;
    }
    // The key hints join the instruction bar after the first key that did something.
    if (changed) st.keys_used = true;
    return changed;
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
    const OverlayEnd end{ov};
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
    if (ov.accepted) {
        result.accepted = true;
        result.rect = ov.sel;
    }
    return result;
}

} // namespace snip
} // namespace privateshot
