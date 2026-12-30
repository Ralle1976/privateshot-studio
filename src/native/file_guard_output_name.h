// The name the file guard gives its own output, recognised on a path: `<stem>_geschwaerzt<ext>`,
// with ` (2)`, ` (3)` ... or `_<ticks>` behind the mark while the name is taken — the three forms
// FindFreeRedactedCopyPath writes. The watcher sends no file of that name through the scanner
// again, however late a synchroniser reports the copy (session wall, block N9). Nothing in here
// but <string>, so the check on it builds on any host (tests/test_guard_own_output.py).
#ifndef PRIVATESHOT_FILE_GUARD_OUTPUT_NAME_H
#define PRIVATESHOT_FILE_GUARD_OUTPUT_NAME_H

#include <string>

inline bool IsRedactedCopyName(const std::wstring& path) {
    const size_t slash = path.find_last_of(L"\\/");
    const std::wstring name = path.substr(slash == std::wstring::npos ? 0 : slash + 1);
    const size_t dot = name.rfind(L'.');
    std::wstring stem = (dot == std::wstring::npos || dot == 0) ? name : name.substr(0, dot);
    // the number behind the mark: `_<ticks>`, or ` (n)`
    size_t end = stem.size();
    while (end > 0 && stem[end - 1] >= L'0' && stem[end - 1] <= L'9') --end;
    if (end < stem.size() && end > 0 && stem[end - 1] == L'_') {
        stem.resize(end - 1);
    } else if (stem.size() >= 4 && stem.back() == L')') {
        const size_t open = stem.rfind(L" (");
        if (open == std::wstring::npos || open + 2 >= stem.size() - 1) return false;
        if (stem.substr(open + 2, stem.size() - open - 3).find_first_not_of(L"0123456789") != std::wstring::npos) return false;
        stem.resize(open);
    }
    static const std::wstring kMark = L"_geschwaerzt";
    if (stem.size() <= kMark.size()) return false;
    const size_t offset = stem.size() - kMark.size();
    for (size_t i = 0; i < kMark.size(); ++i) {
        wchar_t ch = stem[offset + i];
        if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch + (L'a' - L'A'));
        if (ch != kMark[i]) return false;
    }
    return true;
}

#endif // PRIVATESHOT_FILE_GUARD_OUTPUT_NAME_H
