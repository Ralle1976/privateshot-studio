// Self-test of the image decoder, run by `PrivateShot.exe --test-image-file-io`.
// Writes a few synthetic images next to the current directory and removes them
// again on every exit path; nothing here touches a user file.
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
#include <gdiplus.h>

#include "image_decode.h"
#include "image_file_io.h"
#include "image_orientation.h"
#include "v2_ui.h"

#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

namespace privateshot {
namespace imgio {
namespace {

// Deletes every scratch file it was given, whatever happens after.
struct ScratchFiles {
    std::vector<std::wstring> paths;
    ~ScratchFiles() {
        for (const auto& p : paths) DeleteFileW(p.c_str());
    }
    std::wstring add(const wchar_t* name) {
        paths.emplace_back(name);
        return name;
    }
};

bool EncoderClsid(const wchar_t* mime, CLSID* out) {
    UINT count = 0, bytes = 0;
    if (Gdiplus::GetImageEncodersSize(&count, &bytes) != Gdiplus::Ok || bytes == 0) return false;
    std::vector<BYTE> buf(bytes);
    auto* encoders = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buf.data());
    if (Gdiplus::GetImageEncoders(count, bytes, encoders) != Gdiplus::Ok) return false;
    for (UINT i = 0; i < count; ++i) {
        if (wcscmp(encoders[i].MimeType, mime) == 0) {
            *out = encoders[i].Clsid;
            return true;
        }
    }
    return false;
}

// The check sum at the end of a PNG chunk: over its type and its data.
uint32_t PngChunkCrc(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return crc ^ 0xFFFFFFFFu;
}

// Writes an opaque BGRA buffer with a GDI+ encoder. `orientation` > 0 stores the
// EXIF orientation tag next to unturned pixels, the way a camera does.
bool SaveWithEncoder(
    const std::vector<uint8_t>& bgra,
    int w,
    int h,
    const std::wstring& path,
    const wchar_t* mime,
    int orientation = 0
) {
    CLSID clsid{};
    if (!EncoderClsid(mime, &clsid)) return false;
    Gdiplus::Bitmap bmp(w, h, w * 4, PixelFormat32bppARGB, const_cast<BYTE*>(bgra.data()));
    if (bmp.GetLastStatus() != Gdiplus::Ok) return false;
    BYTE tag_value[2] = {static_cast<BYTE>(orientation & 0xFF), 0};
    if (orientation > 0) {
        Gdiplus::PropertyItem item{};
        item.id = PropertyTagOrientation;
        item.type = PropertyTagTypeShort;
        item.length = 2;
        item.value = tag_value;
        if (bmp.SetPropertyItem(&item) != Gdiplus::Ok) return false;
    }
    return bmp.Save(path.c_str(), &clsid, nullptr) == Gdiplus::Ok;
}

// Four solid quadrants: red top-left, green top-right, blue bottom-left, white
// bottom-right. Lossy encoders keep the block centres, so colour survives.
std::vector<uint8_t> QuadrantImage(int w, int h) {
    std::vector<uint8_t> img(static_cast<size_t>(w) * h * 4);
    const uint8_t kRed[4] = {0, 0, 255, 255};
    const uint8_t kGreen[4] = {0, 255, 0, 255};
    const uint8_t kBlue[4] = {255, 0, 0, 255};
    const uint8_t kWhite[4] = {255, 255, 255, 255};
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const uint8_t* c = (y < h / 2) ? ((x < w / 2) ? kRed : kGreen) : ((x < w / 2) ? kBlue : kWhite);
            uint8_t* p = img.data() + (static_cast<size_t>(y) * w + x) * 4;
            for (int i = 0; i < 4; ++i) p[i] = c[i];
        }
    }
    return img;
}

// The bytes of a file the self-test has just written.
std::vector<uint8_t> ReadFileBytes(const std::wstring& path) {
    std::vector<uint8_t> bytes;
    std::ifstream in(path, std::ios::binary);
    bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return bytes;
}

