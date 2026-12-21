// The UI theme and the Guard palette derived from it, UTF-8 conversions, and the
// UI preferences file: where it lies, loading and saving it, the hotkey label,
// the global capture hotkey and the capture delay.
// A part of the app's one translation unit: main_win32.cpp includes it in
// definition order, nothing else does.
#ifndef PRIVATESHOT_WIN32_THEME_PREFS_H
#define PRIVATESHOT_WIN32_THEME_PREFS_H

namespace {

bool IsPortableModeActive();
struct UiTheme {
    uint32_t win_bg;
    uint32_t toolbar_bg;
    uint32_t sidebar_bg;
    uint32_t status_bg;
    uint32_t canvas_well;
    uint32_t canvas_border;
    uint32_t divider;
    uint32_t text_main;
    uint32_t text_sub;
    uint32_t text_muted;
    uint32_t btn_bg;
    uint32_t btn_hover;
    uint32_t btn_disabled;
    uint32_t btn_border;
    uint32_t btn_icon;
    uint32_t primary_bg;
    uint32_t primary_hover;
    uint32_t commit_bg;
    uint32_t commit_hover;
    uint32_t card_bg;
    uint32_t card_hover;
    uint32_t card_border;
    uint32_t banner_bg;
    uint32_t banner_border;
    uint32_t banner_fg;
    uint32_t redact_col;
    uint32_t review_col;
    uint32_t safe_col;
    const wchar_t* cvd_short;
    const wchar_t* cvd_legend;
};

UiTheme GetUiTheme(bool dark, int cvd) {
    UiTheme t{};
    if (!dark) {
        // Business Hell (Windows 11 / Enterprise Neutral Light)
        t.win_bg        = 0xFFF3F4F6;
        t.toolbar_bg    = 0xFFFFFFFF;
        t.sidebar_bg    = 0xFFF8F9FA;
        t.status_bg     = 0xFFEBEEF2;
        t.canvas_well   = 0xFFE5E7EB;
        t.canvas_border = 0xFFCBD5E1;
        t.divider       = 0xFFD1D5DB;
        t.text_main     = 0xFF111827;
        t.text_sub      = 0xFF4B5563;
        t.text_muted    = 0xFF6B7280;
        t.btn_bg        = 0xFFFFFFFF;
        t.btn_hover     = 0xFFF1F5F9;
        t.btn_disabled  = 0xFFF3F4F6;
        t.btn_border    = 0xFFCBD5E1;
        t.btn_icon      = 0xFF334155;
        t.primary_bg    = 0xFF1E3A5F;
        t.primary_hover = 0xFF274B7A;
        t.commit_bg     = 0xFF1F2937;
        t.commit_hover  = 0xFF374151;
        t.card_bg       = 0xFFFFFFFF;
        t.card_hover    = 0xFFF1F5F9;
        t.card_border   = 0xFFD1D5DB;
        t.banner_bg     = 0xFFE2E8F0;
        t.banner_border = 0xFF94A3B8;
        t.banner_fg     = 0xFF0F172A;
    } else {
        // Business Graphit (True Neutral Charcoal — zero neon / zero blue-slate vibe look)
        t.win_bg        = 0xFF18191C;
        t.toolbar_bg    = 0xFF202226;
        t.sidebar_bg    = 0xFF1D1F23;
        t.status_bg     = 0xFF141518;
        t.canvas_well   = 0xFF121316;
        t.canvas_border = 0xFF2E3238;
        t.divider       = 0xFF32363D;
        t.text_main     = 0xFFF3F4F6;
        t.text_sub      = 0xFFD1D5DB;
        t.text_muted    = 0xFF9CA3AF;
        t.btn_bg        = 0xFF282B30;
        t.btn_hover     = 0xFF32363E;
        t.btn_disabled  = 0xFF1E2024;
        t.btn_border    = 0xFF3D424B;
        t.btn_icon      = 0xFFD1D5DB;
        t.primary_bg    = 0xFF234B78;
        t.primary_hover = 0xFF2C5D94;
        t.commit_bg     = 0xFF344054;
        t.commit_hover  = 0xFF475467;
        t.card_bg       = 0xFF24272C;
        t.card_hover    = 0xFF2E3239;
        t.card_border   = 0xFF383C44;
        t.banner_bg     = 0xFF262A32;
        t.banner_border = 0xFF525B6B;
        t.banner_fg     = 0xFFF3F4F6;
    }

    switch (cvd) {
    case 1: // Protanopie / Protanomalie (Rot-Schwäche: Saphirblau vs. Goldgelb vs. Schiefer)
        t.redact_col = dark ? 0xFF3B82F6 : 0xFF005AB5;
        t.review_col = dark ? 0xFFFBBF24 : 0xFFC88A00;
        t.safe_col   = dark ? 0xFF9CA3AF : 0xFF5F6B7A;
        t.cvd_short  = L"Protanopie";
        t.cvd_legend = L"[\u25A0 Blau+Schraffur] = Schw\u00E4rzen   \u2022   [\u25B2 Gold gestrichelt] = Pr\u00FCfen   \u2022   [\u25CB Grau gepunktet] = Sicher (Protanopie-Modus)";
        break;
    case 2: // Deuteranopie / Deuteranomalie (Grün-Schwäche: Okabe-Ito Zinnober vs. Kobaltblau vs. Grau)
        t.redact_col = dark ? 0xFFF97316 : 0xFFD55E00;
        t.review_col = dark ? 0xFF38BDF8 : 0xFF0072B2;
        t.safe_col   = dark ? 0xFF9CA3AF : 0xFF5C6470;
        t.cvd_short  = L"Deuteranopie";
        t.cvd_legend = L"[\u25A0 Zinnober+Schraffur] = Schw\u00E4rzen   \u2022   [\u25B2 Kobalt gestrichelt] = Pr\u00FCfen   \u2022   [\u25CB Grau gepunktet] = Sicher (Deuteranopie-Modus)";
        break;
    case 3: // Tritanopie / Tritanomalie (Blau-Gelb-Schwäche: Karminrot vs. Tief-Petrol vs. Graphit)
        t.redact_col = dark ? 0xFFF87171 : 0xFFC81E1E;
        t.review_col = dark ? 0xFF2DD4BF : 0xFF007A87;
        t.safe_col   = dark ? 0xFF9CA3AF : 0xFF555B66;
        t.cvd_short  = L"Tritanopie";
        t.cvd_legend = L"[\u25A0 Karmin+Schraffur] = Schw\u00E4rzen   \u2022   [\u25B2 Petrol gestrichelt] = Pr\u00FCfen   \u2022   [\u25CB Grau gepunktet] = Sicher (Tritanopie-Modus)";
        break;
    case 4: // Monochrom / Achromatopsie (Vollständige Farbenblindheit / Beamer-Hochkontrast)
        t.redact_col = dark ? 0xFFF3F4F6 : 0xFF111827;
        t.review_col = dark ? 0xFFD1D5DB : 0xFF374151;
        t.safe_col   = dark ? 0xFF9CA3AF : 0xFF6B7280;
        t.cvd_short  = L"Monochrom";
        t.cvd_legend = L"[\u25A0 Schraffiert] = Schw\u00E4rzen   \u2022   [\u25B2 Gestrichelt] = Pr\u00FCfen   \u2022   [\u25CB Gepunktet] = Sicher (Monochrom-Hochkontrast)";
        break;
    default: // 0 = Standard (Klassisch Dezent, inkl. Schraffur & Symbolik)
        t.redact_col = dark ? 0xFFEF4444 : 0xFFB91C1C;
        t.review_col = dark ? 0xFFF59E0B : 0xFFB45309;
        t.safe_col   = dark ? 0xFF34D399 : 0xFF2F6F4E;
        t.cvd_short  = L"Standard";
        t.cvd_legend = L"[\u25A0 Rot+Schraffur] = Schw\u00E4rzen   \u2022   [\u25B2 Ocker gestrichelt] = Pr\u00FCfen   \u2022   [\u25CB Gr\u00FCn gepunktet] = Nur Vorname";
        break;
    }
    return t;
}

privateshot::guard_ui::GuardThemePalette ToGuardThemePalette(const UiTheme& t, bool dark, int cvd, bool patterns) {
    privateshot::guard_ui::GuardThemePalette gt{};
    gt.win_bg = t.win_bg;
    gt.toolbar_bg = t.toolbar_bg;
    gt.sidebar_bg = t.sidebar_bg;
    gt.status_bg = t.status_bg;
    gt.canvas_well = t.canvas_well;
    gt.canvas_border = t.canvas_border;
    gt.divider = t.divider;
    gt.text_main = t.text_main;
    gt.text_sub = t.text_sub;
    gt.text_muted = t.text_muted;
    gt.btn_bg = t.btn_bg;
    gt.btn_hover = t.btn_hover;
    gt.btn_disabled = t.btn_disabled;
    gt.btn_border = t.btn_border;
    gt.btn_icon = t.btn_icon;
    gt.primary_bg = t.primary_bg;
    gt.primary_hover = t.primary_hover;
    gt.commit_bg = t.commit_bg;
    gt.commit_hover = t.commit_hover;
    gt.card_bg = t.card_bg;
    gt.card_hover = t.card_hover;
    gt.card_border = t.card_border;
    gt.banner_bg = t.banner_bg;
    gt.banner_border = t.banner_border;
    gt.banner_fg = t.banner_fg;
    gt.redact_col = t.redact_col;
    gt.review_col = t.review_col;
    gt.safe_col = t.safe_col;
    gt.dark_mode = dark;
    gt.cvd_mode = cvd;
    gt.show_patterns = patterns;
    return gt;
}

std::wstring ToWide(const std::string& s);
std::string ToUtf8(const std::wstring& s);

std::wstring GetUiConfigPath() {
    wchar_t exe_path[MAX_PATH] = {0};
    GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
    std::wstring p(exe_path);
    size_t pos = p.find_last_of(L"\\/");
    if (pos != std::wstring::npos) {
        return p.substr(0, pos + 1) + L"privateshot_ui.cfg";
    }
    return L"privateshot_ui.cfg";
}

void LoadUiPreferences(float& out_scale, bool& out_dark, int& out_cvd, bool& out_patterns, int& out_delay_sec, UINT& out_hk_mods, UINT& out_hk_vk, std::wstring& out_quick_pattern) {
    HDC sdc = GetDC(nullptr);
    int dpi = sdc ? GetDeviceCaps(sdc, LOGPIXELSX) : 96;
    if (sdc) ReleaseDC(nullptr, sdc);
    float auto_scale = std::max(1.30f, std::min(1.85f, (static_cast<float>(dpi) / 96.0f) * 1.25f));
    out_scale = auto_scale;
    out_dark = false;
    out_cvd = 0;
    out_patterns = true;
    out_delay_sec = 3;
    out_hk_mods = MOD_CONTROL | MOD_SHIFT;
    out_hk_vk = 'S';
    out_quick_pattern = L"PrivateShot_%Y-%m-%d_%H-%M-%S";
    g_diag_pipe_pref = false;

    std::ifstream ifs(GetUiConfigPath());
    if (!ifs && !IsPortableModeActive()) {
        wchar_t appdata[MAX_PATH] = {0};
        if (GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH) > 0) {
            ifs.open(std::wstring(appdata) + L"\\PrivateShot\\privateshot_ui.cfg");
        }
    }
    if (ifs) {
        float val = 0.0f;
        if (ifs >> val && val >= 0.90f && val <= 2.20f) {
            out_scale = val;
        }
        int dm = 0, cm = 0, pm = 1, ds = 3;
        if (ifs >> dm) out_dark = (dm != 0);
        if (ifs >> cm && cm >= 0 && cm <= 4) out_cvd = cm;
        if (ifs >> pm) out_patterns = (pm != 0);
        if (ifs >> ds && ds >= 1 && ds <= 120) out_delay_sec = ds;
        unsigned int hkm = MOD_CONTROL | MOD_SHIFT, hkv = 'S';
        if (ifs >> hkm >> hkv) {
            out_hk_mods = hkm & (MOD_CONTROL | MOD_SHIFT | MOD_ALT);
            out_hk_vk = (hkv <= 0xFF) ? hkv : 0;
        }
        int ad = 1;
        if (ifs >> ad) g_auto_deepscan = (ad != 0);
        unsigned cm_mask = PS_CAT_ALL;
        if (ifs >> cm_mask) {
            unsigned cat_ver = 1;
            if (!(ifs >> cat_ver)) cat_ver = 1;
            if (cat_ver < 2 && (cm_mask == 31 || (cm_mask & PS_CAT_ADDRESS))) cm_mask |= PS_CAT_CUSTOM;
            // The IP layer is opt-in: a config written before it existed must not switch it on silently.
            if (cat_ver < 3) cm_mask &= ~PS_CAT_IP;
            g_cat_mask = cm_mask & (PS_CAT_ALL | PS_CAT_IP);
        }
        std::string extra_tok;
        while (ifs >> extra_tok) {
            if (extra_tok == "diag_pipe=1" || extra_tok == "1") g_diag_pipe_pref = true;
            else if (extra_tok == "diag_pipe=0" || extra_tok == "0") g_diag_pipe_pref = false;
            else if (extra_tok.rfind("quick_pattern=", 0) == 0) {
                std::wstring pattern = ToWide(extra_tok.substr(std::strlen("quick_pattern=")));
                if (!pattern.empty()) out_quick_pattern = pattern;
            }
        }
    }
}

