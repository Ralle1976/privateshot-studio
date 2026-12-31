// Image decoding for the editor and the File Guard: one decoder for the whole app.
//
// The File Guard decodes images from bytes it already holds (PDF pages, mail
// attachments); the editor decodes a file the user picked. Both go through
// the same GDI+/WIC path, so an image the guard can read is an image the editor
// can open. Output is the app's canonical format: tightly packed top-down BGRA,
// stride = width * 4, alpha = 255 (transparent pixels are composited over white).
//
// The decoders themselves live in image_decode.cpp; this file is the way into
// them: the file, its extension, its size and the size in its header.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "image_file_io.h"
#include "image_decode.h"
#include "privateshot_inference.h"

#include <fstream>
#include <string>
#include <vector>

namespace privateshot {
namespace imgio {

namespace {

std::wstring LowerExtension(const std::wstring& path_or_ext) {
    size_t dot = path_or_ext.find_last_of(L'.');
    size_t slash = path_or_ext.find_last_of(L"\\/");
    if (dot == std::wstring::npos || (slash != std::wstring::npos && dot < slash)) return L"";
    std::wstring ext = path_or_ext.substr(dot);
    for (wchar_t& c : ext) {
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    }
    return ext;
}

void SetError(std::wstring* out_err, const wchar_t* text) {
    if (out_err) *out_err = text;
}

} // namespace

bool IsImageSizeAccepted(int w, int h) {
    if (w <= 0 || h <= 0) return false;
    if (w > kMaxImageDim || h > kMaxImageDim) return false;
    return static_cast<uint64_t>(w) * static_cast<uint64_t>(h) <= kMaxImagePixels;
}

bool IsImageFileSizeAccepted(uint64_t bytes) {
    return bytes > 0 && bytes <= kMaxImageFileBytes;
}

bool IsImageHeaderSizeAccepted(const uint8_t* data, size_t len, int frame) {
    // The size in the file's header, read without decoding a pixel: the frame
    // Windows' own reader opens for picture number `frame` and, for a GIF, the
    // canvas the picture is drawn on - the frame is only a piece of that canvas.
    //
    // A file no reader can open is refused as well. GDI+ takes every format it
    // knows without asking, and it lays out the whole picture as soon as it is
    // asked for one: a file that carries no readable size may carry a picture
    // as big as the memory of the machine.
    int w = 0, h = 0;
    if (!ReadFrameSize(data, len, w, h, frame)) return false;
    if (!IsImageSizeAccepted(w, h)) return false;
    int canvas_w = 0, canvas_h = 0;
    if (ReadGifCanvasSize(data, len, canvas_w, canvas_h) && !IsImageSizeAccepted(canvas_w, canvas_h)) return false;
    return true;
}

bool IsSupportedImageExtension(const std::wstring& path_or_ext) {
    const std::wstring ext = LowerExtension(path_or_ext);
    static const wchar_t* const kExts[] = {
        L".png", L".jpg", L".jpeg", L".bmp", L".gif", L".tif", L".tiff", L".webp"
    };
    for (const wchar_t* known : kExts) {
        if (ext == known) return true;
    }
    return false;
}

const wchar_t* OpenImageFileFilter() {
    return L"Bilder (*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff;*.webp)\0"
           L"*.png;*.jpg;*.jpeg;*.bmp;*.gif;*.tif;*.tiff;*.webp\0"
           L"PNG (*.png)\0*.png\0"
           L"JPEG (*.jpg;*.jpeg)\0*.jpg;*.jpeg\0"
           L"Alle Dateien (*.*)\0*.*\0\0";
}

bool DecodeImageBytesToBGRA(
    const uint8_t* data,
    size_t len,
    const std::wstring& ext_hint,
    std::vector<uint8_t>& out_bgra,
    int& out_w,
    int& out_h,
    int frame
) {
    out_bgra.clear();
    out_w = 0;
    out_h = 0;
    if (frame < 0 || !data || len == 0 || len > 0x7FFFFFFFu) return false;

    // The size in the file's header refuses the picture before a decoder
    // decodes it. A file whose header no reader can read is refused here as
    // well: it would reach GDI+ unchecked, and GDI+ allocates the whole picture
    // as soon as it is asked for one.
    if (!IsImageHeaderSizeAccepted(data, len, frame)) return false;

    // GDI+ knows every format of the app but WebP; Windows' own reader takes
    // the rest and is the second way in. It is the only way to a picture after
    // the first: GDI+ is asked for a file, never for one picture in it.
    if (frame == 0 && ext_hint != L".webp" && DecodeImageViaGdiplus(data, len, out_bgra, out_w, out_h)) return true;
    return DecodeImageViaWic(data, len, out_bgra, out_w, out_h, frame);
}

bool DecodeImageFileToBGRA(
    const std::wstring& path,
    std::vector<uint8_t>& out_bgra,
    int& out_w,
    int& out_h,
    std::wstring* out_err
) {
    out_bgra.clear();
    out_w = 0;
    out_h = 0;
    if (path.empty()) {
        SetError(out_err, L"Kein Dateiname übergeben.");
        return false;
    }
    if (!IsSupportedImageExtension(path)) {
        SetError(out_err, L"Dateityp wird nicht unterstützt (erwartet: PNG, JPEG, BMP, GIF, TIFF oder WebP).");
        return false;
    }

    std::ifstream probe(path, std::ios::binary | std::ios::ate);
    if (!probe) {
        SetError(out_err, L"Datei konnte nicht geöffnet werden.");
        return false;
    }
    const std::streamoff size = probe.tellg();
    if (size <= 0 || !IsImageFileSizeAccepted(static_cast<uint64_t>(size))) {
        SetError(out_err, L"Datei ist leer oder zu groß (maximal 96 MB).");
        return false;
    }
    probe.seekg(0, std::ios::beg);
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    if (!probe.read(reinterpret_cast<char*>(bytes.data()), size)) {
        InferenceEngine::SecureZeroAndVerify(bytes);
        SetError(out_err, L"Datei konnte nicht gelesen werden.");
        return false;
    }
    probe.close();

    const std::wstring ext = LowerExtension(path);
    const bool ok = DecodeImageBytesToBGRA(bytes.data(), bytes.size(), ext, out_bgra, out_w, out_h);
    InferenceEngine::SecureZeroAndVerify(bytes);
    if (!ok) {
        InferenceEngine::SecureZeroAndVerify(out_bgra);
        out_bgra.clear();
        // WebP is read by an optional part of Windows. Where it is missing, a
        // good file fails the way a broken one does: the file is not to blame
        // alone.
        SetError(out_err, ext == L".webp"
                              ? L"WebP konnte nicht dekodiert werden (beschädigte Datei, oder dieses Windows hat keinen WebP-Decoder)."
                              : L"Bild konnte nicht dekodiert werden (beschädigte oder unbekannte Bilddatei).");
        return false;
    }
    return true;
}

} // namespace imgio
} // namespace privateshot
