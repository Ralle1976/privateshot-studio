// The About and Shortcuts dialogs, portable mode, text on the clipboard, the
// theme menu, the protection-levels menu and the More menu.
// A part of the app's one translation unit: main_win32.cpp includes it in
// definition order, nothing else does.
#ifndef PRIVATESHOT_WIN32_MENUS_DIALOGS_H
#define PRIVATESHOT_WIN32_MENUS_DIALOGS_H

namespace {

// =========================================================================
// Native "Über PrivateShot" / Program Info Dialog (Program by Ralle1976)
// =========================================================================

bool IsPortableModeActive() {
    wchar_t exe_p[MAX_PATH] = {0};
    if (GetModuleFileNameW(nullptr, exe_p, MAX_PATH) == 0) return false;
    std::wstring ep(exe_p);
    size_t sl = ep.find_last_of(L"\\/");
    if (sl == std::wstring::npos) return false;
    std::wstring exe_dir = ep.substr(0, sl + 1);
    return GetFileAttributesW((exe_dir + L"portable.mode").c_str()) != INVALID_FILE_ATTRIBUTES;
}

void CopyTextToClipboard(HWND hwnd, const wchar_t* text) {
    if (!text || !OpenClipboard(hwnd)) return;
    EmptyClipboard();
    size_t bytes = (wcslen(text) + 1) * sizeof(wchar_t);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (hMem) {
        void* p = GlobalLock(hMem);
        if (p) {
            std::memcpy(p, text, bytes);
            GlobalUnlock(hMem);
            SetClipboardData(CF_UNICODETEXT, hMem);
        } else {
            GlobalFree(hMem);
        }
    }
    CloseClipboard();
}

static bool ApplyHotkeyFromDialog(HWND main_hwnd, UINT mods, UINT vk,
                                  UINT* out_mods, UINT* out_vk, bool* out_conflict) {
    bool ok = ApplyGlobalCaptureHotkey(main_hwnd, mods, vk);
    if (g_app) {
        if (out_mods) *out_mods = g_app->hotkey_mods;
        if (out_vk) *out_vk = g_app->hotkey_vk;
        if (out_conflict) *out_conflict = g_app->hotkey_conflict;
    }
    return ok;
}

static void DrawDialogVectorIcon(Gdiplus::Graphics& gr, int id,
                                 float cx, float cy, float sz,
                                 const Gdiplus::Color& col) {
    DrawVectorIcon(gr, id, cx, cy, sz, col);
}

static privateshot::dialogs::DialogHost BuildDialogHost() {
    privateshot::dialogs::DialogHost h{};
    if (g_app) {
        h.engine = &g_app->engine;
        h.dark_mode = g_app->dark_mode;
        h.cvd_mode = g_app->cvd_mode;
        h.show_patterns = g_app->show_patterns;
        h.ui_scale = g_app->ui_scale;
        h.hotkey_mods = g_app->hotkey_mods;
        h.hotkey_vk = g_app->hotkey_vk;
        h.hotkey_conflict = g_app->hotkey_conflict;
        const UiTheme t = GetUiTheme(g_app->dark_mode, g_app->cvd_mode);
        h.about_theme = {
            t.win_bg, t.toolbar_bg, t.divider, t.primary_bg, t.primary_hover,
            t.text_main, t.text_sub, t.card_bg, t.card_border,
            t.btn_bg, t.btn_hover, t.btn_border
        };
    } else {
        const UiTheme t = GetUiTheme(false, 0);
        h.about_theme = {
            t.win_bg, t.toolbar_bg, t.divider, t.primary_bg, t.primary_hover,
            t.text_main, t.text_sub, t.card_bg, t.card_border,
            t.btn_bg, t.btn_hover, t.btn_border
        };
    }
    h.portable_mode = IsPortableModeActive();
    h.app_icon_res_id = IDI_APP_ICON;
    h.shortcuts_ai_icon_id = ID_BTN_SHORTCUTS_AI;
    h.open_help = OpenHelpHtml;
    h.format_hotkey = FormatHotkeyLabel;
    h.apply_hotkey = ApplyHotkeyFromDialog;
    h.draw_vector_icon = DrawDialogVectorIcon;
    return h;
}

void RunAboutDialog(HWND owner_hwnd) {
    if (!g_app) return;
    privateshot::dialogs::RunAboutDialog(owner_hwnd, BuildDialogHost());
}

void RunShortcutsAndAiDialog(HWND owner_hwnd) {
    if (!g_app) return;
    const uint64_t judgement_before = g_app->engine.JudgementGeneration();
    privateshot::dialogs::RunShortcutsAndAiDialog(owner_hwnd, BuildDialogHost());
    if (!g_app || g_app->engine.JudgementGeneration() == judgement_before) return;
    // The dialog changed the engine's judgement: the learning memory was reset (F8), or a
    // pack was merged. The regions of the open image were judged with what is gone or was
    // not there yet - a learned name still red, a learned exception still left readable.
    // They are judged again, with what the user decided kept. The picture goes with the
    // tokens, so the passes that read a segment a second time run as they did at the scan.
    if (!g_app->last_tokens.empty()) {
        std::vector<PS_Region> old_regs = g_app->regions;
        const bool has_raw = !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0;
        std::vector<PS_Region> refreshed = g_app->engine.ClassifyTokens(
            g_app->last_tokens,
            has_raw ? &g_app->raw_bgra : nullptr,
            has_raw ? g_app->img_w : 0,
            has_raw ? g_app->img_h : 0
        );
        InferenceEngine::ApplyCategoryPolicy(refreshed, g_cat_mask);
        PreserveUserEditsOnReclassify(old_regs, g_app->last_tokens, refreshed);
        g_app->regions = refreshed;
        g_app->initial_regions = g_app->regions;
    }
    // The File Guard hears of it through the mask: its preview was read under the judgement
    // of before and is read again.
    ApplyActivePolicy();
    // Neither the picture of the export nor the thumbnail of the tray may show the regions
    // of before - a verdict that fell from REDACT or REVIEW to SAFE least of all.
    g_app->studio.MarkPreviewDirty();
    if (owner_hwnd && IsWindow(owner_hwnd)) InvalidateRect(owner_hwnd, nullptr, FALSE);
}

void OpenThemeMenu(HWND hwnd) {
    if (!g_app) return;
    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    AppendMenuW(hMenu, MF_STRING | (!g_app->dark_mode ? MF_CHECKED : 0), 2001, L"Oberfl\u00E4che: Business Hell (Standard)");
    AppendMenuW(hMenu, MF_STRING | (g_app->dark_mode ? MF_CHECKED : 0), 2002, L"Oberfl\u00E4che: Business Graphit (Neutral Dunkel)");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING | (g_app->cvd_mode == 0 ? MF_CHECKED : 0), 2010, L"Farbschema: Standard (Klassisch Dezent)");
    AppendMenuW(hMenu, MF_STRING | (g_app->cvd_mode == 1 ? MF_CHECKED : 0), 2011, L"Farbschema: Protanopie / Rot-Schw\u00E4che (Saphirblau / Gold)");
    AppendMenuW(hMenu, MF_STRING | (g_app->cvd_mode == 2 ? MF_CHECKED : 0), 2012, L"Farbschema: Deuteranopie / Gr\u00FCn-Schw\u00E4che (Zinnober / Kobalt)");
    AppendMenuW(hMenu, MF_STRING | (g_app->cvd_mode == 3 ? MF_CHECKED : 0), 2013, L"Farbschema: Tritanopie / Blau-Gelb-Schw\u00E4che (Karmin / Petrol)");
    AppendMenuW(hMenu, MF_STRING | (g_app->cvd_mode == 4 ? MF_CHECKED : 0), 2014, L"Farbschema: Monochrom / Achromatopsie (Kontrast & Schraffur)");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING | (g_app->show_patterns ? MF_CHECKED : 0), 2020, L"Schraffur & Form-Symbole (\u25A0 / \u25B2) im Bild anzeigen");

    POINT pt{};
    bool anchored = false;
    for (const auto& b : g_app->toolbar_btns) {
        if (b.id == ID_BTN_THEME || b.id == ID_BTN_MORE_MENU) {
            pt.x = static_cast<LONG>(b.rect.X);
            pt.y = static_cast<LONG>(b.rect.Y + b.rect.Height + 2.0f);
            ClientToScreen(hwnd, &pt);
            anchored = true;
            break;
        }
    }
    if (!anchored) {
        GetCursorPos(&pt);
    }

    int cmd = static_cast<int>(TrackPopupMenu(
        hMenu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_NONOTIFY,
        pt.x, pt.y, 0, hwnd, nullptr
    ));
    DestroyMenu(hMenu);

    if (cmd == 2001) g_app->dark_mode = false;
    else if (cmd == 2002) g_app->dark_mode = true;
    else if (cmd >= 2010 && cmd <= 2014) g_app->cvd_mode = cmd - 2010;
    else if (cmd == 2020) g_app->show_patterns = !g_app->show_patterns;
    else return;

    SaveUiPreferences();
    for (EdgeSliderWindow* sw : g_app->sliders) {
        RenderEdgeSlider(sw);
    }
    InvalidateRect(hwnd, nullptr, FALSE);
}

