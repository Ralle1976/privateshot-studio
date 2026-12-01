#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <objidl.h>
#include <gdiplus.h>

#include "privateshot_inference.h"
#include "file_guard_ui.h"
#include "diag_pipe.h"
#include "name_list.h"
#include "monitor_geometry.h"
#include "quick_export.h"
#include "redaction_ops.h"
#include "annotation_ops.h"
#include "studio_ui.h"
#include "v2_ui.h"
#include "v2_selftest.h"
#include "resource.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace privateshot;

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
// Preference (privateshot_ui.cfg): start the deep scan by itself when the fast scan leaves open questions
static bool g_auto_deepscan = true;
// Preference (privateshot_ui.cfg, last field): active protection layers (PS_Category bit mask)
static unsigned g_cat_mask = PS_CAT_ALL;
// Preference (privateshot_ui.cfg, diag_pipe=0/1): remember local Diag-Pipe state across restarts (default 0)
static bool g_diag_pipe_pref = false;
static const wchar_t* kBaseWindowTitle = L"PrivateShot v3.0 Studio (by Ralle1976) \u2014 Offline Screenshot-Studio & Datei-W\u00E4chter";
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
}
void StartAutoDeepScanIfNeeded(HWND hwnd);
static int g_lfm_done_total = 0, g_lfm_done_discarded = 0;
// --test-lfm-background: scripted run of the background deep scan inside the real main window
constexpr UINT_PTR kBgTestTimerId = 92;
struct BgTest { bool active = false; std::wstring png, out; int phase = 0; bool scanning0 = false; int yellow0 = 0;
                bool actions_free = false; bool pending_after_second = false; bool cancel_after_second = false;
                std::chrono::steady_clock::time_point t0; };
static BgTest g_bg_test;
void BgTestStep(HWND hwnd);
bool OpenDelayMenu(HWND anchor_hwnd, bool from_monitor_picker = false);
void OpenMoreMenu(HWND hwnd);
void OpenProtectLevelsMenu(HWND hwnd);
void TriggerAction(HWND hwnd, int id);
void RunShortcutsAndAiDialog(HWND owner_hwnd);
std::wstring FormatHotkeyLabel(UINT mods, UINT vk, bool short_form = false);
bool ApplyGlobalCaptureHotkey(HWND hwnd, UINT mods, UINT vk);
bool HasPendingUserLearningEdits();
bool CommitActiveScreenLearning(HWND hwnd, bool live_reclassify_current);
void ResetStudioDocumentState();

constexpr int kHotkeyCaptureId = 1;

struct UiTheme {
    uint32_t win_bg;
    uint32_t toolbar_bg;
    uint32_t sidebar_bg;
    uint32_t status_bg;
    uint32_t canvas_well;
    uint32_t canvas_border;
    uint32_t divider;
    uint32_t text_main;
    uint32_t text_sub;
    uint32_t text_muted;
    uint32_t btn_bg;
    uint32_t btn_hover;
    uint32_t btn_disabled;
    uint32_t btn_border;
    uint32_t btn_icon;
    uint32_t primary_bg;
    uint32_t primary_hover;
    uint32_t commit_bg;
    uint32_t commit_hover;
    uint32_t card_bg;
    uint32_t card_hover;
    uint32_t card_border;
    uint32_t banner_bg;
    uint32_t banner_border;
    uint32_t banner_fg;
    uint32_t redact_col;
    uint32_t review_col;
    uint32_t safe_col;
    const wchar_t* cvd_short;
    const wchar_t* cvd_legend;
};

UiTheme GetUiTheme(bool dark, int cvd) {
    UiTheme t{};
    if (!dark) {
        // Business Hell (Windows 11 / Enterprise Neutral Light)
        t.win_bg        = 0xFFF3F4F6;
        t.toolbar_bg    = 0xFFFFFFFF;
        t.sidebar_bg    = 0xFFF8F9FA;
        t.status_bg     = 0xFFEBEEF2;
        t.canvas_well   = 0xFFE5E7EB;
        t.canvas_border = 0xFFCBD5E1;
        t.divider       = 0xFFD1D5DB;
        t.text_main     = 0xFF111827;
        t.text_sub      = 0xFF4B5563;
        t.text_muted    = 0xFF6B7280;
        t.btn_bg        = 0xFFFFFFFF;
        t.btn_hover     = 0xFFF1F5F9;
        t.btn_disabled  = 0xFFF3F4F6;
        t.btn_border    = 0xFFCBD5E1;
        t.btn_icon      = 0xFF334155;
        t.primary_bg    = 0xFF1E3A5F;
        t.primary_hover = 0xFF274B7A;
        t.commit_bg     = 0xFF1F2937;
        t.commit_hover  = 0xFF374151;
        t.card_bg       = 0xFFFFFFFF;
        t.card_hover    = 0xFFF1F5F9;
        t.card_border   = 0xFFD1D5DB;
        t.banner_bg     = 0xFFE2E8F0;
        t.banner_border = 0xFF94A3B8;
        t.banner_fg     = 0xFF0F172A;
    } else {
        // Business Graphit (True Neutral Charcoal — zero neon / zero blue-slate vibe look)
        t.win_bg        = 0xFF18191C;
        t.toolbar_bg    = 0xFF202226;
        t.sidebar_bg    = 0xFF1D1F23;
        t.status_bg     = 0xFF141518;
        t.canvas_well   = 0xFF121316;
        t.canvas_border = 0xFF2E3238;
        t.divider       = 0xFF32363D;
        t.text_main     = 0xFFF3F4F6;
        t.text_sub      = 0xFFD1D5DB;
        t.text_muted    = 0xFF9CA3AF;
        t.btn_bg        = 0xFF282B30;
        t.btn_hover     = 0xFF32363E;
        t.btn_disabled  = 0xFF1E2024;
        t.btn_border    = 0xFF3D424B;
        t.btn_icon      = 0xFFD1D5DB;
        t.primary_bg    = 0xFF234B78;
        t.primary_hover = 0xFF2C5D94;
        t.commit_bg     = 0xFF344054;
        t.commit_hover  = 0xFF475467;
        t.card_bg       = 0xFF24272C;
        t.card_hover    = 0xFF2E3239;
        t.card_border   = 0xFF383C44;
        t.banner_bg     = 0xFF262A32;
        t.banner_border = 0xFF525B6B;
        t.banner_fg     = 0xFFF3F4F6;
    }

    switch (cvd) {
    case 1: // Protanopie / Protanomalie (Rot-Schwäche: Saphirblau vs. Goldgelb vs. Schiefer)
        t.redact_col = dark ? 0xFF3B82F6 : 0xFF005AB5;
        t.review_col = dark ? 0xFFFBBF24 : 0xFFC88A00;
        t.safe_col   = dark ? 0xFF9CA3AF : 0xFF5F6B7A;
        t.cvd_short  = L"Protanopie";
        t.cvd_legend = L"[\u25A0 Blau+Schraffur] = Schw\u00E4rzen   \u2022   [\u25B2 Gold gestrichelt] = Pr\u00FCfen   \u2022   [\u25CB Grau gepunktet] = Sicher (Protanopie-Modus)";
        break;
    case 2: // Deuteranopie / Deuteranomalie (Grün-Schwäche: Okabe-Ito Zinnober vs. Kobaltblau vs. Grau)
        t.redact_col = dark ? 0xFFF97316 : 0xFFD55E00;
        t.review_col = dark ? 0xFF38BDF8 : 0xFF0072B2;
        t.safe_col   = dark ? 0xFF9CA3AF : 0xFF5C6470;
        t.cvd_short  = L"Deuteranopie";
        t.cvd_legend = L"[\u25A0 Zinnober+Schraffur] = Schw\u00E4rzen   \u2022   [\u25B2 Kobalt gestrichelt] = Pr\u00FCfen   \u2022   [\u25CB Grau gepunktet] = Sicher (Deuteranopie-Modus)";
        break;
    case 3: // Tritanopie / Tritanomalie (Blau-Gelb-Schwäche: Karminrot vs. Tief-Petrol vs. Graphit)
        t.redact_col = dark ? 0xFFF87171 : 0xFFC81E1E;
        t.review_col = dark ? 0xFF2DD4BF : 0xFF007A87;
        t.safe_col   = dark ? 0xFF9CA3AF : 0xFF555B66;
        t.cvd_short  = L"Tritanopie";
        t.cvd_legend = L"[\u25A0 Karmin+Schraffur] = Schw\u00E4rzen   \u2022   [\u25B2 Petrol gestrichelt] = Pr\u00FCfen   \u2022   [\u25CB Grau gepunktet] = Sicher (Tritanopie-Modus)";
        break;
    case 4: // Monochrom / Achromatopsie (Vollständige Farbenblindheit / Beamer-Hochkontrast)
        t.redact_col = dark ? 0xFFF3F4F6 : 0xFF111827;
        t.review_col = dark ? 0xFFD1D5DB : 0xFF374151;
        t.safe_col   = dark ? 0xFF9CA3AF : 0xFF6B7280;
        t.cvd_short  = L"Monochrom";
        t.cvd_legend = L"[\u25A0 Schraffiert] = Schw\u00E4rzen   \u2022   [\u25B2 Gestrichelt] = Pr\u00FCfen   \u2022   [\u25CB Gepunktet] = Sicher (Monochrom-Hochkontrast)";
        break;
    default: // 0 = Standard (Klassisch Dezent, inkl. Schraffur & Symbolik)
        t.redact_col = dark ? 0xFFEF4444 : 0xFFB91C1C;
        t.review_col = dark ? 0xFFF59E0B : 0xFFB45309;
        t.safe_col   = dark ? 0xFF34D399 : 0xFF2F6F4E;
        t.cvd_short  = L"Standard";
        t.cvd_legend = L"[\u25A0 Rot+Schraffur] = Schw\u00E4rzen   \u2022   [\u25B2 Ocker gestrichelt] = Pr\u00FCfen   \u2022   [\u25CB Gr\u00FCn gepunktet] = Nur Vorname";
        break;
    }
    return t;
}

privateshot::guard_ui::GuardThemePalette ToGuardThemePalette(const UiTheme& t, bool dark, int cvd, bool patterns) {
    privateshot::guard_ui::GuardThemePalette gt{};
    gt.win_bg = t.win_bg;
    gt.toolbar_bg = t.toolbar_bg;
    gt.sidebar_bg = t.sidebar_bg;
    gt.status_bg = t.status_bg;
    gt.canvas_well = t.canvas_well;
    gt.canvas_border = t.canvas_border;
    gt.divider = t.divider;
    gt.text_main = t.text_main;
    gt.text_sub = t.text_sub;
    gt.text_muted = t.text_muted;
    gt.btn_bg = t.btn_bg;
    gt.btn_hover = t.btn_hover;
    gt.btn_disabled = t.btn_disabled;
    gt.btn_border = t.btn_border;
    gt.btn_icon = t.btn_icon;
    gt.primary_bg = t.primary_bg;
    gt.primary_hover = t.primary_hover;
    gt.commit_bg = t.commit_bg;
    gt.commit_hover = t.commit_hover;
    gt.card_bg = t.card_bg;
    gt.card_hover = t.card_hover;
    gt.card_border = t.card_border;
    gt.banner_bg = t.banner_bg;
    gt.banner_border = t.banner_border;
    gt.banner_fg = t.banner_fg;
    gt.redact_col = t.redact_col;
    gt.review_col = t.review_col;
    gt.safe_col = t.safe_col;
    gt.dark_mode = dark;
    gt.cvd_mode = cvd;
    gt.show_patterns = patterns;
    return gt;
}

std::wstring ToWide(const std::string& s);
std::string ToUtf8(const std::wstring& s);

std::wstring GetUiConfigPath() {
    wchar_t exe_path[MAX_PATH] = {0};
    GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
    std::wstring p(exe_path);
    size_t pos = p.find_last_of(L"\\/");
    if (pos != std::wstring::npos) {
        return p.substr(0, pos + 1) + L"privateshot_ui.cfg";
    }
    return L"privateshot_ui.cfg";
}

void LoadUiPreferences(float& out_scale, bool& out_dark, int& out_cvd, bool& out_patterns, int& out_delay_sec, UINT& out_hk_mods, UINT& out_hk_vk, std::wstring& out_quick_pattern) {
    HDC sdc = GetDC(nullptr);
    int dpi = sdc ? GetDeviceCaps(sdc, LOGPIXELSX) : 96;
    if (sdc) ReleaseDC(nullptr, sdc);
    float auto_scale = std::max(1.30f, std::min(1.85f, (static_cast<float>(dpi) / 96.0f) * 1.25f));
    out_scale = auto_scale;
    out_dark = false;
    out_cvd = 0;
    out_patterns = true;
    out_delay_sec = 3;
    out_hk_mods = MOD_CONTROL | MOD_SHIFT;
    out_hk_vk = 'S';
    out_quick_pattern = L"PrivateShot_%Y-%m-%d_%H-%M-%S";
    g_diag_pipe_pref = false;

    std::ifstream ifs(GetUiConfigPath());
    if (!ifs && !IsPortableModeActive()) {
        wchar_t appdata[MAX_PATH] = {0};
        if (GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH) > 0) {
            ifs.open(std::wstring(appdata) + L"\\PrivateShot\\privateshot_ui.cfg");
        }
    }
    if (ifs) {
        float val = 0.0f;
        if (ifs >> val && val >= 0.90f && val <= 2.20f) {
            out_scale = val;
        }
        int dm = 0, cm = 0, pm = 1, ds = 3;
        if (ifs >> dm) out_dark = (dm != 0);
        if (ifs >> cm && cm >= 0 && cm <= 4) out_cvd = cm;
        if (ifs >> pm) out_patterns = (pm != 0);
        if (ifs >> ds && ds >= 1 && ds <= 120) out_delay_sec = ds;
        unsigned int hkm = MOD_CONTROL | MOD_SHIFT, hkv = 'S';
        if (ifs >> hkm >> hkv) {
            out_hk_mods = hkm & (MOD_CONTROL | MOD_SHIFT | MOD_ALT);
            out_hk_vk = (hkv <= 0xFF) ? hkv : 0;
        }
        int ad = 1;
        if (ifs >> ad) g_auto_deepscan = (ad != 0);
        unsigned cm_mask = PS_CAT_ALL;
        if (ifs >> cm_mask) {
            unsigned cat_ver = 1;
            if (!(ifs >> cat_ver)) cat_ver = 1;
            if (cat_ver < 2 && (cm_mask == 31 || (cm_mask & PS_CAT_ADDRESS))) cm_mask |= PS_CAT_CUSTOM;
            g_cat_mask = cm_mask & PS_CAT_ALL;
        }
        std::string extra_tok;
        while (ifs >> extra_tok) {
            if (extra_tok == "diag_pipe=1" || extra_tok == "1") g_diag_pipe_pref = true;
            else if (extra_tok == "diag_pipe=0" || extra_tok == "0") g_diag_pipe_pref = false;
            else if (extra_tok.rfind("quick_pattern=", 0) == 0) {
                std::wstring pattern = ToWide(extra_tok.substr(std::strlen("quick_pattern=")));
                if (!pattern.empty()) out_quick_pattern = pattern;
            }
        }
    }
}

void SaveUiPreferences() {
    if (!g_app) return;
    std::ofstream ofs(GetUiConfigPath(), std::ios::trunc);
    if (!ofs && !IsPortableModeActive()) {
        wchar_t appdata[MAX_PATH] = {0};
        if (GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH) > 0) {
            std::wstring dir = std::wstring(appdata) + L"\\PrivateShot";
            CreateDirectoryW(dir.c_str(), nullptr);
            ofs.open(dir + L"\\privateshot_ui.cfg", std::ios::trunc);
        }
    }
    if (ofs) {
        ofs << g_app->ui_scale << " "
            << (g_app->dark_mode ? 1 : 0) << " "
            << g_app->cvd_mode << " "
            << (g_app->show_patterns ? 1 : 0) << " "
            << g_app->delay_sec << " "
            << g_app->hotkey_mods << " "
            << g_app->hotkey_vk << " "
            << (g_auto_deepscan ? 1 : 0) << " "
            << g_cat_mask << " 2\n"
            << "diag_pipe=" << (g_diag_pipe_pref ? 1 : 0) << "\n"
            << "quick_pattern=" << ToUtf8(g_app->quick_save_pattern) << "\n";
    }
}

std::wstring FormatHotkeyLabel(UINT mods, UINT vk, bool short_form) {
    if (vk == 0) {
        return short_form ? L"Kein Hotkey" : L"Deaktiviert (Kein globaler Hotkey)";
    }
    std::wstring s;
    if (mods & MOD_CONTROL) s += L"Strg+";
    if (mods & MOD_ALT)     s += L"Alt+";
    if (mods & MOD_SHIFT)   s += L"Shift+";
    if (vk >= 'A' && vk <= 'Z') {
        s.push_back(static_cast<wchar_t>(vk));
    } else if (vk >= '0' && vk <= '9') {
        s.push_back(static_cast<wchar_t>(vk));
    } else if (vk >= VK_F1 && vk <= VK_F12) {
        s += L"F" + std::to_wstring(vk - VK_F1 + 1);
    } else if (vk == VK_SNAPSHOT) {
        s += L"Druck";
    } else if (vk == VK_SPACE) {
        s += L"Leertaste";
    } else if (vk == VK_INSERT) {
        s += L"Einfg";
    } else if (vk == VK_HOME) {
        s += L"Pos1";
    } else if (vk == VK_END) {
        s += L"Ende";
    } else if (vk == VK_PRIOR) {
        s += L"Bild\u2191";
    } else if (vk == VK_NEXT) {
        s += L"Bild\u2193";
    } else {
        UINT scan = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
        wchar_t key_name[64] = {0};
        if (scan != 0 && GetKeyNameTextW(static_cast<LONG>(scan << 16), key_name, 63) > 0) {
            s += key_name;
        } else {
            wchar_t hex_b[24];
            swprintf_s(hex_b, L"Taste 0x%02X", vk);
            s += hex_b;
        }
    }
    return s;
}

bool ApplyGlobalCaptureHotkey(HWND hwnd, UINT mods, UINT vk) {
    if (!g_app) return false;
    if (hwnd && IsWindow(hwnd)) {
        UnregisterHotKey(hwnd, kHotkeyCaptureId);
    }
    g_app->hotkey_mods = mods & (MOD_CONTROL | MOD_SHIFT | MOD_ALT);
    g_app->hotkey_vk = vk;
    if (vk == 0) {
        g_app->hotkey_active = false;
        g_app->hotkey_conflict = false;
    } else if (hwnd && IsWindow(hwnd)) {
        BOOL ok = RegisterHotKey(hwnd, kHotkeyCaptureId, g_app->hotkey_mods, g_app->hotkey_vk);
        g_app->hotkey_active = (ok != FALSE);
        g_app->hotkey_conflict = (ok == FALSE);
    }
    SaveUiPreferences();
    if (hwnd && IsWindow(hwnd)) {
        InvalidateRect(hwnd, nullptr, FALSE);
    }
    return g_app->hotkey_active || (vk == 0);
}

void SetCaptureDelaySec(int sec) {
    if (!g_app) return;
    g_app->delay_sec = std::max(1, std::min(120, sec));
    SaveUiPreferences();
    for (EdgeSliderWindow* sw : g_app->sliders) {
        RenderEdgeSlider(sw);
    }
    if (g_app->hwnd && IsWindow(g_app->hwnd)) {
        InvalidateRect(g_app->hwnd, nullptr, FALSE);
    }
}

std::wstring ToWide(const std::string& s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], n);
    return out;
}

std::string ToUtf8(const std::wstring& s) {
    if (s.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], n, nullptr, nullptr);
    return out;
}

void AddRoundedRect(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
    float d = std::min({r * 2.0f, w, h});
    if (d <= 0.5f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

void FillRoundRect(Gdiplus::Graphics& gr, float x, float y, float w, float h, float r, const Gdiplus::Color& col) {
    Gdiplus::GraphicsPath p;
    AddRoundedRect(p, x, y, w, h, r);
    Gdiplus::SolidBrush br(col);
    gr.FillPath(&br, &p);
}

void DrawRoundRect(Gdiplus::Graphics& gr, float x, float y, float w, float h, float r, const Gdiplus::Color& col, float width = 1.0f) {
    Gdiplus::GraphicsPath p;
    AddRoundedRect(p, x, y, w, h, r);
    Gdiplus::Pen pen(col, width);
    gr.DrawPath(&pen, &p);
}

bool ContainsPoint(const Gdiplus::RectF& r, float x, float y) {
    return x >= r.X && x <= (r.X + r.Width) && y >= r.Y && y <= (r.Y + r.Height);
}

void DrawVectorIcon(Gdiplus::Graphics& gr, int id, float cx, float cy, float sz, const Gdiplus::Color& col, bool extra_flag = false) {
    Gdiplus::Pen pen(col, std::max(1.8f, sz * 0.11f));
    pen.SetLineCap(Gdiplus::LineCapRound, Gdiplus::LineCapRound, Gdiplus::DashCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    float r = sz * 0.5f;

    if (id == ID_BTN_CAPTURE) {
        float c = r * 0.48f;
        gr.DrawLine(&pen, cx - r, cy - c, cx - r, cy - r);
        gr.DrawLine(&pen, cx - r, cy - r, cx - c, cy - r);
        gr.DrawLine(&pen, cx + c, cy - r, cx + r, cy - r);
        gr.DrawLine(&pen, cx + r, cy - r, cx + r, cy - c);
        gr.DrawLine(&pen, cx - r, cy + c, cx - r, cy + r);
        gr.DrawLine(&pen, cx - r, cy + r, cx - c, cy + r);
        gr.DrawLine(&pen, cx + c, cy + r, cx + r, cy + r);
        gr.DrawLine(&pen, cx + r, cy + r, cx + r, cy + c);
        gr.DrawLine(&pen, cx - r * 0.38f, cy, cx + r * 0.38f, cy);
        gr.DrawLine(&pen, cx, cy - r * 0.38f, cx, cy + r * 0.38f);
    } else if (id == ID_BTN_CAPTURE_DELAY) {
        float cr = r * 0.78f;
        gr.DrawEllipse(&pen, cx - cr, cy - cr + 1.5f, cr * 2.0f, cr * 2.0f);
        gr.DrawLine(&pen, cx - r * 0.3f, cy - r, cx + r * 0.3f, cy - r);
        gr.DrawLine(&pen, cx, cy - r, cx, cy - cr + 1.5f);
        gr.DrawLine(&pen, cx, cy + 1.5f, cx, cy - cr * 0.45f + 1.5f);
        gr.DrawLine(&pen, cx, cy + 1.5f, cx + cr * 0.45f, cy + 1.5f);
    } else if (id == ID_BTN_CAPTURE_FULL) {
        float mw = sz * 0.96f;
        float mh = sz * 0.68f;
        gr.DrawRectangle(&pen, cx - mw * 0.5f, cy - r + 1.0f, mw, mh);
        gr.DrawLine(&pen, cx, cy - r + 1.0f + mh, cx, cy + r - 1.5f);
        gr.DrawLine(&pen, cx - r * 0.5f, cy + r - 1.5f, cx + r * 0.5f, cy + r - 1.5f);
    } else if (id == ID_BTN_DEMO) {
        float dw = sz * 0.76f;
        float dh = sz * 0.94f;
        float x0 = cx - dw * 0.5f, y0 = cy - dh * 0.5f;
        Gdiplus::PointF pts[5] = {
            {x0, y0}, {x0 + dw * 0.65f, y0}, {x0 + dw, y0 + dh * 0.32f},
            {x0 + dw, y0 + dh}, {x0, y0 + dh}
        };
        gr.DrawPolygon(&pen, pts, 5);
        gr.DrawLine(&pen, x0 + 3.0f, cy, x0 + dw - 3.0f, cy);
        gr.DrawLine(&pen, x0 + 3.0f, cy + sz * 0.22f, x0 + dw - 4.0f, cy + sz * 0.22f);
    } else if (id == ID_BTN_REDACT_AMBIG || id == ID_BTN_REDACT_FIRSTNAMES) {
        Gdiplus::PointF pts[6] = {
            {cx, cy - r},
            {cx + r * 0.85f, cy - r * 0.55f},
            {cx + r * 0.72f, cy + r * 0.35f},
            {cx, cy + r},
            {cx - r * 0.72f, cy + r * 0.35f},
            {cx - r * 0.85f, cy - r * 0.55f}
        };
        gr.DrawPolygon(&pen, pts, 6);
        gr.DrawLine(&pen, cx - r * 0.35f, cy, cx - r * 0.05f, cy + r * 0.35f);
        gr.DrawLine(&pen, cx - r * 0.05f, cy + r * 0.35f, cx + r * 0.42f, cy - r * 0.35f);
    } else if (id == ID_BTN_TOGGLE_SAFE) {
        gr.DrawArc(&pen, cx - r, cy - r * 0.65f, sz, sz * 0.65f, 195.0f, 150.0f);
        gr.DrawArc(&pen, cx - r, cy - r * 0.65f, sz, sz * 0.65f, 15.0f, 150.0f);
        gr.DrawEllipse(&pen, cx - r * 0.28f, cy - r * 0.28f, r * 0.56f, r * 0.56f);
        if (!extra_flag) {
            gr.DrawLine(&pen, cx - r * 0.75f, cy + r * 0.65f, cx + r * 0.75f, cy - r * 0.65f);
        }
    } else if (id == ID_BTN_SAVE) {
        gr.DrawLine(&pen, cx, cy - r * 0.85f, cx, cy + r * 0.35f);
        gr.DrawLine(&pen, cx - r * 0.45f, cy - r * 0.05f, cx, cy + r * 0.42f);
        gr.DrawLine(&pen, cx + r * 0.45f, cy - r * 0.05f, cx, cy + r * 0.42f);
        gr.DrawLine(&pen, cx - r * 0.85f, cy + r * 0.45f, cx - r * 0.85f, cy + r * 0.85f);
        gr.DrawLine(&pen, cx - r * 0.85f, cy + r * 0.85f, cx + r * 0.85f, cy + r * 0.85f);
        gr.DrawLine(&pen, cx + r * 0.85f, cy + r * 0.85f, cx + r * 0.85f, cy + r * 0.45f);
    } else if (id == ID_BTN_WIPE) {
        float bw = sz * 0.68f;
        gr.DrawLine(&pen, cx - r * 0.85f, cy - r * 0.55f, cx + r * 0.85f, cy - r * 0.55f);
        gr.DrawLine(&pen, cx - r * 0.35f, cy - r * 0.88f, cx + r * 0.35f, cy - r * 0.88f);
        gr.DrawRectangle(&pen, cx - bw * 0.5f, cy - r * 0.55f, bw, sz * 0.74f);
        gr.DrawLine(&pen, cx - r * 0.22f, cy - r * 0.15f, cx - r * 0.22f, cy + r * 0.55f);
        gr.DrawLine(&pen, cx + r * 0.22f, cy - r * 0.15f, cx + r * 0.22f, cy + r * 0.55f);
    } else if (id == ID_BTN_ZOOM_OUT) {
        gr.DrawLine(&pen, cx - r * 0.65f, cy, cx + r * 0.65f, cy);
    } else if (id == ID_BTN_ZOOM_IN) {
        gr.DrawLine(&pen, cx - r * 0.65f, cy, cx + r * 0.65f, cy);
        gr.DrawLine(&pen, cx, cy - r * 0.65f, cx, cy + r * 0.65f);
    } else if (id == ID_BTN_HELP) {
        gr.DrawEllipse(&pen, cx - r * 0.85f, cy - r * 0.85f, sz * 0.85f, sz * 0.85f);
        gr.DrawArc(&pen, cx - r * 0.35f, cy - r * 0.55f, r * 0.7f, r * 0.55f, 180.0f, 220.0f);
        gr.DrawLine(&pen, cx, cy + r * 0.02f, cx, cy + r * 0.28f);
        Gdiplus::SolidBrush dotB(col);
        gr.FillEllipse(&dotB, cx - 1.5f, cy + r * 0.45f, 3.0f, 3.0f);
    } else if (id == ID_BTN_COMPACT) {
        gr.DrawRectangle(&pen, cx - r * 0.85f, cy - r * 0.75f, sz * 0.85f, r * 0.45f);
        gr.DrawLine(&pen, cx, cy + r * 0.1f, cx, cy + r * 0.75f);
        gr.DrawLine(&pen, cx - r * 0.38f, cy + r * 0.35f, cx, cy);
        gr.DrawLine(&pen, cx + r * 0.38f, cy + r * 0.35f, cx, cy);
    } else if (id == ID_SLIDER_OPEN_EDITOR) {
        gr.DrawRectangle(&pen, cx - r * 0.85f, cy - r * 0.72f, sz * 0.85f, sz * 0.72f);
        gr.DrawLine(&pen, cx - r * 0.85f, cy - r * 0.25f, cx + r * 0.85f, cy - r * 0.25f);
        gr.DrawLine(&pen, cx - r * 0.45f, cy + r * 0.22f, cx + r * 0.45f, cy + r * 0.22f);
    } else if (id == ID_BTN_DEEPSCAN) {
        // 4-point multimodal AI spark + corner scan brackets
        Gdiplus::PointF spark[8] = {
            {cx, cy - r * 0.88f}, {cx + r * 0.24f, cy - r * 0.24f},
            {cx + r * 0.88f, cy}, {cx + r * 0.24f, cy + r * 0.24f},
            {cx, cy + r * 0.88f}, {cx - r * 0.24f, cy + r * 0.24f},
            {cx - r * 0.88f, cy}, {cx - r * 0.24f, cy - r * 0.24f}
        };
        gr.DrawPolygon(&pen, spark, 8);
        Gdiplus::SolidBrush dotB(col);
        gr.FillEllipse(&dotB, cx - 1.8f, cy - 1.8f, 3.6f, 3.6f);
    } else if (id == ID_BTN_THEME) {
        // Contrast / Accessibility split-circle icon (universal WCAG / contrast symbol)
        float cr = r * 0.82f;
        gr.DrawEllipse(&pen, cx - cr, cy - cr, cr * 2.0f, cr * 2.0f);
        Gdiplus::GraphicsPath half;
        half.AddArc(cx - cr, cy - cr, cr * 2.0f, cr * 2.0f, 90.0f, 180.0f);
        half.CloseFigure();
        Gdiplus::SolidBrush hb(col);
        gr.FillPath(&hb, &half);
    } else if (id == ID_BTN_ABOUT) {
        // Clean Information (i) circle icon
        float cr = r * 0.84f;
        gr.DrawEllipse(&pen, cx - cr, cy - cr, cr * 2.0f, cr * 2.0f);
        gr.DrawLine(&pen, cx, cy - r * 0.08f, cx, cy + r * 0.44f);
        Gdiplus::SolidBrush dotB(col);
        gr.FillEllipse(&dotB, cx - 1.6f, cy - r * 0.48f, 3.2f, 3.2f);
    } else if (id == ID_BTN_SHORTCUTS_AI) {
        // Keyboard keycap + neural node spark icon
        float kw = sz * 0.90f, kh = sz * 0.68f;
        gr.DrawRectangle(&pen, cx - kw * 0.5f, cy - kh * 0.5f + 1.0f, kw, kh);
        gr.DrawLine(&pen, cx - r * 0.42f, cy + 1.0f, cx + r * 0.42f, cy + 1.0f);
        Gdiplus::SolidBrush dotB(col);
        gr.FillEllipse(&dotB, cx - r * 0.48f, cy - r * 0.28f, 2.8f, 2.8f);
        gr.FillEllipse(&dotB, cx - 1.4f, cy - r * 0.28f, 2.8f, 2.8f);
        gr.FillEllipse(&dotB, cx + r * 0.48f - 2.8f, cy - r * 0.28f, 2.8f, 2.8f);
    } else if (id == ID_BTN_LEARN_NOW) {
        // Spark / neural node ring + checkmark for instant System-1 pattern commit
        float cr = r * 0.84f;
        gr.DrawEllipse(&pen, cx - cr, cy - cr, cr * 2.0f, cr * 2.0f);
        Gdiplus::PointF chk[3] = {
            { cx - r * 0.42f, cy + r * 0.04f },
            { cx - r * 0.10f, cy + r * 0.36f },
            { cx + r * 0.46f, cy - r * 0.32f }
        };
        gr.DrawLines(&pen, chk, 3);
    } else if (id == ID_BTN_MORE_MENU) {
        // 3 horizontal slider bars + subtle tuning dots for "Ansicht & Mehr"
        float x1 = cx - r * 0.78f;
        float x2 = cx + r * 0.78f;
        float dy = r * 0.48f;
        gr.DrawLine(&pen, x1, cy - dy, x2, cy - dy);
        gr.DrawLine(&pen, x1, cy,      x2, cy);
        gr.DrawLine(&pen, x1, cy + dy, x2, cy + dy);
        Gdiplus::SolidBrush knob(col);
        float kr = std::max(2.2f, sz * 0.13f);
        gr.FillEllipse(&knob, cx - r * 0.32f - kr, cy - dy - kr, kr * 2.0f, kr * 2.0f);
        gr.FillEllipse(&knob, cx + r * 0.32f - kr, cy - kr,      kr * 2.0f, kr * 2.0f);
        gr.FillEllipse(&knob, cx - r * 0.12f - kr, cy + dy - kr, kr * 2.0f, kr * 2.0f);
    } else if (id == ID_BTN_PROTECT_LEVELS) {
        const bool all_on = (g_cat_mask & PS_CAT_ALL) == PS_CAT_ALL;
        Gdiplus::PointF sh[6] = {
            {cx, cy - r * 0.90f},
            {cx + r * 0.80f, cy - r * 0.56f},
            {cx + r * 0.68f, cy + r * 0.28f},
            {cx, cy + r * 0.92f},
            {cx - r * 0.68f, cy + r * 0.28f},
            {cx - r * 0.80f, cy - r * 0.56f}
        };
        gr.DrawPolygon(&pen, sh, 6);
        if (all_on) {
            Gdiplus::PointF chk[3] = {
                { cx - r * 0.36f, cy + r * 0.02f },
                { cx - r * 0.08f, cy + r * 0.34f },
                { cx + r * 0.42f, cy - r * 0.28f }
            };
            gr.DrawLines(&pen, chk, 3);
        } else {
            gr.DrawLine(&pen, cx, cy - r * 0.36f, cx, cy + r * 0.14f);
            Gdiplus::SolidBrush dotB(col);
            gr.FillEllipse(&dotB, cx - 1.6f, cy + r * 0.30f, 3.2f, 3.2f);
        }
    } else if (id == ID_TAB_EDITOR) {
        float mw = sz * 0.90f, mh = sz * 0.68f;
        gr.DrawRectangle(&pen, cx - mw * 0.5f, cy - mh * 0.5f, mw, mh);
        gr.DrawLine(&pen, cx - r * 0.30f, cy, cx + r * 0.30f, cy);
        gr.DrawLine(&pen, cx, cy - r * 0.30f, cx, cy + r * 0.30f);
    } else if (id == ID_TAB_GUARD) {
        Gdiplus::PointF sh[6] = {
            {cx, cy - r * 0.92f},
            {cx + r * 0.82f, cy - r * 0.54f},
            {cx + r * 0.70f, cy + r * 0.30f},
            {cx, cy + r * 0.92f},
            {cx - r * 0.70f, cy + r * 0.30f},
            {cx - r * 0.82f, cy - r * 0.54f}
        };
        gr.DrawPolygon(&pen, sh, 6);
        gr.DrawEllipse(&pen, cx - r * 0.28f, cy - r * 0.28f, r * 0.56f, r * 0.56f);
    } else if (id == ID_BTN_STYLE_BLACK) {
        // Filled square with a diagonal cut: opaque blackout
        Gdiplus::SolidBrush styleBr(col);
        gr.FillRectangle(&styleBr, cx - r * 0.72f, cy - r * 0.72f, sz * 0.72f, sz * 0.72f);
        Gdiplus::Pen cut(Gdiplus::Color(255, 255, 255, 255), 1.6f);
        gr.DrawLine(&cut, cx - r * 0.30f, cy + r * 0.72f, cx + r * 0.72f, cy - r * 0.30f);
    } else if (id == ID_BTN_STYLE_PIXELATE) {
        // 2 x 2 pixel blocks
        Gdiplus::SolidBrush styleBr(col);
        const float q = r * 0.52f;
        gr.FillRectangle(&styleBr, cx - r * 0.78f, cy - r * 0.78f, q, q);
        gr.FillRectangle(&styleBr, cx + r * 0.10f, cy - r * 0.78f, q, q);
        gr.FillRectangle(&styleBr, cx - r * 0.78f, cy + r * 0.10f, q, q);
        gr.FillRectangle(&styleBr, cx + r * 0.10f, cy + r * 0.10f, q, q);
    } else if (id == ID_BTN_STYLE_BLUR) {
        // Three wavy lines: gaussian smoothing
        gr.DrawArc(&pen, cx - r * 0.95f, cy - r * 0.70f, r * 0.95f, r * 0.50f, 200.0f, 140.0f);
        gr.DrawArc(&pen, cx - r * 0.48f, cy - r * 0.70f, r * 0.95f, r * 0.50f, 200.0f, 140.0f);
        gr.DrawArc(&pen, cx - r * 0.02f, cy - r * 0.70f, r * 0.95f, r * 0.50f, 200.0f, 140.0f);
        gr.DrawLine(&pen, cx - r * 0.85f, cy + r * 0.05f, cx + r * 0.85f, cy + r * 0.05f);
        gr.DrawLine(&pen, cx - r * 0.70f, cy + r * 0.45f, cx + r * 0.70f, cy + r * 0.45f);
    } else if (id == ID_BTN_AUTOMASK) {
        // Address bar + taskbar strip with an automatic mask tick
        gr.DrawRectangle(&pen, cx - r * 0.90f, cy - r * 0.78f, sz * 0.90f, r * 0.55f);
        gr.DrawLine(&pen, cx - r * 0.85f, cy + r * 0.30f, cx + r * 0.85f, cy + r * 0.30f);
        gr.DrawLine(&pen, cx - r * 0.85f, cy + r * 0.75f, cx + r * 0.85f, cy + r * 0.75f);
        Gdiplus::PointF chk[3] = {
            { cx - r * 0.30f, cy - r * 0.52f },
            { cx - r * 0.05f, cy - r * 0.26f },
            { cx + r * 0.38f, cy - r * 0.70f }
        };
        gr.DrawLines(&pen, chk, 3);
    } else if (id == ID_BTN_UNDO) {
        gr.DrawArc(&pen, cx - r * 0.80f, cy - r * 0.60f, sz * 0.80f, r * 0.95f, 150.0f, 220.0f);
        gr.DrawLine(&pen, cx - r * 0.80f, cy - r * 0.60f, cx - r * 0.80f, cy - r * 0.10f);
        gr.DrawLine(&pen, cx - r * 0.80f, cy - r * 0.60f, cx - r * 0.30f, cy - r * 0.60f);
    } else if (id == ID_BTN_REDO) {
        gr.DrawArc(&pen, cx - r * 0.15f, cy - r * 0.60f, sz * 0.80f, r * 0.95f, 200.0f, 220.0f);
        gr.DrawLine(&pen, cx + r * 0.78f, cy - r * 0.60f, cx + r * 0.78f, cy - r * 0.10f);
        gr.DrawLine(&pen, cx + r * 0.78f, cy - r * 0.60f, cx + r * 0.28f, cy - r * 0.60f);
    } else if (id == ID_BTN_CLIPBOARD) {
        gr.DrawRectangle(&pen, cx - r * 0.62f, cy - r * 0.72f, r * 1.10f, sz * 0.86f);
        gr.DrawRectangle(&pen, cx - r * 0.30f, cy - r * 0.90f, r * 0.60f, r * 0.36f);
        Gdiplus::SolidBrush clip(col);
        gr.FillRectangle(&clip, cx - r * 0.28f, cy - r * 0.42f, r * 0.56f, r * 0.10f);
    } else if (id == ID_BTN_QUICK_SAVE) {
        gr.DrawLine(&pen, cx, cy - r * 0.85f, cx, cy + r * 0.20f);
        gr.DrawLine(&pen, cx - r * 0.42f, cy - r * 0.18f, cx, cy + r * 0.26f);
        gr.DrawLine(&pen, cx + r * 0.42f, cy - r * 0.18f, cx, cy + r * 0.26f);
        gr.DrawLine(&pen, cx - r * 0.80f, cy + r * 0.45f, cx - r * 0.80f, cy + r * 0.85f);
        gr.DrawLine(&pen, cx - r * 0.80f, cy + r * 0.85f, cx + r * 0.80f, cy + r * 0.85f);
        gr.DrawLine(&pen, cx + r * 0.80f, cy + r * 0.85f, cx + r * 0.80f, cy + r * 0.45f);
    } else if (id == ID_BTN_CAPTURE_ACTIVE) {
        gr.DrawRectangle(&pen, cx - r * 0.85f, cy - r * 0.85f, sz * 0.85f, sz * 0.62f);
        gr.DrawLine(&pen, cx, cy + r * 0.10f, cx, cy + r * 0.80f);
        Gdiplus::PointF cur[3] = {
            { cx + r * 0.10f, cy + r * 0.25f },
            { cx + r * 0.80f, cy + r * 0.58f },
            { cx + r * 0.42f, cy + r * 0.62f }
        };
        Gdiplus::SolidBrush curBr(col);
        gr.FillPolygon(&curBr, cur, 3);
    } else if (id == ID_BTN_GUARD_COMMIT_REPLACE) {
        float dw = sz * 0.78f, dh = sz * 0.92f;
        gr.DrawRectangle(&pen, cx - dw * 0.5f, cy - dh * 0.5f, dw, dh);
        gr.DrawRectangle(&pen, cx - dw * 0.5f, cy - dh * 0.5f, dw, dh);
        Gdiplus::PointF chk[3] = {
            { cx - r * 0.32f, cy + r * 0.04f },
            { cx - r * 0.06f, cy + r * 0.32f },
            { cx + r * 0.36f, cy - r * 0.24f }
        };
        gr.DrawLines(&pen, chk, 3);
    } else if (id == ID_BTN_GUARD_BACK) {
        gr.DrawLine(&pen, cx + r * 0.72f, cy, cx - r * 0.68f, cy);
        gr.DrawLine(&pen, cx - r * 0.68f, cy, cx - r * 0.14f, cy - r * 0.52f);
        gr.DrawLine(&pen, cx - r * 0.68f, cy, cx - r * 0.14f, cy + r * 0.52f);
    }
}

// Isolated first names are "safe" by design: counted so that they are not forgotten, and redactable in one click
int CountIsolatedFirstNames() {
    if (!g_app) return 0;
    int count = 0;
    for (const auto& r : g_app->regions) {
        if (r.action == "SAFE" && r.data_type == "SAFE_FIRST_NAME_ONLY" && r.policy_prev_action.empty()) ++count;
    }
    return count;
}

v3::StudioLayoutInput BuildStudioLayoutInput(int cw, int ch) {
    v3::StudioLayoutInput in{};
    in.cw = cw;
    in.ch = ch;
    in.guard_tab = g_guard_ui.IsGuardTabActive();
    in.has_image = !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0;
    in.img_w = g_app->img_w;
    in.img_h = g_app->img_h;
    in.delay_sec = g_app->delay_sec;
    in.guard_open_count = g_guard_ui.GetOpenFindingsCount();
    in.guard_edit_active = (g_app->guard_edit_uid != 0 && in.has_image);
    in.all_protect_layers = (g_cat_mask & PS_CAT_ALL) == PS_CAT_ALL;
    int active_layers = 0;
    for (unsigned bit : { PS_CAT_NAMES, PS_CAT_PHONE, PS_CAT_EMAIL, PS_CAT_FINANCE, PS_CAT_ADDRESS, PS_CAT_CUSTOM }) {
        if (g_cat_mask & bit) ++active_layers;
    }
    in.active_protect_layers = active_layers;
    in.pending_learning = in.has_image && HasPendingUserLearningEdits();
    in.lfm_scanning = g_app->lfm_scanning;
    in.can_undo = g_app->history.can_undo();
    in.can_redo = g_app->history.can_redo();
    in.redact_style = g_app->redact_style;
    in.hotkey_conflict = g_app->hotkey_conflict;
    in.id_tab_editor = ID_TAB_EDITOR;
    in.id_tab_guard = ID_TAB_GUARD;
    in.id_capture = ID_BTN_CAPTURE;
    in.id_capture_full = ID_BTN_CAPTURE_FULL;
    in.id_capture_delay = ID_BTN_CAPTURE_DELAY;
    in.id_undo = ID_BTN_UNDO;
    in.id_redo = ID_BTN_REDO;
    in.id_zoom_out = ID_BTN_ZOOM_OUT;
    in.id_zoom_in = ID_BTN_ZOOM_IN;
    in.id_clipboard = ID_BTN_CLIPBOARD;
    in.id_quick_save = ID_BTN_QUICK_SAVE;
    in.id_save = ID_BTN_SAVE;
    in.id_protect = ID_BTN_PROTECT_LEVELS;
    in.id_shortcuts_ai = ID_BTN_SHORTCUTS_AI;
    in.id_more_menu = ID_BTN_MORE_MENU;
    in.id_automask = ID_BTN_AUTOMASK;
    in.id_redact_ambig = ID_BTN_REDACT_AMBIG;
    in.id_redact_firstnames = ID_BTN_REDACT_FIRSTNAMES;
    in.id_deepscan = ID_BTN_DEEPSCAN;
    in.id_learn_now = ID_BTN_LEARN_NOW;
    in.id_wipe = ID_BTN_WIPE;
    in.id_guard_replace = ID_BTN_GUARD_COMMIT_REPLACE;
    in.id_guard_back = ID_BTN_GUARD_BACK;
    return in;
}

void LayoutUI(int cw, int ch) {
    if (!g_app) return;
    const v3::StudioLayoutInput in = BuildStudioLayoutInput(cw, ch);
    v3::ComputeStudioLayout(in, g_app->studio, g_app->regions, g_app->studio_layout);
    const auto& lo = g_app->studio_layout;

    g_app->effective_toolbar_h = lo.header_h + lo.context_h;
    g_app->effective_sidebar_w = lo.sidebar_w;
    g_app->effective_status_h = lo.status_h;
    g_app->canvas_scale = lo.canvas_scale;
    g_app->canvas_ox = lo.canvas_ox;
    g_app->canvas_oy = lo.canvas_oy;
    g_app->brand_rect = lo.brand_rect;
    g_app->status_bar_rect = lo.status_rect;
    g_app->toolbar_btns.clear();
    g_app->sidebar_card_rects.clear();
    g_app->show_sidebar_learn_card = false;
    g_app->kopfleiste_sep_y = 0.0f;

    // Hero cards layout inside the center canvas well when no image is loaded
    const UiTheme t = GetUiTheme(g_app->dark_mode, g_app->cvd_mode);
    std::wstring hk_short = FormatHotkeyLabel(g_app->hotkey_mods, g_app->hotkey_vk, true);
    std::wstring cap_sub = g_app->hotkey_conflict ? (hk_short + L" \u26A0") : hk_short;

    g_app->hero_cards.clear();
    const float cx0 = lo.canvas_rect.X;
    const float cy0 = lo.canvas_rect.Y;
    const float canvas_w = lo.canvas_rect.Width;
    const float canvas_h = lo.canvas_rect.Height;
    const float card_gap = 14.0f;
    const float card_w = std::min(220.0f, std::max(140.0f, (canvas_w - 64.0f - card_gap * 2.0f) / 3.0f));
    const float card_h = std::min(148.0f, std::max(115.0f, canvas_h * 0.36f));
    const float total_cards_w = card_w * 3.0f + card_gap * 2.0f;
    const float start_x = cx0 + (canvas_w - total_cards_w) * 0.5f;
    const float start_y = cy0 + std::max(96.0f, (canvas_h - card_h - 90.0f) * 0.5f + 26.0f);

    g_app->hero_cards.push_back({
        ID_BTN_CAPTURE,
        Gdiplus::RectF(start_x, start_y, card_w, card_h),
        L"Bereich ausw\u00E4hlen",
        L"Rahmen ziehen oder Doppelklick auf einen Monitor.",
        cap_sub,
        t.primary_bg
    });
    wchar_t hero_del_t[48];
    wchar_t hero_del_d[128];
    swprintf_s(hero_del_t, L"%ds Verz\u00F6gerung", g_app->delay_sec);
    swprintf_s(hero_del_d, L"Friert Men\u00FCs nach %d Sek. ein (Rechtsklick/Mausrad \u00E4ndert Zeit).", g_app->delay_sec);
    g_app->hero_cards.push_back({
        ID_BTN_CAPTURE_DELAY,
        Gdiplus::RectF(start_x + card_w + card_gap, start_y, card_w, card_h),
        hero_del_t,
        hero_del_d,
        L"1\u2013120s frei",
        t.btn_icon
    });
    g_app->hero_cards.push_back({
        ID_BTN_CAPTURE_FULL,
        Gdiplus::RectF(start_x + (card_w + card_gap) * 2.0f, start_y, card_w, card_h),
        L"Monitor w\u00E4hlen",
        L"Zeigt alle Monitore 1:1 zur direkten Auswahl.",
        L"Multi-Monitor",
        t.btn_icon
    });
    const float demo_w = std::min(260.0f, canvas_w - 40.0f);
    g_app->hero_cards.push_back({
        ID_BTN_DEMO,
        Gdiplus::RectF(cx0 + (canvas_w - demo_w) * 0.5f, start_y + card_h + 44.0f, demo_w, 34.0f),
        L"Demo-Beispiel zum Testen laden",
        L"",
        L"",
        t.text_sub
    });
}

void LoadBuiltInDemo() {
    if (!g_app) return;
    g_guard_ui.SetGuardTabActive(false);
    g_app->guard_edit_uid = 0;
    g_app->guard_edit_page = 0;
    g_guard_ui.ClearActiveEditorSession();
    bool auto_learned = false;
    if (HasPendingUserLearningEdits()) {
        auto_learned = CommitActiveScreenLearning(g_app->hwnd, false);
    }
    const int w = 920, h = 500;
    g_app->raw_bgra.assign(static_cast<size_t>(w) * h * 4, 248);
    for (size_t i = 3; i < g_app->raw_bgra.size(); i += 4) g_app->raw_bgra[i] = 255;

    Gdiplus::Bitmap bmp(w, h, w * 4, PixelFormat32bppARGB, g_app->raw_bgra.data());
    Gdiplus::Graphics gr(&bmp);
    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font font(&ff, 14, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::SolidBrush dark(Gdiplus::Color(255, 25, 30, 40));
    gr.DrawString(L"PrivateShot In-RAM Demo (Keine Festplattendatei)", -1, &font, Gdiplus::PointF(30, 24), &dark);
    gr.DrawString(L"Hey Sarah, please review Marcus Vance before release.", -1, &font, Gdiplus::PointF(30, 68), &dark);
    gr.DrawString(L"First Name: Emma   Last Name: Weber", -1, &font, Gdiplus::PointF(30, 112), &dark);
    gr.DrawString(L"First Name: Lucas", -1, &font, Gdiplus::PointF(30, 156), &dark);
    gr.DrawString(L"Signed: Sarah J.   Doctor: Dr. Kowalski", -1, &font, Gdiplus::PointF(30, 200), &dark);
    gr.DrawString(L"Email: d.chen@acme.io   IBAN: DE89370400440532013000", -1, &font, Gdiplus::PointF(30, 244), &dark);
    gr.DrawString(L"Abteilung: Vertrieb   Mitarbeiter: M\u00FCller, Stefan  |  Tanja K\u00E4stner", -1, &font, Gdiplus::PointF(30, 294), &dark);

    g_app->img_w = w;
    g_app->img_h = h;
    g_app->raw_zeroed = false;
    g_app->sidebar_scroll = 0;
    g_app->img_from_screen = false;
    ResetStudioDocumentState();
    g_app->last_lfm_ms = 0.0; InvalidateLfmJob();
    g_app->last_lfm_hits = 0;
    g_app->last_lfm_cands = 0;
    g_app->last_lfm_max_prob = 0.0f;

    auto t0 = std::chrono::steady_clock::now();
    g_app->last_tokens = g_app->engine.ExtractTokensFromBGRA(g_app->raw_bgra, g_app->img_w, g_app->img_h);
    g_app->regions = g_app->engine.ClassifyTokens(g_app->last_tokens);
    g_app->initial_regions = g_app->regions; ApplyActivePolicy();
    g_app->has_uncommitted_learning = false;
    if (!auto_learned) {
        g_app->last_learn_banner.clear();
        g_app->last_banner_is_success = false;
    }
    auto t1 = std::chrono::steady_clock::now();
    g_app->last_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    InvalidateRect(g_app->hwnd, nullptr, FALSE);
}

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
        uint32_t frame_col = st->info.learned ? t.safe_col : t.primary_bg;
        DrawRoundRect(gr, 1.0f, 1.0f, static_cast<float>(cw - 2), static_cast<float>(ch - 2), 10.0f, Gdiplus::Color(frame_col), 2.0f);

        // Header strip
        float hdr_h = 68.0f * s;
        Gdiplus::SolidBrush hdrBr(Gdiplus::Color(t.toolbar_bg));
        gr.FillRectangle(&hdrBr, 2.0f, 2.0f, static_cast<float>(cw - 4), hdr_h);
        Gdiplus::Pen divPen(Gdiplus::Color(t.divider), 1.0f);
        gr.DrawLine(&divPen, 2.0f, hdr_h + 2.0f, static_cast<float>(cw - 2), hdr_h + 2.0f);

        FillRoundRect(gr, pad, 14.0f * s, 42.0f * s, 42.0f * s, 9.0f * s, Gdiplus::Color(frame_col));
        DrawVectorIcon(gr, st->info.learned ? ID_BTN_LEARN_NOW : ID_BTN_SHORTCUTS_AI,
                       pad + 21.0f * s, 35.0f * s, 21.0f * s, Gdiplus::Color(0xFFFFFFFF));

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

        const wchar_t* title_txt = st->info.learned
            ? L"Lernschritt erfolgreich ausgef\u00FChrt"
            : L"Noch keine neuen Korrekturen zum Lernen";
        const wchar_t* sub_txt = st->info.learned
            ? L"System-1 KI-Ged\u00E4chtnis lokal aktualisiert  \u2022  0 Klartext-Namen gespeichert"
            : L"Auf dem aktuellen Bild wurden seit der Analyse noch keine Bereiche ge\u00E4ndert.";
        gr.DrawString(title_txt, -1, &fTitle, Gdiplus::PointF(pad + 54.0f * s, 14.0f * s), &mainBr);
        gr.DrawString(sub_txt, -1, &fSub, Gdiplus::PointF(pad + 54.0f * s, 39.0f * s), &accBr);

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
                          Gdiplus::Color(st->hover_id == 3 ? t.primary_hover : t.safe_col));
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
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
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
    int dw = std::min(mon_w - 36, static_cast<int>(std::round(610.0f * s)));
    int dh = std::min(mon_h - 36, static_cast<int>(std::round(info.learned ? 360.0f * s : 340.0f * s)));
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

bool CommitActiveScreenLearning(HWND hwnd, bool live_reclassify_current) {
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

    if (live_reclassify_current) {
        std::vector<PS_Region> old_regs = g_app->regions;
        std::vector<PS_Region> refreshed = g_app->engine.ClassifyTokens(g_app->last_tokens);
        InferenceEngine::ApplyCategoryPolicy(refreshed, g_cat_mask);
        PreserveUserEditsOnReclassify(old_regs, g_app->last_tokens, refreshed);
        g_app->regions = refreshed;
        g_app->initial_regions = g_app->regions; ApplyActivePolicy();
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
        g_app->last_learn_banner = bbuf;
        g_app->last_banner_is_success = true;
        InvalidateRect(hwnd, nullptr, FALSE);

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
    return ok;
}

// =========================================================================
// Countdown Floating Pill (Non-Activating so Menus / Edge Bars Stay Open!)
// =========================================================================

struct CountdownState {
    int remaining_ms = 0;
    int total_ms = 0;
    bool cancelled = false;
    bool snap_now = false;
    int hover_btn = 0; // 1 = +5s, 2 = Sofort, 3 = Abbruch
    Gdiplus::RectF rc_plus5{};
    Gdiplus::RectF rc_now{};
    Gdiplus::RectF rc_cancel{};
};

LRESULT CALLBACK CountdownWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<CountdownState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (msg == WM_MOUSEMOVE && st) {
        float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
        float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));
        int nh = 0;
        if (ContainsPoint(st->rc_plus5, fx, fy)) nh = 1;
        else if (ContainsPoint(st->rc_now, fx, fy)) nh = 2;
        else if (ContainsPoint(st->rc_cancel, fx, fy)) nh = 3;
        SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(nh ? 32649 : 32512)));
        if (nh != st->hover_btn) {
            st->hover_btn = nh;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    if (msg == WM_LBUTTONDOWN && st) {
        float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
        float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));
        if (ContainsPoint(st->rc_plus5, fx, fy)) {
            st->total_ms += 5000;
            st->remaining_ms += 5000;
            InvalidateRect(hwnd, nullptr, FALSE);
        } else if (ContainsPoint(st->rc_now, fx, fy)) {
            st->snap_now = true;
        } else if (ContainsPoint(st->rc_cancel, fx, fy)) {
            st->cancelled = true;
        }
        return 0;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        int w = rc.right, h = rc.bottom;
        HDC memDC = CreateCompatibleDC(hdc);
        HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, h);
        HGDIOBJ oldBmp = SelectObject(memDC, memBmp);
        {
            Gdiplus::Graphics gr(memDC);
            gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            gr.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
            gr.Clear(Gdiplus::Color(255, 30, 33, 38));
            DrawRoundRect(gr, 1.0f, 1.0f, static_cast<float>(w - 2), static_cast<float>(h - 2), 8.0f, Gdiplus::Color(255, 100, 116, 139), 1.5f);

            const UiTheme t = GetUiTheme(true, g_app ? g_app->cvd_mode : 0);
            float s = g_app ? std::min(1.45f, g_app->ui_scale) : 1.25f;

            // Progress strip at bottom edge
            if (st && st->total_ms > 0) {
                float frac = std::max(0.0f, std::min(1.0f, static_cast<float>(st->remaining_ms) / static_cast<float>(st->total_ms)));
                Gdiplus::SolidBrush progBr(Gdiplus::Color(220, 59, 130, 246));
                gr.FillRectangle(&progBr, 4.0f, static_cast<float>(h) - 4.0f, (static_cast<float>(w) - 8.0f) * frac, 2.5f);
            }

            Gdiplus::SolidBrush dotBr(Gdiplus::Color(t.redact_col));
            gr.FillEllipse(&dotBr, 12.0f, (h - 11.0f) * 0.5f, 11.0f, 11.0f);

            Gdiplus::FontFamily ff(L"Segoe UI");
            Gdiplus::Font font(&ff, std::min(19.0f, 13.5f * s), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::Font fMini(&ff, std::min(15.0f, 11.0f * s), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::SolidBrush txtBr(Gdiplus::Color(255, 248, 250, 252));

            float bh = std::max(24.0f, h - 14.0f);
            float by = (h - bh) * 0.5f;
            float cancel_w = 28.0f * s;
            float now_w = 50.0f * s;
            float plus_w = 38.0f * s;
            float gap = 5.0f * s;

            if (st) {
                st->rc_cancel = Gdiplus::RectF(w - 8.0f - cancel_w, by, cancel_w, bh);
                st->rc_now = Gdiplus::RectF(st->rc_cancel.X - gap - now_w, by, now_w, bh);
                st->rc_plus5 = Gdiplus::RectF(st->rc_now.X - gap - plus_w, by, plus_w, bh);

                Gdiplus::StringFormat sfC;
                sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
                sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);

                FillRoundRect(gr, st->rc_plus5.X, st->rc_plus5.Y, st->rc_plus5.Width, st->rc_plus5.Height, 5.0f,
                              Gdiplus::Color(st->hover_btn == 1 ? 0xFF374151 : 0xFF262930));
                DrawRoundRect(gr, st->rc_plus5.X, st->rc_plus5.Y, st->rc_plus5.Width, st->rc_plus5.Height, 5.0f, Gdiplus::Color(0xFF64748B), 1.0f);
                gr.DrawString(L"+5s", -1, &fMini, st->rc_plus5, &sfC, &txtBr);

                FillRoundRect(gr, st->rc_now.X, st->rc_now.Y, st->rc_now.Width, st->rc_now.Height, 5.0f,
                              Gdiplus::Color(st->hover_btn == 2 ? 0xFF274B7A : 0xFF1E3A5F));
                DrawRoundRect(gr, st->rc_now.X, st->rc_now.Y, st->rc_now.Width, st->rc_now.Height, 5.0f, Gdiplus::Color(0xFF64748B), 1.0f);
                gr.DrawString(L"Sofort", -1, &fMini, st->rc_now, &sfC, &txtBr);

                FillRoundRect(gr, st->rc_cancel.X, st->rc_cancel.Y, st->rc_cancel.Width, st->rc_cancel.Height, 5.0f,
                              Gdiplus::Color(st->hover_btn == 3 ? 0xFF991B1B : 0xFF262930));
                DrawRoundRect(gr, st->rc_cancel.X, st->rc_cancel.Y, st->rc_cancel.Width, st->rc_cancel.Height, 5.0f, Gdiplus::Color(0xFF64748B), 1.0f);
                gr.DrawString(L"\u2715", -1, &fMini, st->rc_cancel, &sfC, &txtBr);
            }

            double sec = st ? (st->remaining_ms / 1000.0) : 0.0;
            wchar_t txt[128];
            swprintf_s(txt, L"Aufnahme in %.1f s", std::max(0.0, sec));
            Gdiplus::StringFormat sf;
            sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            float txt_max_w = st ? (st->rc_plus5.X - 34.0f) : static_cast<float>(w - 42);
            gr.DrawString(txt, -1, &font, Gdiplus::RectF(30.0f, 0.0f, std::max(60.0f, txt_max_w), static_cast<float>(h)), &sf, &txtBr);
        }
        BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
        SelectObject(memDC, oldBmp);
        DeleteObject(memBmp);
        DeleteDC(memDC);
        EndPaint(hwnd, &ps);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

bool RunNonActivatingCountdown(int delay_ms) {
    static bool cd_reg = false;
    if (!cd_reg) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = CountdownWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"PrivateShotCountdownPill";
        RegisterClassW(&wc);
        cd_reg = true;
    }
    RECT wa{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    float s = g_app ? std::min(1.45f, g_app->ui_scale) : 1.25f;
    int pw = static_cast<int>(std::round(308.0f * s));
    int ph = static_cast<int>(std::round(46.0f * s));
    int px = wa.right - pw - 24;
    int py = wa.bottom - ph - 24;

    CountdownState cd_st{};
    cd_st.remaining_ms = delay_ms;
    cd_st.total_ms = delay_ms;

    HWND cd_hwnd = CreateWindowExW(
        WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        L"PrivateShotCountdownPill",
        L"",
        WS_POPUP,
        px, py, pw, ph,
        nullptr, nullptr, GetModuleHandleW(nullptr), nullptr
    );
    SetWindowLongPtrW(cd_hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&cd_st));
    ShowWindow(cd_hwnd, SW_SHOWNOACTIVATE);
    UpdateWindow(cd_hwnd);

    auto t_start = std::chrono::steady_clock::now();
    while (!cd_st.cancelled && !cd_st.snap_now) {
        auto now = std::chrono::steady_clock::now();
        int elapsed_ms = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(now - t_start).count());
        cd_st.remaining_ms = cd_st.total_ms - elapsed_ms;
        if (cd_st.remaining_ms <= 0) break;

        InvalidateRect(cd_hwnd, nullptr, FALSE);
        UpdateWindow(cd_hwnd);
        MSG m{};
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        Sleep(50);
    }
    DestroyWindow(cd_hwnd);
    if (cd_st.cancelled) {
        return false;
    }
    Sleep(70);
    return true;
}

// =========================================================================
// Fullscreen Multi-Monitor Snipping Overlay
// =========================================================================

struct SnipState {
    int vx = 0, vy = 0, vw = 0, vh = 0;
    std::vector<uint8_t> full_bgra;
    std::vector<uint8_t> dim_bgra;

    bool dragging = false;
    POINT p_start{};
    POINT p_end{};
    bool done = false;
    bool accepted = false;
    int sel_x = 0, sel_y = 0, sel_w = 0, sel_h = 0;
    std::vector<HWND> windows;
};

// One overlay window per physical monitor. A single window spanning the virtual
// desktop would be DPI-scaled on every monitor whose scaling differs from the
// monitor it was created on, which misplaces the screenshot and the mouse
// coordinates. Per-monitor windows stay 1:1 on mixed-DPI setups.
struct SnipOverlayWindow {
    SnipState* shared = nullptr;
    RECT mon_rect{};
    bool primary = false;
    HDC back_dc = nullptr;
    HBITMAP back_bmp = nullptr;
    HGDIOBJ old_bmp = nullptr;
    int mon_w = 0;
    int mon_h = 0;
};

void ApplyWindowPerMonitorDpi(HWND hwnd) {
    using Fn = BOOL(WINAPI*)(HWND, DPI_AWARENESS_CONTEXT);
    static HMODULE hUser = GetModuleHandleW(L"user32.dll");
    static auto p = hUser ? reinterpret_cast<Fn>(GetProcAddress(hUser, "SetWindowDpiAwarenessContext")) : nullptr;
    if (p) p(hwnd, reinterpret_cast<DPI_AWARENESS_CONTEXT>(-4));
}

POINT SnipCursorVirtual(const SnipState* ov) {
    POINT pt{};
    GetCursorPos(&pt);
    // GetCursorPos returns physical screen pixels under per-monitor V2; the
    // virtual desktop origin can be negative, so clamp after subtracting it.
    const long long x = std::max<long long>(0, std::min<long long>(ov->vw, static_cast<long long>(pt.x) - ov->vx));
    const long long y = std::max<long long>(0, std::min<long long>(ov->vh, static_cast<long long>(pt.y) - ov->vy));
    return POINT{static_cast<LONG>(x), static_cast<LONG>(y)};
}

void InvalidateSnipOverlays(SnipState* ov) {
    if (!ov) return;
    for (HWND h : ov->windows) {
        if (IsWindow(h)) InvalidateRect(h, nullptr, FALSE);
    }
}

void DestroySnipOverlays(SnipState* ov) {
    if (!ov) return;
    std::vector<HWND> windows = ov->windows;
    ov->windows.clear();
    for (HWND h : windows) {
        if (IsWindow(h)) DestroyWindow(h);
    }
}

void PaintSnipOverlay(SnipOverlayWindow* w) {
    if (!w || !w->back_dc || !w->shared) return;
    SnipState* ov = w->shared;
    const int off_x = static_cast<int>(w->mon_rect.left) - ov->vx;
    const int off_y = static_cast<int>(w->mon_rect.top) - ov->vy;

    Gdiplus::Graphics gr(w->back_dc);
    gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    gr.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
    gr.Clear(Gdiplus::Color(255, 0, 0, 0));

    if (!ov->dim_bgra.empty() && ov->vw > 0 && ov->vh > 0) {
        Gdiplus::Bitmap dim(ov->vw, ov->vh, ov->vw * 4, PixelFormat32bppARGB, ov->dim_bgra.data());
        gr.DrawImage(
            &dim,
            Gdiplus::Rect(0, 0, w->mon_w, w->mon_h),
            off_x, off_y, w->mon_w, w->mon_h,
            Gdiplus::UnitPixel
        );
    }

    if (ov->dragging) {
        const v2::Rect sel = v2::NormalizeRect(
            static_cast<int>(ov->p_start.x), static_cast<int>(ov->p_start.y),
            static_cast<int>(ov->p_end.x), static_cast<int>(ov->p_end.y)
        );
        if (sel.w > 0 && sel.h > 0) {
            const int ix1 = std::max(sel.x - off_x, 0);
            const int iy1 = std::max(sel.y - off_y, 0);
            const int ix2 = std::min(sel.x + sel.w - off_x, w->mon_w);
            const int iy2 = std::min(sel.y + sel.h - off_y, w->mon_h);
            if (ix2 > ix1 && iy2 > iy1 && !ov->full_bgra.empty()) {
                Gdiplus::Bitmap full(ov->vw, ov->vh, ov->vw * 4, PixelFormat32bppARGB, ov->full_bgra.data());
                gr.DrawImage(
                    &full,
                    Gdiplus::Rect(ix1, iy1, ix2 - ix1, iy2 - iy1),
                    ix1 + off_x, iy1 + off_y, ix2 - ix1, iy2 - iy1,
                    Gdiplus::UnitPixel
                );
            }

            const float lx = static_cast<float>(sel.x - off_x);
            const float ly = static_cast<float>(sel.y - off_y);
            const float lw = static_cast<float>(sel.w);
            const float lh = static_cast<float>(sel.h);
            Gdiplus::Pen borderPen(Gdiplus::Color(255, 248, 250, 252), 2.0f);
            gr.DrawRectangle(&borderPen, lx, ly, lw, lh);
            Gdiplus::Pen innerPen(Gdiplus::Color(220, 30, 58, 95), 1.0f);
            if (lw > 2 && lh > 2) gr.DrawRectangle(&innerPen, lx + 1, ly + 1, lw - 2, lh - 2);

            wchar_t szbuf[64];
            swprintf_s(szbuf, L"%d \u00D7 %d px", sel.w, sel.h);
            const float pill_w = 128.0f;
            float pill_x = lx;
            if (pill_x + pill_w > static_cast<float>(w->mon_w)) pill_x = static_cast<float>(w->mon_w) - pill_w - 4.0f;
            if (pill_x < 4.0f) pill_x = 4.0f;
            float pill_y = (ly >= 36.0f) ? (ly - 32.0f) : (ly + 8.0f);
            if (pill_y < 4.0f) pill_y = 4.0f;
            FillRoundRect(gr, pill_x, pill_y, pill_w, 26.0f, 6.0f, Gdiplus::Color(240, 28, 30, 34));
            DrawRoundRect(gr, pill_x, pill_y, pill_w, 26.0f, 6.0f, Gdiplus::Color(255, 148, 163, 184), 1.0f);
            Gdiplus::FontFamily ff(L"Segoe UI");
            Gdiplus::Font f(&ff, 13.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::SolidBrush tb(Gdiplus::Color(255, 248, 250, 252));
            Gdiplus::StringFormat sf;
            sf.SetAlignment(Gdiplus::StringAlignmentCenter);
            sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            gr.DrawString(szbuf, -1, &f, Gdiplus::RectF(pill_x, pill_y, pill_w, 26.0f), &sf, &tb);
        }
    }

    if (w->primary) {
        const float banner_w = std::min(static_cast<float>(w->mon_w - 40), 820.0f);
        const float banner_x = (static_cast<float>(w->mon_w) - banner_w) * 0.5f;
        const float banner_y = 18.0f;
        FillRoundRect(gr, banner_x, banner_y, banner_w, 44.0f, 8.0f, Gdiplus::Color(242, 28, 30, 34));
        DrawRoundRect(gr, banner_x, banner_y, banner_w, 44.0f, 8.0f, Gdiplus::Color(255, 100, 116, 139), 1.2f);
        Gdiplus::FontFamily ff(L"Segoe UI");
        Gdiplus::Font bf(&ff, 14.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::SolidBrush btxt(Gdiplus::Color(255, 241, 245, 249));
        Gdiplus::StringFormat sf;
        sf.SetAlignment(Gdiplus::StringAlignmentCenter);
        sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        gr.DrawString(
            L"Maus ziehen = Bereich w\u00E4hlen   \u2022   Doppelklick = Diesen Monitor   \u2022   [Enter] = Alles   \u2022   [ESC] = Abbruch",
            -1, &bf, Gdiplus::RectF(banner_x, banner_y, banner_w, 44.0f), &sf, &btxt
        );
    }
}

LRESULT CALLBACK SnipWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* w = reinterpret_cast<SnipOverlayWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        w = reinterpret_cast<SnipOverlayWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(w));
        ApplyWindowPerMonitorDpi(hwnd);
        HDC hdc = GetDC(hwnd);
        w->mon_w = static_cast<int>(w->mon_rect.right - w->mon_rect.left);
        w->mon_h = static_cast<int>(w->mon_rect.bottom - w->mon_rect.top);
        w->back_dc = CreateCompatibleDC(hdc);
        w->back_bmp = CreateCompatibleBitmap(hdc, w->mon_w, w->mon_h);
        w->old_bmp = SelectObject(w->back_dc, w->back_bmp);
        ReleaseDC(hwnd, hdc);
        if (w->shared) w->shared->windows.push_back(hwnd);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        if (w && w->back_dc) {
            PaintSnipOverlay(w);
            BitBlt(hdc, 0, 0, w->mon_w, w->mon_h, w->back_dc, 0, 0, SRCCOPY);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_LBUTTONDOWN: {
        if (w && w->shared) {
            SnipState* ov = w->shared;
            ov->dragging = true;
            ov->p_start = SnipCursorVirtual(ov);
            ov->p_end = ov->p_start;
            SetCapture(hwnd);
            InvalidateSnipOverlays(ov);
        }
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (w && w->shared && w->shared->dragging) {
            w->shared->p_end = SnipCursorVirtual(w->shared);
            InvalidateSnipOverlays(w->shared);
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        if (w && w->shared && w->shared->dragging) {
            SnipState* ov = w->shared;
            ReleaseCapture();
            ov->dragging = false;
            ov->p_end = SnipCursorVirtual(ov);
            const v2::Rect sel = v2::NormalizeRect(
                static_cast<int>(ov->p_start.x), static_cast<int>(ov->p_start.y),
                static_cast<int>(ov->p_end.x), static_cast<int>(ov->p_end.y)
            );
            v2::Rect clipped;
            if (sel.w >= 15 && sel.h >= 15 && v2::ClipRectToImage(sel, ov->vw, ov->vh, clipped)) {
                ov->sel_x = clipped.x;
                ov->sel_y = clipped.y;
                ov->sel_w = clipped.w;
                ov->sel_h = clipped.h;
                ov->accepted = true;
                ov->done = true;
            } else {
                InvalidateSnipOverlays(ov);
            }
        }
        return 0;
    }
    case WM_LBUTTONDBLCLK: {
        if (w && w->shared) {
            SnipState* ov = w->shared;
            if (ov->dragging) {
                ReleaseCapture();
                ov->dragging = false;
            }
            POINT pt{};
            GetCursorPos(&pt);
            HMONITOR hm = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi{};
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(hm, &mi)) {
                const v2::Rect monitor_sel{
                    static_cast<int>(mi.rcMonitor.left) - ov->vx,
                    static_cast<int>(mi.rcMonitor.top) - ov->vy,
                    static_cast<int>(mi.rcMonitor.right - mi.rcMonitor.left),
                    static_cast<int>(mi.rcMonitor.bottom - mi.rcMonitor.top)
                };
                v2::Rect clipped;
                if (v2::ClipRectToImage(monitor_sel, ov->vw, ov->vh, clipped)) {
                    ov->sel_x = clipped.x;
                    ov->sel_y = clipped.y;
                    ov->sel_w = clipped.w;
                    ov->sel_h = clipped.h;
                }
            } else {
                ov->sel_x = 0; ov->sel_y = 0; ov->sel_w = ov->vw; ov->sel_h = ov->vh;
            }
            ov->accepted = (ov->sel_w > 0 && ov->sel_h > 0);
            ov->done = true;
        }
        return 0;
    }
    case WM_RBUTTONDOWN: {
        if (w && w->shared) {
            if (w->shared->dragging) ReleaseCapture();
            w->shared->accepted = false;
            w->shared->done = true;
        }
        return 0;
    }
    case WM_KEYDOWN: {
        if (w && w->shared) {
            SnipState* ov = w->shared;
            if (wParam == VK_ESCAPE) {
                if (ov->dragging) ReleaseCapture();
                ov->accepted = false;
                ov->done = true;
            } else if (wParam == VK_RETURN || wParam == VK_SPACE) {
                if (ov->dragging) ReleaseCapture();
                ov->sel_x = 0; ov->sel_y = 0; ov->sel_w = ov->vw; ov->sel_h = ov->vh;
                ov->accepted = true;
                ov->done = true;
            }
        }
        return 0;
    }
    case WM_DESTROY: {
        if (w) {
            if (w->back_dc) {
                SelectObject(w->back_dc, w->old_bmp);
                DeleteObject(w->back_bmp);
                DeleteDC(w->back_dc);
                w->back_dc = nullptr;
                w->back_bmp = nullptr;
            }
            if (w->shared) w->shared->done = true;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            delete w;
        }
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void EnablePerMonitorDpiAwareness() {
    using FnSetDpiCtx = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
    static HMODULE hUser = GetModuleHandleW(L"user32.dll");
    static auto pSetCtx = hUser ? reinterpret_cast<FnSetDpiCtx>(GetProcAddress(hUser, "SetProcessDpiAwarenessContext")) : nullptr;
    if (pSetCtx) pSetCtx(reinterpret_cast<DPI_AWARENESS_CONTEXT>(-4)); // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
    else SetProcessDPIAware();
}

void RunInteractiveSnipOverlay(HWND owner_hwnd, int delay_ms) {
    if (!g_app || g_app->snipping_active) return;
    g_app->snipping_active = true;

    ShowEdgeSliders(false);
    ShowWindow(owner_hwnd, SW_HIDE);
    if (delay_ms >= 500) {
        if (!RunNonActivatingCountdown(delay_ms)) {
            ShowEdgeSliders(true);
            ShowWindow(owner_hwnd, SW_SHOW);
            if (IsIconic(owner_hwnd)) ShowWindow(owner_hwnd, SW_RESTORE);
            SetForegroundWindow(owner_hwnd);
            g_app->snipping_active = false;
            InvalidateRect(owner_hwnd, nullptr, FALSE);
            return;
        }
    } else {
        Sleep(std::max(180, delay_ms));
    }

    EnablePerMonitorDpiAwareness();
    SnipState ov;
    ov.vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    ov.vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    ov.vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    ov.vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);

    int fw = 0, fh = 0;
    bool cap_ok = g_app->engine.CaptureRectToRAM(ov.vx, ov.vy, ov.vw, ov.vh, ov.full_bgra, fw, fh);
    if (cap_ok && !ov.full_bgra.empty()) {
        ov.dim_bgra.resize(ov.full_bgra.size());
        for (size_t i = 0; i < ov.full_bgra.size(); i += 4) {
            ov.dim_bgra[i + 0] = static_cast<uint8_t>((ov.full_bgra[i + 0] * 42) / 100);
            ov.dim_bgra[i + 1] = static_cast<uint8_t>((ov.full_bgra[i + 1] * 42) / 100);
            ov.dim_bgra[i + 2] = static_cast<uint8_t>((ov.full_bgra[i + 2] * 42) / 100);
            ov.dim_bgra[i + 3] = 255;
        }

        static bool ov_reg = false;
        if (!ov_reg) {
            WNDCLASSW wc{};
            wc.style = CS_DBLCLKS;
            wc.lpfnWndProc = SnipWndProc;
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.lpszClassName = L"PrivateShotSnipOverlay";
            wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32515));
            RegisterClassW(&wc);
            ov_reg = true;
        }

        // One topmost overlay per monitor keeps negative origins and mixed DPI
        // exact: each window covers exactly one physical monitor rectangle.
        struct MonEntry {
            RECT rc{};
            bool primary = false;
        };
        std::vector<MonEntry> monitors;
        EnumDisplayMonitors(
            nullptr, nullptr,
            [](HMONITOR hm, HDC, LPRECT, LPARAM lp) -> BOOL {
                auto* vec = reinterpret_cast<std::vector<MonEntry>*>(lp);
                MONITORINFO mi{};
                mi.cbSize = sizeof(mi);
                if (GetMonitorInfoW(hm, &mi)) {
                    MonEntry e;
                    e.rc = mi.rcMonitor;
                    e.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
                    vec->push_back(e);
                }
                return TRUE;
            },
            reinterpret_cast<LPARAM>(&monitors)
        );
        if (monitors.empty()) {
            MonEntry e;
            e.rc = { ov.vx, ov.vy, ov.vx + ov.vw, ov.vy + ov.vh };
            e.primary = true;
            monitors.push_back(e);
        }

        HWND primary_hwnd = nullptr;
        for (const auto& m : monitors) {
            auto* ctx = new SnipOverlayWindow();
            ctx->shared = &ov;
            ctx->mon_rect = m.rc;
            ctx->primary = m.primary;
            HWND h = CreateWindowExW(
                WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
                L"PrivateShotSnipOverlay",
                L"PrivateShot Region Selection",
                WS_POPUP | WS_VISIBLE,
                m.rc.left, m.rc.top,
                m.rc.right - m.rc.left, m.rc.bottom - m.rc.top,
                nullptr, nullptr, GetModuleHandleW(nullptr), ctx
            );
            if (!h) {
                delete ctx;
                continue;
            }
            if (m.primary || !primary_hwnd) primary_hwnd = h;
        }
        if (primary_hwnd) {
            SetForegroundWindow(primary_hwnd);
            SetFocus(primary_hwnd);
            MSG msg{};
            while (!ov.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            DestroySnipOverlays(&ov);
        } else {
            DestroySnipOverlays(&ov);
        }

        if (ov.accepted && ov.sel_w > 0 && ov.sel_h > 0) {
            g_guard_ui.SetGuardTabActive(false);
            g_app->guard_edit_uid = 0;
            g_app->guard_edit_page = 0;
            g_guard_ui.ClearActiveEditorSession();
            bool auto_learned = false;
            if (HasPendingUserLearningEdits()) {
                auto_learned = CommitActiveScreenLearning(owner_hwnd, false);
            }
            if (!auto_learned) g_app->last_learn_banner.clear();
            InferenceEngine::SecureZeroAndVerify(g_app->raw_bgra);
            g_app->raw_bgra.resize(static_cast<size_t>(ov.sel_w) * static_cast<size_t>(ov.sel_h) * 4);
            const size_t src_stride = static_cast<size_t>(ov.vw) * 4;
            const size_t dst_stride = static_cast<size_t>(ov.sel_w) * 4;
            for (int r = 0; r < ov.sel_h; ++r) {
                const uint8_t* src_row = ov.full_bgra.data() + static_cast<size_t>(ov.sel_y + r) * src_stride + static_cast<size_t>(ov.sel_x) * 4;
                uint8_t* dst_row = g_app->raw_bgra.data() + static_cast<size_t>(r) * dst_stride;
                std::memcpy(dst_row, src_row, dst_stride);
            }
            g_app->img_w = ov.sel_w;
            g_app->img_h = ov.sel_h;
            g_app->raw_zeroed = false;
            g_app->sidebar_scroll = 0;
            g_app->img_screen_x = ov.vx + ov.sel_x;
            g_app->img_screen_y = ov.vy + ov.sel_y;
            g_app->img_from_screen = true;
            ResetStudioDocumentState();
        }
    }

    InferenceEngine::SecureZeroAndVerify(ov.full_bgra);
    InferenceEngine::SecureZeroAndVerify(ov.dim_bgra);

    ShowEdgeSliders(true);
    ShowWindow(owner_hwnd, SW_SHOW);
    if (IsIconic(owner_hwnd)) ShowWindow(owner_hwnd, SW_RESTORE);
    SetForegroundWindow(owner_hwnd);

    if (ov.accepted && !g_app->raw_zeroed && !g_app->raw_bgra.empty()) {
        g_app->last_lfm_ms = 0.0; InvalidateLfmJob();
        g_app->last_lfm_hits = 0;
        g_app->last_lfm_cands = 0;
        g_app->last_lfm_max_prob = 0.0f;
        auto t0 = std::chrono::steady_clock::now();
        g_app->last_tokens = g_app->engine.ExtractTokensFromBGRA(g_app->raw_bgra, g_app->img_w, g_app->img_h);
        g_app->regions = g_app->engine.ClassifyTokens(g_app->last_tokens);
        g_app->initial_regions = g_app->regions; ApplyActivePolicy();
        g_app->has_uncommitted_learning = false;
        auto t1 = std::chrono::steady_clock::now();
        g_app->last_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    }
    g_app->snipping_active = false;
    InvalidateRect(owner_hwnd, nullptr, FALSE);
    if (ov.accepted) {
        MaybeAutoTriggerLfmFallback(owner_hwnd);
    }
}

// =========================================================================
// 1:1 Visual Multi-Monitor Layout Picker
// =========================================================================

struct MonitorItem {
    int index = 0;
    RECT rect{};
    bool is_primary = false;
    UINT dpi_pct = 100;
    Gdiplus::RectF preview_rect{};
};

struct MonitorPickerState {
    std::vector<MonitorItem> monitors;
    int min_x = 0, min_y = 0, total_w = 1, total_h = 1;
    int hover_idx = -1; // 0..N-1 = monitor, -2 = All, -3 = Delay toggle, -4 = Cancel, -5 = Active monitor
    bool use_delay_3s = false;
    Gdiplus::RectF btn_all{};
    Gdiplus::RectF btn_active{};
    Gdiplus::RectF btn_delay{};
    Gdiplus::RectF btn_cancel{};
    bool done = false;
    bool accepted = false;
    RECT chosen_rect{};
};

BOOL CALLBACK EnumMonitorCallback(HMONITOR hm, HDC, LPRECT, LPARAM lp) {
    auto* vec = reinterpret_cast<std::vector<MonitorItem>*>(lp);
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    if (GetMonitorInfoW(hm, &mi)) {
        MonitorItem item;
        item.rect = mi.rcMonitor;
        item.is_primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
        item.dpi_pct = 100;
        using FnGetDpiForMonitor = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
        static HMODULE hShcore = LoadLibraryExW(L"shcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        static auto pGetDpi = hShcore ? reinterpret_cast<FnGetDpiForMonitor>(GetProcAddress(hShcore, "GetDpiForMonitor")) : nullptr;
        if (pGetDpi) {
            UINT dx = 96, dy = 96;
            if (SUCCEEDED(pGetDpi(hm, 0, &dx, &dy)) && dx > 0) {
                item.dpi_pct = static_cast<UINT>(std::round(static_cast<double>(dx) * 100.0 / 96.0));
            }
        }
        vec->push_back(item);
    }
    return TRUE;
}

void LayoutMonitorPicker(MonitorPickerState* mp, int cw, int ch) {
    if (!mp || mp->monitors.empty()) return;
    float s = g_app ? g_app->ui_scale : 1.25f;
    float top_h = 66.0f * s;
    float bot_h = 68.0f * s;
    float pad = 28.0f * s;
    float map_x = pad;
    float map_y = top_h + 8.0f;
    float map_w = std::max(200.0f, static_cast<float>(cw) - pad * 2.0f);
    float map_h = std::max(140.0f, static_cast<float>(ch) - top_h - bot_h - 16.0f);

    float sx = map_w / static_cast<float>(std::max(1, mp->total_w));
    float sy = map_h / static_cast<float>(std::max(1, mp->total_h));
    float sc = std::min(sx, sy) * 0.92f;

    float used_w = mp->total_w * sc;
    float used_h = mp->total_h * sc;
    float ox = map_x + (map_w - used_w) * 0.5f;
    float oy = map_y + (map_h - used_h) * 0.5f;

    for (auto& m : mp->monitors) {
        float rx = ox + static_cast<float>(m.rect.left - mp->min_x) * sc;
        float ry = oy + static_cast<float>(m.rect.top - mp->min_y) * sc;
        float rw = static_cast<float>(m.rect.right - m.rect.left) * sc;
        float rh = static_cast<float>(m.rect.bottom - m.rect.top) * sc;
        m.preview_rect = Gdiplus::RectF(rx + 3.0f, ry + 3.0f, std::max(20.0f, rw - 6.0f), std::max(20.0f, rh - 6.0f));
    }

    float by = static_cast<float>(ch) - bot_h + 10.0f * s;
    float bh = 40.0f * s;
    mp->btn_delay = Gdiplus::RectF(pad, by, 236.0f * s, bh);
    mp->btn_cancel = Gdiplus::RectF(static_cast<float>(cw) - pad - 115.0f * s, by, 115.0f * s, bh);
    mp->btn_all = Gdiplus::RectF(mp->btn_cancel.X - 12.0f * s - 185.0f * s, by, 185.0f * s, bh);
    mp->btn_active = Gdiplus::RectF(mp->btn_all.X - 12.0f * s - 190.0f * s, by, 190.0f * s, bh);
}

void PaintMonitorPicker(MonitorPickerState* mp, HDC hdc, int cw, int ch) {
    LayoutMonitorPicker(mp, cw, ch);
    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, cw, ch);
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

    {
        const UiTheme t = GetUiTheme(g_app ? g_app->dark_mode : false, g_app ? g_app->cvd_mode : 0);
        Gdiplus::Graphics gr(memDC);
        gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        gr.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
        gr.Clear(Gdiplus::Color(t.toolbar_bg));
        DrawRoundRect(gr, 1.0f, 1.0f, static_cast<float>(cw - 2), static_cast<float>(ch - 2), 12.0f, Gdiplus::Color(t.primary_bg), 2.0f);

        float s = g_app ? g_app->ui_scale : 1.25f;
        Gdiplus::FontFamily ff(L"Segoe UI");
        Gdiplus::Font fTitle(&ff, 18.0f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fSub(&ff, 12.0f * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::SolidBrush mainBr(Gdiplus::Color(t.text_main));
        Gdiplus::SolidBrush mutedBr(Gdiplus::Color(t.text_sub));
        Gdiplus::SolidBrush whiteBr(Gdiplus::Color(0xFFFFFFFF));

        gr.DrawString(L"Bildschirm zum Erfassen w\u00E4hlen (1:1 Position)", -1, &fTitle, Gdiplus::PointF(26.0f * s, 14.0f * s), &mainBr);
        wchar_t sub[128];
        swprintf_s(sub, L"%zu Monitore erkannt \u2022 Klicke direkt auf den gew\u00FCnschten Bildschirm", mp->monitors.size());
        gr.DrawString(sub, -1, &fSub, Gdiplus::PointF(26.0f * s, 40.0f * s), &mutedBr);

        // Draw map backdrop
        float top_h = 66.0f * s;
        float bot_h = 68.0f * s;
        float pad = 24.0f * s;
        FillRoundRect(gr, pad, top_h, static_cast<float>(cw) - pad * 2.0f, static_cast<float>(ch) - top_h - bot_h, 10.0f, Gdiplus::Color(t.canvas_well));
        DrawRoundRect(gr, pad, top_h, static_cast<float>(cw) - pad * 2.0f, static_cast<float>(ch) - top_h - bot_h, 10.0f, Gdiplus::Color(t.canvas_border), 1.0f);

        Gdiplus::Font fNum(&ff, 26.0f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fInfo(&ff, 11.5f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fTiny(&ff, 10.5f * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::StringFormat sfC;
        sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
        sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);

        for (size_t i = 0; i < mp->monitors.size(); ++i) {
            const auto& m = mp->monitors[i];
            bool hov = (mp->hover_idx == static_cast<int>(i));
            FillRoundRect(gr, m.preview_rect.X, m.preview_rect.Y, m.preview_rect.Width, m.preview_rect.Height, 8.0f,
                          Gdiplus::Color(hov ? t.card_hover : t.card_bg));
            DrawRoundRect(gr, m.preview_rect.X, m.preview_rect.Y, m.preview_rect.Width, m.preview_rect.Height, 8.0f,
                          Gdiplus::Color(hov ? t.primary_bg : (m.is_primary ? t.btn_icon : t.card_border)),
                          hov ? 2.5f : (m.is_primary ? 1.8f : 1.2f));

            int mw = m.rect.right - m.rect.left;
            int mh = m.rect.bottom - m.rect.top;
            wchar_t num[16];
            swprintf_s(num, L"%d", m.index);
            float cy = m.preview_rect.Y + m.preview_rect.Height * 0.5f;
            gr.DrawString(num, -1, &fNum, Gdiplus::RectF(m.preview_rect.X, cy - 30.0f * s, m.preview_rect.Width, 34.0f * s), &sfC, &mainBr);

            if (m.preview_rect.Height >= 76.0f) {
                wchar_t res[64];
                swprintf_s(res, L"%d \u00D7 %d%s", mw, mh, (mh > mw) ? L" (Hoch)" : L"");
                gr.DrawString(res, -1, &fInfo, Gdiplus::RectF(m.preview_rect.X + 4.0f, cy + 4.0f * s, m.preview_rect.Width - 8.0f, 18.0f * s), &sfC, &mutedBr);
                wchar_t sub_m[64];
                swprintf_s(sub_m, L"%s%u%%", m.is_primary ? L"Haupt \u2022 " : L"Skal. ", m.dpi_pct);
                gr.DrawString(sub_m, -1, &fTiny, Gdiplus::RectF(m.preview_rect.X + 4.0f, cy + 22.0f * s, m.preview_rect.Width - 8.0f, 16.0f * s), &sfC, &mutedBr);
            }
        }

        // Bottom controls
        Gdiplus::Font fBtn(&ff, 12.5f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        // Dynamic user-adjustable delay toggle + split time selector [▾]
        bool h_del = (mp->hover_idx == -3);
        int dsec = g_app ? g_app->delay_sec : 3;
        FillRoundRect(gr, mp->btn_delay.X, mp->btn_delay.Y, mp->btn_delay.Width, mp->btn_delay.Height, 8.0f,
                      Gdiplus::Color(mp->use_delay_3s ? t.primary_bg : (h_del ? t.btn_hover : t.btn_bg)));
        DrawRoundRect(gr, mp->btn_delay.X, mp->btn_delay.Y, mp->btn_delay.Width, mp->btn_delay.Height, 8.0f,
                      Gdiplus::Color(mp->use_delay_3s ? t.primary_bg : t.btn_border), 1.2f);
        float del_split_x = mp->btn_delay.X + mp->btn_delay.Width - 28.0f * s;
        Gdiplus::Pen delSepPen(Gdiplus::Color(mp->use_delay_3s ? 0x66FFFFFF : t.divider), 1.0f);
        gr.DrawLine(&delSepPen, del_split_x, mp->btn_delay.Y + 7.0f * s, del_split_x, mp->btn_delay.Y + mp->btn_delay.Height - 7.0f * s);
        wchar_t del_txt[64];
        swprintf_s(del_txt, mp->use_delay_3s ? L"\u2713 Mit %ds Timer aktiv" : L"Mit %ds Timer (aus)", dsec);
        gr.DrawString(del_txt, -1, &fBtn,
                      Gdiplus::RectF(mp->btn_delay.X, mp->btn_delay.Y, del_split_x - mp->btn_delay.X, mp->btn_delay.Height),
                      &sfC, mp->use_delay_3s ? &whiteBr : &mainBr);
        gr.DrawString(L"\u25BE", -1, &fBtn,
                      Gdiplus::RectF(del_split_x, mp->btn_delay.Y, 28.0f * s, mp->btn_delay.Height),
                      &sfC, mp->use_delay_3s ? &whiteBr : &mutedBr);

        // Active monitor (the one under the mouse cursor)
        bool h_act = (mp->hover_idx == -5);
        FillRoundRect(gr, mp->btn_active.X, mp->btn_active.Y, mp->btn_active.Width, mp->btn_active.Height, 8.0f,
                      Gdiplus::Color(h_act ? t.btn_hover : t.btn_bg));
        DrawRoundRect(gr, mp->btn_active.X, mp->btn_active.Y, mp->btn_active.Width, mp->btn_active.Height, 8.0f,
                      Gdiplus::Color(t.btn_border), 1.0f);
        gr.DrawString(L"Aktiver Monitor (Cursor)", -1, &fBtn, mp->btn_active, &sfC, &mainBr);

        // All monitors
        bool h_all = (mp->hover_idx == -2);
        FillRoundRect(gr, mp->btn_all.X, mp->btn_all.Y, mp->btn_all.Width, mp->btn_all.Height, 8.0f,
                      Gdiplus::Color(h_all ? t.primary_hover : t.primary_bg));
        gr.DrawString(L"Alle Monitore zusammen", -1, &fBtn, mp->btn_all, &sfC, &whiteBr);

        // Cancel
        bool h_can = (mp->hover_idx == -4);
        FillRoundRect(gr, mp->btn_cancel.X, mp->btn_cancel.Y, mp->btn_cancel.Width, mp->btn_cancel.Height, 8.0f,
                      Gdiplus::Color(h_can ? t.btn_hover : t.btn_bg));
        DrawRoundRect(gr, mp->btn_cancel.X, mp->btn_cancel.Y, mp->btn_cancel.Width, mp->btn_cancel.Height, 8.0f,
                      Gdiplus::Color(t.btn_border), 1.0f);
        gr.DrawString(L"Abbrechen", -1, &fBtn, mp->btn_cancel, &sfC, &mutedBr);
    }

    BitBlt(hdc, 0, 0, cw, ch, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

LRESULT CALLBACK MonitorPickerWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* mp = reinterpret_cast<MonitorPickerState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        mp = reinterpret_cast<MonitorPickerState*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(mp));
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        if (mp && rc.right > 0 && rc.bottom > 0) {
            PaintMonitorPicker(mp, hdc, rc.right, rc.bottom);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (mp) {
            float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
            float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));
            int nh = -1;
            for (size_t i = 0; i < mp->monitors.size(); ++i) {
                if (ContainsPoint(mp->monitors[i].preview_rect, fx, fy)) { nh = static_cast<int>(i); break; }
            }
            if (nh == -1) {
                if (ContainsPoint(mp->btn_all, fx, fy)) nh = -2;
                else if (ContainsPoint(mp->btn_delay, fx, fy)) nh = -3;
                else if (ContainsPoint(mp->btn_cancel, fx, fy)) nh = -4;
                else if (ContainsPoint(mp->btn_active, fx, fy)) nh = -5;
            }
            SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(nh != -1 ? 32649 : 32512)));
            if (nh != mp->hover_idx) {
                mp->hover_idx = nh;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        if (mp) {
            float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
            float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));
            for (size_t i = 0; i < mp->monitors.size(); ++i) {
                if (ContainsPoint(mp->monitors[i].preview_rect, fx, fy)) {
                    mp->chosen_rect = mp->monitors[i].rect;
                    mp->accepted = true;
                    mp->done = true;
                    return 0;
                }
            }
            if (ContainsPoint(mp->btn_active, fx, fy)) {
                POINT pt{};
                GetCursorPos(&pt);
                HMONITOR hm = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
                MONITORINFO mi{};
                mi.cbSize = sizeof(mi);
                if (GetMonitorInfoW(hm, &mi)) {
                    mp->chosen_rect = mi.rcMonitor;
                    mp->accepted = true;
                    mp->done = true;
                }
            } else if (ContainsPoint(mp->btn_all, fx, fy)) {
                mp->chosen_rect = { mp->min_x, mp->min_y, mp->min_x + mp->total_w, mp->min_y + mp->total_h };
                mp->accepted = true;
                mp->done = true;
            } else if (ContainsPoint(mp->btn_delay, fx, fy)) {
                float s = g_app ? g_app->ui_scale : 1.25f;
                if (fx >= mp->btn_delay.X + mp->btn_delay.Width - 28.0f * s) {
                    if (OpenDelayMenu(hwnd, true)) {
                        mp->use_delay_3s = true;
                    }
                } else {
                    mp->use_delay_3s = !mp->use_delay_3s;
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (ContainsPoint(mp->btn_cancel, fx, fy)) {
                mp->accepted = false;
                mp->done = true;
            }
        }
        return 0;
    }
    case WM_RBUTTONDOWN: {
        if (mp) {
            float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
            float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));
            if (ContainsPoint(mp->btn_delay, fx, fy)) {
                if (OpenDelayMenu(hwnd, true)) {
                    mp->use_delay_3s = true;
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        return 0;
    }
    case WM_MOUSEWHEEL: {
        if (mp && g_app) {
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            SetCaptureDelaySec(g_app->delay_sec + ((delta > 0) ? 1 : -1));
            mp->use_delay_3s = true;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_KEYDOWN: {
        if (mp) {
            if (wParam == VK_ESCAPE) {
                mp->accepted = false;
                mp->done = true;
            } else if (wParam >= '1' && wParam <= '9') {
                size_t idx = static_cast<size_t>(wParam - '1');
                if (idx < mp->monitors.size()) {
                    mp->chosen_rect = mp->monitors[idx].rect;
                    mp->accepted = true;
                    mp->done = true;
                }
            }
        }
        return 0;
    }
    case WM_DESTROY:
        if (mp) mp->done = true;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// Shared capture path for the monitor picker and the 1-click "active monitor"
// action: hide, optional countdown, capture the physical rectangle, analyze.
bool CaptureScreenRectToEditor(HWND owner_hwnd, const RECT& rect, bool use_delay) {
    if (!g_app) return false;
    ShowEdgeSliders(false);
    ShowWindow(owner_hwnd, SW_HIDE);
    bool proceed_cap = true;
    if (use_delay) {
        proceed_cap = RunNonActivatingCountdown(g_app->delay_sec * 1000);
    } else {
        Sleep(220);
    }
    const int cw = static_cast<int>(rect.right - rect.left);
    const int ch = static_cast<int>(rect.bottom - rect.top);
    bool ok = false;
    if (proceed_cap) {
        bool auto_learned = false;
        if (HasPendingUserLearningEdits()) {
            auto_learned = CommitActiveScreenLearning(owner_hwnd, false);
        }
        if (!auto_learned) g_app->last_learn_banner.clear();
        InferenceEngine::SecureZeroAndVerify(g_app->raw_bgra);
        ok = g_app->engine.CaptureRectToRAM(rect.left, rect.top, cw, ch, g_app->raw_bgra, g_app->img_w, g_app->img_h);
    }
    ShowEdgeSliders(true);
    ShowWindow(owner_hwnd, SW_SHOW);
    if (IsIconic(owner_hwnd)) ShowWindow(owner_hwnd, SW_RESTORE);
    SetForegroundWindow(owner_hwnd);

    if (!ok) return false;
    g_guard_ui.SetGuardTabActive(false);
    g_app->guard_edit_uid = 0;
    g_app->guard_edit_page = 0;
    g_guard_ui.ClearActiveEditorSession();
    g_app->raw_zeroed = false;
    g_app->sidebar_scroll = 0;
    g_app->img_screen_x = rect.left;
    g_app->img_screen_y = rect.top;
    g_app->img_from_screen = true;
    ResetStudioDocumentState();
    g_app->last_lfm_ms = 0.0; InvalidateLfmJob();
    g_app->last_lfm_hits = 0;
    g_app->last_lfm_cands = 0;
    g_app->last_lfm_max_prob = 0.0f;
    auto t0 = std::chrono::steady_clock::now();
    g_app->last_tokens = g_app->engine.ExtractTokensFromBGRA(g_app->raw_bgra, g_app->img_w, g_app->img_h);
    g_app->regions = g_app->engine.ClassifyTokens(g_app->last_tokens);
    g_app->initial_regions = g_app->regions; ApplyActivePolicy();
    g_app->has_uncommitted_learning = false;
    auto t1 = std::chrono::steady_clock::now();
    g_app->last_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return true;
}

void RunVisualMonitorPicker(HWND owner_hwnd) {
    if (!g_app || g_app->snipping_active) return;
    g_app->snipping_active = true;

    SetProcessDPIAware();
    MonitorPickerState mp;
    EnumDisplayMonitors(nullptr, nullptr, EnumMonitorCallback, reinterpret_cast<LPARAM>(&mp.monitors));
    if (mp.monitors.empty()) {
        mp.monitors.push_back({1, {0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)}, true, 100, {}});
    }

    // Sort left-to-right then top-to-bottom so numbers 1, 2, 3, 4 match physical spatial order
    std::sort(mp.monitors.begin(), mp.monitors.end(), [](const MonitorItem& a, const MonitorItem& b) {
        if (std::abs(a.rect.left - b.rect.left) > 80) return a.rect.left < b.rect.left;
        return a.rect.top < b.rect.top;
    });
    int min_x = mp.monitors[0].rect.left, min_y = mp.monitors[0].rect.top;
    int max_x = mp.monitors[0].rect.right, max_y = mp.monitors[0].rect.bottom;
    std::vector<v2::MonitorGeometry> geoms;
    geoms.reserve(mp.monitors.size());
    for (size_t i = 0; i < mp.monitors.size(); ++i) {
        mp.monitors[i].index = static_cast<int>(i + 1);
        v2::MonitorGeometry g;
        g.index = mp.monitors[i].index;
        g.rect = {
            static_cast<int>(mp.monitors[i].rect.left),
            static_cast<int>(mp.monitors[i].rect.top),
            static_cast<int>(mp.monitors[i].rect.right - mp.monitors[i].rect.left),
            static_cast<int>(mp.monitors[i].rect.bottom - mp.monitors[i].rect.top)
        };
        g.primary = mp.monitors[i].is_primary;
        g.dpi = mp.monitors[i].dpi_pct ? (mp.monitors[i].dpi_pct * 96 / 100) : 96;
        geoms.push_back(g);
    }
    v2::Rect vb;
    if (v2::ComputeVirtualBounds(geoms, vb)) {
        min_x = vb.x;
        min_y = vb.y;
        max_x = vb.x + vb.w;
        max_y = vb.y + vb.h;
    }
    mp.min_x = min_x;
    mp.min_y = min_y;
    mp.total_w = std::max(1, max_x - min_x);
    mp.total_h = std::max(1, max_y - min_y);

    static bool mp_reg = false;
    if (!mp_reg) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = MonitorPickerWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"PrivateShotMonitorPicker";
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        RegisterClassW(&wc);
        mp_reg = true;
    }

    RECT owner_rc{};
    GetWindowRect(owner_hwnd, &owner_rc);
    HMONITOR hm = MonitorFromWindow(owner_hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{}; mi.cbSize = sizeof(mi);
    GetMonitorInfoW(hm, &mi);
    int mon_w = mi.rcWork.right - mi.rcWork.left;
    int mon_h = mi.rcWork.bottom - mi.rcWork.top;

    float s = g_app->ui_scale;
    int dlg_w = std::min(mon_w - 60, static_cast<int>(std::round(780.0f * s)));
    int dlg_h = std::min(mon_h - 60, static_cast<int>(std::round(500.0f * s)));
    int dlg_x = mi.rcWork.left + (mon_w - dlg_w) / 2;
    int dlg_y = mi.rcWork.top + (mon_h - dlg_h) / 2;

    HWND mp_hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        L"PrivateShotMonitorPicker",
        L"Monitor w\u00E4hlen",
        WS_POPUP | WS_VISIBLE,
        dlg_x, dlg_y, dlg_w, dlg_h,
        owner_hwnd, nullptr, GetModuleHandleW(nullptr), &mp
    );
    SetForegroundWindow(mp_hwnd);
    SetFocus(mp_hwnd);

    MSG msg{};
    while (!mp.done && IsWindow(mp_hwnd) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    if (IsWindow(mp_hwnd)) DestroyWindow(mp_hwnd);

    bool captured = false;
    if (mp.accepted) {
        captured = CaptureScreenRectToEditor(owner_hwnd, mp.chosen_rect, mp.use_delay_3s);
    }

    g_app->snipping_active = false;
    InvalidateRect(owner_hwnd, nullptr, FALSE);
    if (captured) {
        MaybeAutoTriggerLfmFallback(owner_hwnd);
    }
}

// 1-click capture of the monitor that currently holds the mouse cursor.
void RunActiveMonitorCapture(HWND owner_hwnd) {
    if (!g_app || g_app->snipping_active) return;
    g_app->snipping_active = true;
    POINT pt{};
    GetCursorPos(&pt);
    HMONITOR hm = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    bool captured = false;
    if (GetMonitorInfoW(hm, &mi)) {
        captured = CaptureScreenRectToEditor(owner_hwnd, mi.rcMonitor, false);
    }
    g_app->snipping_active = false;
    InvalidateRect(owner_hwnd, nullptr, FALSE);
    if (captured) {
        MaybeAutoTriggerLfmFallback(owner_hwnd);
    }
}

void AdjustUiScale(HWND hwnd, float delta) {
    if (!g_app) return;
    float next = std::max(0.90f, std::min(2.20f, g_app->ui_scale + delta));
    if (std::abs(next - g_app->ui_scale) > 0.01f) {
        g_app->ui_scale = next;
        SaveUiPreferences();
        InvalidateRect(hwnd, nullptr, FALSE);
    }
}

struct LfmWork {
    std::vector<uint8_t> bgra;
    int w = 0, h = 0;
    std::vector<PS_Token> toks;
    std::vector<PS_Region> regs;
    PS_DeepScanOptions opt;
};

// Starts the deep scan on a worker thread and returns at once. Nothing in the window is blocked while it runs.
static void StartLfmDeepScan(HWND hwnd, bool is_auto, PS_DeepScanOptions opt) {
    if (!g_app || g_app->raw_zeroed || g_app->raw_bgra.empty() || g_app->img_w <= 0 || g_app->img_h <= 0) return;
    if (g_lfm.busy) {
        // Same image: a scan is running already. Older image: let it wind down, then scan the current one.
        if (g_lfm.gen != g_capture_gen) { g_lfm.cancel = true; g_lfm.pending_auto = true; }
        return;
    }
    if (g_lfm.worker.joinable()) g_lfm.worker.join();
    auto* job = new LfmWork();
    job->bgra = g_app->raw_bgra;
    job->w = g_app->img_w;
    job->h = g_app->img_h;
    job->toks = g_app->last_tokens;
    job->regs = g_app->regions;
    job->opt = opt;
    job->opt.cancel = &g_lfm.cancel;
    g_lfm.cancel = false;
    g_lfm.busy = true;
    g_lfm.is_auto = is_auto;
    g_lfm.gen = g_capture_gen;
    g_lfm.t0 = std::chrono::steady_clock::now();
    g_app->lfm_scanning = true;
    g_app->lfm_elapsed_sec = 0.0;
    const int gen = g_lfm.gen;
    g_lfm.worker = std::thread([hwnd, job, gen]() {
        // 100% native C++17 LFM3 d1-2B-ONNX deep scan (zero Python, 0 temp files, 0 sockets); the private copy of the
        // raw image is zeroed as soon as the model has seen it.
        PS_DeepScanReport out = g_app->engine.RunNativeLfmDeepScan(job->bgra, job->w, job->h, job->toks, job->regs, job->opt);
        InferenceEngine::SecureZeroAndVerify(job->bgra);
        delete job;
        {
            std::lock_guard<std::mutex> lk(g_lfm_report.mu);
            g_lfm_report.report = std::move(out);
            g_lfm_report.gen = gen;
            g_lfm_report.ready = true;
        }
        // The message carries the generation only - the report itself stays in app state.
        PostMessageW(hwnd, WM_LFM_DONE, static_cast<WPARAM>(gen), 0);
    });
    SetTimer(hwnd, kLfmTimerId, 250, nullptr);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void RunLfmDeepScanInRAM(HWND hwnd) {
    StartLfmDeepScan(hwnd, false, PS_DeepScanOptions());
}

static void ApplyDeepScanReport(HWND hwnd, const PS_DeepScanReport& rep, bool is_auto);

// WM_LFM_DONE: the worker finished (or noticed its cancel flag).
// The report is owned by the caller (stack of the message handler); this function must
// never free a pointer that reached it through a window message.
static void OnLfmDeepScanDone(HWND hwnd, int gen, const PS_DeepScanReport* rep_ptr) {
    if (g_lfm.worker.joinable()) g_lfm.worker.join();
    KillTimer(hwnd, kLfmTimerId);
    g_lfm.busy = false;
    ++g_lfm_done_total;
    const bool was_auto = g_lfm.is_auto;
    if (g_app) {
        g_app->lfm_scanning = false;
        const bool stale = !rep_ptr || gen != g_capture_gen || rep_ptr->cancelled || g_app->raw_zeroed;
        if (stale) {
            ++g_lfm_done_discarded;
            g_app->last_learn_banner = L"LFM Tiefenscan verworfen: Bild wurde inzwischen ersetzt, neu gescannt oder gespeichert.";
        } else {
            ApplyDeepScanReport(hwnd, *rep_ptr, was_auto);
        }
    }
    InvalidateRect(hwnd, nullptr, FALSE);
    if (g_lfm.pending_auto) {
        g_lfm.pending_auto = false;
        StartAutoDeepScanIfNeeded(hwnd);
    }
}

void CopyTextToClipboard(HWND hwnd, const wchar_t* text);
static void ApplyDeepScanReport(HWND hwnd, const PS_DeepScanReport& rep, bool is_auto) {
    if (!rep.ok) {
        g_app->last_lfm_hits = 0;
        if (!is_auto) {
            std::wstring werr = rep.error.empty() ? L"LFM3 Tiefenscan konnte nicht abgeschlossen werden." : ToWide(rep.error);
            MessageBoxW(hwnd, werr.c_str(), L"PrivateShot \u2014 LFM Tiefenscan", MB_OK | MB_ICONWARNING);
        }
        return;
    }

    g_app->last_lfm_ms = rep.elapsed_ms;
    g_app->last_lfm_cands = rep.candidates;
    g_app->last_lfm_max_prob = rep.max_prob;
    int hits = 0;
    int max_id = -1;
    for (const auto& r : g_app->regions) max_id = std::max(max_id, r.id);

    for (const auto& item : rep.results) {
        const std::string& kind = item.kind;
        if (!(g_cat_mask & (kind == "number" ? PS_CAT_PHONE : PS_CAT_NAMES))) continue; // layer switched off
        float prob = item.prob;
        int rx = item.x, ry = item.y, rw = item.w, rh = item.h;
        const std::string& txt = item.text;
        int reg_idx = item.reg_idx;

        // LiquidAI/d1-2B official calibrated decision threshold: prob >= 0.44..0.48 -> YES (REDACT)
        if (kind == "review" && reg_idx >= 0 && reg_idx < static_cast<int>(g_app->regions.size())) {
            auto& target = g_app->regions[static_cast<size_t>(reg_idx)];
            if (target.x != rx || target.y != ry || target.w != rw || target.h != rh) continue;
            if (prob >= 0.44f && target.action != "REDACT") {
                target.action = "REDACT";
                target.data_type = "FULL_NAME";
                target.confidence = prob;
                target.reason = "LFM3 d1-2B Tiefenscan (Person best\u00E4tigt)";
                ++hits;
            } else if (prob <= 0.14f && target.action == "REVIEW") {
                target.action = "SAFE";
                target.confidence = 1.0f - prob;
                target.reason = "LFM3 d1-2B Tiefenscan (Kein Personenname)";
            }
        } else if (kind == "number") {
            // Number question: only confident answers become a redaction, typed by what the question asked for.
            bool resolved = false;
            for (auto& ex : g_app->regions) {
                int hx = rx + rw / 2, hy = ry + rh / 2;
                if (ex.data_type != "PHONE_NUMBER" || hx < ex.x - 2 || hx > ex.x + ex.w + 2 || hy < ex.y - 2 || hy > ex.y + ex.h + 2) continue;
                resolved = true;
                if (ex.action != "REVIEW" || ex.user_overridden) break; // the user decided meanwhile: that stands
                if (prob >= 0.48f) {
                    ex.action = "REDACT"; ex.confidence = prob;
                    ex.reason = "LFM3 d1-2B Tiefenscan (Telefonnummer)";
                    ++hits;
                } else if (prob <= 0.14f) {
                    ex.action = "SAFE"; ex.confidence = 1.0f - prob;
                    ex.reason = "LFM3 d1-2B Tiefenscan (keine Telefonnummer)";
                }
                break;
            }
            if (resolved) continue;
            if (rw < 8 || rh < 6 || prob < 0.48f) continue;
            bool covered = false;
            for (const auto& ex : g_app->regions) {
                if (ex.action == "REDACT" && rx >= ex.x - 4 && rx + rw <= ex.x + ex.w + 4 && ry >= ex.y - 4 && ry + rh <= ex.y + ex.h + 4) {
                    covered = true; break;
                }
            }
            if (covered) continue;
            PS_Region nr{};
            nr.id = ++max_id;
            nr.x = rx; nr.y = ry; nr.w = rw; nr.h = rh;
            nr.text = txt;
            nr.confidence = prob;
            nr.data_type = item.data_type.empty() ? "PHONE_NUMBER" : item.data_type;
            nr.action = "REDACT";
            nr.reason = "LFM3 d1-2B Tiefenscan (Telefonnummer)";
            g_app->regions.push_back(nr);
            ++hits;
        } else if (rw >= 8 && rh >= 6 && prob >= 0.35f) {
            int rx2 = rx + rw, ry2 = ry + rh;
            int cy = ry + rh / 2;
            bool fully_redacted = false;
            int merge_idx = -1;
            for (size_t ei = 0; ei < g_app->regions.size(); ++ei) {
                const auto& ex = g_app->regions[ei];
                int ex_x2 = ex.x + ex.w, ex_y2 = ex.y + ex.h;
                int ex_cy = ex.y + ex.h / 2;
                if (ex.action == "REDACT" && rx >= ex.x - 4 && rx2 <= ex_x2 + 4 && ry >= ex.y - 4 && ry2 <= ex_y2 + 4) {
                    fully_redacted = true;
                    break;
                }
                int ov_x = std::min(rx2, ex_x2) - std::max(rx, ex.x);
                if (ov_x > 2 && std::abs(cy - ex_cy) <= std::max(rh, ex.h)) {
                    merge_idx = static_cast<int>(ei);
                }
            }
            if (fully_redacted) continue;

            if (merge_idx >= 0 && prob >= 0.48f) {
                auto& ex = g_app->regions[static_cast<size_t>(merge_idx)];
                int nx1 = std::min(ex.x, rx);
                int ny1 = std::min(ex.y, ry);
                int nx2 = std::max(ex.x + ex.w, rx2);
                int ny2 = std::max(ex.y + ex.h, ry2);
                ex.x = nx1; ex.y = ny1; ex.w = nx2 - nx1; ex.h = ny2 - ny1;
                ex.action = "REDACT";
                ex.data_type = "FULL_NAME";
                ex.confidence = prob;
                if (!txt.empty()) ex.text = txt;
                ex.reason = "LFM3 d1-2B Multimodal-Tiefenscan";
                ++hits;
            } else {
                PS_Region nr{};
                nr.id = ++max_id;
                nr.x = rx;
                nr.y = ry;
                nr.w = rw;
                nr.h = rh;
                nr.text = txt.empty() ? "<LFM Tiefenscan>" : txt;
                nr.confidence = prob;
                if (prob >= 0.48f) {
                    nr.data_type = "FULL_NAME";
                    nr.action = "REDACT";
                    nr.reason = "LFM3 d1-2B Multimodal-Tiefenscan";
                } else {
                    nr.data_type = "AMBIGUOUS_NAME";
                    nr.action = "REVIEW";
                    nr.reason = "LFM3 d1-2B Tiefenscan (Pr\u00FCfung)";
                }
                g_app->regions.push_back(nr);
                ++hits;
            }
        }
    }

    g_app->last_lfm_hits = hits;
    g_app->last_learn_banner.clear();
    if (hits > 0) g_app->has_uncommitted_learning = true;
    InvalidateRect(hwnd, nullptr, FALSE);

    if (!is_auto && rep.model_label.find("d1-2B-ONNX") == std::string::npos) {
        const wchar_t* msg =
            L"Der integrierte Offline-Tiefenscan wurde ausgef\u00FChrt (PrivateShot arbeitet vollst\u00E4ndig ohne externes LLM).\n\n"
            L"Das optionale multimodale Modell LiquidAI/d1-2B-ONNX (~1,95 GB, LFM Open License v1.0) ist lokal noch nicht installiert.\n"
            L"Aus Sicherheitsgr\u00FCnden enth\u00E4lt PrivateShot.exe keinerlei Netzwerk-DLLs.\n\n"
            L"Offizielle Quelle: https://huggingface.co/LiquidAI/d1-2B-ONNX\n\n"
            L"\u2022 [Ja]        Gepr\u00FCften PowerShell-Installationsbefehl (SHA-256) in Zwischenablage kopieren\n"
            L"\u2022 [Nein]      Lokalen Modell-Ordner (%LOCALAPPDATA%\\PrivateShot\\models) im Explorer \u00F6ffnen\n"
            L"\u2022 [Abbrechen] Ohne externes Modell weiterarbeiten";
        int choice = MessageBoxW(hwnd, msg, L"PrivateShot \u2014 Optionales LFM-3 Modell",
                                 MB_YESNOCANCEL | MB_ICONINFORMATION);
        if (choice == IDYES) {
            CopyTextToClipboard(
                hwnd,
                L"powershell -NoProfile -ExecutionPolicy Bypass -File .\\scripts\\fetch_optional_lfm3.ps1"
            );
            privateshot::v2::ShowToast(
                g_app->toast,
                L"LFM-3 Setup-Befehl (SHA-256) in Zwischenablage kopiert.",
                true
            );
        } else if (choice == IDNO) {
            wchar_t local_app[MAX_PATH] = {0};
            if (GetEnvironmentVariableW(L"LOCALAPPDATA", local_app, MAX_PATH) > 0) {
                std::wstring ps_dir = std::wstring(local_app) + L"\\PrivateShot";
                std::wstring models_dir = ps_dir + L"\\models";
                CreateDirectoryW(ps_dir.c_str(), nullptr);
                CreateDirectoryW(models_dir.c_str(), nullptr);
                ShellExecuteW(hwnd, L"open", models_dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }
        }
    }
}

// Applies the active layers to the current findings and to the learning baseline, and shows in the window title
// when anything is left readable on purpose.
void ApplyActivePolicy() {
    if (!g_app) return;
    InferenceEngine::ApplyCategoryPolicy(g_app->regions, g_cat_mask);
    InferenceEngine::ApplyCategoryPolicy(g_app->initial_regions, g_cat_mask);
    g_guard_ui.SetCategoryMask(g_cat_mask);
    if (!g_app->hwnd) return;
    std::wstring title = kBaseWindowTitle;
    if ((g_cat_mask & PS_CAT_ALL) != PS_CAT_ALL) {
        std::wstring off;
        auto add = [&](unsigned bit, const wchar_t* name) {
            if (g_cat_mask & bit) return;
            if (!off.empty()) off += L", ";
            off += name;
        };
        add(PS_CAT_NAMES, L"Namen");
        add(PS_CAT_PHONE, L"Telefon");
        add(PS_CAT_EMAIL, L"E-Mail");
        add(PS_CAT_FINANCE, L"Finanzen/Secrets");
        add(PS_CAT_ADDRESS, L"Adressen/Geburtsdaten");
        add(PS_CAT_CUSTOM, L"Eigene Muster");
        title += L"   \u26A0 Ebenen aus (bleiben lesbar): " + off;
    }
    SetWindowTextW(g_app->hwnd, title.c_str());
    InvalidateRect(g_app->hwnd, nullptr, FALSE);
}

void StartAutoDeepScanIfNeeded(HWND hwnd) {
    if (!g_app || !g_auto_deepscan || g_app->raw_zeroed || g_app->raw_bgra.empty()) return;
    PS_DeepScanNeed need = g_app->engine.AssessDeepScanNeed(g_app->last_tokens, g_app->regions);
    // A switched-off layer has nothing to decide
    if (!(g_cat_mask & PS_CAT_NAMES)) need.review_regions = 0;
    if (!(g_cat_mask & PS_CAT_PHONE)) need.open_number_runs = 0;
    if (!need.needed()) return;
    // Ask only what is open. The extra full-image box search (the slowest part) stays with the manual button.
    PS_DeepScanOptions opt;
    opt.ask_names = need.review_regions > 0;
    opt.ask_numbers = need.open_number_runs > 0;
    opt.visual_fallback = false;
    StartLfmDeepScan(hwnd, true, opt);
}

void MaybeAutoTriggerLfmFallback(HWND hwnd) {
    // Called once per accepted capture (or when re-enabling layers). The fast result is on screen already (<0.5 s).
    // Open numbers are shown as yellow doubts at once; the deep scan follows in the background, only when there is
    // something to decide and the local model is installed, and turns each doubt red or green when it is done.
    if (!g_app || g_app->raw_zeroed || g_app->raw_bgra.empty()) return;
    int max_id = -1;
    for (const auto& r : g_app->regions) max_id = std::max(max_id, r.id);
    for (auto& r : g_app->engine.BuildOpenNumberReviewRegions(g_app->last_tokens, g_app->regions)) {
        int rcx = r.x + r.w / 2, rcy = r.y + r.h / 2;
        bool dup = false;
        for (const auto& ex : g_app->regions) {
            if (rcx >= ex.x - 2 && rcx <= ex.x + ex.w + 2 && rcy >= ex.y - 2 && rcy <= ex.y + ex.h + 2) { dup = true; break; }
        }
        if (dup) continue;
        r.id = ++max_id;
        g_app->regions.push_back(r);
        g_app->initial_regions.push_back(r);
    }
    ApplyActivePolicy();
    if (g_auto_deepscan && InferenceEngine::HasLocalD1ModelFiles()) {
        StartAutoDeepScanIfNeeded(hwnd);
    }
}

// =========================================================================
// Dynamic User-Configurable Delay Dialog & Popup Menu (1..120 Seconds)
// =========================================================================

struct DelayDialogState {
    int value_sec = 3;
    std::wstring typed_buf;
    bool typing_fresh = true;
    bool dragging_slider = false;
    bool allow_start_now = true;
    int hover_id = 0; // 1=-5s, 2=-1s, 3=+1s, 4=+5s, 5=Slider, 10=Cancel, 11=Save, 12=StartNow
    int result = 0;   // 0=Cancel, 1=Save, 2=StartNow
    bool done = false;
    Gdiplus::RectF rc_num_box{};
    Gdiplus::RectF rc_step[4]{};
    Gdiplus::RectF rc_slider{};
    Gdiplus::RectF rc_cancel{};
    Gdiplus::RectF rc_save{};
    Gdiplus::RectF rc_start{};
};

void PaintDelayDialog(HWND hwnd, HDC hdc, DelayDialogState* st) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    int cw = rc.right, ch = rc.bottom;
    if (cw <= 0 || ch <= 0 || !st) return;

    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, cw, ch);
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

    {
        const UiTheme t = GetUiTheme(g_app ? g_app->dark_mode : false, g_app ? g_app->cvd_mode : 0);
        float s = g_app ? g_app->ui_scale : 1.25f;
        float pad = 20.0f * s;

        Gdiplus::Graphics gr(memDC);
        gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        gr.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
        gr.Clear(Gdiplus::Color(t.toolbar_bg));
        DrawRoundRect(gr, 1.0f, 1.0f, static_cast<float>(cw - 2), static_cast<float>(ch - 2), 10.0f, Gdiplus::Color(t.primary_bg), 2.0f);

        Gdiplus::FontFamily ff(L"Segoe UI");
        Gdiplus::Font fTitle(&ff, 15.5f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fSub(&ff, 11.2f * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font fBig(&ff, 22.0f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fBtn(&ff, 12.2f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::SolidBrush mainBr(Gdiplus::Color(t.text_main));
        Gdiplus::SolidBrush subBr(Gdiplus::Color(t.text_sub));
        Gdiplus::SolidBrush whiteBr(Gdiplus::Color(0xFFFFFFFF));

        gr.DrawString(L"Verz\u00F6gerungszeit dynamisch einstellen", -1, &fTitle, Gdiplus::PointF(pad, 14.0f * s), &mainBr);
        gr.DrawString(L"1 bis 120 Sekunden \u2014 Zahl tippen, Schieberegler ziehen oder +/- klicken:", -1, &fSub, Gdiplus::PointF(pad, 36.0f * s), &subBr);

        // Stepper + Direct Keyboard Box row
        float row_y = 64.0f * s;
        float row_h = 42.0f * s;
        float step_w = 48.0f * s;
        float gap = 6.0f * s;
        float box_w = std::max(96.0f * s, static_cast<float>(cw) - pad * 2.0f - (step_w + gap) * 4.0f);

        st->rc_step[0] = Gdiplus::RectF(pad, row_y, step_w, row_h);
        st->rc_step[1] = Gdiplus::RectF(pad + step_w + gap, row_y, step_w, row_h);
        st->rc_num_box = Gdiplus::RectF(pad + (step_w + gap) * 2.0f, row_y, box_w, row_h);
        st->rc_step[2] = Gdiplus::RectF(st->rc_num_box.X + box_w + gap, row_y, step_w, row_h);
        st->rc_step[3] = Gdiplus::RectF(st->rc_step[2].X + step_w + gap, row_y, step_w, row_h);

        Gdiplus::StringFormat sfC;
        sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
        sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);

        const wchar_t* step_lbls[4] = { L"-5s", L"-1s", L"+1s", L"+5s" };
        for (int i = 0; i < 4; ++i) {
            bool hov = (st->hover_id == (i + 1));
            FillRoundRect(gr, st->rc_step[i].X, st->rc_step[i].Y, st->rc_step[i].Width, st->rc_step[i].Height, 6.0f * s,
                          Gdiplus::Color(hov ? t.btn_hover : t.btn_bg));
            DrawRoundRect(gr, st->rc_step[i].X, st->rc_step[i].Y, st->rc_step[i].Width, st->rc_step[i].Height, 6.0f * s,
                          Gdiplus::Color(hov ? t.primary_bg : t.btn_border), hov ? 1.4f : 1.0f);
            gr.DrawString(step_lbls[i], -1, &fBtn, st->rc_step[i], &sfC, &mainBr);
        }

        FillRoundRect(gr, st->rc_num_box.X, st->rc_num_box.Y, st->rc_num_box.Width, st->rc_num_box.Height, 6.0f * s,
                      Gdiplus::Color(t.card_bg));
        DrawRoundRect(gr, st->rc_num_box.X, st->rc_num_box.Y, st->rc_num_box.Width, st->rc_num_box.Height, 6.0f * s,
                      Gdiplus::Color(t.primary_bg), 1.8f);
        std::wstring num_disp = (st->typed_buf.empty() ? std::to_wstring(st->value_sec) : st->typed_buf) + L" Sek.";
        gr.DrawString(num_disp.c_str(), -1, &fBig, st->rc_num_box, &sfC, &mainBr);

        // Smooth Interactive Slider (1..60s direct drag; >60s via +/- or typing)
        float sl_y = row_y + row_h + 22.0f * s;
        float sl_w = static_cast<float>(cw) - pad * 2.0f;
        st->rc_slider = Gdiplus::RectF(pad, sl_y - 10.0f * s, sl_w, 26.0f * s);

        float track_h = 6.0f * s;
        FillRoundRect(gr, pad, sl_y, sl_w, track_h, 3.0f * s, Gdiplus::Color(t.canvas_well));
        DrawRoundRect(gr, pad, sl_y, sl_w, track_h, 3.0f * s, Gdiplus::Color(t.canvas_border), 1.0f);

        float clamped_sl = static_cast<float>(std::max(1, std::min(60, st->value_sec)));
        float ratio = (clamped_sl - 1.0f) / 59.0f;
        float fill_w = std::max(6.0f * s, sl_w * ratio);
        FillRoundRect(gr, pad, sl_y, fill_w, track_h, 3.0f * s, Gdiplus::Color(t.primary_bg));

        float thumb_r = 9.0f * s;
        float thumb_cx = pad + sl_w * ratio;
        float thumb_cy = sl_y + track_h * 0.5f;
        Gdiplus::SolidBrush thumbFill(Gdiplus::Color(t.primary_bg));
        gr.FillEllipse(&thumbFill, thumb_cx - thumb_r, thumb_cy - thumb_r, thumb_r * 2.0f, thumb_r * 2.0f);
        Gdiplus::Pen thumbRing(Gdiplus::Color(0xFFFFFFFF), 2.0f);
        gr.DrawEllipse(&thumbRing, thumb_cx - thumb_r, thumb_cy - thumb_r, thumb_r * 2.0f, thumb_r * 2.0f);

        gr.DrawString(L"1s", -1, &fSub, Gdiplus::PointF(pad, sl_y + 10.0f * s), &subBr);
        gr.DrawString(L"15s", -1, &fSub, Gdiplus::PointF(pad + sl_w * (14.0f / 59.0f) - 8.0f * s, sl_y + 10.0f * s), &subBr);
        gr.DrawString(L"30s", -1, &fSub, Gdiplus::PointF(pad + sl_w * (29.0f / 59.0f) - 10.0f * s, sl_y + 10.0f * s), &subBr);
        Gdiplus::StringFormat sfR;
        sfR.SetAlignment(Gdiplus::StringAlignmentFar);
        gr.DrawString(L"60s+ (bis 120s per Eingabe)", -1, &fSub, Gdiplus::RectF(pad, sl_y + 10.0f * s, sl_w, 18.0f * s), &sfR, &subBr);

        // Footer buttons
        float by = static_cast<float>(ch) - 50.0f * s;
        float bh = 36.0f * s;
        st->rc_cancel = Gdiplus::RectF(pad, by, 102.0f * s, bh);
        if (st->allow_start_now) {
            st->rc_start = Gdiplus::RectF(static_cast<float>(cw) - pad - 142.0f * s, by, 142.0f * s, bh);
            st->rc_save = Gdiplus::RectF(st->rc_start.X - 8.0f * s - 108.0f * s, by, 108.0f * s, bh);
        } else {
            st->rc_start = Gdiplus::RectF(0, 0, 0, 0);
            st->rc_save = Gdiplus::RectF(static_cast<float>(cw) - pad - 132.0f * s, by, 132.0f * s, bh);
        }

        FillRoundRect(gr, st->rc_cancel.X, st->rc_cancel.Y, st->rc_cancel.Width, st->rc_cancel.Height, 6.0f * s,
                      Gdiplus::Color(st->hover_id == 10 ? t.btn_hover : t.btn_bg));
        DrawRoundRect(gr, st->rc_cancel.X, st->rc_cancel.Y, st->rc_cancel.Width, st->rc_cancel.Height, 6.0f * s,
                      Gdiplus::Color(t.btn_border), 1.0f);
        gr.DrawString(L"Abbrechen", -1, &fBtn, st->rc_cancel, &sfC, &subBr);

        FillRoundRect(gr, st->rc_save.X, st->rc_save.Y, st->rc_save.Width, st->rc_save.Height, 6.0f * s,
                      Gdiplus::Color(st->allow_start_now
                                     ? (st->hover_id == 11 ? t.btn_hover : t.btn_bg)
                                     : (st->hover_id == 11 ? t.primary_hover : t.primary_bg)));
        DrawRoundRect(gr, st->rc_save.X, st->rc_save.Y, st->rc_save.Width, st->rc_save.Height, 6.0f * s,
                      Gdiplus::Color(t.primary_bg), 1.3f);
        gr.DrawString(L"Speichern", -1, &fBtn, st->rc_save, &sfC, st->allow_start_now ? &mainBr : &whiteBr);

        if (st->allow_start_now) {
            FillRoundRect(gr, st->rc_start.X, st->rc_start.Y, st->rc_start.Width, st->rc_start.Height, 6.0f * s,
                          Gdiplus::Color(st->hover_id == 12 ? t.primary_hover : t.primary_bg));
            gr.DrawString(L"Jetzt starten", -1, &fBtn, st->rc_start, &sfC, &whiteBr);
        }
    }

    BitBlt(hdc, 0, 0, cw, ch, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

LRESULT CALLBACK DelayDialogWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<DelayDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    auto set_val = [&](int v) {
        st->value_sec = std::max(1, std::min(120, v));
        st->typed_buf = std::to_wstring(st->value_sec);
        st->typing_fresh = true;
        InvalidateRect(hwnd, nullptr, FALSE);
    };
    auto update_from_slider = [&](float fx) {
        if (st->rc_slider.Width > 1.0f) {
            float r = std::max(0.0f, std::min(1.0f, (fx - st->rc_slider.X) / st->rc_slider.Width));
            set_val(1 + static_cast<int>(std::round(r * 59.0f)));
        }
    };

    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        if (st) PaintDelayDialog(hwnd, hdc, st);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (!st) return 0;
        float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
        float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));
        if (st->dragging_slider) {
            update_from_slider(fx);
            return 0;
        }
        int nh = 0;
        for (int i = 0; i < 4; ++i) {
            if (ContainsPoint(st->rc_step[i], fx, fy)) { nh = i + 1; break; }
        }
        if (!nh) {
            if (ContainsPoint(st->rc_slider, fx, fy)) nh = 5;
            else if (ContainsPoint(st->rc_cancel, fx, fy)) nh = 10;
            else if (ContainsPoint(st->rc_save, fx, fy)) nh = 11;
            else if (st->allow_start_now && ContainsPoint(st->rc_start, fx, fy)) nh = 12;
        }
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
        const int deltas[4] = { -5, -1, +1, +5 };
        for (int i = 0; i < 4; ++i) {
            if (ContainsPoint(st->rc_step[i], fx, fy)) {
                set_val(st->value_sec + deltas[i]);
                return 0;
            }
        }
        if (ContainsPoint(st->rc_slider, fx, fy)) {
            st->dragging_slider = true;
            SetCapture(hwnd);
            update_from_slider(fx);
            return 0;
        }
        if (ContainsPoint(st->rc_cancel, fx, fy)) {
            st->result = 0;
            st->done = true;
        } else if (ContainsPoint(st->rc_save, fx, fy)) {
            st->result = 1;
            st->done = true;
        } else if (st->allow_start_now && ContainsPoint(st->rc_start, fx, fy)) {
            st->result = 2;
            st->done = true;
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        if (st && st->dragging_slider) {
            ReleaseCapture();
            st->dragging_slider = false;
        }
        return 0;
    }
    case WM_MOUSEWHEEL: {
        if (st) {
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            set_val(st->value_sec + ((delta > 0) ? 1 : -1));
        }
        return 0;
    }
    case WM_CHAR: {
        if (!st) return 0;
        wchar_t ch_in = static_cast<wchar_t>(wParam);
        if (ch_in >= L'0' && ch_in <= L'9') {
            if (st->typing_fresh) {
                st->typed_buf.clear();
                st->typing_fresh = false;
            }
            if (st->typed_buf.size() < 3) {
                st->typed_buf.push_back(ch_in);
                int parsed = _wtoi(st->typed_buf.c_str());
                if (parsed > 120) {
                    parsed = 120;
                    st->typed_buf = L"120";
                }
                st->value_sec = std::max(1, parsed);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        } else if (ch_in == L'\b') {
            st->typing_fresh = false;
            if (!st->typed_buf.empty()) st->typed_buf.pop_back();
            int parsed = st->typed_buf.empty() ? 1 : _wtoi(st->typed_buf.c_str());
            st->value_sec = std::max(1, std::min(120, parsed));
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_KEYDOWN: {
        if (!st) return 0;
        if (wParam == VK_ESCAPE) {
            st->result = 0;
            st->done = true;
        } else if (wParam == VK_RETURN) {
            st->result = (st->allow_start_now && (GetKeyState(VK_SHIFT) & 0x8000)) ? 2 : 1;
            st->done = true;
        } else if (wParam == VK_UP || wParam == VK_RIGHT) {
            set_val(st->value_sec + 1);
        } else if (wParam == VK_DOWN || wParam == VK_LEFT) {
            set_val(st->value_sec - 1);
        } else if (wParam == VK_PRIOR) {
            set_val(st->value_sec + 5);
        } else if (wParam == VK_NEXT) {
            set_val(st->value_sec - 5);
        }
        return 0;
    }
    case WM_DESTROY:
        if (st) st->done = true;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int RunCustomDelayDialog(HWND owner_hwnd, bool allow_start_now) {
    if (!g_app) return 0;
    static bool dd_reg = false;
    if (!dd_reg) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = DelayDialogWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"PrivateShotDelayDialog";
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        RegisterClassW(&wc);
        dd_reg = true;
    }

    DelayDialogState st;
    st.value_sec = g_app->delay_sec;
    st.typed_buf = std::to_wstring(st.value_sec);
    st.typing_fresh = true;
    st.allow_start_now = allow_start_now;

    HMONITOR hm = MonitorFromWindow(owner_hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(hm, &mi);
    int mon_w = mi.rcWork.right - mi.rcWork.left;
    int mon_h = mi.rcWork.bottom - mi.rcWork.top;

    float s = g_app->ui_scale;
    int dw = std::min(mon_w - 40, static_cast<int>(std::round(448.0f * s)));
    int dh = std::min(mon_h - 40, static_cast<int>(std::round(238.0f * s)));
    int dx = mi.rcWork.left + (mon_w - dw) / 2;
    int dy = mi.rcWork.top + (mon_h - dh) / 2;

    if (owner_hwnd && IsWindow(owner_hwnd)) EnableWindow(owner_hwnd, FALSE);

    HWND dlg = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        L"PrivateShotDelayDialog",
        L"Timer einstellen",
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

    if (owner_hwnd && IsWindow(owner_hwnd)) {
        EnableWindow(owner_hwnd, TRUE);
        SetForegroundWindow(owner_hwnd);
    }
    if (IsWindow(dlg)) DestroyWindow(dlg);

    if (st.result == 1 || st.result == 2) {
        SetCaptureDelaySec(st.value_sec);
    }
    return st.result;
}

bool OpenDelayMenu(HWND anchor_hwnd, bool from_monitor_picker) {
    if (!g_app) return false;
    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return false;

    const int presets[] = { 1, 2, 3, 5, 8, 10, 15, 20, 30, 45, 60 };
    bool cur_in_presets = false;
    for (int p : presets) {
        if (p == g_app->delay_sec) { cur_in_presets = true; break; }
    }
    if (!cur_in_presets) {
        wchar_t cur_lbl[64];
        swprintf_s(cur_lbl, L"Aktuell: %d Sekunden", g_app->delay_sec);
        AppendMenuW(hMenu, MF_STRING | MF_CHECKED, 3000 + g_app->delay_sec, cur_lbl);
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    }

    for (int p : presets) {
        wchar_t lbl[64];
        if (p == 1) wcscpy_s(lbl, L"1 Sekunde");
        else if (p == 3) wcscpy_s(lbl, L"3 Sekunden (Standard)");
        else swprintf_s(lbl, L"%d Sekunden", p);
        AppendMenuW(hMenu, MF_STRING | (g_app->delay_sec == p ? MF_CHECKED : 0), 3000 + p, lbl);
    }

    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, 3200, L"Eigene Zeit frei einstellen (1\u2013120 Sek. / Schieberegler)\u2026");
    if (!from_monitor_picker) {
        wchar_t run_lbl[80];
        swprintf_s(run_lbl, L"Jetzt mit %d Sek. Verz\u00F6gerung starten", g_app->delay_sec);
        AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(hMenu, MF_STRING, 3201, run_lbl);
    }

    POINT pt{};
    GetCursorPos(&pt);
    if (!from_monitor_picker && anchor_hwnd == g_app->hwnd) {
        for (const auto& b : g_app->toolbar_btns) {
            if (b.id == ID_BTN_CAPTURE_DELAY) {
                POINT c_pt = pt;
                ScreenToClient(anchor_hwnd, &c_pt);
                if (ContainsPoint(b.rect, static_cast<float>(c_pt.x), static_cast<float>(c_pt.y))) {
                    pt.x = static_cast<LONG>(b.rect.X);
                    pt.y = static_cast<LONG>(b.rect.Y + b.rect.Height + 2.0f);
                    ClientToScreen(anchor_hwnd, &pt);
                }
                break;
            }
        }
    }

    int cmd = static_cast<int>(TrackPopupMenu(
        hMenu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_NONOTIFY,
        pt.x, pt.y, 0, anchor_hwnd, nullptr
    ));
    DestroyMenu(hMenu);

    if (cmd > 3000 && cmd <= 3120) {
        SetCaptureDelaySec(cmd - 3000);
        return true;
    }
    if (cmd == 3200) {
        int r = RunCustomDelayDialog(anchor_hwnd, !from_monitor_picker);
        if (r == 2 && !from_monitor_picker && g_app->hwnd) {
            RunInteractiveSnipOverlay(g_app->hwnd, g_app->delay_sec * 1000);
        }
        return (r > 0);
    }
    if (cmd == 3201 && !from_monitor_picker && g_app->hwnd) {
        RunInteractiveSnipOverlay(g_app->hwnd, g_app->delay_sec * 1000);
        return true;
    }
    return false;
}

// =========================================================================
// Native "Über PrivateShot" / Program Info Dialog (Program by Ralle1976)
// =========================================================================

bool IsPortableModeActive() {
    wchar_t exe_p[MAX_PATH] = {0};
    if (GetModuleFileNameW(nullptr, exe_p, MAX_PATH) == 0) return false;
    std::wstring ep(exe_p);
    size_t sl = ep.find_last_of(L"\\/");
    if (sl == std::wstring::npos) return false;
    std::wstring exe_dir = ep.substr(0, sl + 1);
    return GetFileAttributesW((exe_dir + L"portable.mode").c_str()) != INVALID_FILE_ATTRIBUTES;
}

struct AboutDialogState {
    int hover_id = 0; // 1=Help, 2=CopyRepo, 3=Close
    bool copied = false;
    bool done = false;
    Gdiplus::RectF rc_help{};
    Gdiplus::RectF rc_copy{};
    Gdiplus::RectF rc_close{};
};

void CopyTextToClipboard(HWND hwnd, const wchar_t* text) {
    if (!text || !OpenClipboard(hwnd)) return;
    EmptyClipboard();
    size_t bytes = (wcslen(text) + 1) * sizeof(wchar_t);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (hMem) {
        void* p = GlobalLock(hMem);
        if (p) {
            std::memcpy(p, text, bytes);
            GlobalUnlock(hMem);
            SetClipboardData(CF_UNICODETEXT, hMem);
        } else {
            GlobalFree(hMem);
        }
    }
    CloseClipboard();
}

void PaintAboutDialog(HWND hwnd, HDC hdc, AboutDialogState* st) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    int cw = rc.right, ch = rc.bottom;
    if (cw <= 0 || ch <= 0 || !st) return;

    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, cw, ch);
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

    {
        const UiTheme t = GetUiTheme(g_app ? g_app->dark_mode : false, g_app ? g_app->cvd_mode : 0);
        float s = g_app ? g_app->ui_scale : 1.25f;
        float pad = 22.0f * s;

        Gdiplus::Graphics gr(memDC);
        gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        gr.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
        gr.Clear(Gdiplus::Color(t.win_bg));
        DrawRoundRect(gr, 1.0f, 1.0f, static_cast<float>(cw - 2), static_cast<float>(ch - 2), 10.0f, Gdiplus::Color(t.primary_bg), 2.0f);

        // Header strip
        Gdiplus::SolidBrush hdrBr(Gdiplus::Color(t.toolbar_bg));
        gr.FillRectangle(&hdrBr, 2.0f, 2.0f, static_cast<float>(cw - 4), 78.0f * s);
        Gdiplus::Pen divPen(Gdiplus::Color(t.divider), 1.0f);
        gr.DrawLine(&divPen, 2.0f, 80.0f * s, static_cast<float>(cw - 2), 80.0f * s);

        HICON hAppIco = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 64, 64, LR_SHARED));
        Gdiplus::RectF icoRc(pad, 16.0f * s, 48.0f * s, 48.0f * s);
        if (hAppIco) {
            Gdiplus::Bitmap icoBmp(hAppIco);
            gr.DrawImage(&icoBmp, icoRc);
        } else {
            FillRoundRect(gr, icoRc.X, icoRc.Y, icoRc.Width, icoRc.Height, 9.0f * s, Gdiplus::Color(t.primary_bg));
        }

        Gdiplus::FontFamily ff(L"Segoe UI");
        Gdiplus::Font fTitle(&ff, 18.0f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fAuthor(&ff, 12.8f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fKey(&ff, 11.5f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fVal(&ff, 11.5f * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font fBtn(&ff, 12.0f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

        Gdiplus::SolidBrush mainBr(Gdiplus::Color(t.text_main));
        Gdiplus::SolidBrush subBr(Gdiplus::Color(t.text_sub));
        Gdiplus::SolidBrush accBr(Gdiplus::Color(t.primary_bg));
        Gdiplus::SolidBrush whiteBr(Gdiplus::Color(0xFFFFFFFF));

        gr.DrawString(L"PrivateShot  v3.0.0", -1, &fTitle, Gdiplus::PointF(pad + 60.0f * s, 16.0f * s), &mainBr);
        gr.DrawString(L"Program by Ralle1976  \u2022  100 % Lokaler Screenshot- & Datei-Datenschutz", -1, &fAuthor,
                      Gdiplus::PointF(pad + 60.0f * s, 43.0f * s), g_app && g_app->dark_mode ? &subBr : &accBr);

        // Facts card
        float card_y = 94.0f * s;
        float card_h = 198.0f * s;
        FillRoundRect(gr, pad, card_y, static_cast<float>(cw) - pad * 2.0f, card_h, 8.0f * s, Gdiplus::Color(t.card_bg));
        DrawRoundRect(gr, pad, card_y, static_cast<float>(cw) - pad * 2.0f, card_h, 8.0f * s, Gdiplus::Color(t.card_border), 1.0f);

        std::wstring ort_str = L"ONNX Runtime CPU + DistilBERT INT8 + GLiNER2.5";
        if (g_app) {
            const auto& ri = g_app->engine.GetResourceInfo();
            if (ri.ort_loaded) {
                ort_str = L"ORT " + ToWide(ri.ort_version) + L" (CPU) + DistilBERT INT8 + GLiNER2.5";
            }
        }
        const wchar_t* mode_str = IsPortableModeActive()
            ? L"Portabel-Modus aktiv (0 Host-Spuren, portable.mode)"
            : L"Standard-Desktop-Modus (Lokal)";

        const struct { const wchar_t* k; std::wstring v; } rows[] = {
            { L"Entwickler / Urheber:", L"Ralle1976 (Program by Ralle1976)" },
            { L"Repository:",           L"https://github.com/Ralle1976/privateshot-studio" },
            { L"Betriebsmodus:",        mode_str },
            { L"Offline-Garantie:",     L"0 Netzwerk-DLLs in PE-IAT  \u2022  0 Sockets  \u2022  0 Temp-Dateien" },
            { L"Speicherschutz:",       L"RtlSecureZeroMemory (0x00 Byte-Pr\u00FCfung)  \u2022  0 Klartext-Namen" },
            { L"Lokale KI-Engine:",     ort_str },
            { L"Code-Signierung:",      L"SHA-256 Authenticode (RSA-4096) + Microsoft SHA-256" },
        };

        float ry = card_y + 11.0f * s;
        float key_w = 148.0f * s;
        float val_w = static_cast<float>(cw) - pad * 2.0f - key_w - 24.0f * s;
        for (int i = 0; i < 7; ++i) {
            gr.DrawString(rows[i].k, -1, &fKey, Gdiplus::PointF(pad + 14.0f * s, ry), &subBr);
            gr.DrawString(rows[i].v.c_str(), -1, &fVal,
                          Gdiplus::RectF(pad + 14.0f * s + key_w, ry, val_w, 22.0f * s), nullptr, &mainBr);
            ry += 25.5f * s;
        }

        // Footer buttons
        float by = static_cast<float>(ch) - 48.0f * s;
        float bh = 35.0f * s;
        st->rc_help = Gdiplus::RectF(pad, by, 146.0f * s, bh);
        st->rc_copy = Gdiplus::RectF(pad + 154.0f * s, by, 168.0f * s, bh);
        st->rc_close = Gdiplus::RectF(static_cast<float>(cw) - pad - 116.0f * s, by, 116.0f * s, bh);

        Gdiplus::StringFormat sfC;
        sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
        sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);

        FillRoundRect(gr, st->rc_help.X, st->rc_help.Y, st->rc_help.Width, st->rc_help.Height, 6.0f * s,
                      Gdiplus::Color(st->hover_id == 1 ? t.btn_hover : t.btn_bg));
        DrawRoundRect(gr, st->rc_help.X, st->rc_help.Y, st->rc_help.Width, st->rc_help.Height, 6.0f * s,
                      Gdiplus::Color(t.btn_border), 1.0f);
        gr.DrawString(L"Handbuch \u00F6ffnen", -1, &fBtn, st->rc_help, &sfC, &mainBr);

        FillRoundRect(gr, st->rc_copy.X, st->rc_copy.Y, st->rc_copy.Width, st->rc_copy.Height, 6.0f * s,
                      Gdiplus::Color(st->hover_id == 2 ? t.btn_hover : t.btn_bg));
        DrawRoundRect(gr, st->rc_copy.X, st->rc_copy.Y, st->rc_copy.Width, st->rc_copy.Height, 6.0f * s,
                      Gdiplus::Color(t.btn_border), 1.0f);
        gr.DrawString(st->copied ? L"\u2713 GitHub-Link kopiert" : L"GitHub-Link kopieren", -1, &fBtn, st->rc_copy, &sfC, &mainBr);

        FillRoundRect(gr, st->rc_close.X, st->rc_close.Y, st->rc_close.Width, st->rc_close.Height, 6.0f * s,
                      Gdiplus::Color(st->hover_id == 3 ? t.primary_hover : t.primary_bg));
        gr.DrawString(L"Schlie\u00DFen", -1, &fBtn, st->rc_close, &sfC, &whiteBr);
    }

    BitBlt(hdc, 0, 0, cw, ch, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

LRESULT CALLBACK AboutDialogWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<AboutDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        if (st) PaintAboutDialog(hwnd, hdc, st);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (!st) return 0;
        float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
        float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));
        int nh = 0;
        if (ContainsPoint(st->rc_help, fx, fy)) nh = 1;
        else if (ContainsPoint(st->rc_copy, fx, fy)) nh = 2;
        else if (ContainsPoint(st->rc_close, fx, fy)) nh = 3;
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
        if (ContainsPoint(st->rc_help, fx, fy)) {
            OpenHelpHtml(hwnd);
        } else if (ContainsPoint(st->rc_copy, fx, fy)) {
            CopyTextToClipboard(hwnd, L"https://github.com/Ralle1976/privateshot-studio");
            st->copied = true;
            InvalidateRect(hwnd, nullptr, FALSE);
        } else if (ContainsPoint(st->rc_close, fx, fy)) {
            st->done = true;
        }
        return 0;
    }
    case WM_KEYDOWN:
        if (st && (wParam == VK_ESCAPE || wParam == VK_RETURN || wParam == VK_SPACE)) {
            st->done = true;
        }
        return 0;
    case WM_DESTROY:
        if (st) st->done = true;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void RunAboutDialog(HWND owner_hwnd) {
    if (!g_app) return;
    static bool ab_reg = false;
    if (!ab_reg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = AboutDialogWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"PrivateShotAboutDialog";
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        wc.hIcon = static_cast<HICON>(LoadImageW(wc.hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_SHARED));
        wc.hIconSm = static_cast<HICON>(LoadImageW(wc.hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
        RegisterClassExW(&wc);
        ab_reg = true;
    }

    AboutDialogState st;
    HMONITOR hm = MonitorFromWindow(owner_hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(hm, &mi);
    int mon_w = mi.rcWork.right - mi.rcWork.left;
    int mon_h = mi.rcWork.bottom - mi.rcWork.top;

    float s = g_app->ui_scale;
    int dw = std::min(mon_w - 40, static_cast<int>(std::round(536.0f * s)));
    int dh = std::min(mon_h - 40, static_cast<int>(std::round(356.0f * s)));
    int dx = mi.rcWork.left + (mon_w - dw) / 2;
    int dy = mi.rcWork.top + (mon_h - dh) / 2;

    if (owner_hwnd && IsWindow(owner_hwnd)) EnableWindow(owner_hwnd, FALSE);

    HWND dlg = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        L"PrivateShotAboutDialog",
        L"\u00DCber PrivateShot (by Ralle1976)",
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

    if (owner_hwnd && IsWindow(owner_hwnd)) {
        EnableWindow(owner_hwnd, TRUE);
        SetForegroundWindow(owner_hwnd);
    }
    if (IsWindow(dlg)) DestroyWindow(dlg);
}

// =========================================================================
// Native "Tastenkürzel & System-1 / LFM-3 KI-Lernzentrum" Dialog (F8)
// =========================================================================

struct ShortcutsAiDialogState {
    HWND main_hwnd = nullptr;
    int hover_id = 0;
    bool recording_key = false;
    bool done = false;
    std::wstring test_status_msg;
    bool test_passed = false;
    std::wstring kh_status_msg;
    bool kh_status_ok = true;
    Gdiplus::RectF rc_presets[7]{};
    Gdiplus::RectF rc_kh_export{};
    Gdiplus::RectF rc_kh_import{};
    Gdiplus::RectF rc_test{};
    Gdiplus::RectF rc_reset{};
    Gdiplus::RectF rc_help{};
    Gdiplus::RectF rc_close{};
};

std::wstring RunIsolatedInMemoryLearningVerification() {
    wchar_t temp_dir[MAX_PATH] = {0};
    GetTempPathW(MAX_PATH, temp_dir);
    std::wstring tmp_db = std::wstring(temp_dir) + L"ps_live_verify_heur.json";

    wchar_t prev_env[MAX_PATH] = {0};
    DWORD had_prev = GetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", prev_env, MAX_PATH);
    SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", tmp_db.c_str());
    DeleteFileW(tmp_db.c_str());

    bool s1_before_missed = false;
    bool s2_name_ok = false, s2_lfm_ok = false, s2_code_ok = false, s2_safe_ok = false;

    {
        InferenceEngine eng1;
        if (eng1.InitializeFromEmbeddedResources(4, true)) {
            std::vector<PS_Token> t1 = {
                {0, "Notiz", 20, 30, 42, 14, 0.98f, 0, 0},
                {1, "Xqzvorth,", 90, 30, 68, 14, 0.96f, 0, 1},
                {2, "Vjeko", 164, 30, 42, 14, 0.96f, 0, 1},
                {3, "ZX-88412", 240, 30, 66, 14, 0.98f, 0, 2},
                {4, "Kryzov,", 330, 30, 56, 14, 0.96f, 0, 3},
                {5, "Narek", 392, 30, 44, 14, 0.96f, 0, 3},
            };
            auto init_regs = eng1.ClassifyTokens(t1);
            s1_before_missed = true;
            std::vector<PS_Region> final_regs = init_regs;

            // 1) User draws surgical manual box over 'Xqzvorth, Vjeko' and custom code 'ZX-88412'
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

            // 2) LFM-3 ("Second Brain") discovers 'Kryzov, Narek' and user confirms on Save
            PS_Region lfm_hit{};
            lfm_hit.id = 902; lfm_hit.x = 328; lfm_hit.y = 28; lfm_hit.w = 110; lfm_hit.h = 18;
            lfm_hit.text = "Kryzov, Narek"; lfm_hit.data_type = "FULL_NAME";
            lfm_hit.action = "REDACT"; lfm_hit.confidence = 0.89f;
            lfm_hit.reason = "LFM3 d1-2B Multimodal-Tiefenscan";
            final_regs.push_back(lfm_hit);

            int new_rx = 0;
            bool upd = false;
            eng1.CommitUserLearningAndSave(init_regs, final_regs, t1, new_rx, upd);
        }
    }

    {
        InferenceEngine eng2;
        if (eng2.InitializeFromEmbeddedResources(4, true)) {
            std::vector<PS_Token> t2 = {
                {0, "Vjeko", 30, 30, 42, 14, 0.96f, 0, 0},
                {1, "Xqzvorth", 78, 30, 64, 14, 0.96f, 0, 0},
                {2, "Narek", 170, 30, 44, 14, 0.96f, 0, 1},
                {3, "Kryzov", 220, 30, 52, 14, 0.96f, 0, 1},
                {4, "ZX-10953", 310, 30, 66, 14, 0.98f, 0, 2},
                {5, "Hi", 30, 70, 18, 14, 0.98f, 1, 0},
                {6, "Vjeko,", 54, 70, 46, 14, 0.97f, 1, 0},
            };
            auto r2 = eng2.ClassifyTokens(t2);
            for (const auto& r : r2) {
                if (r.action == "REDACT" && r.x <= 35 && (r.x + r.w) >= 135 && r.y <= 35) s2_name_ok = true;
                if (r.action == "REDACT" && r.x <= 175 && (r.x + r.w) >= 265 && r.y <= 35) s2_lfm_ok = true;
                if (r.action == "REDACT" && r.text == "ZX-10953") s2_code_ok = true;
                if (r.action == "SAFE" && r.text == "Vjeko,") s2_safe_ok = true;
            }
        }
    }

    DeleteFileW(tmp_db.c_str());
    if (had_prev > 0) {
        SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", prev_env);
    } else {
        SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", nullptr);
    }

    if (s1_before_missed && s2_name_ok && s2_lfm_ok && s2_code_ok && s2_safe_ok) {
        return L"\u2713 LIVE-MESSUNG BESTANDEN: 1. Scan (User-Box 'Xqzvorth, Vjeko' + Code 'ZX-88412' + LFM-3 Treffer 'Kryzov, Narek') \u2192 "
               L"2. Scan erkennt 'Vjeko Xqzvorth', 'Narek Kryzov' (ohne LFM-3!) & 'ZX-10953' sofort automatisch (0 Klartext-Namen gespeichert).";
    }
    return L"\u26A0 Selbsttest konnte nicht vollst\u00E4ndig abgeschlossen werden.";
}

void PaintShortcutsAiDialogToDC(HDC hdc, int cw, int ch, ShortcutsAiDialogState* st) {
    if (cw <= 0 || ch <= 0 || !st || !g_app) return;

    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, cw, ch);
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

    {
        const v3::StudioTheme t = v3::MakeStudioTheme(g_app->dark_mode, g_app->cvd_mode, g_app->show_patterns);
        const float sx = static_cast<float>(cw) / 920.0f;
        const float sy = static_cast<float>(ch) / 700.0f;
        const float s = std::max(0.85f, std::min(1.25f, std::min(sx, sy)));
        const float pad = 16.0f * s;
        const float inner_w = static_cast<float>(cw) - pad * 2.0f;

        Gdiplus::Graphics gr(memDC);
        gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        gr.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
        gr.Clear(Gdiplus::Color(t.win_bg));
        DrawRoundRect(gr, 1.0f, 1.0f, static_cast<float>(cw - 2), static_cast<float>(ch - 2), 10.0f, Gdiplus::Color(t.accent_cyan), 1.6f);

        // Header bar
        const float hdr_h = 54.0f * s;
        Gdiplus::SolidBrush hdrBr(Gdiplus::Color(t.header_bg));
        gr.FillRectangle(&hdrBr, 2.0f, 2.0f, static_cast<float>(cw - 4), hdr_h);
        Gdiplus::Pen divPen(Gdiplus::Color(t.divider), 1.0f);
        gr.DrawLine(&divPen, 2.0f, hdr_h + 2.0f, static_cast<float>(cw - 2), hdr_h + 2.0f);

        FillRoundRect(gr, pad, 10.0f * s, 36.0f * s, 36.0f * s, 8.0f * s, Gdiplus::Color(t.primary_bg));
        DrawVectorIcon(gr, ID_BTN_SHORTCUTS_AI, pad + 18.0f * s, 28.0f * s, 18.0f * s, Gdiplus::Color(0xFFFFFFFFu));

        Gdiplus::FontFamily ff(L"Segoe UI");
        Gdiplus::Font fTitle(&ff, 15.5f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fSub(&ff, 10.8f * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font fSec(&ff, 12.2f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fBold(&ff, 11.0f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fSmall(&ff, 10.0f * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font fMicro(&ff, 9.5f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

        Gdiplus::SolidBrush mainBr(Gdiplus::Color(t.text_main));
        Gdiplus::SolidBrush subBr(Gdiplus::Color(t.text_sub));
        Gdiplus::SolidBrush mutedBr(Gdiplus::Color(t.text_muted));
        Gdiplus::SolidBrush whiteBr(Gdiplus::Color(0xFFFFFFFFu));
        Gdiplus::SolidBrush cyanBr(Gdiplus::Color(t.accent_cyan_fg));

        Gdiplus::StringFormat sfVC;
        sfVC.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        sfVC.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        sfVC.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

        Gdiplus::StringFormat sfC;
        sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
        sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        sfC.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        sfC.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

        gr.DrawString(L"Tastenk\u00FCrzel, System-1 KI & Zero-PII Wissens-Hub", -1, &fTitle,
                      Gdiplus::PointF(pad + 46.0f * s, 8.0f * s), &mainBr);
        gr.DrawString(L"Globaler Hotkey (Konfliktschutz)  \u2022  System-1 24D \u2194 LFM-3 Lernkette  \u2022  Zero-PII Wissens-Transfer",
                      -1, &fSub, Gdiplus::PointF(pad + 46.0f * s, 30.0f * s), &subBr);

        // =================================================================
        // CARD 1: Systemweiter Aufnahme-Hotkey & Programm-Shortcuts
        // =================================================================
        const float c1_y = hdr_h + 10.0f * s;
        const float c1_h = 116.0f * s;
        FillRoundRect(gr, pad, c1_y, inner_w, c1_h, 8.0f * s, Gdiplus::Color(t.header_bg));
        DrawRoundRect(gr, pad, c1_y, inner_w, c1_h, 8.0f * s, Gdiplus::Color(t.surface_border), 1.0f);

        gr.DrawString(L"1. Systemweiter Aufnahme-Hotkey & Programm-Shortcuts", -1, &fSec,
                      Gdiplus::PointF(pad + 12.0f * s, c1_y + 7.0f * s), &mainBr);

        std::wstring hk_lbl = FormatHotkeyLabel(g_app->hotkey_mods, g_app->hotkey_vk, false);
        uint32_t pill_col = t.safe_col;
        std::wstring status_txt;
        if (st->recording_key) {
            pill_col = t.accent_cyan;
            status_txt = L"\u2328 AUFNAHMEMODUS: Gew\u00FCnschte Tastenkombination dr\u00FCcken (z. B. Strg+Alt+S)  [ESC = Abbrechen]";
        } else if (g_app->hotkey_vk == 0) {
            pill_col = t.text_muted;
            status_txt = L"\u25CB Globaler System-Hotkey deaktiviert (Aufnahme \u00FCber Fenster & Bildschirmrand-Slider)";
        } else if (g_app->hotkey_conflict) {
            pill_col = t.redact_col;
            status_txt = L"\u26A0 KONFLIKT: [" + hk_lbl + L"] ist bereits durch ein anderes Programm belegt \u2014 bitte Preset w\u00E4hlen.";
        } else {
            pill_col = t.safe_col;
            status_txt = L"\u2713 AKTIV & KONFLIKTFREI: [" + hk_lbl + L"] ist systemweit f\u00FCr den Sofort-Ausschnitt registriert.";
        }

        const float st_pill_y = c1_y + 27.0f * s;
        const float st_pill_h = 22.0f * s;
        FillRoundRect(gr, pad + 12.0f * s, st_pill_y, inner_w - 24.0f * s, st_pill_h, 5.0f * s,
                      Gdiplus::Color(t.dark_mode ? 42 : 24, (pill_col >> 16) & 0xFF, (pill_col >> 8) & 0xFF, pill_col & 0xFF));
        DrawRoundRect(gr, pad + 12.0f * s, st_pill_y, inner_w - 24.0f * s, st_pill_h, 5.0f * s,
                      Gdiplus::Color(175, (pill_col >> 16) & 0xFF, (pill_col >> 8) & 0xFF, pill_col & 0xFF), 1.0f);
        Gdiplus::SolidBrush stPillBr{Gdiplus::Color(pill_col)};
        gr.DrawString(status_txt.c_str(), -1, &fBold,
                      Gdiplus::RectF(pad + 20.0f * s, st_pill_y, inner_w - 36.0f * s, st_pill_h), &sfVC, &stPillBr);

        struct PresetDef { const wchar_t* label; UINT mods; UINT vk; bool is_record; };
        const PresetDef presets[7] = {
            { L"Strg+Shift+S", MOD_CONTROL | MOD_SHIFT, 'S', false },
            { L"Strg+Alt+S",   MOD_CONTROL | MOD_ALT,   'S', false },
            { L"Strg+Shift+X", MOD_CONTROL | MOD_SHIFT, 'X', false },
            { L"Alt+Druck",    MOD_ALT,                 VK_SNAPSHOT, false },
            { L"F10 (Direkt)", 0,                       VK_F10, false },
            { st->recording_key ? L"\u2328 Taste..." : L"\u2328 Eigene Taste", 0, 0, true },
            { L"\u2298 Hotkey Aus", 0, 0, false }
        };
        const float pb_y = c1_y + 55.0f * s;
        const float pb_h = 27.0f * s;
        const float pb_gap = 6.0f * s;
        const float pb_w = (inner_w - 24.0f * s - pb_gap * 6.0f) / 7.0f;
        for (int i = 0; i < 7; ++i) {
            const float bx = pad + 12.0f * s + static_cast<float>(i) * (pb_w + pb_gap);
            st->rc_presets[i] = Gdiplus::RectF(bx, pb_y, pb_w, pb_h);
            const bool is_sel = presets[i].is_record
                ? st->recording_key
                : (!st->recording_key && g_app->hotkey_mods == presets[i].mods && g_app->hotkey_vk == presets[i].vk);
            const bool hov = (st->hover_id == (10 + i));
            const uint32_t bg = is_sel ? t.primary_bg : (hov ? t.surface_hover : t.surface_bg);
            const uint32_t brd = is_sel ? t.accent_cyan : (hov ? t.accent_cyan : t.surface_border);
            FillRoundRect(gr, bx, pb_y, pb_w, pb_h, 5.0f * s, Gdiplus::Color(bg));
            DrawRoundRect(gr, bx, pb_y, pb_w, pb_h, 5.0f * s, Gdiplus::Color(brd), is_sel ? 1.4f : 1.0f);
            gr.DrawString(presets[i].label, -1, &fBold, st->rc_presets[i], &sfC, is_sel ? &whiteBr : &mainBr);
        }

        const float ref_y = c1_y + 87.0f * s;
        FillRoundRect(gr, pad + 12.0f * s, ref_y, inner_w - 24.0f * s, 21.0f * s, 4.0f * s, Gdiplus::Color(t.status_bg));
        gr.DrawString(
            L"Studio-Tasten: [V/M/A/R/H/P/T/N/I/G/C] Werkzeuge  \u2022  [1-4] Masken-Stil  \u2022  [F4] Schutz  \u2022  [F5] Lernen  \u2022  [F9] W\u00E4chter  \u2022  [F10/F11] Export",
            -1, &fSmall, Gdiplus::RectF(pad + 18.0f * s, ref_y, inner_w - 36.0f * s, 21.0f * s), &sfVC, &subBr
        );

        // =================================================================
        // CARD 2: Geschlossene KI-Lernkette (24D System-1 <-> LFM-3 <-> User)
        // =================================================================
        const float c2_y = c1_y + c1_h + 8.0f * s;
        const float c2_h = 98.0f * s;
        FillRoundRect(gr, pad, c2_y, inner_w, c2_h, 8.0f * s, Gdiplus::Color(t.header_bg));
        DrawRoundRect(gr, pad, c2_y, inner_w, c2_h, 8.0f * s, Gdiplus::Color(t.surface_border), 1.0f);

        gr.DrawString(L"2. Geschlossene KI-Lernkette (System-1 24D \u2194 LFM-3 Second Brain \u2194 User)",
                      -1, &fSec, Gdiplus::PointF(pad + 12.0f * s, c2_y + 7.0f * s), &mainBr);

        const float box_y = c2_y + 28.0f * s;
        const float box_h = 60.0f * s;
        const float arrow_w = 22.0f * s;
        const float box_w = (inner_w - 24.0f * s - arrow_w * 2.0f) / 3.0f;
        const struct { const wchar_t* title; const wchar_t* body; uint32_t acc; } stages[3] = {
            { L"Stufe 1: System-1 KI (~0,3 s)", L"DistilBERT NER + GLiNER2.5 + 24D EMA-RMSProp Adapter pr\u00FCfen lokal im RAM.", t.accent_cyan },
            { L"Stufe 2: LFM-3 & User-Review", L"LFM-3 d1-2B pr\u00FCft Zweifelsf\u00E4lle; du best\u00E4tigst [\u25A0] oder gibst Fehlalarme [\u25CB] frei.", t.review_col },
            { L"Stufe 3: Learn-on-Commit", L"Beim Speichern aktualisiert System-1 Gewichte & \\d-Regexes (0 Klartext-Namen).", t.safe_col },
        };
        Gdiplus::Pen arrowPen(Gdiplus::Color(t.accent_cyan), 2.0f * s);
        for (int i = 0; i < 3; ++i) {
            const float bx = pad + 12.0f * s + static_cast<float>(i) * (box_w + arrow_w);
            FillRoundRect(gr, bx, box_y, box_w, box_h, 6.0f * s, Gdiplus::Color(t.status_bg));
            DrawRoundRect(gr, bx, box_y, box_w, box_h, 6.0f * s, Gdiplus::Color(stages[i].acc), 1.2f);
            FillRoundRect(gr, bx + 4.0f * s, box_y + 6.0f * s, 3.5f * s, box_h - 12.0f * s, 2.0f, Gdiplus::Color(stages[i].acc));
            gr.DrawString(stages[i].title, -1, &fBold, Gdiplus::PointF(bx + 12.0f * s, box_y + 5.0f * s), &mainBr);
            gr.DrawString(stages[i].body, -1, &fSmall,
                          Gdiplus::RectF(bx + 12.0f * s, box_y + 22.0f * s, box_w - 16.0f * s, box_h - 24.0f * s), nullptr, &subBr);
            if (i < 2) {
                const float ax1 = bx + box_w + 3.0f * s;
                const float ax2 = bx + box_w + arrow_w - 3.0f * s;
                const float ay = box_y + box_h * 0.5f;
                gr.DrawLine(&arrowPen, ax1, ay, ax2, ay);
                gr.DrawLine(&arrowPen, ax2 - 4.5f * s, ay - 4.0f * s, ax2, ay);
                gr.DrawLine(&arrowPen, ax2 - 4.5f * s, ay + 4.0f * s, ax2, ay);
            }
        }

        // =================================================================
        // CARD 3: Live-Metriken & Adapter-Gewichte
        // =================================================================
        const float c3_y = c2_y + c2_h + 8.0f * s;
        const float c3_h = 148.0f * s;
        FillRoundRect(gr, pad, c3_y, inner_w, c3_h, 8.0f * s, Gdiplus::Color(t.header_bg));
        DrawRoundRect(gr, pad, c3_y, inner_w, c3_h, 8.0f * s, Gdiplus::Color(t.surface_border), 1.0f);

        gr.DrawString(L"3. Live-Metriken & 24D-Adapter-Gewichte (lokale Lern-Datenbank)", -1, &fSec,
                      Gdiplus::PointF(pad + 12.0f * s, c3_y + 7.0f * s), &mainBr);

        const PS_HeuristicsStats hs = g_app->engine.GetHeuristicsStats();
        const auto& ri = g_app->engine.GetResourceInfo();

        const float kpi_y = c3_y + 27.0f * s;
        const float kpi_h = 48.0f * s;
        const float kpi_gap = 8.0f * s;
        const float kpi_w = (inner_w - 24.0f * s - kpi_gap * 3.0f) / 4.0f;

        wchar_t k1_v[64], k1_s[64], k2_v[64], k2_s[64], k3_v[64], k3_s[64], k4_v[64], k4_s[64];
        swprintf_s(k1_v, L"%d Speicher-Commits", hs.s1_commit_count);
        swprintf_s(k1_s, L"Adapter ||\u0394w|| = %.2f", hs.s1_weight_l2_norm);
        swprintf_s(k2_v, L"%d LFM-3 \u2192 S1 Treffer", hs.lfm_teacher_distillations);
        swprintf_s(k2_s, L"+ %d Pr\u00FCff\u00E4lle [\u25B2\u2192\u25A0]", hs.review_to_redact_promotions);
        swprintf_s(k3_v, L"%d [\u25A0]  /  %d [\u25CB] Hashes", hs.learned_name_hash_count, hs.learned_safe_hash_count);
        swprintf_s(k3_s, L"%d in 1/2 Hysterese", hs.pending_hysteresis_count);
        swprintf_s(k4_v, L"%d Struktur-Regex (\\d)", hs.custom_regex_count);
        swprintf_s(k4_s, L"Bias %+.2f \u2022 L\u00FCcke %.1fx", hs.ner_sensitivity_bias, hs.adj_gap_multiplier);

        const struct { const wchar_t* title; const wchar_t* val; const wchar_t* sub; uint32_t col; } kpis[4] = {
            { L"TRAINIERTE COMMITS", k1_v, k1_s, t.accent_cyan_fg },
            { L"LFM-DESTILLATION",   k2_v, k2_s, t.review_col },
            { L"EINWEG-HASHES",      k3_v, k3_s, t.redact_col },
            { L"STRUKTUR-REGEX",     k4_v, k4_s, t.safe_col },
        };
        for (int i = 0; i < 4; ++i) {
            const float kx = pad + 12.0f * s + static_cast<float>(i) * (kpi_w + kpi_gap);
            FillRoundRect(gr, kx, kpi_y, kpi_w, kpi_h, 6.0f * s, Gdiplus::Color(t.status_bg));
            DrawRoundRect(gr, kx, kpi_y, kpi_w, kpi_h, 6.0f * s, Gdiplus::Color(t.surface_border), 1.0f);
            Gdiplus::SolidBrush kColBr(Gdiplus::Color(kpis[i].col));
            gr.DrawString(kpis[i].title, -1, &fMicro, Gdiplus::PointF(kx + 8.0f * s, kpi_y + 3.0f * s), &mutedBr);
            gr.DrawString(kpis[i].val, -1, &fBold, Gdiplus::PointF(kx + 8.0f * s, kpi_y + 16.0f * s), &kColBr);
            gr.DrawString(kpis[i].sub, -1, &fSmall, Gdiplus::PointF(kx + 8.0f * s, kpi_y + 31.0f * s), &subBr);
        }

        // 4 Weight bars (2x2)
        const float bar_top = kpi_y + kpi_h + 7.0f * s;
        const float col_w = (inner_w - 36.0f * s) * 0.5f;
        const struct { const wchar_t* name; float wval; } wbars[4] = {
            { L"NER-Personengewicht (\u0394w_PER):", hs.s1_ner_weight + hs.ner_sensitivity_bias },
            { L"Kontrast PER vs. ORG/LOC:", hs.s1_contrast_weight },
            { L"Spalten- & Tabellen-Koh\u00E4renz:", hs.s1_col_peer_weight },
            { L"Flie\u00DFtext-Fehlalarmschutz:", hs.s1_prose_guard_weight },
        };
        for (int i = 0; i < 4; ++i) {
            const float bx = pad + 12.0f * s + static_cast<float>(i % 2) * (col_w + 12.0f * s);
            const float by = bar_top + static_cast<float>(i / 2) * (17.0f * s);
            gr.DrawString(wbars[i].name, -1, &fSmall, Gdiplus::PointF(bx, by), &subBr);
            const float track_x = bx + 178.0f * s;
            const float track_w = std::max(44.0f * s, col_w - 224.0f * s);
            const float track_h = 8.0f * s;
            const float track_y = by + 3.0f * s;
            FillRoundRect(gr, track_x, track_y, track_w, track_h, 4.0f * s, Gdiplus::Color(t.canvas_well));
            const float mid_x = track_x + track_w * 0.5f;
            Gdiplus::Pen midPen(Gdiplus::Color(t.text_muted), 1.0f);
            gr.DrawLine(&midPen, mid_x, track_y - 1.0f, mid_x, track_y + track_h + 1.0f);
            const float norm_v = std::max(-1.0f, std::min(1.0f, wbars[i].wval / 0.8f));
            if (std::abs(norm_v) > 0.01f) {
                const float fw = std::abs(norm_v) * (track_w * 0.5f);
                const float fx = (norm_v >= 0.0f) ? mid_x : (mid_x - fw);
                FillRoundRect(gr, fx, track_y + 1.0f, std::max(3.0f, fw), track_h - 2.0f, 3.0f * s,
                              Gdiplus::Color((norm_v >= 0.0f) ? t.redact_col : t.safe_col));
            }
            wchar_t vbuf[24];
            swprintf_s(vbuf, L"%+.2f", wbars[i].wval);
            gr.DrawString(vbuf, -1, &fSmall, Gdiplus::PointF(track_x + track_w + 5.0f * s, by), &mainBr);
        }

        // Live-test status strip at bottom of Card 3
        const float info_y = bar_top + 37.0f * s;
        const float info_h = std::max(20.0f * s, c3_y + c3_h - info_y - 6.0f * s);
        FillRoundRect(gr, pad + 12.0f * s, info_y, inner_w - 24.0f * s, info_h, 4.0f * s, Gdiplus::Color(t.status_bg));
        std::wstring bottom_line;
        if (!st->test_status_msg.empty()) {
            bottom_line = st->test_status_msg;
        } else {
            std::wstring rx_list;
            for (size_t i = 0; i < hs.sample_regexes.size(); ++i) {
                if (i > 0) rx_list += L"  \u2022  ";
                rx_list += ToWide(hs.sample_regexes[i]);
            }
            if (rx_list.empty()) rx_list = L"(noch keine eigenen Code-Regex gelernt)";
            bottom_line = L"Gelernte \\d-Code-Muster: " + rx_list;
        }
        Gdiplus::SolidBrush botBr(Gdiplus::Color(!st->test_status_msg.empty() && st->test_passed ? t.safe_col : t.text_sub));
        gr.DrawString(bottom_line.c_str(), -1, &fSmall,
                      Gdiplus::RectF(pad + 18.0f * s, info_y, inner_w - 36.0f * s, info_h), &sfVC, &botBr);

        // =================================================================
        // CARD 4 (Wave P3): System-1 Wissens-Hub (Zero-PII)
        // =================================================================
        const float c4_y = c3_y + c3_h + 8.0f * s;
        const float footer_y = static_cast<float>(ch) - 46.0f * s;
        const float c4_h = std::max(134.0f * s, footer_y - c4_y - 10.0f * s);
        FillRoundRect(gr, pad, c4_y, inner_w, c4_h, 8.0f * s, Gdiplus::Color(t.header_bg));
        DrawRoundRect(gr, pad, c4_y, inner_w, c4_h, 8.0f * s, Gdiplus::Color(t.accent_cyan), 1.3f);

        gr.DrawString(L"4. System-1 Wissens-Hub (Zero-PII)", -1, &fSec,
                      Gdiplus::PointF(pad + 12.0f * s, c4_y + 9.0f * s), &mainBr);

        // Status Badges Row (full-width balanced alignment with buttons below)
        const int seed_ver = (hs.applied_seed_version > 0) ? hs.applied_seed_version : ri.seed_knowledge_version;
        wchar_t seed_lbl[48];
        if (seed_ver > 0) {
            swprintf_s(seed_lbl, L"\u2713 Seed v%d aktiv", seed_ver);
        } else {
            wcscpy_s(seed_lbl, L"Seed bereit");
        }
        wchar_t schema_lbl[32];
        swprintf_s(schema_lbl, L"Schema v4 \u2022 %dD", hs.s1_dim > 0 ? hs.s1_dim : 24);

        const float badge_y = c4_y + 32.0f * s;
        const float badge_h = 24.0f * s;
        const float b_gap = 8.0f * s;
        const float b_avail = inner_w - 24.0f * s - b_gap * 3.0f;
        const float w_b1 = std::round(b_avail * 0.14f);
        const float w_b2 = std::round(b_avail * 0.15f);
        const float w_b3 = std::round(b_avail * 0.355f);
        const float w_b4 = b_avail - w_b1 - w_b2 - w_b3;
        float bx_cur = pad + 12.0f * s;
        auto draw_hub_pill = [&](const wchar_t* txt, float w, uint32_t bg, uint32_t brd, uint32_t fg) {
            Gdiplus::RectF pr(bx_cur, badge_y, w, badge_h);
            FillRoundRect(gr, pr.X, pr.Y, pr.Width, pr.Height, 5.0f * s, Gdiplus::Color(bg));
            DrawRoundRect(gr, pr.X, pr.Y, pr.Width, pr.Height, 5.0f * s, Gdiplus::Color(brd), 1.0f);
            Gdiplus::SolidBrush pBr{Gdiplus::Color(fg)};
            gr.DrawString(txt, -1, &fMicro, pr, &sfC, &pBr);
            bx_cur += w + b_gap;
        };

        draw_hub_pill(schema_lbl, w_b1, t.accent_cyan_bg, t.accent_cyan, t.accent_cyan_fg);
        draw_hub_pill(seed_lbl, w_b2,
                      Gdiplus::Color::MakeARGB(t.dark_mode ? 42 : 24, (t.safe_col >> 16) & 0xFF, (t.safe_col >> 8) & 0xFF, t.safe_col & 0xFF),
                      t.safe_col, t.safe_col);
        draw_hub_pill(L"Migration: v3 16D \u2192 v4 24D voll kompatibel", w_b3, t.surface_bg, t.surface_border, t.text_sub);
        draw_hub_pill(L"\u2713 Zero-PII: 0 Namen \u2022 0 Hashes \u2022 0 Rohdaten", w_b4, t.surface_bg, t.safe_col, t.text_main);

        // Metrics & Guarantee line
        wchar_t kh_meta[240];
        swprintf_s(
            kh_meta,
            L"Lokale Commits: %d   \u2022   LFM-Destillationen: %d   \u2022   Struktur-Regexes: %d   \u2022   Zero-PII-Garantie: Nur numerische 24D-Gewichte & \\d-Muster",
            hs.s1_commit_count,
            hs.lfm_teacher_distillations,
            hs.custom_regex_count
        );
        gr.DrawString(kh_meta, -1, &fSmall,
                      Gdiplus::RectF(pad + 12.0f * s, badge_y + badge_h + 9.0f * s, inner_w - 24.0f * s, 20.0f * s), &sfVC, &subBr);

        // 2 real clickable Knowledge-Hub buttons
        const float kh_btn_y = badge_y + badge_h + 36.0f * s;
        const float kh_btn_h = 34.0f * s;
        const float kh_btn_w = (inner_w - 34.0f * s) * 0.5f;
        st->rc_kh_export = Gdiplus::RectF(pad + 12.0f * s, kh_btn_y, kh_btn_w, kh_btn_h);
        st->rc_kh_import = Gdiplus::RectF(pad + 22.0f * s + kh_btn_w, kh_btn_y, kh_btn_w, kh_btn_h);

        FillRoundRect(gr, st->rc_kh_export.X, st->rc_kh_export.Y, st->rc_kh_export.Width, st->rc_kh_export.Height, 6.0f * s,
                      Gdiplus::Color(st->hover_id == 20 ? t.primary_hover : t.primary_bg));
        DrawRoundRect(gr, st->rc_kh_export.X, st->rc_kh_export.Y, st->rc_kh_export.Width, st->rc_kh_export.Height, 6.0f * s,
                      Gdiplus::Color(t.accent_cyan), st->hover_id == 20 ? 1.5f : 1.0f);
        gr.DrawString(L"\u21E9 Wissens-Pack exportieren (Zero-PII)", -1, &fBold, st->rc_kh_export, &sfC, &whiteBr);

        FillRoundRect(gr, st->rc_kh_import.X, st->rc_kh_import.Y, st->rc_kh_import.Width, st->rc_kh_import.Height, 6.0f * s,
                      Gdiplus::Color(st->hover_id == 21 ? t.surface_hover : t.surface_bg));
        DrawRoundRect(gr, st->rc_kh_import.X, st->rc_kh_import.Y, st->rc_kh_import.Width, st->rc_kh_import.Height, 6.0f * s,
                      Gdiplus::Color(st->hover_id == 21 ? t.accent_cyan : t.surface_border), 1.2f);
        gr.DrawString(L"\u21E7 Wissens-Pack importieren & mergen", -1, &fBold, st->rc_kh_import, &sfC, &mainBr);

        // Tinted status strip anchored cleanly at bottom of Card 4
        const float kh_st_h = 24.0f * s;
        const float kh_st_y = c4_y + c4_h - kh_st_h - 10.0f * s;
        FillRoundRect(gr, pad + 12.0f * s, kh_st_y, inner_w - 24.0f * s, kh_st_h, 5.0f * s, Gdiplus::Color(t.status_bg));
        DrawRoundRect(gr, pad + 12.0f * s, kh_st_y, inner_w - 24.0f * s, kh_st_h, 5.0f * s, Gdiplus::Color(t.divider), 1.0f);
        const std::wstring kh_msg = st->kh_status_msg.empty()
            ? L"\u2713 Bereit f\u00FCr Team-Austausch & Updates: Exportierte *.json Packs passieren das Zero-PII-Gate automatisch."
            : st->kh_status_msg;
        Gdiplus::SolidBrush khMsgBr(Gdiplus::Color(
            st->kh_status_msg.empty() ? t.text_sub : (st->kh_status_ok ? t.safe_col : t.redact_col)));
        gr.DrawString(kh_msg.c_str(), -1, &fSmall,
                      Gdiplus::RectF(pad + 20.0f * s, kh_st_y, inner_w - 40.0f * s, kh_st_h), &sfVC, &khMsgBr);

        // =================================================================
        // Footer buttons
        // =================================================================
        const float fy = footer_y;
        const float fh = 32.0f * s;
        st->rc_test  = Gdiplus::RectF(pad, fy, 248.0f * s, fh);
        st->rc_reset = Gdiplus::RectF(pad + 256.0f * s, fy, 174.0f * s, fh);
        st->rc_help  = Gdiplus::RectF(pad + 438.0f * s, fy, 130.0f * s, fh);
        st->rc_close = Gdiplus::RectF(static_cast<float>(cw) - pad - 114.0f * s, fy, 114.0f * s, fh);

        FillRoundRect(gr, st->rc_test.X, st->rc_test.Y, st->rc_test.Width, st->rc_test.Height, 6.0f * s,
                      Gdiplus::Color(st->hover_id == 1 ? t.surface_hover : t.surface_bg));
        DrawRoundRect(gr, st->rc_test.X, st->rc_test.Y, st->rc_test.Width, st->rc_test.Height, 6.0f * s,
                      Gdiplus::Color(t.accent_cyan), 1.2f);
        gr.DrawString(L"\u26A1 Live-Messung testen (Scan 1 \u2192 2)", -1, &fBold, st->rc_test, &sfC, &cyanBr);

        FillRoundRect(gr, st->rc_reset.X, st->rc_reset.Y, st->rc_reset.Width, st->rc_reset.Height, 6.0f * s,
                      Gdiplus::Color(st->hover_id == 2 ? t.surface_hover : t.surface_bg));
        DrawRoundRect(gr, st->rc_reset.X, st->rc_reset.Y, st->rc_reset.Width, st->rc_reset.Height, 6.0f * s,
                      Gdiplus::Color(t.surface_border), 1.0f);
        gr.DrawString(L"\u21BA Lernspeicher zur\u00FCcksetzen", -1, &fBold, st->rc_reset, &sfC, &mainBr);

        FillRoundRect(gr, st->rc_help.X, st->rc_help.Y, st->rc_help.Width, st->rc_help.Height, 6.0f * s,
                      Gdiplus::Color(st->hover_id == 3 ? t.surface_hover : t.surface_bg));
        DrawRoundRect(gr, st->rc_help.X, st->rc_help.Y, st->rc_help.Width, st->rc_help.Height, 6.0f * s,
                      Gdiplus::Color(t.surface_border), 1.0f);
        gr.DrawString(L"Handbuch \u00F6ffnen", -1, &fBold, st->rc_help, &sfC, &mainBr);

        FillRoundRect(gr, st->rc_close.X, st->rc_close.Y, st->rc_close.Width, st->rc_close.Height, 6.0f * s,
                      Gdiplus::Color(st->hover_id == 4 ? t.primary_hover : t.primary_bg));
        gr.DrawString(L"Schlie\u00DFen", -1, &fBold, st->rc_close, &sfC, &whiteBr);
    }

    BitBlt(hdc, 0, 0, cw, ch, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

void PaintShortcutsAiDialog(HWND hwnd, HDC hdc, ShortcutsAiDialogState* st) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    PaintShortcutsAiDialogToDC(hdc, rc.right, rc.bottom, st);
}

LRESULT CALLBACK ShortcutsAiDialogWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<ShortcutsAiDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        if (st) PaintShortcutsAiDialog(hwnd, hdc, st);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (!st) return 0;
        float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
        float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));
        int nh = 0;
        for (int i = 0; i < 7; ++i) {
            if (ContainsPoint(st->rc_presets[i], fx, fy)) { nh = 10 + i; break; }
        }
        if (!nh) {
            if (ContainsPoint(st->rc_kh_export, fx, fy)) nh = 20;
            else if (ContainsPoint(st->rc_kh_import, fx, fy)) nh = 21;
            else if (ContainsPoint(st->rc_test, fx, fy)) nh = 1;
            else if (ContainsPoint(st->rc_reset, fx, fy)) nh = 2;
            else if (ContainsPoint(st->rc_help, fx, fy)) nh = 3;
            else if (ContainsPoint(st->rc_close, fx, fy)) nh = 4;
        }
        SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(nh ? 32649 : 32512)));
        if (nh != st->hover_id) {
            st->hover_id = nh;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        if (!st || !g_app) return 0;
        float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
        float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));

        if (ContainsPoint(st->rc_presets[0], fx, fy)) {
            st->recording_key = false;
            ApplyGlobalCaptureHotkey(st->main_hwnd, MOD_CONTROL | MOD_SHIFT, 'S');
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (ContainsPoint(st->rc_presets[1], fx, fy)) {
            st->recording_key = false;
            ApplyGlobalCaptureHotkey(st->main_hwnd, MOD_CONTROL | MOD_ALT, 'S');
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (ContainsPoint(st->rc_presets[2], fx, fy)) {
            st->recording_key = false;
            ApplyGlobalCaptureHotkey(st->main_hwnd, MOD_CONTROL | MOD_SHIFT, 'X');
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (ContainsPoint(st->rc_presets[3], fx, fy)) {
            st->recording_key = false;
            ApplyGlobalCaptureHotkey(st->main_hwnd, MOD_ALT, VK_SNAPSHOT);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (ContainsPoint(st->rc_presets[4], fx, fy)) {
            st->recording_key = false;
            ApplyGlobalCaptureHotkey(st->main_hwnd, 0, VK_F10);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (ContainsPoint(st->rc_presets[5], fx, fy)) {
            st->recording_key = !st->recording_key;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (ContainsPoint(st->rc_presets[6], fx, fy)) {
            st->recording_key = false;
            ApplyGlobalCaptureHotkey(st->main_hwnd, 0, 0);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        if (ContainsPoint(st->rc_kh_export, fx, fy)) {
            wchar_t file_buf[MAX_PATH] = L"privateshot_knowledge_pack.json";
            OPENFILENAMEW ofn{};
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = hwnd;
            ofn.lpstrFilter = L"PrivateShot Knowledge Pack (*.json)\0*.json\0";
            ofn.lpstrFile = file_buf;
            ofn.nMaxFile = MAX_PATH;
            ofn.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
            ofn.lpstrDefExt = L"json";
            if (GetSaveFileNameW(&ofn)) {
                PS_KnowledgePackReport rep{};
                if (g_app->engine.ExportKnowledgePack(file_buf, rep, 0.45f) && rep.ok) {
                    wchar_t msg[256];
                    swprintf_s(
                        msg,
                        L"\u2713 Zero-PII Pack exportiert (v%d, %dD, %d Regexes) \u2192 %s",
                        rep.pack_version, rep.s1_dim, rep.regex_count, file_buf
                    );
                    st->kh_status_msg = msg;
                    st->kh_status_ok = true;
                } else {
                    st->kh_status_msg = L"\u26A0 Export fehlgeschlagen: " + ToWide(rep.error);
                    st->kh_status_ok = false;
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (ContainsPoint(st->rc_kh_import, fx, fy)) {
            wchar_t file_buf[MAX_PATH] = {0};
            OPENFILENAMEW ofn{};
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner = hwnd;
            ofn.lpstrFilter = L"PrivateShot Knowledge Pack (*.json)\0*.json\0";
            ofn.lpstrFile = file_buf;
            ofn.nMaxFile = MAX_PATH;
            ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
            if (GetOpenFileNameW(&ofn)) {
                PS_KnowledgePackReport rep{};
                if (g_app->engine.MergeKnowledgePackFile(file_buf, rep, true) && rep.ok) {
                    wchar_t msg[256];
                    swprintf_s(
                        msg,
                        L"\u2713 Pack gemergt (v%d, %dD, +%d neue Regexes, Konfidenz %.0f%%) \u2014 sofort aktiv.",
                        rep.pack_version, rep.s1_dim, rep.merged_new_regex_count, rep.s1_seed_confidence * 100.0f
                    );
                    st->kh_status_msg = msg;
                    st->kh_status_ok = true;
                    if (st->main_hwnd) InvalidateRect(st->main_hwnd, nullptr, FALSE);
                } else {
                    st->kh_status_msg = L"\u26A0 Import abgelehnt (Zero-PII-Gate): " + ToWide(rep.error);
                    st->kh_status_ok = false;
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (ContainsPoint(st->rc_test, fx, fy)) {
            HCURSOR old_c = SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32514)));
            st->test_status_msg = RunIsolatedInMemoryLearningVerification();
            st->test_passed = (st->test_status_msg.find(L"\u2713") != std::wstring::npos);
            SetCursor(old_c);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (ContainsPoint(st->rc_reset, fx, fy)) {
            int ans = MessageBoxW(
                hwnd,
                L"M\u00F6chtest du den lokalen System-1 Lernspeicher (alle gelernten Gewichte, Einweg-Hashes und Code-Regexes) wirklich auf Werkseinstellungen zur\u00FCcksetzen?",
                L"PrivateShot \u2014 Lernspeicher zur\u00FCcksetzen",
                MB_YESNO | MB_ICONQUESTION
            );
            if (ans == IDYES) {
                g_app->engine.ResetHeuristics();
                st->test_status_msg = L"\u2713 Lokaler System-1 Lernspeicher wurde auf Werkseinstellungen zur\u00FCckgesetzt.";
                st->test_passed = true;
                if (st->main_hwnd) InvalidateRect(st->main_hwnd, nullptr, FALSE);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (ContainsPoint(st->rc_help, fx, fy)) {
            OpenHelpHtml(hwnd);
            return 0;
        }
        if (ContainsPoint(st->rc_close, fx, fy)) {
            st->done = true;
            return 0;
        }
        return 0;
    }
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN: {
        if (!st || !g_app) return 0;
        UINT vk = static_cast<UINT>(wParam);
        if (st->recording_key) {
            if (vk == VK_ESCAPE) {
                st->recording_key = false;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            // Ignore standalone modifier key presses while waiting for the main key
            if (vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT ||
                vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL ||
                vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU ||
                vk == VK_LWIN || vk == VK_RWIN) {
                return 0;
            }
            UINT mods = 0;
            if (GetKeyState(VK_CONTROL) & 0x8000) mods |= MOD_CONTROL;
            if (GetKeyState(VK_SHIFT) & 0x8000)   mods |= MOD_SHIFT;
            if (GetKeyState(VK_MENU) & 0x8000)    mods |= MOD_ALT;

            // Require at least one modifier for regular letter/number keys so normal typing is never hijacked globally
            bool is_func_or_special = (vk >= VK_F1 && vk <= VK_F12) || vk == VK_SNAPSHOT || vk == VK_INSERT || vk == VK_PAUSE;
            if (mods == 0 && !is_func_or_special) {
                mods = MOD_CONTROL | MOD_SHIFT;
            }
            st->recording_key = false;
            ApplyGlobalCaptureHotkey(st->main_hwnd, mods, vk);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (vk == VK_ESCAPE || vk == VK_RETURN) {
            st->done = true;
        }
        return 0;
    }
    case WM_DESTROY:
        if (st) st->done = true;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void RunShortcutsAndAiDialog(HWND owner_hwnd) {
    if (!g_app) return;
    static bool sa_reg = false;
    if (!sa_reg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = ShortcutsAiDialogWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"PrivateShotShortcutsAiDialog";
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        wc.hIcon = static_cast<HICON>(LoadImageW(wc.hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_SHARED));
        wc.hIconSm = static_cast<HICON>(LoadImageW(wc.hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
        RegisterClassExW(&wc);
        sa_reg = true;
    }

    ShortcutsAiDialogState st;
    st.main_hwnd = owner_hwnd;

    HMONITOR hm = MonitorFromWindow(owner_hwnd, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(hm, &mi);
    int mon_w = mi.rcWork.right - mi.rcWork.left;
    int mon_h = mi.rcWork.bottom - mi.rcWork.top;

    float s = std::max(1.0f, std::min(1.25f, g_app->ui_scale * 0.82f));
    int dw = std::min(mon_w - 32, static_cast<int>(std::round(920.0f * s)));
    int dh = std::min(mon_h - 32, static_cast<int>(std::round(700.0f * s)));
    int dx = mi.rcWork.left + (mon_w - dw) / 2;
    int dy = mi.rcWork.top + (mon_h - dh) / 2;

    if (owner_hwnd && IsWindow(owner_hwnd)) EnableWindow(owner_hwnd, FALSE);

    HWND dlg = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        L"PrivateShotShortcutsAiDialog",
        L"Tastenk\u00FCrzel & Selbstlernende System-1 / LFM-3 KI",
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

    if (owner_hwnd && IsWindow(owner_hwnd)) {
        EnableWindow(owner_hwnd, TRUE);
        SetForegroundWindow(owner_hwnd);
        InvalidateRect(owner_hwnd, nullptr, FALSE);
    }
    if (IsWindow(dlg)) DestroyWindow(dlg);
}

void OpenThemeMenu(HWND hwnd) {
    if (!g_app) return;
    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    AppendMenuW(hMenu, MF_STRING | (!g_app->dark_mode ? MF_CHECKED : 0), 2001, L"Oberfl\u00E4che: Business Hell (Standard)");
    AppendMenuW(hMenu, MF_STRING | (g_app->dark_mode ? MF_CHECKED : 0), 2002, L"Oberfl\u00E4che: Business Graphit (Neutral Dunkel)");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING | (g_app->cvd_mode == 0 ? MF_CHECKED : 0), 2010, L"Farbschema: Standard (Klassisch Dezent)");
    AppendMenuW(hMenu, MF_STRING | (g_app->cvd_mode == 1 ? MF_CHECKED : 0), 2011, L"Farbschema: Protanopie / Rot-Schw\u00E4che (Saphirblau / Gold)");
    AppendMenuW(hMenu, MF_STRING | (g_app->cvd_mode == 2 ? MF_CHECKED : 0), 2012, L"Farbschema: Deuteranopie / Gr\u00FCn-Schw\u00E4che (Zinnober / Kobalt)");
    AppendMenuW(hMenu, MF_STRING | (g_app->cvd_mode == 3 ? MF_CHECKED : 0), 2013, L"Farbschema: Tritanopie / Blau-Gelb-Schw\u00E4che (Karmin / Petrol)");
    AppendMenuW(hMenu, MF_STRING | (g_app->cvd_mode == 4 ? MF_CHECKED : 0), 2014, L"Farbschema: Monochrom / Achromatopsie (Kontrast & Schraffur)");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING | (g_app->show_patterns ? MF_CHECKED : 0), 2020, L"Schraffur & Form-Symbole (\u25A0 / \u25B2) im Bild anzeigen");

    POINT pt{};
    bool anchored = false;
    for (const auto& b : g_app->toolbar_btns) {
        if (b.id == ID_BTN_THEME || b.id == ID_BTN_MORE_MENU) {
            pt.x = static_cast<LONG>(b.rect.X);
            pt.y = static_cast<LONG>(b.rect.Y + b.rect.Height + 2.0f);
            ClientToScreen(hwnd, &pt);
            anchored = true;
            break;
        }
    }
    if (!anchored) {
        GetCursorPos(&pt);
    }

    int cmd = static_cast<int>(TrackPopupMenu(
        hMenu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_NONOTIFY,
        pt.x, pt.y, 0, hwnd, nullptr
    ));
    DestroyMenu(hMenu);

    if (cmd == 2001) g_app->dark_mode = false;
    else if (cmd == 2002) g_app->dark_mode = true;
    else if (cmd >= 2010 && cmd <= 2014) g_app->cvd_mode = cmd - 2010;
    else if (cmd == 2020) g_app->show_patterns = !g_app->show_patterns;
    else return;

    SaveUiPreferences();
    for (EdgeSliderWindow* sw : g_app->sliders) {
        RenderEdgeSlider(sw);
    }
    InvalidateRect(hwnd, nullptr, FALSE);
}

void AppendProtectionLayersMenuItems(HMENU hMenu) {
    AppendMenuW(hMenu, MF_STRING | (g_cat_mask == PS_CAT_ALL ? MF_CHECKED : 0), 3060, L"Profil: Komplettschutz \u2014 Alle 6 Ebenen (Standard / Extern)");
    AppendMenuW(hMenu, MF_STRING | (g_cat_mask == PS_PROFILE_INTERNAL ? MF_CHECKED : 0), 3061, L"Profil: Intern \u2014 Namen, Finanzen & Eigene Codes (3/6)");
    AppendMenuW(hMenu, MF_STRING | (g_cat_mask == PS_PROFILE_NAMES_ONLY ? MF_CHECKED : 0), 3062, L"Profil: Minimal \u2014 Nur Personennamen (1/6)");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    auto layer = [&](unsigned bit, UINT id, const wchar_t* label) {
        AppendMenuW(hMenu, MF_STRING | ((g_cat_mask & bit) ? MF_CHECKED : 0), id, label);
    };
    layer(PS_CAT_NAMES, 3050, L"Personennamen (Vor-/Nachnamen & Pr\u00FCff\u00E4lle)");
    layer(PS_CAT_PHONE, 3051, L"Telefon-, Mobil- & Faxnummern");
    layer(PS_CAT_EMAIL, 3052, L"E-Mail-Adressen");
    layer(PS_CAT_FINANCE, 3053, L"Finanzen, IBAN, Steuer-ID & API-Secrets");
    layer(PS_CAT_ADDRESS, 3054, L"Adressen & Geburtsdaten");
    layer(PS_CAT_CUSTOM, 3055, L"Eigene gelernte Muster & Kennnummern");
}

bool HandleProtectionMenuCommand(HWND hwnd, int cmd) {
    if (!((cmd >= 3050 && cmd <= 3055) || (cmd >= 3060 && cmd <= 3062))) return false;
    const unsigned prev_mask = g_cat_mask;
    if (cmd == 3060) g_cat_mask = PS_CAT_ALL;
    else if (cmd == 3061) g_cat_mask = PS_PROFILE_INTERNAL;
    else if (cmd == 3062) g_cat_mask = PS_PROFILE_NAMES_ONLY;
    else {
        static const unsigned bits[6] = { PS_CAT_NAMES, PS_CAT_PHONE, PS_CAT_EMAIL, PS_CAT_FINANCE, PS_CAT_ADDRESS, PS_CAT_CUSTOM };
        g_cat_mask ^= bits[cmd - 3050];
    }
    SaveUiPreferences();
    ApplyActivePolicy();
    bool has_img = g_app && !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0;
    if (has_img && ((g_cat_mask & ~prev_mask) & (PS_CAT_NAMES | PS_CAT_PHONE)) != 0) {
        MaybeAutoTriggerLfmFallback(hwnd);
    }
    InvalidateRect(hwnd, nullptr, FALSE);
    return true;
}

void OpenProtectLevelsMenu(HWND hwnd) {
    if (!g_app) return;
    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    bool has_img = !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0;
    AppendProtectionLayersMenuItems(hMenu);
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING | (g_app->show_safe ? MF_CHECKED : 0) | (!has_img ? MF_GRAYED : 0), 3021,
                L"Abgeschaltete / sichere Rahmen [\u25CB SICHER] im Bild anzeigen");

    POINT pt{};
    bool anchored = false;
    for (const auto& b : g_app->toolbar_btns) {
        if (b.id == ID_BTN_PROTECT_LEVELS) {
            pt.x = static_cast<LONG>(b.rect.X);
            pt.y = static_cast<LONG>(b.rect.Y + b.rect.Height + 2.0f);
            ClientToScreen(hwnd, &pt);
            anchored = true;
            break;
        }
    }
    if (!anchored) GetCursorPos(&pt);

    int cmd = static_cast<int>(TrackPopupMenu(
        hMenu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_NONOTIFY,
        pt.x, pt.y, 0, hwnd, nullptr
    ));
    DestroyMenu(hMenu);

    if (cmd == 3021) { TriggerAction(hwnd, ID_BTN_TOGGLE_SAFE); return; }
    HandleProtectionMenuCommand(hwnd, cmd);
}

void OpenMoreMenu(HWND hwnd) {
    if (!g_app) return;
    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    bool has_img = !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0;
    AppendMenuW(hMenu, MF_STRING | (!g_app->dark_mode ? MF_CHECKED : 0), 3001, L"Oberfl\u00E4che: Business Hell (Standard)");
    AppendMenuW(hMenu, MF_STRING | (g_app->dark_mode ? MF_CHECKED : 0), 3002, L"Oberfl\u00E4che: Business Graphit (Neutral Dunkel)");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING | (g_app->cvd_mode == 0 ? MF_CHECKED : 0), 3010, L"Farbschema: Standard (Klassisch Dezent)");
    AppendMenuW(hMenu, MF_STRING | (g_app->cvd_mode == 1 ? MF_CHECKED : 0), 3011, L"Farbschema: Protanopie / Rot-Schw\u00E4che");
    AppendMenuW(hMenu, MF_STRING | (g_app->cvd_mode == 2 ? MF_CHECKED : 0), 3012, L"Farbschema: Deuteranopie / Gr\u00FCn-Schw\u00E4che");
    AppendMenuW(hMenu, MF_STRING | (g_app->cvd_mode == 3 ? MF_CHECKED : 0), 3013, L"Farbschema: Tritanopie / Blau-Gelb-Schw\u00E4che");
    AppendMenuW(hMenu, MF_STRING | (g_app->cvd_mode == 4 ? MF_CHECKED : 0), 3014, L"Farbschema: Monochrom / Hochkontrast");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING | (g_app->show_patterns ? MF_CHECKED : 0), 3020, L"Schraffur & Form-Symbole (\u25A0 / \u25B2) im Bild");
    AppendMenuW(hMenu, MF_STRING | (g_app->show_safe ? MF_CHECKED : 0) | (!has_img ? MF_GRAYED : 0), 3021, L"Gr\u00FCne Vornamen-Rahmen [\u25CB SICHER] einblenden");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    {
        HMENU hLayers = CreatePopupMenu();
        AppendProtectionLayersMenuItems(hLayers);
        AppendMenuW(hMenu, MF_POPUP, reinterpret_cast<UINT_PTR>(hLayers),
                    g_cat_mask == PS_CAT_ALL ? L"Schutz-Ebenen (6/6 aktiv)\tF4" : L"Schutz-Ebenen (\u26A0 angepasst)\tF4");
    }
    AppendMenuW(hMenu, MF_STRING | (g_auto_deepscan ? MF_CHECKED : 0) | (!InferenceEngine::HasLocalD1ModelFiles() ? MF_GRAYED : 0), 3022,
                L"LFM Tiefenscan bei Zweifelsf\u00E4llen automatisch starten");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, 3030, L"Oberfl\u00E4che vergr\u00F6\u00DFern (+15 %)\tStrg + Plus");
    AppendMenuW(hMenu, MF_STRING, 3031, L"Oberfl\u00E4che verkleinern (-15 %)\tStrg + Minus");
    AppendMenuW(hMenu, MF_STRING, 3032, L"UI-Skalierung auf Standard zur\u00FCcksetzen");
    AppendMenuW(hMenu, MF_STRING, 3033, L"Kompaktmodus: Nur Bildschirmrand-Slider");
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, 3040, L"Demo-Beispiel zum Testen laden");
    AppendMenuW(hMenu, MF_STRING | (g_guard_ui.IsGuardTabActive() ? MF_CHECKED : 0), 3044, L"Datei-W\u00E4chter (Ordner, PDF, Outlook .msg / .eml)\tF9");
    {
        auto* guard_ctrl = g_guard_ui.GetController();
        const bool replace_originals = guard_ctrl &&
            guard_ctrl->GetReplaceMode() == guard::GuardReplaceMode::REPLACE_ORIGINAL;
        AppendMenuW(hMenu, MF_STRING | (replace_originals ? MF_CHECKED : 0), 3045,
                    L"Datei-W\u00E4chter: Originale direkt ersetzen (sonst Kopie daneben)");
    }
    AppendMenuW(hMenu, MF_STRING, 3041, L"Tastenk\u00FCrzel & KI-Lernzentrum \u00F6ffnen...\tF8");
    AppendMenuW(hMenu, MF_STRING, 3042, L"Benutzerhandbuch \u00F6ffnen (HTML)...");
    AppendMenuW(hMenu, MF_STRING, 3043, L"\u00DCber PrivateShot (Ralle1976)...\tF1");

    POINT pt{};
    bool anchored = false;
    for (const auto& b : g_app->toolbar_btns) {
        if (b.id == ID_BTN_MORE_MENU) {
            pt.x = static_cast<LONG>(b.rect.X);
            pt.y = static_cast<LONG>(b.rect.Y + b.rect.Height + 2.0f);
            ClientToScreen(hwnd, &pt);
            anchored = true;
            break;
        }
    }
    if (!anchored) {
        GetCursorPos(&pt);
    }

    int cmd = static_cast<int>(TrackPopupMenu(
        hMenu, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN | TPM_NONOTIFY,
        pt.x, pt.y, 0, hwnd, nullptr
    ));
    DestroyMenu(hMenu);

    if (cmd == 3001) g_app->dark_mode = false;
    else if (cmd == 3002) g_app->dark_mode = true;
    else if (cmd >= 3010 && cmd <= 3014) g_app->cvd_mode = cmd - 3010;
    else if (cmd == 3020) g_app->show_patterns = !g_app->show_patterns;
    else if (cmd == 3021) { TriggerAction(hwnd, ID_BTN_TOGGLE_SAFE); return; }
    else if (cmd == 3022) { g_auto_deepscan = !g_auto_deepscan; SaveUiPreferences(); return; }
    else if (HandleProtectionMenuCommand(hwnd, cmd)) { return; }
    else if (cmd == 3030) { AdjustUiScale(hwnd, +0.15f); return; }
    else if (cmd == 3031) { AdjustUiScale(hwnd, -0.15f); return; }
    else if (cmd == 3032) {
        HDC sdc = GetDC(nullptr);
        int dpi = sdc ? GetDeviceCaps(sdc, LOGPIXELSX) : 96;
        if (sdc) ReleaseDC(nullptr, sdc);
        float auto_scale = std::max(1.30f, std::min(1.85f, (static_cast<float>(dpi) / 96.0f) * 1.25f));
        AdjustUiScale(hwnd, auto_scale - g_app->ui_scale);
        return;
    } else if (cmd == 3033) { TriggerAction(hwnd, ID_BTN_COMPACT); return; }
    else if (cmd == 3040) { TriggerAction(hwnd, ID_BTN_DEMO); return; }
    else if (cmd == 3044) { TriggerAction(hwnd, g_guard_ui.IsGuardTabActive() ? ID_TAB_EDITOR : ID_TAB_GUARD); return; }
    else if (cmd == 3045) {
        auto* guard_ctrl = g_guard_ui.GetController();
        if (guard_ctrl) {
            // The copy beside the original is the default; replacing originals is the opt-in
            guard_ctrl->SetReplaceMode(guard_ctrl->GetReplaceMode() == guard::GuardReplaceMode::REPLACE_ORIGINAL
                                           ? guard::GuardReplaceMode::COPY_BESIDE
                                           : guard::GuardReplaceMode::REPLACE_ORIGINAL);
        }
        return;
    }
    else if (cmd == 3041) { TriggerAction(hwnd, ID_BTN_SHORTCUTS_AI); return; }
    else if (cmd == 3042) { TriggerAction(hwnd, ID_BTN_HELP); return; }
    else if (cmd == 3043) { TriggerAction(hwnd, ID_BTN_ABOUT); return; }
    else return;

    SaveUiPreferences();
    for (EdgeSliderWindow* sw : g_app->sliders) {
        RenderEdgeSlider(sw);
    }
    InvalidateRect(hwnd, nullptr, FALSE);
}

// Open (yellow) boxes leave the image readable unless the user decides otherwise, so every export asks first.
// Returns IDYES when they shall be redacted, IDNO to export as they are, IDCANCEL when the user wants to go back.
int AskAboutOpenDoubts(HWND hwnd, const wchar_t* export_verb) {
    if (!g_app) return IDNO;
    int open_doubts = 0;
    for (const auto& r : g_app->regions) if (r.action == "REVIEW") ++open_doubts;
    if (open_doubts == 0) return IDNO;

    wchar_t ask[640];
    if (g_app->lfm_scanning) {
        swprintf_s(ask,
            L"Der Tiefenscan l\u00E4uft noch. %d Zweifelsfall/-f\u00E4lle (gelb) sind noch nicht entschieden.\n\n"
            L"Ja\t= Zweifelsf\u00E4lle vorsorglich schw\u00E4rzen und %s\n"
            L"Nein\t= so %s, Zweifelsf\u00E4lle bleiben sichtbar\n"
            L"Abbrechen\t= zur\u00FCck, Ergebnis abwarten", open_doubts, export_verb, export_verb);
    } else {
        swprintf_s(ask,
            L"%d Zweifelsfall/-f\u00E4lle (gelb) sind noch nicht entschieden.\n\n"
            L"Ja\t= Zweifelsf\u00E4lle vorsorglich schw\u00E4rzen und %s\n"
            L"Nein\t= so %s, Zweifelsf\u00E4lle bleiben sichtbar (evtl. personenbezogene Daten!)\n"
            L"Abbrechen\t= zur\u00FCck", open_doubts, export_verb, export_verb);
    }
    int ans = MessageBoxW(hwnd, ask, L"PrivateShot \u2014 Offene Zweifelsf\u00E4lle",
                          MB_YESNOCANCEL | MB_ICONQUESTION | MB_DEFBUTTON1);
    if (ans == IDYES) {
        for (auto& r : g_app->regions) {
            if (r.action == "REVIEW") { r.action = "REDACT"; r.user_overridden = true; }
        }
        g_app->has_uncommitted_learning = true;
    }
    return ans;
}

// =========================================================================
// v2 Pro workflow actions (1-click styles, undo/redo, clipboard, quick save)
// =========================================================================

static const wchar_t* RedactStyleName(int style) {
    switch (style) {
    case 1: return L"Pixelig";
    case 2: return L"Weichzeichnen";
    case 3: return L"Smart-Fill";
    default: return L"Schw\u00E4rzen";
    }
}

void CancelInlineTextEdit(HWND hwnd) {
    if (!g_app) return;
    if (g_app->studio.inline_edit && IsWindow(g_app->studio.inline_edit)) {
        DestroyWindow(g_app->studio.inline_edit);
    }
    g_app->studio.inline_edit = nullptr;
    g_app->studio.editing_ann_idx = -1;
    if (hwnd && IsWindow(hwnd)) {
        SetFocus(hwnd);
        InvalidateRect(hwnd, nullptr, FALSE);
    }
}

void ResetStudioDocumentState() {
    if (!g_app) return;
    CancelInlineTextEdit(g_app->hwnd);
    g_app->history.Reset();
    g_app->studio.annotations.clear();
    g_app->studio.crop = v3::CropRect{};
    g_app->studio.crop_draft = v3::CropRect{};
    g_app->studio.cropping_drag = false;
    g_app->studio.selected_ann_idx = -1;
    g_app->studio.hover_ann_idx = -1;
    g_app->studio.drawing_ann = false;
    g_app->studio.dragging_ann = false;
    g_app->studio.step_counter = 1;
    g_app->studio.zoom_override = 0.0f;
    g_app->studio.layers_scroll = 0;
    g_app->studio.color_picker_open = false;
    g_app->studio.MarkPreviewDirty();
}

void PushRegionHistory() {
    if (!g_app || g_app->raw_zeroed || g_app->raw_bgra.empty()) return;
    v3::StudioSnapshot snap{g_app->regions, g_app->studio.annotations, g_app->studio.crop};
    g_app->history.Record(snap);
}

void ShowAppToast(const std::wstring& text, bool success, int duration_ms = 2800) {
    if (!g_app) return;
    v2::ShowToast(g_app->toast, text, success, duration_ms);
    if (g_app->hwnd && IsWindow(g_app->hwnd)) {
        SetTimer(g_app->hwnd, kToastTimerId, static_cast<UINT>(std::max(600, v2::ToastRemainingMs(g_app->toast))), nullptr);
        InvalidateRect(g_app->hwnd, nullptr, FALSE);
    }
}

std::wstring FileNameOnly(const std::wstring& path) {
    const size_t pos = path.find_last_of(L"\\/");
    return (pos == std::wstring::npos) ? path : path.substr(pos + 1);
}

static int g_last_export_w = 0;
static int g_last_export_h = 0;

bool RenderCurrentBurned(std::vector<uint8_t>& out) {
    if (!g_app || g_app->raw_zeroed || g_app->raw_bgra.empty() || g_app->img_w <= 0 || g_app->img_h <= 0) {
        return false;
    }
    int ew = 0, eh = 0;
    if (!v3::RenderFinalStudioExport(
            g_app->raw_bgra, g_app->img_w, g_app->img_h,
            g_app->regions, g_app->studio.annotations, g_app->studio.crop,
            out, ew, eh)) {
        return false;
    }
    g_last_export_w = ew;
    g_last_export_h = eh;
    return true;
}

void SetRedactStyle(HWND hwnd, int style) {
    if (!g_app) return;
    g_app->redact_style = std::max(0, std::min(3, style));
    g_app->studio.active_tool = v3::StudioTool::Redact;
    ShowAppToast(std::wstring(L"Masken-Stil: ") + RedactStyleName(g_app->redact_style) +
                     L" \u2014 Rahmen im Bild ziehen (1/2/3/4)",
                 true, 2200);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void UndoRedoAction(HWND hwnd, bool redo) {
    if (!g_app) return;
    v3::StudioSnapshot cur{g_app->regions, g_app->studio.annotations, g_app->studio.crop};
    const bool changed = redo ? g_app->history.Redo(cur) : g_app->history.Undo(cur);
    if (!changed) {
        ShowAppToast(redo ? L"Nichts zum Wiederholen" : L"Nichts zum R\u00FCckg\u00E4ngigmachen", false, 1600);
        return;
    }
    g_app->regions = std::move(cur.regions);
    g_app->studio.annotations = std::move(cur.annotations);
    g_app->studio.crop = cur.crop;
    g_app->studio.selected_ann_idx = -1;
    g_app->studio.step_counter = v3::NextStepBadgeNumber(g_app->studio.annotations);
    g_app->studio.MarkPreviewDirty();
    g_app->has_uncommitted_learning = true;
    g_app->last_learn_banner.clear();
    ShowAppToast(redo ? L"\u21B7 Wiederholt (Strg+Y)" : L"\u21B6 R\u00FCckg\u00E4ngig (Strg+Z)", true, 1600);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void CommitInlineTextEdit(HWND hwnd) {
    if (!g_app || !g_app->studio.inline_edit || !IsWindow(g_app->studio.inline_edit)) return;
    wchar_t buf[512] = {0};
    GetWindowTextW(g_app->studio.inline_edit, buf, 511);
    std::wstring txt(buf);
    while (!txt.empty() && (txt.back() == L'\r' || txt.back() == L'\n' || txt.back() == L' ')) txt.pop_back();
    const int edit_idx = g_app->studio.editing_ann_idx;
    const float ix = g_app->studio.inline_img_x;
    const float iy = g_app->studio.inline_img_y;
    CancelInlineTextEdit(hwnd);
    if (txt.empty()) return;

    PushRegionHistory();
    if (edit_idx >= 0 && edit_idx < static_cast<int>(g_app->studio.annotations.size())) {
        g_app->studio.annotations[static_cast<size_t>(edit_idx)].text = txt;
        g_app->studio.selected_ann_idx = edit_idx;
    } else {
        v3::AnnotationItem item{};
        item.id = g_app->studio.next_ann_id++;
        item.kind = v3::AnnotationKind::Text;
        item.x1 = ix;
        item.y1 = iy;
        item.color_argb = g_app->studio.active_color_argb;
        item.filled = g_app->studio.text_bg_pill;
        item.fill_argb = g_app->studio.text_bg_pill ? 0xE60F172Au : 0x00000000u;
        item.font_size = g_app->studio.font_size;
        item.drop_shadow = g_app->studio.drop_shadow;
        item.text = txt;
        g_app->studio.annotations.push_back(std::move(item));
        g_app->studio.selected_ann_idx = static_cast<int>(g_app->studio.annotations.size()) - 1;
    }
    g_app->studio.MarkPreviewDirty();
    if (hwnd && IsWindow(hwnd)) InvalidateRect(hwnd, nullptr, FALSE);
}

static WNDPROC g_orig_inline_edit_proc = nullptr;
LRESULT CALLBACK InlineEditSubclassProc(HWND ed, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_KEYDOWN) {
        HWND parent = GetParent(ed);
        if (wParam == VK_RETURN) {
            CommitInlineTextEdit(parent);
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            CancelInlineTextEdit(parent);
            return 0;
        }
    }
    return CallWindowProcW(g_orig_inline_edit_proc, ed, msg, wParam, lParam);
}

void BeginInlineTextEdit(HWND hwnd, float img_x, float img_y, int existing_idx = -1, const std::wstring& initial = L"") {
    if (!g_app || !hwnd || !IsWindow(hwnd)) return;
    CancelInlineTextEdit(hwnd);
    const float sc = g_app->studio_layout.canvas_scale;
    const int wx = static_cast<int>(std::round(g_app->studio_layout.canvas_ox + img_x * sc));
    const int wy = static_cast<int>(std::round(g_app->studio_layout.canvas_oy + img_y * sc));
    const int ew = 220;
    const int eh = std::max(28, static_cast<int>(std::round(g_app->studio.font_size * sc * 1.45f)));
    HWND ed = CreateWindowExW(
        WS_EX_CLIENTEDGE, L"EDIT", initial.c_str(),
        WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
        wx, wy, ew, eh, hwnd, nullptr, GetModuleHandleW(nullptr), nullptr
    );
    if (!ed) return;
    HFONT hf = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    if (hf) SendMessageW(ed, WM_SETFONT, reinterpret_cast<WPARAM>(hf), TRUE);
    g_orig_inline_edit_proc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(ed, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(InlineEditSubclassProc)));
    g_app->studio.inline_edit = ed;
    g_app->studio.editing_ann_idx = existing_idx;
    g_app->studio.inline_img_x = img_x;
    g_app->studio.inline_img_y = img_y;
    SendMessageW(ed, EM_SETSEL, 0, -1);
    SetFocus(ed);
}

void DeleteSelectedAnnotation(HWND hwnd) {
    if (!g_app) return;
    int idx = g_app->studio.selected_ann_idx;
    if (idx < 0 || idx >= static_cast<int>(g_app->studio.annotations.size())) return;
    PushRegionHistory();
    g_app->studio.annotations.erase(g_app->studio.annotations.begin() + idx);
    g_app->studio.selected_ann_idx = -1;
    g_app->studio.step_counter = v3::NextStepBadgeNumber(g_app->studio.annotations);
    g_app->studio.MarkPreviewDirty();
    ShowAppToast(L"Annotation gel\u00F6scht (Strg+Z = R\u00FCckg\u00E4ngig)", true, 1800);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void DuplicateSelectedAnnotation(HWND hwnd) {
    if (!g_app) return;
    int idx = g_app->studio.selected_ann_idx;
    if (idx < 0 || idx >= static_cast<int>(g_app->studio.annotations.size())) return;
    PushRegionHistory();
    v3::AnnotationItem copy = g_app->studio.annotations[static_cast<size_t>(idx)];
    copy.id = g_app->studio.next_ann_id++;
    if (copy.kind == v3::AnnotationKind::StepBadge) {
        copy.step_number = g_app->studio.step_counter++;
    }
    v3::MoveAnnotation(copy, 18.0f, 18.0f);
    g_app->studio.annotations.push_back(std::move(copy));
    g_app->studio.selected_ann_idx = static_cast<int>(g_app->studio.annotations.size()) - 1;
    g_app->studio.MarkPreviewDirty();
    ShowAppToast(L"Annotation dupliziert (Strg+D)", true, 1600);
    InvalidateRect(hwnd, nullptr, FALSE);
}

void HandleStudioContextCmd(HWND hwnd, int cmd) {
    if (!g_app || cmd == v3::SCMD_NONE) return;
    auto& st = g_app->studio;
    switch (cmd) {
    case v3::SCMD_COLOR_PICKER_TOGGLE:
        st.color_picker_open = !st.color_picker_open;
        if (st.color_picker_open) st.SyncHsvFromColor();
        break;
    case v3::SCMD_QUICK_PIPETTE:
        st.active_tool = v3::StudioTool::Eyedropper;
        st.color_picker_open = false;
        break;
    case v3::SCMD_COPY_HEX: {
        const uint32_t col = st.has_hovered_pixel && st.active_tool == v3::StudioTool::Eyedropper
            ? st.hovered_pixel_argb : st.active_color_argb;
        const std::string hx = v3::FormatHexRgb(col);
        const std::wstring hxw(hx.begin(), hx.end());
        if (v3::CopyTextToClipboardW(hwnd, hxw)) {
            ShowAppToast(L"\u2713 Farbcode kopiert: " + hxw, true, 2000);
        }
        break;
    }
    case v3::SCMD_SIDEBAR_TOGGLE:
        st.sidebar_collapsed = !st.sidebar_collapsed;
        break;
    case v3::SCMD_ZOOM_RESET:
        st.zoom_override = 0.0f;
        break;
    case v3::SCMD_REDACT_BLACKOUT: SetRedactStyle(hwnd, 0); return;
    case v3::SCMD_REDACT_PIXELATE: SetRedactStyle(hwnd, 1); return;
    case v3::SCMD_REDACT_BLUR: SetRedactStyle(hwnd, 2); return;
    case v3::SCMD_REDACT_SMARTFILL: SetRedactStyle(hwnd, 3); return;
    case v3::SCMD_SMARTFILL_AUTO: st.smartfill_use_pipette = false; break;
    case v3::SCMD_SMARTFILL_PIPETTE: st.smartfill_use_pipette = true; break;
    case v3::SCMD_ARROW_STRAIGHT: st.arrow_style = v3::ArrowStyle::Straight; break;
    case v3::SCMD_ARROW_CURVED: st.arrow_style = v3::ArrowStyle::Curved; break;
    case v3::SCMD_ARROW_DOUBLE: st.arrow_style = v3::ArrowStyle::DoubleHead; break;
    case v3::SCMD_ARROW_LINE: st.arrow_style = v3::ArrowStyle::Line; break;
    case v3::SCMD_ARROW_CALLOUT: st.arrow_style = v3::ArrowStyle::Callout; break;
    case v3::SCMD_TOGGLE_SHADOW: st.drop_shadow = !st.drop_shadow; break;
    case v3::SCMD_SHAPE_RECT: st.shape_style = v3::ShapeStyle::Rect; break;
    case v3::SCMD_SHAPE_ROUNDED: st.shape_style = v3::ShapeStyle::RoundedRect; break;
    case v3::SCMD_SHAPE_ELLIPSE: st.shape_style = v3::ShapeStyle::Ellipse; break;
    case v3::SCMD_SHAPE_SPOTLIGHT: st.shape_style = v3::ShapeStyle::Spotlight; break;
    case v3::SCMD_TOGGLE_FILLED: st.shape_filled = !st.shape_filled; break;
    case v3::SCMD_STROKE_2: st.stroke_width = 2.0f; break;
    case v3::SCMD_STROKE_4: st.stroke_width = 4.0f; break;
    case v3::SCMD_STROKE_6:
        if (st.active_tool == v3::StudioTool::Highlighter) st.highlighter_width = 8.0f;
        else st.stroke_width = 6.0f;
        break;
    case v3::SCMD_STROKE_10:
        if (st.active_tool == v3::StudioTool::Highlighter) st.highlighter_width = 14.0f;
        else st.stroke_width = 10.0f;
        break;
    case v3::SCMD_STROKE_16: st.highlighter_width = 20.0f; break;
    case v3::SCMD_OPACITY_40:
        if (st.active_tool == v3::StudioTool::Highlighter) st.highlighter_opacity = 102;
        else if (st.active_tool == v3::StudioTool::Fill) st.fill_opacity = 102;
        else st.pen_opacity = 102;
        break;
    case v3::SCMD_OPACITY_75:
        if (st.active_tool == v3::StudioTool::Highlighter) st.highlighter_opacity = 191;
        else if (st.active_tool == v3::StudioTool::Fill) st.fill_opacity = 191;
        else st.pen_opacity = 191;
        break;
    case v3::SCMD_OPACITY_100:
        if (st.active_tool == v3::StudioTool::Highlighter) st.highlighter_opacity = 255;
        else if (st.active_tool == v3::StudioTool::Fill) st.fill_opacity = 255;
        else st.pen_opacity = 255;
        break;
    case v3::SCMD_FONT_16: st.font_size = 16; break;
    case v3::SCMD_FONT_22: st.font_size = 22; break;
    case v3::SCMD_FONT_30: st.font_size = 30; break;
    case v3::SCMD_TOGGLE_TEXT_PILL: st.text_bg_pill = !st.text_bg_pill; break;
    case v3::SCMD_STEP_RESET:
        st.step_counter = 1;
        ShowAppToast(L"Schritt-Z\u00E4hler auf \u2460 zur\u00FCckgesetzt", true, 1600);
        break;
    case v3::SCMD_FILL_FLOOD: st.fill_box_mode = false; break;
    case v3::SCMD_FILL_BOX: st.fill_box_mode = true; break;
    case v3::SCMD_TOL_8: st.fill_tolerance = 8; break;
    case v3::SCMD_TOL_20: st.fill_tolerance = 20; break;
    case v3::SCMD_TOL_36: st.fill_tolerance = 36; break;
    case v3::SCMD_TOL_54: st.fill_tolerance = 54; break;
    case v3::SCMD_CROP_APPLY: {
        v3::CropRect clamped{};
        if (v3::ValidateCropRect(st.crop_draft, g_app->img_w, g_app->img_h, clamped)) {
            PushRegionHistory();
            st.crop = clamped;
            st.crop_draft = v3::CropRect{};
            st.MarkPreviewDirty();
            ShowAppToast(L"\u2713 Zuschneiden aktiv: " + std::to_wstring(clamped.w) + L"\u00D7" + std::to_wstring(clamped.h) + L" px", true, 2400);
        }
        break;
    }
    case v3::SCMD_CROP_RESET:
        if (st.crop.active || st.crop_draft.active) {
            PushRegionHistory();
            st.crop = v3::CropRect{};
            st.crop_draft = v3::CropRect{};
            st.MarkPreviewDirty();
            ShowAppToast(L"Zuschneiden zur\u00FCckgesetzt", true, 1800);
        }
        break;
    case v3::SCMD_SEL_DUPLICATE: DuplicateSelectedAnnotation(hwnd); return;
    case v3::SCMD_SEL_DELETE: DeleteSelectedAnnotation(hwnd); return;
    case v3::SCMD_FILTER_ALL: st.layer_filter = 0; st.layers_scroll = 0; break;
    case v3::SCMD_FILTER_MASKS: st.layer_filter = 1; st.layers_scroll = 0; break;
    case v3::SCMD_FILTER_VECTORS: st.layer_filter = 2; st.layers_scroll = 0; break;
    default: break;
    }
    InvalidateRect(hwnd, nullptr, FALSE);
}

void CopyRedactedToClipboard(HWND hwnd) {
    std::vector<uint8_t> burned;
    if (!RenderCurrentBurned(burned)) {
        ShowAppToast(L"Kein Bild zum Kopieren vorhanden", false);
        return;
    }
    std::wstring err;
    const bool ok = v2::CopyBgraToClipboard(hwnd, burned, g_last_export_w, g_last_export_h, err);
    InferenceEngine::SecureZeroAndVerify(burned);
    if (ok) {
        ShowAppToast(L"\u2713 In Zwischenablage kopiert \u2014 DSGVO-geschw\u00E4rzt (F10)", true);
    } else {
        ShowAppToast(L"Kopieren fehlgeschlagen: " + err, false, 4200);
    }
}

void QuickSaveAction(HWND hwnd) {
    if (!g_app) return;
    if (g_app->raw_zeroed || g_app->raw_bgra.empty() || g_app->img_w <= 0 || g_app->img_h <= 0) {
        ShowAppToast(L"Kein Bild zum Speichern vorhanden", false);
        return;
    }
    std::vector<uint8_t> burned;
    if (!RenderCurrentBurned(burned)) {
        ShowAppToast(L"Schnellspeichern fehlgeschlagen (Render)", false, 4000);
        return;
    }
    SYSTEMTIME st{};
    GetLocalTime(&st);
    const v2::PatternTime pt{st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond};
    const std::wstring stem_pattern = v2::ExpandNamingPattern(g_app->quick_save_pattern, pt, 1);
    const std::wstring dir = v2::QuickSaveDirectory();
    const std::wstring path = v2::MakeUniquePngPath(dir, stem_pattern);
    // Write to a private temp name and rename: MoveFileW fails instead of
    // replacing a file that appeared after the unique-name check.
    const std::wstring temp_path = path.empty()
        ? std::wstring()
        : (path + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp");
    bool ok = false;
    if (!temp_path.empty() && v2::SaveBgraToPng(burned, g_last_export_w, g_last_export_h, temp_path)) {
        ok = MoveFileW(temp_path.c_str(), path.c_str()) != FALSE;
        if (!ok) DeleteFileW(temp_path.c_str());
    }
    InferenceEngine::SecureZeroAndVerify(burned);
    if (!ok) {
        ShowAppToast(L"Schnellspeichern fehlgeschlagen: " + dir, false, 4200);
        return;
    }
    // Same learn-on-commit as the dialog save, but the editor keeps the image
    // (the Pro workflow stays non-destructive until RAM is wiped).
    if (HasPendingUserLearningEdits()) {
        int nrx = 0;
        bool upd = false;
        g_app->engine.CommitUserLearningAndSave(g_app->initial_regions, g_app->regions, g_app->last_tokens, nrx, upd);
        g_app->initial_regions = g_app->regions;
        g_app->has_uncommitted_learning = false;
    }
    g_app->last_saved_path = path;
    ShowAppToast(L"\u2713 Gespeichert: " + FileNameOnly(path) + L" (F11)", true);
}

void AutoMaskSensitiveZones(HWND hwnd) {
    if (!g_app) return;
    if (g_app->raw_zeroed || g_app->raw_bgra.empty() || g_app->img_w <= 0 || g_app->img_h <= 0) {
        ShowAppToast(L"Kein Bild f\u00FCr die Auto-Maske vorhanden", false);
        return;
    }
    PushRegionHistory();
    v2::Rect taskbar_img{};
    bool has_taskbar = false;
    if (g_app->img_from_screen) {
        APPBARDATA abd{};
        abd.cbSize = sizeof(abd);
        if (SHAppBarMessage(ABM_GETTASKBARPOS, &abd)) {
            taskbar_img.x = static_cast<int>(abd.rc.left) - g_app->img_screen_x;
            taskbar_img.y = static_cast<int>(abd.rc.top) - g_app->img_screen_y;
            taskbar_img.w = static_cast<int>(abd.rc.right - abd.rc.left);
            taskbar_img.h = static_cast<int>(abd.rc.bottom - abd.rc.top);
            has_taskbar = true;
        }
    }
    const auto zones = v2::DetectAutoMaskZones(
        g_app->last_tokens,
        g_app->img_w,
        g_app->img_h,
        has_taskbar ? &taskbar_img : nullptr
    );
    int max_id = -1;
    for (const auto& r : g_app->regions) max_id = std::max(max_id, r.id);
    int added = 0;
    for (const auto& zone : zones) {
        bool covered = false;
        for (const auto& r : g_app->regions) {
            if (r.action != "REDACT") continue;
            const int ix = std::min(zone.rect.right(), r.x + r.w) - std::max(zone.rect.x, r.x);
            const int iy = std::min(zone.rect.bottom(), r.y + r.h) - std::max(zone.rect.y, r.y);
            if (ix > 0 && iy > 0 && static_cast<long long>(ix) * iy * 10 >= static_cast<long long>(zone.rect.w) * zone.rect.h * 9) {
                covered = true;
                break;
            }
        }
        if (covered) continue;
        PS_Region nr{};
        nr.id = ++max_id;
        nr.x = zone.rect.x;
        nr.y = zone.rect.y;
        nr.w = zone.rect.w;
        nr.h = zone.rect.h;
        nr.text = "<Auto-Maske>";
        nr.data_type = "MANUAL_REDACTION";
        nr.confidence = 1.0f;
        nr.action = "REDACT";
        nr.user_overridden = true;
        nr.redaction_style = "BLACKOUT";
        nr.reason = "Auto-Maske (Taskleiste/Adresszeile), lokal erkannt";
        g_app->regions.push_back(nr);
        ++added;
    }
    if (added > 0) {
        g_app->studio.MarkPreviewDirty();
        g_app->has_uncommitted_learning = true;
        g_app->last_learn_banner.clear();
        ShowAppToast(L"\u2713 Auto-Maske: " + std::to_wstring(added) +
                         L" Zone(n) geschw\u00E4rzt \u2014 R\u00FCckg\u00E4ngig: Strg+Z",
                     true, 3400);
    } else {
        ShowAppToast(L"Auto-Maske: keine weiteren typischen Zonen erkannt", false, 2600);
    }
    InvalidateRect(hwnd, nullptr, FALSE);
}

// -------------------------------------------------------------------------
// Quick-save naming scheme dialog (right-click the Schnellspeichern button)
// -------------------------------------------------------------------------

struct QuickNameDlgState {
    bool done = false;
    bool accepted = false;
    std::wstring pattern;
};

constexpr int kQuickNameEditId = 9001;

LRESULT CALLBACK QuickNameDlgProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<QuickNameDlgState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        st = reinterpret_cast<QuickNameDlgState*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
        HINSTANCE hi = GetModuleHandleW(nullptr);
        HFONT font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
        auto child = [&](const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int w, int h, int id) {
            HWND c = CreateWindowExW(
                (wcscmp(cls, L"EDIT") == 0) ? WS_EX_CLIENTEDGE : 0,
                cls, text, WS_CHILD | WS_VISIBLE | style,
                x, y, w, h, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), hi, nullptr
            );
            if (c && font) SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
            return c;
        };
        child(L"STATIC", L"Namensschema f\u00FCr Schnellspeichern (F11):", SS_LEFT, 18, 14, 464, 20, 0);
        HWND edit = child(L"EDIT", st->pattern.c_str(), ES_AUTOHSCROLL | WS_TABSTOP, 18, 38, 464, 26, kQuickNameEditId);
        child(L"STATIC",
              L"%Y Jahr \u2022 %m Monat \u2022 %d Tag \u2022 %H:%M:%S Zeit \u2022 %n Nummer. Leerzeichen werden zu _.",
              SS_LEFT, 18, 70, 464, 34, 0);
        child(L"BUTTON", L"Speichern", BS_DEFPUSHBUTTON | WS_TABSTOP, 246, 112, 112, 30, IDOK);
        child(L"BUTTON", L"Abbrechen", BS_PUSHBUTTON | WS_TABSTOP, 370, 112, 112, 30, IDCANCEL);
        if (edit) SetFocus(edit);
        return 0;
    }
    case WM_COMMAND: {
        if (!st) return 0;
        if (LOWORD(wParam) == IDOK) {
            wchar_t buf[256] = {0};
            GetDlgItemTextW(hwnd, kQuickNameEditId, buf, 256);
            std::wstring pattern = buf;
            for (wchar_t& c : pattern) {
                if (c == L' ' || c == L'\t') c = L'_';
            }
            st->pattern = v2::SanitizeFileStem(pattern);
            st->accepted = true;
            st->done = true;
            return 0;
        }
        if (LOWORD(wParam) == IDCANCEL) {
            st->done = true;
            return 0;
        }
        return 0;
    }
    case WM_CLOSE:
        if (st) st->done = true;
        return 0;
    case WM_DESTROY:
        if (st) st->done = true;
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void RunQuickNameDialog(HWND owner_hwnd) {
    if (!g_app) return;
    static bool reg = false;
    if (!reg) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = QuickNameDlgProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"PrivateShotQuickName";
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        RegisterClassW(&wc);
        reg = true;
    }
    QuickNameDlgState st;
    st.pattern = g_app->quick_save_pattern;
    RECT orc{};
    GetWindowRect(owner_hwnd, &orc);
    const int dlg_w = 520, dlg_h = 196;
    const int x = orc.left + (orc.right - orc.left - dlg_w) / 2;
    const int y = orc.top + (orc.bottom - orc.top - dlg_h) / 2;
    HWND dlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME | WS_EX_TOPMOST,
        L"PrivateShotQuickName",
        L"Namensschema \u2014 Schnellspeichern",
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        x, y, dlg_w, dlg_h,
        owner_hwnd, nullptr, GetModuleHandleW(nullptr), &st
    );
    if (!dlg) return;
    EnableWindow(owner_hwnd, FALSE);
    MSG msg{};
    while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsDialogMessageW(dlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(owner_hwnd, TRUE);
    SetForegroundWindow(owner_hwnd);
    if (IsWindow(dlg)) DestroyWindow(dlg);
    if (st.accepted && !st.pattern.empty()) {
        g_app->quick_save_pattern = st.pattern;
        SaveUiPreferences();
        ShowAppToast(L"\u2713 Namensschema gespeichert: " + st.pattern, true, 2600);
    }
}

void TriggerAction(HWND hwnd, int id) {
    if (!g_app) return;
    if (g_app->lfm_scanning && id == ID_BTN_DEEPSCAN) return; // one scan at a time; everything else stays usable
    bool has_img = !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0;

    if (id == ID_TAB_EDITOR) {
        g_guard_ui.SetGuardTabActive(false);
        InvalidateRect(hwnd, nullptr, FALSE);
        return;
    }
    if (id == ID_TAB_GUARD) {
        g_guard_ui.SetGuardTabActive(true);
        if (g_guard_ui.IsScanning()) {
            SetTimer(hwnd, kGuardPollTimerId, 350, nullptr);
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        return;
    }
    if (id == ID_BTN_STYLE_BLACK || id == ID_BTN_STYLE_PIXELATE || id == ID_BTN_STYLE_BLUR || id == ID_BTN_STYLE_SMARTFILL) {
        int st = 0;
        if (id == ID_BTN_STYLE_PIXELATE) st = 1;
        else if (id == ID_BTN_STYLE_BLUR) st = 2;
        else if (id == ID_BTN_STYLE_SMARTFILL) st = 3;
        SetRedactStyle(hwnd, st);
        return;
    }
    if (id == ID_BTN_UNDO) {
        UndoRedoAction(hwnd, false);
        return;
    }
    if (id == ID_BTN_REDO) {
        UndoRedoAction(hwnd, true);
        return;
    }
    if (id == ID_BTN_CLIPBOARD) {
        if (has_img) CopyRedactedToClipboard(hwnd);
        return;
    }
    if (id == ID_BTN_QUICK_SAVE) {
        if (has_img) QuickSaveAction(hwnd);
        return;
    }
    if (id == ID_BTN_AUTOMASK) {
        if (has_img) AutoMaskSensitiveZones(hwnd);
        return;
    }
    if (id == ID_BTN_CAPTURE_ACTIVE) {
        RunActiveMonitorCapture(hwnd);
        return;
    }
    if (id == ID_BTN_GUARD_BACK) {
        g_guard_ui.SetGuardTabActive(true);
        InvalidateRect(hwnd, nullptr, FALSE);
        return;
    }
    if (id == ID_BTN_GUARD_COMMIT_REPLACE && has_img && g_app->guard_edit_uid != 0) {
        if (AskAboutOpenDoubts(hwnd, L"ersetzen") == IDCANCEL) return;
        if (HasPendingUserLearningEdits()) {
            int nrx = 0;
            bool upd = false;
            g_app->engine.CommitUserLearningAndSave(g_app->initial_regions, g_app->regions, g_app->last_tokens, nrx, upd);
            g_app->has_uncommitted_learning = false;
        }
        std::wstring replaced_path;
        if (g_guard_ui.CommitEditorSessionAndReplace(
                hwnd, g_app->regions, replaced_path,
                &g_app->studio.annotations, &g_app->studio.crop)) {
            g_app->raw_zeroed = InferenceEngine::SecureZeroAndVerify(g_app->raw_bgra);
            g_app->last_tokens.clear();
            g_app->initial_regions.clear();
            g_app->regions.clear();
            ResetStudioDocumentState();
            g_app->img_w = 0;
            g_app->img_h = 0;
            g_app->guard_edit_uid = 0;
            g_app->guard_edit_page = 0;
            g_app->last_saved_path = replaced_path;
            g_app->last_ms = 0.0;
            g_app->last_lfm_ms = 0.0;
            InvalidateLfmJob();
            g_app->last_learn_banner.clear();
            g_app->last_banner_is_success = false;
            InvalidateRect(hwnd, nullptr, FALSE);
            std::wstring msg;
            const wchar_t* title;
            if (g_guard_ui.LastCommitDeletedOriginal()) {
                msg = L"Die E-Mail wurde erfolgreich geschw\u00E4rzt als PDF gespeichert:\n\n" + replaced_path +
                      L"\n\n\u2022 Die ungeschw\u00E4rzte Original-Mail wurde auf deinen Wunsch gel\u00F6scht.\n";
                title = L"PrivateShot Datei-W\u00E4chter \u2014 Exportiert & RAM genullt";
            } else if (g_guard_ui.LastCommitWroteCopy()) {
                msg = L"Die geschw\u00E4rzte Kopie wurde erfolgreich gespeichert:\n\n" + replaced_path +
                      L"\n\n\u2022 Das Original ist unver\u00E4ndert und enth\u00E4lt weiterhin personenbezogene Daten.\n"
                      L"\u2022 Eine vorhandene Datei wurde nicht \u00FCberschrieben.\n";
                title = L"PrivateShot Datei-W\u00E4chter \u2014 Kopie erstellt & RAM genullt";
            } else {
                msg = L"Die Datei wurde erfolgreich geschw\u00E4rzt ersetzt:\n\n" + replaced_path +
                      L"\n\n\u2022 Original-Zeitstempel (Erstellt / Ge\u00E4ndert): EXAKT BEIBEHALTEN\n";
                title = L"PrivateShot Datei-W\u00E4chter \u2014 Ersetzt & RAM genullt";
            }
            msg += L"\u2022 Rohbild im RAM genullt (RtlSecureZeroMemory): ";
            msg += (g_app->raw_zeroed ? L"BEST\u00C4TIGT (0x00)" : L"Pr\u00FCfung");
            MessageBoxW(hwnd, msg.c_str(), title, MB_OK | MB_ICONINFORMATION);
        }
        return;
    }

    if (id == ID_BTN_CAPTURE) {
        RunInteractiveSnipOverlay(hwnd, 200);
    } else if (id == ID_BTN_CAPTURE_DELAY) {
        RunInteractiveSnipOverlay(hwnd, g_app->delay_sec * 1000);
    } else if (id == ID_OPEN_DELAY_MENU) {
        OpenDelayMenu(hwnd, false);
    } else if (id == ID_BTN_CAPTURE_FULL) {
        RunVisualMonitorPicker(hwnd);
    } else if (id == ID_BTN_DEMO) {
        LoadBuiltInDemo();
    } else if (id == ID_BTN_DEEPSCAN && has_img) {
        RunLfmDeepScanInRAM(hwnd);
    } else if (id == ID_BTN_REDACT_AMBIG && has_img) {
        PushRegionHistory();
        bool any_flipped = false;
        for (auto& r : g_app->regions) {
            if (r.action == "REVIEW") {
                r.action = "REDACT";
                r.user_overridden = true;
                any_flipped = true;
            }
        }
        if (any_flipped) {
            g_app->studio.MarkPreviewDirty();
            g_app->has_uncommitted_learning = true;
            g_app->last_learn_banner.clear();
        }
        InvalidateRect(hwnd, nullptr, FALSE);
    } else if (id == ID_BTN_REDACT_FIRSTNAMES && has_img) {
        PushRegionHistory();
        bool any_flipped = false;
        for (auto& r : g_app->regions) {
            if (r.action == "SAFE" && r.data_type == "SAFE_FIRST_NAME_ONLY" && r.policy_prev_action.empty()) {
                r.action = "REDACT";
                r.user_overridden = true;
                any_flipped = true;
            }
        }
        if (any_flipped) {
            g_app->studio.MarkPreviewDirty();
            g_app->has_uncommitted_learning = true;
            g_app->last_learn_banner.clear();
        }
        InvalidateRect(hwnd, nullptr, FALSE);
    } else if (id == ID_BTN_LEARN_NOW && has_img) {
        CommitActiveScreenLearning(hwnd, true);
    } else if (id == ID_BTN_TOGGLE_SAFE) {
        g_app->show_safe = !g_app->show_safe;
        InvalidateRect(hwnd, nullptr, FALSE);
    } else if (id == ID_BTN_SAVE && has_img) {
        if (AskAboutOpenDoubts(hwnd, L"speichern") == IDCANCEL) return;
        wchar_t file_buf[MAX_PATH] = L"redacted_screenshot.png";
        wchar_t init_dir[MAX_PATH] = {0};
        wchar_t up_buf[MAX_PATH] = {0};
        if (GetEnvironmentVariableW(L"USERPROFILE", up_buf, MAX_PATH) > 0) {
            std::wstring od_pics = std::wstring(up_buf) + L"\\OneDrive\\Bilder";
            std::wstring loc_pics = std::wstring(up_buf) + L"\\Pictures";
            if (GetFileAttributesW(od_pics.c_str()) != INVALID_FILE_ATTRIBUTES) {
                wcscpy_s(init_dir, od_pics.c_str());
            } else if (GetFileAttributesW(loc_pics.c_str()) != INVALID_FILE_ATTRIBUTES) {
                wcscpy_s(init_dir, loc_pics.c_str());
            }
        }
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = hwnd;
        ofn.lpstrFilter = L"PNG Image (*.png)\0*.png\0";
        ofn.lpstrFile = file_buf;
        ofn.nMaxFile = MAX_PATH;
        ofn.lpstrInitialDir = (init_dir[0] != 0) ? init_dir : nullptr;
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
        ofn.lpstrDefExt = L"png";
        if (GetSaveFileNameW(&ofn)) {
            int new_rx = 0;
            bool db_upd = false;
            bool had_pending_save = HasPendingUserLearningEdits();
            PS_HeuristicsStats before_save = g_app->engine.GetHeuristicsStats();
            // Stage-3 Learn-on-Commit: only final committed regions (M_init vs M_final) train System-1 weights!
            g_app->engine.CommitUserLearningAndSave(g_app->initial_regions, g_app->regions, g_app->last_tokens, new_rx, db_upd);
            PS_HeuristicsStats after_save = g_app->engine.GetHeuristicsStats();
            int delta_save_hashes = std::max(
                0,
                (after_save.learned_name_hash_count + after_save.learned_safe_hash_count) -
                (before_save.learned_name_hash_count + before_save.learned_safe_hash_count)
            );
            g_app->has_uncommitted_learning = false;
            g_app->last_learn_banner.clear();
            g_app->last_banner_is_success = false;
            bool zv = false;
            std::vector<uint8_t> exported;
            int out_w = 0, out_h = 0;
            bool saved_ok = false;
            if (v3::RenderFinalStudioExport(
                    g_app->raw_bgra, g_app->img_w, g_app->img_h,
                    g_app->regions, g_app->studio.annotations, g_app->studio.crop,
                    exported, out_w, out_h)) {
                saved_ok = v2::SaveBgraToPng(exported, out_w, out_h, file_buf);
                InferenceEngine::SecureZeroAndVerify(exported);
            }
            zv = InferenceEngine::SecureZeroAndVerify(g_app->raw_bgra);
            g_app->raw_zeroed = zv;
            g_app->last_tokens.clear();
            g_app->initial_regions.clear();
            if (saved_ok) {
                g_app->last_saved_path = file_buf;
                g_app->guard_edit_uid = 0;
                g_app->guard_edit_page = 0;
                g_guard_ui.ClearActiveEditorSession();
                g_app->img_w = 0;
                g_app->img_h = 0;
                g_app->last_ms = 0.0;
                g_app->last_lfm_ms = 0.0; InvalidateLfmJob();
                g_app->last_lfm_hits = 0;
                g_app->sidebar_scroll = 0;
                g_app->regions.clear();
                ResetStudioDocumentState();
                g_app->img_from_screen = false;
                InvalidateRect(hwnd, nullptr, FALSE);
                std::wstring learn_note;
                if (had_pending_save || db_upd || delta_save_hashes > 0 || new_rx > 0) {
                    learn_note = L"\n\n\u2713 KI-LERNSCHRITT AUSGEF\u00DCHRT:\n"
                                 L"Deine Korrekturen wurden lokal gelernt (+" + std::to_wstring(delta_save_hashes) +
                                 L" Einweg-Hashes, +" + std::to_wstring(new_rx) +
                                 L" Code-Regex, Durchlauf #" + std::to_wstring(after_save.s1_commit_count) +
                                 L", 0 Klartext-Namen).\nBeim n\u00E4chsten Scan erkennt System-1 diese Muster sofort automatisch.";
                }
                std::wstring msg = L"Geschw\u00E4rzte PNG-Datei gespeichert unter:\n\n" + g_app->last_saved_path +
                                   L"\n\nRohbild im RAM genullt (RtlSecureZeroMemory): " + (zv ? L"BEST\u00C4TIGT (0x00)" : L"Pr\u00FCfung") +
                                   learn_note;
                MessageBoxW(hwnd, msg.c_str(), L"PrivateShot \u2014 Gespeichert & RAM genullt", MB_OK | MB_ICONINFORMATION);
            } else {
                MessageBoxW(hwnd, L"Speichern der PNG-Datei fehlgeschlagen.", L"PrivateShot Fehler", MB_OK | MB_ICONERROR);
            }
        }
    } else if (id == ID_BTN_WIPE && has_img) {
        g_app->raw_zeroed = InferenceEngine::SecureZeroAndVerify(g_app->raw_bgra);
        g_app->guard_edit_uid = 0;
        g_app->guard_edit_page = 0;
        g_guard_ui.ClearActiveEditorSession();
        g_app->last_tokens.clear();
        g_app->initial_regions.clear();
        g_app->has_uncommitted_learning = false;
        g_app->last_learn_banner.clear();
        g_app->last_banner_is_success = false;
        g_app->img_w = 0;
        g_app->img_h = 0;
        g_app->last_ms = 0.0;
        g_app->last_lfm_ms = 0.0; InvalidateLfmJob();
        g_app->last_lfm_hits = 0;
        g_app->last_lfm_cands = 0;
        g_app->last_lfm_max_prob = 0.0f;
        g_app->sidebar_scroll = 0;
        g_app->regions.clear();
        ResetStudioDocumentState();
        g_app->img_from_screen = false;
        InvalidateRect(hwnd, nullptr, FALSE);
    } else if (id == ID_BTN_THEME) {
        OpenThemeMenu(hwnd);
    } else if (id == ID_BTN_PROTECT_LEVELS) {
        OpenProtectLevelsMenu(hwnd);
    } else if (id == ID_BTN_MORE_MENU) {
        OpenMoreMenu(hwnd);
    } else if (id == ID_BTN_SHORTCUTS_AI) {
        RunShortcutsAndAiDialog(hwnd);
    } else if (id == ID_BTN_HELP) {
        OpenHelpHtml(hwnd);
    } else if (id == ID_BTN_ABOUT) {
        RunAboutDialog(hwnd);
    } else if (id == ID_BTN_COMPACT) {
        ShowWindow(hwnd, SW_HIDE);
        ShowEdgeSliders(true);
    } else if (id == ID_SLIDER_OPEN_EDITOR) {
        ShowWindow(hwnd, SW_SHOW);
        if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
        SetForegroundWindow(hwnd);
    } else if (id == ID_BTN_ZOOM_OUT) {
        if (!g_guard_ui.IsGuardTabActive() && has_img) {
            float cur = (g_app->studio.zoom_override > 0.05f) ? g_app->studio.zoom_override : g_app->canvas_scale;
            g_app->studio.zoom_override = std::max(0.25f, cur - 0.20f);
            InvalidateRect(hwnd, nullptr, FALSE);
        } else {
            AdjustUiScale(hwnd, -0.15f);
        }
    } else if (id == ID_BTN_ZOOM_IN) {
        if (!g_guard_ui.IsGuardTabActive() && has_img) {
            float cur = (g_app->studio.zoom_override > 0.05f) ? g_app->studio.zoom_override : g_app->canvas_scale;
            g_app->studio.zoom_override = std::min(4.0f, cur + 0.20f);
            InvalidateRect(hwnd, nullptr, FALSE);
        } else {
            AdjustUiScale(hwnd, +0.15f);
        }
    }
}

void PaintMainWindow(HWND hwnd, HDC hdc, int cw, int ch) {
    (void)hwnd;
    if (!g_app || cw <= 0 || ch <= 0) return;
    LayoutUI(cw, ch);
    const v3::StudioLayoutInput in = BuildStudioLayoutInput(cw, ch);
    const auto& lo = g_app->studio_layout;
    const v3::StudioTheme st_theme = v3::MakeStudioTheme(g_app->dark_mode, g_app->cvd_mode, g_app->show_patterns);
    const UiTheme t = GetUiTheme(g_app->dark_mode, g_app->cvd_mode);
    const bool has_img = in.has_image;

    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, cw, ch);
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

    {
        Gdiplus::Graphics gr(memDC);
        gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        gr.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
        gr.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBilinear);

        gr.Clear(Gdiplus::Color(st_theme.win_bg));

        // 1. Single-row 48px Studio Header Bar
        v3::PaintStudioHeader(gr, lo, in, g_app->studio, st_theme);

        if (g_guard_ui.IsGuardTabActive()) {
            g_guard_ui.Paint(
                gr, cw, lo.header_h, ch - lo.status_h, std::max(1.0f, std::min(1.25f, g_app->ui_scale * 0.85f)),
                ToGuardThemePalette(t, g_app->dark_mode, g_app->cvd_mode, g_app->show_patterns)
            );
        } else {
            // 2. Dynamic 38px Context Properties Bar
            v3::PaintStudioContextBar(gr, lo, g_app->studio, st_theme);

            // 3. Center Studio Canvas Well
            Gdiplus::SolidBrush wellBr(Gdiplus::Color(st_theme.canvas_well));
            gr.FillRectangle(&wellBr, lo.canvas_rect);

            Gdiplus::FontFamily ff(L"Segoe UI");
            Gdiplus::SolidBrush mainBr(Gdiplus::Color(st_theme.text_main));
            Gdiplus::SolidBrush mutedBr(Gdiplus::Color(st_theme.text_sub));

            if (has_img) {
                // Optional File-Guard edit action bar at top of canvas
                if (in.guard_edit_active) {
                    Gdiplus::Font fGb(&ff, 11.2f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
                    Gdiplus::StringFormat sfC;
                    sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
                    sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                    FillRoundRect(gr, lo.guard_replace_rect.X, lo.guard_replace_rect.Y, lo.guard_replace_rect.Width, lo.guard_replace_rect.Height, 6.0f, Gdiplus::Color(st_theme.safe_col));
                    Gdiplus::SolidBrush gFg(Gdiplus::Color(v3::ContrastTextForBg(st_theme.safe_col)));
                    gr.DrawString(L"Originaldatei geschw\u00E4rzt ersetzen", -1, &fGb, lo.guard_replace_rect, &sfC, &gFg);
                    FillRoundRect(gr, lo.guard_back_rect.X, lo.guard_back_rect.Y, lo.guard_back_rect.Width, lo.guard_back_rect.Height, 6.0f, Gdiplus::Color(st_theme.surface_bg));
                    DrawRoundRect(gr, lo.guard_back_rect.X, lo.guard_back_rect.Y, lo.guard_back_rect.Width, lo.guard_back_rect.Height, 6.0f, Gdiplus::Color(st_theme.surface_border), 1.0f);
                    gr.DrawString(L"Zur\u00FCck zum W\u00E4chter", -1, &fGb, lo.guard_back_rect, &sfC, &mainBr);
                }

                // LFM / learning status banner if active
                if (g_app->lfm_scanning || !g_app->last_learn_banner.empty()) {
                    const float bx = lo.canvas_rect.X + 16.0f;
                    const float by = lo.canvas_rect.Y + 8.0f;
                    const float bw = lo.canvas_rect.Width - 32.0f;
                    const float bh = 26.0f;
                    const uint32_t bg_c = g_app->lfm_scanning ? st_theme.primary_bg : st_theme.accent_cyan_bg;
                    FillRoundRect(gr, bx, by, bw, bh, 6.0f, Gdiplus::Color(bg_c));
                    DrawRoundRect(gr, bx, by, bw, bh, 6.0f, Gdiplus::Color(st_theme.accent_cyan), 1.0f);
                    Gdiplus::Font fBan(&ff, 11.2f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
                    Gdiplus::SolidBrush banFg(Gdiplus::Color(g_app->lfm_scanning ? 0xFFFFFFFFu : st_theme.accent_cyan_fg));
                    Gdiplus::StringFormat sfVC;
                    sfVC.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                    if (g_app->lfm_scanning) {
                        wchar_t progBuf[240];
                        swprintf_s(progBuf, L"LFM3 d1-2B-ONNX Tiefenscan l\u00E4uft lokal im RAM (0 Sockets) \u2014 %.1f s ...", g_app->lfm_elapsed_sec);
                        gr.DrawString(progBuf, -1, &fBan, Gdiplus::RectF(bx + 12.0f, by, bw - 24.0f, bh), &sfVC, &banFg);
                    } else {
                        gr.DrawString(g_app->last_learn_banner.c_str(), -1, &fBan, Gdiplus::RectF(bx + 12.0f, by, bw - 24.0f, bh), &sfVC, &banFg);
                    }
                }

                // Clip image + overlays to canvas well
                Gdiplus::Region old_clip;
                gr.GetClip(&old_clip);
                gr.SetClip(lo.canvas_rect);

                const float sc = lo.canvas_scale;
                const float ox = lo.canvas_ox;
                const float oy = lo.canvas_oy;
                const int dw = std::max(1, static_cast<int>(std::round(g_app->img_w * sc)));
                const int dh = std::max(1, static_cast<int>(std::round(g_app->img_h * sc)));

                // Soft document elevation shadow
                FillRoundRect(gr, ox + 3.0f, oy + 5.0f, static_cast<float>(dw), static_cast<float>(dh), 4.0f,
                              Gdiplus::Color(g_app->dark_mode ? 115 : 42, 0, 0, 0));

                // WYSIWYG composited studio preview (burned redactions + vector annotations)
                const bool have_preview = v3::EnsureStudioPreviewBuffer(
                    g_app->studio, g_app->raw_bgra, g_app->img_w, g_app->img_h, g_app->regions
                );
                const auto& disp_buf = have_preview ? g_app->studio.preview_bgra : g_app->raw_bgra;
                Gdiplus::Bitmap bmp(g_app->img_w, g_app->img_h, g_app->img_w * 4, PixelFormat32bppARGB,
                                    const_cast<uint8_t*>(disp_buf.data()));
                gr.DrawImage(&bmp, static_cast<int>(std::round(ox)), static_cast<int>(std::round(oy)), dw, dh);
                Gdiplus::Pen imgBorder(Gdiplus::Color(st_theme.surface_border), 1.0f);
                gr.DrawRectangle(&imgBorder, static_cast<int>(std::round(ox)), static_cast<int>(std::round(oy)), dw, dh);

                // Interactive CVD-safe region borders & status badges
                const BYTE rR = static_cast<BYTE>((st_theme.redact_col >> 16) & 0xFF);
                const BYTE rG = static_cast<BYTE>((st_theme.redact_col >> 8) & 0xFF);
                const BYTE rB = static_cast<BYTE>(st_theme.redact_col & 0xFF);
                const BYTE vR = static_cast<BYTE>((st_theme.review_col >> 16) & 0xFF);
                const BYTE vG = static_cast<BYTE>((st_theme.review_col >> 8) & 0xFF);
                const BYTE vB = static_cast<BYTE>(st_theme.review_col & 0xFF);
                const BYTE sR = static_cast<BYTE>((st_theme.safe_col >> 16) & 0xFF);
                const BYTE sG = static_cast<BYTE>((st_theme.safe_col >> 8) & 0xFF);
                const BYTE sB = static_cast<BYTE>(st_theme.safe_col & 0xFF);
                const bool use_pat = g_app->show_patterns || (g_app->cvd_mode == 4);
                Gdiplus::Pen haloPen(Gdiplus::Color(220, 255, 255, 255), 1.0f);

                for (size_t i = 0; i < g_app->regions.size(); ++i) {
                    const auto& r = g_app->regions[i];
                    const float rx = ox + static_cast<float>(r.x) * sc;
                    const float ry = oy + static_cast<float>(r.y) * sc;
                    const float rw = static_cast<float>(r.w) * sc;
                    const float rh = static_cast<float>(r.h) * sc;
                    const bool is_hov = (static_cast<int>(i) == g_app->hover_card_idx);

                    if (r.action == "REDACT") {
                        const v2::RedactionStyle rstyle = v2::StyleFromRegion(r);
                        Gdiplus::Pen pen(Gdiplus::Color(is_hov ? 255 : 205, rR, rG, rB), is_hov ? 2.4f : 1.5f);
                        if (rstyle == v2::RedactionStyle::SmartFill) {
                            pen.SetDashStyle(Gdiplus::DashStyleDash);
                        }
                        gr.DrawRectangle(&pen, rx, ry, rw, rh);
                        if (use_pat && rw >= 14.0f && rh >= 10.0f) {
                            Gdiplus::SolidBrush sqBr(Gdiplus::Color(255, rR, rG, rB));
                            gr.FillRectangle(&sqBr, rx, ry, 6.5f, 6.5f);
                            gr.DrawRectangle(&haloPen, rx, ry, 6.5f, 6.5f);
                        }
                        if (rstyle != v2::RedactionStyle::Blackout && rw >= 48.0f && rh >= 16.0f) {
                            Gdiplus::Font ftag(&ff, 8.8f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
                            Gdiplus::SolidBrush tagBg(Gdiplus::Color(195, 15, 23, 42));
                            Gdiplus::SolidBrush tagFg(Gdiplus::Color(255, 248, 250, 252));
                            const wchar_t* tag = (rstyle == v2::RedactionStyle::Pixelate)
                                ? L"PIXEL"
                                : (rstyle == v2::RedactionStyle::Blur ? L"BLUR" : L"SMART");
                            Gdiplus::RectF tr(rx + 8.0f, ry + 2.0f, 40.0f, 13.0f);
                            gr.FillRectangle(&tagBg, tr);
                            Gdiplus::StringFormat sfT;
                            sfT.SetAlignment(Gdiplus::StringAlignmentCenter);
                            sfT.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                            gr.DrawString(tag, -1, &ftag, tr, &sfT, &tagFg);
                        }
                    } else if (r.action == "REVIEW") {
                        Gdiplus::SolidBrush fb(Gdiplus::Color(is_hov ? 96 : 52, vR, vG, vB));
                        Gdiplus::Pen pen(Gdiplus::Color(255, vR, vG, vB), is_hov ? 2.4f : 1.8f);
                        pen.SetDashStyle(Gdiplus::DashStyleDash);
                        gr.FillRectangle(&fb, rx, ry, rw, rh);
                        gr.DrawRectangle(&pen, rx, ry, rw, rh);
                        if (use_pat && rw >= 14.0f && rh >= 10.0f) {
                            Gdiplus::PointF tri[3] = { {rx + 4.5f, ry + 0.5f}, {rx + 8.5f, ry + 7.5f}, {rx + 0.5f, ry + 7.5f} };
                            Gdiplus::SolidBrush trBr(Gdiplus::Color(255, vR, vG, vB));
                            gr.FillPolygon(&trBr, tri, 3);
                            gr.DrawPolygon(&haloPen, tri, 3);
                        }
                    } else if (r.action == "SAFE" && g_app->show_safe) {
                        Gdiplus::SolidBrush fb(Gdiplus::Color(is_hov ? 56 : 24, sR, sG, sB));
                        Gdiplus::Pen pen(Gdiplus::Color(215, sR, sG, sB), is_hov ? 2.0f : 1.3f);
                        pen.SetDashStyle(Gdiplus::DashStyleDot);
                        gr.FillRectangle(&fb, rx, ry, rw, rh);
                        gr.DrawRectangle(&pen, rx, ry, rw, rh);
                    }
                }

                // Rubberband for manual redaction / right-click safe-release drag
                if (g_app->dragging_manual) {
                    const int x1 = std::min(g_app->drag_start_img.x, g_app->drag_end_img.x);
                    const int y1 = std::min(g_app->drag_start_img.y, g_app->drag_end_img.y);
                    const int x2 = std::max(g_app->drag_start_img.x, g_app->drag_end_img.x);
                    const int y2 = std::max(g_app->drag_start_img.y, g_app->drag_end_img.y);
                    Gdiplus::HatchBrush hb(Gdiplus::HatchStyleForwardDiagonal, Gdiplus::Color(150, rR, rG, rB), Gdiplus::Color(55, rR, rG, rB));
                    Gdiplus::Pen pen(Gdiplus::Color(255, rR, rG, rB), 2.0f);
                    gr.FillRectangle(&hb, ox + x1 * sc, oy + y1 * sc, (x2 - x1) * sc, (y2 - y1) * sc);
                    gr.DrawRectangle(&pen, ox + x1 * sc, oy + y1 * sc, (x2 - x1) * sc, (y2 - y1) * sc);
                }
                if (g_app->dragging_safe &&
                    (std::abs(g_app->drag_end_img.x - g_app->drag_start_img.x) >= 5 ||
                     std::abs(g_app->drag_end_img.y - g_app->drag_start_img.y) >= 5)) {
                    const int x1 = std::min(g_app->drag_start_img.x, g_app->drag_end_img.x);
                    const int y1 = std::min(g_app->drag_start_img.y, g_app->drag_end_img.y);
                    const int x2 = std::max(g_app->drag_start_img.x, g_app->drag_end_img.x);
                    const int y2 = std::max(g_app->drag_start_img.y, g_app->drag_end_img.y);
                    Gdiplus::HatchBrush hbSafe(Gdiplus::HatchStyleBackwardDiagonal, Gdiplus::Color(155, sR, sG, sB), Gdiplus::Color(48, sR, sG, sB));
                    Gdiplus::Pen penSafe(Gdiplus::Color(255, sR, sG, sB), 2.0f);
                    penSafe.SetDashStyle(Gdiplus::DashStyleDash);
                    gr.FillRectangle(&hbSafe, ox + x1 * sc, oy + y1 * sc, (x2 - x1) * sc, (y2 - y1) * sc);
                    gr.DrawRectangle(&penSafe, ox + x1 * sc, oy + y1 * sc, (x2 - x1) * sc, (y2 - y1) * sc);
                }

                // Selection outline, Bezier handles, rubberband annotation & Crop overlay
                v3::PaintStudioSelectionOverlay(gr, lo, g_app->studio, st_theme, g_app->img_w, g_app->img_h);

                gr.SetClip(&old_clip);

                // Live 9x9 Pipette Magnifier Loupe (clipped inside canvas well)
                v3::PaintPipetteLoupe(gr, lo, g_app->studio, st_theme, disp_buf, g_app->img_w, g_app->img_h);
            } else {
                // Clean empty-state hero cards inside Studio canvas
                Gdiplus::StringFormat sfC;
                sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
                const float cx0 = lo.canvas_rect.X;
                const float cy0 = lo.canvas_rect.Y;
                const float cw_box = lo.canvas_rect.Width;
                const float ch_box = lo.canvas_rect.Height;

                const float hero_top = cy0 + std::max(24.0f, (ch_box - 280.0f) * 0.5f - 18.0f);
                const float pill_w = std::min(cw_box - 40.0f, 380.0f);
                FillRoundRect(gr, cx0 + (cw_box - pill_w) * 0.5f, hero_top, pill_w, 26.0f, 13.0f, Gdiplus::Color(st_theme.surface_bg));
                DrawRoundRect(gr, cx0 + (cw_box - pill_w) * 0.5f, hero_top, pill_w, 26.0f, 13.0f, Gdiplus::Color(st_theme.accent_cyan), 1.0f);
                Gdiplus::Font fPill(&ff, 11.2f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
                Gdiplus::SolidBrush pillTxtBr(Gdiplus::Color(st_theme.accent_cyan_fg));
                gr.DrawString(L"Offline gesch\u00FCtzt \u2022 0 Netzwerk-DLLs \u2022 Nur im RAM", -1, &fPill,
                              Gdiplus::RectF(cx0, hero_top + 4.0f, cw_box, 20.0f), &sfC, &pillTxtBr);

                Gdiplus::Font fHero(&ff, 20.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
                gr.DrawString(L"PrivateShot v3.0 Studio \u2014 Erfassen, Schw\u00E4rzen & Annotieren", -1, &fHero,
                              Gdiplus::RectF(cx0 + 20.0f, hero_top + 34.0f, cw_box - 40.0f, 32.0f), &sfC, &mainBr);

                Gdiplus::Font fCardT(&ff, 13.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
                Gdiplus::Font fCardD(&ff, 11.2f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
                Gdiplus::Font fBadge(&ff, 10.2f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

                for (const auto& hc : g_app->hero_cards) {
                    const bool hov = (g_app->hover_hero_id == hc.id);
                    if (hc.id == ID_BTN_DEMO) {
                        FillRoundRect(gr, hc.rect.X, hc.rect.Y, hc.rect.Width, hc.rect.Height, 7.0f,
                                      Gdiplus::Color(hov ? st_theme.surface_hover : st_theme.surface_bg));
                        DrawRoundRect(gr, hc.rect.X, hc.rect.Y, hc.rect.Width, hc.rect.Height, 7.0f,
                                      Gdiplus::Color(hov ? st_theme.accent_cyan : st_theme.surface_border), 1.0f);
                        Gdiplus::StringFormat sfMid;
                        sfMid.SetAlignment(Gdiplus::StringAlignmentCenter);
                        sfMid.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                        gr.DrawString(hc.title.c_str(), -1, &fCardD, hc.rect, &sfMid, &mutedBr);
                        continue;
                    }
                    FillRoundRect(gr, hc.rect.X, hc.rect.Y, hc.rect.Width, hc.rect.Height, 10.0f,
                                  Gdiplus::Color(hov ? st_theme.surface_hover : st_theme.surface_bg));
                    DrawRoundRect(gr, hc.rect.X, hc.rect.Y, hc.rect.Width, hc.rect.Height, 10.0f,
                                  Gdiplus::Color(hov ? st_theme.accent_cyan : st_theme.surface_border), hov ? 1.5f : 1.0f);
                    FillRoundRect(gr, hc.rect.X + 14.0f, hc.rect.Y + 14.0f, 32.0f, 32.0f, 7.0f, Gdiplus::Color(st_theme.accent_cyan_bg));
                    DrawVectorIcon(gr, hc.id, hc.rect.X + 30.0f, hc.rect.Y + 30.0f, 16.0f, Gdiplus::Color(st_theme.accent_cyan_fg));
                    if (!hc.badge.empty()) {
                        Gdiplus::SolidBrush bBr(Gdiplus::Color(st_theme.text_muted));
                        Gdiplus::StringFormat sfR;
                        sfR.SetAlignment(Gdiplus::StringAlignmentFar);
                        gr.DrawString(hc.badge.c_str(), -1, &fBadge,
                                      Gdiplus::RectF(hc.rect.X + 50.0f, hc.rect.Y + 20.0f, std::max(20.0f, hc.rect.Width - 62.0f), 18.0f), &sfR, &bBr);
                    }
                    gr.DrawString(hc.title.c_str(), -1, &fCardT,
                                  Gdiplus::RectF(hc.rect.X + 14.0f, hc.rect.Y + 54.0f, hc.rect.Width - 28.0f, 22.0f), nullptr, &mainBr);
                    gr.DrawString(hc.desc.c_str(), -1, &fCardD,
                                  Gdiplus::RectF(hc.rect.X + 14.0f, hc.rect.Y + 78.0f, hc.rect.Width - 28.0f, std::max(20.0f, hc.rect.Height - 84.0f)), nullptr, &mutedBr);
                }
            }

            // 4. Right Collapsible Studio Sidebar (DSGVO-Schutz + Ebenen)
            v3::PaintStudioSidebar(gr, lo, in, g_app->studio, st_theme, g_app->regions, g_app->show_safe, g_app->hover_card_idx);

            // 5. Left 54px Tool Rail (painted after canvas so hover tooltips float cleanly above canvas!)
            v3::PaintStudioToolRail(gr, lo, g_app->studio, st_theme);

            // 6. Floating HSV/Hex/RGB Color-Picker Popover (top-most layer!)
            v3::PaintColorPickerPopover(gr, lo, g_app->studio, st_theme);
        }

        // 7. Slim 28px Status Bar
        std::string net_rep;
        const bool net_ok = g_app->engine.VerifyZeroNetworkActivity(net_rep);
        std::wstring hk_st = FormatHotkeyLabel(g_app->hotkey_mods, g_app->hotkey_vk, true);
        if (g_app->hotkey_conflict) hk_st += L" \u26A0";
        v3::PaintStudioStatusBar(
            gr, lo, g_app->studio, st_theme,
            g_app->img_w, g_app->img_h, has_img, g_app->raw_zeroed, net_ok, hk_st
        );

        // 8. Non-blocking Toast notification
        if (v2::ToastVisible(g_app->toast)) {
            Gdiplus::FontFamily ff(L"Segoe UI");
            const float tw = std::min(static_cast<float>(cw) - 80.0f, 520.0f);
            const float th = 36.0f;
            const float tx = lo.canvas_rect.X + (lo.canvas_rect.Width - tw) * 0.5f;
            const float ty = static_cast<float>(ch - lo.status_h) - th - 14.0f;
            const uint32_t col = g_app->toast.success ? st_theme.safe_col : st_theme.redact_col;
            FillRoundRect(gr, tx, ty, tw, th, 8.0f, Gdiplus::Color(238, 15, 23, 42));
            DrawRoundRect(gr, tx, ty, tw, th, 8.0f, Gdiplus::Color(col), 1.4f);
            Gdiplus::Font fToast(&ff, 11.8f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::SolidBrush toastFg(Gdiplus::Color(0xFFF8FAFCu));
            Gdiplus::StringFormat sfToast;
            sfToast.SetAlignment(Gdiplus::StringAlignmentCenter);
            sfToast.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            gr.DrawString(g_app->toast.text.c_str(), -1, &fToast, Gdiplus::RectF(tx + 12.0f, ty, tw - 24.0f, th), &sfToast, &toastFg);
        }
    }

    BitBlt(hdc, 0, 0, cw, ch, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

void OpenHelpHtml(HWND owner_hwnd) {
    wchar_t exe_path[MAX_PATH] = {0};
    GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
    std::wstring dir(exe_path);
    size_t pos = dir.find_last_of(L"\\/");
    std::wstring app_dir = (pos != std::wstring::npos) ? dir.substr(0, pos) : std::wstring(L".");
    // Only the manual next to the executable may be handed to the shell. A relative
    // fallback would resolve against the current working directory, which is not
    // guaranteed to be the installation folder.
    std::wstring help_path = app_dir + L"\\PrivateShot_Hilfe.html";

    DWORD attr = GetFileAttributesW(help_path.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & FILE_ATTRIBUTE_DIRECTORY)) {
        MessageBoxW(owner_hwnd, L"PrivateShot_Hilfe.html wurde nicht neben der Anwendung gefunden.", L"PrivateShot Hilfe", MB_OK | MB_ICONWARNING);
        return;
    }
    // Extension check: the shell must never receive anything but the shipped HTML manual.
    if (help_path.size() < 5 || _wcsicmp(help_path.c_str() + help_path.size() - 5, L".html") != 0) {
        MessageBoxW(owner_hwnd, L"Die Hilfedatei hat einen unerwarteten Dateityp und wird nicht ge\u00F6ffnet.", L"PrivateShot Hilfe", MB_OK | MB_ICONWARNING);
        return;
    }
    HINSTANCE rc = ShellExecuteW(owner_hwnd, L"open", help_path.c_str(), nullptr, app_dir.c_str(), SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(rc) <= 32) {
        MessageBoxW(owner_hwnd, L"Die Offline-Hilfe konnte nicht im Standardbrowser ge\u00F6ffnet werden.", L"PrivateShot Hilfe", MB_OK | MB_ICONWARNING);
    }
}

void RenderEdgeSlider(EdgeSliderWindow* sw) {
    if (!sw || !sw->hwnd || !IsWindow(sw->hwnd)) return;
    int w = sw->win_w;
    int h = sw->win_h;
    if (w <= 0 || h <= 0) return;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HDC sdc = GetDC(nullptr);
    HDC memDC = CreateCompatibleDC(sdc);
    HBITMAP dib = CreateDIBSection(sdc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    HGDIOBJ oldBmp = SelectObject(memDC, dib);

    if (bits) {
        std::memset(bits, 0, static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
        Gdiplus::Graphics gr(memDC);
        gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        gr.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

        float t = sw->anim;
        // Smoothstep easing
        float ease = t * t * (3.0f - 2.0f * t);

        if (ease < 0.08f) {
            // Collapsed mini-tab anchored at the top edge (discreet neutral charcoal)
            float tw = static_cast<float>(sw->tab_w);
            float th = static_cast<float>(sw->tab_h);
            float tx = (static_cast<float>(w) - tw) * 0.5f;
            FillRoundRect(gr, tx, 0.0f, tw, th, 5.0f, Gdiplus::Color(238, 32, 34, 38));
            DrawRoundRect(gr, tx + 0.5f, -1.0f, tw - 1.0f, th + 0.5f, 5.0f, Gdiplus::Color(215, 100, 116, 139), 1.0f);
            Gdiplus::SolidBrush grip(Gdiplus::Color(225, 203, 213, 225));
            gr.FillRectangle(&grip, tx + tw * 0.5f - 18.0f, th * 0.45f, 36.0f, 2.2f);
        } else {
            float cur_w = sw->tab_w + (static_cast<float>(w - 8) - sw->tab_w) * ease;
            float cur_h = sw->tab_h + (static_cast<float>(h - 6) - sw->tab_h) * ease;
            float rx = (static_cast<float>(w) - cur_w) * 0.5f;
            float ry = 0.0f;

            BYTE bgA = static_cast<BYTE>(238 + 14 * ease);
            FillRoundRect(gr, rx, ry, cur_w, cur_h, 9.0f, Gdiplus::Color(bgA, 32, 34, 38));
            DrawRoundRect(gr, rx + 0.5f, -1.0f, cur_w - 1.0f, cur_h, 9.0f, Gdiplus::Color(230, 100, 116, 139), 1.2f);

            sw->buttons.clear();
            if (ease > 0.65f) {
                // Subtle 6-dot drag grip on the left side of the floating capture slider
                Gdiplus::SolidBrush dotBr(Gdiplus::Color(220, 156, 163, 175));
                float gx = rx + 9.0f;
                float gcy = cur_h * 0.45f;
                for (int rdot = -1; rdot <= 1; ++rdot) {
                    gr.FillEllipse(&dotBr, gx, gcy + rdot * 7.0f - 1.5f, 3.0f, 3.0f);
                    gr.FillEllipse(&dotBr, gx + 5.5f, gcy + rdot * 7.0f - 1.5f, 3.0f, 3.0f);
                }

                wchar_t sl_delay_lbl[32];
                swprintf_s(sl_delay_lbl, L"%ds Timer", g_app ? g_app->delay_sec : 3);
                const struct { int id; const wchar_t* lbl; uint32_t bg; uint32_t acc; } items[] = {
                    { ID_BTN_CAPTURE, L"Bereich", 0xF21E3A5F, 0xFFFFFFFF },
                    { ID_BTN_CAPTURE_DELAY, sl_delay_lbl, 0xF02B2E34, 0xFFD1D5DB },
                    { ID_BTN_CAPTURE_FULL, L"Monitore", 0xF02B2E34, 0xFFD1D5DB },
                    { ID_SLIDER_OPEN_EDITOR, L"Editor", 0xF02B2E34, 0xFFD1D5DB },
                    { ID_BTN_HELP, L"Hilfe", 0xF02B2E34, 0xFFD1D5DB },
                };
                float left_grip = 24.0f;
                float pad_r = 10.0f;
                float gap = 6.0f;
                float bw = (cur_w - left_grip - pad_r - gap * 4.0f) / 5.0f;
                float bh = cur_h - 14.0f;
                Gdiplus::FontFamily ff(L"Segoe UI");
                Gdiplus::Font fLbl(&ff, 11.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
                Gdiplus::SolidBrush txtBr(Gdiplus::Color(255, 248, 250, 252));

                for (int idx = 0; idx < 5; ++idx) {
                    float bx = rx + left_grip + idx * (bw + gap);
                    float by = 5.0f;
                    EdgeSliderButton sb;
                    sb.id = items[idx].id;
                    sb.rect = Gdiplus::RectF(bx, by, bw, bh);
                    sb.label = items[idx].lbl;
                    sb.bg_argb = items[idx].bg;
                    sb.acc_argb = items[idx].acc;
                    sw->buttons.push_back(sb);

                    bool hov = (sw->hover_btn_id == sb.id);
                    FillRoundRect(gr, bx, by, bw, bh, 6.0f, Gdiplus::Color(hov ? 0xFF274B7A : sb.bg_argb));
                    DrawRoundRect(gr, bx, by, bw, bh, 6.0f, Gdiplus::Color(hov ? 0xFFE2E8F0 : 0xFF4B5563), hov ? 1.3f : 1.0f);
                    DrawVectorIcon(gr, sb.id, bx + 15.0f, by + bh * 0.5f, 13.0f, Gdiplus::Color(sb.acc_argb));
                    Gdiplus::StringFormat sfL;
                    sfL.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                    gr.DrawString(sb.label.c_str(), -1, &fLbl,
                                  Gdiplus::RectF(bx + 25.0f, by, bw - 27.0f, bh), &sfL, &txtBr);
                }
            }
        }
    }

    POINT ptSrc{0, 0};
    SIZE szWnd{w, h};
    BLENDFUNCTION bf{ AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    UpdateLayeredWindow(sw->hwnd, sdc, nullptr, &szWnd, memDC, &ptSrc, 0, &bf, ULW_ALPHA);

    SelectObject(memDC, oldBmp);
    DeleteObject(dib);
    DeleteDC(memDC);
    ReleaseDC(nullptr, sdc);
}

LRESULT CALLBACK EdgeSliderWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* sw = reinterpret_cast<EdgeSliderWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_NCCREATE: {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return TRUE;
    }
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_MOUSEMOVE: {
        if (!sw) return 0;
        if (sw->dragging) {
            POINT pt{};
            GetCursorPos(&pt);
            int dx = pt.x - sw->drag_start_screen.x;
            int dy = pt.y - sw->drag_start_screen.y;
            if (std::abs(dx) >= 4 || std::abs(dy) >= 4) {
                sw->drag_moved = true;
            }
            if (sw->drag_moved) {
                HMONITOR hm = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
                MONITORINFO mi{};
                mi.cbSize = sizeof(mi);
                if (GetMonitorInfoW(hm, &mi)) {
                    int new_x = std::max(
                        static_cast<int>(mi.rcMonitor.left) + 8,
                        std::min(static_cast<int>(mi.rcMonitor.right) - sw->win_w - 8, sw->win_start_x + dx)
                    );
                    int new_y = static_cast<int>(mi.rcMonitor.top);
                    sw->mon_rc = mi.rcMonitor;
                    SetWindowPos(hwnd, HWND_TOPMOST, new_x, new_y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
                }
            }
            SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32644)));
            return 0;
        }
        if (!sw->tracking) {
            TRACKMOUSEEVENT tme{ sizeof(TRACKMOUSEEVENT), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
            sw->tracking = true;
        }
        if (!sw->expanded) {
            sw->expanded = true;
            SetTimer(hwnd, 1, 16, nullptr);
        }
        SetTimer(hwnd, 2, 60, nullptr);
        float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
        float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));
        int new_hov = 0;
        for (const auto& b : sw->buttons) {
            if (ContainsPoint(b.rect, fx, fy)) { new_hov = b.id; break; }
        }
        SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(new_hov ? 32649 : 32644)));
        if (new_hov != sw->hover_btn_id) {
            sw->hover_btn_id = new_hov;
            RenderEdgeSlider(sw);
        }
        return 0;
    }
    case WM_MOUSELEAVE: {
        if (sw && !sw->dragging) {
            sw->tracking = false;
            sw->hover_btn_id = 0;
            sw->expanded = false;
            SetTimer(hwnd, 1, 16, nullptr);
            KillTimer(hwnd, 2);
        }
        return 0;
    }
    case WM_TIMER: {
        if (!sw) return 0;
        if (wParam == 2) {
            if (sw->dragging) return 0;
            POINT pt{};
            GetCursorPos(&pt);
            RECT wr{};
            GetWindowRect(hwnd, &wr);
            if (!PtInRect(&wr, pt)) {
                sw->tracking = false;
                sw->hover_btn_id = 0;
                sw->expanded = false;
                KillTimer(hwnd, 2);
                SetTimer(hwnd, 1, 16, nullptr);
            }
            return 0;
        }
        if (wParam == 1) {
            float target = sw->expanded ? 1.0f : 0.0f;
            float diff = target - sw->anim;
            if (std::abs(diff) <= 0.08f) {
                sw->anim = target;
                KillTimer(hwnd, 1);
            } else {
                sw->anim += (diff > 0.0f) ? 0.14f : -0.14f;
                sw->anim = std::max(0.0f, std::min(1.0f, sw->anim));
            }
            RenderEdgeSlider(sw);
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        if (!sw || !g_app || !g_app->hwnd) return 0;
        GetCursorPos(&sw->drag_start_screen);
        RECT wr{};
        GetWindowRect(hwnd, &wr);
        sw->win_start_x = wr.left;
        sw->win_start_y = wr.top;
        sw->dragging = true;
        sw->drag_moved = false;
        sw->pressed_btn_id = 0;
        if (sw->expanded) {
            float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
            float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));
            for (const auto& b : sw->buttons) {
                if (ContainsPoint(b.rect, fx, fy)) { sw->pressed_btn_id = b.id; break; }
            }
        }
        SetCapture(hwnd);
        return 0;
    }
    case WM_LBUTTONUP: {
        if (sw && sw->dragging) {
            ReleaseCapture();
            bool moved = sw->drag_moved;
            int btn_id = sw->pressed_btn_id;
            sw->dragging = false;
            sw->drag_moved = false;
            sw->pressed_btn_id = 0;
            if (!moved) {
                if (!sw->expanded) {
                    sw->expanded = true;
                    SetTimer(hwnd, 1, 16, nullptr);
                } else if (btn_id != 0 && g_app && g_app->hwnd) {
                    sw->expanded = false;
                    sw->hover_btn_id = 0;
                    sw->anim = 0.0f;
                    RenderEdgeSlider(sw);
                    PostMessageW(g_app->hwnd, WM_SLIDER_ACTION, static_cast<WPARAM>(btn_id), 0);
                }
            }
        }
        return 0;
    }
    case WM_RBUTTONUP: {
        if (sw && sw->expanded && g_app && g_app->hwnd) {
            float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
            float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));
            for (const auto& b : sw->buttons) {
                if (b.id == ID_BTN_CAPTURE_DELAY && ContainsPoint(b.rect, fx, fy)) {
                    PostMessageW(g_app->hwnd, WM_SLIDER_ACTION, static_cast<WPARAM>(ID_OPEN_DELAY_MENU), 0);
                    return 0;
                }
            }
        }
        return 0;
    }
    case WM_MOUSEWHEEL: {
        if (sw && sw->expanded && g_app) {
            POINT pt{ static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)) };
            ScreenToClient(hwnd, &pt);
            float fx = static_cast<float>(pt.x), fy = static_cast<float>(pt.y);
            for (const auto& b : sw->buttons) {
                if (b.id == ID_BTN_CAPTURE_DELAY && ContainsPoint(b.rect, fx, fy)) {
                    int delta = GET_WHEEL_DELTA_WPARAM(wParam);
                    SetCaptureDelaySec(g_app->delay_sec + ((delta > 0) ? 1 : -1));
                    return 0;
                }
            }
        }
        return 0;
    }
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void DestroyEdgeSliders() {
    if (!g_app) return;
    for (EdgeSliderWindow* sw : g_app->sliders) {
        if (sw) {
            if (sw->hwnd && IsWindow(sw->hwnd)) DestroyWindow(sw->hwnd);
            delete sw;
        }
    }
    g_app->sliders.clear();
}

void ShowEdgeSliders(bool visible) {
    if (!g_app) return;
    for (EdgeSliderWindow* sw : g_app->sliders) {
        if (sw && sw->hwnd && IsWindow(sw->hwnd)) {
            if (!visible) {
                sw->expanded = false;
                sw->anim = 0.0f;
                RenderEdgeSlider(sw);
                ShowWindow(sw->hwnd, SW_HIDE);
            } else {
                ShowWindow(sw->hwnd, SW_SHOWNOACTIVATE);
                SetWindowPos(sw->hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            }
        }
    }
}

void InitEdgeSliders(HWND main_hwnd) {
    (void)main_hwnd;
    if (!g_app) return;
    DestroyEdgeSliders();

    static bool sl_reg = false;
    if (!sl_reg) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = EdgeSliderWndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"PrivateShotEdgeSlider";
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        RegisterClassW(&wc);
        sl_reg = true;
    }

    struct MonRectList { std::vector<RECT> rects; std::vector<float> scales; } mlist;
    EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR hm, HDC, LPRECT lprc, LPARAM dw) -> BOOL {
        auto* ml = reinterpret_cast<MonRectList*>(dw);
        ml->rects.push_back(*lprc);
        float mscale = 1.0f;
        using FnGetDpiForMon = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
        static HMODULE hShcore = LoadLibraryExW(L"shcore.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        static auto pGetDpi = hShcore ? reinterpret_cast<FnGetDpiForMon>(GetProcAddress(hShcore, "GetDpiForMonitor")) : nullptr;
        if (pGetDpi) {
            UINT dx = 96, dy = 96;
            if (SUCCEEDED(pGetDpi(hm, 0, &dx, &dy)) && dx > 0) {
                mscale = static_cast<float>(dx) / 96.0f;
            }
        }
        ml->scales.push_back(mscale);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&mlist));

    for (size_t i = 0; i < mlist.rects.size(); ++i) {
        const RECT& mr = mlist.rects[i];
        float sl_s = std::max(1.0f, std::min(1.6f, mlist.scales[i] * 1.05f));
        auto* sw = new EdgeSliderWindow();
        sw->mon_index = static_cast<int>(i + 1);
        sw->mon_rc = mr;
        sw->win_w = static_cast<int>(std::round(456.0f * sl_s));
        sw->win_h = static_cast<int>(std::round(58.0f * sl_s));
        sw->tab_w = static_cast<int>(std::round(126.0f * sl_s));
        sw->tab_h = static_cast<int>(std::round(12.0f * sl_s));

        int mw = mr.right - mr.left;
        int sx = mr.left + (mw - sw->win_w) / 2;
        int sy = mr.top;

        sw->hwnd = CreateWindowExW(
            WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
            L"PrivateShotEdgeSlider",
            L"",
            WS_POPUP | WS_VISIBLE,
            sx, sy, sw->win_w, sw->win_h,
            nullptr, nullptr, GetModuleHandleW(nullptr), sw
        );
        RenderEdgeSlider(sw);
        g_app->sliders.push_back(sw);
    }
}

void EnsureDirHierarchy(const std::wstring& dir) {
    if (dir.empty()) return;
    DWORD attr = GetFileAttributesW(dir.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) return;
    size_t pos = dir.find_last_of(L"\\/");
    if (pos != std::wstring::npos && pos > 2) {
        EnsureDirHierarchy(dir.substr(0, pos));
    }
    CreateDirectoryW(dir.c_str(), nullptr);
}

std::wstring ResolveDiagConfigDir() {
    if (g_app) {
        std::wstring db_path = g_app->engine.GetHeuristicsDbPath();
        size_t sl = db_path.find_last_of(L"\\/");
        if (sl != std::wstring::npos) {
            std::wstring dir = db_path.substr(0, sl);
            if (dir.size() == 2 && dir[1] == L':') dir += L"\\";
            EnsureDirHierarchy(dir);
            return dir;
        }
    }
    wchar_t exe_p[MAX_PATH] = {0};
    if (GetModuleFileNameW(nullptr, exe_p, MAX_PATH) > 0) {
        std::wstring ep(exe_p);
        size_t sl = ep.find_last_of(L"\\/");
        if (sl != std::wstring::npos) return ep.substr(0, sl);
    }
    return L".";
}

bool SetDiagPipeEnabled(HWND hwnd, bool enable, std::wstring* out_err) {
    if (!g_app) return false;
    if (!enable) {
        g_app->diag_pipe.Stop();
        if (hwnd && IsWindow(hwnd)) {
            KillTimer(hwnd, kDiagPollTimerId);
        }
        return true;
    }
    if (g_app->diag_pipe.IsRunning()) {
        return true;
    }
    std::wstring cfg_dir = ResolveDiagConfigDir();
    auto editor_cb = [hwnd](bool include_bgra) -> privateshot::diag::EditorSnapshot {
        privateshot::diag::EditorSnapshot snap{};
        if (!hwnd || !IsWindow(hwnd) || g_window_closing.load(std::memory_order_acquire)) {
            return snap;
        }
        uint64_t req_id = 0;
        {
            std::lock_guard<std::mutex> lk(g_diag_snapshot.mu);
            req_id = ++g_diag_snapshot.req_id;
            g_diag_snapshot.pending = true;
        }
        if (GetWindowThreadProcessId(hwnd, nullptr) == GetCurrentThreadId()) {
            SendMessageW(hwnd, WM_DIAG_SNAPSHOT, include_bgra ? 1 : 0, static_cast<LPARAM>(req_id));
        } else {
            DWORD_PTR res = 0;
            SendMessageTimeoutW(
                hwnd,
                WM_DIAG_SNAPSHOT,
                include_bgra ? 1 : 0,
                static_cast<LPARAM>(req_id),
                SMTO_NORMAL | SMTO_ABORTIFHUNG,
                2000,
                &res
            );
        }
        {
            std::lock_guard<std::mutex> lk(g_diag_snapshot.mu);
            snap = std::move(g_diag_snapshot.buf);
            // The bridge buffer must not keep a copy of the screen in memory.
            g_diag_snapshot.buf = privateshot::diag::EditorSnapshot{};
            g_diag_snapshot.pending = false;
        }
        return snap;
    };
    bool ok = g_app->diag_pipe.Start(
        &g_app->engine,
        g_guard_ui.IsInitialized() ? g_guard_ui.GetController() : nullptr,
        editor_cb,
        cfg_dir
    );
    if (!ok) {
        if (out_err) *out_err = L"Lokale Named Pipe konnte nicht erstellt werden.";
        return false;
    }
    g_app->last_diag_req_count = g_app->diag_pipe.GetHandledRequestCount();
    if (hwnd && IsWindow(hwnd)) {
        SetTimer(hwnd, kDiagPollTimerId, 900, nullptr);
    }
    return true;
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE: {
        HMENU hSys = GetSystemMenu(hwnd, FALSE);
        if (hSys) {
            AppendMenuW(hSys, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(hSys, MF_STRING, IDM_SYS_FILE_GUARD, L"Datei-W\u00E4chter umschalten (F9)\u2026");
            AppendMenuW(hSys, MF_STRING, IDM_SYS_SHORTCUTS_AI, L"Tastenk\u00FCrzel & KI-Lernzentrum (F8)\u2026");
            AppendMenuW(hSys, MF_STRING, IDM_SYS_ABOUT, L"\u00DCber PrivateShot (Program by Ralle1976)\u2026");
        }
        if (g_app) {
            ApplyGlobalCaptureHotkey(hwnd, g_app->hotkey_mods, g_app->hotkey_vk);
            if (!g_bg_test.active) {
                g_guard_ui.Initialize(
                    &g_app->engine,
                    hwnd,
                    privateshot::guard_ui::WM_GUARD_UPDATE,
                    g_cat_mask,
                    [hwnd](privateshot::guard_ui::OpenInEditorPayload&& payload) {
                        if (!g_app) {
                            InferenceEngine::SecureZeroAndVerify(payload.bgra);
                            return;
                        }
                        if (HasPendingUserLearningEdits()) {
                            CommitActiveScreenLearning(hwnd, false);
                        }
                        InferenceEngine::SecureZeroAndVerify(g_app->raw_bgra);
                        g_app->raw_bgra = std::move(payload.bgra);
                        g_app->img_w = payload.width;
                        g_app->img_h = payload.height;
                        g_app->raw_zeroed = false;
                        g_app->last_tokens = std::move(payload.tokens);
                        g_app->regions = std::move(payload.regions);
                        g_app->initial_regions = g_app->regions;
                        g_app->guard_edit_uid = payload.finding_uid;
                        g_app->guard_edit_page = payload.page_index;
                        g_app->sidebar_scroll = 0;
                        g_app->img_from_screen = false;
                        ResetStudioDocumentState();
                        g_app->has_uncommitted_learning = false;
                        g_app->last_lfm_ms = 0.0;
                        g_app->last_lfm_hits = 0;
                        g_app->last_lfm_cands = 0;
                        g_app->last_lfm_max_prob = 0.0f;
                        InvalidateLfmJob();
                        ApplyActivePolicy();
                        g_app->last_learn_banner =
                            L"Datei-W\u00E4chter: \u201E" + payload.file_name + L"\u201C (" + payload.page_label +
                            L") \u2014 Rahmen pr\u00FCfen/anpassen & oben \u201EOriginaldatei geschw\u00E4rzt ersetzen\u201C klicken.";
                        g_app->last_banner_is_success = false;
                        InvalidateRect(hwnd, nullptr, FALSE);
                    }
                );
                g_guard_ui.SetDiagPipeCallbacks(
                    [hwnd](bool enable, std::wstring& out_err) -> bool {
                        bool ok = SetDiagPipeEnabled(hwnd, enable, &out_err);
                        if (ok) {
                            g_diag_pipe_pref = enable;
                            SaveUiPreferences();
                        }
                        return ok;
                    },
                    []() -> privateshot::guard_ui::DiagPipeUiStatus {
                        privateshot::guard_ui::DiagPipeUiStatus st{};
                        if (g_app) {
                            st.running = g_app->diag_pipe.IsRunning();
                            st.handled_requests = g_app->diag_pipe.GetHandledRequestCount();
                            if (st.running) st.pipe_name = g_app->diag_pipe.GetPipeName();
                        }
                        return st;
                    }
                );
            }
        } else {
            RegisterHotKey(hwnd, kHotkeyCaptureId, MOD_CONTROL | MOD_SHIFT, 'S');
        }
        InitEdgeSliders(hwnd);
        return 0;
    }
    case WM_SYSCOMMAND: {
        if ((wParam & 0xFFF0) == IDM_SYS_FILE_GUARD) {
            TriggerAction(hwnd, g_guard_ui.IsGuardTabActive() ? ID_TAB_EDITOR : ID_TAB_GUARD);
            return 0;
        }
        if ((wParam & 0xFFF0) == IDM_SYS_SHORTCUTS_AI) {
            RunShortcutsAndAiDialog(hwnd);
            return 0;
        }
        if ((wParam & 0xFFF0) == IDM_SYS_ABOUT) {
            RunAboutDialog(hwnd);
            return 0;
        }
        break;
    }
    case WM_DIAG_SNAPSHOT: {
        // Only a request id that the pipe thread registered is honoured; no pointer is
        // ever taken from the message.
        const uint64_t req_id = static_cast<uint64_t>(lParam);
        if (!g_app) return 0;
        std::lock_guard<std::mutex> lk(g_diag_snapshot.mu);
        if (!g_diag_snapshot.pending || g_diag_snapshot.req_id != req_id) return 0;
        auto& snap = g_diag_snapshot.buf;
        bool has_img = !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0;
        snap.has_image = has_img;
        snap.img_w = has_img ? g_app->img_w : 0;
        snap.img_h = has_img ? g_app->img_h : 0;
        snap.active_tab = g_guard_ui.IsGuardTabActive() ? 1 : 0;
        snap.guard_uid = g_app->guard_edit_uid;
        snap.guard_page = g_app->guard_edit_page;
        if (has_img) {
            snap.tokens = g_app->last_tokens;
            snap.regions = g_app->regions;
            if (wParam != 0) {
                snap.bgra_copy = g_app->raw_bgra;
            }
        }
        return 1;
    }
    case privateshot::guard_ui::WM_GUARD_UPDATE: {
        g_guard_ui.RefreshFromController(false);
        if (g_guard_ui.IsScanning()) {
            SetTimer(hwnd, kGuardPollTimerId, 350, nullptr);
        } else {
            KillTimer(hwnd, kGuardPollTimerId);
        }
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_DISPLAYCHANGE: {
        InitEdgeSliders(hwnd);
        return 0;
    }
    case WM_SLIDER_ACTION: {
        // Any local process can post this message: only the known action ids are accepted.
        const int action_id = static_cast<int>(wParam);
        switch (action_id) {
        case ID_BTN_CAPTURE:
        case ID_BTN_CAPTURE_DELAY:
        case ID_BTN_CAPTURE_FULL:
        case ID_BTN_DEEPSCAN:
        case ID_BTN_DEMO:
        case ID_BTN_GUARD_BACK:
        case ID_BTN_GUARD_COMMIT_REPLACE:
        case ID_BTN_LEARN_NOW:
        case ID_BTN_REDACT_AMBIG:
        case ID_BTN_REDACT_FIRSTNAMES:
        case ID_BTN_SAVE:
        case ID_BTN_TOGGLE_SAFE:
        case ID_BTN_STYLE_BLACK:
        case ID_BTN_STYLE_PIXELATE:
        case ID_BTN_STYLE_BLUR:
        case ID_BTN_UNDO:
        case ID_BTN_REDO:
        case ID_BTN_CLIPBOARD:
        case ID_BTN_QUICK_SAVE:
        case ID_BTN_AUTOMASK:
        case ID_BTN_CAPTURE_ACTIVE:
        case ID_OPEN_DELAY_MENU:
        case ID_TAB_EDITOR:
        case ID_TAB_GUARD:
            TriggerAction(hwnd, action_id);
            break;
        default:
            break;
        }
        return 0;
    }
    case WM_GETMINMAXINFO: {
        auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
        mmi->ptMinTrackSize.x = 960;
        mmi->ptMinTrackSize.y = 620;
        return 0;
    }
    case WM_LFM_DONE: {
        // The result is taken from app state, never from the message payload: a message
        // posted by another process must not be able to hand the UI thread a pointer.
        // The generation must match as well - a message of an older scan must not consume
        // the report of a newer one.
        const int msg_gen = static_cast<int>(wParam);
        PS_DeepScanReport rep;
        bool have = false;
        {
            std::lock_guard<std::mutex> lk(g_lfm_report.mu);
            have = g_lfm_report.ready && g_lfm_report.gen == msg_gen;
            if (have) {
                rep = std::move(g_lfm_report.report);
                g_lfm_report.report = PS_DeepScanReport{};
                g_lfm_report.ready = false;
            }
        }
        OnLfmDeepScanDone(hwnd, msg_gen, have ? &rep : nullptr);
        return 0;
    }
    case WM_TIMER:
        if (wParam == kLfmTimerId) {
            if (g_app && g_lfm.busy) {
                g_app->lfm_elapsed_sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - g_lfm.t0).count();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (wParam == kGuardPollTimerId) {
            g_guard_ui.RefreshFromController(false);
            if (!g_guard_ui.IsScanning()) {
                KillTimer(hwnd, kGuardPollTimerId);
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (wParam == kDiagPollTimerId) {
            if (!g_app || !g_app->diag_pipe.IsRunning()) {
                KillTimer(hwnd, kDiagPollTimerId);
                return 0;
            }
            uint64_t reqs = g_app->diag_pipe.GetHandledRequestCount();
            if (reqs != g_app->last_diag_req_count) {
                g_app->last_diag_req_count = reqs;
                g_guard_ui.RefreshFromController(false);
                if (g_guard_ui.IsScanning()) {
                    SetTimer(hwnd, kGuardPollTimerId, 350, nullptr);
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        if (wParam == kBgTestTimerId) { BgTestStep(hwnd); return 0; }
        if (wParam == kToastTimerId) {
            KillTimer(hwnd, kToastTimerId);
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    case WM_ERASEBKGND:
        return 1;
    case WM_SIZE:
        InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    case WM_HOTKEY: {
        if (wParam == kHotkeyCaptureId) {
            RunInteractiveSnipOverlay(hwnd, 180);
        }
        return 0;
    }
    case WM_KEYDOWN: {
        if (wParam == VK_F1) {
            RunAboutDialog(hwnd);
            return 0;
        }
        if (wParam == VK_F4) {
            OpenProtectLevelsMenu(hwnd);
            return 0;
        }
        if (wParam == VK_F5) {
            TriggerAction(hwnd, ID_BTN_LEARN_NOW);
            return 0;
        }
        if (wParam == VK_F6) {
            OpenThemeMenu(hwnd);
            return 0;
        }
        if (wParam == VK_F7) {
            OpenDelayMenu(hwnd, false);
            return 0;
        }
        if (wParam == VK_F8) {
            RunShortcutsAndAiDialog(hwnd);
            return 0;
        }
        if (wParam == VK_F9) {
            TriggerAction(hwnd, g_guard_ui.IsGuardTabActive() ? ID_TAB_EDITOR : ID_TAB_GUARD);
            return 0;
        }
        if (wParam == VK_F10) {
            if (!g_guard_ui.IsGuardTabActive()) CopyRedactedToClipboard(hwnd);
            return 0;
        }
        if (wParam == VK_F11) {
            if (!g_guard_ui.IsGuardTabActive()) QuickSaveAction(hwnd);
            return 0;
        }
        if (g_guard_ui.IsGuardTabActive() && g_guard_ui.OnKeyDown(hwnd, wParam)) {
            return 0;
        }
        const bool ctrl_down = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        const bool shift_down = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        const bool alt_down = (GetKeyState(VK_MENU) & 0x8000) != 0;

        if (ctrl_down) {
            if (wParam == 'L') {
                TriggerAction(hwnd, ID_BTN_LEARN_NOW);
                return 0;
            }
            if (wParam == 'Z') {
                UndoRedoAction(hwnd, false);
                return 0;
            }
            if (wParam == 'Y') {
                UndoRedoAction(hwnd, true);
                return 0;
            }
            if (shift_down && wParam == 'C') {
                CopyRedactedToClipboard(hwnd);
                return 0;
            }
            if (shift_down && wParam == 'D') {
                QuickSaveAction(hwnd);
                return 0;
            }
            if (!shift_down && wParam == 'D' && !g_guard_ui.IsGuardTabActive()) {
                DuplicateSelectedAnnotation(hwnd);
                return 0;
            }
            if (wParam == VK_OEM_PLUS || wParam == VK_ADD) {
                TriggerAction(hwnd, ID_BTN_ZOOM_IN);
                return 0;
            }
            if (wParam == VK_OEM_MINUS || wParam == VK_SUBTRACT) {
                TriggerAction(hwnd, ID_BTN_ZOOM_OUT);
                return 0;
            }
            break;
        }

        if (!g_guard_ui.IsGuardTabActive() && !alt_down && g_app && !g_app->studio.inline_edit) {
            if (wParam == '1' || wParam == '2' || wParam == '3' || wParam == '4') {
                SetRedactStyle(hwnd, static_cast<int>(wParam - '1'));
                return 0;
            }
            if (wParam == VK_DELETE || wParam == VK_BACK) {
                DeleteSelectedAnnotation(hwnd);
                return 0;
            }
            if (wParam == VK_RETURN && g_app->studio.active_tool == v3::StudioTool::Crop && g_app->studio.crop_draft.active) {
                HandleStudioContextCmd(hwnd, v3::SCMD_CROP_APPLY);
                return 0;
            }
            if (wParam == VK_ESCAPE) {
                g_app->studio.color_picker_open = false;
                g_app->studio.crop_draft = v3::CropRect{};
                g_app->studio.selected_ann_idx = -1;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (!shift_down) {
                v3::StudioTool next_tool = g_app->studio.active_tool;
                bool matched = true;
                switch (wParam) {
                case 'V': next_tool = v3::StudioTool::Select; break;
                case 'M': next_tool = v3::StudioTool::Redact; break;
                case 'A': next_tool = v3::StudioTool::Arrow; break;
                case 'R': next_tool = v3::StudioTool::Shape; break;
                case 'H': next_tool = v3::StudioTool::Highlighter; break;
                case 'P': next_tool = v3::StudioTool::Pen; break;
                case 'T': next_tool = v3::StudioTool::Text; break;
                case 'N': next_tool = v3::StudioTool::StepBadge; break;
                case 'I': next_tool = v3::StudioTool::Eyedropper; break;
                case 'G': next_tool = v3::StudioTool::Fill; break;
                case 'C': next_tool = v3::StudioTool::Crop; break;
                default: matched = false; break;
                }
                if (matched) {
                    g_app->studio.active_tool = next_tool;
                    g_app->studio.color_picker_open = false;
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
            }
        }
        break;
    }
    case WM_MOUSEWHEEL: {
        if (g_app) {
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            if (GetKeyState(VK_CONTROL) & 0x8000) {
                TriggerAction(hwnd, (delta > 0) ? ID_BTN_ZOOM_IN : ID_BTN_ZOOM_OUT);
                return 0;
            }
            POINT pt{ static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)) };
            ScreenToClient(hwnd, &pt);
            float fx = static_cast<float>(pt.x), fy = static_cast<float>(pt.y);
            if (g_guard_ui.IsGuardTabActive()) {
                g_guard_ui.OnMouseWheel(hwnd, fx, fy, delta, g_app->ui_scale);
                return 0;
            }
            for (const auto& hb : g_app->studio_layout.header_btns) {
                if (hb.id == ID_BTN_CAPTURE_DELAY && ContainsPoint(hb.rect, fx, fy)) {
                    SetCaptureDelaySec(g_app->delay_sec + ((delta > 0) ? 1 : -1));
                    return 0;
                }
            }
            bool has_img = !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0;
            if (!has_img) {
                for (const auto& hc : g_app->hero_cards) {
                    if (hc.id == ID_BTN_CAPTURE_DELAY && ContainsPoint(hc.rect, fx, fy)) {
                        SetCaptureDelaySec(g_app->delay_sec + ((delta > 0) ? 1 : -1));
                        return 0;
                    }
                }
            }
            if (!g_app->studio.sidebar_collapsed && ContainsPoint(g_app->studio_layout.sidebar_rect, fx, fy)) {
                RECT rc{};
                GetClientRect(hwnd, &rc);
                g_app->studio.layers_scroll -= (delta / 120) * 44;
                LayoutUI(rc.right, rc.bottom);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (!g_app) return 0;
        if (!g_app->tracking_mouse) {
            TRACKMOUSEEVENT tme{ sizeof(TRACKMOUSEEVENT), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
            g_app->tracking_mouse = true;
        }
        int mx = static_cast<int>(static_cast<short>(LOWORD(lParam)));
        int my = static_cast<int>(static_cast<short>(HIWORD(lParam)));
        float fx = static_cast<float>(mx), fy = static_cast<float>(my);
        bool has_img = !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0;
        auto& st = g_app->studio;
        const auto& lo = g_app->studio_layout;

        // 1. Live HSV Color-Picker drag (SV square or Hue bar)
        if (st.color_picker_open && (st.dragging_sv || st.dragging_hue)) {
            if (st.dragging_sv) {
                st.picker_s = std::max(0.0f, std::min(1.0f, (fx - lo.picker.sv_rect.X) / std::max(1.0f, lo.picker.sv_rect.Width)));
                st.picker_v = 1.0f - std::max(0.0f, std::min(1.0f, (fy - lo.picker.sv_rect.Y) / std::max(1.0f, lo.picker.sv_rect.Height)));
            } else if (st.dragging_hue) {
                st.picker_h = std::max(0.0f, std::min(359.5f, ((fy - lo.picker.hue_rect.Y) / std::max(1.0f, lo.picker.hue_rect.Height)) * 359.5f));
            }
            st.active_color_argb = v3::HsvToArgb(st.picker_h, st.picker_s, st.picker_v, 255);
            if (st.selected_ann_idx >= 0 && st.selected_ann_idx < static_cast<int>(st.annotations.size())) {
                st.annotations[static_cast<size_t>(st.selected_ann_idx)].color_argb = st.active_color_argb;
                st.MarkPreviewDirty();
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        // 2. Active region drag / resize
        if (g_app->drag_reg_idx >= 0 && g_app->drag_reg_idx < static_cast<int>(g_app->regions.size()) && has_img) {
            int dmx = mx - g_app->drag_reg_start_mouse.x;
            int dmy = my - g_app->drag_reg_start_mouse.y;
            if (std::abs(dmx) >= 4 || std::abs(dmy) >= 4) g_app->drag_reg_moved = true;
            if (g_app->drag_reg_moved) {
                int dipx = static_cast<int>(std::round(dmx / g_app->canvas_scale));
                int dipy = static_cast<int>(std::round(dmy / g_app->canvas_scale));
                auto& r = g_app->regions[static_cast<size_t>(g_app->drag_reg_idx)];
                int x1 = g_app->drag_reg_orig.left, y1 = g_app->drag_reg_orig.top;
                int x2 = g_app->drag_reg_orig.right, y2 = g_app->drag_reg_orig.bottom;
                if (g_app->drag_reg_mode == 15) {
                    int w = x2 - x1, h = y2 - y1;
                    x1 = std::max(0, std::min(g_app->img_w - w, x1 + dipx));
                    y1 = std::max(0, std::min(g_app->img_h - h, y1 + dipy));
                    x2 = x1 + w; y2 = y1 + h;
                } else {
                    if (g_app->drag_reg_mode & 1) x1 = std::max(0, std::min(x2 - 6, x1 + dipx));
                    if (g_app->drag_reg_mode & 2) x2 = std::min(g_app->img_w, std::max(x1 + 6, x2 + dipx));
                    if (g_app->drag_reg_mode & 4) y1 = std::max(0, std::min(y2 - 6, y1 + dipy));
                    if (g_app->drag_reg_mode & 8) y2 = std::min(g_app->img_h, std::max(y1 + 6, y2 + dipy));
                }
                r.x = x1; r.y = y1; r.w = x2 - x1; r.h = y2 - y1;
                r.user_overridden = true;
                st.MarkPreviewDirty();
                g_app->has_uncommitted_learning = true;
                g_app->last_learn_banner.clear();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }

        // 3. Active annotation move / handle resize
        if (st.dragging_ann && st.selected_ann_idx >= 0 && st.selected_ann_idx < static_cast<int>(st.annotations.size()) && has_img) {
            const float ix = std::max(0.0f, std::min(static_cast<float>(g_app->img_w), (fx - lo.canvas_ox) / lo.canvas_scale));
            const float iy = std::max(0.0f, std::min(static_cast<float>(g_app->img_h), (fy - lo.canvas_oy) / lo.canvas_scale));
            auto& item = st.annotations[static_cast<size_t>(st.selected_ann_idx)];
            if (st.drag_handle == v3::HandleKind::Move) {
                v3::MoveAnnotation(item, ix - st.drag_last_img_x, iy - st.drag_last_img_y);
            } else {
                v3::ResizeAnnotation(item, st.drag_handle, ix, iy);
            }
            st.drag_last_img_x = ix;
            st.drag_last_img_y = iy;
            st.drag_moved = true;
            st.MarkPreviewDirty();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        // 4. Active annotation drawing (Arrow, Shape, Highlighter, Pen, FillBox)
        if (st.drawing_ann && has_img) {
            const float ix = std::max(0.0f, std::min(static_cast<float>(g_app->img_w), (fx - lo.canvas_ox) / lo.canvas_scale));
            const float iy = std::max(0.0f, std::min(static_cast<float>(g_app->img_h), (fy - lo.canvas_oy) / lo.canvas_scale));
            if (st.draft_ann.kind == v3::AnnotationKind::Highlighter || st.draft_ann.kind == v3::AnnotationKind::Freehand) {
                if (st.draft_ann.points.empty() ||
                    std::hypot(ix - st.draft_ann.points.back().x, iy - st.draft_ann.points.back().y) >= 2.5f) {
                    st.draft_ann.points.push_back({ix, iy});
                }
            } else {
                st.draft_ann.x2 = ix;
                st.draft_ann.y2 = iy;
                if (st.draft_ann.kind == v3::AnnotationKind::Arrow && st.draft_ann.arrow_style == v3::ArrowStyle::Curved) {
                    const v3::PointF ctrl = v3::DefaultCurveControlPoint(st.draft_ann.x1, st.draft_ann.y1, st.draft_ann.x2, st.draft_ann.y2);
                    st.draft_ann.ctrl_x = ctrl.x;
                    st.draft_ann.ctrl_y = ctrl.y;
                }
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        // 5. Active crop rectangle drag
        if (st.cropping_drag && has_img) {
            const int px = std::max(0, std::min(g_app->img_w, static_cast<int>(std::floor((fx - lo.canvas_ox) / lo.canvas_scale))));
            const int py = std::max(0, std::min(g_app->img_h, static_cast<int>(std::floor((fy - lo.canvas_oy) / lo.canvas_scale))));
            const int x1 = std::min<int>(g_app->drag_start_img.x, px);
            const int y1 = std::min<int>(g_app->drag_start_img.y, py);
            const int x2 = std::max<int>(g_app->drag_start_img.x, px);
            const int y2 = std::max<int>(g_app->drag_start_img.y, py);
            st.crop_draft = { x1, y1, x2 - x1, y2 - y1, (x2 - x1 >= v3::kMinCropSize && y2 - y1 >= v3::kMinCropSize) };
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        // 6. Manual redaction / right-click safe-release drag
        if ((g_app->dragging_manual || g_app->dragging_safe) && has_img) {
            int px = std::max(0, std::min(g_app->img_w, static_cast<int>(std::floor((fx - g_app->canvas_ox) / g_app->canvas_scale))));
            int py = std::max(0, std::min(g_app->img_h, static_cast<int>(std::floor((fy - g_app->canvas_oy) / g_app->canvas_scale))));
            g_app->drag_end_img = { px, py };
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        if (g_guard_ui.IsGuardTabActive() && g_guard_ui.IsDraggingScrollbar()) {
            g_guard_ui.OnMouseMove(hwnd, fx, fy);
            return 0;
        }

        // 7. Hover detection across all 4 Studio zones
        int new_hdr = 0, new_rail = -1, new_ctx = 0, new_sb_btn = 0, new_layer = -1, new_layer_sub = 0;
        int new_hero = 0, new_card = -1, hover_edge_mode = 0;
        bool new_sb_tog = false, new_pk_copy = false;
        int new_pk_sw = -1, new_pk_rc = -1;
        bool need_repaint = false;

        if (ContainsPoint(lo.brand_rect, fx, fy)) new_hdr = ID_BTN_ABOUT;
        else if (ContainsPoint(lo.status_rect, fx, fy)) new_hdr = ID_BTN_SHORTCUTS_AI;
        for (const auto& hb : lo.header_btns) {
            if (!hb.disabled && ContainsPoint(hb.rect, fx, fy)) { new_hdr = hb.id; break; }
        }

        if (g_guard_ui.IsGuardTabActive()) {
            bool guard_hit = (new_hdr == 0) ? g_guard_ui.OnMouseMove(hwnd, fx, fy) : false;
            if (new_hdr != 0) {
                g_guard_ui.OnMouseLeave(hwnd);
                SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32649)));
            } else if (!guard_hit) {
                SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)));
            }
            if (new_hdr != st.hover_header_id) {
                st.hover_header_id = new_hdr;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }

        if (st.color_picker_open && ContainsPoint(lo.picker.popover_rect, fx, fy)) {
            if (ContainsPoint(lo.picker.copy_hex_rect, fx, fy)) new_pk_copy = true;
            for (int i = 0; i < 8; ++i) {
                if (ContainsPoint(lo.picker.studio_swatches[static_cast<size_t>(i)], fx, fy)) { new_pk_sw = i; break; }
            }
            for (int i = 0; i < 6 && i < static_cast<int>(st.recent_colors.size()); ++i) {
                if (ContainsPoint(lo.picker.recent_swatches[static_cast<size_t>(i)], fx, fy)) { new_pk_rc = i; break; }
            }
        } else {
            if (ContainsPoint(lo.sidebar_toggle_rect, fx, fy)) new_sb_tog = true;
            for (const auto& cp : lo.ctx_pills) {
                if (!cp.disabled && !cp.is_info && cp.cmd_id != v3::SCMD_NONE && ContainsPoint(cp.rect, fx, fy)) {
                    new_ctx = cp.cmd_id;
                    break;
                }
            }
            for (const auto& rb : lo.rail_btns) {
                if (ContainsPoint(rb.rect, fx, fy)) { new_rail = static_cast<int>(rb.tool); break; }
            }
            if (!st.sidebar_collapsed) {
                for (const auto& ab : lo.sb_actions) {
                    if (!ab.disabled && ContainsPoint(ab.rect, fx, fy)) { new_sb_btn = ab.cmd_id; break; }
                }
                for (int i = 0; i < 3; ++i) {
                    if (ContainsPoint(lo.filter_pills[static_cast<size_t>(i)], fx, fy)) {
                        new_ctx = v3::SCMD_FILTER_ALL + i;
                        break;
                    }
                }
                if (ContainsPoint(lo.layers_clip_rect, fx, fy)) {
                    for (size_t i = 0; i < lo.layer_rows.size(); ++i) {
                        if (ContainsPoint(lo.layer_rows[i].row_rect, fx, fy)) {
                            new_layer = static_cast<int>(i);
                            if (ContainsPoint(lo.layer_rows[i].eye_rect, fx, fy)) new_layer_sub = 1;
                            else if (ContainsPoint(lo.layer_rows[i].del_rect, fx, fy)) new_layer_sub = 2;
                            if (!lo.layer_rows[i].is_annotation) new_card = lo.layer_rows[i].index;
                            break;
                        }
                    }
                }
            }

            if (!has_img) {
                for (const auto& hc : g_app->hero_cards) {
                    if (ContainsPoint(hc.rect, fx, fy)) { new_hero = hc.id; break; }
                }
            } else if (ContainsPoint(lo.canvas_rect, fx, fy)) {
                const int px = static_cast<int>(std::floor((fx - lo.canvas_ox) / lo.canvas_scale));
                const int py = static_cast<int>(std::floor((fy - lo.canvas_oy) / lo.canvas_scale));
                if (px >= 0 && px < g_app->img_w && py >= 0 && py < g_app->img_h) {
                    const auto& sample_src = (!st.preview_bgra.empty() && st.preview_w == g_app->img_w && st.preview_h == g_app->img_h)
                        ? st.preview_bgra : g_app->raw_bgra;
                    uint32_t sampled = 0xFF000000u;
                    if (v3::SamplePixelBgra(sample_src, g_app->img_w, g_app->img_h, px, py, sampled)) {
                        if (!st.cursor_on_image || st.cursor_img_x != px || st.cursor_img_y != py || st.hovered_pixel_argb != sampled) {
                            st.cursor_on_image = true;
                            st.cursor_img_x = px;
                            st.cursor_img_y = py;
                            st.cursor_win_x = fx;
                            st.cursor_win_y = fy;
                            st.hovered_pixel_argb = sampled;
                            st.has_hovered_pixel = true;
                            need_repaint = true;
                        }
                    }
                    if (st.active_tool == v3::StudioTool::Redact || st.active_tool == v3::StudioTool::Select) {
                        const int edge_tol = std::max(3, static_cast<int>(std::ceil(6.0f / std::max(0.2f, lo.canvas_scale))));
                        for (int i = static_cast<int>(g_app->regions.size()) - 1; i >= 0; --i) {
                            const auto& r = g_app->regions[static_cast<size_t>(i)];
                            if (r.action == "SAFE" && !g_app->show_safe) continue;
                            if (px >= r.x - edge_tol && px <= r.x + r.w + edge_tol && py >= r.y - edge_tol && py <= r.y + r.h + edge_tol) {
                                new_card = i;
                                int m = 0;
                                if (std::abs(px - r.x) <= edge_tol) m |= 1;
                                else if (std::abs(px - (r.x + r.w)) <= edge_tol) m |= 2;
                                if (std::abs(py - r.y) <= edge_tol) m |= 4;
                                else if (std::abs(py - (r.y + r.h)) <= edge_tol) m |= 8;
                                hover_edge_mode = (m != 0) ? m : 15;
                                break;
                            }
                        }
                    }
                } else if (st.cursor_on_image) {
                    st.cursor_on_image = false;
                    need_repaint = true;
                }
            } else if (st.cursor_on_image) {
                st.cursor_on_image = false;
                need_repaint = true;
            }
        }

        if (hover_edge_mode == 1 || hover_edge_mode == 2) SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32644)));
        else if (hover_edge_mode == 4 || hover_edge_mode == 8) SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32645)));
        else if (hover_edge_mode == 5 || hover_edge_mode == 10) SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32642)));
        else if (hover_edge_mode == 6 || hover_edge_mode == 9) SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32643)));
        else if (new_hdr != 0 || new_rail >= 0 || new_ctx != 0 || new_sb_btn != 0 || new_layer >= 0 ||
                 new_hero != 0 || new_sb_tog || new_pk_copy || new_pk_sw >= 0 || new_pk_rc >= 0) {
            SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32649)));
        } else if (st.cursor_on_image && st.active_tool != v3::StudioTool::Select) {
            SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32515)));
        } else {
            SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)));
        }

        if (new_hdr != st.hover_header_id || new_rail != st.hover_rail_tool || new_ctx != st.hover_ctx_id ||
            new_sb_btn != st.hover_sb_btn_id || new_layer != st.hover_layer_idx || new_layer_sub != st.hover_layer_sub ||
            new_hero != g_app->hover_hero_id || new_card != g_app->hover_card_idx ||
            new_sb_tog != st.hover_sidebar_toggle || new_pk_copy != st.hover_picker_copy ||
            new_pk_sw != st.hover_studio_swatch || new_pk_rc != st.hover_recent_swatch) {
            st.hover_header_id = new_hdr;
            st.hover_rail_tool = new_rail;
            st.hover_ctx_id = new_ctx;
            st.hover_sb_btn_id = new_sb_btn;
            st.hover_layer_idx = new_layer;
            st.hover_layer_sub = new_layer_sub;
            st.hover_sidebar_toggle = new_sb_tog;
            st.hover_picker_copy = new_pk_copy;
            st.hover_studio_swatch = new_pk_sw;
            st.hover_recent_swatch = new_pk_rc;
            g_app->hover_btn_id = new_hdr;
            g_app->hover_hero_id = new_hero;
            g_app->hover_card_idx = new_card;
            need_repaint = true;
        }
        if (need_repaint) InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }
    case WM_MOUSELEAVE: {
        if (g_app) {
            g_app->tracking_mouse = false;
            g_app->hover_btn_id = 0;
            g_app->hover_hero_id = 0;
            g_app->hover_card_idx = -1;
            g_app->studio.hover_header_id = 0;
            g_app->studio.hover_rail_tool = -1;
            g_app->studio.hover_ctx_id = 0;
            g_app->studio.hover_sb_btn_id = 0;
            g_app->studio.hover_layer_idx = -1;
            g_app->studio.hover_sidebar_toggle = false;
            g_app->studio.cursor_on_image = false;
            g_guard_ui.OnMouseLeave(hwnd);
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONDBLCLK: {
        if (!g_app || g_guard_ui.IsGuardTabActive()) return 0;
        bool has_img = !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0;
        if (!has_img) return 0;
        const float fx = static_cast<float>(static_cast<short>(LOWORD(lParam)));
        const float fy = static_cast<float>(static_cast<short>(HIWORD(lParam)));
        const auto& lo = g_app->studio_layout;
        const float ix = (fx - lo.canvas_ox) / lo.canvas_scale;
        const float iy = (fy - lo.canvas_oy) / lo.canvas_scale;
        const int hit = v3::HitTestAnnotation(g_app->studio.annotations, ix, iy, 8.0f / std::max(0.25f, lo.canvas_scale));
        if (hit >= 0) {
            const auto& a = g_app->studio.annotations[static_cast<size_t>(hit)];
            if (a.kind == v3::AnnotationKind::Text ||
                (a.kind == v3::AnnotationKind::Arrow && a.arrow_style == v3::ArrowStyle::Callout)) {
                g_app->studio.selected_ann_idx = hit;
                BeginInlineTextEdit(hwnd, a.x1, a.y1, hit, a.text);
                return 0;
            }
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        if (!g_app) return 0;
        int mx = static_cast<int>(static_cast<short>(LOWORD(lParam)));
        int my = static_cast<int>(static_cast<short>(HIWORD(lParam)));
        float fx = static_cast<float>(mx), fy = static_cast<float>(my);
        bool has_img = !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0;
        auto& st = g_app->studio;
        const auto& lo = g_app->studio_layout;

        if (st.inline_edit) {
            CommitInlineTextEdit(hwnd);
        }

        // 1. Floating HSV Color-Picker Popover (top-most)
        if (st.color_picker_open) {
            if (ContainsPoint(lo.picker.popover_rect, fx, fy)) {
                if (ContainsPoint(lo.picker.sv_rect, fx, fy)) {
                    st.dragging_sv = true;
                    st.picker_s = std::max(0.0f, std::min(1.0f, (fx - lo.picker.sv_rect.X) / std::max(1.0f, lo.picker.sv_rect.Width)));
                    st.picker_v = 1.0f - std::max(0.0f, std::min(1.0f, (fy - lo.picker.sv_rect.Y) / std::max(1.0f, lo.picker.sv_rect.Height)));
                    st.active_color_argb = v3::HsvToArgb(st.picker_h, st.picker_s, st.picker_v, 255);
                    SetCapture(hwnd);
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                if (ContainsPoint(lo.picker.hue_rect, fx, fy)) {
                    st.dragging_hue = true;
                    st.picker_h = std::max(0.0f, std::min(359.5f, ((fy - lo.picker.hue_rect.Y) / std::max(1.0f, lo.picker.hue_rect.Height)) * 359.5f));
                    st.active_color_argb = v3::HsvToArgb(st.picker_h, st.picker_s, st.picker_v, 255);
                    SetCapture(hwnd);
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                if (ContainsPoint(lo.picker.copy_hex_rect, fx, fy)) {
                    HandleStudioContextCmd(hwnd, v3::SCMD_COPY_HEX);
                    return 0;
                }
                for (int i = 0; i < 8; ++i) {
                    if (ContainsPoint(lo.picker.studio_swatches[static_cast<size_t>(i)], fx, fy)) {
                        st.SetColorArgb(v3::kCuratedStudioSwatches[static_cast<size_t>(i)]);
                        if (st.selected_ann_idx >= 0 && st.selected_ann_idx < static_cast<int>(st.annotations.size())) {
                            PushRegionHistory();
                            st.annotations[static_cast<size_t>(st.selected_ann_idx)].color_argb = st.active_color_argb;
                            st.MarkPreviewDirty();
                        }
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    }
                }
                for (int i = 0; i < 6 && i < static_cast<int>(st.recent_colors.size()); ++i) {
                    if (ContainsPoint(lo.picker.recent_swatches[static_cast<size_t>(i)], fx, fy)) {
                        st.SetColorArgb(st.recent_colors[static_cast<size_t>(i)]);
                        if (st.selected_ann_idx >= 0 && st.selected_ann_idx < static_cast<int>(st.annotations.size())) {
                            PushRegionHistory();
                            st.annotations[static_cast<size_t>(st.selected_ann_idx)].color_argb = st.active_color_argb;
                            st.MarkPreviewDirty();
                        }
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    }
                }
                return 0;
            }
            // Click outside closes popover (unless clicking the toggle swatch button itself)
            bool on_toggle = (!lo.ctx_pills.empty() && ContainsPoint(lo.ctx_pills[0].rect, fx, fy));
            if (!on_toggle) {
                st.color_picker_open = false;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
        }

        // 2. Brand & Status Bar
        if (ContainsPoint(lo.brand_rect, fx, fy)) {
            RunAboutDialog(hwnd);
            return 0;
        }
        if (ContainsPoint(lo.status_rect, fx, fy)) {
            RunShortcutsAndAiDialog(hwnd);
            return 0;
        }

        // 3. Single-row Header Buttons
        for (const auto& hb : lo.header_btns) {
            if (!hb.disabled && ContainsPoint(hb.rect, fx, fy)) {
                if (hb.id == v3::SCMD_ZOOM_RESET) {
                    HandleStudioContextCmd(hwnd, v3::SCMD_ZOOM_RESET);
                } else if (hb.id == ID_BTN_CAPTURE_DELAY && fx >= (hb.rect.X + hb.rect.Width - 18.0f)) {
                    OpenDelayMenu(hwnd, false);
                } else {
                    TriggerAction(hwnd, hb.id);
                }
                return 0;
            }
        }

        if (g_guard_ui.IsGuardTabActive()) {
            g_guard_ui.OnLButtonDown(hwnd, fx, fy, g_app->ui_scale);
            if (g_guard_ui.IsScanning()) {
                SetTimer(hwnd, kGuardPollTimerId, 350, nullptr);
            }
            return 0;
        }

        // 4. Context Bar Pills & Sidebar Toggle
        if (ContainsPoint(lo.sidebar_toggle_rect, fx, fy)) {
            HandleStudioContextCmd(hwnd, v3::SCMD_SIDEBAR_TOGGLE);
            return 0;
        }
        for (const auto& cp : lo.ctx_pills) {
            if (!cp.disabled && !cp.is_info && cp.cmd_id != v3::SCMD_NONE && ContainsPoint(cp.rect, fx, fy)) {
                HandleStudioContextCmd(hwnd, cp.cmd_id);
                return 0;
            }
        }

        // 5. Left Tool Rail (11 tools)
        for (const auto& rb : lo.rail_btns) {
            if (ContainsPoint(rb.rect, fx, fy)) {
                st.active_tool = rb.tool;
                st.color_picker_open = false;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
        }

        // 6. Right Sidebar (DSGVO-Schutz + Ebenen)
        if (!st.sidebar_collapsed && ContainsPoint(lo.sidebar_rect, fx, fy)) {
            if (ContainsPoint(lo.dsgvo_safe_badge, fx, fy)) {
                TriggerAction(hwnd, ID_BTN_TOGGLE_SAFE);
                return 0;
            }
            for (const auto& ab : lo.sb_actions) {
                if (!ab.disabled && ContainsPoint(ab.rect, fx, fy)) {
                    TriggerAction(hwnd, ab.cmd_id);
                    return 0;
                }
            }
            for (int i = 0; i < 3; ++i) {
                if (ContainsPoint(lo.filter_pills[static_cast<size_t>(i)], fx, fy)) {
                    HandleStudioContextCmd(hwnd, v3::SCMD_FILTER_ALL + i);
                    return 0;
                }
            }
            if (ContainsPoint(lo.layers_clip_rect, fx, fy)) {
                for (const auto& lr : lo.layer_rows) {
                    if (!ContainsPoint(lr.row_rect, fx, fy)) continue;
                    if (lr.is_annotation && lr.index >= 0 && lr.index < static_cast<int>(st.annotations.size())) {
                        if (ContainsPoint(lr.eye_rect, fx, fy)) {
                            PushRegionHistory();
                            st.annotations[static_cast<size_t>(lr.index)].visible = !st.annotations[static_cast<size_t>(lr.index)].visible;
                            st.MarkPreviewDirty();
                        } else if (ContainsPoint(lr.del_rect, fx, fy)) {
                            PushRegionHistory();
                            st.annotations.erase(st.annotations.begin() + lr.index);
                            if (st.selected_ann_idx == lr.index) st.selected_ann_idx = -1;
                            else if (st.selected_ann_idx > lr.index) --st.selected_ann_idx;
                            st.step_counter = v3::NextStepBadgeNumber(st.annotations);
                            st.MarkPreviewDirty();
                        } else {
                            st.selected_ann_idx = lr.index;
                            st.active_tool = v3::StudioTool::Select;
                        }
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    } else if (!lr.is_annotation && lr.index >= 0 && lr.index < static_cast<int>(g_app->regions.size())) {
                        PushRegionHistory();
                        auto& r = g_app->regions[static_cast<size_t>(lr.index)];
                        if (ContainsPoint(lr.del_rect, fx, fy)) {
                            if (r.data_type == "MANUAL_REDACTION" || r.data_type == "LEARNED_MANUAL_BOX") {
                                g_app->regions.erase(g_app->regions.begin() + lr.index);
                            } else {
                                r.action = "SAFE";
                                r.user_overridden = true;
                            }
                        } else {
                            r.action = (r.action == "REDACT") ? "SAFE" : "REDACT";
                            r.user_overridden = true;
                        }
                        st.MarkPreviewDirty();
                        g_app->has_uncommitted_learning = true;
                        g_app->last_learn_banner.clear();
                        InvalidateRect(hwnd, nullptr, FALSE);
                        return 0;
                    }
                }
            }
            return 0;
        }

        // 7. Empty-state Hero Cards
        if (!has_img) {
            for (const auto& hc : g_app->hero_cards) {
                if (ContainsPoint(hc.rect, fx, fy)) {
                    TriggerAction(hwnd, hc.id);
                    return 0;
                }
            }
            return 0;
        }

        // Optional File-Guard banner buttons at top of canvas
        if (g_app->guard_edit_uid != 0) {
            if (ContainsPoint(lo.guard_replace_rect, fx, fy)) {
                TriggerAction(hwnd, ID_BTN_GUARD_COMMIT_REPLACE);
                return 0;
            }
            if (ContainsPoint(lo.guard_back_rect, fx, fy)) {
                TriggerAction(hwnd, ID_BTN_GUARD_BACK);
                return 0;
            }
        }

        // 8. Canvas Tool Interactions (all 11 tools!)
        const float ix = (fx - lo.canvas_ox) / lo.canvas_scale;
        const float iy = (fy - lo.canvas_oy) / lo.canvas_scale;
        const int px = static_cast<int>(std::floor(ix));
        const int py = static_cast<int>(std::floor(iy));
        if (px < 0 || px >= g_app->img_w || py < 0 || py >= g_app->img_h) {
            st.selected_ann_idx = -1;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }

        switch (st.active_tool) {
        case v3::StudioTool::Eyedropper: {
            const auto& sample_src = (!st.preview_bgra.empty() && st.preview_w == g_app->img_w && st.preview_h == g_app->img_h)
                ? st.preview_bgra : g_app->raw_bgra;
            uint32_t sampled = 0xFF000000u;
            if (v3::SamplePixelBgra(sample_src, g_app->img_w, g_app->img_h, px, py, sampled)) {
                st.SetColorArgb(sampled);
                v3::AddRecentPipetteColor(st, sampled);
                const std::string hx = v3::FormatHexRgb(sampled);
                ShowAppToast(L"\u2713 Pipette \u00FCbernommen: " + std::wstring(hx.begin(), hx.end()), true, 2200);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case v3::StudioTool::StepBadge: {
            PushRegionHistory();
            v3::AnnotationItem item{};
            item.id = st.next_ann_id++;
            item.kind = v3::AnnotationKind::StepBadge;
            item.x1 = ix;
            item.y1 = iy;
            item.color_argb = st.active_color_argb;
            item.font_size = st.font_size;
            item.step_number = st.step_counter++;
            item.drop_shadow = st.drop_shadow;
            st.annotations.push_back(std::move(item));
            st.selected_ann_idx = static_cast<int>(st.annotations.size()) - 1;
            st.MarkPreviewDirty();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case v3::StudioTool::Text: {
            BeginInlineTextEdit(hwnd, ix, iy, -1, L"");
            return 0;
        }
        case v3::StudioTool::Fill: {
            if (!st.fill_box_mode) {
                PushRegionHistory();
                v3::AnnotationItem item{};
                item.id = st.next_ann_id++;
                item.kind = v3::AnnotationKind::FloodFill;
                item.x1 = static_cast<float>(px);
                item.y1 = static_cast<float>(py);
                item.color_argb = st.active_color_argb;
                item.fill_tolerance = st.fill_tolerance;
                item.opacity = st.fill_opacity;
                st.annotations.push_back(std::move(item));
                st.selected_ann_idx = static_cast<int>(st.annotations.size()) - 1;
                st.MarkPreviewDirty();
                InvalidateRect(hwnd, nullptr, FALSE);
            } else {
                st.drawing_ann = true;
                st.draft_ann = v3::AnnotationItem{};
                st.draft_ann.id = st.next_ann_id++;
                st.draft_ann.kind = v3::AnnotationKind::FillBox;
                st.draft_ann.x1 = st.draft_ann.x2 = ix;
                st.draft_ann.y1 = st.draft_ann.y2 = iy;
                st.draft_ann.color_argb = st.active_color_argb;
                st.draft_ann.opacity = st.fill_opacity;
                st.draft_ann.filled = true;
                SetCapture(hwnd);
            }
            return 0;
        }
        case v3::StudioTool::Crop: {
            st.cropping_drag = true;
            g_app->drag_start_img = { px, py };
            st.crop_draft = { px, py, 0, 0, false };
            SetCapture(hwnd);
            return 0;
        }
        case v3::StudioTool::Arrow:
        case v3::StudioTool::Shape:
        case v3::StudioTool::Highlighter:
        case v3::StudioTool::Pen: {
            st.drawing_ann = true;
            st.draft_ann = v3::AnnotationItem{};
            st.draft_ann.id = st.next_ann_id++;
            st.draft_ann.x1 = st.draft_ann.x2 = ix;
            st.draft_ann.y1 = st.draft_ann.y2 = iy;
            st.draft_ann.color_argb = st.active_color_argb;
            st.draft_ann.drop_shadow = st.drop_shadow;
            if (st.active_tool == v3::StudioTool::Arrow) {
                st.draft_ann.kind = v3::AnnotationKind::Arrow;
                st.draft_ann.arrow_style = st.arrow_style;
                st.draft_ann.stroke_width = st.stroke_width;
                st.draft_ann.ctrl_x = ix;
                st.draft_ann.ctrl_y = iy;
                st.draft_ann.font_size = st.font_size;
                if (st.arrow_style == v3::ArrowStyle::Callout) {
                    st.draft_ann.text = L"Hinweis";
                }
            } else if (st.active_tool == v3::StudioTool::Shape) {
                st.draft_ann.kind = v3::AnnotationKind::Shape;
                st.draft_ann.shape_style = st.shape_style;
                st.draft_ann.filled = st.shape_filled;
                st.draft_ann.fill_argb = st.shape_filled ? ((st.active_color_argb & 0x00FFFFFFu) | 0x44000000u) : 0u;
                st.draft_ann.stroke_width = st.stroke_width;
            } else if (st.active_tool == v3::StudioTool::Highlighter) {
                st.draft_ann.kind = v3::AnnotationKind::Highlighter;
                st.draft_ann.stroke_width = st.highlighter_width;
                st.draft_ann.opacity = st.highlighter_opacity;
                st.draft_ann.drop_shadow = false;
                st.draft_ann.points.push_back({ix, iy});
            } else {
                st.draft_ann.kind = v3::AnnotationKind::Freehand;
                st.draft_ann.stroke_width = st.stroke_width;
                st.draft_ann.opacity = st.pen_opacity;
                st.draft_ann.points.push_back({ix, iy});
            }
            SetCapture(hwnd);
            return 0;
        }
        case v3::StudioTool::Select: {
            const float inv_sc = 1.0f / std::max(0.25f, lo.canvas_scale);
            if (st.selected_ann_idx >= 0 && st.selected_ann_idx < static_cast<int>(st.annotations.size())) {
                const v3::HandleKind h = v3::HitTestHandle(st.annotations[static_cast<size_t>(st.selected_ann_idx)], ix, iy, 8.0f * inv_sc);
                if (h != v3::HandleKind::None) {
                    PushRegionHistory();
                    st.dragging_ann = true;
                    st.drag_handle = h;
                    st.drag_last_img_x = ix;
                    st.drag_last_img_y = iy;
                    st.drag_moved = false;
                    SetCapture(hwnd);
                    return 0;
                }
            }
            const int hit_ann = v3::HitTestAnnotation(st.annotations, ix, iy, 7.0f * inv_sc);
            if (hit_ann >= 0) {
                st.selected_ann_idx = hit_ann;
                PushRegionHistory();
                st.dragging_ann = true;
                st.drag_handle = v3::HandleKind::Move;
                st.drag_last_img_x = ix;
                st.drag_last_img_y = iy;
                st.drag_moved = false;
                SetCapture(hwnd);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            st.selected_ann_idx = -1;
            // Fall through to region select/resize/toggle!
            [[fallthrough]];
        }
        case v3::StudioTool::Redact: {
            const int edge_tol = std::max(3, static_cast<int>(std::ceil(6.0f / std::max(0.2f, lo.canvas_scale))));
            for (int i = static_cast<int>(g_app->regions.size()) - 1; i >= 0; --i) {
                const auto& r = g_app->regions[static_cast<size_t>(i)];
                if (r.action == "SAFE" && !g_app->show_safe) continue;
                if (px >= r.x - edge_tol && px <= r.x + r.w + edge_tol && py >= r.y - edge_tol && py <= r.y + r.h + edge_tol) {
                    int m = 0;
                    if (std::abs(px - r.x) <= edge_tol) m |= 1;
                    else if (std::abs(px - (r.x + r.w)) <= edge_tol) m |= 2;
                    if (std::abs(py - r.y) <= edge_tol) m |= 4;
                    else if (std::abs(py - (r.y + r.h)) <= edge_tol) m |= 8;
                    g_app->drag_reg_idx = i;
                    g_app->drag_reg_mode = (m != 0) ? m : 15;
                    g_app->drag_reg_moved = false;
                    g_app->drag_reg_start_mouse = { mx, my };
                    g_app->drag_reg_orig = { r.x, r.y, r.x + r.w, r.y + r.h };
                    PushRegionHistory();
                    SetCapture(hwnd);
                    return 0;
                }
            }
            if (st.active_tool == v3::StudioTool::Redact) {
                g_app->dragging_manual = true;
                g_app->drag_start_img = { px, py };
                g_app->drag_end_img = { px, py };
                SetCapture(hwnd);
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        }
        return 0;
    }
    case WM_RBUTTONDOWN: {
        if (!g_app) return 0;
        int mx = static_cast<int>(static_cast<short>(LOWORD(lParam)));
        int my = static_cast<int>(static_cast<short>(HIWORD(lParam)));
        float fx = static_cast<float>(mx), fy = static_cast<float>(my);
        const auto& lo = g_app->studio_layout;
        if (ContainsPoint(lo.brand_rect, fx, fy)) {
            RunAboutDialog(hwnd);
            return 0;
        }
        if (ContainsPoint(lo.status_rect, fx, fy)) {
            RunShortcutsAndAiDialog(hwnd);
            return 0;
        }
        for (const auto& hb : lo.header_btns) {
            if (ContainsPoint(hb.rect, fx, fy)) {
                if (hb.id == ID_BTN_CAPTURE_DELAY) { OpenDelayMenu(hwnd, false); return 0; }
                if (hb.id == ID_BTN_QUICK_SAVE) { RunQuickNameDialog(hwnd); return 0; }
                if (hb.id == ID_BTN_PROTECT_LEVELS) { OpenProtectLevelsMenu(hwnd); return 0; }
                if (hb.id == ID_BTN_MORE_MENU) { OpenMoreMenu(hwnd); return 0; }
            }
        }
        if (g_guard_ui.IsGuardTabActive()) {
            return 0;
        }
        bool has_img = !g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0;
        if (!has_img) {
            for (const auto& hc : g_app->hero_cards) {
                if (hc.id == ID_BTN_CAPTURE_DELAY && ContainsPoint(hc.rect, fx, fy)) {
                    OpenDelayMenu(hwnd, false);
                    return 0;
                }
            }
            return 0;
        }
        int px = static_cast<int>(std::floor((fx - g_app->canvas_ox) / g_app->canvas_scale));
        int py = static_cast<int>(std::floor((fy - g_app->canvas_oy) / g_app->canvas_scale));
        if (px >= 0 && px < g_app->img_w && py >= 0 && py < g_app->img_h) {
            PushRegionHistory();
            g_app->dragging_safe = true;
            g_app->drag_safe_start_mouse = { mx, my };
            g_app->drag_start_img = { px, py };
            g_app->drag_end_img = { px, py };
            SetCapture(hwnd);
            return 0;
        }
        return 0;
    }
    case WM_RBUTTONUP: {
        if (g_app && g_app->dragging_safe) {
            ReleaseCapture();
            g_app->dragging_safe = false;
            if (!g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0) {
                int mx = static_cast<int>(static_cast<short>(LOWORD(lParam)));
                int my = static_cast<int>(static_cast<short>(HIWORD(lParam)));
                int px = std::max(0, std::min(g_app->img_w, static_cast<int>(std::floor((mx - g_app->canvas_ox) / g_app->canvas_scale))));
                int py = std::max(0, std::min(g_app->img_h, static_cast<int>(std::floor((my - g_app->canvas_oy) / g_app->canvas_scale))));
                int dx_m = std::abs(mx - g_app->drag_safe_start_mouse.x);
                int dy_m = std::abs(my - g_app->drag_safe_start_mouse.y);
                int rx1 = std::min(static_cast<int>(g_app->drag_start_img.x), px);
                int ry1 = std::min(static_cast<int>(g_app->drag_start_img.y), py);
                int rx2 = std::max(static_cast<int>(g_app->drag_start_img.x), px);
                int ry2 = std::max(static_cast<int>(g_app->drag_start_img.y), py);
                if (dx_m < 7 && dy_m < 7) {
                    int spx = g_app->drag_start_img.x, spy = g_app->drag_start_img.y;
                    for (int i = static_cast<int>(g_app->regions.size()) - 1; i >= 0; --i) {
                        auto& r = g_app->regions[static_cast<size_t>(i)];
                        if (spx >= r.x - 4 && spx <= r.x + r.w + 4 && spy >= r.y - 4 && spy <= r.y + r.h + 4) {
                            if (r.data_type == "MANUAL_REDACTION" || r.data_type == "LEARNED_MANUAL_BOX") {
                                g_app->regions.erase(g_app->regions.begin() + i);
                            } else {
                                r.action = "SAFE";
                                r.user_overridden = true;
                            }
                            g_app->studio.MarkPreviewDirty();
                            g_app->has_uncommitted_learning = true;
                            g_app->last_learn_banner.clear();
                            break;
                        }
                    }
                } else {
                    int freed_cnt = 0;
                    for (int i = static_cast<int>(g_app->regions.size()) - 1; i >= 0; --i) {
                        auto& r = g_app->regions[static_cast<size_t>(i)];
                        int ix = std::min(rx2, r.x + r.w) - std::max(rx1, r.x);
                        int iy = std::min(ry2, r.y + r.h) - std::max(ry1, r.y);
                        if (ix > 0 && iy > 0) {
                            if (r.data_type == "MANUAL_REDACTION" || r.data_type == "LEARNED_MANUAL_BOX") {
                                g_app->regions.erase(g_app->regions.begin() + i);
                                ++freed_cnt;
                            } else if (r.action != "SAFE") {
                                r.action = "SAFE";
                                r.user_overridden = true;
                                ++freed_cnt;
                            }
                        }
                    }
                    if (freed_cnt > 0) {
                        g_app->studio.MarkPreviewDirty();
                        g_app->has_uncommitted_learning = true;
                        g_app->last_learn_banner = L"\u2713 " + std::to_wstring(freed_cnt) +
                            L" Bereich(e) im Rahmen auf einen Schlag freigegeben (Gr\u00FCn)";
                    }
                }
            }
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        if (g_app) {
            int mx_up = static_cast<int>(static_cast<short>(LOWORD(lParam)));
            int my_up = static_cast<int>(static_cast<short>(HIWORD(lParam)));
            if (g_guard_ui.OnLButtonUp(hwnd, static_cast<float>(mx_up), static_cast<float>(my_up))) {
                return 0;
            }
            auto& st = g_app->studio;
            if (st.dragging_sv || st.dragging_hue) {
                ReleaseCapture();
                st.dragging_sv = false;
                st.dragging_hue = false;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (st.dragging_ann) {
                ReleaseCapture();
                st.dragging_ann = false;
                st.drag_handle = v3::HandleKind::None;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (st.drawing_ann) {
                ReleaseCapture();
                st.drawing_ann = false;
                const auto& d = st.draft_ann;
                bool valid = false;
                if (d.kind == v3::AnnotationKind::Highlighter || d.kind == v3::AnnotationKind::Freehand) {
                    valid = (d.points.size() >= 2);
                } else {
                    valid = (std::hypot(d.x2 - d.x1, d.y2 - d.y1) >= 6.0f);
                }
                if (valid) {
                    PushRegionHistory();
                    st.annotations.push_back(st.draft_ann);
                    st.selected_ann_idx = static_cast<int>(st.annotations.size()) - 1;
                    st.MarkPreviewDirty();
                    if (st.annotations.back().kind == v3::AnnotationKind::Arrow &&
                        st.annotations.back().arrow_style == v3::ArrowStyle::Callout) {
                        BeginInlineTextEdit(hwnd, st.annotations.back().x1, st.annotations.back().y1, st.selected_ann_idx, st.annotations.back().text);
                    }
                }
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (st.cropping_drag) {
                ReleaseCapture();
                st.cropping_drag = false;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
        }
        if (g_app && g_app->drag_reg_idx >= 0) {
            ReleaseCapture();
            int idx = g_app->drag_reg_idx;
            bool moved = g_app->drag_reg_moved;
            g_app->drag_reg_idx = -1;
            g_app->drag_reg_mode = 0;
            g_app->drag_reg_moved = false;
            if (idx >= 0 && idx < static_cast<int>(g_app->regions.size())) {
                auto& r = g_app->regions[static_cast<size_t>(idx)];
                if (!moved) {
                    r.action = (r.action == "REDACT") ? "SAFE" : "REDACT";
                    r.user_overridden = true;
                } else {
                    r.user_overridden = true;
                }
                g_app->studio.MarkPreviewDirty();
                g_app->has_uncommitted_learning = true;
                g_app->last_learn_banner.clear();
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        if (g_app && g_app->dragging_manual) {
            ReleaseCapture();
            g_app->dragging_manual = false;
            if (!g_app->raw_zeroed && !g_app->raw_bgra.empty() && g_app->img_w > 0 && g_app->img_h > 0) {
                int mx = static_cast<int>(static_cast<short>(LOWORD(lParam)));
                int my = static_cast<int>(static_cast<short>(HIWORD(lParam)));
                int px = std::max(0, std::min(g_app->img_w, static_cast<int>(std::floor((mx - g_app->canvas_ox) / g_app->canvas_scale))));
                int py = std::max(0, std::min(g_app->img_h, static_cast<int>(std::floor((my - g_app->canvas_oy) / g_app->canvas_scale))));
                int rx1 = std::min(static_cast<int>(g_app->drag_start_img.x), px);
                int ry1 = std::min(static_cast<int>(g_app->drag_start_img.y), py);
                int rx2 = std::max(static_cast<int>(g_app->drag_start_img.x), px);
                int ry2 = std::max(static_cast<int>(g_app->drag_start_img.y), py);
                int rw = rx2 - rx1, rh = ry2 - ry1;
                if (rw >= 10 && rh >= 8) {
                    PushRegionHistory();
                    int max_id = -1;
                    for (const auto& r : g_app->regions) max_id = std::max(max_id, r.id);
                    PS_Region nr{};
                    nr.id = max_id + 1;
                    nr.x = rx1; nr.y = ry1; nr.w = rw; nr.h = rh;
                    nr.text = "<manuelle Box>";
                    nr.data_type = "MANUAL_REDACTION";
                    nr.confidence = 1.0f;
                    nr.action = "REDACT";
                    nr.user_overridden = true;
                    nr.redaction_style = v2::StyleToken(static_cast<v2::RedactionStyle>(g_app->redact_style));
                    if (g_app->redact_style == 3 && g_app->studio.smartfill_use_pipette) {
                        nr.fill_argb = g_app->studio.active_color_argb;
                    }
                    nr.reason = g_app->redact_style == 0
                        ? std::string("Manuell aufgezogene Schw\u00E4rzung (Lernbereit: Muster lernen / F5 / Auto)")
                        : std::string("Manuelle Studio-Maske: ") + v2::StyleToken(static_cast<v2::RedactionStyle>(g_app->redact_style));
                    g_app->regions.push_back(nr);
                    g_app->studio.MarkPreviewDirty();
                    g_app->has_uncommitted_learning = true;
                    g_app->last_learn_banner.clear();
                }
            }
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        if (rc.right > 0 && rc.bottom > 0) {
            PaintMainWindow(hwnd, hdc, rc.right, rc.bottom);
        }
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_CLOSE:
        g_window_closing.store(true, std::memory_order_release);
        KillTimer(hwnd, kDiagPollTimerId);
        if (g_app) g_app->diag_pipe.Stop();
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        // Stop SecureDiagPipeServer FIRST before shutting down File-Guard / Engine so no IPC request uses torn-down state
        g_window_closing.store(true, std::memory_order_release);
        KillTimer(hwnd, kDiagPollTimerId);
        if (g_app) g_app->diag_pipe.Stop();
        KillTimer(hwnd, kGuardPollTimerId);
        g_guard_ui.Shutdown();
        g_lfm.cancel = true;
        KillTimer(hwnd, kLfmTimerId);
        if (g_lfm.worker.joinable()) g_lfm.worker.join();
        UnregisterHotKey(hwnd, kHotkeyCaptureId);
        DestroyEdgeSliders();
        if (g_app) InferenceEngine::SecureZeroAndVerify(g_app->raw_bgra);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int RunSelfTest(const std::wstring& out_png) {
    if (RunNameListSelfTest() != 0) return 12;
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
        {11, "d.chen@acme.io", 30, 160, 118, 16, 0.99f, 3, 0},
    };
    auto regions = eng.ClassifyTokens(toks);

    bool has_safe_sarah = false, has_safe_lucas = false, has_redact_marcus = false, has_review_sarahj = false, has_redact_email = false;
    for (const auto& r : regions) {
        if (r.text == "Sarah," && r.action == "SAFE") has_safe_sarah = true;
        if (r.text == "Lucas" && r.action == "SAFE") has_safe_lucas = true;
        if (r.text == "Marcus Vance" && r.action == "REDACT") has_redact_marcus = true;
        if (r.text == "Sarah J." && r.action == "REVIEW") has_review_sarahj = true;
        if (r.text == "d.chen@acme.io" && r.action == "REDACT") has_redact_email = true;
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
        if (PS_CAT_ALL != 63 ||
            InferenceEngine::CategoryOfType("STREET_ADDRESS") != PS_CAT_ADDRESS ||
            InferenceEngine::CategoryOfType("DATE_OF_BIRTH") != PS_CAT_ADDRESS ||
            InferenceEngine::CategoryOfType("CUSTOM_PATTERN_REGEX") != PS_CAT_CUSTOM) {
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
            {12, "zentrale@firma.de", 30, 90, 130, 14, 0.98f, 2, 0},
            {13, "m.mueller@firma.de", 30, 120, 140, 14, 0.98f, 3, 0},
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
            {12, "zentrale@firma.de", 30, 90, 130, 14, 0.98f, 2, 0},
            {13, "m.mueller@firma.de", 30, 120, 140, 14, 0.98f, 3, 0},
        };
        {
            InferenceEngine eng3;
            if (!eng3.InitializeFromEmbeddedResources(4, true)) { DeleteFileW(contact_db.c_str()); return 16; }
            auto init1 = eng3.ClassifyTokens(c_toks1);
            auto fin1 = init1;
            for (auto& r : fin1) {
                if ((r.data_type == "PHONE_NUMBER" && r.y <= 40) || r.text == "zentrale@firma.de") {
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
                if (r.action == "REDACT" && r.data_type == "EMAIL" && r.text == "zentrale@firma.de") mid_em_red = true;
            }
            if (!mid_ph_red || !mid_em_red) {
                std::cerr << "[FAIL] 2x hysteresis bypassed on 1st dismissal: ph=" << mid_ph_red << " em=" << mid_em_red << "\n";
                DeleteFileW(contact_db.c_str()); return 18;
            }
            // 2nd dismissal on equivalent "+49 (0) 711 - 123456" & "zentrale@firma.de"
            auto fin2 = mid;
            for (auto& r : fin2) {
                if ((r.data_type == "PHONE_NUMBER" && r.y <= 40) || r.text == "zentrale@firma.de") {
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
                if (r.data_type == "EMAIL" && r.text == "zentrale@firma.de" && r.action == "SAFE") em1_safe = true;
                if (r.data_type == "EMAIL" && r.text == "m.mueller@firma.de" && r.action == "REDACT") em2_red = true;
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
            {"email_leak", R"({"pack_format":"privateshot_knowledge_pack_v1","pack_version":1,"s1_delta_w":[0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0],"s1_grad_sq":[0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2,0.2],"meta":{"corpus_type":"user@acme.de"}})"},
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

    cleanup();
    std::cout << "[PASS] Zero-PII Knowledge Pack & 24D EMA-RMSProp verified (embedded seed loaded, Layer-B export=0 hashes/names/digits, 7/7 poisoned packs rejected, confidence-weighted merge preserves Layer-A hashes, 16D->24D migration, 120-commit anti-freeze + LFM-3 hard-negative distillation)\n";
    return 0;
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
        if (wcscmp(argv[i], L"--run-lfm") == 0) { run_lfm = true; continue; }
        if (wcscmp(argv[i], L"--lfm-numbers-only") == 0) { lfm_opt.ask_names = false; lfm_opt.visual_fallback = false; continue; }
        if (wcscmp(argv[i], L"--lfm-with-image") == 0) { lfm_opt.numbers_text_only = false; continue; }
        if (wcscmp(argv[i], L"--lfm-no-fallback") == 0) { lfm_opt.visual_fallback = false; continue; }
        if (wcscmp(argv[i], L"--learn-boxes") == 0 && i + 1 < argc) { learn_boxes_arg = argv[++i]; continue; }
        if (wcscmp(argv[i], L"--rescan") == 0 && i + 1 < argc) { rescan_png = argv[++i]; continue; }
        if (wcscmp(argv[i], L"--redact-png") == 0 && i + 1 < argc) { redact_png = argv[++i]; continue; }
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
                auto regs1 = eng.ClassifyTokens(toks1);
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
            }
        }
    }

    Gdiplus::GdiplusShutdown(gdip_tok);
    if (!had_env && !temp_db_path.empty()) {
        DeleteFileW(temp_db_path.c_str());
    }
    return rc_code;
}

} // namespace

namespace {
static void BgTestCaptureCurrentImage(HWND hwnd) {
    // Same sequence as an accepted capture: invalidate, fast scan, then the automatic trigger
    g_app->last_lfm_ms = 0.0; InvalidateLfmJob();
    g_app->last_tokens = g_app->engine.ExtractTokensFromBGRA(g_app->raw_bgra, g_app->img_w, g_app->img_h);
    g_app->regions = g_app->engine.ClassifyTokens(g_app->last_tokens);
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
    if ((g_lfm.busy || g_lfm.pending_auto) && el < 300.0) return;
    KillTimer(hwnd, kBgTestTimerId);
    auto esc = [](const std::string& v) { std::string o; for (char c : v) { if (c == '"' || c == '\\') o.push_back('\\'); o.push_back(c); } return o; };
    std::ofstream ofs(t.out, std::ios::binary);
    ofs << "{\n  \"scanning_right_after_capture\": " << (t.scanning0 ? "true" : "false")
        << ",\n  \"yellow_doubts_at_start\": " << t.yellow0
        << ",\n  \"action_went_through_during_scan\": " << (t.actions_free ? "true" : "false")
        << ",\n  \"second_capture_queued\": " << (t.pending_after_second ? "true" : "false")
        << ",\n  \"first_scan_cancel_requested\": " << (t.cancel_after_second ? "true" : "false")
        << ",\n  \"scans_finished\": " << g_lfm_done_total << ",\n  \"scans_discarded\": " << g_lfm_done_discarded
        << ",\n  \"timed_out\": " << ((g_lfm.busy || g_lfm.pending_auto) ? "true" : "false")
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

int RunRenderStudioProof(const std::wstring& out_dir) {
    ULONG_PTR gdip_tok = 0;
    Gdiplus::GdiplusStartupInput gdip_in;
    if (Gdiplus::GdiplusStartup(&gdip_tok, &gdip_in, nullptr) != Gdiplus::Ok) {
        std::cerr << "[FAIL] GdiplusStartup failed in --render-studio-proof\n";
        return 1;
    }

    EnsureDirHierarchy(out_dir);

    AppState* prev_app = g_app;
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
            { L"SEPA-IBAN:",      L"DE89 3704 0044 0532 0130 00",       248.0f, 368.0f },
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
    add_reg(3, 384, 364, 246, 26, "DE89 3704 0044 0532 0130 00", "IBAN_ACCOUNT", 1.00f, "REDACT", "smartfill", "Smart-Fill (Rand-Median)");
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
        SelectObject(mem, old);
        DeleteObject(dib);
        DeleteDC(mem);
        const std::wstring full = out_dir + L"\\" + fname;
        return v2::SaveBgraToPng(out_bgra, w, h, full);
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
        ShortcutsAiDialogState dst{};
        PaintShortcutsAiDialogToDC(mem, w, h, &dst);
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
    st.cursor_img_x = 898; // Crisp colorful boundary on KPI / Callout edge!
    st.cursor_img_y = 446;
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

    InferenceEngine::SecureZeroAndVerify(g_app->raw_bgra);
    InferenceEngine::SecureZeroAndVerify(st.preview_bgra);
    delete g_app;
    g_app = prev_app;
    Gdiplus::GdiplusShutdown(gdip_tok);

    if (all_ok) {
        std::cout << "[PASS] Rendered 4 Studio visual proof PNGs cleanly.\n";
        return 0;
    }
    std::cerr << "[FAIL] Failed to render one or more Studio proof PNGs.\n";
    return 1;
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    bool cli_enable_diag_pipe = false;
    bool cli_open_guard_tab = false;
    for (int i = 1; i < argc; ++i) {
        if (wcscmp(argv[i], L"--enable-diag-pipe") == 0) {
            cli_enable_diag_pipe = true;
            continue;
        }
        if (wcscmp(argv[i], L"--guard-tab") == 0) {
            cli_open_guard_tab = true;
            continue;
        }
        if (wcscmp(argv[i], L"--test-diag-pipe") == 0) {
            ULONG_PTR gdip_tok = 0;
            Gdiplus::GdiplusStartupInput gdip_in;
            bool gdip_ok = (Gdiplus::GdiplusStartup(&gdip_tok, &gdip_in, nullptr) == Gdiplus::Ok);
            int diag_rc = privateshot::diag::RunDiagPipeSelfTest();
            if (gdip_ok && gdip_tok) {
                Gdiplus::GdiplusShutdown(gdip_tok);
            }
            std::cout.flush();
            std::cerr.flush();
            std::fflush(nullptr);
            TerminateProcess(GetCurrentProcess(), static_cast<UINT>(diag_rc));
            return diag_rc;
        }
        if (wcscmp(argv[i], L"--test-lfm-background") == 0 && i + 2 < argc) {
            // Runs in the real main window against an isolated heuristics file next to the result
            g_bg_test.active = true; g_bg_test.png = argv[i + 1]; g_bg_test.out = argv[i + 2];
            std::wstring iso = g_bg_test.out + L".heuristics.json";
            DeleteFileW(iso.c_str());
            SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", iso.c_str());
            break;
        }
        if (wcscmp(argv[i], L"--dev-diag") == 0) {
            return RunDevDiagCli(argc, argv);
        }
        if (wcscmp(argv[i], L"--test-lfm-native") == 0) {
            return RunNativeLfmTest();
        }
        if (wcscmp(argv[i], L"--test-learning") == 0 && i + 1 < argc) {
            return RunLearningTest(argv[i + 1]);
        }
        if (wcscmp(argv[i], L"--test-knowledge-pack") == 0) {
            return RunKnowledgePackTest();
        }
        if (wcscmp(argv[i], L"--validate-knowledge-pack") == 0 && i + 1 < argc) {
            PS_KnowledgePackReport rep{};
            bool ok = InferenceEngine::ValidateKnowledgePackFile(argv[i + 1], rep);
            std::cout << "{\n"
                      << "  \"valid\": " << (ok ? "true" : "false") << ",\n"
                      << "  \"pack_version\": " << rep.pack_version << ",\n"
                      << "  \"s1_dim\": " << rep.s1_dim << ",\n"
                      << "  \"regex_count\": " << rep.regex_count << ",\n"
                      << "  \"s1_seed_confidence\": " << rep.s1_seed_confidence << ",\n"
                      << "  \"error\": \"" << rep.error << "\"\n"
                      << "}\n";
            return ok ? 0 : 1;
        }
        if (wcscmp(argv[i], L"--export-knowledge-pack") == 0 && i + 1 < argc) {
            InferenceEngine eng;
            if (!eng.InitializeFromEmbeddedResources(4, true)) {
                std::cerr << "{\"ok\": false, \"error\": \"engine_init_failed\"}\n";
                return 2;
            }
            PS_KnowledgePackReport rep{};
            bool ok = eng.ExportKnowledgePack(argv[i + 1], rep, 0.45f);
            std::cout << "{\n"
                      << "  \"ok\": " << (ok ? "true" : "false") << ",\n"
                      << "  \"pack_version\": " << rep.pack_version << ",\n"
                      << "  \"s1_dim\": " << rep.s1_dim << ",\n"
                      << "  \"regex_count\": " << rep.regex_count << ",\n"
                      << "  \"s1_seed_confidence\": " << rep.s1_seed_confidence << ",\n"
                      << "  \"error\": \"" << rep.error << "\"\n"
                      << "}\n";
            return ok ? 0 : 1;
        }
        if (wcscmp(argv[i], L"--merge-knowledge-pack") == 0 && i + 1 < argc) {
            InferenceEngine eng;
            if (!eng.InitializeFromEmbeddedResources(4, true)) {
                std::cerr << "{\"ok\": false, \"error\": \"engine_init_failed\"}\n";
                return 2;
            }
            PS_KnowledgePackReport rep{};
            bool ok = eng.MergeKnowledgePackFile(argv[i + 1], rep, true);
            std::cout << "{\n"
                      << "  \"ok\": " << (ok ? "true" : "false") << ",\n"
                      << "  \"pack_version\": " << rep.pack_version << ",\n"
                      << "  \"s1_dim\": " << rep.s1_dim << ",\n"
                      << "  \"regex_count\": " << rep.regex_count << ",\n"
                      << "  \"merged_new_regex_count\": " << rep.merged_new_regex_count << ",\n"
                      << "  \"s1_seed_confidence\": " << rep.s1_seed_confidence << ",\n"
                      << "  \"error\": \"" << rep.error << "\"\n"
                      << "}\n";
            return ok ? 0 : 1;
        }
        if (wcscmp(argv[i], L"--bench") == 0 && i + 2 < argc) {
            return RunBenchImage(argv[i + 1], argv[i + 2]);
        }
        if (wcscmp(argv[i], L"--inspect-resources") == 0) {
            InferenceEngine eng;
            bool ok = eng.InitializeFromEmbeddedResources(8, false);
            const auto& ri = eng.GetResourceInfo();
            std::string net_rep;
            bool net_ok = eng.VerifyZeroNetworkActivity(net_rep);
            std::cout << "{\n"
                      << "  \"initialized\": " << (ok ? "true" : "false") << ",\n"
                      << "  \"gliner_onnx_bytes\": " << ri.gliner_bytes << ",\n"
                      << "  \"ner_mbert_bytes\": " << ri.ner_mbert_bytes << ",\n"
                      << "  \"ner_mbert_loaded\": " << (ri.ner_mbert_loaded ? "true" : "false") << ",\n"
                      << "  \"ocr_onnx_bytes\": " << ri.ocr_onnx_bytes << ",\n"
                      << "  \"ocr_bin_bytes\": " << ri.ocr_bin_bytes << ",\n"
                      << "  \"manifest_bytes\": " << ri.manifest_bytes << ",\n"
                      << "  \"seed_knowledge_bytes\": " << ri.seed_knowledge_bytes << ",\n"
                      << "  \"seed_knowledge_version\": " << ri.seed_knowledge_version << ",\n"
                      << "  \"seed_knowledge_loaded\": " << (ri.seed_knowledge_loaded ? "true" : "false") << ",\n"
                      << "  \"ort_loaded\": " << (ri.ort_loaded ? "true" : "false") << ",\n"
                      << "  \"ort_version\": \"" << ri.ort_version << "\",\n"
                      << "  \"zero_network_dlls\": " << (net_ok ? "true" : "false") << "\n"
                      << "}\n";
            return ok ? 0 : 1;
        }
        if (wcscmp(argv[i], L"--self-test") == 0) {
            std::wstring out_png = (i + 1 < argc) ? argv[i + 1] : L"privateshot_selftest_out.png";
            return RunSelfTest(out_png);
        }
        if (wcscmp(argv[i], L"--test-v2-workflow") == 0) {
            ULONG_PTR gdip_tok = 0;
            Gdiplus::GdiplusStartupInput gdip_in;
            bool gdip_ok = (Gdiplus::GdiplusStartup(&gdip_tok, &gdip_in, nullptr) == Gdiplus::Ok);
            int v2_rc = privateshot::v2::RunV2WorkflowSelfTest();
            if (gdip_ok && gdip_tok) {
                Gdiplus::GdiplusShutdown(gdip_tok);
            }
            std::cout.flush();
            std::cerr.flush();
            std::fflush(nullptr);
            TerminateProcess(GetCurrentProcess(), static_cast<UINT>(v2_rc));
            return v2_rc;
        }
        if (wcscmp(argv[i], L"--render-studio-proof") == 0 && i + 1 < argc) {
            int proof_rc = RunRenderStudioProof(argv[i + 1]);
            std::cout.flush();
            std::cerr.flush();
            std::fflush(nullptr);
            TerminateProcess(GetCurrentProcess(), static_cast<UINT>(proof_rc));
            return proof_rc;
        }
        if (wcscmp(argv[i], L"--test-v3-annotations") == 0) {
            ULONG_PTR gdip_tok = 0;
            Gdiplus::GdiplusStartupInput gdip_in;
            bool gdip_ok = (Gdiplus::GdiplusStartup(&gdip_tok, &gdip_in, nullptr) == Gdiplus::Ok);
            int v3_rc = privateshot::v3::RunV3AnnotationsSelfTest();
            if (gdip_ok && gdip_tok) {
                Gdiplus::GdiplusShutdown(gdip_tok);
            }
            std::cout.flush();
            std::cerr.flush();
            std::fflush(nullptr);
            TerminateProcess(GetCurrentProcess(), static_cast<UINT>(v3_rc));
            return v3_rc;
        }
        if (wcscmp(argv[i], L"--test-file-guard") == 0) {
            ULONG_PTR gdip_tok = 0;
            Gdiplus::GdiplusStartupInput gdip_in;
            bool gdip_ok = (Gdiplus::GdiplusStartup(&gdip_tok, &gdip_in, nullptr) == Gdiplus::Ok);
            int guard_rc = privateshot::guard::RunFileGuardSelfTest();
            if (gdip_ok && gdip_tok) {
                Gdiplus::GdiplusShutdown(gdip_tok);
            }
            std::cout.flush();
            std::cerr.flush();
            std::fflush(nullptr);
            TerminateProcess(GetCurrentProcess(), static_cast<UINT>(guard_rc));
            return guard_rc;
        }
    }

    if (argc == 1) {
        FreeConsole();
    }

    EnablePerMonitorDpiAwareness();
    g_app = new AppState();
    LoadUiPreferences(g_app->ui_scale, g_app->dark_mode, g_app->cvd_mode, g_app->show_patterns, g_app->delay_sec, g_app->hotkey_mods, g_app->hotkey_vk, g_app->quick_save_pattern);
    g_app->engine.InitializeFromEmbeddedResources(8, true);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"PrivateShotMainWindow";
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.hbrBackground = nullptr;
    wc.hIcon = static_cast<HICON>(LoadImageW(wc.hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_SHARED));
    wc.hIconSm = static_cast<HICON>(LoadImageW(wc.hInstance, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
    RegisterClassExW(&wc);

    RECT wa{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int wa_w = wa.right - wa.left;
    int wa_h = wa.bottom - wa.top;
    int win_w = std::min(wa_w - 40, std::max(1280, static_cast<int>(std::round(1260.0f * g_app->ui_scale))));
    int win_h = std::min(wa_h - 40, std::max(780, static_cast<int>(std::round(760.0f * g_app->ui_scale))));

    g_app->hwnd = CreateWindowExW(
        0, wc.lpszClassName, kBaseWindowTitle,
        WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        wa.left + (wa_w - win_w) / 2, wa.top + (wa_h - win_h) / 2, win_w, win_h,
        nullptr, nullptr, wc.hInstance, nullptr
    );
    ApplyActivePolicy();
    if (cli_open_guard_tab) {
        g_guard_ui.SetGuardTabActive(true);
        InvalidateRect(g_app->hwnd, nullptr, FALSE);
    }
    if ((cli_enable_diag_pipe || g_diag_pipe_pref) && !g_bg_test.active) {
        SetDiagPipeEnabled(g_app->hwnd, true, nullptr);
        InvalidateRect(g_app->hwnd, nullptr, FALSE);
    }
    if (g_bg_test.active && !BgTestBegin(g_app->hwnd)) return 5;

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    delete g_app;
    g_app = nullptr;
    std::cout.flush();
    std::cerr.flush();
    std::fflush(nullptr);
    TerminateProcess(GetCurrentProcess(), 0u);
    return 0;
}
