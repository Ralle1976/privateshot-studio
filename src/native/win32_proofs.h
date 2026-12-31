// Proofs that run the real window code off-screen: the scripted background deep
// scan, the studio render, the editor-view self-test and the capture proofs.
// A part of the app's one translation unit: main_win32.cpp includes it in
// definition order, nothing else does.
#ifndef PRIVATESHOT_WIN32_PROOFS_H
#define PRIVATESHOT_WIN32_PROOFS_H

namespace {

static void BgTestCaptureCurrentImage(HWND hwnd) {
    // Same sequence as an accepted capture: invalidate, fast scan, then the automatic trigger
    g_app->last_lfm_ms = 0.0; InvalidateLfmJob();
    g_app->last_tokens = g_app->engine.ExtractTokensFromBGRA(g_app->raw_bgra, g_app->img_w, g_app->img_h);
    g_app->regions = g_app->engine.ClassifyTokens(g_app->last_tokens, &g_app->raw_bgra, g_app->img_w, g_app->img_h);
    g_app->initial_regions = g_app->regions; ApplyActivePolicy();
    MaybeAutoTriggerLfmFallback(hwnd);
}

static bool BgTestBegin(HWND hwnd) {
    ULONG_PTR tok = 0;
    Gdiplus::GdiplusStartupInput in;
    Gdiplus::GdiplusStartup(&tok, &in, nullptr);
    {
        Gdiplus::Bitmap bmp(g_bg_test.png.c_str());
        if (bmp.GetLastStatus() != Gdiplus::Ok) return false;
        int w = static_cast<int>(bmp.GetWidth()), h = static_cast<int>(bmp.GetHeight());
        Gdiplus::Rect rc(0, 0, w, h);
        Gdiplus::BitmapData bd{};
        if (bmp.LockBits(&rc, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bd) != Gdiplus::Ok) return false;
        g_app->raw_bgra.resize(static_cast<size_t>(w) * h * 4);
        for (int y = 0; y < h; ++y) {
            memcpy(g_app->raw_bgra.data() + static_cast<size_t>(y) * w * 4, static_cast<uint8_t*>(bd.Scan0) + static_cast<size_t>(y) * bd.Stride, static_cast<size_t>(w) * 4);
        }
        bmp.UnlockBits(&bd);
        g_app->img_w = w; g_app->img_h = h; g_app->raw_zeroed = false;
    }
    g_auto_deepscan = true;
    g_cat_mask = PS_CAT_ALL;
    g_app->engine.SetIpProtectionEnabled(false);
    BgTestCaptureCurrentImage(hwnd);
    g_bg_test.t0 = std::chrono::steady_clock::now();
    SetTimer(hwnd, kBgTestTimerId, 300, nullptr);
    return true;
}

void BgTestStep(HWND hwnd) {
    auto& t = g_bg_test;
    if (t.phase == 0) {
        t.scanning0 = g_app->lfm_scanning && g_lfm.busy;
        for (const auto& r : g_app->regions) if (r.action == "REVIEW" && r.data_type == "PHONE_NUMBER") ++t.yellow0;
        // 1) a toolbar action while the scan runs must go through
        bool before = g_app->show_safe;
        TriggerAction(hwnd, ID_BTN_TOGGLE_SAFE);
        t.actions_free = (g_app->show_safe != before);
        TriggerAction(hwnd, ID_BTN_TOGGLE_SAFE);
        // 2) a second capture while the first scan is still running: the first must be cancelled and discarded
        BgTestCaptureCurrentImage(hwnd);
        t.pending_after_second = g_lfm.pending_auto;
        t.cancel_after_second = g_lfm.cancel.load();
        t.phase = 1;
        return;
    }
    double el = std::chrono::duration<double>(std::chrono::steady_clock::now() - t.t0).count();
    if ((g_lfm.busy || g_lfm.pending_auto || g_lfm.pending_manual) && el < 300.0) return;
    KillTimer(hwnd, kBgTestTimerId);
    auto esc = [](const std::string& v) { std::string o; for (char c : v) { if (c == '"' || c == '\\') o.push_back('\\'); o.push_back(c); } return o; };
    std::ofstream ofs(t.out, std::ios::binary);
    ofs << "{\n  \"scanning_right_after_capture\": " << (t.scanning0 ? "true" : "false")
        << ",\n  \"yellow_doubts_at_start\": " << t.yellow0
        << ",\n  \"action_went_through_during_scan\": " << (t.actions_free ? "true" : "false")
        << ",\n  \"second_capture_queued\": " << (t.pending_after_second ? "true" : "false")
        << ",\n  \"first_scan_cancel_requested\": " << (t.cancel_after_second ? "true" : "false")
        << ",\n  \"scans_finished\": " << g_lfm_done_total << ",\n  \"scans_discarded\": " << g_lfm_done_discarded
        << ",\n  \"timed_out\": " << ((g_lfm.busy || g_lfm.pending_auto || g_lfm.pending_manual) ? "true" : "false")
        << ",\n  \"total_seconds\": " << el << ",\n  \"last_lfm_ms\": " << g_app->last_lfm_ms << ",\n  \"regions\": [";
    bool first = true;
    for (const auto& r : g_app->regions) {
        if (!first) ofs << ",";
        first = false;
        ofs << "\n    {\"text\": \"" << esc(r.text) << "\", \"type\": \"" << r.data_type << "\", \"action\": \"" << r.action
            << "\", \"reason\": \"" << esc(r.reason) << "\"}";
    }
    ofs << "\n  ]\n}\n";
    ofs.close();
    DestroyWindow(hwnd);
}

// What a proof render needs around the product code: GDI+, and a fresh app
// state with its engine in place of the caller's. Both go when the proof ends.
struct ProofApp {
    ULONG_PTR gdip_tok = 0;
    AppState* prev_app = nullptr;
    bool prev_suppress = false;
    bool ready = false;

