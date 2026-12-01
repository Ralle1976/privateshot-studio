#include "name_list.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <iostream>
#include <unordered_set>

namespace privateshot {

bool IsNameListConnector(const std::string& lw) {
    return lw == "und" || lw == "oder" || lw == "sowie" || lw == "bzw" || lw == "&" || lw == "and" || lw == "or";
}

bool IsSalutationWord(const std::string& lw) {
    // compared with the folded lower-case form (NormalizeUtf8German: 'Grüße' -> 'gruesse')
    static const std::unordered_set<std::string> s = {
        "hallo", "hi", "hey", "hello", "hola", "liebe", "lieber", "guten", "dear", "danke",
        "viele", "freundlichen", "herzlichen", "besten", "sch\u00F6nen", "schoenen", "gr\u00FC\u00DFe", "gruesse", "gruessen",
        "mfg", "vg", "regards", "sincerely", "cheers", "thanks", "thank"
    };
    return s.count(lw) > 0;
}

namespace {

// Trailing run of adjacent person words of a piece ('... angemeldet: Rafael Vogel,' -> 'Rafael Vogel')
std::vector<int> TrailingPersonRun(const std::vector<PS_Token>& tokens, const std::vector<int>& piece, const NameListInput& in) {
    std::vector<int> run;
    for (size_t k = piece.size(); k > 0; --k) {
        int t = piece[k - 1];
        if (!in.person[t] || in.taken[t]) break;
        if (!run.empty()) {
            int nx = run.front();
            int g = tokens[nx].x - tokens[t].x2();
            int lim = std::max(28, static_cast<int>(std::round(tokens[t].h * in.adj_gap_multiplier)));
            if (tokens[nx].block_id != tokens[t].block_id || g < 0 || g > lim) break;
        }
        run.insert(run.begin(), t);
    }
    return run;
}
} // namespace

std::vector<std::vector<int>> FindNameListSpans(const std::vector<PS_Token>& tokens,
                                                const std::vector<std::string>& low_words,
                                                const std::vector<int>& line,
                                                const NameListInput& in) {
    std::vector<std::vector<int>> pieces(1);
    for (int t : line) {
        if (IsNameListConnector(low_words[t])) {
            if (!pieces.back().empty()) pieces.emplace_back();
            continue;
        }
        pieces.back().push_back(t);
        if (in.comma[t] && t != line.back()) pieces.emplace_back();
    }

    std::vector<std::vector<int>> spans;
    for (const auto& piece : pieces) {
        std::vector<int> run = TrailingPersonRun(tokens, piece, in);
        if (run.size() < 2) continue;
        // up to three words ('Hans Peter Müller'); a longer run ends in a two-word name
        size_t keep = run.size() <= 3 ? run.size() : 2;
        spans.emplace_back(run.end() - static_cast<std::ptrdiff_t>(keep), run.end());
    }
    // one two-word group alone is no list: Pass B decides about it ('Rafael Vogel, Stefan')
    if (spans.size() < 2) spans.clear();
    return spans;
}

int RunNameListSelfTest() {
    // Runs the splitter on one synthetic line. Every word is 40 px wide with a 6 px gap (inside the
    // adjacency limit of max(28, 14 * 2.1) px); `person` marks the words the person model confirmed.
    auto spans_of = [](const std::vector<std::string>& words, const std::vector<char>& person, const std::vector<char>& taken) {
        std::vector<PS_Token> tokens;
        std::vector<std::string> low;
        NameListInput in;
        for (const auto& w : words) {
            std::string lw;
            for (unsigned char c : w) if (c != ',' && c != '.' && c != ':') lw.push_back(static_cast<char>(std::tolower(c)));
            tokens.push_back({static_cast<int>(tokens.size()), w, 46 * static_cast<int>(tokens.size()), 30, 40, 14, 0.96f, 0, 0});
            low.push_back(lw);
        }
        for (size_t i = 0; i < words.size(); ++i) {
            in.person.push_back(person[i] ? 1 : 0);
            in.taken.push_back((taken.size() > i && taken[i]) ? 1 : 0);
            in.comma.push_back(!words[i].empty() && words[i].back() == ',' ? 1 : 0);
        }
        std::vector<int> line(words.size());
        for (size_t i = 0; i < words.size(); ++i) line[i] = static_cast<int>(i);
        std::vector<std::string> out;
        for (const auto& sp : FindNameListSpans(tokens, low, line, in)) {
            std::string j;
            for (int t : sp) j += (j.empty() ? "" : " ") + words[t];
            out.push_back(j);
        }
        return out;
    };
    int fails = 0;
    auto expect = [&](const char* what, const std::vector<std::string>& got, const std::vector<std::string>& want) {
        if (got == want) return;
        ++fails;
        std::cerr << "[FAIL] name list: " << what << " -> got";
        for (const auto& g : got) std::cerr << " '" << g << "'";
        std::cerr << ", want";
        for (const auto& w : want) std::cerr << " '" << w << "'";
        std::cerr << "\n";
    };

    expect("comma list", spans_of({"Rafael", "Vogel,", "Lena", "Winkler,", "Jonas", "Sommer,"}, {1, 1, 1, 1, 1, 1}, {}),
           {"Rafael Vogel,", "Lena Winkler,", "Jonas Sommer,"});
    expect("closing 'und' group", spans_of({"Nina", "Hartmann,", "Oskar", "Winter", "und", "Ida", "Rosenkranz."}, {1, 1, 1, 1, 0, 1, 1}, {}),
           {"Nina Hartmann,", "Oskar Winter", "Ida Rosenkranz."});
    expect("product list is not a name list", spans_of({"Microsoft", "Windows,", "Apple", "macOS"}, {0, 0, 0, 0}, {}), {});
    expect("one name plus lone first name", spans_of({"Rafael", "Vogel,", "Stefan"}, {1, 1, 1}, {}), {});
    expect("inverted list is left to Pass B", spans_of({"Vogel,", "Rafael,", "Winkler,", "Lena"}, {1, 1, 1, 1}, {}), {});
    expect("decided tokens are skipped", spans_of({"Rafael", "Vogel,", "Lena", "Winkler,", "Jonas", "Sommer,"}, {1, 1, 1, 1, 1, 1}, {0, 0, 1, 1, 0, 0}),
           {"Rafael Vogel,", "Jonas Sommer,"});
    expect("lead-in words are not part of the name", spans_of({"angemeldet:", "Rafael", "Vogel,", "Lena", "Winkler"}, {0, 1, 1, 1, 1}, {}),
           {"Rafael Vogel,", "Lena Winkler"});
    expect("three words belong to one name", spans_of({"Hans", "Peter", "Müller,", "Tim", "Brandt"}, {1, 1, 1, 1, 1}, {}),
           {"Hans Peter Müller,", "Tim Brandt"});
    if (fails == 0) std::cout << "[PASS] Name list splitter verified (comma list, 'und' group, three-word name, no product or inverted list)\n";
    return fails == 0 ? 0 : 12;
}
} // namespace privateshot
