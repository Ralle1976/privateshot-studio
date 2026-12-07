// A label glued onto its value inside one OCR word.
//
// Measured on the shipped Windows.Media.Ocr front-end (six fonts, rendered scenes): printed
// without a space, 'Telefon:0176 12345678', 'IBAN:DE89 3704 0044 0532 0130 00',
// 'Geburtsdatum:14.03.1968', 'E-Mail:anna.mueller@acme.de', 'Steuer-ID:66 789 012 345',
// 'Strasse:Kirchsteig 9', 'Name:Anna Mueller' and 'API-Key:sk-live-ABCDEFGH1234' all come
// back with the label glued to the first value chunk. Small fonts read the colon as a dot
// ('Tel.0176', 'Steuer-ID.66') or drop it ('API-Keysk-live-ABCDEFGH1234' in five of six).
// Every rule starts at the value word, so the engine produced no region at all and the value
// stayed readable in the redacted screenshot - the leak class of card_glue.h, for every
// structured type but cards.
//
// Three shapes, in the order they are tried:
//   ':' or '='  between a label of letters and the value, whatever the label says. Exactly
//                one separator, counted on the word as printed: a second one is a port, a URL
//                or an IPv6 literal.
//   '.'         only behind a label from the vocabulary below: a dot is also a sentence end,
//                a domain and a file name.
//   nothing     a vocabulary label with a value right behind it. Without a separator the
//                boundary has to be proven by the value: a digit or an '@', or a capitalised
//                word behind a name label ('NameAnna', 'StrasseKirchsteig'). A lower-case
//                remainder only behind a credential or mail label - the spellings whose
//                colon the recogniser drops. Card labels are not in the vocabulary:
//                card_glue.h owns them.
//
// The engine sees the word split in two; the regions are folded back onto the tokens the
// caller passed in, so token_ids and text stay in its index space.
//
// The functions are noinline for the reason card_glue.h gives: the self-test has to run the
// very code the engine calls.
// Pure string logic: no Win32, no network DLLs.

