#include "v2_selftest.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "annotation_ops.h"
#include "monitor_geometry.h"
#include "privateshot_inference.h"
#include "quick_export.h"
#include "redaction_ops.h"
#include "v2_ui.h"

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

std::vector<uint8_t> MakeCheckerboard(int w, int h, int cell, uint8_t lo = 0, uint8_t hi = 255) {
    std::vector<uint8_t> bgra(static_cast<size_t>(w) * h * 4, 0);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const bool white = (((x / cell) + (y / cell)) & 1) != 0;
            uint8_t* p = bgra.data() + (static_cast<size_t>(y) * w + x) * 4;
            p[0] = p[1] = p[2] = white ? hi : lo;
            p[3] = 255;
        }
    }
    return bgra;
}

std::vector<uint8_t> MakeGradient(int w, int h) {
    std::vector<uint8_t> bgra(static_cast<size_t>(w) * h * 4, 0);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            uint8_t* p = bgra.data() + (static_cast<size_t>(y) * w + x) * 4;
            p[0] = static_cast<uint8_t>((x * 7 + y * 3) & 0xFF);
            p[1] = static_cast<uint8_t>((x * 5 + y * 11) & 0xFF);
            p[2] = static_cast<uint8_t>((x * 13 + y * 2) & 0xFF);
            p[3] = 255;
        }
    }
    return bgra;
}

bool PixelEquals(const std::vector<uint8_t>& buf, int w, int x, int y, uint8_t b, uint8_t g, uint8_t r) {
    const uint8_t* p = buf.data() + (static_cast<size_t>(y) * w + x) * 4;
    return p[0] == b && p[1] == g && p[2] == r;
}

bool SameOutsideBox(
    const std::vector<uint8_t>& a,
    const std::vector<uint8_t>& b,
    int w,
    int h,
    const Box& box
) {
    Box clipped;
    if (!ClipBox(box, w, h, clipped)) return false;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            if (x >= clipped.x && x < clipped.x + clipped.w && y >= clipped.y && y < clipped.y + clipped.h) continue;
            const size_t off = (static_cast<size_t>(y) * w + x) * 4;
            if (std::memcmp(a.data() + off, b.data() + off, 4) != 0) return false;
        }
    }
    return true;
}

std::vector<uint8_t> PermutePixelsInsideBlocks(const std::vector<uint8_t>& src, int w, int h, const Box& box, int block) {
    std::vector<uint8_t> out = src;
    Box b;
    if (!ClipBox(box, w, h, b)) return out;
    for (int by = b.y; by < b.y + b.h; by += block) {
        const int ey = std::min(by + block, b.y + b.h);
        for (int bx = b.x; bx < b.x + b.w; bx += block) {
            const int ex = std::min(bx + block, b.x + b.w);
            std::vector<size_t> offsets;
            for (int y = by; y < ey; ++y) {
                for (int x = bx; x < ex; ++x) {
                    offsets.push_back((static_cast<size_t>(y) * w + x) * 4);
                }
            }
            for (size_t i = 0; i < offsets.size(); ++i) {
                const size_t dst = offsets[i];
                // Rotate by one pixel: a permutation preserves the block sum while
                // a 1 px checkerboard changes at every position.
                const size_t src_off = offsets[(i + 1) % offsets.size()];
                std::memcpy(out.data() + dst, src.data() + src_off, 4);
            }
        }
    }
    return out;
}

PS_Region MakeRegion(int id, int x, int y, int w, int h, const char* action, const char* type, const char* style = "") {
    PS_Region r{};
    r.id = id;
    r.x = x;
    r.y = y;
    r.w = w;
    r.h = h;
    r.text = "<test>";
    r.data_type = type;
    r.action = action;
    r.confidence = 1.0f;
    r.redaction_style = style;
    return r;
}

void TestBlackout() {
    const int w = 120, h = 80;
    const std::vector<uint8_t> src = MakeGradient(w, h);
    const Box box{10, 10, 60, 30, RedactionStyle::Blackout, 0};
    std::vector<uint8_t> out;
    Check(RenderRedactedCopy(src, w, h, {box}, out), "v2 blackout render succeeds");
    std::string why;
    Check(VerifyBurnedBox(src, out, w, h, box, why), "v2 blackout pixels are exactly opaque black", why);
    Check(SameOutsideBox(src, out, w, h, box), "v2 blackout leaves every outside pixel untouched");
    Check(PixelEquals(out, w, 10, 10, 0, 0, 0) && PixelEquals(out, w, 69, 39, 0, 0, 0),
          "v2 blackout covers the full requested rectangle");
    Check(out.size() == src.size(), "v2 blackout keeps the buffer size");
}

void TestPixelate() {
    const int w = 96, h = 72;
    const std::vector<uint8_t> src = MakeCheckerboard(w, h, 1);
    const Box box{8, 8, 64, 48, RedactionStyle::Pixelate, 0};
    std::vector<uint8_t> out;
    Check(RenderRedactedCopy(src, w, h, {box}, out), "v2 pixelate render succeeds");
    std::string why;
    Check(VerifyBurnedBox(src, out, w, h, box, why), "v2 pixelate blocks are constant", why);
    Check(SameOutsideBox(src, out, w, h, box), "v2 pixelate leaves every outside pixel untouched");

    // Non-injectivity: two different originals with the same per-block sums burn to
    // the identical result. The original layout inside a block is unrecoverable.
    const std::vector<uint8_t> permuted = PermutePixelsInsideBlocks(src, w, h, box, PixelateBlockSize(0));
    std::vector<uint8_t> out2;
    Check(RenderRedactedCopy(permuted, w, h, {box}, out2), "v2 pixelate render of permuted original succeeds");
    bool differs_inside = false;
    for (int y = box.y; y < box.y + box.h && !differs_inside; ++y) {
        for (int x = box.x; x < box.x + box.w; ++x) {
            const size_t off = (static_cast<size_t>(y) * w + x) * 4;
            if (std::memcmp(src.data() + off, permuted.data() + off, 4) != 0) {
                differs_inside = true;
                break;
            }
        }
    }
    Check(differs_inside, "v2 pixelate test originals differ inside the box");
    Check(out == out2, "v2 pixelate output is identical for two different originals (information destroyed)");
}

void TestBlur() {
    const int w = 96, h = 72;
    const std::vector<uint8_t> src = MakeCheckerboard(w, h, 1);
    const Box box{8, 8, 64, 48, RedactionStyle::Blur, 0};
    std::vector<uint8_t> out;
    Check(RenderRedactedCopy(src, w, h, {box}, out), "v2 blur render succeeds");
    std::string why;
    Check(VerifyBurnedBox(src, out, w, h, box, why), "v2 blur leaves no readable local contrast", why);
    const int src_grad = MaxLocalGradient(src, w, h, box);
    const int out_grad = MaxLocalGradient(out, w, h, box);
    Check(src_grad == 255, "v2 blur test source carries maximum frequency (255)");
    Check(out_grad <= kMaxBlurGradient,
          "v2 blur removes the high-frequency signal",
          "source=" + std::to_string(src_grad) + " output=" + std::to_string(out_grad));
    Check(SameOutsideBox(src, out, w, h, box), "v2 blur leaves every outside pixel untouched");
    const size_t centre = (static_cast<size_t>(12) * w + 12) * 4;
    Check(std::memcmp(out.data() + centre, src.data() + centre, 4) != 0,
          "v2 blur rewrites the box interior");
}

void TestClamping() {
    const int w = 100, h = 100;
    const std::vector<uint8_t> src = MakeGradient(w, h);
    std::vector<uint8_t> out;

    Box outside{-50, -50, 20, 20, RedactionStyle::Blackout, 0};
    Check(RenderRedactedCopy(src, w, h, {outside}, out) && out == src,
          "v2 box entirely outside the image changes nothing");

    Box negative{-10, -10, 30, 30, RedactionStyle::Blackout, 0};
    Check(RenderRedactedCopy(src, w, h, {negative}, out), "v2 negative-origin box renders");
    Check(PixelEquals(out, w, 0, 0, 0, 0, 0) && PixelEquals(out, w, 19, 19, 0, 0, 0),
          "v2 negative-origin box is clamped to the visible part");
    Check(!PixelEquals(out, w, 20, 20, 0, 0, 0), "v2 negative-origin box does not bleed past its edge");

    Box zero_w{5, 5, 0, 10, RedactionStyle::Blackout, 0};
    Box zero_h{5, 5, 10, -3, RedactionStyle::Blur, 0};
    Check(RenderRedactedCopy(src, w, h, {zero_w, zero_h}, out) && out == src,
          "v2 zero/negative-size boxes are ignored");

    Box everything{-1000000, -1000000, 2000000, 2000000, RedactionStyle::Pixelate, 0};
    Check(RenderRedactedCopy(src, w, h, {everything}, out), "v2 oversized box renders");
    std::string why;
    Check(VerifyBurnedBox(src, out, w, h, everything, why), "v2 oversized box burns the whole image", why);

    Check(!VerifyBurnedBox(src, out, w, h, Box{200, 200, 10, 10, RedactionStyle::Blackout, 0}, why),
          "v2 verification rejects a box outside the image");
}

