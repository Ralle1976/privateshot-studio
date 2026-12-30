// The floating countdown pill: it counts down the capture delay without taking
// the focus, so menus that are open and the edge bars stay open.
// A part of the app's one translation unit: main_win32.cpp includes it in
// definition order, nothing else does.
#ifndef PRIVATESHOT_WIN32_COUNTDOWN_H
#define PRIVATESHOT_WIN32_COUNTDOWN_H

namespace {

// =========================================================================
// Countdown Floating Pill (Non-Activating so Menus / Edge Bars Stay Open!)
// =========================================================================

struct CountdownState {
    int remaining_ms = 0;
    int total_ms = 0;
    bool cancelled = false;
    bool snap_now = false;
    int hover_btn = 0; // 1 = +5s, 2 = Sofort, 3 = Abbruch
    Gdiplus::RectF rc_plus5{};
    Gdiplus::RectF rc_now{};
    Gdiplus::RectF rc_cancel{};
};

LRESULT CALLBACK CountdownWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<CountdownState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    // Block N: a countdown that ran while the session was locked or the
    // computer went to standby is called off; nothing is taken after the resume.
    if (st && session::EndsCapture(msg, wParam)) {
        st->cancelled = true;
        if (msg == WM_POWERBROADCAST) return DefWindowProcW(hwnd, msg, wParam, lParam);
        return 0;
    }
    if (msg == WM_MOUSEMOVE && st) {
        float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
        float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));
        int nh = 0;
        if (ContainsPoint(st->rc_plus5, fx, fy)) nh = 1;
        else if (ContainsPoint(st->rc_now, fx, fy)) nh = 2;
        else if (ContainsPoint(st->rc_cancel, fx, fy)) nh = 3;
        SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(nh ? 32649 : 32512)));
        if (nh != st->hover_btn) {
            st->hover_btn = nh;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    if (msg == WM_LBUTTONDOWN && st) {
        float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
        float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));
        if (ContainsPoint(st->rc_plus5, fx, fy)) {
            st->total_ms += 5000;
            st->remaining_ms += 5000;
            InvalidateRect(hwnd, nullptr, FALSE);
        } else if (ContainsPoint(st->rc_now, fx, fy)) {
            st->snap_now = true;
        } else if (ContainsPoint(st->rc_cancel, fx, fy)) {
            st->cancelled = true;
        }
        return 0;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        int w = rc.right, h = rc.bottom;
        HDC memDC = CreateCompatibleDC(hdc);
        HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, h);
        HGDIOBJ oldBmp = SelectObject(memDC, memBmp);
        {
            Gdiplus::Graphics gr(memDC);
            gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            gr.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
            gr.Clear(Gdiplus::Color(255, 30, 33, 38));
            DrawRoundRect(gr, 1.0f, 1.0f, static_cast<float>(w - 2), static_cast<float>(h - 2), 8.0f, Gdiplus::Color(255, 100, 116, 139), 1.5f);

            const UiTheme t = GetUiTheme(true, g_app ? g_app->cvd_mode : 0);
            float s = g_app ? std::min(1.45f, g_app->ui_scale) : 1.25f;

            // Progress strip at bottom edge
            if (st && st->total_ms > 0) {
                float frac = std::max(0.0f, std::min(1.0f, static_cast<float>(st->remaining_ms) / static_cast<float>(st->total_ms)));
                Gdiplus::SolidBrush progBr(Gdiplus::Color(220, 59, 130, 246));
                gr.FillRectangle(&progBr, 4.0f, static_cast<float>(h) - 4.0f, (static_cast<float>(w) - 8.0f) * frac, 2.5f);
            }

            Gdiplus::SolidBrush dotBr(Gdiplus::Color(t.redact_col));
            gr.FillEllipse(&dotBr, 12.0f, (h - 11.0f) * 0.5f, 11.0f, 11.0f);

            Gdiplus::FontFamily ff(L"Segoe UI");
            Gdiplus::Font font(&ff, std::min(19.0f, 13.5f * s), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::Font fMini(&ff, std::min(15.0f, 11.0f * s), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::SolidBrush txtBr(Gdiplus::Color(255, 248, 250, 252));

            float bh = std::max(24.0f, h - 14.0f);
            float by = (h - bh) * 0.5f;
            float cancel_w = 28.0f * s;
            float now_w = 50.0f * s;
            float plus_w = 38.0f * s;
            float gap = 5.0f * s;

            if (st) {
                st->rc_cancel = Gdiplus::RectF(w - 8.0f - cancel_w, by, cancel_w, bh);
                st->rc_now = Gdiplus::RectF(st->rc_cancel.X - gap - now_w, by, now_w, bh);
                st->rc_plus5 = Gdiplus::RectF(st->rc_now.X - gap - plus_w, by, plus_w, bh);

                Gdiplus::StringFormat sfC;
                sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
                sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);

                FillRoundRect(gr, st->rc_plus5.X, st->rc_plus5.Y, st->rc_plus5.Width, st->rc_plus5.Height, 5.0f,
                              Gdiplus::Color(st->hover_btn == 1 ? 0xFF374151 : 0xFF262930));
                DrawRoundRect(gr, st->rc_plus5.X, st->rc_plus5.Y, st->rc_plus5.Width, st->rc_plus5.Height, 5.0f, Gdiplus::Color(0xFF64748B), 1.0f);
                gr.DrawString(L"+5s", -1, &fMini, st->rc_plus5, &sfC, &txtBr);

                FillRoundRect(gr, st->rc_now.X, st->rc_now.Y, st->rc_now.Width, st->rc_now.Height, 5.0f,
                              Gdiplus::Color(st->hover_btn == 2 ? 0xFF274B7A : 0xFF1E3A5F));
                DrawRoundRect(gr, st->rc_now.X, st->rc_now.Y, st->rc_now.Width, st->rc_now.Height, 5.0f, Gdiplus::Color(0xFF64748B), 1.0f);
                gr.DrawString(L"Sofort", -1, &fMini, st->rc_now, &sfC, &txtBr);

                FillRoundRect(gr, st->rc_cancel.X, st->rc_cancel.Y, st->rc_cancel.Width, st->rc_cancel.Height, 5.0f,
                              Gdiplus::Color(st->hover_btn == 3 ? 0xFF991B1B : 0xFF262930));
                DrawRoundRect(gr, st->rc_cancel.X, st->rc_cancel.Y, st->rc_cancel.Width, st->rc_cancel.Height, 5.0f, Gdiplus::Color(0xFF64748B), 1.0f);
                ui::DrawText(gr, L"\u2715", fMini, st->rc_cancel, &sfC, &txtBr);
            }

            double sec = st ? (st->remaining_ms / 1000.0) : 0.0;
            wchar_t txt[128];
            swprintf_s(txt, L"Aufnahme in %.1f s", std::max(0.0, sec));
            Gdiplus::StringFormat sf;
            sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            float txt_max_w = st ? (st->rc_plus5.X - 34.0f) : static_cast<float>(w - 42);
            gr.DrawString(txt, -1, &font, Gdiplus::RectF(30.0f, 0.0f, std::max(60.0f, txt_max_w), static_cast<float>(h)), &sf, &txtBr);
        }
        BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
        SelectObject(memDC, oldBmp);
        DeleteObject(memBmp);
        DeleteDC(memDC);
        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool RunNonActivatingCountdown(int delay_ms) {
    static bool cd_reg = false;
    if (!cd_reg) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = CountdownWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"PrivateShotCountdownPill";
        RegisterClassW(&wc);
        cd_reg = true;
    }
    RECT wa{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    float s = g_app ? std::min(1.45f, g_app->ui_scale) : 1.25f;
    int pw = static_cast<int>(std::round(308.0f * s));
    int ph = static_cast<int>(std::round(46.0f * s));
    int px = wa.right - pw - 24;
    int py = wa.bottom - ph - 24;

    CountdownState cd_st{};
    cd_st.remaining_ms = delay_ms;
    cd_st.total_ms = delay_ms;

    HWND cd_hwnd = CreateWindowExW(
        WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        L"PrivateShotCountdownPill",
        L"",
        WS_POPUP,
        px, py, pw, ph,
        nullptr, nullptr, GetModuleHandleW(nullptr), nullptr
    );
    SetWindowLongPtrW(cd_hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&cd_st));
    WTSRegisterSessionNotification(cd_hwnd, NOTIFY_FOR_THIS_SESSION);
    ShowWindow(cd_hwnd, SW_SHOWNOACTIVATE);
    UpdateWindow(cd_hwnd);

    auto t_start = std::chrono::steady_clock::now();
    while (!cd_st.cancelled && !cd_st.snap_now) {
        auto now = std::chrono::steady_clock::now();
        int elapsed_ms = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(now - t_start).count());
        cd_st.remaining_ms = cd_st.total_ms - elapsed_ms;
        if (cd_st.remaining_ms <= 0) break;

        InvalidateRect(cd_hwnd, nullptr, FALSE);
        UpdateWindow(cd_hwnd);
        MSG m{};
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        Sleep(50);
    }
    WTSUnRegisterSessionNotification(cd_hwnd);
    DestroyWindow(cd_hwnd);
    if (cd_st.cancelled) {
        return false;
    }
    Sleep(70);
    return true;
}

} // namespace

#endif // PRIVATESHOT_WIN32_COUNTDOWN_H
