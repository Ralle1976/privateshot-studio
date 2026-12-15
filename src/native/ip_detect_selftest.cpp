// Self-test of the IP recogniser, run by `PrivateShot.exe --self-test`.
// It has its own file only to keep the recogniser small enough to read at once.
#include "ip_detect.h"

#include <cstdio>
#include <string>

namespace privateshot {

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
        // Quads of four single digits led by 0 or 1 that are addresses: one built only from 0 and 1
        // that ends in 1, and one that repeats its first digit three times.
        {"0.0.0.1", "IPv4"},
        {"0.0.0.5", "IPv4"},
        {"0.0.0.1:53", "IPv4"},
        {"[0.0.0.1]:443", "IPv4"},
        {"0.1.0.0", ""},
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
    with_loopback.exclude_loopback = false;
    // Every bracket in front of the literal is punctuation around it, also when it is unclosed.
    if (IpLiteralKind("127.0.0.1", with_loopback) != "IPv4" ||
        IpLiteralKind("::1", with_loopback) != "IPv6" ||
        IpLiteralKind("[[::1", with_loopback) != "IPv6" ||
        IpLiteralKind("[::1", with_loopback) != "IPv6") {
        std::fprintf(stderr, "[FAIL] loopback address was not accepted when excluded\n");
        return 4;
    }
    if (!IsVersionLikeDottedQuad("1.2.3.4") || IsVersionLikeDottedQuad("203.0.113.9") ||
        IsVersionLikeDottedQuad("12.0.19045") || IsVersionLikeDottedQuad("0.0.0.1") ||
        IsVersionLikeDottedQuad("0.0.0.5") || !IsVersionLikeDottedQuad("0.1.0.0")) {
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
    // A word that ends in "version" right in front of a bare quad names a software version. The quad
    // alone, with a port, behind any other word (abbreviation, product word, host word, or the cue
    // one word away) stays an address.
    if (IpTokenKind("2.3.4.5", "2.3.4.5", "version") != "" ||
        IpTokenKind("2.3.4.5", "2.3.4.5", "app-version") != "" ||
        IpTokenKind("2.3.4.5", "2.3.4.5", "firmware-version") != "" ||
        IpTokenKind("2.3.4.5", "2.3.4.5", "programmversion") != "" ||
        IpTokenKind("2.3.4.5", "2.3.4.5", "") != "IPv4" ||
        IpTokenKind("2.3.4.5:8443", "2.3.4.5:8443", "version") != "IPv4" ||
        IpTokenKind("203.0.113.9", "203.0.113.9", "v") != "IPv4" ||
        IpTokenKind("203.0.113.9", "203.0.113.9", "rev") != "IPv4" ||
        IpTokenKind("203.0.113.9", "203.0.113.9", "kernel") != "IPv4" ||
        IpTokenKind("203.0.113.9", "203.0.113.9", "firmware") != "IPv4" ||
        IpTokenKind("203.0.113.9", "203.0.113.9", "build") != "IPv4" ||
        IpTokenKind("203.0.113.9", "203.0.113.9", "release") != "IPv4" ||
        IpTokenKind("2.3.4.5", "2.3.4.5", "of") != "IPv4") {
        std::fprintf(stderr, "[FAIL] IpTokenKind version context mismatch\n");
        return 8;
    }
    IpDetectPolicy with_context;
    with_context.exclude_version_context = false;
    if (IpTokenKind("2.3.4.5", "2.3.4.5", "version", with_context) != "IPv4") {
        std::fprintf(stderr, "[FAIL] version context was not ignored when excluded\n");
        return 9;
    }
    // "[host]:port" is how a URL prints an IP endpoint. Only a valid port may follow the closing
    // bracket, and the policy applies to the host inside.
    if (IpLiteralKind("[2001:db8::1]:443") != "IPv6" ||
        IpLiteralKind("[203.0.113.9]:443") != "IPv4" ||
        IpLiteralKind("[2001:db8::1]:0") != "" ||
        IpLiteralKind("[2001:db8::1]:65536") != "" ||
        IpLiteralKind("[2001:db8::1]:443/x") != "" ||
        IpLiteralKind("[1.2.3.4]:80") != "" ||
        IpLiteralKind("[127.0.0.1]:8080") != "" ||
        IpLiteralKind("[::1]:443") != "" ||
        IpLiteralKind("[ 203.0.113.9]:443") != "IPv4" ||
        // The token cleaner cuts a leading "::" after the bracket, so only this branch reads it.
        IpLiteralKind("[::ffff:203.0.113.9") != "IPv6" ||
        // Every bracket in front of the literal is punctuation around it.
        IpLiteralKind("[[203.0.113.9") != "IPv4") {
        std::fprintf(stderr, "[FAIL] bracketed literal mismatch\n");
        return 10;
    }
    // The token cleaner leaves the closing bracket in the middle of the word, so the recogniser
    // reads a bracketed literal from the printed text.
    if (IpLiteralCandidate("[2001:db8::1]:443,") != "[2001:db8::1]:443" ||
        IpTokenKind("2001:db8::1]:443", "[2001:db8::1]:443", "version") != "IPv6" ||
        IpTokenKind("203.0.113.9]:443", "[203.0.113.9]:443", "") != "IPv4" ||
        IpLiteralCandidate("198.51.100.7]") != "198.51.100.7") {
        std::fprintf(stderr, "[FAIL] bracketed candidate mismatch\n");
        return 11;
    }
    // A URL is judged by its host alone, and the word printed in front of it is no cue.
    if (IpLiteralKind("https://192.0.2.5/admin") != "IPv4" ||
        IpLiteralKind("http://203.0.113.9:8080/x") != "IPv4" ||
        IpLiteralKind("https://[2001:db8::1]:443/admin") != "IPv6" ||
        IpLiteralKind("https://user:pw@192.0.2.5/") != "IPv4" ||
        IpLiteralKind("https://server/192.0.2.5") != "" ||
        IpLiteralKind("https://192.0.2.5:0/") != "" ||
        IpLiteralKind("https://") != "" ||
        IpTokenKind("https://192.0.2.5/admin", "https://192.0.2.5/admin", "Version") != "IPv4" ||
        IpTokenKind("https://5.15.0.56", "(https://5.15.0.56/)", "Version") != "IPv4") {
        std::fprintf(stderr, "[FAIL] URL host mismatch\n");
        return 12;
    }
    // The engine's own label rule leaves a word with a second separator alone
    // ("Host:192.0.2.5:443"), so the token verdict reads the literal behind the label. The whole
    // literal is read first, and a label ending in "version" is the cue word of a bare quad.
    if (IpTokenKind("Host:198.51.100.7:443", "Host:198.51.100.7:443", "") != "IPv4" ||
        IpTokenKind("Host:2001:db8::1", "Host:2001:db8::1", "") != "IPv6" ||
        IpTokenKind("ip=[2001:db8::1]:443", "ip=[2001:db8::1]:443", "") != "IPv6" ||
        IpTokenKind("mailto:192.0.2.5", "mailto:192.0.2.5", "") != "IPv4" ||
        IpTokenKind("Version:5.15.0.56", "Version:5.15.0.56", "") != "" ||
        IpTokenKind("version=5.15.0.56", "version=5.15.0.56", "") != "" ||
        IpTokenKind("5.15.0.56", "5.15.0.56", "version=") != "" ||
        IpTokenKind("2.3.4.5:8443", "2.3.4.5:8443", "version=") != "IPv4" ||
        IpTokenKind("dead:beef::1", "dead:beef::1", "") != "IPv6" ||
        IpTokenKind("ab::1", "ab::1", "") != "IPv6" ||
        IpTokenKind("x:192.0.2.5", "x:192.0.2.5", "") != "" ||
        IpTokenKind("ab:cd:192.0.2.5", "ab:cd:192.0.2.5", "") != "" ||
        IpTokenKind("ab:12:30", "ab:12:30", "") != "" ||
        // A bracket around the quad is punctuation around a version as well; a port behind the
        // closing bracket makes it a service address.
        IpTokenKind("Version=[2.3.4.5]", "Version=[2.3.4.5]", "") != "" ||
        IpTokenKind("Version=[2.3.4.5", "Version=[2.3.4.5", "") != "" ||
        IpTokenKind("App-Version=[5.15.0.56]", "App-Version=[5.15.0.56]", "") != "" ||
        IpTokenKind("Version=[2.3.4.5]:80", "Version=[2.3.4.5]:80", "") != "IPv4") {
        std::fprintf(stderr, "[FAIL] IpTokenKind glued label mismatch\n");
        return 13;
    }
    // A character outside ASCII belongs to the label, as in the engine's own label rule. Only
    // ASCII letters count, and two of them name a label.
    if (IpTokenKind("Größe:198.51.100.7:443", "Größe:198.51.100.7:443", "") != "IPv4" ||
        IpTokenKind("Gerät=[2001:db8::1]:443", "Gerät=[2001:db8::1]:443", "") != "IPv6" ||
        IpTokenKind("Größe-version=2.3.4.5", "Größe-version=2.3.4.5", "") != "" ||
        IpTokenKind("Ö:192.0.2.5", "Ö:192.0.2.5", "") != "") {
        std::fprintf(stderr, "[FAIL] IpTokenKind label with a character outside ASCII\n");
        return 14;
    }
    // A digit belongs to the label here ("srv01:192.0.2.5", "IPv6:2001:db8::1"), unlike in the
    // engine's own label rule: behind the label there must be an address. Two ASCII letters still
    // name the label, and the version rules apply to the literal behind it.
    if (IpTokenKind("srv01:192.0.2.5", "srv01:192.0.2.5", "") != "IPv4" ||
        IpTokenKind("srv01:192.0.2.5:443", "srv01:192.0.2.5:443", "") != "IPv4" ||
        IpTokenKind("IPv6:2001:db8::1", "IPv6:2001:db8::1", "") != "IPv6" ||
        IpTokenKind("v4:192.0.2.5", "v4:192.0.2.5", "") != "" ||
        IpTokenKind("2026:192.0.2.5", "2026:192.0.2.5", "") != "" ||
        IpTokenKind("srv01:1.2.3.4", "srv01:1.2.3.4", "") != "") {
        std::fprintf(stderr, "[FAIL] IpTokenKind label with a digit\n");
        return 15;
    }
    // An address with a path behind it ("192.0.2.5/admin", "192.0.2.0/24") is judged by its host, at
    // the start of the word and behind a glued label alike. The same holds for a remark in brackets
    // printed without a space ("192.0.2.5(Preferred)"), the way ipconfig prints the address it works
    // with. A URL keeps being judged by its host only, the version word still wins in front of a
    // bare quad, and a version-shaped quad stays what it is.
    if (IpTokenKind("192.0.2.5/admin", "192.0.2.5/admin", "") != "IPv4" ||
        IpTokenKind("192.0.2.5:8080/x", "192.0.2.5:8080/x", "") != "IPv4" ||
        IpTokenKind("192.0.2.5/admin", "//192.0.2.5/admin", "") != "IPv4" ||
        IpTokenKind("192.0.2.5", "192.0.2.5/", "") != "IPv4" ||
        IpTokenKind("2001:db8::1/admin", "2001:db8::1/admin", "") != "IPv6" ||
        IpTokenKind("192.0.2.0/24", "192.0.2.0/24", "") != "IPv4" ||
        IpTokenKind("2001:db8::1]:443/x", "[2001:db8::1]:443/x", "") != "IPv6" ||
        IpTokenKind("Host=192.0.2.5/admin", "Host=192.0.2.5/admin", "") != "IPv4" ||
        IpTokenKind("Host:192.0.2.5/admin", "Host:192.0.2.5/admin", "") != "IPv4" ||
        IpTokenKind("5.15.0.56/x64", "5.15.0.56/x64", "version") != "" ||
        IpTokenKind("5.15.0.56/x64", "5.15.0.56/x64", "version=") != "" ||
        IpTokenKind("Version=5.15.0.56/x64", "Version=5.15.0.56/x64", "") != "" ||
        IpTokenKind("https://server/192.0.2.5", "https://server/192.0.2.5", "") != "" ||
        IpTokenKind("https://server/2.3.4.5/x", "https://server/2.3.4.5/x", "") != "" ||
        IpTokenKind("server/192.0.2.5", "server/192.0.2.5", "") != "" ||
        IpTokenKind("lib/192.0.2.5/admin", "lib/192.0.2.5/admin", "") != "" ||
        IpTokenKind("1.2.3.4/5", "1.2.3.4/5", "") != "" ||
        IpTokenKind("192.0.2.5(Preferred)", "192.0.2.5(Preferred)", "") != "IPv4" ||
        IpTokenKind("192.0.2.5(Preferred", "192.0.2.5(Preferred)", "") != "IPv4" ||
        IpTokenKind("2001:db8::1(Preferred)", "2001:db8::1(Preferred)", "") != "IPv6" ||
        IpTokenKind("Host:192.0.2.5(Preferred)", "Host:192.0.2.5(Preferred)", "") != "IPv4" ||
        IpTokenKind("5.15.0.56(x64)", "5.15.0.56(x64)", "version") != "" ||
        IpTokenKind("1.2.3.4(x64)", "1.2.3.4(x64)", "") != "") {
        std::fprintf(stderr, "[FAIL] IpTokenKind path behind the host\n");
        return 16;
    }
    // A login names its host behind the '@': the target of ssh and scp ("user@192.0.2.5",
    // "root@203.0.113.5:/etc/config"), a shell prompt ("user@192.0.2.5:~$") and a bracketed IPv6
    // literal ("user@[2001:db8::1]:22"). Windows prints a share as a network path. A number
    // behind the colon is a port and must be valid; anything else behind it is a path, a prompt
    // or reading noise inside a port, and the host stays an address. A named host is no address,
    // and a URL is judged by its host alone.
    if (IpTokenKind("user@192.0.2.5", "user@192.0.2.5", "") != "IPv4" ||
        IpTokenKind("user@2001:db8::1", "user@2001:db8::1", "") != "IPv6" ||
        IpTokenKind("user@[2001:db8::1]", "user@[2001:db8::1]", "") != "IPv6" ||
        IpTokenKind("user@[2001:db8::1]:22", "user@[2001:db8::1]:22", "") != "IPv6" ||
        IpTokenKind("user@192.0.2.5:22", "user@192.0.2.5:22", "") != "IPv4" ||
        IpTokenKind("root@203.0.113.5:/etc/config", "root@203.0.113.5:/etc/config", "") != "IPv4" ||
        IpTokenKind("user@192.0.2.5:~$", "user@192.0.2.5:~$", "") != "IPv4" ||
        IpTokenKind("user@192.0.2.5:22a", "user@192.0.2.5:22a", "") != "IPv4" ||
        IpTokenKind("user@192.0.2.5:", "user@192.0.2.5:", "") != "IPv4" ||
        IpTokenKind("user@[2001:db8::1]:~", "user@[2001:db8::1]:~", "") != "IPv6" ||
        IpTokenKind("user@[2001:db8::1]:~/src", "user@[2001:db8::1]:~/src", "") != "IPv6" ||
        IpTokenKind("Host:admin@198.51.100.7", "Host:admin@198.51.100.7", "") != "IPv4" ||
        IpTokenKind("user.name+tag@192.0.2.5", "user.name+tag@192.0.2.5", "") != "IPv4" ||
        IpTokenKind("\\\\192.0.2.5\\share", "\\\\192.0.2.5\\share", "") != "IPv4" ||
        IpTokenKind("\\\\192.0.2.5", "\\\\192.0.2.5", "") != "IPv4" ||
        IpTokenKind("version@5.15.0.56", "version@5.15.0.56", "") != "" ||
        // A login needs a name, and a version-shaped quad behind it stays one.
        IpTokenKind("@192.0.2.5", "@192.0.2.5", "") != "" ||
        IpTokenKind("pkg@1.2.3.4", "pkg@1.2.3.4", "") != "" ||
        IpTokenKind("user@192.0.2.5:0", "user@192.0.2.5:0", "") != "" ||
        IpTokenKind("user@192.0.2.5:99999", "user@192.0.2.5:99999", "") != "" ||
        IpTokenKind("user@server", "user@server", "") != "" ||
        IpTokenKind("user@server:/etc/config", "user@server:/etc/config", "") != "" ||
        IpTokenKind("name@192.0.2.5.example", "name@192.0.2.5.example", "") != "" ||
        IpTokenKind("https://user@192.0.2.5:0/", "https://user@192.0.2.5:0/", "") != "" ||
        IpTokenKind("\\\\server\\share", "\\\\server\\share", "") != "" ||
        IpTokenKind("user@[2001:db8::1]x", "user@[2001:db8::1]x", "") != "" ||
        IpTokenKind("user@[192.0.2.5:abc", "user@[192.0.2.5:abc", "") != "" ||
        IpTokenKind("root@203.0.113.5's", "root@203.0.113.5's", "") != "") {
        std::fprintf(stderr, "[FAIL] IpTokenKind login and network path\n");
        return 17;
    }
    // The text recognition reads a zero as another sign: 'e', 'ø' or 'Ø' in Consolas, '@' in
    // Cascadia Mono, 'o' and 'O' in Courier New. Inside the digit groups of a literal each counts
    // as a zero - in a hextet all but 'e', which is a hex digit there - and the version rules apply
    // to the digits read that way. The '@' between a login and its host stays a separator, so
    // every '@' of the word except one at its start is tried. The literal alone follows the same
    // rule. An unreadable glyph (U+FFFD) is not a digit.
    if (IpTokenKind("192.Ø.2.5(Preferred)", "192.Ø.2.5(Preferred)", "") != "IPv4" ||
        IpTokenKind("user@192.ø.2.5", "user@192.ø.2.5", "") != "IPv4" ||
        IpTokenKind("192.e.2.5(Preferred)", "192.e.2.5(Preferred)", "") != "IPv4" ||
        IpTokenKind("192.O.2.5", "192.O.2.5", "") != "IPv4" ||
        IpTokenKind("198.51.1@@.7:443", "198.51.1@@.7:443", "") != "IPv4" ||
        IpTokenKind("user@2@3.@.113.5", "user@2@3.@.113.5", "") != "IPv4" ||
        IpTokenKind("root@2@3.@.113.5:/etc/config", "root@2@3.@.113.5:/etc/config", "") != "IPv4" ||
        IpTokenKind("2@@1:db8::1", "2@@1:db8::1", "") != "IPv6" ||
        IpTokenKind("1.Ø.3.4", "1.Ø.3.4", "") != "" ||
        IpTokenKind("1.e.3.4", "1.e.3.4", "") != "" ||
        IpTokenKind("127.e.e.1", "127.e.e.1", "") != "" ||
        IpTokenKind("O2.11.3.4", "O2.11.3.4", "") != "" ||
        IpTokenKind("2.Ø.3.4", "2.Ø.3.4", "version") != "" ||
        IpTokenKind("user@1.e.3.4", "user@1.e.3.4", "") != "" ||
        IpTokenKind("versi@n@2.3.4.5", "versi@n@2.3.4.5", "") != "IPv4" ||
        IpTokenKind("1.\uFFFD.3.4", "1.\uFFFD.3.4", "") != "" ||
        IpTokenKind("192.e.2.5", "192.e.2.5", "") != "IPv4" ||
        IpLiteralKind("192.\uFFFD.2.5") != "") {
        std::fprintf(stderr, "[FAIL] IpTokenKind zero read as another sign\n");
        return 18;
    }
    // The last group of an IPv6 literal is read the same way, 'e' stays a hex digit in a hextet,
    // and a port behind a login is read with the lookalikes before it is judged: an invalid one
    // hides the address, as it does without a login. A sign that is no digit behind the colon is
    // reading noise. A word that starts with '@' is read from a later '@', and a letter in front
    // of the '@' leaves neither a login nor a label.
    if (IpTokenKind("2001:db8::ø", "2001:db8::ø", "") != "IPv6" ||
        IpTokenKind("2001:db8::O%eth0", "2001:db8::O%eth0", "") != "IPv6" ||
        IpTokenKind("::o", "::o", "") != "IPv6" ||
        IpTokenKind("[2@@1:db8::@]:443", "[2@@1:db8::@]:443", "") != "IPv6" ||
        IpTokenKind("2001:dbe::1", "2001:dbe::1", "") != "IPv6" ||
        IpTokenKind("[2001:db8::e]:443", "[2001:db8::e]:443", "") != "IPv6" ||
        IpTokenKind("user@192.e.2.5:8@443", "user@192.e.2.5:8@443", "") != "" ||
        IpTokenKind("192.e.2.5:8@443", "192.e.2.5:8@443", "") != "" ||
        IpTokenKind("198.51.1@@.7:@@", "198.51.1@@.7:@@", "") != "" ||
        IpTokenKind("user@192.0.2.5:²", "user@192.0.2.5:²", "") != "IPv4" ||
        IpTokenKind("@user@192.0.2.5", "@user@192.0.2.5", "") != "IPv4" ||
        IpTokenKind("@2@3.@.113.5", "@2@3.@.113.5", "") != "IPv4" ||
        IpTokenKind("admin@@203.0.113.5", "admin@@203.0.113.5", "") != "IPv4" ||
        IpTokenKind("H@st:198.51.100.7:443", "H@st:198.51.100.7:443", "") != "") {
        std::fprintf(stderr, "[FAIL] IpTokenKind lookalike in the last group and behind a login\n");
        return 19;
    }
    // Pieces of one literal that the text recognition printed apart are read as one word, each
    // piece without the signs around it and with its dot and its colon: '192.', '@.', '2',
    // '.5(Preferred)'. A label printed in front of the literal is not read as part of it, a login
    // and a network path are read from the pieces as from one word, and a bare quad behind a word
    // that ends in 'version' stays a version. Where the recognition cut the gap marker of an IPv6
    // literal in two ('db8::' + ':1'), the colons that meet are one "::". A remark in brackets
    // printed without a space behind the literal stays on its last piece ('.5(Preferred'): the
    // verdict cuts it where it judges the host.
    if (IpPiece(" .5(Preferred) ") != ".5(Preferred" ||
        IpPiece(" 2.5: ") != "2.5:" ||
        IpPiece("(192.") != "192." ||
        IpPiece(" , ") != "" ||
        IpPiecesKind({"192.", "@.", "2", ".5(Preferred)"}, "") != "IPv4" ||
        IpPiecesKind({"192.", "@.", " 2.5:", "8443"}, "") != "IPv4" ||
        IpPiecesKind({"198.51.100.", "7:8443"}, "") != "IPv4" ||
        IpPiecesKind({"2001:", "db8:", ":", "1"}, "") != "IPv6" ||
        IpPiecesKind({"2@@1:db8::", "::", ":1"}, "") != "IPv6" ||
        IpPiecesKind({"admin@", "198.51.100.7"}, "") != "IPv4" ||
        IpPiecesKind({"root@", "203.0.113.5:", "etc", "config"}, "") != "IPv4" ||
        IpPiecesKind({"pkg@", "1.2.3.4"}, "") != "" ||
        IpPiecesKind({"\\\\192.0.2.5\\", "share"}, "") != "IPv4" ||
        IpPiecesKind({"https:", "//192.0.2.5/admin"}, "") != "IPv4" ||
        IpPiecesKind({"Host:", "192.0.2.5"}, "") != "" ||
        IpPiecesKind({"Version", "2.3.4.5"}, "") != "" ||
        IpPiecesKind({"2.Ø.3.4"}, "version") != "" ||
        IpPiecesKind({"2.Ø.3.4"}, "server") != "IPv4" ||
        IpPiecesKind({"2.Ø.3.4:443"}, "version") != "IPv4") {
        std::fprintf(stderr, "[FAIL] IpPiecesKind pieces of one literal\n");
        return 20;
    }
    // Where a piece starts a literal: the engine joins pieces over a space and over the end of a
    // line only behind such a piece. A URL; a login with two letters in front of its '@'; a piece
    // that ends in a dot or a colon behind two digit groups. The item of a numbered list ('10.')
    // starts none, and neither does a URL the recognition cut behind its scheme ('https:' +
    // '//192.0.2.5/admin'): a scheme alone reads like a label ('Version:'), and those pieces are
    // joined only where they touch. In a URL the text behind the last '@' is the host only when it
    // is a literal: a zero the recognition read as '@' is no login.
    if (IpPieceStartsLiteral("https:") || IpPieceStartsLiteral("//192.") ||
        !IpPieceStartsLiteral("admin@") || IpPieceStartsLiteral("1@") || IpPieceStartsLiteral("@") ||
        IpPieceStartsLiteral("a@") || IpPieceStartsLiteral("admin") ||
        !IpPieceStartsLiteral("198.51.100.") || !IpPieceStartsLiteral("2001:db8::") ||
        !IpPieceStartsLiteral("2.5:") || IpPieceStartsLiteral("192.") || IpPieceStartsLiteral("10.") ||
        IpPieceStartsLiteral("db8:") || IpPieceStartsLiteral("Version:") || IpPieceStartsLiteral("") ||
        IpLiteralKind("https://192.@.2.5/admin") != "IPv4" ||
        IpLiteralKind("https://user:pw@192.0.2.5/") != "IPv4" ||
        IpLiteralKind("https://user@[2001:db8::1]:443/") != "IPv6" ||
        IpLiteralKind("https://pkg@1.2.3.4/") != "" ||
        IpLiteralKind("https://user@127.0.0.1/") != "") {
        std::fprintf(stderr, "[FAIL] IpPieceStartsLiteral and the '@' of a URL\n");
        return 21;
    }
    return 0;
}

} // namespace privateshot
