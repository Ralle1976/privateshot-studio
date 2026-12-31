// User learning: pending edits, keeping them over a reclassification, the
// learn-step dialog and the commit of the learning on screen.
// A part of the app's one translation unit: main_win32.cpp includes it in
// definition order, nothing else does.
#ifndef PRIVATESHOT_WIN32_LEARNING_UI_H
#define PRIVATESHOT_WIN32_LEARNING_UI_H

namespace {

bool HasPendingUserLearningEdits() {
    if (!g_app || g_app->raw_zeroed || g_app->raw_bgra.empty() || g_app->last_tokens.empty()) return false;
    if (g_app->has_uncommitted_learning) return true;
    if (g_app->regions.size() != g_app->initial_regions.size()) return true;
    for (size_t i = 0; i < g_app->regions.size(); ++i) {
        const auto& cur = g_app->regions[i];
        const auto& ini = g_app->initial_regions[i];
        if (cur.data_type == "MANUAL_REDACTION") return true;
        if (cur.action != ini.action || cur.x != ini.x || cur.y != ini.y || cur.w != ini.w || cur.h != ini.h) {
            return true;
        }
    }
    return false;
}

// The banner of a learning step whose profile could not be written: the warning in
// front of the text that follows it, or alone when nothing follows. The text alone
// when the profile took the step.
// A learning that stays in RAM must not look like one that was stored - the user
// would believe the corrections come back at the next start.
std::wstring LearningProfileWarning(bool profile_written, const std::wstring& follows) {
    if (profile_written) return follows;
    if (follows.empty()) return ui::Str(ui::UiKey::LearningNotWrittenPlain);
    return ui::Str(ui::UiKey::LearningNotWrittenAfter, follows);
}

void PreserveUserEditsOnReclassify(
    const std::vector<PS_Region>& old_regs,
    const std::vector<PS_Token>& tokens,
    std::vector<PS_Region>& refreshed
) {
    auto inter_area = [](const PS_Region& a, const PS_Region& b) -> int {
        int ox1 = std::max(a.x, b.x), oy1 = std::max(a.y, b.y);
        int ox2 = std::min(a.x + a.w, b.x + b.w), oy2 = std::min(a.y + a.h, b.y + b.h);
        if (ox2 <= ox1 || oy2 <= oy1) return 0;
        return (ox2 - ox1) * (oy2 - oy1);
    };
    auto frac_of_target = [&](const PS_Region& target, const PS_Region& cover) -> float {
        int a = std::max(1, target.w * target.h);
        return static_cast<float>(inter_area(target, cover)) / static_cast<float>(a);
    };
    auto overlap_min_frac = [&](const PS_Region& a, const PS_Region& b) -> float {
        int a_min = std::max(1, std::min(a.w * a.h, b.w * b.h));
        return static_cast<float>(inter_area(a, b)) / static_cast<float>(a_min);
    };

    int max_id = 0;
    for (const auto& rr : refreshed) max_id = std::max(max_id, rr.id + 1);

    std::vector<PS_Region> extra_preserved;
    for (const auto& old_r : old_regs) {
        if (old_r.user_overridden && old_r.action == "SAFE") {
            for (auto& nr : refreshed) {
                if (nr.action != "SAFE" && overlap_min_frac(old_r, nr) >= 0.65f) {
                    nr.action = "SAFE";
                    nr.user_overridden = false;
                    nr.reason = "Gelernte Hash-Regel: Als sicher gemerkt";
                }
            }
            continue;
        }
        bool is_manual = (old_r.data_type == "MANUAL_REDACTION" || old_r.data_type == "LEARNED_MANUAL_BOX");
        bool is_lfm = (old_r.reason.find("LFM") != std::string::npos);
        bool keep_redact = (old_r.action == "REDACT" && (old_r.user_overridden || is_manual || is_lfm));
        if (!keep_redact) continue;

        for (auto& nr : refreshed) {
            const bool was_parked = !nr.policy_prev_action.empty();
            if (!is_manual && old_r.user_overridden && frac_of_target(nr, old_r) >= 0.80f &&
                frac_of_target(old_r, nr) < 0.85f) {
                // Keep exact user-resized / moved dimensions on edited auto-regions without creating duplicates
                nr.x = old_r.x; nr.y = old_r.y; nr.w = old_r.w; nr.h = old_r.h;
                nr.action = "REDACT";
                nr.policy_prev_action.clear();
                nr.user_overridden = was_parked;
                nr.reason = "Manuell angepasst (Muster gelernt)";
            } else if (!is_manual && old_r.user_overridden && old_r.action == "REDACT" &&
                       nr.action == "REDACT" && frac_of_target(old_r, nr) >= 0.80f) {
                // Preserve full union when re-classification grew to cover the resized manual box + newly learned partner
                int ux1 = std::min(nr.x, old_r.x), uy1 = std::min(nr.y, old_r.y);
                int ux2 = std::max(nr.x + nr.w, old_r.x + old_r.w), uy2 = std::max(nr.y + nr.h, old_r.y + old_r.h);
                nr.x = ux1; nr.y = uy1; nr.w = ux2 - ux1; nr.h = uy2 - uy1;
                nr.user_overridden = was_parked;
            } else if (nr.action != "REDACT" && frac_of_target(nr, old_r) >= 0.65f &&
                       (old_r.user_overridden || overlap_min_frac(old_r, nr) >= 0.65f)) {
                nr.action = "REDACT";
                nr.policy_prev_action.clear();
                nr.user_overridden = was_parked;
                nr.reason = "Manuell best\u00E4tigt (Muster gelernt)";
            }
        }

        // Check against old_r's OWN area so a small sub-box inside a wide manual box never discards old_r!
        bool single_match = false;
        for (const auto& nr : refreshed) {
            if (nr.action == "REDACT" && frac_of_target(old_r, nr) >= 0.85f &&
                (!old_r.user_overridden || frac_of_target(nr, old_r) >= 0.70f)) {
                single_match = true;
                break;
            }
        }

        bool bulk_all_tokens_covered = false;
        if (!single_match && is_manual && !tokens.empty()) {
            int cov_cnt = 0;
            bool all_cov = true;
            for (const auto& tk : tokens) {
                int cx = tk.x + tk.w / 2, cy = tk.y + tk.h / 2;
                if (cx >= old_r.x - 2 && cx <= old_r.x + old_r.w + 2 &&
                    cy >= old_r.y - 2 && cy <= old_r.y + old_r.h + 2) {
                    ++cov_cnt;
                    bool tok_red = false;
                    for (const auto& nr : refreshed) {
                        if (nr.action == "REDACT" &&
                            cx >= nr.x - 3 && cx <= nr.x + nr.w + 3 &&
                            cy >= nr.y - 3 && cy <= nr.y + nr.h + 3) {
                            tok_red = true;
                            break;
                        }
                    }
                    if (!tok_red) {
                        all_cov = false;
                        break;
                    }
                }
            }
            if (cov_cnt >= 4 && all_cov) bulk_all_tokens_covered = true;
        }

        if (!single_match && !bulk_all_tokens_covered) {
            PS_Region keep = old_r;
            keep.id = max_id++;
            keep.action = "REDACT";
            keep.user_overridden = false;
            if (keep.data_type == "MANUAL_REDACTION") {
                keep.data_type = "LEARNED_MANUAL_BOX";
                keep.reason = "Manuell geschw\u00E4rzt (Muster bereits gelernt)";
            } else if (!is_lfm) {
                keep.reason = "Manuell best\u00E4tigt (Muster gelernt)";
            }
            extra_preserved.push_back(keep);
        }
    }

    if (!extra_preserved.empty()) {
        refreshed.insert(refreshed.begin(), extra_preserved.begin(), extra_preserved.end());
    }
}

struct LearnStepDialogInfo {
    bool learned = false;
    int manual_boxes = 0;
    int red_overrides = 0;
    int safe_overrides = 0;
    int delta_lfm = 0;
    int delta_hashes = 0;
    int new_regexes = 0;
    int prev_redact_count = 0;
    int after_redact_count = 0;
    int total_commits = 0;
    bool saved = true;  // the profile took the step; false says so in the subtitle
};

struct LearnStepDialogState {
    LearnStepDialogInfo info{};
    int hover_id = 0; // 1=KI-Details/Zentrum, 2=Neu scannen (Test), 3=OK/Verstanden
    int action = 0;   // 0=OK/Close, 1=Rescan, 2=OpenF8
    bool done = false;
    Gdiplus::RectF rc_f8{};
    Gdiplus::RectF rc_rescan{};
    Gdiplus::RectF rc_ok{};
};

void PaintLearnStepDialog(HWND hwnd, HDC hdc, LearnStepDialogState* st) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    int cw = rc.right, ch = rc.bottom;
    if (cw <= 0 || ch <= 0 || !st || !g_app) return;

    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, cw, ch);
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

    {
        const UiTheme t = GetUiTheme(g_app->dark_mode, g_app->cvd_mode);
        float s = std::min(1.45f, g_app->ui_scale);
        float pad = 20.0f * s;
        float inner_w = static_cast<float>(cw) - pad * 2.0f;

        Gdiplus::Graphics gr(memDC);
        gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        gr.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
        gr.Clear(Gdiplus::Color(t.win_bg));
        const bool learned_unsaved = st->info.learned && !st->info.saved;
        uint32_t frame_col = learned_unsaved ? t.review_col : (st->info.learned ? t.safe_col : t.primary_bg);
        DrawRoundRect(gr, 1.0f, 1.0f, static_cast<float>(cw - 2), static_cast<float>(ch - 2), 10.0f, Gdiplus::Color(frame_col), 2.0f);

        // Header strip
        float hdr_h = (learned_unsaved ? 82.0f : 68.0f) * s;
        Gdiplus::SolidBrush hdrBr(Gdiplus::Color(t.toolbar_bg));
        gr.FillRectangle(&hdrBr, 2.0f, 2.0f, static_cast<float>(cw - 4), hdr_h);
        Gdiplus::Pen divPen(Gdiplus::Color(t.divider), 1.0f);
        gr.DrawLine(&divPen, 2.0f, hdr_h + 2.0f, static_cast<float>(cw - 2), hdr_h + 2.0f);

        FillRoundRect(gr, pad, 14.0f * s, 42.0f * s, 42.0f * s, 9.0f * s, Gdiplus::Color(frame_col));
        DrawVectorIcon(gr, st->info.learned ? ID_BTN_LEARN_NOW : ID_BTN_SHORTCUTS_AI,
                       pad + 21.0f * s, 35.0f * s, 21.0f * s, Gdiplus::Color(v3::ContrastTextForBg(frame_col)));

        Gdiplus::FontFamily ff(L"Segoe UI");
        Gdiplus::Font fTitle(&ff, 16.8f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fSub(&ff, 11.4f * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font fKey(&ff, 11.4f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fVal(&ff, 11.3f * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font fBtn(&ff, 11.8f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

        Gdiplus::SolidBrush mainBr{Gdiplus::Color(t.text_main)};
        Gdiplus::SolidBrush subBr{Gdiplus::Color(t.text_sub)};
        Gdiplus::SolidBrush accBr{Gdiplus::Color(frame_col)};
        Gdiplus::SolidBrush whiteBr{Gdiplus::Color(0xFFFFFFFF)};

        std::wstring title_txt = learned_unsaved
            ? ui::Str(ui::UiKey::LearningNotWrittenTitle)
            : std::wstring(st->info.learned
                ? L"Lernschritt erfolgreich ausgef\u00FChrt"
                : L"Noch keine neuen Korrekturen zum Lernen");
        std::wstring sub_txt = st->info.learned
            ? L"System-1 KI-Ged\u00E4chtnis lokal aktualisiert  \u2022  0 Klartext-Namen gespeichert"
            : L"Auf dem aktuellen Bild wurden seit der Analyse noch keine Bereiche ge\u00E4ndert.";
        if (!st->info.saved) {
            sub_txt = ui::Str(ui::UiKey::LearningNotWritten, ui::Num(st->info.delta_hashes), ui::Num(st->info.new_regexes));
        }
        const float hdr_txt_x = pad + 54.0f * s;
        const float hdr_txt_w = std::max(40.0f, static_cast<float>(cw) - hdr_txt_x - pad);
        Gdiplus::StringFormat sfTitle;
        sfTitle.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        sfTitle.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        gr.DrawString(title_txt.c_str(), -1, &fTitle, Gdiplus::RectF(hdr_txt_x, 12.0f * s, hdr_txt_w, 24.0f * s), &sfTitle, &mainBr);
        Gdiplus::StringFormat sfSub;
        sfSub.SetTrimming(Gdiplus::StringTrimmingEllipsisWord);
        ui::DrawText(gr, sub_txt.c_str(), fSub, Gdiplus::RectF(hdr_txt_x, 38.0f * s, hdr_txt_w, hdr_h - 40.0f * s), &sfSub, &accBr);

        float card_y = hdr_h + 14.0f * s;
        float card_h = static_cast<float>(ch) - card_y - 58.0f * s;
        FillRoundRect(gr, pad, card_y, inner_w, card_h, 8.0f * s, Gdiplus::Color(t.card_bg));
        DrawRoundRect(gr, pad, card_y, inner_w, card_h, 8.0f * s, Gdiplus::Color(t.card_border), 1.0f);

        if (st->info.learned) {
            std::wstring in_parts;
            if (st->info.manual_boxes > 0) {
                in_parts += std::to_wstring(st->info.manual_boxes) + L" manuelle Box(en)";
            }
            if (st->info.red_overrides > 0) {
                if (!in_parts.empty()) in_parts += L"  \u2022  ";
                in_parts += std::to_wstring(st->info.red_overrides) + L" Rot-Best\u00E4tigung(en)";
            }
            if (st->info.safe_overrides > 0) {
                if (!in_parts.empty()) in_parts += L"  \u2022  ";
                in_parts += std::to_wstring(st->info.safe_overrides) + L" Gr\u00FCn-Freigabe(n)";
            }
            if (st->info.delta_lfm > 0) {
                if (!in_parts.empty()) in_parts += L"  \u2022  ";
                in_parts += std::to_wstring(st->info.delta_lfm) + L" LFM-3 Transfer(s)";
            }
            if (in_parts.empty()) in_parts = L"Bearbeitete Regionen & Kontext-Gewichte";

            wchar_t mem_buf[200];
            swprintf_s(
                mem_buf,
                L"+%d Einweg-Hashes (64-Bit)  \u2022  +%d Code-Regex (\\d)  \u2022  Lerndurchlauf #%d",
                st->info.delta_hashes,
                st->info.new_regexes,
                st->info.total_commits
            );

            int extra_red = std::max(0, st->info.after_redact_count - st->info.prev_redact_count);
            wchar_t eff_buf[240];
            if (extra_red > 0) {
                swprintf_s(
                    eff_buf,
                    L"\u2713 +%d weitere passende Stellen wurden auf diesem Bild sofort automatisch mitgeschw\u00E4rzt (jetzt %d rot). Alle Korrekturen blieben erhalten.",
                    extra_red,
                    st->info.after_redact_count
                );
            } else {
                swprintf_s(
                    eff_buf,
                    L"\u2713 Alle %d Schw\u00E4rzungen & Korrekturen auf diesem Bild blieben 1:1 erhalten.",
                    st->info.after_redact_count
                );
            }

            const struct { const wchar_t* k; std::wstring v; bool highlight; } rows[4] = {
                { L"\u00DCbernommene Eingaben:", in_parts, false },
                { L"Neu im Lernspeicher:", mem_buf, false },
                { L"Wirkung auf dieses Bild:", eff_buf, true },
                { L"N\u00E4chster Testschritt:", L"Scanne dieselbe oder eine \u00E4hnliche Ansicht erneut: System-1 erkennt die gelernten Muster sofort in < 0,5 s automatisch.", false }
            };
            float key_w = 152.0f * s;
            float val_w = inner_w - key_w - 28.0f * s;
            float ry = card_y + 14.0f * s;
            for (int i = 0; i < 4; ++i) {
                float rh = (i >= 2) ? 46.0f * s : 32.0f * s;
                gr.DrawString(rows[i].k, -1, &fKey, Gdiplus::PointF(pad + 14.0f * s, ry), &subBr);
                gr.DrawString(rows[i].v.c_str(), -1, &fVal,
                              Gdiplus::RectF(pad + 14.0f * s + key_w, ry, val_w, rh), nullptr,
                              rows[i].highlight ? &accBr : &mainBr);
                ry += rh + 8.0f * s;
            }
        } else {
            const struct { const wchar_t* k; const wchar_t* v; } rows[3] = {
                { L"1. Im Bild korrigieren:", L"Rahmen mit linker Maustaste \u00FCber \u00FCbersehenen Text (oder eine Liste) ziehen \u2014 oder Box/Karte klicken f\u00FCr Rot [\u25A0] \u2194 Gr\u00FCn [\u25CB]." },
                { L"2. Lernschritt ausl\u00F6sen:", L"Danach [Muster lernen (F5)] klicken \u2014 oder direkt [PNG speichern] bzw. n\u00E4chsten Screenshot starten (lernt automatisch mit)." },
                { L"3. Effekt pr\u00FCfen:", L"Beim anschlie\u00DFenden Neu-Scan derselben Ansicht schw\u00E4rzt System-1 das Muster sofort automatisch." }
            };
            float key_w = 148.0f * s;
            float val_w = inner_w - key_w - 28.0f * s;
            float ry = card_y + 18.0f * s;
            for (int i = 0; i < 3; ++i) {
                gr.DrawString(rows[i].k, -1, &fKey, Gdiplus::PointF(pad + 14.0f * s, ry), &subBr);
                gr.DrawString(rows[i].v, -1, &fVal,
                              Gdiplus::RectF(pad + 14.0f * s + key_w, ry, val_w, 48.0f * s), nullptr, &mainBr);
                ry += 56.0f * s;
            }
        }

        // Footer buttons
        float by = static_cast<float>(ch) - 46.0f * s;
        float bh = 34.0f * s;
        Gdiplus::StringFormat sfC;
        sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
        sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);

        if (st->info.learned) {
            st->rc_f8     = Gdiplus::RectF(pad, by, 132.0f * s, bh);
            st->rc_rescan = Gdiplus::RectF(pad + 140.0f * s, by, 210.0f * s, bh);
            st->rc_ok     = Gdiplus::RectF(static_cast<float>(cw) - pad - 180.0f * s, by, 180.0f * s, bh);

            FillRoundRect(gr, st->rc_f8.X, st->rc_f8.Y, st->rc_f8.Width, st->rc_f8.Height, 6.0f * s,
                          Gdiplus::Color(st->hover_id == 1 ? t.btn_hover : t.btn_bg));
            DrawRoundRect(gr, st->rc_f8.X, st->rc_f8.Y, st->rc_f8.Width, st->rc_f8.Height, 6.0f * s,
                          Gdiplus::Color(t.btn_border), 1.0f);
            gr.DrawString(L"KI-Details [F8]", -1, &fBtn, st->rc_f8, &sfC, &mainBr);

            FillRoundRect(gr, st->rc_rescan.X, st->rc_rescan.Y, st->rc_rescan.Width, st->rc_rescan.Height, 6.0f * s,
                          Gdiplus::Color(st->hover_id == 2 ? t.btn_hover : t.btn_bg));
            DrawRoundRect(gr, st->rc_rescan.X, st->rc_rescan.Y, st->rc_rescan.Width, st->rc_rescan.Height, 6.0f * s,
                          Gdiplus::Color(t.primary_bg), 1.4f);
            gr.DrawString(L"Jetzt neu scannen (Test)", -1, &fBtn, st->rc_rescan, &sfC, &mainBr);

            FillRoundRect(gr, st->rc_ok.X, st->rc_ok.Y, st->rc_ok.Width, st->rc_ok.Height, 6.0f * s,
                          Gdiplus::Color(st->hover_id == 3 ? t.primary_hover : (learned_unsaved ? t.primary_bg : t.safe_col)));
            gr.DrawString(L"OK \u2014 Weiter im Bild", -1, &fBtn, st->rc_ok, &sfC, &whiteBr);
        } else {
            st->rc_f8     = Gdiplus::RectF(pad, by, 148.0f * s, bh);
            st->rc_rescan = Gdiplus::RectF(0, 0, 0, 0);
            st->rc_ok     = Gdiplus::RectF(static_cast<float>(cw) - pad - 138.0f * s, by, 138.0f * s, bh);

            FillRoundRect(gr, st->rc_f8.X, st->rc_f8.Y, st->rc_f8.Width, st->rc_f8.Height, 6.0f * s,
                          Gdiplus::Color(st->hover_id == 1 ? t.btn_hover : t.btn_bg));
            DrawRoundRect(gr, st->rc_f8.X, st->rc_f8.Y, st->rc_f8.Width, st->rc_f8.Height, 6.0f * s,
                          Gdiplus::Color(t.btn_border), 1.0f);
            gr.DrawString(L"KI-Zentrum [F8]", -1, &fBtn, st->rc_f8, &sfC, &mainBr);

            FillRoundRect(gr, st->rc_ok.X, st->rc_ok.Y, st->rc_ok.Width, st->rc_ok.Height, 6.0f * s,
                          Gdiplus::Color(st->hover_id == 3 ? t.primary_hover : t.primary_bg));
            gr.DrawString(L"Verstanden", -1, &fBtn, st->rc_ok, &sfC, &whiteBr);
        }
    }

    BitBlt(hdc, 0, 0, cw, ch, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

LRESULT CALLBACK LearnStepDialogWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<LearnStepDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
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
        if (st) PaintLearnStepDialog(hwnd, hdc, st);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (!st) return 0;
        float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
        float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));
        int nh = 0;
        if (ContainsPoint(st->rc_f8, fx, fy)) nh = 1;
        else if (st->rc_rescan.Width > 1.0f && ContainsPoint(st->rc_rescan, fx, fy)) nh = 2;
        else if (ContainsPoint(st->rc_ok, fx, fy)) nh = 3;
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
        if (ContainsPoint(st->rc_f8, fx, fy)) {
            st->action = 2;
            st->done = true;
        } else if (st->rc_rescan.Width > 1.0f && ContainsPoint(st->rc_rescan, fx, fy)) {
            st->action = 1;
            st->done = true;
        } else if (ContainsPoint(st->rc_ok, fx, fy)) {
            st->action = 0;
            st->done = true;
        }
        return 0;
    }
    case WM_KEYDOWN:
        if (st && (wParam == VK_ESCAPE || wParam == VK_RETURN || wParam == VK_SPACE)) {
            st->action = 0;
            st->done = true;
        }
        return 0;
    case WM_DESTROY:
        if (st) st->done = true;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int RunLearnStepDialog(HWND owner_hwnd, const LearnStepDialogInfo& info) {
    if (!g_app || !owner_hwnd || !IsWindow(owner_hwnd)) return 0;
    static bool ls_reg = false;
    if (!ls_reg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = LearnStepDialogWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"PrivateShotLearnStepDialog";
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        wc.hIcon = static_cast<HICON>(LoadImageW(wc.hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_SHARED));
        wc.hIconSm = static_cast<HICON>(LoadImageW(wc.hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
        RegisterClassExW(&wc);
        ls_reg = true;
    }

    LearnStepDialogState st;
    st.info = info;

    HMONITOR hm = MonitorFromWindow(owner_hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(hm, &mi);
    int mon_w = mi.rcWork.right - mi.rcWork.left;
    int mon_h = mi.rcWork.bottom - mi.rcWork.top;

    float s = std::min(1.45f, g_app->ui_scale);
    const bool learned_unsaved = info.learned && !info.saved;
    int dw = std::min(mon_w - 36, static_cast<int>(std::round(610.0f * s)));
    int dh = std::min(mon_h - 36, static_cast<int>(std::round((learned_unsaved ? 374.0f : (info.learned ? 360.0f : 340.0f)) * s)));
    int dx = mi.rcWork.left + (mon_w - dw) / 2;
    int dy = mi.rcWork.top + (mon_h - dh) / 2;

    EnableWindow(owner_hwnd, FALSE);

    HWND dlg = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        L"PrivateShotLearnStepDialog",
        info.learned ? L"PrivateShot \u2014 Lernschritt best\u00E4tigt" : L"PrivateShot \u2014 Muster lernen",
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

    if (IsWindow(owner_hwnd)) {
        EnableWindow(owner_hwnd, TRUE);
        SetForegroundWindow(owner_hwnd);
    }
    if (IsWindow(dlg)) DestroyWindow(dlg);
    return st.action;
}

bool CommitActiveScreenLearning(HWND hwnd, bool live_reclassify_current, bool* profile_written) {
    if (profile_written) *profile_written = true;
    if (!g_app || g_app->raw_zeroed || g_app->raw_bgra.empty() || g_app->last_tokens.empty()) return false;
    bool had_edits = HasPendingUserLearningEdits();
    if (!had_edits) {
        if (live_reclassify_current) {
            g_app->last_learn_banner = L"Noch keine neuen Markierungen ge\u00E4ndert \u2014 erst Box ziehen oder Bereich umschalten [Klick / Rechtsklick].";
            g_app->last_banner_is_success = false;
            InvalidateRect(hwnd, nullptr, FALSE);
            LearnStepDialogInfo empty_info{};
            empty_info.learned = false;
            int act = RunLearnStepDialog(hwnd, empty_info);
            if (act == 2 && hwnd && IsWindow(hwnd)) {
                PostMessageW(hwnd, WM_SLIDER_ACTION, static_cast<WPARAM>(ID_BTN_SHORTCUTS_AI), 0);
            }
        }
        return false;
    }

    LearnStepDialogInfo info{};
    info.learned = true;
    for (size_t i = 0; i < g_app->regions.size(); ++i) {
        const auto& r = g_app->regions[i];
        if (r.action == "REDACT") ++info.prev_redact_count;
        if (r.data_type == "MANUAL_REDACTION") {
            ++info.manual_boxes;
        } else if (r.user_overridden) {
            std::string init_act = (i < g_app->initial_regions.size()) ? g_app->initial_regions[i].action : "";
            bool geom_changed = (i >= g_app->initial_regions.size() ||
                                 r.x != g_app->initial_regions[i].x || r.y != g_app->initial_regions[i].y ||
                                 r.w != g_app->initial_regions[i].w || r.h != g_app->initial_regions[i].h);
            if (r.action == "REDACT" && (init_act != "REDACT" || geom_changed)) ++info.red_overrides;
            else if (r.action == "SAFE" && init_act != "SAFE") ++info.safe_overrides;
        }
    }

    int new_rx = 0;
    bool db_upd = false;
    PS_HeuristicsStats before_st = g_app->engine.GetHeuristicsStats();
    bool ok = g_app->engine.CommitUserLearningAndSave(
        g_app->initial_regions, g_app->regions, g_app->last_tokens, new_rx, db_upd
    );
    PS_HeuristicsStats after_st = g_app->engine.GetHeuristicsStats();
    int delta_hashes = std::max(
        0,
        (after_st.learned_name_hash_count + after_st.learned_safe_hash_count) -
        (before_st.learned_name_hash_count + before_st.learned_safe_hash_count)
    );
    int delta_lfm = std::max(0, after_st.lfm_teacher_distillations - before_st.lfm_teacher_distillations);
    g_app->has_uncommitted_learning = false;

    info.delta_lfm = delta_lfm;
    info.delta_hashes = delta_hashes;
    info.new_regexes = new_rx;
    info.total_commits = after_st.s1_commit_count;
    info.saved = ok;

    // The step is done in memory either way; a profile that could not be written is said here.
    // The function says true because the step was done - what it says stands in the banner
    // for the caller to carry to the screen that follows.
    if (!ok) {
        // The profile did not take the step: the learning stays in RAM. The caller says so too,
        // so a banner that follows the step does not hide it.
        if (profile_written) *profile_written = false;
        g_app->last_learn_banner = ui::Str(ui::UiKey::LearningNotWritten, ui::Num(delta_hashes), ui::Num(new_rx));
        g_app->last_banner_is_success = false;
        InvalidateRect(hwnd, nullptr, FALSE);
    }
    if (live_reclassify_current) {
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
        g_app->initial_regions = g_app->regions; ApplyActivePolicy();
        g_app->studio.MarkPreviewDirty();
        InvalidateRect(hwnd, nullptr, FALSE);
        int total_red = 0;
        for (const auto& r : g_app->regions) if (r.action == "REDACT") ++total_red;
        info.after_redact_count = total_red;
        int extra_red = std::max(0, total_red - info.prev_redact_count);
        wchar_t bbuf[300];
        if (extra_red > 0) {
            swprintf_s(
                bbuf,
                L"\u2713 Lernschritt aktiv: +%d neue Treffer auf Seite sofort geschw\u00E4rzt (%d rot \u2022 +%d Hashes, +%d Code-Regex)",
                extra_red,
                total_red,
                delta_hashes,
                new_rx
            );
        } else {
            swprintf_s(
                bbuf,
                L"\u2713 Lernschritt ausgef\u00FChrt & alle %d Korrekturen behalten (+%d Hashes, +%d Code-Regex \u2022 Durchlauf #%d)",
                total_red,
                delta_hashes,
                new_rx,
                after_st.s1_commit_count
            );
        }
        if (ok) {
            g_app->last_learn_banner = bbuf;
            g_app->last_banner_is_success = true;
            InvalidateRect(hwnd, nullptr, FALSE);
        }

        int act = RunLearnStepDialog(hwnd, info);
        if (act == 1 && hwnd && IsWindow(hwnd)) {
            PostMessageW(hwnd, WM_SLIDER_ACTION, static_cast<WPARAM>(ID_BTN_CAPTURE), 0);
        } else if (act == 2 && hwnd && IsWindow(hwnd)) {
            PostMessageW(hwnd, WM_SLIDER_ACTION, static_cast<WPARAM>(ID_BTN_SHORTCUTS_AI), 0);
        }
    } else if (ok && (db_upd || delta_hashes > 0 || new_rx > 0)) {
        wchar_t bbuf[280];
        swprintf_s(
            bbuf,
            L"\u2713 Lernschritt automatisch ausgef\u00FChrt (+%d Hashes, +%d Code-Regex) \u2014 im neuen Scan sofort aktiv!",
            delta_hashes,
            new_rx
        );
        g_app->last_learn_banner = bbuf;
        g_app->last_banner_is_success = true;
    }
    return true;
}

} // namespace

#endif // PRIVATESHOT_WIN32_LEARNING_UI_H
