#include "annotation_ops.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace privateshot {
namespace v3 {
namespace {

bool SameRegions(const std::vector<PS_Region>& a, const std::vector<PS_Region>& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].id != b[i].id || a[i].x != b[i].x || a[i].y != b[i].y || a[i].w != b[i].w ||
            a[i].h != b[i].h || a[i].action != b[i].action || a[i].data_type != b[i].data_type ||
            a[i].redaction_style != b[i].redaction_style || a[i].fill_argb != b[i].fill_argb) {
            return false;
        }
    }
    return true;
}

bool SameSnapshot(const StudioSnapshot& a, const StudioSnapshot& b) {
    return a.crop == b.crop && a.annotations == b.annotations && SameRegions(a.regions, b.regions);
}

uint8_t ClampOpacity(uint8_t opacity) {
    return std::max(kMinOpacity, opacity);
}

int ClampFontSize(int font_size) {
    return std::max(kMinFontSize, std::min(kMaxFontSize, font_size));
}

float ClampStrokeWidth(float stroke_width) {
    if (!(stroke_width > 0.0f)) return 2.0f;
    return std::max(1.0f, std::min(48.0f, stroke_width));
}

float DistanceSq(float ax, float ay, float bx, float by) {
    const float dx = ax - bx;
    const float dy = ay - by;
    return dx * dx + dy * dy;
}

float PointToSegmentDistSq(float px, float py, float ax, float ay, float bx, float by) {
    const float vx = bx - ax;
    const float vy = by - ay;
    const float len_sq = vx * vx + vy * vy;
    if (len_sq <= 1e-6f) {
        return DistanceSq(px, py, ax, ay);
    }
    float t = ((px - ax) * vx + (py - ay) * vy) / len_sq;
    t = std::max(0.0f, std::min(1.0f, t));
    const float proj_x = ax + t * vx;
    const float proj_y = ay + t * vy;
    return DistanceSq(px, py, proj_x, proj_y);
}

PointF EvalQuadBezier(float x1, float y1, float cx, float cy, float x2, float y2, float t) {
    const float u = 1.0f - t;
    return {
        u * u * x1 + 2.0f * u * t * cx + t * t * x2,
        u * u * y1 + 2.0f * u * t * cy + t * t * y2,
    };
}

BoundsF NormalizedRect(float x1, float y1, float x2, float y2) {
    const float lx = std::min(x1, x2);
    const float ly = std::min(y1, y2);
    return {lx, ly, std::abs(x2 - x1), std::abs(y2 - y1)};
}

BoundsF EstimateTextBounds(const AnnotationItem& item) {
    if (item.x2 > item.x1 + 4.0f && item.y2 > item.y1 + 4.0f) {
        return {item.x1, item.y1, item.x2 - item.x1, item.y2 - item.y1};
    }
    const int fs = ClampFontSize(item.font_size);
    const size_t chars = std::max<size_t>(1, item.text.size());
    const float est_w = std::max(44.0f, static_cast<float>(chars) * static_cast<float>(fs) * 0.62f + 16.0f);
    const float est_h = static_cast<float>(fs) * 1.55f + 8.0f;
    return {item.x1, item.y1, est_w, est_h};
}

BoundsF EstimateCalloutBubbleBounds(const AnnotationItem& item) {
    const int fs = ClampFontSize(item.font_size);
    const size_t chars = std::max<size_t>(2, item.text.size());
    const float bw = std::max(84.0f, static_cast<float>(chars) * static_cast<float>(fs) * 0.62f + 24.0f);
    const float bh = std::max(32.0f, static_cast<float>(fs) * 1.75f + 12.0f);
    return {item.x1 - bw * 0.5f, item.y1 - bh * 0.5f, bw, bh};
}

float StepBadgeRadius(const AnnotationItem& item) {
    return std::max(12.0f, static_cast<float>(ClampFontSize(item.font_size)) * 0.85f);
}

bool PointInBounds(float px, float py, const BoundsF& b, float margin) {
    return px >= b.x - margin && px <= b.x + b.w + margin &&
           py >= b.y - margin && py <= b.y + b.h + margin;
}

bool HitTestSingle(const AnnotationItem& item, float img_x, float img_y, float hit_margin) {
    if (!item.visible) return false;
    const float margin = std::max(1.0f, hit_margin);
    const float stroke_pad = std::max(margin, ClampStrokeWidth(item.stroke_width) * 0.5f + 4.0f);

    switch (item.kind) {
    case AnnotationKind::Arrow: {
        if (item.arrow_style == ArrowStyle::Curved) {
            constexpr int kSteps = 16;
            PointF prev = {item.x1, item.y1};
            for (int i = 1; i <= kSteps; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(kSteps);
                const PointF cur = EvalQuadBezier(item.x1, item.y1, item.ctrl_x, item.ctrl_y, item.x2, item.y2, t);
                if (PointToSegmentDistSq(img_x, img_y, prev.x, prev.y, cur.x, cur.y) <= stroke_pad * stroke_pad) {
                    return true;
                }
                prev = cur;
            }
            return false;
        }
        if (item.arrow_style == ArrowStyle::Callout) {
            const BoundsF bubble = EstimateCalloutBubbleBounds(item);
            if (PointInBounds(img_x, img_y, bubble, margin)) return true;
        }
        return PointToSegmentDistSq(img_x, img_y, item.x1, item.y1, item.x2, item.y2) <= stroke_pad * stroke_pad;
    }

    case AnnotationKind::Shape: {
        const BoundsF b = NormalizedRect(item.x1, item.y1, item.x2, item.y2);
        if (item.shape_style == ShapeStyle::Ellipse) {
            const float rx = std::max(1.0f, b.w * 0.5f);
            const float ry = std::max(1.0f, b.h * 0.5f);
            const float cx = b.x + rx;
            const float cy = b.y + ry;
            const float dx = img_x - cx;
            const float dy = img_y - cy;
            const float outer_rx = rx + stroke_pad;
            const float outer_ry = ry + stroke_pad;
            const float outer_val = (dx * dx) / (outer_rx * outer_rx) + (dy * dy) / (outer_ry * outer_ry);
            if (outer_val > 1.0f) return false;
            if (item.filled) return true;
            const float inner_rx = std::max(0.0f, rx - stroke_pad);
            const float inner_ry = std::max(0.0f, ry - stroke_pad);
            if (inner_rx <= 1.0f || inner_ry <= 1.0f) return true;
            const float inner_val = (dx * dx) / (inner_rx * inner_rx) + (dy * dy) / (inner_ry * inner_ry);
            return inner_val >= 1.0f;
        }
        if (item.filled || item.shape_style == ShapeStyle::Spotlight) {
            return PointInBounds(img_x, img_y, b, margin);
        }
        if (!PointInBounds(img_x, img_y, b, stroke_pad)) return false;
        const bool strictly_inside =
            b.w > stroke_pad * 2.0f && b.h > stroke_pad * 2.0f &&
            img_x > b.x + stroke_pad && img_x < b.x + b.w - stroke_pad &&
            img_y > b.y + stroke_pad && img_y < b.y + b.h - stroke_pad;
        return !strictly_inside;
    }

    case AnnotationKind::FillBox: {
        const BoundsF b = NormalizedRect(item.x1, item.y1, item.x2, item.y2);
        return PointInBounds(img_x, img_y, b, margin);
    }

    case AnnotationKind::Highlighter:
    case AnnotationKind::Freehand: {
        if (item.points.size() >= 2) {
            for (size_t i = 1; i < item.points.size(); ++i) {
                if (PointToSegmentDistSq(
                        img_x, img_y,
                        item.points[i - 1].x, item.points[i - 1].y,
                        item.points[i].x, item.points[i].y) <= stroke_pad * stroke_pad) {
                    return true;
                }
            }
            return false;
        }
        if (item.points.size() == 1) {
            return DistanceSq(img_x, img_y, item.points[0].x, item.points[0].y) <= stroke_pad * stroke_pad;
        }
        return PointToSegmentDistSq(img_x, img_y, item.x1, item.y1, item.x2, item.y2) <= stroke_pad * stroke_pad;
    }

    case AnnotationKind::Text: {
        const BoundsF b = EstimateTextBounds(item);
        return PointInBounds(img_x, img_y, b, margin);
    }

    case AnnotationKind::StepBadge: {
        const float r = StepBadgeRadius(item) + margin;
        return DistanceSq(img_x, img_y, item.x1, item.y1) <= r * r;
    }

    case AnnotationKind::FloodFill: {
        const float r = std::max(12.0f, margin);
        return DistanceSq(img_x, img_y, item.x1, item.y1) <= r * r;
    }
    }
    return false;
}

