#pragma once

// UI text drawn with the family that owns its status marks.
//
// Segoe UI carries none of the marks the UI prefixes to status lines. Measured
// against segoeui.ttf on Windows 10/11: U+2713 ✓, U+2715 ✕, U+26A0 ⚠, U+26A1 ⚡,
// U+2298 ⊘, U+2328 ⌨, U+21E7/U+21E9 ⇧⇩, U+21BA/U+21BB ↺↻, U+21B6/U+21B7 ↶↷,
// U+25B6/25C0/25BE/25B8/25C2 ▶◀▾▸◂ and U+2460-U+2462 ①②③ are absent; only
// seguisym.ttf (Segoe UI Symbol) has them. GDI+ resolves such a character through font linking, and the glyph
// it picks depends on the installed font set: on the release node U+2298 drew
// the slashed circle, on the wave-14 node at 12 px bold it drew a keyboard.
//
// The rule is one decision: a string that uses such a mark is drawn in Segoe UI
// Symbol (the same size and style), every other string keeps the caller's font.
// One DrawString call, so alignment, trimming and wrapping are untouched, and
// the Latin words stay in the Segoe UI voice - the symbol family is built on the
// same design. If the symbol family is missing, the caller's font is used (the
// old font-linking behaviour) instead of drawing nothing.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

namespace privateshot {
namespace ui {

// True for a mark Segoe UI does not carry and GDI+ would resolve by font linking.
bool IsFontLinkedSymbol(wchar_t ch);

// True when the text uses such a mark and the symbol family is available.
bool NeedsSymbolFamily(const wchar_t* text);

// Gdiplus::Graphics::DrawString with the family chosen per text: the caller's
// font, or the same size/style in the symbol family when the text needs it.
// `text` must be null-terminated.
void DrawText(
    Gdiplus::Graphics& gr,
    const wchar_t* text,
    const Gdiplus::Font& font,
    const Gdiplus::RectF& layout,
    const Gdiplus::StringFormat* fmt,
    const Gdiplus::Brush* brush
);

void DrawText(
    Gdiplus::Graphics& gr,
    const wchar_t* text,
    const Gdiplus::Font& font,
    const Gdiplus::PointF& origin,
    const Gdiplus::Brush* brush
);

} // namespace ui
} // namespace privateshot
