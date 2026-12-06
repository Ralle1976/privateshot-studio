// Strict IPv4/IPv6 literal recognition for the opt-in IP protection layer.
//
// Pure string logic on purpose: the shipping binary must keep zero network DLLs in its
// PE IAT, so no ws2_32/inet_pton. The rules mirror the Python pipeline
// (src/pipeline/pii_patterns.py::ip_address_kind) so that both engines redact the same
// set of online identifiers (GDPR Art. 4(1)).
#include "ip_detect.h"

#include <cctype>
#include <cstdio>
#include <cstddef>
#include <string>
#include <vector>

namespace privateshot {
namespace {

constexpr int kIpv6Groups = 8;

bool AllDigits(const std::string& s) {
    for (char c : s) {
        if (!std::isdigit(static_cast<unsigned char>(c))) return false;
    }
    return true;
}

bool AllHexDigits(const std::string& s) {
    for (char c : s) {
        if (!std::isxdigit(static_cast<unsigned char>(c))) return false;
    }
    return true;
}

// One decimal octet: 1-3 digits, no leading zero, value <= 255.
// "0" is valid, "00" and "010" are not - same rule as the Python side.
bool ParseOctet(const std::string& s, int& out) {
    if (s.empty() || s.size() > 3 || !AllDigits(s)) return false;
    if (s.size() > 1 && s[0] == '0') return false;
    int v = 0;
    for (char c : s) v = v * 10 + (c - '0');
    if (v > 255) return false;
    out = v;
    return true;
}

// "203.0.113.9" -> true. Rejects "1.2.3", "1.2.3.4.5" and "010.1.1.1".
bool IsDottedQuad(const std::string& s, int* first_octet = nullptr) {
    size_t start = 0;
    for (int group = 0; group < 4; ++group) {
        size_t dot = s.find('.', start);
        const std::string part = (dot == std::string::npos) ? s.substr(start) : s.substr(start, dot - start);
        int v = 0;
        if (!ParseOctet(part, v)) return false;
        if (group == 0 && first_octet) *first_octet = v;
        if (group < 3) {
            if (dot == std::string::npos) return false;
            start = dot + 1;
        } else if (dot != std::string::npos) {
            return false;
        }
    }
    return true;
}

// A trailing ":port" is only valid for IPv4 and only with a port in 1..65535.
bool SplitIpv4Port(const std::string& s, std::string& host, std::string& port) {
    const size_t colon = s.rfind(':');
    if (colon == std::string::npos) {
        host = s;
        port.clear();
        return true;
    }
    host = s.substr(0, colon);
    port = s.substr(colon + 1);
    if (port.empty() || port.size() > 5 || !AllDigits(port)) return false;
    int value = 0;
    for (char c : port) value = value * 10 + (c - '0');
    return value >= 1 && value <= 65535;
}

// One hextet of an IPv6 address: 1-4 hex digits.
bool ParseHextet(const std::string& s, int& out) {
    if (s.empty() || s.size() > 4 || !AllHexDigits(s)) return false;
    out = static_cast<int>(std::stoul(s, nullptr, 16));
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
            if (!IsDottedQuad(part, &octets[0])) return false;
            // The octet array is filled in order, so read them back from the text.
            std::vector<int> parsed;
            size_t p = 0;
            for (int g = 0; g < 4; ++g) {
                const size_t dot = part.find('.', p);
                const std::string one = (dot == std::string::npos) ? part.substr(p) : part.substr(p, dot - p);
                int value = 0;
                if (!ParseOctet(one, value)) return false;
                parsed.push_back(value);
                if (dot == std::string::npos) break;
                p = dot + 1;
            }
            if (parsed.size() != 4) return false;
            out.push_back((parsed[0] << 8) | parsed[1]);
            out.push_back((parsed[2] << 8) | parsed[3]);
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
bool IsReservedTestRange(const std::string& host) {
    int first = 0;
    if (!IsDottedQuad(host, &first)) return false;
    if (first == 192) return host.rfind("192.0.2.", 0) == 0;
    if (first == 198) return host.rfind("198.51.100.", 0) == 0;
    if (first == 203) return host.rfind("203.0.113.", 0) == 0;
    return false;
}

} // namespace

bool IsVersionLikeDottedQuad(const std::string& text) {
    // "1.2.3.4" and "0.9.1.2": four single-digit groups with a leading 0 or 1 are software
    // versions in practice (semver 1.2.3 plus a build number), not addresses of a host.
    int groups = 0;
    size_t start = 0;
    while (true) {
        const size_t dot = text.find('.', start);
        const bool last = (dot == std::string::npos);
        const std::string part = last ? text.substr(start) : text.substr(start, dot - start);
        if (part.size() != 1 || !std::isdigit(static_cast<unsigned char>(part[0]))) return false;
        if (groups == 0 && part[0] != '0' && part[0] != '1') return false;
        ++groups;
        if (last) break;
        start = dot + 1;
    }
    return groups == 4;
}

std::string IpLiteralCandidate(const std::string& raw) {
    // Same ASCII punctuation the engine's token cleaner trims - except ':', which carries meaning
    // in front of an IPv6 literal.
    static const std::string kTrim = " \t\r\n.,;!?()[]{}\"'<>|/+*#~";
    size_t begin = 0;
    while (begin < raw.size() && kTrim.find(raw[begin]) != std::string::npos) ++begin;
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

    const size_t first_colon = text.find(':');
    if (first_colon == std::string::npos) {
        if (!IsDottedQuad(text)) return {};
        if (policy.exclude_version_like && IsVersionLikeDottedQuad(text)) return {};
        if (policy.exclude_reserved_test_ranges && IsReservedTestRange(text)) return {};
        int first = 0;
        IsDottedQuad(text, &first);
        if (policy.exclude_loopback && first == 127) return {};
        return "IPv4";
    }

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
    if (!SplitIpv4Port(text, host, port)) return {};
    if (!IsDottedQuad(host)) return {};
    if (policy.exclude_version_like && IsVersionLikeDottedQuad(host)) return {};
    if (policy.exclude_reserved_test_ranges && IsReservedTestRange(host)) return {};
    int first = 0;
    IsDottedQuad(host, &first);
    if (policy.exclude_loopback && first == 127) return {};
    return "IPv4";
}

int RunIpDetectSelfTest() {
    struct Case {
        const char* text;
        const char* kind;
    };
    static const Case cases[] = {
        {"203.0.113.9", "IPv4"},
        {"203.0.113.9:8443", "IPv4"},
        {"192.0.2.5", "IPv4"},
        {"198.51.100.7", "IPv4"},
        {"1.2.3.4", ""},
        {"0.9.1.2", ""},
        {"1.2.3.4:8443", ""},
        {"127.0.0.1", ""},
        {"999.1.1.1", ""},
        {"010.1.1.1", ""},
        {"1.2.3", ""},
        {"12.34.56.78.90", ""},
        {"203.0.113.9:0", ""},
        {"203.0.113.9:65536", ""},
        {"2001:db8::1", "IPv6"},
        {"2001:db8:0:0:0:0:2:1", "IPv6"},
        {"fe80::1%eth0", "IPv6"},
        {"::ffff:203.0.113.9", "IPv6"},
        {"1:2:3:4:5:6:7:8", "IPv6"},
        {"::1", ""},
        {"1:2:3:4:5:6:7", ""},
        {"1:2:3:4:5:6:7:8:9", ""},
        {"1::2::3", ""},
        {"12345::", ""},
        {"fe80::1%", ""},
        {"::", "IPv6"},
    };
    for (const Case& c : cases) {
        const std::string got = IpLiteralKind(c.text);
        if (got != c.kind) {
            std::fprintf(stderr, "[FAIL] IpLiteralKind(\"%s\") = \"%s\", expected \"%s\"\n",
                         c.text, got.c_str(), c.kind);
            return 1;
        }
    }

    // The policy switches must actually change the outcome.
    IpDetectPolicy with_test_ranges;
    with_test_ranges.exclude_reserved_test_ranges = true;
    if (IpLiteralKind("203.0.113.9", with_test_ranges) != "") {
        std::fprintf(stderr, "[FAIL] reserved test range was not excluded\n");
        return 2;
    }
    IpDetectPolicy with_version;
    with_version.exclude_version_like = false;
    if (IpLiteralKind("1.2.3.4", with_version) != "IPv4") {
        std::fprintf(stderr, "[FAIL] version-shaped quad was not accepted when excluded\n");
        return 3;
    }
    IpDetectPolicy with_loopback;
    if (IpLiteralKind("127.0.0.1", with_loopback) != "") {
        std::fprintf(stderr, "[FAIL] loopback address was not excluded\n");
        return 4;
    }
    if (!IsVersionLikeDottedQuad("1.2.3.4") || IsVersionLikeDottedQuad("203.0.113.9") ||
        IsVersionLikeDottedQuad("10.0.19045")) {
        std::fprintf(stderr, "[FAIL] IsVersionLikeDottedQuad mismatch\n");
        return 5;
    }
    // The candidate helper keeps a leading "::" and drops a single leading ':'.
    if (IpLiteralCandidate("::ffff:203.0.113.9") != "::ffff:203.0.113.9" ||
        IpLiteralCandidate("  2001:db8::1,  ") != "2001:db8::1" ||
        IpLiteralCandidate(":203.0.113.9") != "203.0.113.9" ||
        IpLiteralCandidate("203.0.113.9:") != "203.0.113.9") {
        std::fprintf(stderr, "[FAIL] IpLiteralCandidate mismatch\n");
        return 6;
    }
    if (IpLiteralKind(IpLiteralCandidate("::ffff:203.0.113.9")) != "IPv6") {
        std::fprintf(stderr, "[FAIL] IPv4-mapped IPv6 literal was not recognised\n");
        return 7;
    }
    return 0;
}

} // namespace privateshot
