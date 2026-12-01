#pragma once

// Multi-monitor geometry that is independent of Win32 and of the current desktop.
//
// The functions are pure so the shipped self-test can prove the coordinate
// handling for negative monitor origins and mixed DPI scaling without a second
// display attached.

#include <vector>

namespace privateshot {
namespace v2 {

struct Rect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;

    int right() const { return x + w; }
    int bottom() const { return y + h; }
    bool empty() const { return w <= 0 || h <= 0; }
};

struct MonitorGeometry {
    int index = 0;   // 1-based, as shown in the picker
    Rect rect{};     // physical desktop pixels, may have negative x/y
    bool primary = false;
    unsigned dpi = 96;
};

bool ContainsPoint(const Rect& r, int x, int y);

// Bounding box of all monitors. Handles monitors left of / above the primary
// (negative origins) without cutting them off.
bool ComputeVirtualBounds(const std::vector<MonitorGeometry>& monitors, Rect& out);

// Normalised rectangle from two drag points (order independent).
Rect NormalizeRect(int x1, int y1, int x2, int y2);

// Clips a selection to an image of img_w x img_h. Returns false when nothing remains.
bool ClipRectToImage(const Rect& sel, int img_w, int img_h, Rect& out);

// Maps a selection in virtual-desktop coordinates (origin of the captured image)
// back to absolute screen coordinates.
Rect MapVirtualSelectionToScreen(const Rect& virtual_bounds, const Rect& selection);

MonitorGeometry MonitorByIndex(const std::vector<MonitorGeometry>& monitors, int index_one_based);

// Monitor containing the point, or the nearest one when the point is outside all
// monitors (MONITOR_DEFAULTTONEAREST semantics). Returns index 0 when the list is empty.
int MonitorIndexAtPoint(const std::vector<MonitorGeometry>& monitors, int x, int y);

// Monitor with the largest overlap with the window; nearest by centre distance
// when nothing overlaps.
int NearestMonitorIndex(const std::vector<MonitorGeometry>& monitors, const Rect& window);

double DpiScale(unsigned dpi);
Rect ScaleRect(const Rect& r, double factor);

// Snaps edges to nearby monitor borders. Each edge moves at most snap_px.
Rect SnapRectToMonitors(const Rect& sel, const std::vector<MonitorGeometry>& monitors, int snap_px);

} // namespace v2
} // namespace privateshot
