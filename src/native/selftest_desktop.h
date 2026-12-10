#ifndef PRIVATESHOT_SELFTEST_DESKTOP_H
#define PRIVATESHOT_SELFTEST_DESKTOP_H

// Helpers for self-tests that need real top-level windows. Everything they
// create is practically invisible (alpha 1) and never takes the focus, so a
// self-test does not disturb whoever is working at the machine.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>

#include <wchar.h>

namespace privateshot {
namespace selftest {

constexpr wchar_t kPopupClass[] = L"PrivateShotSelfTestPopup";

// A service session has no visible desktop: windows cannot be created or
// hit-tested there, so a self-test that needs them reports itself as skipped.
inline bool HasInteractiveDesktop() {
    wchar_t name[64] = {};
    DWORD needed = 0;
    return GetUserObjectInformationW(GetProcessWindowStation(), UOI_NAME, name, sizeof(name), &needed) != FALSE &&
           _wcsicmp(name, L"WinSta0") == 0;
}

// Gives the window manager time to apply a state change before the next assertion.
inline void PumpMessages(int rounds) {
    for (int round = 0; round < rounds; ++round) {
        MSG msg = {};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(30);
    }
}

// A top-level popup that is topmost but practically invisible on screen, while
// still being a real hit target.
class InvisiblePopup {
public:
    InvisiblePopup() = default;
    InvisiblePopup(const InvisiblePopup&) = delete;
    InvisiblePopup& operator=(const InvisiblePopup&) = delete;
    ~InvisiblePopup() { Destroy(); }

    bool Create(int x, int y, int width, int height) {
        Destroy();
        if (!RegisterClass()) return false;
        // NOACTIVATE: the popup never takes the focus away from the user's window.
        hwnd_ = CreateWindowExW(
            WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_NOACTIVATE, kPopupClass, L"",
            WS_POPUP | WS_VISIBLE, x, y, width, height, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr
        );
        if (hwnd_ != nullptr && !SetLayeredWindowAttributes(hwnd_, 0, 1, LWA_ALPHA)) {
            Destroy();
        }
        return hwnd_ != nullptr;
    }

    void Destroy() {
        if (hwnd_ != nullptr) {
            DestroyWindow(hwnd_);
            hwnd_ = nullptr;
        }
    }

    HWND hwnd() const { return hwnd_; }

    void KeepOnTop() {
        SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }

private:
    static bool RegisterClass() {
        WNDCLASSEXW wc = {};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = DefWindowProcW;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
        wc.lpszClassName = kPopupClass;
        return RegisterClassExW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
    }

    HWND hwnd_ = nullptr;
};

} // namespace selftest
} // namespace privateshot

#endif
