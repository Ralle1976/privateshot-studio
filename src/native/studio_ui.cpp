#include "studio_ui.h"

#include "ui_text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace privateshot {
namespace v3 {
namespace {

void AddRR(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
    const float rad = std::max(0.0f, std::min(r, std::min(w, h) * 0.5f));
    const float d = rad * 2.0f;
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

void FillRR(Gdiplus::Graphics& gr, const Gdiplus::RectF& rc, float r, uint32_t argb) {
    if (rc.Width <= 0.5f || rc.Height <= 0.5f) return;
    Gdiplus::GraphicsPath p;
    AddRR(p, rc.X, rc.Y, rc.Width, rc.Height, r);
    Gdiplus::SolidBrush br{Gdiplus::Color(argb)};
    gr.FillPath(&br, &p);
}

void DrawRR(Gdiplus::Graphics& gr, const Gdiplus::RectF& rc, float r, uint32_t argb, float w = 1.0f) {
    if (rc.Width <= 0.5f || rc.Height <= 0.5f) return;
    Gdiplus::GraphicsPath p;
    AddRR(p, rc.X, rc.Y, rc.Width, rc.Height, r);
    Gdiplus::Pen pen{Gdiplus::Color(argb), w};
    gr.DrawPath(&pen, &p);
}

uint32_t WithAlpha(uint32_t argb, uint8_t a) {
    return (argb & 0x00FFFFFFu) | (static_cast<uint32_t>(a) << 24);
}

std::wstring ToWideUtf8(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], n);
    return out;
}

std::wstring FormatHexW(uint32_t argb) {
    const std::string h = FormatHexRgb(argb);
    return std::wstring(h.begin(), h.end());
}

std::wstring FormatRgbW(uint32_t argb) {
    const int r = static_cast<int>((argb >> 16) & 0xFFu);
    const int g = static_cast<int>((argb >> 8) & 0xFFu);
    const int b = static_cast<int>(argb & 0xFFu);
    wchar_t buf[36];
    swprintf_s(buf, L"RGB(%d, %d, %d)", r, g, b);
    return buf;
}

std::wstring CircledStepNumber(int n) {
    if (n >= 1 && n <= 20) {
        return std::wstring(1, static_cast<wchar_t>(0x2460 + (n - 1)));
    }
    return L"#" + std::to_wstring(n);
}

void DrawMiniEye(Gdiplus::Graphics& gr, float cx, float cy, float sz, uint32_t argb, bool visible) {
    Gdiplus::Pen pen{Gdiplus::Color(argb), 1.4f};
    pen.SetLineCap(Gdiplus::LineCapRound, Gdiplus::LineCapRound, Gdiplus::DashCapRound);
    const float rx = sz * 0.5f;
    const float ry = sz * 0.34f;
    gr.DrawArc(&pen, cx - rx, cy - ry, rx * 2.0f, ry * 2.0f, 195.0f, 150.0f);
    gr.DrawArc(&pen, cx - rx, cy - ry, rx * 2.0f, ry * 2.0f, 15.0f, 150.0f);
    if (visible) {
        Gdiplus::SolidBrush br{Gdiplus::Color(argb)};
        gr.FillEllipse(&br, cx - 2.2f, cy - 2.2f, 4.4f, 4.4f);
    } else {
        gr.DrawLine(&pen, cx - rx * 0.85f, cy + ry * 0.9f, cx + rx * 0.85f, cy - ry * 0.9f);
    }
}

void DrawMiniCross(Gdiplus::Graphics& gr, float cx, float cy, float sz, uint32_t argb) {
    Gdiplus::Pen pen{Gdiplus::Color(argb), 1.5f};
    pen.SetLineCap(Gdiplus::LineCapRound, Gdiplus::LineCapRound, Gdiplus::DashCapRound);
    const float r = sz * 0.34f;
    gr.DrawLine(&pen, cx - r, cy - r, cx + r, cy + r);
    gr.DrawLine(&pen, cx + r, cy - r, cx - r, cy + r);
}

void DrawHeaderGlyph(Gdiplus::Graphics& gr, int kind, float cx, float cy, float sz, uint32_t argb) {
    Gdiplus::Pen pen{Gdiplus::Color(argb), 1.55f};
    pen.SetLineCap(Gdiplus::LineCapRound, Gdiplus::LineCapRound, Gdiplus::DashCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    const float r = sz * 0.5f;
    switch (kind) {
    case 1: { // Undo curved arrow left
        gr.DrawArc(&pen, cx - r * 0.45f, cy - r * 0.35f, r * 1.25f, r * 1.1f, 250.0f, 185.0f);
        gr.DrawLine(&pen, cx - r * 0.55f, cy - r * 0.25f, cx - r * 0.1f, cy - r * 0.65f);
        gr.DrawLine(&pen, cx - r * 0.55f, cy - r * 0.25f, cx - r * 0.05f, cy + r * 0.15f);
        break;
    }
    case 2: { // Redo curved arrow right
        gr.DrawArc(&pen, cx - r * 0.8f, cy - r * 0.35f, r * 1.25f, r * 1.1f, 105.0f, 185.0f);
        gr.DrawLine(&pen, cx + r * 0.55f, cy - r * 0.25f, cx + r * 0.1f, cy - r * 0.65f);
        gr.DrawLine(&pen, cx + r * 0.55f, cy - r * 0.25f, cx + r * 0.05f, cy + r * 0.15f);
        break;
    }
    case 3: { // Minus
        gr.DrawLine(&pen, cx - r * 0.55f, cy, cx + r * 0.55f, cy);
        break;
    }
    case 4: { // Plus
        gr.DrawLine(&pen, cx - r * 0.55f, cy, cx + r * 0.55f, cy);
        gr.DrawLine(&pen, cx, cy - r * 0.55f, cx, cy + r * 0.55f);
        break;
    }
    case 5: { // Shield (PS Logo)
        Gdiplus::PointF pts[6] = {
            {cx, cy - r * 0.92f},
            {cx + r * 0.78f, cy - r * 0.54f},
            {cx + r * 0.68f, cy + r * 0.30f},
            {cx, cy + r * 0.92f},
            {cx - r * 0.68f, cy + r * 0.30f},
            {cx - r * 0.78f, cy - r * 0.54f},
        };
        gr.DrawPolygon(&pen, pts, 6);
        break;
    }
    default:
        break;
    }
}

std::wstring AnnotationLayerTitle(const AnnotationItem& a) {
    switch (a.kind) {
    case AnnotationKind::Arrow:
        switch (a.arrow_style) {
        case ArrowStyle::Curved: return L"Gebogener Pfeil";
        case ArrowStyle::DoubleHead: return L"Doppelpfeil";
        case ArrowStyle::Line: return L"Linie";
        case ArrowStyle::Callout:
            return a.text.empty() ? L"Callout-Pfeil" : (L"Callout: " + a.text);
        default: return L"Pfeil";
        }
    case AnnotationKind::Shape:
        switch (a.shape_style) {
        case ShapeStyle::RoundedRect: return L"Abgerundetes Rechteck";
        case ShapeStyle::Ellipse: return L"Ellipse";
        case ShapeStyle::Spotlight: return L"Spotlight-Fokus";
        default: return L"Rechteck";
        }
    case AnnotationKind::Highlighter: return L"Textmarker";
    case AnnotationKind::Freehand: return L"Freihand-Stift";
    case AnnotationKind::Text:
        return a.text.empty() ? L"Textbox" : (L"Text: " + a.text);
    case AnnotationKind::StepBadge:
        return L"Schritt " + CircledStepNumber(a.step_number);
    case AnnotationKind::FloodFill: return L"Farbeimer (Flood-Fill)";
    case AnnotationKind::FillBox: return L"Fl\u00E4chen-Box";
    }
    return L"Ebene";
}

StudioTool ToolForAnnotationKind(AnnotationKind k) {
    switch (k) {
    case AnnotationKind::Arrow: return StudioTool::Arrow;
    case AnnotationKind::Shape: return StudioTool::Shape;
    case AnnotationKind::Highlighter: return StudioTool::Highlighter;
    case AnnotationKind::Freehand: return StudioTool::Pen;
    case AnnotationKind::Text: return StudioTool::Text;
    case AnnotationKind::StepBadge: return StudioTool::StepBadge;
    case AnnotationKind::FloodFill:
    case AnnotationKind::FillBox: return StudioTool::Fill;
    }
    return StudioTool::Select;
}

} // namespace

StudioTheme MakeStudioTheme(bool dark_mode, int cvd_mode, bool show_patterns) {
    StudioTheme t{};
    t.dark_mode = dark_mode;
    t.cvd_mode = cvd_mode;
    t.show_patterns = show_patterns;

    if (dark_mode) {
        t.win_bg = 0xFF121418u;
        t.header_bg = 0xFF181B21u;
        t.context_bg = 0xFF1D2129u;
        t.rail_bg = 0xFF181B21u;
        t.canvas_well = 0xFF0E1014u;
        t.canvas_border = 0xFF262B35u;
        t.sidebar_bg = 0xFF181B21u;
        t.status_bg = 0xFF14171Cu;
        t.divider = 0xFF2A303Cu;

        t.surface_bg = 0xFF232833u;
        t.surface_hover = 0xFF2D3442u;
        t.surface_disabled = 0xFF191D24u;
        t.surface_border = 0xFF363E4Eu;

        t.accent_cyan = 0xFF06B6D4u;
        t.accent_cyan_bg = 0xFF133642u;
        t.accent_cyan_fg = 0xFF67E8F9u;

        t.primary_bg = 0xFF2563EBu;
        t.primary_hover = 0xFF1D4ED8u;
        t.primary_fg = 0xFFFFFFFFu;

        t.text_main = 0xFFF3F4F6u;
        t.text_sub = 0xFFCBD5E1u;
        t.text_muted = 0xFF94A3B8u;

        t.popover_bg = 0xFF1E232Du;
        t.popover_border = 0xFF3E4759u;
    } else {
        t.win_bg = 0xFFF1F5F9u;
        t.header_bg = 0xFFFFFFFFu;
        t.context_bg = 0xFFF8FAFCu;
        t.rail_bg = 0xFFFFFFFFu;
        t.canvas_well = 0xFFE2E8F0u;
        t.canvas_border = 0xFFCBD5E1u;
        t.sidebar_bg = 0xFFF8FAFCu;
        t.status_bg = 0xFFEDF2F7u;
        t.divider = 0xFFCBD5E1u;

        t.surface_bg = 0xFFFFFFFFu;
        t.surface_hover = 0xFFEFF6FFu;
        t.surface_disabled = 0xFFF1F5F9u;
        t.surface_border = 0xFFCBD5E1u;

        t.accent_cyan = 0xFF0284C7u;
        t.accent_cyan_bg = 0xFFE0F2FEu;
        t.accent_cyan_fg = 0xFF0369A1u;

        t.primary_bg = 0xFF1D4ED8u;
        t.primary_hover = 0xFF1E40AFu;
        t.primary_fg = 0xFFFFFFFFu;

        t.text_main = 0xFF0F172Au;
        t.text_sub = 0xFF334155u;
        t.text_muted = 0xFF475569u;

        t.popover_bg = 0xFFFFFFFFu;
        t.popover_border = 0xFF94A3B8u;
    }

    switch (cvd_mode) {
    case 1: // Protanopie
        t.redact_col = dark_mode ? 0xFF60A5FAu : 0xFF005AB5u;
        t.review_col = dark_mode ? 0xFFFBBF24u : 0xFFB45309u;
        t.safe_col = dark_mode ? 0xFF9CA3AFu : 0xFF475569u;
        t.cvd_short = L"Protanopie";
        t.cvd_legend = L"[\u25A0 Blau+Schraffur] Schw\u00E4rzen \u2022 [\u25B2 Gold] Pr\u00FCfen \u2022 [\u25CB Grau] Sicher";
        break;
    case 2: // Deuteranopie
        t.redact_col = dark_mode ? 0xFFFB923Cu : 0xFFC2410Cu;
        t.review_col = dark_mode ? 0xFF38BDF8u : 0xFF0369A1u;
        t.safe_col = dark_mode ? 0xFF9CA3AFu : 0xFF475569u;
        t.cvd_short = L"Deuteranopie";
        t.cvd_legend = L"[\u25A0 Zinnober] Schw\u00E4rzen \u2022 [\u25B2 Kobalt] Pr\u00FCfen \u2022 [\u25CB Grau] Sicher";
        break;
    case 3: // Tritanopie
        t.redact_col = dark_mode ? 0xFFF87171u : 0xFFB91C1Cu;
        t.review_col = dark_mode ? 0xFF2DD4BFu : 0xFF0F766Eu;
        t.safe_col = dark_mode ? 0xFF9CA3AFu : 0xFF475569u;
        t.cvd_short = L"Tritanopie";
        t.cvd_legend = L"[\u25A0 Karmin] Schw\u00E4rzen \u2022 [\u25B2 Petrol] Pr\u00FCfen \u2022 [\u25CB Grau] Sicher";
        break;
    case 4: // Monochrom
        t.redact_col = dark_mode ? 0xFFF3F4F6u : 0xFF111827u;
        t.review_col = dark_mode ? 0xFFD1D5DBu : 0xFF374151u;
        t.safe_col = dark_mode ? 0xFF9CA3AFu : 0xFF6B7280u;
        t.cvd_short = L"Monochrom";
        t.cvd_legend = L"[\u25A0 Schraffiert] Schw\u00E4rzen \u2022 [\u25B2 Gestrichelt] Pr\u00FCfen \u2022 [\u25CB Gepunktet] Sicher";
        break;
    default:
        t.redact_col = dark_mode ? 0xFFF87171u : 0xFFB91C1Cu;
        t.review_col = dark_mode ? 0xFFFBBF24u : 0xFFB45309u;
        t.safe_col = dark_mode ? 0xFF34D399u : 0xFF15803Du;
        t.cvd_short = L"Standard";
        t.cvd_legend = L"[\u25A0 Rot+Schraffur] Schw\u00E4rzen \u2022 [\u25B2 Ocker] Pr\u00FCfen \u2022 [\u25CB Gr\u00FCn] Sicher";
        break;
    }
    return t;
}

const wchar_t* StudioToolDisplayName(StudioTool tool) {
    switch (tool) {
    case StudioTool::Select: return L"Auswahl (V)";
    case StudioTool::Redact: return L"Datenschutz-Maske (M)";
    case StudioTool::Arrow: return L"Pfeile & Linien (A)";
    case StudioTool::Shape: return L"Formen (R)";
    case StudioTool::Highlighter: return L"Textmarker (H)";
    case StudioTool::Pen: return L"Freihand-Stift (P)";
    case StudioTool::Text: return L"Textbox (T)";
    case StudioTool::StepBadge: return L"Schritt-Nummern (N)";
    case StudioTool::Eyedropper: return L"Pipette (I)";
    case StudioTool::Fill: return L"Farbeimer (G)";
    case StudioTool::Crop: return L"Zuschneiden (C)";
    }
    return L"Werkzeug";
}

wchar_t StudioToolShortcutChar(StudioTool tool) {
    switch (tool) {
    case StudioTool::Select: return L'V';
    case StudioTool::Redact: return L'M';
    case StudioTool::Arrow: return L'A';
    case StudioTool::Shape: return L'R';
    case StudioTool::Highlighter: return L'H';
    case StudioTool::Pen: return L'P';
    case StudioTool::Text: return L'T';
    case StudioTool::StepBadge: return L'N';
    case StudioTool::Eyedropper: return L'I';
    case StudioTool::Fill: return L'G';
    case StudioTool::Crop: return L'C';
    }
    return L'V';
}

void AddRecentPipetteColor(StudioState& st, uint32_t argb) {
    const uint32_t opaque = (argb & 0x00FFFFFFu) | 0xFF000000u;
    st.recent_colors.erase(
        std::remove(st.recent_colors.begin(), st.recent_colors.end(), opaque),
        st.recent_colors.end()
    );
    st.recent_colors.insert(st.recent_colors.begin(), opaque);
    if (st.recent_colors.size() > 6) {
        st.recent_colors.resize(6);
    }
}

bool CopyTextToClipboardW(HWND owner, const std::wstring& text) {
    if (text.empty()) return false;
    bool opened = false;
    for (int i = 0; i < 6 && !opened; ++i) {
        opened = OpenClipboard(owner) != FALSE;
        if (!opened) Sleep(10);
    }
    if (!opened) return false;
    EmptyClipboard();
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!mem) {
        CloseClipboard();
        return false;
    }
    void* dst = GlobalLock(mem);
    if (dst) {
        std::memcpy(dst, text.c_str(), bytes);
        GlobalUnlock(mem);
        if (!SetClipboardData(CF_UNICODETEXT, mem)) {
            GlobalFree(mem);
            CloseClipboard();
            return false;
        }
    } else {
        GlobalFree(mem);
        CloseClipboard();
        return false;
    }
    CloseClipboard();
    return true;
}