#include "label_glue.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace privateshot {
namespace {

enum class LabelKind : unsigned char {
    kNone = 0,
    kValue = 1,   // a structured value follows: a number, a date, an address
    kSecret = 2,  // a credential, a login or a mail address follows
    kWord = 3,    // a person's name follows
};

// Spellings, folded: ASCII lower case, umlauts as their base vowel, sharp s as 'ss'.
const struct { const char* folded; LabelKind kind; } kLabels[] = {
    {"e-mail", LabelKind::kSecret}, {"email", LabelKind::kSecret}, {"mail", LabelKind::kSecret},
    {"benutzer", LabelKind::kSecret}, {"benutzername", LabelKind::kSecret},
    {"username", LabelKind::kSecret}, {"user-name", LabelKind::kSecret}, {"user-id", LabelKind::kSecret},
    {"loginname", LabelKind::kSecret}, {"kennung", LabelKind::kSecret},
    {"passwort", LabelKind::kSecret}, {"password", LabelKind::kSecret}, {"kennwort", LabelKind::kSecret},
    {"passphrase", LabelKind::kSecret}, {"zugangsdaten", LabelKind::kSecret},
    {"api-key", LabelKind::kSecret}, {"apikey", LabelKind::kSecret},
    {"accesstoken", LabelKind::kSecret}, {"access-token", LabelKind::kSecret},
    {"refreshtoken", LabelKind::kSecret}, {"refresh-token", LabelKind::kSecret},
    {"sessionkey", LabelKind::kSecret}, {"session-key", LabelKind::kSecret},
    {"secretkey", LabelKind::kSecret}, {"secret-key", LabelKind::kSecret},
    {"privatekey", LabelKind::kSecret}, {"private-key", LabelKind::kSecret},
    {"clientsecret", LabelKind::kSecret}, {"client-secret", LabelKind::kSecret},
    {"secret", LabelKind::kSecret}, {"token", LabelKind::kSecret}, {"pwd", LabelKind::kSecret},
    {"pin", LabelKind::kSecret}, {"cvv", LabelKind::kSecret}, {"cvc", LabelKind::kSecret},
    {"zugangscode", LabelKind::kSecret}, {"sicherheitscode", LabelKind::kSecret},

    {"telefon", LabelKind::kValue}, {"telefonnummer", LabelKind::kValue}, {"telefonnr", LabelKind::kValue},
    {"tel", LabelKind::kValue}, {"fon", LabelKind::kValue}, {"fax", LabelKind::kValue},
    {"mobil", LabelKind::kValue}, {"mobilnummer", LabelKind::kValue}, {"handy", LabelKind::kValue},
    {"durchwahl", LabelKind::kValue}, {"rufnummer", LabelKind::kValue},
    {"geburtsdatum", LabelKind::kValue}, {"geburtstag", LabelKind::kValue}, {"geb", LabelKind::kValue},
    {"steuer-id", LabelKind::kValue}, {"steuernummer", LabelKind::kValue}, {"steuernr", LabelKind::kValue},
    {"steuer-nr", LabelKind::kValue},
    {"iban", LabelKind::kValue}, {"kontoverbindung", LabelKind::kValue}, {"bankverbindung", LabelKind::kValue},
    {"konto", LabelKind::kValue}, {"konto-nr", LabelKind::kValue}, {"kontonummer", LabelKind::kValue},
    {"kontonr", LabelKind::kValue}, {"kto", LabelKind::kValue}, {"bic", LabelKind::kValue},
    {"bankleitzahl", LabelKind::kValue}, {"blz", LabelKind::kValue},
    {"ausweisnummer", LabelKind::kValue}, {"passnummer", LabelKind::kValue}, {"pass-nr", LabelKind::kValue},
    {"sv-nummer", LabelKind::kValue}, {"sozialversicherungsnummer", LabelKind::kValue},
    {"versicherungsnummer", LabelKind::kValue}, {"personalnummer", LabelKind::kValue},
    {"kundennummer", LabelKind::kValue}, {"mitgliedsnummer", LabelKind::kValue},
    {"plz", LabelKind::kValue}, {"postleitzahl", LabelKind::kValue}, {"str", LabelKind::kValue},

    {"strasse", LabelKind::kWord}, {"adresse", LabelKind::kWord}, {"anschrift", LabelKind::kWord},
    {"hausnummer", LabelKind::kWord},
    {"name", LabelKind::kWord}, {"vorname", LabelKind::kWord}, {"nachname", LabelKind::kWord},
    {"familienname", LabelKind::kWord}, {"kunde", LabelKind::kWord}, {"kundin", LabelKind::kWord},
    {"patient", LabelKind::kWord}, {"patientin", LabelKind::kWord},
    {"ansprechpartner", LabelKind::kWord}, {"ansprechpartnerin", LabelKind::kWord},
    {"mitarbeiter", LabelKind::kWord}, {"mitarbeiterin", LabelKind::kWord},
    {"inhaber", LabelKind::kWord}, {"inhaberin", LabelKind::kWord}, {"bearbeiter", LabelKind::kWord},
    {"sachbearbeiter", LabelKind::kWord}, {"absender", LabelKind::kWord}, {"empfaenger", LabelKind::kWord},
    {"verfasser", LabelKind::kWord}, {"autor", LabelKind::kWord}, {"kontaktperson", LabelKind::kWord},
    {"kontakt", LabelKind::kWord},
};

// Code points, not bytes: the width of a split word is shared out per character.
int Utf8Length(const std::string& s) {
    int n = 0;
    for (unsigned char c : s) {
        if ((c & 0xC0) != 0x80) ++n;
    }
    return n;
}

// The first byte of a value: a letter, a digit, a '+' or a multi-byte letter.
bool IsValueStart(unsigned char c) {
    return std::isalnum(c) != 0 || c == '+' || c >= 0xC0;
}

bool StartsWithLetter(const std::string& s) {
    if (s.empty()) return false;
    const unsigned char c = static_cast<unsigned char>(s[0]);
    return std::isalpha(c) != 0 || c >= 0xC0;
}

bool HasDigitOrAt(const std::string& s) {
    for (unsigned char c : s) {
        if (std::isdigit(c) != 0 || c == '@') return true;
    }
    return false;
}

// Folds `word` for the vocabulary: ASCII upper case to lower, umlauts to their base vowel,
// sharp s to 'ss'. `raw_at` gets the byte offset in `word` for every folded byte. A multi-byte
// character the vocabulary does not use becomes a byte no spelling contains.
std::string FoldLabel(const std::string& word, std::vector<size_t>& raw_at) {
    std::string out;
    for (size_t k = 0; k < word.size();) {
        const unsigned char c = static_cast<unsigned char>(word[k]);
        size_t bytes = 1;
        char folded = static_cast<char>(std::tolower(c));
        if (c == 0xC3 && k + 1 < word.size()) {
            bytes = 2;
            const unsigned char second = static_cast<unsigned char>(word[k + 1]);
            if (second == 0x9F) {
                raw_at.push_back(k);   // sharp s is two letters from one character
                out.push_back('s');
                folded = 's';
            } else if (second == 0xA4 || second == 0x84) {
                folded = 'a';
            } else if (second == 0xB6 || second == 0x96) {
                folded = 'o';
            } else if (second == 0xBC || second == 0x9C) {
                folded = 'u';
            } else {
                folded = '\x01';
            }
        }
        raw_at.push_back(k);
        out.push_back(folded);
        k += bytes;
    }
    return out;
}

LabelKind ExactLabel(const std::string& folded) {
    for (const auto& label : kLabels) {
        if (folded == label.folded) return label.kind;
    }
    return LabelKind::kNone;
}

// ':' or '=' between a label of letters and the value. Two letters name a label; one is a
// drive letter, and a digit or any other sign inside makes it a time, a date or a number.
int SeparatorGlue(const std::string& word) {
    const size_t sep = word.find_first_of(":=");
    if (sep == std::string::npos || sep + 1 >= word.size()) return -1;
    // Exactly one: a second one is a port, a URL or an IPv6 literal.
    if (word.find_first_of(":=", sep + 1) != std::string::npos) return -1;
    if (!IsValueStart(static_cast<unsigned char>(word[sep + 1]))) return -1;
    int letters = 0;
    for (size_t k = 0; k < sep; ++k) {
        const unsigned char c = static_cast<unsigned char>(word[k]);
        if (std::isalpha(c) != 0) {
            ++letters;
        } else if (c != '-' && c != '_' && c != '.' && c < 0x80) {
            return -1;
        }
    }
    return letters >= 2 ? static_cast<int>(sep + 1) : -1;
}

// A dot behind a vocabulary label stands for the colon the recogniser misread.
int DotGlue(const std::string& word, const std::string& folded, const std::vector<size_t>& raw_at) {
    const size_t dot = word.find('.');
    if (dot == std::string::npos || dot == 0 || dot + 1 >= word.size()) return -1;
    if (!IsValueStart(static_cast<unsigned char>(word[dot + 1]))) return -1;
    size_t j = 0;
    while (j < raw_at.size() && raw_at[j] < dot) ++j;
    if (j >= raw_at.size() || raw_at[j] != dot) return -1;
    return ExactLabel(folded.substr(0, j)) != LabelKind::kNone ? static_cast<int>(dot + 1) : -1;
}

// A vocabulary label with the value right behind it, the colon gone.
int PlainGlue(const std::string& word, const std::string& folded, const std::vector<size_t>& raw_at) {
    size_t best = 0;
    LabelKind kind = LabelKind::kNone;
    for (const auto& label : kLabels) {
        const size_t len = std::strlen(label.folded);
        if (len > best && folded.compare(0, len, label.folded) == 0) {
            best = len;
            kind = label.kind;
        }
    }
    if (best == 0 || best >= raw_at.size()) return -1;
    const size_t off = raw_at[best];
    const std::string rest = word.substr(off);
    if (rest.size() < 2) return -1;
    const unsigned char c0 = static_cast<unsigned char>(word[off]);
    const bool lower = std::islower(c0) != 0;
    if (lower && kind != LabelKind::kSecret) return -1;
    // A lower-case remainder is only accepted behind a credential or mail label; anything else
    // is a compound the vocabulary does not name ('Kunde' + 'ndienst', 'tel' + 'egramm').
    if (std::isupper(c0) != 0) {
        // A capitalised word right behind a name label is a name; anything else needs a digit.
        if (!HasDigitOrAt(rest) && (kind != LabelKind::kWord || std::islower(static_cast<unsigned char>(word[off - 1])) == 0)) {
            return -1;
        }
        return static_cast<int>(off);
    }
    if (!HasDigitOrAt(rest)) return -1;
    if (lower || std::isdigit(c0) != 0 || c0 == '+' || c0 == '@' || c0 >= 0xC0) return static_cast<int>(off);
    return -1;
}

} // namespace

