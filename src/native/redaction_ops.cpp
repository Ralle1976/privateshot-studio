#include "redaction_ops.h"

#include <algorithm>
#include <cstring>
#include <limits>

namespace privateshot {
namespace v2 {
namespace {

constexpr int kDetectedBleedPx = 4;
constexpr int kDefaultPixelateBlock = 12;
constexpr int kDefaultBlurRadius = 6;
// The default blur radius is half the height of the box, one pixel per this many
// pixels of it and never below 6. Radius 6 is the blur of a line of UI type with its
// bleed; in the 58 px box of a 44 px name it left the letter rhythm standing, and a
// second reader read the name in the stretched crop. Half the height is the narrowest
// rule that flattens a line without descenders too: its box is the shortest a line of
// its size gets.
constexpr int kBlurHeightPerRadiusPx = 2;

// The OCR rectangle is an estimate, not a measurement: the app reads an upscaled,
// re-rendered copy of the screen, so for small type the reported word box can stop a
// few pixels short of the glyphs that are really in the screenshot. A burn that trusts
// that rectangle alone leaves the tail of a name readable - a trailing comma after a
// surname is the typical case. The detected box is therefore grown over the ink that
// is actually there, across gaps of at most kInkGrowGapPx. A real word gap is wider
// than that, so the next word is never swallowed.
constexpr int kInkGrowGapPx = 3;
constexpr int kInkDelta = 40;
constexpr int kInkBandMarginPx = 8;
// The vertical growth is bound to a fixed margin instead of a gap tolerance: the
// ascent and the descender of a glyph are at most a couple of pixels tall, while
// the blank rows between two text lines can be fewer than the horizontal word gap.
constexpr int kInkVerticalMarginPx = 2;

bool IsManualBox(const PS_Region& r) {
    return r.data_type == "MANUAL_REDACTION" || r.data_type == "LEARNED_MANUAL_BOX";
}

int LumaAt(const std::vector<uint8_t>& bgra, int img_w, int x, int y) {
    const uint8_t* p = bgra.data() + (static_cast<size_t>(y) * img_w + x) * 4;
    return (p[0] + p[1] + p[2] + 3) / 3;
}

// Luminance of the surface the region sits on: the median of the ring around the box,
// which is background in every realistic layout (table cell, panel, document).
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

// Grows a detected box over the ink that belongs to it, so that no fragment of a word
// the engine marked REDACT can survive the burn.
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

uint8_t MeanChannel(uint64_t sum, size_t count) {
    if (count == 0) return 0;
    return static_cast<uint8_t>((sum + count / 2) / count);
}

void FillBox(std::vector<uint8_t>& bgra, int img_w, const Box& b, uint8_t value_b, uint8_t value_g, uint8_t value_r) {
    for (int y = b.y; y < b.y + b.h; ++y) {
        uint8_t* row = bgra.data() + (static_cast<size_t>(y) * img_w + b.x) * 4;
        for (int x = 0; x < b.w; ++x, row += 4) {
            row[0] = value_b;
            row[1] = value_g;
            row[2] = value_r;
            row[3] = 255;
        }
    }
}

void PixelateBox(std::vector<uint8_t>& bgra, int img_w, const Box& b) {
    const int block = PixelateBlockSize(b.strength);
    for (int by = b.y; by < b.y + b.h; by += block) {
        const int ey = std::min(by + block, b.y + b.h);
        for (int bx = b.x; bx < b.x + b.w; bx += block) {
            const int ex = std::min(bx + block, b.x + b.w);
            uint64_t sum_b = 0, sum_g = 0, sum_r = 0;
            size_t count = 0;
            for (int y = by; y < ey; ++y) {
                const uint8_t* p = bgra.data() + (static_cast<size_t>(y) * img_w + bx) * 4;
                for (int x = bx; x < ex; ++x, p += 4) {
                    sum_b += p[0];
                    sum_g += p[1];
                    sum_r += p[2];
                    ++count;
                }
            }
            const uint8_t mean_b = MeanChannel(sum_b, count);
            const uint8_t mean_g = MeanChannel(sum_g, count);
            const uint8_t mean_r = MeanChannel(sum_r, count);
            for (int y = by; y < ey; ++y) {
                uint8_t* p = bgra.data() + (static_cast<size_t>(y) * img_w + bx) * 4;
                for (int x = bx; x < ex; ++x, p += 4) {
                    p[0] = mean_b;
                    p[1] = mean_g;
                    p[2] = mean_r;
                    p[3] = 255;
                }
            }
        }
    }
}

// The sum of the first sliding window, the one centred on the first pixel of a
// line: that pixel `radius + 1` times, the line up to its last pixel once each
// and that last pixel again for every sample beyond it - the window over the
// replicated edge in as many steps as the line is long, whatever the radius. A
// line is a row (stride 4) or a column (stride: one pixel row).
void FirstWindowSum(const uint8_t* line, size_t stride, int length, int radius, int& b, int& g, int& r) {
    const int reach = std::min(radius, length - 1);
    const int beyond = radius - reach;
    const uint8_t* last = line + static_cast<size_t>(length - 1) * stride;
    b = (radius + 1) * line[0] + beyond * last[0];
    g = (radius + 1) * line[1] + beyond * last[1];
    r = (radius + 1) * line[2] + beyond * last[2];
    for (int i = 1; i <= reach; ++i) {
        const uint8_t* p = line + static_cast<size_t>(i) * stride;
        b += p[0];
        g += p[1];
        r += p[2];
    }
}

// Separable box blur. Two rounds (horizontal+vertical, then horizontal+vertical
// again) approximate a gaussian. A single round still leaves 20/255 stripes on a
// 1 px checkerboard, which is readable; the second round removes them. Sampling
// stays inside the box (edge replication), so no pixel outside the selection can
// leak into the burned result and the border stays as smooth as the centre.
void BoxBlurPass(std::vector<uint8_t>& dst, const std::vector<uint8_t>& src, int w, int h, int radius, bool horizontal) {
    const int win = radius * 2 + 1;
    if (horizontal) {
        for (int y = 0; y < h; ++y) {
            const uint8_t* srow = src.data() + static_cast<size_t>(y) * w * 4;
            uint8_t* drow = dst.data() + static_cast<size_t>(y) * w * 4;
            int sum_b = 0, sum_g = 0, sum_r = 0;
            FirstWindowSum(srow, 4, w, radius, sum_b, sum_g, sum_r);
            for (int x = 0; x < w; ++x) {
                drow[x * 4 + 0] = static_cast<uint8_t>(sum_b / win);
                drow[x * 4 + 1] = static_cast<uint8_t>(sum_g / win);
                drow[x * 4 + 2] = static_cast<uint8_t>(sum_r / win);
                drow[x * 4 + 3] = 255;
                const int add_x = std::max(0, std::min(w - 1, x + radius + 1));
                const int sub_x = std::max(0, std::min(w - 1, x - radius));
                const uint8_t* add = srow + static_cast<size_t>(add_x) * 4;
                const uint8_t* sub = srow + static_cast<size_t>(sub_x) * 4;
                sum_b += add[0] - sub[0];
                sum_g += add[1] - sub[1];
                sum_r += add[2] - sub[2];
            }
        }
    } else {
        for (int x = 0; x < w; ++x) {
            int sum_b = 0, sum_g = 0, sum_r = 0;
            FirstWindowSum(src.data() + static_cast<size_t>(x) * 4, static_cast<size_t>(w) * 4, h, radius,
                           sum_b, sum_g, sum_r);
            for (int y = 0; y < h; ++y) {
                uint8_t* d = dst.data() + (static_cast<size_t>(y) * w + x) * 4;
                d[0] = static_cast<uint8_t>(sum_b / win);
                d[1] = static_cast<uint8_t>(sum_g / win);
                d[2] = static_cast<uint8_t>(sum_r / win);
                d[3] = 255;
                const int add_y = std::max(0, std::min(h - 1, y + radius + 1));
                const int sub_y = std::max(0, std::min(h - 1, y - radius));
                const uint8_t* add = src.data() + (static_cast<size_t>(add_y) * w + x) * 4;
                const uint8_t* sub = src.data() + (static_cast<size_t>(sub_y) * w + x) * 4;
                sum_b += add[0] - sub[0];
                sum_g += add[1] - sub[1];
                sum_r += add[2] - sub[2];
            }
        }
    }
}

void BlurBox(std::vector<uint8_t>& bgra, int img_w, const Box& b) {
    const int radius = BlurRadius(b.strength, b.h);
    const size_t region_bytes = static_cast<size_t>(b.w) * b.h * 4;
    std::vector<uint8_t> src(region_bytes);
    for (int y = 0; y < b.h; ++y) {
        std::memcpy(
            src.data() + static_cast<size_t>(y) * b.w * 4,
            bgra.data() + (static_cast<size_t>(b.y + y) * img_w + b.x) * 4,
            static_cast<size_t>(b.w) * 4
        );
    }
    std::vector<uint8_t> tmp(region_bytes);
    std::vector<uint8_t> pass1(region_bytes);
    std::vector<uint8_t> pass2(region_bytes);
    std::vector<uint8_t> out(region_bytes);
    BoxBlurPass(tmp, src, b.w, b.h, radius, true);
    BoxBlurPass(pass1, tmp, b.w, b.h, radius, false);
    BoxBlurPass(pass2, pass1, b.w, b.h, radius, true);
    BoxBlurPass(out, pass2, b.w, b.h, radius, false);
    for (int y = 0; y < b.h; ++y) {
        std::memcpy(
            bgra.data() + (static_cast<size_t>(b.y + y) * img_w + b.x) * 4,
            out.data() + static_cast<size_t>(y) * b.w * 4,
            static_cast<size_t>(b.w) * 4
        );
    }
    // The intermediate buffers held the readable selection: overwrite them.
    std::fill(src.begin(), src.end(), 0);
    std::fill(tmp.begin(), tmp.end(), 0);
    std::fill(pass1.begin(), pass1.end(), 0);
    std::fill(pass2.begin(), pass2.end(), 0);
    std::fill(out.begin(), out.end(), 0);
}

bool SameRegions(const std::vector<PS_Region>& a, const std::vector<PS_Region>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].id != b[i].id || a[i].x != b[i].x || a[i].y != b[i].y || a[i].w != b[i].w ||
            a[i].h != b[i].h || a[i].action != b[i].action || a[i].data_type != b[i].data_type ||
            a[i].redaction_style != b[i].redaction_style || a[i].fill_argb != b[i].fill_argb) {
            return false;
        }
    }
    return true;
}

