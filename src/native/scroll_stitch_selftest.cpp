// Self-test of the scroll stitcher, run by `PrivateShot.exe --test-scroll-capture`.
//
// Everything here is synthetic and deterministic: pages of text-like lines in
// which no two pixel rows are alike, so a strip can only come out right when
// every seam sits exactly. This part takes the steps. The frames that take
// the strip nowhere are in scroll_stitch_selftest_rest.cpp, what is no page
// content in scroll_stitch_selftest_noise.cpp, the bars that change, go away
// and come back while the page scrolls in scroll_stitch_selftest_bars.cpp.

#include "scroll_stitch_selftest_parts.h"

#include <cstdint>
#include <iostream>
#include <vector>

namespace privateshot {
namespace stitch {

int RunScrollStitchSelfTest() {
    using namespace selftest;
    int fails = 0;
    auto check = [&fails](bool ok, const char* what) {
        std::cout << (ok ? "[OK]   " : "[FAIL] ") << what << "\n";
        if (!ok) ++fails;
    };
    const int w = kDocW;
    const int h = kFrameH;
    const std::vector<uint8_t> doc = TextPage(2400, false);
    auto frame = [&](int off) { return Rows(doc, w, off, h); };
    auto page = [&](int from, int count) { return Rows(doc, w, from, count); };

    check(MaxShift(200) == 150 && MaxShift(40) == 30 && MaxShift(2) == 1,
          "a frame keeps a quarter of its rows, or one, as the smallest overlap");
    check(StripRowLimit(8000) == 8000 && StripRowLimit(100) == kMaxStripRows && StripRowLimit(0) == 0,
          "a strip ends at 12000 rows or 64 million pixels, whichever comes first");

    {
        ScrollStitcher tiny(10, 10);
        check(!tiny.accepted() && tiny.TakeFrame(frame(0)).step == FrameStep::Lost && !tiny.started(),
              "an area under 40 px on a side is refused: too little to compare");
    }

    {
        ScrollStitcher s(w, h);
        check(s.accepted() && s.TakeFrame(frame(0)).step == FrameStep::Unchanged && s.rows() == h &&
                  s.strip() == frame(0),
              "the first frame starts the strip, pixel for pixel");
        check(s.TakeFrame(frame(0)).step == FrameStep::Unchanged && s.rows() == h,
              "the same frame again adds nothing");
        check(IsStep(s.TakeFrame(frame(100)), FrameStep::Advanced, 100) && s.rows() == 300 && s.strip() == page(0, 300),
              "a step of 100 rows is measured exactly; the strip stays pixel-exact");
        int off = 100;
        bool steps_ok = true;
        for (int step : {97, 60, 150, 3, 1}) {
            steps_ok = steps_ok && IsStep(s.TakeFrame(frame(off + step)), FrameStep::Advanced, step);
            off += step;
        }
        check(steps_ok && s.rows() == off + h && s.strip() == page(0, off + h),
              "steps of 97, 60, 150, 3 and 1 rows are each measured exactly");
        check(s.TakeFrame(std::vector<uint8_t>(10)).step == FrameStep::Lost && s.strip() == page(0, off + h),
              "a frame of another size is refused as lost; the strip is not touched");
        check(s.TakeFrame(frame(off + 151)).step == FrameStep::Lost && s.strip() == page(0, off + h),
              "a step of 151 rows is beyond the smallest overlap: lost, the strip untouched");
        check(IsStep(s.TakeFrame(frame(off + 150)), FrameStep::Advanced, 150) && s.strip() == page(0, off + 150 + h),
              "scrolling back into reach resumes without a gap");
        off += 150;
        check(IsStep(s.TakeFrame(frame(off - 61)), FrameStep::Behind, 61) && s.strip() == page(0, off + h),
              "a frame scrolled back 61 rows shows content the strip already has");
        check(IsStep(s.TakeFrame(frame(0)), FrameStep::Behind, off) && s.strip() == page(0, off + h),
              "a frame from further up than a frame is tall is still recognised as behind");
        check(s.TakeFrame(frame(off)).step == FrameStep::Still && s.strip() == page(0, off + h),
              "the frame that sits exactly at the end of the strip is still, not behind");
    }

    {
        ScrollStitcher s(w, h);
        const int header = 30;
        const int footer = 40;
        auto bar_frame = [&](int off, bool blink) {
            std::vector<uint8_t> f = page(off, h);
            for (int y = 0; y < h; ++y) {
                if (y >= header && y < h - footer) continue;
                for (int x = 0; x < w; ++x) {
                    const uint8_t v =
                        Dark(static_cast<uint32_t>(x) + 9000U, static_cast<uint32_t>(y) + 7000U) ? 20 : 70;
                    Put(f, w, x, y, v, v, v);
                }
            }
            for (int x = 0; x < w; ++x) {
                Put(f, w, x, 175, 250, 240, 200);
                Put(f, w, x, 176, 250, 240, 200);
            }
            // A caret down in the footer that shows in every other frame.
            if (blink) {
                for (int y = 170; y < 184; ++y) Put(f, w, 20, y, 250, 250, 250);
            }
            return f;
        };
        // The first frame goes in whole: its header rows stay at the top of the
        // strip, once.
        std::vector<uint8_t> expect = Rows(bar_frame(0, false), w, 0, h - footer);
        bool steps_ok = s.TakeFrame(bar_frame(0, false)).step == FrameStep::Unchanged;
        for (int off = 80; off <= 320; off += 80) {
            steps_ok = steps_ok && s.TakeFrame(bar_frame(off, off == 160 || off == 320)).step == FrameStep::Advanced;
            AddRows(expect, bar_frame(off, false), h - footer - 80, 80);
        }
        check(steps_ok && s.rows() == h - footer + 4 * 80 && s.strip() == expect,
              "a fixed header and footer come out right over 4 steps of 80 rows: one header, no footer, "
              "flat line or blinking caret inside it");
    }

    {
        const int nw = 40;
        const std::vector<uint8_t> noise = NoisePage(nw, 12100, 0);
        ScrollStitcher s(nw, 40);
        s.TakeFrame(Rows(noise, nw, 0, 40));
        int off = 0;
        while (!s.full() && off < kMaxStripRows) {
            off += 30;
            if (s.TakeFrame(Rows(noise, nw, off, 40)).step != FrameStep::Advanced) break;
        }
        check(s.full() && s.rows() == kMaxStripRows && s.strip() == Rows(noise, nw, 0, kMaxStripRows),
              "a strip stops at 12000 rows, seamless to the last row");
        check(s.TakeFrame(Rows(noise, nw, 11980, 40)).step == FrameStep::Unchanged && s.rows() == kMaxStripRows,
              "a full strip takes no more rows");
    }

    {
        const std::vector<uint8_t> repeat = NoisePage(w, 1200, 50);
        ScrollStitcher s(w, h);
        s.TakeFrame(Rows(repeat, w, 0, h));
        check(IsStep(s.TakeFrame(Rows(repeat, w, 125, h)), FrameStep::Advanced, 25) &&
                  s.strip() == Rows(repeat, w, 0, 225),
              "rows that repeat every 50 take the smallest shift that fits; the strip is still seamless");
    }

    {
        const std::vector<uint8_t> table = RuledPage(1200);
        ScrollStitcher s(w, h);
        s.TakeFrame(Rows(table, w, 0, h));
        check(IsStep(s.TakeFrame(Rows(table, w, 144, h)), FrameStep::Advanced, 144) &&
                  s.strip() == Rows(table, w, 0, 344),
              "a table with tall ruled cells is stitched at the true step, not at a multiple of its row pitch");
    }

    {
        ScrollStitcher s(w, h);
        s.TakeFrame(frame(0));
        bool steps_ok = true;
        for (int off = 1; off <= 30; ++off) {
            steps_ok = steps_ok && IsStep(s.TakeFrame(frame(off)), FrameStep::Advanced, 1);
        }
        check(steps_ok && s.rows() == 230 && s.strip() == page(0, 230),
              "30 single-row steps are each measured exactly");
    }

    {
        const std::vector<uint8_t> sparse = TextPage(1200, true);
        ScrollStitcher s(w, h);
        s.TakeFrame(Rows(sparse, w, 0, h));
        check(IsStep(s.TakeFrame(Rows(sparse, w, 60, h)), FrameStep::Advanced, 60) &&
                  s.strip() == Rows(sparse, w, 0, 260),
              "a page with a single line in view is still measured");
    }

    {
        ScrollStitcher s(w, h);
        s.TakeFrame(frame(0));
        s.TakeFrame(frame(100));
        s.Clear();
        check(!s.started() && s.rows() == 0 && s.strip().empty(), "Clear empties the strip");
        s.TakeFrame(frame(300));
        s.TakeFrame(frame(400));
        const std::vector<uint8_t> out = s.DetachStrip();
        check(out == page(300, 300) && !s.started() && s.rows() == 0 && s.strip().empty(),
              "DetachStrip hands over the exact strip and leaves the stitcher empty");
    }

    fails += RunRestChecks();
    fails += RunNoiseChecks();
    fails += RunBarChecks();
    std::cout << (fails == 0 ? "scroll_stitch self-test: all checks passed\n" : "scroll_stitch self-test: FAILURES\n");
    return fails == 0 ? 0 : 1;
}

} // namespace stitch
} // namespace privateshot
