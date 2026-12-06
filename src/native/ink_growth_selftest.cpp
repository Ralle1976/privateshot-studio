#include "ink_growth_selftest.h"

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

// The geometry of the real failure (a 10 px Verdana employee list):
//   ink runs   "Groth" at 18..45, the trailing comma at 47..48, the next word at 54..60
//   the comma sits one background pixel behind the name, the next word five pixels away
constexpr int kImgW = 120;
constexpr int kImgH = 24;
constexpr int kTextY = 10;
constexpr int kTextH = 9;
constexpr int kNameInkEnd = 45;    // last ink column of "Groth"
constexpr int kCommaInkEnd = 48;   // last ink column of the trailing comma
constexpr int kNextWordInk = 54;   // first ink column of the next word

std::vector<uint8_t> MakeListLine() {
    std::vector<uint8_t> bgra(static_cast<size_t>(kImgW) * kImgH * 4, 255);
    auto paint = [&](int x0, int x1, int rows) {
        for (int x = x0; x <= x1; ++x) {
            for (int r = 0; r < rows; ++r) {
                uint8_t* p = bgra.data() + (static_cast<size_t>(kTextY + r) * kImgW + x) * 4;
                p[0] = p[1] = p[2] = 25;
                p[3] = 255;
            }
        }
    };
    paint(18, 24, 7);   // "G"
    paint(27, 39, 7);   // "ro"
    paint(41, kNameInkEnd, 7);  // "th"
    paint(47, kCommaInkEnd, 2); // the comma
    paint(kNextWordInk, kNextWordInk + 6, 7); // the next word
    return bgra;
}

PS_Region MakeDetectedName(int x, int y, int w, int h) {
    PS_Region r{};
    r.id = 1;
    r.x = x;
    r.y = y;
    r.w = w;
    r.h = h;
    r.text = "synthetic";
    r.data_type = "FULL_NAME";
    r.confidence = 0.9f;
    r.action = "REDACT";
    r.reason = "self-test";
    return r;
}

// Two text lines with only three blank rows between them - the spacing of a dense
// employee list. A vertical growth that tolerates gaps chains from the first line
// into the second one and burns a name the user wanted to keep.
constexpr int kTwoLineImgW = 120;
constexpr int kTwoLineImgH = 40;
constexpr int kFirstLineY = 8;
constexpr int kFirstLineH = 7;
constexpr int kSecondLineY = 22;

std::vector<uint8_t> MakeTwoTextLines() {
    std::vector<uint8_t> bgra(static_cast<size_t>(kTwoLineImgW) * kTwoLineImgH * 4, 255);
    auto paint = [&](int x0, int x1, int y0, int rows) {
        for (int x = x0; x <= x1; ++x) {
            for (int r = 0; r < rows; ++r) {
                uint8_t* p = bgra.data() + (static_cast<size_t>(y0 + r) * kTwoLineImgW + x) * 4;
                p[0] = p[1] = p[2] = 25;
                p[3] = 255;
            }
        }
    };
    paint(18, 45, kFirstLineY, 7);   // the name on the first line
    paint(18, 60, kSecondLineY, 7);  // the next line, three blank rows below
    return bgra;
}

int CountInkPixels(const std::vector<uint8_t>& bgra) {
    int ink = 0;
    for (size_t i = 0; i + 3 < bgra.size(); i += 4) {
        if ((bgra[i] + bgra[i + 1] + bgra[i + 2]) / 3 < 215) ++ink;
    }
    return ink;
}

void TestTightBoxGrowsOverTheAttachedComma() {
    const std::vector<uint8_t> src = MakeListLine();
    // An OCR rectangle that stops inside the name - the shape the app sees when the
    // word box was measured on the upscaled copy of the screen.
    const std::vector<PS_Region> regions{MakeDetectedName(18, kTextY, 22, kTextH)};
    const std::vector<Box> boxes = BuildEffectBoxes(regions, kImgW, kImgH, src);
    Check(boxes.size() == 1, "the tight detected region still produces one effect box");
    if (boxes.empty()) return;

    const int right = boxes[0].x + boxes[0].w;
    Check(boxes[0].x <= 18 && right > kNameInkEnd,
          "the grown box reaches the end of the name",
          "right=" + std::to_string(right));
    Check(right > kCommaInkEnd,
          "the grown box covers the trailing comma of the name",
          "right=" + std::to_string(right) + " comma ends at " + std::to_string(kCommaInkEnd));
    Check(right <= kNextWordInk,
          "the grown box does not swallow the next word",
          "right=" + std::to_string(right) + " next word starts at " + std::to_string(kNextWordInk));
}

void TestTheBurnDestroysEveryInkPixelOfTheName() {
    const std::vector<uint8_t> src = MakeListLine();
    const std::vector<PS_Region> regions{MakeDetectedName(18, kTextY, 22, kTextH)};
    const std::vector<Box> boxes = BuildEffectBoxes(regions, kImgW, kImgH, src);
    std::vector<uint8_t> out;
    Check(RenderRedactedCopy(src, kImgW, kImgH, boxes, out), "the burn of the tight region renders");

    // Every ink pixel of the name and of its comma has to be gone from the export.
    // The burn writes opaque black, so a surviving stroke is a dark source pixel that
    // did not turn black.
    int survived = 0;
    for (int y = kTextY; y < kTextY + kTextH; ++y) {
        for (int x = 18; x <= kCommaInkEnd; ++x) {
            const uint8_t* s = src.data() + (static_cast<size_t>(y) * kImgW + x) * 4;
            const uint8_t* o = out.data() + (static_cast<size_t>(y) * kImgW + x) * 4;
            const int src_luma = (s[0] + s[1] + s[2]) / 3;
            const int out_luma = (o[0] + o[1] + o[2]) / 3;
            if (src_luma < 215 && out_luma > 15) ++survived;
        }
    }
    Check(survived == 0, "no ink of the name survives the burn",
          "surviving=" + std::to_string(survived));

    // The next word must still be readable - the growth stops at a real word gap.
    int next_word_ink = 0;
    for (int y = kTextY; y < kTextY + kTextH; ++y) {
        for (int x = kNextWordInk; x < kNextWordInk + 7; ++x) {
            const uint8_t* p = out.data() + (static_cast<size_t>(y) * kImgW + x) * 4;
            if ((p[0] + p[1] + p[2]) / 3 < 215) ++next_word_ink;
        }
    }
    Check(next_word_ink > 0, "the next word is not burned",
          "next word ink=" + std::to_string(next_word_ink));
}

