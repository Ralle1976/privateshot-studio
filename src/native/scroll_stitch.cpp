// Stitching of a scrolling area into one tall image, in RAM only.
//
// Every pixel row is hashed per column slice, and a frame is placed by the
// shift at which most of its rows continue the end of the strip. A slice that
// is flat, or unchanged since the frame before, carries no evidence: a
// scrollbar thumb, a caret or a fixed side panel cannot move the seam.

#include "scroll_stitch.h"

#include "privateshot_inference.h"
#include "scroll_stitch_rows.h"

#include <algorithm>

namespace privateshot {
namespace stitch {

namespace {

// Slices of a row that must carry evidence before the row counts at all.
constexpr int kMinRowSlices = 2;
// Rows that must agree before a shift is taken for real, and by what factor
// they must outnumber the rows that disagree.
constexpr int kMinMatchedRows = 6;
constexpr int kMatchRatio = 3;
// Places of the strip a single probe row is checked against at the most.
constexpr int kMaxProbes = 8;

bool HasInk(const RowSig& sig) {
    for (int c = 0; c < kSlices; ++c) {
        if (!sig.uniform[c]) return true;
    }
    return false;
}

bool Accepted(int matched, int mismatched) {
    return matched >= kMinMatchedRows && matched >= kMatchRatio * mismatched;
}

} // namespace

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
    // against the true step.
    MeasureBars(frame_sigs_.data(), static_.data(), height_, &header_, &footer_);

    // Forward: the top of the frame continues the end of the strip.
    const int oldest = std::max(0, rows_ - height_);
    int matched = 0, mismatched = 0;
    int best_shift = 0, best_matched = 0, best_against = 0;
    for (int shift = 1; shift <= MaxShift(height_); ++shift) {
        ScoreShift(frame_sigs_.data(), oldest + shift, matched, mismatched);
        if (!Accepted(matched, mismatched)) continue;
        // Fewest rows against it wins, then most for it. A table with tall
        // cells agrees on its ruled empty rows at every multiple of the row
        // pitch; only the true step leaves no row speaking against it.
        if (best_shift > 0 && (mismatched > best_against ||
                               (mismatched == best_against && matched <= best_matched))) {
            continue;
        }
        best_shift = shift;
        best_matched = matched;
        best_against = mismatched;
        // No later shift can beat this one: it compares fewer rows, and so far
        // not one is against it.
        if (mismatched == 0) break;
    }
    if (best_shift > 0) {
        DropFooterRows();
        // Everything below the strip's last row is new. While the strip is
        // shorter than a frame, that is not where it would be in a full one.
        int start = std::max(rows_ - oldest - best_shift, header_);
        int end = height_ - footer_;
        // When the strip is nearly full, the rows next to it are the ones kept.
        if (end - start > row_limit_ - rows_) end = start + (row_limit_ - rows_);
        if (start < end) Append(frame, start, end);
        return FrameMatch{FrameStep::Advanced, best_shift};
    }

    // Still where the strip ends and only something on the page changed (a
    // hover, a video): the rows that carry ink are the strip's last rows.
    int same = 0;
    for (int y = 0; oldest + y < rows_ && y < height_; ++y) {
        if (frame_sigs_[y].key == sigs_[static_cast<size_t>(oldest) + y].key && HasInk(frame_sigs_[y])) ++same;
    }
    if (same >= kMinMatchedRows) return FrameMatch{FrameStep::Unchanged, 0};

    // Behind: the frame shows content from further up the strip. A probe row
    // is looked up in the strip, and the place it names is verified.
    if (oldest > 0) {
        const size_t count = live_rows_.size();
        const int probes[3] = {live_rows_.front(), live_rows_[count / 2], live_rows_.back()};
        for (int py : probes) {
            int checked = 0;
            for (int q = oldest - 1 + py; q >= py && checked < kMaxProbes; --q) {
                if (sigs_[q].key != frame_sigs_[py].key) continue;
                ++checked;
                const int back = oldest - (q - py);
                ScoreShift(frame_sigs_.data(), oldest - back, matched, mismatched);
                if (Accepted(matched, mismatched)) return FrameMatch{FrameStep::Behind, back};
            }
        }
    }
    return FrameMatch{FrameStep::Lost, 0};
}

void ScrollStitcher::ScoreShift(const RowSig* frame, int window_base, int& matched, int& mismatched) const {
    matched = 0;
    mismatched = 0;
    for (int y = 0; y < height_; ++y) {
        // A fixed bar carries no scroll evidence, whichever side it is on.
        if (y < header_ || y >= height_ - footer_) continue;
        const int strip_row = window_base + y;
        if (strip_row >= rows_) continue;
        // A row the strip keeps from a fixed bar (the first frame's footer) is
        // no content, whichever frame row it is laid against.
        const int from = pos_[static_cast<size_t>(strip_row)];
        if (from < header_ || from >= height_ - footer_) continue;
        const RowSig& a = frame[y];
        const RowSig& b = sigs_[static_cast<size_t>(strip_row)];
        int agree = 0, differ = 0;
        for (int c = 0; c < kSlices; ++c) {
            if (a.uniform[c] || static_[static_cast<size_t>(y) * kSlices + c]) continue;
            if (a.hash[c] == b.hash[c]) ++agree;
            else ++differ;
        }
        if (agree + differ < kMinRowSlices) continue;
        if (agree > differ) ++matched;
        else ++mismatched;
    }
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
}

} // namespace stitch
} // namespace privateshot
