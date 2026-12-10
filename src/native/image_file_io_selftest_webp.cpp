// Self-test of the WebP path of the image decoder, printed by
// `PrivateShot.exe --test-image-file-io` next to the other format checks.
//
// WebP is the one offered format that depends on an optional part of Windows.
// This file tells a Windows without that part from a decoder that is wrong,
// and checks that the reason for a file that does not decode names both. When
// the picture does not come back, its lines say what this Windows answered,
// step by step: a red line without a reason measures nothing.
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
#include <wincodec.h>

#include "image_file_io.h"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace privateshot {
namespace imgio {
namespace {

constexpr int kSize = 16;

// A lossless WebP of 16 x 16: red top-left, green top-right, blue bottom-left,
// white bottom-right, the picture the other format checks decode too.
const uint8_t kQuadrantWebp[] = {
    0x52, 0x49, 0x46, 0x46, 0x36, 0x00, 0x00, 0x00, 0x57, 0x45, 0x42, 0x50,
    0x56, 0x50, 0x38, 0x4C, 0x2A, 0x00, 0x00, 0x00, 0x2F, 0x0F, 0xC0, 0x03,
    0x00, 0x1F, 0x20, 0x10, 0x48, 0xDE, 0x1F, 0x3A, 0x8D, 0xF9, 0x17, 0x10,
    0x14, 0xFC, 0x1F, 0xDD, 0xFC, 0x47, 0x64, 0x0F, 0x80, 0x30, 0xDB, 0x68,
    0x92, 0x93, 0x9C, 0xE4, 0xBD, 0xCF, 0x20, 0xA2, 0xFF, 0x51, 0xFA, 0xC1,
    0xF6, 0x01,
};

// The WebP decoder's class, spelled out: headers from before the codec do not
// know it by name.
const CLSID kWebpDecoderClass = {0x7693e886,
                                 0x51c9,
                                 0x4070,
                                 {0x84, 0x19, 0x9f, 0x70, 0x73, 0x8e, 0xc8, 0xfa}};

struct ComApartment {
    HRESULT hr = E_FAIL;
    ComApartment() : hr(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
    ~ComApartment() {
        if (hr == S_OK || hr == S_FALSE) CoUninitialize();
    }
};

// Releases a COM interface on leaving the scope.
template <typename T>
struct ComScope {
    T* p = nullptr;
    ~ComScope() {
        if (p) p->Release();
    }
};

// What this Windows answered for the well-formed WebP above.
struct WebpPlatform {
    HRESULT class_hr = E_FAIL;    // starting the WebP decoder's class
    HRESULT open_hr = E_FAIL;     // WIC looking for a decoder for the file
    const char* stopped_at = "";  // the first of the decoder's steps WIC refused
    HRESULT step_hr = S_OK;
    UINT width = 0;
    UINT height = 0;
    GUID format = GUID_WICPixelFormatUndefined;
    std::vector<uint8_t> bgra;  // the frame as WIC converted it, when it got that far

    // No decoder this Windows would use. The part is missing whatever code WIC
    // words that with.
    bool missing() const { return class_hr == REGDB_E_CLASSNOTREG || open_hr == WINCODEC_ERR_COMPONENTNOTFOUND; }
};

// The decoder's way through WIC (DecodeImageViaWic), one step at a time.
void WalkWebp(const uint8_t* data, size_t len, WebpPlatform& p) {
    ComApartment com;
    {
        ComScope<IWICBitmapDecoder> own;
        p.class_hr = CoCreateInstance(kWebpDecoderClass, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&own.p));
    }

    ComScope<IWICImagingFactory> factory;
    ComScope<IWICStream> stream;
    ComScope<IWICBitmapDecoder> decoder;
    ComScope<IWICBitmapFrameDecode> frame;
    ComScope<IWICFormatConverter> conv;

    p.stopped_at = "starting WIC";
    if (FAILED(p.step_hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory.p))) ||
        !factory.p) {
        return;
    }

    p.stopped_at = "reading the file into WIC";
    if (FAILED(p.step_hr = factory.p->CreateStream(&stream.p)) || !stream.p) return;
    if (FAILED(p.step_hr = stream.p->InitializeFromMemory(const_cast<BYTE*>(data), static_cast<DWORD>(len)))) return;

    p.stopped_at = "finding a decoder for the file";
    p.open_hr = p.step_hr = factory.p->CreateDecoderFromStream(
        stream.p, nullptr, WICDecodeMetadataCacheOnDemand, &decoder.p);
    if (FAILED(p.step_hr) || !decoder.p) return;

    p.stopped_at = "reading the frame";
    if (FAILED(p.step_hr = decoder.p->GetFrame(0, &frame.p)) || !frame.p) return;
    frame.p->GetSize(&p.width, &p.height);
    frame.p->GetPixelFormat(&p.format);

    p.stopped_at = "a frame size the decoder does not accept";
    if (!IsImageSizeAccepted(static_cast<int>(p.width), static_cast<int>(p.height))) return;

    p.stopped_at = "converting the frame to BGRA";
    if (FAILED(p.step_hr = factory.p->CreateFormatConverter(&conv.p)) || !conv.p) return;
    if (FAILED(p.step_hr = conv.p->Initialize(
                         frame.p,
                         GUID_WICPixelFormat32bppBGRA,
                         WICBitmapDitherTypeNone,
                         nullptr,
                         0.0,
                         WICBitmapPaletteTypeCustom))) {
        return;
    }

    p.stopped_at = "copying the pixels";
    const UINT stride = p.width * 4u;
    p.bgra.resize(static_cast<size_t>(stride) * p.height);
    if (SUCCEEDED(p.step_hr = conv.p->CopyPixels(nullptr, stride, static_cast<UINT>(p.bgra.size()), p.bgra.data()))) {
        p.stopped_at = "";
    }
}

