// The picture count of an image file (block P): the own walks over the block
// chains, the two readers of Windows and the rule that joins them. Every walk
// is bounded block by block, reads no pixel and believes no length it did not
// check against the rest of the file.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "image_decode_count.h"
#include "ui_strings.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <objidl.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <gdiplus.h>
#endif

namespace privateshot {
namespace pictures {

namespace {

enum class Format { None, Gif, Tiff, Png, WebP, Jpeg, Bmp };

uint32_t Le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

uint32_t Be32(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

bool Is(const uint8_t* p, const char* four) {
    return p[0] == static_cast<uint8_t>(four[0]) && p[1] == static_cast<uint8_t>(four[1]) &&
           p[2] == static_cast<uint8_t>(four[2]) && p[3] == static_cast<uint8_t>(four[3]);
}

// The signature says what is read, not the name of the file.
Format Sniff(const uint8_t* d, size_t n) {
    if (!d || n < 12) return Format::None;
    if (d[0] == 'G' && d[1] == 'I' && d[2] == 'F' && d[3] == '8' && (d[4] == '7' || d[4] == '9') && d[5] == 'a') {
        return Format::Gif;
    }
    const bool little = d[0] == 'I' && d[1] == 'I';
    const bool big = d[0] == 'M' && d[1] == 'M';
    if ((little && d[2] == 42 && d[3] == 0) || (big && d[2] == 0 && d[3] == 42)) return Format::Tiff;
    if (d[0] == 0x89 && d[1] == 'P' && d[2] == 'N' && d[3] == 'G' && d[4] == 0x0D && d[5] == 0x0A &&
        d[6] == 0x1A && d[7] == 0x0A) {
        return Format::Png;
    }
    if (Is(d, "RIFF") && Is(d + 8, "WEBP")) return Format::WebP;
    if (d[0] == 0xFF && d[1] == 0xD8 && d[2] == 0xFF) return Format::Jpeg;
    if (d[0] == 'B' && d[1] == 'M') return Format::Bmp;
    return Format::None;
}

// Sub-blocks of a GIF: a length byte, then that many bytes, until a zero. Every
// length is checked against the rest of the file.
bool SkipGifSubBlocks(const uint8_t* d, size_t n, size_t& p) {
    for (;;) {
        if (p >= n) return false;
        const size_t len = d[p++];
        if (len == 0) return true;
        if (len > n - p) return false;
        p += len;
    }
}

// Counts the image descriptors of a GIF. The trailer ends the file: whatever is
// hung onto it is not read. A chain that breaks anywhere gives no number.
int WalkGif(const uint8_t* d, size_t n) {
    if (n < 13) return 0;
    size_t p = 13;
    if (d[10] & 0x80) {
        const size_t gct = 3u << ((d[10] & 0x07) + 1);
        if (gct > n - p) return 0;
        p += gct;
    }
    int pictures = 0;
    for (;;) {
        if (p >= n) return 0;
        const uint8_t block = d[p++];
        if (block == 0x3B) return pictures;
        if (block == 0x2C) {
            // The descriptor without its separator: left, top, width, height, two bytes each, then the packed field.
            if (n - p < 9) return 0;
            const uint8_t packed = d[p + 8];
            p += 9;
            if (packed & 0x80) {
                const size_t lct = 3u << ((packed & 0x07) + 1);
                if (lct > n - p) return 0;
                p += lct;
            }
            if (p >= n) return 0;
            ++p; // LZW minimum code size
            ++pictures;
            if (!SkipGifSubBlocks(d, n, p)) return 0;
        } else if (block == 0x21) {
            if (p >= n) return 0;
            ++p; // label
            if (!SkipGifSubBlocks(d, n, p)) return 0;
        } else {
            return 0; // a byte that starts no block
        }
    }
}

// Counts the directories of a TIFF: each one is a picture. The chain must lead
// forward; a link that points past the file or turns back gives no number.
int WalkTiff(const uint8_t* d, size_t n) {
    if (n < 8) return 0;
    const bool little = d[0] == 'I';
    auto u16 = [&](size_t at) -> uint32_t {
        return little ? (d[at] | (d[at + 1] << 8)) : ((d[at] << 8) | d[at + 1]);
    };
    auto u32 = [&](size_t at) -> uint32_t { return little ? Le32(d + at) : Be32(d + at); };
    size_t next = u32(4);
    size_t prev = 0;
    int pictures = 0;
    while (next != 0) {
        // A directory needs its entry count and the pointer to the next one.
        if (next <= prev || next + 6 > n) return 0;
        const size_t entries = u16(next);
        if (entries > (n - next - 6) / 12) return 0;
        ++pictures;
        prev = next;
        next = u32(next + 2 + entries * 12);
    }
    return pictures;
}

// Counts the pictures of a PNG. A still picture has no animation block: one
// picture. With them, the number is the larger of the count the file declares
// and the control blocks it really holds; when no control block stands in front
// of the picture data, the picture data is a picture of its own. A length over
// the end of the file, a file without its end block, or a declared count nobody
// can check gives no number.
int WalkPng(const uint8_t* d, size_t n) {
    size_t p = 8;
    uint32_t declared = 0;
    int controls = 0;
    int controls_before_data = -1; // -1: no picture data seen yet
    bool has_declared = false;
    for (;;) {
        if (p + 8 > n) return 0;
        const uint32_t len = Be32(d + p);
        const uint8_t* type = d + p + 4;
        const size_t data_at = p + 8;
        if (data_at + 4 > n || len > n - data_at - 4) return 0;
        if (Is(type, "fcTL")) {
            ++controls;
        } else if (Is(type, "acTL")) {
            if (len < 8) return 0;
            declared = Be32(d + data_at);
            has_declared = true;
        } else if (Is(type, "IDAT")) {
            if (controls_before_data < 0) controls_before_data = controls;
        } else if (Is(type, "IEND")) {
            break;
        }
        p = data_at + len + 4;
    }
    if (!has_declared && controls == 0) return 1;
    if (has_declared && (declared == 0 || declared > static_cast<uint32_t>(controls))) return 0;
    const uint32_t most = has_declared ? (std::max)(declared, static_cast<uint32_t>(controls))
                                       : static_cast<uint32_t>(controls);
    const bool data_is_own_picture = controls > 0 && controls_before_data == 0;
    return static_cast<int>(most) + (data_is_own_picture ? 1 : 0);
}

// Counts the pictures of a WebP: one per picture block, or the one still
// picture. The size the file declares must end where the file ends and every
// block must fit; a motion block without a picture gives no number.
int WalkWebP(const uint8_t* d, size_t n) {
    if (n < 12) return 0;
    const size_t end = static_cast<size_t>(Le32(d + 4)) + 8;
    if (end != n) return 0;
    size_t p = 12;
    bool motion = false;
    int frames = 0;
    while (p < end) {
        if (end - p < 8) return 0;
        const uint32_t len = Le32(d + p + 4);
        const size_t data_at = p + 8;
        if (data_at > end || len > end - data_at) return 0;
        if (Is(d + p, "ANIM")) motion = true;
        else if (Is(d + p, "ANMF")) ++frames;
        p = data_at + len + (len & 1);
        if (p > end) return 0;
    }
    if (motion && frames == 0) return 0;
    return frames > 0 ? frames : 1;
}

#ifdef _WIN32
// COM is initialized in the thread for the time of the reading; a thread that
// already has another apartment keeps it.
struct ComScope {
    HRESULT hr = E_FAIL;
    ComScope() : hr(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
    ~ComScope() {
        if (hr == S_OK || hr == S_FALSE) CoUninitialize();
    }
};

void EnsureGdiplusStarted() {
    static std::once_flag s_flag;
    static ULONG_PTR s_token = 0;
    std::call_once(s_flag, []() {
        Gdiplus::GdiplusStartupInput input;
        Gdiplus::GdiplusStartup(&s_token, &input, nullptr);
    });
}

// What GDI+ counts: the frames of the one dimension of its list. 0 when it
// opens nothing.
int CountByGdiplus(const uint8_t* data, size_t len) {
    if (len == 0 || len > 0x7FFFFFFFu) return 0;
    EnsureGdiplusStarted();
    IStream* stm = SHCreateMemStream(data, static_cast<UINT>(len));
    if (!stm) return 0;
    int frames = 0;
    {
        std::unique_ptr<Gdiplus::Bitmap> bmp(Gdiplus::Bitmap::FromStream(stm, FALSE));
        if (bmp && bmp->GetLastStatus() == Gdiplus::Ok) {
            GUID dim{};
            UINT count = 0;
            if (bmp->GetFrameDimensionsCount() >= 1 && bmp->GetFrameDimensionsList(&dim, 1) == Gdiplus::Ok) {
                count = bmp->GetFrameCount(&dim);
            }
            frames = static_cast<int>(count);
        }
    }
    stm->Release();
    return frames;
}

// What the reader of Windows counts; 0 when it opens nothing.
int CountByWic(const uint8_t* data, size_t len) {
    if (len == 0 || len > 0x7FFFFFFFu) return 0;
    ComScope com;
    IWICImagingFactory* factory = nullptr;
    IWICStream* stream = nullptr;
    IWICBitmapDecoder* decoder = nullptr;
    UINT count = 0;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) && factory &&
        SUCCEEDED(factory->CreateStream(&stream)) && stream &&
        SUCCEEDED(stream->InitializeFromMemory(const_cast<BYTE*>(data), static_cast<DWORD>(len))) &&
        SUCCEEDED(factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) && decoder) {
        decoder->GetFrameCount(&count);
    }
    if (decoder) decoder->Release();
    if (stream) stream->Release();
    if (factory) factory->Release();
    return static_cast<int>(count);
}
#else
int CountByGdiplus(const uint8_t*, size_t) { return 0; }
int CountByWic(const uint8_t*, size_t) { return 0; }
#endif

} // namespace

int CountByWalk(const uint8_t* data, size_t len) {
    if (!data || len == 0 || len > 0x7FFFFFFFu) return 0;
    switch (Sniff(data, len)) {
        case Format::Jpeg:
        case Format::Bmp:
            return 1;
        case Format::Gif:
            return WalkGif(data, len);
        case Format::Tiff:
            return WalkTiff(data, len);
        case Format::Png:
            return WalkPng(data, len);
        case Format::WebP:
            return WalkWebP(data, len);
        default:
            return 0;
    }
}

Count CountPictures(const uint8_t* data, size_t len) {
    Count c;
    const Format format = Sniff(data, len);
    c.is_image = format != Format::None;
    if (!c.is_image) return c;
    c.own_walk = CountByWalk(data, len);
    if (format != Format::Gif && format != Format::Tiff) {
        c.total = c.own_walk;
        return c;
    }
    // Without the number of the own walk the chain is broken, and then no
    // reader's number is believed.
    if (c.own_walk <= 0) return c;
    c.gdiplus = CountByGdiplus(data, len);
    c.wic = CountByWic(data, len);
    // The largest of the three numbers stands: a reader that counts more has
    // seen a picture the others missed.
    c.total = (std::max)(c.own_walk, (std::max)(c.gdiplus, c.wic));
    return c;
}

bool CountPicturesInFile(const std::wstring& path, Count& out) {
#ifdef _WIN32
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    std::vector<uint8_t> bytes;
    // Over the limit no walk runs: a count from the head of a file would be a guess. The signature
    // alone says whether this is an image whose number stays unknown.
    const bool whole = GetFileSizeEx(h, &size) && size.QuadPart >= 0 && size.QuadPart <= 512LL * 1024 * 1024;
    const size_t want = whole ? static_cast<size_t>(size.QuadPart) : 12;
    bytes.resize(want);
    size_t got_total = 0;
    while (got_total < want) {
        DWORD got = 0;
        const DWORD ask = static_cast<DWORD>((std::min)(want - got_total, static_cast<size_t>(1u << 30)));
        if (!ReadFile(h, bytes.data() + got_total, ask, &got, nullptr) || got == 0) break;
        got_total += got;
    }
    CloseHandle(h);
    // The bytes of the file leave no copy behind in the work memory, on every way out.
    const bool complete = got_total == want;
    if (complete && !whole) {
        out = Count{};
        out.is_image = Sniff(bytes.data(), bytes.size()) != Format::None;
    } else if (complete) {
        out = CountPictures(bytes.data(), bytes.size());
    }
    RtlSecureZeroMemory(bytes.data(), bytes.size());
    return complete;
#else
    (void)path;
    (void)out;
    return false;
#endif
}

std::wstring RefusalText(const Count& count) {
    if (count.total > 0) return ui::Str(ui::UiKey::GuardMultiPictureCount, ui::Num(static_cast<long long>(count.total)));
    return ui::Str(ui::UiKey::GuardMultiPictureUnknown);
}

} // namespace pictures
} // namespace privateshot
