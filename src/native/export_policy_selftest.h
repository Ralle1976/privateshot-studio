#pragma once

namespace privateshot {
namespace v2 {

// Deterministic offline proof of the export privacy policy: open doubts (REVIEW)
// must never reach the exported pixels until the user has decided about them.
// Runs inside the shipped binary via --test-export-policy.
int RunExportPolicySelfTest();

} // namespace v2
} // namespace privateshot
