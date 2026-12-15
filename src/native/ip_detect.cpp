// Strict IPv4/IPv6 literal recognition for the opt-in IP protection layer.
//
// Pure string logic on purpose: the shipping binary must keep zero network DLLs in its
// PE IAT, so no ws2_32/inet_pton. The Python pipeline (src/pipeline/ip_literals.py) is the
// twin of these rules for the same literals. It has no policy: the version-shaped quads and the
// loopback addresses that IpDetectPolicy leaves out here are addresses there.
// The grammar is strict. One reading error is allowed for: a zero that the text recognition
// printed as another sign, inside a digit group of the literal (ZeroLookalikeLength).
#include "ip_detect.h"

#include <cctype>
#include <cstddef>
#include <string>
#include <vector>

namespace privateshot {
namespace {

constexpr int kIpv6Groups = 8;

// A zero that the text recognition read as another sign. A probe of the Windows text recognition
// (14 December 2026, 12 to 32 px, light and dark sheets) read 'e', 'ø' and 'Ø' in Consolas, '@'
// in Cascadia Mono, and 'o' and 'O' in Courier New, Segoe UI and Calibri. Inside a digit group of
// a literal each of them counts as a zero, and nowhere else: the '@' between a login and its host
// stays the sign it is, and so does every letter of the word in front of the literal. In a hextet
// 'e' is the hex digit it always was. An unreadable glyph (U+FFFD) is not among them - without a
// checksum, a digit put in its place would guess an address.
// Length of the sign at `i` when it is such a lookalike, else 0.
size_t ZeroLookalikeLength(const std::string& s, size_t i) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    if (c == 'e' || c == 'o' || c == 'O' || c == '@') return 1;
    if (c == 0xC3 && i + 1 < s.size()) {
        const unsigned char next = static_cast<unsigned char>(s[i + 1]);
        if (next == 0xB8 || next == 0x98) return 2; // UTF-8 for 'ø' and 'Ø'
    }
    return 0;
}

// A digit group of a literal - an octet or a port - with a zero in place of each lookalike the
// text recognition read. Fails on any other sign and on more than `max_signs` signs. `signs` is
// the number of signs the group is made of.
bool ReadDigits(const std::string& s, size_t max_signs, int& value, size_t& signs) {
    value = 0;
    signs = 0;
    for (size_t i = 0; i < s.size(); ++signs) {
        if (signs == max_signs) return false;
        const size_t lookalike = ZeroLookalikeLength(s, i);
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (lookalike == 0 && !std::isdigit(c)) return false;
        value = value * 10 + (lookalike == 0 ? c - '0' : 0);
        i += lookalike != 0 ? lookalike : 1;
    }
    return !s.empty();
}

bool IsZeroSign(const std::string& s, size_t i) {
    return s[i] == '0' || ZeroLookalikeLength(s, i) != 0;
}

// A number of any length: digits, with a zero in place of each lookalike the text recognition
// read. False on any other sign and on an empty text.
bool AllDigitSigns(const std::string& s) {
    if (s.empty()) return false;
    for (size_t i = 0; i < s.size();) {
        const size_t lookalike = ZeroLookalikeLength(s, i);
        if (lookalike == 0 && !std::isdigit(static_cast<unsigned char>(s[i]))) return false;
        i += lookalike != 0 ? lookalike : 1;
    }
    return true;
}

// One decimal octet: 1-3 signs, no leading zero, value <= 255. "0" is valid, "00" and "010" are
// not - same rule as the Python side.
bool ParseOctet(const std::string& s, int& out) {
    int value = 0;
    size_t signs = 0;
    if (!ReadDigits(s, 3, value, signs)) return false;
    if (signs > 1 && IsZeroSign(s, 0)) return false;
    if (value > 255) return false;
    out = value;
    return true;
}

// "203.0.113.9" -> true, with the four octets. Rejects "1.2.3", "1.2.3.4.5" and "010.1.1.1".
bool ParseQuad(const std::string& s, int out[4]) {
    size_t start = 0;
    for (int group = 0; group < 4; ++group) {
        const size_t dot = s.find('.', start);
        const bool last = (group == 3);
        if (last != (dot == std::string::npos)) return false;
        if (!ParseOctet(s.substr(start, last ? std::string::npos : dot - start), out[group])) return false;
        if (!last) start = dot + 1;
    }
    return true;
}

// Splits "host[:port]": without a colon the whole text is the host, otherwise the port must be
// 1..65535 (at most five signs). Used for "quad:port" and for the tail behind a closing bracket.
bool SplitHostPort(const std::string& s, std::string& host, std::string& port) {
    const size_t colon = s.rfind(':');
    if (colon == std::string::npos) {
        host = s;
        port.clear();
        return true;
    }
    host = s.substr(0, colon);
    port = s.substr(colon + 1);
    int value = 0;
    size_t signs = 0;
    if (!ReadDigits(port, 5, value, signs)) return false;
    return value >= 1 && value <= 65535;
}

// One hextet of an IPv6 address: 1-4 signs, each a hex digit or a zero the text recognition
// read as another sign ('e' is a hex digit there, as it is in the address).
bool ParseHextet(const std::string& s, int& out) {
    if (s.empty()) return false;
    int value = 0;
    size_t signs = 0;
    for (size_t i = 0; i < s.size(); ++signs) {
        if (signs == 4) return false;
        const unsigned char c = static_cast<unsigned char>(s[i]);
        int digit = 0;
        if (std::isxdigit(c)) {
            digit = std::isdigit(c) ? c - '0' : std::tolower(c) - 'a' + 10;
            ++i;
        } else {
            const size_t lookalike = ZeroLookalikeLength(s, i);
            if (lookalike == 0) return false;
            i += lookalike;
        }
        value = value * 16 + digit;
    }
    out = value;
    return true;
}

// Parses one side of an IPv6 literal into its hextets. A trailing dotted quad occupies the
// last two hextets ("::ffff:203.0.113.9"). Returns false on a syntax error.
bool ParseIpv6Side(const std::string& side, bool allow_dotted_tail, std::vector<int>& out) {
    if (side.empty()) return true;
    size_t start = 0;
    while (true) {
        const size_t colon = side.find(':', start);
        const bool last = (colon == std::string::npos);
        const std::string part = last ? side.substr(start) : side.substr(start, colon - start);
        if (part.find('.') != std::string::npos) {
            if (!allow_dotted_tail || !last) return false;
            int octets[4] = {0, 0, 0, 0};
            if (!ParseQuad(part, octets)) return false;
            // The four octets are the last two hextets.
            out.push_back((octets[0] << 8) | octets[1]);
            out.push_back((octets[2] << 8) | octets[3]);
        } else {
            int value = 0;
            if (!ParseHextet(part, value)) return false;
            out.push_back(value);
        }
        if (last) break;
        start = colon + 1;
    }
    return true;
}

// Expands an IPv6 literal into its eight hextets. Accepts one "::" and an optional
// trailing dotted quad; rejects everything the Python ipaddress module rejects.
bool ExpandIpv6(const std::string& s, int out[kIpv6Groups]) {
    std::string addr = s;
    const size_t percent = addr.find('%');
    if (percent != std::string::npos) {
        const std::string zone = addr.substr(percent + 1);
        if (zone.empty() || zone.find('%') != std::string::npos) return false;
        addr = addr.substr(0, percent);
    }
    if (addr.find(':') == std::string::npos) return false;

    const size_t dbl = addr.find("::");
    std::vector<int> head;
    std::vector<int> tail;
    if (dbl == std::string::npos) {
        if (!ParseIpv6Side(addr, true, head)) return false;
        if (head.size() != static_cast<size_t>(kIpv6Groups)) return false;
        for (int i = 0; i < kIpv6Groups; ++i) out[i] = head[static_cast<size_t>(i)];
        return true;
    }
    if (addr.find("::", dbl + 1) != std::string::npos) return false;
    if (!ParseIpv6Side(addr.substr(0, dbl), false, head)) return false;
    if (!ParseIpv6Side(addr.substr(dbl + 2), true, tail)) return false;
    const size_t explicit_groups = head.size() + tail.size();
    // "::" has to stand for at least one zero group.
    if (explicit_groups >= static_cast<size_t>(kIpv6Groups)) return false;
    size_t index = 0;
    for (int value : head) out[index++] = value;
    // The gap sits between the head and the tail - "::1" is 0:0:0:0:0:0:0:1.
    for (size_t i = explicit_groups; i < static_cast<size_t>(kIpv6Groups); ++i) out[index++] = 0;
    for (int value : tail) out[index++] = value;
    return true;
}

bool IsIpv6Loopback(const int groups[kIpv6Groups]) {
    if (groups[7] != 1) return false;
    for (int i = 0; i < kIpv6Groups - 1; ++i) {
        if (groups[i] != 0) return false;
    }
    return true;
}

// RFC 5737 documentation ranges: 192.0.2.0/24, 198.51.100.0/24, 203.0.113.0/24.
bool IsReservedTestRange(const int octets[4]) {
    if (octets[0] == 192) return octets[1] == 0 && octets[2] == 2;
    if (octets[0] == 198) return octets[1] == 51 && octets[2] == 100;
    if (octets[0] == 203) return octets[1] == 0 && octets[2] == 113;
    return false;
}

// The verdict for a dotted quad alone: the policy on version shapes, the documentation ranges and
// loopback addresses.
std::string QuadKind(const std::string& quad, const IpDetectPolicy& policy) {
    int octets[4] = {0, 0, 0, 0};
    if (!ParseQuad(quad, octets)) return {};
    if (policy.exclude_version_like && IsVersionLikeDottedQuad(quad)) return {};
    if (policy.exclude_reserved_test_ranges && IsReservedTestRange(octets)) return {};
    if (policy.exclude_loopback && octets[0] == 127) return {};
    return "IPv4";
}

bool EndsWith(const std::string& text, const std::string& tail) {
    return text.size() >= tail.size() &&
           text.compare(text.size() - tail.size(), tail.size(), tail) == 0;
}

// "Host:192.0.2.5:443", "Version=2.3.4.5": start of the literal behind a label printed without a
// space. The label is read the way the engine's own label rule reads it (label_glue.cpp): '-', '_'
// and '.' belong to it, a character outside ASCII counts as a letter, and two ASCII letters name
// the label - a single letter or a second label hides the literal. A digit belongs to the label
// here ('srv01:192.0.2.5'): the engine rule keeps it out because the value behind a label need not
// be a literal, and here the text behind the label must be an address.
size_t GluedLiteralStart(const std::string& text) {
    const size_t separator = text.find_first_of(":=");
    if (separator == std::string::npos) return std::string::npos;
    int letters = 0;
    for (size_t i = 0; i < separator; ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (std::isalpha(c)) ++letters;
        else if (c != '-' && c != '_' && c != '.' && !std::isdigit(c) && c < 0x80) return std::string::npos;
    }
    return letters >= 2 ? separator + 1 : std::string::npos;
}

// A bare quad is a software version when the cue word ends in "version": the word printed in front
// of it ('App-Version: 2.3.4.5') or the label glued to it ('Version=2.3.4.5'). The token cleaner
// leaves '=' on a word, so the cue word is read without it ('Version= 2.3.4.5'). A bracket around
// the quad ('Version=[2.3.4.5]') is punctuation around the version, as the Python pipeline reads it.
bool IsCuedVersion(const std::string& text, const std::string& cue, const IpDetectPolicy& policy) {
    if (!policy.exclude_version_context) return false;
    std::string quad = text;
    if (!quad.empty() && quad.front() == '[') quad.erase(0, 1);
    if (!quad.empty() && quad.back() == ']') quad.pop_back();
    int octets[4] = {0, 0, 0, 0};
    if (!ParseQuad(quad, octets)) return false;
    const size_t end = cue.find_last_not_of('=');
    if (end == std::string::npos) return false;
    std::string word = cue.substr(0, end + 1);
    for (char& c : word) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return EndsWith(word, "version");
}

// The verdict for a text that names a host at its start: the literal alone; the literal with a
// path behind it ("192.0.2.5/admin", "192.0.2.0/24"), as a browser's address line and a router's
// table print an address without its scheme; or the literal with a remark in brackets printed
// without a space behind it ("192.0.2.5(Preferred)"), the way ipconfig prints the address it
// works with. `cue` is the word printed in front of it.
std::string HostKind(const std::string& text, const std::string& cue, const IpDetectPolicy& policy) {
    std::string kind = IpLiteralKind(text, policy);
    std::string host = text;
    if (kind.empty()) {
        const size_t end = text.find_first_of("/(");
        if (end == std::string::npos) return {};
        host = text.substr(0, end);
        kind = IpLiteralKind(host, policy);
    }
    return IsCuedVersion(host, cue, policy) ? std::string() : kind;
}

std::string TrimSpace(const std::string& s) {
    const size_t first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    return s.substr(first, s.find_last_not_of(" \t\r\n") - first + 1);
}

// The host of a login, the text behind an '@' with the login in front of it as the cue word of a
// bare quad. When the host is no literal as a whole, it ends behind a closing bracket or at its
// first colon. A number behind the colon is a port, and it was just found invalid ('0', '99999',
// '8@443'). Anything else behind the colon - the path of an scp command, the prompt of a shell,
// reading noise inside a port ('22a'), or nothing - is no port, and the host stays an address.
std::string LoginKind(const std::string& rest, const std::string& cue, const IpDetectPolicy& policy) {
    std::string kind = HostKind(rest, cue, policy);
    if (!kind.empty()) return kind;
    size_t host_end = rest.find(':');
    if (rest.rfind('[', 0) == 0) {
        host_end = rest.find(']');
        if (host_end != std::string::npos) ++host_end;
    }
    if (host_end == std::string::npos) return {};
    const std::string tail = rest.substr(host_end);
    const bool colon_tail = tail.empty() || tail.front() == ':';
    if (!colon_tail || (tail.size() > 1 && AllDigitSigns(tail.substr(1)))) return {};
    return HostKind(rest.substr(0, host_end), cue, policy);
}

// The rest of the verdict over a word that names no host at its start: the host of a login and of
// a Windows network path.
std::string TailKind(const std::string& text, const IpDetectPolicy& policy) {
    // "user@192.0.2.5", "root@203.0.113.5:/etc/config", "user@192.0.2.5:~$": ssh and scp name
    // their host behind the login, and a shell prompt prints it the same way. The '@' separates
    // the two, and the login is the cue word of a bare quad ('version@2.3.4.5'). Every '@' of the
    // word except one at its start is tried in turn: in Cascadia Mono the text recognition reads
    // a zero as '@' ('user@2@3.@.113.5'), so the separator can be the first of several. A URL is
    // not read here: IpTokenKind takes its host without the userinfo.
    if (text.find("://") == std::string::npos) {
        size_t at = text.find('@');
        for (; at != std::string::npos; at = text.find('@', at + 1)) {
            if (at == 0) continue;
            const std::string kind = LoginKind(text.substr(at + 1), text.substr(0, at), policy);
            if (!kind.empty()) return kind;
        }
    }
    // "\\\\server\\share": Windows prints a share as a network path. The host follows the two
    // backslashes up to the next one, and no word is printed in front of it.
    if (text.rfind("\\\\", 0) == 0) {
        const size_t end = text.find('\\', 2);
        return HostKind(text.substr(2, end == std::string::npos ? std::string::npos : end - 2), "", policy);
    }
    return {};
}

} // namespace