uint8_t ChannelMedian(std::vector<uint8_t>& values) {
    if (values.empty()) return 0;
    const size_t mid = values.size() / 2;
    std::nth_element(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(mid), values.end());
    return values[mid];
}

std::string LowerAscii(const std::string& s) {
    std::string out = s;
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

} // namespace

const char* StyleToken(RedactionStyle style) {
    switch (style) {
    case RedactionStyle::Pixelate: return "PIXELATE";
    case RedactionStyle::Blur: return "BLUR";
    case RedactionStyle::SmartFill: return "smartfill";
    case RedactionStyle::Blackout:
    default: return "BLACKOUT";
    }
}

RedactionStyle StyleFromToken(const std::string& token) {
    const std::string low = LowerAscii(token);
    if (low == "pixelate") return RedactionStyle::Pixelate;
    if (low == "blur") return RedactionStyle::Blur;
    if (low == "smartfill") return RedactionStyle::SmartFill;
    return RedactionStyle::Blackout;
}

RedactionStyle StyleFromRegion(const PS_Region& region) {
    return StyleFromToken(region.redaction_style);
}

uint32_t SampleSmartFillBorderArgb(const std::vector<uint8_t>& bgra, int img_w, int img_h, const Box& box) {
    if (img_w <= 0 || img_h <= 0) return 0xFF000000u;
    if (bgra.size() < static_cast<size_t>(img_w) * static_cast<size_t>(img_h) * 4) return 0xFF000000u;
    Box b;
    if (!ClipBox(box, img_w, img_h, b)) return 0xFF000000u;

    constexpr int kRing = 2;
    const int rx1 = std::max(0, b.x - kRing);
    const int ry1 = std::max(0, b.y - kRing);
    const int rx2 = std::min(img_w, b.x + b.w + kRing);
    const int ry2 = std::min(img_h, b.y + b.h + kRing);

    std::vector<uint8_t> bs;
    std::vector<uint8_t> gs;
    std::vector<uint8_t> rs;
    const size_t approx = static_cast<size_t>((b.w + b.h + 4 * kRing) * 2 * kRing);
    bs.reserve(approx);
    gs.reserve(approx);
    rs.reserve(approx);

    auto push_pixel = [&](int x, int y) {
        const uint8_t* p = bgra.data() + (static_cast<size_t>(y) * img_w + x) * 4;
        bs.push_back(p[0]);
        gs.push_back(p[1]);
        rs.push_back(p[2]);
    };

    // Top ring
    for (int y = ry1; y < b.y; ++y) {
        for (int x = rx1; x < rx2; ++x) push_pixel(x, y);
    }
    // Bottom ring
    for (int y = b.y + b.h; y < ry2; ++y) {
        for (int x = rx1; x < rx2; ++x) push_pixel(x, y);
    }
    // Left ring
    for (int y = b.y; y < b.y + b.h; ++y) {
        for (int x = rx1; x < b.x; ++x) push_pixel(x, y);
    }
    // Right ring
    for (int y = b.y; y < b.y + b.h; ++y) {
        for (int x = b.x + b.w; x < rx2; ++x) push_pixel(x, y);
    }

    if (bs.empty()) {
        return 0xFF000000u;
    }

    const uint8_t mb = ChannelMedian(bs);
    const uint8_t mg = ChannelMedian(gs);
    const uint8_t mr = ChannelMedian(rs);
    return 0xFF000000u |
        (static_cast<uint32_t>(mr) << 16) |
        (static_cast<uint32_t>(mg) << 8) |
        static_cast<uint32_t>(mb);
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

std::vector<Box> BuildEffectBoxes(
    const std::vector<PS_Region>& regions,
    int img_w,
    int img_h,
    const std::vector<uint8_t>& src
) {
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

int PixelateBlockSize(int strength) {
    if (strength <= 0) return kDefaultPixelateBlock;
    return std::max(8, std::min(64, strength));
}

int BlurRadius(int strength, int box_height) {
    if (strength <= 0) return std::max(kDefaultBlurRadius, box_height / kBlurHeightPerRadiusPx);
    return std::max(3, std::min(24, strength));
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

int MaxLocalGradient(const std::vector<uint8_t>& bgra, int img_w, int img_h, const Box& box) {
    Box b;
    if (!ClipBox(box, img_w, img_h, b)) return 0;
    int worst = 0;
    for (int y = b.y; y < b.y + b.h; ++y) {
        for (int x = b.x; x < b.x + b.w; ++x) {
            const uint8_t* p = bgra.data() + (static_cast<size_t>(y) * img_w + x) * 4;
            if (x + 1 < b.x + b.w) {
                const uint8_t* q = p + 4;
                worst = std::max({worst, std::abs(p[0] - q[0]), std::abs(p[1] - q[1]), std::abs(p[2] - q[2])});
            }
            if (y + 1 < b.y + b.h) {
                const uint8_t* q = p + static_cast<size_t>(img_w) * 4;
                worst = std::max({worst, std::abs(p[0] - q[0]), std::abs(p[1] - q[1]), std::abs(p[2] - q[2])});
            }
        }
    }
    return worst;
}

bool VerifyBurnedBox(
    const std::vector<uint8_t>& src,
    const std::vector<uint8_t>& out,
    int img_w,
    int img_h,
    const Box& box,
    std::string& why
) {
    why.clear();
    if (img_w <= 0 || img_h <= 0) {
        why = "invalid image size";
        return false;
    }
    if (out.size() < static_cast<size_t>(img_w) * img_h * 4) {
        why = "output buffer too small";
        return false;
    }
    Box b;
    if (!ClipBox(box, img_w, img_h, b)) {
        why = "box has no visible pixels";
        return false;
    }
    if (b.style == RedactionStyle::Blackout) {
        for (int y = b.y; y < b.y + b.h; ++y) {
            const uint8_t* p = out.data() + (static_cast<size_t>(y) * img_w + b.x) * 4;
            for (int x = 0; x < b.w; ++x, p += 4) {
                if (p[0] != 0 || p[1] != 0 || p[2] != 0 || p[3] != 255) {
                    why = "blackout pixel is not exactly opaque black";
                    return false;
                }
            }
        }
        return true;
    }
    if (b.style == RedactionStyle::SmartFill) {
        uint8_t exp_b = 0;
        uint8_t exp_g = 0;
        uint8_t exp_r = 0;
        if (b.fill_argb != 0) {
            exp_r = static_cast<uint8_t>((b.fill_argb >> 16) & 0xFFu);
            exp_g = static_cast<uint8_t>((b.fill_argb >> 8) & 0xFFu);
            exp_b = static_cast<uint8_t>(b.fill_argb & 0xFFu);
        } else if (src.size() >= static_cast<size_t>(img_w) * static_cast<size_t>(img_h) * 4) {
            const uint32_t expected = SampleSmartFillBorderArgb(src, img_w, img_h, b);
            exp_r = static_cast<uint8_t>((expected >> 16) & 0xFFu);
            exp_g = static_cast<uint8_t>((expected >> 8) & 0xFFu);
            exp_b = static_cast<uint8_t>(expected & 0xFFu);
        } else {
            const uint8_t* first = out.data() + (static_cast<size_t>(b.y) * img_w + b.x) * 4;
            exp_b = first[0];
            exp_g = first[1];
            exp_r = first[2];
        }
        for (int y = b.y; y < b.y + b.h; ++y) {
            const uint8_t* p = out.data() + (static_cast<size_t>(y) * img_w + b.x) * 4;
            for (int x = 0; x < b.w; ++x, p += 4) {
                if (p[0] != exp_b || p[1] != exp_g || p[2] != exp_r || p[3] != 255) {
                    why = "smartfill pixel does not match constant opaque target color";
                    return false;
                }
            }
        }
        return true;
    }
    if (b.style == RedactionStyle::Pixelate) {
        const int block = PixelateBlockSize(b.strength);
        for (int by = b.y; by < b.y + b.h; by += block) {
            const int ey = std::min(by + block, b.y + b.h);
            for (int bx = b.x; bx < b.x + b.w; bx += block) {
                const int ex = std::min(bx + block, b.x + b.w);
                const uint8_t* first = out.data() + (static_cast<size_t>(by) * img_w + bx) * 4;
                for (int y = by; y < ey; ++y) {
                    const uint8_t* p = out.data() + (static_cast<size_t>(y) * img_w + bx) * 4;
                    for (int x = bx; x < ex; ++x, p += 4) {
                        if (p[0] != first[0] || p[1] != first[1] || p[2] != first[2]) {
                            why = "pixelate block is not constant";
                            return false;
                        }
                    }
                }
            }
        }
        return true;
    }
    const int gradient = MaxLocalGradient(out, img_w, img_h, b);
    if (gradient > kMaxBlurGradient) {
        why = "blur box still carries local contrast (" + std::to_string(gradient) + ")";
        return false;
    }
    for (int y = b.y; y < b.y + b.h; ++y) {
        const uint8_t* p = out.data() + (static_cast<size_t>(y) * img_w + b.x) * 4;
        for (int x = 0; x < b.w; ++x, p += 4) {
            if (p[3] != 255) {
                why = "blur output is not opaque";
                return false;
            }
        }
    }
    (void)src;
    return true;
}

void EditorHistory::Record(const std::vector<PS_Region>& current) {
    if (!undo_.empty() && SameRegions(undo_.back(), current)) {
        return;
    }
    undo_.push_back(current);
    if (undo_.size() > kLimit) undo_.erase(undo_.begin());
    redo_.clear();
}

bool EditorHistory::Undo(std::vector<PS_Region>& current) {
    if (undo_.empty()) return false;
    redo_.push_back(current);
    if (redo_.size() > kLimit) redo_.erase(redo_.begin());
    current = undo_.back();
    undo_.pop_back();
    return true;
}

bool EditorHistory::Redo(std::vector<PS_Region>& current) {
    if (redo_.empty()) return false;
    undo_.push_back(current);
    if (undo_.size() > kLimit) undo_.erase(undo_.begin());
    current = redo_.back();
    redo_.pop_back();
    return true;
}

void EditorHistory::Reset() {
    undo_.clear();
    redo_.clear();
}

} // namespace v2
} // namespace privateshot
