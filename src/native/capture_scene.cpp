#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "capture_scene.h"

#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <string>

#include <windows.h>
#include <objidl.h>

#include <gdiplus.h>

namespace privateshot {
namespace proof {
namespace {

constexpr wchar_t kBackdropClass[] = L"PrivateShotProofBackdrop";
constexpr wchar_t kDocumentClass[] = L"PrivateShotProofDocument";
constexpr UINT_PTR kScrollTimer = 1;
constexpr UINT_PTR kByeTimer = 2;
constexpr int kListRows = 120;
constexpr int kRowPx = 40;
constexpr int kDocumentHeaderPx = 44;
// A step every tick, and four steps are less than the height of the list
// window: two frames always share more than a quarter of the area.
constexpr UINT kScrollTimerMs = 140;
constexpr int kScrollStepPx = 80;
// The scene goes away by itself: a proof that crashed must not leave it there.
constexpr UINT kSceneLifeMs = 60000;
constexpr UINT kPageArgb = 0xFFFFFFFFu;
constexpr UINT kInkArgb = 0xFF0F172Au;
constexpr UINT kSoftArgb = 0xFFCBD5E1u;

COLORREF ToColorRef(UINT argb) {
    return RGB((argb >> 16) & 0xFFu, (argb >> 8) & 0xFFu, argb & 0xFFu);
}

struct SceneState {
    HWND document = nullptr;
    HDC list_dc = nullptr;
    HBITMAP list_bmp = nullptr;
    HGDIOBJ list_old = nullptr;
    int scroll_y = 0;
    int max_scroll = 0;
};

SceneState g_scene;

// The list as one picture. Every row has its own text and its own bar length:
// the stitcher finds each row again in a later frame, and nowhere else.
HBITMAP DrawList(int width, int height) {
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HBITMAP bitmap = CreateDIBSection(screen, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screen);
    if (bitmap == nullptr || bits == nullptr) {
        if (bitmap != nullptr) DeleteObject(bitmap);
        return nullptr;
    }
    {
        Gdiplus::Bitmap image(width, height, width * 4, PixelFormat32bppARGB, static_cast<BYTE*>(bits));
        Gdiplus::Graphics g(&image);
        Gdiplus::FontFamily family(L"Segoe UI");
        Gdiplus::Font text(&family, 14.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font head(&family, 14.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::SolidBrush ink{Gdiplus::Color(kInkArgb)};
        Gdiplus::SolidBrush bar{Gdiplus::Color(kSoftArgb)};
        Gdiplus::StringFormat near_top;
        near_top.SetAlignment(Gdiplus::StringAlignmentNear);
        near_top.SetLineAlignment(Gdiplus::StringAlignmentNear);
        const int bar_room = width - 240;
        for (int row = 0; row < kListRows; ++row) {
            const int kind = row % 20 == 0 ? 2 : row % 2;
            const int y = row * kRowPx;
            Gdiplus::SolidBrush paper{Gdiplus::Color(kRowArgb[kind])};
            g.FillRectangle(&paper, Gdiplus::Rect(0, y, width, kRowPx));
            wchar_t label[40] = {};
            if (kind == 2) swprintf_s(label, L"Abschnitt %d", row / 20 + 1);
            else swprintf_s(label, L"Zeile %03d", row + 1);
            g.DrawString(label, -1, kind == 2 ? &head : &text, Gdiplus::RectF(18.0f, float(y + 8), float(width - 60), 24.0f),
                         &near_top, &ink);
            const int bar_width = kind == 2 ? bar_room : 120 + (row * 37) % bar_room;
            g.FillRectangle(&bar, Gdiplus::Rect(width - 22 - bar_width, y + 16, bar_width, 8));
        }
    }
    return bitmap;
}

void PaintDocument(HWND hwnd, HDC hdc) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    HBRUSH page = CreateSolidBrush(ToColorRef(kPageArgb));
    HBRUSH ink = CreateSolidBrush(ToColorRef(kInkArgb));
    RECT header{0, 0, rc.right, kDocumentHeaderPx};
    FillRect(hdc, &rc, page);
    FillRect(hdc, &header, ink);
    DeleteObject(page);
    DeleteObject(ink);
    if (g_scene.list_dc != nullptr) {
        BitBlt(hdc, 0, kDocumentHeaderPx, rc.right, rc.bottom - kDocumentHeaderPx, g_scene.list_dc, 0, g_scene.scroll_y, SRCCOPY);
    }
    Gdiplus::Graphics g(hdc);
    Gdiplus::FontFamily family(L"Segoe UI");
    Gdiplus::Font title(&family, 15.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::SolidBrush white(Gdiplus::Color(255, 255, 255));
    Gdiplus::StringFormat left_middle;
    left_middle.SetAlignment(Gdiplus::StringAlignmentNear);
    left_middle.SetLineAlignment(Gdiplus::StringAlignmentCenter);
    g.DrawString(L"Beispiel-Dokument mit langer Liste", -1, &title,
                 Gdiplus::RectF(18.0f, 0.0f, float(rc.right) - 36.0f, float(kDocumentHeaderPx)), &left_middle, &white);
}

LRESULT CALLBACK BackdropProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CLOSE:
        if (g_scene.document && IsWindow(g_scene.document)) DestroyWindow(g_scene.document);
        DestroyWindow(hwnd);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rc{};
        GetClientRect(hwnd, &rc);
        SetTextColor(hdc, ToColorRef(kSoftArgb));
        SetBkMode(hdc, TRANSPARENT);
        RECT line{16, rc.bottom - 30, rc.right - 16, rc.bottom - 8};
        DrawTextW(hdc, L"Synthetische Szene, keine echten Daten", -1, &line, DT_LEFT | DT_SINGLELINE | DT_VCENTER);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT CALLBACK DocumentProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_TIMER:
        if (wParam == kScrollTimer) {
            g_scene.scroll_y = std::min(g_scene.scroll_y + kScrollStepPx, g_scene.max_scroll);
            InvalidateRect(hwnd, nullptr, FALSE);
            UpdateWindow(hwnd);
        }
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        PaintDocument(hwnd, hdc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// Shows the two windows and returns when they close.
int ShowScene(HWND desk, bool scrolling) {
    RECT rc{};
    GetClientRect(g_scene.document, &rc);
    const int list_height = kListRows * kRowPx;
    g_scene.list_bmp = DrawList(rc.right, list_height);
    g_scene.list_dc = g_scene.list_bmp ? CreateCompatibleDC(nullptr) : nullptr;
    if (g_scene.list_dc == nullptr) return 4;
    g_scene.list_old = SelectObject(g_scene.list_dc, g_scene.list_bmp);
    g_scene.max_scroll = list_height - (rc.bottom - kDocumentHeaderPx);
    const UINT show = SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW | SWP_NOACTIVATE;
    SetWindowPos(desk, HWND_TOPMOST, 0, 0, 0, 0, show);
    SetWindowPos(g_scene.document, HWND_TOPMOST, 0, 0, 0, 0, show);
    if (scrolling) SetTimer(g_scene.document, kScrollTimer, kScrollTimerMs, nullptr);
    SetTimer(nullptr, kByeTimer, kSceneLifeMs, nullptr);
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.hwnd == nullptr && msg.message == WM_TIMER && msg.wParam == kByeTimer) break;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    KillTimer(nullptr, kByeTimer);
    if (IsWindow(g_scene.document)) DestroyWindow(g_scene.document);
    if (IsWindow(desk)) DestroyWindow(desk);
    return 0;
}

} // namespace

void LayoutScene(RECT& backdrop, RECT& document) {
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int work_w = static_cast<int>(work.right - work.left);
    const int work_h = static_cast<int>(work.bottom - work.top);
    const int width = std::min(760, work_w - 96);
    const int height = std::min(720, work_h - 96);
    const int left = static_cast<int>(work.left) + (work_w - width) / 2;
    const int top = static_cast<int>(work.top) + (work_h - height) / 2;
    backdrop = RECT{left, top, left + width, top + height};
    // Above the document there is room for the pill of a scroll capture.
    document = RECT{left + 80, top + 130, left + width - 80, top + height - 100};
}

int RunSceneProcess(const wchar_t* mode) {
    RECT backdrop{};
    RECT document{};
    LayoutScene(backdrop, document);

    Gdiplus::GdiplusStartupInput gdip_input;
    ULONG_PTR gdip_token = 0;
    if (Gdiplus::GdiplusStartup(&gdip_token, &gdip_input, nullptr) != Gdiplus::Ok) return 3;

    const HINSTANCE instance = GetModuleHandleW(nullptr);
    WNDCLASSW desk{};
    desk.lpfnWndProc = BackdropProc;
    desk.hInstance = instance;
    desk.hbrBackground = CreateSolidBrush(ToColorRef(kDeskArgb));
    desk.lpszClassName = kBackdropClass;
    WNDCLASSW page{};
    page.lpfnWndProc = DocumentProc;
    page.hInstance = instance;
    page.lpszClassName = kDocumentClass;
    int rc = 2;
    if (RegisterClassW(&desk) && RegisterClassW(&page)) {
        const HWND desk_wnd = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kBackdropClass, L"PrivateShot proof scene", WS_POPUP,
            backdrop.left, backdrop.top, backdrop.right - backdrop.left, backdrop.bottom - backdrop.top, nullptr, nullptr,
            instance, nullptr
        );
        g_scene.document = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kDocumentClass, L"Beispiel-Dokument", WS_POPUP, document.left,
            document.top, document.right - document.left, document.bottom - document.top, nullptr, nullptr, instance, nullptr
        );
        rc = desk_wnd && g_scene.document ? ShowScene(desk_wnd, wcscmp(mode, L"scroll") == 0) : 1;
    }
    if (g_scene.list_dc != nullptr) {
        SelectObject(g_scene.list_dc, g_scene.list_old);
        DeleteObject(g_scene.list_bmp);
        DeleteDC(g_scene.list_dc);
    }
    Gdiplus::GdiplusShutdown(gdip_token);
    return rc;
}

bool Scene::Start(const wchar_t* mode) {
    wchar_t exe[1024] = {};
    const DWORD length = GetModuleFileNameW(nullptr, exe, static_cast<DWORD>(std::size(exe)));
    if (length == 0 || length >= std::size(exe)) return false;
    std::wstring command = L"\"" + std::wstring(exe, length) + L"\" --proof-scene " + mode;
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) return false;
    process_ = pi.hProcess;
    CloseHandle(pi.hThread);

