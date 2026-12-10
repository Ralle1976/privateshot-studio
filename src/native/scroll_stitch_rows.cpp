#include "scroll_stitch_rows.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace privateshot {
namespace stitch {

namespace {

constexpr uint64_t kFnvBasis = 1469598103934665603ULL;
constexpr uint64_t kFnvPrime = 1099511628211ULL;
// Slices of a bar row that must show something that stayed put.
constexpr int kMinBarSlices = 2;
// Flat slices of one colour before that colour is taken for the page's own.
constexpr size_t kMinBackgroundSlices = 8;

// The colour most flat slices have: the background of the page, where the
// page shows enough of it to tell.
bool PageBackground(const RowSig* frame, int height, uint32_t* background) {
    std::vector<uint32_t> colours;
    for (int y = 0; y < height; ++y) {
        for (int c = 0; c < kSlices; ++c) {
            if (frame[y].uniform[c]) colours.push_back(frame[y].flat[c]);
        }
    }
    std::sort(colours.begin(), colours.end());
    size_t best = 0;
    size_t run = 0;
    for (size_t i = 0; i < colours.size(); ++i) {
        run = (i > 0 && colours[i] == colours[i - 1]) ? run + 1 : 1;
        if (run > best) {
            best = run;
            *background = colours[i];
        }
    }
    return best >= kMinBackgroundSlices;
}

} // namespace

// One FNV-1a hash per slice of every row, plus a key over all slices.
void SignRows(const uint8_t* pixels, int width, int height, RowSig* out) {
    const size_t stride = static_cast<size_t>(width) * 4;
    for (int y = 0; y < height; ++y) {
        RowSig& sig = out[y];
        const uint8_t* row = pixels + static_cast<size_t>(y) * stride;
        uint64_t key = kFnvBasis;
        for (int c = 0; c < kSlices; ++c) {
            const int x0 = width * c / kSlices;
            const int x1 = width * (c + 1) / kSlices;
            uint64_t hash = kFnvBasis;
            uint32_t first = 0;
            bool uniform = true;
            for (int x = x0; x < x1; ++x) {
                uint32_t px;
                std::memcpy(&px, row + static_cast<size_t>(x) * 4, sizeof(px));
                if (x == x0) first = px;
                else if (px != first) uniform = false;
                hash = (hash ^ px) * kFnvPrime;
            }
            sig.hash[c] = hash;
            sig.flat[c] = first;
            sig.uniform[c] = uniform;
            key = (key ^ hash) * kFnvPrime;
        }
        sig.key = key;
    }
}

void MeasureBars(const RowSig* frame, const uint8_t* same, int height, int* header, int* footer) {
    // Columns in which something moves. A side panel or a scrollbar track
    // that never changes says nothing about a bar.
    bool column_moves[kSlices] = {};
    for (int y = 0; y < height; ++y) {
        for (int c = 0; c < kSlices; ++c) {
            if (!same[static_cast<size_t>(y) * kSlices + c] && !frame[y].uniform[c]) column_moves[c] = true;
        }
    }
    uint32_t background = 0;
    const bool page = PageBackground(frame, height, &background);

    auto stayed = [&](int y) {
        int n = 0;
        for (int c = 0; c < kSlices; ++c) {
            if (same[static_cast<size_t>(y) * kSlices + c] && !frame[y].uniform[c] && column_moves[c]) ++n;
        }
        return n;
    };
    auto moved = [&](int y) {
        int n = 0;
        for (int c = 0; c < kSlices; ++c) {
            if (!same[static_cast<size_t>(y) * kSlices + c] && !frame[y].uniform[c]) ++n;
        }
        return n;
    };
    // A bar row shows, in at least two slices, something that stayed put and
    // at most a third of that moving (a caret, a spinner). It is not a copy
    // of the row above it (the ruled blank rows of a table), and none of its
    // flat slices is in the page's own colour (a button standing on the page).
    auto in_bar = [&](int y) {
        const int stayed_n = stayed(y);
        if (stayed_n < kMinBarSlices || 2 * moved(y) > stayed_n) return false;
        if (y > 0 && frame[y].key == frame[y - 1].key) return false;
        for (int c = 0; c < kSlices; ++c) {
            if (page && frame[y].uniform[c] && frame[y].flat[c] == background) return false;
        }
        return true;
    };

    // From each edge over everything that is a bar row, or shows nothing
    // moving, or at most one slice of it (a caret in a flat line of the bar),
    // down to the last row that is part of a bar.
    int top = 0;
    for (int y = 0; y < height; ++y) {
        const bool bar = in_bar(y);
        if (!bar && moved(y) >= kMinBarSlices) break;
        if (bar) top = y + 1;
    }
    int bottom = height;
    for (int y = height - 1; y >= 0; --y) {
        const bool bar = in_bar(y);
        if (!bar && moved(y) >= kMinBarSlices) break;
        if (bar) bottom = y;
    }
    *header = top;
    *footer = height - bottom;
}

} // namespace stitch
} // namespace privateshot
