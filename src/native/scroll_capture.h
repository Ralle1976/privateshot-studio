// Scroll capture: one scrolling area taken as one tall image, in RAM only.
//
// The user picks the area with the overlay and scrolls it. The area is
// captured again and again, every frame is stitched onto the strip, and Esc
// or the status pill ends the capture. Nothing here touches a file.
#ifndef PRIVATESHOT_SCROLL_CAPTURE_H
#define PRIVATESHOT_SCROLL_CAPTURE_H

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "scroll_stitch.h"

#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>

#include <memory>
#include <string>
#include <vector>

namespace privateshot {
class InferenceEngine;
namespace scrollcap {

enum class CaptureEnd {
    Taken,      // the strip is in the result
    Cancelled,  // the user ended the capture without taking the strip
    TooSmall,   // the area is below the smallest size the stitcher takes
    NoMemory,   // the strip buffer could not be reserved
};

struct ScrollCaptureResult {
    CaptureEnd end = CaptureEnd::Cancelled;
    int width = 0;
    int height = 0;             // rows of the strip, which is taller than the area
    std::vector<uint8_t> bgra;  // top-down BGRA; set when the strip was taken
    bool capped = false;        // the strip ran into its limit, which ended the capture
};

// The course of one scroll capture, apart from any window: what the frames
// mean for the strip, when the "scrolled too fast" hint is due, and when the
// capture is over. The strip lives in the stitcher and is zeroized with it.
class ScrollSession {
public:
    ScrollSession(int width, int height);
    ~ScrollSession();
    ScrollSession(const ScrollSession&) = delete;
    ScrollSession& operator=(const ScrollSession&) = delete;

    // False for an area too small to compare, or when the strip could not be
    // reserved.
    bool accepted() const { return stitcher_ != nullptr; }

    // One frame of the area (top-down BGRA, width * height * 4 bytes). An
    // empty frame stands for a capture that failed. `end_pressed` says that
    // Esc is held just now; the capture ends when it is pressed anew.
    void Poll(const std::vector<uint8_t>& frame, bool end_pressed, DWORD now_ms);
    // Ends the capture with the strip (what Esc and the button do).
    void End();
    // Ends the capture without the strip.
    void Cancel();

    bool over() const { return over_; }
    bool taken() const { return taken_; }
    // The strip ran into its limit and so ended the capture.
    bool capped() const { return capped_; }
    int rows() const;
    // The frames no longer join the strip, and long enough to say so.
    bool hint_due() const { return hint_; }

    // Hands the strip over unchanged (no copy); empty unless the capture ended
    // with a strip.
    std::vector<uint8_t> DetachStrip();

private:
    std::unique_ptr<stitch::ScrollStitcher> stitcher_;
    bool over_ = false;
    bool taken_ = false;
    bool polled_ = false;
    bool esc_was_down_ = false;
    bool lost_ = false;
    bool hint_ = false;
    bool capped_ = false;
    DWORD lost_since_ = 0;
};

// Space the status pill keeps from the area it belongs to.
constexpr int kPillGapPx = 8;

// Where the status pill goes, in screen pixels: above the area, below it,
// beside it, and only where there is no room anywhere else over its lower
// part. `work` is the working area of the monitor the area lies on.
RECT PlacePill(const RECT& area, const RECT& work, int pill_w, int pill_h);

// The part of `area` that is captured: the area, less what the pill covers.
// An empty RECT when the pill leaves nothing of it.
RECT CapturedArea(const RECT& area, const RECT& pill);

// "1240" as "1.240": a row count as the status pill and the banner show it.
std::wstring FormatRows(int rows);

// Size and content of the status pill, for a monitor scale of `dpi` (1.0 at
// 96 dpi). `rows` is the height of the strip so far; `hint` shows the line
// for a frame that no longer joins the strip.
struct PillLayout {
    int width = 0;
    int height = 0;
    int status_x = 0;            // left edge of the status line
    RECT done{};                 // the "Fertig" button, in the pill
    RECT cancel{};               // the "Abbrechen" button
    float dpi = 1.0f;
};
PillLayout MeasurePill(float dpi);
void PaintPill(Gdiplus::Graphics& gr, const PillLayout& layout, int rows, bool hint);
void PaintPillButton(Gdiplus::Graphics& gr, const RECT& button, const wchar_t* text, bool pressed, float dpi);

// The windows of one capture: the frame around the captured part of the area
// and the status pill. The session belongs to it, because its size is the
// part of the area the pill leaves free.
class ScrollCapture {
public:
    // `area_screen`: what the user picked, in virtual-desktop pixels.
    explicit ScrollCapture(const RECT& area_screen);
    ~ScrollCapture();
    ScrollCapture(const ScrollCapture&) = delete;
    ScrollCapture& operator=(const ScrollCapture&) = delete;

    ScrollSession& session() { return *session_; }

    // The part of the area that is captured, in screen pixels.
    RECT capture_area() const;
    RECT pill_rect() const;
    // The pill's size and the places of its parts, in the pill.
    PillLayout pill_layout() const;
    HWND pill_window() const;
    HWND ring_window() const;

    // Shows the frame and the pill.
    void Show();
    // Draws both again from the state of the session.
    void Refresh();
    // Captures the area again and again until the session is over.
    void Run(InferenceEngine& engine);

private:
    struct State;
    RECT area_;
    std::unique_ptr<ScrollSession> session_;
    std::unique_ptr<State> state_;
};

// What an ended session leaves: its strip over the captured part `captured` of
// the area, or no pixels when the capture ended without the strip.
ScrollCaptureResult TakeSessionResult(const RECT& captured, ScrollSession& session);

// Takes the scrolling area `area_screen` (virtual-desktop pixels) until the
// user ends the capture. A cancelled capture, and one that could not start,
// returns no pixels.
ScrollCaptureResult RunScrollCaptureSession(InferenceEngine& engine, const RECT& area_screen);

// Native self-test (lives in scroll_capture_selftest.cpp). Returns 0 when all
// checks pass.
int RunScrollCaptureSelfTest();

} // namespace scrollcap
} // namespace privateshot

#endif // PRIVATESHOT_SCROLL_CAPTURE_H
