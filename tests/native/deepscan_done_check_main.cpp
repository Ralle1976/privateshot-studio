// Checks on what happens when the deep scan reports back, built from the shell's own
// function wherever there is a C++ compiler. The test that builds this file writes
// OnLfmDeepScanDone into "deepscan_done.inc"; what it needs of the app is a state of
// three fields, a job, a report of one flag and a toast that records. The Windows build
// carries the function in PrivateShot.exe itself.
#include <atomic>
#include <cstddef>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

struct PS_DeepScanReport {
    bool cancelled = false;
};
struct PS_DeepScanOptions {
    bool ask_names = true;
    bool ask_numbers = true;
    bool visual_fallback = true;
    std::atomic<bool>* cancel = nullptr;
};
struct LfmJob {
    std::thread worker;
    std::atomic<bool> cancel{false};
    bool busy = true;
    bool pending_auto = false;
    bool pending_manual = false;
    PS_DeepScanOptions pending_manual_opt{};
    bool is_auto = false;
};
struct AppState {
    bool lfm_scanning = true;
    bool raw_zeroed = false;
    std::wstring last_learn_banner;
};
AppState* g_app = nullptr;
using HWND = void*;
using UINT_PTR = std::size_t;
constexpr bool FALSE = false;

LfmJob g_lfm;
int g_capture_gen = 1;
int g_lfm_done_total = 0;
int g_lfm_done_discarded = 0;
constexpr UINT_PTR kLfmTimerId = 91;

namespace ui {
enum class UiKey { DeepScanDiscarded };
inline std::wstring Str(UiKey) { return L"DISCARDED"; }
}  // namespace ui

int g_applied = 0;
int g_auto_started = 0;
int g_manual_started = 0;
bool g_last_manual_visual_fallback = false;
std::vector<std::wstring> g_toasts;
void KillTimer(HWND, UINT_PTR) {}
void InvalidateRect(HWND, void*, bool) {}
void ApplyDeepScanReport(HWND, const PS_DeepScanReport&, bool) { ++g_applied; }
void StartAutoDeepScanIfNeeded(HWND) { ++g_auto_started; }
void StartLfmDeepScan(HWND, bool is_auto, PS_DeepScanOptions opt) {
    if (!is_auto) {
        ++g_manual_started;
        g_last_manual_visual_fallback = opt.visual_fallback;
    }
}
void ShowAppToast(const std::wstring& text, bool, int) { g_toasts.push_back(text); }

#include "deepscan_done.inc"

static int g_failed = 0;

static void Check(bool ok, const char* what) {
    std::printf(ok ? "[OK]   %s\n" : "[FAIL] %s\n", what);
    if (!ok) ++g_failed;
}

// The state of a scan that is running when its report arrives.
static void ScanRunning(bool is_auto) {
    g_lfm.busy = true;
    g_lfm.is_auto = is_auto;
    g_app->lfm_scanning = true;
}

int main() {
    AppState app;
    g_app = &app;
    PS_DeepScanReport rep;

    // The warning of a learning step stands when the scan finishes: it is still there.
    ScanRunning(true);
    app.last_learn_banner = L"WARNING";
    OnLfmDeepScanDone(nullptr, g_capture_gen, &rep);
    Check(g_applied == 1 && app.last_learn_banner == L"WARNING" && g_toasts.empty() && !app.lfm_scanning && !g_lfm.busy,
          "a fresh report is applied and the banner stays");

    // The image changed while a scan the user clicked for was running.
    ScanRunning(false);
    app.last_learn_banner = L"WARNING";
    OnLfmDeepScanDone(nullptr, g_capture_gen - 1, &rep);
    Check(g_applied == 1 && g_lfm_done_discarded == 1 && app.last_learn_banner == L"WARNING" && g_toasts.size() == 1 &&
              g_toasts[0] == L"DISCARDED",
          "a clicked scan that is discarded says so in a toast, the banner stays");

    ScanRunning(true);
    app.last_learn_banner = L"WARNING";
    OnLfmDeepScanDone(nullptr, g_capture_gen - 1, &rep);
    Check(g_lfm_done_discarded == 2 && g_toasts.size() == 1 && app.last_learn_banner == L"WARNING",
          "a scan nobody clicked is discarded in silence");

    // A report that noticed its cancel flag is discarded, even for the image it was started for.
    ScanRunning(false);
    PS_DeepScanReport cancelled;
    cancelled.cancelled = true;
    OnLfmDeepScanDone(nullptr, g_capture_gen, &cancelled);
    Check(g_applied == 1 && g_lfm_done_discarded == 3 && g_toasts.size() == 2 && app.last_learn_banner == L"WARNING",
          "a cancelled scan is discarded and said");

    // No report at all: discarded, and nothing is read from it.
    ScanRunning(false);
    OnLfmDeepScanDone(nullptr, g_capture_gen, nullptr);
    Check(g_applied == 1 && g_lfm_done_discarded == 4, "a missing report is discarded");

    // The scan queued for the image that came next starts once this one is put away.
    ScanRunning(false);
    g_lfm.pending_auto = true;
    OnLfmDeepScanDone(nullptr, g_capture_gen, &rep);
    Check(g_applied == 2 && g_auto_started == 1 && !g_lfm.pending_auto, "the queued scan of the next image starts");

    // A manual click queued while an older scan was winding down starts as a manual scan with its options.
    ScanRunning(true);
    g_lfm.pending_auto = true;
    g_lfm.pending_manual = true;
    g_lfm.pending_manual_opt = PS_DeepScanOptions{};
    g_lfm.pending_manual_opt.visual_fallback = true;
    OnLfmDeepScanDone(nullptr, g_capture_gen - 1, &rep);
    Check(g_manual_started == 1 && g_last_manual_visual_fallback && g_auto_started == 1 &&
              !g_lfm.pending_manual && !g_lfm.pending_auto,
          "a queued manual scan starts as manual with its options");

    Check(g_lfm_done_total == 7, "every finished scan is counted");

    if (g_failed) {
        std::printf("%d check(s) failed\n", g_failed);
        return 1;
    }
    std::printf("deep scan report back checks: all passed\n");
    return 0;
}
