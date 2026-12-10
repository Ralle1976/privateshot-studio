// Reading a signed frame against the strip: beyond its end (a step), on its
// end (a page at rest), further up (scrolled back), or nowhere (lost).
//
// Forward, the shift wins at which the most rows of the frame continue the end
// of the strip and the fewest speak against it. Further up, the rows that
// moved are looked up in the strip and the place they name is verified. The
// bars are handed in: what this pair of frames reads of them and what is
// remembered of them.

#include "scroll_stitch.h"

#include "scroll_stitch_rows.h"

#include <algorithm>

namespace privateshot {
namespace stitch {

namespace {

// The rows that agree must outnumber the rows that disagree by this factor.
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

// A row that differs from the rows above and below it. Rows that are all the
// same (blank space beside a border, the edge of a panel) look the same
// wherever the page stands, and say nothing about where it stands.
bool StandsAlone(const RowSig* rows, int y, int height) {
    return (y == 0 || rows[y].key != rows[y - 1].key) && (y + 1 >= height || rows[y].key != rows[y + 1].key);
}

// What frame row `y` says about lying over a strip row: 1 for it, -1 against
// it, 0 nothing. Only slices that carry something and changed since the frame
// before speak. A row split evenly in two (text in one slice, a video next to
// it in another) says nothing either way.
int Speaks(const RowSig* frame, int y, const RowSig& strip_row, const uint8_t* same) {
    const RowSig& a = frame[y];
    int agree = 0, differ = 0;
    for (int c = 0; c < kSlices; ++c) {
        if (a.uniform[c] || same[static_cast<size_t>(y) * kSlices + c]) continue;
        if (a.hash[c] == strip_row.hash[c]) ++agree;
        else ++differ;
    }
    if (agree + differ < kMinRowSlices) return 0;
    if (agree > differ) return 1;
    if (differ > agree) return -1;
    return 0;
}

} // namespace

FrameMatch ScrollStitcher::ReadFrame(int rest, int header, int footer) const {
    // Forward: the top of the frame continues the end of the strip.
    const int oldest = std::max(0, rows_ - height_);
    int matched = 0, mismatched = 0;
    int best_shift = 0, best_matched = 0, best_against = 0;
    for (int shift = 1; shift <= MaxShift(height_); ++shift) {
        ScoreShift(frame_sigs_.data(), oldest + shift, header, footer, matched, mismatched);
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
        const int base = oldest + best_shift;
        // Nothing on the frame lies beyond the strip: the page did not move
        // (something on it changed, and changed back), or it moved back by
        // less than a bar is tall. The strip keeps every row. Cut and appended
        // here, it would lose rows each time the bars are read too tall in a
        // pair of frames as quiet as this one.
        if (base == rest) return FrameMatch{FrameStep::Still, 0};
        if (base < rest) return FrameMatch{FrameStep::Behind, rest - base};
        return FrameMatch{FrameStep::Advanced, base - rest};
    }

    // Still where the strip ends and only something on the page changed (a
    // hover, a video): row for row, the rows that carry ink are the strip's
    // last rows.
    if (StandsAt(rest)) return FrameMatch{FrameStep::Still, 0};

    // Behind: the frame shows content from further up the strip. A probe row
    // is looked up in the strip, and the place it names is verified.
    if (rest > 0) {
        int found = -1;
        // Every place the strip holds the probe row, nearest to its end first.
        const auto places = [&](int py, const auto& lies_there) {
            int checked = 0;
            for (int q = rest - 1 + py; q >= py && checked < kMaxProbes; --q) {
                if (sigs_[q].key != frame_sigs_[py].key) continue;
                ++checked;
                if (lies_there(q - py)) {
                    found = q - py;
                    return true;
                }
            }
            return false;
        };
        // The rows that moved say how a step does.
        const size_t count = live_rows_.size();
        const int moved[3] = {live_rows_.front(), live_rows_[count / 2], live_rows_.back()};
        for (int py : moved) {
            if (places(py, [&](int base) {
                    ScoreShift(frame_sigs_.data(), base, header, footer, matched, mismatched);
                    return Accepted(matched, mismatched);
                })) {
                break;
            }
        }
        if (found < 0) {
            // A frame with nothing but a hovered control on it, while it shows
            // content from further up, has no row that moved to offer: its rows
            // that did not move are read the way a still frame's are. Three of
            // them, one to a third of the frame, are tried.
            int quiet[3] = {-1, -1, -1};
            size_t next_live = 0;
            for (int y = 0; y < height_; ++y) {
                while (next_live < live_rows_.size() && live_rows_[next_live] < y) ++next_live;
                if (!StandsAlone(frame_sigs_.data(), y, height_)) continue;
                if (!HasInk(frame_sigs_[y])) continue;
                if (next_live < live_rows_.size() && live_rows_[next_live] == y) continue;
                if (quiet[0] < 0) quiet[0] = y;
                else if (3 * y >= height_ && quiet[1] < 0) quiet[1] = y;
                else if (3 * y >= 2 * height_) quiet[2] = y;
            }
            for (int py : quiet) {
                if (py >= 0 && places(py, [&](int base) { return StandsAt(base); })) break;
            }
        }
        if (found >= 0) return FrameMatch{FrameStep::Behind, rest - found};
    }
    return FrameMatch{FrameStep::Lost, 0};
}

bool ScrollStitcher::StandsAt(int base) const {
    // The bars are left out, as with a step: they agree wherever the page
    // stands. The strip's first frame still holds its header, down to the row
    // the strip has grown past, and a bar row of the frame laid over it would
    // pass for agreement; those rows of the frame are left out here, and so is
    // the frame's footer.
    int same = 0, other = 0;
    const int top = std::max(0, header_ - base);
    const int end = std::min(rows_ - base, height_ - footer_);
    size_t next_live = 0;
    for (int y = top; y < end; ++y) {
        while (next_live < live_rows_.size() && live_rows_[next_live] < y) ++next_live;
        // Rows that are all the same are one row of evidence.
        if (y > 0 && frame_sigs_[y].key == frame_sigs_[y - 1].key) continue;
        if (!HasInk(frame_sigs_[y])) continue;
        if (frame_sigs_[y].key == sigs_[static_cast<size_t>(base + y)].key) {
            if (StandsAlone(frame_sigs_.data(), y, height_)) ++same;
        } else if (next_live < live_rows_.size() && live_rows_[next_live] == y) {
            ++other;
        }
    }
    // What changed must not outweigh what stayed: a page half covered by a
    // video is not read at all, rather than read as standing still.
    return same >= kMinMatchedRows && same >= other;
}

void ScrollStitcher::ScoreShift(
    const RowSig* frame, int window_base, int header, int footer, int& matched, int& mismatched
) const {
    matched = 0;
    mismatched = 0;
    for (int y = 0; y < height_; ++y) {
        // A fixed bar carries no scroll evidence, whichever side it is on.
        if (y < header || y >= height_ - footer) continue;
        const int strip_row = window_base + y;
        if (strip_row >= rows_) continue;
        // Nor does a row the strip keeps from a bar (the first frame's footer,
        // the rows of a bar a pair did not see): it is no content, whichever
        // frame row it is laid against.
        const int from = pos_[static_cast<size_t>(strip_row)];
        if (from < header || from >= height_ - footer) continue;
        const int says = Speaks(frame, y, sigs_[static_cast<size_t>(strip_row)], static_.data());
        if (says > 0) ++matched;
        else if (says < 0) ++mismatched;
    }
}

BarsGone ScrollStitcher::ShowsBarsGone(int base, int header, int footer) const {
    // A bar this pair reads less of than the step before either changed in
    // this pair, or it went. The frame tells the two apart by where its rows
    // lie. At the top, the rows in the zone this pair does not read are the
    // strip's rows, row for row: content the strip already has. At the bottom,
    // the rows the step before took from that zone lie where the step puts the
    // page's rows. A bar's rows that changed lie where they stood, or nowhere.
    BarsGone gone;
    int had = 0, against = 0;
    for (int y = header; y < header_ && base + y < rows_; ++y) {
        const auto r = static_cast<size_t>(base + y);
        // The strip's first frame still holds its header there, and its end
        // may hold rows that are in doubt.
        if (pos_[r] < header_ || pos_[r] >= height_ - footer_) continue;
        const int says = Speaks(frame_sigs_.data(), y, sigs_[r], static_.data());
        if (says > 0 && StandsAlone(frame_sigs_.data(), y, height_)) ++had;
        else if (says < 0) ++against;
    }
    // As many rows as a step takes to be believed.
    gone.top = had >= kMinMatchedRows && against == 0;

    int went = 0, stood = 0, nowhere = 0;
    for (int r = static_cast<int>(doubt_from_); r < rows_; ++r) {
        const auto row = static_cast<size_t>(r);
        const int from = pos_[row];
        if (from < height_ - footer_ || from >= height_ - footer) continue;
        // Where the row was taken from is where a bar's row still is.
        if (Speaks(frame_sigs_.data(), from, sigs_[row], static_.data()) > 0) {
            ++stood;
            continue;
        }
        // Where it lies if it went on with the page.
        const int on = r - base;
        if (on < 0 || on >= height_) continue;
        const int says = Speaks(frame_sigs_.data(), on, sigs_[row], static_.data());
        if (says > 0 && StandsAlone(frame_sigs_.data(), on, height_)) ++went;
        else if (says < 0) ++nowhere;
    }
    gone.bottom = went >= kMinMatchedRows && stood == 0 && went >= kMatchRatio * nowhere;
    return gone;
}

} // namespace stitch
} // namespace privateshot