    explicit ProofApp(const std::wstring& out_dir) {
        Gdiplus::GdiplusStartupInput gdip_in;
        ready = Gdiplus::GdiplusStartup(&gdip_tok, &gdip_in, nullptr) == Gdiplus::Ok;
        if (!ready) return;
        EnsureDirHierarchy(out_dir);
        prev_app = g_app;
        prev_suppress = g_suppress_ui_pref_save;
        g_suppress_ui_pref_save = true;
        g_app = new AppState();
        g_app->ui_scale = 1.0f;
        g_app->cvd_mode = 0;
        g_app->show_patterns = true;
        g_app->show_safe = true;
        g_app->delay_sec = 3;
        g_app->hotkey_mods = MOD_CONTROL | MOD_SHIFT;
        g_app->hotkey_vk = 'S';
        g_app->hotkey_active = true;
        g_app->hotkey_conflict = false;
        g_app->engine.InitializeFromEmbeddedResources(4, false);
    }

    ~ProofApp() {
        if (!ready) return;
        InferenceEngine::SecureZeroAndVerify(g_app->raw_bgra);
        InferenceEngine::SecureZeroAndVerify(g_app->studio.preview_bgra);
        delete g_app;
        g_app = prev_app;
        g_suppress_ui_pref_save = prev_suppress;
        Gdiplus::GdiplusShutdown(gdip_tok);
    }
};

// The main window as it is now, as a PNG. No window exists for it. `pixels`
// gets the picture when it is to be read.
bool RenderMainToPng(const std::wstring& out_dir, const wchar_t* fname, int w, int h, std::vector<uint8_t>* pixels = nullptr) {
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h; // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HDC scr = GetDC(nullptr);
    HDC mem = CreateCompatibleDC(scr);
    HBITMAP dib = CreateDIBSection(scr, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (scr) ReleaseDC(nullptr, scr);
    if (!mem || !dib || !bits) {
        if (dib) DeleteObject(dib);
        if (mem) DeleteDC(mem);
        return false;
    }
    HGDIOBJ old = SelectObject(mem, dib);
    PaintMainWindow(nullptr, mem, w, h);
    GdiFlush();
    std::vector<uint8_t> out_bgra(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
    std::memcpy(out_bgra.data(), bits, out_bgra.size());
    for (size_t i = 3; i < out_bgra.size(); i += 4) out_bgra[i] = 255;
    if (pixels) *pixels = out_bgra;
    SelectObject(mem, old);
    DeleteObject(dib);
    DeleteDC(mem);
    const std::wstring full = out_dir + L"\\" + fname;
    return v2::SaveBgraToPng(out_bgra, w, h, full);
}

int RunRenderStudioProof(const std::wstring& out_dir) {
    ProofApp app(out_dir);
    if (!app.ready) {
        std::cerr << "[FAIL] GdiplusStartup failed in --render-studio-proof\n";
        return 1;
    }


    // 1. Build a realistic synthetic Enterprise CRM/ERP screenshot (1280x760 BGRA) in RAM
    const int doc_w = 1280;
    const int doc_h = 760;
    g_app->raw_bgra.assign(static_cast<size_t>(doc_w) * static_cast<size_t>(doc_h) * 4u, 255);
    g_app->img_w = doc_w;
    g_app->img_h = doc_h;
    g_app->raw_zeroed = false;

    {
        Gdiplus::Bitmap docBmp(doc_w, doc_h, doc_w * 4, PixelFormat32bppARGB, g_app->raw_bgra.data());
        Gdiplus::Graphics g(&docBmp);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
        g.Clear(Gdiplus::Color(0xFFF1F5F9u));

        Gdiplus::FontFamily ff(L"Segoe UI");
        Gdiplus::Font fHdr(&ff, 18.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fSub(&ff, 12.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font fSec(&ff, 15.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fLbl(&ff, 13.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fVal(&ff, 14.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font fKpi(&ff, 22.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fNav(&ff, 13.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

        Gdiplus::SolidBrush darkBr(Gdiplus::Color(0xFF0F172Au));
        Gdiplus::SolidBrush subBr(Gdiplus::Color(0xFF475569u));
        Gdiplus::SolidBrush whiteBr(Gdiplus::Color(0xFFFFFFFFu));
        Gdiplus::SolidBrush cyanBr(Gdiplus::Color(0xFF0284C7u));
        Gdiplus::SolidBrush greenBr(Gdiplus::Color(0xFF15803Du));

        // Top ERP Header
        Gdiplus::SolidBrush navTopBr(Gdiplus::Color(0xFF0F172Au));
        g.FillRectangle(&navTopBr, 0, 0, doc_w, 58);
        FillRoundRect(g, 18.0f, 13.0f, 32.0f, 32.0f, 7.0f, Gdiplus::Color(0xFF06B6D4u));
        g.DrawString(L"N", -1, &fHdr, Gdiplus::PointF(26.0f, 17.0f), &whiteBr);
        g.DrawString(L"NovaERP Cloud  \u2022  Kundenakte & Abrechnung #2026-4819", -1, &fHdr, Gdiplus::PointF(62.0f, 17.0f), &whiteBr);
        FillRoundRect(g, 1086.0f, 15.0f, 170.0f, 28.0f, 14.0f, Gdiplus::Color(0xFF1E3A5Fu));
        g.DrawString(L"\u25CF DSGVO-Pr\u00FCfung aktiv", -1, &fLbl, Gdiplus::PointF(1102.0f, 20.0f), &whiteBr);

        // Left ERP Nav Sidebar
        Gdiplus::SolidBrush sideBr(Gdiplus::Color(0xFFFFFFFFu));
        g.FillRectangle(&sideBr, 0, 58, 200, doc_h - 58);
        Gdiplus::Pen sepPen(Gdiplus::Color(0xFFE2E8F0u), 1.0f);
        g.DrawLine(&sepPen, 200, 58, 200, doc_h);
        const wchar_t* navs[5] = { L"\u00DCbersicht", L"Kundenakte", L"Rechnungen", L"SEPA-Mandate", L"Audit-Protokoll" };
        for (int i = 0; i < 5; ++i) {
            const float ny = 82.0f + static_cast<float>(i) * 44.0f;
            if (i == 1) {
                FillRoundRect(g, 14.0f, ny, 172.0f, 36.0f, 7.0f, Gdiplus::Color(0xFFE0F2FEu));
                g.DrawString(navs[i], -1, &fNav, Gdiplus::PointF(28.0f, ny + 8.0f), &cyanBr);
            } else {
                g.DrawString(navs[i], -1, &fSub, Gdiplus::PointF(28.0f, ny + 9.0f), &subBr);
            }
        }

        // 3 KPI Cards
        const struct { const wchar_t* title; const wchar_t* val; uint32_t acc; } kpis[3] = {
            { L"OFFENER SALDO", L"14.820,00 \u20AC", 0xFF0284C7u },
            { L"VERTRAGSSTATUS", L"Enterprise Aktiv", 0xFF15803Du },
            { L"SLA-REAKTIONSZEIT", L"< 2 Stunden", 0xFF7C3AEDu },
        };
        for (int i = 0; i < 3; ++i) {
            const float kx = 224.0f + static_cast<float>(i) * 346.0f;
            FillRoundRect(g, kx, 78.0f, 328.0f, 92.0f, 10.0f, Gdiplus::Color(0xFFFFFFFFu));
            DrawRoundRect(g, kx, 78.0f, 328.0f, 92.0f, 10.0f, Gdiplus::Color(0xFFCBD5E1u), 1.0f);
            FillRoundRect(g, kx + 14.0f, 94.0f, 5.0f, 60.0f, 2.5f, Gdiplus::Color(kpis[i].acc));
            g.DrawString(kpis[i].title, -1, &fSub, Gdiplus::PointF(kx + 30.0f, 94.0f), &subBr);
            g.DrawString(kpis[i].val, -1, &fKpi, Gdiplus::PointF(kx + 30.0f, 118.0f), &darkBr);
        }

        // Customer Master Data Card
        FillRoundRect(g, 224.0f, 192.0f, 1020.0f, 312.0f, 10.0f, Gdiplus::Color(0xFFFFFFFFu));
        DrawRoundRect(g, 224.0f, 192.0f, 1020.0f, 312.0f, 10.0f, Gdiplus::Color(0xFFCBD5E1u), 1.0f);
        g.DrawString(L"Stammdaten & Zahlungsdetails (Vertraulich)", -1, &fSec, Gdiplus::PointF(248.0f, 210.0f), &darkBr);
        g.DrawLine(&sepPen, 248.0f, 242.0f, 1220.0f, 242.0f);

        const struct { const wchar_t* k; const wchar_t* v; float x; float y; } rows[7] = {
            { L"Kundenname:",     L"Dr. Marcus Vance",                  248.0f, 260.0f },
            { L"E-Mail-Adresse:", L"m.vance@nordwind-gmbh.example",     248.0f, 314.0f },
            { L"SEPA-IBAN:",      L"DE89 3704 0044 0532 0130 00",       248.0f, 368.0f }, // synthetic dummy test fixture
            { L"Rechnungsadr.:",  L"Hafenstra\u00DFe 42, 20457 Hamburg", 248.0f, 422.0f },
            { L"Mobilnummer:",    L"+49 170 4829104",                   760.0f, 260.0f },
            { L"Ansprechpartner:", L"Sabine",                           760.0f, 314.0f },
            { L"Kunden-Ref.:",    L"KD-4819-NORD",                      760.0f, 368.0f },
        };
        for (const auto& rw : rows) {
            g.DrawString(rw.k, -1, &fLbl, Gdiplus::PointF(rw.x, rw.y), &subBr);
            g.DrawString(rw.v, -1, &fVal, Gdiplus::PointF(rw.x + 140.0f, rw.y), &darkBr);
        }

        // Bottom Invoice Table Card
        FillRoundRect(g, 224.0f, 524.0f, 1020.0f, 210.0f, 10.0f, Gdiplus::Color(0xFFFFFFFFu));
        DrawRoundRect(g, 224.0f, 524.0f, 1020.0f, 210.0f, 10.0f, Gdiplus::Color(0xFFCBD5E1u), 1.0f);
        g.DrawString(L"Letzte Buchungen & Freigabeprotokoll", -1, &fSec, Gdiplus::PointF(248.0f, 542.0f), &darkBr);
        g.DrawLine(&sepPen, 248.0f, 574.0f, 1220.0f, 574.0f);

        g.DrawString(L"2026-11-28    |    Wartungsvertrag Q4/2026 (25 Lizenzen)    |    4.940,00 \u20AC    |    Gepr\u00FCft",
                     -1, &fVal, Gdiplus::PointF(248.0f, 594.0f), &darkBr);
        g.DrawString(L"2026-11-15    |    Enterprise Support-Paket Jahreslizenz   |    9.880,00 \u20AC    |    Freigegeben",
                     -1, &fVal, Gdiplus::PointF(248.0f, 642.0f), &darkBr);
        g.DrawString(L"2026-10-30    |    Sicherheits-Audit & Zero-PII Zertifikat   |    2.450,00 \u20AC    |    Abgeschlossen",
                     -1, &fVal, Gdiplus::PointF(248.0f, 690.0f), &greenBr);
    }

    // 2. Populate realistic REDACT / REVIEW / SAFE regions (Blackout + SmartFill + Pixelate)
    g_app->regions.clear();
    auto add_reg = [&](int id, int x, int y, int w, int h, const char* txt, const char* dtype,
                       float conf, const char* act, const char* style, const char* rsn) {
        PS_Region r{};
        r.id = id; r.x = x; r.y = y; r.w = w; r.h = h;
        r.text = txt; r.data_type = dtype; r.confidence = conf;
        r.action = act; r.redaction_style = style; r.reason = rsn;
        g_app->regions.push_back(std::move(r));
    };
    add_reg(1, 384, 256, 152, 26, "Dr. Marcus Vance", "FULL_NAME", 0.99f, "REDACT", "BLACKOUT", "System-1 24D NER");
    add_reg(2, 384, 310, 262, 26, "m.vance@nordwind-gmbh.example", "EMAIL", 0.99f, "REDACT", "BLACKOUT", "E-Mail-Regel");
    add_reg(3, 384, 364, 246, 26, "DE89 3704 0044 0532 0130 00", "IBAN_ACCOUNT", 1.00f, "REDACT", "smartfill", "Smart-Fill (Rand-Median)"); // synthetic dummy test fixture
    add_reg(4, 384, 418, 256, 26, "Hafenstr. 42, 20457 Hamburg", "STREET_ADDRESS", 0.96f, "REDACT", "BLACKOUT", "Adress-Muster");
    add_reg(5, 896, 256, 156, 26, "+49 170 4829104", "PHONE_NUMBER", 0.97f, "REDACT", "PIXELATE", "Telefon (Pixelig)");
    add_reg(6, 896, 364, 126, 26, "KD-4819-NORD", "CUSTOM_ID", 0.71f, "REVIEW", "", "Pr\u00FCffall (System-1)");
    add_reg(7, 896, 310, 74, 26, "Sabine", "SAFE_FIRST_NAME_ONLY", 0.94f, "SAFE", "", "Nur Vorname (DSGVO-sicher)");
    g_app->initial_regions = g_app->regions;

    // 3. Populate representative v3 Studio annotations (zero clutter, crisp spacing)
    auto& st = g_app->studio;
    st.annotations.clear();
    {
        // Yellow Highlighter over invoice row 1
        v3::AnnotationItem hi{};
        hi.id = st.next_ann_id++;
        hi.kind = v3::AnnotationKind::Highlighter;
        hi.color_argb = 0xFFFACC15u;
        hi.opacity = 118;
        hi.stroke_width = 24.0f;
        hi.drop_shadow = false;
        hi.points = { {366.0f, 603.0f}, {620.0f, 603.0f}, {866.0f, 603.0f} };
        st.annotations.push_back(std::move(hi));

        // Curved red arrow pointing to redacted name
        v3::AnnotationItem arr{};
        arr.id = st.next_ann_id++;
        arr.kind = v3::AnnotationKind::Arrow;
        arr.arrow_style = v3::ArrowStyle::Curved;
        arr.x1 = 684.0f; arr.y1 = 228.0f;
        arr.x2 = 548.0f; arr.y2 = 266.0f;
        const v3::PointF cp = v3::DefaultCurveControlPoint(arr.x1, arr.y1, arr.x2, arr.y2);
        arr.ctrl_x = cp.x; arr.ctrl_y = cp.y - 14.0f;
        arr.color_argb = 0xFFEF4444u;
        arr.stroke_width = 4.0f;
        arr.drop_shadow = true;
        st.annotations.push_back(std::move(arr));

        // Callout arrow pointing to Smart-Fill IBAN
        v3::AnnotationItem cal{};
        cal.id = st.next_ann_id++;
        cal.kind = v3::AnnotationKind::Arrow;
        cal.arrow_style = v3::ArrowStyle::Callout;
        cal.x1 = 835.0f; cal.y1 = 446.0f;
        cal.x2 = 636.0f; cal.y2 = 382.0f;
        cal.color_argb = 0xFF06B6D4u;
        cal.stroke_width = 3.5f;
        cal.font_size = 16;
        cal.text = L"IBAN per Smart-Fill";
        cal.drop_shadow = true;
        st.annotations.push_back(std::move(cal));

        // Textbox with dark pill (high-contrast bright emerald text)
        v3::AnnotationItem txt{};
        txt.id = st.next_ann_id++;
        txt.kind = v3::AnnotationKind::Text;
        txt.x1 = 944.0f; txt.y1 = 588.0f;
        txt.color_argb = 0xFF4ADE80u;
        txt.filled = true;
        txt.fill_argb = 0xF00F172Au;
        txt.font_size = 18;
        txt.text = L"DSGVO gepr\u00FCft \u2014 OK";
        txt.drop_shadow = true;
        st.annotations.push_back(std::move(txt));

        // Step Badges (1), (2), (3) — zero overlap with dates or labels
        const struct { float x; float y; int n; uint32_t col; } steps[3] = {
            { 358.0f, 268.0f, 1, 0xFFEF4444u },
            { 358.0f, 376.0f, 2, 0xFF06B6D4u },
            { 894.0f, 603.0f, 3, 0xFF2563EBu },
        };
        for (const auto& sp : steps) {
            v3::AnnotationItem sb{};
            sb.id = st.next_ann_id++;
            sb.kind = v3::AnnotationKind::StepBadge;
            sb.x1 = sp.x; sb.y1 = sp.y;
            sb.step_number = sp.n;
            sb.font_size = 18;
            sb.color_argb = sp.col;
            sb.drop_shadow = true;
            st.annotations.push_back(std::move(sb));
        }

        // Rounded focus frame around KPI 1
        v3::AnnotationItem sh{};
        sh.id = st.next_ann_id++;
        sh.kind = v3::AnnotationKind::Shape;
        sh.shape_style = v3::ShapeStyle::RoundedRect;
        sh.x1 = 220.0f; sh.y1 = 74.0f;
        sh.x2 = 556.0f; sh.y2 = 174.0f;
        sh.color_argb = 0xFF06B6D4u;
        sh.stroke_width = 3.0f;
        sh.filled = false;
        sh.drop_shadow = false;
        st.annotations.push_back(std::move(sh));
    }
    st.step_counter = 4;
    st.MarkPreviewDirty();

    // Seed 6 realistic recent pipette colors sampled from document
    st.recent_colors = { 0xFF06B6D4u, 0xFF0F172Au, 0xFF15803Du, 0xFFFACC15u, 0xFF7C3AEDu, 0xFFE2E8F0u };
    // Push 1 history entry so Undo button appears enabled in studio screenshots
    PushRegionHistory();

    auto render_main_png = [&](const std::wstring& fname, int w, int h) -> bool {
        return RenderMainToPng(out_dir, fname.c_str(), w, h);
    };

    auto render_kh_png = [&](const std::wstring& fname, int w, int h) -> bool {
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HDC scr = GetDC(nullptr);
        HDC mem = CreateCompatibleDC(scr);
        HBITMAP dib = CreateDIBSection(scr, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (scr) ReleaseDC(nullptr, scr);
        if (!mem || !dib || !bits) {
            if (dib) DeleteObject(dib);
            if (mem) DeleteDC(mem);
            return false;
        }
        HGDIOBJ old = SelectObject(mem, dib);
        privateshot::dialogs::ShortcutsAiDialogState dst{};
        dst.host = BuildDialogHost();
        privateshot::dialogs::PaintShortcutsAiDialogToDC(mem, w, h, &dst);
        GdiFlush();
        std::vector<uint8_t> out_bgra(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
        std::memcpy(out_bgra.data(), bits, out_bgra.size());
        for (size_t i = 3; i < out_bgra.size(); i += 4) out_bgra[i] = 255;
        SelectObject(mem, old);
        DeleteObject(dib);
        DeleteDC(mem);
        const std::wstring full = out_dir + L"\\" + fname;
        return v2::SaveBgraToPng(out_bgra, w, h, full);
    };

    bool all_ok = true;

    // Proof 1: Dark Studio Main Window (1440x900)
    g_app->dark_mode = true;
    st.active_tool = v3::StudioTool::Arrow;
    st.arrow_style = v3::ArrowStyle::Curved;
    st.color_picker_open = false;
    st.force_show_loupe = false;
    st.selected_ann_idx = -1;
    st.SetColorArgb(0xFFEF4444u);
    st.hovered_pixel_argb = 0xFF06B6D4u;
    st.has_hovered_pixel = true;
    if (!render_main_png(L"privateshot_v3_studio_dark.png", 1440, 900)) all_ok = false;

    // Proof 2: Dark Studio with HSV/Hex/RGB Color-Picker Popover + Live 9x9 Pipette Loupe (1440x900)
    g_app->dark_mode = true;
    st.active_tool = v3::StudioTool::Eyedropper;
    st.SetColorArgb(0xFF06B6D4u);
    st.color_picker_open = true;
    st.force_show_loupe = true;
    st.cursor_on_image = true;
    st.cursor_img_x = 586; // Crisp solid green KPI accent bar - clear of the IBAN callout pill,
    st.cursor_img_y = 120; // whose label the loupe must not hide (wave 14)
    {
        v3::EnsureStudioPreviewBuffer(st, g_app->raw_bgra, g_app->img_w, g_app->img_h, g_app->regions);
        uint32_t s_col = 0xFF06B6D4u;
        v3::SamplePixelBgra(st.preview_bgra, g_app->img_w, g_app->img_h, st.cursor_img_x, st.cursor_img_y, s_col);
        st.hovered_pixel_argb = s_col;
        st.has_hovered_pixel = true;
    }
    if (!render_main_png(L"privateshot_v3_pipette_colorpicker.png", 1440, 900)) all_ok = false;

    // Proof 3: Light Mode Studio Main Window (1440x900)
    g_app->dark_mode = false;
    g_app->redact_style = 3; // Smart-Fill active in context bar
    st.active_tool = v3::StudioTool::Redact;
    st.color_picker_open = false;
    st.force_show_loupe = false;
    st.cursor_on_image = false;
    st.has_hovered_pixel = false;
    st.SetColorArgb(0xFF2563EBu);
    if (!render_main_png(L"privateshot_v3_studio_light.png", 1440, 900)) all_ok = false;

    // Proof 4: Knowledge Hub in "Tasten & KI" Dialog (920x700)
    g_app->dark_mode = true;
    if (!render_kh_png(L"privateshot_v3_knowledge_hub.png", 920, 700)) all_ok = false;

    if (all_ok) {
        std::cout << "[PASS] Rendered 4 Studio visual proof PNGs cleanly.\n";
        return 0;
    }
    std::cerr << "[FAIL] Failed to render one or more Studio proof PNGs.\n";
    return 1;
}

// The editor view (kernel feature A): the checks of acceptance block D, driven
// through the real commands the gestures invoke - StudioPanBy, StudioZoomAt and
// the SCMD_ZOOM_RESET of the scale button - and read back from the layout and
// the painted picture. The wheel and middle-button routing lives in the window
// procedure: its branching (pointer over canvas vs. sidebar vs. delay pill) is
// handler structure, the selftest proves the commands themselves.
int RunEditorViewSelfTest(const std::wstring& out_dir) {
    EnablePerMonitorDpiAwareness();
    ProofApp app(out_dir);
    if (!app.ready) {
        std::cerr << "[FAIL] GdiplusStartup failed in --test-editor-view\n";
        return 1;
    }
    g_auto_deepscan = false;
    g_app->dark_mode = true;

    v3::StudioState& st = g_app->studio;
    int fails = 0;
    auto check = [&](bool cond, const char* what) {
        if (cond) return;
        std::cerr << "[FAIL] " << what << "\n";
        ++fails;
    };

    // The strip: 800 x 10000 synthetic rows. The first and the last 100 rows
    // carry their own gray (30 / 220), the middle 127 - so the strip row of a
    // read-back pixel decodes from the picture, and both ends of the strip are
    // tellable apart from the middle.
    const int img_w = 800, img_h = 10000;
    g_app->raw_bgra.assign(static_cast<size_t>(img_w) * img_h * 4u, 0);
    for (int y = 0; y < img_h; ++y) {
        const uint8_t gray = (y < 100) ? 30u : ((y >= img_h - 100) ? 220u : 127u);
        uint8_t* row = g_app->raw_bgra.data() + static_cast<size_t>(y) * img_w * 4;
        for (int x = 0; x < img_w; ++x) {
            row[x*4 + 0] = gray; row[x*4 + 1] = gray; row[x*4 + 2] = gray; row[x*4 + 3] = 255;
        }
    }
    g_app->img_w = img_w;
    g_app->img_h = img_h;
    g_app->raw_zeroed = false;
    g_app->regions.clear();
    st.view = v3::EditorView{};
    EnsureStudioPreviewBuffer(st, g_app->raw_bgra, img_w, img_h, g_app->regions);

    const int W = 1280, H = 800;
    LayoutUI(W, H);
    const auto& lo = g_app->studio_layout;

    std::vector<uint8_t> px;
    const auto gray_at = [&px, W](int x, int y) -> uint8_t {
        return px[(static_cast<size_t>(y) * W + x) * 4 + 1];  // green == the band gray
    };
    auto render = [&](const wchar_t* fname) {
        return RenderMainToPng(out_dir, fname, W, H, &px);
    };

    // --- D9 the open: the fit of a 10000-row strip at 1280x800 lands on the
    // 10% floor, top-anchored (inner height 650 / 10000 = 6.5% < 10%), first
    // row 18 px below the canvas top, centered on the 880 px of inner width.
    check(std::fabs(lo.canvas_scale - 0.10f) < 0.0005f, "D9 the open fit of the strip lands on the 10% floor");
    check(std::fabs(lo.canvas_oy - 104.0f) < 0.5f, "D9 the first strip row sits 18 px below the canvas top");
    check(std::fabs(lo.canvas_ox - 472.0f) < 0.5f, "D9 the strip is centered on the inner width");
    check(st.view.pan_x == 0.0f && st.view.pan_y == 0.0f, "invariant 1: the fit keeps the pan at (0,0)");
    check(render(L"privateshot_capture_editor_strip_open.png"), "the strip-open picture rendered");
    check(gray_at(512, 106) == 30, "D9 the first strip rows (gray 30) read at the canvas top");
    check(gray_at(512, 300) == 127, "the strip body reads at its placed rows");

    // --- D8, fit side: the banner switch re-fits below the banner row and the
    // view stays the fit (pan (0,0), invariant 1); without the banner the same
    // placement comes back.
    g_app->last_learn_banner = L"Testbanner";
    LayoutUI(W, H);
    check(std::fabs(lo.canvas_oy - 130.0f) < 0.5f, "D8 the fit re-anchors below the banner row (44 px pad)");
    check(st.view.pan_x == 0.0f && st.view.pan_y == 0.0f, "invariant 1: the re-fit keeps the pan at (0,0)");
    g_app->last_learn_banner.clear();
    LayoutUI(W, H);

    // --- D1 (the command side), D2: the pan command moves both axes out of
    // the fit (fit placement (472,104): the stored pan starts at (418, 18)).
    StudioPanBy(nullptr, 120.0f, -300.0f);
    check(st.view.scale > 0.0f, "D1 a pan leaves the fit mode");
    check(st.view.pan_x == 418.0f + 120.0f && st.view.pan_y == 18.0f - 300.0f,
          "D2 the pan command moves the placement on both axes");
    LayoutUI(W, H);
    check(std::fabs(lo.canvas_ox - 592.0f) < 0.5f && std::fabs(lo.canvas_oy + 196.0f) < 0.5f,
          "D1 the pan reaches the placement the paint reads");

    // --- D12: the scale button restores the fit.
    HandleStudioContextCmd(nullptr, v3::SCMD_ZOOM_RESET);
    LayoutUI(W, H);
    check(st.view.pan_x == 0.0f && st.view.pan_y == 0.0f && st.view.scale == 0.0f,
          "D12 the scale button restores the fit state");
    check(std::fabs(lo.canvas_scale - 0.10f) < 0.0005f && std::fabs(lo.canvas_oy - 104.0f) < 0.5f,
          "D12 the scale button restores the fit placement");

    // --- D11: the view gestures write no history (and the positive control
    // proves that the check itself can see a history entry).
    check(!g_app->history.can_undo(), "D11 precondition: the fresh document has no history");
    const size_t regions0 = g_app->regions.size();
    StudioPanBy(nullptr, 0.0f, -100.0f);
    StudioZoomAt(nullptr, 0.20f, 512.0f, 604.0f);
    LayoutUI(W, H);
    check(g_app->regions.size() == regions0, "D11 the view gestures create no regions");
    check(!g_app->history.can_undo(), "D11 the view gestures write no history");
    PushRegionHistory();
    check(g_app->history.can_undo(), "D11 positive control: a region change writes history");

    // --- D3 the zoom anchor: the focus is the strip center on the screen;
    // both steps must hold the image point under it at its screen place.
    st.view = v3::EditorView{};
    LayoutUI(W, H);
    const float f0x = lo.canvas_ox + lo.canvas_scale * img_w * 0.5f;
    const float f0y = lo.canvas_oy + lo.canvas_scale * img_h * 0.5f;
    StudioZoomAt(nullptr, 0.20f, f0x, f0y);
    LayoutUI(W, H);
    check(std::fabs(st.view.scale - 0.30f) < 0.0005f, "D3 the first step landed on 30%");
    check(std::fabs(lo.canvas_oy + lo.canvas_scale * img_h * 0.5f - f0y) <= 1.0f,
          "D3 the zoom holds the strip center row at its screen place");
    check(std::fabs(lo.canvas_ox + lo.canvas_scale * img_w * 0.5f - f0x) <= 1.0f,
          "D3 the zoom holds the strip center column at its screen place");
    StudioZoomAt(nullptr, 0.20f, f0x, f0y);
    LayoutUI(W, H);
    check(std::fabs(st.view.scale - 0.50f) < 0.0005f, "D3 the second step landed on 50%");
    check(std::fabs(lo.canvas_oy + lo.canvas_scale * img_h * 0.5f - f0y) <= 1.0f,
          "D3 the second step still holds the strip center at its screen place");
    check(render(L"privateshot_capture_editor_zoom_anchor.png"), "the zoom-anchor picture rendered");
    check(gray_at(512, 604) == 127, "D3 the picture shows the strip center at the focus");

    // --- D5 below the floor: at the 10% floor a further zoom-out step changes
    // neither the scale nor the pan.
    st.view = v3::EditorView{};
    LayoutUI(W, H);
    StudioPanBy(nullptr, 0.0f, -10.0f);
    const float pan_before = st.view.pan_y;
    StudioZoomAt(nullptr, -0.20f, 512.0f, 604.0f);
    check(st.view.scale == 0.10f && st.view.pan_y == pan_before,
          "D5 at the 10% floor a further zoom-out changes nothing");

    // --- D6: at 100% the drawn canvas matches the source pixel for pixel.
    st.view.scale = 1.0f;
    st.view.pan_x = 0.0f;
    st.view.pan_y = 0.0f;
    LayoutUI(W, H);
    check(std::fabs(lo.canvas_scale - 1.0f) < 0.0005f && std::fabs(lo.canvas_ox - 54.0f) < 0.5f
          && std::fabs(lo.canvas_oy - 86.0f) < 0.5f, "D6 the 100% view sits at the canvas origin");
    EnsureStudioPreviewBuffer(st, g_app->raw_bgra, img_w, img_h, g_app->regions);
    check(render(L"privateshot_capture_editor_d6_scale100.png"), "the 100% comparison picture rendered");
    bool d6_ok = true;
    const auto band_gray = [&](int row) -> uint8_t {
        return (row < 100) ? 30u : ((row >= img_h - 100) ? 220u : 127u);
    };
    for (int y = 90; y < 300 && d6_ok; y += 9) {
        const uint8_t want = band_gray(y - 86);  // placement (54, 86)
        for (int dx = 0; dx < 64 && d6_ok; dx += 9) {
            if (gray_at(200 + dx, y) != want) d6_ok = false;
        }
    }
    check(d6_ok, "D6 the drawn canvas matches the source rows pixel for pixel");

    // --- D8, explicit side: the banner switch keeps the explicit view state;
    // the clamp window shifts with the banner pad and shifts back.
    st.view = v3::EditorView{};
    LayoutUI(W, H);
    StudioPanBy(nullptr, 0.0f, -5000.0f);
    LayoutUI(W, H);
    check(std::fabs(lo.canvas_oy + 895.0f) < 0.5f, "the pan clamps so the strip end stays visible");
    g_app->last_learn_banner = L"Testbanner";
    LayoutUI(W, H);
    const float pan_before_banner = st.view.pan_y;
    g_app->last_learn_banner = L"Testbanner";
    LayoutUI(W, H);
    check(st.view.scale > 0.0f && st.view.pan_y == pan_before_banner,
          "invariant 8: the explicit view state survives the banner switch");
    check(std::fabs(lo.canvas_oy + 869.0f) < 0.5f, "D8 the clamp window shifts with the banner pad");
    check(lo.canvas_oy + 10000.0f * lo.canvas_scale >= lo.canvas_rect.Y + 1.0f,
          "invariant 6: at least one strip row stays visible with the banner");
    g_app->last_learn_banner.clear();
    LayoutUI(W, H);
    check(std::fabs(lo.canvas_oy + 895.0f) < 0.5f, "D8 without the banner the placement is the same again");

    // --- D4 / D10: the strip pushed to both ends stays reachable; the clamp
    // keeps rows visible at each end.
    check(render(L"privateshot_capture_editor_pan_bottom.png"), "the pan-bottom picture rendered");
    check(gray_at(512, 100) == 220, "D4 the last strip rows (gray 220) read at the canvas top");
    check(gray_at(512, 90) == 127, "the rows above the end band keep the middle gray");
    StudioPanBy(nullptr, 0.0f, 20000.0f);
    LayoutUI(W, H);
    check(lo.canvas_oy < lo.canvas_rect.Y + lo.canvas_rect.Height,
          "D10 the clamp keeps at least one strip row visible");
    check(render(L"privateshot_capture_editor_pan_top.png"), "the pan-top picture rendered");
    check(gray_at(512, 758) == 30, "D4 the first strip rows (gray 30) read at the canvas bottom");
    check(gray_at(512, 770) == 127, "the rows below the start band keep the middle gray");

    // --- Header layout non-overlap regression across narrow/wide widths and UI scales (#22)
    {
        const int test_widths[] = {640, 800, 960, 1100, 1200, 1260, 1280, 1440, 1920};
        const float test_scales[] = {1.0f, 1.30f, 1.50f, 1.85f};
        const bool test_tabs[] = {false, true};
        const auto overlaps = [](const Gdiplus::RectF& a, const Gdiplus::RectF& b) -> bool {
            return (a.X < b.X + b.Width - 0.1f) && (b.X < a.X + a.Width - 0.1f) &&
                   (a.Y < b.Y + b.Height - 0.1f) && (b.Y < a.Y + a.Height - 0.1f);
        };
        int layout_checks = 0;
        bool layout_ok = true;
        for (bool guard_tab : test_tabs) {
            for (float sc : test_scales) {
                for (int cw_t : test_widths) {
                    v3::StudioLayoutInput lin{};
                    lin.cw = cw_t;
                    lin.ch = 620;
                    lin.ui_scale = sc;
                    lin.guard_tab = guard_tab;
                    lin.has_image = true;
                    lin.guard_open_count = 3;
                    lin.delay_sec = 3;
                    lin.id_tab_editor = ID_TAB_EDITOR;
                    lin.id_tab_guard = ID_TAB_GUARD;
                    lin.id_capture = ID_BTN_CAPTURE;
                    lin.id_capture_full = ID_BTN_CAPTURE_FULL;
                    lin.id_capture_delay = ID_BTN_CAPTURE_DELAY;
                    lin.id_undo = ID_BTN_UNDO;
                    lin.id_redo = ID_BTN_REDO;
                    lin.id_zoom_out = ID_BTN_ZOOM_OUT;
                    lin.id_zoom_in = ID_BTN_ZOOM_IN;
                    lin.id_clipboard = ID_BTN_CLIPBOARD;
                    lin.id_quick_save = ID_BTN_QUICK_SAVE;
                    lin.id_save = ID_BTN_SAVE;
                    lin.id_protect = ID_BTN_PROTECT_LEVELS;
                    lin.id_shortcuts_ai = ID_BTN_SHORTCUTS_AI;
                    lin.id_more_menu = ID_BTN_MORE_MENU;
                    v3::StudioState lst{};
                    v3::StudioLayout lout{};
                    v3::ComputeStudioLayout(lin, lst, {}, lout);
                    for (size_t i = 0; i < lout.header_btns.size(); ++i) {
                        const auto& a = lout.header_btns[i].rect;
                        if (a.X < -0.1f || a.X + a.Width > static_cast<float>(lout.cw) + 0.1f || a.Width < 1.0f) {
                            layout_ok = false;
                        }
                        for (size_t j = i + 1; j < lout.header_btns.size(); ++j) {
                            if (overlaps(a, lout.header_btns[j].rect)) {
                                layout_ok = false;
                            }
                        }
                    }
                    ++layout_checks;
                }
            }
        }
        check(layout_ok && layout_checks == 72,
              "header layout buttons stay inside bounds and non-overlapping across widths and UI scales");
    }

    if (fails == 0) {
        std::cout << "[PASS] editor view complete\n";
        return 0;
    }
    std::cerr << "[FAIL] " << fails << " editor-view checks failed\n";
    return 1;
}

// Screenshot proofs of the three ways an image enters the editor: a file, a
// window, a scrolling area. Everything on the pictures is synthetic.
int RunRenderCaptureProof(const std::wstring& out_dir) {
    EnablePerMonitorDpiAwareness();
    ProofApp app(out_dir);
    if (!app.ready) {
        std::cerr << "[FAIL] GdiplusStartup failed in --render-capture-proof\n";
        return 1;
    }
    // No scan in the background: it would work on the state this function frees.
    g_auto_deepscan = false;
    g_app->dark_mode = true;

    bool all_ok = RenderMainToPng(out_dir, L"privateshot_capture_hero.png", 1280, 800);
    if (!all_ok) std::cerr << "[FAIL] capture proofs: the hero picture failed\n";
    const std::wstring sample = out_dir + L"\\privateshot_proof_sample.png";
    // The loader the menu and the command line take.
    const bool opened = privateshot::proof::WriteSampleImage(sample) && LoadImageFileIntoEditor(nullptr, sample);
    DeleteFileW(sample.c_str());
    if (opened) {
        std::vector<uint8_t> pixels;
        const bool file_ok = RenderMainToPng(out_dir, L"privateshot_capture_file_opened.png", 1280, 800, &pixels) &&
                             privateshot::proof::BannerReadBack("file-opened", pixels, 1280, 800, g_app->studio_layout.canvas_banner_rect);
        if (!file_ok) std::cerr << "[FAIL] capture proofs: the file-opened picture failed\n";
        all_ok = file_ok && all_ok;
        InferenceEngine::SecureZeroAndVerify(pixels);
    } else {
        std::cerr << "[FAIL] capture proofs: the sample file did not open\n";
        all_ok = false;
    }

    // The File-Guard edit. The entry from a finding fills these fields and sets
    // its banner the same way; it needs a scanned folder, so it is not gone
    // here. The banner and both buttons are read back from the picture.
    if (opened) {
        g_app->guard_edit_uid = 1;
        g_app->guard_edit_page = 0;
        g_app->img_from_screen = false;
        g_app->last_learn_banner =
            L"Datei-W\u00E4chter: \u201EBeispiel-Bericht.png\u201C (Seite 1) \u2014 Rahmen pr\u00FCfen/anpassen & oben \u201EOriginaldatei geschw\u00E4rzt ersetzen\u201C klicken.";
        g_app->last_banner_is_success = false;
        const v3::StudioTheme theme = v3::MakeStudioTheme(g_app->dark_mode, g_app->cvd_mode, g_app->show_patterns);
        const v3::StudioLayout& lo = g_app->studio_layout;
        std::vector<uint8_t> pixels;
        const bool guard_ok = RenderMainToPng(out_dir, L"privateshot_capture_guard_edit.png", 1280, 800, &pixels) &&
                              privateshot::proof::BannerReadBack("guard-edit", pixels, 1280, 800, lo.canvas_banner_rect) &&
                              privateshot::proof::ButtonReadBack("guard-edit", "replace", pixels, 1280, 800, lo.guard_replace_rect, theme.safe_col) &&
                              privateshot::proof::ButtonReadBack("guard-edit", "back", pixels, 1280, 800, lo.guard_back_rect, theme.surface_bg);
        if (!guard_ok) std::cerr << "[FAIL] capture proofs: the guard-edit picture failed\n";
        all_ok = guard_ok && all_ok;
        InferenceEngine::SecureZeroAndVerify(pixels);
        g_app->guard_edit_uid = 0;
        g_app->guard_edit_page = 0;
    }

    if (privateshot::proof::HasDesktop()) {
        privateshot::proof::Scene hover;
        if (hover.Start(L"hover")) {
            const privateshot::proof::SceneRects& r = hover.rects();
            all_ok = privateshot::proof::RenderWindowHoverProof(g_app->engine, r.backdrop, r.document,
                                                               out_dir + L"\\privateshot_capture_window_hover.png") &&
                     all_ok;
        } else {
            std::cerr << "[FAIL] capture proofs: the scene did not come up\n";
            all_ok = false;
        }
        privateshot::proof::Scene scroll;
        if (scroll.Start(L"scroll")) {
            const privateshot::proof::SceneRects& r = scroll.rects();
            scrollcap::ScrollCaptureResult result = privateshot::proof::RunScrollProofCapture(
                g_app->engine, r.backdrop, r.scrolling, out_dir + L"\\privateshot_capture_scroll_session.png");
            const bool long_enough = result.height > r.scrolling.bottom - r.scrolling.top + 400;
            if (result.end == scrollcap::CaptureEnd::Taken && long_enough) {
                FinishScrollCapture(nullptr, result);
                std::vector<uint8_t> pixels;
                const bool result_ok =
                    RenderMainToPng(out_dir, L"privateshot_capture_scroll_result.png", 1280, 800, &pixels) &&
                    privateshot::proof::BannerReadBack("scroll-result", pixels, 1280, 800, g_app->studio_layout.canvas_banner_rect);
                if (!result_ok) std::cerr << "[FAIL] capture proofs: the scroll result picture failed\n";
                all_ok = result_ok && all_ok;
                InferenceEngine::SecureZeroAndVerify(pixels);
            } else {
                std::cerr << "[FAIL] capture proofs: the scroll capture took no strip\n";
                all_ok = false;
            }
            InferenceEngine::SecureZeroAndVerify(result.bgra);
        } else {
            std::cerr << "[FAIL] capture proofs: the scene did not come up\n";
            all_ok = false;
        }
    } else {
        std::cout << "[SKIP] window and scroll proofs: no interactive desktop in this session\n";
    }

    if (all_ok) {
        std::cout << "[PASS] Rendered the capture proofs cleanly.\n";
        return 0;
    }
    std::cerr << "[FAIL] Failed to render one or more capture proofs.\n";
    return 1;
}

} // namespace

#endif // PRIVATESHOT_WIN32_PROOFS_H
