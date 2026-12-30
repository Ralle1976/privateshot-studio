// Native C++17 verification harness for issues #60 and #61:
// Compiles the shell's real ApplyDeepScanReport, StartLfmDeepScan, and WM_LFM_DONE
// dispatch logic directly on Linux/macOS to prove:
//   - #60: ApplyDeepScanReport marks the WYSIWYG studio preview dirty when adding/promoting REDACT hits.
//   - #61a: ApplyDeepScanReport never overwrites user_overridden SAFE decisions in review, number, or candidate merge.
//   - #61b: Spoofed/idle WM_LFM_DONE messages are ignored without calling OnLfmDeepScanDone or blocking on worker.join().
//   - #61c: Manual DeepScan click while an older image's scan winds down queues pending_manual without downgrading to auto.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using HWND = void*;
using WPARAM = uintptr_t;
using LPARAM = intptr_t;
using LRESULT = intptr_t;
using UINT = unsigned int;
using UINT_PTR = std::size_t;
using DWORD = unsigned long;
constexpr bool FALSE = false;
constexpr int MAX_PATH = 260;
constexpr int MB_OK = 0;
constexpr int MB_ICONWARNING = 0;
constexpr int MB_YESNOCANCEL = 0;
constexpr int MB_ICONINFORMATION = 0;
constexpr int IDYES = 6;
constexpr int IDNO = 7;
constexpr int IDCANCEL = 2;
constexpr int SW_SHOWNORMAL = 1;
constexpr unsigned PS_CAT_NAMES = 1u << 0;
constexpr unsigned PS_CAT_PHONE = 1u << 1;
constexpr UINT WM_LFM_DONE = 0x8000 + 91;
constexpr UINT_PTR kLfmTimerId = 91;

struct PS_Token {
    int id = 0;
};

struct PS_Region {
    int id = 0;
    int x = 0, y = 0, w = 0, h = 0;
    std::string text;
    std::string data_type;
    float confidence = 0.0f;
    std::string action;
    std::string reason;
    bool user_overridden = false;
};

struct PS_DeepScanOptions {
    bool ask_names = true;
    bool ask_numbers = true;
    bool visual_fallback = true;
    std::atomic<bool>* cancel = nullptr;
};

struct PS_DeepScanItem {
    std::string kind;
    float prob = 0.0f;
    int x = 0, y = 0, w = 0, h = 0;
    std::string text;
    std::string data_type;
    int reg_idx = -1;
};

struct PS_DeepScanReport {
    bool ok = true;
    bool cancelled = false;
    double elapsed_ms = 12.0;
    int candidates = 0;
    float max_prob = 0.0f;
    std::string model_label = "d1-2B-ONNX";
    std::string error;
    std::vector<PS_DeepScanItem> results;
};

struct FakeEngine {
    PS_DeepScanReport RunNativeLfmDeepScan(
        const std::vector<uint8_t>&, int, int,
        const std::vector<PS_Token>&, const std::vector<PS_Region>&, const PS_DeepScanOptions&
    ) {
        return PS_DeepScanReport{};
    }
};

struct InferenceEngine {
    static void SecureZeroAndVerify(std::vector<uint8_t>& v) {
        std::fill(v.begin(), v.end(), 0);
        v.clear();
    }
};

struct FakeStudio {
    uint64_t preview_rev = 1;
    void MarkPreviewDirty() { ++preview_rev; }
};

struct AppState {
    FakeEngine engine;
    std::vector<uint8_t> raw_bgra{1, 2, 3, 4};
    int img_w = 100;
    int img_h = 100;
    bool raw_zeroed = false;
    std::vector<PS_Token> last_tokens;
    std::vector<PS_Region> regions;
    double last_lfm_ms = 0.0;
    int last_lfm_hits = 0;
    int last_lfm_cands = 0;
    float last_lfm_max_prob = 0.0f;
    double lfm_elapsed_sec = 0.0;
    bool lfm_scanning = false;
    bool has_uncommitted_learning = false;
    FakeStudio studio;
};

struct LfmJob {
    std::thread worker;
    std::atomic<bool> cancel{false};
    bool busy = false;
    bool pending_auto = false;
    bool pending_manual = false;
    PS_DeepScanOptions pending_manual_opt{};
    bool is_auto = false;
    int gen = 0;
    std::chrono::steady_clock::time_point t0;
};

struct LfmReportBridge {
    std::mutex mu;
    PS_DeepScanReport report{};
    int gen = -1;
    bool ready = false;
};

