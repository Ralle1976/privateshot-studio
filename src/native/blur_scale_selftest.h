#pragma once

namespace privateshot {
namespace v2 {

// Deterministic offline proof that the blur of a burn box is as wide as the type
// inside it: the radius grows with the height of the box, a box of small type burns
// exactly as it did, and the box of a 44 px name keeps none of its letter rhythm.
// Runs inside the shipped binary via --test-blur-scale.
int RunBlurScaleSelfTest();

} // namespace v2
} // namespace privateshot
