// The scroll proof: a capture of the scene's list, ended from a timer by the
// pill's Done button, and what the proof reads of it. The desk, the overlay
// and the file the editor opens are in capture_proof.cpp.
#include "capture_proof.h"
#include "capture_proof_parts.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <vector>

namespace privateshot {
namespace proof {
namespace {

// The proof does what a user does: looks once the capture is on its way, then
// presses Done.
constexpr UINT_PTR kShotTimer = 1;
constexpr UINT_PTR kDoneTimer = 2;
constexpr UINT kShotAtMs = 1500;
constexpr UINT kDoneAtMs = 3400;
// Pixels in which two readings of the status line have to differ before they
// read as two different lines. A digit of the line is far more ink than that.
constexpr int kMinChangedPx = 8;

// True when both margins of every row of the strip show a row background: a
// window that came over the document during the capture would be in its rows.
// `out_bad_row` names the first row that does not (an empty strip names -1).
bool ListOnly(const scrollcap::ScrollCaptureResult& result, int* out_bad_row = nullptr) {
    if (out_bad_row) *out_bad_row = -1;
    const int w = result.width;
    const uint8_t* first = result.bgra.data();
    for (int y = 0; y < result.height; ++y) {
        const uint8_t* left = first + static_cast<size_t>(y) * w * 4;
        const uint8_t* right = left + (w - 2) * 4;
        bool ok = false;
        for (UINT argb : kRowArgb) ok = ok || (IsColour(left, argb) && IsColour(right, argb));
        if (!ok) {
            if (out_bad_row) *out_bad_row = y;
            return false;
        }
    }
    return true;
}

// The status line of the pill, on screen: from the line's left edge up to the
// Done button, as high as the buttons are. The line and nothing else lies there.
RECT StatusBox(const RECT& pill, const scrollcap::PillLayout& lay) {
    const int right = static_cast<int>(static_cast<float>(lay.done.left) - 8.0f * lay.dpi);
    return RECT{pill.left + lay.status_x, pill.top + lay.done.top, pill.left + right, pill.top + lay.done.bottom};
}

struct ScrollShot {
    InferenceEngine* engine = nullptr;
    scrollcap::ScrollCapture* capture = nullptr;
    RECT backdrop{};
    RECT status{};                        // the status line of the pill, on screen
    std::vector<uint8_t> picture;         // the desk with the capture on it
    std::vector<uint8_t> status_at_done;  // the status line when Done was pressed
    int w = 0, h = 0;
    int rows_at_shot = 0;  // rows of the strip when the picture was taken
    int rows_at_done = 0;
    bool picture_taken = false;
};

ScrollShot* g_shot = nullptr;

// Two steps on one chain, not two timers with fixed ids: the timer id a
// callback is handed is the system's, and branching on it was the reason the
// picture step never ran. The first call takes the picture, schedules the
// second; the second presses Done the way a click reaches the pill.
VOID CALLBACK ProofTimer(HWND, UINT, UINT_PTR id, DWORD) {
    KillTimer(nullptr, id);
    ScrollShot* shot = g_shot;
    if (shot == nullptr) return;
    // The pill is painted from the session by the loop this runs in. A paint
    // still waiting is done now, so that the screen and the session are read
    // at one moment.
    const HWND pill = shot->capture->pill_window();
    if (pill != nullptr) UpdateWindow(pill);
    if (!shot->picture_taken) {
        shot->picture_taken = true;
        // Both timers are gone now, whichever of them came first. A thread that
        // came late to both would take the picture and press Done at one moment.
        KillTimer(nullptr, kShotTimer);
        KillTimer(nullptr, kDoneTimer);
        shot->rows_at_shot = shot->capture->session().rows();
        const bool ok = CaptureScreen(*shot->engine, shot->backdrop, shot->picture, shot->w, shot->h);
        if (!ok) std::cerr << "[proof] scroll session shot failed: " << shot->w << "x" << shot->h << "\n";
        SetTimer(nullptr, kDoneTimer, kDoneAtMs - kShotAtMs, ProofTimer);
        return;
    }
    // The status line once more, before Done ends the capture.
    shot->rows_at_done = shot->capture->session().rows();
    int bw = 0, bh = 0;
    CaptureScreen(*shot->engine, shot->status, shot->status_at_done, bw, bh);
    const HWND done = FindWindowExW(pill, nullptr, L"BUTTON", L"Fertig");
    if (done != nullptr) {
        SendMessageW(pill, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(done), BN_CLICKED), reinterpret_cast<LPARAM>(done));
    }
}

// Pixels in which the status line in the picture differs from the line read
// when Done was pressed. -1 when one of the two was not read.
int StatusLineChanged(const ScrollShot& shot) {
    const int bw = shot.status.right - shot.status.left;
    const int bh = shot.status.bottom - shot.status.top;
    if (bw <= 0 || bh <= 0 || shot.picture.empty() || shot.status_at_done.size() < static_cast<size_t>(bw) * bh * 4) return -1;
    const int x0 = shot.status.left - shot.backdrop.left;
    const int y0 = shot.status.top - shot.backdrop.top;
    if (x0 < 0 || y0 < 0 || x0 + bw > shot.w || y0 + bh > shot.h) return -1;
    int changed = 0;
    for (int y = 0; y < bh; ++y) {
        const uint8_t* in_picture = Pixel(shot.picture, shot.w, x0, y0 + y);
        const uint8_t* at_done = shot.status_at_done.data() + static_cast<size_t>(y) * bw * 4;
        for (int x = 0; x < bw; ++x) {
            for (int c = 0; c < 3; ++c) {
                if (std::abs(static_cast<int>(in_picture[x * 4 + c]) - static_cast<int>(at_done[x * 4 + c])) > 2) {
                    ++changed;
                    break;
                }
            }
        }
    }
    return changed;
}

} // namespace

scrollcap::ScrollCaptureResult RunScrollProofCapture(InferenceEngine& engine, const RECT& backdrop, const RECT& scrolling,
                                                     const std::wstring& session_png) {
    scrollcap::ScrollCaptureResult result;
    scrollcap::ScrollCapture capture(scrolling);
    const RECT captured = capture.capture_area();
    if (!capture.session().accepted() || EqualRect(&captured, &scrolling) == FALSE) return result;

    ScrollShot shot;
    shot.engine = &engine;
    shot.capture = &capture;
    shot.backdrop = backdrop;
    shot.status = StatusBox(capture.pill_rect(), capture.pill_layout());
    g_shot = &shot;
    SetTimer(nullptr, kShotTimer, kShotAtMs, ProofTimer);
    SetTimer(nullptr, kDoneTimer, kDoneAtMs, ProofTimer);
    capture.Run(engine);
    KillTimer(nullptr, kShotTimer);
    KillTimer(nullptr, kDoneTimer);
    g_shot = nullptr;

    result = scrollcap::TakeSessionResult(capture.capture_area(), capture.session());
    const bool size_ok = shot.w == backdrop.right - backdrop.left && shot.h == backdrop.bottom - backdrop.top;
    const bool desk_ok = size_ok && DeskIsIntact(shot.picture, shot.w, shot.h, kDeskArgb);
    const bool saved = size_ok && SavePng(shot.picture, shot.w, shot.h, session_png);
    int bad_row = -1;
    const bool list_only = ListOnly(result, &bad_row);
    // The status line says how tall the strip is. The strip grows from the
    // picture to Done, and the line on the screen has to change with it. A
    // pill drawn once stays at the count of the first frame, and shows a
    // capture at work as one that took nothing.
    const int changed = StatusLineChanged(shot);
    const bool line_ok = shot.rows_at_done > shot.rows_at_shot && changed >= kMinChangedPx;
    InferenceEngine::SecureZeroAndVerify(shot.picture);
    InferenceEngine::SecureZeroAndVerify(shot.status_at_done);
    if (!size_ok || !desk_ok || !saved || result.end != scrollcap::CaptureEnd::Taken || !list_only || !line_ok) {
        std::cerr << "[FAIL] scroll proof: picture " << shot.w << "x" << shot.h << " (wanted "
                  << (backdrop.right - backdrop.left) << "x" << (backdrop.bottom - backdrop.top) << ")"
                  << ", desk " << (desk_ok ? "intact" : "covered") << ", save " << (saved ? "ok" : "failed")
                  << ", strip " << result.width << "x" << result.height << " end=" << static_cast<int>(result.end)
                  << ", list-only " << (list_only ? "yes" : "no") << " (first bad row " << bad_row << ")"
                  << ", status line " << (line_ok ? "changed with the strip" : "did not change with the strip")
                  << " (" << shot.rows_at_shot << " px at the picture, " << shot.rows_at_done << " px at Done, " << changed
                  << " pixels differ)\n";
        InferenceEngine::SecureZeroAndVerify(result.bgra);
        return scrollcap::ScrollCaptureResult{};
    }
    // The count the kept picture shows, for whoever reads it against the line.
    std::cout << "[proof] scroll session: the status line showed " << shot.rows_at_shot << " px when the picture was taken, "
              << shot.rows_at_done << " px at Done; the strip ended at " << result.height << " px.\n";
    return result;
}

} // namespace proof
} // namespace privateshot
