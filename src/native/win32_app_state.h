// Control ids, window messages and timers, the small UI structs, the app state and
// its globals, the state of a deep-scan job with the call that invalidates it, the
// state of the scripted background test, and the forward declarations the parts share.
// A part of the app's one translation unit: main_win32.cpp includes it in
// definition order, nothing else does.
#ifndef PRIVATESHOT_WIN32_APP_STATE_H
#define PRIVATESHOT_WIN32_APP_STATE_H

namespace {

enum ControlIds {
    ID_BTN_CAPTURE = 1001,
    ID_BTN_DEMO = 1002,
    ID_BTN_REDACT_AMBIG = 1003,
    ID_BTN_TOGGLE_SAFE = 1004,
    ID_BTN_SAVE = 1005,
    ID_BTN_WIPE = 1006,
    ID_BTN_CAPTURE_DELAY = 1008,
    ID_BTN_CAPTURE_FULL = 1009,
    ID_BTN_ZOOM_OUT = 1010,
    ID_BTN_ZOOM_IN = 1011,
    ID_BTN_HELP = 1012,
    ID_BTN_COMPACT = 1013,
    ID_SLIDER_OPEN_EDITOR = 1014,
    ID_BTN_DEEPSCAN = 1015,
    ID_BTN_THEME = 1016,
    ID_OPEN_DELAY_MENU = 1017,
    ID_BTN_ABOUT = 1018,
    ID_BTN_SHORTCUTS_AI = 1019,
    ID_BTN_LEARN_NOW = 1020,
    ID_BTN_MORE_MENU = 1021,
    ID_BTN_PROTECT_LEVELS = 1022,
    ID_BTN_REDACT_FIRSTNAMES = 1023,
    ID_TAB_EDITOR = 1030,
    ID_TAB_GUARD = 1031,
    ID_BTN_GUARD_COMMIT_REPLACE = 1032,
    ID_BTN_GUARD_BACK = 1033,
    // v2/v3 Pro & Studio workflow: 1-click styles, undo/redo, clipboard and quick save
    ID_BTN_STYLE_BLACK = 1040,
    ID_BTN_STYLE_PIXELATE = 1041,
    ID_BTN_STYLE_BLUR = 1042,
    ID_BTN_STYLE_SMARTFILL = 1049,
    ID_BTN_UNDO = 1043,
    ID_BTN_REDO = 1044,
    ID_BTN_CLIPBOARD = 1045,
    ID_BTN_QUICK_SAVE = 1046,
    ID_BTN_AUTOMASK = 1047,
    ID_BTN_CAPTURE_ACTIVE = 1048,
    ID_BTN_OPEN_FILE = 1050,
};

constexpr UINT WM_DIAG_SNAPSHOT = WM_APP + 46;
constexpr UINT WM_SLIDER_ACTION = WM_APP + 77;
constexpr UINT IDM_SYS_ABOUT = 0x1F40;
constexpr UINT IDM_SYS_SHORTCUTS_AI = 0x1F41;
constexpr UINT IDM_SYS_FILE_GUARD = 0x1F42;
constexpr UINT_PTR kGuardPollTimerId = 95;
constexpr UINT_PTR kDiagPollTimerId = 96;
constexpr UINT_PTR kToastTimerId = 97;

// Diag snapshot hand-off between the pipe thread and the UI thread.
// A window message must never carry a pointer: any local process can post WM_DIAG_SNAPSHOT
// to the main window, and a pointer taken from lParam would turn that into a write-what-where
// primitive against the app's own memory. The pipe thread therefore registers a request id
// here, sends only that id, and the UI thread fills the buffer below.
struct DiagSnapshotBridge {
    std::mutex mu;
    privateshot::diag::EditorSnapshot buf{};
    uint64_t req_id = 0;
    bool pending = false;
};
static DiagSnapshotBridge g_diag_snapshot;

struct EdgeSliderButton {
    int id = 0;
    Gdiplus::RectF rect{};
    std::wstring label;
    uint32_t bg_argb = 0xFF1E293B;
    uint32_t acc_argb = 0xFF38BDF8;
};

struct EdgeSliderWindow {
    HWND hwnd = nullptr;
    int mon_index = 0;
    RECT mon_rc{};
    int win_w = 456;
    int win_h = 58;
    int tab_w = 122;
    int tab_h = 11;
    float anim = 0.0f;
    bool expanded = false;
    bool tracking = false;
    int hover_btn_id = 0;
    bool dragging = false;
    bool drag_moved = false;
    POINT drag_start_screen{};
    int win_start_x = 0;
    int win_start_y = 0;
    int pressed_btn_id = 0;
    std::vector<EdgeSliderButton> buttons;
};

struct ToolbarButton {
    int id = 0;
    Gdiplus::RectF rect{};
    std::wstring label;
    std::wstring sublabel;
    uint32_t bg_argb = 0xFFFFFFFF;
    uint32_t hover_argb = 0xFFF1F5F9;
    uint32_t accent_argb = 0xFF334155;
    uint32_t text_argb = 0xFF111827;
    uint32_t sub_argb = 0xFF4B5563;
    bool is_filled_action = false;
    bool requires_image = false;
};

struct HeroCard {
    int id = 0;
    Gdiplus::RectF rect{};
    std::wstring title;
    std::wstring desc;
    std::wstring badge;
    uint32_t accent_argb = 0xFF3B82F6;
};

struct AppState {
    InferenceEngine engine;
    std::vector<uint8_t> raw_bgra;
    std::vector<PS_Token> last_tokens;
    int img_w = 0;
    int img_h = 0;
    std::vector<PS_Region> regions;
    std::vector<PS_Region> initial_regions;
    bool show_safe = true;
    bool raw_zeroed = true;
    double last_ms = 0.0;
    double last_lfm_ms = 0.0;
    int last_lfm_hits = 0;
    int last_lfm_cands = 0;
    float last_lfm_max_prob = 0.0f;
    double lfm_elapsed_sec = 0.0;
    bool lfm_scanning = false;

