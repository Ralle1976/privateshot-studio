#include "ui_strings_selftest.h"

#include <cstdio>
#include <string>
#include <string_view>

#include "ui_strings.h"

namespace privateshot {
namespace ui {
namespace {

int g_failed = 0;

// UTF-8 for the console, code point by code point: the catalog stays in the BMP.
std::string Utf8(const std::wstring_view& text) {
    std::string out;
    for (const wchar_t ch : text) {
        const unsigned int cp = static_cast<unsigned int>(ch);
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        } else {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }
    return out;
}

std::string Quoted(const std::wstring_view& text) { return "\"" + Utf8(text) + "\""; }

void Check(bool ok, const char* name, const std::string& detail = std::string()) {
    if (ok) {
        std::printf("[OK]   %s\n", name);
        return;
    }
    std::printf("[FAIL] %s%s%s\n", name, detail.empty() ? "" : ": ", detail.c_str());
    ++g_failed;
}

bool Same(const std::wstring_view& got, const std::wstring_view& want) { return got == want; }

std::string Both(std::wstring_view got, std::wstring_view want) {
    return "got " + Quoted(got) + ", want " + Quoted(want);
}

bool Contains(const std::wstring_view& text, const std::wstring_view& part) {
    return text.find(part) != std::wstring_view::npos;
}

} // namespace

int RunUiStringsSelfTest() {
    // M5 - the language a start implies, fed with both display languages
    Check(DefaultLang(LangLine::En, true) == UiLang::En, "lang=en is English on a German Windows");
    Check(DefaultLang(LangLine::En, false) == UiLang::En, "lang=en is English on an English Windows");
    Check(DefaultLang(LangLine::De, true) == UiLang::De, "lang=de is German on a German Windows");
    Check(DefaultLang(LangLine::De, false) == UiLang::De, "lang=de is German on an English Windows");
    Check(DefaultLang(LangLine::Absent, true) == UiLang::De, "a file without lang= stays German on a German Windows");
    Check(DefaultLang(LangLine::Absent, false) == UiLang::De, "a file without lang= stays German on an English Windows");
    Check(DefaultLang(LangLine::NoFile, true) == UiLang::De, "no file follows a German display language");
    Check(DefaultLang(LangLine::NoFile, false) == UiLang::En, "no file follows an English display language");

    // Until the switch exists every text comes out German
    Check(Lang() == UiLang::De, "the interface is German until the switch exists");
    Check(Str(UiKey::OverlaySpanTooSmall) == L"Bereich zu klein", "Str gives the German row", Both(Str(UiKey::OverlaySpanTooSmall), L"Bereich zu klein"));

    // I7 - both versions of the keyboard hint name all five keys
    const char* const versions[] = {"long", "short"};
    const UiKey hints[] = {UiKey::OverlayHintKeysLong, UiKey::OverlayHintKeysShort};
    for (int v = 0; v < 2; ++v) {
        const std::wstring hint = Str(hints[v]);
        for (const std::wstring_view part : {L"Pfeile", L"Umschalt", L"Eingabe", L"Strg+Eingabe", L"Esc"}) {
            const std::string name = std::string("the ") + versions[v] + " keyboard hint names " + Utf8(part);
            Check(Contains(hint, part), name.c_str(), "got " + Quoted(hint) + ", missing " + Quoted(part));
        }
    }

    // Placeholders: filled in any order and as often as named, never invented
    const std::wstring two[2] = {L"a", L"b"};
    const std::wstring one[1] = {L"a"};
    Check(Same(Fill(L"{0} von {1}", two, 2), L"a von b"), "placeholders fill in order", Both(Fill(L"{0} von {1}", two, 2), L"a von b"));
    Check(Same(Fill(L"{1} {0} {1}", two, 2), L"b a b"), "a placeholder may repeat and change places", Both(Fill(L"{1} {0} {1}", two, 2), L"b a b"));
    Check(Same(Fill(L"{2}", two, 2), L"{2}"), "a placeholder without an argument stays visible", Both(Fill(L"{2}", two, 2), L"{2}"));
    Check(Same(Fill(L"{x} {0}", one, 1), L"{x} a"), "braces that are no placeholder stay as written", Both(Fill(L"{x} {0}", one, 1), L"{x} a"));
    Check(Same(Fill(L"ohne", nullptr, 0), L"ohne"), "a row without placeholders passes unchanged", Both(Fill(L"ohne", nullptr, 0), L"ohne"));
    Check(Same(Fill(L"{0}ende", one, 1), L"aende"), "a placeholder needs no space around it", Both(Fill(L"{0}ende", one, 1), L"aende"));
    Check(Same(Fill(L"{", nullptr, 0), L"{"), "a lone brace stays as written", Both(Fill(L"{", nullptr, 0), L"{"));
    Check(Same(Fill(L"{1}", nullptr, 0), L"{1}"), "no arguments leaves every placeholder", Both(Fill(L"{1}", nullptr, 0), L"{1}"));
    const std::wstring wide[1] = {L"Bereich"};
    Check(Same(Fill(L"{0} {0}", wide, 1), L"Bereich Bereich"), "an argument may be any text", Both(Fill(L"{0} {0}", wide, 1), L"Bereich Bereich"));

    // M7 - numbers follow the language, units do not
    Check(Same(Num(0.99, 2, UiLang::De), L"0,99"), "0.99 has a comma in German", Both(Num(0.99, 2, UiLang::De), L"0,99"));
    Check(Same(Num(0.99, 2, UiLang::En), L"0.99"), "0.99 has a point in English", Both(Num(0.99, 2, UiLang::En), L"0.99"));
    Check(Same(Num(12.5, 1, UiLang::De), L"12,5"), "one digit follows the language too", Both(Num(12.5, 1, UiLang::De), L"12,5"));
    Check(Same(Num(12.5, 1, UiLang::En), L"12.5"), "one digit in English", Both(Num(12.5, 1, UiLang::En), L"12.5"));
    Check(Same(Num(-0.25, 2, UiLang::De), L"-0,25"), "a negative number keeps its sign", Both(Num(-0.25, 2, UiLang::De), L"-0,25"));
    Check(Same(Num(3.0, 0, UiLang::De), L"3"), "no digits give a whole number", Both(Num(3.0, 0, UiLang::De), L"3"));
    Check(Same(Num(0.99, 2), L"0,99"), "Num without a language speaks the interface's", Both(Num(0.99, 2), L"0,99"));
    Check(Same(Num(256), L"256"), "an integer is the same text in both languages", Both(Num(256), L"256"));
    Check(Same(Num(-44), L"-44"), "a negative integer keeps its sign", Both(Num(-44), L"-44"));
    Check(Same(Num(256) + L" MiB", Num(256, 0, UiLang::En) + L" MiB") && Same(Num(256, 0, UiLang::De) + L" MiB", L"256 MiB"),
          "256 MiB reads the same in both languages", Both(Num(256, 0, UiLang::De) + L" MiB", L"256 MiB"));
    Check(Same(Num(44) + L" px", Num(44.0, 0, UiLang::En) + L" px") && Same(Num(44.0, 0, UiLang::De) + L" px", L"44 px"),
          "44 px reads the same in both languages", Both(Num(44.0, 0, UiLang::De) + L" px", L"44 px"));
    Check(Same(Num(68.0, 0, UiLang::De) + L" %", L"68 %") && Same(Num(67.6, 0, UiLang::En) + L" %", L"68 %"),
          "a percentage is a whole number, the same text in both languages", Both(Num(67.6, 0, UiLang::En) + L" %", L"68 %"));

    // Str with arguments goes through the same fill
    Check(Same(Fill(Text(UiKey::OverlaySpanTooSmall, UiLang::De), nullptr, 0), L"Bereich zu klein"), "Text and Str agree on a row without placeholders");

    if (g_failed == 0) std::printf("ui_strings checks: all passed\n");
    else std::printf("ui_strings checks: %d failed\n", g_failed);
    return g_failed == 0 ? 0 : 1;
}

} // namespace ui
} // namespace privateshot
