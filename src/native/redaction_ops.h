#pragma once

// DSGVO redaction effects and the editor undo history.
//
// The module is deliberately free of Win32 and GDI+: every function works on a
// BGRA byte buffer, so the burn path can be proven at the pixel level by the
// offline self-test without a window station or a display.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "privateshot_inference.h"

namespace privateshot {
namespace v2 {

// Visual style burned into the exported image. Blackout is the privacy default;
// pixelate, blur, and smartfill are opt-in 1-click tools of the Pro/Studio workflow.
enum class RedactionStyle { Blackout = 0, Pixelate = 1, Blur = 2, SmartFill = 3 };

const char* StyleToken(RedactionStyle style);
RedactionStyle StyleFromToken(const std::string& token);
RedactionStyle StyleFromRegion(const PS_Region& region);

struct Box {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    RedactionStyle style = RedactionStyle::Blackout;
    int strength = 0;       // 0 = default for the style
    uint32_t fill_argb = 0; // SmartFill: 0 = auto-sample 2px border median; non-zero = explicit 0xAARRGGBB

    bool empty() const { return w <= 0 || h <= 0; }
};

// Samples the robust per-channel median RGB color from a 2 px ring outside the
// clipped box. Returns opaque ARGB (0xFFRRGGBB), falling back to 0xFF000000 when
// the box covers the entire image and has no outer border pixels.
uint32_t SampleSmartFillBorderArgb(const std::vector<uint8_t>& bgra, int img_w, int img_h, const Box& box);

// Clips a box to the image. Returns false when no visible pixel remains.
bool ClipBox(const Box& box, int img_w, int img_h, Box& out);

// One effect box per REDACT region. Detected regions keep the historical 4 px
// bleed and are then grown over the ink they really cover (the OCR rectangle is an
// estimate and can stop short of the glyphs); manual boxes are used exactly as drawn.
// `src` is the source BGRA buffer the burn reads from.
std::vector<Box> BuildEffectBoxes(
    const std::vector<PS_Region>& regions,
    int img_w,
    int img_h,
    const std::vector<uint8_t>& src
);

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

// Maximum neighbour delta allowed inside a burned blur box. Two box passes leave
// a max-frequency checkerboard at a residual far below this bound.
constexpr int kMaxBlurGradient = 8;

// Pixel-level proof that the burned box no longer carries readable source detail:
//  - Blackout: every pixel is exactly BGRA(0,0,0,255).
//  - SmartFill: every pixel is identical to the opaque target color (A=255),
//    either box.fill_argb or the 2px border median sampled from src.
//  - Pixelate: every block is constant (the block mean), so the mapping is not
//    injective and the original layout inside the block is gone.
//  - Blur: local contrast inside the box is at or below kMaxBlurGradient.
// Returns false and fills `why` on the first violated property.
bool VerifyBurnedBox(
    const std::vector<uint8_t>& src,
    const std::vector<uint8_t>& out,
    int img_w,
    int img_h,
    const Box& box,
    std::string& why
);

// Effective pixelate block size for a strength value (0 = default).
int PixelateBlockSize(int strength);
// Effective blur radius for a strength value (0 = default). The default is half the
// height of the box it is blurred in, rounded down and never less than 6, so that the
// blur is as wide as the type inside the box.
int BlurRadius(int strength, int box_height);

// Maximum |neighbour difference| over B, G, R inside the box.
int MaxLocalGradient(const std::vector<uint8_t>& bgra, int img_w, int img_h, const Box& box);

// Snapshot-based undo/redo for the editor region list. Snapshots are small
// (regions are only metadata); the depth is bounded so a long session cannot
// grow without limit.
class EditorHistory {
public:
    void Record(const std::vector<PS_Region>& current);
    bool Undo(std::vector<PS_Region>& current);
    bool Redo(std::vector<PS_Region>& current);
    void Reset();
    bool can_undo() const { return !undo_.empty(); }
    bool can_redo() const { return !redo_.empty(); }
    size_t undo_depth() const { return undo_.size(); }
    size_t redo_depth() const { return redo_.size(); }

private:
    static constexpr size_t kLimit = 40;
    std::vector<std::vector<PS_Region>> undo_;
    std::vector<std::vector<PS_Region>> redo_;
};

} // namespace v2
} // namespace privateshot