    HWND backdrop = nullptr;
    for (int i = 0; i < 100 && backdrop == nullptr; ++i) {
        backdrop = FindWindowW(kBackdropClass, nullptr);
        if (backdrop == nullptr) Sleep(50);
    }
    const HWND document = backdrop ? FindWindowW(kDocumentClass, nullptr) : nullptr;
    RECT backdrop_rect{};
    RECT document_rect{};
    const bool placed = backdrop && document && WaitForInputIdle(process_, 5000) == WAIT_OBJECT_0 &&
                        GetWindowRect(backdrop, &backdrop_rect) && GetWindowRect(document, &document_rect) &&
                        PtInRect(&backdrop_rect, POINT{document_rect.left + 1, document_rect.top + 1}) &&
                        document_rect.right < backdrop_rect.right && document_rect.bottom < backdrop_rect.bottom;
    if (!placed) {
        Stop();
        return false;
    }
    // Painted before anything captures it.
    Sleep(300);
    rects_.backdrop = backdrop_rect;
    rects_.document = document_rect;
    rects_.scrolling = RECT{document_rect.left, document_rect.top + kDocumentHeaderPx, document_rect.right, document_rect.bottom};
    return true;
}

void Scene::Stop() {
    if (process_ == nullptr) return;
    if (HWND backdrop = FindWindowW(kBackdropClass, nullptr)) PostMessageW(backdrop, WM_CLOSE, 0, 0);
    if (WaitForSingleObject(process_, 3000) != WAIT_OBJECT_0) {
        TerminateProcess(process_, 1);
        WaitForSingleObject(process_, 3000);
    }
    CloseHandle(process_);
    process_ = nullptr;
}

Scene::~Scene() {
    Stop();
}

} // namespace proof
} // namespace privateshot
