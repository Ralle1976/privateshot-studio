// The frames of the scroll stitcher's self-test that take the strip nowhere:
// the page at rest with something changing on it, and scrolled back a little.
// In so quiet a pair of frames the bars are read too tall, and the strip must
// not be cut to that measure. Run by RunScrollStitchSelfTest().

#include "scroll_stitch_selftest_parts.h"

#include <cstdint>
#include <iostream>
#include <vector>

namespace privateshot {
namespace stitch {
namespace selftest {

int RunRestChecks() {
    using namespace selftest;
    int fails = 0;
    auto check = [&fails](bool ok, const char* what) {
        std::cout << (ok ? "[OK]   " : "[FAIL] ") << what << "\n";
        if (!ok) ++fails;
    };
    const int w = kDocW;
    const int h = kFrameH;
    const std::vector<uint8_t> doc = TextPage(2400, false);
    auto page = [&](int from, int count) { return Rows(doc, w, from, count); };

    {
        // A fixed header and footer, and a control that changes while the page
        // stands where the strip ends. In so quiet a pair of frames the bars
        // are read too tall (a line of text that stands still passes for a bar
        // up to the control): the strip must not be cut to that measure.
        ScrollStitcher s(w, h);
        const int header = 30;
        const int footer = 40;
        auto quiet_frame = [&](int off, uint32_t tick) {
            std::vector<uint8_t> f = page(off, h);
            for (int y = 0; y < h; ++y) {
                if (y >= header && y < h - footer) continue;
                for (int x = 0; x < w; ++x) {
                    const uint8_t v =
                        Dark(static_cast<uint32_t>(x) + 9000U, static_cast<uint32_t>(y) + 7000U) ? 20 : 70;
                    Put(f, w, x, y, v, v, v);
                }
            }
            // The control, hovered: 24 rows in the middle of the page.
            if (tick > 0) {
                for (int y = 100; y < 124; ++y) {
                    for (int x = 100; x < 160; ++x) {
                        const uint32_t v =
                            Mix(static_cast<uint32_t>(x) * 7919U + static_cast<uint32_t>(y) * 104729U + tick);
                        Put(f, w, x, y, static_cast<uint8_t>(v >> 16), 60, static_cast<uint8_t>(v >> 8));
                    }
                }
            }
            return f;
        };
        s.TakeFrame(quiet_frame(0, 0));
        std::vector<uint8_t> expect = Rows(quiet_frame(0, 0), w, 0, h - footer);
        AddRows(expect, quiet_frame(80, 0), h - footer - 80, 80);
        AddRows(expect, quiet_frame(160, 0), h - footer - 80, 80);
        check(IsStep(s.TakeFrame(quiet_frame(80, 0)), FrameStep::Advanced, 80) &&
                  IsStep(s.TakeFrame(quiet_frame(160, 0)), FrameStep::Advanced, 80) && s.rows() == 320 &&
                  s.strip() == expect,
              "a step of 80 rows over a footer is reported as 80 rows, the footer not included");
        bool quiet_ok = s.TakeFrame(quiet_frame(160, 1)).step == FrameStep::Still &&
                        s.TakeFrame(quiet_frame(160, 2)).step == FrameStep::Still &&
                        s.TakeFrame(quiet_frame(160, 0)).step == FrameStep::Still;
        check(quiet_ok && s.rows() == 320 && s.strip() == expect,
              "a control that changes and changes back on the resting page leaves every row of the strip");
        check(IsStep(s.TakeFrame(quiet_frame(150, 0)), FrameStep::Behind, 10) && s.strip() == expect &&
                  IsStep(s.TakeFrame(quiet_frame(100, 0)), FrameStep::Behind, 60) && s.strip() == expect,
              "scrolling back by less than the footer is tall is behind, not a step: nothing is new");
        AddRows(expect, quiet_frame(240, 0), h - footer - 80, 80);
        check(IsStep(s.TakeFrame(quiet_frame(240, 0)), FrameStep::Advanced, 80) && s.rows() == 400 &&
                  s.strip() == expect,
              "scrolling on after that is measured exactly");
        // The control, hovered on a frame from further up the strip: the only
        // rows that moved on it are not on the strip anywhere.
        check(IsStep(s.TakeFrame(quiet_frame(180, 1)), FrameStep::Behind, 60) &&
                  IsStep(s.TakeFrame(quiet_frame(180, 2)), FrameStep::Behind, 60) &&
                  IsStep(s.TakeFrame(quiet_frame(180, 0)), FrameStep::Behind, 60) &&
                  s.strip() == expect,
              "a control that changes on a frame from further up the strip is behind, not lost");
        AddRows(expect, quiet_frame(300, 0), h - footer - 60, 60);
        check(IsStep(s.TakeFrame(quiet_frame(300, 0)), FrameStep::Advanced, 60) && s.rows() == 460 &&
                  s.strip() == expect,
              "scrolling on from further up is measured from the strip's end");
    }

    {
        // Lines that run the full width of the area, as in a terminal or a
        // table, leave no flat slice on their rows: while the page stands
        // still, every one of them would pass for a bar row, up to whatever
        // changed on the page. The bars read at the last step have to hold.
        ScrollStitcher s(w, h);
        const int header = 30;
        const int footer = 40;
        auto wide_frame = [&](int off, uint32_t tick) {
            std::vector<uint8_t> f = page(off, h);
            for (int y = 0; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    if (y < header || y >= h - footer) {
                        const uint8_t v =
                            Dark(static_cast<uint32_t>(x) + 9000U, static_cast<uint32_t>(y) + 7000U) ? 20 : 70;
                        Put(f, w, x, y, v, v, v);
                    } else if (y % kLineH < 14) {
                        const uint8_t v = Dark(static_cast<uint32_t>(x), static_cast<uint32_t>(off + y)) ? 30 : 245;
                        Put(f, w, x, y, v, v, v);
                    }
                }
            }
            // A control in the upper half of the page, changing while the page
            // stands where it stands.
            if (tick > 0) {
                for (int y = 40; y < 64; ++y) {
                    for (int x = 100; x < 160; ++x) {
                        const uint32_t v =
                            Mix(static_cast<uint32_t>(x) * 7919U + static_cast<uint32_t>(y) * 104729U + tick);
                        Put(f, w, x, y, static_cast<uint8_t>(v >> 16), 60, static_cast<uint8_t>(v >> 8));
                    }
                }
            }
            return f;
        };
        s.TakeFrame(wide_frame(0, 0));
        std::vector<uint8_t> expect = Rows(wide_frame(0, 0), w, 0, h - footer);
        AddRows(expect, wide_frame(80, 0), h - footer - 80, 80);
        check(IsStep(s.TakeFrame(wide_frame(80, 0)), FrameStep::Advanced, 80) && s.rows() == 240 && s.strip() == expect,
              "a step over a page of full-width lines is measured exactly");
        check(s.TakeFrame(wide_frame(80, 1)).step == FrameStep::Still &&
                  s.TakeFrame(wide_frame(80, 2)).step == FrameStep::Still &&
                  s.TakeFrame(wide_frame(80, 0)).step == FrameStep::Still && s.strip() == expect,
              "a control that changes on a resting page of full-width lines is still: its lines are no bars");
        check(IsStep(s.TakeFrame(wide_frame(40, 1)), FrameStep::Behind, 40) &&
                  IsStep(s.TakeFrame(wide_frame(40, 2)), FrameStep::Behind, 40) &&
                  IsStep(s.TakeFrame(wide_frame(40, 0)), FrameStep::Behind, 40) && s.strip() == expect,
              "a control that changes further up a page of full-width lines is behind, not lost");
    }