    float ui_scale = 1.35f;
    bool dark_mode = false;     // false = Business Hell (Default), true = Business Graphit
    int cvd_mode = 0;           // 0=Standard, 1=Protanopie, 2=Deuteranopie, 3=Tritanopie, 4=Monochrom
    bool show_patterns = true;  // Redundante 45°-Schraffur & Form-Symbole (■/▲) im Bild
    int delay_sec = 3;          // Frei durch Benutzer einstellbare Verzögerung (1..120 Sek.)
    UINT hotkey_mods = MOD_CONTROL | MOD_SHIFT; // 0 = ohne Modifier
    UINT hotkey_vk = 'S';                       // 0 = Globaler Hotkey deaktiviert
    bool hotkey_active = false;
    bool hotkey_conflict = false;
    int effective_toolbar_h = 92;
    int effective_sidebar_w = 480;
    int effective_status_h = 44;

    float canvas_scale = 1.0f;
    float canvas_ox = 20.0f;
    float canvas_oy = 110.0f;
    // Middle-button pan drag: the last pointer position while the drag runs.
    bool view_dragging = false;
    float view_drag_last_x = 0.0f;
    float view_drag_last_y = 0.0f;
    bool dragging_manual = false;
    bool dragging_safe = false;
    POINT drag_safe_start_mouse{};
    POINT drag_start_img{};
    POINT drag_end_img{};
    int drag_reg_idx = -1;
    int drag_reg_mode = 0; // bitmask: 1=L, 2=R, 4=T, 8=B, 15=move/click
    bool drag_reg_moved = false;
    POINT drag_reg_start_mouse{};
    RECT drag_reg_orig{};