__declspec(noinline) int GluedLabelValueStart(const std::string& word) {
    if (word.size() < 3) return -1;
    const int sep = SeparatorGlue(word);
    if (sep >= 0) return sep;
    // A word that carries its own separator is not looked at again: its parts are what they are.
    if (word.find_first_of(":=") != std::string::npos) return -1;
    std::vector<size_t> raw_at;
    const std::string folded = FoldLabel(word, raw_at);
    const int dot = DotGlue(word, folded, raw_at);
    if (dot >= 0) return dot;
    return PlainGlue(word, folded, raw_at);
}

__declspec(noinline) std::string NormalizeStructuralDashes(const std::string& word) {
    std::string out = word;
    for (const char* dash : { "\xE2\x80\x93", "\xE2\x80\x94" }) {
        size_t at = 0;
        while ((at = out.find(dash, at)) != std::string::npos) {
            out.replace(at, 3, "-");
            ++at;
        }
    }
    return out;
}

__declspec(noinline) std::vector<PS_Token> SplitGluedLabelTokens(
    const std::vector<PS_Token>& tokens,
    const std::function<std::string(const std::string&)>& clean,
    const std::function<bool(const std::string&)>& keep_whole,
    std::vector<int>& out_origin
) {
    out_origin.clear();
    out_origin.reserve(tokens.size());
    std::vector<PS_Token> out;
    out.reserve(tokens.size());
    for (size_t i = 0; i < tokens.size(); ++i) {
        const PS_Token& tok = tokens[i];
        out.push_back(tok);
        out_origin.push_back(static_cast<int>(i));
        // Anchored at pixels already (a name inside a file name), or nothing a label starts with.
        if (!tok.sep_bars.empty()) continue;
        if (tok.text.find_first_of(":=") == std::string::npos && !StartsWithLetter(tok.text)) continue;
        const std::string word = clean(tok.text);
        const int off = GluedLabelValueStart(word);
        if (off < 0) continue;
        // The cleaner only trims edges, so the word sits inside the text as printed.
        const size_t at = tok.text.find(word);
        if (at == std::string::npos) continue;
        if (keep_whole(word)) continue;
        // The separators the cleaner trimmed belong to the word as printed: the leading "::"
        // of an IPv6 literal leaves 'ffff:203.0.113.9', which reads as a label with a value.
        // The printed word carries exactly one separator, and that one is the glue.
        const size_t printed_sep = tok.text.find_first_of(":=");
        if (printed_sep != std::string::npos &&
            (printed_sep != at + static_cast<size_t>(off) - 1 ||
             tok.text.find_first_of(":=", printed_sep + 1) != std::string::npos)) {
            continue;
        }

        const size_t split_at = at + static_cast<size_t>(off);
        const int total = std::max(1, Utf8Length(tok.text));
        int label_w = (tok.w * Utf8Length(tok.text.substr(0, split_at)) + total / 2) / total;
        label_w = std::max(1, std::min(label_w, tok.w - 1));
        PS_Token value = tok;
        out.back().text = tok.text.substr(0, split_at);
        out.back().w = label_w;
        value.text = tok.text.substr(split_at);
        value.x = tok.x + label_w;
        value.w = std::max(1, tok.w - label_w);
        out.push_back(value);
        out_origin.push_back(static_cast<int>(i));
    }
    return out;
}

