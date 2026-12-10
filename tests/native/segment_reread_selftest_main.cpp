// Runs the second-reading step's self-test on any host with a C++17 compiler.
//
// The step needs no Windows: the bar boxes, the crop builder and the rule are
// pure C++, and the name-shape test is injected at every call site. The one
// symbol name_in_filename.cpp drags in - the engine's own word-table test -
// stands in here (same pattern as the scroll-stitch selftest main); this
// binary never calls the name rule's own self-test, and the rule checks inject
// their stub shape themselves. Built and run by tests/test_segment_reread.py;
// never part of PrivateShot.exe.

#include "segment_reread.h"

#include <cctype>
#include <cstring>
#include <string>

namespace privateshot {
// Shape only, no word table: title case with hyphen support, no abstract
// suffixes ('Bewerbung', 'Qndenliste' stay unshaped). The engine's real test
// owns the word lists on Windows; this stand-in exists so the file links.
bool IsNameShapeWord(const std::string& word) {
    if (word.size() < 3) return false;
    if (!std::isupper(static_cast<unsigned char>(word[0]))) return false;
    size_t stueck = 0;
    for (size_t i = 0; i <= word.size(); ++i) {
        const char c = (i < word.size()) ? word[i] : '-';
        if (c == '-') {
            if (i == stueck) return false;
            if (!std::isupper(static_cast<unsigned char>(word[stueck]))) return false;
            stueck = i + 1;
        } else if (i < word.size() && !std::isalpha(static_cast<unsigned char>(c))) {
            return false;
        }
    }
    static const char* const kSuffixe[] = {"ung", "heit", "keit", "schaft", "tion", "liste"};
    for (const char* suf : kSuffixe) {
        const size_t n = std::strlen(suf);
        if (word.size() >= n + 2 && word.compare(word.size() - n, n, suf) == 0) return false;
    }
    return true;
}
} // namespace privateshot

int main() { return privateshot::reread::RunSegmentRereadSelfTest(); }
