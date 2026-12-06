#include "export_policy_selftest.h"

#include <cstdio>
#include <string>
#include <vector>

#include "export_policy.h"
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

PS_Region MakeRegion(int x, int y, int w, int h, const char* action, const char* data_type = "FULL_NAME") {
    PS_Region r{};
    r.id = 1;
    r.x = x;
    r.y = y;
    r.w = w;
    r.h = h;
    r.text = "synthetic";
    r.data_type = data_type;
    r.confidence = 0.9f;
    r.action = action;
    r.reason = "self-test";
    return r;
}

std::vector<uint8_t> MakeTextLikeImage(int w, int h) {
    std::vector<uint8_t> bgra(static_cast<size_t>(w) * h * 4, 255);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            // Vertical strokes like printed glyphs: high local contrast, so a burn is provable.
            const bool stroke = ((x / 3) % 2) == 0;
            uint8_t* p = bgra.data() + (static_cast<size_t>(y) * w + x) * 4;
            const uint8_t v = stroke ? 20 : 240;
            p[0] = p[1] = p[2] = v;
            p[3] = 255;
        }
    }
    return bgra;
}

void TestCounting() {
    std::vector<PS_Region> regions{
        MakeRegion(10, 10, 40, 12, "REVIEW"),
        MakeRegion(60, 10, 40, 12, "REDACT"),
        MakeRegion(110, 10, 40, 12, "SAFE"),
        MakeRegion(160, 10, 40, 12, "REVIEW"),
    };
    Check(CountOpenDoubts(regions) == 2, "policy counts only the REVIEW regions as open doubts");
    Check(CountOpenDoubts({}) == 0, "policy reports no open doubts for an empty region list");
    Check(CountOpenDoubts({MakeRegion(0, 0, 10, 10, "REDACT")}) == 0,
          "policy reports no open doubts when every region is decided");
}

void TestPromotion() {
    std::vector<PS_Region> regions{
        MakeRegion(10, 10, 40, 12, "REVIEW"),
        MakeRegion(60, 10, 40, 12, "REDACT"),
        MakeRegion(110, 10, 40, 12, "SAFE"),
    };
    Check(PromoteOpenDoubtsToRedact(regions) == 1, "policy promotes exactly the open doubts");
    Check(regions[0].action == "REDACT", "policy turns an open doubt into a redaction");
    Check(regions[0].user_overridden, "policy marks a promoted doubt as a user decision");
    Check(regions[1].action == "REDACT" && !regions[1].user_overridden,
          "policy leaves an already decided redaction untouched");
    Check(regions[2].action == "SAFE" && !regions[2].user_overridden,
          "policy never promotes a released (SAFE) region");
    Check(CountOpenDoubts(regions) == 0, "policy leaves no open doubt behind after the promotion");
    Check(PromoteOpenDoubtsToRedact(regions) == 0, "policy promotion is idempotent");
}

// The property the export gate exists for: an undecided region stays readable in the
// exported pixels, and the very same region is destroyed once the user decided on it.
void TestDoubtIsOnlyBurnedAfterTheDecision() {
    const int w = 240, h = 80;
    const std::vector<uint8_t> src = MakeTextLikeImage(w, h);

    std::vector<PS_Region> undecided{MakeRegion(40, 20, 90, 20, "REVIEW")};
    const std::vector<Box> boxes_before = BuildEffectBoxes(undecided, w, h, src);
    Check(boxes_before.empty(), "an open doubt produces no effect box and therefore no burn");

    std::vector<uint8_t> out;
    Check(RenderRedactedCopy(src, w, h, boxes_before, out), "the export of an undecided doubt renders");
    Check(out == src, "an open doubt leaves the exported pixels completely untouched");

    Check(PromoteOpenDoubtsToRedact(undecided) == 1, "the user decision promotes the open doubt");
    const std::vector<Box> boxes_after = BuildEffectBoxes(undecided, w, h, src);
    Check(boxes_after.size() == 1, "a decided region produces exactly one effect box");

    std::vector<uint8_t> burned;
    Check(RenderRedactedCopy(src, w, h, boxes_after, burned), "the export of a decided region renders");
    std::string why;
    Check(VerifyBurnedBox(src, burned, w, h, boxes_after[0], why),
          "the decided region is irreversibly burned out of the exported pixels", why);
}

} // namespace

int RunExportPolicySelfTest() {
    g_failures = 0;
    TestCounting();
    TestPromotion();
    TestDoubtIsOnlyBurnedAfterTheDecision();
    if (g_failures == 0) {
        std::printf("[PASS] Export policy self-test complete\n");
        return 0;
    }
    std::printf("[FAIL] Export policy self-test: %d failure(s)\n", g_failures);
    return 1;
}

} // namespace v2
} // namespace privateshot
