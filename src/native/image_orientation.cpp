#include "image_orientation.h"

#include "privateshot_inference.h"

#include <cstring>

namespace privateshot {
namespace imgio {

namespace {

// The tag is a SHORT in almost every file; some writers store it as LONG.
int OrientationFromRaw(WORD type, DWORD length, const BYTE* value) {
    unsigned v = 0;
    if (!value) return 1;
    if (type == PropertyTagTypeShort && length >= 2) {
        v = static_cast<unsigned>(value[0]) | (static_cast<unsigned>(value[1]) << 8);
    } else if (type == PropertyTagTypeLong && length >= 4) {
        std::memcpy(&v, value, 4);
    } else {
        return 1;
    }
    return (v >= 1 && v <= 8) ? static_cast<int>(v) : 1;
}

int OrientationFromVariant(const PROPVARIANT& var) {
    unsigned v = 0;
    if (var.vt == VT_UI2 || var.vt == VT_I2) {
        v = static_cast<unsigned>(var.uiVal);
    } else if (var.vt == VT_UI4 || var.vt == VT_I4 || var.vt == VT_UINT || var.vt == VT_INT) {
        v = static_cast<unsigned>(var.ulVal);
    } else {
        return 1;
    }
    return (v >= 1 && v <= 8) ? static_cast<int>(v) : 1;
}

} // namespace

int ReadExifOrientation(Gdiplus::Bitmap* bitmap) {
    if (!bitmap) return 1;
    // Zero when the image has no orientation tag.
    const UINT size = bitmap->GetPropertyItemSize(PropertyTagOrientation);
    if (size < sizeof(Gdiplus::PropertyItem)) {
        return 1;
    }
    std::vector<BYTE> buf(size);
    auto* item = reinterpret_cast<Gdiplus::PropertyItem*>(buf.data());
    if (bitmap->GetPropertyItem(PropertyTagOrientation, size, item) != Gdiplus::Ok) {
        return 1;
    }
    return OrientationFromRaw(item->type, item->length, static_cast<const BYTE*>(item->value));
}

int ReadExifOrientation(IWICBitmapFrameDecode* frame) {
    if (!frame) return 1;
    IWICMetadataQueryReader* reader = nullptr;
    if (FAILED(frame->GetMetadataQueryReader(&reader)) || !reader) return 1;

    // Container-specific prefixes: JPEG/TIFF keep EXIF in APP1, WebP in its own chunk.
    static const wchar_t* const kPaths[] = {
        L"/app1/ifd/exif/{ushort=274}",
        L"/ifd/exif/{ushort=274}",
        L"/appexif/ifd/exif/{ushort=274}",
    };
    int result = 1;
    for (const wchar_t* path : kPaths) {
        PROPVARIANT var;
        PropVariantInit(&var);
        if (SUCCEEDED(reader->GetMetadataByName(path, &var))) {
            const int value = OrientationFromVariant(var);
            if (value != 1) result = value;
        }
        PropVariantClear(&var);
        if (result != 1) break;
    }
    reader->Release();
    return result;
}

void OrientBgra(std::vector<uint8_t>& bgra, int& w, int& h, int orientation) {
    if (orientation < 2 || orientation > 8) return;
    const int sw = w, sh = h;
    const size_t need = static_cast<size_t>(sw) * static_cast<size_t>(sh) * 4u;
    if (sw <= 0 || sh <= 0 || bgra.size() < need) return;

    const bool swap_sides = (orientation >= 5);
    const int dw = swap_sides ? sh : sw;
    const int dh = swap_sides ? sw : sh;
    std::vector<uint8_t> turned(static_cast<size_t>(dw) * static_cast<size_t>(dh) * 4u);

    for (int y = 0; y < sh; ++y) {
        const uint8_t* srow = bgra.data() + static_cast<size_t>(y) * static_cast<size_t>(sw) * 4u;
        for (int x = 0; x < sw; ++x) {
            int dx = 0, dy = 0;
            switch (orientation) {
                case 2: dx = sw - 1 - x; dy = y; break;            // mirror horizontally
                case 3: dx = sw - 1 - x; dy = sh - 1 - y; break;   // rotate 180
                case 4: dx = x; dy = sh - 1 - y; break;            // mirror vertically
                case 5: dx = y; dy = x; break;                     // transpose
                case 6: dx = sh - 1 - y; dy = x; break;            // rotate 90 clockwise
                case 7: dx = sh - 1 - y; dy = sw - 1 - x; break;   // transverse
                default: dx = y; dy = sw - 1 - x; break;           // 8: rotate 270 clockwise
            }
            uint8_t* d = turned.data() + (static_cast<size_t>(dy) * static_cast<size_t>(dw) +
                                          static_cast<size_t>(dx)) * 4u;
            d[0] = srow[x * 4 + 0];
            d[1] = srow[x * 4 + 1];
            d[2] = srow[x * 4 + 2];
            d[3] = srow[x * 4 + 3];
        }
    }

    InferenceEngine::SecureZeroAndVerify(bgra);
    bgra = std::move(turned);
    w = dw;
    h = dh;
}

} // namespace imgio
} // namespace privateshot
