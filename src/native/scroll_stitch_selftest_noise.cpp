// The frames of the scroll stitcher's self-test that carry what is no page
// content: a video beside the text, a scrollbar thumb, a caret, a panel that
// stays put, a button floating in a corner. None of it may move a seam.
// Run by RunScrollStitchSelfTest().

#include "scroll_stitch_selftest_parts.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <vector>

namespace privateshot {
namespace stitch {
namespace selftest {

int RunNoiseChecks() {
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

    {
        // Text in two slices and, over four lines of it, a video in two others:
        // those rows have as many slices for the true step as against it.
        ScrollStitcher s(w, h);
        auto beside_frame = [&](int off, uint32_t tick) {
            std::vector<uint8_t> f = WhitePage(w, h);
            for (int y = 0; y < h; ++y) {
                if (y % kLineH >= 14) continue;
                for (int x = 10; x < 70; ++x) {
                    if (Dark(static_cast<uint32_t>(x), static_cast<uint32_t>(off + y))) Put(f, w, x, y, 30, 30, 30);
                }
                if (y < 20 || y >= 94) continue;
                for (int x = 160; x < 240; ++x) {
                    const uint32_t v =
                        Mix(static_cast<uint32_t>(x) * 7919U + static_cast<uint32_t>(y) * 104729U + tick);
                    Put(f, w, x, y, static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 8),
                        static_cast<uint8_t>(v));
                }
            }
            return f;
        };
        s.TakeFrame(beside_frame(0, 0));
        std::vector<uint8_t> expect = Rows(beside_frame(0, 0), w, 0, h);
        AddRows(expect, beside_frame(100, 1), 100, 100);
        check(IsStep(s.TakeFrame(beside_frame(100, 1)), FrameStep::Advanced, 100) && s.rows() == 300 &&
                  s.strip() == expect,
              "text beside a video is measured by the rows that speak for the step, not by the rows the two split "
              "evenly");
    }

    {
        ScrollStitcher s(w, h);
        auto thumb_frame = [&](int off) {
            std::vector<uint8_t> f = page(off, h);
            for (int y = 10 + off / 8; y < 30 + off / 8; ++y) {
                for (int x = w - 6; x < w; ++x) Put(f, w, x, y, 90, 90, 90);
            }
            return f;
        };
        std::vector<uint8_t> expect = thumb_frame(0);
        bool steps_ok = s.TakeFrame(thumb_frame(0)).step == FrameStep::Unchanged;
        for (int off = 100; off <= 400; off += 100) {
            steps_ok = steps_ok && s.TakeFrame(thumb_frame(off)).step == FrameStep::Advanced;
            AddRows(expect, thumb_frame(off), 100, 100);
        }
        check(steps_ok && s.rows() == 600 && s.strip() == expect,
              "a scrollbar thumb moving at the right edge does not move the seam");
    }

    {
        ScrollStitcher s(w, h);
        s.TakeFrame(frame(100));
        std::vector<uint8_t> caret = frame(100);
        for (int y = 40; y < 54; ++y) {
            Put(caret, w, 20, y, 10, 10, 10);
            Put(caret, w, 21, y, 10, 10, 10);
        }
        check(s.TakeFrame(caret).step == FrameStep::Unchanged && s.rows() == h,
              "a caret blinking in the text is not a scroll step");
        check(s.TakeFrame(WhitePage(w, h)).step == FrameStep::Unchanged && s.rows() == h,
              "an empty frame claims nothing: no step, no loss");
        check(IsStep(s.TakeFrame(frame(250)), FrameStep::Advanced, 150) && s.rows() == 350 &&
                  s.strip() == page(100, 350),
              "text that comes back over the end of the strip is matched again");
        std::vector<uint8_t> anim = frame(250);
        for (int y = 80; y < 120; ++y) {
            for (int x = 100; x < 140; ++x) {
                const uint32_t v = Mix(static_cast<uint32_t>(x) * 7919U + static_cast<uint32_t>(y) * 104729U);
                Put(anim, w, x, y, static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 8),
                    static_cast<uint8_t>(v));
            }
        }
        check(s.TakeFrame(anim).step == FrameStep::Still && s.rows() == 350,
              "something moving on a page that stands still is still, not a scroll step");
    }