void DrawStudioToolIcon(
    Gdiplus::Graphics& gr,
    StudioTool tool,
    float cx,
    float cy,
    float sz,
    const Gdiplus::Color& col
) {
    Gdiplus::Pen pen{col, std::max(1.5f, sz * 0.095f)};
    pen.SetLineCap(Gdiplus::LineCapRound, Gdiplus::LineCapRound, Gdiplus::DashCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    Gdiplus::SolidBrush br{col};
    const float r = sz * 0.44f;

    switch (tool) {
    case StudioTool::Select: {
        Gdiplus::PointF ptr[7] = {
            {cx - r * 0.55f, cy - r * 0.85f},
            {cx - r * 0.55f, cy + r * 0.72f},
            {cx - r * 0.10f, cy + r * 0.30f},
            {cx + r * 0.25f, cy + r * 0.90f},
            {cx + r * 0.48f, cy + r * 0.76f},
            {cx + r * 0.14f, cy + r * 0.18f},
            {cx + r * 0.72f, cy + r * 0.12f},
        };
        gr.DrawPolygon(&pen, ptr, 7);
        break;
    }
    case StudioTool::Redact: {
        // Privacy shield with solid blackout bar
        Gdiplus::PointF sh[6] = {
            {cx, cy - r * 0.92f},
            {cx + r * 0.82f, cy - r * 0.54f},
            {cx + r * 0.72f, cy + r * 0.32f},
            {cx, cy + r * 0.92f},
            {cx - r * 0.72f, cy + r * 0.32f},
            {cx - r * 0.82f, cy - r * 0.54f},
        };
        gr.DrawPolygon(&pen, sh, 6);
        gr.FillRectangle(&br, cx - r * 0.45f, cy - r * 0.15f, r * 0.90f, r * 0.34f);
        break;
    }
    case StudioTool::Arrow: {
        gr.DrawLine(&pen, cx - r * 0.78f, cy + r * 0.72f, cx + r * 0.74f, cy - r * 0.74f);
        gr.DrawLine(&pen, cx + r * 0.74f, cy - r * 0.74f, cx + r * 0.12f, cy - r * 0.72f);
        gr.DrawLine(&pen, cx + r * 0.74f, cy - r * 0.74f, cx + r * 0.72f, cy - r * 0.12f);
        break;
    }
    case StudioTool::Shape: {
        Gdiplus::GraphicsPath rp;
        AddRR(rp, cx - r * 0.85f, cy - r * 0.75f, r * 1.15f, r * 1.05f, 2.5f);
        gr.DrawPath(&pen, &rp);
        gr.DrawEllipse(&pen, cx - r * 0.05f, cy - r * 0.10f, r * 0.95f, r * 0.95f);
        break;
    }
    case StudioTool::Highlighter: {
        // Angled chisel marker + highlight bar
        Gdiplus::PointF body[4] = {
            {cx - r * 0.25f, cy + r * 0.25f},
            {cx + r * 0.45f, cy - r * 0.75f},
            {cx + r * 0.82f, cy - r * 0.42f},
            {cx + r * 0.12f, cy + r * 0.52f},
        };
        gr.DrawPolygon(&pen, body, 4);
        gr.DrawLine(&pen, cx - r * 0.60f, cy + r * 0.52f, cx - r * 0.10f, cy + r * 0.52f);
        Gdiplus::Pen thick{Gdiplus::Color(165, col.GetR(), col.GetG(), col.GetB()), 2.8f};
        thick.SetLineCap(Gdiplus::LineCapRound, Gdiplus::LineCapRound, Gdiplus::DashCapRound);
        gr.DrawLine(&thick, cx - r * 0.80f, cy + r * 0.85f, cx + r * 0.75f, cy + r * 0.85f);
        break;
    }
    case StudioTool::Pen: {
        Gdiplus::PointF curve[4] = {
            {cx - r * 0.80f, cy + r * 0.55f},
            {cx - r * 0.25f, cy - r * 0.75f},
            {cx + r * 0.25f, cy + r * 0.75f},
            {cx + r * 0.80f, cy - r * 0.55f},
        };
        gr.DrawBezier(&pen, curve[0], curve[1], curve[2], curve[3]);
        break;
    }
    case StudioTool::Text: {
        gr.DrawLine(&pen, cx - r * 0.75f, cy - r * 0.72f, cx + r * 0.75f, cy - r * 0.72f);
        gr.DrawLine(&pen, cx - r * 0.75f, cy - r * 0.72f, cx - r * 0.75f, cy - r * 0.46f);
        gr.DrawLine(&pen, cx + r * 0.75f, cy - r * 0.72f, cx + r * 0.75f, cy - r * 0.46f);
        gr.DrawLine(&pen, cx, cy - r * 0.70f, cx, cy + r * 0.78f);
        gr.DrawLine(&pen, cx - r * 0.34f, cy + r * 0.78f, cx + r * 0.34f, cy + r * 0.78f);
        break;
    }
    case StudioTool::StepBadge: {
        gr.DrawEllipse(&pen, cx - r * 0.84f, cy - r * 0.84f, r * 1.68f, r * 1.68f);
        gr.DrawLine(&pen, cx - r * 0.18f, cy - r * 0.24f, cx + r * 0.06f, cy - r * 0.45f);
        gr.DrawLine(&pen, cx + r * 0.06f, cy - r * 0.45f, cx + r * 0.06f, cy + r * 0.44f);
        gr.DrawLine(&pen, cx - r * 0.22f, cy + r * 0.44f, cx + r * 0.30f, cy + r * 0.44f);
        break;
    }
    case StudioTool::Eyedropper: {
        // Diagonal dropper tube + bulb
        gr.DrawLine(&pen, cx - r * 0.72f, cy + r * 0.72f, cx + r * 0.28f, cy - r * 0.28f);
        gr.DrawLine(&pen, cx + r * 0.04f, cy - r * 0.56f, cx + r * 0.56f, cy - r * 0.04f);
        gr.DrawEllipse(&pen, cx + r * 0.16f, cy - r * 0.86f, r * 0.68f, r * 0.68f);
        gr.FillEllipse(&br, cx - r * 0.84f, cy + r * 0.60f, r * 0.32f, r * 0.32f);
        break;
    }
    case StudioTool::Fill: {
        // Tilted paint bucket + paint drop
        Gdiplus::PointF bkt[4] = {
            {cx - r * 0.78f, cy - r * 0.05f},
            {cx - r * 0.08f, cy - r * 0.76f},
            {cx + r * 0.54f, cy - r * 0.14f},
            {cx - r * 0.16f, cy + r * 0.58f},
        };
        gr.DrawPolygon(&pen, bkt, 4);
        gr.DrawArc(&pen, cx - r * 0.35f, cy - r * 0.92f, r * 0.58f, r * 0.58f, 180.0f, 180.0f);
        gr.FillEllipse(&br, cx + r * 0.48f, cy + r * 0.28f, r * 0.42f, r * 0.54f);
        break;
    }
    case StudioTool::Crop: {
        gr.DrawLine(&pen, cx - r * 0.45f, cy - r * 0.84f, cx - r * 0.45f, cy + r * 0.45f);
        gr.DrawLine(&pen, cx - r * 0.45f, cy + r * 0.45f, cx + r * 0.84f, cy + r * 0.45f);
        gr.DrawLine(&pen, cx - r * 0.84f, cy - r * 0.45f, cx + r * 0.45f, cy - r * 0.45f);
        gr.DrawLine(&pen, cx + r * 0.45f, cy - r * 0.45f, cx + r * 0.45f, cy + r * 0.84f);
        break;
    }
    }
}

void ComputeStudioLayout(
    const StudioLayoutInput& in,
    StudioState& st,
    const std::vector<PS_Region>& regions,
    StudioLayout& out
) {
    out = StudioLayout{};
    out.cw = std::max(640, in.cw);
    out.ch = std::max(480, in.ch);

    // Apply the per-monitor / user ui_scale to chrome zones so the studio
    // chrome grows with the display scale instead of staying fixed at 96dpi.
    const float scale = std::max(1.0f, std::min(1.5f, in.ui_scale));
    out.header_h = static_cast<int>(std::round(48.0f * scale));
    out.context_h = in.guard_tab ? 0 : static_cast<int>(std::round(38.0f * scale));
    out.rail_w = in.guard_tab ? 0 : static_cast<int>(std::round(54.0f * scale));
    out.sidebar_w = in.guard_tab ? 0 : (st.sidebar_collapsed ? 0 : static_cast<int>(std::round(310.0f * scale)));
    out.status_h = static_cast<int>(std::round(28.0f * scale));

    out.header_rect = Gdiplus::RectF(0.0f, 0.0f, static_cast<float>(out.cw), static_cast<float>(out.header_h));
    out.context_rect = Gdiplus::RectF(
        0.0f, static_cast<float>(out.header_h),
        static_cast<float>(out.cw), static_cast<float>(out.context_h)
    );
    const float body_y = static_cast<float>(out.header_h + out.context_h);
    const float body_h = std::max(120.0f, static_cast<float>(out.ch - out.header_h - out.context_h - out.status_h));
    const bool show_tray = (!in.guard_tab && in.tray_slots.size() >= 2);
    const float tray_h = show_tray ? 64.0f : 0.0f;
    const float canvas_w = std::max(240.0f, static_cast<float>(out.cw - out.rail_w - out.sidebar_w));
    const float canvas_h = std::max(80.0f, body_h - tray_h);

    out.rail_rect = Gdiplus::RectF(0.0f, body_y, static_cast<float>(out.rail_w), body_h);
    out.sidebar_rect = Gdiplus::RectF(
        static_cast<float>(out.cw - out.sidebar_w), body_y,
        static_cast<float>(out.sidebar_w), body_h
    );
    out.canvas_rect = Gdiplus::RectF(
        static_cast<float>(out.rail_w), body_y,
        canvas_w,
        canvas_h
    );
    if (show_tray) {
        out.tray_strip_rect = Gdiplus::RectF(
            static_cast<float>(out.rail_w),
            body_y + canvas_h,
            canvas_w,
            tray_h
        );
        const float right_zone_w = 152.0f;
        out.tray_wipe_all_rect = Gdiplus::RectF(
            out.tray_strip_rect.X + canvas_w - 118.0f,
            out.tray_strip_rect.Y + 30.0f,
            106.0f,
            26.0f
        );
        const int n_slots = static_cast<int>(in.tray_slots.size());
        const float avail_w = std::max(120.0f, canvas_w - right_zone_w - 16.0f);
        const float gap = 8.0f;
        const float card_w = std::min(196.0f, std::max(114.0f, (avail_w - gap * static_cast<float>(std::max(0, n_slots - 1))) / static_cast<float>(std::max(1, n_slots))));
        const float card_h = 52.0f;
        const float card_y = out.tray_strip_rect.Y + 6.0f;
        float cx = out.tray_strip_rect.X + 12.0f;
        for (int i = 0; i < n_slots; ++i) {
            TraySlotHit hit{};
            hit.id = in.tray_slots[static_cast<size_t>(i)].id;
            hit.card_rect = Gdiplus::RectF(cx, card_y, card_w, card_h);
            const float thumb_w = (card_w >= 165.0f) ? 74.0f : 60.0f;
            hit.thumb_rect = Gdiplus::RectF(cx + 5.0f, card_y + 5.0f, thumb_w, card_h - 10.0f);
            hit.close_rect = Gdiplus::RectF(cx + card_w - 20.0f, card_y + 4.0f, 16.0f, 16.0f);
            out.tray_slots.push_back(hit);
            cx += card_w + gap;
        }
    }
    out.status_rect = Gdiplus::RectF(
        0.0f, static_cast<float>(out.ch - out.status_h),
        static_cast<float>(out.cw), static_cast<float>(out.status_h)
    );

    // -------------------------------------------------------------------------
    // 1. Single-row Header Bar (scales with ui_scale, strictly non-overlapping!)
    // -------------------------------------------------------------------------
    const int compact_bp = static_cast<int>(std::round(1260.0f * scale));
    const bool compact_default = (out.cw < compact_bp);
    const float bh = std::round(30.0f * scale);
    const float by = (static_cast<float>(out.header_h) - bh) * 0.5f;

    struct HeaderWidths {
        float gap;
        float grp_gap;
        float seg_ed;
        float seg_gd;
        float view;
        float keys;
        float prot;
        float save;
        float qsave;
        float copy;
        float area;
        float mon;
        float tim;
        float ur;
        float zm_btn;
        float zm_lbl;
        float div_extra;
        float total_left() const { return 52.0f + seg_ed + seg_gd + 4.0f; }
        float total_right(bool guard_tab) const {
            float r = view + keys + prot + gap * 2.0f;
            if (!guard_tab) {
                r += div_extra + save + qsave + copy + gap * 3.0f;
            }
            return r;
        }
        float total_center(bool guard_tab) const {
            if (guard_tab) return 0.0f;
            const float cap_w = area + mon + tim + 4.0f;
            const float ur_w = ur * 2.0f + 3.0f;
            const float zm_w = zm_btn * 2.0f + zm_lbl + 2.0f;
            return cap_w + grp_gap + ur_w + grp_gap + zm_w;
        }
        float total_needed(bool guard_tab, float min_inter_gap) const {
            float c = total_center(guard_tab);
            float mid = (c > 0.0f) ? (min_inter_gap + c + min_inter_gap) : min_inter_gap;
            return total_left() + mid + total_right(guard_tab) + 10.0f;
        }
    };

    auto make_widths = [](bool compact, float ws) -> HeaderWidths {
        HeaderWidths w{};
        w.gap = std::round((compact ? 4.0f : 6.0f) * ws);
        w.grp_gap = std::round((compact ? 6.0f : 10.0f) * ws);
        w.seg_ed = std::round((compact ? 116.0f : 132.0f) * ws);
        w.seg_gd = std::round((compact ? 104.0f : 114.0f) * ws);
        w.view = std::round((compact ? 70.0f : 76.0f) * ws);
        w.keys = std::round((compact ? 76.0f : 86.0f) * ws);
        w.prot = std::round((compact ? 72.0f : 78.0f) * ws);
        w.save = std::round((compact ? 78.0f : 86.0f) * ws);
        w.qsave = std::round((compact ? 84.0f : 94.0f) * ws);
        w.copy = std::round((compact ? 70.0f : 78.0f) * ws);
        w.area = std::round((compact ? 62.0f : 68.0f) * ws);
        w.mon = std::round((compact ? 62.0f : 68.0f) * ws);
        w.tim = std::round((compact ? 52.0f : 58.0f) * ws);
        w.ur = std::round(28.0f * ws);
        w.zm_btn = std::round(24.0f * ws);
        w.zm_lbl = std::round(44.0f * ws);
        w.div_extra = std::round(4.0f * ws);
        return w;
    };

    const float badge_extra = (in.guard_open_count > 0) ? (compact_default ? 14.0f : 18.0f) : 0.0f;
    float min_inter_gap = 8.0f;
    HeaderWidths hw = make_widths(compact_default, scale);
    hw.seg_gd += std::round(badge_extra * scale);

    // Tier 1: if scaled layout overflows out.cw, drop to unscaled compact widths.
    if (hw.total_needed(in.guard_tab, min_inter_gap) > static_cast<float>(out.cw)) {
        hw = make_widths(true, 1.0f);
        hw.seg_gd += (in.guard_open_count > 0) ? 14.0f : 0.0f;
    }

    // Tier 2: if compact unscaled still overflows out.cw (e.g. narrow 640-1120 px window),
    // shrink button widths proportionally so every control stays inside [0, out.cw] with 0 overlap.
    if (hw.total_needed(in.guard_tab, min_inter_gap) > static_cast<float>(out.cw)) {
        hw.gap = 2.0f;
        hw.grp_gap = 4.0f;
        hw.div_extra = 2.0f;
        min_inter_gap = 4.0f;

        const float fixed_overhead =
            52.0f + 4.0f + 10.0f +
            min_inter_gap +
            (in.guard_tab ? 0.0f : (min_inter_gap + 4.0f + 3.0f + 2.0f + hw.grp_gap * 2.0f + hw.div_extra + hw.gap * 3.0f)) +
            hw.gap * 2.0f;
        const float flex_sum =
            hw.seg_ed + hw.seg_gd + hw.view + hw.keys + hw.prot +
            (in.guard_tab ? 0.0f : (hw.save + hw.qsave + hw.copy + hw.area + hw.mon + hw.tim + hw.ur * 2.0f + hw.zm_btn * 2.0f + hw.zm_lbl));
        const float avail_flex = std::max(1.0f, static_cast<float>(out.cw) - fixed_overhead);
        if (flex_sum > avail_flex) {
            const float fit = avail_flex / flex_sum;
            auto shrink = [fit](float& v) { v = std::max(14.0f, std::floor(v * fit)); };
            shrink(hw.seg_ed);
            shrink(hw.seg_gd);
            shrink(hw.view);
            shrink(hw.keys);
            shrink(hw.prot);
            if (!in.guard_tab) {
                shrink(hw.save);
                shrink(hw.qsave);
                shrink(hw.copy);
                shrink(hw.area);
                shrink(hw.mon);
                shrink(hw.tim);
                shrink(hw.ur);
                shrink(hw.zm_btn);
                shrink(hw.zm_lbl);
            }
        }
    }

    // Left: PS Shield + Segmented Mode Switch
    out.brand_rect = Gdiplus::RectF(10.0f, std::max(4.0f, (static_cast<float>(out.header_h) - 32.0f) * 0.5f), 34.0f, 32.0f);
    float lx = 52.0f;

    const float seg_ed_w = hw.seg_ed;
    const float seg_gd_w = hw.seg_gd;
    out.seg_bg_rect = Gdiplus::RectF(lx, by - 1.0f, seg_ed_w + seg_gd_w + 4.0f, bh + 2.0f);

    HeaderBtn tab_ed{};
    tab_ed.id = in.id_tab_editor;
    tab_ed.rect = Gdiplus::RectF(lx + 2.0f, by + 1.0f, seg_ed_w, bh - 2.0f);
    tab_ed.label = L"Screenshot-Editor";
    tab_ed.active = !in.guard_tab;
    out.header_btns.push_back(tab_ed);

    HeaderBtn tab_gd{};
    tab_gd.id = in.id_tab_guard;
    tab_gd.rect = Gdiplus::RectF(lx + 2.0f + seg_ed_w, by + 1.0f, seg_gd_w, bh - 2.0f);
    tab_gd.label = L"Datei-W\u00E4chter";
    tab_gd.badge_count = in.guard_open_count;
    tab_gd.active = in.guard_tab;
    out.header_btns.push_back(tab_gd);

    const float left_end = out.seg_bg_rect.X + out.seg_bg_rect.Width;

    // Right: Export group + Settings group (right-aligned so center breathes!)
    float rx = static_cast<float>(out.cw) - 10.0f;

    auto push_right = [&](int id, float w, std::wstring lbl, bool primary, bool disabled, bool caret, bool warn) {
        rx -= w;
        HeaderBtn b{};
        b.id = id;
        b.rect = Gdiplus::RectF(rx, by, w, bh);
        b.label = std::move(lbl);
        b.primary = primary;
        b.disabled = disabled;
        b.has_caret = caret;
        b.accent_warn = warn;
        out.header_btns.push_back(std::move(b));
        rx -= hw.gap;
    };

    push_right(in.id_more_menu, hw.view, L"Ansicht \u25BE", false, false, true, false);
    push_right(in.id_shortcuts_ai, hw.keys, L"Tasten & KI", false, false, false, in.hotkey_conflict);
    push_right(
        in.id_protect,
        hw.prot,
        in.all_protect_layers ? L"Schutz \u25BE" : L"Schutz !",
        false, false, true, !in.all_protect_layers
    );

    if (!in.guard_tab) {
        rx -= hw.div_extra; // subtle visual group divider before Export
        push_right(in.id_save, hw.save, L"Speichern", true, !in.has_image, false, false);
        push_right(in.id_quick_save, hw.qsave, L"Schnell-PNG", false, !in.has_image, false, false);
        push_right(in.id_clipboard, hw.copy, L"Kopieren", false, !in.has_image, false, false);
    }

    const float right_start = rx + hw.gap;

    // Center (Editor tab only): Capture group + Undo/Redo + Zoom
    if (!in.guard_tab) {
        const float w_area = hw.area;
        const float w_mon = hw.mon;
        const float w_tim = hw.tim;
        const float w_ur = hw.ur;
        const float w_zm_btn = hw.zm_btn;
        const float w_zm_lbl = hw.zm_lbl;
        const float cap_w = w_area + w_mon + w_tim + 4.0f;
        const float ur_w = w_ur * 2.0f + 3.0f;
        const float zm_w = w_zm_btn * 2.0f + w_zm_lbl + 2.0f;
        const float total_c = cap_w + hw.grp_gap + ur_w + hw.grp_gap + zm_w;

        const float free_w = right_start - left_end;
        const float cx_max = right_start - total_c - min_inter_gap;
        float cx = left_end + std::max(min_inter_gap, (free_w - total_c) * 0.5f);
        if (cx > cx_max) {
            cx = std::max(left_end + 1.0f, right_start - total_c - 1.0f);
        }

        // Capture group container
        out.capture_group_rect = Gdiplus::RectF(cx, by - 1.0f, cap_w, bh + 2.0f);
        HeaderBtn b_area{};
        b_area.id = in.id_capture;
        b_area.rect = Gdiplus::RectF(cx + 2.0f, by + 1.0f, w_area, bh - 2.0f);
        b_area.label = L"Bereich";
        b_area.primary = !in.has_image;
        out.header_btns.push_back(b_area);

        HeaderBtn b_mon{};
        b_mon.id = in.id_capture_full;
        b_mon.rect = Gdiplus::RectF(cx + 2.0f + w_area, by + 1.0f, w_mon, bh - 2.0f);
        b_mon.label = L"Monitor";
        out.header_btns.push_back(b_mon);

        wchar_t tbuf[24];
        swprintf_s(tbuf, L"%ds \u25BE", in.delay_sec);
        HeaderBtn b_tim{};
        b_tim.id = in.id_capture_delay;
        b_tim.rect = Gdiplus::RectF(cx + 2.0f + w_area + w_mon, by + 1.0f, w_tim, bh - 2.0f);
        b_tim.label = tbuf;
        b_tim.has_caret = true;
        out.header_btns.push_back(b_tim);

        cx += cap_w + hw.grp_gap;

        // Undo / Redo icon buttons
        HeaderBtn b_undo{};
        b_undo.id = in.id_undo;
        b_undo.rect = Gdiplus::RectF(cx, by, w_ur, bh);
        b_undo.icon_only = true;
        b_undo.disabled = !in.can_undo;
        out.header_btns.push_back(b_undo);

        HeaderBtn b_redo{};
        b_redo.id = in.id_redo;
        b_redo.rect = Gdiplus::RectF(cx + w_ur + 3.0f, by, w_ur, bh);
        b_redo.icon_only = true;
        b_redo.disabled = !in.can_redo;
        out.header_btns.push_back(b_redo);

        cx += ur_w + hw.grp_gap;

        // Zoom group: - | 100% | +
        out.zoom_group_rect = Gdiplus::RectF(cx, by - 1.0f, zm_w, bh + 2.0f);

        HeaderBtn b_zout{};
        b_zout.id = in.id_zoom_out;
        b_zout.rect = Gdiplus::RectF(cx + 1.0f, by + 1.0f, w_zm_btn, bh - 2.0f);
        b_zout.icon_only = true;
        out.header_btns.push_back(b_zout);

        HeaderBtn b_zrst{};
        b_zrst.id = SCMD_ZOOM_RESET;
        b_zrst.rect = Gdiplus::RectF(cx + 1.0f + w_zm_btn, by + 1.0f, w_zm_lbl, bh - 2.0f);
        b_zrst.label = L"100%"; // dynamically replaced below once scale known
        out.header_btns.push_back(b_zrst);

        HeaderBtn b_zin{};
        b_zin.id = in.id_zoom_in;
        b_zin.rect = Gdiplus::RectF(cx + 1.0f + w_zm_btn + w_zm_lbl, by + 1.0f, w_zm_btn, bh - 2.0f);
        b_zin.icon_only = true;
        out.header_btns.push_back(b_zin);
    }

    if (in.guard_tab) {
        return;
    }

    // -------------------------------------------------------------------------
    // 2. Canvas Scale & Image Placement (needed before Zoom label & Loupe)
    // -------------------------------------------------------------------------
    const float canvas_pad_x = 18.0f;
    // The guard's two buttons and the status banner lie in rows of their own at
    // the top of the canvas, eight pixels apart. The picture is laid out below
    // the rows that are shown, so that none of them lies over it.
    const bool guard_row = in.guard_edit_active && in.has_image;
    const int top_rows = (guard_row ? 1 : 0) + (in.canvas_banner ? 1 : 0);
    // B-2: the banner-row reserve is one named constant - the owner decision
    // (fit always reserves the row vs. reserve only when shown) stays a
    // one-line flip here.
    constexpr float kBannerRowH = 36.0f;
    const float top_banner_pad = top_rows > 0 ? top_rows * kBannerRowH + 8.0f : 18.0f;
    const float inner_w = std::max(80.0f, out.canvas_rect.Width - canvas_pad_x * 2.0f);
    const float base_y = out.canvas_rect.Y + top_banner_pad;
    const float inner_h = std::max(80.0f, out.canvas_rect.Height - top_banner_pad - 18.0f);

    if (in.has_image && in.img_w > 0 && in.img_h > 0) {
        const float fit_sx = inner_w / static_cast<float>(in.img_w);
        const float fit_sy = inner_h / static_cast<float>(in.img_h);
        const float fit_raw = std::min({1.0f, fit_sx, fit_sy});
        if (st.view.scale > 0.05f) {
            // The explicit view: scale and pan persist over a banner change
            // (invariant 8); the layout clamps the scale to the 10 % floor with
            // a 400 % cap, and the pan so at least one image row and one column
            // stay visible (invariant 6).
            out.canvas_scale = std::clamp(st.view.scale, kEditorMinZoom, kEditorMaxZoom);
            const float dw = static_cast<float>(in.img_w) * out.canvas_scale;
            const float dh = static_cast<float>(in.img_h) * out.canvas_scale;
            out.canvas_ox = out.canvas_rect.X + std::clamp(st.view.pan_x,
                canvas_pad_x + 1.0f - dw, canvas_pad_x + inner_w - 1.0f);
            out.canvas_oy = out.canvas_rect.Y + std::clamp(st.view.pan_y,
                top_banner_pad + 1.0f - dh, top_banner_pad + inner_h - 1.0f);
        } else {
            out.canvas_scale = std::max(kEditorMinZoom, fit_raw);
            const float dw = static_cast<float>(in.img_w) * out.canvas_scale;
            const float dh = static_cast<float>(in.img_h) * out.canvas_scale;
            out.canvas_ox = out.canvas_rect.X + canvas_pad_x + (inner_w - dw) * 0.5f;
            // When the 10 % floor cuts the fit (strips between 6 500 and 12 000
            // rows), the fit start state is the floor itself: the first image
            // row sits at the top of the canvas - the check pass starts at the
            // top, not centered in a cropped picture (invariant 1).
            out.canvas_oy = (fit_raw < kEditorMinZoom)
                ? base_y
                : base_y + (inner_h - dh) * 0.5f;
        }
    } else {
        out.canvas_scale = 1.0f;
        out.canvas_ox = out.canvas_rect.X + 18.0f;
        out.canvas_oy = out.canvas_rect.Y + 18.0f;
    }

    // Update Zoom percentage label in header
    for (auto& hb : out.header_btns) {
        if (hb.id == SCMD_ZOOM_RESET) {
            wchar_t zbuf[16];
            swprintf_s(zbuf, L"%d%%", static_cast<int>(std::round(out.canvas_scale * 100.0f)));
            hb.label = zbuf;
        }
    }

    if (guard_row) {
        out.guard_replace_rect = Gdiplus::RectF(out.canvas_rect.X + 16.0f, out.canvas_rect.Y + 8.0f, 234.0f, 28.0f);
        out.guard_back_rect = Gdiplus::RectF(out.canvas_rect.X + 258.0f, out.canvas_rect.Y + 8.0f, 148.0f, 28.0f);
    }
    // The status banner, drawn or not: its place is one number for the paint
    // and for the proof that reads it back. Under the guard's buttons it takes
    // the second row.
    out.canvas_banner_rect = Gdiplus::RectF(out.canvas_rect.X + 16.0f, out.canvas_rect.Y + 8.0f + (guard_row ? 36.0f : 0.0f),
                                           out.canvas_rect.Width - 32.0f, 26.0f);

    // -------------------------------------------------------------------------
    // 3. Left Tool Icon Rail (54px wide, 11 tools)
    // -------------------------------------------------------------------------
    struct ToolMeta { StudioTool tool; wchar_t key; const wchar_t* tip; };
    const ToolMeta kTools[11] = {
        { StudioTool::Select,      L'V', L"Auswahl & Verschieben (V)" },
        { StudioTool::Redact,      L'M', L"Datenschutz-Maske (M)" },
        { StudioTool::Arrow,       L'A', L"Pfeile & Linien (A)" },
        { StudioTool::Shape,       L'R', L"Formen & Spotlight (R)" },
        { StudioTool::Highlighter, L'H', L"Textmarker (H)" },
        { StudioTool::Pen,         L'P', L"Freihand-Stift (P)" },
        { StudioTool::Text,        L'T', L"Textbox (T)" },
        { StudioTool::StepBadge,   L'N', L"Schritt-Nummern \u2460\u2461\u2462 (N)" },
        { StudioTool::Eyedropper,  L'I', L"Pipette / Farbw\u00E4hler (I)" },
        { StudioTool::Fill,        L'G', L"Farbeimer / Fl\u00E4che (G)" },
        { StudioTool::Crop,        L'C', L"Zuschneiden (C)" },
    };
    const float rbtn_w = 40.0f;
    const float rbtn_h = 38.0f;
    const float rbtn_gap = 4.0f;
    const float rbtn_x = 7.0f;
    float rbtn_y = body_y + 10.0f;
    for (int i = 0; i < 11; ++i) {
        RailBtn rb{};
        rb.tool = kTools[i].tool;
        rb.key = kTools[i].key;
        rb.tooltip = kTools[i].tip;
        rb.rect = Gdiplus::RectF(rbtn_x, rbtn_y, rbtn_w, rbtn_h);
        out.rail_btns.push_back(rb);
        rbtn_y += rbtn_h + rbtn_gap;
    }

    // -------------------------------------------------------------------------
    // 4. Dynamic Context Properties Bar (38px height directly below header)
    // -------------------------------------------------------------------------
    float px = 12.0f;
    const float py = static_cast<float>(out.header_h) + 6.0f;
    const float ph = 26.0f;

    auto add_pill = [&](int cmd, float w, std::wstring lbl, bool active, bool primary = false,
                        bool info = false, bool disabled = false) {
        ContextPill cp{};
        cp.cmd_id = cmd;
        cp.rect = Gdiplus::RectF(px, py, w, ph);
        cp.label = std::move(lbl);
        cp.active = active;
        cp.is_primary = primary;
        cp.is_info = info;
        cp.disabled = disabled;
        out.ctx_pills.push_back(std::move(cp));
        px += w + 5.0f;
    };

    // Active color swatch button + HEX readout (always first!)
    {
        ContextPill cp{};
        cp.cmd_id = SCMD_COLOR_PICKER_TOGGLE;
        cp.rect = Gdiplus::RectF(px, py, 108.0f, ph);
        cp.label = FormatHexW(st.active_color_argb);
        cp.active = st.color_picker_open;
        cp.is_color_swatch = true;
        cp.swatch_argb = st.active_color_argb;
        out.ctx_pills.push_back(std::move(cp));
        px += 113.0f;
    }

    // Quick Pipette button right next to color swatch
    {
        ContextPill cp{};
        cp.cmd_id = SCMD_QUICK_PIPETTE;
        cp.rect = Gdiplus::RectF(px, py, 98.0f, ph);
        cp.label = L"Pipette (I)";
        cp.active = (st.active_tool == StudioTool::Eyedropper);
        cp.is_pipette = true;
        out.ctx_pills.push_back(std::move(cp));
        px += 110.0f;
    }

    // Tool-specific context controls
    switch (st.active_tool) {
    case StudioTool::Redact:
        add_pill(SCMD_REDACT_BLACKOUT, 84.0f, L"Schw\u00E4rzen", in.redact_style == 0);
        add_pill(SCMD_REDACT_PIXELATE, 66.0f, L"Pixelig", in.redact_style == 1);
        add_pill(SCMD_REDACT_BLUR, 54.0f, L"Blur", in.redact_style == 2);
        add_pill(SCMD_REDACT_SMARTFILL, 80.0f, L"Smart-Fill", in.redact_style == 3);
        if (in.redact_style == 3) {
            px += 8.0f;
            add_pill(SCMD_SMARTFILL_AUTO, 84.0f, L"Auto-Farbe", !st.smartfill_use_pipette);
            add_pill(SCMD_SMARTFILL_PIPETTE, 98.0f, L"Pipetten-Farbe", st.smartfill_use_pipette);
        }
        break;

    case StudioTool::Arrow:
        add_pill(SCMD_ARROW_STRAIGHT, 64.0f, L"Gerade", st.arrow_style == ArrowStyle::Straight);
        add_pill(SCMD_ARROW_CURVED, 72.0f, L"Gebogen", st.arrow_style == ArrowStyle::Curved);
        add_pill(SCMD_ARROW_DOUBLE, 64.0f, L"Doppel", st.arrow_style == ArrowStyle::DoubleHead);
        add_pill(SCMD_ARROW_LINE, 52.0f, L"Linie", st.arrow_style == ArrowStyle::Line);
        add_pill(SCMD_ARROW_CALLOUT, 64.0f, L"Callout", st.arrow_style == ArrowStyle::Callout);
        px += 8.0f;
        add_pill(SCMD_STROKE_2, 42.0f, L"2 px", st.stroke_width <= 2.5f);
        add_pill(SCMD_STROKE_4, 42.0f, L"4 px", st.stroke_width > 2.5f && st.stroke_width <= 4.5f);
        add_pill(SCMD_STROKE_6, 42.0f, L"6 px", st.stroke_width > 4.5f && st.stroke_width <= 7.5f);
        add_pill(SCMD_STROKE_10, 48.0f, L"10 px", st.stroke_width > 7.5f);
        px += 8.0f;
        add_pill(SCMD_TOGGLE_SHADOW, 72.0f, L"Schatten", st.drop_shadow);
        break;

    case StudioTool::Shape:
        add_pill(SCMD_SHAPE_RECT, 74.0f, L"Rechteck", st.shape_style == ShapeStyle::Rect);
        add_pill(SCMD_SHAPE_ROUNDED, 54.0f, L"Rund", st.shape_style == ShapeStyle::RoundedRect);
        add_pill(SCMD_SHAPE_ELLIPSE, 60.0f, L"Ellipse", st.shape_style == ShapeStyle::Ellipse);
        add_pill(SCMD_SHAPE_SPOTLIGHT, 74.0f, L"Spotlight", st.shape_style == ShapeStyle::Spotlight);
        px += 8.0f;
        add_pill(SCMD_TOGGLE_FILLED, 64.0f, L"Gef\u00FCllt", st.shape_filled);
        px += 8.0f;
        add_pill(SCMD_STROKE_2, 42.0f, L"2 px", st.stroke_width <= 2.5f);
        add_pill(SCMD_STROKE_4, 42.0f, L"4 px", st.stroke_width > 2.5f && st.stroke_width <= 4.5f);
        add_pill(SCMD_STROKE_6, 42.0f, L"6 px", st.stroke_width > 4.5f && st.stroke_width <= 7.5f);
        add_pill(SCMD_STROKE_10, 48.0f, L"10 px", st.stroke_width > 7.5f);
        break;

    case StudioTool::Highlighter:
        add_pill(SCMD_STROKE_6, 46.0f, L"8 px", st.highlighter_width <= 10.0f);
        add_pill(SCMD_STROKE_10, 50.0f, L"14 px", st.highlighter_width > 10.0f && st.highlighter_width <= 15.0f);
        add_pill(SCMD_STROKE_16, 50.0f, L"20 px", st.highlighter_width > 15.0f);
        px += 8.0f;
        add_pill(SCMD_OPACITY_40, 46.0f, L"40%", st.highlighter_opacity <= 130);
        add_pill(SCMD_OPACITY_75, 46.0f, L"75%", st.highlighter_opacity > 130 && st.highlighter_opacity <= 220);
        add_pill(SCMD_OPACITY_100, 52.0f, L"100%", st.highlighter_opacity > 220);
        break;

    case StudioTool::Pen:
        add_pill(SCMD_STROKE_2, 42.0f, L"2 px", st.stroke_width <= 2.5f);
        add_pill(SCMD_STROKE_4, 42.0f, L"4 px", st.stroke_width > 2.5f && st.stroke_width <= 4.5f);
        add_pill(SCMD_STROKE_6, 42.0f, L"6 px", st.stroke_width > 4.5f && st.stroke_width <= 7.5f);
        add_pill(SCMD_STROKE_10, 48.0f, L"10 px", st.stroke_width > 7.5f);
        px += 8.0f;
        add_pill(SCMD_OPACITY_40, 46.0f, L"40%", st.pen_opacity <= 130);
        add_pill(SCMD_OPACITY_75, 46.0f, L"75%", st.pen_opacity > 130 && st.pen_opacity <= 220);
        add_pill(SCMD_OPACITY_100, 52.0f, L"100%", st.pen_opacity > 220);
        break;

    case StudioTool::Text:
        add_pill(SCMD_FONT_16, 48.0f, L"16 pt", st.font_size <= 18);
        add_pill(SCMD_FONT_22, 48.0f, L"22 pt", st.font_size > 18 && st.font_size <= 26);
        add_pill(SCMD_FONT_30, 48.0f, L"30 pt", st.font_size > 26);
        px += 8.0f;
        add_pill(SCMD_TOGGLE_TEXT_PILL, 114.0f, L"Hintergrund-Pill", st.text_bg_pill);
        break;

    case StudioTool::StepBadge: {
        add_pill(SCMD_FONT_16, 48.0f, L"16 pt", st.font_size <= 18);
        add_pill(SCMD_FONT_22, 48.0f, L"22 pt", st.font_size > 18 && st.font_size <= 26);
        add_pill(SCMD_FONT_30, 48.0f, L"30 pt", st.font_size > 26);
        px += 8.0f;
        const std::wstring next_lbl = L"N\u00E4chster Schritt: " + CircledStepNumber(st.step_counter);
        add_pill(SCMD_NONE, 134.0f, next_lbl, false, false, true);
        add_pill(SCMD_STEP_RESET, 132.0f, L"Z\u00E4hler zur\u00FCcksetzen", false);
        break;
    }

    case StudioTool::Eyedropper: {
        const uint32_t sample = st.has_hovered_pixel ? st.hovered_pixel_argb : st.active_color_argb;
        const std::wstring info = FormatHexW(sample) + L"  \u2022  " + FormatRgbW(sample);
        add_pill(SCMD_NONE, 188.0f, info, false, false, true);
        add_pill(SCMD_COPY_HEX, 92.0f, L"HEX kopieren", false);
        add_pill(SCMD_NONE, 232.0f, L"Klick im Bild \u00FCbernimmt Farbe in Swatches", false, false, true);
        break;
    }

    case StudioTool::Fill:
        add_pill(SCMD_FILL_FLOOD, 78.0f, L"Flood-Fill", !st.fill_box_mode);
        add_pill(SCMD_FILL_BOX, 86.0f, L"Fl\u00E4chen-Box", st.fill_box_mode);
        px += 8.0f;
        add_pill(SCMD_TOL_8, 52.0f, L"Tol 8", st.fill_tolerance <= 12);
        add_pill(SCMD_TOL_20, 56.0f, L"Tol 20", st.fill_tolerance > 12 && st.fill_tolerance <= 28);
        add_pill(SCMD_TOL_36, 56.0f, L"Tol 36", st.fill_tolerance > 28 && st.fill_tolerance <= 44);
        add_pill(SCMD_TOL_54, 56.0f, L"Tol 54", st.fill_tolerance > 44);
        px += 8.0f;
        add_pill(SCMD_OPACITY_40, 46.0f, L"40%", st.fill_opacity <= 130);
        add_pill(SCMD_OPACITY_75, 46.0f, L"75%", st.fill_opacity > 130 && st.fill_opacity <= 220);
        add_pill(SCMD_OPACITY_100, 52.0f, L"100%", st.fill_opacity > 220);
        break;

    case StudioTool::Crop: {
        const CropRect& ref = st.crop_draft.active ? st.crop_draft : st.crop;
        std::wstring dim_lbl = L"Rahmen im Bild ziehen";
        if (ref.active && ref.w >= kMinCropSize && ref.h >= kMinCropSize) {
            wchar_t dbuf[64];
            swprintf_s(dbuf, L"Ausschnitt: %d \u00D7 %d px", ref.w, ref.h);
            dim_lbl = dbuf;
        }
        add_pill(SCMD_NONE, 168.0f, dim_lbl, false, false, true);
        const bool can_apply = st.crop_draft.active && st.crop_draft.w >= kMinCropSize && st.crop_draft.h >= kMinCropSize;
        add_pill(SCMD_CROP_APPLY, 138.0f, L"Zuschneiden anwenden", false, can_apply, false, !can_apply);
        add_pill(SCMD_CROP_RESET, 96.0f, L"Zur\u00FCcksetzen", false, false, false, !(st.crop.active || st.crop_draft.active));
        break;
    }

    case StudioTool::Select: {
        if (st.selected_ann_idx >= 0 && st.selected_ann_idx < static_cast<int>(st.annotations.size())) {
            const std::wstring sel_lbl = L"Ausgew\u00E4hlt: " + AnnotationLayerTitle(st.annotations[static_cast<size_t>(st.selected_ann_idx)]);
            add_pill(SCMD_NONE, 200.0f, sel_lbl, false, false, true);
            add_pill(SCMD_SEL_DUPLICATE, 118.0f, L"Duplizieren (Strg+D)", false);
            add_pill(SCMD_SEL_DELETE, 96.0f, L"L\u00F6schen (Entf)", false);
        } else {
            add_pill(SCMD_NONE, 336.0f, L"Klick auf Annotation oder Maske zum Verschieben / Skalieren", false, false, true);
        }
        break;
    }
    }

    // Sidebar collapse/expand toggle pill at far right of Context Bar
    out.sidebar_toggle_rect = Gdiplus::RectF(
        static_cast<float>(out.cw) - 104.0f, py, 94.0f, ph
    );

    // -------------------------------------------------------------------------
    // 5. HSV/Hex/RGB Color Picker Popover Layout (clear of 54px Left Tool Rail!)
    // -------------------------------------------------------------------------
    {
        const float pop_x = static_cast<float>(out.rail_w) + 8.0f;
        const float pop_y = static_cast<float>(out.header_h + out.context_h) + 6.0f;
        const float pop_w = 292.0f;
        const float pop_h = 330.0f;
        out.picker.popover_rect = Gdiplus::RectF(pop_x, pop_y, pop_w, pop_h);
        out.picker.sv_rect = Gdiplus::RectF(pop_x + 14.0f, pop_y + 14.0f, 230.0f, 150.0f);
        out.picker.hue_rect = Gdiplus::RectF(pop_x + 256.0f, pop_y + 14.0f, 22.0f, 150.0f);
        out.picker.preview_rect = Gdiplus::RectF(pop_x + 14.0f, pop_y + 176.0f, 30.0f, 30.0f);
        out.picker.copy_hex_rect = Gdiplus::RectF(pop_x + pop_w - 104.0f, pop_y + 178.0f, 90.0f, 26.0f);

        const float sw_y = pop_y + 232.0f;
        const float sw_sz = 26.0f;
        const float sw_gap = 8.0f;
        for (int i = 0; i < 8; ++i) {
            out.picker.studio_swatches[static_cast<size_t>(i)] =
                Gdiplus::RectF(pop_x + 14.0f + static_cast<float>(i) * (sw_sz + sw_gap), sw_y, sw_sz, sw_sz);
        }
        const float rc_y = pop_y + 286.0f;
        for (int i = 0; i < 6; ++i) {
            out.picker.recent_swatches[static_cast<size_t>(i)] =
                Gdiplus::RectF(pop_x + 14.0f + static_cast<float>(i) * (sw_sz + sw_gap), rc_y, sw_sz, sw_sz);
        }
    }

    // -------------------------------------------------------------------------
    // 6. Right Studio Sidebar (310px, collapsible)
    // -------------------------------------------------------------------------
    if (!st.sidebar_collapsed && out.sidebar_w > 0) {
        const float sx = out.sidebar_rect.X + 12.0f;
        const float sw = out.sidebar_rect.Width - 24.0f;
        float sy = body_y + 12.0f;

        // Top Block: DSGVO-Schutz (3 summary badges + 2x3 action buttons)
        sy += 24.0f; // Title "DSGVO-Schutz"
        const float bdg_gap = 6.0f;
        const float bdg_w = (sw - bdg_gap * 2.0f) / 3.0f;
        const float bdg_h = 40.0f;
        out.dsgvo_redact_badge = Gdiplus::RectF(sx, sy, bdg_w, bdg_h);
        out.dsgvo_review_badge = Gdiplus::RectF(sx + bdg_w + bdg_gap, sy, bdg_w, bdg_h);
        out.dsgvo_safe_badge = Gdiplus::RectF(sx + (bdg_w + bdg_gap) * 2.0f, sy, bdg_w, bdg_h);
        sy += bdg_h + 10.0f;

        const float ab_gap = 6.0f;
        const float ab_w = (sw - ab_gap) * 0.5f;
        const float ab_h = 28.0f;
        struct SbActDef { int id; const wchar_t* lbl; bool hi; bool dng; };
        const SbActDef acts[6] = {
            { in.id_automask,          L"Auto-Maske",        false, false },
            { in.id_redact_ambig,      L"Pr\u00FCff\u00E4lle", false, false },
            { in.id_redact_firstnames, L"Vornamen",          false, false },
            { in.id_deepscan,          in.lfm_scanning ? L"LFM scannt..." : L"LFM-Scan", false, false },
            { in.id_learn_now,         L"Muster lernen (F5)", in.pending_learning, false },
            { in.id_wipe,              L"RAM Wipe",          false, true },
        };
        for (int i = 0; i < 6; ++i) {
            const int col = i % 2;
            const int row = i / 2;
            SidebarActionBtn ab{};
            ab.cmd_id = acts[i].id;
            ab.rect = Gdiplus::RectF(
                sx + static_cast<float>(col) * (ab_w + ab_gap),
                sy + static_cast<float>(row) * (ab_h + ab_gap),
                ab_w, ab_h
            );
            ab.label = acts[i].lbl;
            ab.highlight = acts[i].hi;
            ab.danger = acts[i].dng;
            ab.disabled = !in.has_image;
            out.sb_actions.push_back(std::move(ab));
        }
        sy += 3.0f * ab_h + 2.0f * ab_gap + 14.0f;

        // Divider + Layers Header + 3 filter pills
        sy += 24.0f; // "Ebenen" header row
        const float fp_w = (sw - 8.0f) / 3.0f;
        for (int i = 0; i < 3; ++i) {
            out.filter_pills[static_cast<size_t>(i)] =
                Gdiplus::RectF(sx + static_cast<float>(i) * (fp_w + 4.0f), sy, fp_w, 22.0f);
        }
        sy += 28.0f;

        const float clip_h = std::max(60.0f, static_cast<float>(out.ch - out.status_h) - sy - 8.0f);
        out.layers_clip_rect = Gdiplus::RectF(out.sidebar_rect.X + 4.0f, sy, out.sidebar_rect.Width - 8.0f, clip_h);

        // Build unified scrollable layer rows: annotations (top-most first) + regions
        const float row_h = 40.0f;
        const float row_gap = 5.0f;
        int total_rows = 0;
        if (st.layer_filter == 0 || st.layer_filter == 2) {
            total_rows += static_cast<int>(st.annotations.size());
        }
        if (st.layer_filter == 0 || st.layer_filter == 1) {
            total_rows += static_cast<int>(regions.size());
        }
        st.layers_content_h = total_rows * static_cast<int>(row_h + row_gap);
        const int max_scroll = std::max(0, st.layers_content_h - static_cast<int>(clip_h));
        st.layers_scroll = std::max(0, std::min(st.layers_scroll, max_scroll));

        float ry = sy + 2.0f - static_cast<float>(st.layers_scroll);
        auto append_row = [&](bool is_ann, int idx) {
            LayerRowHit hit{};
            hit.is_annotation = is_ann;
            hit.index = idx;
            hit.row_rect = Gdiplus::RectF(sx, ry, sw, row_h);
            hit.del_rect = Gdiplus::RectF(sx + sw - 26.0f, ry + 8.0f, 22.0f, 24.0f);
            hit.eye_rect = Gdiplus::RectF(sx + sw - 52.0f, ry + 8.0f, 24.0f, 24.0f);
            out.layer_rows.push_back(hit);
            ry += row_h + row_gap;
        };

        if (st.layer_filter == 0 || st.layer_filter == 2) {
            for (int i = static_cast<int>(st.annotations.size()) - 1; i >= 0; --i) {
                append_row(true, i);
            }
        }
        if (st.layer_filter == 0 || st.layer_filter == 1) {
            for (int i = 0; i < static_cast<int>(regions.size()); ++i) {
                append_row(false, i);
            }
        }
    }
}

void PaintStudioHeader(
    Gdiplus::Graphics& gr,
    const StudioLayout& lo,
    const StudioLayoutInput& in,
    const StudioState& st,
    const StudioTheme& t
) {
    Gdiplus::SolidBrush hdrBr{Gdiplus::Color(t.header_bg)};
    gr.FillRectangle(&hdrBr, lo.header_rect);
    Gdiplus::Pen divPen{Gdiplus::Color(t.divider), 1.0f};
    gr.DrawLine(&divPen, 0.0f, static_cast<float>(lo.header_h - 1), static_cast<float>(lo.cw), static_cast<float>(lo.header_h - 1));

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font fLogo(&ff, 12.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font fBtn(&ff, 12.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font fBtnReg(&ff, 11.8f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::Font fBadge(&ff, 10.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

    Gdiplus::StringFormat sfC;
    sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
    sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sfC.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    sfC.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    // Compact PS Shield Logo
    FillRR(gr, lo.brand_rect, 8.0f, t.primary_bg);
    DrawHeaderGlyph(gr, 5, lo.brand_rect.X + lo.brand_rect.Width * 0.5f, lo.brand_rect.Y + lo.brand_rect.Height * 0.5f, 24.0f, WithAlpha(0xFFFFFFFFu, 110));
    Gdiplus::SolidBrush whiteBr{Gdiplus::Color(0xFFFFFFFFu)};
    gr.DrawString(L"PS", -1, &fLogo, lo.brand_rect, &sfC, &whiteBr);

    // Segmented Mode-Switch container
    FillRR(gr, lo.seg_bg_rect, 7.0f, t.dark_mode ? 0xFF12151Au : 0xFFE2E8F0u);
    DrawRR(gr, lo.seg_bg_rect, 7.0f, t.surface_border, 1.0f);

    // Capture group & Zoom group subtle pill wells
    if (!in.guard_tab) {
        FillRR(gr, lo.capture_group_rect, 7.0f, t.dark_mode ? 0xFF12151Au : 0xFFE2E8F0u);
        DrawRR(gr, lo.capture_group_rect, 7.0f, t.surface_border, 1.0f);
        FillRR(gr, lo.zoom_group_rect, 7.0f, t.dark_mode ? 0xFF12151Au : 0xFFE2E8F0u);
        DrawRR(gr, lo.zoom_group_rect, 7.0f, t.surface_border, 1.0f);
    }

    for (const auto& b : lo.header_btns) {
        const bool hov = (!b.disabled && st.hover_header_id == b.id);
        const bool is_seg = (b.id == in.id_tab_editor || b.id == in.id_tab_guard);
        const bool is_grouped = (b.id == in.id_capture || b.id == in.id_capture_full || b.id == in.id_capture_delay ||
                                 b.id == in.id_zoom_out || b.id == in.id_zoom_in || b.id == SCMD_ZOOM_RESET);

        uint32_t bg = t.surface_bg;
        uint32_t brd = t.surface_border;
        uint32_t fg = t.text_main;

        if (b.disabled) {
            bg = is_grouped ? 0x00000000u : t.surface_disabled;
            brd = is_grouped ? 0x00000000u : t.divider;
            fg = t.text_muted;
        } else if (b.primary) {
            bg = hov ? t.primary_hover : t.primary_bg;
            brd = bg;
            fg = t.primary_fg;
        } else if (b.active && is_seg) {
            bg = t.dark_mode ? 0xFF283040u : 0xFFFFFFFFu;
            brd = t.accent_cyan;
            fg = t.text_main;
        } else if (b.accent_warn) {
            bg = hov ? 0xFFD97706u : t.review_col;
            brd = bg;
            fg = ContrastTextForBg(bg);
        } else if (is_seg || is_grouped) {
            bg = hov ? t.surface_hover : 0x00000000u;
            brd = 0x00000000u;
            fg = hov ? t.text_main : t.text_sub;
        } else {
            bg = hov ? t.surface_hover : t.surface_bg;
            brd = hov ? t.accent_cyan : t.surface_border;
            fg = t.text_main;
        }

        if ((bg >> 24) != 0) FillRR(gr, b.rect, 6.0f, bg);
        if ((brd >> 24) != 0) DrawRR(gr, b.rect, 6.0f, brd, (b.active && is_seg) ? 1.3f : 1.0f);

        const float cx = b.rect.X + b.rect.Width * 0.5f;
        const float cy = b.rect.Y + b.rect.Height * 0.5f;
        if (b.icon_only) {
            int gkind = 0;
            if (b.id == in.id_undo) gkind = 1;
            else if (b.id == in.id_redo) gkind = 2;
            else if (b.id == in.id_zoom_out) gkind = 3;
            else if (b.id == in.id_zoom_in) gkind = 4;
            DrawHeaderGlyph(gr, gkind, cx, cy, 13.5f, fg);
        } else {
            Gdiplus::SolidBrush txtBr{Gdiplus::Color(fg)};
            Gdiplus::RectF text_rc = b.rect;
            if (b.badge_count > 0) {
                text_rc.Width -= 22.0f;
            }
            const Gdiplus::Font& useF = (b.primary || b.active) ? fBtn : fBtnReg;
            ui::DrawText(gr, b.label.c_str(), useF, text_rc, &sfC, &txtBr);

            if (b.badge_count > 0) {
                const float bw = (b.badge_count >= 10) ? 22.0f : 18.0f;
                const float bbh = 17.0f;
                Gdiplus::RectF brc(b.rect.X + b.rect.Width - bw - 5.0f, b.rect.Y + (b.rect.Height - bbh) * 0.5f, bw, bbh);
                FillRR(gr, brc, bbh * 0.5f, t.redact_col);
                Gdiplus::SolidBrush bfg{Gdiplus::Color(ContrastTextForBg(t.redact_col))};
                wchar_t num[16];
                swprintf_s(num, L"%d", b.badge_count);
                gr.DrawString(num, -1, &fBadge, brc, &sfC, &bfg);
            }
        }
    }
}

void PaintStudioContextBar(
    Gdiplus::Graphics& gr,
    const StudioLayout& lo,
    const StudioState& st,
    const StudioTheme& t
) {
    if (lo.context_h <= 0) return;

    Gdiplus::SolidBrush bgBr{Gdiplus::Color(t.context_bg)};
    gr.FillRectangle(&bgBr, lo.context_rect);
    Gdiplus::Pen divPen{Gdiplus::Color(t.divider), 1.0f};
    gr.DrawLine(
        &divPen,
        0.0f, lo.context_rect.Y + lo.context_rect.Height - 1.0f,
        static_cast<float>(lo.cw), lo.context_rect.Y + lo.context_rect.Height - 1.0f
    );

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font fPill(&ff, 11.5f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::Font fPillBold(&ff, 11.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font fMono(&ff, 11.2f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

    Gdiplus::StringFormat sfC;
    sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
    sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sfC.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    sfC.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    Gdiplus::StringFormat sfL;
    sfL.SetAlignment(Gdiplus::StringAlignmentNear);
    sfL.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sfL.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    sfL.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    // Subtle divider after Quick Pipette button (index 1)
    if (lo.ctx_pills.size() >= 2) {
        const float sep_x = lo.ctx_pills[1].rect.X + lo.ctx_pills[1].rect.Width + 6.0f;
        gr.DrawLine(&divPen, sep_x, lo.context_rect.Y + 8.0f, sep_x, lo.context_rect.Y + lo.context_rect.Height - 8.0f);
    }

    for (const auto& cp : lo.ctx_pills) {
        const bool hov = (!cp.disabled && !cp.is_info && cp.cmd_id != SCMD_NONE && st.hover_ctx_id == cp.cmd_id);

        if (cp.is_info) {
            Gdiplus::SolidBrush infoBr{Gdiplus::Color(t.text_sub)};
            ui::DrawText(gr, cp.label.c_str(), fPill, cp.rect, &sfL, &infoBr);
            continue;
        }

        uint32_t bg = t.surface_bg;
        uint32_t brd = t.surface_border;
        uint32_t fg = t.text_sub;

        if (cp.disabled) {
            bg = t.surface_disabled;
            brd = t.divider;
            fg = t.text_muted;
        } else if (cp.is_primary) {
            bg = hov ? t.primary_hover : t.primary_bg;
            brd = bg;
            fg = t.primary_fg;
        } else if (cp.active) {
            bg = t.accent_cyan_bg;
            brd = t.accent_cyan;
            fg = t.accent_cyan_fg;
        } else if (hov) {
            bg = t.surface_hover;
            brd = t.accent_cyan;
            fg = t.text_main;
        }

        FillRR(gr, cp.rect, 6.0f, bg);
        DrawRR(gr, cp.rect, 6.0f, brd, cp.active ? 1.3f : 1.0f);

        if (cp.is_color_swatch) {
            Gdiplus::RectF sw_rc(cp.rect.X + 5.0f, cp.rect.Y + 4.0f, 18.0f, 18.0f);
            FillRR(gr, sw_rc, 4.0f, cp.swatch_argb);
            DrawRR(gr, sw_rc, 4.0f, t.dark_mode ? 0x66FFFFFFu : 0x55000000u, 1.0f);
            Gdiplus::SolidBrush txtBr{Gdiplus::Color(t.text_main)};
            Gdiplus::RectF lbl_rc(cp.rect.X + 27.0f, cp.rect.Y, cp.rect.Width - 40.0f, cp.rect.Height);
            gr.DrawString(cp.label.c_str(), -1, &fMono, lbl_rc, &sfL, &txtBr);
            Gdiplus::SolidBrush carBr{Gdiplus::Color(t.text_muted)};
            Gdiplus::RectF car_rc(cp.rect.X + cp.rect.Width - 16.0f, cp.rect.Y, 14.0f, cp.rect.Height);
            ui::DrawText(gr, L"\u25BE", fPill, car_rc, &sfC, &carBr);
        } else if (cp.is_pipette) {
            DrawStudioToolIcon(gr, StudioTool::Eyedropper, cp.rect.X + 14.0f, cp.rect.Y + cp.rect.Height * 0.5f, 14.0f, Gdiplus::Color(fg));
            Gdiplus::SolidBrush txtBr{Gdiplus::Color(fg)};
            Gdiplus::RectF lbl_rc(cp.rect.X + 24.0f, cp.rect.Y, cp.rect.Width - 28.0f, cp.rect.Height);
            gr.DrawString(cp.label.c_str(), -1, cp.active ? &fPillBold : &fPill, lbl_rc, &sfL, &txtBr);
        } else {
            Gdiplus::SolidBrush txtBr{Gdiplus::Color(fg)};
            ui::DrawText(gr, cp.label.c_str(), (cp.active || cp.is_primary) ? fPillBold : fPill, cp.rect, &sfC, &txtBr);
        }
    }

    // Sidebar collapse/expand toggle pill
    const bool t_hov = st.hover_sidebar_toggle;
    FillRR(gr, lo.sidebar_toggle_rect, 6.0f, t_hov ? t.surface_hover : t.surface_bg);
    DrawRR(gr, lo.sidebar_toggle_rect, 6.0f, t_hov ? t.accent_cyan : t.surface_border, 1.0f);
    Gdiplus::SolidBrush togBr{Gdiplus::Color(t.text_sub)};
    const wchar_t* tog_lbl = st.sidebar_collapsed ? L"\u25C2 Ebenen" : L"Ebenen \u25B8";
    ui::DrawText(gr, tog_lbl, fPill, lo.sidebar_toggle_rect, &sfC, &togBr);
}

void PaintStudioToolRail(
    Gdiplus::Graphics& gr,
    const StudioLayout& lo,
    const StudioState& st,
    const StudioTheme& t
) {
    if (lo.rail_w <= 0) return;

    Gdiplus::SolidBrush bgBr{Gdiplus::Color(t.rail_bg)};
    gr.FillRectangle(&bgBr, lo.rail_rect);
    Gdiplus::Pen divPen{Gdiplus::Color(t.divider), 1.0f};
    gr.DrawLine(
        &divPen,
        lo.rail_rect.X + lo.rail_rect.Width - 1.0f, lo.rail_rect.Y,
        lo.rail_rect.X + lo.rail_rect.Width - 1.0f, lo.rail_rect.Y + lo.rail_rect.Height
    );

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font fKey(&ff, 8.8f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font fTip(&ff, 11.2f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::StringFormat sfR;
    sfR.SetAlignment(Gdiplus::StringAlignmentFar);
    sfR.SetLineAlignment(Gdiplus::StringAlignmentFar);

    const RailBtn* hovered_rb = nullptr;
    for (const auto& rb : lo.rail_btns) {
        const bool is_active = (st.active_tool == rb.tool);
        const bool is_hov = (st.hover_rail_tool == static_cast<int>(rb.tool));
        if (is_hov) hovered_rb = &rb;

        if (is_active) {
            FillRR(gr, rb.rect, 8.0f, t.accent_cyan_bg);
            DrawRR(gr, rb.rect, 8.0f, t.accent_cyan, 1.3f);
            // Crisp 3px left cyan active indicator bar
            FillRR(gr, Gdiplus::RectF(1.0f, rb.rect.Y + 6.0f, 3.0f, rb.rect.Height - 12.0f), 1.5f, t.accent_cyan);
        } else if (is_hov) {
            FillRR(gr, rb.rect, 8.0f, t.surface_hover);
            DrawRR(gr, rb.rect, 8.0f, t.surface_border, 1.0f);
        }

        const uint32_t ico_col = is_active ? t.accent_cyan_fg : (is_hov ? t.text_main : t.text_sub);
        DrawStudioToolIcon(
            gr, rb.tool,
            rb.rect.X + rb.rect.Width * 0.5f - 1.0f,
            rb.rect.Y + rb.rect.Height * 0.5f - 1.0f,
            18.0f,
            Gdiplus::Color(ico_col)
        );

        // Subtle 1-key shortcut badge in bottom-right corner
        wchar_t ks[2] = { rb.key, 0 };
        Gdiplus::SolidBrush keyBr{Gdiplus::Color(is_active ? t.accent_cyan_fg : t.text_muted)};
        gr.DrawString(
            ks, -1, &fKey,
            Gdiplus::RectF(rb.rect.X, rb.rect.Y, rb.rect.Width - 3.0f, rb.rect.Height - 1.5f),
            &sfR, &keyBr
        );
    }

    // Floating tooltip when hovering a rail tool
    if (hovered_rb && hovered_rb->tooltip && hovered_rb->tooltip[0] != 0) {
        Gdiplus::RectF measure;
        gr.MeasureString(hovered_rb->tooltip, -1, &fTip, Gdiplus::PointF(0, 0), &measure);
        const float tw = measure.Width + 18.0f;
        const float th = 26.0f;
        Gdiplus::RectF trc(lo.rail_rect.X + lo.rail_rect.Width + 8.0f, hovered_rb->rect.Y + (hovered_rb->rect.Height - th) * 0.5f, tw, th);
        FillRR(gr, trc, 6.0f, 0xF00F172Au);
        DrawRR(gr, trc, 6.0f, t.accent_cyan, 1.0f);
        Gdiplus::SolidBrush tbr{Gdiplus::Color(0xFFF8FAFCu)};
        Gdiplus::StringFormat sfC;
        sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
        sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        ui::DrawText(gr, hovered_rb->tooltip, fTip, trc, &sfC, &tbr);
    }
}

void PaintStudioSidebar(
    Gdiplus::Graphics& gr,
    const StudioLayout& lo,
    const StudioLayoutInput& in,
    const StudioState& st,
    const StudioTheme& t,
    const std::vector<PS_Region>& regions,
    bool show_safe,
    int hover_region_idx
) {
    if (st.sidebar_collapsed || lo.sidebar_w <= 0) return;

    Gdiplus::SolidBrush sbBg{Gdiplus::Color(t.sidebar_bg)};
    gr.FillRectangle(&sbBg, lo.sidebar_rect);
    Gdiplus::Pen divPen{Gdiplus::Color(t.divider), 1.0f};
    gr.DrawLine(&divPen, lo.sidebar_rect.X, lo.sidebar_rect.Y, lo.sidebar_rect.X, lo.sidebar_rect.Y + lo.sidebar_rect.Height);

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font fSec(&ff, 12.5f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font fNum(&ff, 14.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font fMicro(&ff, 9.6f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font fBtn(&ff, 11.2f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font fRowTitle(&ff, 11.6f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font fRowSub(&ff, 10.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

    Gdiplus::SolidBrush mainBr{Gdiplus::Color(t.text_main)};
    Gdiplus::SolidBrush subBr{Gdiplus::Color(t.text_sub)};
    Gdiplus::SolidBrush mutedBr{Gdiplus::Color(t.text_muted)};

    Gdiplus::StringFormat sfC;
    sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
    sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sfC.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    sfC.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    Gdiplus::StringFormat sfEl;
    sfEl.SetAlignment(Gdiplus::StringAlignmentNear);
    sfEl.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sfEl.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    sfEl.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    const float sx = lo.sidebar_rect.X + 12.0f;
    const float sw = lo.sidebar_rect.Width - 24.0f;
    const float top_y = lo.sidebar_rect.Y + 12.0f;

    // --- Block 1: DSGVO-Schutz ---
    gr.DrawString(L"DSGVO-Schutz", -1, &fSec, Gdiplus::PointF(sx, top_y), &mainBr);

    int c_red = 0, c_rev = 0, c_safe = 0;
    for (const auto& r : regions) {
        if (r.action == "REDACT") ++c_red;
        else if (r.action == "REVIEW") ++c_rev;
        else ++c_safe;
    }

    auto paint_badge = [&](const Gdiplus::RectF& rc, int count, const wchar_t* tag, uint32_t col, bool dimmed) {
        const uint32_t fill = WithAlpha(col, t.dark_mode ? (dimmed ? 16 : 34) : (dimmed ? 12 : 24));
        const uint32_t brd = WithAlpha(col, dimmed ? 70 : 165);
        FillRR(gr, rc, 7.0f, fill);
        DrawRR(gr, rc, 7.0f, brd, 1.0f);
        wchar_t nbuf[16];
        swprintf_s(nbuf, L"%d", count);
        Gdiplus::SolidBrush cBr{Gdiplus::Color(dimmed ? t.text_muted : col)};
        gr.DrawString(nbuf, -1, &fNum, Gdiplus::RectF(rc.X, rc.Y + 2.0f, rc.Width, 20.0f), &sfC, &cBr);
        gr.DrawString(tag, -1, &fMicro, Gdiplus::RectF(rc.X, rc.Y + 21.0f, rc.Width, 16.0f), &sfC, &subBr);
    };

    paint_badge(lo.dsgvo_redact_badge, c_red, L"\u25A0 REDACT", t.redact_col, false);
    paint_badge(lo.dsgvo_review_badge, c_rev, L"\u25B2 REVIEW", t.review_col, false);
    paint_badge(lo.dsgvo_safe_badge, c_safe, show_safe ? L"\u25CB SAFE" : L"\u25CB AUS", t.safe_col, !show_safe);

    // 2x3 Action buttons
    for (const auto& ab : lo.sb_actions) {
        const bool hov = (!ab.disabled && st.hover_sb_btn_id == ab.cmd_id);
        uint32_t bg = t.surface_bg;
        uint32_t brd = t.surface_border;
        uint32_t fg = t.text_main;
        if (ab.disabled) {
            bg = t.surface_disabled;
            brd = t.divider;
            fg = t.text_muted;
        } else if (ab.highlight) {
            bg = hov ? 0xFF16A34Au : t.safe_col;
            brd = bg;
            fg = ContrastTextForBg(bg);
        } else if (ab.danger) {
            bg = hov ? WithAlpha(t.redact_col, 48) : t.surface_bg;
            brd = hov ? t.redact_col : WithAlpha(t.redact_col, 130);
            fg = t.redact_col;
        } else if (hov) {
            bg = t.surface_hover;
            brd = t.accent_cyan;
        }
        FillRR(gr, ab.rect, 6.0f, bg);
        DrawRR(gr, ab.rect, 6.0f, brd, 1.0f);
        Gdiplus::SolidBrush abBr{Gdiplus::Color(fg)};
        gr.DrawString(ab.label.c_str(), -1, &fBtn, ab.rect, &sfC, &abBr);
    }

    // Divider before Ebenen (Layers)
    const float layers_hdr_y = lo.filter_pills[0].Y - 24.0f;
    gr.DrawLine(&divPen, sx, layers_hdr_y - 7.0f, sx + sw, layers_hdr_y - 7.0f);

    const size_t total_layers = st.annotations.size() + regions.size();
    wchar_t lh_buf[48];
    swprintf_s(lh_buf, L"Ebenen (%zu)", total_layers);
    gr.DrawString(lh_buf, -1, &fSec, Gdiplus::PointF(sx, layers_hdr_y), &mainBr);

    // Filter pills: Alle | Masken | Vektor
    const wchar_t* flbls[3] = { L"Alle", L"Masken", L"Vektor" };
    for (int i = 0; i < 3; ++i) {
        const bool act = (st.layer_filter == i);
        const bool hov = (st.hover_ctx_id == (SCMD_FILTER_ALL + i));
        FillRR(gr, lo.filter_pills[static_cast<size_t>(i)], 5.0f, act ? t.accent_cyan_bg : (hov ? t.surface_hover : t.surface_bg));
        DrawRR(gr, lo.filter_pills[static_cast<size_t>(i)], 5.0f, act ? t.accent_cyan : t.surface_border, 1.0f);
        Gdiplus::SolidBrush fBr{Gdiplus::Color(act ? t.accent_cyan_fg : t.text_sub)};
        gr.DrawString(flbls[i], -1, &fMicro, lo.filter_pills[static_cast<size_t>(i)], &sfC, &fBr);
    }

    // --- Block 2: Scrollable Layers List ---
    Gdiplus::Region old_clip;
    gr.GetClip(&old_clip);
    gr.SetClip(lo.layers_clip_rect);

    if (lo.layer_rows.empty()) {
        const wchar_t* empty_msg = in.has_image
            ? L"Keine Ebenen in diesem Filter.\nNutze Werkzeuge links oder ziehe eine Maske."
            : L"Noch kein Screenshot geladen.\nKlicke oben auf \u201EBereich\u201C oder \u201EMonitor\u201C.";
        gr.DrawString(
            empty_msg, -1, &fRowSub,
            Gdiplus::RectF(sx + 4.0f, lo.layers_clip_rect.Y + 12.0f, sw - 8.0f, 80.0f),
            nullptr, &mutedBr
        );
    } else {
        for (size_t ri = 0; ri < lo.layer_rows.size(); ++ri) {
            const auto& lr = lo.layer_rows[ri];
            if (lr.row_rect.Y + lr.row_rect.Height < lo.layers_clip_rect.Y ||
                lr.row_rect.Y > lo.layers_clip_rect.Y + lo.layers_clip_rect.Height) {
                continue;
            }

            const bool is_hov_row = (st.hover_layer_idx == static_cast<int>(ri));
            bool is_selected = false;
            bool is_visible = true;
            uint32_t bar_col = t.accent_cyan;
            std::wstring title;
            std::wstring subtitle;
            StudioTool icon_tool = StudioTool::Redact;

            if (lr.is_annotation && lr.index >= 0 && lr.index < static_cast<int>(st.annotations.size())) {
                const auto& a = st.annotations[static_cast<size_t>(lr.index)];
                is_selected = (st.selected_ann_idx == lr.index);
                is_visible = a.visible;
                bar_col = (a.color_argb & 0x00FFFFFFu) | 0xFF000000u;
                title = AnnotationLayerTitle(a);
                subtitle = L"Vektor \u2022 " + FormatHexW(a.color_argb);
                icon_tool = ToolForAnnotationKind(a.kind);
            } else if (!lr.is_annotation && lr.index >= 0 && lr.index < static_cast<int>(regions.size())) {
                const auto& r = regions[static_cast<size_t>(lr.index)];
                is_selected = (hover_region_idx == lr.index);
                is_visible = (r.action == "REDACT");
                if (r.action == "REDACT") {
                    bar_col = t.redact_col;
                    const v2::RedactionStyle rs = v2::StyleFromRegion(r);
                    const wchar_t* stn = L"Blackout";
                    if (rs == v2::RedactionStyle::Pixelate) stn = L"Pixelig";
                    else if (rs == v2::RedactionStyle::Blur) stn = L"Blur";
                    else if (rs == v2::RedactionStyle::SmartFill) stn = L"Smart-Fill";
                    subtitle = std::wstring(L"\u25A0 REDACT \u2022 ") + stn;
                } else if (r.action == "REVIEW") {
                    bar_col = t.review_col;
                    subtitle = L"\u25B2 REVIEW \u2022 Pr\u00FCfen";
                } else {
                    bar_col = t.safe_col;
                    subtitle = L"\u25CB SAFE \u2022 Freigegeben";
                }
                std::wstring rtxt = ToWideUtf8(r.text);
                std::wstring dtype = ToWideUtf8(r.data_type);
                title = rtxt.empty() ? dtype : (rtxt + L" (" + dtype + L")");
                icon_tool = StudioTool::Redact;
            } else {
                continue;
            }

            const uint32_t rbg = is_selected
                ? t.accent_cyan_bg
                : (is_hov_row ? t.surface_hover : t.surface_bg);
            const uint32_t rbrd = is_selected
                ? t.accent_cyan
                : (is_hov_row ? t.surface_border : WithAlpha(t.surface_border, 150));
            FillRR(gr, lr.row_rect, 6.0f, rbg);
            DrawRR(gr, lr.row_rect, 6.0f, rbrd, is_selected ? 1.25f : 1.0f);

            // Left accent stripe
            FillRR(gr, Gdiplus::RectF(lr.row_rect.X + 4.0f, lr.row_rect.Y + 6.0f, 3.5f, lr.row_rect.Height - 12.0f), 1.8f,
                   is_visible ? bar_col : t.text_muted);

            // Mini vector icon
            DrawStudioToolIcon(
                gr, icon_tool,
                lr.row_rect.X + 20.0f, lr.row_rect.Y + lr.row_rect.Height * 0.5f,
                13.5f,
                Gdiplus::Color(is_visible ? bar_col : t.text_muted)
            );

            // Title & subtitle
            const float tx = lr.row_rect.X + 34.0f;
            const float tw = std::max(24.0f, lr.eye_rect.X - tx - 4.0f);
            Gdiplus::SolidBrush tBr{Gdiplus::Color(is_visible ? t.text_main : t.text_muted)};
            Gdiplus::SolidBrush sBr{Gdiplus::Color(t.text_muted)};
            ui::DrawText(gr, title.c_str(), fRowTitle, Gdiplus::RectF(tx, lr.row_rect.Y + 4.0f, tw, 17.0f), &sfEl, &tBr);
            ui::DrawText(gr, subtitle.c_str(), fRowSub, Gdiplus::RectF(tx, lr.row_rect.Y + 21.0f, tw, 15.0f), &sfEl, &sBr);

            // Eye toggle button
            const bool eye_hov = (is_hov_row && st.hover_layer_sub == 1);
            if (eye_hov) FillRR(gr, lr.eye_rect, 4.0f, t.surface_hover);
            DrawMiniEye(
                gr,
                lr.eye_rect.X + lr.eye_rect.Width * 0.5f,
                lr.eye_rect.Y + lr.eye_rect.Height * 0.5f,
                13.0f,
                eye_hov ? t.text_main : (is_visible ? t.text_sub : t.text_muted),
                is_visible
            );

            // Delete button
            const bool del_hov = (is_hov_row && st.hover_layer_sub == 2);
            if (del_hov) FillRR(gr, lr.del_rect, 4.0f, WithAlpha(t.redact_col, 48));
            DrawMiniCross(
                gr,
                lr.del_rect.X + lr.del_rect.Width * 0.5f,
                lr.del_rect.Y + lr.del_rect.Height * 0.5f,
                11.0f,
                del_hov ? t.redact_col : t.text_muted
            );
        }
    }

    gr.SetClip(&old_clip);
}

void PaintStudioStatusBar(
    Gdiplus::Graphics& gr,
    const StudioLayout& lo,
    const StudioState& st,
    const StudioTheme& t,
    int img_w,
    int img_h,
    bool has_image,
    bool raw_zeroed,
    bool net_ok,
    const std::wstring& hotkey_short
) {
    Gdiplus::SolidBrush bgBr{Gdiplus::Color(t.status_bg)};
    gr.FillRectangle(&bgBr, lo.status_rect);
    Gdiplus::Pen divPen{Gdiplus::Color(t.divider), 1.0f};
    gr.DrawLine(&divPen, 0.0f, lo.status_rect.Y, static_cast<float>(lo.cw), lo.status_rect.Y);

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font fSt(&ff, 11.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::Font fBold(&ff, 11.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

    Gdiplus::SolidBrush mainBr{Gdiplus::Color(t.text_main)};
    Gdiplus::SolidBrush subBr{Gdiplus::Color(t.text_sub)};
    Gdiplus::SolidBrush mutedBr{Gdiplus::Color(t.text_muted)};

    Gdiplus::StringFormat sfL;
    sfL.SetAlignment(Gdiplus::StringAlignmentNear);
    sfL.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sfL.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    Gdiplus::StringFormat sfR;
    sfR.SetAlignment(Gdiplus::StringAlignmentFar);
    sfR.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sfR.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    const float sy = lo.status_rect.Y;
    const float sh = lo.status_rect.Height;

    // Right-aligned badges first so left segments never overlap them on narrow windows.
    const std::wstring ram_txt = raw_zeroed ? L"RAM: 0x00 GENULLT" : L"RAM: AKTIV (Lokal)";
    const std::wstring right_meta = L"  |  " + ram_txt + L"  |  " + hotkey_short + L" [F8]";
    Gdiplus::RectF m_rc;
    gr.MeasureString(right_meta.c_str(), -1, &fSt, Gdiplus::PointF(0, 0), &m_rc);
    const float meta_w = std::ceil(m_rc.Width) + 8.0f;
    const float right_x = static_cast<float>(lo.cw) - 12.0f;

    const float net_w = 132.0f;
    const float net_x = std::max(12.0f, right_x - meta_w - net_w - 4.0f);
    const float left_limit = net_x - 8.0f;

    sfL.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    float x = 12.0f;
    auto draw_seg = [&](const std::wstring& txt, float w, bool bold = false) {
        if (x >= left_limit) return;
        const float draw_w = std::min(w, left_limit - x);
        if (draw_w < 16.0f) return;
        gr.DrawString(txt.c_str(), -1, bold ? &fBold : &fSt, Gdiplus::RectF(x, sy, draw_w, sh), &sfL, bold ? &mainBr : &subBr);
        x += draw_w;
        if (x + 10.0f < left_limit) {
            gr.DrawLine(&divPen, x, sy + 6.0f, x, sy + sh - 6.0f);
            x += 10.0f;
        } else {
            x = left_limit;
        }
    };

    wchar_t res_buf[48];
    if (has_image) {
        swprintf_s(res_buf, L"%d \u00D7 %d px", img_w, img_h);
    } else {
        wcscpy_s(res_buf, L"Kein Bild");
    }
    draw_seg(res_buf, 96.0f, false);

    wchar_t zm_buf[32];
    swprintf_s(zm_buf, L"Zoom %d%%", static_cast<int>(std::round(lo.canvas_scale * 100.0f)));
    draw_seg(zm_buf, 74.0f, false);

    draw_seg(StudioToolDisplayName(st.active_tool), 168.0f, true);

    // Live pipette readout (only drawn when it clears the right-aligned badges)
    if (x + 34.0f < left_limit) {
        const uint32_t pip_col = st.has_hovered_pixel ? st.hovered_pixel_argb : st.active_color_argb;
        Gdiplus::RectF dot_rc(x, sy + (sh - 12.0f) * 0.5f, 12.0f, 12.0f);
        FillRR(gr, dot_rc, 3.0f, pip_col);
        DrawRR(gr, dot_rc, 3.0f, t.surface_border, 1.0f);
        const std::wstring pip_txt = FormatHexW(pip_col) + L" " + FormatRgbW(pip_col);
        const float pip_w = std::min(180.0f, left_limit - (x + 17.0f));
        if (pip_w >= 24.0f) {
            gr.DrawString(pip_txt.c_str(), -1, &fSt, Gdiplus::RectF(x + 17.0f, sy, pip_w, sh), &sfL, &subBr);
        }
    }

    gr.DrawString(right_meta.c_str(), -1, &fSt, Gdiplus::RectF(right_x - meta_w, sy, meta_w, sh), &sfR, &mutedBr);

    // "● 0 Netzwerk-DLLs" pill badge
    const uint32_t net_col = net_ok ? t.safe_col : t.redact_col;
    Gdiplus::RectF net_rc(net_x, sy + 4.0f, net_w, sh - 8.0f);
    FillRR(gr, net_rc, 10.0f, WithAlpha(net_col, t.dark_mode ? 34 : 26));
    DrawRR(gr, net_rc, 10.0f, WithAlpha(net_col, 140), 1.0f);
    Gdiplus::SolidBrush dotBr{Gdiplus::Color(net_col)};
    gr.FillEllipse(&dotBr, net_rc.X + 8.0f, net_rc.Y + (net_rc.Height - 7.0f) * 0.5f, 7.0f, 7.0f);
    Gdiplus::SolidBrush netTxtBr{Gdiplus::Color(net_col)};
    gr.DrawString(
        net_ok ? L"0 Netzwerk-DLLs" : L"Netzwerk-Warnung",
        -1, &fBold,
        Gdiplus::RectF(net_rc.X + 19.0f, net_rc.Y, net_rc.Width - 22.0f, net_rc.Height),
        &sfL, &netTxtBr
    );
}

void PaintStudioSelectionOverlay(
    Gdiplus::Graphics& gr,
    const StudioLayout& lo,
    const StudioState& st,
    const StudioTheme& t,
    int img_w,
    int img_h
) {
    const float sc = lo.canvas_scale;
    const float ox = lo.canvas_ox;
    const float oy = lo.canvas_oy;

    auto to_win = [&](float ix, float iy) -> Gdiplus::PointF {
        return Gdiplus::PointF(ox + ix * sc, oy + iy * sc);
    };

    auto draw_handle = [&](float ix, float iy, bool is_ctrl = false) {
        const Gdiplus::PointF p = to_win(ix, iy);
        const float r = is_ctrl ? 5.5f : 5.0f;
        Gdiplus::SolidBrush fill{Gdiplus::Color(is_ctrl ? t.review_col : 0xFFFFFFFFu)};
        Gdiplus::Pen ring{Gdiplus::Color(t.accent_cyan), 2.0f};
        gr.FillEllipse(&fill, p.X - r, p.Y - r, r * 2.0f, r * 2.0f);
        gr.DrawEllipse(&ring, p.X - r, p.Y - r, r * 2.0f, r * 2.0f);
    };

    // 1. Live rubberband draft annotation preview
    if (st.drawing_ann) {
        const auto& a = st.draft_ann;
        Gdiplus::Color col(a.opacity, static_cast<BYTE>((a.color_argb >> 16) & 0xFFu),
                           static_cast<BYTE>((a.color_argb >> 8) & 0xFFu),
                           static_cast<BYTE>(a.color_argb & 0xFFu));
        Gdiplus::Pen pen{col, std::max(1.5f, a.stroke_width * sc)};
        pen.SetLineCap(Gdiplus::LineCapRound, Gdiplus::LineCapRound, Gdiplus::DashCapRound);
        pen.SetLineJoin(Gdiplus::LineJoinRound);

        if (a.kind == AnnotationKind::Arrow) {
            const Gdiplus::PointF p1 = to_win(a.x1, a.y1);
            const Gdiplus::PointF p2 = to_win(a.x2, a.y2);
            if (a.arrow_style == ArrowStyle::Curved) {
                const Gdiplus::PointF c = to_win(a.ctrl_x, a.ctrl_y);
                const Gdiplus::PointF c1(p1.X + (2.0f / 3.0f) * (c.X - p1.X), p1.Y + (2.0f / 3.0f) * (c.Y - p1.Y));
                const Gdiplus::PointF c2(p2.X + (2.0f / 3.0f) * (c.X - p2.X), p2.Y + (2.0f / 3.0f) * (c.Y - p2.Y));
                gr.DrawBezier(&pen, p1, c1, c2, p2);
            } else {
                gr.DrawLine(&pen, p1, p2);
            }
        } else if (a.kind == AnnotationKind::Shape || a.kind == AnnotationKind::FillBox) {
            const float lx = std::min(a.x1, a.x2);
            const float ly = std::min(a.y1, a.y2);
            const float lw = std::abs(a.x2 - a.x1);
            const float lh = std::abs(a.y2 - a.y1);
            const Gdiplus::RectF r(ox + lx * sc, oy + ly * sc, lw * sc, lh * sc);
            if (a.kind == AnnotationKind::FillBox || a.filled) {
                Gdiplus::SolidBrush fb{col};
                if (a.shape_style == ShapeStyle::Ellipse && a.kind == AnnotationKind::Shape) {
                    gr.FillEllipse(&fb, r);
                } else {
                    gr.FillRectangle(&fb, r);
                }
            }
            if (a.kind == AnnotationKind::Shape) {
                if (a.shape_style == ShapeStyle::Ellipse) gr.DrawEllipse(&pen, r);
                else if (a.shape_style == ShapeStyle::RoundedRect) DrawRR(gr, r, 10.0f * sc, a.color_argb, std::max(1.5f, a.stroke_width * sc));
                else gr.DrawRectangle(&pen, r);
            }
        } else if ((a.kind == AnnotationKind::Highlighter || a.kind == AnnotationKind::Freehand) && a.points.size() >= 2) {
            std::vector<Gdiplus::PointF> pts;
            pts.reserve(a.points.size());
            for (const auto& pt : a.points) pts.push_back(to_win(pt.x, pt.y));
            gr.DrawLines(&pen, pts.data(), static_cast<INT>(pts.size()));
        }
    }

    // 2. Selected annotation outline & resize/bezier handles
    if (st.selected_ann_idx >= 0 && st.selected_ann_idx < static_cast<int>(st.annotations.size())) {
        const auto& a = st.annotations[static_cast<size_t>(st.selected_ann_idx)];
        if (a.visible) {
            if (a.kind == AnnotationKind::Arrow) {
                if (a.arrow_style == ArrowStyle::Curved) {
                    Gdiplus::Pen guide{Gdiplus::Color(160, 6, 182, 212), 1.2f};
                    guide.SetDashStyle(Gdiplus::DashStyleDash);
                    const Gdiplus::PointF p1 = to_win(a.x1, a.y1);
                    const Gdiplus::PointF pc = to_win(a.ctrl_x, a.ctrl_y);
                    const Gdiplus::PointF p2 = to_win(a.x2, a.y2);
                    gr.DrawLine(&guide, p1, pc);
                    gr.DrawLine(&guide, pc, p2);
                    draw_handle(a.ctrl_x, a.ctrl_y, true);
                }
                draw_handle(a.x1, a.y1);
                draw_handle(a.x2, a.y2);
            } else {
                const BoundsF b = GetAnnotationBounds(a);
                const Gdiplus::RectF r(ox + b.x * sc - 3.0f, oy + b.y * sc - 3.0f, b.w * sc + 6.0f, b.h * sc + 6.0f);
                Gdiplus::Pen selPen{Gdiplus::Color(t.accent_cyan), 1.5f};
                selPen.SetDashStyle(Gdiplus::DashStyleDash);
                gr.DrawRectangle(&selPen, r);
                if (a.kind == AnnotationKind::Shape || a.kind == AnnotationKind::FillBox) {
                    draw_handle(b.x, b.y);
                    draw_handle(b.x + b.w, b.y);
                    draw_handle(b.x, b.y + b.h);
                    draw_handle(b.x + b.w, b.y + b.h);
                }
            }
        }
    }

    // 3. Crop overlay (when Crop tool active or active crop set)
    const CropRect& cr = st.crop_draft.active ? st.crop_draft : st.crop;
    if (cr.active && cr.w >= kMinCropSize && cr.h >= kMinCropSize && img_w > 0 && img_h > 0) {
        const float img_x0 = ox;
        const float img_y0 = oy;
        const float img_rw = static_cast<float>(img_w) * sc;
        const float img_rh = static_cast<float>(img_h) * sc;

        const float cx = ox + static_cast<float>(cr.x) * sc;
        const float cy = oy + static_cast<float>(cr.y) * sc;
        const float cw_c = static_cast<float>(cr.w) * sc;
        const float ch_c = static_cast<float>(cr.h) * sc;

        Gdiplus::SolidBrush dimBr{Gdiplus::Color(135, 0, 0, 0)};
        gr.FillRectangle(&dimBr, img_x0, img_y0, img_rw, std::max(0.0f, cy - img_y0));
        gr.FillRectangle(&dimBr, img_x0, cy + ch_c, img_rw, std::max(0.0f, (img_y0 + img_rh) - (cy + ch_c)));
        gr.FillRectangle(&dimBr, img_x0, cy, std::max(0.0f, cx - img_x0), ch_c);
        gr.FillRectangle(&dimBr, cx + cw_c, cy, std::max(0.0f, (img_x0 + img_rw) - (cx + cw_c)), ch_c);

        Gdiplus::Pen cropPen{Gdiplus::Color(t.accent_cyan), 2.0f};
        gr.DrawRectangle(&cropPen, cx, cy, cw_c, ch_c);

        // Rule-of-thirds gridlines
        Gdiplus::Pen gridPen{Gdiplus::Color(115, 255, 255, 255), 1.0f};
        gr.DrawLine(&gridPen, cx + cw_c / 3.0f, cy, cx + cw_c / 3.0f, cy + ch_c);
        gr.DrawLine(&gridPen, cx + (cw_c * 2.0f) / 3.0f, cy, cx + (cw_c * 2.0f) / 3.0f, cy + ch_c);
        gr.DrawLine(&gridPen, cx, cy + ch_c / 3.0f, cx + cw_c, cy + ch_c / 3.0f);
        gr.DrawLine(&gridPen, cx, cy + (ch_c * 2.0f) / 3.0f, cx + cw_c, cy + (ch_c * 2.0f) / 3.0f);

        // Pixel dimension badge
        wchar_t dbuf[48];
        swprintf_s(dbuf, L"%d \u00D7 %d px", cr.w, cr.h);
        Gdiplus::RectF drc(cx + 8.0f, std::max(img_y0 + 6.0f, cy - 26.0f), 104.0f, 22.0f);
        FillRR(gr, drc, 5.0f, 0xE60F172Au);
        DrawRR(gr, drc, 5.0f, t.accent_cyan, 1.0f);
        Gdiplus::FontFamily ff(L"Segoe UI");
        Gdiplus::Font fDim(&ff, 10.8f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::SolidBrush wBr{Gdiplus::Color(0xFFFFFFFFu)};
        Gdiplus::StringFormat sfC;
        sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
        sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        gr.DrawString(dbuf, -1, &fDim, drc, &sfC, &wBr);
    }
}

void PaintPipetteLoupe(
    Gdiplus::Graphics& gr,
    const StudioLayout& lo,
    const StudioState& st,
    const StudioTheme& t,
    const std::vector<uint8_t>& bgra,
    int img_w,
    int img_h
) {
    const bool show = (st.active_tool == StudioTool::Eyedropper && (st.cursor_on_image || st.force_show_loupe));
    if (!show || bgra.empty() || img_w <= 0 || img_h <= 0) return;

    const int px = std::max(0, std::min(img_w - 1, st.cursor_img_x));
    const int py = std::max(0, std::min(img_h - 1, st.cursor_img_y));
    const float anchor_x = lo.canvas_ox + static_cast<float>(px) * lo.canvas_scale;
    const float anchor_y = lo.canvas_oy + static_cast<float>(py) * lo.canvas_scale;

    constexpr int kGrid = 9;
    constexpr int kHalf = kGrid / 2;
    constexpr float kCell = 13.0f;
    const float grid_sz = static_cast<float>(kGrid) * kCell; // 117px
    const float pad = 8.0f;
    const float footer_h = 44.0f;
    const float box_w = grid_sz + pad * 2.0f;
    const float box_h = grid_sz + pad * 2.0f + footer_h;

    float lx = anchor_x + 22.0f;
    float ly = anchor_y - box_h * 0.45f;
    if (lx + box_w > lo.canvas_rect.X + lo.canvas_rect.Width - 10.0f) {
        lx = anchor_x - box_w - 22.0f;
    }
    lx = std::max(lo.canvas_rect.X + 8.0f, std::min(lx, lo.canvas_rect.X + lo.canvas_rect.Width - box_w - 8.0f));
    ly = std::max(lo.canvas_rect.Y + 8.0f, std::min(ly, lo.canvas_rect.Y + lo.canvas_rect.Height - box_h - 8.0f));

    // Clip to canvas viewport so loupe never bleeds into sidebar/header
    Gdiplus::Region old_clip;
    gr.GetClip(&old_clip);
    gr.SetClip(lo.canvas_rect);

    // Subtle pointer line from sampled pixel to loupe + target reticle on canvas
    {
        Gdiplus::Pen reticleOuter{Gdiplus::Color(0xE0000000u), 2.2f};
        Gdiplus::Pen reticleInner{Gdiplus::Color(0xFFFFFFFFu), 1.2f};
        gr.DrawEllipse(&reticleOuter, anchor_x - 6.0f, anchor_y - 6.0f, 12.0f, 12.0f);
        gr.DrawEllipse(&reticleInner, anchor_x - 6.0f, anchor_y - 6.0f, 12.0f, 12.0f);
    }

    // Soft drop shadow
    FillRR(gr, Gdiplus::RectF(lx + 4.0f, ly + 6.0f, box_w, box_h), 11.0f, 0x5A000000u);

    // Loupe frame
    const Gdiplus::RectF box_rc(lx, ly, box_w, box_h);
    FillRR(gr, box_rc, 10.0f, 0xF5141820u);
    DrawRR(gr, box_rc, 10.0f, t.accent_cyan, 1.5f);

    // 9x9 magnified pixel grid
    const float gx0 = lx + pad;
    const float gy0 = ly + pad;
    const auto old_sm = gr.GetSmoothingMode();
    gr.SetSmoothingMode(Gdiplus::SmoothingModeNone);

    Gdiplus::Pen gridPen{Gdiplus::Color(52, 255, 255, 255), 1.0f};
    uint32_t center_argb = 0xFF000000u;
    for (int dy = -kHalf; dy <= kHalf; ++dy) {
        for (int dx = -kHalf; dx <= kHalf; ++dx) {
            const int sx = std::max(0, std::min(img_w - 1, px + dx));
            const int sy = std::max(0, std::min(img_h - 1, py + dy));
            uint32_t argb = 0xFF000000u;
            SamplePixelBgra(bgra, img_w, img_h, sx, sy, argb);
            if (dx == 0 && dy == 0) center_argb = argb;

            const float cx = gx0 + static_cast<float>(dx + kHalf) * kCell;
            const float cy = gy0 + static_cast<float>(dy + kHalf) * kCell;
            Gdiplus::SolidBrush cb{Gdiplus::Color(argb)};
            gr.FillRectangle(&cb, cx, cy, kCell, kCell);
            gr.DrawRectangle(&gridPen, cx, cy, kCell, kCell);
        }
    }

    // High-contrast double reticle around center pixel (4, 4)
    const float mid_x = gx0 + static_cast<float>(kHalf) * kCell;
    const float mid_y = gy0 + static_cast<float>(kHalf) * kCell;
    Gdiplus::Pen blkPen{Gdiplus::Color(0xFF000000u), 2.2f};
    Gdiplus::Pen whtPen{Gdiplus::Color(0xFFFFFFFFu), 1.2f};
    gr.DrawRectangle(&blkPen, mid_x - 1.0f, mid_y - 1.0f, kCell + 2.0f, kCell + 2.0f);
    gr.DrawRectangle(&whtPen, mid_x, mid_y, kCell, kCell);

    gr.SetSmoothingMode(old_sm);

    // Outer frame around pixel grid
    DrawRR(gr, Gdiplus::RectF(gx0, gy0, grid_sz, grid_sz), 2.0f, 0x99FFFFFFu, 1.0f);

    // Footer: color preview dot + #RRGGBB + RGB(r,g,b)
    const float fy = gy0 + grid_sz + 8.0f;
    Gdiplus::RectF sw_rc(gx0, fy + 4.0f, 24.0f, 24.0f);
    FillRR(gr, sw_rc, 6.0f, center_argb);
    DrawRR(gr, sw_rc, 6.0f, 0xCCFFFFFFu, 1.2f);

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font fHex(&ff, 12.2f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font fRgb(&ff, 10.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::SolidBrush wBr{Gdiplus::Color(0xFFF8FAFCu)};
    Gdiplus::SolidBrush mBr{Gdiplus::Color(0xFFCBD5E1u)};

    const std::wstring hex_w = FormatHexW(center_argb);
    const std::wstring rgb_w = FormatRgbW(center_argb);
    gr.DrawString(hex_w.c_str(), -1, &fHex, Gdiplus::PointF(gx0 + 31.0f, fy + 1.0f), &wBr);
    gr.DrawString(rgb_w.c_str(), -1, &fRgb, Gdiplus::PointF(gx0 + 31.0f, fy + 17.0f), &mBr);

    gr.SetClip(&old_clip);
}

void PaintColorPickerPopover(
    Gdiplus::Graphics& gr,
    const StudioLayout& lo,
    const StudioState& st,
    const StudioTheme& t
) {
    if (!st.color_picker_open) return;

    const auto& pk = lo.picker;

    // Soft elevated drop shadow
    FillRR(gr, Gdiplus::RectF(pk.popover_rect.X + 4.0f, pk.popover_rect.Y + 7.0f, pk.popover_rect.Width, pk.popover_rect.Height), 12.0f, 0x5C000000u);
    FillRR(gr, pk.popover_rect, 10.0f, t.popover_bg);
    DrawRR(gr, pk.popover_rect, 10.0f, t.popover_border, 1.3f);

    // 1. 2D Saturation / Value Square (rendered at exact pixel resolution via HsvToArgb)
    {
        const int sv_w = std::max(16, static_cast<int>(std::round(pk.sv_rect.Width)));
        const int sv_h = std::max(16, static_cast<int>(std::round(pk.sv_rect.Height)));
        std::vector<uint8_t> sv_buf(static_cast<size_t>(sv_w) * static_cast<size_t>(sv_h) * 4u);
        for (int y = 0; y < sv_h; ++y) {
            const float v = 1.0f - static_cast<float>(y) / static_cast<float>(sv_h - 1);
            uint8_t* row = sv_buf.data() + static_cast<size_t>(y) * static_cast<size_t>(sv_w) * 4u;
            for (int x = 0; x < sv_w; ++x) {
                const float s = static_cast<float>(x) / static_cast<float>(sv_w - 1);
                const uint32_t argb = HsvToArgb(st.picker_h, s, v, 255);
                row[x * 4 + 0] = static_cast<uint8_t>(argb & 0xFFu);
                row[x * 4 + 1] = static_cast<uint8_t>((argb >> 8) & 0xFFu);
                row[x * 4 + 2] = static_cast<uint8_t>((argb >> 16) & 0xFFu);
                row[x * 4 + 3] = 255;
            }
        }
        Gdiplus::Bitmap sv_bmp(sv_w, sv_h, sv_w * 4, PixelFormat32bppARGB, sv_buf.data());
        gr.DrawImage(&sv_bmp, pk.sv_rect.X, pk.sv_rect.Y, pk.sv_rect.Width, pk.sv_rect.Height);
        DrawRR(gr, pk.sv_rect, 4.0f, t.surface_border, 1.0f);

        // Crosshair thumb on SV square
        const float tx = pk.sv_rect.X + std::max(0.0f, std::min(1.0f, st.picker_s)) * pk.sv_rect.Width;
        const float ty = pk.sv_rect.Y + (1.0f - std::max(0.0f, std::min(1.0f, st.picker_v))) * pk.sv_rect.Height;
        Gdiplus::Pen outer{Gdiplus::Color(0xE0000000u), 2.6f};
        Gdiplus::Pen inner{Gdiplus::Color(0xFFFFFFFFu), 1.6f};
        gr.DrawEllipse(&outer, tx - 6.5f, ty - 6.5f, 13.0f, 13.0f);
        gr.DrawEllipse(&inner, tx - 6.5f, ty - 6.5f, 13.0f, 13.0f);
    }

    // 2. Vertical Rainbow Hue Bar
    {
        const int hw = std::max(8, static_cast<int>(std::round(pk.hue_rect.Width)));
        const int hh = std::max(16, static_cast<int>(std::round(pk.hue_rect.Height)));
        std::vector<uint8_t> h_buf(static_cast<size_t>(hw) * static_cast<size_t>(hh) * 4u);
        for (int y = 0; y < hh; ++y) {
            const float h = (static_cast<float>(y) / static_cast<float>(hh - 1)) * 359.5f;
            const uint32_t argb = HsvToArgb(h, 1.0f, 1.0f, 255);
            uint8_t* row = h_buf.data() + static_cast<size_t>(y) * static_cast<size_t>(hw) * 4u;
            for (int x = 0; x < hw; ++x) {
                row[x * 4 + 0] = static_cast<uint8_t>(argb & 0xFFu);
                row[x * 4 + 1] = static_cast<uint8_t>((argb >> 8) & 0xFFu);
                row[x * 4 + 2] = static_cast<uint8_t>((argb >> 16) & 0xFFu);
                row[x * 4 + 3] = 255;
            }
        }
        Gdiplus::Bitmap h_bmp(hw, hh, hw * 4, PixelFormat32bppARGB, h_buf.data());
        gr.DrawImage(&h_bmp, pk.hue_rect.X, pk.hue_rect.Y, pk.hue_rect.Width, pk.hue_rect.Height);
        DrawRR(gr, pk.hue_rect, 4.0f, t.surface_border, 1.0f);

        // Hue indicator bar
        const float hy = pk.hue_rect.Y + (std::max(0.0f, std::min(360.0f, st.picker_h)) / 360.0f) * pk.hue_rect.Height;
        Gdiplus::RectF hthumb(pk.hue_rect.X - 2.0f, hy - 3.5f, pk.hue_rect.Width + 4.0f, 7.0f);
        FillRR(gr, hthumb, 3.0f, 0xFFFFFFFFu);
        DrawRR(gr, hthumb, 3.0f, 0xCC0F172Au, 1.3f);
    }

    // 3. Preview Swatch + #RRGGBB / RGB(r,g,b) + HEX kopieren button
    FillRR(gr, pk.preview_rect, 7.0f, st.active_color_argb);
    DrawRR(gr, pk.preview_rect, 7.0f, t.surface_border, 1.2f);

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font fHex(&ff, 13.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font fRgb(&ff, 10.6f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::Font fLbl(&ff, 10.4f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font fBtn(&ff, 11.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

    Gdiplus::SolidBrush mainBr{Gdiplus::Color(t.text_main)};
    Gdiplus::SolidBrush subBr{Gdiplus::Color(t.text_sub)};
    Gdiplus::SolidBrush mutedBr{Gdiplus::Color(t.text_muted)};

    const std::wstring hex_w = FormatHexW(st.active_color_argb);
    const std::wstring rgb_w = FormatRgbW(st.active_color_argb);
    gr.DrawString(hex_w.c_str(), -1, &fHex, Gdiplus::PointF(pk.preview_rect.X + 38.0f, pk.preview_rect.Y - 1.0f), &mainBr);
    gr.DrawString(rgb_w.c_str(), -1, &fRgb, Gdiplus::PointF(pk.preview_rect.X + 38.0f, pk.preview_rect.Y + 16.0f), &subBr);

    FillRR(gr, pk.copy_hex_rect, 6.0f, st.hover_picker_copy ? t.surface_hover : t.surface_bg);
    DrawRR(gr, pk.copy_hex_rect, 6.0f, st.hover_picker_copy ? t.accent_cyan : t.surface_border, 1.0f);
    Gdiplus::StringFormat sfC;
    sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
    sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    gr.DrawString(L"HEX kopieren", -1, &fBtn, pk.copy_hex_rect, &sfC, &mainBr);

    // 4. 8 Curated Studio Swatches
    gr.DrawString(L"Studio-Farben", -1, &fLbl, Gdiplus::PointF(pk.popover_rect.X + 14.0f, pk.studio_swatches[0].Y - 17.0f), &mutedBr);
    for (size_t i = 0; i < 8; ++i) {
        const auto& rc = pk.studio_swatches[i];
        const uint32_t col = kCuratedStudioSwatches[i];
        const bool sel = ((st.active_color_argb & 0x00FFFFFFu) == (col & 0x00FFFFFFu));
        const bool hov = (st.hover_studio_swatch == static_cast<int>(i));
        FillRR(gr, rc, 6.0f, col);
        DrawRR(gr, rc, 6.0f, (sel || hov) ? t.accent_cyan : (t.dark_mode ? 0x55FFFFFFu : 0x44000000u), sel ? 2.2f : 1.0f);
    }

    // 5. 6 Recent Pipette Swatches
    gr.DrawString(L"Zuletzt per Pipette", -1, &fLbl, Gdiplus::PointF(pk.popover_rect.X + 14.0f, pk.recent_swatches[0].Y - 17.0f), &mutedBr);
    for (size_t i = 0; i < 6; ++i) {
        const auto& rc = pk.recent_swatches[i];
        if (i < st.recent_colors.size()) {
            const uint32_t col = st.recent_colors[i];
            const bool sel = ((st.active_color_argb & 0x00FFFFFFu) == (col & 0x00FFFFFFu));
            const bool hov = (st.hover_recent_swatch == static_cast<int>(i));
            FillRR(gr, rc, 6.0f, col);
            DrawRR(gr, rc, 6.0f, (sel || hov) ? t.accent_cyan : (t.dark_mode ? 0x55FFFFFFu : 0x44000000u), sel ? 2.2f : 1.0f);
        } else {
            FillRR(gr, rc, 6.0f, t.surface_disabled);
            Gdiplus::Pen dash{Gdiplus::Color(t.surface_border), 1.0f};
            dash.SetDashStyle(Gdiplus::DashStyleDot);
            Gdiplus::GraphicsPath p;
            AddRR(p, rc.X, rc.Y, rc.Width, rc.Height, 6.0f);
            gr.DrawPath(&dash, &p);
        }
    }
}

bool EnsureStudioPreviewBuffer(
    StudioState& st,
    const std::vector<uint8_t>& raw_bgra,
    int img_w,
    int img_h,
    const std::vector<PS_Region>& regions
) {
    if (raw_bgra.empty() || img_w <= 0 || img_h <= 0) {
        st.preview_bgra.clear();
        st.preview_w = 0;
        st.preview_h = 0;
        return false;
    }
    if (st.rendered_rev == st.preview_rev &&
        st.preview_w == img_w && st.preview_h == img_h &&
        st.preview_bgra.size() == static_cast<size_t>(img_w) * static_cast<size_t>(img_h) * 4u) {
        return true;
    }

    // Build WYSIWYG preview: Stage 1 redaction effects for REDACT regions, then Stage 2 visible annotations.
    // Source raw_bgra is NEVER modified!
    const std::vector<v2::Box> boxes = v2::BuildEffectBoxes(regions, img_w, img_h, raw_bgra);
    if (!v2::RenderRedactedCopy(raw_bgra, img_w, img_h, boxes, st.preview_bgra)) {
        return false;
    }
    if (!st.annotations.empty()) {
        CompositeAnnotationsOntoBgra(st.preview_bgra, img_w, img_h, st.annotations);
    }
    st.preview_w = img_w;
    st.preview_h = img_h;
    st.rendered_rev = st.preview_rev;
    return true;
}

void CenterCanvasOnReviewRect(
    StudioState& st,
    const StudioLayout& lo,
    const PS_Region& reg
) {
    if (lo.canvas_scale <= 0.0f || lo.canvas_rect.Width <= 40.0f || lo.canvas_rect.Height <= 40.0f) {
        return;
    }
    const float sx1 = lo.canvas_ox + static_cast<float>(reg.x) * lo.canvas_scale;
    const float sy1 = lo.canvas_oy + static_cast<float>(reg.y) * lo.canvas_scale;
    const float sx2 = lo.canvas_ox + static_cast<float>(reg.x + reg.w) * lo.canvas_scale;
    const float sy2 = lo.canvas_oy + static_cast<float>(reg.y + reg.h) * lo.canvas_scale;

    const float pad = 28.0f;
    const bool already_visible =
        (sx1 >= lo.canvas_rect.X + pad) &&
        (sx2 <= lo.canvas_rect.X + lo.canvas_rect.Width - pad) &&
        (sy1 >= lo.canvas_rect.Y + pad) &&
        (sy2 <= lo.canvas_rect.Y + lo.canvas_rect.Height - pad);
    if (already_visible) return;

    if (st.view.scale <= 0.0f) {
        st.view.scale = std::max(kEditorMinZoom, std::min(kEditorMaxZoom, lo.canvas_scale));
    }
    const float rcx = static_cast<float>(reg.x) + static_cast<float>(reg.w) * 0.5f;
    const float rcy = static_cast<float>(reg.y) + static_cast<float>(reg.h) * 0.5f;
    st.view.pan_x = lo.canvas_rect.Width * 0.5f - rcx * st.view.scale;
    st.view.pan_y = lo.canvas_rect.Height * 0.5f - rcy * st.view.scale;
}

void PaintStudioSessionTray(
    Gdiplus::Graphics& gr,
    const StudioLayout& lo,
    const StudioLayoutInput& in,
    const StudioState& st,
    const StudioTheme& t
) {
    if (lo.tray_strip_rect.Height <= 0.0f || in.tray_slots.size() < 2) return;

    Gdiplus::SolidBrush bgBr{Gdiplus::Color(t.context_bg)};
    gr.FillRectangle(&bgBr, lo.tray_strip_rect);
    Gdiplus::Pen topDiv{Gdiplus::Color(t.divider), 1.0f};
    gr.DrawLine(
        &topDiv,
        lo.tray_strip_rect.X,
        lo.tray_strip_rect.Y,
        lo.tray_strip_rect.X + lo.tray_strip_rect.Width,
        lo.tray_strip_rect.Y
    );

    Gdiplus::Region old_clip;
    gr.GetClip(&old_clip);
    gr.SetClip(lo.tray_strip_rect);

    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font fLbl(&ff, 10.8f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font fBadge(&ff, 10.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font fMeta(&ff, 10.6f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::Font fClose(&ff, 9.6f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

    Gdiplus::StringFormat sfL;
    sfL.SetAlignment(Gdiplus::StringAlignmentNear);
    sfL.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sfL.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
    sfL.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    Gdiplus::StringFormat sfR;
    sfR.SetAlignment(Gdiplus::StringAlignmentFar);
    sfR.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    sfR.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

    Gdiplus::StringFormat sfC;
    sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
    sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);

    const size_t n = std::min(lo.tray_slots.size(), in.tray_slots.size());
    for (size_t i = 0; i < n; ++i) {
        const TraySlotHit& hit = lo.tray_slots[i];
        const TraySlotView& tv = in.tray_slots[i];
        const bool is_hov = (st.hover_tray_slot_id == tv.id);
        const bool close_hov = (st.hover_tray_close_id == tv.id);

        const uint32_t card_bg = tv.active ? t.accent_cyan_bg : (is_hov ? t.surface_hover : t.surface_bg);
        const uint32_t card_bd = tv.active ? t.accent_cyan : t.surface_border;
        FillRR(gr, hit.card_rect, 8.0f, card_bg);
        DrawRR(gr, hit.card_rect, 8.0f, card_bd, tv.active ? 2.0f : 1.0f);

        // Redacted-only thumbnail preview
        FillRR(gr, hit.thumb_rect, 4.0f, t.canvas_well);
        if (tv.thumb_bgra && tv.thumb_w > 0 && tv.thumb_h > 0 &&
            tv.thumb_bgra->size() >= static_cast<size_t>(tv.thumb_w) * static_cast<size_t>(tv.thumb_h) * 4ull) {
            Gdiplus::Bitmap tbmp(
                tv.thumb_w, tv.thumb_h, tv.thumb_w * 4,
                PixelFormat32bppARGB,
                const_cast<BYTE*>(tv.thumb_bgra->data())
            );
            const auto old_interp = gr.GetInterpolationMode();
            gr.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBilinear);
            gr.DrawImage(
                &tbmp,
                hit.thumb_rect.X + 1.0f, hit.thumb_rect.Y + 1.0f,
                hit.thumb_rect.Width - 2.0f, hit.thumb_rect.Height - 2.0f
            );
            gr.SetInterpolationMode(old_interp);
        }
        DrawRR(gr, hit.thumb_rect, 4.0f, t.divider, 1.0f);

        // Per-slot close button
        if (close_hov) {
            FillRR(gr, hit.close_rect, 4.0f, WithAlpha(t.redact_col, 210));
        }
        Gdiplus::SolidBrush clBr{Gdiplus::Color(close_hov ? 0xFFFFFFFFu : t.text_muted)};
        ui::DrawText(gr, L"\u2715", fClose, hit.close_rect, &sfC, &clBr);

        const float tx = hit.thumb_rect.X + hit.thumb_rect.Width + 7.0f;
        const float tw = std::max(24.0f, hit.close_rect.X - tx - 2.0f);
        Gdiplus::SolidBrush mainBr{Gdiplus::Color(t.text_main)};
        ui::DrawText(gr, tv.label.c_str(), fLbl, Gdiplus::RectF(tx, hit.card_rect.Y + 5.0f, tw, 16.0f), &sfL, &mainBr);

        // Accessible shape + count status line (redact square, optional review triangle, optional check)
        float bx = tx;
        wchar_t red_buf[24]{};
        swprintf_s(red_buf, L"\u25A0 %d", tv.redact_count);
        Gdiplus::SolidBrush redBr{Gdiplus::Color(t.redact_col)};
        ui::DrawText(gr, red_buf, fBadge, Gdiplus::RectF(bx, hit.card_rect.Y + 25.0f, 38.0f, 18.0f), &sfL, &redBr);
        bx += 36.0f;

        if (tv.review_count > 0 && bx + 30.0f <= hit.card_rect.X + hit.card_rect.Width - 4.0f) {
            wchar_t rev_buf[24]{};
            swprintf_s(rev_buf, L"\u25B2 %d", tv.review_count);
            Gdiplus::SolidBrush revBr{Gdiplus::Color(t.review_col)};
            ui::DrawText(gr, rev_buf, fBadge, Gdiplus::RectF(bx, hit.card_rect.Y + 25.0f, 36.0f, 18.0f), &sfL, &revBr);
            bx += 34.0f;
        }
        if (tv.exported && bx + 16.0f <= hit.card_rect.X + hit.card_rect.Width - 4.0f) {
            Gdiplus::SolidBrush okBr{Gdiplus::Color(t.safe_col)};
            ui::DrawText(gr, L"\u2713", fBadge, Gdiplus::RectF(bx, hit.card_rect.Y + 25.0f, 18.0f, 18.0f), &sfL, &okBr);
        }
    }

    // Right status + RAM Wipe All button
    const double mb = static_cast<double>(in.tray_total_bytes) / (1024.0 * 1024.0);
    wchar_t mem_buf[64]{};
    if (mb >= 10.0) {
        swprintf_s(mem_buf, L"RAM: %d/%d \u2022 %.0f MB", static_cast<int>(in.tray_slots.size()), in.tray_max_slots, mb);
    } else {
        swprintf_s(mem_buf, L"RAM: %d/%d \u2022 %.1f MB", static_cast<int>(in.tray_slots.size()), in.tray_max_slots, mb);
    }
    Gdiplus::SolidBrush subBr{Gdiplus::Color(t.text_sub)};
    ui::DrawText(
        gr, mem_buf, fMeta,
        Gdiplus::RectF(lo.tray_strip_rect.X + lo.tray_strip_rect.Width - 152.0f, lo.tray_strip_rect.Y + 8.0f, 140.0f, 18.0f),
        &sfR, &subBr
    );

    const uint32_t wipe_bg = st.hover_tray_wipe_all ? WithAlpha(t.redact_col, 232) : WithAlpha(t.redact_col, 38);
    FillRR(gr, lo.tray_wipe_all_rect, 6.0f, wipe_bg);
    DrawRR(gr, lo.tray_wipe_all_rect, 6.0f, t.redact_col, 1.2f);
    Gdiplus::SolidBrush wipeBr{Gdiplus::Color(st.hover_tray_wipe_all ? 0xFFFFFFFFu : t.text_main)};
    ui::DrawText(gr, L"Alle nullen", fBadge, lo.tray_wipe_all_rect, &sfC, &wipeBr);

    gr.SetClip(&old_clip);
}

} // namespace v3
} // namespace privateshot
