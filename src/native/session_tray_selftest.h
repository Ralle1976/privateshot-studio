#pragma once

namespace privateshot {
namespace tray {

// Deterministic offline verification of Wave 22 invariants G1..G6:
//   G1: Dynamic RAM budget (Normal vs. Low-RAM < 512 MiB vs. oversized 64-MP strip)
//   G2: Exported-first eviction & byte-level RtlSecureZeroMemory proof on raw + thumb
//   G3: Redacted-only thumbnail pixel proof (zero unredacted PII leakage)
//   G4: Lossless slot round-trip (regions, annotations, crop, history depth, view)
//   G5: WipeAll / destructor zeroization across every live buffer
//   G6: Rapid Doubt Review forward/backward navigation & wrap-around
// Runs via PrivateShot.exe --test-session-tray.
int RunSessionTraySelfTest();

} // namespace tray
} // namespace privateshot
