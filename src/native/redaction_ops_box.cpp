#include "redaction_ops_box.h"
#include "redaction_ops_style.h"
#include "redaction_ops_pixel_ops.h"
#include "redaction_ops_smartfill.h"
#include "redaction_ops_utils.h"

#include <algorithm>
#include <vector>

namespace privateshot {
namespace v2 {

int BackgroundLuma(const std::vector<uint8_t>& bgra, int img_w, int img_h, const Box& b) {
    std::vector<int> ring;
    ring.reserve(512);
    const int x0 = std::max(0, b.x - kInkBandMarginPx);
    const int x1 = std::min(img_w, b.x + b.w + kInkBandMarginPx);
    const int y0 = std::max(0, b.y - kInkBandMarginPx);
    const int y1 = std::min(img_h, b.y + b.h + kInkBandMarginPx);
    const int bx0 = std::max(0, b.x);
    const int bx1 = std::min(img_w, b.x + b.w);
    const int by0 = std::max(0, b.y);
    const int by1 = std::min(img_h, b.y + b.h);
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            const bool inside = (x >= bx0 && x < bx1 && y >= by0 && y < by1);
            if (!inside) ring.push_back(LumaAt(bgra, img_w, x, y));
        }
    }
    if (ring.empty()) {
        for (int y = by0; y < by1; ++y) {
            for (int x = bx0; x < bx1; ++x) ring.push_back(LumaAt(bgra, img_w, x, y));
        }
    }
    if (ring.empty()) return 255;
    const size_t mid = ring.size() / 2;
    std::nth_element(ring.begin(), ring.begin() + mid, ring.end());
    return ring[mid];
}

bool ColumnHasInk(const std::vector<uint8_t>& bgra, int img_w, int img_h, int x, int y0, int y1, int bg) {
    if (x < 0 || x >= img_w) return false;
    const int ya = std::max(0, y0);
    const int yb = std::min(img_h, y1);
    for (int y = ya; y < yb; ++y) {
        if (std::abs(LumaAt(bgra, img_w, x, y) - bg) > kInkDelta) return true;
    }
    return false;
}

bool RowHasInk(const std::vector<uint8_t>& bgra, int img_w, int img_h, int y, int x0, int x1, int bg) {
    if (y < 0 || y >= img_h) return false;
    const int xa = std::max(0, x0);
    const int xb = std::min(img_w, x1);
    for (int x = xa; x < xb; ++x) {
        if (std::abs(LumaAt(bgra, img_w, x, y) - bg) > kInkDelta) return true;
    }
    return false;
}

void GrowBoxToInk(Box& b, const std::vector<uint8_t>& bgra, int img_w, int img_h) {
    if (b.w <= 0 || b.h <= 0) return;
    const int bg = BackgroundLuma(bgra, img_w, img_h, b);

    // Horizontal: the text line band is widened a little so a descender (the comma
    // after a surname) is recognised as ink even when the OCR box stops above it.
    const int ry0 = b.y - 2;
    const int ry1 = b.y + b.h + 2;
    int last_ink = -1;
    int gap = 0;
    for (int x = b.x + b.w; x < img_w; ++x) {
        if (ColumnHasInk(bgra, img_w, img_h, x, ry0, ry1, bg)) {
            last_ink = x;
            gap = 0;
        } else {
            if (++gap > kInkGrowGapPx) break;
        }
    }
    if (last_ink >= 0) b.w = last_ink + 1 - b.x;

    int first_ink = -1;
    gap = 0;
    for (int x = b.x - 1; x >= 0; --x) {
        if (ColumnHasInk(bgra, img_w, img_h, x, ry0, ry1, bg)) {
            first_ink = x;
            gap = 0;
        } else {
            if (++gap > kInkGrowGapPx) break;
        }
    }
    if (first_ink >= 0) {
        b.w += b.x - first_ink;
        b.x = first_ink;
    }

    // Vertical: the ascent and the descender of the glyphs, which the OCR box can
    // underestimate by the same margin as its horizontal extent. The margin is fixed
    // on purpose: a gap-tolerant scan chains over the blank rows between two text
    // lines, and dense UI type leaves only 1-3 blank pixels between them - the box
    // would then swallow the line below and with it a name the user wanted to keep.
    const int rx0 = b.x;
    const int rx1 = b.x + b.w;
    const int down_limit = std::min(img_h, b.y + b.h + kInkVerticalMarginPx);
    last_ink = -1;
    for (int y = b.y + b.h; y < down_limit; ++y) {
        if (RowHasInk(bgra, img_w, img_h, y, rx0, rx1, bg)) last_ink = y;
    }
    if (last_ink >= 0) b.h = last_ink + 1 - b.y;

    const int up_limit = std::max(0, b.y - kInkVerticalMarginPx);
    first_ink = -1;
    for (int y = b.y - 1; y >= up_limit; --y) {
        if (RowHasInk(bgra, img_w, img_h, y, rx0, rx1, bg)) first_ink = y;
    }
    if (first_ink >= 0) {
        b.h += b.y - first_ink;
        b.y = first_ink;
    }
}

