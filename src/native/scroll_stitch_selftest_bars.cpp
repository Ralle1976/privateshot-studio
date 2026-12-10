// Self-test of the scroll stitcher: the bars that do not stand still while
// the page scrolls. A bar that changes in the very pair of frames that took
// the step is not seen by that pair, and one that went away looks the same as
// one that changed until the next frame says which it was.

#include "scroll_stitch_selftest_parts.h"

#include <cstdint>
#include <iostream>
#include <vector>

namespace privateshot {
namespace stitch {
namespace selftest {
namespace {

// A frame of the page with a bar of `bar` rows at its top or its bottom,
// drawn anew for every `tick`: a spinner or a status line in a fixed bar.
// `bar` 0 leaves the page's own rows there.
std::vector<uint8_t> BarFrame(const std::vector<uint8_t>& page, int off, int bar, uint32_t tick, bool top) {
    std::vector<uint8_t> f = Rows(page, kDocW, off, kFrameH);
    for (int y = 0; y < bar; ++y) {
        const int row = top ? y : kFrameH - 1 - y;
        for (int x = 0; x < kDocW; ++x) {
            const bool ink = (Mix(static_cast<uint32_t>(x) + tick * 977U + static_cast<uint32_t>(row) * 31U) >> 24) < 60;
            Put(f, kDocW, x, row, ink ? 250 : 70, ink ? 250 : 70, ink ? 250 : 70);
        }
    }
    return f;
}

} // namespace

int RunBarChecks() {
    int fails = 0;
    auto check = [&fails](bool ok, const char* what) {
        std::cout << (ok ? "[OK]   " : "[FAIL] ") << what << "\n";
        if (!ok) ++fails;
    };
    const std::vector<uint8_t> doc = TextPage(2400, false);
    auto foot = [&](int off, uint32_t tick) { return BarFrame(doc, off, 40, tick, false); };
    auto head = [&](int off, uint32_t tick) { return BarFrame(doc, off, 40, tick, true); };
    auto plain = [&](int off) { return BarFrame(doc, off, 0, 0, false); };
    const auto rows_of = [&](const std::vector<uint8_t>& img) { return static_cast<int>(img.size() / Bytes(kDocW, 1)); };
    // What the strip is with a footer, and with a header: the page's rows, and
    // the first frame's header once at the top. The page's first 40 rows lie
    // under that header and never reach the strip.
    const auto with_footer = [&](int off) { return Rows(doc, kDocW, 0, off + kFrameH - 40); };
    const auto with_header = [&](int off) {
        std::vector<uint8_t> want = Rows(head(0, 0), kDocW, 0, 40);
        AddRows(want, doc, 40, off + kFrameH - 40);
        return want;
    };

    // Three quiet steps of 80 first: the stitcher has seen the bar by then.
    const auto up_to_speed = [&](ScrollStitcher& s, bool top) {
        bool ok = s.TakeFrame(top ? head(0, 0) : foot(0, 0)).step == FrameStep::Unchanged;
        for (int off = 80; off <= 240; off += 80) {
            ok = ok && IsStep(s.TakeFrame(top ? head(off, 0) : foot(off, 0)), FrameStep::Advanced, 80);
        }
        return ok;
    };

    {
        ScrollStitcher s(kDocW, kFrameH);
        bool ok = up_to_speed(s, false);
        // The footer changes in the pair that takes the step, then stands still.
        ok = ok && IsStep(s.TakeFrame(foot(320, 1)), FrameStep::Advanced, 80);
        ok = ok && IsStep(s.TakeFrame(foot(400, 1)), FrameStep::Advanced, 80);
        check(ok && s.strip() == with_footer(400), "a footer that changes while the page scrolls is left out from the next step on");
    }
    {
        ScrollStitcher s(kDocW, kFrameH);
        bool ok = up_to_speed(s, false);
        for (int i = 1; i <= 4; ++i) {
            ok = ok && IsStep(s.TakeFrame(foot(240 + 80 * i, static_cast<uint32_t>(i))), FrameStep::Advanced, 80);
        }
        check(ok && s.DetachStrip() == with_footer(560),
              "a footer that changes with every step is left out of every seam; each step of 80 is measured");
    }
    {
        ScrollStitcher s(kDocW, kFrameH);
        bool ok = up_to_speed(s, false);
        for (int i = 1; i <= 6; ++i) {
            ok = ok && IsStep(s.TakeFrame(foot(240 + 20 * i, static_cast<uint32_t>(i))), FrameStep::Advanced, 20);
        }
        check(ok && s.DetachStrip() == with_footer(360),
              "a footer that changes with every small step: each step of 20 is measured, no seam is off");
    }
    {
        ScrollStitcher s(kDocW, kFrameH);
        bool ok = up_to_speed(s, false);
        ok = ok && s.rows() == rows_of(with_footer(240));
        for (int i = 1; i <= 3; ++i) {
            ok = ok && IsStep(s.TakeFrame(foot(240 + 80 * i, static_cast<uint32_t>(i))), FrameStep::Advanced, 80);
            // The footer's rows the step could not see are not counted.
            ok = ok && s.rows() == rows_of(with_footer(240 + 80 * i));
        }
        // The footer stands still: what was in doubt is the bar's, and the count goes on from it.
        ok = ok && IsStep(s.TakeFrame(foot(560, 3)), FrameStep::Advanced, 80) && s.rows() == rows_of(with_footer(560));
        check(ok, "the rows a step took from a changed footer are not counted until a step settles them");
    }
    {
        ScrollStitcher s(kDocW, kFrameH);
        bool ok = up_to_speed(s, false);
        for (int off = 320; off <= 480; off += 80) {
            ok = ok && IsStep(s.TakeFrame(plain(off)), FrameStep::Advanced, 80);
        }
        check(ok && s.strip() == Rows(doc, kDocW, 0, 480 + kFrameH),
              "a footer that goes away while the page scrolls gives its rows to the strip: no gap");
    }
    {
        ScrollStitcher s(kDocW, kFrameH);
        bool ok = up_to_speed(s, true);
        for (int i = 1; i <= 4; ++i) {
            ok = ok && IsStep(s.TakeFrame(head(240 + 80 * i, static_cast<uint32_t>(i))), FrameStep::Advanced, 80);
        }
        check(ok && s.strip() == with_header(560),
              "a header that changes with every step is kept once, never in a seam; each step is measured");
    }
    {
        ScrollStitcher s(kDocW, kFrameH);
        bool ok = up_to_speed(s, true);
        std::vector<uint8_t> want = Rows(head(0, 0), kDocW, 0, 40);
        for (int off = 320; off <= 480; off += 80) {
            ok = ok && IsStep(s.TakeFrame(plain(off)), FrameStep::Advanced, 80);
        }
        AddRows(want, doc, 40, 480 + kFrameH - 40);
        check(ok && s.strip() == want, "a header that goes away while the page scrolls gives its rows to the strip: no gap");
    }
    {
        ScrollStitcher s(kDocW, kFrameH);
        bool ok = s.TakeFrame(plain(0)).step == FrameStep::Unchanged;
        for (int off = 20; off <= 60; off += 20) {
            ok = ok && IsStep(s.TakeFrame(plain(off)), FrameStep::Advanced, 20);
        }
        // The header comes back over rows the strip already has. The pair that
        // brings it cannot tell it from content scrolled in at the top: its
        // rows in the overlap speak against the step, and it may be lost. The
        // steps after it are measured from the strip's end, and they make the
        // strip whole; the header itself never gets into it.
        const FrameMatch back = s.TakeFrame(head(80, 0));
        int off = 60 + (back.step == FrameStep::Advanced ? back.shift : 0);
        for (int shown = 100; shown <= 140; shown += 20) {
            const FrameMatch step = s.TakeFrame(head(shown, 0));
            ok = ok && step.step == FrameStep::Advanced;
            off += step.shift;
        }
        check(ok && off == 140 && s.strip() == Rows(doc, kDocW, 0, 140 + kFrameH),
              "a header that comes back while the page scrolls is in no seam");
    }
    {
        ScrollStitcher s(kDocW, kFrameH);
        bool ok = up_to_speed(s, false) && IsStep(s.TakeFrame(foot(320, 1)), FrameStep::Advanced, 80);
        check(ok && s.DetachStrip() == with_footer(320),
              "ending the capture right after the footer changed hands over no row of the footer");
    }
    {
        ScrollStitcher s(kDocW, kFrameH);
        bool ok = up_to_speed(s, true) && IsStep(s.TakeFrame(head(320, 1)), FrameStep::Advanced, 80);
        check(ok && s.DetachStrip() == with_header(320),
              "ending the capture right after the header changed hands over no row of the header");
    }
    return fails;
}

} // namespace selftest
} // namespace stitch
} // namespace privateshot
