#include "capture_proof.h"

#include "image_file_io.h"
#include "selftest_desktop.h"
#include "snip_overlay.h"
#include "v2_ui.h"

#include <algorithm>
#include <cmath>
#include <cwchar>
#include <iostream>

#include <gdiplus.h>

namespace privateshot {
namespace proof {
namespace {

// The proof does what a user does: looks once the capture is on its way, then
// presses Done.
constexpr UINT_PTR kShotTimer = 1;
constexpr UINT_PTR kDoneTimer = 2;
constexpr UINT kShotAtMs = 1500;
constexpr UINT kDoneAtMs = 3400;
constexpr int kSampleWidth = 960;
constexpr int kSampleHeight = 600;
constexpr UINT kPaperArgb = 0xFFF8FAFCu;
constexpr UINT kInkArgb = 0xFF0F172Au;
constexpr UINT kSoftArgb = 0xFFCBD5E1u;
constexpr UINT kLineArgb = 0xFF94A3B8u;

// The overlay darkens to 42 percent of every channel.
UINT Dimmed(UINT argb) {
    const auto part = [argb](int shift) { return ((argb >> shift) & 0xFFu) * 42u / 100u; };
    return 0xFF000000u | (part(16) << 16) | (part(8) << 8) | part(0);
}

bool IsColour(const uint8_t* bgra, UINT argb) {
    const auto channel = [argb](int shift) { return static_cast<int>((argb >> shift) & 0xFFu); };
    return std::abs(static_cast<int>(bgra[0]) - channel(0)) <= 2 &&
           std::abs(static_cast<int>(bgra[1]) - channel(8)) <= 2 &&
           std::abs(static_cast<int>(bgra[2]) - channel(16)) <= 2;
}

const uint8_t* Pixel(const std::vector<uint8_t>& bgra, int w, int x, int y) {
    return bgra.data() + (static_cast<size_t>(y) * w + x) * 4;
}

// True when the places of the desk where nothing of the scene lies show the
// colour they should. Another window over the scene would be in the picture.
bool DeskIsIntact(const std::vector<uint8_t>& bgra, int w, int h, UINT argb) {
    const POINT spots[] = {{4, 4}, {w - 5, 4}, {4, h / 2}, {w - 5, h / 2}, {4, h - 5}, {w / 2, h - 5}, {w - 5, h - 5}};
    return std::all_of(std::begin(spots), std::end(spots), [&](const POINT& p) { return IsColour(Pixel(bgra, w, p.x, p.y), argb); });
}

bool CaptureScreen(InferenceEngine& engine, const RECT& area, std::vector<uint8_t>& bgra, int& w, int& h) {
    const bool taken = engine.CaptureRectToRAM(area.left, area.top, area.right - area.left, area.bottom - area.top, bgra, w, h) &&
                       w == area.right - area.left && h == area.bottom - area.top &&
                       bgra.size() == static_cast<size_t>(w) * h * 4;
    if (!taken) InferenceEngine::SecureZeroAndVerify(bgra);
    return taken;
}

// The screen has no alpha. The picture gets an opaque one.
bool SavePng(std::vector<uint8_t>& bgra, int w, int h, const std::wstring& path) {
    for (size_t i = 3; i < bgra.size(); i += 4) bgra[i] = 255;
    return v2::SaveBgraToPng(bgra, w, h, path);
}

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

struct ScrollShot {
    InferenceEngine* engine = nullptr;
    RECT backdrop{};
    HWND pill = nullptr;
    std::vector<uint8_t> picture;
    int w = 0, h = 0;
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
    if (!shot->picture_taken) {
        shot->picture_taken = true;
        const bool ok = CaptureScreen(*shot->engine, shot->backdrop, shot->picture, shot->w, shot->h);
        if (!ok) std::cerr << "[proof] scroll session shot failed: " << shot->w << "x" << shot->h << "\n";
        SetTimer(nullptr, kDoneTimer, kDoneAtMs - kShotAtMs, ProofTimer);
        return;
    }
    // Done, the way a click on the button reaches the pill.
    const HWND done = FindWindowExW(shot->pill, nullptr, L"BUTTON", L"Fertig");
    if (done != nullptr) {
        SendMessageW(shot->pill, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(done), BN_CLICKED), reinterpret_cast<LPARAM>(done));
    }
}

} // namespace

bool HasDesktop() {
    return selftest::HasInteractiveDesktop();
}

bool WriteSampleImage(const std::wstring& path) {
    const int w = kSampleWidth;
    const int h = kSampleHeight;
    std::vector<uint8_t> bgra(static_cast<size_t>(w) * h * 4, 255);
    {
        Gdiplus::Bitmap image(w, h, w * 4, PixelFormat32bppARGB, bgra.data());
        Gdiplus::Graphics g(&image);
        Gdiplus::FontFamily family(L"Segoe UI");
        Gdiplus::Font title(&family, 21.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font text(&family, 13.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::SolidBrush paper{Gdiplus::Color(kPaperArgb)};
        Gdiplus::SolidBrush ink{Gdiplus::Color(kInkArgb)};
        Gdiplus::SolidBrush soft{Gdiplus::Color(kSoftArgb)};
        Gdiplus::SolidBrush line{Gdiplus::Color(kLineArgb)};
        Gdiplus::SolidBrush white{Gdiplus::Color(255, 255, 255)};
        Gdiplus::SolidBrush bars[3] = {Gdiplus::SolidBrush(Gdiplus::Color(0xFF0EA5E9u)), Gdiplus::SolidBrush(Gdiplus::Color(0xFF2563EBu)),
                                       Gdiplus::SolidBrush(Gdiplus::Color(0xFF64748Bu))};
        Gdiplus::StringFormat left_top;
        left_top.SetAlignment(Gdiplus::StringAlignmentNear);
        left_top.SetLineAlignment(Gdiplus::StringAlignmentNear);
        Gdiplus::StringFormat left_middle;
        left_middle.SetAlignment(Gdiplus::StringAlignmentNear);
        left_middle.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        g.FillRectangle(&paper, 0, 0, w, h);
        g.FillRectangle(&ink, 0, 0, w, 64);
        g.DrawString(L"Beispiel-Bericht", -1, &title, Gdiplus::RectF(28.0f, 0.0f, 500.0f, 64.0f), &left_middle, &white);
        g.DrawString(L"Synthetische Beispieldatei", -1, &text, Gdiplus::RectF(float(w) - 400.0f, 0.0f, 372.0f, 64.0f),
                     &left_middle, &soft);
        // A bar chart on the left.
        const int heights[3] = {180, 120, 240};
        const wchar_t* names[3] = {L"A", L"B", L"C"};
        for (int i = 0; i < 3; ++i) {
            g.FillRectangle(&bars[i], Gdiplus::Rect(60 + i * 90, 400 - heights[i], 56, heights[i]));
            g.DrawString(names[i], -1, &text, Gdiplus::RectF(float(60 + i * 90), 410.0f, 56.0f, 24.0f), &left_middle, &ink);
        }
        g.FillRectangle(&line, Gdiplus::Rect(48, 400, 300, 2));
        // Text lines on the right, as bars.
        const int widths[9] = {360, 380, 340, 372, 300, 364, 352, 380, 210};
        for (int i = 0; i < 9; ++i) g.FillRectangle(&soft, Gdiplus::Rect(460, 110 + i * 30, widths[i], 9));
        g.FillRectangle(&line, Gdiplus::Rect(28, 540, w - 56, 1));
        g.DrawString(L"PrivateShot: Beispieldatei f\u00FCr Aufnahme-Beweise", -1, &text, Gdiplus::RectF(28.0f, 552.0f, 600.0f, 24.0f),
                     &left_top, &ink);
    }
    if (!SavePng(bgra, w, h, path)) return false;
    // Read back once, so that opening it cannot end in an error box.
    std::vector<uint8_t> back;
    int bw = 0, bh = 0;
    std::wstring err;
    const bool whole = imgio::DecodeImageFileToBGRA(path, back, bw, bh, &err) && bw == w && bh == h;
    InferenceEngine::SecureZeroAndVerify(bgra);
    InferenceEngine::SecureZeroAndVerify(back);
    return whole;
}

bool RenderWindowHoverProof(InferenceEngine& engine, const RECT& backdrop, const RECT& document, const std::wstring& out_png) {
    std::vector<uint8_t> frozen, shot;
    int fw = 0, fh = 0, sw = 0, sh = 0;
    snip::OverlayState st;
    st.vx = backdrop.left;
    st.vy = backdrop.top;
    st.vw = backdrop.right - backdrop.left;
    st.vh = backdrop.bottom - backdrop.top;
    st.frozen = &frozen;

    bool ok = CaptureScreen(engine, backdrop, frozen, fw, fh) && DeskIsIntact(frozen, fw, fh, kDeskArgb);
    if (!ok) std::cerr << "[FAIL] window proof: the scene is not alone on the desk\n";
    HWND overlay = nullptr;
    if (ok) {
        snip::BuildDimmed(frozen, st.dim);
        // The desk stands in for a primary monitor, so the instruction bar is on the picture.
        snip::MonitorSurface mon;
        mon.left = st.vx;
        mon.top = st.vy;
        mon.w = st.vw;
        mon.h = st.vh;
        mon.dpi = 1.0f;
        mon.primary = true;
        overlay = snip::CreateOverlayWindow(st, mon, true);
        // Set for a point of the document: nobody moves the pointer here.
        const POINT on_document{(document.left + document.right) / 2, (document.top + document.bottom) / 2};
        RECT wanted = document;
        OffsetRect(&wanted, -st.vx, -st.vy);
        ok = overlay != nullptr && snip::UpdateHover(st, on_document) && EqualRect(&st.hover, &wanted) != FALSE;
        if (!ok) std::cerr << "[FAIL] window proof: the overlay does not hover the document\n";
    }
    if (overlay != nullptr) {
        RedrawWindow(overlay, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
        // A window that was just shown reaches the screen through the compositor;
        // the proof reads the screen, so it waits until the frame is there.
        Sleep(150);
        const bool dimmed = CaptureScreen(engine, backdrop, shot, sw, sh) &&
                            DeskIsIntact(shot, sw, sh, Dimmed(kDeskArgb));
        if (!dimmed) std::cerr << "[FAIL] window proof: the overlay screen does not show the dimmed desk\n";
        ok = dimmed && ok;
        snip::DestroyOverlayWindows(st);
    }
    if (ok && !SavePng(shot, sw, sh, out_png)) {
        std::cerr << "[FAIL] window proof: the picture could not be saved\n";
        ok = false;
    }
    InferenceEngine::SecureZeroAndVerify(frozen);
    InferenceEngine::SecureZeroAndVerify(st.dim);
    InferenceEngine::SecureZeroAndVerify(shot);
    return ok;
}

scrollcap::ScrollCaptureResult RunScrollProofCapture(InferenceEngine& engine, const RECT& backdrop, const RECT& scrolling,
                                                     const std::wstring& session_png) {
    scrollcap::ScrollCaptureResult result;
    scrollcap::ScrollCapture capture(scrolling);
    const RECT captured = capture.capture_area();
    if (!capture.session().accepted() || EqualRect(&captured, &scrolling) == FALSE) return result;

    ScrollShot shot;
    shot.engine = &engine;
    shot.backdrop = backdrop;
    shot.pill = capture.pill_window();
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
    InferenceEngine::SecureZeroAndVerify(shot.picture);
    if (!size_ok || !desk_ok || !saved || result.end != scrollcap::CaptureEnd::Taken || !list_only) {
        std::cerr << "[FAIL] scroll proof: picture " << shot.w << "x" << shot.h << " (wanted "
                  << (backdrop.right - backdrop.left) << "x" << (backdrop.bottom - backdrop.top) << ")"
                  << ", desk " << (desk_ok ? "intact" : "covered") << ", save " << (saved ? "ok" : "failed")
                  << ", strip " << result.width << "x" << result.height << " end=" << static_cast<int>(result.end)
                  << ", list-only " << (list_only ? "yes" : "no") << " (first bad row " << bad_row << ")\n";
        InferenceEngine::SecureZeroAndVerify(result.bgra);
        return scrollcap::ScrollCaptureResult{};
    }
    return result;
}

} // namespace proof
} // namespace privateshot
