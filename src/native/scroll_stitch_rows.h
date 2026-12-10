// Row signatures of a frame, and the fixed bars read from them.
// Internal to the scroll stitcher.
#ifndef PRIVATESHOT_SCROLL_STITCH_ROWS_H
#define PRIVATESHOT_SCROLL_STITCH_ROWS_H

#include <cstdint>

namespace privateshot {
namespace stitch {

// Column slices per row: fine enough that a scrollbar thumb stays in one of
// them, coarse enough to stay cheap on a wide area.
constexpr int kSlices = 8;

struct RowSig {
    uint64_t hash[kSlices] = {};  // FNV-1a over the pixels of the slice
    uint32_t flat[kSlices] = {};  // the colour of the slice where it is flat
    uint64_t key = 0;             // over all slices
    bool uniform[kSlices] = {};   // every pixel of the slice alike
};

// `pixels` is top-down BGRA, `width` by `height`; `out` takes `height` rows.
void SignRows(const uint8_t* pixels, int width, int height, RowSig* out);

// Rows of a frame that stay put while the rest scrolls: a sticky header, a
// status bar. `same` holds kSlices flags per row, 1 where the slice is as in
// the frame before. Writes the number of bar rows at the top and at the
// bottom of the frame; 0 where there is none.
void MeasureBars(const RowSig* frame, const uint8_t* same, int height, int* header, int* footer);

} // namespace stitch
} // namespace privateshot

#endif // PRIVATESHOT_SCROLL_STITCH_ROWS_H