bool ClipBox(const Box& box, int img_w, int img_h, Box& out) {
    if (img_w <= 0 || img_h <= 0 || box.w <= 0 || box.h <= 0) return false;
    const long long x1 = std::max<long long>(0, box.x);
    const long long y1 = std::max<long long>(0, box.y);
    const long long x2 = std::min<long long>(img_w, static_cast<long long>(box.x) + box.w);
    const long long y2 = std::min<long long>(img_h, static_cast<long long>(box.y) + box.h);
    if (x2 <= x1 || y2 <= y1) return false;
    out = box;
    out.x = static_cast<int>(x1);
    out.y = static_cast<int>(y1);
    out.w = static_cast<int>(x2 - x1);
    out.h = static_cast<int>(y2 - y1);
    return true;
}

std::vector<Box> BuildEffectBoxes(const std::vector<PS_Region>& regions,
                                  int img_w, int img_h,
                                  const std::vector<uint8_t>& src) {
    std::vector<Box> boxes;
    boxes.reserve(regions.size());
    const bool have_src = src.size() >= static_cast<size_t>(img_w) * static_cast<size_t>(img_h) * 4u;
    for (const auto& r : regions) {
        if (r.action != "REDACT") continue;
        Box b;
        b.x = r.x;
        b.y = r.y;
        b.w = r.w;
        b.h = r.h;
        b.style = StyleFromRegion(r);
        b.fill_argb = r.fill_argb;
        if (!IsManualBox(r) && !r.sub_token) {
            // Keep the historical 4 px bleed around detected text so a tight
            // classifier box cannot leave a readable glyph edge behind.
            b.x -= kDetectedBleedPx;
            b.y -= kDetectedBleedPx;
            b.w += kDetectedBleedPx * 2;
            b.h += kDetectedBleedPx * 2;
            // ... and grow the box over the ink that is really there: the OCR rectangle
            // is an estimate made on an upscaled image and can stop short of the glyphs.
            //
            // A sub-token region (a name inside a file name) is the exception: its
            // edges are pixel anchors - the separators in the picture - and the bleed
            // would eat the separator and the file name around it.
            if (have_src) {
                GrowBoxToInk(b, src, img_w, img_h);
            }
        }
        Box clipped;
        if (ClipBox(b, img_w, img_h, clipped)) boxes.push_back(clipped);
    }
    return boxes;
}

void ApplyEffectInPlace(std::vector<uint8_t>& bgra, int img_w, int img_h, const Box& box) {
    if (bgra.size() < static_cast<size_t>(img_w) * img_h * 4) return;
    Box b;
    if (!ClipBox(box, img_w, img_h, b)) return;
    switch (b.style) {
    case RedactionStyle::Pixelate:
        PixelateBox(bgra, img_w, b);
        break;
    case RedactionStyle::Blur:
        BlurBox(bgra, img_w, b);
        break;
    case RedactionStyle::SmartFill: {
        const uint32_t target = (b.fill_argb != 0)
            ? b.fill_argb
            : SampleSmartFillBorderArgb(bgra, img_w, img_h, b);
        const uint8_t cr = static_cast<uint8_t>((target >> 16) & 0xFFu);
        const uint8_t cg = static_cast<uint8_t>((target >> 8) & 0xFFu);
        const uint8_t cb = static_cast<uint8_t>(target & 0xFFu);
        FillBox(bgra, img_w, b, cb, cg, cr);
        break;
    }
    case RedactionStyle::Blackout:
    default:
        FillBox(bgra, img_w, b, 0, 0, 0);
        break;
    }
}

bool RenderRedactedCopy(
    const std::vector<uint8_t>& src,
    int img_w,
    int img_h,
    const std::vector<Box>& boxes,
    std::vector<uint8_t>& out
) {
    if (img_w <= 0 || img_h <= 0) return false;
    if (src.size() < static_cast<size_t>(img_w) * img_h * 4) return false;
    out = src;
    for (const auto& b : boxes) ApplyEffectInPlace(out, img_w, img_h, b);
    return true;
}

} // namespace v2
} // namespace privateshot