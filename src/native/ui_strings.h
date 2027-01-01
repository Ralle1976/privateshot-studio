#pragma once

// The catalog of interface text (block M): every string the program shows, German and
// English side by side in the source, and nothing else.
//
// What stands in the picture is content and never enters this file: recognition
// words, patterns and rules are vocabulary of the detector, not of the interface - a
// translation must not be able to change what gets redacted. Symbol marks (✓ ⚠ ▾)
// keep their own seam underneath (ui_text). Nothing is read from disk: two languages
// in the executable, no language files, no second translation in the installer.

#include <cstddef>
#include <string>
#include <string_view>

namespace privateshot {
namespace ui {

enum class UiLang {
    De,
    En,
};

enum class UiKey : unsigned {
    OverlayHintKeysLong,
    OverlayHintKeysShort,
    OverlaySpanTooSmall,
    StartRaisedRefused,
    SecondInstanceRefused,
    ResetNotWritten,
    LearningNotWritten,
    LearningNotWrittenPlain,
    LearningNotWrittenAfter,
    LearningNotWrittenNote,
    LearningNotWrittenTitle,
    DeepScanDiscarded,
    // The guard refuses a file with several pictures, or one whose number nobody knows: it reads the first only.
    GuardMultiPictureCount,
    GuardMultiPictureUnknown,
    GuardMultiPictureTitle,
    Count,
};

// What a settings file says about the language.
enum class LangLine {
    NoFile,  // there is no settings file
    Absent,  // the file carries no lang= line
    De,      // lang=de
    En,      // lang=en
};

// The language the interface speaks: German until the switch of block M exists.
UiLang Lang();

// The language a start implies - a pure function of the file and of the display
// language, so the test can feed both display languages on any machine. An
// existing file without the line stays German: an update never changes anybody's
// language. Only a missing file follows the display language.
UiLang DefaultLang(LangLine line, bool display_language_german);

// The catalog row as written. Placeholders {0}, {1}, ... stay unfilled, and English
// is empty until the area's translation exists (block M).
std::wstring_view Text(UiKey key, UiLang lang);

// Fills {0}, {1}, ... of a pattern with the arguments it gets, in any order and as
// often as it names them. A placeholder without an argument stays visible.
std::wstring Fill(std::wstring_view pattern, const std::wstring* args, size_t count);

inline std::wstring Str(UiKey key) { return Fill(Text(key, Lang()), nullptr, 0); }

inline std::wstring Str(UiKey key, const std::wstring& a) { return Fill(Text(key, Lang()), &a, 1); }

inline std::wstring Str(UiKey key, const std::wstring& a, const std::wstring& b) {
    const std::wstring args[2] = {a, b};
    return Fill(Text(key, Lang()), args, 2);
}

// A number inside interface text: decimal comma in German, point in English,
// whatever the C locale says. Units (px, MiB, %) and clock times are text and stay
// as written. An integer reads the same in both languages.
std::wstring Num(double value, int digits, UiLang lang);
std::wstring Num(double value, int digits);
std::wstring Num(long long value);

} // namespace ui
} // namespace privateshot
