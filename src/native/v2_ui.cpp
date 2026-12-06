#include "v2_ui.h"

#include <objidl.h>
#include <gdiplus.h>

#include <algorithm>
#include <cstring>

#include "quick_export.h"

namespace privateshot {
namespace v2 {
namespace {

int GetPngEncoderClsid(CLSID& clsid) {
    UINT num = 0;
    UINT size = 0;
    Gdiplus::GetImageEncodersSize(&num, &size);
    if (size == 0) return -1;
    std::vector<uint8_t> buf(size);
    auto* codecs = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buf.data());
    if (Gdiplus::GetImageEncoders(num, size, codecs) != Gdiplus::Ok) return -1;
    for (UINT i = 0; i < num; ++i) {
        if (wcscmp(codecs[i].MimeType, L"image/png") == 0) {
            clsid = codecs[i].Clsid;
            return 0;
        }
    }
    return -1;
}

std::vector<uint8_t> EncodePng(const std::vector<uint8_t>& bgra, int w, int h) {
    CLSID clsid{};
    if (GetPngEncoderClsid(clsid) < 0) return {};
    Gdiplus::Bitmap bmp(w, h, w * 4, PixelFormat32bppARGB, const_cast<uint8_t*>(bgra.data()));
    if (bmp.GetLastStatus() != Gdiplus::Ok) return {};
    IStream* stream = nullptr;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream)) || !stream) return {};
    std::vector<uint8_t> png;
    if (bmp.Save(stream, &clsid, nullptr) == Gdiplus::Ok) {
        HGLOBAL hglobal = nullptr;
        if (SUCCEEDED(GetHGlobalFromStream(stream, &hglobal)) && hglobal) {
            const SIZE_T bytes = GlobalSize(hglobal);
            const void* data = GlobalLock(hglobal);
            if (data && bytes > 0) {
                png.assign(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + bytes);
                GlobalUnlock(hglobal);
            }
        }
    }
    stream->Release();
    return png;
}

bool SetClipboardGlobal(UINT format, const void* data, size_t bytes) {
    if (bytes == 0) return false;
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!mem) return false;
    void* dst = GlobalLock(mem);
    if (!dst) {
        GlobalFree(mem);
        return false;
    }
    std::memcpy(dst, data, bytes);
    GlobalUnlock(mem);
    if (!SetClipboardData(format, mem)) {
        GlobalFree(mem);
        return false;
    }
    // Ownership moved to the clipboard.
    return true;
}

// Keeps the copied screenshot out of the Windows clipboard history and out of the
// monitor-processing pass, so a redacted image is not silently kept by the system
// (clipboard history, cloud clipboard sync) beyond this app's control.
void ExcludeClipboardContentFromHistory() {
    DWORD zero = 0;
    DWORD one = 1;
    const UINT no_history = RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");
    if (no_history != 0) SetClipboardGlobal(no_history, &zero, sizeof(zero));
    const UINT no_monitoring = RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
    if (no_monitoring != 0) SetClipboardGlobal(no_monitoring, &one, sizeof(one));
}

} // namespace

void ShowToast(ToastState& toast, std::wstring text, bool success, int duration_ms) {
    toast.text = std::move(text);
    toast.success = success;
    toast.until = std::chrono::steady_clock::now() +
                  std::chrono::milliseconds(std::max(400, duration_ms));
}

bool ToastVisible(const ToastState& toast) {
    return !toast.text.empty() && std::chrono::steady_clock::now() < toast.until;
}

int ToastRemainingMs(const ToastState& toast) {
    const auto now = std::chrono::steady_clock::now();
    if (now >= toast.until) return 0;
    return static_cast<int>(
        std::chrono::duration_cast<std::chrono::milliseconds>(toast.until - now).count()
    );
}

