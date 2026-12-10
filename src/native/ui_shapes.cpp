#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "ui_shapes.h"

#include <algorithm>

namespace privateshot {
namespace ui {

namespace {

void AddRoundedRect(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
    const float d = std::min({r * 2.0f, w, h});
    if (d <= 0.5f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

} // namespace

void FillRoundRect(Gdiplus::Graphics& gr, float x, float y, float w, float h, float r, const Gdiplus::Color& col) {
    Gdiplus::GraphicsPath p;
    AddRoundedRect(p, x, y, w, h, r);
    Gdiplus::SolidBrush br(col);
    gr.FillPath(&br, &p);
}

void DrawRoundRect(Gdiplus::Graphics& gr, float x, float y, float w, float h, float r, const Gdiplus::Color& col, float width) {
    Gdiplus::GraphicsPath p;
    AddRoundedRect(p, x, y, w, h, r);
    Gdiplus::Pen pen(col, width);
    gr.DrawPath(&pen, &p);
}

} // namespace ui
} // namespace privateshot
