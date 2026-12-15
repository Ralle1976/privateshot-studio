#pragma once

// Pixel-level verification that a burned box no longer carries readable detail.
// Pure buffer operations — no Win32, no GDI+.

#include "redaction_ops_types.h"

#include <string>
#include <vector>

namespace privateshot {
namespace v2 {

// Maximum neighbour delta allowed inside a burned blur box.
// Two box passes leave a max-frequency checkerboard at a residual far below this bound.
constexpr int kMaxBlurGradient = 8;

// Maximum |neighbour difference| over B, G, R inside the box.
int MaxLocalGradient(const std::vector<uint8_t>& bgra, int img_w, int img_h, const Box& box);

// Pixel-level proof that the burned box no longer carries readable source detail:
//  - Blackout: every pixel is exactly BGRA(0,0,0,255).
//  - SmartFill: every pixel is identical to the opaque target color (A=255),
//    either box.fill_argb or the 2px border median sampled from src.
//  - Pixelate: every block is constant (the block mean), so the mapping is not
//    injective and the original layout inside the block is gone.
//  - Blur: local contrast inside the box is at or below kMaxBlurGradient.
// Returns false and fills `why` on the first violated property.
bool VerifyBurnedBox(const std::vector<uint8_t>& src,
                     const std::vector<uint8_t>& out,
                     int img_w, int img_h,
                     const Box& box,
                     std::string& why);

// The verdict over one box of a whole export.
struct BoxVerdict {
    bool ok = false;      // no pixel the box still owns violates its property
    float owned = 0.0f;   // share of the box's visible pixels that are still its own
    std::string why;      // the first violated property; empty when ok
};

// The same proof for every box of one export, each judged over the pixels it still owns.
// The export burns its boxes in the order `boxes` lists them, and where a later box covers
// an earlier one the covered pixels carry the later box's effect - so a box that is
// covered at an edge is refused for its own pixels only, not for the edge. A box that
// owns nothing passes (`owned` is 0); the box that took its pixels gets its own verdict.
std::vector<BoxVerdict> VerifyBurnedBoxes(const std::vector<uint8_t>& src,
                                          const std::vector<uint8_t>& out,
                                          int img_w, int img_h,
                                          const std::vector<Box>& boxes);

} // namespace v2
} // namespace privateshot