std::string Hex(HRESULT hr) {
    std::ostringstream out;
    out << "0x" << std::uppercase << std::hex << std::setw(8) << std::setfill('0')
        << static_cast<unsigned int>(static_cast<uint32_t>(hr));
    return out.str();
}

const char* PixelFormatName(const GUID& format) {
    if (format == GUID_WICPixelFormat24bppBGR) return "24bppBGR";
    if (format == GUID_WICPixelFormat32bppBGRA) return "32bppBGRA";
    if (format == GUID_WICPixelFormat32bppRGBA) return "32bppRGBA";
    return "a format of its own";
}

// The picture's pixel at (x, y), top-down BGRA.
const uint8_t* PicturePixel(int x, int y) {
    static const uint8_t kRed[4] = {0, 0, 255, 255};
    static const uint8_t kGreen[4] = {0, 255, 0, 255};
    static const uint8_t kBlue[4] = {255, 0, 0, 255};
    static const uint8_t kWhite[4] = {255, 255, 255, 255};
    return (y < kSize / 2) ? ((x < kSize / 2) ? kRed : kGreen) : ((x < kSize / 2) ? kBlue : kWhite);
}

std::string PixelAt(const uint8_t* bgra) {
    std::ostringstream out;
    out << "B=" << static_cast<int>(bgra[0]) << " G=" << static_cast<int>(bgra[1]) << " R=" << static_cast<int>(bgra[2])
        << " A=" << static_cast<int>(bgra[3]);
    return out.str();
}

// The first pixel of the picture that is not the picture's; null when all are.
const uint8_t* FirstOtherPixel(const std::vector<uint8_t>& img, int& x, int& y) {
    if (img.size() != static_cast<size_t>(kSize) * kSize * 4) return nullptr;
    for (y = 0; y < kSize; ++y) {
        for (x = 0; x < kSize; ++x) {
            const uint8_t* p = img.data() + (static_cast<size_t>(y) * kSize + x) * 4;
            if (std::memcmp(p, PicturePixel(x, y), 4) != 0) return p;
        }
    }
    return nullptr;
}

bool IsQuadrantPicture(const std::vector<uint8_t>& img) {
    int x = 0, y = 0;
    return img.size() == static_cast<size_t>(kSize) * kSize * 4 && !FirstOtherPixel(img, x, y);
}

// What this Windows answered, on the way the decoder takes.
std::string DescribePlatform(const WebpPlatform& p) {
    std::ostringstream out;
    out << (p.class_hr == REGDB_E_CLASSNOTREG ? std::string("no WebP decoder is registered")
                                             : std::string("the WebP decoder's class answers ") + Hex(p.class_hr))
        << "; WIC looks for a decoder for the file: " << Hex(p.open_hr);
    if (FAILED(p.open_hr)) return out.str();
    if (*p.stopped_at) {
        out << "; WIC stops at " << p.stopped_at << " (" << Hex(p.step_hr) << ")";
    } else {
        out << "; the frame comes back " << p.width << " x " << p.height << " px as " << PixelFormatName(p.format)
            << ", its first pixel " << PixelAt(p.bgra.data());
    }
    return out.str();
}

// The picture the decoder handed over, by what is wrong with it.
std::string DescribePicture(const std::vector<uint8_t>& img, int w, int h) {
    if (img.empty()) return "nothing";
    std::ostringstream out;
    out << w << " x " << h << " px";
    if (w != kSize || h != kSize) return out.str();
    int x = 0, y = 0;
    const uint8_t* other = FirstOtherPixel(img, x, y);
    if (!other) return out.str() + ", the picture";
    return out.str() + ", its first other pixel at (" + std::to_string(x) + ", " + std::to_string(y) + "): " +
           PixelAt(other);
}

} // namespace

int RunWebpChecks() {
    int fails = 0;
    auto check = [&fails](bool ok, const char* what) {
        std::cout << (ok ? "[OK]   " : "[FAIL] ") << what << "\n";
        if (!ok) ++fails;
    };
    std::vector<uint8_t> out;
    int w = 0, h = 0;
    const bool decoded = DecodeImageBytesToBGRA(kQuadrantWebp, sizeof(kQuadrantWebp), L".webp", out, w, h) &&
                         w == kSize && h == kSize && IsQuadrantPicture(out);
    if (decoded) {
        check(true, "WebP decodes pixel exact");
    } else {
        WebpPlatform platform;
        WalkWebp(kQuadrantWebp, sizeof(kQuadrantWebp), platform);
        const bool missing = platform.missing();
        std::cout << (missing ? "[SKIP] WebP: this Windows has no WebP decoder, an optional part of the system\n"
                              : "[FAIL] WebP decodes pixel exact\n")
                  << "       this Windows: " << DescribePlatform(platform) << "; the decoder hands over "
                  << DescribePicture(out, w, h) << "\n";
        if (!missing) ++fails;
    }

    // A file that does not decode names the second cause, where there is one.
    const wchar_t* junk_path = L"privateshot_image_io_selftest_junk.webp";
    {
        std::ofstream junk(junk_path, std::ios::binary);
        junk << "not a webp";
    }
    std::wstring err;
    const bool refused = !DecodeImageFileToBGRA(junk_path, out, w, h, &err);
    DeleteFileW(junk_path);
    check(refused && err.find(L"WebP") != std::wstring::npos && err.find(L"Decoder") != std::wstring::npos,
          "a WebP that does not decode names the missing decoder as a cause");
    return fails;
}

} // namespace imgio
} // namespace privateshot
