#include "redaction_ops_smartfill.h"
#include "redaction_ops_box.h"

#include <algorithm>
#include <vector>

namespace privateshot {
namespace v2 {

uint8_t MeanChannel(uint64_t sum, size_t count) {
    if (count == 0) return 0;
    return static_cast<uint8_t>((sum + count / 2) / count);
}

uint8_t ChannelMedian(std::vector<uint8_t>& values) {
    if (values.empty()) return 0;
    const size_t mid = values.size() / 2;
    std::nth_element(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(mid), values.end());
    return values[mid];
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

} // namespace v2
} // namespace privateshot