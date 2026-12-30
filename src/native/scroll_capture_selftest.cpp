// Self-test of the scroll capture session and its windows, run by
// `PrivateShot.exe --test-scroll-capture`. The session is fed made-up frames.
// The frame and the status pill are created and destroyed without being
// shown; nothing is captured from the screen.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "scroll_capture.h"

#include "selftest_desktop.h"
#include "session_messages.h"

#include <cstdio>
#include <cwchar>
#include <string>

namespace privateshot {
namespace scrollcap {
namespace {

using selftest::HasInteractiveDesktop;

constexpr int kWidth = 120;
constexpr int kHeight = 200;

void Check(bool ok, const char* text, int& failures) {
    printf(ok ? "[OK]   %s\n" : "[FAIL] %s\n", text);
    if (!ok) {
        ++failures;
    }
}

// Like Check, for a pixel of the test surface: a miss names the colour it has.
void CheckPixel(Gdiplus::Bitmap& surface, int x, int y, int r, int g, int b, const char* text, int& failures) {
    Gdiplus::Color px(0, 0, 0, 0);
    surface.GetPixel(x, y, &px);
    const bool ok = px.GetR() == r && px.GetG() == g && px.GetB() == b;
    printf(ok ? "[OK]   %s\n" : "[FAIL] %s (is %d, %d, %d)\n", text, px.GetR(), px.GetG(), px.GetB());
    if (!ok) {
        ++failures;
    }
}

// The border is one antialiased line spread over two rows: its tint is what
// the user sees, so that is what is checked.
void CheckBorder(Gdiplus::Bitmap& surface, int x, const char* text, bool amber, int& failures) {
    Gdiplus::Color top(0, 0, 0, 0);
    Gdiplus::Color low(0, 0, 0, 0);
    surface.GetPixel(x, 0, &top);
    surface.GetPixel(x, 1, &low);
    const bool ok = amber ? (top.GetR() > 100 && top.GetR() > top.GetB() + 60 && low.GetR() > low.GetB() + 60)
                          : (low.GetR() > 60 && low.GetB() > 80 && top.GetB() > top.GetR() && low.GetB() > low.GetR());
    printf(ok ? "[OK]   %s\n" : "[FAIL] %s (rows are %d, %d, %d and %d, %d, %d)\n", text, top.GetR(), top.GetG(), top.GetB(),
           low.GetR(), low.GetG(), low.GetB());
    if (!ok) {
        ++failures;
    }
}

// A frame cut out of a page: row `offset + y` of the page has its own colour
// and its own pattern of lighter dots, so no two rows of a frame are alike.
std::vector<uint8_t> Page(int width, int offset) {
    std::vector<uint8_t> frame(static_cast<size_t>(width) * kHeight * 4);
    for (int y = 0; y < kHeight; ++y) {
        const int row = offset + y;
        for (int x = 0; x < width; ++x) {
            uint8_t* px = frame.data() + (static_cast<size_t>(y) * width + x) * 4;
            px[0] = 40;
            px[1] = static_cast<uint8_t>(row % 251);
            px[2] = static_cast<uint8_t>((row / 251) % 251);
            px[3] = 255;
            if ((x + row) % 7 == 0) px[0] = 220;
        }
    }
    return frame;
}

// A frame from another page altogether: what the area shows after a jump.
std::vector<uint8_t> Static(int seed) {
    std::vector<uint8_t> frame(static_cast<size_t>(kWidth) * kHeight * 4);
    uint32_t x = static_cast<uint32_t>(seed) * 2654435761u + 1u;
    for (size_t i = 0; i < frame.size(); i += 4) {
        x = x * 1103515245u + 12345u;
        const uint8_t v = static_cast<uint8_t>(x >> 24);
        frame[i] = v;
        frame[i + 1] = static_cast<uint8_t>(v / 2);
        frame[i + 2] = static_cast<uint8_t>(255 - v);
        frame[i + 3] = 255;
    }
    return frame;
}

int SessionChecks() {
    int failures = 0;
    ScrollSession tiny(20, kHeight);
    Check(!tiny.accepted(), "area under 40 px wide is not accepted", failures);

    ScrollSession session(kWidth, kHeight);
    Check(session.accepted(), "area of 120 x 200 is accepted", failures);
    session.Poll(Page(kWidth, 0), false, 0);
    Check(!session.over() && !session.taken() && session.rows() == kHeight, "first frame starts the strip", failures);
    for (int step = 1; step <= 3; ++step) {
        session.Poll(Page(kWidth, 100 * step), false, 75 * step);
    }
    Check(session.rows() == 500, "three steps of 100 rows give 500 rows", failures);
    Check(!session.hint_due(), "steps that join give no hint", failures);

    // Esc: only a press that is new ends the capture.
    ScrollSession held(kWidth, kHeight);
    held.Poll(Page(kWidth, 0), true, 0);
    Check(!held.over(), "Esc held at the start does not end", failures);
    held.Poll(Page(kWidth, 0), true, 75);
    held.Poll(Page(kWidth, 0), true, 150);
    Check(!held.over(), "Esc still held does not end", failures);
    held.Poll(Page(kWidth, 0), false, 225);
    Check(!held.over(), "letting go of Esc does not end", failures);
    held.Poll(Page(kWidth, 0), true, 300);
    Check(held.over() && held.taken(), "Esc pressed anew ends with the strip", failures);
    Check(held.DetachStrip().size() == static_cast<size_t>(kWidth) * kHeight * 4, "the strip handed over is whole", failures);
    Check(held.DetachStrip().empty(), "the strip is handed over once", failures);

    // The hint comes after 900 ms of frames that do not join.
    ScrollSession lost(kWidth, kHeight);
    lost.Poll(Page(kWidth, 0), false, 0);
    lost.Poll(Static(1), false, 100);
    Check(!lost.hint_due(), "a frame that does not join gives no hint yet", failures);
    lost.Poll(Static(2), false, 999);
    Check(!lost.hint_due(), "no hint before 900 ms are over", failures);
    lost.Poll(Static(3), false, 1000);
    Check(lost.hint_due(), "hint after 900 ms without a join", failures);
    lost.Poll(Static(3), false, 1100);
    Check(lost.hint_due(), "a frame with nothing moving keeps the hint", failures);
    // What the hint asks for: back at the end of the strip, it goes.
    lost.Poll(Page(kWidth, 0), false, 1150);
    Check(!lost.hint_due(), "the page back at the end of the strip clears the hint", failures);
    lost.Poll(Page(kWidth, 100), false, 1200);
    Check(!lost.hint_due() && lost.rows() == 300, "a frame that joins clears the hint", failures);
    lost.Poll(std::vector<uint8_t>(), false, 1300);
    Check(!lost.hint_due(), "one failed capture gives no hint yet", failures);

    // Too fast, then the page stands still: the hint must still come.
    ScrollSession stalled(kWidth, kHeight);
    stalled.Poll(Page(kWidth, 0), false, 0);
    stalled.Poll(Static(5), false, 100);
    stalled.Poll(Static(5), false, 999);
    Check(!stalled.hint_due(), "standing still after a lost frame: no hint", failures);
    stalled.Poll(Static(5), false, 1000);
    Check(stalled.hint_due(), "standing still after a lost frame: hint", failures);

    // The result is as tall as the strip, which is taller than the area.
    const RECT area{0, 0, kWidth, kHeight};
    ScrollSession ended(kWidth, kHeight);
    ended.Poll(Page(kWidth, 0), false, 0);
    ended.Poll(Page(kWidth, 100), false, 75);
    ended.Poll(Page(kWidth, 200), false, 150);
    ended.End();
    const ScrollCaptureResult res = TakeSessionResult(area, ended);
    const bool sized = res.end == CaptureEnd::Taken && res.width == kWidth && res.height == 400 &&
                       res.bgra.size() == static_cast<size_t>(kWidth) * 400 * 4;
    Check(sized, "result is as tall as the strip", failures);
    const ScrollCaptureResult again = TakeSessionResult(area, ended);
    Check(again.end == CaptureEnd::Cancelled && again.bgra.empty(), "result is taken once", failures);

    ScrollSession cancelled(kWidth, kHeight);
    cancelled.Poll(Page(kWidth, 0), false, 0);
    cancelled.Poll(Page(kWidth, 100), false, 75);
    cancelled.Cancel();
    Check(cancelled.over() && !cancelled.taken(), "cancel ends without the strip", failures);
    Check(cancelled.DetachStrip().empty(), "a cancelled capture hands over nothing", failures);
    cancelled.Poll(Page(kWidth, 200), false, 150);
    Check(cancelled.rows() == 300, "a frame after the end changes nothing", failures);
    Check(TakeSessionResult(area, cancelled).end == CaptureEnd::Cancelled, "a cancelled capture is no result", failures);
    ScrollSession running(kWidth, kHeight);
    running.Poll(Page(kWidth, 0), false, 0);
    Check(TakeSessionResult(area, running).bgra.empty(), "a running session is no result", failures);

    // A 40 px wide strip holds 12000 rows at most.
    ScrollSession full(40, kHeight);
    full.Poll(Page(40, 0), false, 0);
    for (int step = 1; step <= 79 && !full.over(); ++step) {
        full.Poll(Page(40, 150 * step), false, 75 * step);
    }
    Check(full.over() && full.taken(), "a full strip ends the capture", failures);
    const ScrollCaptureResult capped = TakeSessionResult(RECT{0, 0, 40, kHeight}, full);
    Check(capped.end == CaptureEnd::Taken && capped.height == stitch::kMaxStripRows, "the full strip has every row", failures);
    Check(capped.capped, "a full strip is reported as capped", failures);
    Check(!res.capped, "a strip under the limit is not capped", failures);
    Check(FormatRows(1240) == L"1.240" && FormatRows(500) == L"500" && FormatRows(0) == L"0", "row counts get their thousands point", failures);
    return failures;
}

int LayoutChecks() {
    int failures = 0;
    const RECT work{0, 0, 1920, 1040};
    const int pill_w = 440;
    const int pill_h = 66;

    const RECT area{600, 300, 1000, 800};
    const RECT above = PlacePill(area, work, pill_w, pill_h);
    Check(above.bottom == area.top - kPillGapPx && above.left + pill_w / 2 == 800, "pill goes above the area", failures);
    RECT captured = CapturedArea(area, above);
    Check(EqualRect(&captured, &area) != FALSE, "area under a pill above is taken whole", failures);

    const RECT top{600, 10, 1000, 500};
    const RECT below = PlacePill(top, work, pill_w, pill_h);
    Check(below.top == top.bottom + kPillGapPx, "no room above: pill goes below", failures);

    const RECT tall{600, 10, 1000, 1030};
    const RECT left = PlacePill(tall, work, pill_w, pill_h);
    Check(left.right == tall.left - kPillGapPx && left.top >= work.top && left.bottom <= work.bottom, "no room above or below: pill goes left", failures);
    const RECT right = PlacePill(RECT{200, 10, 600, 1030}, work, pill_w, pill_h);
    Check(right.left == 600 + kPillGapPx, "no room on the left: pill goes right", failures);

    const RECT whole{100, 10, 1800, 1030};
    const RECT inside = PlacePill(whole, work, 1600, pill_h);
    Check(inside.top == whole.bottom - kPillGapPx - pill_h, "no room anywhere: pill over the lower part", failures);
    captured = CapturedArea(whole, inside);
    Check(captured.top == whole.top && captured.bottom == inside.top - kPillGapPx, "the larger part above the pill is captured", failures);
    return failures;
}

int PaintChecks() {
    int failures = 0;
    const PillLayout lay = MeasurePill(1.0f);
    const bool sane = lay.width > 300 && lay.height >= 50 && lay.done.left > 0 && lay.done.top >= 0 &&
                      lay.done.right < lay.cancel.left && lay.cancel.right == lay.width - lay.status_x &&
                      lay.done.bottom <= lay.height && lay.cancel.bottom <= lay.height;
    Check(sane, "pill fits its line and both buttons", failures);
    const PillLayout scaled = MeasurePill(1.5f);
    Check(scaled.width > lay.width && scaled.height > lay.height, "pill grows with the monitor scale", failures);

    Gdiplus::Bitmap surface(lay.width, lay.height, PixelFormat32bppARGB);
    const int edge_x = lay.width / 2;
    const int seat_x = lay.done.left + 3;
    const int seat_y = (lay.done.top + lay.done.bottom) / 2;
    {
        Gdiplus::Graphics gr(&surface);
        PaintPill(gr, lay, 1240, false);
    }
    CheckPixel(surface, seat_x, seat_y, 28, 30, 34, "button seat is pill colour before the button", failures);
    CheckBorder(surface, edge_x, "border tinted in its quiet colour", false, failures);
    {
        Gdiplus::Graphics gr(&surface);
        PaintPillButton(gr, lay.done, L"Fertig", false, 1.0f);
    }
    CheckPixel(surface, seat_x, seat_y, 45, 48, 54, "button drawn in its rest colour", failures);
    CheckPixel(surface, lay.done.right - 4, seat_y, 45, 48, 54, "button word clear of both edges", failures);
    {
        Gdiplus::Graphics gr(&surface);
        PaintPillButton(gr, lay.done, L"Fertig", true, 1.0f);
    }
    CheckPixel(surface, seat_x, seat_y, 60, 64, 72, "button drawn pressed", failures);
    {
        Gdiplus::Graphics gr(&surface);
        PaintPill(gr, lay, 1240, true);
    }
    CheckBorder(surface, edge_x, "hint turns the border amber", true, failures);
    return failures;
}

struct Found {
    HWND done = nullptr;
    HWND cancel = nullptr;
    int count = 0;
};

BOOL CALLBACK FindButtons(HWND hwnd, LPARAM param) {
    auto* found = reinterpret_cast<Found*>(param);
    wchar_t text[16] = {};
    GetWindowTextW(hwnd, text, 16);
    if (std::wcscmp(text, L"Fertig") == 0) found->done = hwnd;
    else if (std::wcscmp(text, L"Abbrechen") == 0) found->cancel = hwnd;
    ++found->count;
    return TRUE;
}

// Clicks a pill button the way the button control reports a click.
void Click(HWND pill, HWND button) {
    SendMessageW(pill, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(button), BN_CLICKED), reinterpret_cast<LPARAM>(button));
}

int WindowChecks() {
    int failures = 0;
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const RECT area{work.left + 300, work.top + 300, work.left + 720, work.top + 700};
    HWND pill = nullptr;
    HWND ring = nullptr;
    {
        ScrollCapture capture(area);
        pill = capture.pill_window();
        ring = capture.ring_window();
        if (pill == nullptr || ring == nullptr) {
            Check(false, "pill and frame windows are created", failures);
            return failures;
        }
        Check(capture.session().accepted() && !IsWindowVisible(pill) && !IsWindowVisible(ring),
              "windows are made invisible for the whole area", failures);
        const RECT captured = capture.capture_area();
        Check(EqualRect(&captured, &area) != FALSE, "room above: the area is captured whole", failures);

        const LONG_PTR wanted = WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TRANSPARENT;
        Check((GetWindowLongPtrW(ring, GWL_EXSTYLE) & wanted) == wanted, "frame is topmost, click-through, takes no focus", failures);
        const LONG_PTR pill_ex = GetWindowLongPtrW(pill, GWL_EXSTYLE);
        Check((pill_ex & (WS_EX_TOPMOST | WS_EX_NOACTIVATE)) == (WS_EX_TOPMOST | WS_EX_NOACTIVATE) && !(pill_ex & WS_EX_TRANSPARENT),
              "pill is topmost, takes clicks, takes no focus", failures);

        RECT frame_rect{};
        RECT pill_rect{};
        RECT overlap{};
        const bool placed = GetWindowRect(ring, &frame_rect) && GetWindowRect(pill, &pill_rect);
        Check(placed && frame_rect.left < area.left && frame_rect.top < area.top && frame_rect.right > area.right &&
                  frame_rect.bottom > area.bottom,
              "frame encloses the area", failures);
        Check(placed && pill_rect.bottom <= area.top - kPillGapPx && !IntersectRect(&overlap, &pill_rect, &area),
              "pill sits free of the area", failures);

        Found found;
        EnumChildWindows(pill, FindButtons, reinterpret_cast<LPARAM>(&found));
        Check(found.count == 2 && found.done != nullptr && found.cancel != nullptr, "pill carries Done and Cancel", failures);
        // The pill is not shown yet, so the children carry their visibility as a style.
        Check(found.done &&
                  (GetWindowLongPtrW(found.done, GWL_STYLE) & (BS_OWNERDRAW | WS_VISIBLE)) == (BS_OWNERDRAW | WS_VISIBLE),
              "buttons are owner-drawn and visible", failures);

        HRGN region = CreateRectRgn(0, 0, 0, 0);
        const int kind = GetWindowRgn(pill, region);
        const bool round = kind != ERROR && !PtInRegion(region, 0, 0) &&
                           PtInRegion(region, pill_rect.right - pill_rect.left - 1, (pill_rect.bottom - pill_rect.top) / 2);
        DeleteObject(region);
        Check(round, "pill corners are cut off", failures);

        // The frame window may be the frame only: filled, it would hide the page
        // and the capture would take the lid instead of the page.
        HRGN frame_region = CreateRectRgn(0, 0, 0, 0);
        const int frame_kind = GetWindowRgn(ring, frame_region);
        POINT on_frame{1, 1};
        POINT on_area{(frame_rect.right - frame_rect.left) / 2, (frame_rect.bottom - frame_rect.top) / 2};
        const bool hollow = frame_kind != ERROR && PtInRegion(frame_region, on_frame.x, on_frame.y) &&
                            !PtInRegion(frame_region, on_area.x, on_area.y);
        DeleteObject(frame_region);
        Check(hollow, "frame window is the frame only, the area stays on screen", failures);

        Check(!capture.session().over() && capture.session().rows() == 0, "session waits for frames", failures);
        if (found.done != nullptr) Click(pill, found.done);
        Check(capture.session().over() && capture.session().taken(), "Done ends with the strip", failures);
    }
    Check(!IsWindow(pill) && !IsWindow(ring), "both windows go with the capture", failures);

    // No room above: the pill goes below, and Cancel throws the strip away.
    const RECT at_top{work.left + 300, work.top + 20, work.left + 720, work.top + 420};
    ScrollCapture capture(at_top);
    pill = capture.pill_window();
    RECT pill_rect{};
    Found found;
    if (pill && GetWindowRect(pill, &pill_rect)) {
        EnumChildWindows(pill, FindButtons, reinterpret_cast<LPARAM>(&found));
    }
    const bool below = pill_rect.top >= at_top.bottom + kPillGapPx;
    Check(below, "area at the top edge: pill goes below", failures);
    if (found.cancel != nullptr) Click(pill, found.cancel);
    Check(capture.session().over() && !capture.session().taken(), "Cancel ends without the strip", failures);

    // Block N: the session goes away, the computer sleeps or the monitors change
    // while the strip grows - that ends like Cancel, with nothing taken. What
    // comes back leaves the capture as it is.
    for (const session::CaptureMessage& m : session::kEndMessages) {
        ScrollCapture running(area);
        SendMessageW(running.pill_window(), m.msg, m.wp, 0);
        const std::string text = std::string("the scroll capture ends when ") + m.name;
        Check(running.session().over() && !running.session().taken(), text.c_str(), failures);
    }
    for (const session::CaptureMessage& m : session::kResumeMessages) {
        ScrollCapture running(area);
        SendMessageW(running.pill_window(), m.msg, m.wp, 0);
        const std::string text = std::string("the scroll capture stays when ") + m.name;
        Check(!running.session().over(), text.c_str(), failures);
    }
    return failures;
}

} // namespace

int RunScrollCaptureSelfTest() {
    ULONG_PTR token = 0;
    Gdiplus::GdiplusStartupInput input;
    const bool gdiplus_ready = GdiplusStartup(&token, &input, nullptr) == Gdiplus::Ok;
    int failures = SessionChecks() + LayoutChecks();
    if (gdiplus_ready) {
        failures += PaintChecks();
    } else {
        Check(false, "GDI+ starts", failures);
    }
    if (!HasInteractiveDesktop()) {
        printf("[SKIP] no interactive desktop: the windows are not checked\n");
    } else {
        failures += WindowChecks();
    }
    if (gdiplus_ready) Gdiplus::GdiplusShutdown(token);
    printf(failures == 0 ? "scroll_capture self-test: all checks passed\n" : "scroll_capture self-test: FAILURES\n");
    return failures == 0 ? 0 : 1;
}

} // namespace scrollcap
} // namespace privateshot
