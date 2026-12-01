#pragma once

// PrivateShot v3.0 Studio Engine: vector annotations, eyedropper & color math,
// iterative scanline flood-fill, non-destructive crop, hit-testing/handles,
// unified 50-step undo/redo history, and the immutable 3-stage DSGVO export pipeline.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "privateshot_inference.h"
#include "redaction_ops.h"

namespace privateshot {
namespace v3 {

enum class StudioTool {
    Select = 0,
    Redact = 1,
    Arrow = 2,
    Shape = 3,
    Highlighter = 4,
    Pen = 5,
    Text = 6,
    StepBadge = 7,
    Eyedropper = 8,
    Fill = 9,
    Crop = 10,
};

struct PointF {
    float x = 0.0f;
    float y = 0.0f;

    bool operator==(const PointF& other) const { return x == other.x && y == other.y; }
    bool operator!=(const PointF& other) const { return !(*this == other); }
};

struct BoundsF {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    bool empty() const { return w <= 0.0f || h <= 0.0f; }
};

enum class AnnotationKind {
    Arrow = 0,
    Shape = 1,
    Highlighter = 2,
    Freehand = 3,
    Text = 4,
    StepBadge = 5,
    FloodFill = 6,
    FillBox = 7,
};

enum class ArrowStyle {
    Straight = 0,
    Curved = 1,
    DoubleHead = 2,
    Line = 3,
    Callout = 4,
};

enum class ShapeStyle {
    Rect = 0,
    RoundedRect = 1,
    Ellipse = 2,
    Spotlight = 3,
};

enum class HandleKind {
    None = 0,
    Move = 1,
    Start = 2,
    End = 3,
    Control = 4,
    TopLeft = 5,
    TopRight = 6,
    BottomLeft = 7,
    BottomRight = 8,
};

constexpr uint8_t kMinOpacity = 51;
constexpr int kMinFontSize = 12;
constexpr int kMaxFontSize = 48;
constexpr int kMaxFillTolerance = 64;
constexpr int kMinCropSize = 16;

struct AnnotationItem {
    uint64_t id = 0;
    AnnotationKind kind = AnnotationKind::Arrow;
    bool visible = true;
    float x1 = 0.0f;
    float y1 = 0.0f;
    float x2 = 0.0f;
    float y2 = 0.0f;
    float ctrl_x = 0.0f;
    float ctrl_y = 0.0f;
    std::vector<PointF> points;
    uint32_t color_argb = 0xFFEF4444u;
    uint32_t fill_argb = 0x00000000u;
    bool filled = false;
    float stroke_width = 3.0f;
    uint8_t opacity = 255; // 51..255
    ArrowStyle arrow_style = ArrowStyle::Straight;
    ShapeStyle shape_style = ShapeStyle::Rect;
    int font_size = 18; // 12..48
    int step_number = 1;
    int fill_tolerance = 18; // 0..64
    std::wstring text;
    bool drop_shadow = true;

    bool operator==(const AnnotationItem& other) const;
    bool operator!=(const AnnotationItem& other) const { return !(*this == other); }
};

struct CropRect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    bool active = false;