__declspec(noinline) void FoldGluedLabelRegions(std::vector<PS_Region>& regions, const std::vector<PS_Token>& tokens,
                                                const std::vector<int>& origin) {
    if (origin.size() == tokens.size()) return;
    std::vector<char> split(tokens.size(), 0);
    for (size_t j = 0; j + 1 < origin.size(); ++j) {
        if (origin[j] == origin[j + 1]) split[static_cast<size_t>(origin[j])] = 1;
    }
    for (PS_Region& r : regions) {
        if (r.token_ids.empty()) continue;
        std::vector<int> source_ids;
        bool glued = false;
        for (int sid : r.token_ids) {
            if (sid < 0 || sid >= static_cast<int>(origin.size())) continue;
            const int rid = origin[static_cast<size_t>(sid)];
            if (std::find(source_ids.begin(), source_ids.end(), rid) != source_ids.end()) continue;
            source_ids.push_back(rid);
            if (split[static_cast<size_t>(rid)]) glued = true;
        }
        r.token_ids = source_ids;
        if (!glued) continue;
        int x1 = r.x, y1 = r.y, x2 = r.x + r.w, y2 = r.y + r.h;
        std::string text;
        for (size_t k = 0; k < source_ids.size(); ++k) {
            const PS_Token& tok = tokens[static_cast<size_t>(source_ids[k])];
            x1 = std::min(x1, tok.x);
            y1 = std::min(y1, tok.y);
            x2 = std::max(x2, tok.x2());
            y2 = std::max(y2, tok.y2());
            if (k > 0) text += " ";
            text += tok.text;
        }
        r.x = x1;
        r.y = y1;
        r.w = std::max(1, x2 - x1);
        r.h = std::max(1, y2 - y1);
        r.text = text;
    }
}

