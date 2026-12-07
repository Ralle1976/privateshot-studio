// Fragment anchor: a damaged piece of a name next to the mailbox that carries it.
// Mirror of src/pipeline/fragment_anchor.py - the measured case and the three
// conditions are documented there and in fragment_anchor.h.

#include "fragment_anchor.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <cwctype>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace privateshot {
namespace {

// The engine's own conversions live in an anonymous namespace inside
// privateshot_inference.cpp, so this translation unit carries its own pair.
std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return std::wstring();
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return std::string();
    std::string s(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

// The Latin letters whose base letter is not reachable by decomposition
// (src/pipeline/text_compare.py::_BASIS). Returns false when the letter is not one of
// them - the caller then folds it, and must NOT fall through to the raw character.
bool BasisBuchstabe(wchar_t c, std::wstring& out) {
    switch (c) {
    case 0x0131: out += L"i"; return true;  // dotless i
    case 0x0142: out += L"l"; return true;  // l with stroke
    case 0x00F8: out += L"o"; return true;  // o with stroke
    case 0x0111: out += L"d"; return true;  // d with stroke
    case 0x00F0: out += L"d"; return true;  // eth
    case 0x00FE: out += L"th"; return true; // thorn
    case 0x00E6: out += L"ae"; return true; // ae
    case 0x0153: out += L"oe"; return true; // oe
    case 0x00DF: out += L"ss"; return true; // sharp s
    case 0x0127: out += L"h"; return true;  // h with stroke
    case 0x0167: out += L"t"; return true;  // t with stroke
    case 0x014B: out += L"ng"; return true; // eng
    case 0x017F: out += L"s"; return true;  // long s
    default: return false;
    }
}

// A word character the way Python's `\w` sees it: letters, digits, underscore.
// `std::iswalnum` answers under the CRT's "C" locale, where every non-ASCII letter is
// NOT alphanumeric - 'Müller' would lose its 'ü' and the norm would diverge from the
// gate's. So ASCII asks iswalnum and everything above the Latin-1 letters is a word
// character unless it sits in a punctuation block.
bool IstWortzeichen(wchar_t c) {
    if (c < 0x80) return (std::iswalnum(c) != 0) || c == L'_';
    if (c >= 0x2000 && c <= 0x206F) return false; // general punctuation
    if (c >= 0x20A0 && c <= 0x20CF) return false; // currency symbols
    if (c >= 0x2E00 && c <= 0x2E7F) return false; // supplemental punctuation
    return true;
}

int ZaehleBuchstaben(const std::string& norm) {
    int n = 0;
    for (unsigned char c : norm) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) ++n;
    }
    return n;
}

} // namespace

// The gate's bound (benchmarks/mbert_pass.py::MIN_TREFFER_LAENGE): a fragment shorter
// than four letters carries too little signal.
const int kMinFragmentBuchstaben = 4;

// Characters a clean word of a name's shape never carries; every one of them is a glyph
// the recogniser emitted for something else in a measured reading ('Toma=', 'Lau&eit',
// 'B~rburq/nna-[enacFuch5.pdf'). Ordinary punctuation - the comma of a name list, the
// hyphen of a double name, the dot and underscore of a file name, the slash of a date -
// is deliberately NOT in this set: those are clean words, and burning them is a false
// alarm. Kept byte-identical to fragment_anchor.py::BESCHAEDIGUNGS_ZEICHEN.
const char* const kBeschaedigungsZeichen = "=~#%&<>[]{}|\\^*+?!\"§°";

// The two-line tolerance (mirror of fragment_anchor.py): the free vertical gap may be
// one line height, and the boxes must share at least half of the narrower one's width.
// Pinned as literals by tests/test_fragment_anchor.py.
const double kZeilenAbstandFaktor = 1.0;
const double kUeberlappungAnteil = 0.5;

const char* const kFragmentGrund =
    "Namensfragment neben der Mailadresse, die es traegt (Anker: Mailadresse derselben Zeile)";
const char* const kFragmentGrundNachbarzeile =
    "Namensfragment auf der Nachbarzeile der Mailadresse, die es traegt "
    "(Anker: Mailadresse der Nachbarzeile)";