void SaveUiPreferences() {
    if (!g_app) return;
    bool portable = IsPortableModeActive();
    std::ofstream ofs;
    if (portable) {
        // Portable mode: keep config inside the portable folder (next to the EXE).
        ofs.open(GetUiConfigPath(), std::ios::trunc);
    } else {
        // Non-portable: write only to %APPDATA%\PrivateShot\privateshot_ui.cfg,
        // never beside the executable (#24.4).
        wchar_t appdata[MAX_PATH] = {0};
        if (GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH) > 0) {
            std::wstring dir = std::wstring(appdata) + L"\\PrivateShot";
            CreateDirectoryW(dir.c_str(), nullptr);
            ofs.open(dir + L"\\privateshot_ui.cfg", std::ios::trunc);
        }
    }
    if (ofs) {
        ofs << g_app->ui_scale << " "
            << (g_app->dark_mode ? 1 : 0) << " "
            << g_app->cvd_mode << " "
            << (g_app->show_patterns ? 1 : 0) << " "
            << g_app->delay_sec << " "
            << g_app->hotkey_mods << " "
            << g_app->hotkey_vk << " "
            << (g_auto_deepscan ? 1 : 0) << " "
            << g_cat_mask << " 3\n"
            << "diag_pipe=" << (g_diag_pipe_pref ? 1 : 0) << "\n"
            << "quick_pattern=" << ToUtf8(g_app->quick_save_pattern) << "\n";
    }
}

