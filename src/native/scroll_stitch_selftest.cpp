// Self-test of the scroll stitcher, run by `PrivateShot.exe --test-scroll-capture`.
//
// Everything here is synthetic and deterministic: pages of text-like lines in
// which no two pixel rows are alike, so a strip can only come out right when
// every seam sits exactly.

#include "scroll_stitch.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <vector>

namespace privateshot {
namespace stitch {
namespace {

constexpr int kDocW = 320;
constexpr int kFrameH = 200;
constexpr int kLineH = 20;

uint32_t Mix(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

// Where a line of text has its ink.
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

// A page of text: per line 14 rows of ink with a length of their own, then
// 6 blank rows. `sparse` keeps one line in ten.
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

// Dense noise in which no two rows are alike; `period` > 0 repeats them.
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

// A table whose cells are 72 rows tall with 12 rows of text and three rules
// running through every row: each empty row agrees with every other one.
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

// Rows [from, from + count) of a page, as a frame of their own.
std::vector<uint8_t> Rows(const std::vector<uint8_t>& img, int w, int from, int count) {
    const auto first = static_cast<std::ptrdiff_t>(Bytes(w, from));
    return std::vector<uint8_t>(
        img.begin() + first, img.begin() + first + static_cast<std::ptrdiff_t>(Bytes(w, count))
    );
}

// Puts rows [first, first + count) of `from` at the end of `to`.
void AddRows(std::vector<uint8_t>& to, const std::vector<uint8_t>& from, int first, int count) {
    const auto a = static_cast<std::ptrdiff_t>(Bytes(kDocW, first));
    to.insert(
        to.end(), from.begin() + a, from.begin() + a + static_cast<std::ptrdiff_t>(Bytes(kDocW, count))
    );
}

// The last `count` rows of a frame.
std::vector<uint8_t> Tail(const std::vector<uint8_t>& frame, int count) {
    const auto n = static_cast<std::ptrdiff_t>(Bytes(kDocW, count));
    return std::vector<uint8_t>(frame.end() - n, frame.end());
}

} // namespace

int RunScrollStitchSelfTest() {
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
    auto is = [](const FrameMatch& m, FrameStep step, int shift) { return m.step == step && m.shift == shift; };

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
        check(is(s.TakeFrame(frame(100)), FrameStep::Advanced, 100) && s.rows() == 300 && s.strip() == page(0, 300),
              "a step of 100 rows is measured exactly; the strip stays pixel-exact");
        int off = 100;
        bool steps_ok = true;
        for (int step : {97, 60, 150, 3, 1}) {
            steps_ok = steps_ok && is(s.TakeFrame(frame(off + step)), FrameStep::Advanced, step);
            off += step;
        }
        check(steps_ok && s.rows() == off + h && s.strip() == page(0, off + h),
              "steps of 97, 60, 150, 3 and 1 rows are each measured exactly");
        check(s.TakeFrame(std::vector<uint8_t>(10)).step == FrameStep::Lost && s.strip() == page(0, off + h),
              "a frame of another size is refused as lost; the strip is not touched");
        check(s.TakeFrame(frame(off + 151)).step == FrameStep::Lost && s.strip() == page(0, off + h),
              "a step of 151 rows is beyond the smallest overlap: lost, the strip untouched");
        check(is(s.TakeFrame(frame(off + 150)), FrameStep::Advanced, 150) && s.strip() == page(0, off + 150 + h),
              "scrolling back into reach resumes without a gap");
        off += 150;
        check(is(s.TakeFrame(frame(off - 61)), FrameStep::Behind, 61) && s.strip() == page(0, off + h),
              "a frame scrolled back 61 rows shows content the strip already has");
        check(is(s.TakeFrame(frame(0)), FrameStep::Behind, off) && s.strip() == page(0, off + h),
              "a frame from further up than a frame is tall is still recognised as behind");
        check(s.TakeFrame(frame(off)).step == FrameStep::Unchanged && s.strip() == page(0, off + h),
              "the frame that sits exactly at the end of the strip is unchanged, not behind");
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
        check(is(s.TakeFrame(frame(250)), FrameStep::Advanced, 150) && s.rows() == 350 && s.strip() == page(100, 350),
              "text that comes back over the end of the strip is matched again");
        std::vector<uint8_t> anim = frame(250);
        for (int y = 80; y < 120; ++y) {
            for (int x = 100; x < 140; ++x) {
                const uint32_t v = Mix(static_cast<uint32_t>(x) * 7919U + static_cast<uint32_t>(y) * 104729U);
                Put(anim, w, x, y, static_cast<uint8_t>(v >> 16), static_cast<uint8_t>(v >> 8),
                    static_cast<uint8_t>(v));
            }
        }
        check(s.TakeFrame(anim).step == FrameStep::Unchanged && s.rows() == 350,
              "something moving on a page that stands still is not a scroll step either");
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
        check(is(s.TakeFrame(Rows(repeat, w, 125, h)), FrameStep::Advanced, 25) &&
                  s.strip() == Rows(repeat, w, 0, 225),
              "rows that repeat every 50 take the smallest shift that fits; the strip is still seamless");
    }
    {
        const std::vector<uint8_t> table = RuledPage(1200);
        ScrollStitcher s(w, h);
        s.TakeFrame(Rows(table, w, 0, h));
        check(is(s.TakeFrame(Rows(table, w, 144, h)), FrameStep::Advanced, 144) && s.strip() == Rows(table, w, 0, 344),
              "a table with tall ruled cells is stitched at the true step, not at a multiple of its row pitch");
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
    {
        ScrollStitcher s(w, h);
        s.TakeFrame(frame(0));
        bool steps_ok = true;
        for (int off = 1; off <= 30; ++off) steps_ok = steps_ok && is(s.TakeFrame(frame(off)), FrameStep::Advanced, 1);
        check(steps_ok && s.rows() == 230 && s.strip() == page(0, 230),
              "30 single-row steps are each measured exactly");
    }
    {
        const std::vector<uint8_t> sparse = TextPage(1200, true);
        ScrollStitcher s(w, h);
        s.TakeFrame(Rows(sparse, w, 0, h));
        check(is(s.TakeFrame(Rows(sparse, w, 60, h)), FrameStep::Advanced, 60) && s.strip() == Rows(sparse, w, 0, 260),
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

    std::cout << (fails == 0 ? "scroll_stitch self-test: all checks passed\n" : "scroll_stitch self-test: FAILURES\n");
    return fails == 0 ? 0 : 1;
}

} // namespace stitch
} // namespace privateshot
