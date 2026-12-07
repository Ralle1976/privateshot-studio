// Card number glued onto its label, and the shape of a printed card.
//
// Measured on the shipped Windows.Media.Ocr front-end: 'Kartennummer:' one pixel
// ahead of the card, or printed without a space, comes back as ONE word
// ('Kartennummer:5555', or with the group split: 'Kartennummer:55' '55'). The card
// rule started at a word that is only digits, so it produced no region and the
// whole number stayed readable in the redacted screenshot.
//
// The same recogniser splits a group ('1119' as '111 1' or as four single digits)
// and merges two ('5555 4444' as '55554444'). The shape test therefore walks the
// printed groups instead of counting four words of four digits.
//
// The functions are noinline on purpose. On MSVC 19.52.37029 the range-for that
// pushes a counter into a vector came back with WRONG code under /O2 and /O1
// ('5555-4444' came back as one group of eight) - the self-test caught it in the
// shipped binary. Outlined, the self-test runs the very code the engine calls;
// inlined into the self-test it would prove a different copy.
// Measured on this node (MSVC 14.52.37025): the same source gives the correct
// result at /O1 and /O2 with and without the attribute. The attribute therefore
// stays as cheap insurance for the compiler level that showed the defect - a
// wrong group size there means a wrong verdict, and it costs nothing measurable.
//
// Pure string logic: no Win32, no network DLLs.
// The cross-platform mirror is src/pipeline/pii_patterns.py::klebte_ziffern and
// src/pipeline/span_rules.py::_vierer_bloecke / _ist_kartenblock.

#include "card_glue.h"

#include <cctype>