std::wstring FormatHotkeyLabel(UINT mods, UINT vk, bool short_form) {
    if (vk == 0) {
        return short_form ? L"Kein Hotkey" : L"Deaktiviert (Kein globaler Hotkey)";
    }
    std::wstring s;
    if (mods & MOD_CONTROL) s += L"Strg+";
    if (mods & MOD_ALT)     s += L"Alt+";
    if (mods & MOD_SHIFT)   s += L"Shift+";
    if (vk >= 'A' && vk <= 'Z') {
        s.push_back(static_cast<wchar_t>(vk));
    } else if (vk >= '0' && vk <= '9') {
        s.push_back(static_cast<wchar_t>(vk));
    } else if (vk >= VK_F1 && vk <= VK_F12) {
        s += L"F" + std::to_wstring(vk - VK_F1 + 1);
    } else if (vk == VK_SNAPSHOT) {
        s += L"Druck";
    } else if (vk == VK_SPACE) {
        s += L"Leertaste";
    } else if (vk == VK_INSERT) {
        s += L"Einfg";
    } else if (vk == VK_HOME) {
        s += L"Pos1";
    } else if (vk == VK_END) {
        s += L"Ende";
    } else if (vk == VK_PRIOR) {
        s += L"Bild\u2191";
    } else if (vk == VK_NEXT) {
        s += L"Bild\u2193";
    } else {
        UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
        wchar_t key_name[64] = {0};
        if (scan != 0 && GetKeyNameTextW(static_cast<LONG>(scan << 16), key_name, 63) > 0) {
            s += key_name;
        } else {
            wchar_t hex_b[24];
            swprintf_s(hex_b, L"Taste 0x%02X", vk);
            s += hex_b;
        }
    }
    return s;
}

