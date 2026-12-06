#pragma once

namespace privateshot {
namespace v2 {

// Deterministic offline proof of the ink growth of a detected burn box: the OCR
// rectangle is an estimate made on an upscaled image, so the box has to grow over
// the ink that is really in the screenshot - otherwise the tail of a name (a
// trailing comma) survives the burn and stays readable in the exported file.
// Runs inside the shipped binary via --test-ink-growth.
int RunInkGrowthSelfTest();

} // namespace v2
} // namespace privateshot
