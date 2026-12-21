#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace privateshot {

// The engine's name shape for a plain word (not an OCR token). The file-name rule
// asks for it, and its self-test proves the real rule - not a stand-in.
bool IsNameShapeWord(const std::string& word);

// The running program's final path: a link (a WinGet "Links" entry) is resolved to the folder the
// files really lie in, so onnxruntime.dll, the models and the sidecars are found beside them.
std::wstring ExePath();

struct PS_Token {
    int id;
    std::string text;
    int x;
    int y;
    int w;
    int h;
    float confidence;
    int line_id;
    int block_id;
    // The horizontal bars of the '_' separators inside the word box (absolute pixel
    // edges). Only words that carry an underscore have them: they are the anchors
    // for a name that sits inside a file name.
    std::vector<std::pair<int, int>> sep_bars;

    int x2() const { return x + w; }
    int y2() const { return y + h; }
    float cy() const { return y + 0.5f * h; }
};

struct PS_Region {
    int id;
    int x;
    int y;
    int w;
    int h;
    std::string text;
    std::string data_type;
    float confidence;
    std::string action;  // "REDACT" | "REVIEW" | "SAFE"
    std::string reason;
    std::vector<int> token_ids;
    bool user_overridden = false;
    // Visual burn style for manual Pro-workflow boxes: "" / "BLACKOUT" (default),
    // "PIXELATE", "BLUR", or "smartfill". Detected PII is always burned as opaque black.
    std::string redaction_style;
    // Optional explicit 0xAARRGGBB fill color for SmartFill (0 = auto-sample border median).
    uint32_t fill_argb = 0;
    // Set while a protection layer is switched off: the engine's own verdict, restored when the layer comes back
    std::string policy_prev_action;
    // The region covers a part of its word (a name inside a file name). Its edges are
    // pixel anchors, not OCR estimates: the 4 px bleed and the ink growth would eat
    // the separator and the file name around it.
    bool sub_token = false;
};

// Protection layers. Detection always runs for every layer; a layer only decides whether its findings are
// proposed for redaction (on) or shown as SAFE and left readable (off). Manual boxes are never affected.
enum PS_Category : unsigned {
    PS_CAT_NAMES = 1,     // FULL_NAME, AMBIGUOUS_NAME
    PS_CAT_PHONE = 2,     // PHONE_NUMBER
    PS_CAT_EMAIL = 4,     // EMAIL
    PS_CAT_FINANCE = 8,   // IBAN_ACCOUNT, CREDIT_CARD, SSN_TAX_ID, API_KEY_SECRET
    PS_CAT_ADDRESS = 16,  // STREET_ADDRESS, DATE_OF_BIRTH
    PS_CAT_CUSTOM = 32,   // CUSTOM_PATTERN_REGEX (learned identifiers & shapes)
    PS_CAT_ALL = 63,
    // Opt-in layer: an IPv4/IPv6 literal is an online identifier (GDPR Art. 4(1)).
    // It is deliberately NOT part of PS_CAT_ALL - the same shape is a software version
    // in a build log, so the layer stays off until the user switches it on.
    PS_CAT_IP = 64,
    PS_PROFILE_NAMES_AND_SECRETS = PS_CAT_NAMES | PS_CAT_FINANCE,
    PS_PROFILE_INTERNAL = PS_CAT_NAMES | PS_CAT_FINANCE | PS_CAT_CUSTOM,
    PS_PROFILE_NAMES_ONLY = PS_CAT_NAMES
};

struct PS_ResourceInfo {
    size_t gliner_bytes = 0;
    size_t ocr_onnx_bytes = 0;
    size_t ocr_bin_bytes = 0;
    size_t manifest_bytes = 0;
    size_t ner_mbert_bytes = 0;
    size_t seed_knowledge_bytes = 0;
    int seed_knowledge_version = 0;
    bool seed_knowledge_loaded = false;
    bool manifest_valid = false;
    bool ort_loaded = false;
    bool ner_mbert_loaded = false;
    std::string ort_version;
    std::string bundle_version;
};

struct PS_HeuristicsStats {
    int s1_dim = 24;
    int s1_commit_count = 0;
    int applied_seed_version = 0;
    bool seed_knowledge_active = false;
    int lfm_teacher_distillations = 0;
    int lfm_hard_negative_distillations = 0;
    int review_to_redact_promotions = 0;
    int learned_name_hash_count = 0;
    int learned_safe_hash_count = 0;
    int pending_hysteresis_count = 0;
    int custom_regex_count = 0;
    float ner_sensitivity_bias = 0.0f;
    float adj_gap_multiplier = 2.1f;
    int min_name_letters = 3;
    bool auto_promote_ambiguous_initials = false;
    bool auto_promote_honorific_single = false;
    bool auto_promote_truncated = false;
    bool auto_promote_wide_gap = false;
    float s1_weight_l2_norm = 0.0f;
    float s1_weight_max_abs = 0.0f;
    float s1_ner_weight = 0.0f;
    float s1_contrast_weight = 0.0f;
    float s1_col_peer_weight = 0.0f;
    float s1_prose_guard_weight = 0.0f;
    float s1_table_header_weight = 0.0f;
    float s1_colon_label_weight = 0.0f;
    float s1_fp_penalty_weight = 0.0f;
    std::vector<std::string> sample_regexes;
};

