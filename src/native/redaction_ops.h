#pragma once

// DSGVO redaction effects and the editor undo history.
//
// The module is deliberately free of Win32 and GDI+: every function works on a
// BGRA byte buffer, so the burn path can be proven at the pixel level by the
// offline self-test without a window station or a display.
//
// This is the public facade header. Implementation is split into focused modules:
// - redaction_pixel_ops: FillBox, PixelateBox, BlurBox, BoxBlurPass, FirstWindowSum, PixelateBlockSize, BlurRadius
// - redaction_verify: VerifyBurnedBox, MaxLocalGradient, kMaxBlurGradient
// - redaction_box: BuildEffectBoxes, GrowBoxToInk, ClipBox, BackgroundLuma, ColumnHasInk, RowHasInk, constants
// - redaction_smartfill: SampleSmartFillBorderArgb, MeanChannel, ChannelMedian
// - redaction_style: StyleToken, StyleFromToken, StyleFromRegion, LowerAscii, IsManualBox
// - redaction_history: EditorHistory
// - redaction_utils: LumaAt, SameRegions

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "privateshot_inference.h"

#include "redaction_types.h"
#include "redaction_pixel_ops.h"
#include "redaction_verify.h"
#include "redaction_box.h"
#include "redaction_smartfill.h"
#include "redaction_style.h"
#include "redaction_history.h"
#include "redaction_utils.h"

namespace privateshot {
namespace v2 {

// All public API is now re-exported from the module headers above.
// This facade header ensures backward compatibility.

} // namespace v2
} // namespace privateshot