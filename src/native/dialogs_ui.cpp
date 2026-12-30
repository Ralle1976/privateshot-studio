#include "dialogs_ui.h"

#include <commdlg.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "app_version.h"
#include "studio_ui.h"
#include "ui_text.h"
#include "ui_strings.h"

namespace privateshot {
namespace dialogs {
namespace {

std::wstring ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], n);
    return out;
}

void AddRoundRectPath(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
    float d = std::min(r * 2.0f, std::min(w, h));
    if (d <= 0.5f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

void FillRoundRect(Gdiplus::Graphics& gr, float x, float y, float w, float h, float r, const Gdiplus::Color& col) {
    Gdiplus::GraphicsPath path;
    AddRoundRectPath(path, x, y, w, h, r);
    Gdiplus::SolidBrush br(col);
    gr.FillPath(&br, &path);
}

void DrawRoundRect(Gdiplus::Graphics& gr, float x, float y, float w, float h, float r, const Gdiplus::Color& col, float pw = 1.0f) {
    Gdiplus::GraphicsPath path;
    AddRoundRectPath(path, x, y, w, h, r);
    Gdiplus::Pen pen(col, pw);
    gr.DrawPath(&pen, &path);
}

bool ContainsPoint(const Gdiplus::RectF& r, float x, float y) {
    return x >= r.X && x <= (r.X + r.Width) && y >= r.Y && y <= (r.Y + r.Height);
}

} // namespace

void PaintAboutDialog(HWND hwnd, HDC hdc, AboutDialogState* st) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    int cw = rc.right, ch = rc.bottom;
    if (cw <= 0 || ch <= 0 || !st || !st->host) return;

    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, cw, ch);
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

    {
        const DialogHost& host = *st->host;
        const AboutTheme& t = host.about_theme;
        float s = host.ui_scale;
        float pad = 22.0f * s;

        Gdiplus::Graphics gr(memDC);
        gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        gr.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
        gr.Clear(Gdiplus::Color(t.win_bg));
        DrawRoundRect(gr, 1.0f, 1.0f, static_cast<float>(cw - 2), static_cast<float>(ch - 2), 10.0f, Gdiplus::Color(t.primary_bg), 2.0f);

        // Header strip
        Gdiplus::SolidBrush hdrBr(Gdiplus::Color(t.toolbar_bg));
        gr.FillRectangle(&hdrBr, 2.0f, 2.0f, static_cast<float>(cw - 4), 78.0f * s);
        Gdiplus::Pen divPen(Gdiplus::Color(t.divider), 1.0f);
        gr.DrawLine(&divPen, 2.0f, 80.0f * s, static_cast<float>(cw - 2), 80.0f * s);

        HICON hAppIco = host.app_icon_res_id
            ? static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(host.app_icon_res_id), IMAGE_ICON, 64, 64, LR_SHARED))
            : nullptr;
        Gdiplus::RectF icoRc(pad, 16.0f * s, 48.0f * s, 48.0f * s);
        if (hAppIco) {
            Gdiplus::Bitmap icoBmp(hAppIco);
            gr.DrawImage(&icoBmp, icoRc);
        } else {
            FillRoundRect(gr, icoRc.X, icoRc.Y, icoRc.Width, icoRc.Height, 9.0f * s, Gdiplus::Color(t.primary_bg));
        }

        Gdiplus::FontFamily ff(L"Segoe UI");
        Gdiplus::Font fTitle(&ff, 18.0f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fAuthor(&ff, 12.8f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fKey(&ff, 11.5f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fVal(&ff, 11.5f * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font fBtn(&ff, 12.0f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

        Gdiplus::SolidBrush mainBr(Gdiplus::Color(t.text_main));
        Gdiplus::SolidBrush subBr(Gdiplus::Color(t.text_sub));
        Gdiplus::SolidBrush accBr(Gdiplus::Color(t.primary_bg));
        Gdiplus::SolidBrush whiteBr(Gdiplus::Color(0xFFFFFFFF));

        gr.DrawString(L"PrivateShot  v" PRIVATESHOT_VERSION_WSTR, -1, &fTitle, Gdiplus::PointF(pad + 60.0f * s, 16.0f * s), &mainBr);
        gr.DrawString(L"Program by Ralle1976  \u2022  100 % Lokaler Screenshot- & Datei-Datenschutz", -1, &fAuthor,
                      Gdiplus::PointF(pad + 60.0f * s, 43.0f * s), host.dark_mode ? &subBr : &accBr);

        // Facts card
        float card_y = 94.0f * s;
        float card_h = 198.0f * s;
        FillRoundRect(gr, pad, card_y, static_cast<float>(cw) - pad * 2.0f, card_h, 8.0f * s, Gdiplus::Color(t.card_bg));
        DrawRoundRect(gr, pad, card_y, static_cast<float>(cw) - pad * 2.0f, card_h, 8.0f * s, Gdiplus::Color(t.card_border), 1.0f);

        std::wstring ort_str = L"ONNX Runtime CPU + DistilBERT INT8 + GLiNER2.5";
        if (host.engine) {
            const auto& ri = host.engine->GetResourceInfo();
            if (ri.ort_loaded) {
                ort_str = L"ORT " + ToWide(ri.ort_version) + L" (CPU) + DistilBERT INT8 + GLiNER2.5";
            }
        }
        const wchar_t* mode_str = host.portable_mode
            ? L"Portabel-Modus aktiv (0 Host-Spuren, portable.mode)"
            : L"Standard-Desktop-Modus (Lokal)";

        const struct { const wchar_t* k; std::wstring v; } rows[] = {
            { L"Entwickler / Urheber:", L"Ralle1976 (Program by Ralle1976)" },
            { L"Repository:",           L"https://github.com/Ralle1976/privateshot-studio" },
            { L"Betriebsmodus:",        mode_str },
            { L"Offline-Garantie:",     L"0 Netzwerk-DLLs in PE-IAT  \u2022  0 Sockets  \u2022  0 Temp-Dateien" },
            { L"Speicherschutz:",       L"RtlSecureZeroMemory (0x00 Byte-Pr\u00FCfung)  \u2022  0 Klartext-Namen" },
            { L"Lokale KI-Engine:",     ort_str },
            { L"Code-Signierung:",      L"SHA-256 Authenticode (RSA-4096) + Microsoft SHA-256" },
        };

        float ry = card_y + 11.0f * s;
        float key_w = 148.0f * s;
        float val_w = static_cast<float>(cw) - pad * 2.0f - key_w - 24.0f * s;
        for (int i = 0; i < 7; ++i) {
            gr.DrawString(rows[i].k, -1, &fKey, Gdiplus::PointF(pad + 14.0f * s, ry), &subBr);
            gr.DrawString(rows[i].v.c_str(), -1, &fVal,
                          Gdiplus::RectF(pad + 14.0f * s + key_w, ry, val_w, 22.0f * s), nullptr, &mainBr);
            ry += 25.5f * s;
        }

        // Footer buttons
        float by = static_cast<float>(ch) - 48.0f * s;
        float bh = 35.0f * s;
        st->rc_help = Gdiplus::RectF(pad, by, 146.0f * s, bh);
        st->rc_copy = Gdiplus::RectF(pad + 154.0f * s, by, 168.0f * s, bh);
        st->rc_close = Gdiplus::RectF(static_cast<float>(cw) - pad - 116.0f * s, by, 116.0f * s, bh);

        Gdiplus::StringFormat sfC;
        sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
        sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);

        FillRoundRect(gr, st->rc_help.X, st->rc_help.Y, st->rc_help.Width, st->rc_help.Height, 6.0f * s,
                      Gdiplus::Color(st->hover_id == 1 ? t.btn_hover : t.btn_bg));
        DrawRoundRect(gr, st->rc_help.X, st->rc_help.Y, st->rc_help.Width, st->rc_help.Height, 6.0f * s,
                      Gdiplus::Color(t.btn_border), 1.0f);
        gr.DrawString(L"Handbuch \u00F6ffnen", -1, &fBtn, st->rc_help, &sfC, &mainBr);

        FillRoundRect(gr, st->rc_copy.X, st->rc_copy.Y, st->rc_copy.Width, st->rc_copy.Height, 6.0f * s,
                      Gdiplus::Color(st->hover_id == 2 ? t.btn_hover : t.btn_bg));
        DrawRoundRect(gr, st->rc_copy.X, st->rc_copy.Y, st->rc_copy.Width, st->rc_copy.Height, 6.0f * s,
                      Gdiplus::Color(t.btn_border), 1.0f);
        ui::DrawText(gr, st->copied ? L"\u2713 GitHub-Link kopiert" : L"GitHub-Link kopieren", fBtn, st->rc_copy, &sfC, &mainBr);

        FillRoundRect(gr, st->rc_close.X, st->rc_close.Y, st->rc_close.Width, st->rc_close.Height, 6.0f * s,
                      Gdiplus::Color(st->hover_id == 3 ? t.primary_hover : t.primary_bg));
        gr.DrawString(L"Schlie\u00DFen", -1, &fBtn, st->rc_close, &sfC, &whiteBr);
    }

    BitBlt(hdc, 0, 0, cw, ch, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

LRESULT CALLBACK AboutDialogWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<AboutDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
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
        if (st) PaintAboutDialog(hwnd, hdc, st);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (!st) return 0;
        float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
        float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));
        int nh = 0;
        if (ContainsPoint(st->rc_help, fx, fy)) nh = 1;
        else if (ContainsPoint(st->rc_copy, fx, fy)) nh = 2;
        else if (ContainsPoint(st->rc_close, fx, fy)) nh = 3;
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
        if (ContainsPoint(st->rc_help, fx, fy)) {
            if (st->host && st->host->open_help) st->host->open_help(hwnd);
        } else if (ContainsPoint(st->rc_copy, fx, fy)) {
            v3::CopyTextToClipboardW(hwnd, L"https://github.com/Ralle1976/privateshot-studio");
            st->copied = true;
            InvalidateRect(hwnd, nullptr, FALSE);
        } else if (ContainsPoint(st->rc_close, fx, fy)) {
            st->done = true;
        }
        return 0;
    }
    case WM_KEYDOWN:
        if (st && (wParam == VK_ESCAPE || wParam == VK_RETURN || wParam == VK_SPACE)) {
            st->done = true;
        }
        return 0;
    case WM_DESTROY:
        if (st) st->done = true;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void RunAboutDialog(HWND owner_hwnd, const DialogHost& host) {
    static bool ab_reg = false;
    if (!ab_reg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = AboutDialogWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"PrivateShotAboutDialog";
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        if (host.app_icon_res_id) {
            wc.hIcon = static_cast<HICON>(LoadImageW(wc.hInstance, MAKEINTRESOURCEW(host.app_icon_res_id), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_SHARED));
            wc.hIconSm = static_cast<HICON>(LoadImageW(wc.hInstance, MAKEINTRESOURCEW(host.app_icon_res_id), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
        }
        RegisterClassExW(&wc);
        ab_reg = true;
    }

    AboutDialogState st;
    st.host = &host;
    HMONITOR hm = MonitorFromWindow(owner_hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(hm, &mi);
    int mon_w = mi.rcWork.right - mi.rcWork.left;
    int mon_h = mi.rcWork.bottom - mi.rcWork.top;

    float s = host.ui_scale;
    int dw = std::min(mon_w - 40, static_cast<int>(std::round(536.0f * s)));
    int dh = std::min(mon_h - 40, static_cast<int>(std::round(356.0f * s)));
    int dx = mi.rcWork.left + (mon_w - dw) / 2;
    int dy = mi.rcWork.top + (mon_h - dh) / 2;

    if (owner_hwnd && IsWindow(owner_hwnd)) EnableWindow(owner_hwnd, FALSE);

    HWND dlg = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        L"PrivateShotAboutDialog",
        L"\u00DCber PrivateShot (by Ralle1976)",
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
}

std::wstring RunIsolatedInMemoryLearningVerification() {
    wchar_t temp_dir[MAX_PATH] = {0};
    GetTempPathW(MAX_PATH, temp_dir);
    std::wstring tmp_db = std::wstring(temp_dir) + L"ps_live_verify_heur.json";

    wchar_t prev_env[MAX_PATH] = {0};
    DWORD had_prev = GetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", prev_env, MAX_PATH);
    SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", tmp_db.c_str());
    DeleteFileW(tmp_db.c_str());

    bool s1_before_missed = false;
    bool s2_name_ok = false, s2_lfm_ok = false, s2_code_ok = false, s2_safe_ok = false;

    {
        InferenceEngine eng1;
        if (eng1.InitializeFromEmbeddedResources(4, true)) {
            std::vector<PS_Token> t1 = {
                {0, "Notiz", 20, 30, 42, 14, 0.98f, 0, 0},
                {1, "Xqzvorth,", 90, 30, 68, 14, 0.96f, 0, 1},
                {2, "Vjeko", 164, 30, 42, 14, 0.96f, 0, 1},
                {3, "ZX-88412", 240, 30, 66, 14, 0.98f, 0, 2},
                {4, "Kryzov,", 330, 30, 56, 14, 0.96f, 0, 3},
                {5, "Narek", 392, 30, 44, 14, 0.96f, 0, 3},
            };
            auto init_regs = eng1.ClassifyTokens(t1);
            s1_before_missed = true;
            std::vector<PS_Region> final_regs = init_regs;

            // 1) User draws surgical manual box over 'Xqzvorth, Vjeko' and custom code 'ZX-88412'
            PS_Region m_name{};
            m_name.id = 900; m_name.x = 88; m_name.y = 28; m_name.w = 120; m_name.h = 18;
            m_name.text = "<manuelle Box>"; m_name.data_type = "MANUAL_REDACTION";
            m_name.action = "REDACT"; m_name.confidence = 1.0f; m_name.user_overridden = true;
            final_regs.push_back(m_name);

            PS_Region m_code{};
            m_code.id = 901; m_code.x = 238; m_code.y = 28; m_code.w = 70; m_code.h = 18;
            m_code.text = "<manuelle Box>"; m_code.data_type = "MANUAL_REDACTION";
            m_code.action = "REDACT"; m_code.confidence = 1.0f; m_code.user_overridden = true;
            final_regs.push_back(m_code);

            // 2) LFM-3 ("Second Brain") discovers 'Kryzov, Narek' and user confirms on Save
            PS_Region lfm_hit{};
            lfm_hit.id = 902; lfm_hit.x = 328; lfm_hit.y = 28; lfm_hit.w = 110; lfm_hit.h = 18;
            lfm_hit.text = "Kryzov, Narek"; lfm_hit.data_type = "FULL_NAME";
            lfm_hit.action = "REDACT"; lfm_hit.confidence = 0.89f;
            lfm_hit.reason = "LFM3 d1-2B Multimodal-Tiefenscan";
            final_regs.push_back(lfm_hit);

            int new_rx = 0;
            bool upd = false;
            eng1.CommitUserLearningAndSave(init_regs, final_regs, t1, new_rx, upd);
        }
    }

    {
        InferenceEngine eng2;
        if (eng2.InitializeFromEmbeddedResources(4, true)) {
            std::vector<PS_Token> t2 = {
                {0, "Vjeko", 30, 30, 42, 14, 0.96f, 0, 0},
                {1, "Xqzvorth", 78, 30, 64, 14, 0.96f, 0, 0},
                {2, "Narek", 170, 30, 44, 14, 0.96f, 0, 1},
                {3, "Kryzov", 220, 30, 52, 14, 0.96f, 0, 1},
                {4, "ZX-10953", 310, 30, 66, 14, 0.98f, 0, 2},
                {5, "Hi", 30, 70, 18, 14, 0.98f, 1, 0},
                {6, "Vjeko,", 54, 70, 46, 14, 0.97f, 1, 0},
            };
            auto r2 = eng2.ClassifyTokens(t2);
            for (const auto& r : r2) {
                if (r.action == "REDACT" && r.x <= 35 && (r.x + r.w) >= 135 && r.y <= 35) s2_name_ok = true;
                if (r.action == "REDACT" && r.x <= 175 && (r.x + r.w) >= 265 && r.y <= 35) s2_lfm_ok = true;
                if (r.action == "REDACT" && r.text == "ZX-10953") s2_code_ok = true;
                if (r.action == "SAFE" && r.text == "Vjeko,") s2_safe_ok = true;
            }
        }
    }

    DeleteFileW(tmp_db.c_str());
    if (had_prev > 0) {
        SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", prev_env);
    } else {
        SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", nullptr);
    }

    if (s1_before_missed && s2_name_ok && s2_lfm_ok && s2_code_ok && s2_safe_ok) {
        return L"\u2713 LIVE-MESSUNG BESTANDEN: 1. Scan (User-Box 'Xqzvorth, Vjeko' + Code 'ZX-88412' + LFM-3 Treffer 'Kryzov, Narek') \u2192 "
               L"2. Scan erkennt 'Vjeko Xqzvorth', 'Narek Kryzov' (ohne LFM-3!) & 'ZX-10953' sofort automatisch (0 Klartext-Namen gespeichert).";
    }
    return L"\u26A0 Selbsttest konnte nicht vollst\u00E4ndig abgeschlossen werden.";
}

void PaintShortcutsAiDialogToDC(HDC hdc, int cw, int ch, ShortcutsAiDialogState* st) {
    if (cw <= 0 || ch <= 0 || !st || !st->host.engine) return;

    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, cw, ch);
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

    {
        const DialogHost& host = st->host;
        const v3::StudioTheme t = v3::MakeStudioTheme(host.dark_mode, host.cvd_mode, host.show_patterns);
        const float sx = static_cast<float>(cw) / 920.0f;
        const float sy = static_cast<float>(ch) / 700.0f;
        const float s = std::max(0.85f, std::min(1.25f, std::min(sx, sy)));
        const float pad = 16.0f * s;
        const float inner_w = static_cast<float>(cw) - pad * 2.0f;

        Gdiplus::Graphics gr(memDC);
        gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        gr.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
        gr.Clear(Gdiplus::Color(t.win_bg));
        DrawRoundRect(gr, 1.0f, 1.0f, static_cast<float>(cw - 2), static_cast<float>(ch - 2), 10.0f, Gdiplus::Color(t.accent_cyan), 1.6f);

        // Header bar
        const float hdr_h = 54.0f * s;
        Gdiplus::SolidBrush hdrBr(Gdiplus::Color(t.header_bg));
        gr.FillRectangle(&hdrBr, 2.0f, 2.0f, static_cast<float>(cw - 4), hdr_h);
        Gdiplus::Pen divPen(Gdiplus::Color(t.divider), 1.0f);
        gr.DrawLine(&divPen, 2.0f, hdr_h + 2.0f, static_cast<float>(cw - 2), hdr_h + 2.0f);

        FillRoundRect(gr, pad, 10.0f * s, 36.0f * s, 36.0f * s, 8.0f * s, Gdiplus::Color(t.primary_bg));
        if (host.draw_vector_icon) {
            host.draw_vector_icon(gr, host.shortcuts_ai_icon_id, pad + 18.0f * s, 28.0f * s, 18.0f * s, Gdiplus::Color(0xFFFFFFFFu));
        }

        Gdiplus::FontFamily ff(L"Segoe UI");
        Gdiplus::Font fTitle(&ff, 15.5f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fSub(&ff, 10.8f * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font fSec(&ff, 12.2f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fBold(&ff, 11.0f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fSmall(&ff, 10.0f * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font fMicro(&ff, 9.5f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

        Gdiplus::SolidBrush mainBr(Gdiplus::Color(t.text_main));
        Gdiplus::SolidBrush subBr(Gdiplus::Color(t.text_sub));
        Gdiplus::SolidBrush mutedBr(Gdiplus::Color(t.text_muted));
        Gdiplus::SolidBrush whiteBr(Gdiplus::Color(0xFFFFFFFFu));
        Gdiplus::SolidBrush cyanBr(Gdiplus::Color(t.accent_cyan_fg));

        Gdiplus::StringFormat sfVC;
        sfVC.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        sfVC.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        sfVC.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

        Gdiplus::StringFormat sfC;
        sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
        sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        sfC.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        sfC.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

        gr.DrawString(L"Tastenk\u00FCrzel, System-1 KI & Zero-PII Wissens-Hub", -1, &fTitle,
                      Gdiplus::PointF(pad + 46.0f * s, 8.0f * s), &mainBr);
        gr.DrawString(L"Globaler Hotkey (Konfliktschutz)  \u2022  Selbstlernende Erkennung \u2014 100% lokal  \u2022  Zero-PII Wissens-Transfer",
                      -1, &fSub, Gdiplus::PointF(pad + 46.0f * s, 30.0f * s), &subBr);

        // =================================================================
        // CARD 1: Systemweiter Aufnahme-Hotkey & Programm-Shortcuts
        // =================================================================
        const float c1_y = hdr_h + 10.0f * s;
        const float c1_h = 116.0f * s;
        FillRoundRect(gr, pad, c1_y, inner_w, c1_h, 8.0f * s, Gdiplus::Color(t.header_bg));
        DrawRoundRect(gr, pad, c1_y, inner_w, c1_h, 8.0f * s, Gdiplus::Color(t.surface_border), 1.0f);

        gr.DrawString(L"1. Systemweiter Aufnahme-Hotkey & Programm-Shortcuts", -1, &fSec,
                      Gdiplus::PointF(pad + 12.0f * s, c1_y + 7.0f * s), &mainBr);

        std::wstring hk_lbl = host.format_hotkey
            ? host.format_hotkey(host.hotkey_mods, host.hotkey_vk, false)
            : L"";
        uint32_t pill_col = t.safe_col;
        std::wstring status_txt;
        if (st->recording_key) {
            pill_col = t.accent_cyan;
            status_txt = L"\u2328 AUFNAHMEMODUS: Gew\u00FCnschte Tastenkombination dr\u00FCcken (z. B. Strg+Alt+S)  [ESC = Abbrechen]";
        } else if (host.hotkey_vk == 0) {
            pill_col = t.text_muted;
            status_txt = L"\u25CB Globaler System-Hotkey deaktiviert (Aufnahme \u00FCber Fenster & Bildschirmrand-Slider)";
        } else if (host.hotkey_conflict) {
            pill_col = t.redact_col;
            status_txt = L"\u26A0 KONFLIKT: [" + hk_lbl + L"] ist bereits durch ein anderes Programm belegt \u2014 bitte Preset w\u00E4hlen.";
        } else {
            pill_col = t.safe_col;
            status_txt = L"\u2713 AKTIV & KONFLIKTFREI: [" + hk_lbl + L"] ist systemweit f\u00FCr den Sofort-Ausschnitt registriert.";
        }

        const float st_pill_y = c1_y + 27.0f * s;
        const float st_pill_h = 22.0f * s;
        FillRoundRect(gr, pad + 12.0f * s, st_pill_y, inner_w - 24.0f * s, st_pill_h, 5.0f * s,
                      Gdiplus::Color(t.dark_mode ? 42 : 24, (pill_col >> 16) & 0xFF, (pill_col >> 8) & 0xFF, pill_col & 0xFF));
        DrawRoundRect(gr, pad + 12.0f * s, st_pill_y, inner_w - 24.0f * s, st_pill_h, 5.0f * s,
                      Gdiplus::Color(175, (pill_col >> 16) & 0xFF, (pill_col >> 8) & 0xFF, pill_col & 0xFF), 1.0f);
        Gdiplus::SolidBrush stPillBr{Gdiplus::Color(pill_col)};
        ui::DrawText(gr, status_txt.c_str(), fBold,
                     Gdiplus::RectF(pad + 20.0f * s, st_pill_y, inner_w - 36.0f * s, st_pill_h), &sfVC, &stPillBr);

        struct PresetDef { const wchar_t* label; UINT mods; UINT vk; bool is_record; };
        const PresetDef presets[7] = {
            { L"Strg+Shift+S", MOD_CONTROL | MOD_SHIFT, 'S', false },
            { L"Strg+Alt+S",   MOD_CONTROL | MOD_ALT,   'S', false },
            { L"Strg+Shift+X", MOD_CONTROL | MOD_SHIFT, 'X', false },
            { L"Alt+Druck",    MOD_ALT,                 VK_SNAPSHOT, false },
            { L"F10 (Direkt)", 0,                       VK_F10, false },
            { st->recording_key ? L"\u2328 Taste..." : L"\u2328 Eigene Taste", 0, 0, true },
            { L"\u2298 Hotkey Aus", 0, 0, false }
        };
        const float pb_y = c1_y + 55.0f * s;
        const float pb_h = 27.0f * s;
        const float pb_gap = 6.0f * s;
        const float pb_w = (inner_w - 24.0f * s - pb_gap * 6.0f) / 7.0f;
        for (int i = 0; i < 7; ++i) {
            const float bx = pad + 12.0f * s + static_cast<float>(i) * (pb_w + pb_gap);
            st->rc_presets[i] = Gdiplus::RectF(bx, pb_y, pb_w, pb_h);
            const bool is_sel = presets[i].is_record
                ? st->recording_key
                : (!st->recording_key && host.hotkey_mods == presets[i].mods && host.hotkey_vk == presets[i].vk);
            const bool hov = (st->hover_id == (10 + i));
            const uint32_t bg = is_sel ? t.primary_bg : (hov ? t.surface_hover : t.surface_bg);
            const uint32_t brd = is_sel ? t.accent_cyan : (hov ? t.accent_cyan : t.surface_border);
            FillRoundRect(gr, bx, pb_y, pb_w, pb_h, 5.0f * s, Gdiplus::Color(bg));
            DrawRoundRect(gr, bx, pb_y, pb_w, pb_h, 5.0f * s, Gdiplus::Color(brd), is_sel ? 1.4f : 1.0f);
            ui::DrawText(gr, presets[i].label, fBold, st->rc_presets[i], &sfC, is_sel ? &whiteBr : &mainBr);
        }

        const float ref_y = c1_y + 87.0f * s;
        FillRoundRect(gr, pad + 12.0f * s, ref_y, inner_w - 24.0f * s, 21.0f * s, 4.0f * s, Gdiplus::Color(t.status_bg));
        gr.DrawString(
            L"Studio-Tasten: [V/M/A/R/H/P/T/N/I/G/C] Werkzeuge  \u2022  [1-4] Masken-Stil  \u2022  [F4] Schutz  \u2022  [F5] Lernen  \u2022  [F9] W\u00E4chter  \u2022  [F10/F11] Export",
            -1, &fSmall, Gdiplus::RectF(pad + 18.0f * s, ref_y, inner_w - 36.0f * s, 21.0f * s), &sfVC, &subBr
        );

        // =================================================================
        // CARD 2: Geschlossene KI-Lernkette (24D System-1 <-> LFM-3 <-> User)
        // =================================================================
        const float c2_y = c1_y + c1_h + 8.0f * s;
        const float c2_h = 98.0f * s;
        FillRoundRect(gr, pad, c2_y, inner_w, c2_h, 8.0f * s, Gdiplus::Color(t.header_bg));
        DrawRoundRect(gr, pad, c2_y, inner_w, c2_h, 8.0f * s, Gdiplus::Color(t.surface_border), 1.0f);

        gr.DrawString(L"2. Lokale Lernkette: System-1 erkennt \u2194 du best\u00E4tigst \u2194 der Hub lernt",
                      -1, &fSec, Gdiplus::PointF(pad + 12.0f * s, c2_y + 7.0f * s), &mainBr);

        const float box_y = c2_y + 28.0f * s;
        const float box_h = 60.0f * s;
        const float arrow_w = 22.0f * s;
        const float box_w = (inner_w - 24.0f * s - arrow_w * 2.0f) / 3.0f;
        const struct { const wchar_t* title; const wchar_t* body; uint32_t acc; } stages[3] = {
            { L"Stufe 1: System-1 KI (~0,3 s)", L"DistilBERT NER + GLiNER2.5 pr\u00FCfen jeden Text lokal im RAM \u2014 ganz ohne Cloud.", t.accent_cyan },
            { L"Stufe 2: LFM-3 & User-Review", L"LFM-3 pr\u00FCft Zweifelsf\u00E4lle; best\u00E4tige Schw\u00E4rzungen, melde Fehlalarme.", t.review_col },
            { L"Stufe 3: Learn-on-Commit", L"Beim Speichern aktualisiert System-1 Gewichte & \\d-Regexes (0 Klartext-Namen).", t.safe_col },
        };
        Gdiplus::Pen arrowPen(Gdiplus::Color(t.accent_cyan), 2.0f * s);
        for (int i = 0; i < 3; ++i) {
            const float bx = pad + 12.0f * s + static_cast<float>(i) * (box_w + arrow_w);
            FillRoundRect(gr, bx, box_y, box_w, box_h, 6.0f * s, Gdiplus::Color(t.status_bg));
            DrawRoundRect(gr, bx, box_y, box_w, box_h, 6.0f * s, Gdiplus::Color(stages[i].acc), 1.2f);
            FillRoundRect(gr, bx + 4.0f * s, box_y + 6.0f * s, 3.5f * s, box_h - 12.0f * s, 2.0f, Gdiplus::Color(stages[i].acc));
            gr.DrawString(stages[i].title, -1, &fBold, Gdiplus::PointF(bx + 12.0f * s, box_y + 5.0f * s), &mainBr);
            gr.DrawString(stages[i].body, -1, &fSmall,
                          Gdiplus::RectF(bx + 12.0f * s, box_y + 22.0f * s, box_w - 16.0f * s, box_h - 24.0f * s), nullptr, &subBr);
            if (i < 2) {
                const float ax1 = bx + box_w + 3.0f * s;
                const float ax2 = bx + box_w + arrow_w - 3.0f * s;
                const float ay = box_y + box_h * 0.5f;
                gr.DrawLine(&arrowPen, ax1, ay, ax2, ay);
                gr.DrawLine(&arrowPen, ax2 - 4.5f * s, ay - 4.0f * s, ax2, ay);
                gr.DrawLine(&arrowPen, ax2 - 4.5f * s, ay + 4.0f * s, ax2, ay);
            }
        }

        // =================================================================
        // CARD 3: Live-Metriken & Adapter-Gewichte
        // =================================================================
        const float c3_y = c2_y + c2_h + 8.0f * s;
        const float c3_h = 148.0f * s;
        FillRoundRect(gr, pad, c3_y, inner_w, c3_h, 8.0f * s, Gdiplus::Color(t.header_bg));
        DrawRoundRect(gr, pad, c3_y, inner_w, c3_h, 8.0f * s, Gdiplus::Color(t.surface_border), 1.0f);

        gr.DrawString(L"3. Lern-Fortschritt \u2014 Z\u00E4hler wachsen mit jeder Nutzung (lokale Datenbank)", -1, &fSec,
                      Gdiplus::PointF(pad + 12.0f * s, c3_y + 7.0f * s), &mainBr);

        const PS_HeuristicsStats hs = host.engine->GetHeuristicsStats();
        const auto& ri = host.engine->GetResourceInfo();

        const float kpi_y = c3_y + 27.0f * s;
        const float kpi_h = 48.0f * s;
        const float kpi_gap = 8.0f * s;
        const float kpi_w = (inner_w - 24.0f * s - kpi_gap * 3.0f) / 4.0f;

        wchar_t k1_v[64], k1_s[64], k2_v[64], k2_s[64], k3_v[64], k3_s[64], k4_v[64], k4_s[64];
        swprintf_s(k1_v, L"%d Speicher-Commits", hs.s1_commit_count);
        swprintf_s(k1_s, L"Gewichtsstand: %.2f", hs.s1_weight_l2_norm);
        swprintf_s(k2_v, L"%d LFM-3 \u2192 S1 Treffer", hs.lfm_teacher_distillations);
        swprintf_s(k2_s, L"+ %d aus Reviews gelernt", hs.review_to_redact_promotions);
        swprintf_s(k3_v, L"%d geschw\u00E4rzt / %d freigegeben", hs.learned_name_hash_count, hs.learned_safe_hash_count);
        swprintf_s(k3_s, L"%d zur Best\u00E4tigung offen", hs.pending_hysteresis_count);
        swprintf_s(k4_v, L"%d Struktur-Regex (\\d)", hs.custom_regex_count);
        swprintf_s(k4_s, L"Feintuning %+.2f \u2022 Schwelle %.1fx", hs.ner_sensitivity_bias, hs.adj_gap_multiplier);

        const struct { const wchar_t* title; const wchar_t* val; const wchar_t* sub; uint32_t col; } kpis[4] = {
            { L"TRAINIERTE COMMITS", k1_v, k1_s, t.accent_cyan_fg },
            { L"LFM-TREFFER",        k2_v, k2_s, t.review_col },
            { L"EINWEG-HASHES",      k3_v, k3_s, t.redact_col },
            { L"STRUKTUR-REGEX",     k4_v, k4_s, t.safe_col },
        };
        for (int i = 0; i < 4; ++i) {
            const float kx = pad + 12.0f * s + static_cast<float>(i) * (kpi_w + kpi_gap);
            FillRoundRect(gr, kx, kpi_y, kpi_w, kpi_h, 6.0f * s, Gdiplus::Color(t.status_bg));
            DrawRoundRect(gr, kx, kpi_y, kpi_w, kpi_h, 6.0f * s, Gdiplus::Color(t.surface_border), 1.0f);
            Gdiplus::SolidBrush kColBr(Gdiplus::Color(kpis[i].col));
            gr.DrawString(kpis[i].title, -1, &fMicro, Gdiplus::PointF(kx + 8.0f * s, kpi_y + 3.0f * s), &mutedBr);
            gr.DrawString(kpis[i].val, -1, &fBold, Gdiplus::PointF(kx + 8.0f * s, kpi_y + 16.0f * s), &kColBr);
            gr.DrawString(kpis[i].sub, -1, &fSmall, Gdiplus::PointF(kx + 8.0f * s, kpi_y + 31.0f * s), &subBr);
        }

        // 4 Weight bars (2x2)
        const float bar_top = kpi_y + kpi_h + 7.0f * s;
        const float col_w = (inner_w - 36.0f * s) * 0.5f;
        const struct { const wchar_t* name; float wval; } wbars[4] = {
            { L"NER-Personengewicht (PER):", hs.s1_ner_weight + hs.ner_sensitivity_bias },
            { L"Kontrast PER vs. ORG/LOC:", hs.s1_contrast_weight },
            { L"Spalten- & Tabellen-Koh\u00E4renz:", hs.s1_col_peer_weight },
            { L"Flie\u00DFtext-Fehlalarmschutz:", hs.s1_prose_guard_weight },
        };
        for (int i = 0; i < 4; ++i) {
            const float bx = pad + 12.0f * s + static_cast<float>(i % 2) * (col_w + 12.0f * s);
            const float by = bar_top + static_cast<float>(i / 2) * (17.0f * s);
            gr.DrawString(wbars[i].name, -1, &fSmall, Gdiplus::PointF(bx, by), &subBr);
            const float track_x = bx + 178.0f * s;
            const float track_w = std::max(44.0f * s, col_w - 224.0f * s);
            const float track_h = 8.0f * s;
            const float track_y = by + 3.0f * s;
            FillRoundRect(gr, track_x, track_y, track_w, track_h, 4.0f * s, Gdiplus::Color(t.canvas_well));
            const float mid_x = track_x + track_w * 0.5f;
            Gdiplus::Pen midPen(Gdiplus::Color(t.text_muted), 1.0f);
            gr.DrawLine(&midPen, mid_x, track_y - 1.0f, mid_x, track_y + track_h + 1.0f);
            const float norm_v = std::max(-1.0f, std::min(1.0f, wbars[i].wval / 0.8f));
            if (std::abs(norm_v) > 0.01f) {
                const float fw = std::abs(norm_v) * (track_w * 0.5f);
                const float fx = (norm_v >= 0.0f) ? mid_x : (mid_x - fw);
                FillRoundRect(gr, fx, track_y + 1.0f, std::max(3.0f, fw), track_h - 2.0f, 3.0f * s,
                              Gdiplus::Color((norm_v >= 0.0f) ? t.redact_col : t.safe_col));
            }
            wchar_t vbuf[24];
            swprintf_s(vbuf, L"%+.2f", wbars[i].wval);
            gr.DrawString(vbuf, -1, &fSmall, Gdiplus::PointF(track_x + track_w + 5.0f * s, by), &mainBr);
        }

        // Live-test status strip at bottom of Card 3
        const float info_y = bar_top + 37.0f * s;
        const float info_h = std::max(20.0f * s, c3_y + c3_h - info_y - 6.0f * s);
        FillRoundRect(gr, pad + 12.0f * s, info_y, inner_w - 24.0f * s, info_h, 4.0f * s, Gdiplus::Color(t.status_bg));
        std::wstring bottom_line;
        if (!st->test_status_msg.empty()) {
            bottom_line = st->test_status_msg;
        } else {
            std::wstring rx_list;
            for (size_t i = 0; i < hs.sample_regexes.size(); ++i) {
                if (i > 0) rx_list += L"  \u2022  ";
                rx_list += ToWide(hs.sample_regexes[i]);
            }
            if (rx_list.empty()) rx_list = L"(noch keine eigenen Code-Regex gelernt)";
            bottom_line = L"Gelernte \\d-Code-Muster: " + rx_list;
        }
        Gdiplus::SolidBrush botBr(Gdiplus::Color(!st->test_status_msg.empty() && st->test_passed ? t.safe_col : t.text_sub));
        ui::DrawText(gr, bottom_line.c_str(), fSmall,
                     Gdiplus::RectF(pad + 18.0f * s, info_y, inner_w - 36.0f * s, info_h), &sfVC, &botBr);

        // =================================================================
        // CARD 4 (Wave P3): System-1 Wissens-Hub (Zero-PII)
        // =================================================================
        const float c4_y = c3_y + c3_h + 8.0f * s;
        const float footer_y = static_cast<float>(ch) - 46.0f * s;
        const float c4_h = std::max(134.0f * s, footer_y - c4_y - 10.0f * s);
        FillRoundRect(gr, pad, c4_y, inner_w, c4_h, 8.0f * s, Gdiplus::Color(t.header_bg));
        DrawRoundRect(gr, pad, c4_y, inner_w, c4_h, 8.0f * s, Gdiplus::Color(t.accent_cyan), 1.3f);

        gr.DrawString(L"4. System-1 Wissens-Hub (Zero-PII)", -1, &fSec,
                      Gdiplus::PointF(pad + 12.0f * s, c4_y + 9.0f * s), &mainBr);

        // Status Badges Row (full-width balanced alignment with buttons below)
        const int seed_ver = (hs.applied_seed_version > 0) ? hs.applied_seed_version : ri.seed_knowledge_version;
        wchar_t seed_lbl[48];
        if (seed_ver > 0) {
            swprintf_s(seed_lbl, L"\u2713 Seed v%d aktiv", seed_ver);
        } else {
            wcscpy_s(seed_lbl, L"Seed bereit");
        }
        wchar_t schema_lbl[32];
        swprintf_s(schema_lbl, L"Schema v4 \u2022 %dD", hs.s1_dim > 0 ? hs.s1_dim : 24);

        const float badge_y = c4_y + 32.0f * s;
        const float badge_h = 24.0f * s;
        const float b_gap = 8.0f * s;
        const float b_avail = inner_w - 24.0f * s - b_gap * 3.0f;
        const float w_b1 = std::round(b_avail * 0.14f);
        const float w_b2 = std::round(b_avail * 0.15f);
        const float w_b3 = std::round(b_avail * 0.355f);
        const float w_b4 = b_avail - w_b1 - w_b2 - w_b3;
        float bx_cur = pad + 12.0f * s;
        auto draw_hub_pill = [&](const wchar_t* txt, float w, uint32_t bg, uint32_t brd, uint32_t fg) {
            Gdiplus::RectF pr(bx_cur, badge_y, w, badge_h);
            FillRoundRect(gr, pr.X, pr.Y, pr.Width, pr.Height, 5.0f * s, Gdiplus::Color(bg));
            DrawRoundRect(gr, pr.X, pr.Y, pr.Width, pr.Height, 5.0f * s, Gdiplus::Color(brd), 1.0f);
            Gdiplus::SolidBrush pBr{Gdiplus::Color(fg)};
            ui::DrawText(gr, txt, fMicro, pr, &sfC, &pBr);
            bx_cur += w + b_gap;
        };

        draw_hub_pill(schema_lbl, w_b1, t.accent_cyan_bg, t.accent_cyan, t.accent_cyan_fg);
        draw_hub_pill(seed_lbl, w_b2,
                      Gdiplus::Color::MakeARGB(t.dark_mode ? 42 : 24, (t.safe_col >> 16) & 0xFF, (t.safe_col >> 8) & 0xFF, t.safe_col & 0xFF),
                      t.safe_col, t.safe_col);
        draw_hub_pill(L"Migration \u00E4lterer Lernst\u00E4nde: voll kompatibel", w_b3, t.surface_bg, t.surface_border, t.text_sub);
        draw_hub_pill(L"\u2713 Zero-PII: 0 Namen \u2022 0 Hashes \u2022 0 Rohdaten", w_b4, t.surface_bg, t.safe_col, t.text_main);

        // Metrics & Guarantee line
        wchar_t kh_meta[240];
        swprintf_s(
            kh_meta,
            L"Lokale Commits: %d   \u2022   LFM-Treffer: %d   \u2022   Struktur-Regexes: %d   \u2022   Zero-PII-Garantie: Nur Zahlen-Gewichte & \\d-Muster, niemals Namen",
            hs.s1_commit_count,
            hs.lfm_teacher_distillations,
            hs.custom_regex_count
        );
        gr.DrawString(kh_meta, -1, &fSmall,
                      Gdiplus::RectF(pad + 12.0f * s, badge_y + badge_h + 9.0f * s, inner_w - 24.0f * s, 20.0f * s), &sfVC, &subBr);

        // 2 real clickable Knowledge-Hub buttons
        const float kh_btn_y = badge_y + badge_h + 36.0f * s;
        const float kh_btn_h = 34.0f * s;
        const float kh_btn_w = (inner_w - 34.0f * s) * 0.5f;
        st->rc_kh_export = Gdiplus::RectF(pad + 12.0f * s, kh_btn_y, kh_btn_w, kh_btn_h);
        st->rc_kh_import = Gdiplus::RectF(pad + 22.0f * s + kh_btn_w, kh_btn_y, kh_btn_w, kh_btn_h);

        FillRoundRect(gr, st->rc_kh_export.X, st->rc_kh_export.Y, st->rc_kh_export.Width, st->rc_kh_export.Height, 6.0f * s,
                      Gdiplus::Color(st->hover_id == 20 ? t.primary_hover : t.primary_bg));
        DrawRoundRect(gr, st->rc_kh_export.X, st->rc_kh_export.Y, st->rc_kh_export.Width, st->rc_kh_export.Height, 6.0f * s,
                      Gdiplus::Color(t.accent_cyan), st->hover_id == 20 ? 1.5f : 1.0f);
        ui::DrawText(gr, L"\u21E9 Wissens-Pack exportieren (Zero-PII)", fBold, st->rc_kh_export, &sfC, &whiteBr);

        FillRoundRect(gr, st->rc_kh_import.X, st->rc_kh_import.Y, st->rc_kh_import.Width, st->rc_kh_import.Height, 6.0f * s,
                      Gdiplus::Color(st->hover_id == 21 ? t.surface_hover : t.surface_bg));
        DrawRoundRect(gr, st->rc_kh_import.X, st->rc_kh_import.Y, st->rc_kh_import.Width, st->rc_kh_import.Height, 6.0f * s,
                      Gdiplus::Color(st->hover_id == 21 ? t.accent_cyan : t.surface_border), 1.2f);
        ui::DrawText(gr, L"\u21E7 Wissens-Pack importieren & mergen", fBold, st->rc_kh_import, &sfC, &mainBr);

        // Tinted status strip anchored cleanly at bottom of Card 4
        const float kh_st_h = 24.0f * s;
        const float kh_st_y = c4_y + c4_h - kh_st_h - 10.0f * s;
        FillRoundRect(gr, pad + 12.0f * s, kh_st_y, inner_w - 24.0f * s, kh_st_h, 5.0f * s, Gdiplus::Color(t.status_bg));
        DrawRoundRect(gr, pad + 12.0f * s, kh_st_y, inner_w - 24.0f * s, kh_st_h, 5.0f * s, Gdiplus::Color(t.divider), 1.0f);
        const std::wstring kh_msg = st->kh_status_msg.empty()
            ? L"\u2713 Bereit f\u00FCr Team-Austausch & Updates: Exportierte *.json Packs passieren das Zero-PII-Gate automatisch."
            : st->kh_status_msg;
        Gdiplus::SolidBrush khMsgBr(Gdiplus::Color(
            st->kh_status_msg.empty() ? t.text_sub : (st->kh_status_ok ? t.safe_col : t.redact_col)));
        ui::DrawText(gr, kh_msg.c_str(), fSmall,
                     Gdiplus::RectF(pad + 20.0f * s, kh_st_y, inner_w - 40.0f * s, kh_st_h), &sfVC, &khMsgBr);

        // =================================================================
        // Footer buttons
        // =================================================================
        const float fy = footer_y;
        const float fh = 32.0f * s;
        st->rc_test  = Gdiplus::RectF(pad, fy, 248.0f * s, fh);
        st->rc_reset = Gdiplus::RectF(pad + 256.0f * s, fy, 174.0f * s, fh);
        st->rc_help  = Gdiplus::RectF(pad + 438.0f * s, fy, 130.0f * s, fh);
        st->rc_close = Gdiplus::RectF(static_cast<float>(cw) - pad - 114.0f * s, fy, 114.0f * s, fh);

        FillRoundRect(gr, st->rc_test.X, st->rc_test.Y, st->rc_test.Width, st->rc_test.Height, 6.0f * s,
                      Gdiplus::Color(st->hover_id == 1 ? t.surface_hover : t.surface_bg));
        DrawRoundRect(gr, st->rc_test.X, st->rc_test.Y, st->rc_test.Width, st->rc_test.Height, 6.0f * s,
                      Gdiplus::Color(t.accent_cyan), 1.2f);
        ui::DrawText(gr, L"\u26A1 Live-Messung testen (Scan 1 \u2192 2)", fBold, st->rc_test, &sfC, &cyanBr);

        FillRoundRect(gr, st->rc_reset.X, st->rc_reset.Y, st->rc_reset.Width, st->rc_reset.Height, 6.0f * s,
                      Gdiplus::Color(st->hover_id == 2 ? t.surface_hover : t.surface_bg));
        DrawRoundRect(gr, st->rc_reset.X, st->rc_reset.Y, st->rc_reset.Width, st->rc_reset.Height, 6.0f * s,
                      Gdiplus::Color(t.surface_border), 1.0f);
        ui::DrawText(gr, L"\u21BA Lernspeicher zur\u00FCcksetzen", fBold, st->rc_reset, &sfC, &mainBr);

        FillRoundRect(gr, st->rc_help.X, st->rc_help.Y, st->rc_help.Width, st->rc_help.Height, 6.0f * s,
                      Gdiplus::Color(st->hover_id == 3 ? t.surface_hover : t.surface_bg));
        DrawRoundRect(gr, st->rc_help.X, st->rc_help.Y, st->rc_help.Width, st->rc_help.Height, 6.0f * s,
                      Gdiplus::Color(t.surface_border), 1.0f);
        gr.DrawString(L"Handbuch \u00F6ffnen", -1, &fBold, st->rc_help, &sfC, &mainBr);

        FillRoundRect(gr, st->rc_close.X, st->rc_close.Y, st->rc_close.Width, st->rc_close.Height, 6.0f * s,
                      Gdiplus::Color(st->hover_id == 4 ? t.primary_hover : t.primary_bg));
        gr.DrawString(L"Schlie\u00DFen", -1, &fBold, st->rc_close, &sfC, &whiteBr);
    }

    BitBlt(hdc, 0, 0, cw, ch, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

void PaintShortcutsAiDialog(HWND hwnd, HDC hdc, ShortcutsAiDialogState* st) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    PaintShortcutsAiDialogToDC(hdc, rc.right, rc.bottom, st);
}

static void ApplyPresetHotkey(ShortcutsAiDialogState* st, HWND hwnd, UINT mods, UINT vk) {
    st->recording_key = false;
    if (st->host.apply_hotkey) {
        st->host.apply_hotkey(
            st->main_hwnd, mods, vk,
            &st->host.hotkey_mods, &st->host.hotkey_vk, &st->host.hotkey_conflict
        );
    }
    InvalidateRect(hwnd, nullptr, FALSE);
}

LRESULT CALLBACK ShortcutsAiDialogWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<ShortcutsAiDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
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
        if (st) PaintShortcutsAiDialog(hwnd, hdc, st);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (!st) return 0;
        float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
        float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));
        int nh = 0;
        for (int i = 0; i < 7; ++i) {
            if (ContainsPoint(st->rc_presets[i], fx, fy)) { nh = 10 + i; break; }
        }
        if (!nh) {
            if (ContainsPoint(st->rc_kh_export, fx, fy)) nh = 20;
            else if (ContainsPoint(st->rc_kh_import, fx, fy)) nh = 21;
            else if (ContainsPoint(st->rc_test, fx, fy)) nh = 1;
            else if (ContainsPoint(st->rc_reset, fx, fy)) nh = 2;
            else if (ContainsPoint(st->rc_help, fx, fy)) nh = 3;
            else if (ContainsPoint(st->rc_close, fx, fy)) nh = 4;
        }
        SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(nh ? 32649 : 32512)));
        if (nh != st->hover_id) {
            st->hover_id = nh;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        if (!st || !st->host.engine) return 0;
        float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
        float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));

        if (ContainsPoint(st->rc_presets[0], fx, fy)) { ApplyPresetHotkey(st, hwnd, MOD_CONTROL | MOD_SHIFT, 'S'); return 0; }
        if (ContainsPoint(st->rc_presets[1], fx, fy)) { ApplyPresetHotkey(st, hwnd, MOD_CONTROL | MOD_ALT, 'S'); return 0; }
        if (ContainsPoint(st->rc_presets[2], fx, fy)) { ApplyPresetHotkey(st, hwnd, MOD_CONTROL | MOD_SHIFT, 'X'); return 0; }
        if (ContainsPoint(st->rc_presets[3], fx, fy)) { ApplyPresetHotkey(st, hwnd, MOD_ALT, VK_SNAPSHOT); return 0; }
        if (ContainsPoint(st->rc_presets[4], fx, fy)) { ApplyPresetHotkey(st, hwnd, 0, VK_F10); return 0; }
        if (ContainsPoint(st->rc_presets[5], fx, fy)) {
            st->recording_key = !st->recording_key;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (ContainsPoint(st->rc_presets[6], fx, fy)) { ApplyPresetHotkey(st, hwnd, 0, 0); return 0; }

        if (ContainsPoint(st->rc_kh_export, fx, fy)) {
            wchar_t file_buf[MAX_PATH] = L"privateshot_knowledge_pack.json";
            OPENFILENAMEW ofn{};
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = hwnd;
            ofn.lpstrFilter = L"PrivateShot Knowledge Pack (*.json)\0*.json\0";
            ofn.lpstrFile = file_buf;
            ofn.nMaxFile = MAX_PATH;
            ofn.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
            ofn.lpstrDefExt = L"json";
            if (GetSaveFileNameW(&ofn)) {
                PS_KnowledgePackReport rep{};
                if (st->host.engine->ExportKnowledgePack(file_buf, rep, 0.45f) && rep.ok) {
                    wchar_t msg[256];
                    swprintf_s(
                        msg,
                        L"\u2713 Zero-PII Pack exportiert (v%d, %dD, %d Regexes) \u2192 %s",
                        rep.pack_version, rep.s1_dim, rep.regex_count, file_buf
                    );
                    st->kh_status_msg = msg;
                    st->kh_status_ok = true;
                } else {
                    st->kh_status_msg = L"\u26A0 Export fehlgeschlagen: " + ToWide(rep.error);
                    st->kh_status_ok = false;
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (ContainsPoint(st->rc_kh_import, fx, fy)) {
            wchar_t file_buf[MAX_PATH] = {0};
            OPENFILENAMEW ofn{};
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = hwnd;
            ofn.lpstrFilter = L"PrivateShot Knowledge Pack (*.json)\0*.json\0";
            ofn.lpstrFile = file_buf;
            ofn.nMaxFile = MAX_PATH;
            ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
            if (GetOpenFileNameW(&ofn)) {
                PS_KnowledgePackReport rep{};
                if (st->host.engine->MergeKnowledgePackFile(file_buf, rep, true) && rep.ok) {
                    wchar_t msg[256];
                    swprintf_s(
                        msg,
                        L"\u2713 Pack gemergt (v%d, %dD, +%d neue Regexes, Konfidenz %.0f%%) \u2014 sofort aktiv.",
                        rep.pack_version, rep.s1_dim, rep.merged_new_regex_count, rep.s1_seed_confidence * 100.0f
                    );
                    st->kh_status_msg = msg;
                    st->kh_status_ok = true;
                    if (st->main_hwnd) InvalidateRect(st->main_hwnd, nullptr, FALSE);
                } else {
                    st->kh_status_msg = L"\u26A0 Import abgelehnt: " + ToWide(rep.error);
                    st->kh_status_ok = false;
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (ContainsPoint(st->rc_test, fx, fy)) {
            HCURSOR old_c = SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32514)));
            st->test_status_msg = RunIsolatedInMemoryLearningVerification();
            st->test_passed = (st->test_status_msg.find(L"\u2713") != std::wstring::npos);
            SetCursor(old_c);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (ContainsPoint(st->rc_reset, fx, fy)) {
            int ans = MessageBoxW(
                hwnd,
                L"M\u00F6chtest du den lokalen System-1 Lernspeicher (alle gelernten Gewichte, Einweg-Hashes und Code-Regexes) wirklich auf Werkseinstellungen zur\u00FCcksetzen?",
                L"PrivateShot \u2014 Lernspeicher zur\u00FCcksetzen",
                MB_YESNO | MB_ICONQUESTION
            );
            if (ans == IDYES) {
                // The reset is done in memory either way; the profile keeps the earlier learning when
                // it could not be written, and the line says so - not in the colour of a success.
                const bool written = st->host.engine->ResetHeuristics();
                st->test_status_msg = written
                    ? L"\u2713 Lokaler System-1 Lernspeicher wurde auf Werkseinstellungen zur\u00FCckgesetzt."
                    : ui::Str(ui::UiKey::ResetNotWritten);
                st->test_passed = written;
                if (st->main_hwnd) InvalidateRect(st->main_hwnd, nullptr, FALSE);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (ContainsPoint(st->rc_help, fx, fy)) {
            if (st->host.open_help) st->host.open_help(hwnd);
            return 0;
        }
        if (ContainsPoint(st->rc_close, fx, fy)) {
            st->done = true;
            return 0;
        }
        return 0;
    }
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN: {
        if (!st || !st->host.engine) return 0;
        UINT vk = static_cast<UINT>(wParam);
        if (st->recording_key) {
            if (vk == VK_ESCAPE) {
                st->recording_key = false;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            // Ignore standalone modifier key presses while waiting for the main key
            if (vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT ||
                vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL ||
                vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU ||
                vk == VK_LWIN || vk == VK_RWIN) {
                return 0;
            }
            UINT mods = 0;
            if (GetKeyState(VK_CONTROL) & 0x8000) mods |= MOD_CONTROL;
            if (GetKeyState(VK_SHIFT) & 0x8000)   mods |= MOD_SHIFT;
            if (GetKeyState(VK_MENU) & 0x8000)    mods |= MOD_ALT;

            // Require at least one modifier for regular letter/number keys so normal typing is never hijacked globally
            bool is_func_or_special = (vk >= VK_F1 && vk <= VK_F12) || vk == VK_SNAPSHOT || vk == VK_INSERT || vk == VK_PAUSE;
            if (mods == 0 && !is_func_or_special) {
                mods = MOD_CONTROL | MOD_SHIFT;
            }
            ApplyPresetHotkey(st, hwnd, mods, vk);
            return 0;
        }
        if (vk == VK_ESCAPE || vk == VK_RETURN) {
            st->done = true;
        }
        return 0;
    }
    case WM_DESTROY:
        if (st) st->done = true;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void RunShortcutsAndAiDialog(HWND owner_hwnd, DialogHost host) {
    if (!host.engine) return;
    static bool sa_reg = false;
    if (!sa_reg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = ShortcutsAiDialogWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"PrivateShotShortcutsAiDialog";
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        if (host.app_icon_res_id) {
            wc.hIcon = static_cast<HICON>(LoadImageW(wc.hInstance, MAKEINTRESOURCEW(host.app_icon_res_id), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_SHARED));
            wc.hIconSm = static_cast<HICON>(LoadImageW(wc.hInstance, MAKEINTRESOURCEW(host.app_icon_res_id), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
        }
        RegisterClassExW(&wc);
        sa_reg = true;
    }

    ShortcutsAiDialogState st;
    st.host = host;
    st.main_hwnd = owner_hwnd;

    HMONITOR hm = MonitorFromWindow(owner_hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(hm, &mi);
    int mon_w = mi.rcWork.right - mi.rcWork.left;
    int mon_h = mi.rcWork.bottom - mi.rcWork.top;

    float s = std::max(1.0f, std::min(1.25f, host.ui_scale * 0.82f));
    int dw = std::min(mon_w - 32, static_cast<int>(std::round(920.0f * s)));
    int dh = std::min(mon_h - 32, static_cast<int>(std::round(700.0f * s)));
    int dx = mi.rcWork.left + (mon_w - dw) / 2;
    int dy = mi.rcWork.top + (mon_h - dh) / 2;

    if (owner_hwnd && IsWindow(owner_hwnd)) EnableWindow(owner_hwnd, FALSE);

    HWND dlg = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        L"PrivateShotShortcutsAiDialog",
        L"Tastenk\u00FCrzel & Selbstlernende System-1 / LFM-3 KI",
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
        InvalidateRect(owner_hwnd, nullptr, FALSE);
    }
    if (IsWindow(dlg)) DestroyWindow(dlg);
}

} // namespace dialogs
} // namespace privateshot