int RunLabelGlueSelfTest() {
    // ':' and '=' name any label.
    if (GluedLabelValueStart("Telefon:0176") != 8) return 1;
    if (GluedLabelValueStart("iban=DE89") != 5) return 2;
    if (GluedLabelValueStart("Geb.:14.03.1968") != 5) return 3;
    if (GluedLabelValueStart("Telefon:+49") != 8) return 4;
    if (GluedLabelValueStart("Kundennummer:12345") != 13) return 5;
    // The dot the recogniser read for the colon.
    if (GluedLabelValueStart("Tel.0176") != 4) return 6;
    if (GluedLabelValueStart("Steuer-ID.66") != 10) return 7;
    if (GluedLabelValueStart("Str.12") != 4) return 8;
    // No separator at all.
    if (GluedLabelValueStart("Telefon0176") != 7) return 9;
    if (GluedLabelValueStart("Geburtsdatum14.03.1968") != 12) return 10;
    if (GluedLabelValueStart("API-Keysk-live-ABCDEFGH1234") != 7) return 11;
    if (GluedLabelValueStart("E-Mailanna.mueller@acme.de") != 6) return 12;
    if (GluedLabelValueStart("NameAnna") != 4) return 13;
    if (GluedLabelValueStart("PLZ10115") != 3) return 14;
    if (GluedLabelValueStart("Stra\303\237eKirchsteig") != 7) return 15;   // sharp s: seven bytes
    if (GluedLabelValueStart("Stra\303\237e:Kirchsteig") != 8) return 16;
    // Not a label: ports, URLs, times, IPv6 and drives keep their separator inside the word.
    if (GluedLabelValueStart("https://example.com") != -1) return 17;
    if (GluedLabelValueStart("12:30") != -1) return 18;
    if (GluedLabelValueStart("2001:db8::1") != -1) return 19;
    if (GluedLabelValueStart("192.0.2.10:443") != -1) return 20;
    if (GluedLabelValueStart("C:Users") != -1) return 21;
    if (GluedLabelValueStart("Joh3:16") != -1) return 22;
    if (GluedLabelValueStart("UTC+01:00") != -1) return 23;
    if (GluedLabelValueStart("index.html?key=1") != -1) return 24;
    // A label without a value behind it.
    if (GluedLabelValueStart("Telefon:") != -1) return 25;
    if (GluedLabelValueStart("Telefon") != -1) return 26;
    if (GluedLabelValueStart(":0176") != -1) return 27;
    if (GluedLabelValueStart("password1") != -1) return 28;
    // A compound the vocabulary does not name is never cut.
    if (GluedLabelValueStart("Kundendienst") != -1) return 29;
    if (GluedLabelValueStart("Namespace") != -1) return 30;
    if (GluedLabelValueStart("telegramm2024") != -1) return 31;
    if (GluedLabelValueStart("12.03.1968") != -1) return 32;
    if (GluedLabelValueStart("Str.") != -1) return 33;

    std::vector<PS_Token> toks(3);
    toks[0].text = "Telefon:0176"; toks[0].x = 100; toks[0].y = 50; toks[0].w = 60; toks[0].h = 20; toks[0].line_id = 3;
    toks[1].text = "12345678";    toks[1].x = 170; toks[1].y = 50; toks[1].w = 70; toks[1].h = 20; toks[1].line_id = 3;
    toks[2].text = "Fall:2024-1234"; toks[2].x = 10; toks[2].y = 10; toks[2].w = 90; toks[2].h = 10;
    const auto clean = [](const std::string& s) { return s; };
    const auto keep = [](const std::string& w) { return w.rfind("Fall:", 0) == 0; };   // a stored structural regex
    std::vector<int> origin;
    const std::vector<PS_Token> parts = SplitGluedLabelTokens(toks, clean, keep, origin);
    if (parts.size() != 4 || origin != std::vector<int>({0, 0, 1, 2})) return 34;
    if (parts[0].text != "Telefon:" || parts[1].text != "0176" || parts[2].text != "12345678" ||
        parts[3].text != "Fall:2024-1234") return 35;
    // Eight of twelve characters: forty of sixty pixels, and the two halves add up to the word.
    if (parts[0].w != 40 || parts[1].w != 20 || parts[1].x != parts[0].x + parts[0].w) return 36;
    if (parts[1].line_id != 3 || parts[1].y != 50 || parts[1].h != 20) return 37;

    std::vector<PS_Token> anchored(1);
    anchored[0].text = "Telefon:0176";
    anchored[0].sep_bars.push_back(std::make_pair(120, 130));
    std::vector<int> origin2;
    const std::vector<PS_Token> whole = SplitGluedLabelTokens(anchored, clean, keep, origin2);
    if (whole.size() != 1 || origin2 != std::vector<int>({0})) return 38;

    std::vector<PS_Region> regs(3);
    regs[0].token_ids = {0, 1, 2}; regs[0].text = "Telefon: 0176 12345678";   // the line, both halves and the next word
    regs[0].x = 100; regs[0].y = 50; regs[0].w = 140; regs[0].h = 20;
    regs[1].token_ids = {2}; regs[1].text = "12345678";                       // the next word alone
    regs[1].x = 170; regs[1].y = 50; regs[1].w = 70; regs[1].h = 20;
    regs[2].token_ids = {1}; regs[2].text = "0176";                           // the value half alone
    regs[2].x = 140; regs[2].y = 50; regs[2].w = 20; regs[2].h = 20;
    FoldGluedLabelRegions(regs, toks, origin);
    if (regs[0].token_ids != std::vector<int>({0, 1}) || regs[0].text != "Telefon:0176 12345678") return 39;
    if (regs[0].x != 100 || regs[0].y != 50 || regs[0].w != 140 || regs[0].h != 20) return 40;
    if (regs[1].token_ids != std::vector<int>({1}) || regs[1].text != "12345678" || regs[1].w != 70) return 41;
    // The word is one for the pixels: the region grows to all of it and names it as printed.
    if (regs[2].token_ids != std::vector<int>({0}) || regs[2].text != "Telefon:0176") return 42;
    if (regs[2].x != 100 || regs[2].y != 50 || regs[2].w != 60 || regs[2].h != 20) return 43;

    // The literal is split: a hex escape takes every hex digit that follows it.
    if (NormalizeStructuralDashes("a\xE2\x80\x93" "b\xE2\x80\x94" "c") != "a-b-c") return 44;

    // The engine's cleaner trims ':' at the edges, so the leading "::" of an IPv6 literal
    // disappears and 'ffff:203.0.113.9' is left - a label with a value, to the eye. The word
    // as printed keeps its separators, and they are not the glue.
    const auto trim = [](const std::string& s) {
        static const std::string edges = " \t\r\n.,:;!?()[]{}\"'<>|/+*#~";
        const size_t b = s.find_first_not_of(edges);
        if (b == std::string::npos) return std::string();
        return s.substr(b, s.find_last_not_of(edges) - b + 1);
    };
    std::vector<PS_Token> printed(3);
    printed[0].text = "::ffff:203.0.113.9"; printed[0].x = 10; printed[0].y = 10; printed[0].w = 90; printed[0].h = 14;
    printed[1].text = "(Tel:0176";         printed[1].x = 10; printed[1].y = 40; printed[1].w = 50; printed[1].h = 14;
    printed[2].text = "Tel.0176";          printed[2].x = 10; printed[2].y = 70; printed[2].w = 50; printed[2].h = 14;
    const auto never = [](const std::string&) { return false; };
    std::vector<int> origin3;
    const std::vector<PS_Token> kept = SplitGluedLabelTokens(printed, trim, never, origin3);
    if (kept.size() != 5 || origin3 != std::vector<int>({0, 1, 1, 2, 2})) return 45;
    if (kept[0].text != "::ffff:203.0.113.9") return 46;
    // The bracket in front of the label stays with it, and a dot glue needs no separator.
    if (kept[1].text != "(Tel:" || kept[2].text != "0176" || kept[3].text != "Tel." || kept[4].text != "0176") return 47;
    return 0;
}

} // namespace privateshot