void TestEffectBoxes() {
    std::vector<PS_Region> regions;
    regions.push_back(MakeRegion(1, 5, 5, 20, 10, "REDACT", "EMAIL"));
    regions.push_back(MakeRegion(2, 40, 40, 20, 10, "REDACT", "MANUAL_REDACTION", "PIXELATE"));
    regions.push_back(MakeRegion(3, 70, 70, 10, 10, "SAFE", "SAFE_FIRST_NAME_ONLY"));
    regions.push_back(MakeRegion(4, 60, 5, 10, 10, "REVIEW", "PHONE_NUMBER"));
    // An empty source disables the ink growth (there are no pixels to measure);
    // this test pins the plain bleed geometry.
    const std::vector<Box> boxes = BuildEffectBoxes(regions, 100, 100, std::vector<uint8_t>());
    Check(boxes.size() == 2, "v2 effect boxes only include REDACT regions",
          "count=" + std::to_string(boxes.size()));
    if (boxes.size() == 2) {
        Check(boxes[0].x == 1 && boxes[0].y == 1 && boxes[0].w == 28 && boxes[0].h == 18,
              "v2 detected regions keep the 4 px privacy bleed");
        Check(boxes[0].style == RedactionStyle::Blackout, "v2 detected PII is burned black by default");
        Check(boxes[1].x == 40 && boxes[1].w == 20, "v2 manual boxes are used exactly as drawn");
        Check(boxes[1].style == RedactionStyle::Pixelate, "v2 manual box keeps its selected style");
    }
}

void TestUndoRedo() {
    EditorHistory history;
    std::vector<PS_Region> current;
    current.push_back(MakeRegion(1, 0, 0, 10, 10, "REDACT", "MANUAL_REDACTION"));
    history.Record(current);
    current.push_back(MakeRegion(2, 20, 20, 10, 10, "REDACT", "MANUAL_REDACTION"));
    history.Record(current);
    current.push_back(MakeRegion(3, 40, 40, 10, 10, "REDACT", "MANUAL_REDACTION"));
    Check(history.undo_depth() == 2, "v2 history records each edit", "depth=" + std::to_string(history.undo_depth()));
    Check(history.Undo(current) && current.size() == 2, "v2 undo restores the previous region set");
    Check(history.Undo(current) && current.size() == 1, "v2 undo walks further back");
    Check(!history.Undo(current), "v2 undo stops at the oldest snapshot");
    Check(history.Redo(current) && current.size() == 2, "v2 redo re-applies the undone edit");
    current.push_back(MakeRegion(4, 60, 60, 10, 10, "REDACT", "MANUAL_REDACTION"));
    history.Record(current);
    Check(!history.can_redo(), "v2 a new edit clears the redo branch");
    EditorHistory deep;
    std::vector<PS_Region> v;
    for (int i = 0; i < 60; ++i) {
        v.push_back(MakeRegion(i, i, i, 5, 5, "REDACT", "MANUAL_REDACTION"));
        deep.Record(v);
    }
    Check(deep.undo_depth() == 40, "v2 history depth is capped", "depth=" + std::to_string(deep.undo_depth()));
    deep.Reset();
    Check(!deep.can_undo() && !deep.can_redo(), "v2 history reset clears both stacks");
}

std::vector<MonitorGeometry> TestMonitors() {
    std::vector<MonitorGeometry> monitors;
    monitors.push_back({1, {0, 0, 1920, 1080}, true, 96});
    monitors.push_back({2, {-1280, 0, 1280, 1024}, false, 144});
    monitors.push_back({3, {200, -1024, 1600, 1024}, false, 120});
    return monitors;
}

void TestGeometry() {
    const std::vector<MonitorGeometry> monitors = TestMonitors();
    Rect vb;
    Check(ComputeVirtualBounds(monitors, vb), "v2 virtual bounds computed");
    Check(vb.x == -1280 && vb.y == -1024 && vb.w == 3200 && vb.h == 2104,
          "v2 virtual bounds include negative monitor origins",
          std::to_string(vb.x) + "," + std::to_string(vb.y) + " " + std::to_string(vb.w) + "x" + std::to_string(vb.h));

    const MonitorGeometry m2 = MonitorByIndex(monitors, 2);
    Check(m2.rect.x == -1280 && m2.dpi == 144, "v2 monitor lookup by number keeps negative origin and DPI");
    Check(MonitorByIndex(monitors, 9).index == 0, "v2 monitor lookup rejects out-of-range numbers");

    Check(MonitorIndexAtPoint(monitors, -100, 50) == 2, "v2 point on the left monitor maps to monitor 2");
    Check(MonitorIndexAtPoint(monitors, 500, -100) == 3, "v2 point above the primary maps to monitor 3");
    Check(MonitorIndexAtPoint(monitors, 5000, 5000) == 1, "v2 point outside all monitors falls back to the nearest");

    Check(NearestMonitorIndex(monitors, {-1100, 100, 100, 100}) == 2, "v2 window overlap selects the left monitor");
    Check(NearestMonitorIndex(monitors, {300, -900, 100, 100}) == 3, "v2 window overlap selects the top monitor");
    Check(NearestMonitorIndex(monitors, {100, 100, 100, 100}) == 1, "v2 window on the primary selects monitor 1");

    Rect clipped;
    Check(ClipRectToImage({-10, -10, 30, 30}, 100, 100, clipped) &&
              clipped.x == 0 && clipped.y == 0 && clipped.w == 20 && clipped.h == 20,
          "v2 selection with negative origin is clipped to the image");
    Check(ClipRectToImage({95, 95, 10, 10}, 100, 100, clipped) &&
              clipped.x == 95 && clipped.y == 95 && clipped.w == 5 && clipped.h == 5,
          "v2 selection past the image edge is clipped to the remaining pixels");
    Check(!ClipRectToImage({200, 200, 10, 10}, 100, 100, clipped),
          "v2 selection completely outside the image is rejected");

    Rect screen = MapVirtualSelectionToScreen(vb, {0, 0, 10, 10});
    Check(screen.x == -1280 && screen.y == -1024, "v2 virtual origin maps to the left/top monitor origin");
    screen = MapVirtualSelectionToScreen(vb, {1280, 1024, 10, 10});
    Check(screen.x == 0 && screen.y == 0, "v2 primary origin maps back from virtual coordinates");

    Check(DpiScale(96) == 1.0 && DpiScale(144) == 1.5 && DpiScale(120) == 1.25 && DpiScale(0) == 1.0,
          "v2 DPI scale factors are exact");
    const Rect scaled = ScaleRect({10, 20, 100, 50}, 1.5);
    Check(scaled.x == 15 && scaled.y == 30 && scaled.w == 150 && scaled.h == 75,
          "v2 logical-to-physical scaling is applied to all four fields");

    const Rect snapped = SnapRectToMonitors({3, 5, 1914, 1070}, monitors, 8);
    Check(snapped.x == 0 && snapped.y == 0 && snapped.w == 1920 && snapped.h == 1080,
          "v2 selection snaps to monitor edges");
    const Rect untouched = SnapRectToMonitors({100, 100, 200, 200}, monitors, 8);
    Check(untouched.x == 100 && untouched.w == 200, "v2 selection far from edges is not moved");
}

