// Lists of complete names separated by commas or 'und'/'oder' ('Rafael Vogel, Lena Winkler und Jonas Sommer').
#pragma once
#include <string>
#include <vector>

#include "privateshot_inference.h"

namespace privateshot {

// 'und' / 'oder' / '&' ...: joins two list entries (names) and is never part of one
bool IsNameListConnector(const std::string& lw);

// Word of a salutation or closing that is capitalised at the start of a line ('Hallo Claudia,', 'Viele Grüße')
bool IsSalutationWord(const std::string& lw);

// Per-token facts about one image that FindNameListSpans() works on.
struct NameListInput {
    std::vector<char> person;  // name-shaped word that the person model marked as PER (no ORG/LOC)
    std::vector<char> taken;   // already decided by an earlier pass
    std::vector<char> comma;   // OCR word ends with a comma
    float adj_gap_multiplier = 2.1f;
};

// Splits one OCR line at commas and connectors. When at least two of the pieces end in two or more adjacent
// person words, every such word group is a complete name; any other line yields no span.
std::vector<std::vector<int>> FindNameListSpans(const std::vector<PS_Token>& tokens,
                                                const std::vector<std::string>& low_words,
                                                const std::vector<int>& line,
                                                const NameListInput& in);

// Returns 0 when the name list splitter behaves as specified.
int RunNameListSelfTest();
} // namespace privateshot
