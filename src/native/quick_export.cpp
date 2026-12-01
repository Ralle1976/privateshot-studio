#include "quick_export.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>

namespace privateshot {
namespace v2 {
namespace {

bool Intersects(const Rect& a, const Rect& b) {
    return std::min(a.right(), b.right()) > std::max(a.x, b.x) &&
           std::min(a.bottom(), b.bottom()) > std::max(a.y, b.y);
}

std::string LowerAscii(const std::string& s) {
    std::string out = s;
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

bool LooksLikeAddressBarToken(const PS_Token& t) {
    if (t.w < 28 || t.h < 6) return false;
    const std::string low = LowerAscii(t.text);
    return low.find("://") != std::string::npos ||
           low.find("www.") != std::string::npos ||
           low.find(".de/") != std::string::npos ||
           low.find(".com/") != std::string::npos ||
           low.find(".net/") != std::string::npos ||
           low.find(".org/") != std::string::npos;
}

void MergeZones(std::vector<AutoMaskZone>& zones) {
    bool merged = true;
    while (merged) {
        merged = false;
        for (size_t i = 0; i < zones.size() && !merged; ++i) {
            for (size_t j = i + 1; j < zones.size(); ++j) {
                Rect grown = zones[i].rect;
                grown.x -= 4;
                grown.y -= 4;
                grown.w += 8;
                grown.h += 8;
                if (!Intersects(grown, zones[j].rect)) continue;
                Rect a = zones[i].rect;
                Rect b = zones[j].rect;
                Rect merged_rect;
                merged_rect.x = std::min(a.x, b.x);
                merged_rect.y = std::min(a.y, b.y);
                merged_rect.w = std::max(a.right(), b.right()) - merged_rect.x;
                merged_rect.h = std::max(a.bottom(), b.bottom()) - merged_rect.y;
                zones[i].rect = merged_rect;
                zones.erase(zones.begin() + static_cast<std::ptrdiff_t>(j));
                merged = true;
                break;
            }
        }
    }
}

std::wstring TwoDigits(int value) {
    wchar_t buf[8];
    swprintf_s(buf, L"%02d", value);
    return buf;
}

bool IsReservedDeviceStem(const std::wstring& upper) {
    static const wchar_t* kReserved[] = {
        L"CON", L"PRN", L"AUX", L"NUL",
        L"COM1", L"COM2", L"COM3", L"COM4", L"COM5", L"COM6", L"COM7", L"COM8", L"COM9",
        L"LPT1", L"LPT2", L"LPT3", L"LPT4", L"LPT5", L"LPT6", L"LPT7", L"LPT8", L"LPT9"
    };
    for (const wchar_t* r : kReserved) {
        if (upper == r) return true;
    }
    return false;
}

} // namespace

std::vector<AutoMaskZone> DetectAutoMaskZones(
    const std::vector<PS_Token>& tokens,
    int img_w,
    int img_h,
    const Rect* taskbar_in_image
) {
    std::vector<AutoMaskZone> zones;
    if (img_w <= 0 || img_h <= 0) return zones;

    if (taskbar_in_image && !taskbar_in_image->empty()) {
        Rect taskbar = *taskbar_in_image;
        Rect clipped;
        if (ClipRectToImage(taskbar, img_w, img_h, clipped)) {
            zones.push_back({clipped, L"Taskleiste"});
        }
    }

    // Address bar: URL-like text near the top of the capture (browser chrome is
    // the only place such a token sits that high). Only the top sixth of the
    // image is considered, so an URL in a document body is left to the PII
    // classifier.
    const int top_band = std::max(48, img_h / 6);
    for (const auto& t : tokens) {
        if (t.y + t.h > top_band) continue;
        if (!LooksLikeAddressBarToken(t)) continue;
        Rect r{t.x - 2, t.y - 2, t.w + 4, t.h + 4};
        Rect clipped;
        if (ClipRectToImage(r, img_w, img_h, clipped)) {
            zones.push_back({clipped, L"Adresszeile/URL"});
        }
    }

    MergeZones(zones);
    return zones;
}

std::wstring ExpandNamingPattern(const std::wstring& pattern, const PatternTime& now, int sequence) {
    std::wstring out;
    out.reserve(pattern.size() + 24);
    for (size_t i = 0; i < pattern.size(); ++i) {
        const wchar_t c = pattern[i];
        if (c != L'%' || i + 1 >= pattern.size()) {
            out.push_back(c);
            continue;
        }
        const wchar_t tok = pattern[++i];
        switch (tok) {
        case L'Y': out += std::to_wstring(now.year); break;
        case L'm': out += TwoDigits(now.month); break;
        case L'd': out += TwoDigits(now.day); break;
        case L'H': out += TwoDigits(now.hour); break;
        case L'M': out += TwoDigits(now.minute); break;
        case L'S': out += TwoDigits(now.second); break;
        case L'n': {
            std::wstring seq = std::to_wstring(std::max(1, sequence));
            while (seq.size() < 2) seq.insert(seq.begin(), L'0');
            out += seq;
            break;
        }
        case L'%': out.push_back(L'%'); break;
        default:
            // Unknown token: keep the literal so a typo is visible in the file name.
            out.push_back(L'%');
            out.push_back(tok);
            break;
        }
    }
    return out;
}

std::wstring SanitizeFileStem(const std::wstring& stem) {
    std::wstring out;
    out.reserve(stem.size());
    for (wchar_t c : stem) {
        if (c < 0x20 || c == L'<' || c == L'>' || c == L':' || c == L'"' || c == L'/' ||
            c == L'\\' || c == L'|' || c == L'?' || c == L'*') {
            out.push_back(L'_');
        } else {
            out.push_back(c);
        }
    }
    while (!out.empty() && (out.back() == L'.' || out.back() == L' ')) out.pop_back();
    size_t start = 0;
    while (start < out.size() && out[start] == L' ') ++start;
    out = out.substr(start);
    if (out.size() > 120) out.resize(120);
    if (out.empty()) out = L"screenshot";

    std::wstring upper = out;
    for (wchar_t& c : upper) {
        if (c >= L'a' && c <= L'z') c = static_cast<wchar_t>(c - L'a' + L'A');
    }
    if (IsReservedDeviceStem(upper)) out = L"_" + out;
    return out;
}

std::vector<uint8_t> BuildClipboardDib(const std::vector<uint8_t>& bgra, int w, int h) {
    if (w <= 0 || h <= 0) return {};
    const size_t stride = static_cast<size_t>(w) * 4;
    if (bgra.size() < stride * static_cast<size_t>(h)) return {};
    constexpr size_t kHeader = 40;
    const size_t image_bytes = stride * static_cast<size_t>(h);
    std::vector<uint8_t> dib(kHeader + image_bytes, 0);
    struct DibHeader {
        uint32_t biSize;
        int32_t biWidth;
        int32_t biHeight;
        uint16_t biPlanes;
        uint16_t biBitCount;
        uint32_t biCompression;
        uint32_t biSizeImage;
        int32_t biXPelsPerMeter;
        int32_t biYPelsPerMeter;
        uint32_t biClrUsed;
        uint32_t biClrImportant;
    };
    static_assert(sizeof(DibHeader) == kHeader, "CF_DIB header must be 40 bytes");
    DibHeader hdr{};
    hdr.biSize = static_cast<uint32_t>(kHeader);
    hdr.biWidth = w;
    hdr.biHeight = h; // positive = bottom-up, as CF_DIB expects
    hdr.biPlanes = 1;
    hdr.biBitCount = 32;
    hdr.biCompression = 0; // BI_RGB
    hdr.biSizeImage = static_cast<uint32_t>(image_bytes);
    std::memcpy(dib.data(), &hdr, sizeof(hdr));
    // CF_DIB is bottom-up: the last image row comes first.
    for (int row = 0; row < h; ++row) {
        const uint8_t* src = bgra.data() + static_cast<size_t>(h - 1 - row) * stride;
        uint8_t* dst = dib.data() + kHeader + static_cast<size_t>(row) * stride;
        std::memcpy(dst, src, stride);
    }
    return dib;
}

} // namespace v2
} // namespace privateshot