void TestNaming() {
    const PatternTime t{2026, 11, 26, 21, 5, 7};
    Check(ExpandNamingPattern(L"%Y-%m-%d_%H-%M-%S_%n", t, 7) == L"2026-11-26_21-05-07_07",
          "v2 naming pattern expands date, time and sequence");
    Check(ExpandNamingPattern(L"shot_%n", t, 123) == L"shot_123", "v2 sequence grows past two digits");
    Check(ExpandNamingPattern(L"100%%", t, 1) == L"100%", "v2 percent escape is literal");
    Check(ExpandNamingPattern(L"%q", t, 1) == L"%q", "v2 unknown token stays visible");
    Check(SanitizeFileStem(L"a/b:c*d?e\"f<g>h|i") == L"a_b_c_d_e_f_g_h_i",
          "v2 file stem replaces every forbidden character");
    Check(SanitizeFileStem(L"  name.  ") == L"name", "v2 file stem trims spaces and trailing dots");
    Check(SanitizeFileStem(L"CON") == L"_CON", "v2 reserved device names are escaped");
    Check(SanitizeFileStem(L"") == L"screenshot", "v2 empty stem falls back to a safe name");
    Check(SanitizeFileStem(std::wstring(200, L'x')).size() == 120, "v2 file stem is capped at 120 characters");
}

void TestClipboardDib() {
    const int w = 3, h = 2;
    std::vector<uint8_t> bgra(static_cast<size_t>(w) * h * 4, 0);
    for (int i = 0; i < w * h; ++i) {
        bgra[static_cast<size_t>(i) * 4 + 0] = static_cast<uint8_t>(i * 10);
        bgra[static_cast<size_t>(i) * 4 + 1] = static_cast<uint8_t>(i * 20);
        bgra[static_cast<size_t>(i) * 4 + 2] = static_cast<uint8_t>(i * 30);
        bgra[static_cast<size_t>(i) * 4 + 3] = 255;
    }
    const std::vector<uint8_t> dib = BuildClipboardDib(bgra, w, h);
    Check(dib.size() == 40 + static_cast<size_t>(w) * h * 4, "v2 clipboard DIB has the expected size");
    if (dib.size() == 40 + static_cast<size_t>(w) * h * 4) {
        int32_t width = 0, height = 0;
        uint16_t bit_count = 0;
        std::memcpy(&width, dib.data() + 4, 4);
        std::memcpy(&height, dib.data() + 8, 4);
        std::memcpy(&bit_count, dib.data() + 14, 2);
        Check(width == w && height == h && bit_count == 32, "v2 clipboard DIB header matches the image");
        const uint8_t* first_row = dib.data() + 40;
        Check(std::memcmp(first_row, bgra.data() + static_cast<size_t>(w) * 4, static_cast<size_t>(w) * 4) == 0,
              "v2 clipboard DIB is bottom-up as CF_DIB requires");
    }
    Check(BuildClipboardDib(bgra, 0, h).empty(), "v2 clipboard DIB rejects invalid width");
    Check(BuildClipboardDib(bgra, w, 0).empty(), "v2 clipboard DIB rejects invalid height");
    std::vector<uint8_t> short_buf(4, 0);
    Check(BuildClipboardDib(short_buf, w, h).empty(), "v2 clipboard DIB rejects a short buffer");
}

void TestAutoMask() {
    std::vector<PS_Token> tokens;
    PS_Token url_top{};
    url_top.text = "https://example.com/account";
    url_top.x = 20; url_top.y = 15; url_top.w = 160; url_top.h = 14;
    tokens.push_back(url_top);
    PS_Token url_body{};
    url_body.text = "https://example.com/body";
    url_body.x = 20; url_body.y = 400; url_body.w = 160; url_body.h = 14;
    tokens.push_back(url_body);

    const Rect taskbar{0, 740, 320, 20};
    const auto zones = DetectAutoMaskZones(tokens, 320, 760, &taskbar);
    Check(zones.size() == 2, "v2 auto mask finds taskbar and address bar only",
          "zones=" + std::to_string(zones.size()));
    if (zones.size() == 2) {
        bool taskbar_ok = false, url_ok = false;
        for (const auto& z : zones) {
            if (z.reason == std::wstring(L"Taskleiste") && z.rect.x == 0 && z.rect.y == 740 && z.rect.w == 320 && z.rect.h == 20) {
                taskbar_ok = true;
            }
            if (z.reason == std::wstring(L"Adresszeile/URL") && z.rect.y <= 15 && z.rect.h >= 14) {
                url_ok = true;
            }
        }
        Check(taskbar_ok, "v2 auto mask covers the taskbar exactly");
        Check(url_ok, "v2 auto mask covers the address-bar URL in the top band");
    }
    Check(DetectAutoMaskZones(tokens, 320, 760, nullptr).size() == 1,
          "v2 auto mask without taskbar keeps only the URL zone");

    const Rect partial{-10, 750, 100, 30};
    const auto clipped_zones = DetectAutoMaskZones({}, 320, 760, &partial);
    Check(clipped_zones.size() == 1 && clipped_zones[0].rect.x == 0 &&
              clipped_zones[0].rect.w == 90 && clipped_zones[0].rect.h == 10,
          "v2 auto mask clips a partially visible taskbar");

    std::vector<PS_Token> close_tokens(2);
    close_tokens[0].text = "https://a.de/x";
    close_tokens[0].x = 20; close_tokens[0].y = 15; close_tokens[0].w = 60; close_tokens[0].h = 14;
    close_tokens[1].text = "https://b.de/y";
    close_tokens[1].x = 80; close_tokens[1].y = 15; close_tokens[1].w = 60; close_tokens[1].h = 14;
    const auto merged = DetectAutoMaskZones(close_tokens, 320, 760, nullptr);
    Check(merged.size() == 1, "v2 auto mask merges adjacent address-bar zones",
          "zones=" + std::to_string(merged.size()));
}

void TestToast() {
    ToastState toast;
    Check(!ToastVisible(toast), "v2 toast is invisible before the first message");
    ShowToast(toast, L"Kopiert", true, 600);
    Check(ToastVisible(toast), "v2 toast becomes visible");
    Check(ToastRemainingMs(toast) > 0 && ToastRemainingMs(toast) <= 600, "v2 toast carries its duration");
    toast.until = std::chrono::steady_clock::now() - std::chrono::milliseconds(1);
    Check(!ToastVisible(toast), "v2 toast hides itself after the deadline without a dialog");
}

std::wstring TempPngPath() {
    wchar_t temp[MAX_PATH] = {0};
    if (GetTempPathW(MAX_PATH, temp) == 0) return L"privateshot_v2_selftest.png";
    return std::wstring(temp) + L"privateshot_v2_selftest_" + std::to_wstring(GetCurrentProcessId()) + L".png";
}

void TestPngRoundtrip() {
    const int w = 40, h = 30;
    const std::vector<uint8_t> src = MakeCheckerboard(w, h, 1);
    const Box box{4, 4, 30, 20, RedactionStyle::Blackout, 0};
    std::vector<uint8_t> burned;
    if (!RenderRedactedCopy(src, w, h, {box}, burned)) {
        Check(false, "v2 PNG roundtrip could not render the burned buffer");
        return;
    }
    const std::wstring path = TempPngPath();
    Check(SaveBgraToPng(burned, w, h, path), "v2 burned buffer saves as PNG");

    {
        Gdiplus::Bitmap bmp(path.c_str());
        Check(bmp.GetLastStatus() == Gdiplus::Ok, "v2 saved PNG decodes again");
        if (bmp.GetLastStatus() == Gdiplus::Ok) {
            Check(static_cast<int>(bmp.GetWidth()) == w && static_cast<int>(bmp.GetHeight()) == h,
                  "v2 decoded PNG keeps the image dimensions");
            Gdiplus::Rect rc(0, 0, w, h);
            Gdiplus::BitmapData bd{};
            if (bmp.LockBits(&rc, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bd) == Gdiplus::Ok) {
                bool box_black = true;
                bool outside_same = true;
                for (int y = 0; y < h; ++y) {
                    const uint8_t* row = static_cast<const uint8_t*>(bd.Scan0) + static_cast<size_t>(y) * bd.Stride;
                    for (int x = 0; x < w; ++x) {
                        const uint8_t* p = row + static_cast<size_t>(x) * 4;
                        const uint8_t* q = burned.data() + (static_cast<size_t>(y) * w + x) * 4;
                        const bool in_box = x >= box.x && x < box.x + box.w && y >= box.y && y < box.y + box.h;
                        if (in_box) {
                            if (p[0] != 0 || p[1] != 0 || p[2] != 0 || p[3] != 255) box_black = false;
                        } else if (std::memcmp(p, q, 4) != 0) {
                            outside_same = false;
                        }
                    }
                }
                bmp.UnlockBits(&bd);
                Check(box_black, "v2 burnt pixels are still opaque black after PNG encoding");
                Check(outside_same, "v2 PNG roundtrip is lossless outside the box");
            } else {
                Check(false, "v2 decoded PNG could not be locked");
            }
        }
    }
    // GDI+ keeps the file open for as long as the Bitmap lives: the delete below only works
    // because the decoder above is gone. A PASS with the file still on disk is no PASS.
    Check(DeleteFileW(path.c_str()) != 0, "v2 PNG roundtrip removes its temp file");
}