void TestAManualBoxIsNeverGrown() {
    const std::vector<uint8_t> src = MakeListLine();
    PS_Region manual = MakeDetectedName(18, kTextY, 10, kTextH);
    manual.data_type = "MANUAL_REDACTION";
    const std::vector<PS_Region> regions{manual};
    const std::vector<Box> boxes = BuildEffectBoxes(regions, kImgW, kImgH, src);
    Check(boxes.size() == 1, "the manual region produces one effect box");
    if (boxes.empty()) return;
    Check(boxes[0].x == 18 && boxes[0].w == 10,
          "a manual box stays exactly as drawn",
          "x=" + std::to_string(boxes[0].x) + " w=" + std::to_string(boxes[0].w));
}

void TestAnEmptySourceKeepsThePlainBleedGeometry() {
    const std::vector<PS_Region> regions{MakeDetectedName(18, kTextY, 22, kTextH)};
    const std::vector<Box> boxes = BuildEffectBoxes(regions, kImgW, kImgH, std::vector<uint8_t>());
    Check(boxes.size() == 1, "without source pixels the region still produces one effect box");
    if (boxes.empty()) return;
    Check(boxes[0].x == 14 && boxes[0].w == 30,
          "without source pixels the box keeps the 4 px bleed",
          "x=" + std::to_string(boxes[0].x) + " w=" + std::to_string(boxes[0].w));
}

void TestTheVerticalGrowthStopsAtTheTextLine() {
    const std::vector<uint8_t> src = MakeTwoTextLines();
    const std::vector<PS_Region> regions{MakeDetectedName(18, kFirstLineY, 28, kFirstLineH)};
    const std::vector<Box> boxes = BuildEffectBoxes(regions, kTwoLineImgW, kTwoLineImgH, src);
    Check(boxes.size() == 1, "the region on the first line still produces one effect box");
    if (boxes.empty()) return;

    const int bottom = boxes[0].y + boxes[0].h;
    Check(bottom <= kSecondLineY,
          "the grown box does not swallow the next text line",
          "bottom=" + std::to_string(bottom) + " next line starts at " + std::to_string(kSecondLineY));

    std::vector<uint8_t> out;
    Check(RenderRedactedCopy(src, kTwoLineImgW, kTwoLineImgH, boxes, out),
          "the burn of the first line renders");

    int name_survived = 0;
    for (int y = kFirstLineY; y < kFirstLineY + 7; ++y) {
        for (int x = 18; x <= 45; ++x) {
            const uint8_t* s = src.data() + (static_cast<size_t>(y) * kTwoLineImgW + x) * 4;
            const uint8_t* o = out.data() + (static_cast<size_t>(y) * kTwoLineImgW + x) * 4;
            if (((s[0] + s[1] + s[2]) / 3) < 215 && ((o[0] + o[1] + o[2]) / 3) > 15) ++name_survived;
        }
    }
    Check(name_survived == 0, "no ink of the name survives the burn of the first line",
          "surviving=" + std::to_string(name_survived));

    int second_line_ink = 0;
    for (int y = kSecondLineY; y < kSecondLineY + 7; ++y) {
        for (int x = 18; x <= 60; ++x) {
            const uint8_t* p = out.data() + (static_cast<size_t>(y) * kTwoLineImgW + x) * 4;
            if ((p[0] + p[1] + p[2]) / 3 < 215) ++second_line_ink;
        }
    }
    Check(second_line_ink > 0, "the next text line is not burned",
          "ink=" + std::to_string(second_line_ink));
}

void TestTheSourceIsNeverModified() {
    const std::vector<uint8_t> src = MakeListLine();
    const int ink_before = CountInkPixels(src);
    const std::vector<PS_Region> regions{MakeDetectedName(18, kTextY, 22, kTextH)};
    const std::vector<Box> boxes = BuildEffectBoxes(regions, kImgW, kImgH, src);
    std::vector<uint8_t> out;
    RenderRedactedCopy(src, kImgW, kImgH, boxes, out);
    Check(CountInkPixels(src) == ink_before, "the growth never modifies the source buffer");
}

} // namespace

int RunInkGrowthSelfTest() {
    g_failures = 0;
    TestTightBoxGrowsOverTheAttachedComma();
    TestTheBurnDestroysEveryInkPixelOfTheName();
    TestAManualBoxIsNeverGrown();
    TestAnEmptySourceKeepsThePlainBleedGeometry();
    TestTheVerticalGrowthStopsAtTheTextLine();
    TestTheSourceIsNeverModified();
    if (g_failures == 0) {
        std::printf("[PASS] Ink growth self-test complete\n");
        return 0;
    }
    std::printf("[FAIL] Ink growth self-test: %d failure(s)\n", g_failures);
    return 1;
}

} // namespace v2
} // namespace privateshot
