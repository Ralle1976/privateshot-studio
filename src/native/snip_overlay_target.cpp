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

namespace {

int Overlap1D(int a1, int a2, int b1, int b2) {
    return std::max(0, std::min(a2, b2) - std::max(a1, b1));
}

int Right(const MonitorSurface& m) { return m.left + m.w; }
int Bottom(const MonitorSurface& m) { return m.top + m.h; }

// The monitor the point lies on, or the nearest one.
const MonitorSurface* MonitorAt(const std::vector<MonitorSurface>& monitors, POINT pt) {
    const MonitorSurface* best = nullptr;
    long long best_distance = -1;
    for (const MonitorSurface& m : monitors) {
        // POINT is LONG on both axes; the zero has to be of the same type.
        const long long dx = std::max<long long>({m.left - pt.x, 0, pt.x - Right(m)});
        const long long dy = std::max<long long>({m.top - pt.y, 0, pt.y - Bottom(m)});
        const long long distance = dx * dx + dy * dy;
        if (best == nullptr || distance < best_distance) {
            best = &m;
            best_distance = distance;
        }
    }
    return best;
}

// Distance of a monitor's rows from the point: 0 when it covers the point's line.
long long RowDistance(const MonitorSurface& m, POINT pt) {
    const long long dy = std::max<long long>({m.top - pt.y, 0, pt.y - Bottom(m)});
    return dy * dy;
}

} // namespace

bool JumpCenter(const std::vector<MonitorSurface>& monitors, POINT screen_pt, JumpKey key, POINT& out_center) {
    const MonitorSurface* current = MonitorAt(monitors, screen_pt);
    if (current == nullptr) return false;
    const MonitorSurface* best = nullptr;
    // What "best" means depends on the key: the widest shared edge and the
    // smallest gap for up and down, the outermost edge for Pos1 and Ende. The
    // edge monitor may be the one the point is on.
    long long best_rank = 0;
    long long best_tie = 0;
    for (const MonitorSurface& m : monitors) {
        if (&m == current && (key == JumpKey::Up || key == JumpKey::Down)) continue;
        long long rank = 0;
        long long tie = 0;
        if (key == JumpKey::Up) {
            if (Bottom(m) > current->top) continue;
            rank = -static_cast<long long>(Overlap1D(m.left, Right(m), current->left, Right(*current)));
            tie = static_cast<long long>(current->top) - Bottom(m);
        } else if (key == JumpKey::Down) {
            if (m.top < Bottom(*current)) continue;
            rank = -static_cast<long long>(Overlap1D(m.left, Right(m), current->left, Right(*current)));
            tie = static_cast<long long>(m.top) - Bottom(*current);
        } else if (key == JumpKey::LeftEdge) {
            rank = m.left;
            tie = RowDistance(m, screen_pt);
        } else {
            rank = -static_cast<long long>(Right(m));
            tie = RowDistance(m, screen_pt);
        }
        if (best == nullptr || rank < best_rank || (rank == best_rank && tie < best_tie)) {
            best = &m;
            best_rank = rank;
            best_tie = tie;
        }
    }
    if (best == nullptr) return false;
    out_center = POINT{best->left + best->w / 2, best->top + best->h / 2};
    return true;
}

} // namespace snip
} // namespace privateshot
