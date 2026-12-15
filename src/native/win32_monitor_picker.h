// The 1:1 multi-monitor layout picker and the captures it starts: a rectangle of
// the screen and the monitor that holds the mouse.
// A part of the app's one translation unit: main_win32.cpp includes it in
// definition order, nothing else does.
#ifndef PRIVATESHOT_WIN32_MONITOR_PICKER_H
#define PRIVATESHOT_WIN32_MONITOR_PICKER_H

namespace {

// =========================================================================
// 1:1 Visual Multi-Monitor Layout Picker
// =========================================================================

struct MonitorItem {
    int index = 0;
    RECT rect{};
    bool is_primary = false;
    UINT dpi_pct = 100;
    Gdiplus::RectF preview_rect{};
};

struct MonitorPickerState {
    std::vector<MonitorItem> monitors;
    int min_x = 0, min_y = 0, total_w = 1, total_h = 1;
    int hover_idx = -1; // 0..N-1 = monitor, -2 = All, -3 = Delay toggle, -4 = Cancel, -5 = Active monitor
    bool use_delay_3s = false;
    Gdiplus::RectF btn_all{};
    Gdiplus::RectF btn_active{};
    Gdiplus::RectF btn_delay{};
    Gdiplus::RectF btn_cancel{};
    bool done = false;
    bool accepted = false;
    RECT chosen_rect{};
};

BOOL CALLBACK EnumMonitorCallback(HMONITOR hm, HDC, LPRECT, LPARAM lp) {
    auto* vec = reinterpret_cast<std::vector<MonitorItem>*>(lp);
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(hm, &mi)) {
        MonitorItem item;
        item.rect = mi.rcMonitor;
        item.is_primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
        item.dpi_pct = 100;
        using FnGetDpiForMonitor = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
        static HMODULE hShcore = LoadLibraryExW(L"shcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        static auto pGetDpi = hShcore ? reinterpret_cast<FnGetDpiForMonitor>(GetProcAddress(hShcore, "GetDpiForMonitor")) : nullptr;
        if (pGetDpi) {
            UINT dx = 96, dy = 96;
            if (SUCCEEDED(pGetDpi(hm, 0, &dx, &dy)) && dx > 0) {
                item.dpi_pct = static_cast<UINT>(std::round(static_cast<double>(dx) * 100.0 / 96.0));
            }
        }
        vec->push_back(item);
    }
    return TRUE;
}

void LayoutMonitorPicker(MonitorPickerState* mp, int cw, int ch) {
    if (!mp || mp->monitors.empty()) return;
    float s = g_app ? g_app->ui_scale : 1.25f;
    float top_h = 66.0f * s;
    float bot_h = 68.0f * s;
    float pad = 28.0f * s;
    float map_x = pad;
    float map_y = top_h + 8.0f;
    float map_w = std::max(200.0f, static_cast<float>(cw) - pad * 2.0f);
    float map_h = std::max(140.0f, static_cast<float>(ch) - top_h - bot_h - 16.0f);

    float sx = map_w / static_cast<float>(std::max(1, mp->total_w));
    float sy = map_h / static_cast<float>(std::max(1, mp->total_h));
    float sc = std::min(sx, sy) * 0.92f;

    float used_w = mp->total_w * sc;
    float used_h = mp->total_h * sc;
    float ox = map_x + (map_w - used_w) * 0.5f;
    float oy = map_y + (map_h - used_h) * 0.5f;

    for (auto& m : mp->monitors) {
        float rx = ox + static_cast<float>(m.rect.left - mp->min_x) * sc;
        float ry = oy + static_cast<float>(m.rect.top - mp->min_y) * sc;
        float rw = static_cast<float>(m.rect.right - m.rect.left) * sc;
        float rh = static_cast<float>(m.rect.bottom - m.rect.top) * sc;
        m.preview_rect = Gdiplus::RectF(rx + 3.0f, ry + 3.0f, std::max(20.0f, rw - 6.0f), std::max(20.0f, rh - 6.0f));
    }

    float by = static_cast<float>(ch) - bot_h + 10.0f * s;
    float bh = 40.0f * s;
    mp->btn_delay = Gdiplus::RectF(pad, by, 236.0f * s, bh);
    mp->btn_cancel = Gdiplus::RectF(static_cast<float>(cw) - pad - 115.0f * s, by, 115.0f * s, bh);
    mp->btn_all = Gdiplus::RectF(mp->btn_cancel.X - 12.0f * s - 185.0f * s, by, 185.0f * s, bh);
    mp->btn_active = Gdiplus::RectF(mp->btn_all.X - 12.0f * s - 190.0f * s, by, 190.0f * s, bh);
}

void PaintMonitorPicker(MonitorPickerState* mp, HDC hdc, int cw, int ch) {
    LayoutMonitorPicker(mp, cw, ch);
    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, cw, ch);
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