double SrgbToLinear(uint8_t c) {
    const double s = static_cast<double>(c) / 255.0;
    if (s <= 0.03928) return s / 12.92;
    return std::pow((s + 0.055) / 1.055, 2.4);
}

double RelativeLuminance(uint32_t argb) {
    const uint8_t r = static_cast<uint8_t>((argb >> 16) & 0xFFu);
    const uint8_t g = static_cast<uint8_t>((argb >> 8) & 0xFFu);
    const uint8_t b = static_cast<uint8_t>(argb & 0xFFu);
    return 0.2126 * SrgbToLinear(r) + 0.7152 * SrgbToLinear(g) + 0.0722 * SrgbToLinear(b);
}

int HexNibble(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

Gdiplus::Color MakeGdipColor(uint32_t argb, uint8_t opacity) {
    uint8_t base_a = static_cast<uint8_t>((argb >> 24) & 0xFFu);
    if (base_a == 0) base_a = 255;
    const uint8_t clamped_op = ClampOpacity(opacity);
    const uint8_t eff_a = static_cast<uint8_t>((static_cast<unsigned>(base_a) * clamped_op + 127u) / 255u);
    return Gdiplus::Color(
        eff_a,
        static_cast<BYTE>((argb >> 16) & 0xFFu),
        static_cast<BYTE>((argb >> 8) & 0xFFu),
        static_cast<BYTE>(argb & 0xFFu)
    );
}

Gdiplus::Color MakeShadowColor(uint8_t opacity) {
    const uint8_t eff_a = static_cast<uint8_t>((static_cast<unsigned>(ClampOpacity(opacity)) * 88u + 127u) / 255u);
    return Gdiplus::Color(eff_a, 0, 0, 0);
}

void AddRoundedRectPath(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float radius) {
    const float r = std::max(0.0f, std::min(radius, std::min(w, h) * 0.5f));
    if (r <= 0.5f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    const float d = r * 2.0f;
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

void DrawArrowHead(
    Gdiplus::Graphics& g,
    float tip_x,
    float tip_y,
    float dir_x,
    float dir_y,
    float head_len,
    float head_half_w,
    const Gdiplus::Color& color
) {
    const float len = std::sqrt(dir_x * dir_x + dir_y * dir_y);
    if (len <= 1e-4f) return;
    const float ux = dir_x / len;
    const float uy = dir_y / len;
    const float px = -uy;
    const float py = ux;

    const float base_x = tip_x - ux * head_len;
    const float base_y = tip_y - uy * head_len;
    Gdiplus::PointF tri[3] = {
        Gdiplus::PointF(tip_x, tip_y),
        Gdiplus::PointF(base_x + px * head_half_w, base_y + py * head_half_w),
        Gdiplus::PointF(base_x - px * head_half_w, base_y - py * head_half_w),
    };
    Gdiplus::SolidBrush brush(color);
    g.FillPolygon(&brush, tri, 3);
}

void RenderArrow(Gdiplus::Graphics& g, const AnnotationItem& item) {
    const float sw = ClampStrokeWidth(item.stroke_width);
    const float head_len = std::max(10.0f, sw * 3.6f);
    const float head_half_w = std::max(5.5f, sw * 2.0f);
    const Gdiplus::Color main_color = MakeGdipColor(item.color_argb, item.opacity);

    auto draw_pass = [&](float ox, float oy, const Gdiplus::Color& col, bool is_shadow) {
        const float x1 = item.x1 + ox;
        const float y1 = item.y1 + oy;
        const float x2 = item.x2 + ox;
        const float y2 = item.y2 + oy;

        Gdiplus::Pen pen(col, sw);
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        pen.SetLineJoin(Gdiplus::LineJoinRound);

        if (item.arrow_style == ArrowStyle::Line) {
            g.DrawLine(&pen, x1, y1, x2, y2);
            return;
        }

        if (item.arrow_style == ArrowStyle::Curved) {
            const float cx = item.ctrl_x + ox;
            const float cy = item.ctrl_y + oy;
            // Exact degree elevation from quadratic Bezier (P0, Pc, P1) to cubic (P0, C1, C2, P1).
            const float c1x = x1 + (2.0f / 3.0f) * (cx - x1);
            const float c1y = y1 + (2.0f / 3.0f) * (cy - y1);
            const float c2x = x2 + (2.0f / 3.0f) * (cx - x2);
            const float c2y = y2 + (2.0f / 3.0f) * (cy - y2);
            float tx = x2 - cx;
            float ty = y2 - cy;
            if (tx * tx + ty * ty <= 1e-4f) {
                tx = x2 - x1;
                ty = y2 - y1;
            }
            const float tlen = std::sqrt(tx * tx + ty * ty);
            float end_x = x2;
            float end_y = y2;
            if (tlen > head_len) {
                end_x = x2 - (tx / tlen) * (head_len * 0.65f);
                end_y = y2 - (ty / tlen) * (head_len * 0.65f);
            }
            g.DrawBezier(&pen, x1, y1, c1x, c1y, c2x, c2y, end_x, end_y);
            DrawArrowHead(g, x2, y2, tx, ty, head_len, head_half_w, col);
            return;
        }

        if (item.arrow_style == ArrowStyle::Callout) {
            // Draw pointer shaft + tip first, then rounded callout pill & contrast text on top.
            const float dx = x2 - x1;
            const float dy = y2 - y1;
            const float len = std::sqrt(dx * dx + dy * dy);
            float end_x = x2;
            float end_y = y2;
            if (len > head_len) {
                end_x = x2 - (dx / len) * (head_len * 0.7f);
                end_y = y2 - (dy / len) * (head_len * 0.7f);
            }
            g.DrawLine(&pen, x1, y1, end_x, end_y);
            DrawArrowHead(g, x2, y2, dx, dy, head_len, head_half_w, col);

            const int fs = ClampFontSize(item.font_size);
            Gdiplus::Font font(L"Segoe UI", static_cast<Gdiplus::REAL>(fs), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            BoundsF bubble = EstimateCalloutBubbleBounds(item);
            if (!item.text.empty()) {
                Gdiplus::RectF measured{};
                if (g.MeasureString(item.text.c_str(), -1, &font, Gdiplus::PointF(0.0f, 0.0f), &measured) == Gdiplus::Ok) {
                    const float bw = std::max(72.0f, measured.Width + 22.0f);
                    const float bh = std::max(30.0f, measured.Height + 12.0f);
                    bubble = {x1 - bw * 0.5f, y1 - bh * 0.5f, bw, bh};
                } else {
                    bubble.x += ox;
                    bubble.y += oy;
                }
            } else {
                bubble.x += ox;
                bubble.y += oy;
            }

            Gdiplus::GraphicsPath pill;
            AddRoundedRectPath(pill, bubble.x, bubble.y, bubble.w, bubble.h, 8.0f);
            const uint32_t bg_argb = (item.fill_argb != 0) ? item.fill_argb : item.color_argb;
            const Gdiplus::Color pill_fill = is_shadow ? col : MakeGdipColor(bg_argb, item.opacity);
            Gdiplus::SolidBrush fill_brush(pill_fill);
            g.FillPath(&fill_brush, &pill);
            if (!is_shadow) {
                Gdiplus::Pen border_pen(MakeGdipColor(item.color_argb, item.opacity), std::max(1.5f, sw * 0.6f));
                g.DrawPath(&border_pen, &pill);
                if (!item.text.empty()) {
                    const uint32_t text_argb = ContrastTextForBg(bg_argb);
                    Gdiplus::SolidBrush text_brush(MakeGdipColor(text_argb, item.opacity));
                    Gdiplus::StringFormat fmt;
                    fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
                    fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                    Gdiplus::RectF tr(bubble.x, bubble.y, bubble.w, bubble.h);
                    g.DrawString(item.text.c_str(), -1, &font, tr, &fmt, &text_brush);
                }
            }
            return;
        }

        // Straight or DoubleHead
        const float dx = x2 - x1;
        const float dy = y2 - y1;
        const float len = std::sqrt(dx * dx + dy * dy);
        float sx = x1;
        float sy = y1;
        float ex = x2;
        float ey = y2;
        const bool dbl = (item.arrow_style == ArrowStyle::DoubleHead);
        if (len > head_len * (dbl ? 2.0f : 1.0f)) {
            const float ux = dx / len;
            const float uy = dy / len;
            ex = x2 - ux * (head_len * 0.72f);
            ey = y2 - uy * (head_len * 0.72f);
            if (dbl) {
                sx = x1 + ux * (head_len * 0.72f);
                sy = y1 + uy * (head_len * 0.72f);
            }
        }
        g.DrawLine(&pen, sx, sy, ex, ey);
        DrawArrowHead(g, x2, y2, dx, dy, head_len, head_half_w, col);
        if (dbl) {
            DrawArrowHead(g, x1, y1, -dx, -dy, head_len, head_half_w, col);
        }
    };

    if (item.drop_shadow) {
        draw_pass(2.0f, 2.0f, MakeShadowColor(item.opacity), true);
    }
    draw_pass(0.0f, 0.0f, main_color, false);
}

void RenderShape(Gdiplus::Graphics& g, const AnnotationItem& item, int img_w, int img_h) {
    const BoundsF b = NormalizedRect(item.x1, item.y1, item.x2, item.y2);
    if (b.w < 1.0f || b.h < 1.0f) return;
    const float sw = ClampStrokeWidth(item.stroke_width);
    const Gdiplus::Color stroke_col = MakeGdipColor(item.color_argb, item.opacity);

    if (item.shape_style == ShapeStyle::Spotlight) {
        Gdiplus::Region outside(Gdiplus::RectF(0.0f, 0.0f, static_cast<float>(img_w), static_cast<float>(img_h)));
        outside.Exclude(Gdiplus::RectF(b.x, b.y, b.w, b.h));
        const uint8_t scrim_a = static_cast<uint8_t>((145u * ClampOpacity(item.opacity) + 127u) / 255u);
        Gdiplus::SolidBrush scrim_brush(Gdiplus::Color(scrim_a, 0, 0, 0));
        g.FillRegion(&scrim_brush, &outside);
        Gdiplus::Pen border_pen(stroke_col, sw);
        g.DrawRectangle(&border_pen, b.x, b.y, b.w, b.h);
        return;
    }

    const uint32_t fill_src = (item.fill_argb != 0) ? item.fill_argb : item.color_argb;
    const Gdiplus::Color fill_col = MakeGdipColor(fill_src, item.opacity);

    auto draw_shape = [&](float ox, float oy, const Gdiplus::Color& sc, const Gdiplus::Color& fc, bool shadow) {
        const float rx = b.x + ox;
        const float ry = b.y + oy;
        Gdiplus::Pen pen(sc, sw);
        pen.SetLineJoin(Gdiplus::LineJoinRound);
        Gdiplus::SolidBrush brush(fc);

        if (item.shape_style == ShapeStyle::Ellipse) {
            if (item.filled) g.FillEllipse(&brush, rx, ry, b.w, b.h);
            if (!shadow || !item.filled) g.DrawEllipse(&pen, rx, ry, b.w, b.h);
            return;
        }
        if (item.shape_style == ShapeStyle::RoundedRect) {
            Gdiplus::GraphicsPath path;
            const float rad = std::min(12.0f, std::min(b.w, b.h) * 0.25f);
            AddRoundedRectPath(path, rx, ry, b.w, b.h, rad);
            if (item.filled) g.FillPath(&brush, &path);
            if (!shadow || !item.filled) g.DrawPath(&pen, &path);
            return;
        }
        if (item.filled) g.FillRectangle(&brush, rx, ry, b.w, b.h);
        if (!shadow || !item.filled) g.DrawRectangle(&pen, rx, ry, b.w, b.h);
    };

    if (item.drop_shadow) {
        const Gdiplus::Color sh = MakeShadowColor(item.opacity);
        draw_shape(2.0f, 2.0f, sh, sh, true);
    }
    draw_shape(0.0f, 0.0f, stroke_col, fill_col, false);
}

void RenderHighlighter(Gdiplus::Graphics& g, const AnnotationItem& item) {
    const uint8_t op = (item.opacity == 255) ? static_cast<uint8_t>(110) : ClampOpacity(item.opacity);
    const Gdiplus::Color col = MakeGdipColor(item.color_argb, op);
    const float sw = std::max(8.0f, ClampStrokeWidth(item.stroke_width));
    Gdiplus::Pen pen(col, sw);
    pen.SetStartCap(Gdiplus::LineCapFlat);
    pen.SetEndCap(Gdiplus::LineCapFlat);
    pen.SetLineJoin(Gdiplus::LineJoinRound);

    if (item.points.size() >= 2) {
        std::vector<Gdiplus::PointF> pts;
        pts.reserve(item.points.size());
        for (const auto& p : item.points) pts.emplace_back(p.x, p.y);
        g.DrawLines(&pen, pts.data(), static_cast<INT>(pts.size()));
    } else {
        g.DrawLine(&pen, item.x1, item.y1, item.x2, item.y2);
    }
}

void RenderFreehand(Gdiplus::Graphics& g, const AnnotationItem& item) {
    const float sw = ClampStrokeWidth(item.stroke_width);
    const Gdiplus::Color col = MakeGdipColor(item.color_argb, item.opacity);

    auto draw_stroke = [&](float ox, float oy, const Gdiplus::Color& c) {
        if (item.points.empty()) {
            Gdiplus::Pen pen(c, sw);
            pen.SetStartCap(Gdiplus::LineCapRound);
            pen.SetEndCap(Gdiplus::LineCapRound);
            g.DrawLine(&pen, item.x1 + ox, item.y1 + oy, item.x2 + ox, item.y2 + oy);
            return;
        }
        if (item.points.size() == 1) {
            Gdiplus::SolidBrush dot(c);
            const float r = sw * 0.5f;
            g.FillEllipse(&dot, item.points[0].x + ox - r, item.points[0].y + oy - r, sw, sw);
            return;
        }
        std::vector<Gdiplus::PointF> pts;
        pts.reserve(item.points.size());
        for (const auto& p : item.points) pts.emplace_back(p.x + ox, p.y + oy);
        Gdiplus::Pen pen(c, sw);
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        pen.SetLineJoin(Gdiplus::LineJoinRound);
        if (pts.size() >= 3) {
            g.DrawCurve(&pen, pts.data(), static_cast<INT>(pts.size()), 0.4f);
        } else {
            g.DrawLines(&pen, pts.data(), static_cast<INT>(pts.size()));
        }
    };

    if (item.drop_shadow) {
        draw_stroke(1.5f, 1.5f, MakeShadowColor(item.opacity));
    }
    draw_stroke(0.0f, 0.0f, col);
}

void RenderText(Gdiplus::Graphics& g, const AnnotationItem& item) {
    if (item.text.empty()) return;
    const int fs = ClampFontSize(item.font_size);
    Gdiplus::Font font(L"Segoe UI", static_cast<Gdiplus::REAL>(fs), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::RectF measured{};
    if (g.MeasureString(item.text.c_str(), -1, &font, Gdiplus::PointF(item.x1, item.y1), &measured) != Gdiplus::Ok) {
        const BoundsF est = EstimateTextBounds(item);
        measured = Gdiplus::RectF(est.x, est.y, est.w, est.h);
    }

    if (item.filled) {
        const uint32_t pill_argb = (item.fill_argb != 0) ? item.fill_argb : 0xE6111827u;
        const float pad_x = 8.0f;
        const float pad_y = 4.0f;
        Gdiplus::GraphicsPath pill;
        AddRoundedRectPath(
            pill,
            measured.X - pad_x,
            measured.Y - pad_y,
            measured.Width + pad_x * 2.0f,
            measured.Height + pad_y * 2.0f,
            6.0f
        );
        if (item.drop_shadow) {
            Gdiplus::GraphicsPath sh_pill;
            AddRoundedRectPath(
                sh_pill,
                measured.X - pad_x + 2.0f,
                measured.Y - pad_y + 2.0f,
                measured.Width + pad_x * 2.0f,
                measured.Height + pad_y * 2.0f,
                6.0f
            );
            Gdiplus::SolidBrush sh_brush(MakeShadowColor(item.opacity));
            g.FillPath(&sh_brush, &sh_pill);
        }
        Gdiplus::SolidBrush bg_brush(MakeGdipColor(pill_argb, item.opacity));
        g.FillPath(&bg_brush, &pill);
        Gdiplus::Pen border_pen(MakeGdipColor(item.color_argb, item.opacity), 1.5f);
        g.DrawPath(&border_pen, &pill);
    } else if (item.drop_shadow) {
        Gdiplus::SolidBrush sh_brush(MakeShadowColor(item.opacity));
        g.DrawString(item.text.c_str(), -1, &font, Gdiplus::PointF(item.x1 + 1.5f, item.y1 + 1.5f), &sh_brush);
    }

    Gdiplus::SolidBrush text_brush(MakeGdipColor(item.color_argb, item.opacity));
    g.DrawString(item.text.c_str(), -1, &font, Gdiplus::PointF(item.x1, item.y1), &text_brush);
}

void RenderStepBadge(Gdiplus::Graphics& g, const AnnotationItem& item) {
    const float r = StepBadgeRadius(item);
    const float d = r * 2.0f;
    const float cx = item.x1;
    const float cy = item.y1;

    if (item.drop_shadow) {
        Gdiplus::SolidBrush sh_brush(MakeShadowColor(item.opacity));
        g.FillEllipse(&sh_brush, cx - r + 2.0f, cy - r + 2.0f, d, d);
    }

    Gdiplus::SolidBrush fill_brush(MakeGdipColor(item.color_argb, item.opacity));
    g.FillEllipse(&fill_brush, cx - r, cy - r, d, d);

    const uint32_t contrast_argb = ContrastTextForBg(item.color_argb);
    Gdiplus::Pen ring_pen(MakeGdipColor(contrast_argb, item.opacity), 1.5f);
    g.DrawEllipse(&ring_pen, cx - r, cy - r, d, d);

    const std::wstring label = std::to_wstring(std::max(1, item.step_number));
    const float font_px = std::max(11.0f, r * (label.size() >= 2 ? 0.95f : 1.15f));
    Gdiplus::Font font(L"Segoe UI", font_px, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::SolidBrush text_brush(MakeGdipColor(contrast_argb, item.opacity));
    Gdiplus::StringFormat fmt;
    fmt.SetAlignment(Gdiplus::StringAlignmentCenter);
    fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    Gdiplus::RectF rc(cx - r, cy - r, d, d);
    g.DrawString(label.c_str(), -1, &font, rc, &fmt, &text_brush);
}

void RenderFillBox(Gdiplus::Graphics& g, const AnnotationItem& item) {
    const BoundsF b = NormalizedRect(item.x1, item.y1, item.x2, item.y2);
    if (b.w < 1.0f || b.h < 1.0f) return;
    const uint32_t fill_src = (item.fill_argb != 0) ? item.fill_argb : item.color_argb;
    Gdiplus::SolidBrush brush(MakeGdipColor(fill_src, item.opacity));
    g.FillRectangle(&brush, b.x, b.y, b.w, b.h);
}

} // namespace

bool AnnotationItem::operator==(const AnnotationItem& other) const {
    return id == other.id && kind == other.kind && visible == other.visible &&
           x1 == other.x1 && y1 == other.y1 && x2 == other.x2 && y2 == other.y2 &&
           ctrl_x == other.ctrl_x && ctrl_y == other.ctrl_y && points == other.points &&
           color_argb == other.color_argb && fill_argb == other.fill_argb && filled == other.filled &&
           stroke_width == other.stroke_width && opacity == other.opacity &&
           arrow_style == other.arrow_style && shape_style == other.shape_style &&
           font_size == other.font_size && step_number == other.step_number &&
           fill_tolerance == other.fill_tolerance && text == other.text &&
           drop_shadow == other.drop_shadow;
}

// ---------------------------------------------------------------------------
// Eyedropper & Color Helpers
// ---------------------------------------------------------------------------

bool SamplePixelBgra(
    const std::vector<uint8_t>& bgra,
    int img_w,
    int img_h,
    int x,
    int y,
    uint32_t& out_argb
) {
    if (img_w <= 0 || img_h <= 0) return false;
    if (x < 0 || x >= img_w || y < 0 || y >= img_h) return false;
    const size_t needed = static_cast<size_t>(img_w) * static_cast<size_t>(img_h) * 4;
    if (bgra.size() < needed) return false;

    const uint8_t* p = bgra.data() + (static_cast<size_t>(y) * img_w + x) * 4;
    out_argb = (static_cast<uint32_t>(p[3]) << 24) |
               (static_cast<uint32_t>(p[2]) << 16) |
               (static_cast<uint32_t>(p[1]) << 8) |
               static_cast<uint32_t>(p[0]);
    return true;
}

uint32_t SampleSmartBackgroundBgra(
    const std::vector<uint8_t>& bgra,
    int img_w,
    int img_h,
    int x,
    int y,
    int bw,
    int bh
) {
    v2::Box box;
    box.x = x;
    box.y = y;
    box.w = bw;
    box.h = bh;
    box.style = v2::RedactionStyle::SmartFill;
    return v2::SampleSmartFillBorderArgb(bgra, img_w, img_h, box);
}

std::string FormatHexRgb(uint32_t argb) {
    char buf[10];
    std::snprintf(
        buf,
        sizeof(buf),
        "#%02X%02X%02X",
        static_cast<unsigned>((argb >> 16) & 0xFFu),
        static_cast<unsigned>((argb >> 8) & 0xFFu),
        static_cast<unsigned>(argb & 0xFFu)
    );
    return std::string(buf);
}

bool ParseHexRgb(const std::string& hex, uint32_t& out_argb) {
    size_t start = 0;
    size_t end = hex.size();
    while (start < end && (hex[start] == ' ' || hex[start] == '\t' || hex[start] == '\r' || hex[start] == '\n')) {
        ++start;
    }
    while (end > start && (hex[end - 1] == ' ' || hex[end - 1] == '\t' || hex[end - 1] == '\r' || hex[end - 1] == '\n')) {
        --end;
    }
    if (start < end && hex[start] == '#') ++start;
    if (end - start != 6) return false;

    uint32_t rgb = 0;
    for (size_t i = start; i < end; ++i) {
        const int nib = HexNibble(hex[i]);
        if (nib < 0) return false;
        rgb = (rgb << 4) | static_cast<uint32_t>(nib);
    }
    out_argb = 0xFF000000u | rgb;
    return true;
}

uint32_t HsvToArgb(float h, float s, float v, uint8_t a) {
    float hh = std::fmod(h, 360.0f);
    if (hh < 0.0f) hh += 360.0f;
    const float ss = std::max(0.0f, std::min(1.0f, s));
    const float vv = std::max(0.0f, std::min(1.0f, v));

    const float c = vv * ss;
    const float x = c * (1.0f - std::fabs(std::fmod(hh / 60.0f, 2.0f) - 1.0f));
    const float m = vv - c;

    float rf = 0.0f, gf = 0.0f, bf = 0.0f;
    if (hh < 60.0f) {
        rf = c; gf = x; bf = 0.0f;
    } else if (hh < 120.0f) {
        rf = x; gf = c; bf = 0.0f;
    } else if (hh < 180.0f) {
        rf = 0.0f; gf = c; bf = x;
    } else if (hh < 240.0f) {
        rf = 0.0f; gf = x; bf = c;
    } else if (hh < 300.0f) {
        rf = x; gf = 0.0f; bf = c;
    } else {
        rf = c; gf = 0.0f; bf = x;
    }

    auto to_u8 = [](float ch) -> uint8_t {
        const long val = std::lround(std::max(0.0f, std::min(1.0f, ch)) * 255.0f);
        return static_cast<uint8_t>(std::max(0L, std::min(255L, val)));
    };
    const uint8_t r = to_u8(rf + m);
    const uint8_t g = to_u8(gf + m);
    const uint8_t b = to_u8(bf + m);
    return (static_cast<uint32_t>(a) << 24) |
           (static_cast<uint32_t>(r) << 16) |
           (static_cast<uint32_t>(g) << 8) |
           static_cast<uint32_t>(b);
}

void ArgbToHsv(uint32_t argb, float& out_h, float& out_s, float& out_v) {
    const float r = static_cast<float>((argb >> 16) & 0xFFu) / 255.0f;
    const float g = static_cast<float>((argb >> 8) & 0xFFu) / 255.0f;
    const float b = static_cast<float>(argb & 0xFFu) / 255.0f;

    const float cmax = std::max({r, g, b});
    const float cmin = std::min({r, g, b});
    const float delta = cmax - cmin;

    out_v = cmax;
    out_s = (cmax > 1e-6f) ? (delta / cmax) : 0.0f;

    if (delta <= 1e-6f) {
        out_h = 0.0f;
        return;
    }

    float h = 0.0f;
    if (cmax == r) {
        h = 60.0f * std::fmod((g - b) / delta, 6.0f);
    } else if (cmax == g) {
        h = 60.0f * (((b - r) / delta) + 2.0f);
    } else {
        h = 60.0f * (((r - g) / delta) + 4.0f);
    }
    if (h < 0.0f) h += 360.0f;
    out_h = h;
}

float WcagContrastRatio(uint32_t fg_argb, uint32_t bg_argb) {
    const double l1 = RelativeLuminance(fg_argb);
    const double l2 = RelativeLuminance(bg_argb);
    const double hi = std::max(l1, l2);
    const double lo = std::min(l1, l2);
    return static_cast<float>((hi + 0.05) / (lo + 0.05));
}

uint32_t ContrastTextForBg(uint32_t bg_argb) {
    const float vs_white = WcagContrastRatio(0xFFFFFFFFu, bg_argb);
    const float vs_black = WcagContrastRatio(0xFF000000u, bg_argb);
    return (vs_white >= vs_black) ? 0xFFFFFFFFu : 0xFF000000u;
}

// ---------------------------------------------------------------------------
// Iterative Scanline Flood-Fill
// ---------------------------------------------------------------------------

bool ApplyFloodFillInPlace(
    std::vector<uint8_t>& bgra,
    int img_w,
    int img_h,
    int seed_x,
    int seed_y,
    uint32_t fill_argb,
    int tolerance,
    uint8_t opacity
) {
    if (img_w <= 0 || img_h <= 0) return false;
    if (seed_x < 0 || seed_x >= img_w || seed_y < 0 || seed_y >= img_h) return false;
    const size_t total_px = static_cast<size_t>(img_w) * static_cast<size_t>(img_h);
    if (bgra.size() < total_px * 4) return false;

    const int tol = std::max(0, std::min(kMaxFillTolerance, tolerance));
    uint8_t base_a = static_cast<uint8_t>((fill_argb >> 24) & 0xFFu);
    if (base_a == 0) base_a = 255;
    const uint8_t eff_a = static_cast<uint8_t>((static_cast<unsigned>(base_a) * opacity + 127u) / 255u);
    const uint8_t fr = static_cast<uint8_t>((fill_argb >> 16) & 0xFFu);
    const uint8_t fg = static_cast<uint8_t>((fill_argb >> 8) & 0xFFu);
    const uint8_t fb = static_cast<uint8_t>(fill_argb & 0xFFu);

    const uint8_t* seed_p = bgra.data() + (static_cast<size_t>(seed_y) * img_w + seed_x) * 4;
    const int sb = seed_p[0];
    const int sg = seed_p[1];
    const int sr = seed_p[2];

    std::vector<uint8_t> visited(total_px, 0);

    auto matches = [&](int x, int y) -> bool {
        const size_t idx = static_cast<size_t>(y) * img_w + x;
        if (visited[idx]) return false;
        const uint8_t* p = bgra.data() + idx * 4;
        const int db = std::abs(static_cast<int>(p[0]) - sb);
        const int dg = std::abs(static_cast<int>(p[1]) - sg);
        const int dr = std::abs(static_cast<int>(p[2]) - sr);
        return std::max({db, dg, dr}) <= tol;
    };

    struct Seed {
        int x;
        int y;
    };
    std::vector<Seed> stack;
    stack.reserve(256);
    stack.push_back({seed_x, seed_y});

    const unsigned inv_a = 255u - eff_a;
    while (!stack.empty()) {
        const Seed cur = stack.back();
        stack.pop_back();

        if (!matches(cur.x, cur.y)) continue;

        int xl = cur.x;
        while (xl > 0 && matches(xl - 1, cur.y)) --xl;
        int xr = cur.x;
        while (xr + 1 < img_w && matches(xr + 1, cur.y)) ++xr;

        for (int x = xl; x <= xr; ++x) {
            const size_t idx = static_cast<size_t>(cur.y) * img_w + x;
            visited[idx] = 1;
            uint8_t* p = bgra.data() + idx * 4;
            if (eff_a == 255) {
                p[0] = fb;
                p[1] = fg;
                p[2] = fr;
                p[3] = 255;
            } else {
                p[0] = static_cast<uint8_t>((fb * eff_a + p[0] * inv_a + 127u) / 255u);
                p[1] = static_cast<uint8_t>((fg * eff_a + p[1] * inv_a + 127u) / 255u);
                p[2] = static_cast<uint8_t>((fr * eff_a + p[2] * inv_a + 127u) / 255u);
                p[3] = 255;
            }
        }

        const int neighbors[2] = {cur.y - 1, cur.y + 1};
        for (int ny : neighbors) {
            if (ny < 0 || ny >= img_h) continue;
            bool in_span = false;
            for (int x = xl; x <= xr; ++x) {
                if (matches(x, ny)) {
                    if (!in_span) {
                        stack.push_back({x, ny});
                        in_span = true;
                    }
                } else {
                    in_span = false;
                }
            }
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// Non-Destructive Crop
// ---------------------------------------------------------------------------

bool ValidateCropRect(const CropRect& crop, int img_w, int img_h, CropRect& clamped_out) {
    if (!crop.active || img_w < kMinCropSize || img_h < kMinCropSize) return false;
    if (crop.w <= 0 || crop.h <= 0) return false;
    const long long x1 = std::max<long long>(0, std::min<long long>(img_w, crop.x));
    const long long y1 = std::max<long long>(0, std::min<long long>(img_h, crop.y));
    const long long x2 = std::max<long long>(0, std::min<long long>(img_w, static_cast<long long>(crop.x) + crop.w));
    const long long y2 = std::max<long long>(0, std::min<long long>(img_h, static_cast<long long>(crop.y) + crop.h));
    if (x2 - x1 < kMinCropSize || y2 - y1 < kMinCropSize) return false;
    clamped_out.x = static_cast<int>(x1);
    clamped_out.y = static_cast<int>(y1);
    clamped_out.w = static_cast<int>(x2 - x1);
    clamped_out.h = static_cast<int>(y2 - y1);
    clamped_out.active = true;
    return true;
}

bool ApplyCropBgra(
    const std::vector<uint8_t>& src,
    int img_w,
    int img_h,
    const CropRect& crop,
    std::vector<uint8_t>& out,
    int& out_w,
    int& out_h
) {
    if (img_w <= 0 || img_h <= 0) return false;
    const size_t src_bytes = static_cast<size_t>(img_w) * static_cast<size_t>(img_h) * 4;
    if (src.size() < src_bytes) return false;

    if (!crop.active) {
        if (&out != &src) out = src;
        out_w = img_w;
        out_h = img_h;
        return true;
    }

    CropRect c;
    if (!ValidateCropRect(crop, img_w, img_h, c)) return false;

    std::vector<uint8_t> cropped(static_cast<size_t>(c.w) * static_cast<size_t>(c.h) * 4);
    const size_t row_bytes = static_cast<size_t>(c.w) * 4;
    for (int y = 0; y < c.h; ++y) {
        const uint8_t* src_row = src.data() + (static_cast<size_t>(c.y + y) * img_w + c.x) * 4;
        uint8_t* dst_row = cropped.data() + static_cast<size_t>(y) * row_bytes;
        std::memcpy(dst_row, src_row, row_bytes);
    }
    out = std::move(cropped);
    out_w = c.w;
    out_h = c.h;
    return true;
}

// ---------------------------------------------------------------------------
// Interaction, Geometry & Hit-Testing
// ---------------------------------------------------------------------------

PointF DefaultCurveControlPoint(float x1, float y1, float x2, float y2) {
    const float mx = (x1 + x2) * 0.5f;
    const float my = (y1 + y2) * 0.5f;
    const float dx = x2 - x1;
    const float dy = y2 - y1;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len <= 1e-4f) return {mx, my};
    const float offset = len * 0.22f;
    return {mx - (dy / len) * offset, my + (dx / len) * offset};
}

BoundsF GetAnnotationBounds(const AnnotationItem& item) {
    switch (item.kind) {
    case AnnotationKind::Arrow: {
        float min_x = std::min(item.x1, item.x2);
        float max_x = std::max(item.x1, item.x2);
        float min_y = std::min(item.y1, item.y2);
        float max_y = std::max(item.y1, item.y2);
        if (item.arrow_style == ArrowStyle::Curved) {
            min_x = std::min(min_x, item.ctrl_x);
            max_x = std::max(max_x, item.ctrl_x);
            min_y = std::min(min_y, item.ctrl_y);
            max_y = std::max(max_y, item.ctrl_y);
        } else if (item.arrow_style == ArrowStyle::Callout) {
            const BoundsF bubble = EstimateCalloutBubbleBounds(item);
            min_x = std::min(min_x, bubble.x);
            max_x = std::max(max_x, bubble.x + bubble.w);
            min_y = std::min(min_y, bubble.y);
            max_y = std::max(max_y, bubble.y + bubble.h);
        }
        return {min_x, min_y, max_x - min_x, max_y - min_y};
    }

    case AnnotationKind::Shape:
    case AnnotationKind::FillBox:
        return NormalizedRect(item.x1, item.y1, item.x2, item.y2);

    case AnnotationKind::Highlighter:
    case AnnotationKind::Freehand: {
        if (item.points.empty()) {
            return NormalizedRect(item.x1, item.y1, item.x2, item.y2);
        }
        float min_x = item.points[0].x;
        float max_x = item.points[0].x;
        float min_y = item.points[0].y;
        float max_y = item.points[0].y;
        for (const auto& p : item.points) {
            min_x = std::min(min_x, p.x);
            max_x = std::max(max_x, p.x);
            min_y = std::min(min_y, p.y);
            max_y = std::max(max_y, p.y);
        }
        return {min_x, min_y, max_x - min_x, max_y - min_y};
    }

    case AnnotationKind::Text:
        return EstimateTextBounds(item);

    case AnnotationKind::StepBadge: {
        const float r = StepBadgeRadius(item);
        return {item.x1 - r, item.y1 - r, r * 2.0f, r * 2.0f};
    }

    case AnnotationKind::FloodFill:
        return {item.x1 - 10.0f, item.y1 - 10.0f, 20.0f, 20.0f};
    }
    return {};
}

int HitTestAnnotation(
    const std::vector<AnnotationItem>& items,
    float img_x,
    float img_y,
    float hit_margin
) {
    for (int i = static_cast<int>(items.size()) - 1; i >= 0; --i) {
        if (HitTestSingle(items[static_cast<size_t>(i)], img_x, img_y, hit_margin)) {
            return i;
        }
    }
    return -1;
}

HandleKind HitTestHandle(
    const AnnotationItem& item,
    float img_x,
    float img_y,
    float handle_radius
) {
    if (!item.visible) return HandleKind::None;
    const float r = std::max(2.0f, handle_radius);
    const float r2 = r * r;

    auto near_pt = [&](float hx, float hy) {
        return DistanceSq(img_x, img_y, hx, hy) <= r2;
    };

    if (item.kind == AnnotationKind::Arrow) {
        if (near_pt(item.x1, item.y1)) return HandleKind::Start;
        if (near_pt(item.x2, item.y2)) return HandleKind::End;
        if (item.arrow_style == ArrowStyle::Curved && near_pt(item.ctrl_x, item.ctrl_y)) {
            return HandleKind::Control;
        }
    } else if (item.kind == AnnotationKind::Highlighter && item.points.empty()) {
        if (near_pt(item.x1, item.y1)) return HandleKind::Start;
        if (near_pt(item.x2, item.y2)) return HandleKind::End;
    } else if (item.kind == AnnotationKind::Shape || item.kind == AnnotationKind::FillBox ||
               item.kind == AnnotationKind::Text) {
        const BoundsF b = (item.kind == AnnotationKind::Text)
            ? EstimateTextBounds(item)
            : NormalizedRect(item.x1, item.y1, item.x2, item.y2);
        if (near_pt(b.x, b.y)) return HandleKind::TopLeft;
        if (near_pt(b.x + b.w, b.y)) return HandleKind::TopRight;
        if (near_pt(b.x, b.y + b.h)) return HandleKind::BottomLeft;
        if (near_pt(b.x + b.w, b.y + b.h)) return HandleKind::BottomRight;
    }

    if (HitTestSingle(item, img_x, img_y, r)) {
        return HandleKind::Move;
    }
    return HandleKind::None;
}

void MoveAnnotation(AnnotationItem& item, float dx, float dy) {
    item.x1 += dx;
    item.y1 += dy;
    item.x2 += dx;
    item.y2 += dy;
    item.ctrl_x += dx;
    item.ctrl_y += dy;
    for (auto& pt : item.points) {
        pt.x += dx;
        pt.y += dy;
    }
}

void ResizeAnnotation(AnnotationItem& item, HandleKind handle, float new_x, float new_y) {
    switch (handle) {
    case HandleKind::Start:
        item.x1 = new_x;
        item.y1 = new_y;
        break;
    case HandleKind::End:
        item.x2 = new_x;
        item.y2 = new_y;
        break;
    case HandleKind::Control:
        item.ctrl_x = new_x;
        item.ctrl_y = new_y;
        break;
    case HandleKind::TopLeft:
    case HandleKind::TopRight:
    case HandleKind::BottomLeft:
    case HandleKind::BottomRight: {
        BoundsF b = (item.kind == AnnotationKind::Text)
            ? EstimateTextBounds(item)
            : NormalizedRect(item.x1, item.y1, item.x2, item.y2);
        float lx = b.x;
        float ly = b.y;
        float rx = b.x + b.w;
        float ry = b.y + b.h;
        if (handle == HandleKind::TopLeft) {
            lx = new_x;
            ly = new_y;
        } else if (handle == HandleKind::TopRight) {
            rx = new_x;
            ly = new_y;
        } else if (handle == HandleKind::BottomLeft) {
            lx = new_x;
            ry = new_y;
        } else {
            rx = new_x;
            ry = new_y;
        }
        item.x1 = std::min(lx, rx);
        item.y1 = std::min(ly, ry);
        item.x2 = std::max(lx, rx);
        item.y2 = std::max(ly, ry);
        break;
    }
    case HandleKind::Move:
    case HandleKind::None:
    default:
        break;
    }
}

int NextStepBadgeNumber(const std::vector<AnnotationItem>& items) {
    int max_num = 0;
    for (const auto& item : items) {
        if (item.kind == AnnotationKind::StepBadge) {
            max_num = std::max(max_num, item.step_number);
        }
    }
    return max_num + 1;
}

// ---------------------------------------------------------------------------
// Unified 50-Step Studio History
// ---------------------------------------------------------------------------

void StudioHistory::Record(const StudioSnapshot& current) {
    if (!undo_.empty() && SameSnapshot(undo_.back(), current)) {
        return;
    }
    undo_.push_back(current);
    if (undo_.size() > kLimit) undo_.erase(undo_.begin());
    redo_.clear();
}

bool StudioHistory::Undo(StudioSnapshot& current) {
    if (undo_.empty()) return false;
    redo_.push_back(current);
    if (redo_.size() > kLimit) redo_.erase(redo_.begin());
    current = undo_.back();
    undo_.pop_back();
    return true;
}

bool StudioHistory::Redo(StudioSnapshot& current) {
    if (redo_.empty()) return false;
    undo_.push_back(current);
    if (undo_.size() > kLimit) undo_.erase(undo_.begin());
    current = redo_.back();
    redo_.pop_back();
    return true;
}

void StudioHistory::Record(const std::vector<PS_Region>& regions) {
    StudioSnapshot snap;
    snap.regions = regions;
    Record(snap);
}

bool StudioHistory::Undo(std::vector<PS_Region>& regions) {
    StudioSnapshot cur;
    cur.regions = regions;
    if (!Undo(cur)) return false;
    regions = std::move(cur.regions);
    return true;
}

bool StudioHistory::Redo(std::vector<PS_Region>& regions) {
    StudioSnapshot cur;
    cur.regions = regions;
    if (!Redo(cur)) return false;
    regions = std::move(cur.regions);
    return true;
}

void StudioHistory::Reset() {
    undo_.clear();
    redo_.clear();
}

// ---------------------------------------------------------------------------
// Rendering & Immutable 3-Stage DSGVO Export Pipeline
// ---------------------------------------------------------------------------

bool CompositeAnnotationsOntoBgra(
    std::vector<uint8_t>& bgra,
    int img_w,
    int img_h,
    const std::vector<AnnotationItem>& annotations
) {
    if (img_w <= 0 || img_h <= 0) return false;
    const size_t needed = static_cast<size_t>(img_w) * static_cast<size_t>(img_h) * 4;
    if (bgra.size() < needed) return false;
    if (annotations.empty()) return true;

    const int stride = img_w * 4;
    size_t idx = 0;
    while (idx < annotations.size()) {
        if (!annotations[idx].visible) {
            ++idx;
            continue;
        }
        if (annotations[idx].kind == AnnotationKind::FloodFill) {
            const auto& ff = annotations[idx];
            const int sx = static_cast<int>(std::lround(ff.x1));
            const int sy = static_cast<int>(std::lround(ff.y1));
            // Out-of-bounds seed is safely ignored without failing the export.
            if (sx >= 0 && sx < img_w && sy >= 0 && sy < img_h) {
                ApplyFloodFillInPlace(
                    bgra,
                    img_w,
                    img_h,
                    sx,
                    sy,
                    ff.color_argb,
                    ff.fill_tolerance,
                    ClampOpacity(ff.opacity)
                );
            }
            ++idx;
            continue;
        }

        // Render contiguous vector batch with a fresh GDI+ Bitmap/Graphics wrapping `bgra`
        // so pixel-level FloodFill layers strictly preserve Z-order with zero cache drift.
        {
            Gdiplus::Bitmap bmp(img_w, img_h, stride, PixelFormat32bppARGB, bgra.data());
            if (bmp.GetLastStatus() != Gdiplus::Ok) return false;
            Gdiplus::Graphics g(&bmp);
            if (g.GetLastStatus() != Gdiplus::Ok) return false;
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

            while (idx < annotations.size() && annotations[idx].kind != AnnotationKind::FloodFill) {
                const auto& item = annotations[idx++];
                if (!item.visible) continue;
                switch (item.kind) {
                case AnnotationKind::Arrow:
                    RenderArrow(g, item);
                    break;
                case AnnotationKind::Shape:
                    RenderShape(g, item, img_w, img_h);
                    break;
                case AnnotationKind::Highlighter:
                    RenderHighlighter(g, item);
                    break;
                case AnnotationKind::Freehand:
                    RenderFreehand(g, item);
                    break;
                case AnnotationKind::Text:
                    RenderText(g, item);
                    break;
                case AnnotationKind::StepBadge:
                    RenderStepBadge(g, item);
                    break;
                case AnnotationKind::FillBox:
                    RenderFillBox(g, item);
                    break;
                case AnnotationKind::FloodFill:
                    break;
                }
            }
            g.Flush(Gdiplus::FlushIntentionSync);
        }
    }

    // Keep alpha channel strictly opaque on exported BGRA buffers.
    for (size_t i = 3; i < needed; i += 4) {
        bgra[i] = 255;
    }
    return true;
}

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
) {
    // Stage 1: Burn all DSGVO redactions FIRST (source PII is irreversibly destroyed here).
    std::vector<uint8_t> burned;
    if (!v2::RenderRedactedCopy(src, img_w, img_h, redaction_boxes, burned)) {
        return false;
    }

    // Stage 2: Composite vector annotations & FloodFill ONLY onto already-burned pixels.
    if (!CompositeAnnotationsOntoBgra(burned, img_w, img_h, annotations)) {
        return false;
    }

    // Stage 3: Apply non-destructive crop (if active).
    if (!ApplyCropBgra(burned, img_w, img_h, crop, out, out_w, out_h)) {
        return false;
    }
    return true;
}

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
) {
    const std::vector<v2::Box> boxes = v2::BuildEffectBoxes(regions, img_w, img_h, src);
    return RenderFinalStudioExport(src, img_w, img_h, boxes, annotations, crop, out, out_w, out_h);
}

} // namespace v3
} // namespace privateshot