void AppendProtectionLayersMenuItems(HMENU hMenu) {
    const bool core_all = (g_cat_mask == PS_CAT_ALL);
    const bool server_log_all = (g_cat_mask == (PS_CAT_ALL | PS_CAT_IP));
    AppendMenuW(hMenu, MF_STRING | (core_all ? MF_CHECKED : 0), 3060, L"Profil: Komplettschutz \u2014 Alle 6 Ebenen (Standard / Extern)");
    AppendMenuW(hMenu, MF_STRING | (server_log_all ? MF_CHECKED : 0), 3063, L"Profil: Server-/Log-Analyse \u2014 Alle 6 Ebenen + IP-Adressen");
    AppendMenuW(hMenu, MF_STRING | ((g_cat_mask & PS_CAT_ALL) == PS_PROFILE_INTERNAL ? MF_CHECKED : 0), 3061, L"Profil: Intern \u2014 Namen, Finanzen & Eigene Codes (3/6)");
    AppendMenuW(hMenu, MF_STRING | ((g_cat_mask & PS_CAT_ALL) == PS_PROFILE_NAMES_ONLY ? MF_CHECKED : 0), 3062, L"Profil: Minimal \u2014 Nur Personennamen (1/6)");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    auto layer = [&](unsigned bit, UINT id, const wchar_t* label) {
        AppendMenuW(hMenu, MF_STRING | ((g_cat_mask & bit) ? MF_CHECKED : 0), id, label);
    };
    layer(PS_CAT_NAMES, 3050, L"Personennamen (Vor-/Nachnamen & Pr\u00FCff\u00E4lle)");
    layer(PS_CAT_PHONE, 3051, L"Telefon-, Mobil- & Faxnummern");
    layer(PS_CAT_EMAIL, 3052, L"E-Mail-Adressen");
    layer(PS_CAT_FINANCE, 3053, L"Finanzen, IBAN, Steuer-ID & API-Secrets");
    layer(PS_CAT_ADDRESS, 3054, L"Adressen & Geburtsdaten");
    layer(PS_CAT_CUSTOM, 3055, L"Eigene gelernte Muster & Kennnummern");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    // Opt-in: an IPv4/IPv6 literal is an online identifier (GDPR Art. 4(1)), but the very same shape is a
    // software version in a build log - so this layer stays off until the user switches it on.
    layer(PS_CAT_IP, 3056, L"IP-Adressen (IPv4/IPv6-Literale) \u2014 Opt-in");
}

