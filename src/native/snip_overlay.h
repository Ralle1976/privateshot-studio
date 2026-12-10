#ifndef PRIVATESHOT_SNIP_OVERLAY_H
#define PRIVATESHOT_SNIP_OVERLAY_H

// PrivateShot Region Overlay Module
// Freezes the screen on every monitor and lets the user pick an area with the
// mouse: drag a frame, click the window under the pointer (the monitor when the
// pointer is over the desktop), double-click for a whole monitor, Enter for
// everything. Pure Win32 + GDI+ (0 network DLLs); extracted from main_win32.cpp.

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
#include <vector>

namespace privateshot {
namespace snip {

// What one run of the overlay chose, in virtual-desktop pixels.
struct SelectionResult {
    bool accepted = false;
    RECT rect{};
};

// The part of the virtual desktop that one overlay window covers.
struct MonitorSurface {
    int left = 0;
    int top = 0;
    int w = 0;
    int h = 0;
    float dpi = 1.0f;
    bool primary = false;
};

// State shared by the overlay windows of all monitors. `frozen` is the whole
// virtual desktop as top-down BGRA and stays owned by the caller; `dim` is the
// darkened copy the overlay shows. Areas are in virtual-desktop pixels.
struct OverlayState {
    int vx = 0, vy = 0, vw = 0, vh = 0;
    const std::vector<uint8_t>* frozen = nullptr;
    std::vector<uint8_t> dim;
    // Area only: the caller goes on with the chosen area itself.
    bool region_only = false;

    bool dragging = false;
    POINT p_start{};
    POINT p_end{};
    bool done = false;
    bool accepted = false;
    RECT sel{};
    // What a click would take right now.
    bool hover_valid = false;
    RECT hover{};
    // A click was made and waits for the end of the double-click time.
    bool click_pending = false;
    std::vector<HWND> windows;
};

// WM_TIMER id that turns a waiting click into its accepted target.
constexpr UINT_PTR kClickTimer = 1;

// Runs the overlay until the user chooses an area or cancels. `frozen` is shown
// as the screen; it is not modified.
SelectionResult RunSelectionOverlay(
    const std::vector<uint8_t>& frozen, int vx, int vy, int vw, int vh, bool region_only
);

// The building blocks below are exposed for the self-test and the capture proof,
// which drive the overlay without a user at the mouse.

// Darkened copy of a frozen screen: 42 % brightness, alpha forced to 255.
void BuildDimmed(const std::vector<uint8_t>& frozen, std::vector<uint8_t>& dim);

// The monitors of the virtual desktop, one overlay window each. A single window
// over all of them would be DPI-scaled on every monitor whose scaling differs
// from the monitor it was created on.
std::vector<MonitorSurface> MonitorSurfaces(int vx, int vy, int vw, int vh);

// Clips an area to the virtual desktop; false when nothing of it remains.
bool ClipToVirtual(const RECT& area, const OverlayState& st, RECT& out);

// The screen area a click at screen_pt takes: the window under the pointer, or
// the monitor when the pointer is over the desktop. Top-level windows of
// exclude_pid are never a target; the app passes its own process id because its
// overlay windows cover the whole screen.
bool ResolveHoverTarget(POINT screen_pt, RECT& out_screen, DWORD exclude_pid);

// Resolves the hover target into the state. Returns true when it changed.
bool UpdateHover(OverlayState& st, POINT screen_pt);

// Draws one monitor's overlay: darkened screen, highlighted area, instruction bar.
void PaintOverlay(Gdiplus::Graphics& gr, const OverlayState& st, const MonitorSurface& mon);

// One overlay window for a monitor; it registers itself in st.windows.
HWND CreateOverlayWindow(OverlayState& st, const MonitorSurface& mon, bool visible);

// Destroys every overlay window of the state.
void DestroyOverlayWindows(OverlayState& st);

int RunSnipOverlaySelfTest();

} // namespace snip
} // namespace privateshot

#endif
