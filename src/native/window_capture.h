#ifndef PRIVATESHOT_WINDOW_CAPTURE_H
#define PRIVATESHOT_WINDOW_CAPTURE_H

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>

namespace privateshot {
namespace winpick {

struct WindowTarget {
    HWND hwnd = nullptr;
    RECT bounds = {};   // visible frame in virtual-screen coordinates (physical pixels)
};

// The top-level window a mouse click at screen_pt would hit, or false when there is none.
bool FindWindowAt(POINT screen_pt, DWORD exclude_pid, WindowTarget& out);

// Visible frame: DWM extended frame bounds, GetWindowRect as fallback, clipped to the virtual desktop.
bool GetWindowTargetBounds(HWND hwnd, RECT& out_bounds);

// Static checks only: visible, not minimized, not cloaked, not click-through, not the desktop, not excluded.
bool IsWindowCapturable(HWND hwnd, DWORD exclude_pid);

int RunWindowCaptureSelfTest();

}  // namespace winpick
}  // namespace privateshot

#endif