// A small metafile as bytes, drawn here: a format GDI+ opens and turns into
// pixels on its own, and one Windows' own reader of pictures has no decoder for.
std::vector<uint8_t> SmallMetafileBytes() {
    std::vector<uint8_t> bytes;
    // The frame of the metafile in hundredths of a millimetre: two centimetres each way.
    const RECT frame{0, 0, 2000, 2000};
    const HDC dc = CreateEnhMetaFileW(nullptr, nullptr, &frame, nullptr);
    if (!dc) return bytes;
    Rectangle(dc, 2, 2, 30, 30);
    const HENHMETAFILE metafile = CloseEnhMetaFile(dc);
    if (!metafile) return bytes;
    const UINT size = GetEnhMetaFileBits(metafile, 0, nullptr);
    if (size > 0) {
        bytes.resize(size);
        if (GetEnhMetaFileBits(metafile, size, bytes.data()) != size) bytes.clear();
    }
    DeleteEnhMetaFile(metafile);
    return bytes;
}

// Colour of a quadrant centre in the decoded image, by name: 0 red, 1 green,
// 2 blue, 3 white. Tolerant to lossy compression.
bool IsQuadrantColour(const std::vector<uint8_t>& img, int w, int h, int quad_x, int quad_y, int colour) {
    if (img.size() != static_cast<size_t>(w) * h * 4) return false;
    const int px = (w * quad_x) / 2 + w / 4;
    const int py = (h * quad_y) / 2 + h / 4;
    const uint8_t* p = img.data() + (static_cast<size_t>(py) * w + px) * 4;
    const int b = p[0], g = p[1], r = p[2], a = p[3];
    if (a != 255) return false;
    switch (colour) {
        case 0: return r > 200 && g < 70 && b < 70;
        case 1: return g > 170 && r < 70 && b < 70;
        case 2: return b > 200 && r < 70 && g < 70;
        default: return r > 220 && g > 220 && b > 220;
    }
}

// Independent reference for the turn: walks the target image and asks where
// each of its pixels comes from in the source.
std::vector<uint8_t> ReferenceTurn(const std::vector<uint8_t>& src, int sw, int sh, int orientation) {
    const bool swap_sides = orientation >= 5;
    const int dw = swap_sides ? sh : sw;
    const int dh = swap_sides ? sw : sh;
    std::vector<uint8_t> dst(static_cast<size_t>(dw) * dh * 4);
    for (int dy = 0; dy < dh; ++dy) {
        for (int dx = 0; dx < dw; ++dx) {
            int sx = dx, sy = dy;
            switch (orientation) {
                case 2: sx = sw - 1 - dx; sy = dy; break;
                case 3: sx = sw - 1 - dx; sy = sh - 1 - dy; break;
                case 4: sx = dx; sy = sh - 1 - dy; break;
                case 5: sx = dy; sy = dx; break;
                case 6: sx = dy; sy = sh - 1 - dx; break;
                case 7: sx = sw - 1 - dy; sy = sh - 1 - dx; break;
                case 8: sx = sw - 1 - dy; sy = dx; break;
                default: break;
            }
            const uint8_t* s = src.data() + (static_cast<size_t>(sy) * sw + sx) * 4;
            uint8_t* d = dst.data() + (static_cast<size_t>(dy) * dw + dx) * 4;
            for (int i = 0; i < 4; ++i) d[i] = s[i];
        }
    }
    return dst;
}