struct ClipboardBackup {
    std::vector<uint8_t> dib;
    std::wstring text;
    bool had_text = false;
};

ClipboardBackup BackupClipboard() {
    ClipboardBackup backup;
    if (!OpenClipboard(nullptr)) return backup;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT)) {
        if (const wchar_t* p = static_cast<const wchar_t*>(GlobalLock(h))) {
            backup.text = p;
            backup.had_text = true;
            GlobalUnlock(h);
        }
    }
    if (HANDLE h = GetClipboardData(CF_DIB)) {
        const SIZE_T bytes = GlobalSize(h);
        if (const void* p = GlobalLock(h)) {
            backup.dib.assign(static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + bytes);
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return backup;
}

void RestoreClipboard(const ClipboardBackup& backup) {
    if (!OpenClipboard(nullptr)) return;
    EmptyClipboard();
    auto put = [](UINT format, const void* data, size_t bytes) {
        if (bytes == 0) return;
        HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
        if (!mem) return;
        void* dst = GlobalLock(mem);
        if (!dst) {
            GlobalFree(mem);
            return;
        }
        std::memcpy(dst, data, bytes);
        GlobalUnlock(mem);
        if (!SetClipboardData(format, mem)) GlobalFree(mem);
    };
    if (backup.had_text) {
        put(CF_UNICODETEXT, backup.text.c_str(), (backup.text.size() + 1) * sizeof(wchar_t));
    }
    if (!backup.dib.empty()) put(CF_DIB, backup.dib.data(), backup.dib.size());
    CloseClipboard();
}

void TestQuickSavePaths() {
    wchar_t temp[MAX_PATH] = {0};
    if (GetTempPathW(MAX_PATH, temp) == 0) {
        Check(false, "v2 quick-save path test could not resolve %%TEMP%%");
        return;
    }
    const std::wstring dir = std::wstring(temp) + L"ps_v2_paths_" + std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(dir.c_str(), nullptr);
    const std::wstring first = MakeUniquePngPath(dir, L"shot");
    Check(!first.empty() && first.find(L"shot.png") != std::wstring::npos,
          "v2 quick-save picks the plain name when free");
    HANDLE h = CreateFileW(first.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    const std::wstring second = MakeUniquePngPath(dir, L"shot");
    Check(!second.empty() && second.find(L"shot_2.png") != std::wstring::npos,
          "v2 quick-save never overwrites an existing file");

    const std::wstring traversal = MakeUniquePngPath(dir, L"..\\evil");
    const bool stays_inside = !traversal.empty() &&
        traversal.rfind(dir + L"\\", 0) == 0 &&
        traversal.find(L'\\', dir.size() + 1) == std::wstring::npos;
    Check(stays_inside, "v2 quick-save keeps a traversal-shaped stem inside the target directory");

    DeleteFileW(first.c_str());
    DeleteFileW(second.c_str());
    if (!traversal.empty()) DeleteFileW(traversal.c_str());
    RemoveDirectoryW(dir.c_str());
}

void TestClipboardWorkflow() {
    const int w = 16, h = 8;
    const std::vector<uint8_t> src = MakeCheckerboard(w, h, 1);
    const Box box{2, 2, 8, 4, RedactionStyle::Blackout, 0};
    std::vector<uint8_t> burned;
    std::wstring err;
    if (!RenderRedactedCopy(src, w, h, {box}, burned)) {
        Check(false, "v2 clipboard test could not render the burned buffer");
        return;
    }
    Check(!CopyBgraToClipboard(nullptr, burned, 0, h, err) && !err.empty(),
          "v2 clipboard rejects an invalid image and reports why");

    const ClipboardBackup backup = BackupClipboard();
    Check(CopyBgraToClipboard(nullptr, burned, w, h, err), "v2 clipboard copy succeeds");
    bool verified = false;
    if (OpenClipboard(nullptr)) {
        if (HANDLE hdib = GetClipboardData(CF_DIB)) {
            const SIZE_T bytes = GlobalSize(hdib);
            if (const uint8_t* p = static_cast<const uint8_t*>(GlobalLock(hdib))) {
                int32_t width = 0, height = 0;
                std::memcpy(&width, p + 4, 4);
                std::memcpy(&height, p + 8, 4);
                verified = bytes >= 40 + static_cast<SIZE_T>(w) * h * 4 && width == w && height == h;
                GlobalUnlock(hdib);
            }
        }
        CloseClipboard();
    }
    Check(verified, "v2 clipboard carries a CF_DIB of the burned image");
    RestoreClipboard(backup);
    std::printf("[PASS] v2 clipboard restore attempted (previous text/DIB put back)\n");
}

} // namespace

int RunV2WorkflowSelfTest() {
    g_failures = 0;
    TestBlackout();
    TestPixelate();
    TestBlur();
    TestClamping();
    TestEffectBoxes();
    TestUndoRedo();
    TestGeometry();
    TestNaming();
    TestClipboardDib();
    TestAutoMask();
    TestToast();
    TestPngRoundtrip();
    TestQuickSavePaths();
    TestClipboardWorkflow();
    if (g_failures == 0) {
        std::printf("[PASS] v2 Pro workflow self-test complete\n");
        return 0;
    }
    std::printf("[FAIL] v2 Pro workflow self-test: %d failure(s)\n", g_failures);
    return 1;
}

} // namespace v2