bool IsVersionLikeDottedQuad(const std::string& text) {
    // "1.2.3.4" and "0.9.1.2": four single-digit groups with a leading 0 or 1 are software
    // versions in practice (semver 1.2.3 plus a build number), not addresses of a host. Two
    // shapes of that kind are addresses, as the public resolvers are printed: a quad built only
    // from 0 and 1 that ends in 1 ("0.0.0.1") and a quad that repeats its first digit three
    // times ("0.0.0.5"). Versions of that shape end in 0 ("1.0.0.0").
    int digits[4] = {0, 0, 0, 0};
    size_t start = 0;
    for (int group = 0; group < 4; ++group) {
        const size_t dot = text.find('.', start);
        const bool last = (group == 3);
        if (last != (dot == std::string::npos)) return false;
        const std::string part = last ? text.substr(start) : text.substr(start, dot - start);
        size_t signs = 0;
        if (!ReadDigits(part, 1, digits[group], signs)) return false;
        if (!last) start = dot + 1;
    }
    if (digits[0] > 1) return false;
    const bool zero_or_one = digits[1] <= 1 && digits[2] <= 1 && digits[3] <= 1;
    if (zero_or_one && digits[3] == 1) return false;
    return digits[0] != digits[1] || digits[1] != digits[2];
}

