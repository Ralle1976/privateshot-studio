#pragma once

// Common type definitions for redaction modules.
// This header is included by all module headers to avoid circular dependencies.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace privateshot {
namespace v2 {

// Visual style burned into the exported image. Blackout is the privacy default;
// pixelate, blur, and smartfill are opt-in 1-click tools of the Pro/Studio workflow.
enum class RedactionStyle { Blackout = 0, Pixelate = 1, Blur = 2, SmartFill = 3 };

struct Box {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
    RedactionStyle style = RedactionStyle::Blackout;
    int strength = 0;       // 0 = default for the style
    uint32_t fill_argb = 0; // SmartFill: 0 = auto-sample 2px border median; non-zero = explicit 0xAARRGGBB

    bool empty() const { return w <= 0 || h <= 0; }
};

} // namespace v2
} // namespace privateshot