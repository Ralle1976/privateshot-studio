// The main window's paint pass and the offline help it can open.
// A part of the app's one translation unit: main_win32.cpp includes it in
// definition order, nothing else does.
#ifndef PRIVATESHOT_WIN32_MAIN_WINDOW_PAINT_H
#define PRIVATESHOT_WIN32_MAIN_WINDOW_PAINT_H

namespace {

void PaintMainWindow(HWND hwnd, HDC hdc, int cw, int ch) {
    (void)hwnd;
    if (!g_app || cw <= 0 || ch <= 0) return;
    LayoutUI(cw, ch);
    const v3::StudioLayoutInput in = BuildStudioLayoutInput(cw, ch);
    const auto& lo = g_app->studio_layout;
    const v3::StudioTheme st_theme = v3::MakeStudioTheme(g_app->dark_mode, g_app->cvd_mode, g_app->show_patterns);
    const UiTheme t = GetUiTheme(g_app->dark_mode, g_app->cvd_mode);
    const bool has_img = in.has_image;

    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, cw, ch);
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

    {
        Gdiplus::Graphics gr(memDC);
        gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        gr.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
        gr.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBilinear);

        gr.Clear(Gdiplus::Color(st_theme.win_bg));

        // 1. Single-row 48px Studio Header Bar
        v3::PaintStudioHeader(gr, lo, in, g_app->studio, st_theme);