bool HandleProtectionMenuCommand(HWND hwnd, int cmd) {
    if (!((cmd >= 3050 && cmd <= 3056) || (cmd >= 3060 && cmd <= 3063))) return false;
    const unsigned prev_mask = g_cat_mask;
    // The IP layer is orthogonal to the six standard layers: switching a profile keeps the user's choice.
    const unsigned ip_bit = g_cat_mask & PS_CAT_IP;
    if (cmd == 3060) g_cat_mask = PS_CAT_ALL | ip_bit;
    else if (cmd == 3061) g_cat_mask = PS_PROFILE_INTERNAL | ip_bit;
    else if (cmd == 3062) g_cat_mask = PS_PROFILE_NAMES_ONLY | ip_bit;
    else if (cmd == 3063) g_cat_mask = PS_CAT_ALL | PS_CAT_IP;
    else if (cmd == 3056) g_cat_mask ^= PS_CAT_IP;
    else {
        static const unsigned bits[6] = { PS_CAT_NAMES, PS_CAT_PHONE, PS_CAT_EMAIL, PS_CAT_FINANCE, PS_CAT_ADDRESS, PS_CAT_CUSTOM };
        g_cat_mask ^= bits[cmd - 3050];
    }
    SaveUiPreferences();
    ApplyActivePolicy();
    // Changing the IP bit alters what tokens are classified, so recompute current findings cleanly.
    if (((prev_mask ^ g_cat_mask) & PS_CAT_IP) != 0 && g_app && !g_app->last_tokens.empty()) {
        std::vector<PS_Region> old_regs = g_app->regions;
        const bool has_raw = !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0;
        std::vector<PS_Region> refreshed = g_app->engine.ClassifyTokens(
            g_app->last_tokens,
            has_raw ? &g_app->raw_bgra : nullptr,
            has_raw ? g_app->img_w : 0,
            has_raw ? g_app->img_h : 0
        );
        InferenceEngine::ApplyCategoryPolicy(refreshed, g_cat_mask);
        PreserveUserEditsOnReclassify(old_regs, g_app->last_tokens, refreshed);
        g_app->regions = refreshed;
        g_app->initial_regions = g_app->regions;
        ApplyActivePolicy();
    }
    if (g_app) g_app->studio.MarkPreviewDirty();
    bool has_img = g_app && !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0;
    if (has_img && ((g_cat_mask & ~prev_mask) & (PS_CAT_NAMES | PS_CAT_PHONE)) != 0) {
        MaybeAutoTriggerLfmFallback(hwnd);
    }
    InvalidateRect(hwnd, nullptr, FALSE);
    return true;
}

