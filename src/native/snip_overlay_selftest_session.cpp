// Block N for the capture overlay, acceptance N2 and N3: lock, logoff, a cut
// RDP line, standby and a change of the monitors end the capture the way Esc
// ends it, and the darkened copy of the screen is zeroed on the way out.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "snip_overlay_selftest_parts.h"

#include "privateshot_inference.h"
#include "session_messages.h"

#include <cstdint>
#include <string>
#include <vector>

namespace privateshot {
namespace snip {
namespace selftest {

namespace {

// A capture in full swing: a span under way and a click waiting for its second.
void PutCaptureUnderWay(OverlayState& st) {
    st.done = false;
    st.accepted = true;
    st.dragging = false;
    st.spanning = true;
    st.click_pending = true;
}

// What the way of Esc leaves behind: nothing taken, no click waiting, no drag.
bool EndedLikeEsc(const OverlayState& st) {
    return st.done && !st.accepted && !st.click_pending && !st.dragging;
}

} // namespace

int CheckSessionEnds() {
    HiddenOverlay ov(false);
    if (ov.hwnd == nullptr) {
        printf("[FAIL] overlay window can be created\n");
        return 1;
    }
    int failures = 0;
    for (const session::CaptureMessage& m : session::kEndMessages) {
        PutCaptureUnderWay(ov.st);
        SendMessageW(ov.hwnd, m.msg, m.wp, 0);
        const std::string text = std::string("the capture ends when ") + m.name;
        Check(EndedLikeEsc(ov.st), text.c_str(), failures);
    }
    for (const session::CaptureMessage& m : session::kResumeMessages) {
        PutCaptureUnderWay(ov.st);
        SendMessageW(ov.hwnd, m.msg, m.wp, 0);
        // What comes back leaves every flag as it was: the capture goes on.
        const bool kept = !ov.st.done && ov.st.accepted && ov.st.spanning && ov.st.click_pending;
        const std::string text = std::string("the capture stays when ") + m.name;
        Check(kept, text.c_str(), failures);
    }
    // The way RunSelectionOverlay() ends: the windows go, then the darkened copy.
    ov.st.dim.assign(64 * 64 * 4, 0xAB);
    DestroyOverlayWindows(ov.st);
    InferenceEngine::SecureZeroAndVerify(ov.st.dim);
    bool zero = true;
    for (uint8_t byte : ov.st.dim) zero = zero && byte == 0;
    Check(zero, "the darkened copy of the screen is zeroed after the capture ended", failures);
    return failures;
}

} // namespace selftest
} // namespace snip
} // namespace privateshot
