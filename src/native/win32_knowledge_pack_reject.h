// What becomes of a learning pack that is foreign or changed, on the way the
// dialog and the switch use (block N, N8): the file is read and held against the
// one validator, and only a pack that passes is merged. The profile on disk is
// read back after every try, so "nothing was written" is a measurement.
// A part of the app's one translation unit: main_win32.cpp includes it in
// definition order, nothing else does.
#ifndef PRIVATESHOT_WIN32_KNOWLEDGE_PACK_REJECT_H
#define PRIVATESHOT_WIN32_KNOWLEDGE_PACK_REJECT_H

namespace {

std::string PackBytes(const std::wstring& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return std::string();
    return std::string((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
}

bool PackBytesWrite(const std::wstring& path, const std::string& text) {
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs) return false;
    ofs.write(text.data(), static_cast<std::streamsize>(text.size()));
    return static_cast<bool>(ofs);
}

// Puts `with` where `from` stands, once.
bool PackPartSwapped(std::string& text, const std::string& from, const std::string& with) {
    const size_t at = text.find(from);
    if (at == std::string::npos) return false;
    text.replace(at, from.size(), with);
    return true;
}

// Replaces what stands between `head` and the next comma with `value`: the
// first number of an array, or the number on a line of its own.
bool PackNumberSet(std::string& text, const std::string& head, const std::string& value) {
    const size_t at = text.find(head);
    if (at == std::string::npos) return false;
    const size_t first = at + head.size();
    const size_t comma = text.find(',', first);
    if (comma == std::string::npos) return false;
    text.replace(first, comma - first, value);
    return true;
}

// Every number and rule a merge moves - each field of the stats, so a refused pack leaves no
// field as it was not (tests/test_knowledge_pack_reject.py holds the list against the header).
bool SameLearning(const PS_HeuristicsStats& a, const PS_HeuristicsStats& b) {
    return a.s1_dim == b.s1_dim && a.s1_commit_count == b.s1_commit_count && a.applied_seed_version == b.applied_seed_version &&
           a.seed_knowledge_active == b.seed_knowledge_active && a.lfm_teacher_distillations == b.lfm_teacher_distillations &&
           a.lfm_hard_negative_distillations == b.lfm_hard_negative_distillations &&
           a.review_to_redact_promotions == b.review_to_redact_promotions && a.learned_name_hash_count == b.learned_name_hash_count &&
           a.learned_safe_hash_count == b.learned_safe_hash_count && a.pending_hysteresis_count == b.pending_hysteresis_count &&
           a.custom_regex_count == b.custom_regex_count && a.sample_regexes == b.sample_regexes &&
           a.ner_sensitivity_bias == b.ner_sensitivity_bias && a.adj_gap_multiplier == b.adj_gap_multiplier &&
           a.min_name_letters == b.min_name_letters && a.auto_promote_ambiguous_initials == b.auto_promote_ambiguous_initials &&
           a.auto_promote_honorific_single == b.auto_promote_honorific_single && a.auto_promote_truncated == b.auto_promote_truncated &&
           a.auto_promote_wide_gap == b.auto_promote_wide_gap && a.s1_weight_l2_norm == b.s1_weight_l2_norm &&
           a.s1_weight_max_abs == b.s1_weight_max_abs && a.s1_ner_weight == b.s1_ner_weight && a.s1_contrast_weight == b.s1_contrast_weight &&
           a.s1_col_peer_weight == b.s1_col_peer_weight && a.s1_prose_guard_weight == b.s1_prose_guard_weight &&
           a.s1_table_header_weight == b.s1_table_header_weight && a.s1_colon_label_weight == b.s1_colon_label_weight &&
           a.s1_fp_penalty_weight == b.s1_fp_penalty_weight;
}

int RunKnowledgePackRejectTest() {
    int failures = 0;
    int refused = 0;
    const auto check = [&failures](bool ok, const std::string& text) {
        printf(ok ? "[OK]   %s\n" : "[FAIL] %s\n", text.c_str());
        if (!ok) ++failures;
    };
    wchar_t tmp_dir[MAX_PATH] = {0};
    if (GetTempPathW(MAX_PATH, tmp_dir) == 0) return 1;
    // The profile under test, a pack of it, the pack under try, a profile from elsewhere.
    std::wstring files[4];
    for (int i = 0; i < 4; ++i) {
        files[i] = std::wstring(tmp_dir) + L"privateshot_kp_reject_" + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(i) + L".json";
    }
    enum { kProfile, kGood, kTry, kElsewhere };
    const wchar_t* kProfileVariable = L"PRIVATESHOT_HEURISTICS_PATH";
    const wchar_t* kAppdataVariable = L"APPDATA";
    // A variable as it stands, and a way to give it back as it stood (unset stays unset)
    const auto env_value = [](const wchar_t* name) {
        const DWORD needed = GetEnvironmentVariableW(name, nullptr, 0);
        if (needed == 0) return std::wstring();
        std::wstring value(needed, L'\0');
        const DWORD len = GetEnvironmentVariableW(name, value.data(), needed);
        if (len == 0 || len >= needed) return std::wstring();
        value.resize(len);
        return value;
    };
    const auto env_set = [](const wchar_t* name, const std::wstring& value) {
        SetEnvironmentVariableW(name, value.empty() ? nullptr : value.c_str());
    };
    auto cleanup = [&]() {
        for (const std::wstring& file : files) DeleteFileW(file.c_str());
        SetEnvironmentVariableW(kProfileVariable, nullptr);
    };
    const auto give_up = [&](const char* what) {
        printf("[FAIL] the pack of this test could not be made: %s\n", what);
        cleanup();
        return 1;
    };
    cleanup();
    SetEnvironmentVariableW(kProfileVariable, files[kProfile].c_str());

    // One learning step, the way the editor saves after a correction; it writes the profile.
    const auto learn_and_save = [](InferenceEngine& eng) {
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
        auto first = eng.ClassifyTokens(toks);
        std::vector<PS_Region> fin = first;
        fin.push_back(PS_Region{ 900, 78, 28, 118, 18, "<manuelle Box>", "MANUAL_REDACTION", 1.0f, "REDACT", "", {}, true });
        fin.push_back(PS_Region{ 901, 218, 28, 68, 18, "<manuelle Box>", "MANUAL_REDACTION", 1.0f, "REDACT", "", {}, true });
        fin.push_back(PS_Region{ 902, 18, 62, 82, 18, "<manuelle Box>", "MANUAL_REDACTION", 1.0f, "REDACT", "", {}, true });
        int new_rx = 0;
        bool upd = false;
        return eng.CommitUserLearningAndSave(first, fin, toks, new_rx, upd) && upd;
    };

    // A profile that learned something of its own, and a pack exported from it.
    std::string good_pack;
    {
        InferenceEngine eng;
        if (!eng.InitializeFromEmbeddedResources(4, true)) return give_up("the engine did not start");
        if (!learn_and_save(eng)) return give_up("the profile learned nothing");
        const PS_HeuristicsStats learned = eng.GetHeuristicsStats();
        if (learned.learned_name_hash_count <= 0 || learned.custom_regex_count < 2) return give_up("the profile holds no hashes or rules");
        PS_KnowledgePackReport rep{};
        if (!eng.ExportKnowledgePack(files[kGood], rep, 0.45f) || !rep.ok) return give_up("the pack was not exported");
        good_pack = PackBytes(files[kGood]);
    }

    // The control: on this way a pack that passes is merged and written. Only
    // that makes "the profile as it was" a statement about a refused pack.
    std::string profile_before;
    PS_HeuristicsStats before{};
    {
        InferenceEngine eng;
        if (!eng.InitializeFromEmbeddedResources(4, true)) return give_up("the engine did not start");
        const std::string as_saved = PackBytes(files[kProfile]);
        const uint64_t generation_before = eng.JudgementGeneration();
        PS_KnowledgePackReport rep{};
        const bool merged = eng.MergeKnowledgePackFile(files[kGood], rep, true);
        check(merged && rep.ok && PackBytes(files[kProfile]) != as_saved, "a pack of this installation merges on the import way and is written (the control)");
        check(eng.JudgementGeneration() != generation_before, "a merged pack moves the count of the judgement (the control)");
        profile_before = PackBytes(files[kProfile]);
        if (profile_before.empty()) return give_up("the profile was not written");
        before = eng.GetHeuristicsStats();

        // Every refused pack: said no with a reason, the profile as it was, the numbers as they were.
        // A row that names its reason is refused for that one, not for another.
        const auto refuse = [&](const char* name, const std::string& text, bool write_file, const char* reason = nullptr) {
            if (write_file) {
                if (!PackBytesWrite(files[kTry], text)) {
                    check(false, std::string(name) + " - the file could not be written");
                    return;
                }
            } else {
                DeleteFileW(files[kTry].c_str());
            }
            PS_KnowledgePackReport rep{};
            const uint64_t generation = eng.JudgementGeneration();
            const bool merged = eng.MergeKnowledgePackFile(files[kTry], rep, true);
            const std::string why = merged ? "it was merged" : rep.error;
            const bool untouched =
                !merged && !rep.ok && !rep.error.empty() && PackBytes(files[kProfile]) == profile_before &&
                SameLearning(eng.GetHeuristicsStats(), before) && eng.JudgementGeneration() == generation &&
                (reason == nullptr || rep.error.find(reason) != std::string::npos);
            check(untouched, std::string(name) + " - " + why);
            ++refused;
        };
        {
            std::string t = good_pack;
            const size_t end = t.find_last_of('}');
            if (end == std::string::npos) return give_up("the exported pack holds no closing brace");
            t.insert(end, ",\n  \"hash_key_dpapi\": \"" + std::string(128, 'a') + "\",\n  \"learned_name_hashes\": [\"h_0123456789abcdef\"]\n");
            refuse("a pack with the keyed hashes of another installation", t, true);
        }
        {
            std::string t = good_pack;
            PackPartSwapped(t, "privateshot_knowledge_pack_v1", "privateshot_knowledge_pack_v2");
            refuse("a pack whose format was renamed", t, true);
        }
        {
            std::string t = good_pack;
            PackNumberSet(t, "\"s1_delta_w\": [", "-0.5");
            refuse("a pack with a weight past its bounds", t, true);
        }
        {
            std::string t = good_pack;
            PackPartSwapped(t, "\"custom_structural_regexes\": [", "\"custom_structural_regexes\": [\"^KND-12345$\",");
            refuse("a pack with a rule that carries four digits", t, true);
        }
        {
            // A way to a share behind two forward slashes, as it stands and as a writer of JSON
            // escapes every slash. The escaped form went through the rule until the counter-audit
            // of the acceptance measured it on the shipped bytes: the second way was the first.
            // The reason is named: a key the pack does not know is refused without the rule as well.
            const size_t end = good_pack.find_last_of('}');
            if (end == std::string::npos) return give_up("the exported pack holds no closing brace");
            std::string t = good_pack;
            t.insert(end, ",\n  \"note\": \"//fileserver/share/a.png\"\n");
            refuse("a pack with a way to a share behind two forward slashes", t, true, "absolute filesystem path");
            std::string e = good_pack;
            e.insert(end, ",\n  \"note\": \"\\/\\/fileserver\\/share\\/a.png\"\n");
            refuse("a pack with a way to a share whose slashes stand escaped", e, true, "absolute filesystem path");
        }
        refuse("a pack with words added after it", good_pack + "added afterwards\n", true);
        refuse("an empty file", std::string(), true);
        refuse("a file that is not there", std::string(), false);

        // A pack that passes, and a profile that cannot be written: refused at the end, and the
        // judgement as it was. Under %APPDATA% a profile of a user lies where a folder takes one.
        // The profile the variable named is a folder: the new one is written beside it and cannot
        // take its place - the save is not given way, and the profile of the user is read back as it was.
        {
            std::string t = good_pack;
            PackNumberSet(t, "\"ner_sensitivity_bias\": ", "-0.04");
            if (!PackBytesWrite(files[kTry], t)) return give_up("the pack inside its bounds could not be written");
            const std::wstring users = std::wstring(tmp_dir) + L"privateshot_kp_reject_appdata_" + std::to_wstring(GetCurrentProcessId());
            const std::wstring users_dir = users + L"\\PrivateShot";
            const std::wstring users_profile = users_dir + L"\\privateshot_heuristics.json";
            const std::string sentinel = "{\n  \"schema_version\": 4\n}\n";
            CreateDirectoryW(users.c_str(), nullptr);
            CreateDirectoryW(users_dir.c_str(), nullptr);
            if (!PackBytesWrite(users_profile, sentinel)) {
                RemoveDirectoryW(users_dir.c_str());
                RemoveDirectoryW(users.c_str());
                return give_up("the profile of a user under %APPDATA% could not be written");
            }
            const std::wstring appdata_before = env_value(kAppdataVariable);
            env_set(kAppdataVariable, users);
            SetEnvironmentVariableW(kProfileVariable, users_dir.c_str());
            PS_KnowledgePackReport rep{};
            const uint64_t generation = eng.JudgementGeneration();
            const bool merged = eng.MergeKnowledgePackFile(files[kTry], rep, true);
            SetEnvironmentVariableW(kProfileVariable, files[kProfile].c_str());
            env_set(kAppdataVariable, appdata_before);
            const std::string why = merged ? "it was merged" : rep.error;
            const bool untouched =
                !merged && !rep.ok && !rep.error.empty() && PackBytes(files[kProfile]) == profile_before &&
                SameLearning(eng.GetHeuristicsStats(), before) && eng.JudgementGeneration() == generation;
            check(untouched, std::string("a pack that passes, and a profile that cannot be written - ") + why);
            ++refused;
            // Before, the save went on to %APPDATA% and took the place of that profile.
            const bool theirs = PackBytes(users_profile) == sentinel;
            check(theirs, "a profile the variable named is not given way: the profile of a user under %APPDATA% as it was");
            DeleteFileW(users_profile.c_str());
            RemoveDirectoryW(users_dir.c_str());
            RemoveDirectoryW(users.c_str());
        }

        // The limit, measured: a change inside the bounds is a valid pack. The pack
        // has no checksum and nothing that says where it came from (wall N, known limit).
        {
            std::string t = good_pack;
            PackNumberSet(t, "\"ner_sensitivity_bias\": ", "-0.04");
            PS_KnowledgePackReport rep{};
            const bool merged = PackBytesWrite(files[kTry], t) && eng.MergeKnowledgePackFile(files[kTry], rep, true);
            check(merged && rep.ok, "a pack changed inside its bounds merges and is written - the pack has no checksum and no origin (wall N, known limit)");
            profile_before = PackBytes(files[kProfile]);
            before = eng.GetHeuristicsStats();
        }
    }

    // The keyed part of a profile never travels: a profile from another user or
    // machine opens without its hashes, and its key does not survive the start.
    {
        std::string weights;
        std::string squares;
        for (int i = 0; i < 24; ++i) {
            weights += i ? ", 0" : "0";
            squares += i ? ", 0.2" : "0.2";
        }
        const std::string foreign_key(128, 'a');
        const std::string elsewhere =
            "{\n  \"schema_version\": 4,\n  \"s1_dim\": 24,\n  \"applied_seed_version\": 0,\n  \"hash_scheme\": 2,\n"
            "  \"hash_key_dpapi\": \"" + foreign_key + "\",\n"
            "  \"learned_name_hashes\": [\"h_0123456789abcdef\"],\n"
            "  \"learned_safe_hashes\": [\"h_fedcba9876543210\"],\n"
            "  \"s1_commit_count\": 3,\n"
            "  \"s1_delta_w\": [" + weights + "],\n"
            "  \"s1_grad_sq\": [" + squares + "]\n}\n";
        if (!PackBytesWrite(files[kElsewhere], elsewhere)) return give_up("the profile from elsewhere could not be written");
        SetEnvironmentVariableW(kProfileVariable, files[kElsewhere].c_str());
        InferenceEngine eng;
        if (!eng.InitializeFromEmbeddedResources(4, true)) return give_up("the engine did not start");
        const PS_HeuristicsStats st = eng.GetHeuristicsStats();
        const bool hashes_gone = st.learned_name_hash_count == 0 && st.learned_safe_hash_count == 0;
        // The start alone writes nothing, so the file as it was says nothing about the key. The next
        // save is what would carry the key on: one learning step brings it about, and the file is read back.
        const bool saved = learn_and_save(eng);
        const std::string after = PackBytes(files[kElsewhere]);
        check(saved && after != elsewhere, "a profile from another user or machine: a learning step saves it, so its key is judged on the saved file");
        const bool key_gone = after != elsewhere && after.find(foreign_key) == std::string::npos;
        check(hashes_gone && st.s1_commit_count == 3 && key_gone,
              "a profile from another user or machine: its keyed hashes are dropped, its commits stay, its key does not survive the start");
    }
    cleanup();
    if (failures == 0) {
        printf("knowledge pack: %d packs refused on the import way, the profile as it was after each (block N8)\n", refused);
    } else {
        printf("[FAIL] knowledge pack: %d checks are red after %d packs on the import way (block N8)\n", failures, refused);
    }
    return failures == 0 ? 0 : 1;
}

} // namespace

#endif // PRIVATESHOT_WIN32_KNOWLEDGE_PACK_REJECT_H
