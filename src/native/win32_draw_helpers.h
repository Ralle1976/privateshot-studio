// GDI+ drawing helpers of the shell: rounded rectangles, the point-in-rectangle
// test and the vector icons.
// A part of the app's one translation unit: main_win32.cpp includes it in
// definition order, nothing else does.
#ifndef PRIVATESHOT_WIN32_DRAW_HELPERS_H
#define PRIVATESHOT_WIN32_DRAW_HELPERS_H

namespace {

void AddRoundedRect(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
    float d = std::min({r * 2.0f, w, h});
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

void FillRoundRect(Gdiplus::Graphics& gr, float x, float y, float w, float h, float r, const Gdiplus::Color& col) {
    Gdiplus::GraphicsPath p;
    AddRoundedRect(p, x, y, w, h, r);
    Gdiplus::SolidBrush br(col);
    gr.FillPath(&br, &p);
}

void DrawRoundRect(Gdiplus::Graphics& gr, float x, float y, float w, float h, float r, const Gdiplus::Color& col, float width = 1.0f) {
    Gdiplus::GraphicsPath p;
    AddRoundedRect(p, x, y, w, h, r);
    Gdiplus::Pen pen(col, width);
    gr.DrawPath(&pen, &p);
}

bool ContainsPoint(const Gdiplus::RectF& r, float x, float y) {
    return x >= r.X && x <= (r.X + r.Width) && y >= r.Y && y <= (r.Y + r.Height);
}

void DrawVectorIcon(Gdiplus::Graphics& gr, int id, float cx, float cy, float sz, const Gdiplus::Color& col, bool extra_flag = false) {
    Gdiplus::Pen pen(col, std::max(1.8f, sz * 0.11f));
    pen.SetLineCap(Gdiplus::LineCapRound, Gdiplus::LineCapRound, Gdiplus::DashCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    float r = sz * 0.5f;

    if (id == ID_BTN_CAPTURE) {
        float c = r * 0.48f;
        gr.DrawLine(&pen, cx - r, cy - c, cx - r, cy - r);
        gr.DrawLine(&pen, cx - r, cy - r, cx - c, cy - r);
        gr.DrawLine(&pen, cx + c, cy - r, cx + r, cy - r);
        gr.DrawLine(&pen, cx + r, cy - r, cx + r, cy - c);
        gr.DrawLine(&pen, cx - r, cy + c, cx - r, cy + r);
        gr.DrawLine(&pen, cx - r, cy + r, cx - c, cy + r);
        gr.DrawLine(&pen, cx + c, cy + r, cx + r, cy + r);
        gr.DrawLine(&pen, cx + r, cy + r, cx + r, cy + c);
        gr.DrawLine(&pen, cx - r * 0.38f, cy, cx + r * 0.38f, cy);
        gr.DrawLine(&pen, cx, cy - r * 0.38f, cx, cy + r * 0.38f);
    } else if (id == ID_BTN_CAPTURE_DELAY) {
        float cr = r * 0.78f;
        gr.DrawEllipse(&pen, cx - cr, cy - cr + 1.5f, cr * 2.0f, cr * 2.0f);
        gr.DrawLine(&pen, cx - r * 0.3f, cy - r, cx + r * 0.3f, cy - r);
        gr.DrawLine(&pen, cx, cy - r, cx, cy - cr + 1.5f);
        gr.DrawLine(&pen, cx, cy + 1.5f, cx, cy - cr * 0.45f + 1.5f);
        gr.DrawLine(&pen, cx, cy + 1.5f, cx + cr * 0.45f, cy + 1.5f);
    } else if (id == ID_BTN_CAPTURE_FULL) {
        float mw = sz * 0.96f;
        float mh = sz * 0.68f;
        gr.DrawRectangle(&pen, cx - mw * 0.5f, cy - r + 1.0f, mw, mh);
        gr.DrawLine(&pen, cx, cy - r + 1.0f + mh, cx, cy + r - 1.5f);
        gr.DrawLine(&pen, cx - r * 0.5f, cy + r - 1.5f, cx + r * 0.5f, cy + r - 1.5f);
    } else if (id == ID_BTN_DEMO) {
        float dw = sz * 0.76f;
        float dh = sz * 0.94f;
        float x0 = cx - dw * 0.5f, y0 = cy - dh * 0.5f;
        Gdiplus::PointF pts[5] = {
            {x0, y0}, {x0 + dw * 0.65f, y0}, {x0 + dw, y0 + dh * 0.32f},
            {x0 + dw, y0 + dh}, {x0, y0 + dh}
        };
        gr.DrawPolygon(&pen, pts, 5);
        gr.DrawLine(&pen, x0 + 3.0f, cy, x0 + dw - 3.0f, cy);
        gr.DrawLine(&pen, x0 + 3.0f, cy + sz * 0.22f, x0 + dw - 4.0f, cy + sz * 0.22f);
    } else if (id == ID_BTN_REDACT_AMBIG || id == ID_BTN_REDACT_FIRSTNAMES) {
        Gdiplus::PointF pts[6] = {
            {cx, cy - r},
            {cx + r * 0.85f, cy - r * 0.55f},
            {cx + r * 0.72f, cy + r * 0.35f},
            {cx, cy + r},
            {cx - r * 0.72f, cy + r * 0.35f},
            {cx - r * 0.85f, cy - r * 0.55f}
        };
        gr.DrawPolygon(&pen, pts, 6);
        gr.DrawLine(&pen, cx - r * 0.35f, cy, cx - r * 0.05f, cy + r * 0.35f);
        gr.DrawLine(&pen, cx - r * 0.05f, cy + r * 0.35f, cx + r * 0.42f, cy - r * 0.35f);
    } else if (id == ID_BTN_TOGGLE_SAFE) {
        gr.DrawArc(&pen, cx - r, cy - r * 0.65f, sz, sz * 0.65f, 195.0f, 150.0f);
        gr.DrawArc(&pen, cx - r, cy - r * 0.65f, sz, sz * 0.65f, 15.0f, 150.0f);
        gr.DrawEllipse(&pen, cx - r * 0.28f, cy - r * 0.28f, r * 0.56f, r * 0.56f);
        if (!extra_flag) {
            gr.DrawLine(&pen, cx - r * 0.75f, cy + r * 0.65f, cx + r * 0.75f, cy - r * 0.65f);
        }
    } else if (id == ID_BTN_SAVE) {
        gr.DrawLine(&pen, cx, cy - r * 0.85f, cx, cy + r * 0.35f);
        gr.DrawLine(&pen, cx - r * 0.45f, cy - r * 0.05f, cx, cy + r * 0.42f);
        gr.DrawLine(&pen, cx + r * 0.45f, cy - r * 0.05f, cx, cy + r * 0.42f);
        gr.DrawLine(&pen, cx - r * 0.85f, cy + r * 0.45f, cx - r * 0.85f, cy + r * 0.85f);
        gr.DrawLine(&pen, cx - r * 0.85f, cy + r * 0.85f, cx + r * 0.85f, cy + r * 0.85f);
        gr.DrawLine(&pen, cx + r * 0.85f, cy + r * 0.85f, cx + r * 0.85f, cy + r * 0.45f);
    } else if (id == ID_BTN_WIPE) {
        float bw = sz * 0.68f;
        gr.DrawLine(&pen, cx - r * 0.85f, cy - r * 0.55f, cx + r * 0.85f, cy - r * 0.55f);
        gr.DrawLine(&pen, cx - r * 0.35f, cy - r * 0.88f, cx + r * 0.35f, cy - r * 0.88f);
        gr.DrawRectangle(&pen, cx - bw * 0.5f, cy - r * 0.55f, bw, sz * 0.74f);
        gr.DrawLine(&pen, cx - r * 0.22f, cy - r * 0.15f, cx - r * 0.22f, cy + r * 0.55f);
        gr.DrawLine(&pen, cx + r * 0.22f, cy - r * 0.15f, cx + r * 0.22f, cy + r * 0.55f);
    } else if (id == ID_BTN_ZOOM_OUT) {
        gr.DrawLine(&pen, cx - r * 0.65f, cy, cx + r * 0.65f, cy);
    } else if (id == ID_BTN_ZOOM_IN) {
        gr.DrawLine(&pen, cx - r * 0.65f, cy, cx + r * 0.65f, cy);
        gr.DrawLine(&pen, cx, cy - r * 0.65f, cx, cy + r * 0.65f);
    } else if (id == ID_BTN_HELP) {
        gr.DrawEllipse(&pen, cx - r * 0.85f, cy - r * 0.85f, sz * 0.85f, sz * 0.85f);
        gr.DrawArc(&pen, cx - r * 0.35f, cy - r * 0.55f, r * 0.7f, r * 0.55f, 180.0f, 220.0f);
        gr.DrawLine(&pen, cx, cy + r * 0.02f, cx, cy + r * 0.28f);
        Gdiplus::SolidBrush dotB(col);
        gr.FillEllipse(&dotB, cx - 1.5f, cy + r * 0.45f, 3.0f, 3.0f);
    } else if (id == ID_BTN_COMPACT) {
        gr.DrawRectangle(&pen, cx - r * 0.85f, cy - r * 0.75f, sz * 0.85f, r * 0.45f);
        gr.DrawLine(&pen, cx, cy + r * 0.1f, cx, cy + r * 0.75f);
        gr.DrawLine(&pen, cx - r * 0.38f, cy + r * 0.35f, cx, cy);
        gr.DrawLine(&pen, cx + r * 0.38f, cy + r * 0.35f, cx, cy);
    } else if (id == ID_SLIDER_OPEN_EDITOR) {
        gr.DrawRectangle(&pen, cx - r * 0.85f, cy - r * 0.72f, sz * 0.85f, sz * 0.72f);
        gr.DrawLine(&pen, cx - r * 0.85f, cy - r * 0.25f, cx + r * 0.85f, cy - r * 0.25f);
        gr.DrawLine(&pen, cx - r * 0.45f, cy + r * 0.22f, cx + r * 0.45f, cy + r * 0.22f);
    } else if (id == ID_BTN_DEEPSCAN) {
        // 4-point multimodal AI spark + corner scan brackets
        Gdiplus::PointF spark[8] = {
            {cx, cy - r * 0.88f}, {cx + r * 0.24f, cy - r * 0.24f},
            {cx + r * 0.88f, cy}, {cx + r * 0.24f, cy + r * 0.24f},
            {cx, cy + r * 0.88f}, {cx - r * 0.24f, cy + r * 0.24f},
            {cx - r * 0.88f, cy}, {cx - r * 0.24f, cy - r * 0.24f}
        };
        gr.DrawPolygon(&pen, spark, 8);
        Gdiplus::SolidBrush dotB(col);
        gr.FillEllipse(&dotB, cx - 1.8f, cy - 1.8f, 3.6f, 3.6f);
    } else if (id == ID_BTN_THEME) {
        // Contrast / Accessibility split-circle icon (universal WCAG / contrast symbol)
        float cr = r * 0.82f;
        gr.DrawEllipse(&pen, cx - cr, cy - cr, cr * 2.0f, cr * 2.0f);
        Gdiplus::GraphicsPath half;
        half.AddArc(cx - cr, cy - cr, cr * 2.0f, cr * 2.0f, 90.0f, 180.0f);
        half.CloseFigure();
        Gdiplus::SolidBrush hb(col);
        gr.FillPath(&hb, &half);
    } else if (id == ID_BTN_ABOUT) {
        // Clean Information (i) circle icon
        float cr = r * 0.84f;
        gr.DrawEllipse(&pen, cx - cr, cy - cr, cr * 2.0f, cr * 2.0f);
        gr.DrawLine(&pen, cx, cy - r * 0.08f, cx, cy + r * 0.44f);
        Gdiplus::SolidBrush dotB(col);
        gr.FillEllipse(&dotB, cx - 1.6f, cy - r * 0.48f, 3.2f, 3.2f);
    } else if (id == ID_BTN_SHORTCUTS_AI) {
        // Keyboard keycap + neural node spark icon
        float kw = sz * 0.90f, kh = sz * 0.68f;
        gr.DrawRectangle(&pen, cx - kw * 0.5f, cy - kh * 0.5f + 1.0f, kw, kh);
        gr.DrawLine(&pen, cx - r * 0.42f, cy + 1.0f, cx + r * 0.42f, cy + 1.0f);
        Gdiplus::SolidBrush dotB(col);
        gr.FillEllipse(&dotB, cx - r * 0.48f, cy - r * 0.28f, 2.8f, 2.8f);
        gr.FillEllipse(&dotB, cx - 1.4f, cy - r * 0.28f, 2.8f, 2.8f);
        gr.FillEllipse(&dotB, cx + r * 0.48f - 2.8f, cy - r * 0.28f, 2.8f, 2.8f);
    } else if (id == ID_BTN_LEARN_NOW) {
        // Spark / neural node ring + checkmark for instant System-1 pattern commit
        float cr = r * 0.84f;
        gr.DrawEllipse(&pen, cx - cr, cy - cr, cr * 2.0f, cr * 2.0f);
        Gdiplus::PointF chk[3] = {
            { cx - r * 0.42f, cy + r * 0.04f },
            { cx - r * 0.10f, cy + r * 0.36f },
            { cx + r * 0.46f, cy - r * 0.32f }
        };
        gr.DrawLines(&pen, chk, 3);
    } else if (id == ID_BTN_MORE_MENU) {
        // 3 horizontal slider bars + subtle tuning dots for "Ansicht & Mehr"
        float x1 = cx - r * 0.78f;
        float x2 = cx + r * 0.78f;
        float dy = r * 0.48f;
        gr.DrawLine(&pen, x1, cy - dy, x2, cy - dy);
        gr.DrawLine(&pen, x1, cy,      x2, cy);
        gr.DrawLine(&pen, x1, cy + dy, x2, cy + dy);
        Gdiplus::SolidBrush knob(col);
        float kr = std::max(2.2f, sz * 0.13f);
        gr.FillEllipse(&knob, cx - r * 0.32f - kr, cy - dy - kr, kr * 2.0f, kr * 2.0f);
        gr.FillEllipse(&knob, cx + r * 0.32f - kr, cy - kr,      kr * 2.0f, kr * 2.0f);
        gr.FillEllipse(&knob, cx - r * 0.12f - kr, cy + dy - kr, kr * 2.0f, kr * 2.0f);
    } else if (id == ID_BTN_PROTECT_LEVELS) {
        const bool all_on = (g_cat_mask & PS_CAT_ALL) == PS_CAT_ALL;
        Gdiplus::PointF sh[6] = {
            {cx, cy - r * 0.90f},
            {cx + r * 0.80f, cy - r * 0.56f},
            {cx + r * 0.68f, cy + r * 0.28f},
            {cx, cy + r * 0.92f},
            {cx - r * 0.68f, cy + r * 0.28f},
            {cx - r * 0.80f, cy - r * 0.56f}
        };
        gr.DrawPolygon(&pen, sh, 6);
        if (all_on) {
            Gdiplus::PointF chk[3] = {
                { cx - r * 0.36f, cy + r * 0.02f },
                { cx - r * 0.08f, cy + r * 0.34f },
                { cx + r * 0.42f, cy - r * 0.28f }
            };
            gr.DrawLines(&pen, chk, 3);
        } else {
            gr.DrawLine(&pen, cx, cy - r * 0.36f, cx, cy + r * 0.14f);
            Gdiplus::SolidBrush dotB(col);
            gr.FillEllipse(&dotB, cx - 1.6f, cy + r * 0.30f, 3.2f, 3.2f);
        }
    } else if (id == ID_TAB_EDITOR) {
        float mw = sz * 0.90f, mh = sz * 0.68f;
        gr.DrawRectangle(&pen, cx - mw * 0.5f, cy - mh * 0.5f, mw, mh);
        gr.DrawLine(&pen, cx - r * 0.30f, cy, cx + r * 0.30f, cy);
        gr.DrawLine(&pen, cx, cy - r * 0.30f, cx, cy + r * 0.30f);
    } else if (id == ID_TAB_GUARD) {
        Gdiplus::PointF sh[6] = {
            {cx, cy - r * 0.92f},
            {cx + r * 0.82f, cy - r * 0.54f},
            {cx + r * 0.70f, cy + r * 0.30f},
            {cx, cy + r * 0.92f},
            {cx - r * 0.70f, cy + r * 0.30f},
            {cx - r * 0.82f, cy - r * 0.54f}
        };
        gr.DrawPolygon(&pen, sh, 6);
        gr.DrawEllipse(&pen, cx - r * 0.28f, cy - r * 0.28f, r * 0.56f, r * 0.56f);
    } else if (id == ID_BTN_STYLE_BLACK) {
        // Filled square with a diagonal cut: opaque blackout
        Gdiplus::SolidBrush styleBr(col);
        gr.FillRectangle(&styleBr, cx - r * 0.72f, cy - r * 0.72f, sz * 0.72f, sz * 0.72f);
        Gdiplus::Pen cut(Gdiplus::Color(255, 255, 255, 255), 1.6f);
        gr.DrawLine(&cut, cx - r * 0.30f, cy + r * 0.72f, cx + r * 0.72f, cy - r * 0.30f);
    } else if (id == ID_BTN_STYLE_PIXELATE) {
        // 2 x 2 pixel blocks
        Gdiplus::SolidBrush styleBr(col);
        const float q = r * 0.52f;
        gr.FillRectangle(&styleBr, cx - r * 0.78f, cy - r * 0.78f, q, q);
        gr.FillRectangle(&styleBr, cx + r * 0.10f, cy - r * 0.78f, q, q);
        gr.FillRectangle(&styleBr, cx - r * 0.78f, cy + r * 0.10f, q, q);
        gr.FillRectangle(&styleBr, cx + r * 0.10f, cy + r * 0.10f, q, q);
    } else if (id == ID_BTN_STYLE_BLUR) {
        // Three wavy lines: gaussian smoothing
        gr.DrawArc(&pen, cx - r * 0.95f, cy - r * 0.70f, r * 0.95f, r * 0.50f, 200.0f, 140.0f);
        gr.DrawArc(&pen, cx - r * 0.48f, cy - r * 0.70f, r * 0.95f, r * 0.50f, 200.0f, 140.0f);
        gr.DrawArc(&pen, cx - r * 0.02f, cy - r * 0.70f, r * 0.95f, r * 0.50f, 200.0f, 140.0f);
        gr.DrawLine(&pen, cx - r * 0.85f, cy + r * 0.05f, cx + r * 0.85f, cy + r * 0.05f);
        gr.DrawLine(&pen, cx - r * 0.70f, cy + r * 0.45f, cx + r * 0.70f, cy + r * 0.45f);
    } else if (id == ID_BTN_AUTOMASK) {
        // Address bar + taskbar strip with an automatic mask tick
        gr.DrawRectangle(&pen, cx - r * 0.90f, cy - r * 0.78f, sz * 0.90f, r * 0.55f);
        gr.DrawLine(&pen, cx - r * 0.85f, cy + r * 0.30f, cx + r * 0.85f, cy + r * 0.30f);
        gr.DrawLine(&pen, cx - r * 0.85f, cy + r * 0.75f, cx + r * 0.85f, cy + r * 0.75f);
        Gdiplus::PointF chk[3] = {
            { cx - r * 0.30f, cy - r * 0.52f },
            { cx - r * 0.05f, cy - r * 0.26f },
            { cx + r * 0.38f, cy - r * 0.70f }
        };
        gr.DrawLines(&pen, chk, 3);
    } else if (id == ID_BTN_UNDO) {
        gr.DrawArc(&pen, cx - r * 0.80f, cy - r * 0.60f, sz * 0.80f, r * 0.95f, 150.0f, 220.0f);
        gr.DrawLine(&pen, cx - r * 0.80f, cy - r * 0.60f, cx - r * 0.80f, cy - r * 0.10f);
        gr.DrawLine(&pen, cx - r * 0.80f, cy - r * 0.60f, cx - r * 0.30f, cy - r * 0.60f);
    } else if (id == ID_BTN_REDO) {
        gr.DrawArc(&pen, cx - r * 0.15f, cy - r * 0.60f, sz * 0.80f, r * 0.95f, 200.0f, 220.0f);
        gr.DrawLine(&pen, cx + r * 0.78f, cy - r * 0.60f, cx + r * 0.78f, cy - r * 0.10f);
        gr.DrawLine(&pen, cx + r * 0.78f, cy - r * 0.60f, cx + r * 0.28f, cy - r * 0.60f);
    } else if (id == ID_BTN_CLIPBOARD) {
        gr.DrawRectangle(&pen, cx - r * 0.62f, cy - r * 0.72f, r * 1.10f, sz * 0.86f);
        gr.DrawRectangle(&pen, cx - r * 0.30f, cy - r * 0.90f, r * 0.60f, r * 0.36f);
        Gdiplus::SolidBrush clip(col);
        gr.FillRectangle(&clip, cx - r * 0.28f, cy - r * 0.42f, r * 0.56f, r * 0.10f);
    } else if (id == ID_BTN_QUICK_SAVE) {
        gr.DrawLine(&pen, cx, cy - r * 0.85f, cx, cy + r * 0.20f);
        gr.DrawLine(&pen, cx - r * 0.42f, cy - r * 0.18f, cx, cy + r * 0.26f);
        gr.DrawLine(&pen, cx + r * 0.42f, cy - r * 0.18f, cx, cy + r * 0.26f);
        gr.DrawLine(&pen, cx - r * 0.80f, cy + r * 0.45f, cx - r * 0.80f, cy + r * 0.85f);
        gr.DrawLine(&pen, cx - r * 0.80f, cy + r * 0.85f, cx + r * 0.80f, cy + r * 0.85f);
        gr.DrawLine(&pen, cx + r * 0.80f, cy + r * 0.85f, cx + r * 0.80f, cy + r * 0.45f);
    } else if (id == ID_BTN_CAPTURE_ACTIVE) {
        gr.DrawRectangle(&pen, cx - r * 0.85f, cy - r * 0.85f, sz * 0.85f, sz * 0.62f);
        gr.DrawLine(&pen, cx, cy + r * 0.10f, cx, cy + r * 0.80f);
        Gdiplus::PointF cur[3] = {
            { cx + r * 0.10f, cy + r * 0.25f },
            { cx + r * 0.80f, cy + r * 0.58f },
            { cx + r * 0.42f, cy + r * 0.62f }
        };
        Gdiplus::SolidBrush curBr(col);
        gr.FillPolygon(&curBr, cur, 3);
    } else if (id == ID_BTN_GUARD_COMMIT_REPLACE) {
        float dw = sz * 0.78f, dh = sz * 0.92f;
        gr.DrawRectangle(&pen, cx - dw * 0.5f, cy - dh * 0.5f, dw, dh);
        gr.DrawRectangle(&pen, cx - dw * 0.5f, cy - dh * 0.5f, dw, dh);
        Gdiplus::PointF chk[3] = {
            { cx - r * 0.32f, cy + r * 0.04f },
            { cx - r * 0.06f, cy + r * 0.32f },
            { cx + r * 0.36f, cy - r * 0.24f }
        };
        gr.DrawLines(&pen, chk, 3);
    } else if (id == ID_BTN_GUARD_BACK) {
        gr.DrawLine(&pen, cx + r * 0.72f, cy, cx - r * 0.68f, cy);
        gr.DrawLine(&pen, cx - r * 0.68f, cy, cx - r * 0.14f, cy - r * 0.52f);
        gr.DrawLine(&pen, cx - r * 0.68f, cy, cx - r * 0.14f, cy + r * 0.52f);
    }
}

} // namespace

#endif // PRIVATESHOT_WIN32_DRAW_HELPERS_H