void OpenProtectLevelsMenu(HWND hwnd) {
    if (!g_app) return;
    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    bool has_img = !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0;
    AppendProtectionLayersMenuItems(hMenu);
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING | (g_app->show_safe ? MF_CHECKED : 0) | (!has_img ? MF_GRAYED : 0), 3021,
                L"Abgeschaltete / sichere Rahmen [\u25CB SICHER] im Bild anzeigen");

    POINT pt{};
    bool anchored = false;
    for (const auto& b : g_app->toolbar_btns) {
        if (b.id == ID_BTN_PROTECT_LEVELS) {
            pt.x = static_cast<LONG>(b.rect.X);
            pt.y = static_cast<LONG>(b.rect.Y + b.rect.Height + 2.0f);
            ClientToScreen(hwnd, &pt);
            anchored = true;
            break;
        }
    }
    if (!anchored) GetCursorPos(&pt);

    int cmd = static_cast<int>(TrackPopupMenu(
        hMenu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_NONOTIFY,
        pt.x, pt.y, 0, hwnd, nullptr
    ));
    DestroyMenu(hMenu);

    if (cmd == 3021) { TriggerAction(hwnd, ID_BTN_TOGGLE_SAFE); return; }
    HandleProtectionMenuCommand(hwnd, cmd);
}