    std::vector<ToolbarButton> toolbar_btns;
    std::vector<HeroCard> hero_cards;
    std::vector<Gdiplus::RectF> sidebar_card_rects;
    Gdiplus::RectF brand_rect{};
    Gdiplus::RectF status_bar_rect{};
    int hover_btn_id = 0;
    int hover_hero_id = 0;
    int hover_card_idx = -1;
    int sidebar_scroll = 0;
    int sidebar_content_h = 0;
    bool tracking_mouse = false;
    bool snipping_active = false;
    bool has_uncommitted_learning = false;
    bool last_banner_is_success = false;
    Gdiplus::RectF sidebar_learn_rect{};
    bool show_sidebar_learn_card = false;
    float effective_sb_clip_y = 120.0f;
    std::wstring last_learn_banner;
    std::wstring last_saved_path;
    uint64_t guard_edit_uid = 0;
    int guard_edit_page = 0;
    uint64_t last_diag_req_count = 0;
    float kopfleiste_sep_y = 0.0f;
    std::vector<EdgeSliderWindow*> sliders;
    privateshot::diag::SecureDiagPipeServer diag_pipe;

    // v2/v3 Pro & Studio workflow
    int redact_style = 0;                    // v2::RedactionStyle of newly drawn boxes
    v3::StudioHistory history;               // 50-step unified undo/redo (regions + annotations + crop)
    v3::StudioState studio;                  // v3 4-zone Studio UI, annotations, HSV picker, loupe, crop
    v3::StudioLayout studio_layout;          // computed hit-test & paint geometry for 4-zone chrome
    v2::ToastState toast;                    // non-blocking status feedback
    int img_screen_x = 0;                    // capture origin in physical screen pixels
    int img_screen_y = 0;
    bool img_from_screen = false;            // enables screen-zone auto masking
    std::wstring quick_save_pattern = L"PrivateShot_%Y-%m-%d_%H-%M-%S";

    // Wave 22: RAM-bounded Multi-Capture Session Tray
    privateshot::tray::SessionTray session_tray;
    uint64_t tray_thumb_rev = 0;

