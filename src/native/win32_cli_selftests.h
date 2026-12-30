// Command-line self-tests: the engine self-test, the bench image and the
// learning test.
// A part of the app's one translation unit: main_win32.cpp includes it in
// definition order, nothing else does.
#ifndef PRIVATESHOT_WIN32_CLI_SELFTESTS_H
#define PRIVATESHOT_WIN32_CLI_SELFTESTS_H

namespace {

int RunSelfTest(const std::wstring& out_png) {
    if (privateshot::ui::RunUiStringsSelfTest() != 0) return 6;
    if (RunNameListSelfTest() != 0) return 12;
    if (RunFileNameNameSelfTest() != 0) return 21;
    if (privateshot::RunKeyRescueSelfTest() != 0) return 22;
    if (privateshot::RunCredentialLabelSelfTest() != 0) return 23;
    if (privateshot::RunCardGlueSelfTest() != 0) return 24;
    if (privateshot::RunLabelGlueSelfTest() != 0) return 25;
    if (privateshot::RunLabelValueSelfTest() != 0) return 26;
    if (privateshot::RunFragmentAnchorSelfTest() != 0) return 27;
    if (RunIpDetectSelfTest() != 0) return 20;
    // Learned custom regexes must not carry a catastrophic-backtracking shape.
    if (InferenceEngine::IsSafeCustomStructuralRegex("(\\d+)+") ||
        InferenceEngine::IsSafeCustomStructuralRegex("(a*)*") ||
        !InferenceEngine::IsSafeCustomStructuralRegex("^\\d{2}-\\d{4}$") ||
        !InferenceEngine::IsSafeCustomStructuralRegex("^\\d+$")) {
        std::cerr << "[FAIL] Custom-regex nested-quantifier guard did not behave as expected.\n";
        return 13;
    }
    std::cout << "[PASS] Custom-regex guard verified (nested quantifiers rejected)\n";
    InferenceEngine eng;
    if (!eng.InitializeFromEmbeddedResources(8, false)) {
        std::cerr << "[FAIL] Could not load embedded PE resources or manifest.\n";
        return 2;
    }
    const auto& ri = eng.GetResourceInfo();
    std::cout << "[PASS] Embedded resources verified (gliner=" << ri.gliner_bytes
              << "B, ocr_onnx=" << ri.ocr_onnx_bytes
              << "B, ocr_bin=" << ri.ocr_bin_bytes
              << "B, ort_loaded=" << (ri.ort_loaded ? "true" : "false")
              << ", ort_ver=" << ri.ort_version << ")\n";

    std::vector<PS_Token> toks = {
        {0, "Hey", 30, 40, 28, 16, 0.96f, 0, 0},
        {1, "Sarah,", 64, 40, 48, 16, 0.97f, 0, 0},
        {2, "verify", 118, 40, 42, 16, 0.98f, 0, 0},
        {3, "Marcus", 166, 40, 52, 16, 0.97f, 0, 0},
        {4, "Vance", 224, 40, 44, 16, 0.97f, 0, 0},
        {5, "First", 30, 80, 32, 16, 0.98f, 1, 0},
        {6, "Name:", 68, 80, 44, 16, 0.98f, 1, 0},
        {7, "Lucas", 118, 80, 40, 16, 0.97f, 1, 0},
        {8, "Reviewer:", 30, 120, 62, 16, 0.97f, 2, 0},
        {9, "Sarah", 98, 120, 44, 16, 0.97f, 2, 0},
        {10, "J.", 148, 120, 14, 16, 0.95f, 2, 0},
        {11, "d.chen@acme.io", 30, 160, 118, 16, 0.99f, 3, 0}, // synthetic dummy test fixture
    };
    auto regions = eng.ClassifyTokens(toks);

    bool has_safe_sarah = false, has_safe_lucas = false, has_redact_marcus = false, has_review_sarahj = false, has_redact_email = false;
    for (const auto& r : regions) {
        if (r.text == "Sarah," && r.action == "SAFE") has_safe_sarah = true;
        if (r.text == "Lucas" && r.action == "SAFE") has_safe_lucas = true;
        if (r.text == "Marcus Vance" && r.action == "REDACT") has_redact_marcus = true;
        if (r.text == "Sarah J." && r.action == "REVIEW") has_review_sarahj = true;
        if (r.text == "d.chen@acme.io" && r.action == "REDACT") has_redact_email = true; // synthetic dummy test fixture
    }
    if (!(has_safe_sarah && has_safe_lucas && has_redact_marcus && has_review_sarahj && has_redact_email)) {
        std::cerr << "[FAIL] Classification rule mismatch!\n";
        for (const auto& r : regions) {
            std::cerr << "  " << r.action << " | " << r.data_type << " | " << r.text << " (" << r.reason << ")\n";
        }
        return 3;
    }
    std::cout << "[PASS] Classification rule verified (First-Name-Only=SAFE, FullName=REDACT, Ambiguous=REVIEW, Email=REDACT)\n";

    const int w = 400, h = 240;
    std::vector<uint8_t> raw_bgra(static_cast<size_t>(w) * h * 4, 240);
    for (size_t i = 3; i < raw_bgra.size(); i += 4) raw_bgra[i] = 255;

    bool zero_ok = false;
    if (!eng.ApplyRedactionsAndZero(raw_bgra, w, h, regions, out_png, zero_ok) || !zero_ok) {
        std::cerr << "[FAIL] Failed to write redacted PNG or verify RtlSecureZeroMemory.\n";
        return 4;
    }
    std::cout << "[PASS] Raw RAM buffer zeroed (RtlSecureZeroMemory)\n";

    std::string net_rep;
    if (!eng.VerifyZeroNetworkActivity(net_rep)) {
        std::cerr << "[FAIL] Network DLL loaded: " << net_rep << "\n";
        return 5;
    }
    std::cout << "[PASS] Firewall check: 0 network sockets (" << net_rep << ")\n";
    return 0;
}

int RunBenchImage(const std::wstring& in_img, const std::wstring& out_json) {
    InferenceEngine eng;
    if (!eng.InitializeFromEmbeddedResources(8, false)) return 2;
    Gdiplus::Bitmap bmp(in_img.c_str());
    if (bmp.GetLastStatus() != Gdiplus::Ok) return 3;
    int w = static_cast<int>(bmp.GetWidth()), h = static_cast<int>(bmp.GetHeight());
    Gdiplus::Rect rc(0, 0, w, h);
    Gdiplus::BitmapData bd;
    if (bmp.LockBits(&rc, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bd) != Gdiplus::Ok) return 4;
    std::vector<uint8_t> bgra(static_cast<size_t>(w) * h * 4);
    for (int y = 0; y < h; ++y) {
        std::memcpy(bgra.data() + static_cast<size_t>(y) * w * 4,
                    reinterpret_cast<const uint8_t*>(bd.Scan0) + static_cast<size_t>(y) * bd.Stride,
                    static_cast<size_t>(w) * 4);
    }
    bmp.UnlockBits(&bd);
    auto regs = eng.AnalyzeBGRA(bgra, w, h);
    InferenceEngine::SecureZeroAndVerify(bgra);
    auto jesc = [](const std::string& s) {
        std::string o;
        for (unsigned char c : s) {
            if (c == '"' || c == '\\') { o.push_back('\\'); o.push_back(static_cast<char>(c)); }
            else if (c < 0x20) { char b[8]; snprintf(b, sizeof(b), "\\u%04x", c); o += b; }
            else o.push_back(static_cast<char>(c));
        }
        return o;
    };
    std::ofstream ofs(out_json, std::ios::binary);
    if (!ofs.is_open()) {
        std::cerr << "[FAIL] Cannot open benchmark output JSON path for writing.\n";
        return 5;
    }
    ofs << "{\"regions\":[";
    for (size_t i = 0; i < regs.size(); ++i) {
        const auto& r = regs[i];
        if (i) ofs << ",";
        ofs << "{\"x\":" << r.x << ",\"y\":" << r.y << ",\"w\":" << r.w << ",\"h\":" << r.h
            << ",\"text\":\"" << jesc(r.text) << "\",\"data_type\":\"" << r.data_type
            << "\",\"action\":\"" << r.action << "\",\"confidence\":" << r.confidence
            << ",\"reason\":\"" << jesc(r.reason) << "\"}";
    }
    ofs << "]}\n";
    ofs.flush();
    if (!ofs.good()) {
        std::cerr << "[FAIL] Failed to write benchmark output JSON.\n";
        return 6;
    }
    return 0;
}

int RunLearningTest(const std::wstring& temp_db_path) {
    SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", temp_db_path.c_str());
    DeleteFileW(temp_db_path.c_str());

    // Session 1: User manually boxes 'Xqzvorth, Vjeko' + 'ZX-88412' + cross-column 'Tarek | Bensaid' + 4-char 'P-42', AND LFM-3 discovers 'Kryzov, Narek'
    {
        InferenceEngine eng1;
        if (!eng1.InitializeFromEmbeddedResources(4, true)) return 2;
        std::vector<PS_Token> t1 = {
            {0, "Notiz", 20, 30, 42, 14, 0.98f, 0, 0},
            {1, "Xqzvorth,", 90, 30, 68, 14, 0.96f, 0, 1},
            {2, "Vjeko", 164, 30, 42, 14, 0.96f, 0, 1},
            {3, "ZX-88412", 240, 30, 66, 14, 0.98f, 0, 2},
            {4, "Kryzov,", 330, 30, 56, 14, 0.96f, 0, 3},
            {5, "Narek", 392, 30, 44, 14, 0.96f, 0, 3},
            {6, "Tarek", 50, 70, 44, 14, 0.96f, 1, 4},
            {7, "Bensaid", 180, 70, 58, 14, 0.96f, 1, 5},
            {8, "P-42", 50, 110, 36, 14, 0.98f, 2, 6},
        };
        auto init_regs = eng1.ClassifyTokens(t1);
        std::vector<PS_Region> final_regs = init_regs;
        // User draws surgical manual boxes over 'Xqzvorth, Vjeko', 'ZX-88412', cross-column 'Tarek Bensaid', and 4-char code 'P-42'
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

        PS_Region m_cross{};
        m_cross.id = 902; m_cross.x = 46; m_cross.y = 68; m_cross.w = 198; m_cross.h = 18;
        m_cross.text = "<manuelle Box>"; m_cross.data_type = "MANUAL_REDACTION";
        m_cross.action = "REDACT"; m_cross.confidence = 1.0f; m_cross.user_overridden = true;
        final_regs.push_back(m_cross);

        PS_Region m_short{};
        m_short.id = 903; m_short.x = 48; m_short.y = 108; m_short.w = 42; m_short.h = 18;
        m_short.text = "<manuelle Box>"; m_short.data_type = "MANUAL_REDACTION";
        m_short.action = "REDACT"; m_short.confidence = 1.0f; m_short.user_overridden = true;
        final_regs.push_back(m_short);

        // LFM-3 d1-2B ("Second Brain") discovers 'Kryzov, Narek' and user confirms on Save
        PS_Region lfm_hit{};
        lfm_hit.id = 904; lfm_hit.x = 328; lfm_hit.y = 28; lfm_hit.w = 110; lfm_hit.h = 18;
        lfm_hit.text = "Kryzov, Narek"; lfm_hit.data_type = "FULL_NAME";
        lfm_hit.action = "REDACT"; lfm_hit.confidence = 0.89f;
        lfm_hit.reason = "LFM3 d1-2B Multimodal-Tiefenscan";
        final_regs.push_back(lfm_hit);

        int new_rx = 0;
        bool upd = false;
        if (!eng1.CommitUserLearningAndSave(init_regs, final_regs, t1, new_rx, upd) || !upd) {
            std::cerr << "[FAIL] CommitUserLearningAndSave did not persist update.\n";
            return 3;
        }
        PS_HeuristicsStats st1 = eng1.GetHeuristicsStats();
        if (st1.lfm_teacher_distillations < 1) {
            std::cerr << "[FAIL] LFM-3 Teacher-Student distillation counter was not incremented.\n";
            return 3;
        }
    }

    // Verify ZERO plaintext personal names or raw digits exist in persisted JSON
    {
        std::ifstream ifs(temp_db_path);
        std::string raw_db((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        if (raw_db.empty() || raw_db.find("Xqzvorth") != std::string::npos || raw_db.find("xqzvorth") != std::string::npos ||
            raw_db.find("Vjeko") != std::string::npos || raw_db.find("vjeko") != std::string::npos ||
            raw_db.find("Kryzov") != std::string::npos || raw_db.find("kryzov") != std::string::npos ||
            raw_db.find("Narek") != std::string::npos || raw_db.find("narek") != std::string::npos ||
            raw_db.find("Tarek") != std::string::npos || raw_db.find("tarek") != std::string::npos ||
            raw_db.find("Bensaid") != std::string::npos || raw_db.find("bensaid") != std::string::npos ||
            raw_db.find("P-42") != std::string::npos || raw_db.find("88412") != std::string::npos) {
            std::cerr << "[FAIL] Plaintext leak or empty heuristics DB!\n";
            return 4;
        }
    }

    // Session 2: Fresh process/engine loads learned DB, checks cross-column & 4-char code transfer + (0,0)/(+5,+3)/(+11,+6) crop-shift OCR invariance
    {
        InferenceEngine eng2;
        if (!eng2.InitializeFromEmbeddedResources(4, true)) return 5;
        std::vector<PS_Token> t2 = {
            {0, "Vjeko", 30, 30, 42, 14, 0.96f, 0, 0},
            {1, "Xqzvorth", 78, 30, 64, 14, 0.96f, 0, 0},
            {2, "Narek", 170, 30, 44, 14, 0.96f, 0, 1},
            {3, "Kryzov", 220, 30, 52, 14, 0.96f, 0, 1},
            {4, "ZX-10953", 310, 30, 66, 14, 0.98f, 0, 2},
            {5, "Hi", 30, 70, 18, 14, 0.98f, 1, 0},
            {6, "Vjeko,", 54, 70, 46, 14, 0.97f, 1, 0},
            {7, "Tarek", 30, 110, 44, 14, 0.96f, 2, 3},
            {8, "|", 96, 110, 6, 14, 0.96f, 2, 4},
            {9, "Bensaid", 140, 110, 58, 14, 0.96f, 2, 5},
            {10, "P-99", 240, 110, 36, 14, 0.98f, 2, 6},
        };
        auto r2 = eng2.ClassifyTokens(t2);
        bool name_redacted = false, lfm_distilled_redacted = false, code_redacted = false;
        bool hi_vjeko_safe = false, cross_col_redacted = false, short_code_redacted = false;
        for (const auto& r : r2) {
            if (r.action == "REDACT" && r.x <= 35 && (r.x + r.w) >= 135 && r.y <= 35) name_redacted = true;
            if (r.action == "REDACT" && r.x <= 175 && (r.x + r.w) >= 265 && r.y <= 35) lfm_distilled_redacted = true;
            if (r.action == "REDACT" && r.text == "ZX-10953") code_redacted = true;
            if (r.action == "SAFE" && r.text == "Vjeko,") hi_vjeko_safe = true;
            if (r.action == "REDACT" && r.y >= 100 && r.x <= 35 && (r.x + r.w) >= 190) cross_col_redacted = true;
            if (r.action == "REDACT" && r.text == "P-99") short_code_redacted = true;
        }
        DeleteFileW(temp_db_path.c_str());
        if (!name_redacted || !lfm_distilled_redacted || !code_redacted || !hi_vjeko_safe ||
            !cross_col_redacted || !short_code_redacted) {
            std::cerr << "[FAIL] Reapplication mismatch: name=" << name_redacted
                      << " lfm_distilled=" << lfm_distilled_redacted
                      << " code=" << code_redacted << " safe_greeting=" << hi_vjeko_safe
                      << " cross_col=" << cross_col_redacted << " short_code=" << short_code_redacted << "\n";
            return 6;
        }

        // Crop-shift OCR invariance verification across (0,0), (+5,+3), (+11,+6) cropped frames with split dark/light border
        const int cw_full = 440, ch_full = 140;
        std::vector<uint8_t> canvas_bgra(static_cast<size_t>(cw_full) * ch_full * 4, 255);
        ULONG_PTR gdip_tok = 0;
        Gdiplus::GdiplusStartupInput gdip_in;
        if (Gdiplus::GdiplusStartup(&gdip_tok, &gdip_in, nullptr) != Gdiplus::Ok) {
            std::cerr << "[FAIL] GdiplusStartup failed in RunLearningTest.\n";
            return 7;
        }
        {
            Gdiplus::Bitmap bmp(cw_full, ch_full, cw_full * 4, PixelFormat32bppARGB, canvas_bgra.data());
            Gdiplus::Graphics gr(&bmp);
            Gdiplus::SolidBrush darkNav(Gdiplus::Color(255, 24, 32, 46));
            gr.FillRectangle(&darkNav, 0, 0, 18, ch_full);
            Gdiplus::FontFamily ff(L"Segoe UI");
            Gdiplus::Font font(&ff, 16, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::SolidBrush ink(Gdiplus::Color(255, 18, 22, 28));
            gr.DrawString(L"Kontakt: Hannah Bergmann", -1, &font, Gdiplus::PointF(28.0f, 28.0f), &ink);
            gr.DrawString(L"Personal-Nr: ZX-10953", -1, &font, Gdiplus::PointF(28.0f, 64.0f), &ink);
        }
        Gdiplus::GdiplusShutdown(gdip_tok);

        const int shifts[3][2] = { {0, 0}, {5, 3}, {11, 6} };
        const int crop_w = 360, crop_h = 110;
        for (int sidx = 0; sidx < 3; ++sidx) {
            int ox = shifts[sidx][0], oy = shifts[sidx][1];
            std::vector<uint8_t> crop(static_cast<size_t>(crop_w) * crop_h * 4, 255);
            for (int r = 0; r < crop_h; ++r) {
                std::memcpy(
                    crop.data() + static_cast<size_t>(r) * crop_w * 4,
                    canvas_bgra.data() + (static_cast<size_t>(oy + r) * cw_full + ox) * 4,
                    static_cast<size_t>(crop_w) * 4
                );
            }
            auto ctoks = eng2.ExtractTokensFromBGRA(crop, crop_w, crop_h);
            auto cregs = eng2.ClassifyTokens(ctoks);
            bool has_person = false, has_code = false;
            for (const auto& cr : cregs) {
                if (cr.action == "REDACT" && (cr.text.find("Bergmann") != std::string::npos || cr.text.find("Hannah") != std::string::npos)) {
                    has_person = true;
                }
                if (cr.action == "REDACT" && cr.text.find("10953") != std::string::npos) {
                    has_code = true;
                }
            }
            InferenceEngine::SecureZeroAndVerify(crop);
            if (!has_person || !has_code) {
                std::cerr << "[FAIL] Crop-shift invariance failed at shift (" << ox << "," << oy << ") person="
                          << has_person << " code=" << has_code << " tokens=" << ctoks.size() << "\n";
                InferenceEngine::SecureZeroAndVerify(canvas_bgra);
                return 8;
            }
        }
        InferenceEngine::SecureZeroAndVerify(canvas_bgra);

        // Verify F5 ('Muster lernen') NEVER resets manual boxes overlapping REDACT sub-boxes or user REDACT/SAFE toggles
        std::vector<PS_Token> f5_toks = {
            {0, "Max", 20, 20, 32, 16, 0.98f, 0, 0},
            {1, "Mustermann", 58, 20, 82, 16, 0.98f, 0, 0},
            {2, "Kunde42", 148, 20, 60, 16, 0.96f, 0, 0},
            {3, "Hi", 20, 56, 16, 16, 0.98f, 1, 0},
            {4, "Vjeko,", 42, 56, 46, 16, 0.97f, 1, 0},
            {5, "Frau", 20, 92, 32, 16, 0.97f, 2, 0},
            {6, "Weber", 58, 92, 46, 16, 0.97f, 2, 0},
            {7, "Sabine", 20, 130, 50, 16, 0.98f, 3, 0},
            {8, "Kraemer", 76, 130, 62, 16, 0.98f, 3, 0},
        };
        auto f5_refreshed = eng2.ClassifyTokens(f5_toks);
        std::vector<PS_Region> f5_user = f5_refreshed;
        // 1) Wide manual box covering already-redacted 'Max Mustermann' PLUS uncovered 'Kunde42'
        PS_Region m_wide{};
        m_wide.id = 700; m_wide.x = 18; m_wide.y = 18; m_wide.w = 194; m_wide.h = 20;
        m_wide.text = "<manuelle Box>"; m_wide.data_type = "MANUAL_REDACTION";
        m_wide.action = "REDACT"; m_wide.confidence = 1.0f; m_wide.user_overridden = true;
        f5_user.push_back(m_wide);
        // 2) User toggles isolated 'Vjeko,' SAFE->REDACT, ambiguous 'Frau Weber' REVIEW->REDACT, and 'Sabine Kraemer' REDACT->SAFE
        for (auto& ur : f5_user) {
            if (ur.text.find("Vjeko") != std::string::npos || ur.text.find("Weber") != std::string::npos) {
                ur.action = "REDACT";
                ur.user_overridden = true;
            } else if (ur.text.find("Kraemer") != std::string::npos) {
                ur.action = "SAFE";
                ur.user_overridden = true;
            }
        }
        PreserveUserEditsOnReclassify(f5_user, f5_toks, f5_refreshed);
        bool keep_wide = false, keep_vjeko = false, keep_weber = false, keep_kraemer_safe = false;
        for (const auto& pr : f5_refreshed) {
            if (pr.action == "REDACT" && pr.x <= 20 && (pr.x + pr.w) >= 205 && pr.y <= 20 && (pr.y + pr.h) >= 34) keep_wide = true;
            if (pr.action == "REDACT" && pr.x <= 44 && (pr.x + pr.w) >= 84 && pr.y >= 50 && pr.y <= 62) keep_vjeko = true;
            if (pr.action == "REDACT" && pr.x <= 24 && (pr.x + pr.w) >= 98 && pr.y >= 88 && pr.y <= 98) keep_weber = true;
            if (pr.action == "SAFE" && pr.x <= 24 && (pr.x + pr.w) >= 130 && pr.y >= 124 && pr.y <= 136) keep_kraemer_safe = true;
        }
        if (!keep_wide || !keep_vjeko || !keep_weber || !keep_kraemer_safe) {
            std::cerr << "[FAIL] F5 preservation mismatch: wide=" << keep_wide
                      << " vjeko=" << keep_vjeko << " weber=" << keep_weber << " safe=" << keep_kraemer_safe << "\n";
            return 9;
        }

        // Verify 6 protection layers + 3 preset profiles + independent CUSTOM layer + user_overridden preservation
        if (PS_CAT_ALL != 63 || PS_CAT_IP != 64 ||
            InferenceEngine::CategoryOfType("STREET_ADDRESS") != PS_CAT_ADDRESS ||
            InferenceEngine::CategoryOfType("DATE_OF_BIRTH") != PS_CAT_ADDRESS ||
            InferenceEngine::CategoryOfType("CUSTOM_PATTERN_REGEX") != PS_CAT_CUSTOM ||
            InferenceEngine::CategoryOfType("IP_ADDRESS") != PS_CAT_IP) {
            std::cerr << "[FAIL] 6-layer CategoryOfType mapping mismatch.\n";
            return 10;
        }
        auto mk_pol_reg = [](int id, const char* dt, const char* act = "REDACT") {
            PS_Region r{};
            r.id = id; r.x = 10; r.y = 10 + id * 20; r.w = 80; r.h = 14;
            r.text = dt; r.data_type = dt; r.action = act; r.confidence = 0.95f;
            return r;
        };
        std::vector<PS_Region> pol_regs = {
            mk_pol_reg(0, "FULL_NAME"),
            mk_pol_reg(1, "PHONE_NUMBER"),
            mk_pol_reg(2, "EMAIL"),
            mk_pol_reg(3, "IBAN_ACCOUNT"),
            mk_pol_reg(4, "STREET_ADDRESS"),
            mk_pol_reg(5, "DATE_OF_BIRTH"),
            mk_pol_reg(6, "CUSTOM_PATTERN_REGEX"),
            mk_pol_reg(7, "MANUAL_REDACTION"),
        };
        auto find_act = [&](const char* dt) -> std::string {
            for (const auto& pr : pol_regs) if (pr.data_type == dt) return pr.action;
            return "";
        };
        InferenceEngine::ApplyCategoryPolicy(pol_regs, PS_PROFILE_INTERNAL);
        if (find_act("FULL_NAME") != "REDACT" || find_act("IBAN_ACCOUNT") != "REDACT" ||
            find_act("CUSTOM_PATTERN_REGEX") != "REDACT" || find_act("MANUAL_REDACTION") != "REDACT" ||
            find_act("PHONE_NUMBER") != "SAFE" || find_act("EMAIL") != "SAFE" ||
            find_act("STREET_ADDRESS") != "SAFE" || find_act("DATE_OF_BIRTH") != "SAFE" ||
            pol_regs[1].policy_prev_action != "REDACT") {
            std::cerr << "[FAIL] PS_PROFILE_INTERNAL policy mismatch.\n";
            return 11;
        }
        InferenceEngine::ApplyCategoryPolicy(pol_regs, PS_PROFILE_INTERNAL & ~PS_CAT_CUSTOM);
        if (find_act("CUSTOM_PATTERN_REGEX") != "SAFE" || find_act("IBAN_ACCOUNT") != "REDACT") {
            std::cerr << "[FAIL] PS_CAT_CUSTOM did not toggle independently.\n";
            return 12;
        }
        InferenceEngine::ApplyCategoryPolicy(pol_regs, PS_PROFILE_NAMES_ONLY);
        if (find_act("FULL_NAME") != "REDACT" || find_act("IBAN_ACCOUNT") != "SAFE" ||
            find_act("CUSTOM_PATTERN_REGEX") != "SAFE" || find_act("MANUAL_REDACTION") != "REDACT") {
            std::cerr << "[FAIL] PS_PROFILE_NAMES_ONLY mismatch.\n";
            return 13;
        }
        // User toggles FULL_NAME to SAFE while PS_CAT_NAMES is ON -> must stay SAFE when all layers return
        pol_regs[0].action = "SAFE";
        pol_regs[0].user_overridden = true;
        InferenceEngine::ApplyCategoryPolicy(pol_regs, PS_CAT_ALL);
        if (pol_regs[0].action != "SAFE" || find_act("PHONE_NUMBER") != "REDACT" ||
            find_act("EMAIL") != "REDACT" || find_act("IBAN_ACCOUNT") != "REDACT" ||
            find_act("STREET_ADDRESS") != "REDACT" || find_act("CUSTOM_PATTERN_REGEX") != "REDACT") {
            std::cerr << "[FAIL] Restore PS_CAT_ALL / user_overridden preservation failed.\n";
            return 14;
        }

        // Verify stacked 3-row phone coherence (1 strict head + 2 unprefixed siblings), company contact & short extension REVIEW
        std::vector<PS_Token> ph_toks = {
            {0, "+49", 40, 30, 26, 14, 0.98f, 0, 0},
            {1, "711", 72, 30, 26, 14, 0.98f, 0, 0},
            {2, "123456", 104, 30, 48, 14, 0.98f, 0, 0},
            {3, "711", 40, 54, 26, 14, 0.98f, 1, 0},
            {4, "123457", 72, 54, 48, 14, 0.98f, 1, 0},
            {5, "711", 40, 78, 26, 14, 0.98f, 2, 0},
            {6, "123458", 72, 78, 48, 14, 0.98f, 2, 0},
            {7, "-", 124, 78, 6, 14, 0.98f, 2, 0},
            {8, "0", 134, 78, 10, 14, 0.98f, 2, 0},
            {9, "Musterbau", 40, 114, 72, 14, 0.98f, 3, 0},
            {10, "GmbH", 118, 114, 36, 14, 0.98f, 3, 0},
            {11, "Tel.", 220, 114, 24, 14, 0.98f, 3, 1},
            {12, "0711", 250, 114, 32, 14, 0.98f, 3, 1},
            {13, "/", 284, 114, 6, 14, 0.98f, 3, 1},
            {14, "55", 294, 114, 16, 14, 0.98f, 3, 1},
            {15, "66", 316, 114, 16, 14, 0.98f, 3, 1},
            {16, "77", 338, 114, 16, 14, 0.98f, 3, 1},
            {17, "Durchwahl:", 40, 146, 72, 14, 0.98f, 4, 0},
            {18, "4412", 118, 146, 32, 14, 0.98f, 4, 0},
        };
        auto ph_regs = eng2.ClassifyTokens(ph_toks);
        bool stack_0 = false, stack_1 = false, stack_2 = false, co_phone = false, co_fp = false, ext_rev = false;
        for (const auto& r : ph_regs) {
            if (r.action == "REDACT" && r.data_type == "PHONE_NUMBER") {
                if (r.y >= 24 && r.y <= 36) stack_0 = true;
                if (r.y >= 48 && r.y <= 60) stack_1 = true;
                if (r.y >= 72 && r.y <= 84) stack_2 = true;
                if (r.y >= 108 && r.y <= 122 && r.x >= 245) co_phone = true;
            }
            if ((r.action == "REDACT" || r.action == "REVIEW") && r.text.find("Musterbau") != std::string::npos) co_fp = true;
            if (r.action == "REVIEW" && r.data_type == "PHONE_NUMBER" && r.text.find("4412") != std::string::npos) ext_rev = true;
        }
        if (!stack_0 || !stack_1 || !stack_2 || !co_phone || co_fp || !ext_rev) {
            std::cerr << "[FAIL] Stacked/company/extension phone check failed: s0=" << stack_0
                      << " s1=" << stack_1 << " s2=" << stack_2 << " co=" << co_phone
                      << " co_fp=" << co_fp << " ext_rev=" << ext_rev << "\n";
            return 15;
        }

        // Opt-in IP layer: off by default (no IP region at all), on -> IP_ADDRESS, version shapes stay
        // clean, and so does a bare quad behind a word that ends in "version".
        std::vector<PS_Token> ip_toks = {
            {0, "203.0.113.9", 40, 200, 72, 14, 0.98f, 9, 0},
            {1, "2001:db8::1", 40, 224, 80, 14, 0.98f, 10, 0},
            {2, "1.2.3.4", 40, 248, 40, 14, 0.98f, 11, 0},
            // The cue word is the second word of its line, so that the word in front of the quad is
            // what is read.
            {3, "Firmware", 40, 272, 60, 14, 0.98f, 12, 0},
            {4, "Version", 108, 272, 56, 14, 0.98f, 12, 0},
            {5, "2.3.4.5", 172, 272, 48, 14, 0.98f, 12, 0},
            {6, "2.3.4.5", 40, 296, 48, 14, 0.98f, 13, 0},
            {7, "release", 96, 296, 64, 14, 0.98f, 13, 0},
            {8, "[2001:db8::1]:443", 40, 320, 120, 14, 0.98f, 14, 0},
        };
        bool off_clean = true;
        for (const auto& r : eng2.ClassifyTokens(ip_toks)) {
            if (r.data_type == "IP_ADDRESS") off_clean = false;
        }
        if (!off_clean) {
            std::cerr << "[FAIL] IP layer reported an address while switched off.\n";
            return 31;
        }
        eng2.SetIpProtectionEnabled(true);
        auto ip_regs = eng2.ClassifyTokens(ip_toks);
        eng2.SetIpProtectionEnabled(false);
        bool v4 = false, v6 = false, version_clean = true, cue_clean = true, quad_after_word = false;
        bool bracketed = false;
        for (const auto& r : ip_regs) {
            if (r.data_type != "IP_ADDRESS") continue;
            if (r.text.find("203.0.113.9") != std::string::npos) v4 = true;
            // The bare literal alone: the bracketed one below carries the same text.
            if (r.text.find("2001:db8::1") != std::string::npos && r.text.find(']') == std::string::npos) v6 = true;
            if (r.text.find("]:443") != std::string::npos) bracketed = true;
            if (r.text.find("1.2.3.4") != std::string::npos) version_clean = false;
            // 'Version 2.3.4.5' stays clean; '2.3.4.5 release' is an address (the word behind it is
            // not read).
            if (r.text.find("2.3.4.5") != std::string::npos) (r.y >= 290) ? quad_after_word = true : cue_clean = false;
        }
        if (!v4 || !v6 || !version_clean || !cue_clean || !quad_after_word || !bracketed) {
            std::cerr << "[FAIL] IP layer on: v4=" << v4 << " v6=" << v6 << " version_clean=" << version_clean
                      << " cue_clean=" << cue_clean << " quad_after_word=" << quad_after_word
                      << " bracketed=" << bracketed << "\n";
            return 32;
        }
        std::vector<PS_Region> masked = ip_regs;
        InferenceEngine::ApplyCategoryPolicy(masked, PS_CAT_ALL);
        bool masked_safe = true;
        for (const auto& r : masked) {
            if (r.data_type == "IP_ADDRESS" && r.action != "SAFE") masked_safe = false;
        }
        masked = ip_regs;
        InferenceEngine::ApplyCategoryPolicy(masked, PS_CAT_ALL | PS_CAT_IP);
        bool redacted = false;
        for (const auto& r : masked) {
            if (r.data_type == "IP_ADDRESS" && r.action == "REDACT") redacted = true;
        }
        if (!masked_safe || !redacted) {
            std::cerr << "[FAIL] IP layer policy: masked_safe=" << masked_safe << " redacted=" << redacted << "\n";
            return 33;
        }
    }

    // Session 3: Verify 2x Green per-contact keyed hash whitelisting for PHONE_NUMBER & EMAIL (0 plaintext digits/emails leaked)
    {
        std::wstring contact_db = temp_db_path + L".contact.json";
        DeleteFileW(contact_db.c_str());
        SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", contact_db.c_str());
        std::vector<PS_Token> c_toks1 = {
            {0, "Tel.", 30, 30, 24, 14, 0.98f, 0, 0},
            {1, "0711", 60, 30, 32, 14, 0.98f, 0, 0},
            {2, "/", 94, 30, 6, 14, 0.98f, 0, 0},
            {3, "12", 104, 30, 16, 14, 0.98f, 0, 0},
            {4, "34", 126, 30, 16, 14, 0.98f, 0, 0},
            {5, "56", 148, 30, 16, 14, 0.98f, 0, 0},
            {6, "Mobil:", 30, 60, 42, 14, 0.98f, 1, 0},
            {7, "0171", 80, 60, 32, 14, 0.98f, 1, 0},
            {8, "/", 114, 60, 6, 14, 0.98f, 1, 0},
            {9, "98", 124, 60, 16, 14, 0.98f, 1, 0},
            {10, "76", 146, 60, 16, 14, 0.98f, 1, 0},
            {11, "543", 168, 60, 24, 14, 0.98f, 1, 0},
            {12, "zentrale@firma.de", 30, 90, 130, 14, 0.98f, 2, 0}, // synthetic dummy test fixture
            {13, "m.mueller@firma.de", 30, 120, 140, 14, 0.98f, 3, 0}, // synthetic dummy test fixture
        };
        std::vector<PS_Token> c_toks2 = {
            {0, "Tel.", 30, 30, 24, 14, 0.98f, 0, 0},
            {1, "+49", 60, 30, 26, 14, 0.98f, 0, 0},
            {2, "(0)", 90, 30, 18, 14, 0.98f, 0, 0},
            {3, "711", 112, 30, 26, 14, 0.98f, 0, 0},
            {4, "-", 142, 30, 6, 14, 0.98f, 0, 0},
            {5, "123456", 152, 30, 48, 14, 0.98f, 0, 0},
            {6, "Mobil:", 30, 60, 42, 14, 0.98f, 1, 0},
            {7, "0171", 80, 60, 32, 14, 0.98f, 1, 0},
            {8, "/", 114, 60, 6, 14, 0.98f, 1, 0},
            {9, "98", 124, 60, 16, 14, 0.98f, 1, 0},
            {10, "76", 146, 60, 16, 14, 0.98f, 1, 0},
            {11, "543", 168, 60, 24, 14, 0.98f, 1, 0},
            {12, "zentrale@firma.de", 30, 90, 130, 14, 0.98f, 2, 0}, // synthetic dummy test fixture
            {13, "m.mueller@firma.de", 30, 120, 140, 14, 0.98f, 3, 0}, // synthetic dummy test fixture
        };
        {
            InferenceEngine eng3;
            if (!eng3.InitializeFromEmbeddedResources(4, true)) { DeleteFileW(contact_db.c_str()); return 16; }
            auto init1 = eng3.ClassifyTokens(c_toks1);
            auto fin1 = init1;
            for (auto& r : fin1) {
                if ((r.data_type == "PHONE_NUMBER" && r.y <= 40) || r.text == "zentrale@firma.de") { // synthetic dummy test fixture
                    r.action = "SAFE";
                    r.user_overridden = true;
                }
            }
            int rx1 = 0; bool upd1 = false;
            if (!eng3.CommitUserLearningAndSave(init1, fin1, c_toks1, rx1, upd1) || !upd1) {
                DeleteFileW(contact_db.c_str()); return 17;
            }
            // After only 1 dismissal, hysteresis must still keep both REDACT
            auto mid = eng3.ClassifyTokens(c_toks2);
            bool mid_ph_red = false, mid_em_red = false;
            for (const auto& r : mid) {
                if (r.action == "REDACT" && r.data_type == "PHONE_NUMBER" && r.y <= 40) mid_ph_red = true;
                if (r.action == "REDACT" && r.data_type == "EMAIL" && r.text == "zentrale@firma.de") mid_em_red = true; // synthetic dummy test fixture
            }
            if (!mid_ph_red || !mid_em_red) {
                std::cerr << "[FAIL] 2x hysteresis bypassed on 1st dismissal: ph=" << mid_ph_red << " em=" << mid_em_red << "\n";
                DeleteFileW(contact_db.c_str()); return 18;
            }
            // 2nd dismissal on equivalent "+49 (0) 711 - 123456" & "zentrale@firma.de" // synthetic dummy test fixture
            auto fin2 = mid;
            for (auto& r : fin2) {
                if ((r.data_type == "PHONE_NUMBER" && r.y <= 40) || r.text == "zentrale@firma.de") { // synthetic dummy test fixture
                    r.action = "SAFE";
                    r.user_overridden = true;
                }
            }
            int rx2 = 0; bool upd2 = false;
            if (!eng3.CommitUserLearningAndSave(mid, fin2, c_toks2, rx2, upd2) || !upd2) {
                DeleteFileW(contact_db.c_str()); return 19;
            }
        }
        {
            std::ifstream cfs(contact_db);
            std::string raw_c((std::istreambuf_iterator<char>(cfs)), std::istreambuf_iterator<char>());
            std::string stripped_c = raw_c;
            size_t hk = stripped_c.find("\"hash_key_dpapi\"");
            if (hk != std::string::npos) {
                size_t q1 = stripped_c.find('"', stripped_c.find(':', hk));
                size_t q2 = (q1 != std::string::npos) ? stripped_c.find('"', q1 + 1) : std::string::npos;
                if (q1 != std::string::npos && q2 != std::string::npos) stripped_c.erase(q1, q2 - q1 + 1);
            }
            for (size_t hp = 0; (hp = stripped_c.find("\"h_", hp)) != std::string::npos;) {
                size_t q2 = stripped_c.find('"', hp + 1);
                if (q2 != std::string::npos) stripped_c.erase(hp, q2 - hp + 1);
                else break;
            }
            if (raw_c.empty() || stripped_c.find("0711") != std::string::npos || stripped_c.find("123456") != std::string::npos ||
                stripped_c.find("zentrale") != std::string::npos) {
                std::cerr << "[FAIL] Contact safe-hash DB leaked plaintext phone/email!\n";
                DeleteFileW(contact_db.c_str()); return 20;
            }
        }
        {
            InferenceEngine eng4;
            if (!eng4.InitializeFromEmbeddedResources(4, true)) { DeleteFileW(contact_db.c_str()); return 21; }
            auto after = eng4.ClassifyTokens(c_toks1);
            bool ph1_safe = false, ph2_red = false, em1_safe = false, em2_red = false;
            for (const auto& r : after) {
                if (r.data_type == "PHONE_NUMBER" && r.y <= 40 && r.action == "SAFE") ph1_safe = true;
                if (r.data_type == "PHONE_NUMBER" && r.y >= 50 && r.y <= 75 && r.action == "REDACT") ph2_red = true;
                if (r.data_type == "EMAIL" && r.text == "zentrale@firma.de" && r.action == "SAFE") em1_safe = true; // synthetic dummy test fixture
                if (r.data_type == "EMAIL" && r.text == "m.mueller@firma.de" && r.action == "REDACT") em2_red = true; // synthetic dummy test fixture
            }
            DeleteFileW(contact_db.c_str());
            if (!ph1_safe || !ph2_red || !em1_safe || !em2_red) {
                std::cerr << "[FAIL] 2x Green contact whitelist mismatch: ph1_safe=" << ph1_safe
                          << " ph2_red=" << ph2_red << " em1_safe=" << em1_safe << " em2_red=" << em2_red << "\n";
                return 22;
            }
        }
        SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", temp_db_path.c_str());
    }

    // Session 4: Poisoned bias/s1_delta_w self-healing + stretched-box 35% overlap + grazed neighbor filtering + umlaut crop-shift rescan
    {
        std::wstring poison_db = temp_db_path + L".poison.json";
        DeleteFileW(poison_db.c_str());
        {
            std::ofstream pofs(poison_db, std::ios::trunc);
            pofs << "{\n"
                 << "  \"schema_version\": 3,\n"
                 << "  \"hash_scheme\": 2,\n"
                 << "  \"ner_sensitivity_bias\": -0.18,\n"
                 << "  \"s1_commit_count\": 11,\n"
                 << "  \"s1_delta_w\": [-0.6, 0, 0, -0.9, -0.4, 0, 0, -0.3, -0.2, -0.1, -0.1, -0.8, 0, -0.2, -0.1, 0]\n"
                 << "}\n";
        }
        SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", poison_db.c_str());
        {
            InferenceEngine eng_heal;
            if (!eng_heal.InitializeFromEmbeddedResources(4, true)) { DeleteFileW(poison_db.c_str()); return 23; }
            PS_HeuristicsStats st_h = eng_heal.GetHeuristicsStats();
            if (st_h.ner_sensitivity_bias < -0.041f || st_h.s1_ner_weight < -1e-4f || st_h.s1_contrast_weight < -1e-4f) {
                std::cerr << "[FAIL] Self-healing of poisoned bias/weights failed: bias=" << st_h.ner_sensitivity_bias
                          << " w0=" << st_h.s1_ner_weight << " w3=" << st_h.s1_contrast_weight << "\n";
                DeleteFileW(poison_db.c_str());
                return 24;
            }
        }
        DeleteFileW(poison_db.c_str());

        std::wstring stretch_db = temp_db_path + L".stretch.json";
        DeleteFileW(stretch_db.c_str());
        SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", stretch_db.c_str());
        std::vector<PS_Token> st_toks = {
            {0, "Kr\u00E4mer", 40, 40, 56, 14, 0.98f, 0, 0},
            {1, "Vjekoslav", 104, 40, 80, 14, 0.98f, 0, 0},
            {2, "Abteilung", 40, 62, 68, 14, 0.98f, 1, 1},
            {3, "Technik", 114, 62, 56, 14, 0.98f, 1, 1},
            {4, "Standort", 40, 84, 60, 14, 0.98f, 2, 2},
            {5, "Nord", 106, 84, 34, 14, 0.98f, 2, 2},
        };
        {
            InferenceEngine eng_s1;
            if (!eng_s1.InitializeFromEmbeddedResources(4, true)) { DeleteFileW(stretch_db.c_str()); return 25; }
            PS_Region init_r{};
            init_r.id = 0; init_r.x = 40; init_r.y = 40; init_r.w = 56; init_r.h = 14;
            init_r.text = "Kr\u00E4mer"; init_r.data_type = "FULL_NAME"; init_r.action = "REDACT"; init_r.confidence = 0.92f;
            init_r.token_ids = { 0 };
            std::vector<PS_Region> init_s = { init_r };
            std::vector<PS_Region> fin_s = init_s;
            // Stretch existing box 35% into 'Vjekoslav' (x2=132) and accidentally graze 35% into 'Abteilung Technik' (y2=67)
            fin_s[0].w = 92;
            fin_s[0].h = 27;
            fin_s[0].user_overridden = true;
            int rx_s = 0; bool upd_s = false;
            if (!eng_s1.CommitUserLearningAndSave(init_s, fin_s, st_toks, rx_s, upd_s) || !upd_s) {
                std::cerr << "[FAIL] Stretched-box CommitUserLearningAndSave failed.\n";
                DeleteFileW(stretch_db.c_str());
                return 26;
            }
        }
        {
            InferenceEngine eng_s2;
            if (!eng_s2.InitializeFromEmbeddedResources(4, true)) { DeleteFileW(stretch_db.c_str()); return 27; }
            std::vector<PS_Token> rescan_toks = {
                {0, "Kramer", 47, 44, 56, 14, 0.97f, 0, 0},
                {1, "Vjekoslav", 111, 44, 80, 14, 0.97f, 0, 0},
                {2, "Abteilung", 47, 66, 68, 14, 0.98f, 1, 1},
                {3, "Technik", 121, 66, 56, 14, 0.98f, 1, 1},
                {4, "Standort", 47, 88, 60, 14, 0.98f, 2, 2},
                {5, "Nord", 113, 88, 34, 14, 0.98f, 2, 2},
            };
            auto rescan_regs = eng_s2.ClassifyTokens(rescan_toks);
            bool name_cov = false, dept_fp = false;
            for (const auto& rr : rescan_regs) {
                if (rr.action == "REDACT" && rr.x <= 49 && (rr.x + rr.w) >= 188 && rr.y >= 40 && rr.y <= 50) name_cov = true;
                if ((rr.action == "REDACT" || rr.action == "REVIEW") && rr.y >= 60) dept_fp = true;
            }
            DeleteFileW(stretch_db.c_str());
            if (!name_cov || dept_fp) {
                std::cerr << "[FAIL] Stretched-box / umlaut / crop-shift rescan failed: name_cov=" << name_cov
                          << " dept_fp=" << dept_fp << "\n";
                return 28;
            }
        }
        SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", temp_db_path.c_str());
    }

    // Session 5: Hierarchical TreeView (graphical U+FFFD icons, glued OCR icon chars 'O'/'v', trailing digit 'Meie1', +22px sub-indent sibling)
    {
        std::wstring tv_db = temp_db_path + L".treeview.json";
        DeleteFileW(tv_db.c_str());
        SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", tv_db.c_str());
        std::vector<PS_Token> tv_train = {
            {0, "\xEF\xBF\xBD", 10, 20, 14, 14, 0.02f, 0, 0},
            {1, "Abteilung", 20, 20, 66, 14, 0.98f, 0, 0},
            {2, "Einkauf", 92, 20, 52, 14, 0.98f, 0, 0},
            {3, "\xEF\xBF\xBD", 28, 44, 14, 14, 0.02f, 1, 0},
            {4, "OM\u00FCller", 44, 44, 62, 14, 0.96f, 1, 0},
            {5, "Meie1", 112, 44, 44, 14, 0.92f, 1, 0},
        };
        {
            InferenceEngine eng_tv1;
            if (!eng_tv1.InitializeFromEmbeddedResources(4, true)) { DeleteFileW(tv_db.c_str()); return 29; }
            PS_Region man{};
            man.id = 0; man.x = 42; man.y = 42; man.w = 116; man.h = 18;
            man.text = "<manuelle Box>"; man.data_type = "MANUAL_REDACTION"; man.action = "REDACT"; man.confidence = 1.0f;
            man.user_overridden = true;
            int rx_tv = 0; bool upd_tv = false;
            if (!eng_tv1.CommitUserLearningAndSave({}, { man }, tv_train, rx_tv, upd_tv) || !upd_tv) {
                DeleteFileW(tv_db.c_str());
                return 30;
            }
            PS_HeuristicsStats st_tv = eng_tv1.GetHeuristicsStats();
            if (st_tv.custom_regex_count != 0 || st_tv.learned_name_hash_count <= 0) {
                std::cerr << "[FAIL] TreeView OCR-garbled name regex/hash check failed: rx=" << st_tv.custom_regex_count
                          << " hashes=" << st_tv.learned_name_hash_count << "\n";
                DeleteFileW(tv_db.c_str());
                return 31;
            }
        }
        {
            InferenceEngine eng_tv2;
            if (!eng_tv2.InitializeFromEmbeddedResources(4, true)) { DeleteFileW(tv_db.c_str()); return 32; }
            std::vector<PS_Token> tv_rescan = {
                {0, "\xEF\xBF\xBD", 14, 23, 14, 14, 0.02f, 0, 0},
                {1, "Abteilung", 26, 23, 66, 14, 0.98f, 0, 0},
                {2, "Vertrieb", 98, 23, 56, 14, 0.98f, 0, 0},
                {3, "\xEF\xBF\xBD", 34, 47, 14, 14, 0.02f, 1, 0},
                {4, "vM\u00FCller", 50, 47, 62, 14, 0.96f, 1, 0},
                {5, "Meier", 118, 47, 44, 14, 0.98f, 1, 0},
                {6, "\xEF\xBF\xBD", 56, 71, 14, 14, 0.02f, 2, 0},
                {7, "Filzek", 72, 71, 46, 14, 0.97f, 2, 0},
                {8, "Roland", 124, 71, 52, 14, 0.98f, 2, 0},
            };
            auto tv_regs = eng_tv2.ClassifyTokens(tv_rescan);
            bool tv_dept_fp = false, tv_muller = false, tv_filzek = false;
            for (const auto& rr : tv_regs) {
                if ((rr.action == "REDACT" || rr.action == "REVIEW") && rr.y <= 36) tv_dept_fp = true;
                if (rr.action == "REDACT" && rr.y >= 42 && rr.y <= 56 && rr.x <= 54 && (rr.x + rr.w) >= 158) tv_muller = true;
                if (rr.action == "REDACT" && rr.y >= 66 && rr.y <= 80 && rr.x <= 76 && (rr.x + rr.w) >= 172) tv_filzek = true;
            }
            DeleteFileW(tv_db.c_str());
            if (tv_dept_fp || !tv_muller || !tv_filzek) {
                std::cerr << "[FAIL] TreeView icon/glued/sub-indent rescan failed: dept_fp=" << tv_dept_fp
                          << " muller=" << tv_muller << " filzek=" << tv_filzek << "\n";
                return 33;
            }
        }
        SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", temp_db_path.c_str());
    }

    std::cout << "[PASS] User Commit-Learning verified (0 plaintext stored, LFM-3 Second-Brain distillation + cross-column pair + P-42->P-99 + (0,0)/(+5,+3)/(+11,+6) crop-shift OCR invariance, F5 edit preservation, 6-layer policy, stacked/company/extension phones, 2x contact safe whitelist, self-healing bias + stretched-box umlaut rescan + TreeView icon/glued/sub-indent recovery)\n";
    return 0;
}

} // namespace

#endif // PRIVATESHOT_WIN32_CLI_SELFTESTS_H
