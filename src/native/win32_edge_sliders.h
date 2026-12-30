// The edge sliders: a window per screen edge that starts a capture.
// A part of the app's one translation unit: main_win32.cpp includes it in
// definition order, nothing else does.
#ifndef PRIVATESHOT_WIN32_EDGE_SLIDERS_H
#define PRIVATESHOT_WIN32_EDGE_SLIDERS_H

namespace {

void RenderEdgeSlider(EdgeSliderWindow* sw) {
    if (!sw || !sw->hwnd || !IsWindow(sw->hwnd)) return;
    int w = sw->win_w;
    int h = sw->win_h;
    if (w <= 0 || h <= 0) return;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HDC sdc = GetDC(nullptr);
    HDC memDC = CreateCompatibleDC(sdc);
    HBITMAP dib = CreateDIBSection(sdc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ oldBmp = SelectObject(memDC, dib);

    if (bits) {
        std::memset(bits, 0, static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
        Gdiplus::Graphics gr(memDC);
        gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        gr.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

        float t = sw->anim;
        // Smoothstep easing
        float ease = t * t * (3.0f - 2.0f * t);

        if (ease < 0.08f) {
            // Collapsed mini-tab anchored at the top edge (discreet neutral charcoal)
            float tw = static_cast<float>(sw->tab_w);
            float th = static_cast<float>(sw->tab_h);
            float tx = (static_cast<float>(w) - tw) * 0.5f;
            FillRoundRect(gr, tx, 0.0f, tw, th, 5.0f, Gdiplus::Color(238, 32, 34, 38));
            DrawRoundRect(gr, tx + 0.5f, -1.0f, tw - 1.0f, th + 0.5f, 5.0f, Gdiplus::Color(215, 100, 116, 139), 1.0f);
            Gdiplus::SolidBrush grip(Gdiplus::Color(225, 203, 213, 225));
            gr.FillRectangle(&grip, tx + tw * 0.5f - 18.0f, th * 0.45f, 36.0f, 2.2f);
        } else {
            float cur_w = sw->tab_w + (static_cast<float>(w - 8) - sw->tab_w) * ease;
            float cur_h = sw->tab_h + (static_cast<float>(h - 6) - sw->tab_h) * ease;
            float rx = (static_cast<float>(w) - cur_w) * 0.5f;
            float ry = 0.0f;

            BYTE bgA = static_cast<BYTE>(238 + 14 * ease);
            FillRoundRect(gr, rx, ry, cur_w, cur_h, 9.0f, Gdiplus::Color(bgA, 32, 34, 38));
            DrawRoundRect(gr, rx + 0.5f, -1.0f, cur_w - 1.0f, cur_h, 9.0f, Gdiplus::Color(230, 100, 116, 139), 1.2f);

            sw->buttons.clear();
            if (ease > 0.65f) {
                // Subtle 6-dot drag grip on the left side of the floating capture slider
                Gdiplus::SolidBrush dotBr(Gdiplus::Color(220, 156, 163, 175));
                float gx = rx + 9.0f;
                float gcy = cur_h * 0.45f;
                for (int rdot = -1; rdot <= 1; ++rdot) {
                    gr.FillEllipse(&dotBr, gx, gcy + rdot * 7.0f - 1.5f, 3.0f, 3.0f);
                    gr.FillEllipse(&dotBr, gx + 5.5f, gcy + rdot * 7.0f - 1.5f, 3.0f, 3.0f);
                }

                wchar_t sl_delay_lbl[32];
                swprintf_s(sl_delay_lbl, L"%ds Timer", g_app ? g_app->delay_sec : 3);
                const struct { int id; const wchar_t* lbl; uint32_t bg; uint32_t acc; } items[] = {
                    { ID_BTN_CAPTURE, L"Bereich", 0xF21E3A5F, 0xFFFFFFFF },
                    { ID_BTN_CAPTURE_DELAY, sl_delay_lbl, 0xF02B2E34, 0xFFD1D5DB },
                    { ID_BTN_CAPTURE_FULL, L"Monitore", 0xF02B2E34, 0xFFD1D5DB },
                    { ID_SLIDER_OPEN_EDITOR, L"Editor", 0xF02B2E34, 0xFFD1D5DB },
                    { ID_BTN_HELP, L"Hilfe", 0xF02B2E34, 0xFFD1D5DB },
                };
                float left_grip = 24.0f;
                float pad_r = 10.0f;
                float gap = 6.0f;
                float bw = (cur_w - left_grip - pad_r - gap * 4.0f) / 5.0f;
                float bh = cur_h - 14.0f;
                Gdiplus::FontFamily ff(L"Segoe UI");
                Gdiplus::Font fLbl(&ff, 11.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
                Gdiplus::SolidBrush txtBr(Gdiplus::Color(255, 248, 250, 252));

                for (int idx = 0; idx < 5; ++idx) {
                    float bx = rx + left_grip + idx * (bw + gap);
                    float by = 5.0f;
                    EdgeSliderButton sb;
                    sb.id = items[idx].id;
                    sb.rect = Gdiplus::RectF(bx, by, bw, bh);
                    sb.label = items[idx].lbl;
                    sb.bg_argb = items[idx].bg;
                    sb.acc_argb = items[idx].acc;
                    sw->buttons.push_back(sb);

                    bool hov = (sw->hover_btn_id == sb.id);
                    FillRoundRect(gr, bx, by, bw, bh, 6.0f, Gdiplus::Color(hov ? 0xFF274B7A : sb.bg_argb));
                    DrawRoundRect(gr, bx, by, bw, bh, 6.0f, Gdiplus::Color(hov ? 0xFFE2E8F0 : 0xFF4B5563), hov ? 1.3f : 1.0f);
                    DrawVectorIcon(gr, sb.id, bx + 15.0f, by + bh * 0.5f, 13.0f, Gdiplus::Color(sb.acc_argb));
                    Gdiplus::StringFormat sfL;
                    sfL.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                    ui::DrawText(gr, sb.label.c_str(), fLbl,
                                 Gdiplus::RectF(bx + 25.0f, by, bw - 27.0f, bh), &sfL, &txtBr);
                }
            }
        }
    }

    POINT ptSrc{0, 0};
    SIZE szWnd{w, h};
    BLENDFUNCTION bf{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    UpdateLayeredWindow(sw->hwnd, sdc, nullptr, &szWnd, memDC, &ptSrc, 0, &bf, ULW_ALPHA);

    SelectObject(memDC, oldBmp);
    DeleteObject(dib);
    DeleteDC(memDC);
    ReleaseDC(nullptr, sdc);
}

LRESULT CALLBACK EdgeSliderWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* sw = reinterpret_cast<EdgeSliderWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_NCCREATE: {
        if (sw != nullptr || lParam == 0) return FALSE;
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        if (!cs->lpCreateParams) return FALSE;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_MOUSEMOVE: {
        if (!sw) return 0;
        if (sw->dragging) {
            POINT pt{};
            GetCursorPos(&pt);
            int dx = pt.x - sw->drag_start_screen.x;
            int dy = pt.y - sw->drag_start_screen.y;
            if (std::abs(dx) >= 4 || std::abs(dy) >= 4) {
                sw->drag_moved = true;
            }
            if (sw->drag_moved) {
                HMONITOR hm = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
                MONITORINFO mi{};
                mi.cbSize = sizeof(mi);
                if (GetMonitorInfoW(hm, &mi)) {
                    int new_x = std::max(
                        static_cast<int>(mi.rcMonitor.left) + 8,
                        std::min(static_cast<int>(mi.rcMonitor.right) - sw->win_w - 8, sw->win_start_x + dx)
                    );
                    int new_y = static_cast<int>(mi.rcMonitor.top);
                    sw->mon_rc = mi.rcMonitor;
                    SetWindowPos(hwnd, HWND_TOPMOST, new_x, new_y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
                }
            }
            SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32644)));
            return 0;
        }
        if (!sw->tracking) {
            TRACKMOUSEEVENT tme{ sizeof(TRACKMOUSEEVENT), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
            sw->tracking = true;
        }
        if (!sw->expanded) {
            sw->expanded = true;
            SetTimer(hwnd, 1, 16, nullptr);
        }
        SetTimer(hwnd, 2, 60, nullptr);
        float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
        float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));
        int new_hov = 0;
        for (const auto& b : sw->buttons) {
            if (ContainsPoint(b.rect, fx, fy)) { new_hov = b.id; break; }
        }
        SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(new_hov ? 32649 : 32644)));
        if (new_hov != sw->hover_btn_id) {
            sw->hover_btn_id = new_hov;
            RenderEdgeSlider(sw);
        }
        return 0;
    }
    case WM_MOUSELEAVE: {
        if (sw && !sw->dragging) {
            sw->tracking = false;
            sw->hover_btn_id = 0;
            sw->expanded = false;
            SetTimer(hwnd, 1, 16, nullptr);
            KillTimer(hwnd, 2);
        }
        return 0;
    }
    case WM_TIMER: {
        if (!sw) return 0;
        if (wParam == 2) {
            if (sw->dragging) return 0;
            POINT pt{};
            GetCursorPos(&pt);
            RECT wr{};
            GetWindowRect(hwnd, &wr);
            if (!PtInRect(&wr, pt)) {
                sw->tracking = false;
                sw->hover_btn_id = 0;
                sw->expanded = false;
                KillTimer(hwnd, 2);
                SetTimer(hwnd, 1, 16, nullptr);
            }
            return 0;
        }
        if (wParam == 1) {
            float target = sw->expanded ? 1.0f : 0.0f;
            float diff = target - sw->anim;
            if (std::abs(diff) <= 0.08f) {
                sw->anim = target;
                KillTimer(hwnd, 1);
            } else {
                sw->anim += (diff > 0.0f) ? 0.14f : -0.14f;
                sw->anim = std::max(0.0f, std::min(1.0f, sw->anim));
            }
            RenderEdgeSlider(sw);
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        if (!sw || !g_app || !g_app->hwnd) return 0;
        GetCursorPos(&sw->drag_start_screen);
        RECT wr{};
        GetWindowRect(hwnd, &wr);
        sw->win_start_x = wr.left;
        sw->win_start_y = wr.top;
        sw->dragging = true;
        sw->drag_moved = false;
        sw->pressed_btn_id = 0;
        if (sw->expanded) {
            float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
            float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));
            for (const auto& b : sw->buttons) {
                if (ContainsPoint(b.rect, fx, fy)) { sw->pressed_btn_id = b.id; break; }
            }
        }
        SetCapture(hwnd);
        return 0;
    }
    case WM_LBUTTONUP: {
        if (sw && sw->dragging) {
            ReleaseCapture();
            bool moved = sw->drag_moved;
            int btn_id = sw->pressed_btn_id;
            sw->dragging = false;
            sw->drag_moved = false;
            sw->pressed_btn_id = 0;
            if (!moved) {
                if (!sw->expanded) {
                    sw->expanded = true;
                    SetTimer(hwnd, 1, 16, nullptr);
                } else if (btn_id != 0 && g_app && g_app->hwnd) {
                    sw->expanded = false;
                    sw->hover_btn_id = 0;
                    sw->anim = 0.0f;
                    RenderEdgeSlider(sw);
                    PostMessageW(g_app->hwnd, WM_SLIDER_ACTION, static_cast<WPARAM>(btn_id), 0);
                }
            }
        }
        return 0;
    }
    case WM_RBUTTONUP: {
        if (sw && sw->expanded && g_app && g_app->hwnd) {
            float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
            float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));
            for (const auto& b : sw->buttons) {
                if (b.id == ID_BTN_CAPTURE_DELAY && ContainsPoint(b.rect, fx, fy)) {
                    PostMessageW(g_app->hwnd, WM_SLIDER_ACTION, static_cast<WPARAM>(ID_OPEN_DELAY_MENU), 0);
                    return 0;
                }
            }
        }
        return 0;
    }
    case WM_MOUSEWHEEL: {
        if (sw && sw->expanded && g_app) {
            POINT pt{ static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)) };
            ScreenToClient(hwnd, &pt);
            float fx = static_cast<float>(pt.x), fy = static_cast<float>(pt.y);
            for (const auto& b : sw->buttons) {
                if (b.id == ID_BTN_CAPTURE_DELAY && ContainsPoint(b.rect, fx, fy)) {
                    int delta = GET_WHEEL_DELTA_WPARAM(wParam);
                    SetCaptureDelaySec(g_app->delay_sec + ((delta > 0) ? 1 : -1));
                    return 0;
                }
            }
        }
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void DestroyEdgeSliders() {
    if (!g_app) return;
    for (EdgeSliderWindow* sw : g_app->sliders) {
        if (sw) {
            if (sw->hwnd && IsWindow(sw->hwnd)) DestroyWindow(sw->hwnd);
            delete sw;
        }
    }
    g_app->sliders.clear();
}

