// An image file entering the editor: the loader, the open dialog, and the
// UI-scale step (`AdjustUiScale`) that the zoom commands and the More menu use.
// A part of the app's one translation unit: main_win32.cpp includes it in
// definition order, nothing else does.
#ifndef PRIVATESHOT_WIN32_IMAGE_FILE_OPEN_H
#define PRIVATESHOT_WIN32_IMAGE_FILE_OPEN_H

namespace {

// Opens an image file from disk into the editor. The pixels are decoded into a
// scratch buffer first: on any failure the editor keeps the image it had and the
// learning edits still open on it, and the scratch buffer is zeroed before it
// goes out of scope.
bool LoadImageFileIntoEditor(HWND hwnd, const std::wstring& path) {
    if (!g_app) return false;
    std::vector<uint8_t> bgra;
    int w = 0, h = 0;
    std::wstring err;
    if (!imgio::DecodeImageFileToBGRA(path, bgra, w, h, &err)) {
        // The editor keeps its image, so it keeps its banner too: nothing was
        // replaced that would have to be announced.
        InferenceEngine::SecureZeroAndVerify(bgra);
        // Without a window nobody could close the box: the proofs open a file too.
        if (IsWindow(hwnd)) MessageBoxW(hwnd, err.c_str(), L"PrivateShot \u2014 Bilddatei", MB_OK | MB_ICONERROR);
        return false;
    }

    // Learning edits belong to the image in the editor: they are applied only
    // now that the file really replaces it.
    bool profile_written = true;
    CommitPendingLearning(hwnd, &profile_written);
    CommitActiveEditorToTraySlot();
    InferenceEngine::SecureZeroAndVerify(g_app->raw_bgra);
    g_app->raw_bgra = std::move(bgra);
    g_app->img_w = w;
    g_app->img_h = h;
    g_app->last_ms = AdoptImageIntoEditor(false, 0, 0);
    RegisterNewActiveTraySlot(L"Datei");

    // The banner names the file, never the path: an absolute local path has no
    // business in a window that ends up in screenshots and bug reports. A learning
    // that stayed in RAM is said with it.
    const size_t slash = path.find_last_of(L"\\/");
    const std::wstring name = (slash == std::wstring::npos) ? path : path.substr(slash + 1);
    g_app->last_learn_banner = LearningProfileWarning(
        profile_written, L"Datei ge\u00F6ffnet: \u201E" + name + L"\u201C \u2014 Rahmen pr\u00FCfen/anpassen.");
    g_app->last_banner_is_success = false;
    InvalidateRect(hwnd, nullptr, FALSE);
    MaybeAutoTriggerLfmFallback(hwnd);
    return true;
}

bool OpenImageFileIntoEditor(HWND hwnd) {
    if (!g_app || g_app->snipping_active) return false;
    wchar_t file_buf[1024] = {};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = imgio::OpenImageFileFilter();
    ofn.lpstrFile = file_buf;
    ofn.nMaxFile = 1024;
    ofn.lpstrTitle = L"Bilddatei \u00F6ffnen";
    // DONTADDTORECENT: opening an image must not leave a trace in the system's
    // recent-files list, which other programs read and display.
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_DONTADDTORECENT;
    if (!GetOpenFileNameW(&ofn)) return false;  // cancelled, nothing changes
    return LoadImageFileIntoEditor(hwnd, file_buf);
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

} // namespace

#endif // PRIVATESHOT_WIN32_IMAGE_FILE_OPEN_H
