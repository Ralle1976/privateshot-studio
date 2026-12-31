// The decoders of the app: GDI+ and Windows' own reader.
//
// Both hand out the same thing - tightly packed top-down BGRA, stride =
// width * 4, alpha = 255 - so a file the editor opens and a file the File
// Guard decodes look the same afterwards.
//
// The size in a file's header belongs here as well: the reader that opens a
// file knows its size while the frame is open, before a pixel is decoded.
// That size is what refuses a picture over the limits, so a decoder is never
// asked for a picture it would have to allocate first.
#ifndef PRIVATESHOT_IMAGE_DECODE_H
#define PRIVATESHOT_IMAGE_DECODE_H

#include <cstddef>
#include <cstdint>
#include <vector>

namespace privateshot {
namespace imgio {

// The size of the frame Windows' own reader opens, read without decoding a
// pixel. False when no reader on this Windows can open the file: then no size
// is known, and nothing about the file is trusted either.
bool ReadFrameSize(const uint8_t* data, size_t len, int& out_w, int& out_h);

// The size of the canvas a GIF describes: the logical screen descriptor in the
// file's first ten bytes. The frame a reader opens is only a piece of that
// canvas, and the picture is as large as the canvas. False when the file is
// not a GIF.
bool ReadGifCanvasSize(const uint8_t* data, size_t len, int& out_w, int& out_h);

// Decodes the bytes with GDI+. The picture is measured after the decode: the
// caller has read the size in the header already and refused it there.
bool DecodeImageViaGdiplus(
    const uint8_t* data,
    size_t len,
    std::vector<uint8_t>& out_bgra,
    int& out_w,
    int& out_h
);

// Decodes the bytes with Windows' own reader. The size of the frame refuses
// the picture before a pixel is copied.
bool DecodeImageViaWic(
    const uint8_t* data,
    size_t len,
    std::vector<uint8_t>& out_bgra,
    int& out_w,
    int& out_h
);

} // namespace imgio
} // namespace privateshot

#endif // PRIVATESHOT_IMAGE_DECODE_H
