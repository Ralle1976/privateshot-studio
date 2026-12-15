#include "redaction_ops_style.h"

#include <algorithm>
#include <cctype>
#include <string>

namespace privateshot {
namespace v2 {

const char* StyleToken(RedactionStyle style) {
    switch (style) {
    case RedactionStyle::Pixelate: return "PIXELATE";
    case RedactionStyle::Blur: return "BLUR";
    case RedactionStyle::SmartFill: return "smartfill";
    case RedactionStyle::Blackout:
    default: return "BLACKOUT";
    }
}

RedactionStyle StyleFromToken(const std::string& token) {
    const std::string low = LowerAscii(token);
    if (low == "pixelate") return RedactionStyle::Pixelate;
    if (low == "blur") return RedactionStyle::Blur;
    if (low == "smartfill") return RedactionStyle::SmartFill;
    return RedactionStyle::Blackout;
}

RedactionStyle StyleFromRegion(const PS_Region& region) {
    return StyleFromToken(region.redaction_style);
}

std::string LowerAscii(const std::string& s) {
    std::string out = s;
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

bool IsManualBox(const PS_Region& r) {
    return r.data_type == "MANUAL_REDACTION" || r.data_type == "LEARNED_MANUAL_BOX";
}

} // namespace v2
} // namespace privateshot