std::string Vergleichsnorm(const std::string& s) {
    const std::wstring w = Utf8ToWide(s);
    if (w.empty()) return std::string();
    std::wstring lw(w.size() + 4, L'\0');
    int ln = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, w.data(), static_cast<int>(w.size()),
                           lw.data(), static_cast<int>(lw.size()), nullptr, nullptr, 0);
    if (ln > 0) lw.resize(static_cast<size_t>(ln)); else lw = w;

    std::wstring out;
    out.reserve(lw.size() + 4);
    for (wchar_t c : lw) {
        if (c >= 0x0300 && c <= 0x036F) continue; // combining marks are not characters of the word
        if (!IstWortzeichen(c)) continue;
        if (c < 0x80) { out.push_back(c); continue; }
        if (BasisBuchstabe(c, out)) continue;
        if (c >= 0x00C0 && c <= 0x024F) {
            wchar_t buf[8] = { 0 };
            int fn = FoldStringW(MAP_COMPOSITE, &c, 1, buf, 8);
            if (fn > 0) {
                for (int k = 0; k < fn; ++k) {
                    if (buf[k] < 0x0300 || buf[k] > 0x036F) out.push_back(buf[k]);
                }
                continue;
            }
        }
        out.push_back(c);
    }
    return WideToUtf8(out);
}

std::string Personenteil(const std::string& text) {
    size_t schnitt = text.find('@');
    if (schnitt == std::string::npos) schnitt = text.find(',');
    if (schnitt == std::string::npos) return std::string();
    return Vergleichsnorm(text.substr(0, schnitt));
}

bool IstBeschaedigt(const std::string& text) {
    for (const char* p = kBeschaedigungsZeichen; *p != '\0'; ++p) {
        // Every entry is a single byte except the two Latin-1 signs at the end; the
        // search below walks whole UTF-8 sequences, so compare byte sequences.
        const size_t laenge = (static_cast<unsigned char>(*p) >= 0xC0) ? 2 : 1;
        if (text.find(std::string(p, laenge)) != std::string::npos) return true;
        if (laenge == 2) ++p;
    }
    return false;
}

bool GleicheZeile(const PS_Token& tok, const PS_Region& region) {
    const double tok_cy = tok.y + 0.5 * tok.h;
    const double reg_cy = region.y + 0.5 * region.h;
    return std::abs(tok_cy - reg_cy) <= std::max(tok.h, region.h);
}

namespace {

// Do the boxes share at least half of the narrower one's width? A damaged word in the
// row above but in another column is not this mailbox's neighbour.
bool WaagerechtVerbunden(const PS_Token& tok, const PS_Region& region) {
    const double links = std::max(tok.x, region.x);
    const double rechts = std::min(tok.x + tok.w, region.x + region.w);
    return (rechts - links) >= kUeberlappungAnteil * std::min(tok.w, region.w);
}

} // namespace

bool BenachbarteZeile(const PS_Token& tok, const PS_Region& region) {
    if (GleicheZeile(tok, region)) return true;
    if (!WaagerechtVerbunden(tok, region)) return false;
    const double abstand = std::max(
        0.0, static_cast<double>(std::max(tok.y, region.y) - std::min(tok.y + tok.h, region.y + region.h)));
    return abstand <= kZeilenAbstandFaktor * std::max(tok.h, region.h);
}

std::vector<PS_Region> FragmentAnkerRegions(
    const std::vector<PS_Token>& tokens,
    std::unordered_set<int>& consumed,
    const std::vector<PS_Region>& regions,
    int& reg_id
) {
    std::vector<PS_Region> neu;
    std::vector<std::pair<size_t, std::string>> anker;
    for (size_t i = 0; i < regions.size(); ++i) {
        if (regions[i].data_type != "EMAIL") continue;
        if (regions[i].action != "REDACT") continue; // a learned release never anchors
        const std::string form = Personenteil(regions[i].text);
        if (!form.empty()) anker.emplace_back(i, form);
    }
    if (anker.empty()) return neu;

    for (size_t i = 0; i < tokens.size(); ++i) {
        if (consumed.count(static_cast<int>(i)) > 0) continue;
        const PS_Token& tok = tokens[i];
        if (!IstBeschaedigt(tok.text)) continue;
        const std::string form = Vergleichsnorm(tok.text);
        if (ZaehleBuchstaben(form) < kMinFragmentBuchstaben) continue;
        for (const auto& a : anker) {
            if (!BenachbarteZeile(tok, regions[a.first])) continue;
            if (form.size() < a.second.size() && a.second.compare(0, form.size(), form) == 0) {
                const bool zweizeilig = !GleicheZeile(tok, regions[a.first]);
                PS_Region r;
                r.id = reg_id++;
                r.x = tok.x;
                r.y = tok.y;
                r.w = std::max(1, tok.w);
                r.h = std::max(1, tok.h);
                r.text = tok.text;
                r.data_type = "FULL_NAME";
                r.confidence = 0.90f;
                r.action = "REDACT";
                r.reason = zweizeilig ? kFragmentGrundNachbarzeile : kFragmentGrund;
                r.token_ids = { static_cast<int>(i) };
                neu.push_back(r);
                consumed.insert(static_cast<int>(i));
                break;
            }
        }
    }
    return neu;
}

