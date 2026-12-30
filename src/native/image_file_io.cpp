#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <unknwn.h>
#include <objidl.h>
#include <ole2.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <gdiplus.h>

#include "image_file_io.h"
#include "image_orientation.h"
#include "privateshot_inference.h"
#include "v2_ui.h"

#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>

namespace privateshot {
namespace imgio {

namespace {

struct ScopedComInit {
    HRESULT hr = E_FAIL;
    explicit ScopedComInit(DWORD coinit = COINIT_MULTITHREADED) {
        hr = CoInitializeEx(nullptr, coinit);
    }
    ~ScopedComInit() {
        if (hr == S_OK || hr == S_FALSE) {
            CoUninitialize();
        }
    }
};

// GDI+ is reference counted and started for the whole process lifetime here;
// the engine starts it too, which is harmless.
void EnsureGdiplusStarted() {
    static std::once_flag s_flag;
    static ULONG_PTR s_token = 0;
    std::call_once(s_flag, []() {
        Gdiplus::GdiplusStartupInput input;
        Gdiplus::GdiplusStartup(&s_token, &input, nullptr);
    });
}

// Transparent pixels become white: a screenshot with an alpha channel must not
// turn into black background once the redaction boxes are burned in.
void CompositeOverWhiteInPlace(std::vector<uint8_t>& bgra) {
    const size_t n_px = bgra.size() / 4;
    for (size_t i = 0; i < n_px; ++i) {
        uint8_t* p = bgra.data() + i * 4;
        uint32_t a = p[3];
        if (a < 255u) {
            uint32_t inv = 255u - a;
            p[0] = static_cast<uint8_t>((p[0] * a + 255u * inv + 127u) / 255u);
            p[1] = static_cast<uint8_t>((p[1] * a + 255u * inv + 127u) / 255u);
            p[2] = static_cast<uint8_t>((p[2] * a + 255u * inv + 127u) / 255u);
            p[3] = 255u;
        }
    }
}

// Windows' own reader of an image, opened on its first frame. The frame's size
// stands in the file's header: it is there as soon as the frame is open, before
// a pixel is decoded. The interfaces are released the other way from the one
// they came.
struct WicFrame {
    ScopedComInit com;
    IWICImagingFactory* factory = nullptr;
    IWICStream* stream = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    UINT w = 0, h = 0;

    ~WicFrame() {
        if (frame) frame->Release();
        if (decoder) decoder->Release();
        if (stream) stream->Release();
        if (factory) factory->Release();
    }

    bool Open(const uint8_t* data, size_t len) {
        return SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) && factory &&
               SUCCEEDED(factory->CreateStream(&stream)) && stream &&
               SUCCEEDED(stream->InitializeFromMemory(const_cast<BYTE*>(data), static_cast<DWORD>(len))) &&
               SUCCEEDED(factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) && decoder &&
               SUCCEEDED(decoder->GetFrame(0, &frame)) && frame && SUCCEEDED(frame->GetSize(&w, &h));
    }

