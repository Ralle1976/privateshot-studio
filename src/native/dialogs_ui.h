#pragma once

// PrivateShot v3.0 Modal Dialogs Module
// Pure Win32 + GDI+ (0 network DLLs). Extracted from main_win32.cpp:
//   - AboutDialog (PaintAboutDialog / AboutDialogWndProc / RunAboutDialog)
//   - ShortcutsAiDialog & F8 Knowledge Hub (PaintShortcutsAiDialogToDC /
//     ShortcutsAiDialogWndProc / RunShortcutsAndAiDialog /
//     RunIsolatedInMemoryLearningVerification)

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include <cstdint>
#include <string>

#include "privateshot_inference.h"

namespace privateshot {
namespace dialogs {

struct AboutTheme {
    uint32_t win_bg = 0;
    uint32_t toolbar_bg = 0;
    uint32_t divider = 0;
    uint32_t primary_bg = 0;
    uint32_t primary_hover = 0;
    uint32_t text_main = 0;
    uint32_t text_sub = 0;
    uint32_t card_bg = 0;
    uint32_t card_border = 0;
    uint32_t btn_bg = 0;
    uint32_t btn_hover = 0;
    uint32_t btn_border = 0;
};

struct DialogHost {
    InferenceEngine* engine = nullptr;
    bool dark_mode = false;
    int cvd_mode = 0;
    bool show_patterns = false;
    float ui_scale = 1.25f;
    UINT hotkey_mods = 0;
    UINT hotkey_vk = 0;
    bool hotkey_conflict = false;
    bool portable_mode = false;
    int app_icon_res_id = 0;
    int shortcuts_ai_icon_id = 0;
    AboutTheme about_theme{};

    void (*open_help)(HWND owner) = nullptr;
    std::wstring (*format_hotkey)(UINT mods, UINT vk, bool short_form) = nullptr;
    bool (*apply_hotkey)(HWND main_hwnd, UINT mods, UINT vk,
                         UINT* out_mods, UINT* out_vk, bool* out_conflict) = nullptr;
    void (*draw_vector_icon)(Gdiplus::Graphics& gr, int id,
                             float cx, float cy, float sz,
                             const Gdiplus::Color& col) = nullptr;
};

struct AboutDialogState {
    const DialogHost* host = nullptr;
    int hover_id = 0; // 1=Help, 2=CopyRepo, 3=Close
    bool copied = false;
    bool done = false;
    Gdiplus::RectF rc_help{};
    Gdiplus::RectF rc_copy{};
    Gdiplus::RectF rc_close{};
};

struct ShortcutsAiDialogState {
    DialogHost host{};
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

void PaintAboutDialog(HWND hwnd, HDC hdc, AboutDialogState* st);
LRESULT CALLBACK AboutDialogWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
void RunAboutDialog(HWND owner_hwnd, const DialogHost& host);

std::wstring RunIsolatedInMemoryLearningVerification();
void PaintShortcutsAiDialogToDC(HDC hdc, int cw, int ch, ShortcutsAiDialogState* st);
void PaintShortcutsAiDialog(HWND hwnd, HDC hdc, ShortcutsAiDialogState* st);
LRESULT CALLBACK ShortcutsAiDialogWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
void RunShortcutsAndAiDialog(HWND owner_hwnd, DialogHost host);

} // namespace dialogs
} // namespace privateshot
