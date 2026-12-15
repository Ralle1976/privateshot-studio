// Facade for the split redaction_ops module.
// All implementation is in the focused module files:
// - redaction_pixel_ops.cpp
// - redaction_verify.cpp
// - redaction_box.cpp
// - redaction_smartfill.cpp
// - redaction_style.cpp
// - redaction_history.cpp
// - redaction_utils.cpp
//
// This file exists only for backward compatibility and to satisfy the build
// system's expectation of a redaction_ops.obj. It includes all module headers
// so the compiler can verify the public API is consistent.

#include "redaction_ops.h"
#include "redaction_pixel_ops.h"
#include "redaction_verify.h"
#include "redaction_box.h"
#include "redaction_smartfill.h"
#include "redaction_style.h"
#include "redaction_history.h"
#include "redaction_utils.h"

namespace privateshot {
namespace v2 {
// No implementation here - all functions are defined in their respective module .cpp files.
} // namespace v2
} // namespace privateshot