static AppState* g_app = nullptr;
static LfmJob g_lfm;
static LfmReportBridge g_lfm_report;
static int g_capture_gen = 1;
static unsigned g_cat_mask = PS_CAT_NAMES | PS_CAT_PHONE;
static int g_done_calls = 0;
static int g_done_last_gen = -1;
static bool g_done_had_rep = false;

static std::wstring ToWide(const std::string& s) {
    return std::wstring(s.begin(), s.end());
}
static void InvalidateRect(HWND, void*, bool) {}
static void SetTimer(HWND, UINT_PTR, UINT, void*) {}
static void PostMessageW(HWND, UINT, WPARAM, LPARAM) {}
static int MessageBoxW(HWND, const wchar_t*, const wchar_t*, int) { return IDCANCEL; }
static void CopyTextToClipboard(HWND, const wchar_t*) {}
static void ShowAppToast(const std::wstring&, bool, int = 2800) {}
static DWORD GetEnvironmentVariableW(const wchar_t*, wchar_t*, DWORD) { return 0; }
static void CreateDirectoryW(const wchar_t*, void*) {}
static void ShellExecuteW(HWND, const wchar_t*, const wchar_t*, const wchar_t*, const wchar_t*, int) {}
static void OnLfmDeepScanDone(HWND, int gen, const PS_DeepScanReport* rep) {
    ++g_done_calls;
    g_done_last_gen = gen;
    g_done_had_rep = (rep != nullptr);
}

struct LfmWork {
    std::vector<uint8_t> bgra;
    int w = 0, h = 0;
    std::vector<PS_Token> toks;
    std::vector<PS_Region> regs;
    PS_DeepScanOptions opt;
};

#include "deepscan_apply.inc"

static LRESULT DispatchWmLfmDone(HWND hwnd, WPARAM wParam) {
#include "wm_lfm_done.inc"
}

static int g_failed = 0;

static void Check(bool ok, const char* what) {
    std::printf(ok ? "[OK]   %s\n" : "[FAIL] %s\n", what);
    if (!ok) ++g_failed;
}

