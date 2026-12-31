#include "capture_proof.h"

#include "capture_proof_parts.h"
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

bool IsColour(const uint8_t* bgra, UINT argb) {
    const auto channel = [argb](int shift) { return static_cast<int>((argb >> shift) & 0xFFu); };
    return std::abs(static_cast<int>(bgra[0]) - channel(0)) <= 2 &&
           std::abs(static_cast<int>(bgra[1]) - channel(8)) <= 2 &&
           std::abs(static_cast<int>(bgra[2]) - channel(16)) <= 2;
}

const uint8_t* Pixel(const std::vector<uint8_t>& bgra, int w, int x, int y) {
    return bgra.data() + (static_cast<size_t>(y) * w + x) * 4;
}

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

bool SavePng(std::vector<uint8_t>& bgra, int w, int h, const std::wstring& path) {
    for (size_t i = 3; i < bgra.size(); i += 4) bgra[i] = 255;
    return v2::SaveBgraToPng(bgra, w, h, path);
}

bool BannerIsWhole(const std::vector<uint8_t>& bgra, int w, int h, const Gdiplus::RectF& banner, POINT* out_other) {
    if (out_other) *out_other = POINT{-1, -1};
    // The text of the banner ends above its last six rows and its corners are
    // round: five rows under the text are read, clear of both ends.
    const int x0 = static_cast<int>(banner.X) + 10;
    const int x1 = static_cast<int>(banner.X + banner.Width) - 10;
    const int top = static_cast<int>(banner.Y);
    if (x0 < 0 || x1 >= w || top < 0 || top + 24 >= h) return false;
    for (int y = top + 20; y <= top + 24; ++y) {
        const uint8_t* own = Pixel(bgra, w, x0, y);
        const UINT argb = 0xFF000000u | (static_cast<UINT>(own[2]) << 16) | (static_cast<UINT>(own[1]) << 8) | static_cast<UINT>(own[0]);
        for (int x = x0 + 1; x <= x1; ++x) {
            if (IsColour(Pixel(bgra, w, x, y), argb)) continue;
            if (out_other) *out_other = POINT{x, y};
            return false;
        }
    }
    return true;
}

bool BannerReadBack(const char* picture, const std::vector<uint8_t>& bgra, int w, int h, const Gdiplus::RectF& banner) {
    POINT other{-1, -1};
    const bool read = bgra.size() == static_cast<size_t>(w) * h * 4;
    if (read && BannerIsWhole(bgra, w, h, banner, &other)) return true;
    // The banner's place goes into the line: the picture is read against it.
    std::cerr << "[FAIL] capture proofs: the " << picture << " picture " << (read ? "lies over the status banner" : "was not read")
              << " (banner at " << banner.X << ", " << banner.Y << ", " << banner.Width << " x " << banner.Height
              << "; first pixel of another colour at " << other.x << ", " << other.y << ")\n";
    return false;
}

bool ButtonIsWhole(const std::vector<uint8_t>& bgra, int w, int h, const Gdiplus::RectF& button, UINT argb, POINT* out_other) {
    if (out_other) *out_other = POINT{-1, -1};
    // The label of a 28 px button ends above its last six rows. Twelve pixels
    // from each end are clear of the round corners.
    const int x0 = static_cast<int>(button.X) + 12;
    const int x1 = static_cast<int>(button.X + button.Width) - 12;
    const int top = static_cast<int>(button.Y);
    if (x0 < 0 || x1 >= w || top < 0 || top + 25 >= h) return false;
    for (int y = top + 22; y <= top + 25; ++y) {
        for (int x = x0; x <= x1; ++x) {
            if (IsColour(Pixel(bgra, w, x, y), argb)) continue;
            if (out_other) *out_other = POINT{x, y};
            return false;
        }
    }
    return true;
}

bool ButtonReadBack(const char* picture, const char* button, const std::vector<uint8_t>& bgra, int w, int h, const Gdiplus::RectF& rect, UINT argb) {
    POINT other{-1, -1};
    const bool read = bgra.size() == static_cast<size_t>(w) * h * 4;
    if (read && ButtonIsWhole(bgra, w, h, rect, argb, &other)) return true;
    std::cerr << "[FAIL] capture proofs: the " << picture << " picture " << (read ? "lies over the " : "was read without the ") << button
              << " button (button at " << rect.X << ", " << rect.Y << ", " << rect.Width << " x " << rect.Height
              << "; first pixel of another colour at " << other.x << ", " << other.y << ")\n";
    return false;
}

namespace {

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
    }
    // The one end of an overlay: the windows go, then the darkened copy. It stands outside
    // every condition above: the copy is made before the window is, so a window that did not
    // come would otherwise leave the darkened screen in memory when the proof returns.
    snip::EndOverlay(st);
    if (ok && !SavePng(shot, sw, sh, out_png)) {
        std::cerr << "[FAIL] window proof: the picture could not be saved\n";
        ok = false;
    }
    InferenceEngine::SecureZeroAndVerify(frozen);
    InferenceEngine::SecureZeroAndVerify(shot);
    return ok;
}

} // namespace proof
} // namespace privateshot
