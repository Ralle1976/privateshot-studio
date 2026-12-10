#ifndef PRIVATESHOT_UI_SHAPES_H
#define PRIVATESHOT_UI_SHAPES_H

// Rounded rectangles for the GDI+ surfaces that several modules paint on.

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

void FillRoundRect(Gdiplus::Graphics& gr, float x, float y, float w, float h, float r, const Gdiplus::Color& col);
void DrawRoundRect(Gdiplus::Graphics& gr, float x, float y, float w, float h, float r, const Gdiplus::Color& col, float width = 1.0f);

} // namespace ui
} // namespace privateshot

#endif