    {
        ScrollStitcher s(w, h);
        auto side_frame = [&](int off) {
            std::vector<uint8_t> f = page(off, h);
            for (int y = 0; y < h; ++y) {
                for (int x = w - 80; x < w; ++x) {
                    const uint8_t v = Dark(static_cast<uint32_t>(x) + 500U, static_cast<uint32_t>(y) + 500U) ? 60 : 200;
                    Put(f, w, x, y, v, v, v);
                }
            }
            return f;
        };
        std::vector<uint8_t> expect = side_frame(0);
        bool steps_ok = s.TakeFrame(side_frame(0)).step == FrameStep::Unchanged;
        for (int off = 100; off <= 300; off += 100) {
            steps_ok = steps_ok && s.TakeFrame(side_frame(off)).step == FrameStep::Advanced;
            AddRows(expect, side_frame(off), 100, 100);
        }
        check(steps_ok && s.rows() == 500 && s.strip() == expect,
              "a fixed side panel on a quarter of the area does not move the seam");
    }

    {
        ScrollStitcher s(w, h);
        // A button that floats over the corner of the page and stays there.
        auto corner_frame = [&](int off) {
            std::vector<uint8_t> f = page(off, h);
            for (int y = 160; y < h; ++y) {
                for (int x = 260; x < w; ++x) {
                    if (Dark(static_cast<uint32_t>(x) + 9000U, static_cast<uint32_t>(y) + 7000U)) {
                        Put(f, w, x, y, 60, 120, 200);
                    }
                }
            }
            return f;
        };
        std::vector<uint8_t> expect = corner_frame(0);
        bool steps_ok = s.TakeFrame(corner_frame(0)).step == FrameStep::Unchanged;
        for (int off = 100; off <= 300; off += 100) {
            steps_ok = steps_ok && s.TakeFrame(corner_frame(off)).step == FrameStep::Advanced;
            AddRows(expect, corner_frame(off), 100, 100);
        }
        check(steps_ok && s.rows() == 500 && s.strip() == expect,
              "a button floating in the corner of the page is no bar: no row is cut from the strip");
    }

    {
        ScrollStitcher s(w, h);
        // A dark bar of 40 rows, its content starting 10 rows down.
        const int header = 40;
        auto pad_frame = [&](int off) {
            std::vector<uint8_t> f = WhitePage(w, h);
            for (int y = 0; y < header; ++y) {
                for (int x = 0; x < w; ++x) {
                    if (y < 10) {
                        Put(f, w, x, y, 40, 40, 40);
                    } else if (Dark(static_cast<uint32_t>(x) + 9000U, static_cast<uint32_t>(y) + 7000U)) {
                        Put(f, w, x, y, 20, 20, 20);
                    } else {
                        Put(f, w, x, y, 70, 70, 70);
                    }
                }
            }
            const std::vector<uint8_t> content = page(off, h - header);
            std::copy(content.begin(), content.end(), f.begin() + static_cast<std::ptrdiff_t>(Bytes(w, header)));
            return f;
        };
        std::vector<uint8_t> expect = pad_frame(0);
        bool steps_ok = s.TakeFrame(pad_frame(0)).step == FrameStep::Unchanged;
        for (int off = 80; off <= 240; off += 80) {
            steps_ok = steps_ok && s.TakeFrame(pad_frame(off)).step == FrameStep::Advanced;
            AddRows(expect, pad_frame(off), h - 80, 80);
        }
        check(steps_ok && s.rows() == h + 240 && s.strip() == expect,
              "a dark bar with flat padding over its content is a header: kept once, never in a seam");
    }

    return fails;
}

} // namespace selftest
} // namespace stitch
} // namespace privateshot
