// The parts of the scroll stitcher's self-test and the synthetic pages they
// cut their frames from. Internal to the self-test: RunScrollStitchSelfTest()
// calls the parts, nothing else does.
#ifndef PRIVATESHOT_SCROLL_STITCH_SELFTEST_PARTS_H
#define PRIVATESHOT_SCROLL_STITCH_SELFTEST_PARTS_H

#include "scroll_stitch.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace privateshot {
namespace stitch {
namespace selftest {

// Width of every page; the frames cut from it are kFrameH rows tall.
constexpr int kDocW = 320;
constexpr int kFrameH = 200;
// Rows per line of text: 14 with ink, 6 blank.
constexpr int kLineH = 20;

uint32_t Mix(uint32_t x);
// Where a line of text has its ink.
bool Dark(uint32_t x, uint32_t y);
size_t Bytes(int w, int rows);
void Put(std::vector<uint8_t>& img, int w, int x, int y, uint8_t b, uint8_t g, uint8_t r);
std::vector<uint8_t> WhitePage(int w, int rows);
// A page of text: per line 14 rows of ink with a length of their own, then
// 6 blank rows. `sparse` keeps one line in ten.
std::vector<uint8_t> TextPage(int rows, bool sparse);
// Dense noise in which no two rows are alike; `period` > 0 repeats them.
std::vector<uint8_t> NoisePage(int w, int rows, int period);
// A table whose cells are 72 rows tall with 12 rows of text and three rules
// running through every row: each empty row agrees with every other one.
std::vector<uint8_t> RuledPage(int rows);
// Rows [from, from + count) of a page, as a frame of their own.
std::vector<uint8_t> Rows(const std::vector<uint8_t>& img, int w, int from, int count);
// Puts rows [first, first + count) of `from` at the end of `to`.
void AddRows(std::vector<uint8_t>& to, const std::vector<uint8_t>& from, int first, int count);
// True when the frame was read as `step`, by `shift` rows.
bool IsStep(const FrameMatch& match, FrameStep step, int shift);

// The frames that take the strip nowhere: the page at rest with something
// changing on it, and scrolled back a little. Returns the failed checks.
int RunRestChecks();
// The frames that carry what is no page content: a video beside the text, a
// scrollbar thumb, a caret, a panel that stays put. Returns the failed checks.
int RunNoiseChecks();
// The bars that change, go away and come back while the page scrolls. Returns
// the failed checks.
int RunBarChecks();

} // namespace selftest
} // namespace stitch
} // namespace privateshot

#endif // PRIVATESHOT_SCROLL_STITCH_SELFTEST_PARTS_H
