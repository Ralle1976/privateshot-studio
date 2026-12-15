#pragma once

// Box geometry for redaction: building effect boxes from regions, growing over ink,
// clipping to image bounds, and rendering the final redacted copy.

#include "redaction_ops_types.h"
#include "privateshot_inference.h"

#include <vector>

namespace privateshot {
namespace v2 {

// Historical 4 px bleed around detected text so a tight classifier box cannot
// leave a readable glyph edge behind.
constexpr int kDetectedBleedPx = 4;

// The OCR rectangle is an estimate and can stop short of the glyphs.
// Horizontal growth stops at a gap wider than this.
constexpr int kInkGrowGapPx = 3;

// Luminance delta that counts as ink vs background.
constexpr int kInkDelta = 40;

// Margin of the ring around the box used to sample background luma.
constexpr int kInkBandMarginPx = 8;

// Vertical growth margin (fixed, not gap-tolerant, to avoid swallowing the next line).
constexpr int kInkVerticalMarginPx = 2;

// Builds one effect box per REDACT region.
// Detected regions get the 4 px bleed + ink growth; manual boxes are used as drawn.
std::vector<Box> BuildEffectBoxes(const std::vector<PS_Region>& regions,
                                  int img_w, int img_h,
                                  const std::vector<uint8_t>& src);

// Grows a detected box over the ink that belongs to it.
void GrowBoxToInk(Box& b, const std::vector<uint8_t>& bgra, int img_w, int img_h);

// Clips a box to the image. Returns false when no visible pixel remains.
bool ClipBox(const Box& box, int img_w, int img_h, Box& out);

// Luminance of the surface the region sits on: median of the ring around the box.
int BackgroundLuma(const std::vector<uint8_t>& bgra, int img_w, int img_h, const Box& b);

// True if column x has ink (luma delta > kInkDelta) between y0 and y1.
bool ColumnHasInk(const std::vector<uint8_t>& bgra, int img_w, int img_h,
                  int x, int y0, int y1, int bg);

// True if row y has ink between x0 and x1.
bool RowHasInk(const std::vector<uint8_t>& bgra, int img_w, int img_h,
               int y, int x0, int x1, int bg);

// Applies one effect in place. Every pixel of the clipped box is overwritten;
// pixels outside the box are not touched. Out-of-bounds boxes are clamped.
void ApplyEffectInPlace(std::vector<uint8_t>& bgra, int img_w, int img_h, const Box& box);

// Returns a burned copy. The source buffer is never modified.
bool RenderRedactedCopy(
    const std::vector<uint8_t>& src,
    int img_w,
    int img_h,
    const std::vector<Box>& boxes,
    std::vector<uint8_t>& out
);

} // namespace v2
} // namespace privateshot