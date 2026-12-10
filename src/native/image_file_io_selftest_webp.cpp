// Self-test of the WebP path of the image decoder, printed by
// `PrivateShot.exe --test-image-file-io` next to the other format checks.
//
// WebP is the one offered format that depends on an optional part of Windows.
// This file tells a Windows without that part from a decoder that is wrong,
// and checks that the reason for a file that does not decode names both.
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
#include <fstream>
#include <iostream>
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

struct ComApartment {
    HRESULT hr = E_FAIL;
    ComApartment() : hr(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
    ~ComApartment() {
        if (hr == S_OK || hr == S_FALSE) CoUninitialize();
    }
};

// True when WIC finds no decoder for a well-formed WebP stream: this Windows
// has none. It is an optional part of the system, not a broken file.
bool WebpDecoderIsMissing() {
    ComApartment com;
    IWICImagingFactory* factory = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
        !factory) {
        return false;
    }
    IWICStream* stream = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    HRESULT hr = factory->CreateStream(&stream);
    if (SUCCEEDED(hr)) {
        hr = stream->InitializeFromMemory(const_cast<BYTE*>(kQuadrantWebp), sizeof(kQuadrantWebp));
    }
    if (SUCCEEDED(hr)) {
        hr = factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder);
    }
    if (decoder) decoder->Release();
    if (stream) stream->Release();
    factory->Release();
    return hr == WINCODEC_ERR_COMPONENTNOTFOUND;
}

// The decoded picture against its four quadrants, byte for byte.
bool IsQuadrantPicture(const std::vector<uint8_t>& img) {
    if (img.size() != static_cast<size_t>(kSize) * kSize * 4) return false;
    const uint8_t kRed[4] = {0, 0, 255, 255};
    const uint8_t kGreen[4] = {0, 255, 0, 255};
    const uint8_t kBlue[4] = {255, 0, 0, 255};
    const uint8_t kWhite[4] = {255, 255, 255, 255};
    for (int y = 0; y < kSize; ++y) {
        for (int x = 0; x < kSize; ++x) {
            const uint8_t* want = (y < kSize / 2) ? ((x < kSize / 2) ? kRed : kGreen)
                                                  : ((x < kSize / 2) ? kBlue : kWhite);
            const uint8_t* p = img.data() + (static_cast<size_t>(y) * kSize + x) * 4;
            for (int i = 0; i < 4; ++i) {
                if (p[i] != want[i]) return false;
            }
        }
    }
    return true;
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
    if (!decoded && WebpDecoderIsMissing()) {
        std::cout << "[SKIP] WebP: this Windows has no WebP decoder, an optional part of the system\n";
    } else {
        check(decoded, "WebP decodes pixel exact");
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