namespace v3 {
namespace {

int g_v3_failures = 0;

void CheckV3(bool ok, const char* what, const std::string& detail = std::string()) {
    if (ok) {
        std::printf("[PASS] %s\n", what);
        return;
    }
    ++g_v3_failures;
    if (detail.empty()) std::printf("[FAIL] %s\n", what);
    else std::printf("[FAIL] %s -- %s\n", what, detail.c_str());
}

std::vector<uint8_t> MakeSolidBgra(int w, int h, uint8_t b, uint8_t g, uint8_t r, uint8_t a = 255) {
    std::vector<uint8_t> buf(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);
    for (size_t i = 0; i < buf.size(); i += 4) {
        buf[i + 0] = b;
        buf[i + 1] = g;
        buf[i + 2] = r;
        buf[i + 3] = a;
    }
    return buf;
}

void SetPixelBgra(std::vector<uint8_t>& buf, int w, int x, int y, uint8_t b, uint8_t g, uint8_t r, uint8_t a = 255) {
    uint8_t* p = buf.data() + (static_cast<size_t>(y) * w + x) * 4;
    p[0] = b;
    p[1] = g;
    p[2] = r;
    p[3] = a;
}

int CountChangedPixelsInRect(
    const std::vector<uint8_t>& before,
    const std::vector<uint8_t>& after,
    int w,
    int x0,
    int y0,
    int rw,
    int rh
) {
    int changed = 0;
    for (int y = y0; y < y0 + rh; ++y) {
        for (int x = x0; x < x0 + rw; ++x) {
            const size_t off = (static_cast<size_t>(y) * w + x) * 4;
            if (std::memcmp(before.data() + off, after.data() + off, 4) != 0) ++changed;
        }
    }
    return changed;
}

void TestV3SmartFill() {
    CheckV3(std::string(v2::StyleToken(v2::RedactionStyle::SmartFill)) == "smartfill",
            "v3 SmartFill StyleToken returns smartfill");
    CheckV3(v2::StyleFromToken("smartfill") == v2::RedactionStyle::SmartFill &&
            v2::StyleFromToken("SMARTFILL") == v2::RedactionStyle::SmartFill,
            "v3 StyleFromToken parses smartfill case-insensitively");

    const int w = 120, h = 80;
    // Warm paper background (R=244, G=238, B=225)
    std::vector<uint8_t> src = MakeSolidBgra(w, h, 225, 238, 244);
    const v2::Box box{30, 20, 50, 30, v2::RedactionStyle::SmartFill, 0, 0};
    // Plant high-contrast secret checkerboard inside the box
    for (int y = box.y; y < box.y + box.h; ++y) {
        for (int x = box.x; x < box.x + box.w; ++x) {
            const bool hi = ((x + y) & 1) != 0;
            SetPixelBgra(src, w, x, y, hi ? 250 : 10, hi ? 20 : 240, hi ? 20 : 15);
        }
    }
    // Add 3 noise outlier pixels on the 2px border to test median robustness
    SetPixelBgra(src, w, 29, 25, 0, 0, 0);
    SetPixelBgra(src, w, 50, 19, 10, 10, 250);
    SetPixelBgra(src, w, 80, 35, 0, 0, 0);

    std::vector<uint8_t> out;
    CheckV3(v2::RenderRedactedCopy(src, w, h, {box}, out), "v3 SmartFill auto-border render succeeds");
    std::string why;
    CheckV3(v2::VerifyBurnedBox(src, out, w, h, box, why), "v3 SmartFill auto-border passes VerifyBurnedBox", why);
    uint32_t sample = 0;
    CheckV3(SamplePixelBgra(out, w, h, 45, 35, sample) && sample == 0xFFF4EEE1u,
            "v3 SmartFill auto-border fills with robust 2px median paper color",
            FormatHexRgb(sample));

    // Verify outside pixels untouched
    bool outside_same = true;
    for (int y = 0; y < h && outside_same; ++y) {
        for (int x = 0; x < w; ++x) {
            if (x >= box.x && x < box.x + box.w && y >= box.y && y < box.y + box.h) continue;
            const size_t off = (static_cast<size_t>(y) * w + x) * 4;
            if (std::memcmp(src.data() + off, out.data() + off, 4) != 0) {
                outside_same = false;
                break;
            }
        }
    }
    CheckV3(outside_same, "v3 SmartFill leaves every outside pixel untouched");

    // Explicit pipette color SmartFill
    const v2::Box custom_box{30, 20, 50, 30, v2::RedactionStyle::SmartFill, 0, 0xFF1E88E5u};
    std::vector<uint8_t> out_custom;
    CheckV3(v2::RenderRedactedCopy(src, w, h, {custom_box}, out_custom), "v3 SmartFill explicit pipette render succeeds");
    CheckV3(v2::VerifyBurnedBox(src, out_custom, w, h, custom_box, why),
            "v3 SmartFill explicit pipette passes VerifyBurnedBox", why);
    CheckV3(SamplePixelBgra(out_custom, w, h, 30, 20, sample) && sample == 0xFF1E88E5u,
            "v3 SmartFill explicit pipette writes exact opaque target color",
            FormatHexRgb(sample));

    // Tampering a single pixel inside burned SmartFill box must fail VerifyBurnedBox
    out_custom[(static_cast<size_t>(25) * w + 35) * 4 + 2] ^= 1;
    CheckV3(!v2::VerifyBurnedBox(src, out_custom, w, h, custom_box, why),
            "v3 VerifyBurnedBox rejects tampered SmartFill pixel");

    // PS_Region -> BuildEffectBoxes preserves SmartFill style and explicit fill_argb
    PS_Region reg{};
    reg.id = 7;
    reg.x = 12;
    reg.y = 14;
    reg.w = 24;
    reg.h = 16;
    reg.action = "REDACT";
    reg.data_type = "MANUAL_REDACTION";
    reg.redaction_style = "smartfill";
    reg.fill_argb = 0xFF336699u;
    const auto boxes = v2::BuildEffectBoxes({reg}, w, h, std::vector<uint8_t>());
    CheckV3(boxes.size() == 1 && boxes[0].style == v2::RedactionStyle::SmartFill && boxes[0].fill_argb == 0xFF336699u,
            "v3 BuildEffectBoxes preserves SmartFill style and pipette fill_argb");
}

void TestV3EyedropperAndColorMath() {
    const int w = 20, h = 20;
    std::vector<uint8_t> img = MakeSolidBgra(w, h, 0x3C, 0x2B, 0x1A);
    uint32_t sampled = 0;
    CheckV3(SamplePixelBgra(img, w, h, 5, 5, sampled) && sampled == 0xFF1A2B3Cu,
            "v3 SamplePixelBgra reads exact ARGB pixel");
    CheckV3(!SamplePixelBgra(img, w, h, -1, 0, sampled) && !SamplePixelBgra(img, w, h, 20, 5, sampled),
            "v3 SamplePixelBgra rejects out-of-bounds coordinates");

    const uint32_t bg = SampleSmartBackgroundBgra(img, w, h, 5, 5, 8, 8);
    CheckV3(bg == 0xFF1A2B3Cu, "v3 SampleSmartBackgroundBgra matches border color");

    CheckV3(FormatHexRgb(0xFF1A2B3Cu) == "#1A2B3C", "v3 FormatHexRgb formats uppercase #RRGGBB");
    uint32_t parsed = 0;
    CheckV3(ParseHexRgb("#1a2b3c", parsed) && parsed == 0xFF1A2B3Cu, "v3 ParseHexRgb parses #rrggbb");
    CheckV3(ParseHexRgb("AABBCC", parsed) && parsed == 0xFFAABBCCu, "v3 ParseHexRgb parses bare RRGGBB");
    CheckV3(!ParseHexRgb("#12345", parsed) && !ParseHexRgb("#GGGGGG", parsed) && !ParseHexRgb("", parsed),
            "v3 ParseHexRgb rejects invalid hex strings");

    // HSV <-> ARGB roundtrip across diverse colors
    const uint32_t test_colors[] = {
        0xFFFF0000u, 0xFF00FF00u, 0xFF0000FFu, 0xFFFFFF00u, 0xFF00FFFFu, 0xFFFF00FFu,
        0xFFFFFFFFu, 0xFF000000u, 0xFF808080u, 0xFF3B82F6u, 0xFFEF4444u, 0xFF10B981u,
        0xFFF59E0Bu, 0xFF8B5CF6u, 0xFF1E293Bu, 0xFFF1F5F9u,
    };
    bool hsv_ok = true;
    for (uint32_t c : test_colors) {
        float hh = 0.0f, ss = 0.0f, vv = 0.0f;
        ArgbToHsv(c, hh, ss, vv);
        const uint32_t rt = HsvToArgb(hh, ss, vv, 255);
        const int dr = std::abs(static_cast<int>((c >> 16) & 0xFFu) - static_cast<int>((rt >> 16) & 0xFFu));
        const int dg = std::abs(static_cast<int>((c >> 8) & 0xFFu) - static_cast<int>((rt >> 8) & 0xFFu));
        const int db = std::abs(static_cast<int>(c & 0xFFu) - static_cast<int>(rt & 0xFFu));
        if (dr > 1 || dg > 1 || db > 1) {
            hsv_ok = false;
            break;
        }
    }
    CheckV3(hsv_ok, "v3 HSV <-> ARGB roundtrip stays within <=1 RGB unit across full palette");

    // WCAG >= 4.5:1 contrast guarantee for StepBadges & Callouts
    bool wcag_ok = true;
    float worst_ratio = 21.0f;
    for (uint32_t c : test_colors) {
        const uint32_t fg = ContrastTextForBg(c);
        const float ratio = WcagContrastRatio(fg, c);
        worst_ratio = std::min(worst_ratio, ratio);
        if (ratio < 4.5f) wcag_ok = false;
    }
    CheckV3(wcag_ok, "v3 ContrastTextForBg meets WCAG >= 4.5:1 across entire palette",
            "min_ratio=" + std::to_string(worst_ratio));
}

void TestV3ArrowsShapesAndPrimitives() {
    const int w = 240, h = 160;
    const std::vector<uint8_t> blank = MakeSolidBgra(w, h, 255, 255, 255);

    // 1. All 5 Arrow styles
    const ArrowStyle arrow_styles[] = {
        ArrowStyle::Straight,
        ArrowStyle::Curved,
        ArrowStyle::DoubleHead,
        ArrowStyle::Line,
        ArrowStyle::Callout,
    };
    bool all_arrows_ok = true;
    for (ArrowStyle st : arrow_styles) {
        std::vector<uint8_t> canvas = blank;
        AnnotationItem a;
        a.id = 1;
        a.kind = AnnotationKind::Arrow;
        a.arrow_style = st;
        a.x1 = 40.0f;
        a.y1 = 80.0f;
        a.x2 = 200.0f;
        a.y2 = 80.0f;
        a.ctrl_x = 120.0f;
        a.ctrl_y = 20.0f;
        a.color_argb = 0xFFDC2626u;
        a.fill_argb = 0xFF1D4ED8u;
        a.stroke_width = 4.0f;
        a.text = L"Hinweis";
        if (!CompositeAnnotationsOntoBgra(canvas, w, h, {a})) {
            all_arrows_ok = false;
            break;
        }
        const int changed = CountChangedPixelsInRect(blank, canvas, w, 0, 0, w, h);
        if (changed < 40) all_arrows_ok = false;
        if (st == ArrowStyle::Curved) {
            // Quadratic bezier midpoint at t=0.5 is (120, 50) — off the straight line y=80!
            const int near_curve = CountChangedPixelsInRect(blank, canvas, w, 114, 44, 12, 12);
            if (near_curve == 0) all_arrows_ok = false;
        }
    }
    CheckV3(all_arrows_ok, "v3 all 5 Arrow styles (Straight, Curved, DoubleHead, Line, Callout) render cleanly");

    // 2. All 4 Shape styles (Rect, RoundedRect, Ellipse, Spotlight)
    {
        std::vector<uint8_t> canvas = blank;
        AnnotationItem rect;
        rect.kind = AnnotationKind::Shape;
        rect.shape_style = ShapeStyle::Rect;
        rect.x1 = 20.0f; rect.y1 = 20.0f; rect.x2 = 100.0f; rect.y2 = 80.0f;
        rect.filled = false;
        rect.color_argb = 0xFF2563EBu;
        rect.stroke_width = 3.0f;
        rect.drop_shadow = false;
        CheckV3(CompositeAnnotationsOntoBgra(canvas, w, h, {rect}), "v3 Shape Rect outline renders");
        uint32_t center = 0;
        SamplePixelBgra(canvas, w, h, 60, 50, center);
        CheckV3(center == 0xFFFFFFFFu && CountChangedPixelsInRect(blank, canvas, w, 16, 16, 88, 68) > 100,
                "v3 Shape Rect outline paints border and keeps interior untouched");
    }
    {
        std::vector<uint8_t> canvas = blank;
        AnnotationItem rr;
        rr.kind = AnnotationKind::Shape;
        rr.shape_style = ShapeStyle::RoundedRect;
        rr.x1 = 20.0f; rr.y1 = 20.0f; rr.x2 = 100.0f; rr.y2 = 80.0f;
        rr.filled = true;
        rr.color_argb = 0xFF16A34Au;
        rr.fill_argb = 0xFF22C55Eu;
        CheckV3(CompositeAnnotationsOntoBgra(canvas, w, h, {rr}) &&
                CountChangedPixelsInRect(blank, canvas, w, 25, 25, 70, 50) > 2000,
                "v3 Shape RoundedRect filled renders");
    }
    {
        std::vector<uint8_t> canvas = blank;
        AnnotationItem el;
        el.kind = AnnotationKind::Shape;
        el.shape_style = ShapeStyle::Ellipse;
        el.x1 = 40.0f; el.y1 = 30.0f; el.x2 = 160.0f; el.y2 = 130.0f;
        el.filled = true;
        el.color_argb = 0xFF9333EAu;
        el.fill_argb = 0xFFA855F7u;
        el.drop_shadow = false;
        CheckV3(CompositeAnnotationsOntoBgra(canvas, w, h, {el}), "v3 Shape Ellipse renders");
        uint32_t center = 0, corner = 0;
        SamplePixelBgra(canvas, w, h, 100, 80, center);
        SamplePixelBgra(canvas, w, h, 41, 31, corner);
        CheckV3(center != 0xFFFFFFFFu && corner == 0xFFFFFFFFu,
                "v3 Shape Ellipse fills center while keeping bounding-box corner clear");
    }
    {
        std::vector<uint8_t> canvas = blank;
        AnnotationItem spot;
        spot.kind = AnnotationKind::Shape;
        spot.shape_style = ShapeStyle::Spotlight;
        spot.x1 = 60.0f; spot.y1 = 40.0f; spot.x2 = 180.0f; spot.y2 = 120.0f;
        spot.color_argb = 0xFFFACC15u;
        spot.stroke_width = 2.0f;
        CheckV3(CompositeAnnotationsOntoBgra(canvas, w, h, {spot}), "v3 Shape Spotlight renders");
        uint32_t inside = 0, outside = 0;
        SamplePixelBgra(canvas, w, h, 120, 80, inside);
        SamplePixelBgra(canvas, w, h, 10, 10, outside);
        const uint8_t out_r = static_cast<uint8_t>((outside >> 16) & 0xFFu);
        CheckV3(inside == 0xFFFFFFFFu && out_r < 160,
                "v3 Shape Spotlight dims exterior while preserving bright interior");
    }

    // 3. Highlighter (true semi-transparent blend over dark stripe)
    {
        std::vector<uint8_t> canvas = MakeSolidBgra(w, h, 120, 40, 20); // dark blue-ish
        AnnotationItem hl;
        hl.kind = AnnotationKind::Highlighter;
        hl.x1 = 20.0f; hl.y1 = 80.0f; hl.x2 = 200.0f; hl.y2 = 80.0f;
        hl.color_argb = 0xFFFACC15u; // yellow
        hl.stroke_width = 18.0f;
        hl.opacity = 120;
        CheckV3(CompositeAnnotationsOntoBgra(canvas, w, h, {hl}), "v3 Highlighter renders");
        uint32_t px = 0;
        SamplePixelBgra(canvas, w, h, 110, 80, px);
        const uint8_t r = static_cast<uint8_t>((px >> 16) & 0xFFu);
        const uint8_t b = static_cast<uint8_t>(px & 0xFFu);
        CheckV3(r > 40 && r < 240 && b > 20 && b < 115,
                "v3 Highlighter alpha-blends semi-transparently over background",
                FormatHexRgb(px));
    }

    // 4. Freehand
    {
        std::vector<uint8_t> canvas = blank;
        AnnotationItem fh;
        fh.kind = AnnotationKind::Freehand;
        fh.points = {{20, 20}, {60, 50}, {110, 30}, {160, 90}, {210, 60}};
        fh.color_argb = 0xFF0F172Au;
        fh.stroke_width = 4.0f;
        CheckV3(CompositeAnnotationsOntoBgra(canvas, w, h, {fh}) &&
                CountChangedPixelsInRect(blank, canvas, w, 15, 15, 205, 85) > 150,
                "v3 Freehand multi-point curve renders");
    }

    // 5. Text (UTF-16 with background pill)
    {
        std::vector<uint8_t> canvas = blank;
        AnnotationItem txt;
        txt.kind = AnnotationKind::Text;
        txt.x1 = 30.0f; txt.y1 = 50.0f;
        txt.text = L"Pr\u00FCfung #1";
        txt.font_size = 22;
        txt.color_argb = 0xFFFFFFFFu;
        txt.fill_argb = 0xFF1E293Bu;
        txt.filled = true;
        CheckV3(CompositeAnnotationsOntoBgra(canvas, w, h, {txt}) &&
                CountChangedPixelsInRect(blank, canvas, w, 20, 40, 180, 50) > 400,
                "v3 UTF-16 Text with background pill renders");
    }

    // 6. StepBadge + NextStepBadgeNumber
    {
        std::vector<AnnotationItem> badges;
        CheckV3(NextStepBadgeNumber(badges) == 1, "v3 NextStepBadgeNumber starts at 1");
        AnnotationItem b1;
        b1.kind = AnnotationKind::StepBadge;
        b1.x1 = 80.0f; b1.y1 = 80.0f;
        b1.step_number = NextStepBadgeNumber(badges);
        b1.color_argb = 0xFFDC2626u;
        b1.font_size = 20;
        badges.push_back(b1);
        CheckV3(NextStepBadgeNumber(badges) == 2, "v3 NextStepBadgeNumber increments sequentially");
        AnnotationItem b3 = b1;
        b3.step_number = 3;
        badges.push_back(b3);
        CheckV3(NextStepBadgeNumber(badges) == 4, "v3 NextStepBadgeNumber advances past highest existing badge");

        std::vector<uint8_t> canvas = blank;
        CheckV3(CompositeAnnotationsOntoBgra(canvas, w, h, {b1}) &&
                CountChangedPixelsInRect(blank, canvas, w, 55, 55, 50, 50) > 400,
                "v3 StepBadge renders filled circle with contrast numeral");
    }

    // 7. FillBox & invisible item skipping
    {
        std::vector<uint8_t> canvas = blank;
        AnnotationItem fb;
        fb.kind = AnnotationKind::FillBox;
        fb.x1 = 10.0f; fb.y1 = 10.0f; fb.x2 = 50.0f; fb.y2 = 40.0f;
        fb.fill_argb = 0xFF0EA5E9u;
        fb.opacity = 255;

        AnnotationItem hidden;
        hidden.kind = AnnotationKind::FillBox;
        hidden.visible = false;
        hidden.x1 = 100.0f; hidden.y1 = 10.0f; hidden.x2 = 150.0f; hidden.y2 = 50.0f;
        hidden.fill_argb = 0xFFEF4444u;

        CheckV3(CompositeAnnotationsOntoBgra(canvas, w, h, {fb, hidden}), "v3 FillBox renders");
        uint32_t inside_fb = 0, inside_hidden = 0;
        SamplePixelBgra(canvas, w, h, 25, 25, inside_fb);
        SamplePixelBgra(canvas, w, h, 120, 25, inside_hidden);
        CheckV3(inside_fb == 0xFF0EA5E9u && inside_hidden == 0xFFFFFFFFu,
                "v3 FillBox fills solid color and skips visible=false items");
    }
}

void TestV3FloodFill() {
    const int w = 120, h = 80;
    std::vector<uint8_t> img = MakeSolidBgra(w, h, 200, 200, 200);
    // Draw a closed 2px black barrier rectangle from (20,15) to (90,65)
    for (int x = 20; x <= 90; ++x) {
        for (int t = 0; t < 2; ++t) {
            SetPixelBgra(img, w, x, 15 + t, 0, 0, 0);
            SetPixelBgra(img, w, x, 64 + t, 0, 0, 0);
        }
    }
    for (int y = 15; y <= 65; ++y) {
        for (int t = 0; t < 2; ++t) {
            SetPixelBgra(img, w, 20 + t, y, 0, 0, 0);
            SetPixelBgra(img, w, 89 + t, y, 0, 0, 0);
        }
    }
    // Add +/-10 shade variation inside the enclosure to exercise tolerance matching
    for (int y = 30; y < 50; ++y) {
        for (int x = 35; x < 70; ++x) {
            SetPixelBgra(img, w, x, y, 190, 210, 195);
        }
    }

    CheckV3(ApplyFloodFillInPlace(img, w, h, 50, 40, 0xFF10B981u, 16, 255),
            "v3 FloodFill inside enclosure succeeds");
    uint32_t p_in = 0, p_var = 0, p_wall = 0, p_out = 0;
    SamplePixelBgra(img, w, h, 25, 25, p_in);
    SamplePixelBgra(img, w, h, 50, 40, p_var);
    SamplePixelBgra(img, w, h, 20, 30, p_wall);
    SamplePixelBgra(img, w, h, 5, 5, p_out);
    CheckV3(p_in == 0xFF10B981u && p_var == 0xFF10B981u,
            "v3 FloodFill fills tolerance-matched interior completely");
    CheckV3(p_wall == 0xFF000000u && p_out == 0xFFC8C8C8u,
            "v3 FloodFill respects barrier wall and never leaks outside");

    // Semi-transparent flood fill blends with existing color
    std::vector<uint8_t> blend_img = MakeSolidBgra(40, 40, 200, 200, 200);
    CheckV3(ApplyFloodFillInPlace(blend_img, 40, 40, 20, 20, 0xFF0000FFu, 0, 128),
            "v3 FloodFill with opacity<255 succeeds");
    uint32_t blended = 0;
    SamplePixelBgra(blend_img, 40, 40, 10, 10, blended);
    const uint8_t br = static_cast<uint8_t>((blended >> 16) & 0xFFu);
    const uint8_t bb = static_cast<uint8_t>(blended & 0xFFu);
    CheckV3(br > 80 && br < 120 && bb > 215 && bb < 245,
            "v3 FloodFill opacity<255 alpha-blends accurately", FormatHexRgb(blended));

    CheckV3(!ApplyFloodFillInPlace(blend_img, 40, 40, -1, 5, 0xFFFF0000u, 10, 255),
            "v3 FloodFill rejects out-of-bounds seed");

    // Iterative non-recursive safety check on a large open canvas (640x480 = 307,200 px)
    std::vector<uint8_t> large = MakeSolidBgra(640, 480, 240, 240, 240);
    CheckV3(ApplyFloodFillInPlace(large, 640, 480, 320, 240, 0xFF2563EBu, 0, 255),
            "v3 FloodFill handles large 640x480 canvas iteratively without stack overflow");
    uint32_t corner = 0;
    SamplePixelBgra(large, 640, 480, 639, 479, corner);
    CheckV3(corner == 0xFF2563EBu, "v3 FloodFill reaches opposite corner of 640x480 canvas");
}

void TestV3Crop() {
    const int w = 100, h = 80;
    std::vector<uint8_t> src(static_cast<size_t>(w) * h * 4, 0);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            SetPixelBgra(src, w, x, y, static_cast<uint8_t>(x), static_cast<uint8_t>(y), 128, 255);
        }
    }