void ShowEdgeSliders(bool visible) {
    if (!g_app) return;
    for (EdgeSliderWindow* sw : g_app->sliders) {
        if (sw && sw->hwnd && IsWindow(sw->hwnd)) {
            if (!visible) {
                sw->expanded = false;
                sw->anim = 0.0f;
                RenderEdgeSlider(sw);
                ShowWindow(sw->hwnd, SW_HIDE);
            } else {
                ShowWindow(sw->hwnd, SW_SHOWNOACTIVATE);
                SetWindowPos(sw->hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            }
        }
    }
}

void InitEdgeSliders(HWND main_hwnd) {
    (void)main_hwnd;
    if (!g_app) return;
    DestroyEdgeSliders();

    static bool sl_reg = false;
    if (!sl_reg) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = EdgeSliderWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"PrivateShotEdgeSlider";
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        RegisterClassW(&wc);
        sl_reg = true;
    }

    struct MonRectList { std::vector<RECT> rects; std::vector<float> scales; } mlist;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR hm, HDC, LPRECT lprc, LPARAM dw) -> BOOL {
        auto* ml = reinterpret_cast<MonRectList*>(dw);
        ml->rects.push_back(*lprc);
        float mscale = 1.0f;
        using FnGetDpiForMon = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
        static HMODULE hShcore = LoadLibraryExW(L"shcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        static auto pGetDpi = hShcore ? reinterpret_cast<FnGetDpiForMon>(GetProcAddress(hShcore, "GetDpiForMonitor")) : nullptr;
        if (pGetDpi) {
            UINT dx = 96, dy = 96;
            if (SUCCEEDED(pGetDpi(hm, 0, &dx, &dy)) && dx > 0) {
                mscale = static_cast<float>(dx) / 96.0f;
            }
        }
        ml->scales.push_back(mscale);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&mlist));

    for (size_t i = 0; i < mlist.rects.size(); ++i) {
        const RECT& mr = mlist.rects[i];
        float sl_s = std::max(1.0f, std::min(1.6f, mlist.scales[i] * 1.05f));
        auto* sw = new EdgeSliderWindow();
        sw->mon_index = static_cast<int>(i + 1);
        sw->mon_rc = mr;
        sw->win_w = static_cast<int>(std::round(456.0f * sl_s));
        sw->win_h = static_cast<int>(std::round(58.0f * sl_s));
        sw->tab_w = static_cast<int>(std::round(126.0f * sl_s));
        sw->tab_h = static_cast<int>(std::round(12.0f * sl_s));

        int mw = mr.right - mr.left;
        int sx = mr.left + (mw - sw->win_w) / 2;
        int sy = mr.top;

        sw->hwnd = CreateWindowExW(
            WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
            L"PrivateShotEdgeSlider",
            L"",
            WS_POPUP | WS_VISIBLE,
            sx, sy, sw->win_w, sw->win_h,
            nullptr, nullptr, GetModuleHandleW(nullptr), sw
        );
        RenderEdgeSlider(sw);
        g_app->sliders.push_back(sw);
    }
}

} // namespace

#endif // PRIVATESHOT_WIN32_EDGE_SLIDERS_H
