#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "snip_overlay.h"

#include "monitor_geometry.h"
#include "ui_shapes.h"

#include <algorithm>
#include <cstdio>
#include <wchar.h>

namespace privateshot {
namespace snip {
namespace {

// Draws the screen pixels of an area undimmed, framed like a selection, with the
// size pill at its top-left. `area` may extend over several monitors; each
// monitor shows its part. All sizes follow the monitor's scale `s`.
void PaintHighlight(Gdiplus::Graphics& gr, const OverlayState& st, const MonitorSurface& mon, const RECT& area) {
    const int off_x = mon.left - st.vx;
    const int off_y = mon.top - st.vy;
    const int ix1 = std::max(static_cast<int>(area.left) - off_x, 0);
    const int iy1 = std::max(static_cast<int>(area.top) - off_y, 0);
    const int ix2 = std::min(static_cast<int>(area.right) - off_x, mon.w);
    const int iy2 = std::min(static_cast<int>(area.bottom) - off_y, mon.h);
    if (ix2 <= ix1 || iy2 <= iy1) return;

    if (st.frozen != nullptr && !st.frozen->empty()) {
        // GDI+ only wraps the buffer; it does not write through the pointer.
        Gdiplus::Bitmap frozen(
            st.vw, st.vh, st.vw * 4, PixelFormat32bppARGB, const_cast<uint8_t*>(st.frozen->data())
        );
        gr.DrawImage(
            &frozen,
            Gdiplus::Rect(ix1, iy1, ix2 - ix1, iy2 - iy1),
            ix1 + off_x, iy1 + off_y, ix2 - ix1, iy2 - iy1,
            Gdiplus::UnitPixel
        );
    }

    const float s = mon.dpi;
    const float lx = static_cast<float>(area.left - off_x);
    const float ly = static_cast<float>(area.top - off_y);
    const float lw = static_cast<float>(area.right - area.left);
    const float lh = static_cast<float>(area.bottom - area.top);
    Gdiplus::Pen borderPen(Gdiplus::Color(255, 248, 250, 252), 2.0f);
    gr.DrawRectangle(&borderPen, lx, ly, lw, lh);
    Gdiplus::Pen innerPen(Gdiplus::Color(220, 30, 58, 95), 1.0f);
    if (lw > 2.0f && lh > 2.0f) gr.DrawRectangle(&innerPen, lx + 1.0f, ly + 1.0f, lw - 2.0f, lh - 2.0f);

    wchar_t size_text[64];
    swprintf_s(size_text, L"%d \u00D7 %d px", area.right - area.left, area.bottom - area.top);
    const float pill_w = 128.0f * s;
    const float pill_h = 26.0f * s;
    float pill_x = lx;
    if (pill_x + pill_w > static_cast<float>(mon.w)) pill_x = static_cast<float>(mon.w) - pill_w - 4.0f * s;
    if (pill_x < 4.0f * s) pill_x = 4.0f * s;
    float pill_y = (ly >= pill_h + 10.0f * s) ? (ly - pill_h - 6.0f * s) : (ly + 8.0f * s);
    if (pill_y < 4.0f * s) pill_y = 4.0f * s;
    // Opaque, so the size stays readable over any screen content.
    ui::FillRoundRect(gr, pill_x, pill_y, pill_w, pill_h, 6.0f * s, Gdiplus::Color(255, 28, 30, 34));
    ui::DrawRoundRect(gr, pill_x, pill_y, pill_w, pill_h, 6.0f * s, Gdiplus::Color(255, 148, 163, 184), 1.0f);
    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font f(&ff, 13.0f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::SolidBrush tb(Gdiplus::Color(255, 248, 250, 252));
    Gdiplus::StringFormat sf;
    sf.SetAlignment(Gdiplus::StringAlignmentCenter);
    sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    gr.DrawString(size_text, -1, &f, Gdiplus::RectF(pill_x, pill_y, pill_w, pill_h), &sf, &tb);
}

// Instruction bar at the top of the primary monitor, as wide as its text needs.
void PaintBanner(Gdiplus::Graphics& gr, const OverlayState& st, const MonitorSurface& mon) {
    const float s = mon.dpi;
    const wchar_t* text = st.region_only
        ? L"Bereich ziehen, in dem gescrollt wird   \u2022   Klick = Fenster   \u2022   Doppelklick = Monitor   \u2022   [Enter] = Alles   \u2022   [Esc] = Abbruch"
        : L"Ziehen = Bereich   \u2022   Klick = Fenster   \u2022   Doppelklick = Monitor   \u2022   [Enter] = Alles   \u2022   [Esc] = Abbruch";
    const float max_text_w = static_cast<float>(mon.w) - 88.0f * s;
    float font_px = 14.5f * s;
    float text_w = 0.0f;
    for (;;) {
        Gdiplus::FontFamily ff(L"Segoe UI");
        Gdiplus::Font bf(&ff, font_px, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::RectF box;
        gr.MeasureString(text, -1, &bf, Gdiplus::PointF(0.0f, 0.0f), &box);
        text_w = box.Width;
        // A narrow monitor gets smaller type down to a floor, never a wrapped line.
        if (text_w <= max_text_w || font_px <= 9.0f * s) break;
        font_px -= 0.5f;
    }
    const float banner_w = std::min(text_w + 48.0f * s, static_cast<float>(mon.w) - 40.0f * s);
    const float banner_h = 44.0f * s;
    const float banner_x = (static_cast<float>(mon.w) - banner_w) * 0.5f;
    const float banner_y = 18.0f * s;
    // Opaque, so the instructions stay readable over any screen content.
    ui::FillRoundRect(gr, banner_x, banner_y, banner_w, banner_h, 8.0f * s, Gdiplus::Color(255, 28, 30, 34));
    ui::DrawRoundRect(gr, banner_x, banner_y, banner_w, banner_h, 8.0f * s, Gdiplus::Color(255, 100, 116, 139), 1.2f * s);
    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font bf(&ff, font_px, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::SolidBrush btxt(Gdiplus::Color(255, 241, 245, 249));
    Gdiplus::StringFormat sf;
    sf.SetAlignment(Gdiplus::StringAlignmentCenter);
    sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sf.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
    gr.DrawString(text, -1, &bf, Gdiplus::RectF(banner_x, banner_y, banner_w, banner_h), &sf, &btxt);
}

} // namespace

void PaintOverlay(Gdiplus::Graphics& gr, const OverlayState& st, const MonitorSurface& mon) {
    gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    gr.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
    gr.Clear(Gdiplus::Color(255, 0, 0, 0));

    const int off_x = mon.left - st.vx;
    const int off_y = mon.top - st.vy;
    if (!st.dim.empty() && st.vw > 0 && st.vh > 0) {
        // GDI+ only wraps the buffer; it does not write through the pointer.
        Gdiplus::Bitmap dim(st.vw, st.vh, st.vw * 4, PixelFormat32bppARGB, const_cast<uint8_t*>(st.dim.data()));
        gr.DrawImage(
            &dim,
            Gdiplus::Rect(0, 0, mon.w, mon.h),
            off_x, off_y, mon.w, mon.h,
            Gdiplus::UnitPixel
        );
    }

    if (st.dragging) {
        const v2::Rect sel = v2::NormalizeRect(
            st.p_start.x, st.p_start.y, st.p_end.x, st.p_end.y
        );
        if (sel.w > 0 && sel.h > 0) {
            PaintHighlight(gr, st, mon, RECT{sel.x, sel.y, sel.x + sel.w, sel.y + sel.h});
        }
    } else if (st.hover_valid) {
        PaintHighlight(gr, st, mon, st.hover);
    }

    if (mon.primary) PaintBanner(gr, st, mon);
}

} // namespace snip
} // namespace privateshot
