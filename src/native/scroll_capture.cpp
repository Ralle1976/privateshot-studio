#include "scroll_capture.h"

#include "privateshot_inference.h"

#include <algorithm>
#include <new>

namespace privateshot {
namespace scrollcap {

namespace {

// How long the frames must fail to join the strip before the hint comes up.
constexpr DWORD kHintDelayMs = 900;

int Clamp(int value, int lo, int hi) {
    return std::max(lo, std::min(value, hi));
}

} // namespace

ScrollSession::ScrollSession(int width, int height) {
    try {
        stitcher_ = std::make_unique<stitch::ScrollStitcher>(width, height);
    } catch (const std::bad_alloc&) {
        stitcher_.reset();
    }
    if (stitcher_ && !stitcher_->accepted()) stitcher_.reset();
}

ScrollSession::~ScrollSession() = default;

void ScrollSession::Poll(const std::vector<uint8_t>& frame, bool end_pressed, DWORD now_ms) {
    if (over_ || !stitcher_) return;
    using stitch::FrameStep;
    const stitch::FrameMatch match = stitcher_->TakeFrame(frame);
    if (match.step == FrameStep::Lost) {
        if (!lost_) {
            lost_ = true;
            lost_since_ = now_ms;
        }
    } else if (match.step != FrameStep::Unchanged) {
        // Only a frame that lies on the strip again clears the hint, at its
        // end or further up. A frame with too little moving in it says
        // nothing either way.
        lost_ = false;
    }
    // The hint is a matter of time since the frames stopped joining, whether
    // the page keeps changing or stands still meanwhile.
    hint_ = lost_ && now_ms - lost_since_ >= kHintDelayMs;
    // Esc held when the capture starts (the key that ended the overlay) is
    // not a new press.
    if (!polled_) {
        polled_ = true;
        esc_was_down_ = end_pressed;
    }
    const bool pressed_now = end_pressed && !esc_was_down_;
    esc_was_down_ = end_pressed;
    if (pressed_now) End();
    // The strip cannot grow any further: what there is, is taken.
    else if (stitcher_->full()) {
        over_ = true;
        taken_ = true;
        capped_ = true;
    }
}

void ScrollSession::End() {
    if (over_) return;
    over_ = true;
    taken_ = true;
}

void ScrollSession::Cancel() {
    over_ = true;
    taken_ = false;
}

int ScrollSession::rows() const {
    return stitcher_ ? stitcher_->rows() : 0;
}

std::vector<uint8_t> ScrollSession::DetachStrip() {
    if (!over_ || !taken_ || !stitcher_) return {};
    return stitcher_->DetachStrip();
}

RECT PlacePill(const RECT& area, const RECT& work, int pill_w, int pill_h) {
    const int x = Clamp(area.left + (area.right - area.left - pill_w) / 2, work.left, work.right - pill_w);
    if (area.top - kPillGapPx - pill_h >= work.top) {
        return RECT{x, area.top - kPillGapPx - pill_h, x + pill_w, area.top - kPillGapPx};
    }
    if (area.bottom + kPillGapPx + pill_h <= work.bottom) {
        return RECT{x, area.bottom + kPillGapPx, x + pill_w, area.bottom + kPillGapPx + pill_h};
    }
    const int y = Clamp(area.top + (area.bottom - area.top - pill_h) / 2, work.top, work.bottom - pill_h);
    if (area.left - kPillGapPx - pill_w >= work.left) {
        return RECT{area.left - kPillGapPx - pill_w, y, area.left - kPillGapPx, y + pill_h};
    }
    if (area.right + kPillGapPx + pill_w <= work.right) {
        return RECT{area.right + kPillGapPx, y, area.right + kPillGapPx + pill_w, y + pill_h};
    }
    return RECT{x, area.bottom - kPillGapPx - pill_h, x + pill_w, area.bottom - kPillGapPx};
}

RECT CapturedArea(const RECT& area, const RECT& pill) {
    RECT out = area;
    // What the pill covers is never captured, whichever side it hangs over
    // from; inside the area, the larger part is kept.
    if (pill.bottom > out.top && pill.top <= out.top) {
        out.top = pill.bottom + kPillGapPx;
    } else if (pill.top < out.bottom && pill.bottom >= out.bottom) {
        out.bottom = pill.top - kPillGapPx;
    } else if (pill.top > out.top && pill.bottom < out.bottom) {
        if (pill.top - out.top >= out.bottom - pill.bottom) out.bottom = pill.top - kPillGapPx;
        else out.top = pill.bottom + kPillGapPx;
    }
    if (out.right <= out.left || out.bottom <= out.top) return RECT{};
    return out;
}

ScrollCaptureResult RunScrollCaptureSession(InferenceEngine& engine, const RECT& area_screen) {
    ScrollCaptureResult result;
    ScrollCapture capture(area_screen);
    const RECT captured = capture.capture_area();
    if (!capture.session().accepted()) {
        // Too little left of the area is the user's pick; a strip that does
        // not fit is the machine's memory.
        const bool too_small = captured.right - captured.left < stitch::kMinAreaPx ||
                               captured.bottom - captured.top < stitch::kMinAreaPx;
        result.end = too_small ? CaptureEnd::TooSmall : CaptureEnd::NoMemory;
        return result;
    }
    capture.Run(engine);
    return TakeSessionResult(captured, capture.session());
}

ScrollCaptureResult TakeSessionResult(const RECT& captured, ScrollSession& session) {
    ScrollCaptureResult result;
    std::vector<uint8_t> strip = session.DetachStrip();
    const size_t row_bytes = static_cast<size_t>(captured.right - captured.left) * 4;
    // The strip grew with the scrolling: its own rows say how tall it is.
    const bool whole = !strip.empty() && row_bytes > 0 && strip.size() % row_bytes == 0;
    if (whole) {
        result.end = CaptureEnd::Taken;
        result.width = captured.right - captured.left;
        result.height = static_cast<int>(strip.size() / row_bytes);
        result.bgra = std::move(strip);
        result.capped = session.capped();
    } else {
        InferenceEngine::SecureZeroAndVerify(strip);
    }
    return result;
}

} // namespace scrollcap
} // namespace privateshot
