#pragma once

// Style token conversion and manual box detection.

#include "redaction_ops_types.h"
#include "privateshot_inference.h"

#include <string>

namespace privateshot {
namespace v2 {

const char* StyleToken(RedactionStyle style);
RedactionStyle StyleFromToken(const std::string& token);
RedactionStyle StyleFromRegion(const PS_Region& region);
std::string LowerAscii(const std::string& s);
bool IsManualBox(const PS_Region& r);

} // namespace v2
} // namespace privateshot