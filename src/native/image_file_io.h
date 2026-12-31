// Image decoding for the editor and the File Guard: one decoder for the whole app.
//
// The File Guard decodes images from bytes it already holds (PDF pages, mail
// attachments); the editor decodes a file the user picked. Both go through the
// same GDI+/WIC path, so an image the guard can read is an image the editor can
// open. Output is the app's canonical format: tightly packed top-down BGRA,
// stride = width * 4, alpha = 255 (transparent pixels are composited over white).
#ifndef PRIVATESHOT_IMAGE_FILE_IO_H
#define PRIVATESHOT_IMAGE_FILE_IO_H

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace privateshot {
namespace imgio {

// Largest image any decoder accepts. Above this the editor would spend its
// whole budget on one file, so the request is refused instead.
constexpr int kMaxImageDim = 12000;
constexpr uint64_t kMaxImagePixels = 64000000ULL;
// Largest file read into RAM before decoding.
constexpr uint64_t kMaxImageFileBytes = 96ULL * 1024ULL * 1024ULL;

// True for an extension the decoders handle (`.png`, `.jpg`, ...). Accepts a
// full path or a bare extension; the comparison is case-insensitive.
bool IsSupportedImageExtension(const std::wstring& path_or_ext);

// The two guards behind the constants above, exposed so they can be tested
// without producing a 96 MB file.
bool IsImageSizeAccepted(int w, int h);
bool IsImageFileSizeAccepted(uint64_t bytes);

// The size as it stands in the file's header, read by Windows' own decoder
// without decoding a pixel: the size of picture number `frame` (the first is
// 0) and, for a GIF, of the canvas that picture is drawn on. False when that
// size is over the limits and when no reader can read a size at all: a file
// no reader knows is refused before a decoder lays it out in memory.
bool IsImageHeaderSizeAccepted(const uint8_t* data, size_t len, int frame = 0);

// NUL-terminated filter for GetOpenFileNameW ("PNG\0*.png\0...\0\0").
const wchar_t* OpenImageFileFilter();

// Decodes image bytes that are already in memory. The size in the file's
// header refuses a picture over the limits before a decoder decodes it.
// `ext_hint` selects the front-end (`.webp` skips GDI+ and is read by
// Windows' own reader). `frame` is the picture to decode, counting from 0: a
// multi-page TIFF or an animated GIF is read picture by picture. On failure
// the output buffer is empty and zeroed.
bool DecodeImageBytesToBGRA(
    const uint8_t* data,
    size_t len,
    const std::wstring& ext_hint,
    std::vector<uint8_t>& out_bgra,
    int& out_w,
    int& out_h,
    int frame = 0
);

// Reads and decodes an image file: its first picture. `out_err` (optional)
// receives a user-facing reason that never contains the path.
bool DecodeImageFileToBGRA(
    const std::wstring& path,
    std::vector<uint8_t>& out_bgra,
    int& out_w,
    int& out_h,
    std::wstring* out_err = nullptr
);

// Native self-test (lives in image_file_io_selftest.cpp): every format, pixel
// exactness, alpha, EXIF orientation and every rejection path. Returns 0 when
// all checks pass.
int RunImageFileIoSelfTest();

// The WebP part of it, in image_file_io_selftest_webp.cpp: the one format that
// depends on an optional part of Windows. Prints its own lines; returns the
// number of failed checks.
int RunWebpChecks();

// Writes two opaque BGRA pictures of one size as the two pages of a TIFF. A
// fixture for the self-tests of the decoder and of the File Guard, nothing the
// app uses.
bool WriteTwoPageTiffForTest(
    const uint8_t* page1,
    const uint8_t* page2,
    int w,
    int h,
    const std::wstring& path
);

} // namespace imgio
} // namespace privateshot

#endif // PRIVATESHOT_IMAGE_FILE_IO_H
