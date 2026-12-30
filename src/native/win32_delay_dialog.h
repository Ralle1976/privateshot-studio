// The capture delay from one to 120 seconds: its dialog and its popup menu.
// A part of the app's one translation unit: main_win32.cpp includes it in
// definition order, nothing else does.
#ifndef PRIVATESHOT_WIN32_DELAY_DIALOG_H
#define PRIVATESHOT_WIN32_DELAY_DIALOG_H

namespace {

// =========================================================================
// Dynamic User-Configurable Delay Dialog & Popup Menu (1..120 Seconds)
// =========================================================================

struct DelayDialogState {
    int value_sec = 3;
    std::wstring typed_buf;
    bool typing_fresh = true;
    bool dragging_slider = false;
    bool allow_start_now = true;
    int hover_id = 0; // 1=-5s, 2=-1s, 3=+1s, 4=+5s, 5=Slider, 10=Cancel, 11=Save, 12=StartNow
    int result = 0;   // 0=Cancel, 1=Save, 2=StartNow
    bool done = false;
    Gdiplus::RectF rc_num_box{};
    Gdiplus::RectF rc_step[4]{};
    Gdiplus::RectF rc_slider{};
    Gdiplus::RectF rc_cancel{};
    Gdiplus::RectF rc_save{};
    Gdiplus::RectF rc_start{};
};

void PaintDelayDialog(HWND hwnd, HDC hdc, DelayDialogState* st) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    int cw = rc.right, ch = rc.bottom;
    if (cw <= 0 || ch <= 0 || !st) return;

    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, cw, ch);
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

    {
        const UiTheme t = GetUiTheme(g_app ? g_app->dark_mode : false, g_app ? g_app->cvd_mode : 0);
        float s = g_app ? g_app->ui_scale : 1.25f;
        float pad = 20.0f * s;

        Gdiplus::Graphics gr(memDC);
        gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        gr.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
        gr.Clear(Gdiplus::Color(t.toolbar_bg));
        DrawRoundRect(gr, 1.0f, 1.0f, static_cast<float>(cw - 2), static_cast<float>(ch - 2), 10.0f, Gdiplus::Color(t.primary_bg), 2.0f);

        Gdiplus::FontFamily ff(L"Segoe UI");
        Gdiplus::Font fTitle(&ff, 15.5f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fSub(&ff, 11.2f * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font fBig(&ff, 22.0f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fBtn(&ff, 12.2f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::SolidBrush mainBr(Gdiplus::Color(t.text_main));
        Gdiplus::SolidBrush subBr(Gdiplus::Color(t.text_sub));
        Gdiplus::SolidBrush whiteBr(Gdiplus::Color(0xFFFFFFFF));

        gr.DrawString(L"Verz\u00F6gerungszeit dynamisch einstellen", -1, &fTitle, Gdiplus::PointF(pad, 14.0f * s), &mainBr);
        gr.DrawString(L"1 bis 120 Sekunden \u2014 Zahl tippen, Schieberegler ziehen oder +/- klicken:", -1, &fSub, Gdiplus::PointF(pad, 36.0f * s), &subBr);

        // Stepper + Direct Keyboard Box row
        float row_y = 64.0f * s;
        float row_h = 42.0f * s;
        float step_w = 48.0f * s;
        float gap = 6.0f * s;
        float box_w = std::max(96.0f * s, static_cast<float>(cw) - pad * 2.0f - (step_w + gap) * 4.0f);

        st->rc_step[0] = Gdiplus::RectF(pad, row_y, step_w, row_h);
        st->rc_step[1] = Gdiplus::RectF(pad + step_w + gap, row_y, step_w, row_h);
        st->rc_num_box = Gdiplus::RectF(pad + (step_w + gap) * 2.0f, row_y, box_w, row_h);
        st->rc_step[2] = Gdiplus::RectF(st->rc_num_box.X + box_w + gap, row_y, step_w, row_h);
        st->rc_step[3] = Gdiplus::RectF(st->rc_step[2].X + step_w + gap, row_y, step_w, row_h);

        Gdiplus::StringFormat sfC;
        sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
        sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);

        const wchar_t* step_lbls[4] = { L"-5s", L"-1s", L"+1s", L"+5s" };
        for (int i = 0; i < 4; ++i) {
            bool hov = (st->hover_id == (i + 1));
            FillRoundRect(gr, st->rc_step[i].X, st->rc_step[i].Y, st->rc_step[i].Width, st->rc_step[i].Height, 6.0f * s,
                          Gdiplus::Color(hov ? t.btn_hover : t.btn_bg));
            DrawRoundRect(gr, st->rc_step[i].X, st->rc_step[i].Y, st->rc_step[i].Width, st->rc_step[i].Height, 6.0f * s,
                          Gdiplus::Color(hov ? t.primary_bg : t.btn_border), hov ? 1.4f : 1.0f);
            gr.DrawString(step_lbls[i], -1, &fBtn, st->rc_step[i], &sfC, &mainBr);
        }

        FillRoundRect(gr, st->rc_num_box.X, st->rc_num_box.Y, st->rc_num_box.Width, st->rc_num_box.Height, 6.0f * s,
                      Gdiplus::Color(t.card_bg));
        DrawRoundRect(gr, st->rc_num_box.X, st->rc_num_box.Y, st->rc_num_box.Width, st->rc_num_box.Height, 6.0f * s,
                      Gdiplus::Color(t.primary_bg), 1.8f);
        std::wstring num_disp = (st->typed_buf.empty() ? std::to_wstring(st->value_sec) : st->typed_buf) + L" Sek.";
        gr.DrawString(num_disp.c_str(), -1, &fBig, st->rc_num_box, &sfC, &mainBr);

        // Smooth Interactive Slider (1..60s direct drag; >60s via +/- or typing)
        float sl_y = row_y + row_h + 22.0f * s;
        float sl_w = static_cast<float>(cw) - pad * 2.0f;
        st->rc_slider = Gdiplus::RectF(pad, sl_y - 10.0f * s, sl_w, 26.0f * s);

        float track_h = 6.0f * s;
        FillRoundRect(gr, pad, sl_y, sl_w, track_h, 3.0f * s, Gdiplus::Color(t.canvas_well));
        DrawRoundRect(gr, pad, sl_y, sl_w, track_h, 3.0f * s, Gdiplus::Color(t.canvas_border), 1.0f);

        float clamped_sl = static_cast<float>(std::max(1, std::min(60, st->value_sec)));
        float ratio = (clamped_sl - 1.0f) / 59.0f;
        float fill_w = std::max(6.0f * s, sl_w * ratio);
        FillRoundRect(gr, pad, sl_y, fill_w, track_h, 3.0f * s, Gdiplus::Color(t.primary_bg));

        float thumb_r = 9.0f * s;
        float thumb_cx = pad + sl_w * ratio;
        float thumb_cy = sl_y + track_h * 0.5f;
        Gdiplus::SolidBrush thumbFill(Gdiplus::Color(t.primary_bg));
        gr.FillEllipse(&thumbFill, thumb_cx - thumb_r, thumb_cy - thumb_r, thumb_r * 2.0f, thumb_r * 2.0f);
        Gdiplus::Pen thumbRing(Gdiplus::Color(0xFFFFFFFF), 2.0f);
        gr.DrawEllipse(&thumbRing, thumb_cx - thumb_r, thumb_cy - thumb_r, thumb_r * 2.0f, thumb_r * 2.0f);

        gr.DrawString(L"1s", -1, &fSub, Gdiplus::PointF(pad, sl_y + 10.0f * s), &subBr);
        gr.DrawString(L"15s", -1, &fSub, Gdiplus::PointF(pad + sl_w * (14.0f / 59.0f) - 8.0f * s, sl_y + 10.0f * s), &subBr);
        gr.DrawString(L"30s", -1, &fSub, Gdiplus::PointF(pad + sl_w * (29.0f / 59.0f) - 10.0f * s, sl_y + 10.0f * s), &subBr);
        Gdiplus::StringFormat sfR;
        sfR.SetAlignment(Gdiplus::StringAlignmentFar);
        gr.DrawString(L"60s+ (bis 120s per Eingabe)", -1, &fSub, Gdiplus::RectF(pad, sl_y + 10.0f * s, sl_w, 18.0f * s), &sfR, &subBr);

        // Footer buttons
        float by = static_cast<float>(ch) - 50.0f * s;
        float bh = 36.0f * s;
        st->rc_cancel = Gdiplus::RectF(pad, by, 102.0f * s, bh);
        if (st->allow_start_now) {
            st->rc_start = Gdiplus::RectF(static_cast<float>(cw) - pad - 142.0f * s, by, 142.0f * s, bh);
            st->rc_save = Gdiplus::RectF(st->rc_start.X - 8.0f * s - 108.0f * s, by, 108.0f * s, bh);
        } else {
            st->rc_start = Gdiplus::RectF(0, 0, 0, 0);
            st->rc_save = Gdiplus::RectF(static_cast<float>(cw) - pad - 132.0f * s, by, 132.0f * s, bh);
        }

        FillRoundRect(gr, st->rc_cancel.X, st->rc_cancel.Y, st->rc_cancel.Width, st->rc_cancel.Height, 6.0f * s,
                      Gdiplus::Color(st->hover_id == 10 ? t.btn_hover : t.btn_bg));
        DrawRoundRect(gr, st->rc_cancel.X, st->rc_cancel.Y, st->rc_cancel.Width, st->rc_cancel.Height, 6.0f * s,
                      Gdiplus::Color(t.btn_border), 1.0f);
        gr.DrawString(L"Abbrechen", -1, &fBtn, st->rc_cancel, &sfC, &subBr);

        FillRoundRect(gr, st->rc_save.X, st->rc_save.Y, st->rc_save.Width, st->rc_save.Height, 6.0f * s,
                      Gdiplus::Color(st->allow_start_now
                                     ? (st->hover_id == 11 ? t.btn_hover : t.btn_bg)
                                     : (st->hover_id == 11 ? t.primary_hover : t.primary_bg)));
        DrawRoundRect(gr, st->rc_save.X, st->rc_save.Y, st->rc_save.Width, st->rc_save.Height, 6.0f * s,
                      Gdiplus::Color(t.primary_bg), 1.3f);
        gr.DrawString(L"Speichern", -1, &fBtn, st->rc_save, &sfC, st->allow_start_now ? &mainBr : &whiteBr);

        if (st->allow_start_now) {
            FillRoundRect(gr, st->rc_start.X, st->rc_start.Y, st->rc_start.Width, st->rc_start.Height, 6.0f * s,
                          Gdiplus::Color(st->hover_id == 12 ? t.primary_hover : t.primary_bg));
            gr.DrawString(L"Jetzt starten", -1, &fBtn, st->rc_start, &sfC, &whiteBr);
        }
    }

    BitBlt(hdc, 0, 0, cw, ch, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

LRESULT CALLBACK DelayDialogWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<DelayDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    auto set_val = [&](int v) {
        st->value_sec = std::max(1, std::min(120, v));
        st->typed_buf = std::to_wstring(st->value_sec);
        st->typing_fresh = true;
        InvalidateRect(hwnd, nullptr, FALSE);
    };
    auto update_from_slider = [&](float fx) {
        if (st->rc_slider.Width > 1.0f) {
            float r = std::max(0.0f, std::min(1.0f, (fx - st->rc_slider.X) / st->rc_slider.Width));
            set_val(1 + static_cast<int>(std::round(r * 59.0f)));
        }
    };

    switch (msg) {
    case WM_CREATE: {
        if (st != nullptr || lParam == 0) return -1;
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        if (!cs->lpCreateParams) return -1;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        if (st) PaintDelayDialog(hwnd, hdc, st);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (!st) return 0;
        float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
        float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));
        if (st->dragging_slider) {
            update_from_slider(fx);
            return 0;
        }
        int nh = 0;
        for (int i = 0; i < 4; ++i) {
            if (ContainsPoint(st->rc_step[i], fx, fy)) { nh = i + 1; break; }
        }
        if (!nh) {
            if (ContainsPoint(st->rc_slider, fx, fy)) nh = 5;
            else if (ContainsPoint(st->rc_cancel, fx, fy)) nh = 10;
            else if (ContainsPoint(st->rc_save, fx, fy)) nh = 11;
            else if (st->allow_start_now && ContainsPoint(st->rc_start, fx, fy)) nh = 12;
        }
        SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(nh ? 32649 : 32512)));
        if (nh != st->hover_id) {
            st->hover_id = nh;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        if (!st) return 0;
        float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
        float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));
        const int deltas[4] = { -5, -1, +1, +5 };
        for (int i = 0; i < 4; ++i) {
            if (ContainsPoint(st->rc_step[i], fx, fy)) {
                set_val(st->value_sec + deltas[i]);
                return 0;
            }
        }
        if (ContainsPoint(st->rc_slider, fx, fy)) {
            st->dragging_slider = true;
            SetCapture(hwnd);
            update_from_slider(fx);
            return 0;
        }
        if (ContainsPoint(st->rc_cancel, fx, fy)) {
            st->result = 0;
            st->done = true;
        } else if (ContainsPoint(st->rc_save, fx, fy)) {
            st->result = 1;
            st->done = true;
        } else if (st->allow_start_now && ContainsPoint(st->rc_start, fx, fy)) {
            st->result = 2;
            st->done = true;
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        if (st && st->dragging_slider) {
            ReleaseCapture();
            st->dragging_slider = false;
        }
        return 0;
    }
    case WM_MOUSEWHEEL: {
        if (st) {
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            set_val(st->value_sec + ((delta > 0) ? 1 : -1));
        }
        return 0;
    }
    case WM_CHAR: {
        if (!st) return 0;
        wchar_t ch_in = static_cast<wchar_t>(wParam);
        if (ch_in >= L'0' && ch_in <= L'9') {
            if (st->typing_fresh) {
                st->typed_buf.clear();
                st->typing_fresh = false;
            }
            if (st->typed_buf.size() < 3) {
                st->typed_buf.push_back(ch_in);
                int parsed = _wtoi(st->typed_buf.c_str());
                if (parsed > 120) {
                    parsed = 120;
                    st->typed_buf = L"120";
                }
                st->value_sec = std::max(1, parsed);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        } else if (ch_in == L'\b') {
            st->typing_fresh = false;
            if (!st->typed_buf.empty()) st->typed_buf.pop_back();
            int parsed = st->typed_buf.empty() ? 1 : _wtoi(st->typed_buf.c_str());
            st->value_sec = std::max(1, std::min(120, parsed));
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_KEYDOWN: {
        if (!st) return 0;
        if (wParam == VK_ESCAPE) {
            st->result = 0;
            st->done = true;
        } else if (wParam == VK_RETURN) {
            st->result = (st->allow_start_now && (GetKeyState(VK_SHIFT) & 0x8000)) ? 2 : 1;
            st->done = true;
        } else if (wParam == VK_UP || wParam == VK_RIGHT) {
            set_val(st->value_sec + 1);
        } else if (wParam == VK_DOWN || wParam == VK_LEFT) {
            set_val(st->value_sec - 1);
        } else if (wParam == VK_PRIOR) {
            set_val(st->value_sec + 5);
        } else if (wParam == VK_NEXT) {
            set_val(st->value_sec - 5);
        }
        return 0;
    }
    case WM_DESTROY:
        if (st) st->done = true;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int RunCustomDelayDialog(HWND owner_hwnd, bool allow_start_now) {
    if (!g_app) return 0;
    static bool dd_reg = false;
    if (!dd_reg) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = DelayDialogWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"PrivateShotDelayDialog";
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        RegisterClassW(&wc);
        dd_reg = true;
    }

    DelayDialogState st;
    st.value_sec = g_app->delay_sec;
    st.typed_buf = std::to_wstring(st.value_sec);
    st.typing_fresh = true;
    st.allow_start_now = allow_start_now;

    HMONITOR hm = MonitorFromWindow(owner_hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(hm, &mi);
    int mon_w = mi.rcWork.right - mi.rcWork.left;
    int mon_h = mi.rcWork.bottom - mi.rcWork.top;

    float s = g_app->ui_scale;
    int dw = std::min(mon_w - 40, static_cast<int>(std::round(448.0f * s)));
    int dh = std::min(mon_h - 40, static_cast<int>(std::round(238.0f * s)));
    int dx = mi.rcWork.left + (mon_w - dw) / 2;
    int dy = mi.rcWork.top + (mon_h - dh) / 2;

    if (owner_hwnd && IsWindow(owner_hwnd)) EnableWindow(owner_hwnd, FALSE);

    HWND dlg = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        L"PrivateShotDelayDialog",
        L"Timer einstellen",
        WS_POPUP | WS_VISIBLE,
        dx, dy, dw, dh,
        owner_hwnd, nullptr, GetModuleHandleW(nullptr), &st
    );
    SetForegroundWindow(dlg);
    SetFocus(dlg);

    MSG msg{};
    while (!st.done && IsWindow(dlg) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (owner_hwnd && IsWindow(owner_hwnd)) {
        EnableWindow(owner_hwnd, TRUE);
        SetForegroundWindow(owner_hwnd);
    }
    if (IsWindow(dlg)) DestroyWindow(dlg);

    if (st.result == 1 || st.result == 2) {
        SetCaptureDelaySec(st.value_sec);
    }
    return st.result;
}

bool OpenDelayMenu(HWND anchor_hwnd, bool from_monitor_picker) {
    if (!g_app) return false;
    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return false;

    const int presets[] = { 1, 2, 3, 5, 8, 10, 15, 20, 30, 45, 60 };
    bool cur_in_presets = false;
    for (int p : presets) {
        if (p == g_app->delay_sec) { cur_in_presets = true; break; }
    }
    if (!cur_in_presets) {
        wchar_t cur_lbl[64];
        swprintf_s(cur_lbl, L"Aktuell: %d Sekunden", g_app->delay_sec);
        AppendMenuW(hMenu, MF_STRING | MF_CHECKED, 3000 + g_app->delay_sec, cur_lbl);
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    }

    for (int p : presets) {
        wchar_t lbl[64];
        if (p == 1) wcscpy_s(lbl, L"1 Sekunde");
        else if (p == 3) wcscpy_s(lbl, L"3 Sekunden (Standard)");
        else swprintf_s(lbl, L"%d Sekunden", p);
        AppendMenuW(hMenu, MF_STRING | (g_app->delay_sec == p ? MF_CHECKED : 0), 3000 + p, lbl);
    }

    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, 3200, L"Eigene Zeit frei einstellen (1\u2013120 Sek. / Schieberegler)\u2026");
    if (!from_monitor_picker) {
        wchar_t run_lbl[80];
        swprintf_s(run_lbl, L"Jetzt mit %d Sek. Verz\u00F6gerung starten", g_app->delay_sec);
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, 3201, run_lbl);
    }

    POINT pt{};
    GetCursorPos(&pt);
    if (!from_monitor_picker && anchor_hwnd == g_app->hwnd) {
        for (const auto& b : g_app->toolbar_btns) {
            if (b.id == ID_BTN_CAPTURE_DELAY) {
                POINT c_pt = pt;
                ScreenToClient(anchor_hwnd, &c_pt);
                if (ContainsPoint(b.rect, static_cast<float>(c_pt.x), static_cast<float>(c_pt.y))) {
                    pt.x = static_cast<LONG>(b.rect.X);
                    pt.y = static_cast<LONG>(b.rect.Y + b.rect.Height + 2.0f);
                    ClientToScreen(anchor_hwnd, &pt);
                }
                break;
            }
        }
    }

    int cmd = static_cast<int>(TrackPopupMenu(
        hMenu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_NONOTIFY,
        pt.x, pt.y, 0, anchor_hwnd, nullptr
    ));
    DestroyMenu(hMenu);

    if (cmd > 3000 && cmd <= 3120) {
        SetCaptureDelaySec(cmd - 3000);
        return true;
    }
    if (cmd == 3200) {
        int r = RunCustomDelayDialog(anchor_hwnd, !from_monitor_picker);
        if (r == 2 && !from_monitor_picker && g_app->hwnd) {
            RunInteractiveSnipOverlay(g_app->hwnd, g_app->delay_sec * 1000);
        }
        return (r > 0);
    }
    if (cmd == 3201 && !from_monitor_picker && g_app->hwnd) {
        RunInteractiveSnipOverlay(g_app->hwnd, g_app->delay_sec * 1000);
        return true;
    }
    return false;
}

} // namespace

#endif // PRIVATESHOT_WIN32_DELAY_DIALOG_H
