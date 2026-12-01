#pragma once

// Quick-save naming and the 1-click auto mask.
//
// Pure helpers only: no Win32, no GDI+. The clipboard and PNG encoders that need
// those live in v2_ui.cpp.

#include <cstdint>
#include <string>
#include <vector>

#include "monitor_geometry.h"
#include "privateshot_inference.h"

namespace privateshot {
namespace v2 {

struct AutoMaskZone {
    Rect rect;
    const wchar_t* reason; // shown in the toast / sidebar
};

// Wall-clock fields for the naming pattern (kept independent of SYSTEMTIME so
// this module stays free of windows.h).
struct PatternTime {
    int year = 2026;
    int month = 1;
    int day = 1;
    int hour = 0;
    int minute = 0;
    int second = 0;
};

// 1-click masks for zones that are sensitive but carry no PII token:
//  - the Windows taskbar rectangle mapped into the image (when it intersects),
//  - URL/address-bar-like tokens in the top band of the capture.
// Taskbar may be nullptr. The result is deterministic and merged.
std::vector<AutoMaskZone> DetectAutoMaskZones(
    const std::vector<PS_Token>& tokens,
    int img_w,
    int img_h,
    const Rect* taskbar_in_image
);

// Expands the configured naming pattern for a fixed timestamp.
// Tokens: %Y %m %d %H %M %S %n (sequence, at least two digits), %% literal.
std::wstring ExpandNamingPattern(const std::wstring& pattern, const PatternTime& now, int sequence);

// Replaces characters Windows forbids in a file name, trims dots/spaces, avoids
// reserved device names and caps the length. Never returns an empty stem.
std::wstring SanitizeFileStem(const std::wstring& stem);

// Serialises a BGRA buffer as CF_DIB (BITMAPINFOHEADER, bottom-up rows).
// Returns an empty vector for invalid dimensions.
std::vector<uint8_t> BuildClipboardDib(const std::vector<uint8_t>& bgra, int w, int h);

} // namespace v2
} // namespace privateshot