    bool operator==(const CropRect& other) const {
        return x == other.x && y == other.y && w == other.w && h == other.h && active == other.active;
    }
    bool operator!=(const CropRect& other) const { return !(*this == other); }
};

// ---------------------------------------------------------------------------
// Eyedropper & Color Helpers (pure BGRA / color math, 100% headless)
// ---------------------------------------------------------------------------

// Reads one BGRA pixel at (x, y) and returns packed 0xAARRGGBB.
bool SamplePixelBgra(
    const std::vector<uint8_t>& bgra,
    int img_w,
    int img_h,
    int x,
    int y,
    uint32_t& out_argb
);

// Samples the dominant border median color around [x, x+bw) x [y, y+bh) for SmartFill.
uint32_t SampleSmartBackgroundBgra(
    const std::vector<uint8_t>& bgra,
    int img_w,
    int img_h,
    int x,
    int y,
    int bw,
    int bh
);

// Formats packed ARGB as uppercase "#RRGGBB".
std::string FormatHexRgb(uint32_t argb);

// Parses "#RRGGBB" or "RRGGBB" (case-insensitive) into opaque 0xFFRRGGBB.
bool ParseHexRgb(const std::string& hex, uint32_t& out_argb);

// Converts HSV (h in [0, 360), s in [0, 1], v in [0, 1]) to packed ARGB.
uint32_t HsvToArgb(float h, float s, float v, uint8_t a = 255);

// Converts packed ARGB to HSV (out_h in [0, 360), out_s in [0, 1], out_v in [0, 1]).
void ArgbToHsv(uint32_t argb, float& out_h, float& out_s, float& out_v);

// Computes WCAG 2.1 contrast ratio between two ARGB colors (1.0 .. 21.0).
float WcagContrastRatio(uint32_t fg_argb, uint32_t bg_argb);

// Selects opaque white (0xFFFFFFFF) or opaque black (0xFF000000) for maximum
// WCAG legibility on bg_argb (mathematically guaranteed >= 4.58:1 for all RGB).
uint32_t ContrastTextForBg(uint32_t bg_argb);

// ---------------------------------------------------------------------------
// Iterative Scanline Flood-Fill (non-recursive, 4K-safe)
// ---------------------------------------------------------------------------

bool ApplyFloodFillInPlace(
    std::vector<uint8_t>& bgra,
    int img_w,
    int img_h,
    int seed_x,
    int seed_y,
    uint32_t fill_argb,
    int tolerance,
    uint8_t opacity = 255
);

// ---------------------------------------------------------------------------
// Non-Destructive Crop
// ---------------------------------------------------------------------------

// Clamps an active crop rectangle to image bounds and verifies minimum 16x16 size.
bool ValidateCropRect(const CropRect& crop, int img_w, int img_h, CropRect& clamped_out);

// Produces a cropped BGRA buffer (or full copy when crop.active == false).
bool ApplyCropBgra(
    const std::vector<uint8_t>& src,
    int img_w,
    int img_h,
    const CropRect& crop,
    std::vector<uint8_t>& out,
    int& out_w,
    int& out_h
);

// ---------------------------------------------------------------------------
// Interaction, Geometry & Hit-Testing (shared by Studio UI and tests)
// ---------------------------------------------------------------------------

PointF DefaultCurveControlPoint(float x1, float y1, float x2, float y2);
BoundsF GetAnnotationBounds(const AnnotationItem& item);

// Returns top-most visible annotation index at (img_x, img_y), or -1 if none hits.
int HitTestAnnotation(
    const std::vector<AnnotationItem>& items,
    float img_x,
    float img_y,
    float hit_margin = 6.0f
);

// Returns active manipulation handle for an annotation item at (img_x, img_y).
HandleKind HitTestHandle(
    const AnnotationItem& item,
    float img_x,
    float img_y,
    float handle_radius = 7.0f
);

void MoveAnnotation(AnnotationItem& item, float dx, float dy);
void ResizeAnnotation(AnnotationItem& item, HandleKind handle, float new_x, float new_y);
int NextStepBadgeNumber(const std::vector<AnnotationItem>& items);

// ---------------------------------------------------------------------------
// Unified 50-Step Studio History (Undo / Redo)
// ---------------------------------------------------------------------------

struct StudioSnapshot {
    std::vector<PS_Region> regions;
    std::vector<AnnotationItem> annotations;
    CropRect crop;
};

class StudioHistory {
public:
    void Record(const StudioSnapshot& current);
    bool Undo(StudioSnapshot& current);
    bool Redo(StudioSnapshot& current);

    // Backward-compatible region-only overloads.
    void Record(const std::vector<PS_Region>& regions);
    bool Undo(std::vector<PS_Region>& regions);
    bool Redo(std::vector<PS_Region>& regions);

    void Reset();
    bool can_undo() const { return !undo_.empty(); }
    bool can_redo() const { return !redo_.empty(); }
    size_t undo_depth() const { return undo_.size(); }
    size_t redo_depth() const { return redo_.size(); }

private:
    static constexpr size_t kLimit = 50;
    std::vector<StudioSnapshot> undo_;
    std::vector<StudioSnapshot> redo_;
};

// ---------------------------------------------------------------------------
// Immutable 3-Stage DSGVO Export Pipeline
// ---------------------------------------------------------------------------

// Stage 2: Composites visible vector annotations (GDI+ anti-aliased) and
// FloodFill layers in Z-order onto `bgra`. Requires GDI+ startup by caller.
bool CompositeAnnotationsOntoBgra(
    std::vector<uint8_t>& bgra,
    int img_w,
    int img_h,
    const std::vector<AnnotationItem>& annotations
);

// Immutable 3-stage DSGVO export pipeline:
//   Stage 1: v2::RenderRedactedCopy (burns Blackout/Pixelate/Blur/SmartFill FIRST)
//   Stage 2: CompositeAnnotationsOntoBgra (vectors + FloodFill on burned pixels ONLY)
//   Stage 3: ApplyCropBgra (when crop.active)
// The source buffer is never modified.
bool RenderFinalStudioExport(
    const std::vector<uint8_t>& src,
    int img_w,
    int img_h,
    const std::vector<v2::Box>& redaction_boxes,
    const std::vector<AnnotationItem>& annotations,
    const CropRect& crop,
    std::vector<uint8_t>& out,
    int& out_w,
    int& out_h
);

// Convenience overload building effect boxes from PS_Region list first.
bool RenderFinalStudioExport(
    const std::vector<uint8_t>& src,
    int img_w,
    int img_h,
    const std::vector<PS_Region>& regions,
    const std::vector<AnnotationItem>& annotations,
    const CropRect& crop,
    std::vector<uint8_t>& out,
    int& out_w,
    int& out_h
);

} // namespace v3
} // namespace privateshot
