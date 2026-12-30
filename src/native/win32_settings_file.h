// The settings file of the interface (block N6): its fields in the order the
// file writes them, the one reader and the one writer, and the way the file is
// written - never in place, but through a file beside it that takes its place
// in one step. A field the file does not carry, or carries as rubbish, keeps
// its default. The selftest works on streams and on a file of its own in the
// temp folder, never on the file of the user.
// A part of the app's one translation unit: main_win32.cpp includes it in
// definition order, nothing else does.
#ifndef PRIVATESHOT_WIN32_SETTINGS_FILE_H
#define PRIVATESHOT_WIN32_SETTINGS_FILE_H

namespace {

std::wstring ToWide(const std::string& s);
std::string ToUtf8(const std::wstring& s);

// The fields of the file, in the order its numbers are written.
struct UiSettings {
    float scale = 1.25f;  // the default follows the DPI of the desktop
    bool dark = false;
    int cvd = 0;
    bool patterns = true;
    int delay_sec = 3;
    UINT hotkey_mods = MOD_CONTROL | MOD_SHIFT;
    UINT hotkey_vk = 'S';
    bool deepscan = true;
    unsigned cat_mask = PS_CAT_ALL;
    bool diag_pipe = false;
    std::wstring quick_pattern = L"PrivateShot_%Y-%m-%d_%H-%M-%S";
};

UiSettings DefaultUiSettings(float dpi) {
    UiSettings s;
    s.scale = std::max(1.30f, std::min(1.85f, (dpi / 96.0f) * 1.25f));
    return s;
}

bool SameSettings(const UiSettings& a, const UiSettings& b) {
    return a.scale == b.scale && a.dark == b.dark && a.cvd == b.cvd && a.patterns == b.patterns && a.delay_sec == b.delay_sec &&
           a.hotkey_mods == b.hotkey_mods && a.hotkey_vk == b.hotkey_vk && a.deepscan == b.deepscan && a.cat_mask == b.cat_mask &&
           a.diag_pipe == b.diag_pipe && a.quick_pattern == b.quick_pattern;
}

// Reads into settings that start as their defaults. The numbers come first in
// a fixed order, then lines of key=value. Whatever is not understood is read
// past; a number out of range leaves its field at the default. Once a number
// is unreadable the stream has failed, so the fields after it stay at their
// defaults too - which is what a damaged file should cost.
void ReadUiSettings(std::istream& in, UiSettings& s) {
    float scale = 0.0f;
    if (in >> scale && scale >= 0.90f && scale <= 2.20f) s.scale = scale;
    int dark = 0, cvd = 0, patterns = 0, delay_sec = 0;
    if (in >> dark && (dark == 0 || dark == 1)) s.dark = dark != 0;
    if (in >> cvd && cvd >= 0 && cvd <= 4) s.cvd = cvd;
    if (in >> patterns && (patterns == 0 || patterns == 1)) s.patterns = patterns != 0;
    if (in >> delay_sec && delay_sec >= 1 && delay_sec <= 120) s.delay_sec = delay_sec;
    unsigned hotkey_mods = 0, hotkey_vk = 0;
    if (in >> hotkey_mods >> hotkey_vk && hotkey_vk <= 0xFF) {
        s.hotkey_mods = hotkey_mods & (MOD_CONTROL | MOD_SHIFT | MOD_ALT);
        s.hotkey_vk = hotkey_vk;
    }
    int deepscan = 0;
    if (in >> deepscan && (deepscan == 0 || deepscan == 1)) s.deepscan = deepscan != 0;
    unsigned cat_mask = 0;
    if (in >> cat_mask) {
        unsigned cat_version = 1;
        if (!(in >> cat_version)) cat_version = 1;
        if (cat_version < 2 && (cat_mask == 31 || (cat_mask & PS_CAT_ADDRESS))) cat_mask |= PS_CAT_CUSTOM;
        // The IP layer is opt-in: a config written before it existed must not switch it on silently.
        if (cat_version < 3) cat_mask &= ~PS_CAT_IP;
        s.cat_mask = cat_mask & (PS_CAT_ALL | PS_CAT_IP);
    }
    std::string token;
    while (in >> token) {
        // Only the line with its name switches the pipe: a bare number is a line of another file.
        if (token == "diag_pipe=1") s.diag_pipe = true;
        else if (token == "diag_pipe=0") s.diag_pipe = false;
        else if (token.rfind("quick_pattern=", 0) == 0) {
            const std::wstring pattern = ToWide(token.substr(std::strlen("quick_pattern=")));
            if (!pattern.empty()) s.quick_pattern = pattern;
        }
    }
}

// The text of the file, as the reader takes it. The two change together.
std::string WriteUiSettings(const UiSettings& s) {
    std::ostringstream out;
    out << s.scale << " " << (s.dark ? 1 : 0) << " " << s.cvd << " " << (s.patterns ? 1 : 0) << " " << s.delay_sec << " "
        << s.hotkey_mods << " " << s.hotkey_vk << " " << (s.deepscan ? 1 : 0) << " " << s.cat_mask << " 3\n"
        << "diag_pipe=" << (s.diag_pipe ? 1 : 0) << "\n"
        << "quick_pattern=" << ToUtf8(s.quick_pattern) << "\n";
    return out.str();
}

// Writes the text through a file beside the target. A program that is ended
// while saving leaves either the old file or the new one, never half of one;
// when the old file cannot be replaced it stays as it was.
bool ReplaceFileWith(const std::wstring& path, const std::string& text) {
    const std::wstring tmp = path + L".tmp";
    {
        const HANDLE file = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return false;
        DWORD written = 0;
        const bool whole = WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) != FALSE &&
                           written == static_cast<DWORD>(text.size());
        if (whole) FlushFileBuffers(file);
        CloseHandle(file);
        if (!whole) {
            DeleteFileW(tmp.c_str());
            return false;
        }
    }
    if (ReplaceFileW(path.c_str(), tmp.c_str(), nullptr, REPLACEFILE_IGNORE_MERGE_ERRORS, nullptr, nullptr)) return true;
    // No old file yet: the new one only has to take the name.
    if (GetLastError() == ERROR_FILE_NOT_FOUND && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH)) return true;
    DeleteFileW(tmp.c_str());
    return false;
}

