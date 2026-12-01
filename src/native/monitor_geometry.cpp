#include "monitor_geometry.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>

namespace privateshot {
namespace v2 {
namespace {

long long OverlapArea(const Rect& a, const Rect& b) {
    const long long ix = std::min<long long>(a.right(), b.right()) - std::max<long long>(a.x, b.x);
    const long long iy = std::min<long long>(a.bottom(), b.bottom()) - std::max<long long>(a.y, b.y);
    if (ix <= 0 || iy <= 0) return 0;
    return ix * iy;
}

double CentreDistanceSq(const Rect& a, const Rect& b) {
    const double ax = a.x + a.w * 0.5;
    const double ay = a.y + a.h * 0.5;
    const double bx = b.x + b.w * 0.5;
    const double by = b.y + b.h * 0.5;
    return (ax - bx) * (ax - bx) + (ay - by) * (ay - by);
}

} // namespace

bool ContainsPoint(const Rect& r, int x, int y) {
    return x >= r.x && x < r.right() && y >= r.y && y < r.bottom();
}

bool ComputeVirtualBounds(const std::vector<MonitorGeometry>& monitors, Rect& out) {
    out = Rect{};
    if (monitors.empty()) return false;
    long long min_x = std::numeric_limits<long long>::max();
    long long min_y = std::numeric_limits<long long>::max();
    long long max_x = std::numeric_limits<long long>::min();
    long long max_y = std::numeric_limits<long long>::min();
    for (const auto& m : monitors) {
        if (m.rect.w <= 0 || m.rect.h <= 0) continue;
        min_x = std::min<long long>(min_x, m.rect.x);
        min_y = std::min<long long>(min_y, m.rect.y);
        max_x = std::max<long long>(max_x, static_cast<long long>(m.rect.x) + m.rect.w);
        max_y = std::max<long long>(max_y, static_cast<long long>(m.rect.y) + m.rect.h);
    }
    if (min_x > max_x || min_y > max_y) return false;
    out.x = static_cast<int>(min_x);
    out.y = static_cast<int>(min_y);
    out.w = static_cast<int>(max_x - min_x);
    out.h = static_cast<int>(max_y - min_y);
    return out.w > 0 && out.h > 0;
}

Rect NormalizeRect(int x1, int y1, int x2, int y2) {
    Rect r;
    r.x = std::min(x1, x2);
    r.y = std::min(y1, y2);
    r.w = std::abs(x2 - x1);
    r.h = std::abs(y2 - y1);
    return r;
}

bool ClipRectToImage(const Rect& sel, int img_w, int img_h, Rect& out) {
    if (img_w <= 0 || img_h <= 0 || sel.w <= 0 || sel.h <= 0) return false;
    const long long x1 = std::max<long long>(0, sel.x);
    const long long y1 = std::max<long long>(0, sel.y);
    const long long x2 = std::min<long long>(img_w, static_cast<long long>(sel.x) + sel.w);
    const long long y2 = std::min<long long>(img_h, static_cast<long long>(sel.y) + sel.h);
    if (x2 <= x1 || y2 <= y1) return false;
    out.x = static_cast<int>(x1);
    out.y = static_cast<int>(y1);
    out.w = static_cast<int>(x2 - x1);
    out.h = static_cast<int>(y2 - y1);
    return true;
}

Rect MapVirtualSelectionToScreen(const Rect& virtual_bounds, const Rect& selection) {
    Rect out;
    out.x = virtual_bounds.x + selection.x;
    out.y = virtual_bounds.y + selection.y;
    out.w = selection.w;
    out.h = selection.h;
    return out;
}

MonitorGeometry MonitorByIndex(const std::vector<MonitorGeometry>& monitors, int index_one_based) {
    for (const auto& m : monitors) {
        if (m.index == index_one_based) return m;
    }
    return MonitorGeometry{};
}

int MonitorIndexAtPoint(const std::vector<MonitorGeometry>& monitors, int x, int y) {
    if (monitors.empty()) return 0;
    for (const auto& m : monitors) {
        if (ContainsPoint(m.rect, x, y)) return m.index;
    }
    // Nearest monitor by squared centre distance (mirrors MONITOR_DEFAULTTONEAREST).
    int best = monitors.front().index;
    double best_dist = std::numeric_limits<double>::max();
    for (const auto& m : monitors) {
        const double cx = m.rect.x + m.rect.w * 0.5;
        const double cy = m.rect.y + m.rect.h * 0.5;
        const double dx = x - cx;
        const double dy = y - cy;
        const double dist = dx * dx + dy * dy;
        if (dist < best_dist) {
            best_dist = dist;
            best = m.index;
        }
    }
    return best;
}

int NearestMonitorIndex(const std::vector<MonitorGeometry>& monitors, const Rect& window) {
    if (monitors.empty()) return 0;
    int best = monitors.front().index;
    long long best_overlap = 0;
    for (const auto& m : monitors) {
        const long long area = OverlapArea(m.rect, window);
        if (area > best_overlap) {
            best_overlap = area;
            best = m.index;
        }
    }
    if (best_overlap > 0) return best;
    best = monitors.front().index;
    double best_dist = std::numeric_limits<double>::max();
    for (const auto& m : monitors) {
        const double dist = CentreDistanceSq(m.rect, window);
        if (dist < best_dist) {
            best_dist = dist;
            best = m.index;
        }
    }
    return best;
}

double DpiScale(unsigned dpi) {
    if (dpi == 0) return 1.0;
    return static_cast<double>(dpi) / 96.0;
}

Rect ScaleRect(const Rect& r, double factor) {
    Rect out;
    out.x = static_cast<int>(std::lround(r.x * factor));
    out.y = static_cast<int>(std::lround(r.y * factor));
    out.w = static_cast<int>(std::lround(r.w * factor));
    out.h = static_cast<int>(std::lround(r.h * factor));
    return out;
}

Rect SnapRectToMonitors(const Rect& sel, const std::vector<MonitorGeometry>& monitors, int snap_px) {
    if (snap_px <= 0 || monitors.empty()) return sel;
    long long left = sel.x;
    long long right = sel.right();
    long long top = sel.y;
    long long bottom = sel.bottom();
    int best_left = snap_px + 1, best_right = snap_px + 1, best_top = snap_px + 1, best_bottom = snap_px + 1;
    for (const auto& m : monitors) {
        const int dl = std::abs(sel.x - m.rect.x);
        if (dl <= snap_px && dl < best_left) {
            best_left = dl;
            left = m.rect.x;
        }
        const int dr = std::abs(sel.right() - m.rect.right());
        if (dr <= snap_px && dr < best_right) {
            best_right = dr;
            right = m.rect.right();
        }
        const int dt = std::abs(sel.y - m.rect.y);
        if (dt <= snap_px && dt < best_top) {
            best_top = dt;
            top = m.rect.y;
        }
        const int db = std::abs(sel.bottom() - m.rect.bottom());
        if (db <= snap_px && db < best_bottom) {
            best_bottom = db;
            bottom = m.rect.bottom();
        }
    }
    if (right <= left || bottom <= top) return sel;
    Rect out;
    out.x = static_cast<int>(left);
    out.y = static_cast<int>(top);
    out.w = static_cast<int>(right - left);
    out.h = static_cast<int>(bottom - top);
    return out;
}

} // namespace v2
} // namespace privateshot
