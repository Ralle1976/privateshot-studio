#pragma once

// Common utilities for redaction operations.

#include "redaction_ops_types.h"
#include "privateshot_inference.h"

#include <vector>

namespace privateshot {
namespace v2 {

// Luma at a single pixel (average of BGR).
int LumaAt(const std::vector<uint8_t>& bgra, int img_w, int x, int y);

// True if two region lists are identical.
bool SameRegions(const std::vector<PS_Region>& a, const std::vector<PS_Region>& b);

} // namespace v2
} // namespace privateshot