    std::vector<uint8_t> out;
    int ow = 0, oh = 0;
    CropRect inactive{10, 10, 30, 30, false};
    CheckV3(ApplyCropBgra(src, w, h, inactive, out, ow, oh) && ow == w && oh == h && out == src,
            "v3 inactive crop returns unmodified full image");

    CropRect valid{20, 15, 40, 30, true};
    CheckV3(ApplyCropBgra(src, w, h, valid, out, ow, oh) && ow == 40 && oh == 30,
            "v3 active crop produces exact target dimensions");
    uint32_t px0 = 0, px1 = 0;
    SamplePixelBgra(out, ow, oh, 0, 0, px0);
    SamplePixelBgra(out, ow, oh, 39, 29, px1);
    CheckV3((px0 & 0xFFu) == 20 && ((px0 >> 8) & 0xFFu) == 15 &&
            (px1 & 0xFFu) == 59 && ((px1 >> 8) & 0xFFu) == 44,
            "v3 cropped pixels match exact source coordinates");

    CropRect clamped{-10, -5, 40, 30, true};
    CheckV3(ApplyCropBgra(src, w, h, clamped, out, ow, oh) && ow == 30 && oh == 25,
            "v3 negative-origin crop clamps cleanly to valid region");

    CropRect too_small{10, 10, 12, 30, true};
    CheckV3(!ApplyCropBgra(src, w, h, too_small, out, ow, oh),
            "v3 crop smaller than 16x16 minimum is rejected");
}

