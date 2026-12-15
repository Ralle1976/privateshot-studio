#pragma once

// SmartFill border sampling: robust per-channel median from a 2px ring outside the box.

#include "redaction_ops_types.h"

#include <cstdint>
#include <vector>

namespace privateshot {
namespace v2 {

// Returns opaque ARGB (0xFFRRGGBB) from the 2px border median.
// Falls back to 0xFF000000 when the box covers the entire image.
uint32_t SampleSmartFillBorderArgb(const std::vector<uint8_t>& bgra, int img_w, int img_h, const Box& box);

// Mean of a channel sum with rounding.
uint8_t MeanChannel(uint64_t sum, size_t count);

// Per-channel median from a vector (modifies the vector).
uint8_t ChannelMedian(std::vector<uint8_t>& values);

} // namespace v2
} // namespace privateshot