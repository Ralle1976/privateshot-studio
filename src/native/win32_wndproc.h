// The main window's procedure. The procedures of other windows lie in the parts that own them.
// A part of the app's one translation unit: main_win32.cpp includes it in
// definition order, nothing else does.
#ifndef PRIVATESHOT_WIN32_WNDPROC_H
#define PRIVATESHOT_WIN32_WNDPROC_H

namespace {

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        HMENU hSys = GetSystemMenu(hwnd, FALSE);
        if (hSys) {
            AppendMenuW(hSys, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(hSys, MF_STRING, IDM_SYS_FILE_GUARD, L"Datei-W\u00E4chter umschalten (F9)\u2026");
            AppendMenuW(hSys, MF_STRING, IDM_SYS_SHORTCUTS_AI, L"Tastenk\u00FCrzel & KI-Lernzentrum (F8)\u2026");
            AppendMenuW(hSys, MF_STRING, IDM_SYS_ABOUT, L"\u00DCber PrivateShot (Program by Ralle1976)\u2026");
        }
        if (g_app) {
            ApplyGlobalCaptureHotkey(hwnd, g_app->hotkey_mods, g_app->hotkey_vk, false);
            if (!g_bg_test.active) {
                g_guard_ui.Initialize(
                    &g_app->engine,
                    hwnd,
                    privateshot::guard_ui::WM_GUARD_UPDATE,
                    g_cat_mask,
                    [hwnd](privateshot::guard_ui::OpenInEditorPayload&& payload) {
                        ApplyGuardFindingPayload(hwnd, std::move(payload));
                    }
                );
                g_guard_ui.SetDiagPipeCallbacks(
                    [hwnd](bool enable, std::wstring& out_err) -> bool {
                        bool ok = SetDiagPipeEnabled(hwnd, enable, &out_err);
                        if (ok) {
                            g_diag_pipe_pref = enable;
                            SaveUiPreferences();
                        }
                        return ok;
                    },
                    []() -> privateshot::guard_ui::DiagPipeUiStatus {
                        privateshot::guard_ui::DiagPipeUiStatus st{};
                        if (g_app) {
                            st.running = g_app->diag_pipe.IsRunning();
                            st.handled_requests = g_app->diag_pipe.GetHandledRequestCount();
                            if (st.running) st.pipe_name = g_app->diag_pipe.GetPipeName();
                        }
                        return st;
                    }
                );
            }
        } else {
            RegisterHotKey(hwnd, kHotkeyCaptureId, MOD_CONTROL | MOD_SHIFT, 'S');
        }
        InitEdgeSliders(hwnd);
        return 0;
    }
    case WM_SYSCOMMAND: {
        if ((wParam & 0xFFF0) == IDM_SYS_FILE_GUARD) {
            TriggerAction(hwnd, g_guard_ui.IsGuardTabActive() ? ID_TAB_EDITOR : ID_TAB_GUARD);
            return 0;
        }
        if ((wParam & 0xFFF0) == IDM_SYS_SHORTCUTS_AI) {
            RunShortcutsAndAiDialog(hwnd);
            return 0;
        }
        if ((wParam & 0xFFF0) == IDM_SYS_ABOUT) {
            RunAboutDialog(hwnd);
            return 0;
        }
        break;
    }
    case WM_DIAG_SNAPSHOT: {
        // Only a request id that the pipe thread registered is honoured; no pointer is
        // ever taken from the message.
        const uint64_t req_id = static_cast<uint64_t>(lParam);
        if (!g_app) return 0;
        std::lock_guard<std::mutex> lk(g_diag_snapshot.mu);
        if (!g_diag_snapshot.pending || g_diag_snapshot.req_id != req_id) return 0;
        auto& snap = g_diag_snapshot.buf;
        bool has_img = !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0;
        snap.has_image = has_img;
        snap.img_w = has_img ? g_app->img_w : 0;
        snap.img_h = has_img ? g_app->img_h : 0;
        snap.active_tab = g_guard_ui.IsGuardTabActive() ? 1 : 0;
        snap.guard_uid = g_app->guard_edit_uid;
        snap.guard_page = g_app->guard_edit_page;
        if (has_img) {
            snap.tokens = g_app->last_tokens;
            snap.regions = g_app->regions;
            if (wParam != 0) {
                snap.bgra_copy = g_app->raw_bgra;
            }
        }
        return 1;
    }
    case privateshot::guard_ui::WM_GUARD_UPDATE: {
        g_guard_ui.RefreshFromController(false);
        if (g_guard_ui.IsScanning()) {
            SetTimer(hwnd, kGuardPollTimerId, 350, nullptr);
        } else {
            KillTimer(hwnd, kGuardPollTimerId);
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_DISPLAYCHANGE:
    case WM_DPICHANGED: {
        // Block N: on a new scale the window takes the size Windows suggests
        // for it. The next paint computes the layout again - the view clamped
        // as ever, the fit mode anew - and the edge bars take their new places.
        if (msg == WM_DPICHANGED && lParam != 0) {
            // Any local process can post this message: the size is read only when it came.
            const RECT* suggested = reinterpret_cast<const RECT*>(lParam);
            SetWindowPos(hwnd, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                         suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        InitEdgeSliders(hwnd);
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_SLIDER_ACTION: {
        // Any local process can post this message: only the known action ids are accepted.
        const int action_id = static_cast<int>(wParam);
        switch (action_id) {
        case ID_BTN_CAPTURE:
        case ID_BTN_CAPTURE_DELAY:
        case ID_BTN_CAPTURE_FULL:
        case ID_BTN_DEEPSCAN:
        case ID_BTN_DEMO:
        case ID_BTN_GUARD_BACK:
        case ID_BTN_GUARD_COMMIT_REPLACE:
        case ID_BTN_LEARN_NOW:
        case ID_BTN_REDACT_AMBIG:
        case ID_BTN_REDACT_FIRSTNAMES:
        case ID_BTN_SAVE:
        case ID_BTN_TOGGLE_SAFE:
        case ID_BTN_STYLE_BLACK:
        case ID_BTN_STYLE_PIXELATE:
        case ID_BTN_STYLE_BLUR:
        case ID_BTN_UNDO:
        case ID_BTN_REDO:
        case ID_BTN_CLIPBOARD:
        case ID_BTN_QUICK_SAVE:
        case ID_BTN_AUTOMASK:
        case ID_BTN_CAPTURE_ACTIVE:
        case ID_OPEN_DELAY_MENU:
        case ID_TAB_EDITOR:
        case ID_TAB_GUARD:
            TriggerAction(hwnd, action_id);
            break;
        default:
            break;
        }
        return 0;
    }
    case WM_GETMINMAXINFO: {
        // Any local process can post this message: the size is written only when it came.
        if (lParam == 0) return 0;
        auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
        RECT wa{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
        HMONITOR hm = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (hm && GetMonitorInfoW(hm, &mi)) wa = mi.rcWork;
        const float s = g_app ? std::max(1.0f, std::min(1.5f, g_app->ui_scale)) : 1.0f;
        const LONG wa_w = std::max<LONG>(640, wa.right - wa.left);
        const LONG wa_h = std::max<LONG>(480, wa.bottom - wa.top);
        mmi->ptMinTrackSize.x = std::min(wa_w, static_cast<LONG>(std::round(960.0f * s)));
        mmi->ptMinTrackSize.y = std::min(wa_h, static_cast<LONG>(std::round(620.0f * s)));
        return 0;
    }
    case WM_LFM_DONE: {
        // The result is taken from app state, never from the message payload: a message
        // posted by another process must not be able to hand the UI thread a pointer.
        // The generation must match as well - a message of an older scan must not consume
        // the report of a newer one.
        const int msg_gen = static_cast<int>(wParam);
        PS_DeepScanReport rep;
        bool have = false;
        {
            std::lock_guard<std::mutex> lk(g_lfm_report.mu);
            have = g_lfm_report.ready && g_lfm_report.gen == msg_gen;
            if (have) {
                rep = std::move(g_lfm_report.report);
                g_lfm_report.report = PS_DeepScanReport{};
                g_lfm_report.ready = false;
            }
        }
        OnLfmDeepScanDone(hwnd, msg_gen, have ? &rep : nullptr);
        return 0;
    }
    case WM_TIMER:
        if (wParam == kLfmTimerId) {
            if (g_app && g_lfm.busy) {
                g_app->lfm_elapsed_sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - g_lfm.t0).count();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (wParam == kGuardPollTimerId) {
            g_guard_ui.RefreshFromController(false);
            if (!g_guard_ui.IsScanning()) {
                KillTimer(hwnd, kGuardPollTimerId);
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (wParam == kDiagPollTimerId) {
            if (!g_app || !g_app->diag_pipe.IsRunning()) {
                KillTimer(hwnd, kDiagPollTimerId);
                return 0;
            }
            uint64_t reqs = g_app->diag_pipe.GetHandledRequestCount();
            if (reqs != g_app->last_diag_req_count) {
                g_app->last_diag_req_count = reqs;
                g_guard_ui.RefreshFromController(false);
                if (g_guard_ui.IsScanning()) {
                    SetTimer(hwnd, kGuardPollTimerId, 350, nullptr);
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (wParam == kBgTestTimerId) { BgTestStep(hwnd); return 0; }
        if (wParam == kToastTimerId) {
            KillTimer(hwnd, kToastTimerId);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE:
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_DROPFILES: {
        // Only the first dropped file is opened. An unsupported drop (folder,
        // text file) is reported by the loader like any other failed open.
        HDROP drop = reinterpret_cast<HDROP>(wParam);
        wchar_t dropped[1024] = {};
        const UINT got = DragQueryFileW(drop, 0, dropped, 1024);
        DragFinish(drop);
        if (got > 0 && got < 1024) {
            LoadImageFileIntoEditor(hwnd, dropped);
        }
        return 0;
    }
    case WM_HOTKEY: {
        if (wParam == kHotkeyCaptureId) {
            RunInteractiveSnipOverlay(hwnd, 180);
        }
        return 0;
    }
    case WM_KEYDOWN: {
        // F1 is the manual, as in every Windows program; the info dialog keeps its own ways.
        if (wParam == VK_F1) {
            TriggerAction(hwnd, ID_BTN_HELP);
            return 0;
        }
        if (wParam == VK_F4) {
            OpenProtectLevelsMenu(hwnd);
            return 0;
        }
        if (wParam == VK_F5) {
            TriggerAction(hwnd, ID_BTN_LEARN_NOW);
            return 0;
        }
        if (wParam == VK_F6) {
            OpenThemeMenu(hwnd);
            return 0;
        }
        if (wParam == VK_F7) {
            OpenDelayMenu(hwnd, false);
            return 0;
        }
        if (wParam == VK_F8) {
            RunShortcutsAndAiDialog(hwnd);
            return 0;
        }
        if (wParam == VK_F9) {
            TriggerAction(hwnd, g_guard_ui.IsGuardTabActive() ? ID_TAB_EDITOR : ID_TAB_GUARD);
            return 0;
        }
        if (wParam == VK_F10) {
            if (!g_guard_ui.IsGuardTabActive()) CopyRedactedToClipboard(hwnd);
            return 0;
        }
        if (wParam == VK_F11) {
            if (!g_guard_ui.IsGuardTabActive()) QuickSaveAction(hwnd);
            return 0;
        }
        if (g_guard_ui.IsGuardTabActive() && g_guard_ui.OnKeyDown(hwnd, wParam)) {
            return 0;
        }
        const bool ctrl_down = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        const bool shift_down = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        const bool alt_down = (GetKeyState(VK_MENU) & 0x8000) != 0;

        if (ctrl_down) {
            if (wParam == 'O') {
                TriggerAction(hwnd, ID_BTN_OPEN_FILE);
                return 0;
            }
            if (wParam == 'L') {
                TriggerAction(hwnd, ID_BTN_LEARN_NOW);
                return 0;
            }
            if (wParam == 'Z') {
                UndoRedoAction(hwnd, false);
                return 0;
            }
            if (wParam == 'Y') {
                UndoRedoAction(hwnd, true);
                return 0;
            }
            if (shift_down && wParam == 'C') {
                CopyRedactedToClipboard(hwnd);
                return 0;
            }
            if (shift_down && wParam == 'D') {
                QuickSaveAction(hwnd);
                return 0;
            }
            if (!shift_down && wParam == 'D' && !g_guard_ui.IsGuardTabActive()) {
                DuplicateSelectedAnnotation(hwnd);
                return 0;
            }
            if (wParam == VK_OEM_PLUS || wParam == VK_ADD) {
                TriggerAction(hwnd, ID_BTN_ZOOM_IN);
                return 0;
            }
            if (wParam == VK_OEM_MINUS || wParam == VK_SUBTRACT) {
                TriggerAction(hwnd, ID_BTN_ZOOM_OUT);
                return 0;
            }
            break;
        }

        if (!g_guard_ui.IsGuardTabActive() && !alt_down && g_app && !g_app->studio.inline_edit) {
            if (wParam == '1' || wParam == '2' || wParam == '3' || wParam == '4') {
                SetRedactStyle(hwnd, static_cast<int>(wParam - '1'));
                return 0;
            }
            if (HandleWave22EditorKeyDown(hwnd, wParam, lParam, shift_down)) {
                return 0;
            }
            if (!shift_down) {
                v3::StudioTool next_tool = g_app->studio.active_tool;
                bool matched = true;
                switch (wParam) {
                case 'V': next_tool = v3::StudioTool::Select; break;
                case 'M': next_tool = v3::StudioTool::Redact; break;
                case 'A': next_tool = v3::StudioTool::Arrow; break;
                case 'R': next_tool = v3::StudioTool::Shape; break;
                case 'H': next_tool = v3::StudioTool::Highlighter; break;
                case 'P': next_tool = v3::StudioTool::Pen; break;
                case 'T': next_tool = v3::StudioTool::Text; break;
                case 'N': next_tool = v3::StudioTool::StepBadge; break;
                case 'I': next_tool = v3::StudioTool::Eyedropper; break;
                case 'G': next_tool = v3::StudioTool::Fill; break;
                case 'C': next_tool = v3::StudioTool::Crop; break;
                default: matched = false; break;
                }
                if (matched) {
                    g_app->studio.active_tool = next_tool;
                    g_app->studio.color_picker_open = false;
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
            }
        }
        break;
    }
    case WM_KEYUP: if (wParam == VK_SPACE && g_app && g_app->studio.compare_peek_active) { ClearComparePeek(hwnd); return 0; } break;
    case WM_KILLFOCUS: if (g_app) ClearComparePeek(hwnd); break;
    case WM_ACTIVATE: if (LOWORD(wParam) == WA_INACTIVE && g_app) ClearComparePeek(hwnd); break;
    case WM_MOUSEWHEEL: {
        if (g_app) {
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            POINT pt{ static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)) };
            ScreenToClient(hwnd, &pt);
            float fx = static_cast<float>(pt.x), fy = static_cast<float>(pt.y);
            if (GetKeyState(VK_CONTROL) & 0x8000) {
                // With a picture the wheel zooms it at the pointer (hook B-1);
                // without one the documented UI-scale gesture stays alive.
                if (g_app->raw_zeroed || g_app->raw_bgra.empty() || g_app->img_w <= 0 || g_app->img_h <= 0) {
                    TriggerAction(hwnd, (delta > 0) ? ID_BTN_ZOOM_IN : ID_BTN_ZOOM_OUT);
                } else {
                    StudioZoomAt(hwnd, (delta > 0) ? 0.20f : -0.20f, fx, fy);
                }
                return 0;
            }
            if (g_guard_ui.IsGuardTabActive()) {
                g_guard_ui.OnMouseWheel(hwnd, fx, fy, delta, g_app->ui_scale);
                return 0;
            }
            for (const auto& hb : g_app->studio_layout.header_btns) {
                if (hb.id == ID_BTN_CAPTURE_DELAY && ContainsPoint(hb.rect, fx, fy)) {
                    SetCaptureDelaySec(g_app->delay_sec + ((delta > 0) ? 1 : -1));
                    return 0;
                }
            }
            bool has_img = !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0;
            if (!has_img) {
                for (const auto& hc : g_app->hero_cards) {
                    if (hc.id == ID_BTN_CAPTURE_DELAY && ContainsPoint(hc.rect, fx, fy)) {
                        SetCaptureDelaySec(g_app->delay_sec + ((delta > 0) ? 1 : -1));
                        return 0;
                    }
                }
            }
            if (!g_app->studio.sidebar_collapsed && ContainsPoint(g_app->studio_layout.sidebar_rect, fx, fy)) {
                RECT rc{};
                GetClientRect(hwnd, &rc);
                g_app->studio.layers_scroll -= (delta / 120) * 44;
                LayoutUI(rc.right, rc.bottom);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            // Wheel over the canvas pans vertically (Blueprint §1 Bedienung).
            // Windows' wheel-forward scrolls down, so the picture moves up; the
            // layers sidebar above uses the same 44 px per notch.
            if (ContainsPoint(g_app->studio_layout.canvas_rect, fx, fy)) {
                StudioPanBy(hwnd, 0.0f, -(delta / 120) * 44.0f);
                return 0;
            }
        }
        return 0;
    }
    case WM_MBUTTONDOWN: {
        if (g_app && !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0) {
            const float mx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
            const float my = static_cast<float>(static_cast<short>(HIWORD(lParam)));
            if (ContainsPoint(g_app->studio_layout.canvas_rect, mx, my)) {
                g_app->view_dragging = true;
                g_app->view_drag_last_x = mx;
                g_app->view_drag_last_y = my;
                SetCapture(hwnd);
                return 0;
            }
        }
        break;
    }
    case WM_MBUTTONUP: {
        if (g_app && g_app->view_dragging) {
            g_app->view_dragging = false;
            if (GetCapture() == hwnd) ReleaseCapture();
            return 0;
        }
        break;
    }
    case WM_MOUSEMOVE: {
        if (!g_app) return 0;
        if (!g_app->tracking_mouse) {
            TRACKMOUSEEVENT tme{ sizeof(TRACKMOUSEEVENT), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
            g_app->tracking_mouse = true;
        }
        int mx = static_cast<int>(static_cast<short>(LOWORD(lParam)));
        int my = static_cast<int>(static_cast<short>(HIWORD(lParam)));
        float fx = static_cast<float>(mx), fy = static_cast<float>(my);
        if (g_app->view_dragging && (wParam & MK_MBUTTON)) {
            StudioPanBy(hwnd, fx - g_app->view_drag_last_x, fy - g_app->view_drag_last_y);
            g_app->view_drag_last_x = fx;
            g_app->view_drag_last_y = fy;
            return 0;
        }
        bool has_img = !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0;
        auto& st = g_app->studio;
        const auto& lo = g_app->studio_layout;

        // 1. Live HSV Color-Picker drag (SV square or Hue bar)
        if (st.color_picker_open && (st.dragging_sv || st.dragging_hue)) {
            if (st.dragging_sv) {
                st.picker_s = std::max(0.0f, std::min(1.0f, (fx - lo.picker.sv_rect.X) / std::max(1.0f, lo.picker.sv_rect.Width)));
                st.picker_v = 1.0f - std::max(0.0f, std::min(1.0f, (fy - lo.picker.sv_rect.Y) / std::max(1.0f, lo.picker.sv_rect.Height)));
            } else if (st.dragging_hue) {
                st.picker_h = std::max(0.0f, std::min(359.5f, ((fy - lo.picker.hue_rect.Y) / std::max(1.0f, lo.picker.hue_rect.Height)) * 359.5f));
            }
            st.active_color_argb = v3::HsvToArgb(st.picker_h, st.picker_s, st.picker_v, 255);
            if (st.selected_ann_idx >= 0 && st.selected_ann_idx < static_cast<int>(st.annotations.size())) {
                st.annotations[static_cast<size_t>(st.selected_ann_idx)].color_argb = st.active_color_argb;
                st.MarkPreviewDirty();
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        // 2. Active region drag / resize
        if (g_app->drag_reg_idx >= 0 && g_app->drag_reg_idx < static_cast<int>(g_app->regions.size()) && has_img) {
            int dmx = mx - g_app->drag_reg_start_mouse.x;
            int dmy = my - g_app->drag_reg_start_mouse.y;
            if (std::abs(dmx) >= 4 || std::abs(dmy) >= 4) g_app->drag_reg_moved = true;
            if (g_app->drag_reg_moved) {
                int dipx = static_cast<int>(std::round(dmx / g_app->canvas_scale));
                int dipy = static_cast<int>(std::round(dmy / g_app->canvas_scale));
                auto& r = g_app->regions[static_cast<size_t>(g_app->drag_reg_idx)];
                int x1 = g_app->drag_reg_orig.left, y1 = g_app->drag_reg_orig.top;
                int x2 = g_app->drag_reg_orig.right, y2 = g_app->drag_reg_orig.bottom;
                if (g_app->drag_reg_mode == 15) {
                    int w = x2 - x1, h = y2 - y1;
                    x1 = std::max(0, std::min(g_app->img_w - w, x1 + dipx));
                    y1 = std::max(0, std::min(g_app->img_h - h, y1 + dipy));
                    x2 = x1 + w; y2 = y1 + h;
                } else {
                    if (g_app->drag_reg_mode & 1) x1 = std::max(0, std::min(x2 - 6, x1 + dipx));
                    if (g_app->drag_reg_mode & 2) x2 = std::min(g_app->img_w, std::max(x1 + 6, x2 + dipx));
                    if (g_app->drag_reg_mode & 4) y1 = std::max(0, std::min(y2 - 6, y1 + dipy));
                    if (g_app->drag_reg_mode & 8) y2 = std::min(g_app->img_h, std::max(y1 + 6, y2 + dipy));
                }
                r.x = x1; r.y = y1; r.w = x2 - x1; r.h = y2 - y1;
                r.user_overridden = true;
                st.MarkPreviewDirty();
                g_app->has_uncommitted_learning = true;
                g_app->last_learn_banner.clear();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }

        // 3. Active annotation move / handle resize
        if (st.dragging_ann && st.selected_ann_idx >= 0 && st.selected_ann_idx < static_cast<int>(st.annotations.size()) && has_img) {
            const float ix = std::max(0.0f, std::min(static_cast<float>(g_app->img_w), (fx - lo.canvas_ox) / lo.canvas_scale));
            const float iy = std::max(0.0f, std::min(static_cast<float>(g_app->img_h), (fy - lo.canvas_oy) / lo.canvas_scale));
            auto& item = st.annotations[static_cast<size_t>(st.selected_ann_idx)];
            if (st.drag_handle == v3::HandleKind::Move) {
                v3::MoveAnnotation(item, ix - st.drag_last_img_x, iy - st.drag_last_img_y);
            } else {
                v3::ResizeAnnotation(item, st.drag_handle, ix, iy);
            }
            st.drag_last_img_x = ix;
            st.drag_last_img_y = iy;
            st.drag_moved = true;
            st.MarkPreviewDirty();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        // 4. Active annotation drawing (Arrow, Shape, Highlighter, Pen, FillBox)
        if (st.drawing_ann && has_img) {
            const float ix = std::max(0.0f, std::min(static_cast<float>(g_app->img_w), (fx - lo.canvas_ox) / lo.canvas_scale));
            const float iy = std::max(0.0f, std::min(static_cast<float>(g_app->img_h), (fy - lo.canvas_oy) / lo.canvas_scale));
            if (st.draft_ann.kind == v3::AnnotationKind::Highlighter || st.draft_ann.kind == v3::AnnotationKind::Freehand) {
                if (st.draft_ann.points.empty() ||
                    std::hypot(ix - st.draft_ann.points.back().x, iy - st.draft_ann.points.back().y) >= 2.5f) {
                    st.draft_ann.points.push_back({ix, iy});
                }
            } else {
                st.draft_ann.x2 = ix;
                st.draft_ann.y2 = iy;
                if (st.draft_ann.kind == v3::AnnotationKind::Arrow && st.draft_ann.arrow_style == v3::ArrowStyle::Curved) {
                    const v3::PointF ctrl = v3::DefaultCurveControlPoint(st.draft_ann.x1, st.draft_ann.y1, st.draft_ann.x2, st.draft_ann.y2);
                    st.draft_ann.ctrl_x = ctrl.x;
                    st.draft_ann.ctrl_y = ctrl.y;
                }
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        // 5. Active crop rectangle drag
        if (st.cropping_drag && has_img) {
            const int px = std::max(0, std::min(g_app->img_w, static_cast<int>(std::floor((fx - lo.canvas_ox) / lo.canvas_scale))));
            const int py = std::max(0, std::min(g_app->img_h, static_cast<int>(std::floor((fy - lo.canvas_oy) / lo.canvas_scale))));
            const int x1 = std::min<int>(g_app->drag_start_img.x, px);
            const int y1 = std::min<int>(g_app->drag_start_img.y, py);
            const int x2 = std::max<int>(g_app->drag_start_img.x, px);
            const int y2 = std::max<int>(g_app->drag_start_img.y, py);
            st.crop_draft = { x1, y1, x2 - x1, y2 - y1, (x2 - x1 >= v3::kMinCropSize && y2 - y1 >= v3::kMinCropSize) };
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        // 6. Manual redaction / right-click safe-release drag
        if ((g_app->dragging_manual || g_app->dragging_safe) && has_img) {
            int px = std::max(0, std::min(g_app->img_w, static_cast<int>(std::floor((fx - g_app->canvas_ox) / g_app->canvas_scale))));
            int py = std::max(0, std::min(g_app->img_h, static_cast<int>(std::floor((fy - g_app->canvas_oy) / g_app->canvas_scale))));
            g_app->drag_end_img = { px, py };
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        if (g_guard_ui.IsGuardTabActive() && g_guard_ui.IsDraggingScrollbar()) {
            g_guard_ui.OnMouseMove(hwnd, fx, fy);
            return 0;
        }

        // 7. Hover detection across all 4 Studio zones
        int new_hdr = 0, new_rail = -1, new_ctx = 0, new_sb_btn = 0, new_layer = -1, new_layer_sub = 0;
        int new_hero = 0, new_card = -1, hover_edge_mode = 0;
        bool new_sb_tog = false, new_pk_copy = false, new_tray_wipe = false;
        int new_pk_sw = -1, new_pk_rc = -1;
        uint64_t new_tray_slot = 0, new_tray_close = 0;
        bool need_repaint = false;

        if (ContainsPoint(lo.brand_rect, fx, fy)) new_hdr = ID_BTN_ABOUT;
        else if (ContainsPoint(lo.status_rect, fx, fy)) new_hdr = ID_BTN_SHORTCUTS_AI;
        for (const auto& hb : lo.header_btns) {
            if (!hb.disabled && ContainsPoint(hb.rect, fx, fy)) { new_hdr = hb.id; break; }
        }

        if (g_guard_ui.IsGuardTabActive()) {
            bool guard_hit = (new_hdr == 0) ? g_guard_ui.OnMouseMove(hwnd, fx, fy) : false;
            if (new_hdr != 0) {
                g_guard_ui.OnMouseLeave(hwnd);
                SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32649)));
            } else if (!guard_hit) {
                SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)));
            }
            if (new_hdr != st.hover_header_id) {
                st.hover_header_id = new_hdr;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }

        if (st.color_picker_open && ContainsPoint(lo.picker.popover_rect, fx, fy)) {
            if (ContainsPoint(lo.picker.copy_hex_rect, fx, fy)) new_pk_copy = true;
            for (int i = 0; i < 8; ++i) {
                if (ContainsPoint(lo.picker.studio_swatches[static_cast<size_t>(i)], fx, fy)) { new_pk_sw = i; break; }
            }
            for (int i = 0; i < 6 && i < static_cast<int>(st.recent_colors.size()); ++i) {
                if (ContainsPoint(lo.picker.recent_swatches[static_cast<size_t>(i)], fx, fy)) { new_pk_rc = i; break; }
            }
        } else {
            if (ContainsPoint(lo.sidebar_toggle_rect, fx, fy)) new_sb_tog = true;
            for (const auto& cp : lo.ctx_pills) {
                if (!cp.disabled && !cp.is_info && cp.cmd_id != v3::SCMD_NONE && ContainsPoint(cp.rect, fx, fy)) {
                    new_ctx = cp.cmd_id;
                    break;
                }
            }
            for (const auto& rb : lo.rail_btns) {
                if (ContainsPoint(rb.rect, fx, fy)) { new_rail = static_cast<int>(rb.tool); break; }
            }
            if (!st.sidebar_collapsed) {
                for (const auto& ab : lo.sb_actions) {
                    if (!ab.disabled && ContainsPoint(ab.rect, fx, fy)) { new_sb_btn = ab.cmd_id; break; }
                }
                for (int i = 0; i < 3; ++i) {
                    if (ContainsPoint(lo.filter_pills[static_cast<size_t>(i)], fx, fy)) {
                        new_ctx = v3::SCMD_FILTER_ALL + i;
                        break;
                    }
                }
                if (ContainsPoint(lo.layers_clip_rect, fx, fy)) {
                    for (size_t i = 0; i < lo.layer_rows.size(); ++i) {
                        if (ContainsPoint(lo.layer_rows[i].row_rect, fx, fy)) {
                            new_layer = static_cast<int>(i);
                            if (ContainsPoint(lo.layer_rows[i].eye_rect, fx, fy)) new_layer_sub = 1;
                            else if (ContainsPoint(lo.layer_rows[i].del_rect, fx, fy)) new_layer_sub = 2;
                            if (!lo.layer_rows[i].is_annotation) new_card = lo.layer_rows[i].index;
                            break;
                        }
                    }
                }
            }

            HandleTrayMouseMove(lo, fx, fy, new_tray_slot, new_tray_close, new_tray_wipe);
            if (!has_img) {
                for (const auto& hc : g_app->hero_cards) {
                    if (ContainsPoint(hc.rect, fx, fy)) { new_hero = hc.id; break; }
                }
            } else if (ContainsPoint(lo.canvas_rect, fx, fy)) {
                const int px = static_cast<int>(std::floor((fx - lo.canvas_ox) / lo.canvas_scale));
                const int py = static_cast<int>(std::floor((fy - lo.canvas_oy) / lo.canvas_scale));
                if (px >= 0 && px < g_app->img_w && py >= 0 && py < g_app->img_h) {
                    const auto& sample_src = (!st.preview_bgra.empty() && st.preview_w == g_app->img_w && st.preview_h == g_app->img_h)
                        ? st.preview_bgra : g_app->raw_bgra;
                    uint32_t sampled = 0xFF000000u;
                    if (v3::SamplePixelBgra(sample_src, g_app->img_w, g_app->img_h, px, py, sampled)) {
                        if (!st.cursor_on_image || st.cursor_img_x != px || st.cursor_img_y != py || st.hovered_pixel_argb != sampled) {
                            st.cursor_on_image = true;
                            st.cursor_img_x = px;
                            st.cursor_img_y = py;
                            st.cursor_win_x = fx;
                            st.cursor_win_y = fy;
                            st.hovered_pixel_argb = sampled;
                            st.has_hovered_pixel = true;
                            need_repaint = true;
                        }
                    }
                    if (st.active_tool == v3::StudioTool::Redact || st.active_tool == v3::StudioTool::Select) {
                        const int edge_tol = std::max(3, static_cast<int>(std::ceil(6.0f / std::max(0.2f, lo.canvas_scale))));
                        for (int i = static_cast<int>(g_app->regions.size()) - 1; i >= 0; --i) {
                            const auto& r = g_app->regions[static_cast<size_t>(i)];
                            if (r.action == "SAFE" && !g_app->show_safe) continue;
                            if (px >= r.x - edge_tol && px <= r.x + r.w + edge_tol && py >= r.y - edge_tol && py <= r.y + r.h + edge_tol) {
                                new_card = i;
                                int m = 0;
                                if (std::abs(px - r.x) <= edge_tol) m |= 1;
                                else if (std::abs(px - (r.x + r.w)) <= edge_tol) m |= 2;
                                if (std::abs(py - r.y) <= edge_tol) m |= 4;
                                else if (std::abs(py - (r.y + r.h)) <= edge_tol) m |= 8;
                                hover_edge_mode = (m != 0) ? m : 15;
                                break;
                            }
                        }
                    }
                } else if (st.cursor_on_image) {
                    st.cursor_on_image = false;
                    need_repaint = true;
                }
            } else if (st.cursor_on_image) {
                st.cursor_on_image = false;
                need_repaint = true;
            }
        }

        if (hover_edge_mode == 1 || hover_edge_mode == 2) SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32644)));
        else if (hover_edge_mode == 4 || hover_edge_mode == 8) SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32645)));
        else if (hover_edge_mode == 5 || hover_edge_mode == 10) SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32642)));
        else if (hover_edge_mode == 6 || hover_edge_mode == 9) SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32643)));
        else if (new_hdr != 0 || new_rail >= 0 || new_ctx != 0 || new_sb_btn != 0 || new_layer >= 0 ||
                 new_hero != 0 || new_sb_tog || new_pk_copy || new_pk_sw >= 0 || new_pk_rc >= 0 ||
                 new_tray_slot != 0 || new_tray_close != 0 || new_tray_wipe) {
            SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32649)));
        } else if (st.cursor_on_image && st.active_tool != v3::StudioTool::Select) {
            SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32515)));
        } else {
            SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)));
        }

        if (new_hdr != st.hover_header_id || new_rail != st.hover_rail_tool || new_ctx != st.hover_ctx_id ||
            new_sb_btn != st.hover_sb_btn_id || new_layer != st.hover_layer_idx || new_layer_sub != st.hover_layer_sub ||
            new_hero != g_app->hover_hero_id || new_card != g_app->hover_card_idx ||
            new_sb_tog != st.hover_sidebar_toggle || new_pk_copy != st.hover_picker_copy ||
            new_pk_sw != st.hover_studio_swatch || new_pk_rc != st.hover_recent_swatch ||
            new_tray_slot != st.hover_tray_slot_id || new_tray_close != st.hover_tray_close_id ||
            new_tray_wipe != st.hover_tray_wipe_all) {
            st.hover_header_id = new_hdr;
            st.hover_rail_tool = new_rail;
            st.hover_ctx_id = new_ctx;
            st.hover_sb_btn_id = new_sb_btn;
            st.hover_layer_idx = new_layer;
            st.hover_layer_sub = new_layer_sub;
            st.hover_sidebar_toggle = new_sb_tog;
            st.hover_picker_copy = new_pk_copy;
            st.hover_studio_swatch = new_pk_sw;
            st.hover_recent_swatch = new_pk_rc;
            st.hover_tray_slot_id = new_tray_slot;
            st.hover_tray_close_id = new_tray_close;
            st.hover_tray_wipe_all = new_tray_wipe;
            g_app->hover_btn_id = new_hdr;
            g_app->hover_hero_id = new_hero;
            g_app->hover_card_idx = new_card;
            need_repaint = true;
        }
        if (need_repaint) InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_MOUSELEAVE: {
        if (g_app) {
            g_app->tracking_mouse = false;
            g_app->hover_btn_id = 0;
            g_app->hover_hero_id = 0;
            g_app->hover_card_idx = -1;
            g_app->studio.hover_header_id = 0;
            g_app->studio.hover_rail_tool = -1;
            g_app->studio.hover_ctx_id = 0;
            g_app->studio.hover_sb_btn_id = 0;
            g_app->studio.hover_layer_idx = -1;
            g_app->studio.hover_sidebar_toggle = false;
            g_app->studio.hover_tray_slot_id = 0;
            g_app->studio.hover_tray_close_id = 0;
            g_app->studio.hover_tray_wipe_all = false;
            g_app->studio.cursor_on_image = false;
            g_guard_ui.OnMouseLeave(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONDBLCLK: {
        if (!g_app || g_guard_ui.IsGuardTabActive()) return 0;
        bool has_img = !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0;
        if (!has_img) return 0;
        const float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
        const float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));
        const auto& lo = g_app->studio_layout;
        const float ix = (fx - lo.canvas_ox) / lo.canvas_scale;
        const float iy = (fy - lo.canvas_oy) / lo.canvas_scale;
        const int hit = v3::HitTestAnnotation(g_app->studio.annotations, ix, iy, 8.0f / std::max(0.25f, lo.canvas_scale));
        if (hit >= 0) {
            const auto& a = g_app->studio.annotations[static_cast<size_t>(hit)];
            if (a.kind == v3::AnnotationKind::Text ||
                (a.kind == v3::AnnotationKind::Arrow && a.arrow_style == v3::ArrowStyle::Callout)) {
                g_app->studio.selected_ann_idx = hit;
                BeginInlineTextEdit(hwnd, a.x1, a.y1, hit, a.text);
                return 0;
            }
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        if (!g_app) return 0;
        int mx = static_cast<int>(static_cast<short>(LOWORD(lParam)));
        int my = static_cast<int>(static_cast<short>(HIWORD(lParam)));
        float fx = static_cast<float>(mx), fy = static_cast<float>(my);
        bool has_img = !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0;
        auto& st = g_app->studio;
        const auto& lo = g_app->studio_layout;

        if (st.inline_edit) {
            CommitInlineTextEdit(hwnd);
        }

        // 1. Floating HSV Color-Picker Popover (top-most)
        if (st.color_picker_open) {
            if (ContainsPoint(lo.picker.popover_rect, fx, fy)) {
                if (ContainsPoint(lo.picker.sv_rect, fx, fy)) {
                    st.dragging_sv = true;
                    st.picker_s = std::max(0.0f, std::min(1.0f, (fx - lo.picker.sv_rect.X) / std::max(1.0f, lo.picker.sv_rect.Width)));
                    st.picker_v = 1.0f - std::max(0.0f, std::min(1.0f, (fy - lo.picker.sv_rect.Y) / std::max(1.0f, lo.picker.sv_rect.Height)));
                    st.active_color_argb = v3::HsvToArgb(st.picker_h, st.picker_s, st.picker_v, 255);
                    SetCapture(hwnd);
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                if (ContainsPoint(lo.picker.hue_rect, fx, fy)) {
                    st.dragging_hue = true;
                    st.picker_h = std::max(0.0f, std::min(359.5f, ((fy - lo.picker.hue_rect.Y) / std::max(1.0f, lo.picker.hue_rect.Height)) * 359.5f));
                    st.active_color_argb = v3::HsvToArgb(st.picker_h, st.picker_s, st.picker_v, 255);
                    SetCapture(hwnd);
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                if (ContainsPoint(lo.picker.copy_hex_rect, fx, fy)) {
                    HandleStudioContextCmd(hwnd, v3::SCMD_COPY_HEX);
                    return 0;
                }
                for (int i = 0; i < 8; ++i) {
                    if (ContainsPoint(lo.picker.studio_swatches[static_cast<size_t>(i)], fx, fy)) {
                        st.SetColorArgb(v3::kCuratedStudioSwatches[static_cast<size_t>(i)]);
                        if (st.selected_ann_idx >= 0 && st.selected_ann_idx < static_cast<int>(st.annotations.size())) {
                            PushRegionHistory();
                            st.annotations[static_cast<size_t>(st.selected_ann_idx)].color_argb = st.active_color_argb;
                            st.MarkPreviewDirty();
                        }
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    }
                }
                for (int i = 0; i < 6 && i < static_cast<int>(st.recent_colors.size()); ++i) {
                    if (ContainsPoint(lo.picker.recent_swatches[static_cast<size_t>(i)], fx, fy)) {
                        st.SetColorArgb(st.recent_colors[static_cast<size_t>(i)]);
                        if (st.selected_ann_idx >= 0 && st.selected_ann_idx < static_cast<int>(st.annotations.size())) {
                            PushRegionHistory();
                            st.annotations[static_cast<size_t>(st.selected_ann_idx)].color_argb = st.active_color_argb;
                            st.MarkPreviewDirty();
                        }
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    }
                }
                return 0;
            }
            // Click outside closes popover (unless clicking the toggle swatch button itself)
            bool on_toggle = (!lo.ctx_pills.empty() && ContainsPoint(lo.ctx_pills[0].rect, fx, fy));
            if (!on_toggle) {
                st.color_picker_open = false;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }

        // 2. Brand & Status Bar
        if (ContainsPoint(lo.brand_rect, fx, fy)) {
            RunAboutDialog(hwnd);
            return 0;
        }
        if (ContainsPoint(lo.status_rect, fx, fy)) {
            RunShortcutsAndAiDialog(hwnd);
            return 0;
        }

        // 3. Single-row Header Buttons
        for (const auto& hb : lo.header_btns) {
            if (!hb.disabled && ContainsPoint(hb.rect, fx, fy)) {
                if (hb.id == v3::SCMD_ZOOM_RESET) {
                    HandleStudioContextCmd(hwnd, v3::SCMD_ZOOM_RESET);
                } else if (hb.id == ID_BTN_CAPTURE_DELAY && fx >= (hb.rect.X + hb.rect.Width - 18.0f)) {
                    OpenDelayMenu(hwnd, false);
                } else {
                    TriggerAction(hwnd, hb.id);
                }
                return 0;
            }
        }

        if (g_guard_ui.IsGuardTabActive()) {
            g_guard_ui.OnLButtonDown(hwnd, fx, fy, g_app->ui_scale);
            if (g_guard_ui.IsScanning()) {
                SetTimer(hwnd, kGuardPollTimerId, 350, nullptr);
            }
            return 0;
        }

        // 4. Context Bar Pills & Sidebar Toggle
        if (ContainsPoint(lo.sidebar_toggle_rect, fx, fy)) {
            HandleStudioContextCmd(hwnd, v3::SCMD_SIDEBAR_TOGGLE);
            return 0;
        }
        for (const auto& cp : lo.ctx_pills) {
            if (!cp.disabled && !cp.is_info && cp.cmd_id != v3::SCMD_NONE && ContainsPoint(cp.rect, fx, fy)) {
                HandleStudioContextCmd(hwnd, cp.cmd_id);
                return 0;
            }
        }

        // 5. Left Tool Rail (11 tools)
        for (const auto& rb : lo.rail_btns) {
            if (ContainsPoint(rb.rect, fx, fy)) {
                st.active_tool = rb.tool;
                st.color_picker_open = false;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
        }

        // 6. Right Sidebar (DSGVO-Schutz + Ebenen)
        if (!st.sidebar_collapsed && ContainsPoint(lo.sidebar_rect, fx, fy)) {
            if (ContainsPoint(lo.dsgvo_safe_badge, fx, fy)) {
                TriggerAction(hwnd, ID_BTN_TOGGLE_SAFE);
                return 0;
            }
            for (const auto& ab : lo.sb_actions) {
                if (!ab.disabled && ContainsPoint(ab.rect, fx, fy)) {
                    TriggerAction(hwnd, ab.cmd_id);
                    return 0;
                }
            }
            for (int i = 0; i < 3; ++i) {
                if (ContainsPoint(lo.filter_pills[static_cast<size_t>(i)], fx, fy)) {
                    HandleStudioContextCmd(hwnd, v3::SCMD_FILTER_ALL + i);
                    return 0;
                }
            }
            if (ContainsPoint(lo.layers_clip_rect, fx, fy)) {
                for (const auto& lr : lo.layer_rows) {
                    if (!ContainsPoint(lr.row_rect, fx, fy)) continue;
                    if (lr.is_annotation && lr.index >= 0 && lr.index < static_cast<int>(st.annotations.size())) {
                        if (ContainsPoint(lr.eye_rect, fx, fy)) {
                            PushRegionHistory();
                            st.annotations[static_cast<size_t>(lr.index)].visible = !st.annotations[static_cast<size_t>(lr.index)].visible;
                            st.MarkPreviewDirty();
                        } else if (ContainsPoint(lr.del_rect, fx, fy)) {
                            PushRegionHistory();
                            st.annotations.erase(st.annotations.begin() + lr.index);
                            if (st.selected_ann_idx == lr.index) st.selected_ann_idx = -1;
                            else if (st.selected_ann_idx > lr.index) --st.selected_ann_idx;
                            st.step_counter = v3::NextStepBadgeNumber(st.annotations);
                            st.MarkPreviewDirty();
                        } else {
                            st.selected_ann_idx = lr.index;
                            st.active_tool = v3::StudioTool::Select;
                        }
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    } else if (!lr.is_annotation && lr.index >= 0 && lr.index < static_cast<int>(g_app->regions.size())) {
                        PushRegionHistory();
                        auto& r = g_app->regions[static_cast<size_t>(lr.index)];
                        if (ContainsPoint(lr.del_rect, fx, fy)) {
                            if (r.data_type == "MANUAL_REDACTION" || r.data_type == "LEARNED_MANUAL_BOX") {
                                g_app->regions.erase(g_app->regions.begin() + lr.index);
                            } else {
                                r.action = "SAFE";
                                r.user_overridden = true;
                            }
                        } else {
                            r.action = (r.action == "REDACT") ? "SAFE" : "REDACT";
                            r.user_overridden = true;
                        }
                        st.MarkPreviewDirty();
                        g_app->has_uncommitted_learning = true;
                        g_app->last_learn_banner.clear();
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    }
                }
            }
            return 0;
        }

        if (HandleTrayLButtonDown(hwnd, lo, fx, fy)) return 0;

        // 7. Empty-state Hero Cards
        if (!has_img) {
            for (const auto& hc : g_app->hero_cards) {
                if (ContainsPoint(hc.rect, fx, fy)) {
                    TriggerAction(hwnd, hc.id);
                    return 0;
                }
            }
            return 0;
        }

        // Optional File-Guard banner buttons at top of canvas
        if (g_app->guard_edit_uid != 0) {
            if (ContainsPoint(lo.guard_replace_rect, fx, fy)) {
                TriggerAction(hwnd, ID_BTN_GUARD_COMMIT_REPLACE);
                return 0;
            }
            if (ContainsPoint(lo.guard_back_rect, fx, fy)) {
                TriggerAction(hwnd, ID_BTN_GUARD_BACK);
                return 0;
            }
        }

        // 8. Canvas Tool Interactions (all 11 tools!)
        const float ix = (fx - lo.canvas_ox) / lo.canvas_scale;
        const float iy = (fy - lo.canvas_oy) / lo.canvas_scale;
        const int px = static_cast<int>(std::floor(ix));
        const int py = static_cast<int>(std::floor(iy));
        if (px < 0 || px >= g_app->img_w || py < 0 || py >= g_app->img_h) {
            st.selected_ann_idx = -1;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        switch (st.active_tool) {
        case v3::StudioTool::Eyedropper: {
            const auto& sample_src = (!st.preview_bgra.empty() && st.preview_w == g_app->img_w && st.preview_h == g_app->img_h)
                ? st.preview_bgra : g_app->raw_bgra;
            uint32_t sampled = 0xFF000000u;
            if (v3::SamplePixelBgra(sample_src, g_app->img_w, g_app->img_h, px, py, sampled)) {
                st.SetColorArgb(sampled);
                v3::AddRecentPipetteColor(st, sampled);
                const std::string hx = v3::FormatHexRgb(sampled);
                ShowAppToast(L"\u2713 Pipette \u00FCbernommen: " + std::wstring(hx.begin(), hx.end()), true, 2200);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case v3::StudioTool::StepBadge: {
            PushRegionHistory();
            v3::AnnotationItem item{};
            item.id = st.next_ann_id++;
            item.kind = v3::AnnotationKind::StepBadge;
            item.x1 = ix;
            item.y1 = iy;
            item.color_argb = st.active_color_argb;
            item.font_size = st.font_size;
            item.step_number = st.step_counter++;
            item.drop_shadow = st.drop_shadow;
            st.annotations.push_back(std::move(item));
            st.selected_ann_idx = static_cast<int>(st.annotations.size()) - 1;
            st.MarkPreviewDirty();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case v3::StudioTool::Text: {
            BeginInlineTextEdit(hwnd, ix, iy, -1, L"");
            return 0;
        }
        case v3::StudioTool::Fill: {
            if (!st.fill_box_mode) {
                PushRegionHistory();
                v3::AnnotationItem item{};
                item.id = st.next_ann_id++;
                item.kind = v3::AnnotationKind::FloodFill;
                item.x1 = static_cast<float>(px);
                item.y1 = static_cast<float>(py);
                item.color_argb = st.active_color_argb;
                item.fill_tolerance = st.fill_tolerance;
                item.opacity = st.fill_opacity;
                st.annotations.push_back(std::move(item));
                st.selected_ann_idx = static_cast<int>(st.annotations.size()) - 1;
                st.MarkPreviewDirty();
                InvalidateRect(hwnd, nullptr, FALSE);
            } else {
                st.drawing_ann = true;
                st.draft_ann = v3::AnnotationItem{};
                st.draft_ann.id = st.next_ann_id++;
                st.draft_ann.kind = v3::AnnotationKind::FillBox;
                st.draft_ann.x1 = st.draft_ann.x2 = ix;
                st.draft_ann.y1 = st.draft_ann.y2 = iy;
                st.draft_ann.color_argb = st.active_color_argb;
                st.draft_ann.opacity = st.fill_opacity;
                st.draft_ann.filled = true;
                SetCapture(hwnd);
            }
            return 0;
        }
        case v3::StudioTool::Crop: {
            st.cropping_drag = true;
            g_app->drag_start_img = { px, py };
            st.crop_draft = { px, py, 0, 0, false };
            SetCapture(hwnd);
            return 0;
        }
        case v3::StudioTool::Arrow:
        case v3::StudioTool::Shape:
        case v3::StudioTool::Highlighter:
        case v3::StudioTool::Pen: {
            st.drawing_ann = true;
            st.draft_ann = v3::AnnotationItem{};
            st.draft_ann.id = st.next_ann_id++;
            st.draft_ann.x1 = st.draft_ann.x2 = ix;
            st.draft_ann.y1 = st.draft_ann.y2 = iy;
            st.draft_ann.color_argb = st.active_color_argb;
            st.draft_ann.drop_shadow = st.drop_shadow;
            if (st.active_tool == v3::StudioTool::Arrow) {
                st.draft_ann.kind = v3::AnnotationKind::Arrow;
                st.draft_ann.arrow_style = st.arrow_style;
                st.draft_ann.stroke_width = st.stroke_width;
                st.draft_ann.ctrl_x = ix;
                st.draft_ann.ctrl_y = iy;
                st.draft_ann.font_size = st.font_size;
                if (st.arrow_style == v3::ArrowStyle::Callout) {
                    st.draft_ann.text = L"Hinweis";
                }
            } else if (st.active_tool == v3::StudioTool::Shape) {
                st.draft_ann.kind = v3::AnnotationKind::Shape;
                st.draft_ann.shape_style = st.shape_style;
                st.draft_ann.filled = st.shape_filled;
                st.draft_ann.fill_argb = st.shape_filled ? ((st.active_color_argb & 0x00FFFFFFu) | 0x44000000u) : 0u;
                st.draft_ann.stroke_width = st.stroke_width;
            } else if (st.active_tool == v3::StudioTool::Highlighter) {
                st.draft_ann.kind = v3::AnnotationKind::Highlighter;
                st.draft_ann.stroke_width = st.highlighter_width;
                st.draft_ann.opacity = st.highlighter_opacity;
                st.draft_ann.drop_shadow = false;
                st.draft_ann.points.push_back({ix, iy});
            } else {
                st.draft_ann.kind = v3::AnnotationKind::Freehand;
                st.draft_ann.stroke_width = st.stroke_width;
                st.draft_ann.opacity = st.pen_opacity;
                st.draft_ann.points.push_back({ix, iy});
            }
            SetCapture(hwnd);
            return 0;
        }
        case v3::StudioTool::Select: {
            const float inv_sc = 1.0f / std::max(0.25f, lo.canvas_scale);
            if (st.selected_ann_idx >= 0 && st.selected_ann_idx < static_cast<int>(st.annotations.size())) {
                const v3::HandleKind h = v3::HitTestHandle(st.annotations[static_cast<size_t>(st.selected_ann_idx)], ix, iy, 8.0f * inv_sc);
                if (h != v3::HandleKind::None) {
                    PushRegionHistory();
                    st.dragging_ann = true;
                    st.drag_handle = h;
                    st.drag_last_img_x = ix;
                    st.drag_last_img_y = iy;
                    st.drag_moved = false;
                    SetCapture(hwnd);
                    return 0;
                }
            }
            const int hit_ann = v3::HitTestAnnotation(st.annotations, ix, iy, 7.0f * inv_sc);
            if (hit_ann >= 0) {
                st.selected_ann_idx = hit_ann;
                PushRegionHistory();
                st.dragging_ann = true;
                st.drag_handle = v3::HandleKind::Move;
                st.drag_last_img_x = ix;
                st.drag_last_img_y = iy;
                st.drag_moved = false;
                SetCapture(hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            st.selected_ann_idx = -1;
            // Fall through to region select/resize/toggle!
            [[fallthrough]];
        }
        case v3::StudioTool::Redact: {
            const int edge_tol = std::max(3, static_cast<int>(std::ceil(6.0f / std::max(0.2f, lo.canvas_scale))));
            for (int i = static_cast<int>(g_app->regions.size()) - 1; i >= 0; --i) {
                const auto& r = g_app->regions[static_cast<size_t>(i)];
                if (r.action == "SAFE" && !g_app->show_safe) continue;
                if (px >= r.x - edge_tol && px <= r.x + r.w + edge_tol && py >= r.y - edge_tol && py <= r.y + r.h + edge_tol) {
                    int m = 0;
                    if (std::abs(px - r.x) <= edge_tol) m |= 1;
                    else if (std::abs(px - (r.x + r.w)) <= edge_tol) m |= 2;
                    if (std::abs(py - r.y) <= edge_tol) m |= 4;
                    else if (std::abs(py - (r.y + r.h)) <= edge_tol) m |= 8;
                    g_app->drag_reg_idx = i;
                    g_app->drag_reg_mode = (m != 0) ? m : 15;
                    g_app->drag_reg_moved = false;
                    g_app->drag_reg_start_mouse = { mx, my };
                    g_app->drag_reg_orig = { r.x, r.y, r.x + r.w, r.y + r.h };
                    PushRegionHistory();
                    SetCapture(hwnd);
                    return 0;
                }
            }
            if (st.active_tool == v3::StudioTool::Redact) {
                g_app->dragging_manual = true;
                g_app->drag_start_img = { px, py };
                g_app->drag_end_img = { px, py };
                SetCapture(hwnd);
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        }
        return 0;
    }
    case WM_RBUTTONDOWN: {
        if (!g_app) return 0;
        int mx = static_cast<int>(static_cast<short>(LOWORD(lParam)));
        int my = static_cast<int>(static_cast<short>(HIWORD(lParam)));
        float fx = static_cast<float>(mx), fy = static_cast<float>(my);
        const auto& lo = g_app->studio_layout;
        if (ContainsPoint(lo.brand_rect, fx, fy)) {
            RunAboutDialog(hwnd);
            return 0;
        }
        if (ContainsPoint(lo.status_rect, fx, fy)) {
            RunShortcutsAndAiDialog(hwnd);
            return 0;
        }
        for (const auto& hb : lo.header_btns) {
            if (ContainsPoint(hb.rect, fx, fy)) {
                if (hb.id == ID_BTN_CAPTURE_DELAY) { OpenDelayMenu(hwnd, false); return 0; }
                if (hb.id == ID_BTN_QUICK_SAVE) { RunQuickNameDialog(hwnd); return 0; }
                if (hb.id == ID_BTN_PROTECT_LEVELS) { OpenProtectLevelsMenu(hwnd); return 0; }
                if (hb.id == ID_BTN_MORE_MENU) { OpenMoreMenu(hwnd); return 0; }
            }
        }
        if (g_guard_ui.IsGuardTabActive()) {
            return 0;
        }
        bool has_img = !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0;
        if (!has_img) {
            for (const auto& hc : g_app->hero_cards) {
                if (hc.id == ID_BTN_CAPTURE_DELAY && ContainsPoint(hc.rect, fx, fy)) {
                    OpenDelayMenu(hwnd, false);
                    return 0;
                }
            }
            return 0;
        }
        int px = static_cast<int>(std::floor((fx - g_app->canvas_ox) / g_app->canvas_scale));
        int py = static_cast<int>(std::floor((fy - g_app->canvas_oy) / g_app->canvas_scale));
        if (px >= 0 && px < g_app->img_w && py >= 0 && py < g_app->img_h) {
            PushRegionHistory();
            g_app->dragging_safe = true;
            g_app->drag_safe_start_mouse = { mx, my };
            g_app->drag_start_img = { px, py };
            g_app->drag_end_img = { px, py };
            SetCapture(hwnd);
            return 0;
        }
        return 0;
    }
    case WM_RBUTTONUP: {
        if (g_app && g_app->dragging_safe) {
            ReleaseCapture();
            g_app->dragging_safe = false;
            if (!g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0) {
                int mx = static_cast<int>(static_cast<short>(LOWORD(lParam)));
                int my = static_cast<int>(static_cast<short>(HIWORD(lParam)));
                int px = std::max(0, std::min(g_app->img_w, static_cast<int>(std::floor((mx - g_app->canvas_ox) / g_app->canvas_scale))));
                int py = std::max(0, std::min(g_app->img_h, static_cast<int>(std::floor((my - g_app->canvas_oy) / g_app->canvas_scale))));
                int dx_m = std::abs(mx - g_app->drag_safe_start_mouse.x);
                int dy_m = std::abs(my - g_app->drag_safe_start_mouse.y);
                int rx1 = std::min(static_cast<int>(g_app->drag_start_img.x), px);
                int ry1 = std::min(static_cast<int>(g_app->drag_start_img.y), py);
                int rx2 = std::max(static_cast<int>(g_app->drag_start_img.x), px);
                int ry2 = std::max(static_cast<int>(g_app->drag_start_img.y), py);
                if (dx_m < 7 && dy_m < 7) {
                    int spx = g_app->drag_start_img.x, spy = g_app->drag_start_img.y;
                    for (int i = static_cast<int>(g_app->regions.size()) - 1; i >= 0; --i) {
                        auto& r = g_app->regions[static_cast<size_t>(i)];
                        if (spx >= r.x - 4 && spx <= r.x + r.w + 4 && spy >= r.y - 4 && spy <= r.y + r.h + 4) {
                            if (r.data_type == "MANUAL_REDACTION" || r.data_type == "LEARNED_MANUAL_BOX") {
                                g_app->regions.erase(g_app->regions.begin() + i);
                            } else {
                                r.action = "SAFE";
                                r.user_overridden = true;
                            }
                            g_app->studio.MarkPreviewDirty();
                            g_app->has_uncommitted_learning = true;
                            g_app->last_learn_banner.clear();
                            break;
                        }
                    }
                } else {
                    int freed_cnt = 0;
                    for (int i = static_cast<int>(g_app->regions.size()) - 1; i >= 0; --i) {
                        auto& r = g_app->regions[static_cast<size_t>(i)];
                        int ix = std::min(rx2, r.x + r.w) - std::max(rx1, r.x);
                        int iy = std::min(ry2, r.y + r.h) - std::max(ry1, r.y);
                        if (ix > 0 && iy > 0) {
                            if (r.data_type == "MANUAL_REDACTION" || r.data_type == "LEARNED_MANUAL_BOX") {
                                g_app->regions.erase(g_app->regions.begin() + i);
                                ++freed_cnt;
                            } else if (r.action != "SAFE") {
                                r.action = "SAFE";
                                r.user_overridden = true;
                                ++freed_cnt;
                            }
                        }
                    }
                    if (freed_cnt > 0) {
                        g_app->studio.MarkPreviewDirty();
                        g_app->has_uncommitted_learning = true;
                        g_app->last_learn_banner = L"\u2713 " + std::to_wstring(freed_cnt) +
                            L" Bereich(e) im Rahmen auf einen Schlag freigegeben (Gr\u00FCn)";
                    }
                }
            }
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        if (g_app) {
            int mx_up = static_cast<int>(static_cast<short>(LOWORD(lParam)));
            int my_up = static_cast<int>(static_cast<short>(HIWORD(lParam)));
            if (g_guard_ui.OnLButtonUp(hwnd, static_cast<float>(mx_up), static_cast<float>(my_up))) {
                return 0;
            }
            auto& st = g_app->studio;
            if (st.dragging_sv || st.dragging_hue) {
                ReleaseCapture();
                st.dragging_sv = false;
                st.dragging_hue = false;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (st.dragging_ann) {
                ReleaseCapture();
                st.dragging_ann = false;
                st.drag_handle = v3::HandleKind::None;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (st.drawing_ann) {
                ReleaseCapture();
                st.drawing_ann = false;
                const auto& d = st.draft_ann;
                bool valid = false;
                if (d.kind == v3::AnnotationKind::Highlighter || d.kind == v3::AnnotationKind::Freehand) {
                    valid = (d.points.size() >= 2);
                } else {
                    valid = (std::hypot(d.x2 - d.x1, d.y2 - d.y1) >= 6.0f);
                }
                if (valid) {
                    PushRegionHistory();
                    st.annotations.push_back(st.draft_ann);
                    st.selected_ann_idx = static_cast<int>(st.annotations.size()) - 1;
                    st.MarkPreviewDirty();
                    if (st.annotations.back().kind == v3::AnnotationKind::Arrow &&
                        st.annotations.back().arrow_style == v3::ArrowStyle::Callout) {
                        BeginInlineTextEdit(hwnd, st.annotations.back().x1, st.annotations.back().y1, st.selected_ann_idx, st.annotations.back().text);
                    }
                }
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (st.cropping_drag) {
                ReleaseCapture();
                st.cropping_drag = false;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
        }
        if (g_app && g_app->drag_reg_idx >= 0) {
            ReleaseCapture();
            int idx = g_app->drag_reg_idx;
            bool moved = g_app->drag_reg_moved;
            g_app->drag_reg_idx = -1;
            g_app->drag_reg_mode = 0;
            g_app->drag_reg_moved = false;
            if (idx >= 0 && idx < static_cast<int>(g_app->regions.size())) {
                auto& r = g_app->regions[static_cast<size_t>(idx)];
                if (!moved) {
                    r.action = (r.action == "REDACT") ? "SAFE" : "REDACT";
                    r.user_overridden = true;
                } else {
                    r.user_overridden = true;
                }
                g_app->studio.MarkPreviewDirty();
                g_app->has_uncommitted_learning = true;
                g_app->last_learn_banner.clear();
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (g_app && g_app->dragging_manual) {
            ReleaseCapture();
            g_app->dragging_manual = false;
            if (!g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0) {
                int mx = static_cast<int>(static_cast<short>(LOWORD(lParam)));
                int my = static_cast<int>(static_cast<short>(HIWORD(lParam)));
                int px = std::max(0, std::min(g_app->img_w, static_cast<int>(std::floor((mx - g_app->canvas_ox) / g_app->canvas_scale))));
                int py = std::max(0, std::min(g_app->img_h, static_cast<int>(std::floor((my - g_app->canvas_oy) / g_app->canvas_scale))));
                int rx1 = std::min(static_cast<int>(g_app->drag_start_img.x), px);
                int ry1 = std::min(static_cast<int>(g_app->drag_start_img.y), py);
                int rx2 = std::max(static_cast<int>(g_app->drag_start_img.x), px);
                int ry2 = std::max(static_cast<int>(g_app->drag_start_img.y), py);
                int rw = rx2 - rx1, rh = ry2 - ry1;
                if (rw >= 10 && rh >= 8) {
                    PushRegionHistory();
                    int max_id = -1;
                    for (const auto& r : g_app->regions) max_id = std::max(max_id, r.id);
                    PS_Region nr{};
                    nr.id = max_id + 1;
                    nr.x = rx1; nr.y = ry1; nr.w = rw; nr.h = rh;
                    nr.text = "<manuelle Box>";
                    nr.data_type = "MANUAL_REDACTION";
                    nr.confidence = 1.0f;
                    nr.action = "REDACT";
                    nr.user_overridden = true;
                    nr.redaction_style = v2::StyleToken(static_cast<v2::RedactionStyle>(g_app->redact_style));
                    if (g_app->redact_style == 3 && g_app->studio.smartfill_use_pipette) {
                        nr.fill_argb = g_app->studio.active_color_argb;
                    }
                    nr.reason = g_app->redact_style == 0
                        ? std::string("Manuell aufgezogene Schw\u00E4rzung (Lernbereit: Muster lernen / F5 / Auto)")
                        : std::string("Manuelle Studio-Maske: ") + v2::StyleToken(static_cast<v2::RedactionStyle>(g_app->redact_style));
                    g_app->regions.push_back(nr);
                    g_app->studio.MarkPreviewDirty();
                    g_app->has_uncommitted_learning = true;
                    g_app->last_learn_banner.clear();
                }
            }
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        if (rc.right > 0 && rc.bottom > 0) {
            PaintMainWindow(hwnd, hdc, rc.right, rc.bottom);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CLOSE:
        g_window_closing.store(true, std::memory_order_release);
        KillTimer(hwnd, kDiagPollTimerId);
        if (g_app) g_app->diag_pipe.Stop();
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        // Stop SecureDiagPipeServer FIRST before shutting down File-Guard / Engine so no IPC request uses torn-down state
        g_window_closing.store(true, std::memory_order_release);
        KillTimer(hwnd, kDiagPollTimerId);
        if (g_app) g_app->diag_pipe.Stop();
        KillTimer(hwnd, kGuardPollTimerId);
        g_guard_ui.Shutdown();
        g_lfm.cancel = true;
        KillTimer(hwnd, kLfmTimerId);
        if (g_lfm.worker.joinable()) g_lfm.worker.join();
        UnregisterHotKey(hwnd, kHotkeyCaptureId);
        DestroyEdgeSliders();
        if (g_app) {
            g_app->session_tray.WipeAll();
            InferenceEngine::SecureZeroAndVerify(g_app->studio.preview_bgra);
            InferenceEngine::SecureZeroAndVerify(g_app->raw_bgra);
        }
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

#endif // PRIVATESHOT_WIN32_WNDPROC_H