int RunFragmentAnchorSelfTest() {
    struct Fall {
        const char* fragment;
        const char* anker_text;
        const char* anker_typ;
        const char* anker_action;
        int fragment_x;
        int fragment_y;
        int anker_x;
        int anker_y;
        bool erwartet;
    };
    // The same table the Python mirror is pinned with (tests/test_fragment_anchor.py).
    // The last five rows are the two-line tolerance: directly above/below in the same
    // column is a neighbour, two lines away and another column are not.
    const Fall faelle[] = {
        { "Toma=", "tomasz.wisniewski@beispielhandel.example", "EMAIL", "REDACT", 76, 255, 240, 255, true },
        { "Support", "support-team@firma.example", "EMAIL", "REDACT", 76, 255, 240, 255, false },
        { "Info=", "info@firma.example", "EMAIL", "REDACT", 76, 255, 240, 255, false },
        { "To=", "tomasz.wisniewski@beispielhandel.example", "EMAIL", "REDACT", 76, 255, 240, 255, false },
        { "Woma=", "tomasz.wisniewski@beispielhandel.example", "EMAIL", "REDACT", 76, 255, 240, 255, false },
        { "Toma=", "tomasz.wisniewski@beispielhandel.example", "EMAIL", "SAFE", 76, 255, 240, 255, false },
        { "Toma=", "Tomasz Wisniewski", "FULL_NAME", "REDACT", 76, 255, 240, 255, false },
        { "Toma=", "tomasz.wisniewski@beispielhandel.example", "EMAIL", "REDACT", 76, 223, 76, 255, true },
        { "Toma=", "tomasz.wisniewski@beispielhandel.example", "EMAIL", "REDACT", 76, 287, 76, 255, true },
        { "Toma=", "tomasz.wisniewski@beispielhandel.example", "EMAIL", "REDACT", 76, 191, 76, 255, false },
        { "Toma=", "tomasz.wisniewski@beispielhandel.example", "EMAIL", "REDACT", 400, 223, 76, 255, false },
        { "Woma=", "tomasz.wisniewski@beispielhandel.example", "EMAIL", "REDACT", 76, 223, 76, 255, false },
    };
    for (const Fall& fall : faelle) {
        std::vector<PS_Token> tokens(2);
        tokens[0].id = 0;
        tokens[0].text = fall.fragment;
        tokens[0].x = fall.fragment_x; tokens[0].y = fall.fragment_y;
        tokens[0].w = 40; tokens[0].h = 16;
        tokens[1].id = 1;
        tokens[1].text = fall.anker_text;
        tokens[1].x = fall.anker_x; tokens[1].y = fall.anker_y;
        tokens[1].w = 320; tokens[1].h = 16;

        PS_Region anker;
        anker.id = 0;
        anker.x = tokens[1].x; anker.y = tokens[1].y;
        anker.w = tokens[1].w; anker.h = tokens[1].h;
        anker.text = fall.anker_text;
        anker.data_type = fall.anker_typ;
        anker.action = fall.anker_action;
        anker.confidence = 0.9f;

        std::unordered_set<int> consumed;
        int reg_id = 1;
        const std::vector<PS_Region> neu =
            FragmentAnkerRegions(tokens, consumed, { anker }, reg_id);
        const bool behauptet = !neu.empty();
        if (behauptet != fall.erwartet) return 1;
        if (behauptet && (neu[0].data_type != "FULL_NAME" || neu[0].action != "REDACT")) return 2;
        if (behauptet && neu[0].token_ids.size() == 1 && neu[0].token_ids[0] != 0) return 3;
        if (behauptet && fall.fragment_y != fall.anker_y &&
            neu[0].reason.find("Nachbarzeile") == std::string::npos) return 14;
    }
    // The person part and the damage test on their own.
    if (Personenteil("tomasz.wisniewski@beispielhandel.example") != "tomaszwisniewski") return 4;
    if (Personenteil("petra.nowak.,beispie.hande..exarnp.e") != "petranowak") return 5;
    if (!Personenteil("Freigabeliste").empty()) return 6;
    if (!IstBeschaedigt("Toma=")) return 7;
    if (IstBeschaedigt("Müller,")) return 8;
    if (IstBeschaedigt("Anna-Lena")) return 9;
    if (ZaehleBuchstaben(Vergleichsnorm("Toma=")) != 4) return 10;
    // The norm is the gate's: a diacritic folds to its base letter and survives.
    // (The first version asked std::iswalnum, which answers under the CRT's "C" locale
    // and dropped every non-ASCII letter - 'Müller' became 'mller'.)
    if (Vergleichsnorm("Müller") != "muller") return 11;
    if (Vergleichsnorm("Yılmaz") != "yilmaz") return 12;
    if (Vergleichsnorm("Straße") != "strasse") return 13;
    return 0;
}

} // namespace privateshot
