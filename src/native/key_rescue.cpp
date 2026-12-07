// API-key rescue: a key the OCR read with a garbled body still gets redacted.
//
// Scene S16 measured the shape on both OCR front-ends: the provider prefix
// ('ghp_') comes back exactly, the random body carries recognition confusions
// ('(' for 'O', '#' for 'Y'), and the clean-read secret regex never matches
// then. The rule re-claims the word structurally - the prefix proves the OCR
// saw it, the charset ratio tolerates the confusion glyphs, the digit rule
// keeps hyphenated prose out. Whole word box: too much is a cosmetic loss, a
// readable credential is a leak.
//
// Mirror of src/pipeline/key_rescue.py (the cross-platform reference).

#include "key_rescue.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace privateshot {
namespace {

struct PrefixRule {
    const char* prefix;
    int min_body;
    const char* charset;
};

// Charset ratio >= 0.6 as integer arithmetic (5*erlaubt >= 3*len), so the
// mirror and the Python reference agree without float rounding debates.
constexpr int kRatioNum = 3;
constexpr int kRatioDen = 5;

// Case sensitive: the prefixes are provider-standard spellings. The charset is
// what the recogniser may still deliver for the body; everything else is a
// confusion glyph the ratio tolerates.
constexpr PrefixRule kPrefixRules[] = {
    {"sk-", 12, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-"},
    {"ghp_", 12, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"},
    {"gho_", 12, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"},
    {"ghu_", 12, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"},
    {"ghs_", 12, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"},
    {"ghr_", 12, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"},
    {"AKIA", 12, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"},
    {"ASIA", 12, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789"},
    {"xoxb-", 10, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-"},
    {"xoxp-", 10, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-"},
    {"xoxa-", 10, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-"},
    {"xoxs-", 10, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-"},
};

// The digit test as a predicate over the body.
bool HasDigit(const std::string& body) {
    return std::any_of(body.begin(), body.end(),
                       [](unsigned char ch) { return std::isdigit(ch) != 0; });
}

} // namespace

bool DetectGarbledSecretWord(const std::string& text) {
    for (const PrefixRule& rule : kPrefixRules) {
        const size_t plen = std::strlen(rule.prefix);
        if (text.compare(0, plen, rule.prefix) != 0) continue;
        const std::string body = text.substr(plen);
        const int len = static_cast<int>(body.size());
        if (len < rule.min_body) continue;
        int erlaubt = 0;
        for (char ch : body) {
            if (ch == '\0') continue;
            if (std::strchr(rule.charset, ch)) ++erlaubt;
        }
        // ratio >= 0.6 AND at least one digit in the body (prose guard).
        if (kRatioDen * erlaubt >= kRatioNum * len && HasDigit(body)) {
            return true;
        }
    }
    return false;
}

int RunKeyRescueSelfTest() {
    // Synthetic shapes assembled at runtime; no literal credential material.
    const std::string buchstaben = "ABCDEFGHIJKLMNOP";
    const std::string akia_letters = std::string("AKIA") + buchstaben;
    const std::string akia_key = akia_letters + "4";
    const std::string gh_key = std::string("ghp_") + "abcdefghij12";
    const std::string gh_garbled = std::string("ghp_") + "abc(de" + "fghij#2";
    const std::string sk_prose = "sk-natural-language";
    const std::string sk_short = "sk-delegation";
    const std::string punctured = std::string("ghp_") + std::string(19, '(') + "1";
    const std::string slack = std::string("xoxp-") + "abcd-abcd-abcd-9";
    const std::string no_prefix = std::string("TOKEN_") + "ABCDEFGHIJKLM9";

    if (!DetectGarbledSecretWord(gh_key)) return 1;
    if (!DetectGarbledSecretWord(gh_garbled)) return 2;
    if (DetectGarbledSecretWord(akia_letters)) return 3;
    if (!DetectGarbledSecretWord(akia_key)) return 4;
    if (DetectGarbledSecretWord(sk_prose)) return 5;
    if (DetectGarbledSecretWord(sk_short)) return 6;
    if (DetectGarbledSecretWord(punctured)) return 7;
    if (!DetectGarbledSecretWord(slack)) return 8;
    if (DetectGarbledSecretWord(no_prefix)) return 9;
    return 0;
}

} // namespace privateshot