int RunSettingsSelfTest() {
    int failures = 0;
    const auto check = [&failures](bool ok, const char* text) {
        printf(ok ? "[OK]   %s\n" : "[FAIL] %s\n", text);
        if (!ok) ++failures;
    };
    const auto read = [](const std::string& text) {
        UiSettings s = DefaultUiSettings(96.0f);
        std::istringstream in(text);
        ReadUiSettings(in, s);
        return s;
    };
    const UiSettings defaults = DefaultUiSettings(96.0f);

    check(SameSettings(read(""), defaults), "an empty file leaves every field at its default");
    check(SameSettings(read("wide 1 2 0 7 3 65 1 31 3\ndiag_pipe=1\nquick_pattern=Shot_%n\n"), defaults),
          "rubbish in the first number leaves every field at its default");
    {
        const UiSettings s = read("1.50 1 2 0 7 3 65 1 31 3\n");
        check(s.scale == 1.50f && s.dark && s.cvd == 2 && !s.patterns && s.delay_sec == 7 && s.hotkey_mods == 3 && s.hotkey_vk == 65 &&
                  s.deepscan && s.cat_mask == 31 && !s.diag_pipe,
              "a well-formed file is taken field by field");
    }
    {
        const UiSettings s = read("99 1 2 0 7 3 65 1 31 3\n");
        check(s.scale == defaults.scale && s.dark && s.delay_sec == 7, "a scale out of range leaves the default, the other fields are taken");
    }
    {
        const UiSettings s = read("1.50 7 2 1 7 3 65 1 31 3\n");
        check(!s.dark && s.scale == 1.50f && s.cvd == 2, "a switch written as 7 is not a switch: the field keeps its default");
    }
    {
        const UiSettings s = read("1.50 1 9 1 7 3 65 1 31 3\n");
        check(s.cvd == defaults.cvd && s.delay_sec == 7, "a colour mode out of range leaves the default");
    }
    {
        const UiSettings s = read("1.50 1 2 5 0 3 65 1 31 3\n");
        check(s.patterns && s.delay_sec == defaults.delay_sec, "a switch out of range and a delay out of range leave their defaults");
    }
    {
        const UiSettings s = read("1.50 1 2 1 7 3 99999 1 31 3\n");
        check(s.hotkey_vk == defaults.hotkey_vk && s.hotkey_mods == defaults.hotkey_mods,
              "a key code that is no key leaves the default hotkey");
    }
    {
        const UiSettings s = read("1.50 1 2 1 7 3 65 1 31 3\nlang=en\nfoo=bar\ndiag_pipe=1\n");
        check(s.diag_pipe && s.hotkey_vk == 65 && s.quick_pattern == defaults.quick_pattern, "unknown lines are read past");
    }
    {
        // A bare number alone tells the two readers apart: the old one took it for the pipe's line.
        const UiSettings s = read("1.50 1 2 1 7 3 65 1 31 3\n1\n");
        check(s.diag_pipe == defaults.diag_pipe, "a bare number is no line of this file: the pipe stays as it was");
    }
    {
        const UiSettings s = read("1.50 1 2 1 7 3 65 1 31 3\ndiag_pipe=1\n0\n");
        check(s.diag_pipe, "a bare zero after the pipe's line does not switch it off");
    }
    {
        const UiSettings s = read("1.50 1 2 1 7 3 65 1 31 3\nquick_pattern=\n");
        check(s.quick_pattern == defaults.quick_pattern, "an empty quick pattern leaves the default");
    }
    {
        UiSettings t;
        t.scale = 1.75f;
        t.dark = true;
        t.cvd = 3;
        t.patterns = false;
        t.delay_sec = 12;
        t.hotkey_mods = MOD_ALT | MOD_CONTROL;
        t.hotkey_vk = VK_F9;
        t.deepscan = false;
        t.cat_mask = PS_CAT_ALL | PS_CAT_IP;
        t.diag_pipe = true;
        t.quick_pattern = L"Schuss_%Y";
        check(SameSettings(read(WriteUiSettings(t)), t), "what the writer writes the reader reads back unchanged");
    }

    wchar_t tmp_dir[MAX_PATH] = {0};
    const DWORD tmp_len = GetTempPathW(MAX_PATH, tmp_dir);
    // Named after the process: two self-tests on one machine do not hold each other's file.
    const std::wstring dir = std::wstring(tmp_dir, tmp_len) + L"PrivateShotSettingsSelfTest." + std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(dir.c_str(), nullptr);
    const std::wstring path = dir + L"\\privateshot_ui.cfg";
    const std::wstring tmp = path + L".tmp";
    const auto content = [&path]() {
        std::ifstream in(path);
        return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    };
    if (tmp_len == 0) {
        check(false, "the temp folder can be found");
    } else {
        check(ReplaceFileWith(path, "old") && content() == "old" && GetFileAttributesW(tmp.c_str()) == INVALID_FILE_ATTRIBUTES,
              "a first save creates the file and leaves nothing beside it");
        check(ReplaceFileWith(path, "new") && content() == "new" && GetFileAttributesW(tmp.c_str()) == INVALID_FILE_ATTRIBUTES,
              "a save over an old file puts the new text there and leaves nothing beside it");
        // A file another program holds without sharing is the case in which the old text has to survive.
        const HANDLE held = CreateFileW(path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        const bool held_ok = held != INVALID_HANDLE_VALUE;
        const bool refused = !ReplaceFileWith(path, "third");
        if (held_ok) CloseHandle(held);
        check(held_ok && refused && content() == "new" && GetFileAttributesW(tmp.c_str()) == INVALID_FILE_ATTRIBUTES,
              "a file that cannot be replaced stays as it was and leaves nothing beside it");
        DeleteFileW(path.c_str());
    }
    RemoveDirectoryW(dir.c_str());
    return failures == 0 ? 0 : 1;
}

} // namespace

#endif // PRIVATESHOT_WIN32_SETTINGS_FILE_H