    {
        const UiTheme t = GetUiTheme(g_app ? g_app->dark_mode : false, g_app ? g_app->cvd_mode : 0);
        Gdiplus::Graphics gr(memDC);
        gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        gr.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
        gr.Clear(Gdiplus::Color(t.toolbar_bg));
        DrawRoundRect(gr, 1.0f, 1.0f, static_cast<float>(cw - 2), static_cast<float>(ch - 2), 12.0f, Gdiplus::Color(t.primary_bg), 2.0f);

        float s = g_app ? g_app->ui_scale : 1.25f;
        Gdiplus::FontFamily ff(L"Segoe UI");
        Gdiplus::Font fTitle(&ff, 18.0f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fSub(&ff, 12.0f * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::SolidBrush mainBr(Gdiplus::Color(t.text_main));
        Gdiplus::SolidBrush mutedBr(Gdiplus::Color(t.text_sub));
        Gdiplus::SolidBrush whiteBr(Gdiplus::Color(0xFFFFFFFF));

        gr.DrawString(L"Bildschirm zum Erfassen w\u00E4hlen (1:1 Position)", -1, &fTitle, Gdiplus::PointF(26.0f * s, 14.0f * s), &mainBr);
        wchar_t sub[128];
        swprintf_s(sub, L"%zu Monitore erkannt \u2022 Klicke direkt auf den gew\u00FCnschten Bildschirm", mp->monitors.size());
        gr.DrawString(sub, -1, &fSub, Gdiplus::PointF(26.0f * s, 40.0f * s), &mutedBr);

        // Draw map backdrop
        float top_h = 66.0f * s;
        float bot_h = 68.0f * s;
        float pad = 24.0f * s;
        FillRoundRect(gr, pad, top_h, static_cast<float>(cw) - pad * 2.0f, static_cast<float>(ch) - top_h - bot_h, 10.0f, Gdiplus::Color(t.canvas_well));
        DrawRoundRect(gr, pad, top_h, static_cast<float>(cw) - pad * 2.0f, static_cast<float>(ch) - top_h - bot_h, 10.0f, Gdiplus::Color(t.canvas_border), 1.0f);

        Gdiplus::Font fNum(&ff, 26.0f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fInfo(&ff, 11.5f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fTiny(&ff, 10.5f * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::StringFormat sfC;
        sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
        sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);

        for (size_t i = 0; i < mp->monitors.size(); ++i) {
            const auto& m = mp->monitors[i];
            bool hov = (mp->hover_idx == static_cast<int>(i));
            FillRoundRect(gr, m.preview_rect.X, m.preview_rect.Y, m.preview_rect.Width, m.preview_rect.Height, 8.0f,
                          Gdiplus::Color(hov ? t.card_hover : t.card_bg));
            DrawRoundRect(gr, m.preview_rect.X, m.preview_rect.Y, m.preview_rect.Width, m.preview_rect.Height, 8.0f,
                          Gdiplus::Color(hov ? t.primary_bg : (m.is_primary ? t.btn_icon : t.card_border)),
                          hov ? 2.5f : (m.is_primary ? 1.8f : 1.2f));

            int mw = m.rect.right - m.rect.left;
            int mh = m.rect.bottom - m.rect.top;
            wchar_t num[16];
            swprintf_s(num, L"%d", m.index);
            float cy = m.preview_rect.Y + m.preview_rect.Height * 0.5f;
            gr.DrawString(num, -1, &fNum, Gdiplus::RectF(m.preview_rect.X, cy - 30.0f * s, m.preview_rect.Width, 34.0f * s), &sfC, &mainBr);

            if (m.preview_rect.Height >= 76.0f) {
                wchar_t res[64];
                swprintf_s(res, L"%d \u00D7 %d%s", mw, mh, (mh > mw) ? L" (Hoch)" : L"");
                gr.DrawString(res, -1, &fInfo, Gdiplus::RectF(m.preview_rect.X + 4.0f, cy + 4.0f * s, m.preview_rect.Width - 8.0f, 18.0f * s), &sfC, &mutedBr);
                wchar_t sub_m[64];
                swprintf_s(sub_m, L"%s%u%%", m.is_primary ? L"Haupt \u2022 " : L"Skal. ", m.dpi_pct);
                gr.DrawString(sub_m, -1, &fTiny, Gdiplus::RectF(m.preview_rect.X + 4.0f, cy + 22.0f * s, m.preview_rect.Width - 8.0f, 16.0f * s), &sfC, &mutedBr);
            }
        }

        // Bottom controls
        Gdiplus::Font fBtn(&ff, 12.5f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        // Dynamic user-adjustable delay toggle + split time selector [▾]
        bool h_del = (mp->hover_idx == -3);
        int dsec = g_app ? g_app->delay_sec : 3;
        FillRoundRect(gr, mp->btn_delay.X, mp->btn_delay.Y, mp->btn_delay.Width, mp->btn_delay.Height, 8.0f,
                      Gdiplus::Color(mp->use_delay_3s ? t.primary_bg : (h_del ? t.btn_hover : t.btn_bg)));
        DrawRoundRect(gr, mp->btn_delay.X, mp->btn_delay.Y, mp->btn_delay.Width, mp->btn_delay.Height, 8.0f,
                      Gdiplus::Color(mp->use_delay_3s ? t.primary_bg : t.btn_border), 1.2f);
        float del_split_x = mp->btn_delay.X + mp->btn_delay.Width - 28.0f * s;
        Gdiplus::Pen delSepPen(Gdiplus::Color(mp->use_delay_3s ? 0x66FFFFFF : t.divider), 1.0f);
        gr.DrawLine(&delSepPen, del_split_x, mp->btn_delay.Y + 7.0f * s, del_split_x, mp->btn_delay.Y + mp->btn_delay.Height - 7.0f * s);
        wchar_t del_txt[64];
        swprintf_s(del_txt, mp->use_delay_3s ? L"\u2713 Mit %ds Timer aktiv" : L"Mit %ds Timer (aus)", dsec);
        ui::DrawText(gr, del_txt, fBtn,
                     Gdiplus::RectF(mp->btn_delay.X, mp->btn_delay.Y, del_split_x - mp->btn_delay.X, mp->btn_delay.Height),
                     &sfC, mp->use_delay_3s ? &whiteBr : &mainBr);
        ui::DrawText(gr, L"\u25BE", fBtn,
                     Gdiplus::RectF(del_split_x, mp->btn_delay.Y, 28.0f * s, mp->btn_delay.Height),
                     &sfC, mp->use_delay_3s ? &whiteBr : &mutedBr);

        // Active monitor (the one under the mouse cursor)
        bool h_act = (mp->hover_idx == -5);
        FillRoundRect(gr, mp->btn_active.X, mp->btn_active.Y, mp->btn_active.Width, mp->btn_active.Height, 8.0f,
                      Gdiplus::Color(h_act ? t.btn_hover : t.btn_bg));
        DrawRoundRect(gr, mp->btn_active.X, mp->btn_active.Y, mp->btn_active.Width, mp->btn_active.Height, 8.0f,
                      Gdiplus::Color(t.btn_border), 1.0f);
        gr.DrawString(L"Aktiver Monitor (Cursor)", -1, &fBtn, mp->btn_active, &sfC, &mainBr);

        // All monitors
        bool h_all = (mp->hover_idx == -2);
        FillRoundRect(gr, mp->btn_all.X, mp->btn_all.Y, mp->btn_all.Width, mp->btn_all.Height, 8.0f,
                      Gdiplus::Color(h_all ? t.primary_hover : t.primary_bg));
        gr.DrawString(L"Alle Monitore zusammen", -1, &fBtn, mp->btn_all, &sfC, &whiteBr);

        // Cancel
        bool h_can = (mp->hover_idx == -4);
        FillRoundRect(gr, mp->btn_cancel.X, mp->btn_cancel.Y, mp->btn_cancel.Width, mp->btn_cancel.Height, 8.0f,
                      Gdiplus::Color(h_can ? t.btn_hover : t.btn_bg));
        DrawRoundRect(gr, mp->btn_cancel.X, mp->btn_cancel.Y, mp->btn_cancel.Width, mp->btn_cancel.Height, 8.0f,
                      Gdiplus::Color(t.btn_border), 1.0f);
        gr.DrawString(L"Abbrechen", -1, &fBtn, mp->btn_cancel, &sfC, &mutedBr);
    }

    BitBlt(hdc, 0, 0, cw, ch, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

LRESULT CALLBACK MonitorPickerWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* mp = reinterpret_cast<MonitorPickerState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        mp = reinterpret_cast<MonitorPickerState*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(mp));
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        if (mp && rc.right > 0 && rc.bottom > 0) {
            PaintMonitorPicker(mp, hdc, rc.right, rc.bottom);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (mp) {
            float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
            float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));
            int nh = -1;
            for (size_t i = 0; i < mp->monitors.size(); ++i) {
                if (ContainsPoint(mp->monitors[i].preview_rect, fx, fy)) { nh = static_cast<int>(i); break; }
            }
            if (nh == -1) {
                if (ContainsPoint(mp->btn_all, fx, fy)) nh = -2;
                else if (ContainsPoint(mp->btn_delay, fx, fy)) nh = -3;
                else if (ContainsPoint(mp->btn_cancel, fx, fy)) nh = -4;
                else if (ContainsPoint(mp->btn_active, fx, fy)) nh = -5;
            }
            SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(nh != -1 ? 32649 : 32512)));
            if (nh != mp->hover_idx) {
                mp->hover_idx = nh;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        if (mp) {
            float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
            float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));
            for (size_t i = 0; i < mp->monitors.size(); ++i) {
                if (ContainsPoint(mp->monitors[i].preview_rect, fx, fy)) {
                    mp->chosen_rect = mp->monitors[i].rect;
                    mp->accepted = true;
                    mp->done = true;
                    return 0;
                }
            }
            if (ContainsPoint(mp->btn_active, fx, fy)) {
                POINT pt{};
                GetCursorPos(&pt);
                HMONITOR hm = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
                MONITORINFO mi{};
                mi.cbSize = sizeof(mi);
                if (GetMonitorInfoW(hm, &mi)) {
                    mp->chosen_rect = mi.rcMonitor;
                    mp->accepted = true;
                    mp->done = true;
                }
            } else if (ContainsPoint(mp->btn_all, fx, fy)) {
                mp->chosen_rect = { mp->min_x, mp->min_y, mp->min_x + mp->total_w, mp->min_y + mp->total_h };
                mp->accepted = true;
                mp->done = true;
            } else if (ContainsPoint(mp->btn_delay, fx, fy)) {
                float s = g_app ? g_app->ui_scale : 1.25f;
                if (fx >= mp->btn_delay.X + mp->btn_delay.Width - 28.0f * s) {
                    if (OpenDelayMenu(hwnd, true)) {
                        mp->use_delay_3s = true;
                    }
                } else {
                    mp->use_delay_3s = !mp->use_delay_3s;
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (ContainsPoint(mp->btn_cancel, fx, fy)) {
                mp->accepted = false;
                mp->done = true;
            }
        }
        return 0;
    }
    case WM_RBUTTONDOWN: {
        if (mp) {
            float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
            float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));
            if (ContainsPoint(mp->btn_delay, fx, fy)) {
                if (OpenDelayMenu(hwnd, true)) {
                    mp->use_delay_3s = true;
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        return 0;
    }
    case WM_MOUSEWHEEL: {
        if (mp && g_app) {
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            SetCaptureDelaySec(g_app->delay_sec + ((delta > 0) ? 1 : -1));
            mp->use_delay_3s = true;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_KEYDOWN: {
        if (mp) {
            if (wParam == VK_ESCAPE) {
                mp->accepted = false;
                mp->done = true;
            } else if (wParam >= '1' && wParam <= '9') {
                size_t idx = static_cast<size_t>(wParam - '1');
                if (idx < mp->monitors.size()) {
                    mp->chosen_rect = mp->monitors[idx].rect;
                    mp->accepted = true;
                    mp->done = true;
                }
            }
        }
        return 0;
    }
    case WM_DESTROY:
        if (mp) mp->done = true;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// Shared capture path for the monitor picker and the 1-click "active monitor"
// action: hide, optional countdown, capture the physical rectangle, analyze.
bool CaptureScreenRectToEditor(HWND owner_hwnd, const RECT& rect, bool use_delay) {
    if (!g_app) return false;
    ShowEdgeSliders(false);
    ShowWindow(owner_hwnd, SW_HIDE);
    bool proceed_cap = true;
    if (use_delay) {
        proceed_cap = RunNonActivatingCountdown(g_app->delay_sec * 1000);
    } else {
        Sleep(220);
    }
    const int cw = static_cast<int>(rect.right - rect.left);
    const int ch = static_cast<int>(rect.bottom - rect.top);
    bool ok = false;
    if (proceed_cap) {
        bool auto_learned = false;
        if (HasPendingUserLearningEdits()) {
            auto_learned = CommitActiveScreenLearning(owner_hwnd, false);
        }
        if (!auto_learned) g_app->last_learn_banner.clear();
        CommitActiveEditorToTraySlot();
        InferenceEngine::SecureZeroAndVerify(g_app->raw_bgra);
        ok = g_app->engine.CaptureRectToRAM(rect.left, rect.top, cw, ch, g_app->raw_bgra, g_app->img_w, g_app->img_h);
    }
    ShowEdgeSliders(true);
    ShowWindow(owner_hwnd, SW_SHOW);
    if (IsIconic(owner_hwnd)) ShowWindow(owner_hwnd, SW_RESTORE);
    SetForegroundWindow(owner_hwnd);

    if (!ok) return false;
    g_app->last_ms = AdoptImageIntoEditor(true, rect.left, rect.top);
    RegisterNewActiveTraySlot(L"Monitor");
    return true;
}

void RunVisualMonitorPicker(HWND owner_hwnd) {
    if (!g_app || g_app->snipping_active) return;
    g_app->snipping_active = true;

    SetProcessDPIAware();
    MonitorPickerState mp;
    EnumDisplayMonitors(nullptr, nullptr, EnumMonitorCallback, reinterpret_cast<LPARAM>(&mp.monitors));
    if (mp.monitors.empty()) {
        mp.monitors.push_back({1, {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)}, true, 100, {}});
    }

    // Sort left-to-right then top-to-bottom so numbers 1, 2, 3, 4 match physical spatial order
    std::sort(mp.monitors.begin(), mp.monitors.end(), [](const MonitorItem& a, const MonitorItem& b) {
        if (std::abs(a.rect.left - b.rect.left) > 80) return a.rect.left < b.rect.left;
        return a.rect.top < b.rect.top;
    });
    int min_x = mp.monitors[0].rect.left, min_y = mp.monitors[0].rect.top;
    int max_x = mp.monitors[0].rect.right, max_y = mp.monitors[0].rect.bottom;
    std::vector<v2::MonitorGeometry> geoms;
    geoms.reserve(mp.monitors.size());
    for (size_t i = 0; i < mp.monitors.size(); ++i) {
        mp.monitors[i].index = static_cast<int>(i + 1);
        v2::MonitorGeometry g;
        g.index = mp.monitors[i].index;
        g.rect = {
            static_cast<int>(mp.monitors[i].rect.left),
            static_cast<int>(mp.monitors[i].rect.top),
            static_cast<int>(mp.monitors[i].rect.right - mp.monitors[i].rect.left),
            static_cast<int>(mp.monitors[i].rect.bottom - mp.monitors[i].rect.top)
        };
        g.primary = mp.monitors[i].is_primary;
        g.dpi = mp.monitors[i].dpi_pct ? (mp.monitors[i].dpi_pct * 96 / 100) : 96;
        geoms.push_back(g);
    }
    v2::Rect vb;
    if (v2::ComputeVirtualBounds(geoms, vb)) {
        min_x = vb.x;
        min_y = vb.y;
        max_x = vb.x + vb.w;
        max_y = vb.y + vb.h;
    }
    mp.min_x = min_x;
    mp.min_y = min_y;
    mp.total_w = std::max(1, max_x - min_x);
    mp.total_h = std::max(1, max_y - min_y);

    static bool mp_reg = false;
    if (!mp_reg) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = MonitorPickerWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"PrivateShotMonitorPicker";
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        RegisterClassW(&wc);
        mp_reg = true;
    }

    RECT owner_rc{};
    GetWindowRect(owner_hwnd, &owner_rc);
    HMONITOR hm = MonitorFromWindow(owner_hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{}; mi.cbSize = sizeof(mi);
    GetMonitorInfoW(hm, &mi);
    int mon_w = mi.rcWork.right - mi.rcWork.left;
    int mon_h = mi.rcWork.bottom - mi.rcWork.top;

    float s = g_app->ui_scale;
    int dlg_w = std::min(mon_w - 60, static_cast<int>(std::round(780.0f * s)));
    int dlg_h = std::min(mon_h - 60, static_cast<int>(std::round(500.0f * s)));
    int dlg_x = mi.rcWork.left + (mon_w - dlg_w) / 2;
    int dlg_y = mi.rcWork.top + (mon_h - dlg_h) / 2;

    HWND mp_hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        L"PrivateShotMonitorPicker",
        L"Monitor w\u00E4hlen",
        WS_POPUP | WS_VISIBLE,
        dlg_x, dlg_y, dlg_w, dlg_h,
        owner_hwnd, nullptr, GetModuleHandleW(nullptr), &mp
    );
    SetForegroundWindow(mp_hwnd);
    SetFocus(mp_hwnd);

    MSG msg{};
    while (!mp.done && IsWindow(mp_hwnd) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (IsWindow(mp_hwnd)) DestroyWindow(mp_hwnd);

    bool captured = false;
    if (mp.accepted) {
        captured = CaptureScreenRectToEditor(owner_hwnd, mp.chosen_rect, mp.use_delay_3s);
    }

    g_app->snipping_active = false;
    InvalidateRect(owner_hwnd, nullptr, FALSE);
    if (captured) {
        MaybeAutoTriggerLfmFallback(owner_hwnd);
    }
}

// 1-click capture of the monitor that currently holds the mouse cursor.
void RunActiveMonitorCapture(HWND owner_hwnd) {
    if (!g_app || g_app->snipping_active) return;
    g_app->snipping_active = true;
    POINT pt{};
    GetCursorPos(&pt);
    HMONITOR hm = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    bool captured = false;
    if (GetMonitorInfoW(hm, &mi)) {
        captured = CaptureScreenRectToEditor(owner_hwnd, mi.rcMonitor, false);
    }
    g_app->snipping_active = false;
    InvalidateRect(owner_hwnd, nullptr, FALSE);
    if (captured) {
        MaybeAutoTriggerLfmFallback(owner_hwnd);
    }
}

} // namespace

#endif // PRIVATESHOT_WIN32_MONITOR_PICKER_H
