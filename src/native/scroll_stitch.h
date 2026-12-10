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

enum class FrameStep {
    Unchanged,  // nothing to add: the frame is as before, or the change carries no scroll
    Advanced,   // the content moved up; the new rows are on the strip
    Behind,     // the frame shows content the strip already has, from further up
    Lost,       // the frame has no connection to the strip any more
};

struct FrameMatch {
    FrameStep step = FrameStep::Unchanged;
    // Rows the content moved up (Advanced) or back down (Behind); 0 otherwise.
    int shift = 0;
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
    // starts the strip. A frame of another size is refused as Lost.
    FrameMatch TakeFrame(const std::vector<uint8_t>& frame);

    int width() const { return width_; }
    int height() const { return height_; }
    int rows() const { return rows_; }
    bool started() const { return rows_ > 0; }
    bool full() const { return rows_ >= row_limit_; }

    // The strip so far: `rows()` rows of `width()` pixels, top-down BGRA.
    const std::vector<uint8_t>& strip() const { return strip_; }

    // Hands the strip over unchanged (no copy); the stitcher starts over empty.
    std::vector<uint8_t> DetachStrip();

    // Zeroizes the strip; the stitcher starts over empty.
    void Clear();

private:
    // Counts frame rows that speak for (`matched`) and against (`mismatched`)
    // the frame lying over the strip, its first row on strip row `window_base`.
    void ScoreShift(const RowSig* frame, int window_base, int& matched, int& mismatched) const;
    // Puts frame rows [start, end) at the end of the strip.
    void Append(const std::vector<uint8_t>& frame, int start, int end);
    // Removes rows at the end of the strip that turned out to be a fixed bar.
    void DropFooterRows();

    int width_;
    int height_;
    int row_limit_ = 0;
    int rows_ = 0;
    // Rows of the area that stay on screen while it scrolls (a sticky header,
    // a status bar). They are kept once, at the top of the strip, or not at all.
    int header_ = 0;
    int footer_ = 0;
    std::vector<uint8_t> strip_;
    std::vector<RowSig> sigs_;        // one per strip row
    std::vector<uint16_t> pos_;       // frame row each strip row came from
    std::vector<RowSig> frame_sigs_;  // the frame being taken
    std::vector<RowSig> prev_sigs_;   // the frame before it
    std::vector<uint8_t> static_;     // per frame row and slice: unchanged since the frame before
    std::vector<int> live_rows_;      // frame rows whose change carries evidence
};

// Native self-test (lives in scroll_stitch_selftest.cpp). Returns 0 when all
// checks pass.
int RunScrollStitchSelfTest();

} // namespace stitch
} // namespace privateshot

#endif // PRIVATESHOT_SCROLL_STITCH_H