// A two-page TIFF written here, byte by byte: a 2x2 page, then a page of the
// size it is given. Both pages point at the same twelve bytes of pixels, so the
// second page asks a decoder for pixels only when its size is within the limits.
std::vector<uint8_t> TwoPageTiffBytes(uint16_t page2_w, uint16_t page2_h) {
    std::vector<uint8_t> b;
    auto u16 = [&b](uint32_t v) {
        b.push_back(static_cast<uint8_t>(v & 0xFF));
        b.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    };
    auto u32 = [&b, &u16](uint32_t v) {
        u16(v & 0xFFFF);
        u16(v >> 16);
    };
    // A directory entry: tag, type, count, and the value - inline when it fits in four bytes.
    auto entry = [&](uint16_t tag, uint16_t type, uint32_t count, uint32_t value) {
        u16(tag);
        u16(type);
        u32(count);
        if (type == 3) {
            u16(value);
            u16(0);
        } else {
            u32(value);
        }
    };
    auto page = [&](uint16_t w, uint16_t h) {
        constexpr uint32_t kBitsPerSampleAt = 236, kPixelsAt = 242; // where the layout below puts them
        u16(9);
        entry(0x0100, 3, 1, w);              // ImageWidth
        entry(0x0101, 3, 1, h);              // ImageLength
        entry(0x0102, 3, 3, kBitsPerSampleAt); // BitsPerSample: three 8s
        entry(0x0103, 3, 1, 1);              // Compression: none
        entry(0x0106, 3, 1, 2);              // PhotometricInterpretation: RGB
        entry(0x0111, 4, 1, kPixelsAt);      // StripOffsets
        entry(0x0115, 3, 1, 3);              // SamplesPerPixel
        entry(0x0116, 3, 1, h);              // RowsPerStrip
        entry(0x0117, 4, 1, 12);             // StripByteCounts
    };
    b.push_back('I');
    b.push_back('I');
    u16(42);
    u32(8);                                 // the directory of the first page
    page(2, 2);
    u32(122);                               // the directory of the second page
    page(page2_w, page2_h);
    u32(0);
    u16(8);
    u16(8);
    u16(8);                                 // bits per sample
    static const uint8_t kPixels[12] = {0xFF, 0, 0, 0, 0xFF, 0, 0, 0, 0xFF, 0xFF, 0xFF, 0xFF};
    b.insert(b.end(), kPixels, kPixels + 12);
    return b;
}

} // namespace

// Two opaque BGRA pages of one size as the two pages of one TIFF. The way GDI+
// writes several pages: the first page with the flag for several, every
// further one as a page of the same file, then the flush.
bool WriteTwoPageTiffForTest(
    const uint8_t* page1,
    const uint8_t* page2,
    int w,
    int h,
    const std::wstring& path
) {
    if (!page1 || !page2 || w <= 0 || h <= 0 || path.empty()) return false;
    EnsureGdiplusStarted();
    CLSID clsid{};
    if (!EncoderClsid(L"image/tiff", &clsid)) return false;
    Gdiplus::Bitmap first(w, h, w * 4, PixelFormat32bppARGB, const_cast<BYTE*>(page1));
    Gdiplus::Bitmap second(w, h, w * 4, PixelFormat32bppARGB, const_cast<BYTE*>(page2));
    if (first.GetLastStatus() != Gdiplus::Ok || second.GetLastStatus() != Gdiplus::Ok) return false;

    Gdiplus::EncoderParameters eps{};
    eps.Count = 1;
    eps.Parameter[0].Guid = Gdiplus::EncoderSaveFlag;
    eps.Parameter[0].Type = Gdiplus::EncoderParameterValueTypeLong;
    eps.Parameter[0].NumberOfValues = 1;
    ULONG flag = static_cast<ULONG>(Gdiplus::EncoderValueMultiFrame);
    eps.Parameter[0].Value = &flag;
    if (first.Save(path.c_str(), &clsid, &eps) != Gdiplus::Ok) return false;
    flag = static_cast<ULONG>(Gdiplus::EncoderValueFrameDimensionPage);
    if (first.SaveAdd(&second, &eps) != Gdiplus::Ok) return false;
    flag = static_cast<ULONG>(Gdiplus::EncoderValueFlush);
    return first.SaveAdd(&eps) == Gdiplus::Ok;
}

} // namespace imgio
} // namespace privateshot

