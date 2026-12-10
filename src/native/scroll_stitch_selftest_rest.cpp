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

    {
        // A block that stands still in the middle of the page (a banner, a
        // player's controls) agrees with the strip wherever the page stands.
        // A page gone on too far to read is lost all the same: read as
        // standing still, nothing would tell to scroll back.
        ScrollStitcher s(w, h);
        auto pinned_frame = [&](int off) {
            std::vector<uint8_t> f = page(off, h);
            for (int y = 90; y < 114; ++y) {
                for (int x = 0; x < w; ++x) {
                    const uint8_t v = Dark(static_cast<uint32_t>(x), static_cast<uint32_t>(y) + 7000U) ? 20 : 70;
                    Put(f, w, x, y, v, v, v);
                }
            }
            return f;
        };
        s.TakeFrame(pinned_frame(0));
        const std::vector<uint8_t> first = s.strip();
        check(s.TakeFrame(pinned_frame(400)).step == FrameStep::Lost && s.rows() == h && s.strip() == first,
              "a block that stands still in the middle of the page does not pass a page gone on too far to read "
              "for one at rest");
        std::vector<uint8_t> expect = first;
        AddRows(expect, pinned_frame(150), h - 150, 150);
        check(IsStep(s.TakeFrame(pinned_frame(150)), FrameStep::Advanced, 150) && s.rows() == 350 &&
                  s.strip() == expect,
              "scrolled back into reach from there, the step is taken exactly under a block that stands still");
    }

    {
        // The price of that, on a page at rest whose lower half is a video:
        // its text rows stand where the strip ends, but more rows moved than
        // stayed, and nothing on the frame lies on the strip as far as can be
        // told. The frame is lost, and the strip keeps every row.
        ScrollStitcher s(w, h);
        auto half_frame = [&](int off, uint32_t tick) {
            std::vector<uint8_t> f = page(off, h);
            for (int y = 100; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    const uint32_t v =
                        Mix(static_cast<uint32_t>(x) * 7919U + static_cast<uint32_t>(y) * 104729U + tick);
                    Put(f, w, x, y, static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 8),
                        static_cast<uint8_t>(v));
                }
            }
            return f;
        };
        s.TakeFrame(half_frame(0, 0));
        const std::vector<uint8_t> first = s.strip();
        check(s.TakeFrame(half_frame(0, 1)).step == FrameStep::Lost && s.rows() == h && s.strip() == first,
              "a page at rest whose lower half is a video is lost, not still: what moved outweighs what stayed");

        // The other way round: a block of equal rows (a banded banner) that
        // changes over the lower part of a resting page is one row of evidence
        // against the rows that stayed. The page is still.
        auto banded_frame = [&](uint32_t tint) {
            std::vector<uint8_t> f = page(0, h);
            if (tint > 0) {
                for (int y = 60; y < h; ++y) {
                    for (int x = 0; x < w; ++x) {
                        const uint8_t v = Dark(static_cast<uint32_t>(x), tint) ? 20 : 70;
                        Put(f, w, x, y, v, v, v);
                    }
                }
            }
            return f;
        };
        ScrollStitcher t(w, h);
        t.TakeFrame(banded_frame(0));
        const std::vector<uint8_t> plain = t.strip();
        check(t.TakeFrame(banded_frame(1)).step == FrameStep::Still &&
                  t.TakeFrame(banded_frame(2)).step == FrameStep::Still &&
                  t.TakeFrame(banded_frame(0)).step == FrameStep::Still && t.rows() == h && t.strip() == plain,
              "a block of equal rows that changes over a resting page is one row against it: the page is still");
    }

    {
        // The empty rows of a table with tall cells are all alike and agree
        // with the strip wherever the page stands. Gone on too far to read,
        // the page is lost all the same: a run of equal rows is one row of
        // evidence.
        ScrollStitcher s(w, h);
        const std::vector<uint8_t> table = RuledPage(1200);
        s.TakeFrame(Rows(table, w, 0, h));
        check(s.TakeFrame(Rows(table, w, 300, h)).step == FrameStep::Lost && s.rows() == h &&
                  s.strip() == Rows(table, w, 0, h),
              "a page of tall ruled cells gone on too far to read is lost: its empty rows do not pass for a page "
              "at rest");
    }

    return fails;
}

} // namespace selftest
} // namespace stitch
} // namespace privateshot