bool ApplyGlobalCaptureHotkey(HWND hwnd, UINT mods, UINT vk) {
    if (!g_app) return false;
    if (hwnd && IsWindow(hwnd)) {
        UnregisterHotKey(hwnd, kHotkeyCaptureId);
    }
    g_app->hotkey_mods = mods & (MOD_CONTROL | MOD_SHIFT | MOD_ALT);
    g_app->hotkey_vk = vk;
    if (vk == 0) {
        g_app->hotkey_active = false;
        g_app->hotkey_conflict = false;
    } else if (hwnd && IsWindow(hwnd)) {
        BOOL ok = RegisterHotKey(hwnd, kHotkeyCaptureId, g_app->hotkey_mods, g_app->hotkey_vk);
        g_app->hotkey_active = (ok != FALSE);
        g_app->hotkey_conflict = (ok == FALSE);
    }
    SaveUiPreferences();
    if (hwnd && IsWindow(hwnd)) {
        InvalidateRect(hwnd, nullptr, FALSE);
    }
    return g_app->hotkey_active || (vk == 0);
}

void SetCaptureDelaySec(int sec) {
    if (!g_app) return;
    g_app->delay_sec = std::max(1, std::min(120, sec));
    SaveUiPreferences();
    for (EdgeSliderWindow* sw : g_app->sliders) {
        RenderEdgeSlider(sw);
    }
    if (g_app->hwnd && IsWindow(g_app->hwnd)) {
        InvalidateRect(g_app->hwnd, nullptr, FALSE);
    }
}

std::wstring ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], n);
    return out;
}

std::string ToUtf8(const std::wstring& s) {
    if (s.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], n, nullptr, nullptr);
    return out;
}

} // namespace

#endif // PRIVATESHOT_WIN32_THEME_PREFS_H
