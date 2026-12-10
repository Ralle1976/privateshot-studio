#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "snip_overlay.h"

#include "monitor_geometry.h"
#include "window_capture.h"

#include <algorithm>

namespace privateshot {
namespace snip {

std::vector<MonitorSurface> MonitorSurfaces(int vx, int vy, int vw, int vh) {
    struct Entry {
        RECT rc{};
        bool primary = false;
    };
    std::vector<Entry> entries;
    EnumDisplayMonitors(
        nullptr, nullptr,
        [](HMONITOR hm, HDC, LPRECT, LPARAM lp) -> BOOL {
            auto* vec = reinterpret_cast<std::vector<Entry>*>(lp);
            MONITORINFO mi{};
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(hm, &mi)) {
                Entry e;
                e.rc = mi.rcMonitor;
                e.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
                vec->push_back(e);
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&entries)
    );
    std::vector<MonitorSurface> surfaces;
    for (const Entry& e : entries) {
        MonitorSurface s;
        s.left = e.rc.left;
        s.top = e.rc.top;
        s.w = e.rc.right - e.rc.left;
        s.h = e.rc.bottom - e.rc.top;
        s.primary = e.primary;
        surfaces.push_back(s);
    }
    if (surfaces.empty()) {
        MonitorSurface s;
        s.left = vx;
        s.top = vy;
        s.w = vw;
        s.h = vh;
        s.primary = true;
        surfaces.push_back(s);
    }
    return surfaces;
}

void BuildDimmed(const std::vector<uint8_t>& frozen, std::vector<uint8_t>& dim) {
    dim.resize(frozen.size());
    for (size_t i = 0; i < frozen.size(); i += 4) {
        dim[i + 0] = static_cast<uint8_t>((frozen[i + 0] * 42) / 100);
        dim[i + 1] = static_cast<uint8_t>((frozen[i + 1] * 42) / 100);
        dim[i + 2] = static_cast<uint8_t>((frozen[i + 2] * 42) / 100);
        dim[i + 3] = 255;
    }
}

bool ClipToVirtual(const RECT& area, const OverlayState& st, RECT& out) {
    v2::Rect clipped;
    if (!v2::ClipRectToImage(
            v2::Rect{area.left, area.top, area.right - area.left, area.bottom - area.top},
            st.vw, st.vh, clipped
        )) {
        return false;
    }
    out = RECT{clipped.x, clipped.y, clipped.x + clipped.w, clipped.y + clipped.h};
    return true;
}

bool ResolveHoverTarget(POINT screen_pt, RECT& out_screen, DWORD exclude_pid) {
    winpick::WindowTarget hit;
    if (winpick::FindWindowAt(screen_pt, exclude_pid, hit)) {
        out_screen = hit.bounds;
        return true;
    }
    // Over the desktop: the whole monitor, the taskbar included.
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(MonitorFromPoint(screen_pt, MONITOR_DEFAULTTONEAREST), &mi)) return false;
    out_screen = mi.rcMonitor;
    return true;
}

bool UpdateHover(OverlayState& st, POINT screen_pt) {
    RECT target{};
    if (!ResolveHoverTarget(screen_pt, target, GetCurrentProcessId())) return false;
    OffsetRect(&target, -st.vx, -st.vy);
    if (st.hover_valid && EqualRect(&st.hover, &target)) return false;
    st.hover = target;
    st.hover_valid = true;
    return true;
}

} // namespace snip
} // namespace privateshot
