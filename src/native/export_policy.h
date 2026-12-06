#pragma once

// Export privacy policy: which detected regions may reach the exported pixels.
//
// Only REDACT regions are burned into the image (see redaction_ops::BuildEffectBoxes).
// REVIEW regions are "open doubts": nobody decided about them yet, so their pixels
// stay perfectly readable. Every export path therefore has to resolve them first,
// and this module owns that rule so that all paths behave identically.
//
// The module is free of Win32 so the rule can be proven offline by the self-test.

#include <vector>

#include "privateshot_inference.h"

namespace privateshot {
namespace v2 {

// Number of regions whose action is still REVIEW (the open doubts).
int CountOpenDoubts(const std::vector<PS_Region>& regions);

// Promotes every REVIEW region to REDACT and marks it as a user decision.
// Returns the number of promoted regions; 0 when there was nothing to decide.
int PromoteOpenDoubtsToRedact(std::vector<PS_Region>& regions);

} // namespace v2
} // namespace privateshot