namespace privateshot {
namespace {

// The longest digit run the card rule looks at, as before this module existed.
constexpr size_t kMaxRunChars = 24;

} // namespace

__declspec(noinline) bool ParseDigitRun(const std::string& word, std::string& out_digits,
                                        std::vector<int>& out_groups) {
    out_digits.clear();
    out_groups.clear();
    if (word.empty() || word.size() > kMaxRunChars) return false;
    out_digits.reserve(word.size());
    size_t gruppenstart = 0;
    for (size_t k = 0; k <= word.size(); ++k) {
        // Past the end stands a separator: it closes the last group.
        const bool am_ende = k == word.size();
        const unsigned char c = am_ende ? '-' : static_cast<unsigned char>(word[k]);
        if (std::isdigit(c) != 0) {
            out_digits.push_back(static_cast<char>(c));
        } else if (c == '-') {
            const size_t laenge = k - gruppenstart;
            if (laenge > 0) out_groups.push_back(static_cast<int>(laenge));
            gruppenstart = k + 1;
        } else {
            out_digits.clear();
            return false;
        }
    }
    return !out_digits.empty();
}

__declspec(noinline) bool SplitGluedDigitRun(const std::string& word, std::string& out_label,
                                             std::string& out_run) {
    out_label.clear();
    out_run.clear();
    size_t ende = word.size();
    while (ende > 0) {
        const unsigned char c = static_cast<unsigned char>(word[ende - 1]);
        if (c != '-' && std::isdigit(c) == 0) break;
        --ende;
    }
    if (ende == 0 || ende == word.size()) return false;
    out_run = word.substr(ende);
    out_label = word.substr(0, ende);

    // One digit is enough: the card verdict over the whole run decides, and the
    // recogniser also splits the glued group ('Kartennummer:55' '55').
    bool ziffer = false;
    for (char c : out_run) {
        if (std::isdigit(static_cast<unsigned char>(c)) != 0) ziffer = true;
    }
    if (!ziffer) return false;

    // Digits and punctuation are ASCII, so every non-ASCII code point of the label
    // counts as a letter (a UTF-8 lead byte starts one; continuation bytes skip).
    for (size_t k = 0; k < out_label.size(); ++k) {
        const unsigned char c = static_cast<unsigned char>(out_label[k]);
        if (c >= 0xC0) return true;
        if (c < 0x80 && std::isalpha(c) != 0) return true;
    }
    return false;
}

__declspec(noinline) bool IsCardShape(const std::string& digits, const std::vector<int>& groups) {
    // One unbroken run of sixteen digits prints its groups nowhere: the checksum
    // alone decides it, as before.
    if (digits.size() != 16 || groups.size() < 2) return false;
    int offen = 0;
    for (int g : groups) {
        if (g <= 0) return false;
        if (g % 4 == 0) {
            if (offen != 0) return false;
            continue;
        }
        offen += g;
        if (offen > 4) return false;
        if (offen == 4) offen = 0;
    }
    return offen == 0;
}

int RunCardGlueSelfTest() {
    std::string label;
    std::string run;
    if (!SplitGluedDigitRun("kartennummer:5555", label, run) || label != "kartennummer:" || run != "5555") return 1;
    if (!SplitGluedDigitRun("guthabenkarte5555-4444", label, run) || label != "guthabenkarte" || run != "5555-4444") return 2;
    if (!SplitGluedDigitRun("nr:5555", label, run) || label != "nr:" || run != "5555") return 3;        // two letters name it too
    if (!SplitGluedDigitRun("kartennummer:55", label, run) || run != "55") return 4;                     // the split group
    if (!SplitGluedDigitRun("k\303\244rte:5555", label, run) || label != "k\303\244rte:" || run != "5555") return 5;
    if (SplitGluedDigitRun("5555444433331111", label, run)) return 6;      // no label
    if (SplitGluedDigitRun("5555-", label, run)) return 7;
    if (SplitGluedDigitRun("rechnung:", label, run)) return 8;             // no digit
    if (SplitGluedDigitRun(":5555", label, run)) return 9;                 // no letter
    if (SplitGluedDigitRun("x-ray-", label, run)) return 10;               // hyphens only

    std::string ziffern;
    std::vector<int> gruppen;
    if (!ParseDigitRun("5555-4444", ziffern, gruppen) || ziffern != "55554444" || gruppen != std::vector<int>({4, 4})) return 11;
    if (!ParseDigitRun("4012-8888-8888-1881", ziffern, gruppen) || ziffern != "4012888888881881" ||
        gruppen != std::vector<int>({4, 4, 4, 4})) return 12;
    if (!ParseDigitRun("-5555", ziffern, gruppen) || ziffern != "5555" || gruppen != std::vector<int>({4})) return 13;
    if (!ParseDigitRun("5555-", ziffern, gruppen) || gruppen != std::vector<int>({4})) return 14;
    if (!ParseDigitRun("55--44", ziffern, gruppen) || ziffern != "5544" || gruppen != std::vector<int>({2, 2})) return 15;
    if (!ParseDigitRun("1111", ziffern, gruppen) || gruppen != std::vector<int>({4})) return 16;
    if (ParseDigitRun("5555 4444", ziffern, gruppen) || ParseDigitRun("5555x", ziffern, gruppen) ||
        ParseDigitRun("", ziffern, gruppen) || ParseDigitRun("-", ziffern, gruppen)) return 17;
    if (ParseDigitRun("1234567890123456789012345", ziffern, gruppen)) return 18;  // 25 characters
    if (!ParseDigitRun("123456789012345678901234", ziffern, gruppen)) return 19;   // 24 are still looked at

    // Sixteen digits assembled at runtime; the shape does not depend on the value.
    const std::string block = "1234";
    const std::string sechzehn = block + block + block + block;
    if (!IsCardShape(sechzehn, {4, 4, 4, 4})) return 20;
    if (!IsCardShape(sechzehn, {12, 4})) return 21;
    if (!IsCardShape(sechzehn, {4, 12})) return 22;
    if (!IsCardShape(sechzehn, {8, 8})) return 23;
    if (!IsCardShape(sechzehn, {4, 4, 4, 1, 1, 1, 1})) return 24;
    if (!IsCardShape(sechzehn, {4, 4, 4, 3, 1})) return 25;
    if (!IsCardShape(sechzehn, {4, 4, 4, 2, 1, 1})) return 26;
    if (!IsCardShape(sechzehn, {2, 2, 4, 4, 4})) return 27;     // a split glued group
    if (IsCardShape(sechzehn, {16})) return 28;                 // no printed group, no shape
    if (IsCardShape(sechzehn, {4, 4, 4, 5, 1})) return 29;
    if (IsCardShape(sechzehn, {2, 4, 4, 4, 2})) return 30;
    if (IsCardShape(block + block + block, {4, 4, 4})) return 31;
    if (IsCardShape(sechzehn, {})) return 32;
    return 0;
}

} // namespace privateshot