int RunImageFileIoSelfTest() {
    int fails = 0;
    auto check = [&fails](bool ok, const char* what) {
        std::cout << (ok ? "[OK]   " : "[FAIL] ") << what << "\n";
        if (!ok) ++fails;
    };

    check(IsSupportedImageExtension(L"x\\shot.PNG") && IsSupportedImageExtension(L"a.jpeg") &&
          IsSupportedImageExtension(L"b.webp") && IsSupportedImageExtension(L".tiff"),
          "supported extensions accepted (case-insensitive, path or bare extension)");
    check(!IsSupportedImageExtension(L"x\\notes.txt") && !IsSupportedImageExtension(L"noext") &&
          !IsSupportedImageExtension(L"dir.png\\file.exe"),
          "unsupported extensions rejected");
    check(IsImageSizeAccepted(1, 1) && IsImageSizeAccepted(kMaxImageDim, 1) &&
          !IsImageSizeAccepted(0, 10) && !IsImageSizeAccepted(-4, 4) &&
          !IsImageSizeAccepted(kMaxImageDim + 1, 1) && !IsImageSizeAccepted(8000, 8001),
          "image size guard");
    check(IsImageFileSizeAccepted(1) && IsImageFileSizeAccepted(kMaxImageFileBytes) &&
          !IsImageFileSizeAccepted(0) && !IsImageFileSizeAccepted(kMaxImageFileBytes + 1),
          "file size guard");

    ScratchFiles scratch;
    std::vector<uint8_t> out;
    int ow = 0, oh = 0;
    std::wstring err;

    // Round trip: opaque BGRA -> PNG on disk -> decoded BGRA must be identical.
    const int w = 64, h = 48;
    std::vector<uint8_t> src(static_cast<size_t>(w) * h * 4);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            uint8_t* p = src.data() + (static_cast<size_t>(y) * w + x) * 4;
            p[0] = static_cast<uint8_t>(x * 3);        // B
            p[1] = static_cast<uint8_t>(y * 5);        // G
            p[2] = static_cast<uint8_t>((x + y) * 2);  // R
            p[3] = 255;
        }
    }
    const std::wstring tmp = scratch.add(L"privateshot_image_io_selftest.png");
    check(v2::SaveBgraToPng(src, w, h, tmp), "test image written as PNG");
    const bool decoded = DecodeImageFileToBGRA(tmp, out, ow, oh, &err);
    check(decoded && ow == w && oh == h, "PNG file decoded with the right size");
    check(decoded && out == src, "PNG round trip is pixel exact");
    check(decoded && out.size() == static_cast<size_t>(w) * h * 4, "stride is width * 4, no padding");

    // Alpha: a fully transparent pixel must come back white, and every alpha byte is 255.
    std::vector<uint8_t> alpha(static_cast<size_t>(4) * 4 * 4, 0);
    for (size_t i = 3; i < alpha.size(); i += 4) alpha[i] = 255;
    alpha[3] = 0;    // pixel 0 fully transparent
    alpha[7] = 128;  // pixel 1 half transparent black
    const std::wstring tmp_alpha = scratch.add(L"privateshot_image_io_selftest_alpha.png");
    check(v2::SaveBgraToPng(alpha, 4, 4, tmp_alpha), "alpha test image written");
    const bool adec_ok = DecodeImageFileToBGRA(tmp_alpha, out, ow, oh, nullptr);
    bool alpha_white = adec_ok && out.size() == 64;
    if (alpha_white) {
        for (int c = 0; c < 3; ++c) {
            if (out[c] != 255) alpha_white = false;
        }
        // half transparent black over white: (0 * 128 + 255 * 127 + 127) / 255 == 127
        if (out[4] < 125 || out[4] > 130) alpha_white = false;
        for (size_t i = 3; i < out.size(); i += 4) {
            if (out[i] != 255) alpha_white = false;
        }
    }
    check(alpha_white, "transparent pixels composited over white, alpha forced to 255");

    // Every format the dialog offers decodes through the one decoder path.
    const int qw = 64, qh = 48;
    const std::vector<uint8_t> quad = QuadrantImage(qw, qh);
    const std::wstring f_bmp = scratch.add(L"privateshot_image_io_selftest_q.bmp");
    const std::wstring f_jpg = scratch.add(L"privateshot_image_io_selftest_q.jpg");
    const std::wstring f_gif = scratch.add(L"privateshot_image_io_selftest_q.gif");
    const std::wstring f_tif = scratch.add(L"privateshot_image_io_selftest_q.tif");
    check(SaveWithEncoder(quad, qw, qh, f_bmp, L"image/bmp") &&
              DecodeImageFileToBGRA(f_bmp, out, ow, oh) && ow == qw && oh == qh && out == quad,
          "BMP decodes pixel exact");
    check(SaveWithEncoder(quad, qw, qh, f_tif, L"image/tiff") &&
              DecodeImageFileToBGRA(f_tif, out, ow, oh) && ow == qw && oh == qh && out == quad,
          "TIFF decodes pixel exact");
    bool jpeg_ok = SaveWithEncoder(quad, qw, qh, f_jpg, L"image/jpeg") &&
                   DecodeImageFileToBGRA(f_jpg, out, ow, oh) && ow == qw && oh == qh;
    for (int qy = 0; jpeg_ok && qy < 2; ++qy) {
        for (int qx = 0; jpeg_ok && qx < 2; ++qx) {
            jpeg_ok = IsQuadrantColour(out, ow, oh, qx, qy, qy * 2 + qx);
        }
    }
    check(jpeg_ok, "JPEG decodes with the right size and colours");
    bool gif_ok = SaveWithEncoder(quad, qw, qh, f_gif, L"image/gif") &&
                  DecodeImageFileToBGRA(f_gif, out, ow, oh) && ow == qw && oh == qh;
    for (int qy = 0; gif_ok && qy < 2; ++qy) {
        for (int qx = 0; gif_ok && qx < 2; ++qx) {
            gif_ok = IsQuadrantColour(out, ow, oh, qx, qy, qy * 2 + qx);
        }
    }
    check(gif_ok, "GIF decodes with the right size and colours");
    fails += RunWebpChecks();

    // The turn itself, for all eight values, against an independent reference.
    const int pw = 3, ph = 2;
    std::vector<uint8_t> pat(static_cast<size_t>(pw) * ph * 4);
    for (size_t i = 0; i < pat.size(); ++i) pat[i] = static_cast<uint8_t>(i * 7 + 3);
    bool orient_ok = true;
    for (int o = 1; o <= 8; ++o) {
        std::vector<uint8_t> turned = pat;
        int tw = pw, th = ph;
        OrientBgra(turned, tw, th, o);
        const std::vector<uint8_t> want = ReferenceTurn(pat, pw, ph, o);
        const int want_w = (o >= 5) ? ph : pw;
        const int want_h = (o >= 5) ? pw : ph;
        if (turned != want || tw != want_w || th != want_h) orient_ok = false;
    }
    check(orient_ok, "EXIF orientation 1-8 turns the pixels correctly");

    // A file that carries the tag: the stored pixels are unturned, the decoder
    // returns the turned image. TIFF is lossless, so the result is exact.
    const std::wstring f_o6 = scratch.add(L"privateshot_image_io_selftest_o6.tif");
    bool o6_ok = SaveWithEncoder(quad, qw, qh, f_o6, L"image/tiff", 6) &&
                 DecodeImageFileToBGRA(f_o6, out, ow, oh) && ow == qh && oh == qw;
    if (o6_ok) {
        // Stored top-left is red; turned 90 degrees clockwise it is top-right.
        o6_ok = out == ReferenceTurn(quad, qw, qh, 6);
    }
    check(o6_ok, "TIFF with orientation tag 6 comes back turned (sides swapped, pixels exact)");

    const std::wstring f_o6j = scratch.add(L"privateshot_image_io_selftest_o6.jpg");
    bool o6j_ok = SaveWithEncoder(quad, qw, qh, f_o6j, L"image/jpeg", 6) &&
                  DecodeImageFileToBGRA(f_o6j, out, ow, oh) && ow == qh && oh == qw;
    // Rotated clockwise: top-left blue, top-right red, bottom-left white, bottom-right green.
    if (o6j_ok) {
        o6j_ok = IsQuadrantColour(out, ow, oh, 0, 0, 2) && IsQuadrantColour(out, ow, oh, 1, 0, 0) &&
                 IsQuadrantColour(out, ow, oh, 0, 1, 3) && IsQuadrantColour(out, ow, oh, 1, 1, 1);
    }
    check(o6j_ok, "JPEG with orientation tag 6 comes back turned");

    const std::wstring f_o1 = scratch.add(L"privateshot_image_io_selftest_o1.tif");
    check(SaveWithEncoder(quad, qw, qh, f_o1, L"image/tiff", 1) &&
              DecodeImageFileToBGRA(f_o1, out, ow, oh) && ow == qw && oh == qh && out == quad,
          "orientation tag 1 (upright) leaves the image as stored");

    // Rejection paths must leave nothing behind.
    std::vector<uint8_t> junk = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07};
    check(!DecodeImageBytesToBGRA(junk.data(), junk.size(), L".png", out, ow, oh) &&
          out.empty() && ow == 0 && oh == 0,
          "garbage bytes rejected, output empty");
    check(!DecodeImageBytesToBGRA(nullptr, 0, L".png", out, ow, oh), "null input rejected");

    // The size a file claims stands in its header: a small PNG whose header says
    // it is a huge one is refused before a decoder decodes it.
    const std::wstring f_hdr = scratch.add(L"privateshot_image_io_selftest_header.png");
    std::vector<uint8_t> png_bytes;
    if (SaveWithEncoder(quad, qw, qh, f_hdr, L"image/png")) {
        png_bytes = ReadFileBytes(f_hdr);
    }
    check(IsImageHeaderSizeAccepted(png_bytes.data(), png_bytes.size()),
          "the size in a file's header is read without decoding");
    // A file no reader knows is refused as well: GDI+ takes it without asking
    // and lays out the whole picture as soon as it is asked for one.
    check(!IsImageHeaderSizeAccepted(junk.data(), junk.size()) &&
              !DecodeImageBytesToBGRA(junk.data(), junk.size(), L".png", out, ow, oh) && out.empty(),
          "a file no reader knows is refused before a decoder decodes it");
    // A metafile dressed as a PNG is such a file, and not a harmless one: GDI+ alone opens
    // it and lays its picture out - shown here on the small one drawn above - while Windows'
    // own reader has no decoder for it and so no size to check. The way in refuses it.
    const std::vector<uint8_t> metafile = SmallMetafileBytes();
    std::vector<uint8_t> metafile_px;
    int metafile_w = 0, metafile_h = 0;
    const bool gdiplus_alone_decodes = !metafile.empty() &&
        DecodeImageViaGdiplus(metafile.data(), metafile.size(), metafile_px, metafile_w, metafile_h) && !metafile_px.empty();
    check(gdiplus_alone_decodes && !IsImageHeaderSizeAccepted(metafile.data(), metafile.size()) &&
              !DecodeImageBytesToBGRA(metafile.data(), metafile.size(), L".png", out, ow, oh) && out.empty(),
          "a metafile dressed as a PNG, which GDI+ alone decodes, is refused before a decoder decodes it");
    std::vector<uint8_t> huge_png = png_bytes;
    // The first chunk after the signature is IHDR: width and height, four bytes each, big
    // endian, then a check sum over the type and the data. 20000 each is over the limit.
    if (huge_png.size() >= 33 && huge_png[12] == 'I' && huge_png[13] == 'H' && huge_png[14] == 'D' && huge_png[15] == 'R') {
        for (const int at : {16, 20}) {
            huge_png[at] = 0x00;
            huge_png[at + 1] = 0x00;
            huge_png[at + 2] = 0x4E;
            huge_png[at + 3] = 0x20;
        }
        const uint32_t crc = PngChunkCrc(huge_png.data() + 12, 17);
        for (int i = 0; i < 4; ++i) huge_png[29 + i] = static_cast<uint8_t>(crc >> (24 - 8 * i));
    }
    check(!IsImageHeaderSizeAccepted(huge_png.data(), huge_png.size()) &&
              !DecodeImageBytesToBGRA(huge_png.data(), huge_png.size(), L".png", out, ow, oh) && out.empty(),
          "a file that claims a picture over the limit is refused before it is decoded");
    // A GIF is measured by its canvas, not only by the frame a reader opens:
    // the picture is drawn on the canvas, and the frame is only a piece of it.
    // The canvas of the file is widened past the limit; the frame in it stays
    // the small one it was.
    std::vector<uint8_t> wide_gif = ReadFileBytes(f_gif);
    const bool gif_read = wide_gif.size() >= 10 && wide_gif[0] == 'G' && wide_gif[1] == 'I' && wide_gif[2] == 'F';
    if (gif_read) {
        const int canvas_w = kMaxImageDim + 1;
        wide_gif[6] = static_cast<uint8_t>(canvas_w & 0xFF);
        wide_gif[7] = static_cast<uint8_t>((canvas_w >> 8) & 0xFF);
    }
    check(gif_read && !IsImageHeaderSizeAccepted(wide_gif.data(), wide_gif.size()) &&
              !DecodeImageBytesToBGRA(wide_gif.data(), wide_gif.size(), L".gif", out, ow, oh) && out.empty(),
          "a GIF whose canvas is over the limit is refused before it is decoded");
    // A file with several pictures: each one is read on its own, and the first stays
    // what the editor opens. The second page of the TIFF is the first one, turned.
    const std::wstring f_two = scratch.add(L"privateshot_image_io_selftest_two_pages.tif");
    const std::vector<uint8_t> quad_turned = ReferenceTurn(quad, qw, qh, 6);
    const bool two_written = WriteTwoPageTiffForTest(quad.data(), quad_turned.data(), qw, qh, f_two);
    const std::vector<uint8_t> two_pages = two_written ? ReadFileBytes(f_two) : std::vector<uint8_t>();
    int frames = 0;
    check(ReadFrameCount(two_pages.data(), two_pages.size(), frames) && frames == 2,
          "a two-page TIFF counts as two pictures, read without decoding");
    check(ReadFrameCount(png_bytes.data(), png_bytes.size(), frames) && frames == 1 &&
              !ReadFrameCount(junk.data(), junk.size(), frames),
          "an ordinary picture counts as one; a file no reader knows has no count");
    check(DecodeImageBytesToBGRA(two_pages.data(), two_pages.size(), L".tif", out, ow, oh) && ow == qw && oh == qh && out == quad,
          "the first picture of a two-page TIFF is the one the editor opens");
    check(DecodeImageBytesToBGRA(two_pages.data(), two_pages.size(), L".tif", out, ow, oh, 1) &&
              ow == qw && oh == qh && out == quad_turned,
          "the second picture of a two-page TIFF decodes pixel exact");
    check(!DecodeImageBytesToBGRA(two_pages.data(), two_pages.size(), L".tif", out, ow, oh, 2) &&
              out.empty() && ow == 0 && oh == 0,
          "a picture the file does not carry is refused, output empty");

    // An animated GIF with two frames, written here as bytes: 8 x 8, two colours,
    // the first frame white and the second black.
    static const uint8_t kTwoFramesGif[] = {
    0x47, 0x49, 0x46, 0x38, 0x39, 0x61, 0x08, 0x00, 0x08, 0x00, 0xF0, 0x00, 0x00, 0xFF, 0xFF, 0xFF,
    0x00, 0x00, 0x00, 0x21, 0xF9, 0x04, 0x04, 0x0A, 0x00, 0x00, 0x00, 0x2C, 0x00, 0x00, 0x00, 0x00,
    0x08, 0x00, 0x08, 0x00, 0x00, 0x02, 0x2D, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x80, 0x02, 0x00, 0x21, 0xF9, 0x04, 0x04, 0x0A, 0x00, 0x00, 0x00, 0x2C, 0x00, 0x00,
    0x00, 0x00, 0x08, 0x00, 0x08, 0x00, 0x00, 0x02, 0x2D, 0x4C, 0x12, 0x11, 0x11, 0x11, 0x11, 0x42,
    0x08, 0x21, 0x84, 0x10, 0x42, 0x08, 0x21, 0x84, 0x10, 0x04, 0x41, 0x10, 0x04, 0x41, 0x10, 0x04,
    0x41, 0x10, 0x04, 0x41, 0x10, 0x04, 0x41, 0x10, 0x04, 0x41, 0x10, 0x04, 0x41, 0x10, 0x04, 0x41,
    0x10, 0x08, 0x04, 0x02, 0x81, 0x02, 0x00, 0x3B,
    };
    // Colour of the middle pixel as luminance; -1 when the picture has the wrong size.
    auto middle_grey = [&out, &ow, &oh]() -> int {
        if (ow != 8 || oh != 8 || out.size() != 8u * 8u * 4u) return -1;
        const uint8_t* p = out.data() + (4u * 8u + 4u) * 4u;
        return (p[0] + p[1] + p[2]) / 3;
    };
    check(ReadFrameCount(kTwoFramesGif, sizeof(kTwoFramesGif), frames) && frames == 2,
          "an animated GIF counts as two pictures");
    check(DecodeImageBytesToBGRA(kTwoFramesGif, sizeof(kTwoFramesGif), L".gif", out, ow, oh) && middle_grey() > 220,
          "the first frame of an animated GIF is white");
    check(DecodeImageBytesToBGRA(kTwoFramesGif, sizeof(kTwoFramesGif), L".gif", out, ow, oh, 1) && middle_grey() < 40,
          "the second frame of an animated GIF decodes, and is black");

    // The size in the header refuses a later picture over the limit as well, before
    // a decoder decodes it. The second page of the next two files claims 20000 x
    // 20000 pixels, then 2 x 2; its size is readable either way.
    const std::vector<uint8_t> huge_page_two = TwoPageTiffBytes(static_cast<uint16_t>(kMaxImageDim + 1), static_cast<uint16_t>(kMaxImageDim + 1));
    const std::vector<uint8_t> small_page_two = TwoPageTiffBytes(2, 2);
    check(ReadFrameSize(huge_page_two.data(), huge_page_two.size(), ow, oh, 1) && ow == kMaxImageDim + 1 && oh == kMaxImageDim + 1 &&
              ReadFrameCount(huge_page_two.data(), huge_page_two.size(), frames) && frames == 2 &&
              !IsImageHeaderSizeAccepted(huge_page_two.data(), huge_page_two.size(), 1) &&
              IsImageHeaderSizeAccepted(huge_page_two.data(), huge_page_two.size(), 0) &&
              !DecodeImageBytesToBGRA(huge_page_two.data(), huge_page_two.size(), L".tif", out, ow, oh, 1) && out.empty(),
          "a later picture that claims a size over the limit is refused before it is decoded");
    check(DecodeImageBytesToBGRA(small_page_two.data(), small_page_two.size(), L".tif", out, ow, oh, 1) &&
              ow == 2 && oh == 2 && out.size() == 2u * 2u * 4u,
          "a later picture within the limits decodes");

    err.clear();
    check(!DecodeImageFileToBGRA(L"does_not_exist.png", out, ow, oh, &err) && !err.empty(),
          "missing file rejected with a reason");
    err.clear();
    check(!DecodeImageFileToBGRA(tmp + L".exe", out, ow, oh, &err) &&
              err.find(L"nicht unterst\u00FCtzt") != std::wstring::npos,
          "unsupported file extension rejected before reading");
    const std::wstring f_empty = scratch.add(L"privateshot_image_io_selftest_empty.png");
    {
        std::ofstream empty_file(f_empty, std::ios::binary);
    }
    err.clear();
    check(!DecodeImageFileToBGRA(f_empty, out, ow, oh, &err) && out.empty() && !err.empty(),
          "empty file rejected with a reason");
    err.clear();
    check(!DecodeImageFileToBGRA(f_bmp, out, ow, oh, &err) || err.empty(),
          "successful decode reports no error text");

    // The dialog filter: every offered type and "all files".
    std::wstring segments;
    for (const wchar_t* seg = OpenImageFileFilter(); *seg; seg += wcslen(seg) + 1) {
        segments += seg;
        segments += L'\n';
    }
    bool filter_ok = !segments.empty();
    for (const wchar_t* ext : {L"*.png", L"*.jpg", L"*.jpeg", L"*.bmp", L"*.gif", L"*.tif", L"*.tiff", L"*.webp", L"*.*"}) {
        if (segments.find(ext) == std::wstring::npos) filter_ok = false;
    }
    if (segments.find(L"Alle Dateien") == std::wstring::npos) filter_ok = false;
    check(filter_ok, "open dialog filter names every supported type and \"Alle Dateien\"");

    std::cout << (fails == 0 ? "image_file_io self-test: all checks passed\n"
                             : "image_file_io self-test: FAILURES\n");
    return fails == 0 ? 0 : 1;
}

} // namespace imgio
} // namespace privateshot
