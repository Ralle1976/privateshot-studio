// EXIF orientation for opened images: a phone photo must stand upright.
//
// Neither GDI+ nor WIC applies the orientation tag while decoding; both hand
// out the stored pixels. This module reads the tag from a decoded frame and
// turns a top-down BGRA buffer into what the camera meant to show.
#ifndef PRIVATESHOT_IMAGE_ORIENTATION_H
#define PRIVATESHOT_IMAGE_ORIENTATION_H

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
#include <wincodec.h>

#include <vector>

namespace privateshot {
namespace imgio {

// Value of the EXIF orientation tag (1 = upright, 2..8 = mirrored/rotated).
// Missing, unreadable or out-of-range tags are reported as 1.
int ReadExifOrientation(Gdiplus::Bitmap* bitmap);
int ReadExifOrientation(IWICBitmapFrameDecode* frame);

// Applies an orientation value to a top-down BGRA buffer (stride = w * 4) by
// building the turned copy and zeroing the original. Width and height are
// swapped for 5..8. Values outside 2..8 leave the buffer untouched.
void OrientBgra(std::vector<uint8_t>& bgra, int& w, int& h, int orientation);

} // namespace imgio
} // namespace privateshot

#endif // PRIVATESHOT_IMAGE_ORIENTATION_H
