// Stitching of a scrolling area into one tall image, in RAM only.
//
// The session captures the same screen area again and again while the user
// scrolls. Each frame is compared with the end of the strip collected so far:
// when the top of a frame shows what the strip ends with, the frame has moved
// up by that many rows and its new bottom rows are appended. Nothing here
// touches a file, and the strip buffer is zeroized when the stitcher is done
// with it.
#ifndef PRIVATESHOT_SCROLL_STITCH_H
#define PRIVATESHOT_SCROLL_STITCH_H

#include <cstdint>
#include <vector>

namespace privateshot {
namespace stitch {

// Share of a frame that must still show the end of the strip after a scroll
// step. A faster step loses the connection and the user has to scroll back.
constexpr int kMinOverlapPercent = 25;
// Largest strip, in rows and in pixels; whichever is reached first ends it.
// Both are the largest image the editor accepts.
constexpr int kMaxStripRows = 12000;
constexpr uint64_t kMaxStripPixels = 64000000ULL;
// Smallest side of an area the stitcher accepts.
constexpr int kMinAreaPx = 40;
// Column slices of a pixel row that must have changed, and carry something,
// before the row says anything about where the page moved or stands.
constexpr int kMinRowSlices = 2;
// Rows that must agree before a step is taken for real, or a page is read as
// standing where the strip ends.
constexpr int kMinMatchedRows = 6;

enum class FrameStep {
    Unchanged,  // too little moved to read a step: a blink, a near-empty frame
    Still,      // the page stands where the strip ends; something on it changed, nothing scrolled
    Advanced,   // the content moved up; the new rows are on the strip
    Behind,     // the frame shows content the strip already has, from further up
    Lost,       // the frame has no connection to the strip any more
};

struct FrameMatch {
    FrameStep step = FrameStep::Unchanged;
    // Rows the content moved up (Advanced) or back down (Behind); 0 otherwise.
    // Fixed bars on the frame are not part of the count.
    int shift = 0;
};

// Which bars a step shows to be gone (ScrollStitcher::ShowsBarsGone).
struct BarsGone {
    bool top = false;
    bool bottom = false;
};

// Largest shift a frame of `height` rows can have gone and still be measured.
int MaxShift(int height);

// Rows a strip of `width` may have at most.
int StripRowLimit(int width);

// Per pixel row: a hash per column slice (defined in scroll_stitch_rows.h).
struct RowSig;

class ScrollStitcher {
public:
    ScrollStitcher(int width, int height);
    ~ScrollStitcher();
    ScrollStitcher(const ScrollStitcher&) = delete;
    ScrollStitcher& operator=(const ScrollStitcher&) = delete;

    // False for an area below kMinAreaPx on either side: too little to compare.
    bool accepted() const { return row_limit_ > 0; }

    // `frame` is top-down BGRA with width * height * 4 bytes. The first frame
    // starts the strip. A frame of another size is refused as Lost. A frame
    // that shows nothing beyond the strip's last row never changes the strip.
    FrameMatch TakeFrame(const std::vector<uint8_t>& frame);

    int width() const { return width_; }
    int height() const { return height_; }
    // Rows of the strip that are not in doubt (see strip()).
    int rows() const { return static_cast<int>(doubt_from_); }
    bool started() const { return rows_ > 0; }
    bool full() const { return doubt_from_ >= static_cast<size_t>(row_limit_); }

    // The strip so far: `rows()` rows of `width()` pixels, top-down BGRA. It
    // may hold rows past `rows()`: rows a step took from where a bar is
    // remembered, by a pair of frames that could not see the bar. They are in
    // doubt until a step shows the bar gone, and they are not handed over.
    const std::vector<uint8_t>& strip() const { return strip_; }

    // Hands the strip over (no copy) without the rows in doubt; the stitcher
    // starts over empty.
    std::vector<uint8_t> DetachStrip();

    // Zeroizes the strip; the stitcher starts over empty.
    void Clear();

private:
    // Reads the signed frame against the strip (scroll_stitch_read.cpp): beyond
    // its end, on its end, further up, or nowhere. `rest` is the strip row the
    // frame's first row lies on while the page stands where the strip ends.
    // The bars are read over: the frame's first `header` and last `footer`
    // rows, and the strip's rows that came from there. The strip is left as it
    // is.
    FrameMatch ReadFrame(int rest, int header, int footer) const;
    // Counts frame rows that speak for (`matched`) and against (`mismatched`)
    // the frame lying over the strip, its first row on strip row `window_base`.
    // The frame's first `header` and last `footer` rows are left out, and so
    // are the strip's rows that came from there.
    void ScoreShift(
        const RowSig* frame, int window_base, int header, int footer, int& matched, int& mismatched
    ) const;
    // True when the frame lies on the strip with its first row on strip row
    // `base`, and nothing moved on the page: row for row, the rows that carry
    // ink are the strip's rows there, and they are not fewer than the rows
    // that moved.
    bool StandsAt(int base) const;
    // The frame lies on the strip with its first row on strip row `base`, and
    // this pair of frames reads `header` and `footer` rows of a bar that the
    // step before read more of. True for a bar whose rows the frame shows to
    // be the page's: it went. The strip is left as it is.
    BarsGone ShowsBarsGone(int base, int header, int footer) const;
    // Puts frame rows [start, end) at the end of the strip.
    void Append(const std::vector<uint8_t>& frame, int start, int end);
    // Removes rows at the end of the strip that lie where a bar is remembered:
    // the first frame's footer, and the rows in doubt.
    void DropFooterRows();

    int width_;
    int height_;
    int row_limit_ = 0;
    int rows_ = 0;
    // Rows of the area that stay on screen while it scrolls (a sticky header,
    // a status bar). They are kept once, at the top of the strip, or not at
    // all. From the first step on they are what the last step left: a pair
    // that reads more of a bar saw it, and its reading counts. One that reads
    // less did not see it (the bar changed in that pair), and what is
    // remembered stands until a step shows the bar gone. While the page stands
    // still, all that does not change would pass for a bar, so the bars are
    // never read from a pair at rest. Until the first step they are the last
    // pair's reading.
    int header_ = 0;
    int footer_ = 0;
    bool stepped_ = false;  // the strip has taken a step
    size_t doubt_from_ = 0;  // strip row the rows in doubt start at; rows_ when there are none
    std::vector<uint8_t> strip_;
    std::vector<RowSig> sigs_;        // one per strip row
    std::vector<uint16_t> pos_;       // frame row each strip row came from
    std::vector<RowSig> frame_sigs_;  // the frame being taken
    std::vector<RowSig> prev_sigs_;   // the frame before it
    std::vector<uint8_t> static_;     // per frame row and slice: unchanged since the frame before
    std::vector<int> live_rows_;      // frame rows whose change carries evidence
};

// Native self-test, in parts: scroll_stitch_selftest.cpp takes the steps,
// scroll_stitch_selftest_rest.cpp the frames that take the strip nowhere,
// scroll_stitch_selftest_noise.cpp the frames that carry what is no page
// content, scroll_stitch_selftest_bars.cpp the bars that change, go away and
// come back while the page scrolls. Returns 0 when all checks pass.
int RunScrollStitchSelfTest();

} // namespace stitch
} // namespace privateshot

#endif // PRIVATESHOT_SCROLL_STITCH_H
