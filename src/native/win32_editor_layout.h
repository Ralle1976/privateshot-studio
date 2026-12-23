// How an image takes its place in the editor: the layout input, the layout pass,
// the count of isolated first names, the post-load sequence every way into the
// editor shares, and the built-in demo.
// A part of the app's one translation unit: main_win32.cpp includes it in
// definition order, nothing else does.
#ifndef PRIVATESHOT_WIN32_EDITOR_LAYOUT_H
#define PRIVATESHOT_WIN32_EDITOR_LAYOUT_H

namespace {

// Isolated first names are "safe" by design: counted so that they are not forgotten, and redactable in one click
int CountIsolatedFirstNames() {
    if (!g_app) return 0;
    int count = 0;
    for (const auto& r : g_app->regions) {
        if (r.action == "SAFE" && r.data_type == "SAFE_FIRST_NAME_ONLY" && r.policy_prev_action.empty()) ++count;
    }
    return count;
}

v3::StudioLayoutInput BuildStudioLayoutInput(int cw, int ch) {
    v3::StudioLayoutInput in{};
    in.cw = cw;
    in.ch = ch;
    in.ui_scale = g_app->ui_scale;
    in.guard_tab = g_guard_ui.IsGuardTabActive();
    in.has_image = !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0;
    in.img_w = g_app->img_w;
    in.img_h = g_app->img_h;
    in.delay_sec = g_app->delay_sec;
    in.guard_open_count = g_guard_ui.GetOpenFindingsCount();
    in.guard_edit_active = (g_app->guard_edit_uid != 0 && in.has_image);
    in.all_protect_layers = (g_cat_mask & PS_CAT_ALL) == PS_CAT_ALL;
    int active_layers = 0;
    for (unsigned bit : { PS_CAT_NAMES, PS_CAT_PHONE, PS_CAT_EMAIL, PS_CAT_FINANCE, PS_CAT_ADDRESS, PS_CAT_CUSTOM }) {
        if (g_cat_mask & bit) ++active_layers;
    }
    in.active_protect_layers = active_layers;
    in.pending_learning = in.has_image && HasPendingUserLearningEdits();
    in.lfm_scanning = g_app->lfm_scanning;
    in.canvas_banner = g_app->lfm_scanning || !g_app->last_learn_banner.empty();
    in.can_undo = g_app->history.can_undo();
    in.can_redo = g_app->history.can_redo();
    in.redact_style = g_app->redact_style;
    in.hotkey_conflict = g_app->hotkey_conflict;
    RefreshActiveTrayThumbnailIfNeeded();
    int act_red = 0, act_rev = 0;
    for (const auto& r : g_app->regions) {
        if (r.action == "REDACT") ++act_red;
        else if (r.action == "REVIEW") ++act_rev;
    }
    const auto bud = g_app->session_tray.CurrentBudget();
    in.tray_slots = g_app->session_tray.BuildLayoutViews(act_red, act_rev);
    const size_t active_bytes = in.has_image ? g_app->raw_bgra.size() : 0ull;
    in.tray_total_bytes = g_app->session_tray.TotalActiveBytes(active_bytes);
    in.tray_budget_bytes = bud.max_bytes;
    in.tray_max_slots = bud.max_slots;
    in.id_tab_editor = ID_TAB_EDITOR;
    in.id_tab_guard = ID_TAB_GUARD;
    in.id_capture = ID_BTN_CAPTURE;
    in.id_capture_full = ID_BTN_CAPTURE_FULL;
    in.id_capture_delay = ID_BTN_CAPTURE_DELAY;
    in.id_undo = ID_BTN_UNDO;
    in.id_redo = ID_BTN_REDO;
    in.id_zoom_out = ID_BTN_ZOOM_OUT;
    in.id_zoom_in = ID_BTN_ZOOM_IN;
    in.id_clipboard = ID_BTN_CLIPBOARD;
    in.id_quick_save = ID_BTN_QUICK_SAVE;
    in.id_save = ID_BTN_SAVE;
    in.id_protect = ID_BTN_PROTECT_LEVELS;
    in.id_shortcuts_ai = ID_BTN_SHORTCUTS_AI;
    in.id_more_menu = ID_BTN_MORE_MENU;
    in.id_automask = ID_BTN_AUTOMASK;
    in.id_redact_ambig = ID_BTN_REDACT_AMBIG;
    in.id_redact_firstnames = ID_BTN_REDACT_FIRSTNAMES;
    in.id_deepscan = ID_BTN_DEEPSCAN;
    in.id_learn_now = ID_BTN_LEARN_NOW;
    in.id_wipe = ID_BTN_WIPE;
    in.id_guard_replace = ID_BTN_GUARD_COMMIT_REPLACE;
    in.id_guard_back = ID_BTN_GUARD_BACK;
    return in;
}

void LayoutUI(int cw, int ch) {
    if (!g_app) return;
    const v3::StudioLayoutInput in = BuildStudioLayoutInput(cw, ch);
    v3::ComputeStudioLayout(in, g_app->studio, g_app->regions, g_app->studio_layout);
    const auto& lo = g_app->studio_layout;

    g_app->effective_toolbar_h = lo.header_h + lo.context_h;
    g_app->effective_sidebar_w = lo.sidebar_w;
    g_app->effective_status_h = lo.status_h;
    g_app->canvas_scale = lo.canvas_scale;
    g_app->canvas_ox = lo.canvas_ox;
    g_app->canvas_oy = lo.canvas_oy;
    g_app->brand_rect = lo.brand_rect;
    g_app->status_bar_rect = lo.status_rect;
    g_app->toolbar_btns.clear();
    g_app->sidebar_card_rects.clear();
    g_app->show_sidebar_learn_card = false;
    g_app->kopfleiste_sep_y = 0.0f;

    // Hero cards layout inside the center canvas well when no image is loaded
    const UiTheme t = GetUiTheme(g_app->dark_mode, g_app->cvd_mode);
    std::wstring hk_short = FormatHotkeyLabel(g_app->hotkey_mods, g_app->hotkey_vk, true);
    std::wstring cap_sub = g_app->hotkey_conflict ? (hk_short + L" \u26A0") : hk_short;

    g_app->hero_cards.clear();
    const float cx0 = lo.canvas_rect.X;
    const float cy0 = lo.canvas_rect.Y;
    const float canvas_w = lo.canvas_rect.Width;
    const float canvas_h = lo.canvas_rect.Height;
    const float card_gap = 14.0f;
    const float card_w = std::min(220.0f, std::max(140.0f, (canvas_w - 64.0f - card_gap * 2.0f) / 3.0f));
    const float card_h = std::min(148.0f, std::max(115.0f, canvas_h * 0.36f));
    const float total_cards_w = card_w * 3.0f + card_gap * 2.0f;
    const float start_x = cx0 + (canvas_w - total_cards_w) * 0.5f;
    const float start_y = cy0 + std::max(96.0f, (canvas_h - card_h - 90.0f) * 0.5f + 26.0f);

    g_app->hero_cards.push_back({
        ID_BTN_CAPTURE,
        Gdiplus::RectF(start_x, start_y, card_w, card_h),
        L"Bereich ausw\u00E4hlen",
        L"Rahmen ziehen oder Fenster anklicken.",
        cap_sub,
        t.primary_bg
    });
    wchar_t hero_del_t[48];
    wchar_t hero_del_d[128];
    swprintf_s(hero_del_t, L"%ds Verz\u00F6gerung", g_app->delay_sec);
    swprintf_s(hero_del_d, L"Friert Men\u00FCs nach %d Sek. ein (Rechtsklick/Mausrad \u00E4ndert Zeit).", g_app->delay_sec);
    g_app->hero_cards.push_back({
        ID_BTN_CAPTURE_DELAY,
        Gdiplus::RectF(start_x + card_w + card_gap, start_y, card_w, card_h),
        hero_del_t,
        hero_del_d,
        L"1\u2013120s frei",
        t.btn_icon
    });
    g_app->hero_cards.push_back({
        ID_BTN_CAPTURE_FULL,
        Gdiplus::RectF(start_x + (card_w + card_gap) * 2.0f, start_y, card_w, card_h),
        L"Monitor w\u00E4hlen",
        L"Zeigt alle Monitore 1:1 zur direkten Auswahl.",
        L"Multi-Monitor",
        t.btn_icon
    });
    // Second row: the two ways to get an image that is not a fresh screen capture.
    const float row2_w = std::min(260.0f, (canvas_w - 40.0f - 14.0f) * 0.5f);
    const float row2_x = cx0 + (canvas_w - (row2_w * 2.0f + 14.0f)) * 0.5f;
    const float row2_y = start_y + card_h + 44.0f;
    g_app->hero_cards.push_back({
        ID_BTN_OPEN_FILE,
        Gdiplus::RectF(row2_x, row2_y, row2_w, 34.0f),
        L"Bilddatei öffnen …",
        L"",
        L"",
        t.primary_bg
    });
    g_app->hero_cards.push_back({
        ID_BTN_DEMO,
        Gdiplus::RectF(row2_x + row2_w + 14.0f, row2_y, row2_w, 34.0f),
        L"Demo-Beispiel zum Testen laden",
        L"",
        L"",
        t.text_sub
    });
}

// Post-load sequence shared by every way an image enters the editor (screen
// capture, built-in demo, opened file): session hygiene, document reset, and the
// fast scan that puts the first result on screen. The caller owns the pixels in
// g_app->raw_bgra / img_w / img_h and returns the fast-scan time in ms.
double AdoptImageIntoEditor(bool from_screen, int screen_x, int screen_y) {
    g_guard_ui.SetGuardTabActive(false);
    g_app->guard_edit_uid = 0;
    g_app->guard_edit_page = 0;
    g_guard_ui.ClearActiveEditorSession();
    g_app->raw_zeroed = false;
    g_app->sidebar_scroll = 0;
    g_app->img_screen_x = screen_x;
    g_app->img_screen_y = screen_y;
    g_app->img_from_screen = from_screen;
    ResetStudioDocumentState();
    g_app->last_lfm_ms = 0.0; InvalidateLfmJob();
    g_app->last_lfm_hits = 0;
    g_app->last_lfm_cands = 0;
    g_app->last_lfm_max_prob = 0.0f;
    auto t0 = std::chrono::steady_clock::now();
    g_app->last_tokens = g_app->engine.ExtractTokensFromBGRA(g_app->raw_bgra, g_app->img_w, g_app->img_h);
    g_app->regions = g_app->engine.ClassifyTokens(g_app->last_tokens, &g_app->raw_bgra, g_app->img_w, g_app->img_h);
    g_app->initial_regions = g_app->regions; ApplyActivePolicy();
    g_app->has_uncommitted_learning = false;
    auto t1 = std::chrono::steady_clock::now();
    return std::chrono::duration<double, std::milli>(t1 - t0).count();
}

void LoadBuiltInDemo() {
    if (!g_app) return;
    bool auto_learned = false;
    if (HasPendingUserLearningEdits()) {
        auto_learned = CommitActiveScreenLearning(g_app->hwnd, false);
    }
    const int w = 920, h = 500;
    CommitActiveEditorToTraySlot();
    InferenceEngine::SecureZeroAndVerify(g_app->raw_bgra);
    g_app->raw_bgra.assign(static_cast<size_t>(w) * h * 4, 248);
    for (size_t i = 3; i < g_app->raw_bgra.size(); i += 4) g_app->raw_bgra[i] = 255;

    Gdiplus::Bitmap bmp(w, h, w * 4, PixelFormat32bppARGB, g_app->raw_bgra.data());
    Gdiplus::Graphics gr(&bmp);
    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font font(&ff, 14, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::SolidBrush dark(Gdiplus::Color(255, 25, 30, 40));
    gr.DrawString(L"PrivateShot In-RAM Demo (Keine Festplattendatei)", -1, &font, Gdiplus::PointF(30, 24), &dark);
    gr.DrawString(L"Hey Sarah, please review Marcus Vance before release.", -1, &font, Gdiplus::PointF(30, 68), &dark);
    gr.DrawString(L"First Name: Emma   Last Name: Weber", -1, &font, Gdiplus::PointF(30, 112), &dark);
    gr.DrawString(L"First Name: Lucas", -1, &font, Gdiplus::PointF(30, 156), &dark);
    gr.DrawString(L"Signed: Sarah J.   Doctor: Dr. Kowalski", -1, &font, Gdiplus::PointF(30, 200), &dark);
    gr.DrawString(L"Email: d.chen@acme.io   IBAN: DE89370400440532013000", -1, &font, Gdiplus::PointF(30, 244), &dark); // synthetic dummy test fixture
    gr.DrawString(L"Abteilung: Vertrieb   Mitarbeiter: M\u00FCller, Stefan  |  Tanja K\u00E4stner", -1, &font, Gdiplus::PointF(30, 294), &dark);

    g_app->img_w = w;
    g_app->img_h = h;
    g_app->last_ms = AdoptImageIntoEditor(false, 0, 0);
    RegisterNewActiveTraySlot(L"Demo");
    if (!auto_learned) {
        g_app->last_learn_banner.clear();
        g_app->last_banner_is_success = false;
    }
    InvalidateRect(g_app->hwnd, nullptr, FALSE);
}

} // namespace

#endif // PRIVATESHOT_WIN32_EDITOR_LAYOUT_H
