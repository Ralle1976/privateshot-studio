#include "scroll_capture.h"

#include "privateshot_inference.h"
#include "session_messages.h"

#include <algorithm>

namespace privateshot {
namespace scrollcap {

namespace {

constexpr wchar_t kPillClass[] = L"PrivateShotScrollPill";
constexpr wchar_t kRingClass[] = L"PrivateShotScrollRing";
constexpr UINT_PTR kPollTimer = 1;
// Between two captures of the area: often enough for a scroll step to keep
// a quarter of the frame, seldom enough to leave the machine to the page.
constexpr UINT kPollMs = 75;
constexpr int kDoneId = 1;
constexpr int kCancelId = 2;
// Width of the frame around the area, at 96 dpi.
constexpr int kRingPx = 3;

const COLORREF kFrameLight = RGB(248, 250, 252);
const COLORREF kFrameEdge = RGB(28, 30, 34);
const COLORREF kFrameHint = RGB(251, 191, 36);

// Pixels per inch of the monitor an area lies on.
int MonitorDpi(const RECT& area) {
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(MonitorFromRect(&area, MONITOR_DEFAULTTONEAREST), &mi) && mi.szDevice[0] != L'\0') {
        HDC dc = CreateDCW(mi.szDevice, nullptr, nullptr, nullptr);
        if (dc) {
            const int dpi = GetDeviceCaps(dc, LOGPIXELSX);
            DeleteDC(dc);
            if (dpi > 0) return dpi;
        }
    }
    return 96;
}

RECT WorkingArea(const RECT& area) {
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(MonitorFromRect(&area, MONITOR_DEFAULTTONEAREST), &mi)) return mi.rcWork;
    return area;
}

// Fails quietly where the class exists already.
void RegisterWindowClass(const wchar_t* name, WNDPROC proc) {
    WNDCLASSW wc{};
    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32515));
    wc.lpszClassName = name;
    RegisterClassW(&wc);
}

} // namespace

// Everything of the capture that belongs to the windows.
struct ScrollCapture::State {
    // What the pill window owns for as long as it exists.
    struct Pill {
        ScrollCapture* owner = nullptr;
        HDC back_dc = nullptr;
        HBITMAP back_bmp = nullptr;
        HGDIOBJ old_bmp = nullptr;
        PillLayout layout;
        bool dragging = false;
        POINT drag_start{};
        POINT window_start{};
    };

