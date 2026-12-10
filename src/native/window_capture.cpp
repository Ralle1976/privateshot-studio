#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "window_capture.h"

namespace privateshot {
namespace winpick {

namespace {

// dwmapi.dll is resolved at run time so that the exe links without dwmapi.lib.
// The attribute ids are repeated here because dwmapi.h is not included.
constexpr DWORD kDwmwaExtendedFrameBounds = 9;
constexpr DWORD kDwmwaCloaked = 14;

using DwmGetWindowAttributeFn = HRESULT(WINAPI*)(HWND, DWORD, PVOID, DWORD);

struct DwmApi {
    HMODULE module = nullptr;
    DwmGetWindowAttributeFn get_window_attribute = nullptr;
};

DwmApi LoadDwmApi() {
    DwmApi api;
    api.module = LoadLibraryW(L"dwmapi.dll");
    if (api.module != nullptr) {
        api.get_window_attribute = reinterpret_cast<DwmGetWindowAttributeFn>(
            GetProcAddress(api.module, "DwmGetWindowAttribute"));
    }
    return api;
}

// Loaded once per process and deliberately never unloaded.
const DwmApi& Dwm() {
    static const DwmApi s_dwm = LoadDwmApi();
    return s_dwm;
}

// The desktop background (Progman / WorkerW) is never a window target.
bool IsDesktopWindow(HWND hwnd) {
    wchar_t class_name[32] = {};
    GetClassNameW(hwnd, class_name, 32);
    return _wcsicmp(class_name, L"Progman") == 0 || _wcsicmp(class_name, L"WorkerW") == 0;
}

// A set window region replaces the rectangle as hit area; region coordinates
// are window-relative.
bool PointInWindowRegion(HWND hwnd, const RECT& rc, POINT pt) {
    HRGN region = CreateRectRgn(0, 0, 0, 0);
    if (region == nullptr) {
        return true;
    }
    // No region at all (ERROR): the rectangle is the hit area. An empty one
    // (NULLREGION) shows nothing of the window, so nothing of it is hit.
    bool inside = true;
    const int kind = GetWindowRgn(hwnd, region);
    if (kind == NULLREGION) {
        inside = false;
    } else if (kind != ERROR) {
        inside = PtInRegion(region, pt.x - rc.left, pt.y - rc.top) != FALSE;
    }
    DeleteObject(region);
    return inside;
}

struct HitSearch {
    POINT pt = {};
    DWORD exclude_pid = 0;
    HWND found = nullptr;
};

// EnumWindows walks the top-level windows from the top of the z-order, so the
// first window that passes every check is the one a click would reach.
BOOL CALLBACK FindFirstHit(HWND hwnd, LPARAM context) {
    HitSearch* search = reinterpret_cast<HitSearch*>(context);
    if (!IsWindowCapturable(hwnd, search->exclude_pid)) {
        return TRUE;
    }
    RECT rc = {};
    if (!GetWindowRect(hwnd, &rc) || !PtInRect(&rc, search->pt) ||
        !PointInWindowRegion(hwnd, rc, search->pt)) {
        return TRUE;
    }
    search->found = hwnd;
    return FALSE;
}

} // namespace

bool IsWindowCapturable(HWND hwnd, DWORD exclude_pid) {
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd) || IsDesktopWindow(hwnd)) {
        return false;
    }
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (exclude_pid != 0 && pid == exclude_pid) {
        return false;
    }
    // Cloaked windows (suspended apps, other virtual desktops) are enumerated but never seen.
    const DwmApi& dwm = Dwm();
    if (dwm.get_window_attribute != nullptr) {
        DWORD cloaked = 0;
        const HRESULT hr = dwm.get_window_attribute(hwnd, kDwmwaCloaked, &cloaked, sizeof(cloaked));
        if (SUCCEEDED(hr) && cloaked != 0) {
            return false;
        }
    }
    const LONG_PTR ex_style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    const bool layered = (ex_style & WS_EX_LAYERED) != 0;
    // Layered + transparent passes mouse events through, so a click can never land on it.
    if (layered && (ex_style & WS_EX_TRANSPARENT) != 0) {
        return false;
    }
    if (layered) {
        COLORREF color_key = 0;
        BYTE alpha = 0;
        DWORD flags = 0;
        // Only an applied alpha decides: a color-key window reports alpha 0 while
        // being fully visible. A failing call means UpdateLayeredWindow styling,
        // which is not judged as transparent either.
        if (GetLayeredWindowAttributes(hwnd, &color_key, &alpha, &flags) && (flags & LWA_ALPHA) != 0 &&
            alpha == 0) {
            return false;
        }
    }
    return true;
}

bool FindWindowAt(POINT screen_pt, DWORD exclude_pid, WindowTarget& out) {
    out = WindowTarget{};
    HitSearch search;
    search.pt = screen_pt;
    search.exclude_pid = exclude_pid;
    EnumWindows(FindFirstHit, reinterpret_cast<LPARAM>(&search));
    if (search.found == nullptr) {
        return false;
    }
    // The hit test uses the window rect; the target reports the visible frame instead.
    RECT bounds = {};
    if (GetWindowTargetBounds(search.found, bounds)) {
        out.bounds = bounds;
    }
    out.hwnd = search.found;
    return true;
}

bool GetWindowTargetBounds(HWND hwnd, RECT& out_bounds) {
    out_bounds = RECT{};
    RECT frame = {};
    const DwmApi& dwm = Dwm();
    bool have_frame = false;
    if (dwm.get_window_attribute != nullptr) {
        const HRESULT hr = dwm.get_window_attribute(
            hwnd, kDwmwaExtendedFrameBounds, &frame, sizeof(frame));
        have_frame = SUCCEEDED(hr);
    }
    if (!have_frame && !GetWindowRect(hwnd, &frame)) {
        return false;
    }
    RECT desktop = {};
    desktop.left = GetSystemMetrics(SM_XVIRTUALSCREEN);
    desktop.top = GetSystemMetrics(SM_YVIRTUALSCREEN);
    desktop.right = desktop.left + GetSystemMetrics(SM_CXVIRTUALSCREEN);
    desktop.bottom = desktop.top + GetSystemMetrics(SM_CYVIRTUALSCREEN);
    return IntersectRect(&out_bounds, &frame, &desktop) != FALSE;
}

} // namespace winpick
} // namespace privateshot
