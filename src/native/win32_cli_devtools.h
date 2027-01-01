// Command-line developer tools: the knowledge-pack test, the native LFM test
// and the dev-diagnostic subcommands.
// A part of the app's one translation unit: main_win32.cpp includes it in
// definition order, nothing else does.
#ifndef PRIVATESHOT_WIN32_CLI_DEVTOOLS_H
#define PRIVATESHOT_WIN32_CLI_DEVTOOLS_H

namespace {

int RunKnowledgePackTest() {
    wchar_t tmp_dir[MAX_PATH] = {0};
    if (GetTempPathW(MAX_PATH, tmp_dir) == 0) return 1;
    std::wstring base = std::wstring(tmp_dir) + L"privateshot_kp_test_" + std::to_wstring(GetCurrentProcessId());
    std::wstring db_src = base + L"_src.json";
    std::wstring db_dst = base + L"_dst.json";
    std::wstring db_leg = base + L"_legacy16.json";
    std::wstring db_freeze = base + L"_freeze.json";
    std::wstring pack_path = base + L"_pack.json";
    auto cleanup = [&]() {
        DeleteFileW(db_src.c_str());
        DeleteFileW(db_dst.c_str());
        DeleteFileW(db_leg.c_str());
        DeleteFileW(db_freeze.c_str());
        DeleteFileW(pack_path.c_str());
        SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", nullptr);
    };
    cleanup();

    // 1. Train source installation with private names, phone shape, code regex, AND LFM-3 hard-negative rejection
    SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", db_src.c_str());
    {
        InferenceEngine eng;
        if (!eng.InitializeFromEmbeddedResources(4, true)) { cleanup(); return 2; }
        const auto& ri = eng.GetResourceInfo();
        if (!ri.seed_knowledge_loaded || ri.seed_knowledge_version < 1 || ri.seed_knowledge_bytes == 0) {
            std::cerr << "[FAIL] Embedded IDR_SEED_KNOWLEDGE was not loaded.\n";
            cleanup(); return 3;
        }
        std::vector<PS_Token> toks = {
            {0, "Kontakt:", 20, 30, 52, 14, 0.98f, 0, 0},
            {1, "Xqzvorth", 80, 30, 66, 14, 0.97f, 0, 0},
            {2, "Vjeko", 152, 30, 42, 14, 0.97f, 0, 0},
            {3, "ZX-88412", 220, 30, 64, 14, 0.98f, 0, 1},
            {4, "711", 20, 64, 24, 14, 0.98f, 1, 2},
            {5, "123456", 50, 64, 48, 14, 0.98f, 1, 2},
            {6, "Nordwerk", 20, 98, 66, 14, 0.98f, 2, 3},
            {7, "Technik", 92, 98, 56, 14, 0.98f, 2, 3},
        };
        auto init_r = eng.ClassifyTokens(toks);
        std::vector<PS_Region> fin_r = init_r;
        PS_Region m_name{ 900, 78, 28, 118, 18, "<manuelle Box>", "MANUAL_REDACTION", 1.0f, "REDACT", "", {}, true };
        PS_Region m_code{ 901, 218, 28, 68, 18, "<manuelle Box>", "MANUAL_REDACTION", 1.0f, "REDACT", "", {}, true };
        PS_Region m_phone{ 902, 18, 62, 82, 18, "<manuelle Box>", "MANUAL_REDACTION", 1.0f, "REDACT", "", {}, true };
        PS_Region lfm_neg{ 903, 18, 96, 132, 18, "Nordwerk Technik", "FULL_NAME", 0.08f, "SAFE", "LFM3 d1-2B Tiefenscan (Sicher)", {6, 7}, false };
        fin_r.push_back(m_name);
        fin_r.push_back(m_code);
        fin_r.push_back(m_phone);
        fin_r.push_back(lfm_neg);

        int new_rx = 0; bool upd = false;
        if (!eng.CommitUserLearningAndSave(init_r, fin_r, toks, new_rx, upd) || !upd) {
            std::cerr << "[FAIL] Source commit failed in knowledge pack test.\n";
            cleanup(); return 4;
        }
        PS_HeuristicsStats st = eng.GetHeuristicsStats();
        if (st.s1_dim != 24 || st.learned_name_hash_count <= 0 || st.custom_regex_count < 2 || st.lfm_hard_negative_distillations < 1) {
            std::cerr << "[FAIL] Source stats mismatch: dim=" << st.s1_dim << " hashes=" << st.learned_name_hash_count
                      << " rx=" << st.custom_regex_count << " lfm_hn=" << st.lfm_hard_negative_distillations << "\n";
            cleanup(); return 5;
        }
        PS_KnowledgePackReport ex_rep{};
        if (!eng.ExportKnowledgePack(pack_path, ex_rep, 0.45f) || !ex_rep.ok) {
            std::cerr << "[FAIL] ExportKnowledgePack failed: " << ex_rep.error << "\n";
            cleanup(); return 6;
        }
    }

    // 2. Validate exported Knowledge Pack: strictly 0 hashes, 0 names, 0 raw digits
    {
        PS_KnowledgePackReport val_rep{};
        if (!InferenceEngine::ValidateKnowledgePackFile(pack_path, val_rep) || !val_rep.ok || val_rep.regex_count < 2) {
            std::cerr << "[FAIL] Exported pack failed validation: " << val_rep.error << "\n";
            cleanup(); return 7;
        }
        std::ifstream ifs(pack_path, std::ios::binary);
        std::string raw((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        if (raw.find("Xqzvorth") != std::string::npos || raw.find("Vjeko") != std::string::npos ||
            raw.find("88412") != std::string::npos || raw.find("123456") != std::string::npos ||
            raw.find("learned_name_hashes") != std::string::npos || raw.find("hash_key_dpapi") != std::string::npos ||
            raw.find("h_") != std::string::npos) {
            std::cerr << "[FAIL] Exported knowledge pack leaked PII or Layer-A fields!\n";
            cleanup(); return 8;
        }
    }

    // 3. Hard negative Zero-PII validator checks: every single malformed/leaking/poisoned pack MUST fail!
    {
        const std::vector<std::pair<const char*, std::string>> bad_packs = {
            {"layer_a_hashes", R"({"pack_format":"privateshot_knowledge_pack_v1","pack_version":1,"s1_delta_w":[0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0],"s1_grad_sq":[0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2],"learned_name_hashes":["h_0123456789abcdef"]})"},
            {"unknown_name_key", R"({"pack_format":"privateshot_knowledge_pack_v1","pack_version":1,"s1_delta_w":[0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0],"s1_grad_sq":[0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2],"note":"Max Mustermann"})"},
            {"raw_digits_regex", R"({"pack_format":"privateshot_knowledge_pack_v1","pack_version":1,"s1_delta_w":[0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0],"s1_grad_sq":[0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2],"custom_structural_regexes":["^KND-12345$"]})"},
            {"literal_name_regex", R"({"pack_format":"privateshot_knowledge_pack_v1","pack_version":1,"s1_delta_w":[0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0],"s1_grad_sq":[0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2],"custom_structural_regexes":["^Mueller-\\d{4}$"]})"},
            {"redos_regex", R"({"pack_format":"privateshot_knowledge_pack_v1","pack_version":1,"s1_delta_w":[0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0],"s1_grad_sq":[0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2],"custom_structural_regexes":["^(\\d+)+$"]})"},
            {"poisoned_weight", R"({"pack_format":"privateshot_knowledge_pack_v1","pack_version":1,"s1_delta_w":[-0.5,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0],"s1_grad_sq":[0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2]})"},
            {"email_leak", R"({"pack_format":"privateshot_knowledge_pack_v1","pack_version":1,"s1_delta_w":[0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0],"s1_grad_sq":[0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2],"meta":{"corpus_type":"user@acme.de"}})"}, // synthetic dummy test fixture
        };
        for (const auto& tc : bad_packs) {
            PS_KnowledgePackReport rep{};
            if (InferenceEngine::ValidateKnowledgePackJson(tc.second, rep)) {
                std::cerr << "[FAIL] Validator accepted forbidden pack case: " << tc.first << "\n";
                cleanup(); return 9;
            }
        }
    }

    // 4. Confidence-weighted merge into destination DB with existing local Layer-A hashes -> local hashes MUST survive!
    SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", db_dst.c_str());
    {
        InferenceEngine eng_dst;
        if (!eng_dst.InitializeFromEmbeddedResources(4, true)) { cleanup(); return 10; }
        std::vector<PS_Token> local_toks = {
            {0, "Bearbeiter:", 20, 30, 68, 14, 0.98f, 0, 0},
            {1, "Quorin", 96, 30, 48, 14, 0.98f, 0, 0},
            {2, "Velmasch", 150, 30, 62, 14, 0.98f, 0, 0},
        };
        PS_Region lm{ 1, 94, 28, 120, 18, "<manuelle Box>", "MANUAL_REDACTION", 1.0f, "REDACT", "", {}, true };
        int rx0 = 0; bool u0 = false;
        if (!eng_dst.CommitUserLearningAndSave({}, { lm }, local_toks, rx0, u0) || !u0) { cleanup(); return 11; }
        int hashes_before = eng_dst.GetHeuristicsStats().learned_name_hash_count;

        PS_KnowledgePackReport mrep{};
        if (!eng_dst.MergeKnowledgePackFile(pack_path, mrep, true) || !mrep.ok || mrep.merged_new_regex_count < 2) {
            std::cerr << "[FAIL] MergeKnowledgePackFile failed: " << mrep.error << "\n";
            cleanup(); return 12;
        }
        int hashes_after = eng_dst.GetHeuristicsStats().learned_name_hash_count;
        if (hashes_after != hashes_before) {
            std::cerr << "[FAIL] Merge modified local Layer-A hashes! before=" << hashes_before << " after=" << hashes_after << "\n";
            cleanup(); return 13;
        }
        // Verify merged code regex & shape rule work immediately on new unseen code/phone AND local name still matches
        std::vector<PS_Token> check_toks = {
            {0, "ZX-99104", 20, 30, 64, 14, 0.98f, 0, 0},
            {1, "731", 20, 64, 24, 14, 0.98f, 1, 1},
            {2, "987654", 50, 64, 48, 14, 0.98f, 1, 1},
            {3, "Quorin", 20, 98, 48, 14, 0.98f, 2, 2},
            {4, "Velmasch", 74, 98, 62, 14, 0.98f, 2, 2},
        };
        auto cregs = eng_dst.ClassifyTokens(check_toks);
        bool got_code = false, got_shape = false, got_local = false;
        for (const auto& r : cregs) {
            if (r.action == "REDACT" && r.text == "ZX-99104") got_code = true;
            if (r.action == "REDACT" && r.text.find("987654") != std::string::npos) got_shape = true;
            if (r.action == "REDACT" && r.text.find("Quorin") != std::string::npos) got_local = true;
        }
        if (!got_code || !got_shape || !got_local) {
            std::cerr << "[FAIL] Post-merge recall mismatch: code=" << got_code << " shape=" << got_shape << " local=" << got_local << "\n";
            cleanup(); return 14;
        }
    }

    // 5. Legacy 16D -> 24D migration + frozen AdaGrad accumulator healing check
    {
        std::ofstream lfs(db_leg, std::ios::trunc);
        lfs << "{\n"
            << "  \"schema_version\": 3,\n"
            << "  \"hash_scheme\": 2,\n"
            << "  \"s1_commit_count\": 12,\n"
            << "  \"s1_delta_w\": [0.25, 0, 0, 0.15, 0, 0, 0, 0.1, 0, 0, 0, 0, -0.2, 0, 0, 0],\n"
            << "  \"s1_grad_sq\": [900.0, 900.0, 900.0, 900.0, 900.0, 900.0, 900.0, 900.0, 900.0, 900.0, 900.0, 900.0, 900.0, 900.0, 900.0, 900.0]\n"
            << "}\n";
    }
    SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", db_leg.c_str());
    {
        InferenceEngine eng_leg;
        if (!eng_leg.InitializeFromEmbeddedResources(4, true)) { cleanup(); return 15; }
        PS_HeuristicsStats st = eng_leg.GetHeuristicsStats();
        if (st.s1_dim != 24 || st.s1_commit_count != 12 || st.s1_ner_weight <= 0.0f) {
            std::cerr << "[FAIL] Legacy 16D -> 24D migration mismatch.\n";
            cleanup(); return 16;
        }
    }

    // 6. Anti-freeze long-horizon EMA-RMSProp stress test (120 commits -> still adapts on commit 121 & norm <= 3.2)
    SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", db_freeze.c_str());
    {
        InferenceEngine eng_f;
        if (!eng_f.InitializeFromEmbeddedResources(4, true)) { cleanup(); return 17; }
        std::vector<PS_Token> ftoks = {
            {0, "Kontakt:", 20, 30, 52, 14, 0.98f, 0, 0},
            {1, "Narek", 80, 30, 44, 14, 0.97f, 0, 0},
            {2, "Kryzov", 130, 30, 52, 14, 0.97f, 0, 0},
        };
        PS_Region mr{ 1, 78, 28, 108, 18, "<manuelle Box>", "MANUAL_REDACTION", 1.0f, "REDACT", "", {}, true };
        int rx = 0; bool upd = false;
        for (int iter = 0; iter < 120; ++iter) {
            if (!eng_f.CommitUserLearningAndSave({}, { mr }, ftoks, rx, upd)) { cleanup(); return 18; }
        }
        PS_HeuristicsStats st120 = eng_f.GetHeuristicsStats();
        // Now present a contrasting hard-negative dismissal and verify weights STILL respond (not frozen!)
        std::vector<PS_Token> ntoks = {
            {0, "Das", 20, 30, 26, 14, 0.98f, 0, 0},
            {1, "ist", 52, 30, 18, 14, 0.98f, 0, 0},
            {2, "ein", 76, 30, 22, 14, 0.98f, 0, 0},
            {3, "langer", 104, 30, 42, 14, 0.98f, 0, 0},
            {4, "Text", 152, 30, 30, 14, 0.98f, 0, 0},
            {5, "mit", 188, 30, 22, 14, 0.98f, 0, 0},
            {6, "Nordwerk", 216, 30, 62, 14, 0.98f, 0, 0},
            {7, "Technik", 284, 30, 54, 14, 0.98f, 0, 0},
        };
        PS_Region ir_fp{ 10, 214, 28, 126, 18, "Nordwerk Technik", "FULL_NAME", 0.8f, "REDACT", "", {6, 7}, false };
        PS_Region fr_fp = ir_fp; fr_fp.action = "SAFE"; fr_fp.user_overridden = true;
        if (!eng_f.CommitUserLearningAndSave({ ir_fp }, { fr_fp }, ntoks, rx, upd)) { cleanup(); return 19; }
        PS_HeuristicsStats st121 = eng_f.GetHeuristicsStats();
        if (st121.s1_weight_l2_norm > 3.21f || std::abs(st121.s1_prose_guard_weight - st120.s1_prose_guard_weight) < 1e-4f) {
            std::cerr << "[FAIL] Anti-freeze / norm-ceiling check failed: l2=" << st121.s1_weight_l2_norm
                      << " prose_before=" << st120.s1_prose_guard_weight << " prose_after=" << st121.s1_prose_guard_weight << "\n";
            cleanup(); return 20;
        }
    }

    // Block N8: the same packs on the way the dialog and the switch use.
    const int rejected = RunKnowledgePackRejectTest();
    cleanup();
    if (rejected != 0) return rejected;
    std::cout << "[PASS] Zero-PII Knowledge Pack & 24D EMA-RMSProp verified (embedded seed loaded, Layer-B export=0 hashes/names/digits, 7/7 poisoned packs rejected, confidence-weighted merge preserves Layer-A hashes, 16D->24D migration, 120-commit anti-freeze + LFM-3 hard-negative distillation, refused packs leave the profile as it was (N8))\n";
    return 0;
}

// A command line that names --merge-knowledge-pack or --yes carries nothing else: the pack
// once, with its file, and --yes on either side of it. Every other switch either ends the
// process inside the parse loop - the pack would be dropped without a word - or starts the
// window, where a merge has no place. The line is read as a whole before the parse loop
// runs, so the order of the arguments decides nothing. Returns 0 for a line without both or
// with only them, 2 after saying on stderr what is wrong.
int CheckMergePackCommandLine(int argc, wchar_t** argv) {
    bool named = false;
    for (int i = 1; i < argc; ++i) {
        named = named || wcscmp(argv[i], L"--merge-knowledge-pack") == 0 || wcscmp(argv[i], L"--yes") == 0;
    }
    if (!named) return 0;
    int packs = 0;
    for (int i = 1; i < argc; ++i) {
        if (wcscmp(argv[i], L"--yes") == 0) continue;
        if (wcscmp(argv[i], L"--merge-knowledge-pack") == 0) {
            if (packs > 0) {
                std::cerr << "[FAIL] --merge-knowledge-pack specified more than once.\n";
                return 2;
            }
            if (i + 1 >= argc || argv[i + 1][0] == L'-' || argv[i + 1][0] == L'\0') {
                std::cerr << "[FAIL] --merge-knowledge-pack requires a file path.\n";
                return 2;
            }
            ++packs;
            ++i;
            continue;
        }
        std::wcerr << L"[FAIL] --merge-knowledge-pack and --yes cannot be combined with: " << argv[i] << L"\n";
        std::wcerr.flush();
        std::cerr << "Run 'PrivateShot.exe --help' for usage.\n";
        return 2;
    }
    if (packs == 0) {
        std::cerr << "[FAIL] --yes requires --merge-knowledge-pack <file>.\n";
        return 2;
    }
    return 0;
}

// --merge-knowledge-pack without PRIVATESHOT_HEURISTICS_PATH writes into the own learning
// profile. The command names that target (no path) and goes on only after "Ja". A pipe or a
// closed stdin answers nothing, which declines; --yes skips the question for scripts.
bool ConfirmMergeIntoOwnProfile() {
    HANDLE hin = GetStdHandle(STD_INPUT_HANDLE);
    const DWORD in_type = hin ? GetFileType(hin) : FILE_TYPE_UNKNOWN;
    const bool piped = (in_type == FILE_TYPE_PIPE || in_type == FILE_TYPE_DISK);
    if (!piped) ReopenConsoleInput();
    std::cerr << "This merges the pack into your own learning profile - the one PrivateShot loads at every start.\n"
                 "Continue? Type Ja: ";
    std::cerr.flush();
    std::wstring answer;
    if (!std::getline(std::wcin, answer)) return false;
    while (!answer.empty() && (answer.back() == L'\r' || answer.back() == L' ')) answer.pop_back();
    return answer == L"Ja" || answer == L"ja" || answer == L"Yes" || answer == L"yes";
}

int RunNativeLfmTest() {
    InferenceEngine eng;
    if (!eng.InitializeFromEmbeddedResources(4, false)) return 2;
    const int w = 560, h = 220;
    std::vector<uint8_t> bgra(static_cast<size_t>(w) * h * 4, 248);
    for (size_t i = 3; i < bgra.size(); i += 4) bgra[i] = 255;

    std::vector<PS_Token> toks = {
        {0, "Abteilung", 24, 24, 70, 18, 0.98f, 0, 0},
        {1, "Fertigung", 100, 24, 72, 18, 0.98f, 0, 0},
        {2, "Hotel", 220, 24, 42, 18, 0.98f, 0, 1},
        {3, "Seeblick", 268, 24, 62, 18, 0.98f, 0, 1},
        {4, "GmbH", 336, 24, 48, 18, 0.98f, 0, 1},
        {5, "00001", 24, 68, 44, 18, 0.98f, 1, 0},
        {6, "Friedrich", 80, 68, 68, 18, 0.98f, 1, 1},
        {7, "Kutschus", 154, 68, 68, 18, 0.98f, 1, 1},
        {8, "00002", 24, 110, 44, 18, 0.98f, 2, 0},
        {9, "Ni\u00DFen", 80, 110, 46, 18, 0.98f, 2, 1},
        {10, "Melina", 132, 110, 52, 18, 0.98f, 2, 1},
    };
    auto rep = eng.RunNativeLfmDeepScan(bgra, w, h, toks, {});
    InferenceEngine::SecureZeroAndVerify(bgra);
    if (!rep.ok || rep.results.empty()) {
        std::cerr << "[FAIL] RunNativeLfmDeepScan failed: " << rep.error << "\n";
        return 3;
    }
    // This self-test judges the optional d1-2B-ONNX model. Without its files the scan runs the
    // embedded contrastive fallback, which is a different layer and a different measure - that is
    // a skip, not a quality failure. Files that are there but do not load stay a loud failure.
    if (!InferenceEngine::HasLocalD1ModelFiles()) {
        std::cout << "[SKIP] Native LFM3 DeepScan: the optional d1-2B-ONNX model is not installed - "
                     "this build measured the embedded fallback layer, which this self-test does not judge.\n";
        return 0;
    }
    if (!rep.used_d1_2b_onnx) {
        std::cerr << "[FAIL] The d1-2B-ONNX model files are present, but the deep scan did not load them.\n";
        return 5;
    }
    bool got_fk = false, got_nm = false, bad_hotel = false;
    for (const auto& r : rep.results) {
        if (r.text == "Friedrich Kutschus" && r.prob >= 0.48f) got_fk = true;
        if (r.text == "Ni\u00DFen Melina" && r.prob >= 0.48f) got_nm = true;
        if (r.text.find("Hotel") != std::string::npos && r.prob >= 0.48f) bad_hotel = true;
    }
    if (!got_fk || !got_nm || bad_hotel) {
        std::cerr << "[FAIL] Native LFM3 classification mismatch (fk=" << got_fk << " nm=" << got_nm << " hotel_fp=" << bad_hotel << ")\n";
        for (const auto& r : rep.results) {
            std::cerr << "  cand: " << r.text << " -> prob=" << r.prob << "\n";
        }
        return 4;
    }
    std::cout << "[PASS] Native C++17 LFM3 DeepScan verified (" << rep.model_label
              << ", d1_2b_onnx=" << (rep.used_d1_2b_onnx ? "true" : "false")
              << ", ms=" << rep.elapsed_ms << ", cands=" << rep.candidates << ", 0 Python required)\n";
    return 0;
}

int RunDevDiagCli(int argc, wchar_t** argv) {
    // Isolated Developer Diagnostic CLI for synthetic PNGs ONLY (forces isolated temp heuristics DB, zero network, RAM zeroed)
    std::wstring in_png, out_json, learn_boxes_arg, rescan_png, redact_png;
    bool run_lfm = false;
    PS_DeepScanOptions lfm_opt;
    for (int i = 1; i < argc; ++i) {
        if (wcscmp(argv[i], L"--dev-diag") == 0) continue;
        if (wcscmp(argv[i], L"--help") == 0 || wcscmp(argv[i], L"-h") == 0) {
            std::cout << "Usage: PrivateShot.exe --dev-diag <in.png> <out.json> [--run-lfm] [--lfm-numbers-only] [--lfm-with-image] [--lfm-no-fallback] [--learn-boxes \"x,y,w,h;...\"] [--rescan <in2.png>] [--redact-png <out.png>]\n";
            return 0;
        }
        if (wcscmp(argv[i], L"--run-lfm") == 0) { run_lfm = true; continue; }
        if (wcscmp(argv[i], L"--lfm-numbers-only") == 0) { lfm_opt.ask_names = false; lfm_opt.visual_fallback = false; continue; }
        if (wcscmp(argv[i], L"--lfm-with-image") == 0) { lfm_opt.numbers_text_only = false; continue; }
        if (wcscmp(argv[i], L"--lfm-no-fallback") == 0) { lfm_opt.visual_fallback = false; continue; }
        if (wcscmp(argv[i], L"--learn-boxes") == 0) {
            if (i + 1 >= argc || argv[i + 1][0] == L'-') {
                std::cerr << "[FAIL] --learn-boxes requires a value.\n";
                return 1;
            }
            learn_boxes_arg = argv[++i]; continue;
        }
        if (wcscmp(argv[i], L"--rescan") == 0) {
            if (i + 1 >= argc || argv[i + 1][0] == L'-') {
                std::cerr << "[FAIL] --rescan requires an image path.\n";
                return 1;
            }
            rescan_png = argv[++i]; continue;
        }
        if (wcscmp(argv[i], L"--redact-png") == 0) {
            if (i + 1 >= argc || argv[i + 1][0] == L'-') {
                std::cerr << "[FAIL] --redact-png requires an output PNG path.\n";
                return 1;
            }
            redact_png = argv[++i]; continue;
        }
        if (argv[i][0] == L'-') {
            std::wcerr << L"[FAIL] Unknown --dev-diag option: " << argv[i] << L"\n";
            std::cerr << "Usage: PrivateShot.exe --dev-diag <in.png> <out.json> [--run-lfm] [--lfm-numbers-only] [--lfm-with-image] [--lfm-no-fallback] [--learn-boxes \"x,y,w,h;...\"] [--rescan <in2.png>] [--redact-png <out.png>]\n";
            return 1;
        }
        if (in_png.empty()) in_png = argv[i];
        else if (out_json.empty()) out_json = argv[i];
    }
    if (in_png.empty() || out_json.empty()) {
        std::cerr << "Usage: PrivateShot.exe --dev-diag <in.png> <out.json> [--learn-boxes \"x,y,w,h;...\"] [--rescan <in2.png>] [--run-lfm]\n";
        return 1;
    }

    wchar_t existing_env[MAX_PATH] = {0};
    bool had_env = (GetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", existing_env, MAX_PATH) > 0);
    std::wstring temp_db_path;
    if (had_env) {
        temp_db_path = existing_env;
    } else {
        wchar_t tmp_dir[MAX_PATH] = {0};
        GetTempPathW(MAX_PATH, tmp_dir);
        temp_db_path = std::wstring(tmp_dir) + L"privateshot_dev_diag_" + std::to_wstring(GetCurrentProcessId()) + L".json";
        DeleteFileW(temp_db_path.c_str());
        SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", temp_db_path.c_str());
    }

    ULONG_PTR gdip_tok = 0;
    Gdiplus::GdiplusStartupInput gdip_in;
    if (Gdiplus::GdiplusStartup(&gdip_tok, &gdip_in, nullptr) != Gdiplus::Ok) {
        if (!had_env) DeleteFileW(temp_db_path.c_str());
        return 2;
    }

    auto load_png_bgra = [](const std::wstring& path, std::vector<uint8_t>& out_bgra, int& ow, int& oh) -> bool {
        Gdiplus::Bitmap bmp(path.c_str());
        if (bmp.GetLastStatus() != Gdiplus::Ok) return false;
        ow = static_cast<int>(bmp.GetWidth());
        oh = static_cast<int>(bmp.GetHeight());
        if (ow <= 0 || oh <= 0) return false;
        Gdiplus::Rect rc(0, 0, ow, oh);
        Gdiplus::BitmapData bd{};
        if (bmp.LockBits(&rc, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bd) != Gdiplus::Ok) return false;
        out_bgra.resize(static_cast<size_t>(ow) * oh * 4);
        for (int y = 0; y < oh; ++y) {
            std::memcpy(
                out_bgra.data() + static_cast<size_t>(y) * ow * 4,
                reinterpret_cast<const uint8_t*>(bd.Scan0) + static_cast<size_t>(y) * bd.Stride,
                static_cast<size_t>(ow) * 4
            );
        }
        bmp.UnlockBits(&bd);
        return true;
    };

    auto jesc = [](const std::string& s) {
        std::string o;
        o.reserve(s.size() + 8);
        for (unsigned char c : s) {
            if (c == '"' || c == '\\') { o.push_back('\\'); o.push_back(static_cast<char>(c)); }
            else if (c < 0x20) { char b[8]; snprintf(b, sizeof(b), "\\u%04x", c); o += b; }
            else o.push_back(static_cast<char>(c));
        }
        return o;
    };

    int rc_code = 0;
    {
        InferenceEngine eng;
        if (!eng.InitializeFromEmbeddedResources(8, true)) {
            rc_code = 3;
        } else {
            std::vector<uint8_t> bgra1;
            int w1 = 0, h1 = 0;
            if (!load_png_bgra(in_png, bgra1, w1, h1)) {
                rc_code = 4;
            } else {
                auto t0 = std::chrono::steady_clock::now();
                auto toks1 = eng.ExtractTokensFromBGRA(bgra1, w1, h1);
                auto t_ocr = std::chrono::steady_clock::now();
                // With the picture, as the editor judges a scan: the second reading of the
                // segments runs here too, so the diagnosis shows what the product shows.
                auto regs1 = eng.ClassifyTokens(toks1, &bgra1, w1, h1);
                auto t_cls = std::chrono::steady_clock::now();
                double ocr_ms = std::chrono::duration<double, std::milli>(t_ocr - t0).count();
                double s1_ms = std::chrono::duration<double, std::milli>(t_cls - t_ocr).count();

                int s1_red = 0, s1_rev = 0;
                for (const auto& r : regs1) {
                    if (r.action == "REDACT") ++s1_red;
                    else if (r.action == "REVIEW") ++s1_rev;
                }

                std::vector<PS_Region> final_regs = regs1;
                PS_DeepScanReport lfm_rep{};
                int lfm_hits = 0;
                if (run_lfm) {
                    lfm_rep = eng.RunNativeLfmDeepScan(bgra1, w1, h1, toks1, regs1, lfm_opt);
                    int max_id = -1;
                    for (const auto& r : final_regs) max_id = std::max(max_id, r.id);
                    for (const auto& item : lfm_rep.results) {
                        if (item.kind == "review" && item.reg_idx >= 0 && item.reg_idx < static_cast<int>(final_regs.size())) {
                            auto& tgt = final_regs[static_cast<size_t>(item.reg_idx)];
                            if (item.prob >= 0.44f && tgt.action != "REDACT") {
                                tgt.action = "REDACT";
                                tgt.data_type = "FULL_NAME";
                                tgt.confidence = item.prob;
                                tgt.reason = "LFM3 d1-2B Tiefenscan (Person best\u00E4tigt)";
                                ++lfm_hits;
                            }
                        } else if (item.w >= 8 && item.h >= 6 && item.prob >= 0.48f) {
                            int rx2 = item.x + item.w, ry2 = item.y + item.h, cy = item.y + item.h / 2;
                            bool already = false;
                            for (const auto& ex : final_regs) {
                                if (ex.action == "REDACT" && item.x >= ex.x - 4 && rx2 <= ex.x + ex.w + 4 &&
                                    item.y >= ex.y - 4 && ry2 <= ex.y + ex.h + 4) {
                                    already = true; break;
                                }
                            }
                            if (!already) {
                                PS_Region nr{};
                                nr.id = ++max_id;
                                nr.x = item.x; nr.y = item.y; nr.w = item.w; nr.h = item.h;
                                nr.text = item.text.empty() ? "<LFM Tiefenscan>" : item.text;
                                nr.data_type = item.data_type.empty() ? "FULL_NAME" : item.data_type;
                                nr.action = "REDACT";
                                nr.confidence = item.prob;
                                nr.reason = item.kind == "number" ? "LFM3 d1-2B Tiefenscan (Telefonnummer)" : "LFM3 d1-2B Multimodal-Tiefenscan";
                                final_regs.push_back(nr);
                                ++lfm_hits;
                            }
                        }
                    }
                }
                if (!redact_png.empty()) {
                    bool zero_ok = false;
                    if (!eng.ApplyRedactionsAndZero(bgra1, w1, h1, final_regs, redact_png, zero_ok) || !zero_ok) {
                        rc_code = 5;
                    }
                } else {
                    InferenceEngine::SecureZeroAndVerify(bgra1);
                }

                bool has_boxes = !learn_boxes_arg.empty();
                if (has_boxes) {
                    int max_id = -1;
                    for (const auto& r : final_regs) max_id = std::max(max_id, r.id);
                    size_t pos = 0;
                    while (pos < learn_boxes_arg.size()) {
                        size_t semi = learn_boxes_arg.find(L';', pos);
                        std::wstring seg = (semi == std::wstring::npos) ? learn_boxes_arg.substr(pos) : learn_boxes_arg.substr(pos, semi - pos);
                        pos = (semi == std::wstring::npos) ? learn_boxes_arg.size() : (semi + 1);
                        int vals[4] = {0, 0, 0, 0}, vi = 0;
                        size_t sp = 0;
                        while (vi < 4 && sp <= seg.size()) {
                            size_t cm = seg.find(L',', sp);
                            std::wstring tok = (cm == std::wstring::npos) ? seg.substr(sp) : seg.substr(sp, cm - sp);
                            vals[vi++] = _wtoi(tok.c_str());
                            if (cm == std::wstring::npos) break;
                            sp = cm + 1;
                        }
                        if (vi == 4 && vals[2] > 0 && vals[3] > 0) {
                            PS_Region mr{};
                            mr.id = ++max_id;
                            mr.x = vals[0]; mr.y = vals[1]; mr.w = vals[2]; mr.h = vals[3];
                            mr.text = "<manuelle Box>";
                            mr.data_type = "MANUAL_REDACTION";
                            mr.action = "REDACT";
                            mr.confidence = 1.0f;
                            mr.user_overridden = true;
                            final_regs.push_back(mr);
                        }
                    }
                }

                bool did_learn = (has_boxes || run_lfm);
                bool commit_ok = false, db_upd = false, plaintext_ok = true;
                int new_rx = 0, delta_hashes = 0;
                PS_HeuristicsStats st_before = eng.GetHeuristicsStats();
                PS_HeuristicsStats st_after = st_before;
                if (did_learn) {
                    commit_ok = eng.CommitUserLearningAndSave(regs1, final_regs, toks1, new_rx, db_upd);
                    st_after = eng.GetHeuristicsStats();
                    delta_hashes = std::max(
                        0,
                        (st_after.learned_name_hash_count + st_after.learned_safe_hash_count) -
                        (st_before.learned_name_hash_count + st_before.learned_safe_hash_count)
                    );
                    std::ifstream dbf(temp_db_path);
                    std::string raw_db((std::istreambuf_iterator<char>(dbf)), std::istreambuf_iterator<char>());
                    if (raw_db.empty() || raw_db.find("ZERO_PERSONAL_NAMES_STORED") == std::string::npos) {
                        plaintext_ok = false;
                    } else {
                        for (const auto& t : toks1) {
                            std::string clean_alpha;
                            for (unsigned char c : t.text) {
                                if (std::isalpha(c)) clean_alpha.push_back(static_cast<char>(std::tolower(c)));
                            }
                            if (clean_alpha.size() >= 5 && raw_db.find(clean_alpha) != std::string::npos) {
                                // Only skip expected JSON schema key substrings; actual learned names are never plaintext
                                if (clean_alpha != "version" && clean_alpha != "privacy" && clean_alpha != "regex" &&
                                    clean_alpha != "hashes" && clean_alpha != "counts" && clean_alpha != "delta" &&
                                    clean_alpha != "custom" && clean_alpha != "names" && clean_alpha != "false") {
                                    plaintext_ok = false;
                                    break;
                                }
                            }
                        }
                    }
                }

                std::vector<PS_Region> regs2;
                double rescan_ms = 0.0;
                int rescan_red = 0;
                bool has_rescan = (did_learn || !rescan_png.empty());
                if (has_rescan) {
                    std::wstring rp = rescan_png.empty() ? in_png : rescan_png;
                    std::vector<uint8_t> bgra2;
                    int w2 = 0, h2 = 0;
                    if (load_png_bgra(rp, bgra2, w2, h2)) {
                        auto r0 = std::chrono::steady_clock::now();
                        regs2 = eng.AnalyzeBGRA(bgra2, w2, h2);
                        auto r1 = std::chrono::steady_clock::now();
                        rescan_ms = std::chrono::duration<double, std::milli>(r1 - r0).count();
                        InferenceEngine::SecureZeroAndVerify(bgra2);
                        for (const auto& r : regs2) if (r.action == "REDACT") ++rescan_red;
                    }
                }

                std::ofstream ofs(out_json, std::ios::binary);
                if (!ofs.is_open()) {
                    std::cerr << "[FAIL] Cannot open dev-diag output JSON path for writing.\n";
                    rc_code = 6;
                } else {
                    auto write_regs = [&](const char* key, const std::vector<PS_Region>& vr) {
                    ofs << "\"" << key << "\":[";
                    for (size_t i = 0; i < vr.size(); ++i) {
                        const auto& r = vr[i];
                        if (i) ofs << ",";
                        ofs << "{\"x\":" << r.x << ",\"y\":" << r.y << ",\"w\":" << r.w << ",\"h\":" << r.h
                            << ",\"text\":\"" << jesc(r.text) << "\",\"data_type\":\"" << jesc(r.data_type)
                            << "\",\"action\":\"" << jesc(r.action) << "\",\"reason\":\"" << jesc(r.reason) << "\"}";
                    }
                    ofs << "]";
                };

                ofs << "{\n"
                    << "  \"ocr_ms\": " << ocr_ms << ",\n"
                    << "  \"stage1_ms\": " << s1_ms << ",\n"
                    << "  \"token_count\": " << toks1.size() << ",\n"
                    << "  \"stage1_redact_count\": " << s1_red << ",\n"
                    << "  \"stage1_review_count\": " << s1_rev << ",\n"
                    << "  \"tokens\": [";
                for (size_t i = 0; i < toks1.size(); ++i) {
                    const auto& tk = toks1[i];
                    if (i) ofs << ",";
                    ofs << "{\"x\":" << tk.x << ",\"y\":" << tk.y << ",\"w\":" << tk.w << ",\"h\":" << tk.h
                        << ",\"line\":" << tk.line_id << ",\"blk\":" << tk.block_id << ",\"text\":\"" << jesc(tk.text) << "\"}";
                }
                ofs << "],\n  ";
                write_regs("stage1_regions", regs1);
                ofs << ",\n  \"lfm_ran\": " << (run_lfm ? "true" : "false")
                    << ",\n  \"lfm_ms\": " << lfm_rep.elapsed_ms
                    << ",\n  \"lfm_prep_ms\": " << lfm_rep.prep_ms << ",\n  \"lfm_vision_ms\": " << lfm_rep.vision_ms
                    << ",\n  \"lfm_names_ms\": " << lfm_rep.names_ms << ",\n  \"lfm_numbers_ms\": " << lfm_rep.numbers_ms
                    << ",\n  \"lfm_fallback_ms\": " << lfm_rep.fallback_ms
                    << ",\n  \"lfm_used_d1_2b\": " << (lfm_rep.used_d1_2b_onnx ? "true" : "false")
                    << ",\n  \"lfm_candidates\": " << lfm_rep.candidates
                    << ",\n  \"lfm_hits_count\": " << lfm_hits
                    << ",\n  \"lfm_max_prob\": " << lfm_rep.max_prob
                    << ",\n  \"lfm_results\": [";
                for (size_t i = 0; i < lfm_rep.results.size(); ++i) {
                    const auto& h = lfm_rep.results[i];
                    if (i) ofs << ",";
                    ofs << "{\"id\":\"" << jesc(h.id) << "\",\"kind\":\"" << jesc(h.kind)
                        << "\",\"text\":\"" << jesc(h.text) << "\",\"prob\":" << h.prob
                        << ",\"x\":" << h.x << ",\"y\":" << h.y << ",\"w\":" << h.w << ",\"h\":" << h.h << "}";
                }
                ofs << "],\n  \"learned\": " << (did_learn ? "true" : "false")
                    << ",\n  \"commit_ok\": " << (commit_ok ? "true" : "false")
                    << ",\n  \"delta_hashes\": " << delta_hashes
                    << ",\n  \"new_regexes\": " << new_rx
                    << ",\n  \"s1_commit_count\": " << st_after.s1_commit_count
                    << ",\n  \"lfm_teacher_distillations\": " << st_after.lfm_teacher_distillations
                    << ",\n  \"plaintext_check_passed\": " << (plaintext_ok ? "true" : "false")
                    << ",\n  \"rescan_ms\": " << rescan_ms
                    << ",\n  \"rescan_redact_count\": " << rescan_red
                    << ",\n  ";
                write_regs("rescan_regions", regs2);
                ofs << "\n}\n";
                ofs.flush();
                if (!ofs.good()) {
                    std::cerr << "[FAIL] Failed to write dev-diag output JSON.\n";
                    rc_code = 7;
                }
                }
            }
        }
    }

    Gdiplus::GdiplusShutdown(gdip_tok);
    if (!had_env && !temp_db_path.empty()) {
        DeleteFileW(temp_db_path.c_str());
    }
    return rc_code;
}

void PrintCliUsage(std::ostream& out) {
    out << "PrivateShot Studio v" << PRIVATESHOT_VERSION_STR << " — Offline Windows PII Redaction & Annotation Studio\n\n"
        << "Usage:\n"
        << "  PrivateShot.exe [options] [image_file]\n\n"
        << "GUI options:\n"
        << "  --open-image <file>             Open an image file in the Studio editor\n"
        << "  --guard-tab                     Open directly on the File Guard (Datei-Waechter) tab\n"
        << "  --enable-diag-pipe              Enable the opt-in local diagnostic named pipe\n"
        << "  --enable-ip-address             Enable the opt-in IPv4/IPv6 detection layer for this run\n\n"
        << "CLI / inspection options:\n"
        << "  -h, --help                      Print this help text and exit\n"
        << "  --version                       Print the version string and exit\n"
        << "  --inspect-resources             Print embedded model & zero-network IAT status JSON\n"
        << "  --validate-knowledge-pack <f>   Validate a Zero-PII Knowledge Pack JSON file\n"
        << "  --export-knowledge-pack <f>     Export a Zero-PII Knowledge Pack JSON file\n"
        << "  --merge-knowledge-pack <f>      Merge a Zero-PII Knowledge Pack JSON file (asks before\n"
        << "                                  writing the own learning profile; no other option but --yes)\n"
        << "  --yes                           With --merge-knowledge-pack, before or after it: skip the question\n"
        << "  --bench <in.png> <out.json>     Benchmark detection on a synthetic image\n"
        << "  --dev-diag <in.png> <out.json>  Run isolated developer diagnostics (see --dev-diag --help)\n\n"
        << "Self-tests & proof renderers:\n"
        << "  --self-test [out.png]           Run core native inference & redaction self-test\n"
        << "  --test-v2-workflow              Run v2 redaction/export/clipboard self-tests\n"
        << "  --test-v3-annotations           Run v3 annotation engine self-tests\n"
        << "  --test-export-policy            Run export doubt policy self-tests\n"
        << "  --test-ink-growth               Run ink-growth box coverage self-tests\n"
        << "  --test-blur-scale               Run height-adaptive blur radius self-tests\n"
        << "  --test-image-file-io            Run image decoder self-tests\n"
        << "  --test-window-capture           Run window capture targeting self-tests\n"
        << "  --test-snip-overlay [dir]      Run snip overlay self-tests (dir: write the keyboard-choice proof)\n"
        << "  --test-scroll-capture           Run scroll stitcher & capture self-tests\n"
        << "  --test-session-tray             Run session tray self-tests\n"
        << "  --test-session-limits           Run session limits (elevation/single-instance) self-tests\n"
        << "  --test-settings                 Run settings file atomic-write & bounds self-tests\n"
        << "  --test-editor-view [dir]        Run editor pan/zoom self-tests\n"
        << "  --test-file-guard               Run file guard self-tests (with the picture count of block P)\n"
        << "  --test-diag-pipe                Run diagnostic pipe self-tests\n"
        << "  --test-knowledge-pack           Run Zero-PII knowledge pack self-tests\n"
        << "  --test-learning <dir>           Run offline learning regression self-test\n"
        << "  --test-lfm-native               Run native LFM deep-scan self-test\n"
        << "  --test-lfm-background <p> <o>   Run background deep-scan window self-test\n"
        << "  --render-studio-proof <dir>     Render showcase Studio proof PNGs\n"
        << "  --render-tray-proof <dir>       Render session tray proof PNGs\n"
        << "  --render-capture-proof <dir>    Render capture proof PNGs\n"
        << "  --proof-scene <dir>             Run the synthetic capture proof scene process\n";
}

} // namespace

#endif // PRIVATESHOT_WIN32_CLI_DEVTOOLS_H
