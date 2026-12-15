// Strict IPv4/IPv6 literal recognition for the opt-in IP protection layer.
//
// Pure string logic on purpose: the shipping binary must keep zero network DLLs in its
// PE IAT, so no ws2_32/inet_pton. The syntax rules mirror the Python pipeline
// (src/pipeline/ip_literals.py::ip_address_kind) so both engines agree on what an
// online identifier (GDPR Art. 4(1)) looks like. The grammar is strict; one reading error is
// allowed for: a zero that the text recognition printed as another sign, inside a digit group
// of the literal.
#pragma once

#include <string>
#include <vector>

namespace privateshot {

// Ranges that never identify a host and are therefore never proposed as online identifiers.
struct IpDetectPolicy {
    // "1.2.3.4" and "0.9.1.2": dotted quads of four single-digit groups led by 0 or 1 are
    // software versions in practice, not addresses of a host. The public resolvers are
    // excepted (IsVersionLikeDottedQuad).
    bool exclude_version_like = true;
    // "Version 2.3.4.5", "App-Version: 2.3.4.5": the word right in front of the quad ends in "version".
    bool exclude_version_context = true;
    // 127.0.0.0/8 and ::1: every local service log mentions them.
    bool exclude_loopback = true;
    // RFC 5737 documentation ranges (192.0.2.0/24, 198.51.100.0/24, 203.0.113.0/24).
    // Off by default because the project's own regression corpus uses them as the only
    // repository-safe IPv4 literals.
    bool exclude_reserved_test_ranges = false;
};

// Returns "IPv4" for a dotted-quad literal, "IPv6" for an IPv6 literal and an empty
// string for everything else - after applying the policy.
// "203.0.113.9" -> IPv4, "203.0.113.9:8443" -> IPv4, "2001:db8::1" -> IPv6,
// "[2001:db8::1]:443" -> IPv6, "https://192.0.2.5/admin" -> IPv4 (a URL is judged by its host).
// A zero the text recognition read as another sign counts inside the digit groups of the
// literal: "192.e.2.5", "192.Ø.2.5" and "2@3.@.113.5" are addresses too.
std::string IpLiteralKind(const std::string& text, const IpDetectPolicy& policy = IpDetectPolicy());

// Trims OCR punctuation from a raw token, but keeps a leading "::" and a leading "[" - the IPv6 gap
// marker and the opening bracket of "[2001:db8::1]:443", both of which the engine's token cleaner
// would remove ("::ffff:203.0.113.9" -> "ffff:203.0.113.9").
std::string IpLiteralCandidate(const std::string& raw);

// True when the token only looks like a dotted quad because it is a software version.
bool IsVersionLikeDottedQuad(const std::string& text);

// The IP layer's verdict for one OCR token: "IPv4", "IPv6" or "". `clean_word` is what the
// engine's token cleaner left of the token and `raw_text` its printed text. `before` is the word
// printed right in front of it on its line (cleaned, lower-cased, "" at the start of the line): a
// bare quad behind a word that ends in "version" is a software version, not an address. A label
// printed without a space in front of the literal ("Host:192.0.2.5:443") counts as that word, and
// a literal with a path behind it ("192.0.2.5/admin") is judged by the host. A login names its
// host behind the '@' ("user@192.0.2.5", "root@203.0.113.5:/etc/config") and a Windows share
// behind two backslashes ("\\server\share"). A zero the text recognition read as another sign
// is read as a zero inside the digit groups of the literal ("192.Ø.2.5"), not in the text
// around it; the '@' of a login stays a separator.
std::string IpTokenKind(const std::string& clean_word, const std::string& raw_text,
                        const std::string& before, const IpDetectPolicy& policy = IpDetectPolicy());

// One token as a piece of a literal: its printed text without the signs around it and without its
// spaces. The dots and colons stay - the token cleaner would take the dot of '192.' away, and it
// is the one that makes the piece the start of a literal ("2.5:" -> "2.5:").
std::string IpPiece(const std::string& raw);

// The verdict over pieces of one literal that the text recognition cut apart ("192.", "@.", "2",
// ".5CPreferred)" -> IPv4): the pieces - as IpPiece left them - are read as one word, and `cue` is
// the word printed in front of the first of them. The word is judged by the host it names, by a
// login and by a network path; a label printed in front of it is not read here, because a label
// of the line must not be joined with the literal behind it.
std::string IpPiecesKind(const std::vector<std::string>& pieces, const std::string& cue,
                         const IpDetectPolicy& policy = IpDetectPolicy());

// True when a piece can be the start of a literal whose rest was printed behind a line break or a
// space: it carries a scheme, ends in the '@' of a login (two letters in front of it at least,
// "admin@" - the '@' the recognition prints for a zero of a number has none), or ends in a dot or
// a colon behind at least two digit groups ("198.51.100.", "2001:db8::"). A number at the end of
// a sentence ("... in Version 2.") and the item of a numbered list ("10.") carry one digit group
// and are not joined.
bool IpPieceStartsLiteral(const std::string& piece);

// Self-test of the recogniser: returns 0 when every expectation holds.
int RunIpDetectSelfTest();

} // namespace privateshot