    static Pill* PillOf(HWND hwnd) {
        return reinterpret_cast<Pill*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    static ScrollCapture* OwnerOf(HWND hwnd) {
        return reinterpret_cast<ScrollCapture*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    // One capture of the area goes to the session; Esc ends the capture.
    void Poll() {
        if (!engine || owner->session().over()) return;
        int w = 0, h = 0;
        // A frame that did not come out whole counts as one that failed.
        if (!engine->CaptureRectToRAM(captured.left, captured.top, captured.right - captured.left,
                                      captured.bottom - captured.top, frame, w, h) ||
            w != captured.right - captured.left || h != captured.bottom - captured.top) {
            frame.clear();
        }
        const bool hint_before = owner->session().hint_due();
        const int rows_before = owner->session().rows();
        owner->session().Poll(frame, (GetAsyncKeyState(VK_ESCAPE) & 0x8000) != 0, GetTickCount());
        // The hint came or went, or the strip grew: the pill says how tall the
        // strip is, and a pill drawn once left it at the first frame's count.
        if (hint_before != owner->session().hint_due() || rows_before != owner->session().rows()) owner->Refresh();
    }

    // A click on the pill background moves the pill, but never onto the area:
    // what the pill covers is not captured.
    void DragTo(HWND hwnd, const Pill& pill) {
        POINT now{};
        GetCursorPos(&now);
        RECT target = owner->pill_rect();
        OffsetRect(&target, now.x - pill.drag_start.x, now.y - pill.drag_start.y);
        RECT overlap{};
        if (!IntersectRect(&overlap, &target, &owner->area_)) {
            SetWindowPos(hwnd, nullptr, target.left, target.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }

    static LRESULT CALLBACK PillProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        Pill* win = PillOf(hwnd);
        switch (msg) {
        case WM_CREATE: {
            if (win != nullptr || lParam == 0) return -1;
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            win = static_cast<Pill*>(cs->lpCreateParams);
            if (!win) return -1;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(win));
            HDC hdc = GetDC(hwnd);
            win->back_dc = CreateCompatibleDC(hdc);
            win->back_bmp = CreateCompatibleBitmap(hdc, win->layout.width, win->layout.height);
            win->old_bmp = SelectObject(win->back_dc, win->back_bmp);
            ReleaseDC(hwnd, hdc);
            // Round corners cut from the window: the desktop shows through.
            const int d = static_cast<int>(16.0f * win->layout.dpi);
            HRGN corners = CreateRoundRectRgn(0, 0, win->layout.width + 1, win->layout.height + 1, d, d);
            if (corners) SetWindowRgn(hwnd, corners, FALSE);
            const auto button = [&](int id, const RECT& rc, const wchar_t* text) {
                CreateWindowExW(0, L"BUTTON", text, WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, hwnd,
                                reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
            };
            button(kDoneId, win->layout.done, L"Fertig");
            button(kCancelId, win->layout.cancel, L"Abbrechen");
            // Lock, logoff and a cut line reach the pill as WM_WTSSESSION_CHANGE (block N).
            WTSRegisterSessionNotification(hwnd, NOTIFY_FOR_THIS_SESSION);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            if (win && win->back_dc) {
                {
                    Gdiplus::Graphics gr(win->back_dc);
                    PaintPill(gr, win->layout, win->owner->session().rows(), win->owner->session().hint_due());
                }
                BitBlt(hdc, 0, 0, win->layout.width, win->layout.height, win->back_dc, 0, 0, SRCCOPY);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_DRAWITEM: {
            if (lParam == 0) return FALSE;
            auto* item = reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
            wchar_t text[32];
            GetWindowTextW(item->hwndItem, text, 32);
            Gdiplus::Graphics gr(item->hDC);
            PaintPillButton(gr, item->rcItem, text, (item->itemState & ODS_SELECTED) != 0,
                            win ? win->layout.dpi : 1.0f);
            return TRUE;
        }
        case WM_COMMAND:
            if (win) {
                if (LOWORD(wParam) == kDoneId) win->owner->session().End();
                else if (LOWORD(wParam) == kCancelId) win->owner->session().Cancel();
            }
            return 0;
        case WM_TIMER:
            if (win && wParam == kPollTimer) win->owner->state_->Poll();
            return 0;
        case WM_LBUTTONDOWN:
            if (win) {
                win->dragging = true;
                RECT rc{};
                GetWindowRect(hwnd, &rc);
                win->window_start = POINT{rc.left, rc.top};
                GetCursorPos(&win->drag_start);
                SetCapture(hwnd);
            }
            return 0;
        case WM_MOUSEMOVE:
            if (win && win->dragging) win->owner->state_->DragTo(hwnd, *win);
            return 0;
        case WM_LBUTTONUP:
            if (win && win->dragging) {
                win->dragging = false;
                ReleaseCapture();
            }
            return 0;
        case WM_CAPTURECHANGED:
            if (win) win->dragging = false;
            return 0;
        case WM_WTSSESSION_CHANGE:
        case WM_POWERBROADCAST:
        case WM_DISPLAYCHANGE:
        case WM_DPICHANGED:
            // The session goes away, the computer sleeps or the monitors change
            // while the strip grows: it ends like Cancel, with nothing taken (block N).
            if (win && session::EndsCapture(msg, wParam)) win->owner->session().Cancel();
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        case WM_CLOSE:
            if (win) win->owner->session().Cancel();
            return 0;
        case WM_DESTROY:
            if (win) {
                WTSUnRegisterSessionNotification(hwnd);
                if (win->back_dc) {
                    SelectObject(win->back_dc, win->old_bmp);
                    DeleteObject(win->back_bmp);
                    DeleteDC(win->back_dc);
                }
                delete win;
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            }
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    // The frame around the area. It lets every click through, so the area
    // stays usable for the scroll.
    static LRESULT CALLBACK RingProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        ScrollCapture* owner = OwnerOf(hwnd);
        switch (msg) {
        case WM_CREATE: {
            if (owner != nullptr || lParam == 0) return -1;
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            owner = static_cast<ScrollCapture*>(cs->lpCreateParams);
            if (!owner) return -1;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(owner));
            SetLayeredWindowAttributes(hwnd, 0, 255, LWA_ALPHA);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            // A dark edge on the outside, so the frame shows on light and dark.
            // Amber while the frames no longer join the strip.
            HBRUSH edge = CreateSolidBrush(kFrameEdge);
            FillRect(hdc, &rc, edge);
            DeleteObject(edge);
            InflateRect(&rc, -1, -1);
            HBRUSH light = CreateSolidBrush(owner && owner->session().hint_due() ? kFrameHint : kFrameLight);
            FillRect(hdc, &rc, light);
            DeleteObject(light);
            EndPaint(hwnd, &ps);
            return 0;
        }
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    ScrollCapture* owner = nullptr;
    float dpi = 1.0f;
    int ring_px = kRingPx;
    RECT pill{};       // where the pill window was placed
    RECT captured{};   // the part of the area that is captured
    HWND pill_wnd = nullptr;
    HWND ring_wnd = nullptr;
    InferenceEngine* engine = nullptr;  // set while Run() polls
    std::vector<uint8_t> frame;         // the area as it was captured last
};

ScrollCapture::ScrollCapture(const RECT& area_screen) : area_(area_screen), state_(std::make_unique<State>()) {
    State& st = *state_;
    st.owner = this;
    st.dpi = static_cast<float>(MonitorDpi(area_screen)) / 96.0f;
    st.ring_px = std::max(kRingPx, static_cast<int>(kRingPx * st.dpi));
    const PillLayout layout = MeasurePill(st.dpi);
    st.pill = PlacePill(area_screen, WorkingArea(area_screen), layout.width, layout.height);
    st.captured = CapturedArea(area_screen, st.pill);

    auto* win = new State::Pill();
    win->owner = this;
    win->layout = layout;
    RegisterWindowClass(kPillClass, &State::PillProc);
    st.pill_wnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kPillClass, L"PrivateShot Scroll-Aufnahme",
        WS_POPUP | WS_CLIPCHILDREN, st.pill.left, st.pill.top, layout.width, layout.height,
        nullptr, nullptr, GetModuleHandleW(nullptr), win
    );
    if (st.pill_wnd == nullptr) {
        delete win;
        session_ = std::make_unique<ScrollSession>(0, 0);
        return;
    }
    const bool has_area = st.captured.right > st.captured.left && st.captured.bottom > st.captured.top;
    if (has_area) {
        RegisterWindowClass(kRingClass, &State::RingProc);
        st.ring_wnd = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TRANSPARENT, kRingClass,
            L"PrivateShot Scroll-Bereich", WS_POPUP,
            st.captured.left - st.ring_px, st.captured.top - st.ring_px,
            st.captured.right - st.captured.left + 2 * st.ring_px, st.captured.bottom - st.captured.top + 2 * st.ring_px,
            nullptr, nullptr, GetModuleHandleW(nullptr), this
        );
        // Only the frame is window. A filled rectangle would hide the page, and
        // the capture takes what lies on screen inside the frame.
        const int frame_w = st.captured.right - st.captured.left + 2 * st.ring_px;
        const int frame_h = st.captured.bottom - st.captured.top + 2 * st.ring_px;
        HRGN frame = CreateRectRgn(0, 0, frame_w, frame_h);
        HRGN inside = CreateRectRgn(st.ring_px, st.ring_px, frame_w - st.ring_px, frame_h - st.ring_px);
        const bool hollow = frame && inside && CombineRgn(frame, frame, inside, RGN_DIFF) != ERROR && SetWindowRgn(st.ring_wnd, frame, FALSE);
        if (hollow) DeleteObject(inside);
        else {
            // Without the hole the frame would be a lid: none is better than that.
            if (frame) DeleteObject(frame);
            if (inside) DeleteObject(inside);
            DestroyWindow(st.ring_wnd);
            st.ring_wnd = nullptr;
        }
    }
    session_ = std::make_unique<ScrollSession>(st.captured.right - st.captured.left, st.captured.bottom - st.captured.top);
}

ScrollCapture::~ScrollCapture() {
    if (state_->ring_wnd && IsWindow(state_->ring_wnd)) DestroyWindow(state_->ring_wnd);
    if (state_->pill_wnd && IsWindow(state_->pill_wnd)) DestroyWindow(state_->pill_wnd);
    // The last frame of the area is screen content, like the strip.
    InferenceEngine::SecureZeroAndVerify(state_->frame);
}

RECT ScrollCapture::capture_area() const {
    return state_->captured;
}

RECT ScrollCapture::pill_rect() const {
    RECT rc = state_->pill;
    if (state_->pill_wnd && GetWindowRect(state_->pill_wnd, &rc)) return rc;
    return rc;
}

HWND ScrollCapture::pill_window() const {
    return state_->pill_wnd;
}

PillLayout ScrollCapture::pill_layout() const {
    if (state_->pill_wnd) {
        if (const State::Pill* win = State::PillOf(state_->pill_wnd)) return win->layout;
    }
    return MeasurePill(state_->dpi);
}

HWND ScrollCapture::ring_window() const {
    return state_->ring_wnd;
}

void ScrollCapture::Show() {
    if (state_->ring_wnd) ShowWindow(state_->ring_wnd, SW_SHOWNOACTIVATE);
    if (state_->pill_wnd) ShowWindow(state_->pill_wnd, SW_SHOWNOACTIVATE);
}

void ScrollCapture::Refresh() {
    if (state_->pill_wnd) InvalidateRect(state_->pill_wnd, nullptr, FALSE);
    if (state_->ring_wnd) InvalidateRect(state_->ring_wnd, nullptr, FALSE);
}

void ScrollCapture::Run(InferenceEngine& engine) {
    const HWND pill = state_->pill_wnd;
    if (pill == nullptr || !session_->accepted()) return;
    state_->engine = &engine;
    Show();
    state_->Poll();
    SetTimer(pill, kPollTimer, kPollMs, nullptr);
    MSG msg{};
    BOOL got = 0;
    while (!session_->over() && IsWindow(pill) && (got = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    // A quit message that arrived meanwhile was meant for the caller's loop.
    if (got == 0) PostQuitMessage(0);
    // The pill window is what polls: without it the capture is at its end.
    if (!IsWindow(pill)) {
        session_->Cancel();
        return;
    }
    KillTimer(pill, kPollTimer);
    state_->engine = nullptr;
}

} // namespace scrollcap
} // namespace privateshot
