// What an answer of the diagnostic pipe may carry (block N of the session wall):
// coordinates, confidence values, file names - no recognized text, no picture
// bytes, no path. The server holds every answer against this before it leaves
// the process; the self-test holds the answers of its run against it as well.
#pragma once
#include <string>

namespace privateshot {
namespace diag {

// The name of the first thing the answer must not carry, or nullptr when it is clean.
// A field is matched as a JSON key (`"text":`). A path by its drive - one letter, then a
// separator in either form, the JSON escaping doubles a backslash - or by two backslashes
// wherever they stand once that is undone. A picture by its file signature (raw and base64).
inline const char* AnswerCarriesContent(const std::string& answer) {
    static const char* const kKeys[] = {
        "text", "reason", "file_path", "current_path", "watched_roots", "excluded_folders",
        "out_png", "path", "bgra", "base64", "image", "image_data", "pixels",
    };
    for (const char* key : kKeys) {
        const std::string needle = std::string("\"") + key + "\":";
        if (answer.find(needle) != std::string::npos) return key;
    }
    const auto letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
    for (size_t i = 1; i + 1 < answer.size(); ++i) {
        // A drive is one letter: the letter of a scheme (https://) has more letters before it.
        if (answer[i] == ':' && letter(answer[i - 1]) && (i < 2 || !letter(answer[i - 2])) &&
            (answer[i + 1] == '/' || answer[i + 1] == '\\')) return "path";
    }
    // A way to a share or a device: two backslashes in the value. The pipe's own name is the one
    // way that is none: it names its namespace first.
    static const std::string kDouble = "\\\\\\\\";          // four in the JSON text
    static const std::string kOwnWay = ".\\\\pipe\\\\";    // what follows them there
    for (size_t at = answer.find(kDouble); at != std::string::npos; at = answer.find(kDouble, at + 1)) {
        if (answer.compare(at + kDouble.size(), kOwnWay.size(), kOwnWay) != 0) return "path";
    }
    // Two forward slashes are that way too, as Win32 takes it - as they stand or with the slash
    // escaped. A scheme that names them is an address of the web and no path: the two of the web
    // only. Any other one names a share, a device or a host (smb://, file://server/, ftp://).
    static const char* const kForwardWays[] = {"//", "\\/\\/"};
    const auto scheme_char = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
               c == '+' || c == '-' || c == '.';
    };
    for (const char* way : kForwardWays) {
        for (size_t at = answer.find(way); at != std::string::npos; at = answer.find(way, at + 1)) {
            if (at == 0 || answer[at - 1] != ':') return "path";
            // The scheme is the word that ends before the colon.
            size_t start = at - 1;
            while (start > 0 && scheme_char(answer[start - 1])) --start;
            const std::string scheme = answer.substr(start, at - 1 - start);
            if (scheme != "http" && scheme != "https") return "path";
        }
    }
    if (answer.find("\x89PNG") != std::string::npos ||
        answer.find("iVBORw0KGgo") != std::string::npos ||
        answer.find("\"data:image/") != std::string::npos ||
        answer.find("\xFF\xD8\xFF") != std::string::npos ||
        answer.find("/9j/") != std::string::npos ||
        (answer.find("RIFF") != std::string::npos && answer.find("WEBP") != std::string::npos) ||
        answer.find("UklGR") != std::string::npos) {
        return "picture";
    }
    return nullptr;
}

// The last member of a path: the file or folder name, without the way to it.
inline std::wstring LeafName(const std::wstring& path) {
    std::wstring rest = path;
    while (!rest.empty() && (rest.back() == L'\\' || rest.back() == L'/')) {
        rest.pop_back();
    }
    size_t sep = rest.find_last_of(L'\\');
    const size_t slash = rest.find_last_of(L'/');
    if (slash != std::wstring::npos && (sep == std::wstring::npos || slash > sep)) {
        sep = slash;
    }
    return sep == std::wstring::npos ? rest : rest.substr(sep + 1);
}

} // namespace diag
} // namespace privateshot