std::string IpTokenKind(const std::string& clean_word, const std::string& raw_text,
                        const std::string& before, const IpDetectPolicy& policy) {
    // The token cleaner trims ':', which would destroy the leading "::" of an IPv6 literal - that
    // one is read from the printed text. A bare quad is a software version when the cue word in
    // front of it ends in "version" ('Version 2.3.4.5', 'App-Version:', 'Programmversion'). That is
    // the one cue, because such a word can hardly name a host. Abbreviations are left out (OCR reads
    // a check mark as 'v'), product words (a table cell can end in 'kernel'), and the word behind the
    // quad is not read at all: 'server 203.0.113.9 release' is a host. A quad with a port
    // ('2.3.4.5:8443') is a service address even behind such a word.
    for (const std::string& text : {clean_word, IpLiteralCandidate(raw_text)}) {
        const std::string kind = HostKind(text, before, policy);
        if (!kind.empty()) return kind;
    }
    // Not a literal as a whole: a label may be printed without a space in front of it
    // ('Host:192.0.2.5:443', 'ip=[2001:db8::1]:443', 'Version=2.3.4.5'). The whole word is read
    // first, so that an IPv6 literal starting with letters is not cut ('dead:beef::1'). The label
    // is the cue word of the literal behind it.
    const size_t start = GluedLiteralStart(clean_word);
    if (start != std::string::npos) {
        const std::string kind = HostKind(clean_word.substr(start), clean_word.substr(0, start - 1), policy);
        if (!kind.empty()) return kind;
    }
    return TailKind(clean_word, policy);
}

