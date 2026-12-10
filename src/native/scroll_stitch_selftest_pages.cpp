// Synthetic pages for the scroll stitcher's self-test: pages of text-like
// lines in which no two pixel rows are alike, so a strip can only come out
// right when every seam sits exactly. Everything is deterministic.

#include "scroll_stitch_selftest_parts.h"

namespace privateshot {
namespace stitch {
namespace selftest {

uint32_t Mix(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

bool Dark(uint32_t x, uint32_t y) {
    return (Mix(x * 0x9e3779b1U + y * 0x85ebca77U) >> 24) < 40;
}

size_t Bytes(int w, int rows) {
    return static_cast<size_t>(w) * static_cast<size_t>(rows) * 4;
}

void Put(std::vector<uint8_t>& img, int w, int x, int y, uint8_t b, uint8_t g, uint8_t r) {
    uint8_t* p = img.data() + static_cast<size_t>(y) * static_cast<size_t>(w) * 4 + static_cast<size_t>(x) * 4;
    p[0] = b;
    p[1] = g;
    p[2] = r;
    p[3] = 255;
}

std::vector<uint8_t> WhitePage(int w, int rows) {
    std::vector<uint8_t> img(Bytes(w, rows), 245);
    for (size_t i = 3; i < img.size(); i += 4) img[i] = 255;
    return img;
}

std::vector<uint8_t> TextPage(int rows, bool sparse) {
    std::vector<uint8_t> img = WhitePage(kDocW, rows);
    for (int y = 0; y < rows; ++y) {
        const int line = y / kLineH;
        if (y % kLineH >= 14 || (sparse && line % 10 != 3)) continue;
        const int len = kDocW * (30 + static_cast<int>(Mix(static_cast<uint32_t>(line)) % 71U)) / 100;
        for (int x = 0; x < len; ++x) {
            if (Dark(static_cast<uint32_t>(x), static_cast<uint32_t>(y))) Put(img, kDocW, x, y, 30, 30, 30);
        }
    }
    return img;
}

std::vector<uint8_t> NoisePage(int w, int rows, int period) {
    std::vector<uint8_t> img(Bytes(w, rows), 255);
    for (int y = 0; y < rows; ++y) {
        const int row = period > 0 ? y % period : y;
        for (int x = 0; x < w; ++x) {
            const uint32_t v = Mix(static_cast<uint32_t>(x) * 2654435761U + static_cast<uint32_t>(row) * 40503U);
            Put(img, w, x, y, static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 8), static_cast<uint8_t>(v));
        }
    }
    return img;
}

std::vector<uint8_t> RuledPage(int rows) {
    std::vector<uint8_t> img = WhitePage(kDocW, rows);
    for (int y = 0; y < rows; ++y) {
        for (int x : {40, 160, 280}) Put(img, kDocW, x, y, 200, 200, 200);
        if (y % 72 >= 12) continue;
        for (int x = 0; x < kDocW; ++x) {
            const bool in_cell = (x / 40) % 2 == 1 && x % 40 >= 4;
            if (in_cell && Dark(static_cast<uint32_t>(x), static_cast<uint32_t>(y))) Put(img, kDocW, x, y, 20, 20, 20);
        }
    }
    return img;
}

std::vector<uint8_t> Rows(const std::vector<uint8_t>& img, int w, int from, int count) {
    const auto first = static_cast<std::ptrdiff_t>(Bytes(w, from));
    return std::vector<uint8_t>(
        img.begin() + first, img.begin() + first + static_cast<std::ptrdiff_t>(Bytes(w, count))
    );
}

void AddRows(std::vector<uint8_t>& to, const std::vector<uint8_t>& from, int first, int count) {
    const auto a = static_cast<std::ptrdiff_t>(Bytes(kDocW, first));
    to.insert(
        to.end(), from.begin() + a, from.begin() + a + static_cast<std::ptrdiff_t>(Bytes(kDocW, count))
    );
}

bool IsStep(const FrameMatch& match, FrameStep step, int shift) {
    return match.step == step && match.shift == shift;
}

} // namespace selftest
} // namespace stitch
} // namespace privateshot
