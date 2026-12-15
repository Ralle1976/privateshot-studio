#include "redaction_ops_pixel_ops.h"

#include <algorithm>
#include <cstring>
#include <cstddef>

namespace privateshot {
namespace v2 {

void FillBox(std::vector<uint8_t>& bgra, int img_w, const Box& b,
             uint8_t value_b, uint8_t value_g, uint8_t value_r) {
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
            const uint8_t mean_b = (count == 0) ? 0 : static_cast<uint8_t>((sum_b + count / 2) / count);
            const uint8_t mean_g = (count == 0) ? 0 : static_cast<uint8_t>((sum_g + count / 2) / count);
            const uint8_t mean_r = (count == 0) ? 0 : static_cast<uint8_t>((sum_r + count / 2) / count);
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

void FirstWindowSum(const uint8_t* line, size_t stride, int length, int radius,
                    int& b, int& g, int& r) {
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

void BoxBlurPass(std::vector<uint8_t>& dst, const std::vector<uint8_t>& src,
                 int w, int h, int radius, bool horizontal) {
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
            FirstWindowSum(src.data() + static_cast<size_t>(x) * 4,
                           static_cast<size_t>(w) * 4, h, radius,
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

int PixelateBlockSize(int strength) {
    constexpr int kDefaultPixelateBlock = 12;
    if (strength <= 0) return kDefaultPixelateBlock;
    return std::max(8, std::min(64, strength));
}

int BlurRadius(int strength, int box_height) {
    constexpr int kDefaultBlurRadius = 6;
    constexpr int kBlurHeightPerRadiusPx = 2;
    if (strength <= 0) return std::max(kDefaultBlurRadius, box_height / kBlurHeightPerRadiusPx);
    return std::max(3, std::min(24, strength));
}

} // namespace v2
} // namespace privateshot