std::string IpLiteralCandidate(const std::string& raw) {
    // Same ASCII punctuation the engine's token cleaner trims - except ':' and '[', which carry
    // meaning in front of an IPv6 literal ("::1") and of a bracketed one ("[2001:db8::1]:443").
    static const std::string kTrim = " \t\r\n.,;!?()[]{}\"'<>|/+*#~";
    size_t begin = 0;
    while (begin < raw.size() && raw[begin] != '[' && kTrim.find(raw[begin]) != std::string::npos) ++begin;
    size_t end = raw.size();
    while (end > begin && (kTrim.find(raw[end - 1]) != std::string::npos || raw[end - 1] == ':')) --end;
    // Keep a leading "::", drop a single leading ':' (a label separator).
    const bool has_gap = (begin + 1 < end) && raw[begin] == ':' && raw[begin + 1] == ':';
    if (!has_gap) {
        while (begin < end && raw[begin] == ':') ++begin;
    }
    return raw.substr(begin, end - begin);
}

std::string IpLiteralKind(const std::string& text, const IpDetectPolicy& policy) {
    if (text.empty()) return {};

    // "[2001:db8::1]:443" - brackets are the usual way to print an IPv6 literal next to a port. Only
    // the port may follow the closing bracket, and the policy applies to the host inside. Spaces
    // around the host are printing noise, as the Python pipeline reads it.
    if (text.front() == '[') {
        const size_t close = text.find(']');
        // Without a closing bracket the brackets in front are punctuation around the literal ("[::1").
        if (close == std::string::npos) {
            const size_t first = text.find_first_not_of("[ \t\r\n");
            if (first == std::string::npos) return {};
            return IpLiteralKind(TrimSpace(text.substr(first)), policy);
        }
        std::string rest;
        std::string port;
        if (!SplitHostPort(text.substr(close + 1), rest, port) || !rest.empty()) return {};
        return IpLiteralKind(TrimSpace(text.substr(1, close - 1)), policy);
    }

    // "https://192.0.2.5/admin" - a URL names its host right behind the scheme, without the
    // userinfo ("user:pw@") and without everything from the first slash, "?" or "#" on.
    const size_t scheme = text.find("://");
    if (scheme != std::string::npos) {
        const size_t authority = scheme + 3;
        const size_t end = text.find_first_of("/?#", authority);
        const size_t length = (end == std::string::npos) ? std::string::npos : end - authority;
        std::string host = text.substr(authority, length);
        const size_t at = host.rfind('@');
        // A zero read as '@' is no login ('https://192.@.2.5/admin'): the whole authority stays the host.
        if (at != std::string::npos && !IpLiteralKind(TrimSpace(host.substr(at + 1)), policy).empty()) host.erase(0, at + 1);
        return IpLiteralKind(TrimSpace(host), policy);
    }

    const size_t first_colon = text.find(':');
    if (first_colon == std::string::npos) return QuadKind(text, policy);

    // More than one colon means the token can only be IPv6; exactly one colon may still be an
    // IPv4 literal with a port.
    if (text.find(':', first_colon + 1) != std::string::npos) {
        int groups[kIpv6Groups] = {0};
        if (!ExpandIpv6(text, groups)) return {};
        if (policy.exclude_loopback && IsIpv6Loopback(groups)) return {};
        return "IPv6";
    }

    std::string host;
    std::string port;
    if (!SplitHostPort(text, host, port)) return {};
    return QuadKind(host, policy);
}