struct PS_KnowledgePackReport {
    bool ok = false;
    int pack_version = 0;
    int s1_dim = 0;
    int regex_count = 0;
    int merged_new_regex_count = 0;
    float s1_seed_confidence = 0.0f;
    std::string error;
};

struct PS_S1CandidateSample {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    std::string text;
    std::string stage_kind;  // "review" | "unflagged_pair" | "unflagged_single"
    float raw_per = 0.0f;
    float orgloc = 0.0f;
    float z0 = 0.0f;
    float z_delta = 0.0f;
    float prob = 0.0f;
    float phi[24] = {0.0f};
};

struct PS_DeepScanHit {
    std::string id;
    int reg_idx = -1;
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    std::string text;
    std::string kind;      // "review" | "unmarked" | "visual" (names) | "number" (digit-group run)
    float prob = 0.0f;
    std::string data_type; // empty = person name (legacy); otherwise the class the question asked for, e.g. PHONE_NUMBER
};

// Why (and whether) a deep scan is worth its 30-45 s: open questions the fast scan could not settle.
struct PS_DeepScanNeed {
    int review_regions = 0;     // AMBIGUOUS / REVIEW regions waiting for a verdict
    int open_number_runs = 0;   // multi-group digit runs (>= 7 digits) that are neither redacted nor ID-labelled
    bool model_available = false;
    bool needed() const { return model_available && (review_regions > 0 || open_number_runs > 0); }
};

// What one deep-scan run should do. The automatic run asks only what the fast scan left open.
struct PS_DeepScanOptions {
    bool ask_names = true;            // name question over word candidates (needs the image)
    bool ask_numbers = true;          // number question over open digit-group runs
    bool numbers_text_only = true;    // number question without image tokens (text line is the context)
    bool visual_fallback = true;      // extra full-image box search when the name question found nothing
    const std::atomic<bool>* cancel = nullptr; // checked between model calls; a newer capture sets it
};

struct PS_DeepScanReport {
    bool ok = false;
    bool cancelled = false;
    double prep_ms = 0.0, vision_ms = 0.0, names_ms = 0.0, numbers_ms = 0.0, fallback_ms = 0.0;
    bool used_d1_2b_onnx = false;
    std::string model_label;
    double elapsed_ms = 0.0;
    int candidates = 0;
    float max_prob = 0.0f;
    std::vector<PS_DeepScanHit> results;
    std::string error;
};

class InferenceEngine {
public:
    InferenceEngine();
    ~InferenceEngine();

    InferenceEngine(const InferenceEngine&) = delete;
    InferenceEngine& operator=(const InferenceEngine&) = delete;

    // Loads model weights directly from PE .rsrc memory (zero temp files) and optionally loads AppData heuristics
    bool InitializeFromEmbeddedResources(int intra_op_threads = 8, bool load_user_heuristics = true);

    // Stage-3 Learn-on-Commit: trains Prior-Anchored Diagonal-AdaGrad Residual-Logit Adapter + anonymized
    // structural rules from M_init vs M_final diff ONLY on Save/Export (with Anti-Bulk-Brush-Guard, ZERO names stored)
    bool CommitUserLearningAndSave(
        const std::vector<PS_Region>& initial_regions,
        const std::vector<PS_Region>& final_regions,
        const std::vector<PS_Token>& tokens,
        int& out_new_regex_count,
        bool& out_rules_updated
    );

    // Learns strictly anonymized structural parameters & code regexes (ZERO names) into %APPDATA%\PrivateShot\privateshot_heuristics.json
    bool LearnFromUserRegionsAndSave(
        const std::vector<PS_Region>& regions,
        const std::vector<PS_Token>& tokens,
        int& out_new_regex_count,
        bool& out_rules_updated
    );

    std::wstring GetHeuristicsDbPath() const;
    std::string GetHeuristicsSummary() const;
    PS_HeuristicsStats GetHeuristicsStats() const;
    bool ResetHeuristics();

    // Layer-B Zero-PII Knowledge Pack API (strictly NO hashes, NO names, NO raw digits)
    static bool ValidateKnowledgePackJson(const std::string& json_text, PS_KnowledgePackReport& out_report);
    static bool ValidateKnowledgePackFile(const std::wstring& path, PS_KnowledgePackReport& out_report);
    bool ExportKnowledgePack(const std::wstring& out_path, PS_KnowledgePackReport& out_report, float seed_confidence = 0.45f) const;
    bool MergeKnowledgePackFile(const std::wstring& in_path, PS_KnowledgePackReport& out_report, bool save_after = true);

