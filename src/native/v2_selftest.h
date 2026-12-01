#pragma once

namespace privateshot {
namespace v2 {

// Deterministic offline proof of the v2 Pro workflow (redaction effects,
// geometry, clipboard/export, undo/redo). Runs inside the shipped binary via
// --test-v2-workflow. Requires GDI+ to be started by the caller.
int RunV2WorkflowSelfTest();

} // namespace v2

namespace v3 {

// Deterministic offline proof of the v3 Studio engine (SmartFill, vector
// annotations, eyedropper/color math, flood-fill, crop, hit-testing/handles,
// 50-step unified history, and the DSGVO burn-before-annotate invariant).
// Runs via --test-v3-annotations. Requires GDI+ to be started by the caller.
int RunV3AnnotationsSelfTest();

} // namespace v3
} // namespace privateshot
