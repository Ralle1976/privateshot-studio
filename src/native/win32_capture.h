// The ways a screen area reaches the editor: a grabbed area, the region
// overlay, and a scroll session.
// A part of the app's one translation unit: main_win32.cpp includes it in
// definition order, nothing else does.
#ifndef PRIVATESHOT_WIN32_CAPTURE_H
#define PRIVATESHOT_WIN32_CAPTURE_H

namespace {

// =========================================================================
// Screen Capture: Region Overlay, Then the Editor
// =========================================================================

void EnablePerMonitorDpiAwareness() {
    using FnSetDpiCtx = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
    static HMODULE hUser = GetModuleHandleW(L"user32.dll");
    static auto pSetCtx = hUser ? reinterpret_cast<FnSetDpiCtx>(GetProcAddress(hUser, "SetProcessDpiAwarenessContext")) : nullptr;
    if (pSetCtx) pSetCtx(reinterpret_cast<DPI_AWARENESS_CONTEXT>(-4)); // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
    else SetProcessDPIAware();
}

// Brings the main window back after the screen was taken without it.
void RestoreOwnerWindow(HWND owner_hwnd) {
    ShowEdgeSliders(true);
    ShowWindow(owner_hwnd, SW_SHOW);
    if (IsIconic(owner_hwnd)) ShowWindow(owner_hwnd, SW_RESTORE);
    SetForegroundWindow(owner_hwnd);
}

// Learning edits on the current image are applied before another image replaces it.
// Returns what the step has to say: its warning when the profile could not be written,
// its line about what it learned, nothing when there was nothing to learn or to say.
// The banner on the screen belongs to the old image and stays with it - the stash takes
// it into the tray. What the step says belongs to the screen that follows.
// `profile_written` says whether the profile took them.
std::wstring CommitPendingLearning(HWND owner_hwnd, bool* profile_written) {
    if (profile_written) *profile_written = true;
    if (!HasPendingUserLearningEdits()) {
        g_app->last_learn_banner.clear();
        return {};
    }
    std::wstring step_banner;
    std::swap(step_banner, g_app->last_learn_banner);
    CommitActiveScreenLearning(owner_hwnd, false, profile_written);
    std::swap(step_banner, g_app->last_learn_banner);
    return step_banner;
}

// Puts what a learning step has to say on the screen that follows it. Its warning is no
// success; its line about what it learned is one.
void ShowLearnStepBanner(const std::wstring& step_banner, bool profile_written) {
    if (step_banner.empty()) return;
    g_app->last_learn_banner = step_banner;
    g_app->last_banner_is_success = profile_written;
}

// Copies a part of a frozen screen into the editor as the image to work on.
// `area` and `stride_px` are in pixels of the frozen screen, which starts at the
// virtual-desktop position origin_x, origin_y.
void AdoptScreenGrab(const std::vector<uint8_t>& frozen, int stride_px, const RECT& area, int origin_x, int origin_y) {
    const size_t grab_w = static_cast<size_t>(area.right - area.left);
    const size_t grab_h = static_cast<size_t>(area.bottom - area.top);
    InferenceEngine::SecureZeroAndVerify(g_app->raw_bgra);
    g_app->raw_bgra.resize(grab_w * grab_h * 4);
    const size_t src_stride = static_cast<size_t>(stride_px) * 4;
    const size_t dst_stride = grab_w * 4;
    for (size_t r = 0; r < grab_h; ++r) {
        const uint8_t* src_row = frozen.data() + (static_cast<size_t>(area.top) + r) * src_stride + static_cast<size_t>(area.left) * 4;
        uint8_t* dst_row = g_app->raw_bgra.data() + r * dst_stride;
        std::memcpy(dst_row, src_row, dst_stride);
    }
    g_app->img_w = static_cast<int>(grab_w);
    g_app->img_h = static_cast<int>(grab_h);
    g_app->img_screen_x = origin_x + area.left;
    g_app->img_screen_y = origin_y + area.top;
}

// Ends a capture: main window back, then the fast scan on the new image and the
// auto deep scan, as after every other way an image enters the editor.
void FinishScreenCapture(HWND owner_hwnd, bool adopted) {
    RestoreOwnerWindow(owner_hwnd);
    if (adopted && !g_app->raw_zeroed && !g_app->raw_bgra.empty()) {
        g_app->last_ms = AdoptImageIntoEditor(true, g_app->img_screen_x, g_app->img_screen_y);
        RegisterNewActiveTraySlot(L"Monitor");
    }
    g_app->snipping_active = false;
    InvalidateRect(owner_hwnd, nullptr, FALSE);
    if (adopted) MaybeAutoTriggerLfmFallback(owner_hwnd);
}

// Freezes the screen and lets the user pick an area with the overlay: drag a
// frame, click a window, double-click a monitor, Enter for everything.
// Without out_region the area goes to the editor. With it the area is returned
// in screen pixels, the main window stays hidden and the caller ends with
// FinishScreenCapture.
bool RunInteractiveSnipOverlay(HWND owner_hwnd, int delay_ms, RECT* out_region = nullptr) {
    if (!g_app || g_app->snipping_active) return false;
    g_app->snipping_active = true;
    ShowEdgeSliders(false);
    ShowWindow(owner_hwnd, SW_HIDE);
    if (delay_ms >= 500) {
        if (!RunNonActivatingCountdown(delay_ms)) {
            RestoreOwnerWindow(owner_hwnd);
            g_app->snipping_active = false;
            InvalidateRect(owner_hwnd, nullptr, FALSE);
            return false;
        }
    } else {
        Sleep(std::max(180, delay_ms));
    }

    EnablePerMonitorDpiAwareness();
    const int vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    std::vector<uint8_t> frozen;
    int frozen_w = 0, frozen_h = 0;
    snip::SelectionResult picked;
    // The screen is the largest picture the program holds. When the memory for it does
    // not suffice, the capture throws: it is taken here, where nothing of the editor was
    // touched yet. The capture ends and says why - the window comes back, the program
    // goes on. No window procedure takes a throw.
    try {
        if (g_app->engine.CaptureRectToRAM(vx, vy, vw, vh, frozen, frozen_w, frozen_h) && !frozen.empty()) {
            picked = snip::RunSelectionOverlay(frozen, vx, vy, vw, vh, out_region != nullptr);
        }
    } catch (const std::bad_alloc&) {
        InferenceEngine::SecureZeroAndVerify(frozen);
        RestoreOwnerWindow(owner_hwnd);
        g_app->snipping_active = false;
        ShowAppToast(ui::Str(ui::UiKey::CaptureNoMemory), false, 4200);
        InvalidateRect(owner_hwnd, nullptr, FALSE);
        return false;
    }
    bool adopted = false;
    if (picked.accepted) {
        if (out_region != nullptr) {
            *out_region = picked.rect;
            OffsetRect(out_region, vx, vy);
        } else {
            bool profile_written = true;
            const std::wstring step_banner = CommitPendingLearning(owner_hwnd, &profile_written);
            CommitActiveEditorToTraySlot();
            ShowLearnStepBanner(step_banner, profile_written);
            AdoptScreenGrab(frozen, vw, picked.rect, vx, vy);
            adopted = true;
        }
    }
    InferenceEngine::SecureZeroAndVerify(frozen);

    if (out_region != nullptr) {
        // The caller goes on with the area while the main window stays hidden.
        if (picked.accepted) return true;
        RestoreOwnerWindow(owner_hwnd);
        g_app->snipping_active = false;
        InvalidateRect(owner_hwnd, nullptr, FALSE);
        return false;
    }
    FinishScreenCapture(owner_hwnd, adopted);
    return adopted;
}

// Adopts the strip of a scroll capture. It is taller than the screen, so it
// has no place on it and enters the editor the way a file does.
void AdoptScrollStrip(scrollcap::ScrollCaptureResult& result) {
    CommitActiveEditorToTraySlot();
    InferenceEngine::SecureZeroAndVerify(g_app->raw_bgra);
    g_app->raw_bgra = std::move(result.bgra);
    g_app->img_w = result.width;
    g_app->img_h = result.height;
    g_app->last_ms = AdoptImageIntoEditor(false, 0, 0);
    RegisterNewActiveTraySlot(L"Scroll");
}

// Ends a scroll capture: main window back, the strip in the editor or a line
// saying why there is none.
void FinishScrollCapture(HWND owner_hwnd, scrollcap::ScrollCaptureResult& result) {
    const bool adopted = result.end == scrollcap::CaptureEnd::Taken && !result.bgra.empty();
    bool profile_written = true;
    if (adopted) CommitPendingLearning(owner_hwnd, &profile_written);
    RestoreOwnerWindow(owner_hwnd);
    if (adopted) {
        AdoptScrollStrip(result);
        const std::wstring size =
            scrollcap::FormatRows(result.width) + L" \u00D7 " + scrollcap::FormatRows(result.height) + L" px";
        // The banner keeps the size the pill showed and names the limit when
        // the strip ran into it. A learning that stayed in RAM is said with it:
        // the corrections are gone at the next start.
        const std::wstring scroll_text = result.capped
            ? L"Scrollbereich aufgenommen: " + size +
                  L" \u2014 Obergrenze erreicht (12.000 Zeilen oder 64 Megapixel)."
            : L"Scrollbereich aufgenommen: " + size + L" \u2014 Rahmen pr\u00FCfen/anpassen.";
        g_app->last_learn_banner = LearningProfileWarning(profile_written, scroll_text);
        g_app->last_banner_is_success = false;
    } else if (result.end == scrollcap::CaptureEnd::TooSmall) {
        ShowAppToast(L"Scrollbereich zu klein: mindestens " + std::to_wstring(stitch::kMinAreaPx) +
                         L" px breit und hoch w\u00E4hlen",
                     false, 3600);
    } else if (result.end == scrollcap::CaptureEnd::NoMemory) {
        ShowAppToast(L"Scrollbereich konnte nicht angelegt werden: zu wenig Speicher", false, 4200);
    }
    InferenceEngine::SecureZeroAndVerify(result.bgra);
    g_app->snipping_active = false;
    InvalidateRect(owner_hwnd, nullptr, FALSE);
    if (adopted) MaybeAutoTriggerLfmFallback(owner_hwnd);
}

// Takes a scrolling area into one tall image: the overlay picks the area, the
// session follows the scrolling, the strip goes to the editor.
void StartScrollCapture(HWND owner_hwnd) {
    if (!g_app) return;
    RECT region{};
    if (!RunInteractiveSnipOverlay(owner_hwnd, 200, &region)) return;
    scrollcap::ScrollCaptureResult result = scrollcap::RunScrollCaptureSession(g_app->engine, region);
    FinishScrollCapture(owner_hwnd, result);
}

} // namespace

#endif // PRIVATESHOT_WIN32_CAPTURE_H
