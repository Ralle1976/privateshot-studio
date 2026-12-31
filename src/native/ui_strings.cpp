#include "ui_strings.h"

#include <cwchar>

namespace privateshot {
namespace ui {

namespace {

struct Row {
    const wchar_t* de;
    const wchar_t* en;
};

// One row per key, in the order of UiKey; the comment of a row names its key. The
// catalog test reads both lists against each other.
constexpr Row kRows[] = {
    {L"Pfeile = Punkt · Umschalt+Pfeile = Bereich · Eingabe = übernehmen · Strg+Eingabe = Fenster · Esc = zurück", L""},  // OverlayHintKeysLong
    {L"Pfeile · Umschalt spannt · Eingabe übernimmt · Strg+Eingabe Fenster · Esc zurück", L""},  // OverlayHintKeysShort
    {L"Bereich zu klein", L""},  // OverlaySpanTooSmall
    {L"PrivateShot wurde mit Administratorrechten gestartet und bleibt zu. Das Programm braucht keine erhöhten Rechte, bitte normal starten.", L""},  // StartRaisedRefused
    {L"PrivateShot läuft bereits in dieser Sitzung. Die zweite Instanz bleibt zu: Aufnahme-Hotkey und Einstellungsdatei haben genau einen Eigentümer.", L""},  // SecondInstanceRefused
    {L"\u26A0 Nur im Arbeitsspeicher zurückgesetzt: die Lerndatei konnte nicht geschrieben werden.", L"\u26A0 Reset in memory only: the learning file could not be written."},  // ResetNotWritten
    {L"\u26A0 Gelernt im Arbeitsspeicher: die Lerndatei konnte nicht geschrieben werden (+{0} Hashes, +{1} Code-Regex)", L"\u26A0 Learned in memory: the learning file could not be written (+{0} hashes, +{1} code regexes)"},  // LearningNotWritten
    // The warning alone: for the banner of a path that learns without a banner of its own.
    {L"\u26A0 Gelernt im Arbeitsspeicher: die Lerndatei konnte nicht geschrieben werden.", L"\u26A0 Learned in memory: the learning file could not be written."},  // LearningNotWrittenPlain
    // The warning in front of a text that follows it: the banner of a path that learns
    // without a banner of its own, and the banner that follows a learning step.
    {L"\u26A0 Gelernt im Arbeitsspeicher: die Lerndatei konnte nicht geschrieben werden. \u2014 {0}", L"\u26A0 Learned in memory: the learning file could not be written. \u2014 {0}"},  // LearningNotWrittenAfter
    // The same warning as a paragraph of a message box: two lines of its own, then the
    // sentence that says what the user loses.
    {L"\n\n\u26A0 Gelernt im Arbeitsspeicher: die Lerndatei konnte nicht geschrieben werden. Beim n\u00E4chsten Start ist das Gelernte weg.", L"\n\n\u26A0 Learned in memory: the learning file could not be written. The learning is gone at the next start."},  // LearningNotWrittenNote
    // Dialog title when a learn step stays in RAM because the profile could not be written.
    {L"Lernschritt nur im Arbeitsspeicher", L"Learning step in memory only"},  // LearningNotWrittenTitle
    // The toast for a deep scan the user clicked for, whose image was gone when it finished.
    {L"LFM Tiefenscan verworfen: Das Bild wurde inzwischen ersetzt, neu aufgenommen oder gespeichert.", L"LFM deep scan discarded: the image was replaced, recaptured or saved in the meantime."},  // DeepScanDiscarded
    // The File Guard on a file with several pictures: what the copy is (the number of pictures is {0}).
    {L"Die Datei tr\u00E4gt {0} Bilder: Die Kopie ist ein PDF (\u201E<Stammname>_geschwaerzt.pdf\u201C) mit einem Bild pro Seite. Das Original bleibt, es wird nicht ersetzt.", L"The file carries {0} pictures: the copy is a PDF (\u201C<name>_geschwaerzt.pdf\u201D) with one picture per page. The original stays and is not replaced."},  // GuardMultiFrameNote
    // The same from the engine when replace mode is asked for all the same.
    {L"Nicht ersetzt: Eine Datei mit mehreren Bildern wird als geschw\u00E4rztes PDF kopiert, nie an Stelle des Originals. Bitte eine geschw\u00E4rzte Kopie erstellen.", L"Not replaced: a file with several pictures is copied as a redacted PDF, never in place of the original. Please create a redacted copy."},  // GuardMultiFrameNotReplaced
};

static_assert(sizeof(kRows) / sizeof(kRows[0]) == static_cast<size_t>(UiKey::Count), "every key has its row");

bool IsDigit(wchar_t ch) { return ch >= L'0' && ch <= L'9'; }

} // namespace

UiLang Lang() {
    // German until the switch of block M is built: no mixed language leaves the house.
    return UiLang::De;
}

UiLang DefaultLang(LangLine line, bool display_language_german) {
    switch (line) {
    case LangLine::NoFile:
        return display_language_german ? UiLang::De : UiLang::En;
    case LangLine::En:
        return UiLang::En;
    default:
        return UiLang::De;
    }
}

std::wstring_view Text(UiKey key, UiLang lang) {
    const Row& row = kRows[static_cast<size_t>(key)];
    return lang == UiLang::En ? row.en : row.de;
}

std::wstring Fill(std::wstring_view pattern, const std::wstring* args, size_t count) {
    std::wstring out;
    out.reserve(pattern.size());
    for (size_t i = 0; i < pattern.size(); ++i) {
        if (i + 2 < pattern.size() && pattern[i] == L'{' && IsDigit(pattern[i + 1]) && pattern[i + 2] == L'}') {
            const size_t index = static_cast<size_t>(pattern[i + 1] - L'0');
            if (index < count) {
                out += args[index];
                i += 2;
                continue;
            }
        }
        out += pattern[i];
    }
    return out;
}

std::wstring Num(double value, int digits, UiLang lang) {
    wchar_t buffer[64] = {};
    swprintf(buffer, 64, L"%.*f", digits, value);
    std::wstring text = buffer;
    // The C locale picks the character swprintf wrote; the language picks the reader's.
    const wchar_t separator = lang == UiLang::De ? L',' : L'.';
    for (wchar_t& ch : text) {
        if (ch == L'.' || ch == L',') ch = separator;
    }
    return text;
}

std::wstring Num(double value, int digits) { return Num(value, digits, Lang()); }

std::wstring Num(long long value) {
    wchar_t buffer[32] = {};
    swprintf(buffer, 32, L"%lld", value);
    return buffer;
}

} // namespace ui
} // namespace privateshot