    // Extracts layout-grouped OCR tokens directly from a RAM BGRA buffer via embedded Stage-1 ONNX
    std::vector<PS_Token> ExtractTokensFromBGRA(const std::vector<uint8_t>& bgra, int w, int h);

    // Runs Stage-1 Pixel OCR + Stage-2 GLiNER2.5 ONNX Layout Classifier on a RAM BGRA buffer
    std::vector<PS_Region> AnalyzeBGRA(const std::vector<uint8_t>& bgra, int w, int h);

    // Evaluates tokens through Spatial Neighborhood Graph + ONNX Runtime CPUExecutionProvider
    // With the picture passed, the file-name pass re-reads the boxes between the
    // measured separator bars a second time (the fallback path's second reading,
    // DESIGN.md §2); without it the pass behaves as before.
    std::vector<PS_Region> ClassifyTokens(const std::vector<PS_Token>& tokens,
                                          const std::vector<uint8_t>* bgra = nullptr,
                                          int img_w = 0, int img_h = 0);

    // Extracts exact C++ 24D System-1 candidate features for reproducible offline training (zero train/serve skew)
    std::vector<PS_S1CandidateSample> ExtractS1Candidates(const std::vector<PS_Token>& tokens);

    // 100% Native C++17 LFM3 d1-2B-ONNX Multimodal DeepScan (via onnxruntime.dll, ZERO Python required!)
    // Decides from the fast-scan result alone whether an automatic deep scan should start (no model call)
    PS_DeepScanNeed AssessDeepScanNeed(const std::vector<PS_Token>& tokens, const std::vector<PS_Region>& regions) const;

    // Open multi-group numbers as REVIEW regions (type PHONE_NUMBER): shown at once, resolved later by the deep scan
    std::vector<PS_Region> BuildOpenNumberReviewRegions(const std::vector<PS_Token>& tokens, const std::vector<PS_Region>& regions) const;

    PS_DeepScanReport RunNativeLfmDeepScan(
        const std::vector<uint8_t>& bgra,
        int w,
        int h,
        const std::vector<PS_Token>& tokens,
        const std::vector<PS_Region>& existing_regions,
        const PS_DeepScanOptions& opt = PS_DeepScanOptions()
    );
    static bool HasLocalD1ModelFiles();



// Layer of a data type (0 = always protected, e.g. manual boxes)
    static unsigned CategoryOfType(const std::string& data_type);
    // Applies the layer mask to engine verdicts; user decisions are never touched. Returns the number of changes.
    static int ApplyCategoryPolicy(std::vector<PS_Region>& regions, unsigned enabled_mask);

    // Opt-in IP protection layer: when enabled, IPv4/IPv6 literals are reported as "IP_ADDRESS".
    // Off by default, so a plain scan never invents an online identifier out of a version number.
    void SetIpProtectionEnabled(bool enabled);
    bool IpProtectionEnabled() const;
    // Overwrites the pixels the IP layer kept of the last picture and drops them, whatever the gate is.
    void WipeIpPicture();

    // Captures primary desktop directly into RAM BGRA buffer via Win32 GDI BitBlt
    bool CaptureDesktopToRAM(std::vector<uint8_t>& out_bgra, int& out_w, int& out_h);

    // Captures an arbitrary virtual-desktop rectangle (multi-monitor aware) directly into RAM BGRA buffer
    bool CaptureRectToRAM(int src_x, int src_y, int w, int h, std::vector<uint8_t>& out_bgra, int& out_w, int& out_h);

    // Applies #000000 redactions, saves ONLY redacted PNG via GDI+, and zeroes raw RAM via RtlSecureZeroMemory
    bool ApplyRedactionsAndZero(
        std::vector<uint8_t>& raw_bgra,
        int w,
        int h,
        const std::vector<PS_Region>& regions,
        const std::wstring& out_png_path,
        bool& out_zero_verified
    );

    // Verifies zero network DLLs (wininet, winhttp, ws2_32) are loaded in-process
    bool VerifyZeroNetworkActivity(std::string& report) const;

    // Zeroes arbitrary byte buffer using RtlSecureZeroMemory and confirms all 0x00
    static bool SecureZeroAndVerify(std::vector<uint8_t>& buf);

    // Rejects catastrophic-backtracking shapes (e.g. "(\d+)+") in user-learned regexes:
    // std::regex is a backtracking engine and would block the UI thread on long tokens.
    static bool IsSafeCustomStructuralRegex(const std::string& pattern);

    const PS_ResourceInfo& GetResourceInfo() const { return res_info_; }

private:
    std::vector<PS_Region> ClassifyTokensInternal(
        const std::vector<PS_Token>& tokens,
        std::vector<PS_S1CandidateSample>* out_s1_samples,
        const std::vector<uint8_t>* bgra, int img_w, int img_h
    );
    struct Impl;
    Impl* impl_;
    PS_ResourceInfo res_info_;
};

} // namespace privateshot
