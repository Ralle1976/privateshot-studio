#include "blur_scale_selftest.h"

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "privateshot_inference.h"
#include "redaction_ops.h"

namespace privateshot {
namespace v2 {
namespace {

int g_failures = 0;

void Check(bool ok, const char* what, const std::string& detail = std::string()) {
    if (ok) {
        std::printf("[PASS] %s\n", what);
        return;
    }
    ++g_failures;
    if (detail.empty()) std::printf("[FAIL] %s\n", what);
    else std::printf("[FAIL] %s -- %s\n", what, detail.c_str());
}

void PaintBar(uint8_t* p, int width) {
    for (int i = 0; i < width; ++i) {
        p[0] = p[1] = p[2] = 25;
        p[3] = 255;
        p += 4;
    }
}

// The geometry of the real failure (scene S26 of the corpus, a presentation slide):
// the box of the run that found the leak around a 44 px name is 772 x 58, and its
// ink fills rows 7 to 50 of it. Bars of 8 px every 32 px stand in for the strokes
// of the name.
constexpr int kSlideW = 800;
constexpr int kSlideH = 80;
const Box kNameBox{14, 11, 772, 58, RedactionStyle::Blur};

std::vector<uint8_t> MakeSlideName() {
    std::vector<uint8_t> bgra(static_cast<size_t>(kSlideW) * kSlideH * 4, 255);
    for (int x = kNameBox.x + 2; x + 8 <= kNameBox.x + kNameBox.w - 2; x += 32) {
        for (int y = kNameBox.y + 7; y < kNameBox.y + kNameBox.h - 7; ++y) {
            PaintBar(bgra.data() + (static_cast<size_t>(y) * kSlideW + x) * 4, 8);
        }
    }
    return bgra;
}

// The letter rhythm of tiny type in a box of 13 px: a line of 5 px text with the 4 px
// bleed a detected box grows on every side. It is the tallest box that keeps the
// radius of 6, so it has to burn exactly as it did before the radius grew.
constexpr int kUiW = 160;
constexpr int kUiH = 40;
const Box kUiBox{12, 14, 136, 13, RedactionStyle::Blur};

std::vector<uint8_t> MakeUiLine() {
    std::vector<uint8_t> bgra(static_cast<size_t>(kUiW) * kUiH * 4, 255);
    for (int x = kUiBox.x + 2; x + 3 <= kUiBox.x + kUiBox.w - 2; x += 8) {
        for (int y = kUiBox.y + 4; y < kUiBox.y + 9; ++y) {
            PaintBar(bgra.data() + (static_cast<size_t>(y) * kUiW + x) * 4, 3);
        }
    }
    return bgra;
}

// The letter contrast a buffer carries in a box: the spread of the column means over
// the rows of the box, `edge` pixels away from both box edges. The edges of a box
// blur into themselves, so the rhythm is read where they end.
int RestContrast(const std::vector<uint8_t>& bgra, int img_w, const Box& box, int edge) {
    int high = 0, low = 255;
    for (int x = box.x + edge; x < box.x + box.w - edge; ++x) {
        int sum = 0;
        for (int y = box.y; y < box.y + box.h; ++y) {
            const uint8_t* p = bgra.data() + (static_cast<size_t>(y) * img_w + x) * 4;
            sum += (p[0] + p[1] + p[2]) / 3;
        }
        const int mean = sum / box.h;
        high = std::max(high, mean);
        low = std::min(low, mean);
    }
    return high - low;
}

std::vector<uint8_t> Burn(const std::vector<uint8_t>& src, int img_w, int img_h, Box box, int strength) {
    box.strength = strength;
    std::vector<uint8_t> out;
    RenderRedactedCopy(src, img_w, img_h, {box}, out);
    return out;
}

// The blur written out without a sliding window: every pixel the plain average
// over its window, samples outside the box replaced by the edge pixel, four times
// over in the order of the burn.
std::vector<uint8_t> PlainBlur(const std::vector<uint8_t>& src, int w, int h, int radius) {
    std::vector<uint8_t> a = src, b(src.size());
    for (int pass = 0; pass < 4; ++pass) {
        const bool row = pass % 2 == 0;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                int sum[3] = {0, 0, 0};
                for (int d = -radius; d <= radius; ++d) {
                    const int sx = row ? std::max(0, std::min(w - 1, x + d)) : x;
                    const int sy = row ? y : std::max(0, std::min(h - 1, y + d));
                    const uint8_t* p = a.data() + (static_cast<size_t>(sy) * w + sx) * 4;
                    for (int c = 0; c < 3; ++c) sum[c] += p[c];
                }
                uint8_t* q = b.data() + (static_cast<size_t>(y) * w + x) * 4;
                for (int c = 0; c < 3; ++c) q[c] = static_cast<uint8_t>(sum[c] / (radius * 2 + 1));
                q[3] = 255;
            }
        }
        a.swap(b);
    }
    return a;
}

void TestRadiusGrowsWithTheBox() {
    Check(BlurRadius(0, 1) == 6 && BlurRadius(0, 13) == 6, "a box of 13 px or less keeps the radius of 6");
    Check(BlurRadius(0, 14) == 7, "a box of 14 px gets a wider radius than one of 13 px");
    Check(BlurRadius(0, 58) == 29 && BlurRadius(0, 51) == 25 && BlurRadius(0, 38) == 19,
          "the boxes of the slide (58, 51, 38 px) get a radius of 29, 25 and 19");
    bool never_narrower = true;
    for (int h = 1; h < 2000; ++h) {
        never_narrower = never_narrower && BlurRadius(0, h) >= 6 && BlurRadius(0, h) <= BlurRadius(0, h + 1);
    }
    Check(never_narrower, "no box gets less than 6, and a taller box never gets a narrower radius");
    // An explicit strength is a number of its own and stays the radius it always was.
    Check(BlurRadius(12, 58) == 12 && BlurRadius(60, 58) == 24 && BlurRadius(-1, 58) == BlurRadius(0, 58),
          "an explicit strength keeps its radius");
}

void TestTinyTypeBurnsAsBefore() {
    const std::vector<uint8_t> src = MakeUiLine();
    const std::vector<uint8_t> burned = Burn(src, kUiW, kUiH, kUiBox, 0);
    Check(burned == Burn(src, kUiW, kUiH, kUiBox, 6) && burned != src,
          "a box of 13 px burns exactly as it did with radius 6");
}

void TestLargeTypeIsBlurredFlat() {
    const std::vector<uint8_t> src = MakeSlideName();
    const std::vector<uint8_t> burned = Burn(src, kSlideW, kSlideH, kNameBox, 0);
    std::string why;
    Check(VerifyBurnedBox(src, burned, kSlideW, kSlideH, kNameBox, why),
          "the blurred name box carries no local contrast the verifier refuses", why);

    // Four radii in, a box is blurred by its own letters alone.
    const int letters = RestContrast(src, kSlideW, kNameBox, 0);
    const int rest = RestContrast(burned, kSlideW, kNameBox, 4 * BlurRadius(0, kNameBox.h));
    Check(rest * 10 <= letters, "the name box keeps under a tenth of the letter contrast",
          std::to_string(rest) + " of " + std::to_string(letters));

    // The same box with the radius every box had before: the finding this fixes.
    const std::vector<uint8_t> before = Burn(src, kSlideW, kSlideH, kNameBox, 6);
    Check(!VerifyBurnedBox(src, before, kSlideW, kSlideH, kNameBox, why),
          "radius 6 alone does not carry this box", why);
    Check(RestContrast(before, kSlideW, kNameBox, 24) * 5 >= letters * 2,
          "radius 6 alone leaves more than two fifths of the letter contrast");

    bool outside_intact = true;
    for (size_t i = 0; i < src.size(); i += 4) {
        const int x = static_cast<int>((i / 4) % kSlideW), y = static_cast<int>((i / 4) / kSlideW);
        const bool inside = x >= kNameBox.x && x < kNameBox.x + kNameBox.w
                            && y >= kNameBox.y && y < kNameBox.y + kNameBox.h;
        if (!inside && !std::equal(src.begin() + i, src.begin() + i + 4, burned.begin() + i)) outside_intact = false;
    }
    Check(outside_intact, "no pixel outside the name box is touched");
}

void TestTheBlurIsThePlainAverage() {
    bool exact = true;
    std::string where;
    // Box width, box height and strength: a radius wider than the box in both
    // directions, in one, and over a line of a single pixel; the default radius of
    // a tall and of a small box.
    const int faelle[][3] = {{37, 23, 24}, {9, 40, 24}, {48, 6, 24}, {1, 30, 24}, {30, 1, 24}, {60, 58, 0}, {136, 13, 0}};
    for (const auto& fall : faelle) {
        const int w = fall[0], h = fall[1];
        const Box box{4, 3, w, h, RedactionStyle::Blur};
        const int img_w = w + 8, img_h = h + 6;
        std::vector<uint8_t> src(static_cast<size_t>(img_w) * img_h * 4);
        for (size_t i = 0; i < src.size(); i += 4) {
            for (int c = 0; c < 3; ++c) src[i + c] = static_cast<uint8_t>((i * 31 + c * 97 + (i >> 8) * 7) % 251);
            src[i + 3] = 255;
        }
        std::vector<uint8_t> part;
        for (int y = 0; y < h; ++y) {
            const size_t von = (static_cast<size_t>(box.y + y) * img_w + box.x) * 4;
            part.insert(part.end(), src.begin() + static_cast<std::ptrdiff_t>(von),
                        src.begin() + static_cast<std::ptrdiff_t>(von + static_cast<size_t>(w) * 4));
        }
        const std::vector<uint8_t> expected = PlainBlur(part, w, h, BlurRadius(fall[2], h));
        const std::vector<uint8_t> burned = Burn(src, img_w, img_h, box, fall[2]);
        for (int y = 0; y < h && exact; ++y) {
            const size_t von = (static_cast<size_t>(box.y + y) * img_w + box.x) * 4;
            if (!std::equal(burned.begin() + static_cast<std::ptrdiff_t>(von),
                            burned.begin() + static_cast<std::ptrdiff_t>(von + static_cast<size_t>(w) * 4),
                            expected.begin() + static_cast<std::ptrdiff_t>(y) * w * 4)) {
                exact = false;
                where = "box " + std::to_string(w) + " x " + std::to_string(h) + ", strength " + std::to_string(fall[2])
                        + ", row " + std::to_string(y);
            }
        }
    }
    Check(exact, "the blur is the plain average over its window, also for a radius wider than the box", where);
}

} // namespace

int RunBlurScaleSelfTest() {
    g_failures = 0;
    TestRadiusGrowsWithTheBox();
    TestTinyTypeBurnsAsBefore();
    TestLargeTypeIsBlurredFlat();
    TestTheBlurIsThePlainAverage();
    if (g_failures == 0) {
        std::printf("[PASS] Blur scale self-test complete\n");
        return 0;
    }
    std::printf("[FAIL] Blur scale self-test: %d failure(s)\n", g_failures);
    return 1;
}

} // namespace v2
} // namespace privateshot
