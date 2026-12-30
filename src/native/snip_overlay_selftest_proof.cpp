// The picture of the keyboard choice (acceptance I7), written by
// RunSnipOverlaySelfTest() into the directory it is given. Three synthetic
// monitors, painted from flat colours by the overlay's own drawing code;
// nothing comes from a screen, and the picture is read back before it counts.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "snip_overlay_selftest_parts.h"

#include "image_file_io.h"
#include "privateshot_inference.h"
#include "v2_ui.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace privateshot {
namespace snip {
namespace selftest {
namespace {

constexpr int kWideW = 1600;
constexpr int kWideH = 640;
constexpr int kNarrowH = 420;
constexpr int kMargin = 24;
constexpr int kCaptionH = 28;
constexpr int kGap = 24;
constexpr UINT kDeskArgb = 0xFF334155u;

// A desk with one document window on it: flat colours, nothing from a screen.
void DrawDesk(Gdiplus::Graphics& g, const RECT& doc) {
    using Gdiplus::Color;
    using Gdiplus::Font;
    using Gdiplus::FontFamily;
    using Gdiplus::FontStyleBold;
    using Gdiplus::FontStyleRegular;
    using Gdiplus::RectF;
    using Gdiplus::SolidBrush;
    using Gdiplus::StringFormat;
    using Gdiplus::StringAlignmentCenter;
    using Gdiplus::StringAlignmentNear;
    using Gdiplus::UnitPixel;
    const int dw = doc.right - doc.left;
    const int dh = doc.bottom - doc.top;
    SolidBrush paper(Color(0xFFF8FAFCu));
    SolidBrush ink(Color(0xFF0F172Au));
    SolidBrush soft(Color(0xFFCBD5E1u));
    SolidBrush line(Color(0xFF94A3B8u));
    SolidBrush white(Color(255, 255, 255));
    SolidBrush bars[3] = {SolidBrush(Color(0xFF0EA5E9u)), SolidBrush(Color(0xFF2563EBu)), SolidBrush(Color(0xFF64748Bu))};
    FontFamily family(L"Segoe UI");
    Font title(&family, 21.0f, FontStyleBold, UnitPixel);
    Font text(&family, 13.0f, FontStyleRegular, UnitPixel);
    StringFormat left_middle;
    left_middle.SetAlignment(StringAlignmentNear);
    left_middle.SetLineAlignment(StringAlignmentCenter);
    g.Clear(Color(kDeskArgb));
    g.FillRectangle(&paper, doc.left, doc.top, dw, dh);
    g.FillRectangle(&ink, doc.left, doc.top, dw, 56);
    g.DrawString(L"Beispiel-Bericht", -1, &title, RectF(float(doc.left + 28), float(doc.top), 500.0f, 56.0f), &left_middle, &white);
    // A bar chart on the left, text lines on the right as bars.
    const float part[3] = {0.75f, 0.5f, 1.0f};
    const float tallest = float(dh - 220);
    const int base = doc.top + dh - 110;
    for (int i = 0; i < 3; ++i) {
        const int bar_h = static_cast<int>(tallest * part[i]);
        g.FillRectangle(&bars[i], doc.left + 60 + i * 90, base - bar_h, 56, bar_h);
    }
    g.FillRectangle(&line, doc.left + 48, base, 300, 2);
    const float widths[9] = {0.95f, 1.0f, 0.9f, 0.98f, 0.79f, 0.96f, 0.93f, 1.0f, 0.55f};
    const int lines = std::min(9, (dh - 130) / 30);
    const int column_w = dw - 460 - 60;
    for (int i = 0; i < lines; ++i) {
        g.FillRectangle(&soft, doc.left + 460, doc.top + 110 + i * 30, static_cast<int>(float(column_w) * widths[i]), 9);
    }
    g.FillRectangle(&line, doc.left + 28, doc.top + dh - 60, dw - 56, 1);
    g.DrawString(
        L"PrivateShot: Beispieldatei f\u00FCr Aufnahme-Beweise", -1, &text, RectF(float(doc.left + 28), float(doc.top + dh - 48), 600.0f, 24.0f),
        &left_middle, &ink
    );
}

// One synthetic monitor with the overlay on it, as top-down BGRA.
std::vector<uint8_t> PaintPanel(int w, int h, const RECT& doc, OverlayState st) {
    std::vector<uint8_t> frozen(static_cast<size_t>(w) * h * 4, 255);
    {
        Gdiplus::Bitmap image(w, h, w * 4, PixelFormat32bppARGB, frozen.data());
        Gdiplus::Graphics g(&image);
        DrawDesk(g, doc);
    }
    st.vx = 0;
    st.vy = 0;
    st.vw = w;
    st.vh = h;
    st.frozen = &frozen;
    BuildDimmed(frozen, st.dim);
    std::vector<uint8_t> bgra(static_cast<size_t>(w) * h * 4, 255);
    {
        Gdiplus::Bitmap panel(w, h, w * 4, PixelFormat32bppARGB, bgra.data());
        Gdiplus::Graphics g(&panel);
        PaintOverlay(g, st, MonitorSurface{0, 0, w, h, 1.0f, true});
    }
    return bgra;
}

const uint8_t* Pixel(const std::vector<uint8_t>& bgra, int w, int x, int y) {
    return bgra.data() + (static_cast<size_t>(y) * w + x) * 4;
}

// The overlay darkens to 42 percent of every channel.
UINT Dimmed(UINT argb) {
    const auto part = [argb](int shift) { return ((argb >> shift) & 0xFFu) * 42u / 100u; };
    return 0xFF000000u | (part(16) << 16) | (part(8) << 8) | part(0);
}

bool IsColour(const uint8_t* bgra, UINT argb) {
    const auto channel = [argb](int shift) { return static_cast<int>((argb >> shift) & 0xFFu); };
    return std::abs(static_cast<int>(bgra[0]) - channel(0)) <= 2 && std::abs(static_cast<int>(bgra[1]) - channel(8)) <= 2 &&
           std::abs(static_cast<int>(bgra[2]) - channel(16)) <= 2;
}

} // namespace

std::wstring KeysProofName() {
    return L"privateshot_capture_overlay_keys.png";
}

bool RenderKeysProof(const std::wstring& out_dir) {
    // The narrow monitor is just too narrow for the long version: the picture
    // shows the short one wherever the fonts put the limit.
    int long_from = 0;
    {
        Gdiplus::Bitmap scratch(8, 8, PixelFormat32bppARGB);
        Gdiplus::Graphics gr(&scratch);
        OverlayState st;
        st.keys_used = true;
        long_from = MinMonitorWidth(gr, BannerText(st, MonitorSurface{0, 0, 2560, 1440, 1.0f, true}, gr));
    }
    const int narrow_w = long_from - 60;
    const RECT doc{120, 80, 1180, 560};

    OverlayState span;
    span.keys_used = true;
    span.spanning = true;
    span.anchor = POINT{200, 170};
    PutPoint(span, 920, 480);
    const std::vector<uint8_t> panel_span = PaintPanel(kWideW, kWideH, doc, span);

    OverlayState note;
    note.keys_used = true;
    note.spanning = true;
    note.span_too_small = true;
    note.anchor = POINT{140, 250};
    PutPoint(note, 560, 250);
    const std::vector<uint8_t> panel_note = PaintPanel(narrow_w, kNarrowH, RECT{80, 60, narrow_w - 80, 350}, note);

    OverlayState window;
    window.keys_used = true;
    PutPoint(window, 700, 300);
    window.hover_valid = true;
    window.hover = doc;
    const std::vector<uint8_t> panel_window = PaintPanel(kWideW, kWideH, doc, window);

    const int row1 = kMargin + kCaptionH + 8;
    const int row2 = row1 + kWideH + kGap + kCaptionH + 8;
    const int row3 = row2 + kNarrowH + kGap + kCaptionH + 8;
    // Every caption lies in the band right above its own panel.
    const int caption_rows[3] = {kMargin, row2 - kCaptionH - 8, row3 - kCaptionH - 8};
    const int w = kWideW + 2 * kMargin;
    const int h = row3 + kWideH + kMargin;
    std::vector<uint8_t> canvas(static_cast<size_t>(w) * h * 4, 255);
    {
        Gdiplus::Bitmap image(w, h, w * 4, PixelFormat32bppARGB, canvas.data());
        Gdiplus::Graphics g(&image);
        g.Clear(Gdiplus::Color(255, 241, 245, 249));
        Gdiplus::FontFamily family(L"Segoe UI");
        Gdiplus::Font text(&family, 14.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::SolidBrush ink(Gdiplus::Color(255, 15, 23, 42));
        Gdiplus::StringFormat left_middle;
        left_middle.SetAlignment(Gdiplus::StringAlignmentNear);
        left_middle.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        const wchar_t* captions[3] = {
            L"Umschalt + Pfeil spannt den Bereich auf; die Pfeiltasten bewegen die gegen\u00FCberliegende Ecke. Breiter Monitor: Langfassung der Tastatur-Hinweise.",
            L"Schmaler Monitor: Kurzfassung der Tastatur-Hinweise. Ein Spann unter 2 \u00D7 2 px wird nicht \u00FCbernommen: \u201EBereich zu klein\u201C.",
            L"Strg + Eingabe \u00FCbernimmt das Fenster unter dem Tastatur-Punkt: derselbe Treffer wie ein Klick."};
        for (int i = 0; i < 3; ++i) {
            g.DrawString(captions[i], -1, &text, Gdiplus::RectF(float(kMargin), float(caption_rows[i]), float(kWideW), float(kCaptionH)), &left_middle, &ink);
        }
        const std::vector<uint8_t>* panels[3] = {&panel_span, &panel_note, &panel_window};
        const int heights[3] = {kWideH, kNarrowH, kWideH};
        const int tops[3] = {row1, row2, row3};
        for (int i = 0; i < 3; ++i) {
            const int panel_w = static_cast<int>(panels[i]->size()) / (heights[i] * 4);
            Gdiplus::Bitmap panel(panel_w, heights[i], panel_w * 4, PixelFormat32bppARGB, const_cast<uint8_t*>(panels[i]->data()));
            g.DrawImage(&panel, kMargin, tops[i], panel_w, heights[i]);
        }
    }

    // The picture is read back before it counts: it has to show what it claims.
    // Rows under the text, clear of the round ends: the bar, the note, the span.
    const bool whole = IsColour(Pixel(panel_span, kWideW, kWideW / 2, 18 + 38), 0xFF1C1E22u) &&   // the instruction bar
                       IsColour(Pixel(panel_span, kWideW, 520, 300), 0xFFF8FAFCu) &&         // the span, undimmed
                       IsColour(Pixel(panel_span, kWideW, 160, 160), Dimmed(0xFFF8FAFCu)) && // beside the span
                       IsColour(Pixel(panel_note, narrow_w, narrow_w / 2 - 74, 86), 0xFF9D174Du) && // the note
                       IsColour(Pixel(panel_window, kWideW, 160, 160), 0xFFF8FAFCu) &&        // the hovered window
                       IsColour(Pixel(panel_window, kWideW, 40, 620), Dimmed(kDeskArgb)) &&   // the desk around it
                       // The window begins under the instruction bar: its size pill stands
                       // inside the frame, whole; the desk between bar and frame stays bare.
                       IsColour(Pixel(panel_window, kWideW, doc.left + 3, doc.top + 21), 0xFF1C1E22u) &&
                       IsColour(Pixel(panel_window, kWideW, doc.left + 3, 70), Dimmed(kDeskArgb));
    // A caption that slipped onto the line of another would leave its own band empty.
    bool captions_placed = true;
    for (int row : caption_rows) {
        bool ink_seen = false;
        for (int y = row; y < row + kCaptionH && !ink_seen; ++y) {
            for (int x = kMargin; x < kMargin + 600; ++x) {
                const uint8_t* p = Pixel(canvas, w, x, y);
                if (p[0] + p[1] + p[2] < 300) {
                    ink_seen = true;
                    break;
                }
            }
        }
        captions_placed = captions_placed && ink_seen;
    }
    if (!whole || !captions_placed) {
        printf("[FAIL] overlay keys proof: the picture does not show the span, the note, the hovered window with its size pill and three captions\n");
        return false;
    }
    const std::wstring path = out_dir + L"\\" + KeysProofName();
    if (!v2::SaveBgraToPng(canvas, w, h, path)) {
        printf("[FAIL] overlay keys proof: the picture could not be saved\n");
        return false;
    }
    std::vector<uint8_t> back;
    int bw = 0;
    int bh = 0;
    std::wstring err;
    const bool read = imgio::DecodeImageFileToBGRA(path, back, bw, bh, &err) && bw == w && bh == h;
    InferenceEngine::SecureZeroAndVerify(back);
    if (!read) {
        printf("[FAIL] overlay keys proof: the saved picture does not read back whole\n");
        return false;
    }
    printf("overlay keys proof: %d x %d px, narrow monitor %d px, long key hints from %d px\n", w, h, narrow_w, long_from);
    return true;
}

} // namespace selftest
} // namespace snip
} // namespace privateshot