void TestV3HitTestMoveResize() {
    AnnotationItem shape;
    shape.id = 1;
    shape.kind = AnnotationKind::Shape;
    shape.shape_style = ShapeStyle::Rect;
    shape.filled = true;
    shape.x1 = 50.0f; shape.y1 = 50.0f; shape.x2 = 150.0f; shape.y2 = 120.0f;

    AnnotationItem curved;
    curved.id = 2;
    curved.kind = AnnotationKind::Arrow;
    curved.arrow_style = ArrowStyle::Curved;
    curved.x1 = 60.0f; curved.y1 = 80.0f;
    curved.ctrl_x = 100.0f; curved.ctrl_y = 40.0f;
    curved.x2 = 140.0f; curved.y2 = 80.0f;

    std::vector<AnnotationItem> items = {shape, curved};
    // Quadratic midpoint is (100, 60): overlaps both shape (idx 0) and curved arrow (idx 1).
    CheckV3(HitTestAnnotation(items, 100.0f, 60.0f, 6.0f) == 1,
            "v3 HitTestAnnotation returns top-most visible annotation");
    items[1].visible = false;
    CheckV3(HitTestAnnotation(items, 100.0f, 60.0f, 6.0f) == 0,
            "v3 HitTestAnnotation skips visible=false items");
    CheckV3(HitTestAnnotation(items, 5.0f, 5.0f, 6.0f) == -1,
            "v3 HitTestAnnotation returns -1 on empty canvas");

    items[1].visible = true;
    CheckV3(HitTestHandle(items[1], 60.0f, 80.0f, 7.0f) == HandleKind::Start &&
            HitTestHandle(items[1], 140.0f, 80.0f, 7.0f) == HandleKind::End &&
            HitTestHandle(items[1], 100.0f, 40.0f, 7.0f) == HandleKind::Control,
            "v3 HitTestHandle identifies Start, End, and Control on curved arrow");
    CheckV3(HitTestHandle(items[0], 50.0f, 50.0f, 7.0f) == HandleKind::TopLeft &&
            HitTestHandle(items[0], 150.0f, 50.0f, 7.0f) == HandleKind::TopRight &&
            HitTestHandle(items[0], 50.0f, 120.0f, 7.0f) == HandleKind::BottomLeft &&
            HitTestHandle(items[0], 150.0f, 120.0f, 7.0f) == HandleKind::BottomRight &&
            HitTestHandle(items[0], 100.0f, 85.0f, 7.0f) == HandleKind::Move,
            "v3 HitTestHandle identifies all 4 corners and interior Move on shape");

    MoveAnnotation(items[1], 10.0f, -5.0f);
    CheckV3(items[1].x1 == 70.0f && items[1].y1 == 75.0f &&
            items[1].ctrl_x == 110.0f && items[1].ctrl_y == 35.0f &&
            items[1].x2 == 150.0f && items[1].y2 == 75.0f,
            "v3 MoveAnnotation translates endpoints and control point");

    ResizeAnnotation(items[1], HandleKind::Control, 120.0f, 20.0f);
    ResizeAnnotation(items[0], HandleKind::BottomRight, 180.0f, 160.0f);
    CheckV3(items[1].ctrl_x == 120.0f && items[1].ctrl_y == 20.0f &&
            items[0].x2 == 180.0f && items[0].y2 == 160.0f,
            "v3 ResizeAnnotation updates control point and corner bounds");
}