bool SaveBgraToPng(const std::vector<uint8_t>& bgra, int w, int h, const std::wstring& path) {
    if (w <= 0 || h <= 0 || path.empty()) return false;
    if (bgra.size() < static_cast<size_t>(w) * h * 4) return false;
    CLSID clsid{};
    if (GetPngEncoderClsid(clsid) < 0) return false;
    Gdiplus::Bitmap bmp(w, h, w * 4, PixelFormat32bppARGB, const_cast<uint8_t*>(bgra.data()));
    if (bmp.GetLastStatus() != Gdiplus::Ok) return false;
    return bmp.Save(path.c_str(), &clsid, nullptr) == Gdiplus::Ok;
}

bool CopyBgraToClipboard(HWND owner, const std::vector<uint8_t>& bgra, int w, int h, std::wstring& out_err) {
    out_err.clear();
    const std::vector<uint8_t> dib = BuildClipboardDib(bgra, w, h);
    if (dib.empty()) {
        out_err = L"Ung\u00FCltige Bildgr\u00F6\u00DFe";
        return false;
    }
    const std::vector<uint8_t> png = EncodePng(bgra, w, h);

    bool opened = false;
    for (int attempt = 0; attempt < 8 && !opened; ++attempt) {
        opened = OpenClipboard(owner) != FALSE;
        if (!opened) Sleep(15);
    }
    if (!opened) {
        out_err = L"Zwischenablage ist von einem anderen Programm belegt";
        return false;
    }
    if (!EmptyClipboard()) {
        CloseClipboard();
        out_err = L"Zwischenablage konnte nicht geleert werden";
        return false;
    }
    const bool dib_ok = SetClipboardGlobal(CF_DIB, dib.data(), dib.size());
    bool png_ok = false;
    if (!png.empty()) {
        const UINT png_format = RegisterClipboardFormatW(L"PNG");
        if (png_format != 0) png_ok = SetClipboardGlobal(png_format, png.data(), png.size());
    }
    ExcludeClipboardContentFromHistory();
    CloseClipboard();
    if (!dib_ok) {
        out_err = png_ok ? L"PNG kopiert, DIB-Format abgelehnt" : L"Kopieren in die Zwischenablage fehlgeschlagen";
        return png_ok;
    }
    return true;
}

std::wstring MakeUniquePngPath(const std::wstring& dir, const std::wstring& stem) {
    if (dir.empty() || stem.empty()) return {};
    const std::wstring clean = SanitizeFileStem(stem);
    std::wstring candidate = dir + L"\\" + clean + L".png";
    for (int n = 2; n <= 999 && GetFileAttributesW(candidate.c_str()) != INVALID_FILE_ATTRIBUTES; ++n) {
        candidate = dir + L"\\" + clean + L"_" + std::to_wstring(n) + L".png";
    }
    if (GetFileAttributesW(candidate.c_str()) != INVALID_FILE_ATTRIBUTES) return {};
    return candidate;
}

std::wstring QuickSaveDirectory() {
    wchar_t profile[MAX_PATH] = {0};
    if (GetEnvironmentVariableW(L"USERPROFILE", profile, MAX_PATH) > 0) {
        std::wstring dir = std::wstring(profile) + L"\\Pictures\\PrivateShot";
        CreateDirectoryW((std::wstring(profile) + L"\\Pictures").c_str(), nullptr);
        CreateDirectoryW(dir.c_str(), nullptr);
        if (GetFileAttributesW(dir.c_str()) != INVALID_FILE_ATTRIBUTES) return dir;
    }
    wchar_t temp[MAX_PATH] = {0};
    if (GetTempPathW(MAX_PATH, temp) > 0) {
        std::wstring dir = std::wstring(temp) + L"PrivateShot";
        CreateDirectoryW(dir.c_str(), nullptr);
        if (GetFileAttributesW(dir.c_str()) != INVALID_FILE_ATTRIBUTES) return dir;
    }
    return {};
}

} // namespace v2
} // namespace privateshot