std::string IpPiece(const std::string& raw) {
    // What a line prints around a piece. The dot, the colon, the brackets and the slashes stay:
    // they are part of the literal, and the token cleaner would take the ones at the end away.
    static const std::string kAround = " \t\r\n,;!?(){}\"'<>|+*#~";
    const size_t begin = raw.find_first_not_of(kAround);
    if (begin == std::string::npos) return {};
    return raw.substr(begin, raw.find_last_not_of(kAround) - begin + 1);
}

std::string IpPiecesKind(const std::vector<std::string>& pieces, const std::string& cue,
                         const IpDetectPolicy& policy) {
    std::string text;
    for (const std::string& raw : pieces) {
        std::string piece = IpPiece(raw);
        // Colons that meet where the recognition cut the gap marker of an IPv6 literal in two
        // ('db8::' + ':1') are one "::": three colons in a row are in no literal.
        size_t vor = 0, nach = 0;
        while (vor < text.size() && text[text.size() - 1 - vor] == ':') ++vor;
        while (nach < piece.size() && piece[nach] == ':') ++nach;
        if (vor + nach > 2) piece.erase(0, vor + nach - 2);
        text += piece;
    }
    const std::string kind = HostKind(text, cue, policy);
    return !kind.empty() ? kind : TailKind(text, policy);
}

bool IpPieceStartsLiteral(const std::string& piece) {
    if (piece.empty()) return false;
    if (piece.find("://") != std::string::npos) return true;
    if (piece.back() == '@') {   // a login has letters in front of its '@' ('admin@'); '1@' (for '10.') has none
        int letters = 0;
        for (size_t i = 0; i + 1 < piece.size(); ++i) letters += std::isalpha(static_cast<unsigned char>(piece[i])) != 0;
        return letters >= 2;
    }
    if (piece.back() != '.' && piece.back() != ':') return false;
    int groups = 0;
    for (size_t i = 0; i < piece.size(); ++i) {
        const bool digit = std::isdigit(static_cast<unsigned char>(piece[i])) != 0;
        groups += digit && (i == 0 || !std::isdigit(static_cast<unsigned char>(piece[i - 1])));
    }
    return groups >= 2;
}
} // namespace privateshot