    HWND hwnd = nullptr;
};

AppState* g_app = nullptr;
static privateshot::guard_ui::FileGuardView g_guard_ui;
static std::atomic<bool> g_window_closing{false};

void InitEdgeSliders(HWND main_hwnd);
void DestroyEdgeSliders();
void ShowEdgeSliders(bool visible);
void RenderEdgeSlider(EdgeSliderWindow* sw);
void OpenHelpHtml(HWND owner_hwnd);
void RunLfmDeepScanInRAM(HWND hwnd);
void MaybeAutoTriggerLfmFallback(HWND hwnd);
// The default duration stands here, where every part of the unit sees it; the definition adds none.
void ShowAppToast(const std::wstring& text, bool success, int duration_ms = 2800);
// Preference (privateshot_ui.cfg): start the deep scan by itself when the fast scan leaves open questions
static bool g_auto_deepscan = true;
// Preference (privateshot_ui.cfg, last field): active protection layers (PS_Category bit mask)
static unsigned g_cat_mask = PS_CAT_ALL;
// Preference (privateshot_ui.cfg, diag_pipe=0/1): remember local Diag-Pipe state across restarts (default 0)
static bool g_diag_pipe_pref = false;
static const wchar_t* kBaseWindowTitle = L"PrivateShot v" PRIVATESHOT_VERSION_WSTR L" Studio (by Ralle1976) \u2014 Offline Screenshot-Studio & Datei-W\u00E4chter";
bool IsPortableModeActive();
void ApplyActivePolicy();
bool SetDiagPipeEnabled(HWND hwnd, bool enable, std::wstring* out_err = nullptr);
// Background deep scan: one job at a time, the newest capture wins. A job belongs to the capture generation it was
// started for; a result for an older generation (new capture, rescan, save, RAM cleared) is discarded.
constexpr UINT WM_LFM_DONE = WM_APP + 91;
constexpr UINT_PTR kLfmTimerId = 91;
struct LfmJob {
    std::thread worker;
    std::atomic<bool> cancel{false};
    bool busy = false;          // UI thread only
    bool pending_auto = false;  // a newer capture arrived while an older scan was still winding down
    bool pending_manual = false; // the user clicked DeepScan while an older scan was still winding down
    PS_DeepScanOptions pending_manual_opt{};
    bool is_auto = false;       // started by the trigger: no error pop-up for a scan nobody clicked
    int gen = 0;
    std::chrono::steady_clock::time_point t0;
};
static LfmJob g_lfm;
static int g_capture_gen = 0;
// The deep-scan worker hands its result over through app state, never through a message
// pointer: a posted WM_LFM_DONE from another process could otherwise make the UI thread
// read and free an arbitrary address.
struct LfmReportBridge {
    std::mutex mu;
    PS_DeepScanReport report{};
    int gen = -1;
    bool ready = false;
};
static LfmReportBridge g_lfm_report;
// Image or region set was replaced: whatever the running deep scan finds no longer applies
static void InvalidateLfmJob() {
    ++g_capture_gen;
    if (g_lfm.busy) g_lfm.cancel = true;
    g_lfm.pending_auto = false;
    g_lfm.pending_manual = false;
    g_lfm.pending_manual_opt = PS_DeepScanOptions{};
}
void StartAutoDeepScanIfNeeded(HWND hwnd);
static int g_lfm_done_total = 0, g_lfm_done_discarded = 0;
// --test-lfm-background: scripted run of the background deep scan inside the real main window
constexpr UINT_PTR kBgTestTimerId = 92;
struct BgTest { bool active = false; std::wstring png, out; int phase = 0; bool scanning0 = false; int yellow0 = 0;
                bool actions_free = false; bool pending_after_second = false; bool cancel_after_second = false;
                std::chrono::steady_clock::time_point t0; };
static BgTest g_bg_test;
static bool g_suppress_ui_pref_save = false;
void BgTestStep(HWND hwnd);
bool OpenDelayMenu(HWND anchor_hwnd, bool from_monitor_picker = false);
void OpenMoreMenu(HWND hwnd);
void OpenProtectLevelsMenu(HWND hwnd);
void TriggerAction(HWND hwnd, int id);
void RunShortcutsAndAiDialog(HWND owner_hwnd);
std::wstring FormatHotkeyLabel(UINT mods, UINT vk, bool short_form = false);
bool ApplyGlobalCaptureHotkey(HWND hwnd, UINT mods, UINT vk, bool persist = true);
bool HasPendingUserLearningEdits();
// `profile_written` says whether the profile took the step: a profile that could not be
// written leaves the learning in RAM only, and the caller says so to the user.
bool CommitActiveScreenLearning(HWND hwnd, bool live_reclassify_current, bool* profile_written = nullptr);
// What a step has to say belongs to the screen that follows it: `CommitPendingLearning`
// hands it over, `ShowLearnStepBanner` puts it there.
std::wstring CommitPendingLearning(HWND owner_hwnd, bool* profile_written);
void ShowLearnStepBanner(const std::wstring& step_banner, bool profile_written);
void ResetStudioDocumentState();
void ClearComparePeek(HWND hwnd = nullptr);
void CommitActiveEditorToTraySlot();
void RegisterNewActiveTraySlot(const std::wstring& kind_tag);
void LoadActiveTraySlotToEditor(HWND hwnd);
void SwitchToTraySlot(HWND hwnd, uint64_t slot_id);
void CloseTraySlot(HWND hwnd, uint64_t slot_id);
void WipeAllStudioRam(HWND hwnd);
void RefreshActiveTrayThumbnailIfNeeded();
bool NavigateReviewFocus(HWND hwnd, bool backwards);
bool ResolveFocusedReview(HWND hwnd, const char* new_action);
void ApplyGuardFindingPayload(HWND hwnd, privateshot::guard_ui::OpenInEditorPayload&& payload);
bool HandleWave22EditorKeyDown(HWND hwnd, WPARAM wParam, LPARAM lParam, bool shift_down);
void HandleTrayMouseMove(const v3::StudioLayout& lo, float fx, float fy, uint64_t& new_slot, uint64_t& new_close, bool& new_wipe);
bool HandleTrayLButtonDown(HWND hwnd, const v3::StudioLayout& lo, float fx, float fy);

constexpr int kHotkeyCaptureId = 1;

} // namespace

#endif // PRIVATESHOT_WIN32_APP_STATE_H
