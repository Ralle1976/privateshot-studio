// The decoders of the app: GDI+ and Windows' own reader.
//
// Both hand out the same thing - tightly packed top-down BGRA, stride =
// width * 4, alpha = 255 - so a file the editor opens and a file the File
// Guard decodes look the same afterwards.
//
// A file can carry more than one picture: a multi-page TIFF, an animated GIF
// or WebP. Windows' own reader counts them and opens each one by its number;
// the first is 0. GDI+ is asked for a file, never for one picture in it, so
// every picture after the first comes from Windows' own reader.
//
// The size in a file's header belongs here as well: the reader that opens a
// file knows the size of each picture while that frame is open, before a
// pixel is decoded. That size is what refuses a picture over the limits, so
// a decoder is never asked for a picture it would have to allocate first.
#ifndef PRIVATESHOT_IMAGE_DECODE_H
#define PRIVATESHOT_IMAGE_DECODE_H

#include <cstddef>
#include <cstdint>
#include <vector>

namespace privateshot {
namespace imgio {

// Starts GDI+ once for the process; every decoder of this unit does it on its own.
void EnsureGdiplusStarted();

// The number of pictures a file carries, read by Windows' own decoder
// without decoding a pixel. False when no reader on this Windows can open the
// file.
bool ReadFrameCount(const uint8_t* data, size_t len, int& out_frames);

// The size of picture number `frame` (the first is 0) as Windows' own reader
// sees it, read without decoding a pixel. False when no reader on this Windows
// can open the file, or when the file carries no such picture: then no size
// is known, and nothing about the picture is trusted either.
bool ReadFrameSize(const uint8_t* data, size_t len, int& out_w, int& out_h, int frame = 0);

// The size of the canvas a GIF describes: the logical screen descriptor in the
// file's first ten bytes. The frame a reader opens is only a piece of that
// canvas, and the picture is as large as the canvas. False when the file is
// not a GIF.
bool ReadGifCanvasSize(const uint8_t* data, size_t len, int& out_w, int& out_h);

// Decodes the bytes with GDI+: the first picture of the file. The picture is
// measured after the decode: the caller has read the size in the header
// already and refused it there.
bool DecodeImageViaGdiplus(
    const uint8_t* data,
    size_t len,
    std::vector<uint8_t>& out_bgra,
    int& out_w,
    int& out_h
);

// Decodes picture number `frame` (the first is 0) with Windows' own reader.
// The size of that picture refuses it before a pixel is copied.
bool DecodeImageViaWic(
    const uint8_t* data,
    size_t len,
    std::vector<uint8_t>& out_bgra,
    int& out_w,
    int& out_h,
    int frame = 0
);

} // namespace imgio
} // namespace privateshot

#endif // PRIVATESHOT_IMAGE_DECODE_H
