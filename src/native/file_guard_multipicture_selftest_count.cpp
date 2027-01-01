// The count itself, checked on files built in memory: every picture format,
// broken chains, noise and a block storm. A part of the file guard's self-test
// of block P (docs/SPEC_WALL_GUARD.md); the walks never decode a pixel.
#include "file_guard_multipicture_selftest_parts.h"
#include "image_decode_count.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace privateshot {
namespace guard {
namespace selftest {

uint32_t Crc32(const uint8_t* d, size_t n) {
    static uint32_t table[256];
    static bool once = false;
    if (!once) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[i] = c;
        }
        once = true;
    }
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; ++i) c = table[(c ^ d[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

void Put16(std::vector<uint8_t>& v, uint32_t x) {
    v.push_back(static_cast<uint8_t>(x & 0xFF));
    v.push_back(static_cast<uint8_t>((x >> 8) & 0xFF));
}

void Put32be(std::vector<uint8_t>& v, uint32_t x) {
    v.push_back(static_cast<uint8_t>((x >> 24) & 0xFF));
    v.push_back(static_cast<uint8_t>((x >> 16) & 0xFF));
    v.push_back(static_cast<uint8_t>((x >> 8) & 0xFF));
    v.push_back(static_cast<uint8_t>(x & 0xFF));
}

uint32_t Be32(const std::vector<uint8_t>& v, size_t at) {
    return (static_cast<uint32_t>(v[at]) << 24) | (static_cast<uint32_t>(v[at + 1]) << 16) |
           (static_cast<uint32_t>(v[at + 2]) << 8) | static_cast<uint32_t>(v[at + 3]);
}

void PutChunk(std::vector<uint8_t>& v, const char* type, const std::vector<uint8_t>& data) {
    Put32be(v, static_cast<uint32_t>(data.size()));
    const size_t at = v.size();
    v.insert(v.end(), type, type + 4);
    v.insert(v.end(), data.begin(), data.end());
    const uint32_t crc = Crc32(v.data() + at, v.size() - at);
    Put32be(v, crc);
}

std::vector<Chunk> SplitPng(const std::vector<uint8_t>& png) {
    std::vector<Chunk> chunks;
    size_t p = 8;
    while (p + 12 <= png.size()) {
        const uint32_t len = Be32(png, p);
        Chunk c;
        c.type.assign(reinterpret_cast<const char*>(png.data()) + p + 4, 4);
        c.data.assign(png.begin() + static_cast<std::ptrdiff_t>(p + 8),
                      png.begin() + static_cast<std::ptrdiff_t>(std::min<size_t>(png.size(), p + 8 + len)));
        chunks.push_back(c);
        p += 12 + len;
    }
    return chunks;
}

const uint8_t kPngSignature[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};

std::vector<uint8_t> AcTL(uint32_t frames) {
    std::vector<uint8_t> d;
    Put32be(d, frames);
    Put32be(d, 0);
    return d;
}

std::vector<uint8_t> FcTL(uint32_t seq, uint32_t w, uint32_t h) {
    std::vector<uint8_t> d;
    Put32be(d, seq);
    Put32be(d, w);
    Put32be(d, h);
    Put32be(d, 0);
    Put32be(d, 0);
    Put16(d, 1);
    Put16(d, 10);
    d.push_back(0);
    d.push_back(0);
    return d;
}

std::vector<uint8_t> FdAT(uint32_t seq, const std::vector<uint8_t>& frame) {
    std::vector<uint8_t> d;
    Put32be(d, seq);
    d.insert(d.end(), frame.begin(), frame.end());
    return d;
}

std::vector<uint8_t> AsAnimation(const std::vector<uint8_t>& still_png, uint32_t declared_frames) {
    std::vector<uint8_t> frame_data;
    uint32_t w = 0, h = 0;
    std::vector<uint8_t> out(kPngSignature, kPngSignature + 8);
    for (const Chunk& c : SplitPng(still_png)) {
        if (c.type == "IHDR") {
            w = Be32(c.data, 0);
            h = Be32(c.data, 4);
            PutChunk(out, "IHDR", c.data);
            PutChunk(out, "acTL", AcTL(declared_frames));
            PutChunk(out, "fcTL", FcTL(0, w, h));
        } else if (c.type == "IDAT") {
            frame_data.insert(frame_data.end(), c.data.begin(), c.data.end());
        } else if (c.type == "IEND") {
            PutChunk(out, "IDAT", frame_data);
            uint32_t seq = 1;
            for (uint32_t i = 1; i < declared_frames; ++i) {
                PutChunk(out, "fcTL", FcTL(seq++, w, h));
                PutChunk(out, "fdAT", FdAT(seq++, frame_data));
            }
            PutChunk(out, "IEND", {});
        } else {
            PutChunk(out, c.type.c_str(), c.data);
        }
    }
    return out;
}

std::vector<uint8_t> GifHeader() {
    return {'G', 'I', 'F', '8', '9', 'a', 1, 0, 1, 0, 0x80, 0, 0, 0, 0, 0, 255, 255, 255};
}

void GifImage(std::vector<uint8_t>& v) {
    // image descriptor over a 1x1 canvas, LZW minimum code size 2, one data block, terminator
    const uint8_t image[] = {0x2C, 0, 0, 0, 0, 1, 0, 1, 0, 0, 0x02, 0x02, 0x44, 0x01, 0x00};
    v.insert(v.end(), image, image + sizeof(image));
}

std::vector<uint8_t> TiffTwoPages() {
    std::vector<uint8_t> v = {'I', 'I', 42, 0, 8, 0, 0, 0};
    auto ifd = [&](uint32_t pixel_at, uint32_t next) {
        v.push_back(9);
        v.push_back(0);
        auto entry = [&](uint16_t tag, uint16_t type, uint32_t value) {
            Put16(v, tag);
            Put16(v, type);
            Put16(v, 1); // count
            Put16(v, 0);
            Put16(v, value & 0xFFFF);
            Put16(v, value >> 16);
        };
        entry(0x0100, 3, 1); // width
        entry(0x0101, 3, 1); // length
        entry(0x0102, 3, 8); // bits per sample
        entry(0x0103, 3, 1); // no compression
        entry(0x0106, 3, 1); // black is zero
        entry(0x0111, 4, pixel_at); // strip offset
        entry(0x0115, 3, 1); // samples per pixel
        entry(0x0116, 3, 1); // rows per strip
        entry(0x0117, 4, 1); // strip byte count
        Put16(v, next & 0xFFFF);
        Put16(v, next >> 16);
    };
    ifd(122, 123);
    v.push_back(0x7F);
    ifd(237, 0);
    v.push_back(0x80);
    return v;
}

std::vector<uint8_t> WebP(const std::vector<Chunk>& chunks) {
    std::vector<uint8_t> v = {'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'E', 'B', 'P'};
    for (const Chunk& c : chunks) {
        v.insert(v.end(), c.type.begin(), c.type.end());
        Put16(v, static_cast<uint32_t>(c.data.size()));
        Put16(v, 0);
        v.insert(v.end(), c.data.begin(), c.data.end());
        if (c.data.size() & 1) v.push_back(0);
    }
    const uint32_t riff_size = static_cast<uint32_t>(v.size() - 8);
    v[4] = riff_size & 0xFF;
    v[5] = (riff_size >> 8) & 0xFF;
    v[6] = (riff_size >> 16) & 0xFF;
    v[7] = (riff_size >> 24) & 0xFF;
    return v;
}

std::vector<uint8_t> Bytes(size_t n) { return std::vector<uint8_t>(n, 0); }

uint32_t NextRandom(uint32_t& seed) {
    seed = seed * 1664525u + 1013904223u;
    return seed >> 16;
}

long long MillisSince(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
}

int RunPictureCountTests() {
    int failures = 0;
    using pictures::Count;
    auto count = [](const std::vector<uint8_t>& bytes) { return pictures::CountPictures(bytes.data(), bytes.size()); };
    auto png_count = [&](std::vector<Chunk> chunks) {
        std::vector<uint8_t> v(kPngSignature, kPngSignature + 8);
        for (const Chunk& c : chunks) PutChunk(v, c.type.c_str(), c.data);
        return count(v).total;
    };
    auto webp_count = [&](std::vector<Chunk> chunks) { return count(WebP(chunks)).total; };

    std::vector<uint8_t> gif = GifHeader();
    for (int i = 0; i < 3; ++i) GifImage(gif);
    gif.push_back(0x3B);
    const Count gif_three = count(gif);
    std::printf("[INFO] P readings gif: own %d, GDI+ %d, WIC %d\n", gif_three.own_walk, gif_three.gdiplus, gif_three.wic);
    Check(gif_three.is_image && gif_three.own_walk == 3, "walk gif: three pictures are three", failures);
    Check(gif_three.total == 3, "pictures gif: three pictures, three readings, the largest stands", failures);

    std::vector<uint8_t> gif_loop = GifHeader();
    const uint8_t netscape[] = {0x21, 0xFF, 0x0B, 'N', 'E', 'T', 'S', 'C', 'A', 'P', 'E', '2', '.', '0', 0x03, 0x01, 0x00, 0x00, 0x00};
    gif_loop.insert(gif_loop.end(), netscape, netscape + sizeof(netscape));
    GifImage(gif_loop);
    gif_loop.push_back(0x3B);
    Check(count(gif_loop).total == 1, "pictures gif: an endless loop with one picture is one picture", failures);

    std::vector<uint8_t> gif_trash = gif;
    gif_trash.insert(gif_trash.end(), {0x21, 0xFE, 0xFF, 'M', 0x00, 0x2C, 0x3B, 0x3B, 0xFF, 0xFF});
    Check(count(gif_trash).total == 3, "pictures gif: three pictures stay three with trash hung on", failures);

    std::vector<uint8_t> gif_cut = gif;
    gif_cut.pop_back();
    const Count gif_no_end = count(gif_cut);
    Check(gif_no_end.is_image && gif_no_end.total == 0, "pictures gif: without its trailer the number is not determinable", failures);

    const std::vector<uint8_t> tiff = TiffTwoPages();
    const Count tiff_two = count(tiff);
    std::printf("[INFO] P readings tiff: own %d, GDI+ %d, WIC %d\n", tiff_two.own_walk, tiff_two.gdiplus, tiff_two.wic);
    Check(tiff_two.own_walk == 2 && tiff_two.total == 2, "pictures tiff: two directories are two pictures", failures);
    std::vector<uint8_t> tiff_broken = tiff;
    tiff_broken[4] = 0xFF; // the first directory now sits past the file
    Check(pictures::CountByWalk(tiff_broken.data(), tiff_broken.size()) == 0, "walk tiff: a link past the file gives no number", failures);
    std::vector<uint8_t> tiff_loop = tiff;
    tiff_loop[123 + 2 + 9 * 12] = 8; // the second directory points back to the first
    Check(pictures::CountByWalk(tiff_loop.data(), tiff_loop.size()) == 0, "walk tiff: a chain that turns back gives no number", failures);
    // The first directory alone, its link to the next set to nil: a file with one picture stays an ordinary file.
    std::vector<uint8_t> tiff_one(tiff.begin(), tiff.begin() + 123);
    tiff_one[8 + 2 + 9 * 12] = 0;
    const Count tiff_single = count(tiff_one);
    Check(tiff_single.IsSingle() && tiff_single.total == 1, "pictures tiff: one directory is one ordinary picture", failures);

    // PNG: a 1x1 picture as data; the walks never decode it.
    std::vector<uint8_t> ihdr;
    Put32be(ihdr, 1);
    Put32be(ihdr, 1);
    ihdr.push_back(8);
    ihdr.push_back(6);
    ihdr.push_back(0);
    ihdr.push_back(0);
    ihdr.push_back(0);
    const std::vector<uint8_t> idat = {0x78, 0x9C, 0x63, 0x60, 0x00, 0x00, 0x00, 0x06, 0x00, 0x02};
    Check(png_count({{"IHDR", ihdr}, {"IDAT", idat}, {"IEND", {}}}) == 1, "pictures png: a still picture is one", failures);
    Check(png_count({{"IHDR", ihdr}, {"acTL", AcTL(3)}, {"fcTL", FcTL(0, 1, 1)}, {"IDAT", idat}, {"fcTL", FcTL(1, 1, 1)},
                     {"fdAT", FdAT(2, idat)}, {"fcTL", FcTL(3, 1, 1)}, {"fdAT", FdAT(4, idat)}, {"IEND", {}}}) == 3,
          "pictures png: count block 3 and three control blocks are three", failures);
    Check(png_count({{"IHDR", ihdr}, {"acTL", AcTL(2)}, {"IDAT", idat}, {"fcTL", FcTL(0, 1, 1)}, {"fdAT", FdAT(1, idat)},
                     {"fcTL", FcTL(2, 1, 1)}, {"fdAT", FdAT(3, idat)}, {"IEND", {}}}) == 3,
          "pictures png: control blocks behind the picture data make it a picture of its own", failures);
    Check(png_count({{"IHDR", ihdr}, {"fcTL", FcTL(0, 1, 1)}, {"fcTL", FcTL(1, 1, 1)}, {"IDAT", idat}, {"IEND", {}}}) == 2,
          "pictures png: control blocks without a count block are counted too", failures);
    Check(png_count({{"IHDR", ihdr}, {"acTL", AcTL(0)}, {"fcTL", FcTL(0, 1, 1)}, {"IDAT", idat}, {"IEND", {}}}) == 0,
          "pictures png: a count of zero is not determinable", failures);
    Check(png_count({{"IHDR", ihdr}, {"acTL", AcTL(5)}, {"fcTL", FcTL(0, 1, 1)}, {"IDAT", idat}, {"IEND", {}}}) == 0,
          "pictures png: a count over its control blocks is not determinable", failures);
    Check(png_count({{"IHDR", ihdr}, {"IDAT", idat}}) == 0, "pictures png: without its end block the number is not determinable", failures);
    // The chain is read by its lengths, not searched: block letters inside the picture data count nothing.
    std::vector<uint8_t> idat_letters = {'f', 'c', 'T', 'L', 0, 0, 0, 0, 'a', 'c', 'T', 'L'};
    idat_letters.insert(idat_letters.end(), idat.begin(), idat.end());
    Check(png_count({{"IHDR", ihdr}, {"IDAT", idat_letters}, {"IEND", {}}}) == 1,
          "pictures png: block letters inside the picture data count nothing", failures);
    Check(png_count({{"IHDR", ihdr}, {"acTL", AcTL(1)}, {"fcTL", FcTL(0, 1, 1)}, {"IDAT", idat}, {"fcTL", FcTL(1, 1, 1)},
                     {"fdAT", FdAT(2, idat)}, {"IEND", {}}}) == 2,
          "pictures png: a count of one under two control blocks does not hide the second picture", failures);
    Check(png_count({{"IHDR", ihdr}, {"acTL", AcTL(4294967295u)}, {"fcTL", FcTL(0, 1, 1)}, {"fcTL", FcTL(1, 1, 1)}, {"IDAT", idat},
                     {"IEND", {}}}) == 0,
          "pictures png: a count of four billion over two control blocks gives no number", failures);
    std::vector<uint8_t> png_long(kPngSignature, kPngSignature + 8);
    PutChunk(png_long, "IHDR", ihdr);
    Put32be(png_long, 100000); // a length far over the file
    png_long.insert(png_long.end(), {'I', 'D', 'A', 'T'});
    Check(count(png_long).total == 0, "pictures png: a length over the end of the file gives no number", failures);

    Check(webp_count({{"VP8X", Bytes(10)}, {"ANIM", Bytes(6)}, {"ANMF", Bytes(16)}, {"ANMF", Bytes(16)}, {"ANMF", Bytes(16)}}) == 3,
          "pictures webp: with a motion block one per picture block", failures);
    Check(webp_count({{"VP8X", Bytes(10)}, {"VP8 ", Bytes(10)}}) == 1, "pictures webp: without a motion block one picture", failures);
    Check(webp_count({{"VP8X", Bytes(10)}, {"ANMF", Bytes(16)}, {"ANMF", Bytes(16)}}) == 2,
          "pictures webp: picture blocks are counted without a motion block too", failures);
    Check(webp_count({{"VP8X", Bytes(10)}, {"ANIM", Bytes(6)}}) == 0, "pictures webp: motion without a picture is not determinable", failures);
    std::vector<uint8_t> webp_off = WebP({{"VP8X", Bytes(10)}, {"ANIM", Bytes(6)}, {"ANMF", Bytes(16)}});
    webp_off.push_back(0);
    Check(count(webp_off).total == 0, "pictures webp: a size that does not end where the file ends gives no number", failures);
    std::vector<uint8_t> webp_long = WebP({{"VP8X", Bytes(10)}, {"ANIM", Bytes(6)}});
    webp_long[34] = 0xFF; // the length of the second chunk, far over the file
    webp_long[35] = 0xFF;
    webp_long[36] = 0xFF;
    webp_long[37] = 0x7F;
    Check(count(webp_long).total == 0, "pictures webp: a block length over the end of the file gives no number", failures);

    const std::vector<uint8_t> jpeg = {0xFF, 0xD8, 0xFF, 0xE0, 0, 16, 'J', 'F', 'I', 'F', 0, 1, 1, 0, 0, 1};
    const std::vector<uint8_t> bmp = {'B', 'M', 0, 0, 0, 0, 0, 0, 0, 0, 0x36, 0, 0, 0, 0, 0};
    const std::vector<uint8_t> text = {'H', 'e', 'l', 'l', 'o', ' ', 'w', 'o', 'r', 'l', 'd', '!'};
    Check(count(jpeg).total == 1 && count(bmp).total == 1, "pictures jpeg and bmp: one picture each", failures);
    Check(!count(text).is_image, "pictures: text is no picture file", failures);

    // Broken files: a valid signature over noise, many sizes, never a hang.
    const std::vector<std::vector<uint8_t>> signatures = {
        GifHeader(), {'I', 'I', 42, 0, 8, 0, 0, 0}, std::vector<uint8_t>(kPngSignature, kPngSignature + 8),
        {'R', 'I', 'F', 'F', 0xFF, 0xFF, 0xFF, 0x7F, 'W', 'E', 'B', 'P'}};
    const auto noise_t0 = std::chrono::steady_clock::now();
    int noise_files = 0;
    for (const auto& sig : signatures) {
        for (uint32_t seed = 1; seed <= 24; ++seed) {
            uint32_t rng = seed;
            std::vector<uint8_t> noise = sig;
            const size_t n = 64 + (seed * 4093u) % 200000u;
            for (size_t i = 0; i < n; ++i) noise.push_back(static_cast<uint8_t>(NextRandom(rng)));
            (void)count(noise);
            ++noise_files;
        }
    }
    std::printf("[INFO] P noise: %d files in %lld ms\n", noise_files, MillisSince(noise_t0));
    Check(MillisSince(noise_t0) < 2000, "counter robust: 96 files of noise counted in under two seconds", failures);

    // A block storm: 8 MB of comment extensions (a label, one full block, a terminator) around one picture.
    std::vector<uint8_t> storm = GifHeader();
    const int blocks = 8 * 1024 * 1024 / 259;
    storm.reserve(storm.size() + static_cast<size_t>(blocks) * 259 + 16);
    for (int i = 0; i < blocks; ++i) {
        storm.insert(storm.end(), {0x21, 0xFE, 0xFF});
        storm.insert(storm.end(), 255, 'x');
        storm.push_back(0);
    }
    GifImage(storm);
    storm.push_back(0x3B);
    const auto storm_t0 = std::chrono::steady_clock::now();
    const int storm_count = count(storm).total;
    std::printf("[INFO] P storm: %d pictures in %lld ms\n", storm_count, MillisSince(storm_t0));
    Check(storm_count == 1 && MillisSince(storm_t0) < 2000, "counter robust: an 8 MB block storm counts one picture in under two seconds", failures);
    return failures;
}

} // namespace selftest
} // namespace guard
} // namespace privateshot
