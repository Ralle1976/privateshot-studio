#include "ui_text.h"

namespace privateshot {
namespace ui {

namespace {

// Measured, not guessed: every code point here is absent from segoeui.ttf and
// segoeuib.ttf and present in seguisym.ttf.
bool IsMark(wchar_t ch) {
    switch (ch) {
    case 0x21B6:  // anticlockwise top semicircle arrow (undo)
    case 0x21B7:  // clockwise top semicircle arrow (redo)
    case 0x21E7:  // upwards white arrow
    case 0x21E9:  // downwards white arrow
    case 0x21BA:  // anticlockwise open circle arrow
    case 0x21BB:  // clockwise open circle arrow
    case 0x2298:  // circled division slash
    case 0x2328:  // keyboard
    case 0x2460:  // circled digit one
    case 0x2461:  // circled digit two
    case 0x2462:  // circled digit three
    case 0x25B6:  // black right-pointing triangle
    case 0x25B8:  // black right-pointing small triangle
    case 0x25C0:  // black left-pointing triangle
    case 0x25C2:  // black left-pointing small triangle
    case 0x25BE:  // black down-pointing small triangle
    case 0x26A0:  // warning sign
    case 0x26A1:  // high voltage sign
    case 0x2713:  // check mark
    case 0x2715:  // multiplication x
        return true;
    default:
        return false;
    }
}

// Emoji sind auf Windows surrogate pairs (U+D800-U+DBFF gefolgt von U+DC00-U+DFFF).
// Segoe UI trägt sie nicht; Segoe UI Emoji schon. Eine solche Textreihe wird in der
// Emoji-Familie gezeichnet, damit keine leeren Boxen (ToFu) entstehen.
bool IsEmojiLead(wchar_t ch) { return ch >= 0xD800 && ch <= 0xDBFF; }
bool IsEmojiTrail(wchar_t ch) { return ch >= 0xDC00 && ch <= 0xDFFF; }

bool HasEmoji(const wchar_t* text) {
    if (text == nullptr) return false;
    for (const wchar_t* p = text; *p != 0; ++p) {
        if (IsEmojiLead(*p) && IsEmojiTrail(*(p + 1))) return true;
    }
    return false;
}

// Deliberately process-lifetime: a static FontFamily would be destructed after
// GdiplusShutdown at exit and talk to a dead GDI+ token.
Gdiplus::FontFamily* SymbolFamily() {
    static Gdiplus::FontFamily* family = new Gdiplus::FontFamily(L"Segoe UI Symbol");
    return family->IsAvailable() ? family : nullptr;
}

Gdiplus::FontFamily* EmojiFamily() {
    static Gdiplus::FontFamily* family = new Gdiplus::FontFamily(L"Segoe UI Emoji");
    return family->IsAvailable() ? family : nullptr;
}

bool HasMark(const wchar_t* text) {
    if (text == nullptr) return false;
    for (const wchar_t* p = text; *p != 0; ++p) {
        if (IsMark(*p)) return true;
    }
    return false;
}

} // namespace

bool IsFontLinkedSymbol(wchar_t ch) { return IsMark(ch); }

bool NeedsSymbolFamily(const wchar_t* text) {
    Gdiplus::FontFamily* family = SymbolFamily();
    return family != nullptr && HasMark(text);
}

bool NeedsEmojiFamily(const wchar_t* text) {
    Gdiplus::FontFamily* family = EmojiFamily();
    return family != nullptr && HasEmoji(text);
}

void DrawText(
    Gdiplus::Graphics& gr,
    const wchar_t* text,
    const Gdiplus::Font& font,
    const Gdiplus::RectF& layout,
    const Gdiplus::StringFormat* fmt,
    const Gdiplus::Brush* brush
) {
    // GDI+ fonts are not copyable, so the chosen family stays a local here.
    if (NeedsEmojiFamily(text)) {
        Gdiplus::Font chosen(EmojiFamily(), font.GetSize(), font.GetStyle(), font.GetUnit());
        gr.DrawString(text, -1, &chosen, layout, fmt, brush);
        return;
    }
    if (NeedsSymbolFamily(text)) {
        Gdiplus::Font chosen(SymbolFamily(), font.GetSize(), font.GetStyle(), font.GetUnit());
        gr.DrawString(text, -1, &chosen, layout, fmt, brush);
        return;
    }
    gr.DrawString(text, -1, &font, layout, fmt, brush);
}

void DrawText(
    Gdiplus::Graphics& gr,
    const wchar_t* text,
    const Gdiplus::Font& font,
    const Gdiplus::PointF& origin,
    const Gdiplus::Brush* brush
) {
    if (NeedsEmojiFamily(text)) {
        Gdiplus::Font chosen(EmojiFamily(), font.GetSize(), font.GetStyle(), font.GetUnit());
        gr.DrawString(text, -1, &chosen, origin, brush);
        return;
    }
    if (NeedsSymbolFamily(text)) {
        Gdiplus::Font chosen(SymbolFamily(), font.GetSize(), font.GetStyle(), font.GetUnit());
        gr.DrawString(text, -1, &chosen, origin, brush);
        return;
    }
    gr.DrawString(text, -1, &font, origin, brush);
}

} // namespace ui
} // namespace privateshot
