#include "scroll_capture.h"

#include "ui_shapes.h"

#include <algorithm>
#include <cstdio>
#include <cwchar>

namespace privateshot {
namespace scrollcap {

namespace {

constexpr wchar_t kScrollSlowly[] = L"Langsam und gleichm\u00E4\u00DFig nach unten scrollen.";
constexpr wchar_t kScrolledTooFast[] = L"Zu schnell gescrollt \u2014 etwas zur\u00FCckscrollen, dann geht es weiter.";
constexpr wchar_t kDone[] = L"Fertig";
constexpr wchar_t kCancel[] = L"Abbrechen";

constexpr float kPadX = 14.0f;
constexpr float kPadY = 8.0f;
constexpr float kStatusH = 28.0f;   // the line with the buttons
constexpr float kNoteH = 22.0f;     // the line below it
constexpr float kStatusPx = 14.0f;
constexpr float kNotePx = 12.5f;
constexpr float kButtonPx = 12.5f;
constexpr float kButtonH = 24.0f;
constexpr float kButtonPadX = 12.0f;
constexpr float kButtonGap = 8.0f;

const Gdiplus::Color kPillColor{255, 28, 30, 34};
const Gdiplus::Color kTextColor{255, 248, 250, 242};
const Gdiplus::Color kMutedColor{255, 148, 163, 184};
const Gdiplus::Color kHintColor{255, 251, 191, 36};

void StatusText(int rows, wchar_t* out, size_t cap) {
    swprintf_s(out, cap, L"Scrollen \u2026 erfasst: %ls px", FormatRows(rows).c_str());
}

float TextWidth(Gdiplus::Graphics& gr, const wchar_t* text, float px, bool bold) {
    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font f(&ff, px, bold ? Gdiplus::FontStyleBold : Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::RectF box;
    gr.MeasureString(text, -1, &f, Gdiplus::PointF(0.0f, 0.0f), &box);
    return box.Width;
}

// A line starts at the left of its box; a centred one sits in its middle.
void DrawLine(Gdiplus::Graphics& gr, const wchar_t* text, float px, const Gdiplus::RectF& box, const Gdiplus::Color& col,
              bool centred = false) {
    Gdiplus::FontFamily ff(L"Segoe UI");
    Gdiplus::Font f(&ff, px, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::SolidBrush b(col);
    Gdiplus::StringFormat sf;
    sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    if (centred) sf.SetAlignment(Gdiplus::StringAlignmentCenter);
    gr.DrawString(text, -1, &f, box, &sf, &b);
}

} // namespace

std::wstring FormatRows(int rows) {
    wchar_t digits[16];
    swprintf_s(digits, L"%d", rows);
    const size_t n = std::wcslen(digits);
    std::wstring out;
    for (size_t i = 0; i < n; ++i) {
        if (i > 0 && (n - i) % 3 == 0) out += L'.';
        out += digits[i];
    }
    return out;
}

PillLayout MeasurePill(float dpi) {
    // A scratch surface: the widths are measured, nothing is drawn for keeps.
    Gdiplus::Bitmap surface(8, 8, PixelFormat32bppARGB);
    Gdiplus::Graphics gr(&surface);
    wchar_t status[64];
    StatusText(stitch::kMaxStripRows, status, 64);
    const float status_w = TextWidth(gr, status, kStatusPx * dpi, true);
    const float note_w = std::max(TextWidth(gr, kScrollSlowly, kNotePx * dpi, true),
                                  TextWidth(gr, kScrolledTooFast, kNotePx * dpi, true));
    const float done_w = TextWidth(gr, kDone, kButtonPx * dpi, true) + 2.0f * kButtonPadX * dpi;
    const float cancel_w = TextWidth(gr, kCancel, kButtonPx * dpi, true) + 2.0f * kButtonPadX * dpi;
    const float buttons = done_w + kButtonGap * dpi + cancel_w;

    PillLayout lay;
    lay.dpi = dpi;
    lay.width = static_cast<int>(std::max(status_w + 16.0f * dpi + buttons, note_w) + 2.0f * kPadX * dpi);
    lay.height = static_cast<int>((2.0f * kPadY + kStatusH + kNoteH) * dpi);
    lay.status_x = static_cast<int>(kPadX * dpi);
    lay.cancel.right = lay.width - static_cast<int>(kPadX * dpi);
    lay.cancel.left = lay.cancel.right - static_cast<int>(cancel_w);
    lay.done.right = lay.cancel.left - static_cast<int>(kButtonGap * dpi);
    lay.done.left = lay.done.right - static_cast<int>(done_w);
    lay.done.top = lay.cancel.top = static_cast<int>(kPadY * dpi);
    lay.done.bottom = lay.cancel.bottom = lay.done.top + static_cast<int>(kButtonH * dpi);
    return lay;
}

void PaintPill(Gdiplus::Graphics& gr, const PillLayout& lay, int rows, bool hint) {
    const float s = lay.dpi;
    const float w = static_cast<float>(lay.width);
    const float h = static_cast<float>(lay.height);
    gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    gr.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
    Gdiplus::SolidBrush bg(kPillColor);
    gr.FillRectangle(&bg, 0.0f, 0.0f, w, h);
    // The hint gets a border twice as thick as the quiet one: it is the one
    // state in which the user has to change what they are doing.
    ui::DrawRoundRect(gr, 0.5f * s, 0.5f * s, w - s, h - s, 8.0f * s,
                      hint ? kHintColor : Gdiplus::Color(255, 100, 116, 139), (hint ? 2.0f : 1.0f) * s);

    wchar_t status[64];
    StatusText(rows, status, 64);
    const float status_right = static_cast<float>(lay.done.left) - 8.0f * s;
    DrawLine(gr, status, kStatusPx * s,
             Gdiplus::RectF(static_cast<float>(lay.status_x), static_cast<float>(lay.done.top),
                            status_right - static_cast<float>(lay.status_x), static_cast<float>(lay.done.bottom - lay.done.top)),
             kTextColor);
    DrawLine(gr, hint ? kScrolledTooFast : kScrollSlowly, kNotePx * s,
             Gdiplus::RectF(static_cast<float>(lay.status_x), static_cast<float>(lay.done.bottom),
                            w - static_cast<float>(lay.status_x) - kPadX * s, static_cast<float>(lay.height) - static_cast<float>(lay.done.bottom)),
             hint ? kHintColor : kMutedColor);
}

void PaintPillButton(Gdiplus::Graphics& gr, const RECT& button, const wchar_t* text, bool pressed, float dpi) {
    const float s = dpi;
    const float x = static_cast<float>(button.left);
    const float y = static_cast<float>(button.top);
    const float w = static_cast<float>(button.right - button.left);
    const float h = static_cast<float>(button.bottom - button.top);
    // The button is drawn over its own earlier picture: start from the pill.
    Gdiplus::SolidBrush bg(kPillColor);
    gr.FillRectangle(&bg, x, y, w, h);
    gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
    ui::FillRoundRect(gr, x + 0.5f * s, y + 0.5f * s, w - s, h - s, 5.0f * s,
                      pressed ? Gdiplus::Color(255, 60, 64, 72) : Gdiplus::Color(255, 45, 48, 54));
    ui::DrawRoundRect(gr, x + 0.5f * s, y + 0.5f * s, w - s, h - s, 5.0f * s, kMutedColor, 1.0f * s);
    gr.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
    DrawLine(gr, text, kButtonPx * s, Gdiplus::RectF(x, y, w, h), kTextColor, true);
}

} // namespace scrollcap
} // namespace privateshot
