// The parts of the overlay's self-test that its files share, and the keyboard
// choice (block I) with its picture. Internal to the self-test:
// RunSnipOverlaySelfTest() calls the parts, nothing else does.
#ifndef PRIVATESHOT_SNIP_OVERLAY_SELFTEST_PARTS_H
#define PRIVATESHOT_SNIP_OVERLAY_SELFTEST_PARTS_H

#include "snip_overlay.h"

#include "selftest_desktop.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace privateshot {
namespace snip {
namespace selftest {

inline void Check(bool ok, const char* text, int& failures) {
    printf(ok ? "[OK]   %s\n" : "[FAIL] %s\n", text);
    if (!ok) {
        ++failures;
    }
}

inline bool SameRect(const RECT& a, const RECT& b) {
    return EqualRect(&a, &b) != FALSE;
}

// What ClipToVirtual must give for an area: its part inside the virtual desktop.
inline RECT InsideVirtual(const RECT& area, const OverlayState& st) {
    RECT c = area;
    c.left = std::max<LONG>(0, c.left);
    c.top = std::max<LONG>(0, c.top);
    c.right = std::min<LONG>(st.vw, c.right);
    c.bottom = std::min<LONG>(st.vh, c.bottom);
    return c;
}

// A hidden overlay window on a state that uses the real virtual desktop, so the
// cursor position the window procedure reads is in range.
struct HiddenOverlay {
    OverlayState st;
    HWND hwnd = nullptr;

    explicit HiddenOverlay(bool region_only) {
        st.vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
        st.vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
        st.vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
        st.vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
        st.region_only = region_only;
        hwnd = CreateOverlayWindow(st, MonitorSurface{40, 40, 400, 300, 1.0f, true}, false);
    }

    ~HiddenOverlay() {
        ReleaseCapture();
        DestroyOverlayWindows(st);
    }

    HiddenOverlay(const HiddenOverlay&) = delete;
    HiddenOverlay& operator=(const HiddenOverlay&) = delete;

    POINT cursor() const {
        POINT pt{};
        GetCursorPos(&pt);
        pt.x = std::max<LONG>(0, std::min<LONG>(st.vw, pt.x - st.vx));
        pt.y = std::max<LONG>(0, std::min<LONG>(st.vh, pt.y - st.vy));
        return pt;
    }

    // Where a frame of the given size has to start so that it begins at the
    // cursor and still lies inside the virtual desktop.
    POINT frame_start(int w, int h) const {
        const POINT c = cursor();
        return POINT{c.x + w <= st.vw ? c.x + w : c.x - w, c.y + h <= st.vh ? c.y + h : c.y - h};
    }
};

inline void Press(HWND hwnd) {
    SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, 0);
}

inline void Release(HWND hwnd) {
    SendMessageW(hwnd, WM_LBUTTONUP, 0, 0);
}

inline void Click(HWND hwnd) {
    Press(hwnd);
    Release(hwnd);
}

// The smallest monitor width at which `text` fits in the instruction bar at
// its smallest type: the bar keeps 44 px on either side.
inline int MinMonitorWidth(Gdiplus::Graphics& gr, const std::wstring& text) {
    return static_cast<int>(std::ceil(BarTextWidth(gr, text, 9.0f))) + 88;
}

// Puts the keyboard point on a state, as a key or the pointer would.
inline void PutPoint(OverlayState& st, int x, int y) {
    st.key_point = POINT{x, y};
    st.key_point_valid = true;
}

// The keyboard choice, acceptance I1 to I8, and the rules of block I around
// it: arrows, span, jump keys, Enter, Esc, the note, the instruction bar in
// both versions and the width the long one needs. Returns the failed checks.
int CheckKeyboard();

// Block N for the overlay: the messages of a session that goes away, of standby
// and of a change of the monitors end the capture the way Esc does; unlocking
// and waking up leave it as it is. Returns the failed checks.
int CheckSessionEnds();

// The picture of the keyboard choice for the acceptance list (I7): three
// synthetic monitors, painted by the overlay's own drawing code. Needs no
// desktop. Returns false when the picture was not written.
bool RenderKeysProof(const std::wstring& out_dir);

// The name of that picture inside the output directory.
std::wstring KeysProofName();

} // namespace selftest
} // namespace snip
} // namespace privateshot

#endif // PRIVATESHOT_SNIP_OVERLAY_SELFTEST_PARTS_H