    bool SizeAccepted() const { return IsImageSizeAccepted(static_cast<int>(w), static_cast<int>(h)); }
};

bool DecodeImageViaWic(
    const uint8_t* data,
    size_t len,
    std::vector<uint8_t>& out_bgra,
    int& out_w,
    int& out_h
) {
    if (!data || len == 0 || len > 0x7FFFFFFFu) return false;
    WicFrame read;
    IWICFormatConverter* pConv = nullptr;
    bool ok = false;

    if (read.Open(data, len) && read.SizeAccepted()) {
        if (SUCCEEDED(read.factory->CreateFormatConverter(&pConv)) && pConv &&
            SUCCEEDED(pConv->Initialize(
                read.frame,
                GUID_WICPixelFormat32bppBGRA,
                WICBitmapDitherTypeNone,
                nullptr,
                0.0,
                WICBitmapPaletteTypeCustom))) {
            const UINT stride = read.w * 4u;
            const size_t total = static_cast<size_t>(stride) * static_cast<size_t>(read.h);
            out_bgra.resize(total);
            if (SUCCEEDED(pConv->CopyPixels(nullptr, stride, static_cast<UINT>(total), out_bgra.data()))) {
                // Read the tag while the frame is alive; it is lost afterwards.
                const int orientation = ReadExifOrientation(read.frame);
                int w = static_cast<int>(read.w);
                int h = static_cast<int>(read.h);
                CompositeOverWhiteInPlace(out_bgra);
                OrientBgra(out_bgra, w, h, orientation);
                out_w = w;
                out_h = h;
                ok = true;
            } else {
                InferenceEngine::SecureZeroAndVerify(out_bgra);
                out_bgra.clear();
            }
        }
    }

    if (pConv) pConv->Release();
    return ok;
}

std::wstring LowerExtension(const std::wstring& path_or_ext) {
    size_t dot = path_or_ext.find_last_of(L'.');
    size_t slash = path_or_ext.find_last_of(L"\\/");
    if (dot == std::wstring::npos || (slash != std::wstring::npos && dot < slash)) return L"";
    std::wstring ext = path_or_ext.substr(dot);
    for (wchar_t& c : ext) {
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    }
    return ext;
}

void SetError(std::wstring* out_err, const wchar_t* text) {
    if (out_err) *out_err = text;
}

} // namespace

bool IsImageSizeAccepted(int w, int h) {
    if (w <= 0 || h <= 0) return false;
    if (w > kMaxImageDim || h > kMaxImageDim) return false;
    return static_cast<uint64_t>(w) * static_cast<uint64_t>(h) <= kMaxImagePixels;
}

bool IsImageFileSizeAccepted(uint64_t bytes) {
    return bytes > 0 && bytes <= kMaxImageFileBytes;
}

bool IsImageHeaderSizeAccepted(const uint8_t* data, size_t len) {
    if (!data || len == 0 || len > 0x7FFFFFFFu) return true;
    WicFrame read;
    // A file Windows' own reader cannot open is left to the decoders: nothing is refused here.
    return !read.Open(data, len) || read.SizeAccepted();
}

bool IsSupportedImageExtension(const std::wstring& path_or_ext) {
    const std::wstring ext = LowerExtension(path_or_ext);
    static const wchar_t* const kExts[] = {
        L".png", L".jpg", L".jpeg", L".bmp", L".gif", L".tif", L".tiff", L".webp"
    };
    for (const wchar_t* known : kExts) {
        if (ext == known) return true;
    }
    return false;
}

const wchar_t* OpenImageFileFilter() {
    return L"Bilder (*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff;*.webp)\0"
           L"*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff;*.webp\0"
           L"PNG (*.png)\0*.png\0"
           L"JPEG (*.jpg;*.jpeg)\0*.jpg;*.jpeg\0"
           L"Alle Dateien (*.*)\0*.*\0\0";
}

bool DecodeImageBytesToBGRA(
    const uint8_t* data,
    size_t len,
    const std::wstring& ext_hint,
    std::vector<uint8_t>& out_bgra,
    int& out_w,
    int& out_h
) {
    out_bgra.clear();
    out_w = 0;
    out_h = 0;
    if (!data || len == 0 || len > 0x7FFFFFFFu) return false;
    EnsureGdiplusStarted();

    // GDI+ decodes a picture as soon as it is asked for one: the size in the file's
    // header refuses a picture over the limits before that.
    if (ext_hint != L".webp" && IsImageHeaderSizeAccepted(data, len)) {
        IStream* stm = SHCreateMemStream(data, static_cast<UINT>(len));
        if (stm) {
            {
                std::unique_ptr<Gdiplus::Bitmap> bmp(Gdiplus::Bitmap::FromStream(stm, FALSE));
                if (bmp && bmp->GetLastStatus() == Gdiplus::Ok) {
                    int w = static_cast<int>(bmp->GetWidth());
                    int h = static_cast<int>(bmp->GetHeight());
                    if (IsImageSizeAccepted(w, h)) {
                        Gdiplus::Rect rc(0, 0, w, h);
                        Gdiplus::BitmapData bd{};
                        if (bmp->LockBits(&rc, Gdiplus::ImageLockModeRead, PixelFormat32bppARGB, &bd) == Gdiplus::Ok) {
                            const int orientation = ReadExifOrientation(bmp.get());
                            out_bgra.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u);
                            for (int y = 0; y < h; ++y) {
                                const uint8_t* srow = reinterpret_cast<const uint8_t*>(bd.Scan0) +
                                                      static_cast<ptrdiff_t>(y) * bd.Stride;
                                uint8_t* drow = out_bgra.data() + static_cast<size_t>(y) * static_cast<size_t>(w) * 4u;
                                std::memcpy(drow, srow, static_cast<size_t>(w) * 4u);
                            }
                            bmp->UnlockBits(&bd);
                            CompositeOverWhiteInPlace(out_bgra);
                            OrientBgra(out_bgra, w, h, orientation);
                            out_w = w;
                            out_h = h;
                            stm->Release();
                            return true;
                        }
                    }
                }
            }
            stm->Release();
        }
    }

    return DecodeImageViaWic(data, len, out_bgra, out_w, out_h);
}

bool DecodeImageFileToBGRA(
    const std::wstring& path,
    std::vector<uint8_t>& out_bgra,
    int& out_w,
    int& out_h,
    std::wstring* out_err
) {
    out_bgra.clear();
    out_w = 0;
    out_h = 0;
    if (path.empty()) {
        SetError(out_err, L"Kein Dateiname übergeben.");
        return false;
    }
    if (!IsSupportedImageExtension(path)) {
        SetError(out_err, L"Dateityp wird nicht unterstützt (erwartet: PNG, JPEG, BMP, GIF, TIFF oder WebP).");
        return false;
    }

    std::ifstream probe(path, std::ios::binary | std::ios::ate);
    if (!probe) {
        SetError(out_err, L"Datei konnte nicht geöffnet werden.");
        return false;
    }
    const std::streamoff size = probe.tellg();
    if (size <= 0 || !IsImageFileSizeAccepted(static_cast<uint64_t>(size))) {
        SetError(out_err, L"Datei ist leer oder zu groß (maximal 96 MB).");
        return false;
    }
    probe.seekg(0, std::ios::beg);
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    if (!probe.read(reinterpret_cast<char*>(bytes.data()), size)) {
        InferenceEngine::SecureZeroAndVerify(bytes);
        SetError(out_err, L"Datei konnte nicht gelesen werden.");
        return false;
    }
    probe.close();

    const std::wstring ext = LowerExtension(path);
    const bool ok = DecodeImageBytesToBGRA(bytes.data(), bytes.size(), ext, out_bgra, out_w, out_h);
    InferenceEngine::SecureZeroAndVerify(bytes);
    if (!ok) {
        InferenceEngine::SecureZeroAndVerify(out_bgra);
        out_bgra.clear();
        // WebP is read by an optional part of Windows. Where it is missing, a
        // good file fails the way a broken one does: the file is not to blame
        // alone.
        SetError(out_err, ext == L".webp"
                              ? L"WebP konnte nicht dekodiert werden (beschädigte Datei, oder dieses Windows hat keinen WebP-Decoder)."
                              : L"Bild konnte nicht dekodiert werden (beschädigte oder unbekannte Bilddatei).");
        return false;
    }
    return true;
}

} // namespace imgio
} // namespace privateshot
