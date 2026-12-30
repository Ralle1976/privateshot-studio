// The keyboard choice of the overlay (block I): acceptance I1 to I8 and the
// rules around them. Run by RunSnipOverlaySelfTest(). The keys go through
// HandleKey() with the state of Ctrl and Shift given, because the window
// procedure reads them from the keyboard; Esc, the focus and two keys go
// through the real window procedure. Nothing here moves the mouse.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "snip_overlay_selftest_parts.h"

#include "ui_strings.h"

#include <algorithm>
#include <string>
#include <vector>

namespace privateshot {
namespace snip {
namespace selftest {
namespace {

using ui::Str;
using ui::UiKey;

// A virtual desktop of its own for the pure checks, far from the real one.
OverlayState Desk() {
    OverlayState st;
    st.vx = -1280;
    st.vy = -200;
    st.vw = 320;
    st.vh = 200;
    return st;
}

// A running span between two corners on a fresh desk.
OverlayState Span(int ax, int ay, int px, int py) {
    OverlayState st = Desk();
    st.spanning = true;
    st.anchor = POINT{ax, ay};
    PutPoint(st, px, py);
    return st;
}

bool SamePoint(POINT a, POINT b) {
    return a.x == b.x && a.y == b.y;
}

bool Has(const std::wstring& text, const wchar_t* part) {
    return text.find(part) != std::wstring::npos;
}

// I1: arrows move the point, Ctrl in steps of ten, the desktop's edges hold.
int CheckArrows() {
    int failures = 0;
    OverlayState st = Desk();
    PutPoint(st, 100, 100);
    Check(HandleKey(nullptr, st, VK_RIGHT, false, false) && SamePoint(st.key_point, POINT{101, 100}),
          "an arrow moves the point by 1 px", failures);
    Check(HandleKey(nullptr, st, VK_RIGHT, true, false) && SamePoint(st.key_point, POINT{111, 100}),
          "Ctrl and an arrow move the point by 10 px", failures);
    Check(HandleKey(nullptr, st, VK_DOWN, false, false) && SamePoint(st.key_point, POINT{111, 101}) &&
              HandleKey(nullptr, st, VK_UP, true, false) && SamePoint(st.key_point, POINT{111, 91}),
          "the four arrows move the point the way they point", failures);
    Check(!st.done && !st.accepted && st.keys_used, "moving the point does not end the overlay; the key hints join the bar", failures);
    for (int i = 0; i < 40; ++i) HandleKey(nullptr, st, VK_LEFT, true, false);
    Check(SamePoint(st.key_point, POINT{0, 91}), "at the left edge of the virtual desktop the point stays", failures);
    for (int i = 0; i < 40; ++i) HandleKey(nullptr, st, VK_RIGHT, true, false);
    Check(SamePoint(st.key_point, POINT{320, 91}), "at the right edge of the virtual desktop the point stays", failures);
    for (int i = 0; i < 40; ++i) HandleKey(nullptr, st, VK_DOWN, true, false);
    Check(SamePoint(st.key_point, POINT{320, 200}), "at the bottom edge of the virtual desktop the point stays", failures);
    for (int i = 0; i < 40; ++i) HandleKey(nullptr, st, VK_UP, false, false);
    Check(SamePoint(st.key_point, POINT{320, 160}), "without Ctrl a step is 1 px after all the steps of 10", failures);
    for (int i = 0; i < 40; ++i) HandleKey(nullptr, st, VK_UP, true, false);
    Check(SamePoint(st.key_point, POINT{320, 0}), "at the top edge of the virtual desktop the point stays", failures);
    return failures;
}

// I2: the keyboard point takes its target the way the mouse does.
int CheckKeyboardTarget() {
    HiddenOverlay ov(false);
    int failures = 0;
    if (ov.hwnd == nullptr) {
        Check(false, "overlay window can be created", failures);
        return failures;
    }
    const POINT c = ov.cursor();
    HandleKey(nullptr, ov.st, VK_RIGHT, false, false);
    Check(SamePoint(ov.st.key_point, POINT{std::min<LONG>(c.x + 1, ov.st.vw), c.y}),
          "before the first key the point is where the pointer is", failures);
    const POINT spots[] = {POINT{70, 70}, POINT{ov.st.vw / 2, ov.st.vh / 2}, POINT{ov.st.vw - 40, ov.st.vh - 40}};
    bool same = true;
    for (const POINT& spot : spots) {
        PutPoint(ov.st, spot.x - 1, spot.y);
        HandleKey(nullptr, ov.st, VK_RIGHT, false, false);
        // What WM_MOUSEMOVE stores when the pointer stands on that spot.
        OverlayState mouse;
        mouse.vx = ov.st.vx;
        mouse.vy = ov.st.vy;
        mouse.vw = ov.st.vw;
        mouse.vh = ov.st.vh;
        UpdateHover(mouse, POINT{spot.x + ov.st.vx, spot.y + ov.st.vy});
        same = same && ov.st.hover_valid && SameRect(ov.st.hover, mouse.hover);
    }
    Check(same, "the target under the keyboard point is the one the mouse has at the same place, point for point", failures);
    return failures;
}

// I3 and I4: the span and what Enter does with it.
int CheckSpan() {
    int failures = 0;
    OverlayState st = Desk();
    PutPoint(st, 100, 100);
    Check(HandleKey(nullptr, st, VK_RIGHT, false, true) && st.spanning && SamePoint(st.anchor, POINT{100, 100}) &&
              SamePoint(st.key_point, POINT{101, 100}),
          "Shift and an arrow begin an area at the point; the point becomes its anchor", failures);
    HandleKey(nullptr, st, VK_DOWN, false, false);
    HandleKey(nullptr, st, VK_RIGHT, true, false);
    Check(SamePoint(st.key_point, POINT{111, 101}) && SamePoint(st.anchor, POINT{100, 100}),
          "after that the arrows move the opposite corner; the anchor stays", failures);
    HandleKey(nullptr, st, VK_DOWN, false, true);
    HandleKey(nullptr, st, VK_RIGHT, false, true);
    Check(SamePoint(st.key_point, POINT{112, 102}) && SamePoint(st.anchor, POINT{100, 100}) && !st.done,
          "Shift on a running area moves the corner as well; the anchor stays and the overlay stays", failures);

    st = Span(50, 60, 270, 160);
    Check(HandleKey(nullptr, st, VK_RETURN, false, false) && st.done && st.accepted && SameRect(st.sel, RECT{50, 60, 270, 160}),
          "Enter takes the area the frame shows: the picture is the span", failures);
    st = Span(270, 160, 50, 60);
    Check(HandleKey(nullptr, st, VK_RETURN, false, false) && st.done && st.accepted && SameRect(st.sel, RECT{50, 60, 270, 160}),
          "the span is taken whichever corner is the anchor", failures);
    st = Span(40, 40, 42, 42);
    Check(HandleKey(nullptr, st, VK_SPACE, false, false) && st.done && st.accepted && SameRect(st.sel, RECT{40, 40, 42, 42}),
          "a span of 2 x 2 px is taken, with Space like Enter", failures);
    // Not named `small`: rpcndr.h, pulled in by windows.h, defines it as `char`.
    const POINT corners[] = {POINT{40, 40}, POINT{41, 40}, POINT{40, 41}, POINT{41, 39}};
    bool stays = true;
    for (const POINT& p : corners) {
        st = Span(40, 40, p.x, p.y);
        HandleKey(nullptr, st, VK_RETURN, false, false);
        stays = stays && st.spanning && st.span_too_small && !st.done && !st.accepted;
    }
    Check(stays, "a span under 2 x 2 px is not taken: the note says so and the overlay stays", failures);
    Check(HandleKey(nullptr, st, VK_RIGHT, false, false) && !st.span_too_small && !st.done, "the next key ends the note", failures);
    st = Span(50, 60, 270, 160);
    Check(HandleKey(nullptr, st, VK_RETURN, true, false) && st.done && SameRect(st.sel, RECT{50, 60, 270, 160}),
          "with a span Ctrl+Enter takes the span; Ctrl has no second meaning there", failures);
    return failures;
}

// I5: without a span Enter and Space keep their first meaning; Ctrl+Enter
// takes the window under the point.
int CheckEnterWithoutSpan() {
    int failures = 0;
    {
        HiddenOverlay ov(false);
        if (ov.hwnd == nullptr) {
            Check(false, "overlay window can be created", failures);
            return failures;
        }
        PutPoint(ov.st, 60, 60);
        RECT target{};
        ResolveHoverTarget(POINT{60 + ov.st.vx, 60 + ov.st.vy}, target, GetCurrentProcessId());
        OffsetRect(&target, -ov.st.vx, -ov.st.vy);
        Check(HandleKey(ov.hwnd, ov.st, VK_RETURN, true, false) && ov.st.done && ov.st.accepted && !IsRectEmpty(&target) &&
                  SameRect(ov.st.sel, InsideVirtual(target, ov.st)),
              "Ctrl+Enter takes the window under the keyboard point, as a click would", failures);
    }
    {
        HiddenOverlay drag(false);
        if (drag.hwnd == nullptr) {
            Check(false, "overlay window can be created", failures);
            return failures;
        }
        Press(drag.hwnd);
        Check(!HandleKey(drag.hwnd, drag.st, VK_RIGHT, false, false) && !drag.st.key_point_valid,
              "while the mouse drags the point keys wait", failures);
        Check(HandleKey(drag.hwnd, drag.st, VK_RETURN, true, false) && drag.st.done && drag.st.accepted &&
                  SameRect(drag.st.sel, RECT{0, 0, drag.st.vw, drag.st.vh}),
              "Enter in the middle of a drag still takes everything, with or without Ctrl", failures);
    }
    {
        HiddenOverlay wait(false);
        if (wait.hwnd == nullptr) {
            Check(false, "overlay window can be created", failures);
            return failures;
        }
        Click(wait.hwnd);
        Check(wait.st.click_pending && !HandleKey(wait.hwnd, wait.st, VK_RIGHT, false, false) && wait.st.click_pending,
              "while a click waits the point keys wait", failures);
        Check(HandleKey(wait.hwnd, wait.st, VK_SPACE, false, false) && wait.st.done && wait.st.accepted && !wait.st.click_pending &&
                  SameRect(wait.st.sel, RECT{0, 0, wait.st.vw, wait.st.vh}),
              "Space during a waiting click still takes everything", failures);
    }
    return failures;
}

// I6 and the rule about the focus, both through the window procedure.
int CheckEscAndFocus() {
    int failures = 0;
    {
        HiddenOverlay ov(false);
        if (ov.hwnd == nullptr) {
            Check(false, "overlay window can be created", failures);
            return failures;
        }
        ov.st.spanning = true;
        ov.st.anchor = POINT{30, 40};
        ov.st.span_too_small = true;
        PutPoint(ov.st, 100, 100);
        SendMessageW(ov.hwnd, WM_KEYDOWN, VK_ESCAPE, 0);
        Check(!ov.st.spanning && !ov.st.span_too_small && !ov.st.done && IsWindow(ov.hwnd) && ov.st.windows.size() == 1,
              "Esc ends the span; the overlay stays", failures);
        Check(SamePoint(ov.st.key_point, POINT{100, 100}), "after Esc the point stays where it was", failures);
        SendMessageW(ov.hwnd, WM_KEYDOWN, VK_ESCAPE, 0);
        Check(ov.st.done && !ov.st.accepted, "the second Esc cancels the overlay", failures);
    }
    {
        HiddenOverlay ov(false);
        if (ov.hwnd == nullptr) {
            Check(false, "overlay window can be created", failures);
            return failures;
        }
        ov.st.spanning = true;
        ov.st.anchor = POINT{30, 40};
        PutPoint(ov.st, 100, 100);
        SendMessageW(ov.hwnd, WM_KILLFOCUS, 0, 0);
        Check(!ov.st.spanning && !ov.st.done && IsWindow(ov.hwnd) && SamePoint(ov.st.key_point, POINT{100, 100}),
              "losing the keyboard ends the span; the overlay and the point stay", failures);
    }
    return failures;
}

// I7: the instruction bar before and after the first key, both versions, and
// the width between them - measured, not guessed.
int CheckBanner(Gdiplus::Graphics& gr, int& long_from) {
    int failures = 0;
    OverlayState st;
    const MonitorSurface wide{0, 0, 2560, 1440, 1.0f, true};
    const std::wstring mouse =
        L"Ziehen = Bereich   \u2022   Klick = Fenster   \u2022   Doppelklick = Monitor   \u2022   [Enter] = Alles   \u2022   [Esc] = Abbruch";
    const std::wstring mouse_scroll =
        L"Bereich ziehen, in dem gescrollt wird   \u2022   Klick = Fenster   \u2022   Doppelklick = Monitor   \u2022   [Enter] = Alles   \u2022   [Esc] = Abbruch";
    Check(BannerText(st, wide, gr) == mouse, "before the first key the instruction bar has the mouse hints only", failures);
    st.region_only = true;
    Check(BannerText(st, wide, gr) == mouse_scroll, "in the scroll-area mode the instruction bar keeps its own first words", failures);
    st.region_only = false;
    st.keys_used = true;
    const std::wstring sep = L"   \u2022   ";
    const std::wstring long_text = mouse + sep + Str(UiKey::OverlayHintKeysLong);
    const std::wstring short_text = mouse + sep + Str(UiKey::OverlayHintKeysShort);
    long_from = MinMonitorWidth(gr, long_text);
    const int short_from = MinMonitorWidth(gr, short_text);
    Check(BannerText(st, MonitorSurface{0, 0, long_from, 800, 1.0f, true}, gr) == long_text,
          "after a key press the instruction bar adds the key hints: the long version where they fit", failures);
    Check(BannerText(st, MonitorSurface{0, 0, long_from - 1, 800, 1.0f, true}, gr) == short_text,
          "one pixel less than that: the short version", failures);
    Check(long_from > short_from, "the short version fits on narrower monitors than the long one", failures);
    bool names = true;
    for (const std::wstring& hint : {Str(UiKey::OverlayHintKeysLong), Str(UiKey::OverlayHintKeysShort)}) {
        for (const wchar_t* key : {L"Pfeile", L"Umschalt", L"Eingabe", L"Strg+Eingabe", L"Esc"}) names = names && Has(hint, key);
        names = names && !Has(hint, L"Bild") && !Has(hint, L"Pos1") && !Has(hint, L"Ende");
    }
    Check(names, "both versions name all five keys; the jump keys are left to the help table", failures);
    printf("key hints: the long version fits from %d px monitor width, the short one from %d px\n", long_from, short_from);
    Check(Str(UiKey::OverlaySpanTooSmall) == L"Bereich zu klein", "the note on a span under 2 x 2 px reads Bereich zu klein", failures);
    const MonitorSurface narrow{0, 0, short_from, 800, 1.0f, true};
    const Gdiplus::RectF note = NoteRect(narrow);
    Check(note.Y >= 62.0f && note.X >= 0.0f && note.X + note.Width <= static_cast<float>(narrow.w),
          "the note lies under the instruction bar, inside the monitor", failures);
    return failures;
}

MonitorSurface Mon(int left, int top, int w, int h) {
    return MonitorSurface{left, top, w, h, 1.0f, false};
}

// I8: the jump keys, on monitor layouts of their own and once through the
// window procedure.
int CheckJumps() {
    int failures = 0;
    POINT c{};
    const std::vector<MonitorSurface> row = {Mon(0, 0, 1920, 1080), Mon(1920, 0, 1920, 1080)};
    Check(JumpCenter(row, POINT{100, 100}, JumpKey::LeftEdge, c) && SamePoint(c, POINT{960, 540}),
          "Pos1 jumps to the middle of the leftmost monitor", failures);
    Check(JumpCenter(row, POINT{2500, 900}, JumpKey::RightEdge, c) && SamePoint(c, POINT{2880, 540}),
          "Ende jumps to the middle of the rightmost monitor", failures);
    Check(!JumpCenter(row, POINT{100, 100}, JumpKey::Up, c) && !JumpCenter(row, POINT{100, 100}, JumpKey::Down, c),
          "Bild up or down with no monitor there: nothing changes", failures);

    const std::vector<MonitorSurface> stacked = {Mon(0, 0, 1920, 1080), Mon(1000, -1080, 1920, 1080)};
    Check(JumpCenter(stacked, POINT{100, 100}, JumpKey::Up, c) && SamePoint(c, POINT{1960, -540}),
          "Bild up jumps to the middle of the monitor above", failures);
    Check(JumpCenter(stacked, POINT{1500, -500}, JumpKey::Down, c) && SamePoint(c, POINT{960, 540}),
          "Bild down jumps to the middle of the monitor below", failures);

    const std::vector<MonitorSurface> two_above = {Mon(0, 0, 1920, 1080), Mon(0, -1080, 600, 1080), Mon(1200, -1080, 720, 1080)};
    Check(JumpCenter(two_above, POINT{960, 540}, JumpKey::Up, c) && SamePoint(c, POINT{1560, -540}),
          "of two monitors above, the one sharing more width wins", failures);
    const std::vector<MonitorSurface> tie = {Mon(0, 0, 1000, 1000), Mon(0, -1100, 500, 1000), Mon(500, -2100, 500, 1000)};
    Check(JumpCenter(tie, POINT{500, 500}, JumpKey::Up, c) && SamePoint(c, POINT{250, -600}),
          "of equally wide monitors above, the nearest one wins", failures);

    const std::vector<MonitorSurface> single = {Mon(0, 0, 1280, 720)};
    Check(JumpCenter(single, POINT{10, 10}, JumpKey::LeftEdge, c) && SamePoint(c, POINT{640, 360}) &&
              JumpCenter(single, POINT{10, 10}, JumpKey::RightEdge, c) && SamePoint(c, POINT{640, 360}),
          "on one monitor Pos1 and Ende jump to its middle", failures);
    Check(!JumpCenter(single, POINT{10, 10}, JumpKey::Up, c) && !JumpCenter(single, POINT{10, 10}, JumpKey::Down, c),
          "on one monitor Bild up and down change nothing", failures);
    const std::vector<MonitorSurface> column = {Mon(0, 0, 1280, 1024), Mon(1280, 0, 1280, 1024), Mon(0, 1024, 1280, 1024)};
    Check(JumpCenter(column, POINT{1900, 500}, JumpKey::LeftEdge, c) && SamePoint(c, POINT{640, 512}),
          "among equally left monitors the one on the point's rows wins", failures);
    Check(!JumpCenter(std::vector<MonitorSurface>{}, POINT{10, 10}, JumpKey::Up, c), "without monitors nothing is jumped", failures);

    HiddenOverlay ov(false);
    if (ov.hwnd == nullptr) {
        Check(false, "overlay window can be created", failures);
        return failures;
    }
    ov.st.spanning = true;
    ov.st.anchor = POINT{30, 40};
    PutPoint(ov.st, 100, 100);
    POINT centre{};
    const bool home = JumpCenter(
        MonitorSurfaces(ov.st.vx, ov.st.vy, ov.st.vw, ov.st.vh), POINT{100 + ov.st.vx, 100 + ov.st.vy}, JumpKey::LeftEdge, centre
    );
    SendMessageW(ov.hwnd, WM_KEYDOWN, VK_HOME, 0);
    Check(home && ov.st.spanning && SamePoint(ov.st.key_point, POINT{centre.x - ov.st.vx, centre.y - ov.st.vy}) &&
              SamePoint(ov.st.anchor, POINT{30, 40}),
          "with a span the jump keys move the area's point; the anchor stays", failures);
    SendMessageW(ov.hwnd, WM_KEYDOWN, VK_RIGHT, 0);
    Check(SamePoint(ov.st.key_point, POINT{centre.x - ov.st.vx + 1, centre.y - ov.st.vy}),
          "an arrow key reaches the point through the window procedure", failures);
    return failures;
}

} // namespace

int CheckKeyboard() {
    Gdiplus::Bitmap scratch(8, 8, PixelFormat32bppARGB);
    Gdiplus::Graphics gr(&scratch);
    int long_from = 0;
    int failures = CheckArrows();
    failures += CheckKeyboardTarget();
    failures += CheckSpan();
    failures += CheckEnterWithoutSpan();
    failures += CheckEscAndFocus();
    failures += CheckBanner(gr, long_from);
    failures += CheckJumps();
    return failures;
}

} // namespace selftest
} // namespace snip
} // namespace privateshot
