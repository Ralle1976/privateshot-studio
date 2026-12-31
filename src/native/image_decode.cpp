// The decoders of the app: GDI+ and Windows' own reader.
//
// The size in a file's header is read here too, before a pixel is decoded:
// the reader that opens a file knows the size of the frame while the frame is
// open. A picture over the limits is refused there, so no decoder is asked for
// a picture it would have to allocate first.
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

#include "image_decode.h"
#include "image_file_io.h"
#include "image_orientation.h"
#include "privateshot_inference.h"

#include <cstring>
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
            p[3] = 255;
        }
    }
}

// Windows' own reader of an image. It counts the pictures of a file as soon as
// the file is open, and opens any one of them. A picture's size stands in the
// file's header: it is there as soon as its frame is open, before a pixel is
// decoded. The interfaces are released the other way from the one they came.
struct WicFrame {
    ScopedComInit com;
    IWICImagingFactory* factory = nullptr;
    IWICStream* stream = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    UINT frames = 0;
    UINT w = 0, h = 0;

    ~WicFrame() {
        if (frame) frame->Release();
        if (decoder) decoder->Release();
        if (stream) stream->Release();
        if (factory) factory->Release();
    }

    // Opens the file and counts its pictures. A file without a picture is not open.
    bool Open(const uint8_t* data, size_t len) {
        return SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) && factory &&
               SUCCEEDED(factory->CreateStream(&stream)) && stream &&
               SUCCEEDED(stream->InitializeFromMemory(const_cast<BYTE*>(data), static_cast<DWORD>(len))) &&
               SUCCEEDED(factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) && decoder &&
               SUCCEEDED(decoder->GetFrameCount(&frames)) && frames > 0;
    }

    bool OpenFrame(UINT index) {
        return index < frames && SUCCEEDED(decoder->GetFrame(index, &frame)) && frame && SUCCEEDED(frame->GetSize(&w, &h));
    }

    bool SizeAccepted() const { return IsImageSizeAccepted(static_cast<int>(w), static_cast<int>(h)); }
};

} // namespace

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

bool ReadFrameCount(const uint8_t* data, size_t len, int& out_frames) {
    if (!data || len == 0 || len > 0x7FFFFFFFu) return false;
    WicFrame read;
    if (!read.Open(data, len)) return false;
    out_frames = static_cast<int>(read.frames);
    return true;
}

bool ReadFrameSize(const uint8_t* data, size_t len, int& out_w, int& out_h, int frame) {
    if (!data || len == 0 || len > 0x7FFFFFFFu || frame < 0) return false;
    WicFrame read;
    if (!read.Open(data, len) || !read.OpenFrame(static_cast<UINT>(frame))) return false;
    out_w = static_cast<int>(read.w);
    out_h = static_cast<int>(read.h);
    return true;
}

bool ReadGifCanvasSize(const uint8_t* data, size_t len, int& out_w, int& out_h) {
    if (!data || len < 10) return false;
    // "GIF87a" or "GIF89a", then the logical screen descriptor: the width and
    // the height of the canvas the picture is drawn on, little endian, two
    // bytes each. The frame a reader opens is only a piece of that canvas.
    if (data[0] != 'G' || data[1] != 'I' || data[2] != 'F' || data[3] != '8' ||
        (data[4] != '7' && data[4] != '9') || data[5] != 'a') {
        return false;
    }
    out_w = static_cast<int>(data[6]) | (static_cast<int>(data[7]) << 8);
    out_h = static_cast<int>(data[8]) | (static_cast<int>(data[9]) << 8);
    return true;
}

bool DecodeImageViaGdiplus(
    const uint8_t* data,
    size_t len,
    std::vector<uint8_t>& out_bgra,
    int& out_w,
    int& out_h
) {
    if (!data || len == 0 || len > 0x7FFFFFFFu) return false;
    EnsureGdiplusStarted();

    IStream* stm = SHCreateMemStream(data, static_cast<UINT>(len));
    if (!stm) return false;
    bool ok = false;
    {
        std::unique_ptr<Gdiplus::Bitmap> bmp(Gdiplus::Bitmap::FromStream(stm, FALSE));
        if (bmp && bmp->GetLastStatus() == Gdiplus::Ok) {
            // Not const: turning the picture by its orientation tag swaps them.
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
                    ok = true;
                }
            }
        }
    }
    stm->Release();
    if (!ok) {
        InferenceEngine::SecureZeroAndVerify(out_bgra);
        out_bgra.clear();
    }
    return ok;
}

bool DecodeImageViaWic(
    const uint8_t* data,
    size_t len,
    std::vector<uint8_t>& out_bgra,
    int& out_w,
    int& out_h,
    int frame
) {
    if (!data || len == 0 || len > 0x7FFFFFFFu || frame < 0) return false;
    WicFrame read;
    IWICFormatConverter* pConv = nullptr;
    bool ok = false;

    if (read.Open(data, len) && read.OpenFrame(static_cast<UINT>(frame)) && read.SizeAccepted()) {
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

} // namespace imgio
} // namespace privateshot