void TestV3StudioHistory() {
    StudioHistory hist;
    StudioSnapshot cur;

    PS_Region r1{};
    r1.id = 1; r1.x = 5; r1.y = 5; r1.w = 20; r1.h = 10; r1.action = "REDACT";
    cur.regions.push_back(r1);
    hist.Record(cur);
    hist.Record(cur); // duplicate must be ignored
    CheckV3(hist.undo_depth() == 1, "v3 StudioHistory deduplicates identical snapshots");

    AnnotationItem a1;
    a1.id = 10; a1.kind = AnnotationKind::Arrow; a1.x1 = 10; a1.y1 = 10; a1.x2 = 90; a1.y2 = 40;
    cur.annotations.push_back(a1);
    cur.crop = {10, 10, 80, 60, true};
    hist.Record(cur);

    AnnotationItem a2 = a1;
    a2.id = 11;
    cur.annotations.push_back(a2);

    CheckV3(hist.Undo(cur) && cur.annotations.size() == 1 && cur.crop.active,
            "v3 StudioHistory Undo restores regions, annotations, and crop");
    CheckV3(hist.Undo(cur) && cur.annotations.empty() && !cur.crop.active && cur.regions.size() == 1,
            "v3 StudioHistory Undo walks back to initial snapshot");
    CheckV3(!hist.Undo(cur), "v3 StudioHistory Undo stops at oldest snapshot");
    CheckV3(hist.Redo(cur) && cur.annotations.size() == 1 && cur.crop.active,
            "v3 StudioHistory Redo re-applies snapshot");

    cur.crop.w = 70;
    hist.Record(cur);
    CheckV3(!hist.can_redo(), "v3 StudioHistory new edit clears redo branch");

    // 50-step depth cap
    StudioHistory deep;
    StudioSnapshot s;
    for (int i = 0; i < 65; ++i) {
        AnnotationItem it;
        it.id = static_cast<uint64_t>(i + 1);
        s.annotations.push_back(it);
        deep.Record(s);
    }
    CheckV3(deep.undo_depth() == 50, "v3 StudioHistory caps undo depth at 50 steps",
            "depth=" + std::to_string(deep.undo_depth()));

    // Backward-compatible region-only overload
    StudioHistory compat;
    std::vector<PS_Region> regs;
    regs.push_back(r1);
    compat.Record(regs);
    PS_Region r2 = r1;
    r2.id = 2;
    regs.push_back(r2);
    CheckV3(compat.Undo(regs) && regs.size() == 1 && compat.Redo(regs) && regs.size() == 2,
            "v3 StudioHistory preserves backward-compatible region-only Undo/Redo");
}

void TestV3DsgvoBurnBeforeAnnotateInvariant() {
    const int w = 160, h = 120;
    // Two images identical outside (30,30,60,40), completely different secret PII inside!
    std::vector<uint8_t> src_a = MakeSolidBgra(w, h, 230, 230, 230);
    std::vector<uint8_t> src_b = MakeSolidBgra(w, h, 230, 230, 230);

    for (int y = 30; y < 70; ++y) {
        for (int x = 30; x < 90; ++x) {
            // Secret A: high-contrast red/white checkerboard
            const bool chk = ((x + y) & 1) != 0;
            SetPixelBgra(src_a, w, x, y, chk ? 255 : 10, chk ? 255 : 15, chk ? 255 : 245);
            // Secret B: horizontal blue/yellow stripes
            const bool stripe = (y % 4) < 2;
            SetPixelBgra(src_b, w, x, y, stripe ? 230 : 15, stripe ? 30 : 225, stripe ? 20 : 240);
        }
    }
    const std::vector<uint8_t> src_a_copy = src_a;
    const std::vector<uint8_t> src_b_copy = src_b;

    // Annotations deliberately overlap the redacted PII box:
    // semi-transparent highlighter + flood fill inside the box + arrow across it.
    AnnotationItem hl;
    hl.id = 1;
    hl.kind = AnnotationKind::Highlighter;
    hl.x1 = 15.0f; hl.y1 = 50.0f; hl.x2 = 120.0f; hl.y2 = 50.0f;
    hl.color_argb = 0xFFFACC15u;
    hl.stroke_width = 20.0f;
    hl.opacity = 120;

    AnnotationItem ff;
    ff.id = 2;
    ff.kind = AnnotationKind::FloodFill;
    ff.x1 = 50.0f; ff.y1 = 35.0f;
    ff.color_argb = 0xFF38BDF8u;
    ff.fill_tolerance = 10;
    ff.opacity = 180;

    AnnotationItem arr;
    arr.id = 3;
    arr.kind = AnnotationKind::Arrow;
    arr.arrow_style = ArrowStyle::Straight;
    arr.x1 = 110.0f; arr.y1 = 95.0f; arr.x2 = 60.0f; arr.y2 = 55.0f;
    arr.color_argb = 0xFFEF4444u;
    arr.stroke_width = 3.0f;

    const std::vector<AnnotationItem> anns = {hl, ff, arr};
    const CropRect crop{20, 20, 100, 80, true};

    for (v2::RedactionStyle style : {v2::RedactionStyle::Blackout, v2::RedactionStyle::SmartFill}) {
        const v2::Box box{30, 30, 60, 40, style, 0, 0};
        std::vector<uint8_t> out_a, out_b;
        int wa = 0, ha = 0, wb = 0, hb = 0;
        const bool ok_a = RenderFinalStudioExport(src_a, w, h, {box}, anns, crop, out_a, wa, ha);
        const bool ok_b = RenderFinalStudioExport(src_b, w, h, {box}, anns, crop, out_b, wb, hb);
        const char* label = (style == v2::RedactionStyle::Blackout)
            ? "v3 DSGVO Burn-Before-Annotate invariant holds for Blackout + overlapping annotations + crop"
            : "v3 DSGVO Burn-Before-Annotate invariant holds for SmartFill + overlapping annotations + crop";
        CheckV3(ok_a && ok_b && wa == 100 && ha == 80 && wb == 100 && hb == 80 && out_a == out_b, label);
    }

    CheckV3(src_a == src_a_copy && src_b == src_b_copy,
            "v3 RenderFinalStudioExport never mutates source buffers");
}

} // namespace

int RunV3AnnotationsSelfTest() {
    g_v3_failures = 0;
    TestV3SmartFill();
    TestV3EyedropperAndColorMath();
    TestV3ArrowsShapesAndPrimitives();
    TestV3FloodFill();
    TestV3Crop();
    TestV3HitTestMoveResize();
    TestV3StudioHistory();
    TestV3DsgvoBurnBeforeAnnotateInvariant();
    if (g_v3_failures == 0) {
        std::printf("[PASS] v3 Studio annotations self-test complete\n");
        return 0;
    }
    std::printf("[FAIL] v3 Studio annotations self-test: %d failure(s)\n", g_v3_failures);
    return 1;
}

} // namespace v3
} // namespace privateshot