void OpenMoreMenu(HWND hwnd) {
    if (!g_app) return;
    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    bool has_img = !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0;
    AppendMenuW(hMenu, MF_STRING, 3046, L"Bilddatei \u00F6ffnen...\tStrg+O");
    AppendMenuW(hMenu, MF_STRING, 3047, L"Scrollbereich aufnehmen...");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING | (!g_app->dark_mode ? MF_CHECKED : 0), 3001, L"Oberfl\u00E4che: Business Hell (Standard)");
    AppendMenuW(hMenu, MF_STRING | (g_app->dark_mode ? MF_CHECKED : 0), 3002, L"Oberfl\u00E4che: Business Graphit (Neutral Dunkel)");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING | (g_app->cvd_mode == 0 ? MF_CHECKED : 0), 3010, L"Farbschema: Standard (Klassisch Dezent)");
    AppendMenuW(hMenu, MF_STRING | (g_app->cvd_mode == 1 ? MF_CHECKED : 0), 3011, L"Farbschema: Protanopie / Rot-Schw\u00E4che");
    AppendMenuW(hMenu, MF_STRING | (g_app->cvd_mode == 2 ? MF_CHECKED : 0), 3012, L"Farbschema: Deuteranopie / Gr\u00FCn-Schw\u00E4che");
    AppendMenuW(hMenu, MF_STRING | (g_app->cvd_mode == 3 ? MF_CHECKED : 0), 3013, L"Farbschema: Tritanopie / Blau-Gelb-Schw\u00E4che");
    AppendMenuW(hMenu, MF_STRING | (g_app->cvd_mode == 4 ? MF_CHECKED : 0), 3014, L"Farbschema: Monochrom / Hochkontrast");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING | (g_app->show_patterns ? MF_CHECKED : 0), 3020, L"Schraffur & Form-Symbole (\u25A0 / \u25B2) im Bild");
    AppendMenuW(hMenu, MF_STRING | (g_app->show_safe ? MF_CHECKED : 0) | (!has_img ? MF_GRAYED : 0), 3021, L"Gr\u00FCne Vornamen-Rahmen [\u25CB SICHER] einblenden");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    {
        HMENU hLayers = CreatePopupMenu();
        AppendProtectionLayersMenuItems(hLayers);
        AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hLayers),
                    (g_cat_mask & PS_CAT_ALL) == PS_CAT_ALL
                        ? ((g_cat_mask & PS_CAT_IP) ? L"Schutz-Ebenen (6/6 + IP)\tF4" : L"Schutz-Ebenen (6/6 aktiv)\tF4")
                        : L"Schutz-Ebenen (\u26A0 angepasst)\tF4");
    }
    AppendMenuW(hMenu, MF_STRING | (g_auto_deepscan ? MF_CHECKED : 0) | (!InferenceEngine::HasLocalD1ModelFiles() ? MF_GRAYED : 0), 3022,
                L"LFM Tiefenscan bei Zweifelsf\u00E4llen automatisch starten");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, 3030, L"Oberfl\u00E4che vergr\u00F6\u00DFern (+15 %)\tStrg + Plus");
    AppendMenuW(hMenu, MF_STRING, 3031, L"Oberfl\u00E4che verkleinern (-15 %)\tStrg + Minus");
    AppendMenuW(hMenu, MF_STRING, 3032, L"UI-Skalierung auf Standard zur\u00FCcksetzen");
    AppendMenuW(hMenu, MF_STRING, 3033, L"Kompaktmodus: Nur Bildschirmrand-Slider");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, 3040, L"Demo-Beispiel zum Testen laden");
    AppendMenuW(hMenu, MF_STRING | (g_guard_ui.IsGuardTabActive() ? MF_CHECKED : 0), 3044, L"Datei-W\u00E4chter (Ordner, PDF, Outlook .msg / .eml)\tF9");
    {
        auto* guard_ctrl = g_guard_ui.GetController();
        const bool replace_originals = guard_ctrl &&
            guard_ctrl->GetReplaceMode() == guard::GuardReplaceMode::REPLACE_ORIGINAL;
        AppendMenuW(hMenu, MF_STRING | (replace_originals ? MF_CHECKED : 0), 3045,
                    L"Datei-W\u00E4chter: Originale direkt ersetzen (sonst Kopie daneben)");
    }
    AppendMenuW(hMenu, MF_STRING, 3041, L"Tastenk\u00FCrzel & KI-Lernzentrum \u00F6ffnen...\tF8");
    AppendMenuW(hMenu, MF_STRING, 3042, L"Benutzerhandbuch \u00F6ffnen (HTML)\tF1");
    AppendMenuW(hMenu, MF_STRING, 3043, L"\u00DCber PrivateShot (Ralle1976)...");

    POINT pt{};
    bool anchored = false;
    for (const auto& b : g_app->toolbar_btns) {
        if (b.id == ID_BTN_MORE_MENU) {
            pt.x = static_cast<LONG>(b.rect.X);
            pt.y = static_cast<LONG>(b.rect.Y + b.rect.Height + 2.0f);
            ClientToScreen(hwnd, &pt);
            anchored = true;
            break;
        }
    }
    if (!anchored) {
        GetCursorPos(&pt);
    }

    int cmd = static_cast<int>(TrackPopupMenu(
        hMenu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_NONOTIFY,
        pt.x, pt.y, 0, hwnd, nullptr
    ));
    DestroyMenu(hMenu);

    if (cmd == 3046) { OpenImageFileIntoEditor(hwnd); return; }
    if (cmd == 3047) { StartScrollCapture(hwnd); return; }
    else if (cmd == 3001) g_app->dark_mode = false;
    else if (cmd == 3002) g_app->dark_mode = true;
    else if (cmd >= 3010 && cmd <= 3014) g_app->cvd_mode = cmd - 3010;
    else if (cmd == 3020) g_app->show_patterns = !g_app->show_patterns;
    else if (cmd == 3021) { TriggerAction(hwnd, ID_BTN_TOGGLE_SAFE); return; }
    else if (cmd == 3022) { g_auto_deepscan = !g_auto_deepscan; SaveUiPreferences(); return; }
    else if (HandleProtectionMenuCommand(hwnd, cmd)) { return; }
    else if (cmd == 3030) { AdjustUiScale(hwnd, +0.15f); return; }
    else if (cmd == 3031) { AdjustUiScale(hwnd, -0.15f); return; }
    else if (cmd == 3032) {
        HDC sdc = GetDC(nullptr);
        int dpi = sdc ? GetDeviceCaps(sdc, LOGPIXELSX) : 96;
        if (sdc) ReleaseDC(nullptr, sdc);
        float auto_scale = std::max(1.30f, std::min(1.85f, (static_cast<float>(dpi) / 96.0f) * 1.25f));
        AdjustUiScale(hwnd, auto_scale - g_app->ui_scale);
        return;
    } else if (cmd == 3033) { TriggerAction(hwnd, ID_BTN_COMPACT); return; }
    else if (cmd == 3040) { TriggerAction(hwnd, ID_BTN_DEMO); return; }
    else if (cmd == 3044) { TriggerAction(hwnd, g_guard_ui.IsGuardTabActive() ? ID_TAB_EDITOR : ID_TAB_GUARD); return; }
    else if (cmd == 3045) {
        auto* guard_ctrl = g_guard_ui.GetController();
        if (guard_ctrl) {
            // The copy beside the original is the default; replacing originals is the opt-in
            guard_ctrl->SetReplaceMode(guard_ctrl->GetReplaceMode() == guard::GuardReplaceMode::REPLACE_ORIGINAL
                                           ? guard::GuardReplaceMode::COPY_BESIDE
                                           : guard::GuardReplaceMode::REPLACE_ORIGINAL);
        }
        return;
    }
    else if (cmd == 3041) { TriggerAction(hwnd, ID_BTN_SHORTCUTS_AI); return; }
    else if (cmd == 3042) { TriggerAction(hwnd, ID_BTN_HELP); return; }
    else if (cmd == 3043) { TriggerAction(hwnd, ID_BTN_ABOUT); return; }
    else return;

    SaveUiPreferences();
    for (EdgeSliderWindow* sw : g_app->sliders) {
        RenderEdgeSlider(sw);
    }
    InvalidateRect(hwnd, nullptr, FALSE);
}

} // namespace

#endif // PRIVATESHOT_WIN32_MENUS_DIALOGS_H
