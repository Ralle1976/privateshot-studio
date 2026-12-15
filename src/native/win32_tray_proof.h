// Wave 22 Visual Proof Renderer (`--render-tray-proof <dir>`): renders single-clean,
// multi-capture filmstrip, Rapid Doubt Review focus, and Hold-to-Compare screenshots.
// A part of the app's one translation unit: main_win32.cpp includes it in
// definition order, nothing else does.
#ifndef PRIVATESHOT_WIN32_TRAY_PROOF_H
#define PRIVATESHOT_WIN32_TRAY_PROOF_H

namespace {

void BuildWave22SyntheticImage(
    int w, int h, bool dark_card, const wchar_t* title,
    const wchar_t* row1_k, const wchar_t* row1_v,
    const wchar_t* row2_k, const wchar_t* row2_v,
    const wchar_t* row3_k, const wchar_t* row3_v
) {
    InferenceEngine::SecureZeroAndVerify(g_app->raw_bgra);
    g_app->raw_bgra.assign(static_cast<size_t>(w) * h * 4u, dark_card ? 30u : 244u);
    for (size_t i = 3; i < g_app->raw_bgra.size(); i += 4) g_app->raw_bgra[i] = 255;

    Gdiplus::Bitmap bmp(w, h, w * 4, PixelFormat32bppARGB, g_app->raw_bgra.data());
    Gdiplus::Graphics g(&bmp);
    g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

    const uint32_t header_col = dark_card ? 0xFF0F172Au : 0xFF1E293Bu;
    const uint32_t card_bg = dark_card ? 0xFF1E2430u : 0xFFFFFFFFu;
    const uint32_t text_col = dark_card ? 0xFFF1F5F9u : 0xFF0F172Au;
    const uint32_t muted_col = dark_card ? 0xFF94A3B8u : 0xFF475569u;

    Gdiplus::SolidBrush hdrBr{Gdiplus::Color(header_col)};
    g.FillRectangle(&hdrBr, 0.0f, 0.0f, static_cast<float>(w), 56.0f);
    FillRoundRect(g, 36.0f, 84.0f, static_cast<float>(w - 72), static_cast<float>(h - 120), 10.0f, Gdiplus::Color(card_bg));
    DrawRoundRect(g, 36.0f, 84.0f, static_cast<float>(w - 72), static_cast<float>(h - 120), 10.0f, Gdiplus::Color(0xFF475569u), 1.0f);

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font fHdr(&ff, 18.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font fLbl(&ff, 14.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::Font fVal(&ff, 15.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

    Gdiplus::SolidBrush wBr{Gdiplus::Color(0xFFFFFFFFu)};
    Gdiplus::SolidBrush mBr{Gdiplus::Color(muted_col)};
    Gdiplus::SolidBrush tBr{Gdiplus::Color(text_col)};

    g.DrawString(title, -1, &fHdr, Gdiplus::PointF(24.0f, 15.0f), &wBr);
    g.DrawString(row1_k, -1, &fLbl, Gdiplus::PointF(64.0f, 130.0f), &mBr);
    g.DrawString(row1_v, -1, &fVal, Gdiplus::PointF(260.0f, 129.0f), &tBr);
    g.DrawString(row2_k, -1, &fLbl, Gdiplus::PointF(64.0f, 200.0f), &mBr);
    g.DrawString(row2_v, -1, &fVal, Gdiplus::PointF(260.0f, 199.0f), &tBr);
    g.DrawString(row3_k, -1, &fLbl, Gdiplus::PointF(64.0f, 270.0f), &mBr);
    g.DrawString(row3_v, -1, &fVal, Gdiplus::PointF(260.0f, 269.0f), &tBr);

    g_app->img_w = w;
    g_app->img_h = h;
    g_app->last_ms = AdoptImageIntoEditor(false, 0, 0);
}

int RunRenderTrayProof(const std::wstring& out_dir) {
    EnablePerMonitorDpiAwareness();
    ProofApp app(out_dir);
    if (!app.ready) {
        std::cerr << "[FAIL] GdiplusStartup failed in --render-tray-proof\n";
        return 1;
    }
    g_auto_deepscan = false;
    g_app->dark_mode = true;
    bool all_ok = true;

    auto make_reg = [](int id, int x, int y, int w, int h, const char* text,
                       const char* dtype, const char* action, float conf) {
        PS_Region r{};
        r.id = id; r.x = x; r.y = y; r.w = w; r.h = h;
        r.text = text; r.data_type = dtype; r.confidence = conf; r.action = action;
        return r;
    };

    // 1. Capture #1 (single-slot clean mode: tray MUST stay invisible at 0 px)
    BuildWave22SyntheticImage(
        960, 540, false,
        L"CRM Vorgang #4819 \u2014 Abrechnung & Kontakt",
        L"Sachbearbeiter:", L"Dr. Lukas Meyer",
        L"E-Mail & IBAN:", L"l.meyer@nordwind-example.org  |  DE89370400440532013000",
        L"R\u00FCckruf / Referenz:", L"+49 170 4829104  |  Ticket K-904"
    );
    g_app->regions = {
        make_reg(1, 256, 124, 154, 28, "Dr. Lukas Meyer", "FULL_NAME", "REDACT", 0.99f),
        make_reg(2, 256, 194, 480, 28, "l.meyer@nordwind-example.org", "EMAIL", "REDACT", 0.99f),
        make_reg(3, 256, 264, 172, 28, "+49 170 4829104", "PHONE_NUMBER", "REDACT", 0.97f),
        make_reg(4, 444, 264, 118, 28, "K-904", "CUSTOM_ID", "REVIEW", 0.72f),
    };
    g_app->initial_regions = g_app->regions;
    RegisterNewActiveTraySlot(L"Monitor");
    const uint64_t id1 = g_app->session_tray.ActiveId();
    if (auto* s1 = g_app->session_tray.ActiveSlot()) s1->exported = true;

    if (!RenderMainToPng(out_dir, L"privateshot_wave22_single_clean.png", 1440, 900)) all_ok = false;
    if (g_app->session_tray.Count() != 1 || g_app->studio_layout.tray_strip_rect.Height != 0.0f) {
        std::cerr << "[FAIL] Single capture tray was not hidden at 0 px!\n";
        all_ok = false;
    }

    // 2. Capture #2 (Server / Nginx Log excerpt with IPv4 + REVIEW token, temporary Server/Log preset active)
    const unsigned saved_mask = g_cat_mask;
    g_cat_mask = PS_CAT_ALL | PS_CAT_IP;
    CommitActiveEditorToTraySlot();
    BuildWave22SyntheticImage(
        960, 540, true,
        L"Production API Ingress Log \u2014 Node EU-West",
        L"Source IPv4:", L"198.51.100.42  ->  api.internal.example",
        L"Admin Operator:", L"Markus Vance (m.vance@nordwind-example.org)",
        L"Session Key Hint:", L"Bearer Token-Nord-42  |  HTTP 200"
    );
    g_app->regions = {
        make_reg(1, 256, 124, 114, 28, "198.51.100.42", "IP_ADDRESS", "REDACT", 0.98f),
        make_reg(2, 256, 194, 412, 28, "Markus Vance (m.vance@nordwind-example.org)", "EMAIL", "REDACT", 0.99f),
        make_reg(3, 256, 264, 168, 28, "Bearer Token-Nord-42", "CUSTOM_ID", "REVIEW", 0.74f),
    };
    g_app->initial_regions = g_app->regions;
    RegisterNewActiveTraySlot(L"Datei");
    const uint64_t id2 = g_app->session_tray.ActiveId();

    // 3. Capture #3 (Support Ticket Snapshot -> tray now shows 3 slots!)
    CommitActiveEditorToTraySlot();
    BuildWave22SyntheticImage(
        960, 540, false,
        L"ServiceDesk Ticket #SD-7712 \u2014 Eskalation",
        L"Kundin / Ansprechpartner:", L"Sabine K\u00E4stner",
        L"Konto / BLZ:", L"DE44 5001 0517 5407 3249 31",
        L"R\u00FCckrufnummer:", L"+49 30 901820"
    );
    g_app->regions = {
        make_reg(1, 256, 124, 152, 28, "Sabine K\u00E4stner", "FULL_NAME", "REDACT", 0.99f),
        make_reg(2, 256, 194, 272, 28, "DE44 5001 0517 5407 3249 31", "IBAN_ACCOUNT", "REDACT", 1.00f),
        make_reg(3, 256, 264, 162, 28, "+49 30 901820", "PHONE_NUMBER", "REVIEW", 0.78f),
    };
    g_app->initial_regions = g_app->regions;
    RegisterNewActiveTraySlot(L"Scroll");

    if (!RenderMainToPng(out_dir, L"privateshot_wave22_tray_multi.png", 1440, 900)) all_ok = false;
    if (g_app->session_tray.Count() != 3 || g_app->studio_layout.tray_strip_rect.Height < 60.0f) {
        std::cerr << "[FAIL] Multi-capture tray did not render 3 slots at 64 px height!\n";
        all_ok = false;
    }

    // 4. Switch to Slot #2 and show Rapid Doubt Review focus + keybinding pill
    SwitchToTraySlot(nullptr, id2);
    NavigateReviewFocus(nullptr, false);
    if (!RenderMainToPng(out_dir, L"privateshot_wave22_rapid_review.png", 1440, 900)) all_ok = false;

    // 5. Hold-to-Compare unredacted preview + prominent warning pill (same active Slot #2)
    g_app->studio.compare_peek_active = true;
    if (!RenderMainToPng(out_dir, L"privateshot_wave22_compare_peek.png", 1440, 900)) all_ok = false;
    ClearComparePeek(nullptr);
    g_cat_mask = saved_mask;
    ApplyActivePolicy();

    // 6. Verify clean round-trip switch back to Slot #1 and complete WipeAll
    SwitchToTraySlot(nullptr, id1);
    if (g_app->session_tray.ActiveId() != id1 || g_app->regions.size() != 4) {
        std::cerr << "[FAIL] Tray proof round-trip back to Slot 1 mismatched!\n";
        all_ok = false;
    }
    WipeAllStudioRam(nullptr);
    if (g_app->session_tray.Count() != 0 || !g_app->raw_zeroed) {
        std::cerr << "[FAIL] WipeAllStudioRam did not clear all tray slots!\n";
        all_ok = false;
    }

    if (all_ok) {
        std::cout << "[PASS] Rendered Wave 22 Session-Tray, Rapid-Review, and Hold-to-Compare proofs cleanly.\n";
        return 0;
    }
    std::cerr << "[FAIL] One or more Wave 22 tray proof checks failed.\n";
    return 1;
}

} // namespace

#endif // PRIVATESHOT_WIN32_TRAY_PROOF_H
