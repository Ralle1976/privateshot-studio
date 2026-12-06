// Strict IPv4/IPv6 literal recognition for the opt-in IP protection layer.
//
// Pure string logic on purpose: the shipping binary must keep zero network DLLs in its
// PE IAT, so no ws2_32/inet_pton. The syntax rules mirror the Python pipeline
// (src/pipeline/pii_patterns.py::ip_address_kind) so both engines agree on what an
// online identifier (GDPR Art. 4(1)) looks like.
#pragma once

#include <string>

namespace privateshot {

// Ranges that never identify a host and are therefore never proposed as online identifiers.
struct IpDetectPolicy {
    // "1.2.3.4" and friends: dotted quads whose leading group is 0 or 1 are software
    // versions in practice, not addresses of a host.
    bool exclude_version_like = true;
    // 127.0.0.0/8 and ::1: every local service log mentions them.
    bool exclude_loopback = true;
    // RFC 5737 documentation ranges (192.0.2.0/24, 198.51.100.0/24, 203.0.113.0/24).
    // Off by default because the project's own regression corpus uses them as the only
    // repository-safe IPv4 literals.
    bool exclude_reserved_test_ranges = false;
};

// Returns "IPv4" for a dotted-quad literal, "IPv6" for an IPv6 literal and an empty
// string for everything else - after applying the policy.
// "203.0.113.9" -> IPv4, "203.0.113.9:8443" -> IPv4, "2001:db8::1" -> IPv6.
std::string IpLiteralKind(const std::string& text, const IpDetectPolicy& policy = IpDetectPolicy());

// Trims OCR punctuation from a raw token, but keeps a leading "::" - the IPv6 gap marker that the
// engine's token cleaner would remove ("::ffff:203.0.113.9" -> "ffff:203.0.113.9").
std::string IpLiteralCandidate(const std::string& raw);

// True when the token only looks like a dotted quad because it is a software version.
bool IsVersionLikeDottedQuad(const std::string& text);

// Self-test of the recogniser: returns 0 when every expectation holds.
int RunIpDetectSelfTest();

} // namespace privateshot