int main() {
    AppState app;
    g_app = &app;

    // 0. #60: REVIEW -> SAFE downgrades (both review and number, prob <= 0.14) must count as changes
    //    so MarkPreviewDirty() (preview_rev 1 -> 2) and has_uncommitted_learning trigger reliably.
    app.regions = {
        PS_Region{100, 10, 10, 80, 20, "Nord", "AMBIGUOUS_NAME", 0.5f, "REVIEW", "", false},
        PS_Region{101, 10, 40, 80, 20, "4040", "PHONE_NUMBER", 0.5f, "REVIEW", "", false},
    };
    app.has_uncommitted_learning = false;
    const uint64_t rev_init = app.studio.preview_rev;
    PS_DeepScanReport rep_safe;
    rep_safe.results = {
        PS_DeepScanItem{"review", 0.08f, 10, 10, 80, 20, "Nord", "AMBIGUOUS_NAME", 0},
        PS_DeepScanItem{"number", 0.05f, 10, 40, 80, 20, "4040", "PHONE_NUMBER", -1},
    };
    ApplyDeepScanReport(nullptr, rep_safe, true);
    Check(rev_init == 1 && app.studio.preview_rev == 2 && app.last_lfm_hits == 2 &&
              app.has_uncommitted_learning && app.regions[0].action == "SAFE" && app.regions[1].action == "SAFE",
          "REVIEW->SAFE downgrades (review & number) mark preview dirty (1->2) and flag uncommitted learning");

    // 1. #60 + #61a (review): non-overridden REVIEW promoted to REDACT bumps preview_rev;
    //    user_overridden SAFE review target is NEVER overwritten.
    app.regions = {
        PS_Region{1, 10, 10, 80, 20, "Alex", "AMBIGUOUS_NAME", 0.5f, "REVIEW", "", false},
        PS_Region{2, 10, 40, 80, 20, "Nord", "AMBIGUOUS_NAME", 0.5f, "SAFE", "", true},
    };
    const uint64_t rev0 = app.studio.preview_rev;
    PS_DeepScanReport rep1;
    rep1.results = {
        PS_DeepScanItem{"review", 0.92f, 10, 10, 80, 20, "Alex", "FULL_NAME", 0},
        PS_DeepScanItem{"review", 0.95f, 10, 40, 80, 20, "Nord", "FULL_NAME", 1},
        PS_DeepScanItem{"review", 0.95f, 10, 70, 80, 20, "Deleted", "FULL_NAME", 99},
    };
    ApplyDeepScanReport(nullptr, rep1, true);
    Check(app.regions.size() == 2 && app.regions[0].action == "REDACT" && app.studio.preview_rev > rev0,
          "review hit promotes to REDACT and marks preview dirty");
    Check(app.regions[1].action == "SAFE" && app.regions[1].user_overridden,
          "user_overridden SAFE review region survives DeepScan");

    // 2. #61a (candidate / visual-fallback merge): overlapping user_overridden SAFE region is
    //    neither overwritten nor covered by a newly appended REDACT box.
    app.regions = {
        PS_Region{10, 20, 100, 120, 24, "SafeLabel", "AMBIGUOUS_NAME", 0.5f, "SAFE", "", true},
        PS_Region{11, 20, 200, 120, 24, "OpenCand", "AMBIGUOUS_NAME", 0.5f, "REVIEW", "", false},
    };
    const uint64_t rev1 = app.studio.preview_rev;
    PS_DeepScanReport rep2;
    rep2.results = {
        PS_DeepScanItem{"candidate", 0.91f, 22, 102, 110, 20, "SafeLabel", "FULL_NAME", -1},
        PS_DeepScanItem{"candidate", 0.88f, 22, 202, 110, 20, "OpenCand", "FULL_NAME", -1},
    };
    ApplyDeepScanReport(nullptr, rep2, false);
    Check(app.regions.size() == 2 && app.regions[0].action == "SAFE" && app.regions[0].user_overridden,
          "user_overridden SAFE region blocks candidate merge and duplicate REDACT");
    Check(app.regions[1].action == "REDACT" && app.studio.preview_rev > rev1,
          "non-overridden candidate merges to REDACT and marks preview dirty");

    // 3. #61a (number fallback): overlapping user_overridden SAFE region blocks new PHONE_NUMBER box.
    app.regions = {
        PS_Region{20, 30, 300, 100, 20, "123456", "CUSTOM_ID", 0.5f, "SAFE", "", true},
    };
    const uint64_t rev2 = app.studio.preview_rev;
    PS_DeepScanReport rep3;
    rep3.results = {
        PS_DeepScanItem{"number", 0.93f, 32, 302, 96, 16, "123456", "PHONE_NUMBER", -1},
    };
    ApplyDeepScanReport(nullptr, rep3, true);
    Check(app.regions.size() == 1 && app.regions[0].action == "SAFE" && app.studio.preview_rev == rev2,
          "user_overridden SAFE region blocks fallback number REDACT");

    // 4. #61b: Spoofed WM_LFM_DONE while idle or while worker running is ignored (no OnLfmDeepScanDone).
    g_lfm_report.ready = false;
    g_lfm_report.gen = -1;
    g_lfm.busy = false;
    DispatchWmLfmDone(nullptr, 1);
    g_lfm.busy = true;
    DispatchWmLfmDone(nullptr, 0);
    Check(g_done_calls == 0, "spoofed idle and active WM_LFM_DONE are ignored");

    // Real completed report is consumed exactly once; duplicate is ignored.
    {
        std::lock_guard<std::mutex> lk(g_lfm_report.mu);
        g_lfm_report.ready = true;
        g_lfm_report.gen = 7;
        g_lfm_report.report = PS_DeepScanReport{};
    }
    DispatchWmLfmDone(nullptr, 5);  // wrong gen: ignored, report kept
    Check(g_done_calls == 0 && g_lfm_report.ready, "wrong-generation WM_LFM_DONE leaves ready report intact");
    DispatchWmLfmDone(nullptr, 7);  // matching gen: consumed
    DispatchWmLfmDone(nullptr, 7);  // duplicate: ignored
    Check(g_done_calls == 1 && g_done_last_gen == 7 && g_done_had_rep && !g_lfm_report.ready,
          "real WM_LFM_DONE is consumed exactly once");

    // 5. #61c: Manual DeepScan click while older scan winds down queues pending_manual and is not downgraded.
    g_lfm.busy = true;
    g_lfm.gen = 1;
    g_capture_gen = 2;
    g_lfm.cancel = false;
    g_lfm.pending_auto = false;
    g_lfm.pending_manual = false;
    PS_DeepScanOptions manual_opt{};
    manual_opt.visual_fallback = true;
    StartLfmDeepScan(nullptr, false, manual_opt);
    PS_DeepScanOptions auto_opt{};
    auto_opt.visual_fallback = false;
    StartLfmDeepScan(nullptr, true, auto_opt);
    Check(g_lfm.cancel.load() && g_lfm.pending_manual && !g_lfm.pending_auto && g_lfm.pending_manual_opt.visual_fallback,
          "manual DeepScan while older scan runs queues pending_manual without auto downgrade");

    if (g_failed) {
        std::printf("%d check(s) failed\n", g_failed);
        return 1;
    }
    std::printf("deep scan apply & spoof checks: all passed\n");
    return 0;
}