        if (g_guard_ui.IsGuardTabActive()) {
            g_guard_ui.Paint(
                gr, cw, lo.header_h, ch - lo.status_h, std::max(1.0f, std::min(1.25f, g_app->ui_scale * 0.85f)),
                ToGuardThemePalette(t, g_app->dark_mode, g_app->cvd_mode, g_app->show_patterns)
            );
        } else {
            // 2. Dynamic 38px Context Properties Bar
            v3::PaintStudioContextBar(gr, lo, g_app->studio, st_theme);

            // 3. Center Studio Canvas Well
            Gdiplus::SolidBrush wellBr(Gdiplus::Color(st_theme.canvas_well));
            gr.FillRectangle(&wellBr, lo.canvas_rect);

            Gdiplus::FontFamily ff(L"Segoe UI");
            Gdiplus::SolidBrush mainBr(Gdiplus::Color(st_theme.text_main));
            Gdiplus::SolidBrush mutedBr(Gdiplus::Color(st_theme.text_sub));

            if (has_img) {
                // Clip image + overlays to canvas well
                Gdiplus::Region old_clip;
                gr.GetClip(&old_clip);
                gr.SetClip(lo.canvas_rect);

                const float sc = lo.canvas_scale;
                const float ox = lo.canvas_ox;
                const float oy = lo.canvas_oy;
                const int dw = std::max(1, static_cast<int>(std::round(g_app->img_w * sc)));
                const int dh = std::max(1, static_cast<int>(std::round(g_app->img_h * sc)));

                // Soft document elevation shadow
                FillRoundRect(gr, ox + 3.0f, oy + 5.0f, static_cast<float>(dw), static_cast<float>(dh), 4.0f,
                              Gdiplus::Color(g_app->dark_mode ? 115 : 42, 0, 0, 0));

                // WYSIWYG composited studio preview (or temporary unredacted Hold-to-Compare via Space)
                const bool peek_active = g_app->studio.compare_peek_active && !g_guard_ui.IsGuardTabActive();
                const bool have_preview = !peek_active && v3::EnsureStudioPreviewBuffer(
                    g_app->studio, g_app->raw_bgra, g_app->img_w, g_app->img_h, g_app->regions
                );
                const auto& disp_buf = (peek_active || !have_preview) ? g_app->raw_bgra : g_app->studio.preview_bgra;
                Gdiplus::Bitmap bmp(g_app->img_w, g_app->img_h, g_app->img_w * 4, PixelFormat32bppARGB,
                                    const_cast<uint8_t*>(disp_buf.data()));
                gr.DrawImage(&bmp, static_cast<int>(std::round(ox)), static_cast<int>(std::round(oy)), dw, dh);
                Gdiplus::Pen imgBorder(Gdiplus::Color(st_theme.surface_border), 1.0f);
                gr.DrawRectangle(&imgBorder, static_cast<int>(std::round(ox)), static_cast<int>(std::round(oy)), dw, dh);

                // Interactive CVD-safe region borders & status badges
                const BYTE rR = static_cast<BYTE>((st_theme.redact_col >> 16) & 0xFF);
                const BYTE rG = static_cast<BYTE>((st_theme.redact_col >> 8) & 0xFF);
                const BYTE rB = static_cast<BYTE>(st_theme.redact_col & 0xFF);
                const BYTE vR = static_cast<BYTE>((st_theme.review_col >> 16) & 0xFF);
                const BYTE vG = static_cast<BYTE>((st_theme.review_col >> 8) & 0xFF);
                const BYTE vB = static_cast<BYTE>(st_theme.review_col & 0xFF);
                const BYTE sR = static_cast<BYTE>((st_theme.safe_col >> 16) & 0xFF);
                const BYTE sG = static_cast<BYTE>((st_theme.safe_col >> 8) & 0xFF);
                const BYTE sB = static_cast<BYTE>(st_theme.safe_col & 0xFF);
                const bool use_pat = g_app->show_patterns || (g_app->cvd_mode == 4);
                Gdiplus::Pen haloPen(Gdiplus::Color(220, 255, 255, 255), 1.0f);

                for (size_t i = 0; i < g_app->regions.size(); ++i) {
                    const auto& r = g_app->regions[i];
                    const float rx = ox + static_cast<float>(r.x) * sc;
                    const float ry = oy + static_cast<float>(r.y) * sc;
                    const float rw = static_cast<float>(r.w) * sc;
                    const float rh = static_cast<float>(r.h) * sc;
                    const bool is_hov = (static_cast<int>(i) == g_app->hover_card_idx);

                    if (r.action == "REDACT") {
                        const v2::RedactionStyle rstyle = v2::StyleFromRegion(r);
                        Gdiplus::Pen pen(Gdiplus::Color(is_hov ? 255 : 205, rR, rG, rB), is_hov ? 2.4f : 1.5f);
                        if (rstyle == v2::RedactionStyle::SmartFill) {
                            pen.SetDashStyle(Gdiplus::DashStyleDash);
                        }
                        gr.DrawRectangle(&pen, rx, ry, rw, rh);
                        if (use_pat && rw >= 14.0f && rh >= 10.0f) {
                            Gdiplus::SolidBrush sqBr(Gdiplus::Color(255, rR, rG, rB));
                            gr.FillRectangle(&sqBr, rx, ry, 6.5f, 6.5f);
                            gr.DrawRectangle(&haloPen, rx, ry, 6.5f, 6.5f);
                        }
                        if (rstyle != v2::RedactionStyle::Blackout && rw >= 48.0f && rh >= 16.0f) {
                            Gdiplus::Font ftag(&ff, 8.8f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
                            Gdiplus::SolidBrush tagBg(Gdiplus::Color(195, 15, 23, 42));
                            Gdiplus::SolidBrush tagFg(Gdiplus::Color(255, 248, 250, 252));
                            const wchar_t* tag = (rstyle == v2::RedactionStyle::Pixelate)
                                ? L"PIXEL"
                                : (rstyle == v2::RedactionStyle::Blur ? L"BLUR" : L"SMART");
                            Gdiplus::RectF tr(rx + 8.0f, ry + 2.0f, 40.0f, 13.0f);
                            gr.FillRectangle(&tagBg, tr);
                            Gdiplus::StringFormat sfT;
                            sfT.SetAlignment(Gdiplus::StringAlignmentCenter);
                            sfT.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                            gr.DrawString(tag, -1, &ftag, tr, &sfT, &tagFg);
                        }
                    } else if (r.action == "REVIEW") {
                        const bool is_focused = (static_cast<int>(i) == g_app->studio.focused_review_idx);
                        const int fill_alpha = peek_active ? 10 : (is_focused ? 84 : (is_hov ? 96 : 52));
                        Gdiplus::SolidBrush fb(Gdiplus::Color(static_cast<BYTE>(fill_alpha), vR, vG, vB));
                        Gdiplus::Pen pen(Gdiplus::Color(255, vR, vG, vB), (is_hov || is_focused) ? 2.4f : 1.8f);
                        pen.SetDashStyle(Gdiplus::DashStyleDash);
                        gr.FillRectangle(&fb, rx, ry, rw, rh);
                        gr.DrawRectangle(&pen, rx, ry, rw, rh);
                        if (use_pat && rw >= 14.0f && rh >= 10.0f) {
                            Gdiplus::PointF tri[3] = { {rx + 4.5f, ry + 0.5f}, {rx + 8.5f, ry + 7.5f}, {rx + 0.5f, ry + 7.5f} };
                            Gdiplus::SolidBrush trBr(Gdiplus::Color(255, vR, vG, vB));
                            gr.FillPolygon(&trBr, tri, 3);
                            gr.DrawPolygon(&haloPen, tri, 3);
                        }
                        if (is_focused) {
                            Gdiplus::Pen focusPen(Gdiplus::Color(st_theme.accent_cyan), 2.8f);
                            gr.DrawRectangle(&focusPen, rx - 3.0f, ry - 3.0f, rw + 6.0f, rh + 6.0f);
                            const float pill_w = 216.0f;
                            const float pill_h = 20.0f;
                            const float px0 = std::max(lo.canvas_rect.X + 8.0f,
                                                       std::min(rx, lo.canvas_rect.X + lo.canvas_rect.Width - pill_w - 8.0f));
                            const float py0 = (ry - pill_h - 6.0f >= lo.canvas_rect.Y + 4.0f)
                                ? (ry - pill_h - 6.0f) : (ry + rh + 6.0f);
                            FillRoundRect(gr, px0, py0, pill_w, pill_h, 5.0f, Gdiplus::Color(242, 15, 23, 42));
                            DrawRoundRect(gr, px0, py0, pill_w, pill_h, 5.0f, Gdiplus::Color(st_theme.accent_cyan), 1.3f);
                            Gdiplus::Font fFoc(&ff, 10.2f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
                            Gdiplus::SolidBrush focFg(Gdiplus::Color(0xFFFFFFFFu));
                            Gdiplus::StringFormat sfFoc;
                            sfFoc.SetAlignment(Gdiplus::StringAlignmentCenter);
                            sfFoc.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                            ui::DrawText(gr, L"Enter: Schw\u00E4rzen  |  Entf: Frei", fFoc,
                                         Gdiplus::RectF(px0 + 4.0f, py0, pill_w - 8.0f, pill_h), &sfFoc, &focFg);
                        }
                    } else if (r.action == "SAFE" && g_app->show_safe) {
                        Gdiplus::SolidBrush fb(Gdiplus::Color(is_hov ? 56 : 24, sR, sG, sB));
                        Gdiplus::Pen pen(Gdiplus::Color(215, sR, sG, sB), is_hov ? 2.0f : 1.3f);
                        pen.SetDashStyle(Gdiplus::DashStyleDot);
                        gr.FillRectangle(&fb, rx, ry, rw, rh);
                        gr.DrawRectangle(&pen, rx, ry, rw, rh);
                    }
                }

                // Rubberband for manual redaction / right-click safe-release drag
                if (g_app->dragging_manual) {
                    const int x1 = std::min(g_app->drag_start_img.x, g_app->drag_end_img.x);
                    const int y1 = std::min(g_app->drag_start_img.y, g_app->drag_end_img.y);
                    const int x2 = std::max(g_app->drag_start_img.x, g_app->drag_end_img.x);
                    const int y2 = std::max(g_app->drag_start_img.y, g_app->drag_end_img.y);
                    Gdiplus::HatchBrush hb(Gdiplus::HatchStyleForwardDiagonal, Gdiplus::Color(150, rR, rG, rB), Gdiplus::Color(55, rR, rG, rB));
                    Gdiplus::Pen pen(Gdiplus::Color(255, rR, rG, rB), 2.0f);
                    gr.FillRectangle(&hb, ox + x1 * sc, oy + y1 * sc, (x2 - x1) * sc, (y2 - y1) * sc);
                    gr.DrawRectangle(&pen, ox + x1 * sc, oy + y1 * sc, (x2 - x1) * sc, (y2 - y1) * sc);
                }
                if (g_app->dragging_safe &&
                    (std::abs(g_app->drag_end_img.x - g_app->drag_start_img.x) >= 5 ||
                     std::abs(g_app->drag_end_img.y - g_app->drag_start_img.y) >= 5)) {
                    const int x1 = std::min(g_app->drag_start_img.x, g_app->drag_end_img.x);
                    const int y1 = std::min(g_app->drag_start_img.y, g_app->drag_end_img.y);
                    const int x2 = std::max(g_app->drag_start_img.x, g_app->drag_end_img.x);
                    const int y2 = std::max(g_app->drag_start_img.y, g_app->drag_end_img.y);
                    Gdiplus::HatchBrush hbSafe(Gdiplus::HatchStyleBackwardDiagonal, Gdiplus::Color(155, sR, sG, sB), Gdiplus::Color(48, sR, sG, sB));
                    Gdiplus::Pen penSafe(Gdiplus::Color(255, sR, sG, sB), 2.0f);
                    penSafe.SetDashStyle(Gdiplus::DashStyleDash);
                    gr.FillRectangle(&hbSafe, ox + x1 * sc, oy + y1 * sc, (x2 - x1) * sc, (y2 - y1) * sc);
                    gr.DrawRectangle(&penSafe, ox + x1 * sc, oy + y1 * sc, (x2 - x1) * sc, (y2 - y1) * sc);
                }

                // Selection outline, Bezier handles, rubberband annotation & Crop overlay
                v3::PaintStudioSelectionOverlay(gr, lo, g_app->studio, st_theme, g_app->img_w, g_app->img_h);

                gr.SetClip(&old_clip);

                // File-Guard edit row and status banner paint OVER the picture:
                // in the explicit view the picture can slide up under their rows,
                // and no image content may cover them (invariant 5).
                if (in.guard_edit_active) {
                    Gdiplus::Font fGb(&ff, 11.2f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
                    Gdiplus::StringFormat sfC;
                    sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
                    sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                    FillRoundRect(gr, lo.guard_replace_rect.X, lo.guard_replace_rect.Y, lo.guard_replace_rect.Width, lo.guard_replace_rect.Height, 6.0f, Gdiplus::Color(st_theme.safe_col));
                    Gdiplus::SolidBrush gFg(Gdiplus::Color(v3::ContrastTextForBg(st_theme.safe_col)));
                    gr.DrawString(L"Originaldatei geschw\u00E4rzt ersetzen", -1, &fGb, lo.guard_replace_rect, &sfC, &gFg);
                    FillRoundRect(gr, lo.guard_back_rect.X, lo.guard_back_rect.Y, lo.guard_back_rect.Width, lo.guard_back_rect.Height, 6.0f, Gdiplus::Color(st_theme.surface_bg));
                    DrawRoundRect(gr, lo.guard_back_rect.X, lo.guard_back_rect.Y, lo.guard_back_rect.Width, lo.guard_back_rect.Height, 6.0f, Gdiplus::Color(st_theme.surface_border), 1.0f);
                    gr.DrawString(L"Zur\u00FCck zum W\u00E4chter", -1, &fGb, lo.guard_back_rect, &sfC, &mainBr);
                }
                if (in.canvas_banner) {
                    const float bx = lo.canvas_banner_rect.X;
                    const float by = lo.canvas_banner_rect.Y;
                    const float bw = lo.canvas_banner_rect.Width;
                    const float bh = lo.canvas_banner_rect.Height;
                    const bool banner_is_warning =
                        !g_app->lfm_scanning &&
                        !g_app->last_banner_is_success &&
                        (g_app->last_learn_banner.find(L'\u26A0') != std::wstring::npos);
                    uint32_t bg_c = st_theme.accent_cyan_bg;
                    uint32_t brd_c = st_theme.accent_cyan;
                    uint32_t fg_c = st_theme.accent_cyan_fg;
                    float brd_w = 1.0f;
                    if (g_app->lfm_scanning) {
                        bg_c = st_theme.primary_bg;
                        brd_c = st_theme.accent_cyan;
                        fg_c = 0xFFFFFFFFu;
                    } else if (banner_is_warning) {
                        bg_c = (g_app->cvd_mode == 0)
                            ? (g_app->dark_mode ? 0xFF352610u : 0xFFFEF3C7u)
                            : st_theme.surface_bg;
                        brd_c = st_theme.review_col;
                        fg_c = (g_app->cvd_mode == 0)
                            ? (g_app->dark_mode ? 0xFFFDE68Au : 0xFF78350Fu)
                            : st_theme.text_main;
                        brd_w = 1.3f;
                    }
                    FillRoundRect(gr, bx, by, bw, bh, 6.0f, Gdiplus::Color(bg_c));
                    DrawRoundRect(gr, bx, by, bw, bh, 6.0f, Gdiplus::Color(brd_c), brd_w);
                    Gdiplus::Font fBan(&ff, 11.2f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
                    // Braces: with parentheses this is a declaration of a function banFg(Gdiplus::Color fg_c).
                    Gdiplus::SolidBrush banFg{Gdiplus::Color(fg_c)};
                    Gdiplus::StringFormat sfVC;
                    sfVC.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                    sfVC.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
                    sfVC.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                    if (g_app->lfm_scanning) {
                        wchar_t progBuf[240];
                        swprintf_s(progBuf, L"LFM3 d1-2B-ONNX Tiefenscan l\u00E4uft lokal im RAM (0 Sockets) \u2014 %.1f s ...", g_app->lfm_elapsed_sec);
                        ui::DrawText(gr, progBuf, fBan, Gdiplus::RectF(bx + 12.0f, by, bw - 24.0f, bh), &sfVC, &banFg);
                    } else {
                        ui::DrawText(gr, g_app->last_learn_banner.c_str(), fBan, Gdiplus::RectF(bx + 12.0f, by, bw - 24.0f, bh), &sfVC, &banFg);
                    }
                }

                // Live 9x9 Pipette Magnifier Loupe (clipped inside canvas well)
                v3::PaintPipetteLoupe(gr, lo, g_app->studio, st_theme, disp_buf, g_app->img_w, g_app->img_h);

                // Prominent non-export warning pill while Hold-to-Compare (Space) is active
                if (peek_active) {
                    const float pw = std::min(lo.canvas_rect.Width - 28.0f, 444.0f);
                    const float ph = 28.0f;
                    const float px0 = lo.canvas_rect.X + (lo.canvas_rect.Width - pw) * 0.5f;
                    float py0 = lo.canvas_rect.Y + 10.0f;
                    if (in.guard_edit_active) py0 += 36.0f;
                    if (in.canvas_banner) py0 += 32.0f;
                    FillRoundRect(gr, px0, py0, pw, ph, 7.0f, Gdiplus::Color(240, 185, 28, 28));
                    DrawRoundRect(gr, px0, py0, pw, ph, 7.0f, Gdiplus::Color(0xFFFCA5A5u), 1.4f);
                    Gdiplus::Font fPeek(&ff, 11.2f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
                    Gdiplus::SolidBrush peekFg(Gdiplus::Color(0xFFFFFFFFu));
                    Gdiplus::StringFormat sfPk;
                    sfPk.SetAlignment(Gdiplus::StringAlignmentCenter);
                    sfPk.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                    ui::DrawText(gr, L"\u26A0 ORIGINAL-VORSCHAU (ungeschw\u00E4rzt) \u2014 Leertaste loslassen",
                                 fPeek, Gdiplus::RectF(px0 + 8.0f, py0, pw - 16.0f, ph), &sfPk, &peekFg);
                }
            } else {
                // Clean empty-state hero cards inside Studio canvas
                Gdiplus::StringFormat sfC;
                sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
                const float cx0 = lo.canvas_rect.X;
                const float cy0 = lo.canvas_rect.Y;
                const float cw_box = lo.canvas_rect.Width;
                const float ch_box = lo.canvas_rect.Height;

                const float hero_top = cy0 + std::max(24.0f, (ch_box - 280.0f) * 0.5f - 18.0f);
                const float pill_w = std::min(cw_box - 40.0f, 380.0f);
                FillRoundRect(gr, cx0 + (cw_box - pill_w) * 0.5f, hero_top, pill_w, 26.0f, 13.0f, Gdiplus::Color(st_theme.surface_bg));
                DrawRoundRect(gr, cx0 + (cw_box - pill_w) * 0.5f, hero_top, pill_w, 26.0f, 13.0f, Gdiplus::Color(st_theme.accent_cyan), 1.0f);
                Gdiplus::Font fPill(&ff, 11.2f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
                Gdiplus::SolidBrush pillTxtBr(Gdiplus::Color(st_theme.accent_cyan_fg));
                gr.DrawString(L"Offline gesch\u00FCtzt \u2022 0 Netzwerk-DLLs \u2022 Nur im RAM", -1, &fPill,
                              Gdiplus::RectF(cx0, hero_top + 4.0f, cw_box, 20.0f), &sfC, &pillTxtBr);

                Gdiplus::StringFormat sfHero;
                sfHero.SetAlignment(Gdiplus::StringAlignmentCenter);
                sfHero.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                const float hero_pt = (cw_box < 620.0f) ? 16.0f : 20.0f;
                Gdiplus::Font fHero(&ff, hero_pt, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
                gr.DrawString(L"PrivateShot v" PRIVATESHOT_VERSION_WSTR L" Studio \u2014 Erfassen, Schw\u00E4rzen & Annotieren", -1, &fHero,
                              Gdiplus::RectF(cx0 + 16.0f, hero_top + 34.0f, std::max(120.0f, cw_box - 32.0f), 42.0f), &sfHero, &mainBr);

                Gdiplus::Font fCardT(&ff, 13.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
                Gdiplus::Font fCardD(&ff, 11.2f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
                Gdiplus::Font fBadge(&ff, 10.2f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

                for (const auto& hc : g_app->hero_cards) {
                    const bool hov = (g_app->hover_hero_id == hc.id);
                    // Second-row actions are flat buttons (34 px): no icon tile and
                    // no second text line. "Open file" is the filled primary one.
                    if (hc.id == ID_BTN_DEMO || hc.id == ID_BTN_OPEN_FILE) {
                        const bool primary = (hc.id == ID_BTN_OPEN_FILE);
                        if (primary) {
                            FillRoundRect(gr, hc.rect.X, hc.rect.Y, hc.rect.Width, hc.rect.Height, 7.0f,
                                          Gdiplus::Color(hov ? st_theme.primary_hover : st_theme.primary_bg));
                        } else {
                            FillRoundRect(gr, hc.rect.X, hc.rect.Y, hc.rect.Width, hc.rect.Height, 7.0f,
                                          Gdiplus::Color(hov ? st_theme.surface_hover : st_theme.surface_bg));
                            DrawRoundRect(gr, hc.rect.X, hc.rect.Y, hc.rect.Width, hc.rect.Height, 7.0f,
                                          Gdiplus::Color(hov ? st_theme.accent_cyan : st_theme.surface_border), 1.0f);
                        }
                        Gdiplus::SolidBrush primaryBr(Gdiplus::Color(255, 255, 255));
                        Gdiplus::Font fFlat(&ff, 12.5f, primary ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
                        Gdiplus::StringFormat sfMid;
                        sfMid.SetAlignment(Gdiplus::StringAlignmentCenter);
                        sfMid.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                        gr.DrawString(hc.title.c_str(), -1, &fFlat, hc.rect, &sfMid, primary ? &primaryBr : &mutedBr);
                        continue;
                    }
                    FillRoundRect(gr, hc.rect.X, hc.rect.Y, hc.rect.Width, hc.rect.Height, 10.0f,
                                  Gdiplus::Color(hov ? st_theme.surface_hover : st_theme.surface_bg));
                    DrawRoundRect(gr, hc.rect.X, hc.rect.Y, hc.rect.Width, hc.rect.Height, 10.0f,
                                  Gdiplus::Color(hov ? st_theme.accent_cyan : st_theme.surface_border), hov ? 1.5f : 1.0f);
                    FillRoundRect(gr, hc.rect.X + 14.0f, hc.rect.Y + 14.0f, 32.0f, 32.0f, 7.0f, Gdiplus::Color(st_theme.accent_cyan_bg));
                    DrawVectorIcon(gr, hc.id, hc.rect.X + 30.0f, hc.rect.Y + 30.0f, 16.0f, Gdiplus::Color(st_theme.accent_cyan_fg));
                    if (!hc.badge.empty()) {
                        Gdiplus::SolidBrush bBr(Gdiplus::Color(st_theme.text_muted));
                        Gdiplus::StringFormat sfR;
                        sfR.SetAlignment(Gdiplus::StringAlignmentFar);
                        ui::DrawText(gr, hc.badge.c_str(), fBadge,
                                     Gdiplus::RectF(hc.rect.X + 50.0f, hc.rect.Y + 20.0f, std::max(20.0f, hc.rect.Width - 62.0f), 18.0f), &sfR, &bBr);
                    }
                    gr.DrawString(hc.title.c_str(), -1, &fCardT,
                                  Gdiplus::RectF(hc.rect.X + 14.0f, hc.rect.Y + 54.0f, hc.rect.Width - 28.0f, 22.0f), nullptr, &mainBr);
                    gr.DrawString(hc.desc.c_str(), -1, &fCardD,
                                  Gdiplus::RectF(hc.rect.X + 14.0f, hc.rect.Y + 78.0f, hc.rect.Width - 28.0f, std::max(20.0f, hc.rect.Height - 84.0f)), nullptr, &mutedBr);
                }
            }

            // 4. Right Collapsible Studio Sidebar (DSGVO-Schutz + Ebenen)
            v3::PaintStudioSidebar(gr, lo, in, g_app->studio, st_theme, g_app->regions, g_app->show_safe, g_app->hover_card_idx);

            // 4b. Optional bottom 64px RAM Session-Tray (>= 2 captures only)
            v3::PaintStudioSessionTray(gr, lo, in, g_app->studio, st_theme);

            // 5. Left 54px Tool Rail (painted after canvas so hover tooltips float cleanly above canvas!)
            v3::PaintStudioToolRail(gr, lo, g_app->studio, st_theme);

            // 6. Floating HSV/Hex/RGB Color-Picker Popover (top-most layer!)
            v3::PaintColorPickerPopover(gr, lo, g_app->studio, st_theme);
        }

        // 7. Slim 28px Status Bar
        std::string net_rep;
        const bool net_ok = g_app->engine.VerifyZeroNetworkActivity(net_rep);
        std::wstring hk_st = FormatHotkeyLabel(g_app->hotkey_mods, g_app->hotkey_vk, true);
        if (g_app->hotkey_conflict) hk_st += L" \u26A0";
        v3::PaintStudioStatusBar(
            gr, lo, g_app->studio, st_theme,
            g_app->img_w, g_app->img_h, has_img, g_app->raw_zeroed, net_ok, hk_st
        );

        // 8. Non-blocking Toast notification
        if (v2::ToastVisible(g_app->toast)) {
            Gdiplus::FontFamily ff(L"Segoe UI");
            const float tw = std::min(static_cast<float>(cw) - 80.0f, 520.0f);
            const float th = 36.0f;
            const float tx = lo.canvas_rect.X + (lo.canvas_rect.Width - tw) * 0.5f;
            const float ty = static_cast<float>(ch - lo.status_h) - lo.tray_strip_rect.Height - th - 14.0f;
            const uint32_t col = g_app->toast.success ? st_theme.safe_col : st_theme.redact_col;
            FillRoundRect(gr, tx, ty, tw, th, 8.0f, Gdiplus::Color(238, 15, 23, 42));
            DrawRoundRect(gr, tx, ty, tw, th, 8.0f, Gdiplus::Color(col), 1.4f);
            Gdiplus::Font fToast(&ff, 11.8f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::SolidBrush toastFg(Gdiplus::Color(0xFFF8FAFCu));
            Gdiplus::StringFormat sfToast;
            sfToast.SetAlignment(Gdiplus::StringAlignmentCenter);
            sfToast.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            ui::DrawText(gr, g_app->toast.text.c_str(), fToast, Gdiplus::RectF(tx + 12.0f, ty, tw - 24.0f, th), &sfToast, &toastFg);
        }
    }

    BitBlt(hdc, 0, 0, cw, ch, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

void OpenHelpHtml(HWND owner_hwnd) {
    wchar_t exe_path[MAX_PATH] = {0};
    GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
    std::wstring dir(exe_path);
    size_t pos = dir.find_last_of(L"\\/");
    std::wstring app_dir = (pos != std::wstring::npos) ? dir.substr(0, pos) : std::wstring(L".");
    // Only the manual next to the executable may be handed to the shell. A relative
    // fallback would resolve against the current working directory, which is not
    // guaranteed to be the installation folder.
    std::wstring help_path = app_dir + L"\\PrivateShot_Hilfe.html";

    DWORD attr = GetFileAttributesW(help_path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY)) {
        MessageBoxW(owner_hwnd, L"PrivateShot_Hilfe.html wurde nicht neben der Anwendung gefunden.", L"PrivateShot Hilfe", MB_OK | MB_ICONWARNING);
        return;
    }
    // Extension check: the shell must never receive anything but the shipped HTML manual.
    if (help_path.size() < 5 || _wcsicmp(help_path.c_str() + help_path.size() - 5, L".html") != 0) {
        MessageBoxW(owner_hwnd, L"Die Hilfedatei hat einen unerwarteten Dateityp und wird nicht ge\u00F6ffnet.", L"PrivateShot Hilfe", MB_OK | MB_ICONWARNING);
        return;
    }
    HINSTANCE rc = ShellExecuteW(owner_hwnd, L"open", help_path.c_str(), nullptr, app_dir.c_str(), SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(rc) <= 32) {
        MessageBoxW(owner_hwnd, L"Die Offline-Hilfe konnte nicht im Standardbrowser ge\u00F6ffnet werden.", L"PrivateShot Hilfe", MB_OK | MB_ICONWARNING);
    }
}

} // namespace

#endif // PRIVATESHOT_WIN32_MAIN_WINDOW_PAINT_H
