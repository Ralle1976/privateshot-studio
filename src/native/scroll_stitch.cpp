// Stitching of a scrolling area into one tall image, in RAM only.
//
// Every pixel row is hashed per column slice, and a frame is placed by the
// shift at which most of its rows continue the end of the strip; where the
// frame lies is read in scroll_stitch_read.cpp. A slice that is flat, or
// unchanged since the frame before, carries no evidence: a scrollbar thumb, a
// caret or a fixed side panel cannot move the seam.

#include "scroll_stitch.h"

#include "privateshot_inference.h"
#include "scroll_stitch_rows.h"

#include <algorithm>

namespace privateshot {
namespace stitch {

int MaxShift(int height) {
    return height - std::max(1, height * kMinOverlapPercent / 100);
}

int StripRowLimit(int width) {
    if (width <= 0) return 0;
    return static_cast<int>(std::min<uint64_t>(kMaxStripRows, kMaxStripPixels / static_cast<uint64_t>(width)));
}

ScrollStitcher::ScrollStitcher(int width, int height) : width_(width), height_(height) {
    row_limit_ = (width >= kMinAreaPx && height >= kMinAreaPx) ? StripRowLimit(width) : 0;
    if (row_limit_ <= 0) return;
    // Reserved once for the largest strip: the buffer never has to grow, so
    // no screen pixels are ever left behind in a freed block.
    strip_.reserve(static_cast<size_t>(row_limit_) * static_cast<size_t>(width_) * 4);
    sigs_.reserve(static_cast<size_t>(row_limit_));
    pos_.reserve(static_cast<size_t>(row_limit_));
    frame_sigs_.resize(static_cast<size_t>(height_));
    prev_sigs_.resize(static_cast<size_t>(height_));
    static_.resize(static_cast<size_t>(height_) * kSlices);
    live_rows_.reserve(static_cast<size_t>(height_));
}

ScrollStitcher::~ScrollStitcher() {
    InferenceEngine::SecureZeroAndVerify(strip_);
}

FrameMatch ScrollStitcher::TakeFrame(const std::vector<uint8_t>& frame) {
    if (row_limit_ <= 0) return FrameMatch{FrameStep::Lost, 0};
    const size_t needed = static_cast<size_t>(width_) * static_cast<size_t>(height_) * 4;
    if (frame.size() < needed) return FrameMatch{FrameStep::Lost, 0};
    SignRows(frame.data(), width_, height_, frame_sigs_.data());
    if (rows_ == 0) {
        Append(frame, 0, height_);
        doubt_from_ = rows_;
        prev_sigs_ = frame_sigs_;
        return FrameMatch{FrameStep::Unchanged, 0};
    }

    // What moved since the frame before. A slice that is flat, or that did not
    // change (a fixed bar, a side panel), says nothing about a scroll step.
    live_rows_.clear();
    for (int y = 0; y < height_; ++y) {
        const RowSig& now = frame_sigs_[y];
        const RowSig& before = prev_sigs_[y];
        int live = 0;
        for (int c = 0; c < kSlices; ++c) {
            const bool same = now.hash[c] == before.hash[c];
            static_[static_cast<size_t>(y) * kSlices + c] = same ? 1 : 0;
            if (!same && !now.uniform[c]) ++live;
        }
        if (live >= kMinRowSlices) live_rows_.push_back(y);
    }
    prev_sigs_ = frame_sigs_;
    // Too little moved to read a step: a blink, a near-empty frame. It claims
    // nothing, so it never raises a "scrolled too fast" hint either.
    if (static_cast<int>(live_rows_.size()) < kMinMatchedRows || full()) {
        return FrameMatch{FrameStep::Unchanged, 0};
    }
    // What stays put is read before the frame is placed: the strip's first
    // frame still holds the fixed footer, and those rows must not speak
    // against the true step. In a pair as quiet as a hover, all that stands
    // still passes for a bar up to what changed on the page, so these bars
    // count for the step taken in their pair, and the ones read at the step
    // before hold elsewhere. A pair that reads less of a bar than the step
    // before did not see it: the bar changed in it (a spinner, a status line),
    // or it went. Until the first step there is only this pair's reading: the
    // strip still holds the first frame's bars, and those agree with every
    // frame, wherever the page stands.
    int header = 0, footer = 0;
    MeasureBars(frame_sigs_.data(), static_.data(), height_, &header, &footer);
    if (!stepped_) {
        header_ = header;
        footer_ = footer;
    }

    // Where the frame's first row lies while the page stands where the strip
    // ends: the strip's last row is then the frame row it was cut at.
    const int rest = static_cast<int>(rows_) - 1 - pos_.back();
    // The frame is placed with what this pair reads and what is remembered
    // read over. A frame that fits nowhere that way is placed with this pair's
    // bars alone: what is remembered may be too tall for the rows that are
    // left to speak, and nothing is gained by losing the step over it.
    const int known_header = std::max(header, header_);
    const int known_footer = std::max(footer, footer_);
    FrameMatch match = ReadFrame(rest, known_header, known_footer);
    if (match.step == FrameStep::Lost && (known_header != header || known_footer != footer)) {
        match = ReadFrame(rest, header, footer);
    }
    if (match.step != FrameStep::Advanced) return match;
    // The frame lies with its first row `rest + shift` rows down the strip.
    const int base = rest + match.shift;
    // A bar this pair does not see is not given up on the pair's word alone.
    // Its rows show the bar gone, and the pair's reading counts from here on.
    // They do not, and what is remembered stands: the rows the step before took
    // from its zone are the bar's, and go with the ones it claims at the end of
    // the strip.
    const BarsGone gone = stepped_ ? ShowsBarsGone(base, header, footer) : BarsGone{};
    if (gone.top || header >= header_) header_ = header;
    if (gone.bottom || footer >= footer_) footer_ = footer;
    stepped_ = true;
    DropFooterRows();
    // Everything below the strip's last row is new, cut with the bars this pair
    // reads. While the strip is shorter than a frame, that is not where it
    // would be in a full one.
    int start = std::max(rows_ - base, header);
    int end = height_ - footer;
    // When the strip is nearly full, the rows next to it are the ones kept.
    if (end - start > row_limit_ - rows_) end = start + (row_limit_ - rows_);
    // The rows the frame shows where a bar is remembered, and this pair does
    // not read, are kept apart: in doubt until a step shows the bar gone.
    doubt_from_ = static_cast<size_t>(rows_ + std::max(0, std::min(end, height_ - footer_) - start));
    if (start < end) Append(frame, start, end);
    return match;
}

void ScrollStitcher::Append(const std::vector<uint8_t>& frame, int start, int end) {
    const size_t stride = static_cast<size_t>(width_) * 4;
    const auto first = static_cast<std::ptrdiff_t>(start) * static_cast<std::ptrdiff_t>(stride);
    const auto last = static_cast<std::ptrdiff_t>(end) * static_cast<std::ptrdiff_t>(stride);
    strip_.insert(strip_.end(), frame.begin() + first, frame.begin() + last);
    sigs_.insert(sigs_.end(), frame_sigs_.begin() + start, frame_sigs_.begin() + end);
    for (int y = start; y < end; ++y) pos_.push_back(static_cast<uint16_t>(y));
    rows_ += end - start;
}

void ScrollStitcher::DropFooterRows() {
    int keep = rows_;
    while (keep > 0 && pos_[static_cast<size_t>(keep) - 1] >= height_ - footer_) --keep;
    if (keep == rows_) return;
    // The kept rows go into a fresh buffer, so the old one can be zeroed whole.
    std::vector<uint8_t> kept;
    kept.reserve(strip_.capacity());
    const auto last = static_cast<std::ptrdiff_t>(keep) * static_cast<std::ptrdiff_t>(width_) * 4;
    kept.insert(kept.end(), strip_.begin(), strip_.begin() + last);
    InferenceEngine::SecureZeroAndVerify(strip_);
    strip_ = std::move(kept);
    sigs_.resize(static_cast<size_t>(keep));
    pos_.resize(static_cast<size_t>(keep));
    rows_ = keep;
}

std::vector<uint8_t> ScrollStitcher::DetachStrip() {
    // Rows in doubt are not handed over: they may be the bar's.
    if (doubt_from_ < static_cast<size_t>(rows_)) DropFooterRows();
    std::vector<uint8_t> out = std::move(strip_);
    Clear();
    return out;
}

void ScrollStitcher::Clear() {
    InferenceEngine::SecureZeroAndVerify(strip_);
    strip_.clear();
    sigs_.clear();
    pos_.clear();
    prev_sigs_.clear();
    live_rows_.clear();
    rows_ = 0;
    header_ = 0;
    footer_ = 0;
    stepped_ = false;
    doubt_from_ = 0;
}

} // namespace stitch
} // namespace privateshot