    {
        // Before the first step the strip is the first frame, bars and all, and
        // those rows agree with every frame, wherever the page stands.
        ScrollStitcher s(w, h);
        const int header = 60;
        const int footer = 60;
        auto heavy_frame = [&](int off) {
            std::vector<uint8_t> f = page(off, h);
            for (int y = 0; y < h; ++y) {
                if (y >= header && y < h - footer) continue;
                for (int x = 0; x < w; ++x) {
                    const uint8_t v =
                        Dark(static_cast<uint32_t>(x) + 9000U, static_cast<uint32_t>(y) + 7000U) ? 20 : 70;
                    Put(f, w, x, y, v, v, v);
                }
            }
            return f;
        };
        const auto first = heavy_frame(0);
        s.TakeFrame(first);
        check(s.TakeFrame(heavy_frame(76)).step == FrameStep::Lost && s.rows() == h && s.strip() == first,
              "before the first step, a page that went on too far to read is lost, not still on account of tall bars");
        check(s.TakeFrame(heavy_frame(150)).step == FrameStep::Lost && s.strip() == first,
              "the page further on still: lost, and the strip keeps every row");
        check(s.TakeFrame(heavy_frame(0)).step == FrameStep::Still && s.strip() == first,
              "back where the first frame was taken, the page is still");
        std::vector<uint8_t> expect = Rows(first, w, 0, h - footer);
        AddRows(expect, heavy_frame(40), h - footer - 40, 40);
        check(IsStep(s.TakeFrame(heavy_frame(40)), FrameStep::Advanced, 40) && s.rows() == 180 && s.strip() == expect,
              "a step that leaves enough to read is then taken exactly, the tall bars left out");
    }

    return fails;
}

} // namespace selftest
} // namespace stitch
} // namespace privateshot
