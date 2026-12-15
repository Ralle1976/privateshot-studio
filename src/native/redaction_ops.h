#pragma once

// DSGVO redaction effects and the editor undo history.
//
// The module is deliberately free of Win32 and GDI+: every function works on a
// BGRA byte buffer, so the burn path can be proven at the pixel level by the
// offline self-test without a window station or a display.
//
// This is the one include of the module: the engine takes it and sees every declaration.
// - redaction_ops_pixel_ops: FillBox, PixelateBox, BlurBox, BoxBlurPass, FirstWindowSum, PixelateBlockSize, BlurRadius
// - redaction_ops_verify: VerifyBurnedBox, VerifyBurnedBoxes, MaxLocalGradient, kMaxBlurGradient
// - redaction_ops_box: BuildEffectBoxes, GrowBoxToInk, ClipBox, BackgroundLuma, ColumnHasInk, RowHasInk, constants
// - redaction_ops_smartfill: SampleSmartFillBorderArgb, MeanChannel, ChannelMedian
// - redaction_ops_style: StyleToken, StyleFromToken, StyleFromRegion, LowerAscii, IsManualBox
// - redaction_ops_history: EditorHistory
// - redaction_ops_utils: LumaAt, SameRegions

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "privateshot_inference.h"

#include "redaction_ops_types.h"
#include "redaction_ops_pixel_ops.h"
#include "redaction_ops_verify.h"
#include "redaction_ops_box.h"
#include "redaction_ops_smartfill.h"
#include "redaction_ops_style.h"
#include "redaction_ops_history.h"
#include "redaction_ops_utils.h"

namespace privateshot {
namespace v2 {
} // namespace v2
} // namespace privateshot