#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <unknwn.h>
#include <objidl.h>
#include <ole2.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <wincodec.h>
#include <gdiplus.h>
#include <robuffer.h>
#include <bcrypt.h>

#ifdef GetCurrentTime
#undef GetCurrentTime
#endif

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Data.Pdf.h>
#include <winrt/Windows.Storage.Streams.h>

#pragma comment(lib, "kernel32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "shlwapi.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "windowsapp.lib")
#pragma comment(lib, "advapi32.lib")

#include "file_guard.h"
#include "file_guard_output_name.h"
#include "export_policy.h"
#include "image_decode.h"
#include "image_file_io.h"
#include "ui_strings.h"
#include "redaction_ops.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace privateshot {
namespace guard {

namespace {

constexpr uint64_t kMaxGuardFileBytes = 80ULL * 1024ULL * 1024ULL; // 80 MB limit
constexpr uint64_t kMinGuardImageBytes = 2048ULL; // Skip tiny <2 KB icon/sprite files
constexpr int kMaxPdfPagesToScan = 50;
constexpr int kMaxMailBodyPages = 30;
constexpr int kMailPageWidth = 1240;
constexpr int kMailPageHeight = 1754;

struct ScopedComInit {
    HRESULT hr = E_FAIL;
    explicit ScopedComInit(DWORD coinit = COINIT_MULTITHREADED) {
        hr = CoInitializeEx(nullptr, coinit);
    }
    ~ScopedComInit() {
        if (hr == S_OK || hr == S_FALSE) {
            CoUninitialize();
        }
    }
};

void EnsureGdiplusStarted() {
    static std::once_flag s_flag;
    static ULONG_PTR s_token = 0;
    std::call_once(s_flag, []() {
        Gdiplus::GdiplusStartupInput input;
        Gdiplus::GdiplusStartup(&s_token, &input, nullptr);
    });
}

void SecureZeroString(std::string& s) {
    if (!s.empty()) {
        RtlSecureZeroMemory(s.data(), s.size());
        s.clear();
        s.shrink_to_fit();
    }
}

void SecureZeroWString(std::wstring& ws) {
    if (!ws.empty()) {
        RtlSecureZeroMemory(ws.data(), ws.size() * sizeof(wchar_t));
        ws.clear();
        ws.shrink_to_fit();
    }
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return std::wstring();
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}

std::wstring BytesToWideSmart(const char* data, size_t len, UINT fallback_cp = 1252) {
    if (!data || len == 0) return std::wstring();
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data, static_cast<int>(len), nullptr, 0);
    UINT cp = CP_UTF8;
    DWORD flags = MB_ERR_INVALID_CHARS;
    if (n <= 0) {
        cp = fallback_cp;
        flags = 0;
        n = MultiByteToWideChar(cp, flags, data, static_cast<int>(len), nullptr, 0);
        if (n <= 0) {
            cp = CP_ACP;
            n = MultiByteToWideChar(cp, 0, data, static_cast<int>(len), nullptr, 0);
        }
    }
    if (n <= 0) return std::wstring();
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(cp, flags, data, static_cast<int>(len), w.data(), n);
    while (!w.empty() && w.back() == L'\0') w.pop_back();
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

std::wstring ToLowerWide(const std::wstring& s) {
    if (s.empty()) return std::wstring();
    std::wstring out(s.size(), L'\0');
    int n = LCMapStringEx(
        LOCALE_NAME_INVARIANT,
        LCMAP_LOWERCASE,
        s.data(),
        static_cast<int>(s.size()),
        out.data(),
        static_cast<int>(out.size()),
        nullptr,
        nullptr,
        0
    );
    if (n <= 0) {
        out = s;
        for (wchar_t& c : out) {
            if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
        }
        return out;
    }
    out.resize(static_cast<size_t>(n));
    return out;
}

std::string ToLowerAscii(const std::string& s) {
    std::string out = s;
    for (char& c : out) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return out;
}

std::string TrimAscii(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) ++a;
    size_t b = s.size();
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) --b;
    return s.substr(a, b - a);
}

std::wstring TrimWide(const std::wstring& s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == L' ' || s[a] == L'\t' || s[a] == L'\r' || s[a] == L'\n')) ++a;
    size_t b = s.size();
    while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\t' || s[b - 1] == L'\r' || s[b - 1] == L'\n')) --b;
    return s.substr(a, b - a);
}

bool IsDriveRootPath(const std::wstring& p) {
    return p.size() == 3 &&
           ((p[0] >= L'A' && p[0] <= L'Z') || (p[0] >= L'a' && p[0] <= L'z')) &&
           p[1] == L':' && (p[2] == L'\\' || p[2] == L'/');
}

// A UNC share root (\\server\share) is the network equivalent of a drive root: excluding
// or watching it would cover a complete share.
bool IsUncShareRootPath(const std::wstring& p) {
    if (p.size() < 5 || p[0] != L'\\' || p[1] != L'\\') return false;
    size_t sep = p.find(L'\\', 2);
    if (sep == std::wstring::npos || sep == 2) return false;
    return p.find(L'\\', sep + 1) == std::wstring::npos && p.size() > sep + 1;
}

bool IsRootLikePath(const std::wstring& p) {
    return IsDriveRootPath(p) || IsUncShareRootPath(p);
}

std::wstring CanonicalizePath(const std::wstring& raw_path) {
    if (raw_path.empty()) return std::wstring();
    std::wstring p = TrimWide(raw_path);
    if (p.empty()) return std::wstring();

    // Extended-length prefixes would hide drive roots and share roots from the safety
    // checks below (\\?\C:\ is not recognized as C:\). Normalize them away.
    if (p.rfind(L"\\\\?\\UNC\\", 0) == 0) {
        p = L"\\\\" + p.substr(8);
    } else if (p.rfind(L"\\\\?\\", 0) == 0) {
        p = p.substr(4);
    }
    // "C:" is drive-relative and would be expanded to the current directory of that drive.
    if (p.size() == 2 && p[1] == L':') {
        p.push_back(L'\\');
    }

    DWORD needed = GetFullPathNameW(p.c_str(), 0, nullptr, nullptr);
    if (needed > 0) {
        std::wstring buf(static_cast<size_t>(needed) + 1, L'\0');
        DWORD len = GetFullPathNameW(p.c_str(), needed + 1, buf.data(), nullptr);
        if (len > 0 && len <= needed) {
            buf.resize(static_cast<size_t>(len));
            p = std::move(buf);
        }
    }
    for (wchar_t& c : p) {
        if (c == L'/') c = L'\\';
    }
    while (p.size() > 3 && p.back() == L'\\') {
        p.pop_back();
    }
    if (p.size() == 2 && p[1] == L':') {
        p.push_back(L'\\');
    }
    if (IsDriveRootPath(p) && p[0] >= L'a' && p[0] <= L'z') {
        p[0] = static_cast<wchar_t>(p[0] - L'a' + L'A');
    }
    return p;
}

std::wstring CanonicalPathKey(const std::wstring& path) {
    return ToLowerWide(CanonicalizePath(path));
}

std::wstring FileNameFromPath(const std::wstring& path) {
    size_t pos = path.find_last_of(L"\\/");
    return (pos == std::wstring::npos) ? path : path.substr(pos + 1);
}

std::wstring ParentDirOfPath(const std::wstring& path) {
    size_t pos = path.find_last_of(L"\\/");
    if (pos == std::wstring::npos) return L".";
    if (pos == 2 && path.size() >= 3 && path[1] == L':') return path.substr(0, 3);
    return path.substr(0, pos);
}

std::wstring FileExtensionLower(const std::wstring& path_or_name) {
    std::wstring fname = FileNameFromPath(path_or_name);
    size_t dot = fname.find_last_of(L'.');
    if (dot == std::wstring::npos) return std::wstring();
    return ToLowerWide(fname.substr(dot));
}

std::wstring StemFromPath(const std::wstring& path) {
    std::wstring fname = FileNameFromPath(path);
    size_t dot = fname.find_last_of(L'.');
    if (dot == std::wstring::npos || dot == 0) return fname;
    return fname.substr(0, dot);
}

std::wstring JoinWinPath(const std::wstring& dir, const std::wstring& rel) {
    if (dir.empty()) return rel;
    if (rel.empty()) return dir;
    std::wstring a = dir;
    if (a.back() != L'\\' && a.back() != L'/') a.push_back(L'\\');
    size_t start = 0;
    while (start < rel.size() && (rel[start] == L'\\' || rel[start] == L'/')) ++start;
    return a + rel.substr(start);
}

// Adds the Windows extended-length prefix (\\?\ or \\?\UNC\) when a path nears
// MAX_PATH so file operations still succeed with LongPathsEnabled = 0.
std::wstring ToExtendedPath(const std::wstring& path) {
    if (path.empty() || path.rfind(L"\\\\?\\", 0) == 0 || path.size() < 240) return path;
    std::wstring norm = path;
    for (wchar_t& c : norm) {
        if (c == L'/') c = L'\\';
    }
    if (norm.rfind(L"\\\\", 0) == 0) {
        return L"\\\\?\\UNC\\" + norm.substr(2);
    }
    if (norm.size() >= 3 &&
        ((norm[0] >= L'A' && norm[0] <= L'Z') || (norm[0] >= L'a' && norm[0] <= L'z')) &&
        norm[1] == L':' && norm[2] == L'\\') {
        return L"\\\\?\\" + norm;
    }
    return path;
}

bool ClassifyFileKind(const std::wstring& path_or_name, GuardFileKind& out_kind) {
    std::wstring fname_low = ToLowerWide(FileNameFromPath(path_or_name));
    if (fname_low.size() >= 13 &&
        fname_low.compare(fname_low.size() - 13, 13, L".ps_guard_tmp") == 0) {
        return false;
    }
    std::wstring ext = FileExtensionLower(fname_low);
    if (ext == L".png" || ext == L".jpg" || ext == L".jpeg" ||
        ext == L".bmp" || ext == L".tif" || ext == L".tiff" ||
        ext == L".gif" || ext == L".webp") {
        out_kind = GuardFileKind::IMAGE;
        return true;
    }
    if (ext == L".pdf") {
        out_kind = GuardFileKind::PDF;
        return true;
    }
    if (ext == L".msg") {
        out_kind = GuardFileKind::MSG;
        return true;
    }
    if (ext == L".eml") {
        out_kind = GuardFileKind::EML;
        return true;
    }
    return false;
}

bool IsImageAttachmentExt(const std::wstring& ext) {
    return ext == L".png" || ext == L".jpg" || ext == L".jpeg" ||
           ext == L".bmp" || ext == L".tif" || ext == L".tiff" ||
           ext == L".gif" || ext == L".webp";
}

bool IsTinyIconOrThumbnailDimensions(int w, int h) {
    return (w < 120 || h < 50 || (w == h && w <= 128));
}

bool ShouldSkipSubdirName(const std::wstring& dir_name) {
    if (dir_name.empty() || dir_name == L"." || dir_name == L"..") return true;
    // Skip ALL hidden dot-prefixed directories (.git, .vscode, .cache, .nuget, .cargo, .local, ...)
    if (dir_name[0] == L'.') return true;
    std::wstring low = ToLowerWide(dir_name);
    static const std::unordered_set<std::wstring> kSkipDirs = {
        L"windows",
        L"program files",
        L"program files (x86)",
        L"programdata",
        L"$recycle.bin",
        L"system volume information",
        L"appdata",
        L"node_modules",
        L"vendor",
        L"bower_components",
        L"build",
        L"privateshot_portable",
        // Developer, package manager, log, tool-output & build artifact directories
        L"__pycache__",
        L"venv",
        L"site-packages",
        L"target",
        L"dist",
        L"obj",
        L"packages",
        L"logs",
        L"crashdumps",
        L"tool-results",
        // Game launchers & texture/asset libraries
        L"steam",
        L"steamlibrary",
        L"steamapps",
        L"epic games",
        L"xboxgames",
        L"riot games",
        L"ubisoft",
        L"ubisoft game launcher",
        L"ea games",
        L"gog games",
        L"battle.net",
        // OS, driver, temp & Explorer icon/thumbnail caches
        L"windowsapps",
        L"perflogs",
        L"recovery",
        L"$winreagent",
        L"msocache",
        L"intel",
        L"nvidia",
        L"amd",
        L"temp",
        L"tmp",
        L"inetcache",
        L"explorer",
        L"iconcache",
        L"thumbcache",
        L"d3dscache",
        L"shadercache"
    };
    if (kSkipDirs.count(low) > 0) return true;
    if (low.rfind(L"privateshot_portable_", 0) == 0) return true;
    return false;
}

int SubdirScanPriority(const std::wstring& parent_dir, const std::wstring& subdir_low) {
    // Lower priority number = scanned earlier (pushed LAST onto LIFO stack)
    if (IsDriveRootPath(parent_dir)) {
        if (subdir_low == L"users" || subdir_low == L"benutzer") return 0;
        return 1;
    }
    static const std::unordered_set<std::wstring> kUserDocFirst = {
        L"desktop", L"documents", L"dokumente", L"eigene dateien",
        L"downloads", L"pictures", L"bilder", L"screenshots", L"onedrive"
    };
    if (kUserDocFirst.count(subdir_low) > 0) return 0;
    static const std::unordered_set<std::wstring> kSecondaryLast = {
        L"public", L"\u00F6ffentlich", L"default", L"all users",
        L"source", L"repos", L"videos", L"music", L"musik",
        L"favorites", L"favoriten", L"links", L"contacts", L"kontakte",
        L"searches", L"suchvorg\u00E4nge", L"saved games", L"gespeicherte spiele"
    };
    if (kSecondaryLast.count(subdir_low) > 0) return 2;
    return 1;
}

bool RelativePathHasSkippedDir(const std::wstring& rel_path) {
    size_t pos = 0;
    while (pos < rel_path.size()) {
        size_t sep = rel_path.find_first_of(L"\\/", pos);
        if (sep == std::wstring::npos) {
            break; // final component is the filename itself
        }
        if (sep > pos) {
            std::wstring seg = rel_path.substr(pos, sep - pos);
            if (ShouldSkipSubdirName(seg)) return true;
        }
        pos = sep + 1;
    }
    return false;
}

std::string Sha256HexBcrypt(const void* data, size_t len) {
    BCRYPT_ALG_HANDLE hAlg = nullptr;
    if (BCryptOpenAlgorithmProvider(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0 || !hAlg) {
        return std::string();
    }
    DWORD obj_len = 0, cb_res = 0;
    if (BCryptGetProperty(hAlg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&obj_len), sizeof(obj_len), &cb_res, 0) != 0 || obj_len == 0) {
        BCryptCloseAlgorithmProvider(hAlg, 0);
        return std::string();
    }
    std::vector<uint8_t> hash_obj(obj_len, 0);
    BCRYPT_HASH_HANDLE hHash = nullptr;
    uint8_t digest[32] = {0};
    bool ok = false;
    if (BCryptCreateHash(hAlg, &hHash, hash_obj.data(), obj_len, nullptr, 0, 0) == 0 && hHash) {
        PUCHAR ptr = len > 0 ? reinterpret_cast<PUCHAR>(const_cast<void*>(data)) : reinterpret_cast<PUCHAR>(digest);
        if (BCryptHashData(hHash, ptr, static_cast<ULONG>(len), 0) == 0 &&
            BCryptFinishHash(hHash, digest, sizeof(digest), 0) == 0) {
            ok = true;
        }
        BCryptDestroyHash(hHash);
    }
    BCryptCloseAlgorithmProvider(hAlg, 0);
    if (!ok) return std::string();

    static const char kHex[] = "0123456789abcdef";
    std::string out(64, '0');
    for (size_t i = 0; i < 32; ++i) {
        out[i * 2 + 0] = kHex[(digest[i] >> 4) & 0x0F];
        out[i * 2 + 1] = kHex[digest[i] & 0x0F];
    }
    return out;
}

std::string ComputeIgnoreMetadataHash(const std::wstring& path, uint64_t file_size, FILETIME ft_write) {
    std::string key_utf8 = WideToUtf8(CanonicalPathKey(path));
    uint64_t mtime64 = (static_cast<uint64_t>(ft_write.dwHighDateTime) << 32) |
                       static_cast<uint64_t>(ft_write.dwLowDateTime);
    std::string payload = "ps_guard_v1|" + key_utf8 + "|" + std::to_string(file_size) + "|" + std::to_string(mtime64);
    std::string hex = Sha256HexBcrypt(payload.data(), payload.size());
    SecureZeroString(payload);
    SecureZeroString(key_utf8);
    return hex;
}

bool IsValidSha256Hex(const std::string& s) {
    if (s.size() != 64) return false;
    for (char c : s) {
        bool ok = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        if (!ok) return false;
    }
    return true;
}

bool ReadFileMetaAndBytes(
    const std::wstring& path,
    bool read_bytes,
    uint64_t& out_size,
    FILETIME& out_create,
    FILETIME& out_access,
    FILETIME& out_write,
    std::vector<uint8_t>* out_data,
    DWORD* out_last_err = nullptr
) {
    if (out_last_err) *out_last_err = 0;
    DWORD desired = read_bytes ? GENERIC_READ : FILE_READ_ATTRIBUTES;
    const std::wstring open_path = ToExtendedPath(path);
    HANDLE h = CreateFileW(
        open_path.c_str(),
        desired,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    if (h == INVALID_HANDLE_VALUE) {
        if (out_last_err) *out_last_err = GetLastError();
        return false;
    }
    LARGE_INTEGER li{};
    if (!GetFileSizeEx(h, &li) || li.QuadPart < 0) {
        if (out_last_err) *out_last_err = GetLastError();
        CloseHandle(h);
        return false;
    }
    out_size = static_cast<uint64_t>(li.QuadPart);
    if (!GetFileTime(h, &out_create, &out_access, &out_write)) {
        out_create = {};
        out_access = {};
        out_write = {};
    }
    if (out_size > kMaxGuardFileBytes) {
        CloseHandle(h);
        if (out_last_err) *out_last_err = ERROR_FILE_TOO_LARGE;
        return false;
    }
    if (read_bytes && out_data) {
        out_data->clear();
        if (out_size == 0) {
            CloseHandle(h);
            return false;
        }
        out_data->resize(static_cast<size_t>(out_size));
        size_t off = 0;
        while (off < out_data->size()) {
            DWORD chunk = static_cast<DWORD>(std::min<size_t>(out_data->size() - off, 16u * 1024u * 1024u));
            DWORD got = 0;
            if (!ReadFile(h, out_data->data() + off, chunk, &got, nullptr) || got == 0) {
                if (out_last_err) *out_last_err = GetLastError();
                CloseHandle(h);
                InferenceEngine::SecureZeroAndVerify(*out_data);
                out_data->clear();
                return false;
            }
            off += got;
        }
    }
    CloseHandle(h);
    return true;
}

// FNV-1a over the whole file: cheap "still the same file since the scan?" check next to size and mtime
uint64_t QuickContentFingerprint(const std::wstring& path, bool& out_ok) {
    out_ok = false;
    uint64_t fp = 1469598103934665603ULL;
    const std::wstring open_path = ToExtendedPath(path);
    HANDLE h = CreateFileW(
        open_path.c_str(),
        GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN,
        nullptr
    );
    if (h == INVALID_HANDLE_VALUE) return 0;
    std::vector<uint8_t> buf(1024u * 1024u);
    bool ok = true;
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(h, buf.data(), static_cast<DWORD>(buf.size()), &got, nullptr)) {
            ok = false;
            break;
        }
        if (got == 0) break;
        for (DWORD i = 0; i < got; ++i) {
            fp ^= buf[i];
            fp *= 1099511628211ULL;
        }
    }
    CloseHandle(h);
    out_ok = ok;
    return ok ? fp : 0;
}

// Holds the file open without share-write/share-delete while a redaction works on it, so nothing can change or swap
// the file between the change check and the final write
struct FileWriteGuard {
    HANDLE h = INVALID_HANDLE_VALUE;

    bool Open(const std::wstring& path) {
        const std::wstring open_path = ToExtendedPath(path);
        h = CreateFileW(open_path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        return h != INVALID_HANDLE_VALUE;
    }
    void Close() {
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        h = INVALID_HANDLE_VALUE;
    }
    ~FileWriteGuard() { Close(); }
};

// `<stem>_geschwaerzt<ext>`, or ` (2)`, ` (3)` ... while that name is taken: an existing file is never overwritten
std::wstring FindFreeRedactedCopyPath(const std::wstring& dir, const std::wstring& stem, const std::wstring& ext) {
    for (int i = 1; i < 10000; ++i) {
        std::wstring suffix = (i == 1) ? std::wstring() : (L" (" + std::to_wstring(i) + L")");
        std::wstring cand = JoinWinPath(dir, stem + L"_geschwaerzt" + suffix + ext);
        if (GetFileAttributesW(ToExtendedPath(cand).c_str()) == INVALID_FILE_ATTRIBUTES) return cand;
    }
    return JoinWinPath(dir, stem + L"_geschwaerzt_" + std::to_wstring(GetTickCount64()) + ext);
}

bool RestoreFileTimestampsExact(
    const std::wstring& path,
    const FILETIME& ft_create,
    const FILETIME& ft_access,
    const FILETIME& ft_write
) {
    const std::wstring open_path = ToExtendedPath(path);
    HANDLE h = CreateFileW(
        open_path.c_str(),
        FILE_WRITE_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    if (h == INVALID_HANDLE_VALUE) return false;
    const FILETIME* pc = (ft_create.dwLowDateTime || ft_create.dwHighDateTime) ? &ft_create : nullptr;
    const FILETIME* pa = (ft_access.dwLowDateTime || ft_access.dwHighDateTime) ? &ft_access : &ft_write;
    const FILETIME* pw = (ft_write.dwLowDateTime || ft_write.dwHighDateTime) ? &ft_write : nullptr;
    BOOL ok = SetFileTime(h, pc, pa, pw);
    CloseHandle(h);
    return ok != FALSE;
}

bool AtomicReplaceFileWithTimestamps(
    const std::wstring& tmp_path,
    const std::wstring& dst_path,
    const FILETIME& ft_create,
    const FILETIME& ft_access,
    const FILETIME& ft_write,
    std::wstring& out_error
) {
    const std::wstring tmp_ext = ToExtendedPath(tmp_path);
    const std::wstring dst_ext = ToExtendedPath(dst_path);
    DWORD orig_attrs = GetFileAttributesW(dst_ext.c_str());
    if (orig_attrs != INVALID_FILE_ATTRIBUTES && (orig_attrs & FILE_ATTRIBUTE_READONLY)) {
        SetFileAttributesW(dst_ext.c_str(), orig_attrs & ~FILE_ATTRIBUTE_READONLY);
    }

    RestoreFileTimestampsExact(tmp_path, ft_create, ft_access, ft_write);

    if (!MoveFileExW(tmp_ext.c_str(), dst_ext.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DWORD err = GetLastError();
        DeleteFileW(tmp_ext.c_str());
        if (orig_attrs != INVALID_FILE_ATTRIBUTES && (orig_attrs & FILE_ATTRIBUTE_READONLY)) {
            SetFileAttributesW(dst_ext.c_str(), orig_attrs);
        }
        out_error = L"Atomares Ersetzen fehlgeschlagen (Fehlercode " + std::to_wstring(err) + L"). -> " + dst_path;
        return false;
    }

    if (!RestoreFileTimestampsExact(dst_path, ft_create, ft_access, ft_write)) {
        out_error = L"Zeitstempel konnten nach dem Ersetzen nicht wiederhergestellt werden.";
        return false;
    }

    if (orig_attrs != INVALID_FILE_ATTRIBUTES && (orig_attrs & FILE_ATTRIBUTE_READONLY)) {
        SetFileAttributesW(dst_ext.c_str(), orig_attrs);
    }
    return true;
}

// Moves the finished temp file to a copy path that was still free and stamps it like the original. Never replaces
// an existing file: MOVEFILE_REPLACE_EXISTING is deliberately not set.
bool PublishRedactedCopy(
    const std::wstring& tmp_path,
    const std::wstring& target_path,
    const FILETIME& ft_create,
    const FILETIME& ft_access,
    const FILETIME& ft_write,
    std::wstring& out_error
) {
    RestoreFileTimestampsExact(tmp_path, ft_create, ft_access, ft_write);
    const std::wstring tmp_ext = ToExtendedPath(tmp_path);
    const std::wstring target_ext = ToExtendedPath(target_path);
    if (!MoveFileExW(tmp_ext.c_str(), target_ext.c_str(), MOVEFILE_WRITE_THROUGH)) {
        DWORD err = GetLastError();
        DeleteFileW(tmp_ext.c_str());
        out_error = L"Geschw\u00E4rzte Kopie konnte nicht gespeichert werden (Fehlercode " + std::to_wstring(err) + L"): " + target_path;
        return false;
    }
    return true;
}

bool GetEncoderClsid(const wchar_t* mime, CLSID* out_clsid) {
    EnsureGdiplusStarted();
    UINT num = 0, bytes = 0;
    Gdiplus::GetImageEncodersSize(&num, &bytes);
    if (num == 0 || bytes == 0) return false;
    std::vector<uint8_t> buf(bytes);
    auto* info = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buf.data());
    if (Gdiplus::GetImageEncoders(num, bytes, info) != Gdiplus::Ok) return false;
    for (UINT i = 0; i < num; ++i) {
        if (info[i].MimeType && _wcsicmp(info[i].MimeType, mime) == 0) {
            *out_clsid = info[i].Clsid;
            return true;
        }
    }
    return false;
}

// Image decoding lives in image_file_io.* (shared with the editor's file open).
using privateshot::imgio::DecodeImageBytesToBGRA;
using privateshot::imgio::ReadFrameCount;

void PaintBlackRedactionsInPlace(
    std::vector<uint8_t>& bgra,
    int w,
    int h,
    const std::vector<PS_Region>& regions
) {
    if (w <= 0 || h <= 0 || bgra.size() < static_cast<size_t>(w) * static_cast<size_t>(h) * 4u) return;
    // The boxes come from the same builder the app burn path uses: the 4 px bleed plus
    // the growth over the ink that is really there. The OCR rectangle is an estimate
    // made on an upscaled copy of the screen, so a plainly padded rectangle left the
    // tail of a name readable - in every file the guard exported without the editor
    // (the instant-redact path and every PDF page the user did not decide on).
    // The boxes are computed before the first pixel is painted: a painted box would
    // look like ink to the growth of the next one.
    const std::vector<v2::Box> boxes = v2::BuildEffectBoxes(regions, w, h, bgra);
    for (const auto& box : boxes) {
        const int x0 = std::max(0, box.x);
        const int y0 = std::max(0, box.y);
        const int x1 = std::min(w, box.x + box.w);
        const int y1 = std::min(h, box.y + box.h);
        for (int y = y0; y < y1; ++y) {
            uint8_t* row = bgra.data() + (static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x0)) * 4u;
            for (int x = x0; x < x1; ++x) {
                row[0] = 0;
                row[1] = 0;
                row[2] = 0;
                row[3] = 255;
                row += 4;
            }
        }
    }
}

bool SaveBGRAToImageFile(
    std::vector<uint8_t>& bgra,
    int w,
    int h,
    const std::wstring& orig_ext_low,
    const std::wstring& out_path,
    DWORD* out_last_err = nullptr
) {
    if (out_last_err) *out_last_err = 0;
    if (w <= 0 || h <= 0 || bgra.size() < static_cast<size_t>(w) * static_cast<size_t>(h) * 4u) return false;
    EnsureGdiplusStarted();

    const wchar_t* mime = L"image/png";
    bool use_jpeg_q95 = false;
    if (orig_ext_low == L".jpg" || orig_ext_low == L".jpeg") {
        mime = L"image/jpeg";
        use_jpeg_q95 = true;
    } else if (orig_ext_low == L".bmp") {
        mime = L"image/bmp";
    } else if (orig_ext_low == L".tif" || orig_ext_low == L".tiff") {
        mime = L"image/tiff";
    } else if (orig_ext_low == L".gif") {
        mime = L"image/gif";
    }

    CLSID clsid{};
    if (!GetEncoderClsid(mime, &clsid)) {
        if (!GetEncoderClsid(L"image/png", &clsid)) return false;
        use_jpeg_q95 = false;
    }

    Gdiplus::EncoderParameters eps{};
    ULONG quality = 95;
    Gdiplus::EncoderParameters* p_eps = nullptr;
    if (use_jpeg_q95) {
        eps.Count = 1;
        eps.Parameter[0].Guid = Gdiplus::EncoderQuality;
        eps.Parameter[0].Type = Gdiplus::EncoderParameterValueTypeLong;
        eps.Parameter[0].NumberOfValues = 1;
        eps.Parameter[0].Value = &quality;
        p_eps = &eps;
    }

    Gdiplus::Bitmap bmp(w, h, w * 4, PixelFormat32bppARGB, bgra.data());
    if (out_path.size() < 240 && out_path.rfind(L"\\\\?\\", 0) != 0) {
        if (bmp.Save(out_path.c_str(), &clsid, p_eps) == Gdiplus::Ok) {
            return true;
        }
    }

    // Encode in memory and write via Win32 extended-length path so GDI+'s MAX_PATH
    // filename limit never blocks saving near or above 260 characters.
    IStream* stm = nullptr;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stm)) || !stm) {
        if (out_last_err) *out_last_err = GetLastError();
        return false;
    }
    Gdiplus::Status st = bmp.Save(stm, &clsid, p_eps);
    if (st != Gdiplus::Ok) {
        stm->Release();
        return false;
    }
    HGLOBAL hg = nullptr;
    if (FAILED(GetHGlobalFromStream(stm, &hg)) || !hg) {
        stm->Release();
        return false;
    }
    const SIZE_T sz = GlobalSize(hg);
    const void* data = GlobalLock(hg);
    if (!data || sz == 0) {
        if (data) GlobalUnlock(hg);
        stm->Release();
        return false;
    }
    const std::wstring dst_ext = ToExtendedPath(out_path);
    HANDLE fh = CreateFileW(
        dst_ext.c_str(),
        GENERIC_WRITE,
        0,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    bool write_ok = false;
    if (fh == INVALID_HANDLE_VALUE) {
        if (out_last_err) *out_last_err = GetLastError();
    } else {
        write_ok = true;
        const uint8_t* ptr = static_cast<const uint8_t*>(data);
        size_t off = 0;
        while (off < sz) {
            DWORD chunk = static_cast<DWORD>(std::min<size_t>(sz - off, 8u * 1024u * 1024u));
            DWORD written = 0;
            if (!WriteFile(fh, ptr + off, chunk, &written, nullptr) || written != chunk) {
                if (out_last_err) *out_last_err = GetLastError();
                write_ok = false;
                break;
            }
            off += written;
        }
        if (write_ok) FlushFileBuffers(fh);
        CloseHandle(fh);
        if (!write_ok) DeleteFileW(dst_ext.c_str());
    }
    GlobalUnlock(hg);
    stm->Release();
    return write_ok;
}

bool EncodeBGRAToJpegMemory(
    const std::vector<uint8_t>& bgra,
    int w,
    int h,
    ULONG quality,
    std::vector<uint8_t>& out_jpeg
) {
    out_jpeg.clear();
    if (w <= 0 || h <= 0 || bgra.size() < static_cast<size_t>(w) * static_cast<size_t>(h) * 4u) return false;
    EnsureGdiplusStarted();

    CLSID jpgClsid{};
    if (!GetEncoderClsid(L"image/jpeg", &jpgClsid)) return false;

    const int stride24 = ((w * 3 + 3) & ~3);
    std::vector<uint8_t> bgr24(static_cast<size_t>(stride24) * static_cast<size_t>(h), 255);
    for (int y = 0; y < h; ++y) {
        const uint8_t* src = bgra.data() + static_cast<size_t>(y) * static_cast<size_t>(w) * 4u;
        uint8_t* dst = bgr24.data() + static_cast<size_t>(y) * static_cast<size_t>(stride24);
        for (int x = 0; x < w; ++x) {
            dst[x * 3 + 0] = src[x * 4 + 0];
            dst[x * 3 + 1] = src[x * 4 + 1];
            dst[x * 3 + 2] = src[x * 4 + 2];
        }
    }

    Gdiplus::EncoderParameters eps{};
    eps.Count = 1;
    eps.Parameter[0].Guid = Gdiplus::EncoderQuality;
    eps.Parameter[0].Type = Gdiplus::EncoderParameterValueTypeLong;
    eps.Parameter[0].NumberOfValues = 1;
    ULONG q = quality;
    eps.Parameter[0].Value = &q;

    IStream* pStream = nullptr;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &pStream)) || !pStream) {
        InferenceEngine::SecureZeroAndVerify(bgr24);
        return false;
    }

    bool ok = false;
    {
        Gdiplus::Bitmap bmp(w, h, stride24, PixelFormat24bppRGB, bgr24.data());
        if (bmp.Save(pStream, &jpgClsid, &eps) == Gdiplus::Ok) {
            STATSTG stat{};
            if (SUCCEEDED(pStream->Stat(&stat, STATFLAG_NONAME)) &&
                stat.cbSize.QuadPart > 0 &&
                stat.cbSize.QuadPart < 100ULL * 1024ULL * 1024ULL) {
                ULONG sz = static_cast<ULONG>(stat.cbSize.QuadPart);
                out_jpeg.resize(sz);
                LARGE_INTEGER zero{};
                pStream->Seek(zero, STREAM_SEEK_SET, nullptr);
                ULONG got = 0;
                if (SUCCEEDED(pStream->Read(out_jpeg.data(), sz, &got)) && got == sz) {
                    ok = true;
                }
            }
        }
    }

    HGLOBAL hGlob = nullptr;
    if (SUCCEEDED(GetHGlobalFromStream(pStream, &hGlob)) && hGlob) {
        SIZE_T gsz = GlobalSize(hGlob);
        void* gptr = GlobalLock(hGlob);
        if (gptr && gsz > 0) {
            RtlSecureZeroMemory(gptr, gsz);
            GlobalUnlock(hGlob);
        }
    }
    pStream->Release();
    InferenceEngine::SecureZeroAndVerify(bgr24);
    if (!ok) out_jpeg.clear();
    return ok;
}

// ============================================================================
// Flattened Image-PDF 1.4 Writer (0 selectable text layer, pure DCTDecode RGB)
// ============================================================================
struct FlattenedPdfPageInput {
    int width = 0;
    int height = 0;
    double dpi = 150.0;
    std::vector<uint8_t> jpeg_bytes;
};

std::string FormatPdfFixed2(double val) {
    if (!(val > 0.0)) val = 72.0;
    long long scaled = static_cast<long long>(std::llround(val * 100.0));
    long long whole = scaled / 100;
    long long frac = std::abs(scaled % 100);
    char buf[64] = {0};
    std::snprintf(buf, sizeof(buf), "%lld.%02lld", whole, frac);
    return std::string(buf);
}

bool WriteFlattenedJpegPdf14ToFile(
    const std::vector<FlattenedPdfPageInput>& pages,
    const std::wstring& out_file_path
) {
    if (pages.empty()) return false;
    for (const auto& p : pages) {
        if (p.width <= 0 || p.height <= 0 || p.jpeg_bytes.empty()) return false;
    }

    const size_t num_pages = pages.size();
    const size_t total_objs = 3 + num_pages * 3; // 0..total_objs-1
    std::vector<uint64_t> offsets(total_objs, 0);

    std::vector<uint8_t> pdf;
    pdf.reserve(4096 + num_pages * 65536);

    auto append_str = [&](const std::string& s) {
        pdf.insert(pdf.end(), s.begin(), s.end());
    };
    auto append_bytes = [&](const uint8_t* ptr, size_t n) {
        pdf.insert(pdf.end(), ptr, ptr + n);
    };

    // PDF-1.4 header + binary marker
    const uint8_t hdr[] = { '%', 'P', 'D', 'F', '-', '1', '.', '4', '\n', '%', 0xE2, 0xE3, 0xCF, 0xD3, '\n' };
    append_bytes(hdr, sizeof(hdr));

    // 1 0 obj: Catalog
    offsets[1] = static_cast<uint64_t>(pdf.size());
    append_str("1 0 obj\n<< /Type /Catalog /Pages 2 0 R >>\nendobj\n");

    // 2 0 obj: Pages
    offsets[2] = static_cast<uint64_t>(pdf.size());
    {
        std::string kids;
        for (size_t i = 0; i < num_pages; ++i) {
            if (i > 0) kids += " ";
            kids += std::to_string(3 + i * 3) + " 0 R";
        }
        append_str("2 0 obj\n<< /Type /Pages /Kids [ " + kids + " ] /Count " + std::to_string(num_pages) + " >>\nendobj\n");
    }

    for (size_t i = 0; i < num_pages; ++i) {
        const auto& pg = pages[i];
        const size_t page_obj = 3 + i * 3;
        const size_t content_obj = 4 + i * 3;
        const size_t img_obj = 5 + i * 3;

        double dpi = (pg.dpi > 30.0) ? pg.dpi : 150.0;
        std::string pt_w = FormatPdfFixed2(static_cast<double>(pg.width) * 72.0 / dpi);
        std::string pt_h = FormatPdfFixed2(static_cast<double>(pg.height) * 72.0 / dpi);

        offsets[page_obj] = static_cast<uint64_t>(pdf.size());
        append_str(
            std::to_string(page_obj) + " 0 obj\n"
            "<< /Type /Page /Parent 2 0 R "
            "/MediaBox [ 0 0 " + pt_w + " " + pt_h + " ] "
            "/Resources << /ProcSet [ /PDF /ImageC ] /XObject << /Im0 " + std::to_string(img_obj) + " 0 R >> >> "
            "/Contents " + std::to_string(content_obj) + " 0 R >>\n"
            "endobj\n"
        );

        std::string cstream = "q\n" + pt_w + " 0 0 " + pt_h + " 0 0 cm\n/Im0 Do\nQ\n";
        offsets[content_obj] = static_cast<uint64_t>(pdf.size());
        append_str(
            std::to_string(content_obj) + " 0 obj\n"
            "<< /Length " + std::to_string(cstream.size()) + " >>\n"
            "stream\n" + cstream + "\nendstream\nendobj\n"
        );

        offsets[img_obj] = static_cast<uint64_t>(pdf.size());
        append_str(
            std::to_string(img_obj) + " 0 obj\n"
            "<< /Type /XObject /Subtype /Image "
            "/Width " + std::to_string(pg.width) + " "
            "/Height " + std::to_string(pg.height) + " "
            "/ColorSpace /DeviceRGB /BitsPerComponent 8 "
            "/Filter /DCTDecode "
            "/Length " + std::to_string(pg.jpeg_bytes.size()) + " >>\n"
            "stream\n"
        );
        append_bytes(pg.jpeg_bytes.data(), pg.jpeg_bytes.size());
        append_str("\nendstream\nendobj\n");
    }

    const uint64_t xref_offset = static_cast<uint64_t>(pdf.size());
    append_str("xref\n0 " + std::to_string(total_objs) + "\n");
    append_str("0000000000 65535 f \n");
    for (size_t k = 1; k < total_objs; ++k) {
        char line[32] = {0};
        std::snprintf(line, sizeof(line), "%010llu 00000 n \n", static_cast<unsigned long long>(offsets[k]));
        append_str(line);
    }
    append_str(
        "trailer\n<< /Size " + std::to_string(total_objs) + " /Root 1 0 R >>\n"
        "startxref\n" + std::to_string(xref_offset) + "\n%%EOF\n"
    );

    const std::wstring out_ext = ToExtendedPath(out_file_path);
    HANDLE h = CreateFileW(
        out_ext.c_str(),
        GENERIC_WRITE,
        0,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    if (h == INVALID_HANDLE_VALUE) return false;

    size_t written_total = 0;
    bool write_ok = true;
    while (written_total < pdf.size()) {
        DWORD chunk = static_cast<DWORD>(std::min<size_t>(pdf.size() - written_total, 8u * 1024u * 1024u));
        DWORD written = 0;
        if (!WriteFile(h, pdf.data() + written_total, chunk, &written, nullptr) || written != chunk) {
            write_ok = false;
            break;
        }
        written_total += written;
    }
    if (write_ok) {
        FlushFileBuffers(h);
    }
    CloseHandle(h);
    if (!write_ok) {
        DeleteFileW(out_ext.c_str());
    }
    return write_ok;
}

// ============================================================================
// Dedicated MTA WinRT Windows.Data.Pdf Renderer (Zero Temp Files)
// ============================================================================
std::mutex& WinrtPdfMutex() {
    static std::mutex s_mtx;
    return s_mtx;
}

bool QueryPdfPageCountFromBytes(
    const uint8_t* pdf_bytes,
    size_t pdf_len,
    int& out_page_count,
    int* out_raw_count = nullptr // real page count before the scan limit, when the caller needs to know about unchecked pages
) {
    out_page_count = 0;
    if (out_raw_count) *out_raw_count = 0;
    if (!pdf_bytes || pdf_len < 8 || pdf_len > kMaxGuardFileBytes) return false;

    std::lock_guard<std::mutex> lk(WinrtPdfMutex());
    bool ok = false;
    int cnt = 0;

    std::thread worker([&]() {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        {
            try {
                using namespace winrt::Windows::Data::Pdf;
                using namespace winrt::Windows::Storage::Streams;

                InMemoryRandomAccessStream pdf_stream;
                {
                    Buffer in_buf(static_cast<uint32_t>(pdf_len));
                    in_buf.Length(static_cast<uint32_t>(pdf_len));
                    auto ba = in_buf.as<::Windows::Storage::Streams::IBufferByteAccess>();
                    uint8_t* dst = nullptr;
                    if (SUCCEEDED(ba->Buffer(&dst)) && dst) {
                        std::memcpy(dst, pdf_bytes, pdf_len);
                        pdf_stream.WriteAsync(in_buf).get();
                        pdf_stream.FlushAsync().get();
                        RtlSecureZeroMemory(dst, pdf_len);
                    }
                    pdf_stream.Seek(0);
                }

                PdfDocument doc = PdfDocument::LoadFromStreamAsync(pdf_stream).get();
                if (doc && !doc.IsPasswordProtected()) {
                    uint32_t raw_cnt = doc.PageCount();
                    if (raw_cnt > 0) {
                        if (out_raw_count) *out_raw_count = static_cast<int>(std::min<uint32_t>(raw_cnt, 1000000u));
                        cnt = static_cast<int>(std::min<uint32_t>(raw_cnt, static_cast<uint32_t>(kMaxPdfPagesToScan)));
                        ok = true;
                    }
                }
                pdf_stream.Close();
            } catch (...) {
                ok = false;
            }
        }
        winrt::clear_factory_cache();
        winrt::uninit_apartment();
    });
    worker.join();

    if (ok) out_page_count = cnt;
    return ok;
}

bool RenderPdfPageFromBytesToBGRA(
    const uint8_t* pdf_bytes,
    size_t pdf_len,
    int page_index,
    std::vector<uint8_t>& out_bgra,
    int& out_w,
    int& out_h,
    int& out_total_pages
) {
    out_bgra.clear();
    out_w = 0;
    out_h = 0;
    out_total_pages = 0;
    if (!pdf_bytes || pdf_len < 8 || pdf_len > kMaxGuardFileBytes || page_index < 0) return false;

    std::vector<uint8_t> encoded_png;
    bool render_ok = false;
    int total_pages = 0;

    {
        std::lock_guard<std::mutex> lk(WinrtPdfMutex());
        std::thread worker([&]() {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            {
                try {
                    using namespace winrt::Windows::Data::Pdf;
                    using namespace winrt::Windows::Storage::Streams;

                    InMemoryRandomAccessStream pdf_stream;
                    {
                        Buffer in_buf(static_cast<uint32_t>(pdf_len));
                        in_buf.Length(static_cast<uint32_t>(pdf_len));
                        auto ba = in_buf.as<::Windows::Storage::Streams::IBufferByteAccess>();
                        uint8_t* dst = nullptr;
                        if (SUCCEEDED(ba->Buffer(&dst)) && dst) {
                            std::memcpy(dst, pdf_bytes, pdf_len);
                            pdf_stream.WriteAsync(in_buf).get();
                            pdf_stream.FlushAsync().get();
                            RtlSecureZeroMemory(dst, pdf_len);
                        }
                        pdf_stream.Seek(0);
                    }

                    PdfDocument doc = PdfDocument::LoadFromStreamAsync(pdf_stream).get();
                    if (doc && !doc.IsPasswordProtected()) {
                        uint32_t raw_cnt = doc.PageCount();
                        total_pages = static_cast<int>(std::min<uint32_t>(raw_cnt, static_cast<uint32_t>(kMaxPdfPagesToScan)));
                        if (page_index < total_pages) {
                            PdfPage page = doc.GetPage(static_cast<uint32_t>(page_index));
                            auto sz = page.Size();
                            double scale = 180.0 / 96.0; // ~180 DPI (sz is in 96-DPI DIPs)
                            double max_edge = std::max<double>(1.0, std::max(sz.Width, sz.Height)) * scale;
                            if (max_edge > 2400.0) {
                                scale *= (2400.0 / max_edge);
                            }
                            uint32_t dest_w = static_cast<uint32_t>(std::max(64.0, std::round(sz.Width * scale)));
                            uint32_t dest_h = static_cast<uint32_t>(std::max(64.0, std::round(sz.Height * scale)));

                            PdfPageRenderOptions opts;
                            opts.DestinationWidth(dest_w);
                            opts.DestinationHeight(dest_h);
                            opts.BackgroundColor(winrt::Windows::UI::Color{ 255, 255, 255, 255 });
                            opts.IsIgnoringHighContrast(true);

                            InMemoryRandomAccessStream out_stream;
                            page.RenderToStreamAsync(out_stream, opts).get();
                            out_stream.FlushAsync().get();
                            out_stream.Seek(0);

                            uint64_t out_sz64 = out_stream.Size();
                            if (out_sz64 > 0 && out_sz64 < 64ULL * 1024ULL * 1024ULL) {
                                uint32_t out_sz = static_cast<uint32_t>(out_sz64);
                                Buffer out_buf(out_sz);
                                auto read_ibuf = out_stream.ReadAsync(out_buf, out_sz, InputStreamOptions::None).get();
                                uint32_t actual = read_ibuf.Length();
                                auto ba_out = read_ibuf.as<::Windows::Storage::Streams::IBufferByteAccess>();
                                uint8_t* src_ptr = nullptr;
                                if (actual > 0 && SUCCEEDED(ba_out->Buffer(&src_ptr)) && src_ptr) {
                                    encoded_png.assign(src_ptr, src_ptr + actual);
                                    RtlSecureZeroMemory(src_ptr, actual);
                                    render_ok = true;
                                }
                            }
                            out_stream.Close();
                            page.Close();
                        }
                    }
                    pdf_stream.Close();
                } catch (...) {
                    render_ok = false;
                }
            }
            winrt::clear_factory_cache();
            winrt::uninit_apartment();
        });
        worker.join();
    }

    out_total_pages = total_pages;
    if (!render_ok || encoded_png.empty()) {
        InferenceEngine::SecureZeroAndVerify(encoded_png);
        return false;
    }

    bool dec_ok = DecodeImageBytesToBGRA(encoded_png.data(), encoded_png.size(), L".png", out_bgra, out_w, out_h);
    InferenceEngine::SecureZeroAndVerify(encoded_png);
    return dec_ok;
}

// ============================================================================
// HTML Stripper, RFC-5322 / MIME (.eml) & OLE2 MAPI (.msg) Parsers + Renderer
// ============================================================================
struct MailAttachmentMem {
    std::wstring file_name;
    std::wstring ext_low;
    std::vector<uint8_t> data;

    ~MailAttachmentMem() {
        InferenceEngine::SecureZeroAndVerify(data);
        SecureZeroWString(file_name);
    }
};

struct MailParsedDoc {
    std::wstring from;
    std::wstring to;
    std::wstring cc;
    std::wstring subject;
    std::wstring body_text;
    std::vector<std::unique_ptr<MailAttachmentMem>> attachments;
    int attachments_dropped = 0; // attachments a redacted PDF cannot carry (unsupported type, too big, beyond the limit)

    ~MailParsedDoc() {
        SecureZeroWString(from);
        SecureZeroWString(to);
        SecureZeroWString(cc);
        SecureZeroWString(subject);
        SecureZeroWString(body_text);
        attachments.clear();
    }
};

std::wstring StripHtmlToPlainText(const std::wstring& html) {
    if (html.empty()) return std::wstring();
    std::wstring out;
    out.reserve(html.size());

    size_t i = 0;
    const size_t n = html.size();
    while (i < n) {
        if (html[i] == L'<') {
            size_t gt = html.find(L'>', i + 1);
            if (gt == std::wstring::npos) break;
            std::wstring tag = ToLowerWide(TrimWide(html.substr(i + 1, gt - i - 1)));
            if (tag.rfind(L"style", 0) == 0) {
                size_t end_s = ToLowerWide(html).find(L"</style>", gt + 1);
                i = (end_s != std::wstring::npos) ? (end_s + 8) : (gt + 1);
                continue;
            }
            if (tag.rfind(L"script", 0) == 0) {
                size_t end_s = ToLowerWide(html).find(L"</script>", gt + 1);
                i = (end_s != std::wstring::npos) ? (end_s + 9) : (gt + 1);
                continue;
            }
            if (tag.rfind(L"head", 0) == 0 && (tag.size() == 4 || tag[4] == L' ')) {
                size_t end_h = ToLowerWide(html).find(L"</head>", gt + 1);
                i = (end_h != std::wstring::npos) ? (end_h + 7) : (gt + 1);
                continue;
            }
            if (tag.rfind(L"br", 0) == 0 || tag == L"/p" || tag == L"p" ||
                tag == L"/div" || tag == L"div" || tag == L"/tr" || tag == L"/li" ||
                tag == L"/h1" || tag == L"/h2" || tag == L"/h3") {
                if (!out.empty() && out.back() != L'\n') out.push_back(L'\n');
            } else if (tag == L"/td" || tag == L"/th") {
                out += L"  ";
            }
            i = gt + 1;
            continue;
        }
        if (html[i] == L'&') {
            size_t semi = html.find(L';', i + 1);
            if (semi != std::wstring::npos && semi - i <= 10) {
                std::wstring ent = html.substr(i + 1, semi - i - 1);
                std::wstring elow = ToLowerWide(ent);
                wchar_t repl = 0;
                if (elow == L"nbsp") repl = L' ';
                else if (elow == L"amp") repl = L'&';
                else if (elow == L"lt") repl = L'<';
                else if (elow == L"gt") repl = L'>';
                else if (elow == L"quot") repl = L'"';
                else if (elow == L"apos") repl = L'\'';
                else if (ent == L"auml") repl = 0x00E4;
                else if (ent == L"ouml") repl = 0x00F6;
                else if (ent == L"uuml") repl = 0x00FC;
                else if (ent == L"Auml") repl = 0x00C4;
                else if (ent == L"Ouml") repl = 0x00D6;
                else if (ent == L"Uuml") repl = 0x00DC;
                else if (elow == L"szlig") repl = 0x00DF;
                else if (!ent.empty() && ent[0] == L'#') {
                    unsigned int cp = 0;
                    try {
                        if (ent.size() > 2 && (ent[1] == L'x' || ent[1] == L'X')) {
                            cp = static_cast<unsigned int>(std::stoul(ent.substr(2), nullptr, 16));
                        } else {
                            cp = static_cast<unsigned int>(std::stoul(ent.substr(1), nullptr, 10));
                        }
                    } catch (...) {
                        cp = 0;
                    }
                    if (cp >= 32 && cp <= 0xFFFF) repl = static_cast<wchar_t>(cp);
                }
                if (repl != 0) {
                    out.push_back(repl);
                    i = semi + 1;
                    continue;
                }
            }
        }
        out.push_back(html[i]);
        ++i;
    }
    return out;
}

std::vector<uint8_t> DecodeBase64Bytes(const char* src, size_t len) {
    static const std::array<int8_t, 256> kDec = []() {
        std::array<int8_t, 256> t{};
        t.fill(-1);
        for (int i = 0; i < 26; ++i) {
            t[static_cast<size_t>('A' + i)] = static_cast<int8_t>(i);
            t[static_cast<size_t>('a' + i)] = static_cast<int8_t>(26 + i);
        }
        for (int i = 0; i < 10; ++i) t[static_cast<size_t>('0' + i)] = static_cast<int8_t>(52 + i);
        t[static_cast<size_t>('+')] = 62;
        t[static_cast<size_t>('/')] = 63;
        return t;
    }();

    std::vector<uint8_t> out;
    out.reserve((len * 3) / 4 + 4);
    uint32_t val = 0;
    int bits = -8;
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = static_cast<unsigned char>(src[i]);
        if (c == '=') break;
        int8_t d = kDec[c];
        if (d < 0) continue;
        val = (val << 6) | static_cast<uint32_t>(d);
        bits += 6;
        if (bits >= 0) {
            out.push_back(static_cast<uint8_t>((val >> bits) & 0xFFu));
            bits -= 8;
        }
    }
    return out;
}

int HexValChar(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    return -1;
}

std::vector<uint8_t> DecodeQuotedPrintableBytes(const char* src, size_t len, bool underscore_as_space = false) {
    std::vector<uint8_t> out;
    out.reserve(len);
    size_t i = 0;
    while (i < len) {
        char c = src[i];
        if (underscore_as_space && c == '_') {
            out.push_back(' ');
            ++i;
            continue;
        }
        if (c == '=') {
            if (i + 1 < len && src[i + 1] == '\n') {
                i += 2;
                continue;
            }
            if (i + 2 < len && src[i + 1] == '\r' && src[i + 2] == '\n') {
                i += 3;
                continue;
            }
            if (i + 2 < len) {
                int hi = HexValChar(src[i + 1]);
                int lo = HexValChar(src[i + 2]);
                if (hi >= 0 && lo >= 0) {
                    out.push_back(static_cast<uint8_t>((hi << 4) | lo));
                    i += 3;
                    continue;
                }
            }
        }
        out.push_back(static_cast<uint8_t>(c));
        ++i;
    }
    return out;
}

UINT CodePageFromCharsetName(const std::string& charset_raw) {
    std::string cs = ToLowerAscii(TrimAscii(charset_raw));
    if (cs.empty() || cs == "utf-8" || cs == "utf8") return CP_UTF8;
    if (cs.find("1252") != std::string::npos || cs.find("8859-1") != std::string::npos ||
        cs.find("8859-15") != std::string::npos || cs.find("latin1") != std::string::npos) {
        return 1252;
    }
    if (cs.find("1250") != std::string::npos || cs.find("8859-2") != std::string::npos) {
        return 1250;
    }
    if (cs == "us-ascii" || cs == "ascii") return CP_UTF8;
    return 1252;
}

std::wstring DecodeCharsetBytes(const std::vector<uint8_t>& bytes, const std::string& charset) {
    if (bytes.empty()) return std::wstring();
    UINT cp = CodePageFromCharsetName(charset);
    if (cp == CP_UTF8) {
        return BytesToWideSmart(reinterpret_cast<const char*>(bytes.data()), bytes.size(), 1252);
    }
    int n = MultiByteToWideChar(cp, 0, reinterpret_cast<const char*>(bytes.data()), static_cast<int>(bytes.size()), nullptr, 0);
    if (n <= 0) return BytesToWideSmart(reinterpret_cast<const char*>(bytes.data()), bytes.size(), 1252);
    std::wstring w(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(cp, 0, reinterpret_cast<const char*>(bytes.data()), static_cast<int>(bytes.size()), w.data(), n);
    return w;
}

std::wstring DecodeRfc2047Header(const std::string& raw) {
    std::wstring out;
    size_t pos = 0;
    bool prev_was_encoded = false;
    while (pos < raw.size()) {
        size_t start = raw.find("=?", pos);
        if (start == std::string::npos) {
            out += BytesToWideSmart(raw.data() + pos, raw.size() - pos, 1252);
            break;
        }
        std::string between = raw.substr(pos, start - pos);
        if (!(prev_was_encoded && TrimAscii(between).empty())) {
            out += BytesToWideSmart(between.data(), between.size(), 1252);
        }
        size_t q1 = raw.find('?', start + 2);
        size_t q2 = (q1 != std::string::npos) ? raw.find('?', q1 + 1) : std::string::npos;
        size_t end = (q2 != std::string::npos) ? raw.find("?=", q2 + 1) : std::string::npos;
        if (q1 == std::string::npos || q2 == std::string::npos || end == std::string::npos) {
            out += BytesToWideSmart(raw.data() + start, raw.size() - start, 1252);
            break;
        }
        std::string cs = raw.substr(start + 2, q1 - (start + 2));
        std::string enc = ToLowerAscii(raw.substr(q1 + 1, q2 - (q1 + 1)));
        std::string payload = raw.substr(q2 + 1, end - (q2 + 1));
        std::vector<uint8_t> dec;
        if (enc == "b") {
            dec = DecodeBase64Bytes(payload.data(), payload.size());
        } else if (enc == "q") {
            dec = DecodeQuotedPrintableBytes(payload.data(), payload.size(), true);
        } else {
            dec.assign(payload.begin(), payload.end());
        }
        out += DecodeCharsetBytes(dec, cs);
        InferenceEngine::SecureZeroAndVerify(dec);
        prev_was_encoded = true;
        pos = end + 2;
    }
    return TrimWide(out);
}

std::string ExtractMimeParam(const std::string& header_val, const std::string& param_low) {
    std::string low = ToLowerAscii(header_val);
    size_t pos = 0;
    while (pos < low.size()) {
        size_t semi = low.find(';', pos);
        size_t seg_end = (semi == std::string::npos) ? low.size() : semi;
        std::string seg = header_val.substr(pos, seg_end - pos);
        size_t eq = seg.find('=');
        if (eq != std::string::npos) {
            std::string k = ToLowerAscii(TrimAscii(seg.substr(0, eq)));
            if (k == param_low || k == (param_low + "*")) {
                std::string v = TrimAscii(seg.substr(eq + 1));
                if (v.size() >= 2 && v.front() == '"' && v.back() == '"') {
                    v = v.substr(1, v.size() - 2);
                }
                if (k.back() == '*') {
                    size_t sq1 = v.find('\'');
                    size_t sq2 = (sq1 != std::string::npos) ? v.find('\'', sq1 + 1) : std::string::npos;
                    if (sq2 != std::string::npos) {
                        std::string pct = v.substr(sq2 + 1);
                        std::string unpct;
                        for (size_t i = 0; i < pct.size(); ++i) {
                            if (pct[i] == '%' && i + 2 < pct.size()) {
                                int hi = HexValChar(pct[i + 1]);
                                int lo = HexValChar(pct[i + 2]);
                                if (hi >= 0 && lo >= 0) {
                                    unpct.push_back(static_cast<char>((hi << 4) | lo));
                                    i += 2;
                                    continue;
                                }
                            }
                            unpct.push_back(pct[i]);
                        }
                        return unpct;
                    }
                }
                return v;
            }
        }
        if (semi == std::string::npos) break;
        pos = semi + 1;
    }
    return std::string();
}

void ParseMimeEntityRecursive(
    const char* raw,
    size_t len,
    int depth,
    MailParsedDoc& out_doc,
    std::wstring& html_fallback
) {
    if (!raw || len == 0 || depth > 8) return;

    // Split headers vs body on blank line (\r\n\r\n or \n\n)
    size_t hdr_end = len;
    size_t body_start = len;
    for (size_t i = 0; i + 1 < len; ++i) {
        if (raw[i] == '\r' && i + 3 < len && raw[i + 1] == '\n' && raw[i + 2] == '\r' && raw[i + 3] == '\n') {
            hdr_end = i;
            body_start = i + 4;
            break;
        }
        if (raw[i] == '\n' && raw[i + 1] == '\n') {
            hdr_end = i;
            body_start = i + 2;
            break;
        }
    }

    // Unfold RFC-5322 headers
    std::unordered_map<std::string, std::string> hdrs;
    {
        std::vector<std::string> lines;
        size_t ls = 0;
        while (ls < hdr_end) {
            size_t le = ls;
            while (le < hdr_end && raw[le] != '\n') ++le;
            size_t clean_end = le;
            if (clean_end > ls && raw[clean_end - 1] == '\r') --clean_end;
            std::string ln(raw + ls, clean_end - ls);
            if (!ln.empty() && (ln[0] == ' ' || ln[0] == '\t') && !lines.empty()) {
                lines.back() += " " + TrimAscii(ln);
            } else {
                lines.push_back(std::move(ln));
            }
            ls = (le < hdr_end) ? (le + 1) : hdr_end;
        }
        for (const auto& ln : lines) {
            size_t col = ln.find(':');
            if (col == std::string::npos) continue;
            std::string k = ToLowerAscii(TrimAscii(ln.substr(0, col)));
            std::string v = TrimAscii(ln.substr(col + 1));
            if (!k.empty()) hdrs[k] = v;
        }
    }

    if (depth == 0) {
        if (hdrs.count("from")) out_doc.from = DecodeRfc2047Header(hdrs["from"]);
        if (hdrs.count("to")) out_doc.to = DecodeRfc2047Header(hdrs["to"]);
        if (hdrs.count("cc")) out_doc.cc = DecodeRfc2047Header(hdrs["cc"]);
        if (hdrs.count("subject")) out_doc.subject = DecodeRfc2047Header(hdrs["subject"]);
    }

    std::string ct_full = hdrs.count("content-type") ? hdrs["content-type"] : "text/plain; charset=utf-8";
    std::string ct_mime = ct_full;
    size_t semi = ct_mime.find(';');
    if (semi != std::string::npos) ct_mime = ct_mime.substr(0, semi);
    ct_mime = ToLowerAscii(TrimAscii(ct_mime));
    if (ct_mime.empty()) ct_mime = "text/plain";

    std::string cte = hdrs.count("content-transfer-encoding") ? ToLowerAscii(TrimAscii(hdrs["content-transfer-encoding"])) : "8bit";
    std::string cdisp = hdrs.count("content-disposition") ? hdrs["content-disposition"] : "";

    if (ct_mime.rfind("multipart/", 0) == 0) {
        std::string boundary = ExtractMimeParam(ct_full, "boundary");
        if (boundary.empty() || body_start >= len) return;
        std::string delim = "--" + boundary;
        const char* bptr = raw + body_start;
        size_t blen = len - body_start;

        std::string body_view(bptr, blen);
        size_t cur = body_view.find(delim);
        while (cur != std::string::npos) {
            size_t after_delim = cur + delim.size();
            if (after_delim + 1 < body_view.size() &&
                body_view[after_delim] == '-' && body_view[after_delim + 1] == '-') {
                break; // closing boundary
            }
            while (after_delim < body_view.size() && (body_view[after_delim] == ' ' || body_view[after_delim] == '\t')) {
                ++after_delim;
            }
            if (after_delim < body_view.size() && body_view[after_delim] == '\r') ++after_delim;
            if (after_delim < body_view.size() && body_view[after_delim] == '\n') ++after_delim;

            size_t next_b = body_view.find(delim, after_delim);
            size_t part_end = (next_b == std::string::npos) ? body_view.size() : next_b;
            if (part_end > after_delim && body_view[part_end - 1] == '\n') --part_end;
            if (part_end > after_delim && body_view[part_end - 1] == '\r') --part_end;

            if (part_end > after_delim) {
                ParseMimeEntityRecursive(
                    body_view.data() + after_delim,
                    part_end - after_delim,
                    depth + 1,
                    out_doc,
                    html_fallback
                );
            }
            cur = next_b;
        }
        SecureZeroString(body_view);
        return;
    }

    if (body_start >= len) return;
    const char* part_body = raw + body_start;
    size_t part_len = len - body_start;

    std::vector<uint8_t> decoded;
    if (cte == "base64") {
        decoded = DecodeBase64Bytes(part_body, part_len);
    } else if (cte == "quoted-printable") {
        decoded = DecodeQuotedPrintableBytes(part_body, part_len, false);
    } else {
        decoded.assign(reinterpret_cast<const uint8_t*>(part_body), reinterpret_cast<const uint8_t*>(part_body) + part_len);
    }

    std::string fname_raw = ExtractMimeParam(cdisp, "filename");
    if (fname_raw.empty()) fname_raw = ExtractMimeParam(ct_full, "name");
    std::wstring fname_w = fname_raw.empty() ? std::wstring() : DecodeRfc2047Header(fname_raw);
    std::wstring ext_low = FileExtensionLower(fname_w);

    bool is_attachment_disp = ToLowerAscii(cdisp).rfind("attachment", 0) == 0;
    bool is_supported_att = IsImageAttachmentExt(ext_low) || ext_low == L".pdf" ||
                            ct_mime.rfind("image/", 0) == 0 || ct_mime == "application/pdf";

    if (is_supported_att && (!fname_w.empty() || is_attachment_disp || ct_mime.rfind("image/", 0) == 0 || ct_mime == "application/pdf")) {
        if (ext_low.empty()) {
            if (ct_mime == "application/pdf") ext_low = L".pdf";
            else if (ct_mime == "image/jpeg" || ct_mime == "image/jpg") ext_low = L".jpg";
            else if (ct_mime == "image/bmp") ext_low = L".bmp";
            else if (ct_mime == "image/gif") ext_low = L".gif";
            else if (ct_mime == "image/webp") ext_low = L".webp";
            else if (ct_mime == "image/tiff") ext_low = L".tiff";
            else ext_low = L".png";
        }
        if (fname_w.empty()) {
            fname_w = L"Anhang_" + std::to_wstring(out_doc.attachments.size() + 1) + ext_low;
        }
        if (!decoded.empty() && decoded.size() <= kMaxGuardFileBytes && out_doc.attachments.size() < 24) {
            auto att = std::make_unique<MailAttachmentMem>();
            att->file_name = FileNameFromPath(fname_w);
            att->ext_low = ext_low;
            att->data = std::move(decoded);
            out_doc.attachments.push_back(std::move(att));
            return;
        }
    }
    if (is_attachment_disp) ++out_doc.attachments_dropped;

    if (!is_attachment_disp && (ct_mime == "text/plain" || ct_mime == "text/html")) {
        std::string charset = ExtractMimeParam(ct_full, "charset");
        std::wstring text_w = DecodeCharsetBytes(decoded, charset);
        if (ct_mime == "text/plain") {
            if (!out_doc.body_text.empty()) out_doc.body_text += L"\n\n";
            out_doc.body_text += text_w;
        } else {
            if (!html_fallback.empty()) html_fallback += L"\n\n";
            html_fallback += StripHtmlToPlainText(text_w);
        }
        SecureZeroWString(text_w);
    }

    InferenceEngine::SecureZeroAndVerify(decoded);
}

bool ParseEmlFromBytes(const uint8_t* data, size_t len, MailParsedDoc& out_doc) {
    if (!data || len == 0) return false;
    std::wstring html_fb;
    ParseMimeEntityRecursive(reinterpret_cast<const char*>(data), len, 0, out_doc, html_fb);
    if (TrimWide(out_doc.body_text).empty() && !html_fb.empty()) {
        out_doc.body_text = std::move(html_fb);
    } else {
        SecureZeroWString(html_fb);
    }
    return !(out_doc.from.empty() && out_doc.to.empty() && out_doc.subject.empty() &&
             out_doc.body_text.empty() && out_doc.attachments.empty());
}

bool ReadOleStreamBytes(IStorage* pStg, const wchar_t* name, std::vector<uint8_t>& out) {
    out.clear();
    if (!pStg || !name) return false;
    IStream* pStm = nullptr;
    HRESULT hr = pStg->OpenStream(name, nullptr, STGM_READ | STGM_SHARE_EXCLUSIVE, 0, &pStm);
    if (FAILED(hr) || !pStm) return false;

    STATSTG st{};
    bool ok = false;
    if (SUCCEEDED(pStm->Stat(&st, STATFLAG_NONAME)) && st.cbSize.QuadPart <= kMaxGuardFileBytes) {
        size_t sz = static_cast<size_t>(st.cbSize.QuadPart);
        out.resize(sz);
        if (sz == 0) {
            ok = true;
        } else {
            ULONG got = 0;
            if (SUCCEEDED(pStm->Read(out.data(), static_cast<ULONG>(sz), &got)) && got > 0) {
                out.resize(got);
                ok = true;
            }
        }
    }
    pStm->Release();
    if (!ok) {
        InferenceEngine::SecureZeroAndVerify(out);
        out.clear();
    }
    return ok;
}

std::wstring ReadMsgStringProp(
    IStorage* pStg,
    const std::unordered_map<std::wstring, std::wstring>& stream_map_low,
    const wchar_t* prop4_hex_low
) {
    std::wstring k_uni = std::wstring(L"__substg1.0_") + prop4_hex_low + L"001f";
    auto it_u = stream_map_low.find(k_uni);
    if (it_u != stream_map_low.end()) {
        std::vector<uint8_t> buf;
        if (ReadOleStreamBytes(pStg, it_u->second.c_str(), buf) && buf.size() >= 2) {
            size_t wlen = buf.size() / 2;
            std::wstring w(wlen, L'\0');
            std::memcpy(w.data(), buf.data(), wlen * 2);
            InferenceEngine::SecureZeroAndVerify(buf);
            while (!w.empty() && w.back() == L'\0') w.pop_back();
            return w;
        }
        InferenceEngine::SecureZeroAndVerify(buf);
    }

    std::wstring k_ansi = std::wstring(L"__substg1.0_") + prop4_hex_low + L"001e";
    auto it_a = stream_map_low.find(k_ansi);
    if (it_a != stream_map_low.end()) {
        std::vector<uint8_t> buf;
        if (ReadOleStreamBytes(pStg, it_a->second.c_str(), buf) && !buf.empty()) {
            std::wstring w = BytesToWideSmart(reinterpret_cast<const char*>(buf.data()), buf.size(), 1252);
            InferenceEngine::SecureZeroAndVerify(buf);
            return w;
        }
        InferenceEngine::SecureZeroAndVerify(buf);
    }
    return std::wstring();
}

void EnumerateOleChildren(
    IStorage* pStg,
    std::unordered_map<std::wstring, std::wstring>& out_streams_low,
    std::vector<std::wstring>& out_substorages
) {
    out_streams_low.clear();
    out_substorages.clear();
    IEnumSTATSTG* pEnum = nullptr;
    if (FAILED(pStg->EnumElements(0, nullptr, 0, &pEnum)) || !pEnum) return;

    STATSTG st{};
    ULONG fetched = 0;
    while (pEnum->Next(1, &st, &fetched) == S_OK && fetched == 1) {
        if (st.pwcsName) {
            std::wstring orig_name(st.pwcsName);
            std::wstring low_name = ToLowerWide(orig_name);
            if (st.type == STGTY_STREAM) {
                out_streams_low[low_name] = orig_name;
            } else if (st.type == STGTY_STORAGE) {
                out_substorages.push_back(orig_name);
            }
            CoTaskMemFree(st.pwcsName);
            st.pwcsName = nullptr;
        }
    }
    pEnum->Release();
}

bool ParseMsgFile(const std::wstring& path, MailParsedDoc& out_doc) {
    ScopedComInit com;
    const std::wstring open_path = ToExtendedPath(path);
    IStorage* pStorage = nullptr;
    HGLOBAL mem_hglobal = nullptr;
    ILockBytes* mem_lock = nullptr;
    std::vector<uint8_t> msg_bytes;
    HRESULT hr = StgOpenStorage(
        open_path.c_str(),
        nullptr,
        STGM_READ | STGM_SHARE_DENY_WRITE,
        nullptr,
        0,
        &pStorage
    );
    if (FAILED(hr) || !pStorage) {
        hr = StgOpenStorage(
            open_path.c_str(),
            nullptr,
            STGM_READ | STGM_SHARE_DENY_NONE | STGM_TRANSACTED,
            nullptr,
            0,
            &pStorage
        );
    }
    if ((FAILED(hr) || !pStorage) && path.size() >= 240) {
        // OLE2 StgOpenStorage rejects paths >= MAX_PATH even with \\?\; fall back to an in-memory ILockBytes.
        uint64_t fsz = 0;
        FILETIME ftc{}, fta{}, ftw{};
        if (ReadFileMetaAndBytes(path, true, fsz, ftc, fta, ftw, &msg_bytes) && !msg_bytes.empty()) {
            mem_hglobal = GlobalAlloc(GMEM_MOVEABLE, msg_bytes.size());
            if (mem_hglobal) {
                void* dst = GlobalLock(mem_hglobal);
                if (dst) {
                    std::memcpy(dst, msg_bytes.data(), msg_bytes.size());
                    GlobalUnlock(mem_hglobal);
                    if (SUCCEEDED(CreateILockBytesOnHGlobal(mem_hglobal, TRUE, &mem_lock)) && mem_lock) {
                        mem_hglobal = nullptr; // owned by mem_lock
                        hr = StgOpenStorageOnILockBytes(
                            mem_lock,
                            nullptr,
                            STGM_READ | STGM_SHARE_EXCLUSIVE,
                            nullptr,
                            0,
                            &pStorage
                        );
                    }
                }
            }
            InferenceEngine::SecureZeroAndVerify(msg_bytes);
        }
    }
    if (FAILED(hr) || !pStorage) {
        if (mem_lock) mem_lock->Release();
        if (mem_hglobal) GlobalFree(mem_hglobal);
        return false;
    }

    auto release_storage = [&]() {
        if (pStorage) { pStorage->Release(); pStorage = nullptr; }
        if (mem_lock) { mem_lock->Release(); mem_lock = nullptr; }
        if (mem_hglobal) { GlobalFree(mem_hglobal); mem_hglobal = nullptr; }
    };

    std::unordered_map<std::wstring, std::wstring> streams_low;
    std::vector<std::wstring> substorages;
    EnumerateOleChildren(pStorage, streams_low, substorages);

    out_doc.subject = ReadMsgStringProp(pStorage, streams_low, L"0037");

    std::wstring sender_name = ReadMsgStringProp(pStorage, streams_low, L"0c1a");
    if (sender_name.empty()) sender_name = ReadMsgStringProp(pStorage, streams_low, L"0042");
    std::wstring sender_mail = ReadMsgStringProp(pStorage, streams_low, L"5d01");
    if (sender_mail.empty()) sender_mail = ReadMsgStringProp(pStorage, streams_low, L"0c1f");
    if (sender_mail.empty()) sender_mail = ReadMsgStringProp(pStorage, streams_low, L"0065");
    if (!sender_name.empty() && !sender_mail.empty() && sender_name != sender_mail &&
        sender_mail.find(L'/') == std::wstring::npos) {
        out_doc.from = sender_name + L" <" + sender_mail + L">";
    } else if (!sender_name.empty()) {
        out_doc.from = sender_name;
    } else if (sender_mail.find(L'/') == std::wstring::npos) {
        out_doc.from = sender_mail;
    }
    SecureZeroWString(sender_name);
    SecureZeroWString(sender_mail);

    out_doc.to = ReadMsgStringProp(pStorage, streams_low, L"0e04");
    out_doc.cc = ReadMsgStringProp(pStorage, streams_low, L"0e03");
    out_doc.body_text = ReadMsgStringProp(pStorage, streams_low, L"1000");

    if (TrimWide(out_doc.body_text).empty()) {
        std::wstring html_str = ReadMsgStringProp(pStorage, streams_low, L"1013");
        if (html_str.empty()) {
            auto it_bin = streams_low.find(L"__substg1.0_10130102");
            if (it_bin != streams_low.end()) {
                std::vector<uint8_t> hbuf;
                if (ReadOleStreamBytes(pStorage, it_bin->second.c_str(), hbuf) && !hbuf.empty()) {
                    html_str = BytesToWideSmart(reinterpret_cast<const char*>(hbuf.data()), hbuf.size(), 1252);
                }
                InferenceEngine::SecureZeroAndVerify(hbuf);
            }
        }
        if (!html_str.empty()) {
            out_doc.body_text = StripHtmlToPlainText(html_str);
            SecureZeroWString(html_str);
        }
    }

    std::sort(substorages.begin(), substorages.end());
    for (const auto& sub_name : substorages) {
        std::wstring sub_low = ToLowerWide(sub_name);
        if (sub_low.rfind(L"__attach_version1.0_#", 0) != 0) continue;
        if (out_doc.attachments.size() >= 24) {
            ++out_doc.attachments_dropped;
            break;
        }

        IStorage* pAttStg = nullptr;
        if (FAILED(pStorage->OpenStorage(sub_name.c_str(), nullptr, STGM_READ | STGM_SHARE_EXCLUSIVE, nullptr, 0, &pAttStg)) || !pAttStg) {
            continue;
        }
        std::unordered_map<std::wstring, std::wstring> att_streams;
        std::vector<std::wstring> att_subs;
        EnumerateOleChildren(pAttStg, att_streams, att_subs);

        std::wstring fname = ReadMsgStringProp(pAttStg, att_streams, L"3707");
        if (fname.empty()) fname = ReadMsgStringProp(pAttStg, att_streams, L"3704");
        std::wstring ext_prop = ReadMsgStringProp(pAttStg, att_streams, L"3703");
        if (!fname.empty() && FileExtensionLower(fname).empty() && !ext_prop.empty()) {
            if (ext_prop[0] != L'.') fname.push_back(L'.');
            fname += ext_prop;
        }
        std::wstring ext_low = FileExtensionLower(fname);
        const size_t att_count_before = out_doc.attachments.size();
        if (IsImageAttachmentExt(ext_low) || ext_low == L".pdf") {
            auto it_data = att_streams.find(L"__substg1.0_37010102");
            if (it_data != att_streams.end()) {
                std::vector<uint8_t> bin;
                if (ReadOleStreamBytes(pAttStg, it_data->second.c_str(), bin) && !bin.empty()) {
                    auto att = std::make_unique<MailAttachmentMem>();
                    att->file_name = FileNameFromPath(fname);
                    att->ext_low = ext_low;
                    att->data = std::move(bin);
                    out_doc.attachments.push_back(std::move(att));
                } else {
                    InferenceEngine::SecureZeroAndVerify(bin);
                }
            }
        }
        // A named file that is neither image nor PDF (ZIP, DOCX, XLSX ...) is left out of the redacted PDF
        if (out_doc.attachments.size() == att_count_before && !fname.empty()) ++out_doc.attachments_dropped;
        SecureZeroWString(fname);
        SecureZeroWString(ext_prop);
        pAttStg->Release();
    }

    release_storage();
    return !(out_doc.from.empty() && out_doc.to.empty() && out_doc.cc.empty() &&
             out_doc.subject.empty() && out_doc.body_text.empty() && out_doc.attachments.empty());
}

struct MailTextLine {
    std::wstring text;
    bool is_header = false;
    bool is_separator = false;

    ~MailTextLine() {
        SecureZeroWString(text);
    }
};

std::vector<std::vector<MailTextLine>> LayoutMailBodyIntoPages(const MailParsedDoc& doc, bool* out_truncated) {
    if (out_truncated) *out_truncated = false;
    EnsureGdiplusStarted();
    Gdiplus::Bitmap measure_bmp(16, 16, PixelFormat32bppARGB);
    Gdiplus::Graphics g(&measure_bmp);
    g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

    Gdiplus::FontFamily fam_segoe(L"Segoe UI");
    const Gdiplus::FontFamily* fam = fam_segoe.IsAvailable() ? &fam_segoe : Gdiplus::FontFamily::GenericSansSerif();
    Gdiplus::Font font_reg(fam, 18.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
    Gdiplus::Font font_bold(fam, 18.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
    Gdiplus::StringFormat sf(Gdiplus::StringFormat::GenericTypographic());
    sf.SetFormatFlags(sf.GetFormatFlags() | Gdiplus::StringFormatFlagsMeasureTrailingSpaces);

    const float max_line_w = static_cast<float>(kMailPageWidth - 120); // 60px margin left & right

    auto wrap_paragraph = [&](const std::wstring& para, bool header_style, std::vector<MailTextLine>& dst) {
        const Gdiplus::Font& fnt = header_style ? font_bold : font_reg;
        if (para.empty()) {
            MailTextLine empty_ln;
            empty_ln.is_header = header_style;
            dst.push_back(std::move(empty_ln));
            return;
        }
        std::wstring clean;
        clean.reserve(para.size());
        for (wchar_t ch : para) {
            if (ch == L'\r') continue;
            if (ch == L'\t') { clean += L"    "; continue; }
            if (ch < 32 && ch != L'\n') continue;
            clean.push_back(ch);
        }

        size_t pos = 0;
        std::wstring cur;
        auto measure_w = [&](const std::wstring& s) -> float {
            if (s.empty()) return 0.0f;
            Gdiplus::RectF box;
            g.MeasureString(s.c_str(), static_cast<INT>(s.size()), &fnt, Gdiplus::PointF(0.0f, 0.0f), &sf, &box);
            return box.Width;
        };

        while (pos < clean.size()) {
            size_t ws_end = pos;
            while (ws_end < clean.size() && clean[ws_end] == L' ') ++ws_end;
            size_t word_end = ws_end;
            while (word_end < clean.size() && clean[word_end] != L' ') ++word_end;
            std::wstring chunk = clean.substr(pos, word_end - pos);
            pos = word_end;

            std::wstring candidate = cur.empty() ? TrimWide(chunk) : (cur + chunk);
            if (!cur.empty() && measure_w(candidate) > max_line_w) {
                MailTextLine ln;
                ln.text = std::move(cur);
                ln.is_header = header_style;
                dst.push_back(std::move(ln));
                cur = TrimWide(chunk);
            } else {
                cur = std::move(candidate);
            }

            while (measure_w(cur) > max_line_w && cur.size() > 8) {
                size_t split = cur.size() / 2;
                while (split > 4 && measure_w(cur.substr(0, split)) > max_line_w) {
                    split = (split * 3) / 4;
                }
                MailTextLine ln;
                ln.text = cur.substr(0, split);
                ln.is_header = header_style;
                dst.push_back(std::move(ln));
                cur = cur.substr(split);
            }
        }
        if (!cur.empty()) {
            MailTextLine ln;
            ln.text = std::move(cur);
            ln.is_header = header_style;
            dst.push_back(std::move(ln));
        }
        SecureZeroWString(clean);
    };

    std::vector<MailTextLine> all_lines;
    if (!doc.from.empty()) wrap_paragraph(L"Absender: " + doc.from, true, all_lines);
    if (!doc.to.empty()) wrap_paragraph(L"Empf\u00E4nger: " + doc.to, true, all_lines);
    if (!doc.cc.empty()) wrap_paragraph(L"Kopie (Cc): " + doc.cc, true, all_lines);
    if (!doc.subject.empty()) wrap_paragraph(L"Betreff: " + doc.subject, true, all_lines);
    if (!all_lines.empty()) {
        MailTextLine sep;
        sep.is_separator = true;
        all_lines.push_back(std::move(sep));
    }

    size_t bpos = 0;
    const std::wstring& body = doc.body_text;
    while (bpos <= body.size()) {
        size_t nl = body.find(L'\n', bpos);
        std::wstring para = (nl == std::wstring::npos) ? body.substr(bpos) : body.substr(bpos, nl - bpos);
        wrap_paragraph(para, false, all_lines);
        SecureZeroWString(para);
        if (nl == std::wstring::npos) break;
        if (all_lines.size() >= static_cast<size_t>(kMaxMailBodyPages * 56)) {
            if (out_truncated) *out_truncated = true;
            break;
        }
        bpos = nl + 1;
    }

    if (all_lines.empty()) {
        MailTextLine empty_doc;
        empty_doc.text = L"(Leere Nachricht)";
        all_lines.push_back(std::move(empty_doc));
    }

    constexpr size_t kLinesPerPage = 56;
    std::vector<std::vector<MailTextLine>> pages;
    for (size_t i = 0; i < all_lines.size() && pages.size() < static_cast<size_t>(kMaxMailBodyPages); i += kLinesPerPage) {
        size_t end = std::min(all_lines.size(), i + kLinesPerPage);
        std::vector<MailTextLine> pg;
        pg.reserve(end - i);
        for (size_t k = i; k < end; ++k) {
            pg.push_back(std::move(all_lines[k]));
        }
        pages.push_back(std::move(pg));
    }
    if (pages.size() >= static_cast<size_t>(kMaxMailBodyPages) &&
        pages.size() * kLinesPerPage < all_lines.size()) {
        if (out_truncated) *out_truncated = true;
    }
    return pages;
}

bool RenderMailBodyPageToBGRA(
    const std::vector<MailTextLine>& lines,
    std::vector<uint8_t>& out_bgra,
    int& out_w,
    int& out_h
) {
    EnsureGdiplusStarted();
    out_w = kMailPageWidth;
    out_h = kMailPageHeight;
    out_bgra.assign(static_cast<size_t>(out_w) * static_cast<size_t>(out_h) * 4u, 255);

    {
        Gdiplus::Bitmap bmp(out_w, out_h, out_w * 4, PixelFormat32bppARGB, out_bgra.data());
        Gdiplus::Graphics g(&bmp);
        g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
        g.Clear(Gdiplus::Color(255, 255, 255, 255));

        Gdiplus::FontFamily fam_segoe(L"Segoe UI");
        const Gdiplus::FontFamily* fam = fam_segoe.IsAvailable() ? &fam_segoe : Gdiplus::FontFamily::GenericSansSerif();
        Gdiplus::Font font_reg(fam, 18.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font font_bold(fam, 18.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::SolidBrush black_brush(Gdiplus::Color(255, 0, 0, 0));
        Gdiplus::Pen sep_pen(Gdiplus::Color(255, 203, 213, 225), 1.5f);
        Gdiplus::StringFormat sf(Gdiplus::StringFormat::GenericTypographic());

        float y = 60.0f;
        const float x = 60.0f;
        const float line_step = 28.0f;
        for (const auto& ln : lines) {
            if (y + line_step > static_cast<float>(out_h - 48)) break;
            if (ln.is_separator) {
                g.DrawLine(&sep_pen, x, y + 12.0f, static_cast<float>(out_w - 60), y + 12.0f);
                y += 24.0f;
                continue;
            }
            if (!ln.text.empty()) {
                const Gdiplus::Font& fnt = ln.is_header ? font_bold : font_reg;
                g.DrawString(ln.text.c_str(), static_cast<INT>(ln.text.size()), &fnt, Gdiplus::PointF(x, y), &sf, &black_brush);
            }
            y += line_step;
        }
        g.Flush(Gdiplus::FlushIntentionSync);
    }

    for (size_t i = 3; i < out_bgra.size(); i += 4) {
        out_bgra[i] = 255;
    }
    return true;
}

// ============================================================================
// Unified Streaming Page Provider for IMAGE / PDF / MSG / EML
// ============================================================================
using PageVisitCallback = std::function<bool(
    int page_index,
    int total_pages,
    const std::wstring& page_label,
    std::vector<uint8_t>& bgra,
    int w,
    int h
)>;

bool StreamDocumentPages(
    const std::wstring& path,
    GuardFileKind kind,
    int only_page_index, // -1 = visit all pages
    const std::atomic<bool>* cancel,
    const PageVisitCallback& on_page,
    std::wstring& out_error,
    int* out_pages_not_checked = nullptr, // pages / attachments beyond the scan limits: never checked, so never destroyed
    bool* out_incomplete = nullptr // content exists that a redacted export cannot carry over
) {
    auto is_cancelled = [&]() { return cancel && cancel->load(); };
    if (is_cancelled()) return false;
    if (out_pages_not_checked) *out_pages_not_checked = 0;
    if (out_incomplete) *out_incomplete = false;

    if (kind == GuardFileKind::IMAGE) {
        // A file can carry more than one picture - a multi-page TIFF, an animated
        // GIF or WebP. Every picture is a page, the way every page of a PDF is.
        uint64_t fsz = 0;
        FILETIME ftc{}, fta{}, ftw{};
        std::vector<uint8_t> raw_bytes;
        if (!ReadFileMetaAndBytes(path, true, fsz, ftc, fta, ftw, &raw_bytes)) {
            out_error = L"Bilddatei konnte nicht gelesen werden.";
            return false;
        }
        int raw_frames = 0;
        if (!ReadFrameCount(raw_bytes.data(), raw_bytes.size(), raw_frames)) {
            InferenceEngine::SecureZeroAndVerify(raw_bytes);
            out_error = L"Bildformat konnte nicht dekodiert werden.";
            return false;
        }
        const int total_frames = std::min(raw_frames, kMaxPdfPagesToScan);
        if (raw_frames > total_frames) {
            if (out_pages_not_checked) *out_pages_not_checked = raw_frames - total_frames;
            if (out_incomplete) *out_incomplete = true;
        }
        int p_start = (only_page_index >= 0) ? only_page_index : 0;
        int p_end = (only_page_index >= 0) ? (only_page_index + 1) : total_frames;
        if (p_start >= total_frames) {
            InferenceEngine::SecureZeroAndVerify(raw_bytes);
            out_error = L"Ung\u00FCltiger Bildseitenindex.";
            return false;
        }

        const std::wstring ext = FileExtensionLower(path);
        for (int p = p_start; p < p_end; ++p) {
            if (is_cancelled()) break;
            std::vector<uint8_t> bgra;
            int w = 0, h = 0;
            const bool dec_ok = DecodeImageBytesToBGRA(raw_bytes.data(), raw_bytes.size(), ext, bgra, w, h, p);
            if (!dec_ok) {
                InferenceEngine::SecureZeroAndVerify(bgra);
                if (p == 0) {
                    // The first picture stands for the file: does it not decode, the file cannot be read
                    InferenceEngine::SecureZeroAndVerify(raw_bytes);
                    out_error = L"Bildformat konnte nicht dekodiert werden.";
                    return false;
                }
                // A later picture that does not decode is a page nobody checked: its content is neither checked nor carried over
                if (out_pages_not_checked) ++(*out_pages_not_checked);
                if (out_incomplete) *out_incomplete = true;
                continue;
            }
            std::wstring label = L"Bild";
            if (total_frames > 1) {
                label += L' ';
                label += std::to_wstring(p + 1);
                label += L'/';
                label += std::to_wstring(total_frames);
            }
            bool cont = on_page(p, total_frames, label, bgra, w, h);
            InferenceEngine::SecureZeroAndVerify(bgra);
            if (!cont) break;
        }
        InferenceEngine::SecureZeroAndVerify(raw_bytes);
        return true;
    }

    if (kind == GuardFileKind::PDF) {
        uint64_t fsz = 0;
        FILETIME ftc{}, fta{}, ftw{};
        std::vector<uint8_t> pdf_bytes;
        if (!ReadFileMetaAndBytes(path, true, fsz, ftc, fta, ftw, &pdf_bytes)) {
            out_error = L"PDF-Datei konnte nicht gelesen werden.";
            return false;
        }

        int total_pages = 0;
        int raw_pages = 0;
        if (!QueryPdfPageCountFromBytes(pdf_bytes.data(), pdf_bytes.size(), total_pages, &raw_pages) || total_pages <= 0) {
            InferenceEngine::SecureZeroAndVerify(pdf_bytes);
            out_error = L"PDF ist passwortgesch\u00FCtzt, leer oder besch\u00E4digt.";
            return false;
        }
        if (raw_pages > total_pages) {
            if (out_pages_not_checked) *out_pages_not_checked = raw_pages - total_pages;
            if (out_incomplete) *out_incomplete = true;
        }

        int p_start = (only_page_index >= 0) ? only_page_index : 0;
        int p_end = (only_page_index >= 0) ? (only_page_index + 1) : total_pages;
        if (p_start >= total_pages) {
            InferenceEngine::SecureZeroAndVerify(pdf_bytes);
            out_error = L"Ung\u00FCltiger PDF-Seitenindex.";
            return false;
        }

        for (int p = p_start; p < p_end; ++p) {
            if (is_cancelled()) break;
            std::vector<uint8_t> bgra;
            int w = 0, h = 0, dummy_tot = 0;
            if (!RenderPdfPageFromBytesToBGRA(pdf_bytes.data(), pdf_bytes.size(), p, bgra, w, h, dummy_tot)) {
                InferenceEngine::SecureZeroAndVerify(bgra);
                InferenceEngine::SecureZeroAndVerify(pdf_bytes);
                out_error = L"PDF-Seite " + std::to_wstring(p + 1) + L" konnte nicht gerendert werden.";
                return false;
            }
            std::wstring label = L"Seite " + std::to_wstring(p + 1) + L" / " + std::to_wstring(total_pages);
            bool cont = on_page(p, total_pages, label, bgra, w, h);
            InferenceEngine::SecureZeroAndVerify(bgra);
            if (!cont) break;
        }
        InferenceEngine::SecureZeroAndVerify(pdf_bytes);
        return true;
    }

    // MSG or EML
    MailParsedDoc doc;
    if (kind == GuardFileKind::MSG) {
        uint64_t fsz = 0;
        FILETIME ftc{}, fta{}, ftw{};
        if (!ReadFileMetaAndBytes(path, false, fsz, ftc, fta, ftw, nullptr)) {
            out_error = L"Outlook-.msg-Datei konnte nicht ge\u00F6ffnet werden.";
            return false;
        }
        if (!ParseMsgFile(path, doc)) {
            out_error = L"Outlook-.msg-Struktur konnte nicht geparst werden.";
            return false;
        }
    } else {
        uint64_t fsz = 0;
        FILETIME ftc{}, fta{}, ftw{};
        std::vector<uint8_t> eml_bytes;
        if (!ReadFileMetaAndBytes(path, true, fsz, ftc, fta, ftw, &eml_bytes)) {
            out_error = L"E-Mail-Datei (.eml) konnte nicht gelesen werden.";
            return false;
        }
        bool parsed = ParseEmlFromBytes(eml_bytes.data(), eml_bytes.size(), doc);
        InferenceEngine::SecureZeroAndVerify(eml_bytes);
        if (!parsed) {
            out_error = L".eml-Nachricht konnte nicht geparst werden.";
            return false;
        }
    }

    bool body_cut = false;
    auto body_pages = LayoutMailBodyIntoPages(doc, &body_cut);
    bool incomplete = body_cut;
    int not_checked = body_cut ? 1 : 0;
    struct VirtualMailPage {
        int kind_tag = 0; // 0=body, 1=image_att, 2=pdf_att
        size_t body_idx = 0;
        size_t att_idx = 0;
        int pdf_subpage = 0;
        int att_frame = 0; // the picture of an image attachment: a file with several pictures is a page per picture
        std::wstring label;
    };

    // The label of an attachment's page: the name alone when the attachment has
    // one page, the page in brackets behind it when it has several
    auto attachment_label = [](const std::wstring& file_name, int page, int pages) -> std::wstring {
        if (pages == 1) return L"Anhang: " + file_name;
        return L"Anhang: " + file_name + L" (S. " + std::to_wstring(page) + L")";
    };
    std::vector<VirtualMailPage> vpages;
    for (size_t bi = 0; bi < body_pages.size(); ++bi) {
        VirtualMailPage vp;
        vp.kind_tag = 0;
        vp.body_idx = bi;
        vp.label = (body_pages.size() == 1)
            ? L"E-Mail-Text"
            : (L"E-Mail Seite " + std::to_wstring(bi + 1) + L" / " + std::to_wstring(body_pages.size()));
        vpages.push_back(std::move(vp));
    }

    size_t ai = 0;
    for (; ai < doc.attachments.size() && vpages.size() < static_cast<size_t>(kMaxPdfPagesToScan); ++ai) {
        const auto& att = *doc.attachments[ai];
        if (IsImageAttachmentExt(att.ext_low)) {
            // An image attachment is a page per picture it carries, the way a PDF
            // attachment is one per page. A picture count no reader can give
            // leaves one page: it fails to decode below and is counted as not checked.
            int frames = 1;
            (void)ReadFrameCount(att.data.data(), att.data.size(), frames);
            const size_t before = vpages.size();
            for (int fr = 0; fr < frames && vpages.size() < static_cast<size_t>(kMaxPdfPagesToScan); ++fr) {
                VirtualMailPage vp;
                vp.kind_tag = 1;
                vp.att_idx = ai;
                vp.att_frame = fr;
                vp.label = attachment_label(att.file_name, fr + 1, frames);
                vpages.push_back(std::move(vp));
            }
            const int carried = static_cast<int>(vpages.size() - before);
            if (frames > carried) {
                not_checked += frames - carried;
                incomplete = true;
            }
        } else if (att.ext_low == L".pdf") {
            int sub_cnt = 0;
            int raw_sub = 0;
            if (QueryPdfPageCountFromBytes(att.data.data(), att.data.size(), sub_cnt, &raw_sub) && sub_cnt > 0) {
                const size_t before = vpages.size();
                for (int sp = 0; sp < sub_cnt && vpages.size() < static_cast<size_t>(kMaxPdfPagesToScan); ++sp) {
                    VirtualMailPage vp;
                    vp.kind_tag = 2;
                    vp.att_idx = ai;
                    vp.pdf_subpage = sp;
                    vp.label = attachment_label(att.file_name, sp + 1, sub_cnt);
                    vpages.push_back(std::move(vp));
                }
                const int carried = static_cast<int>(vpages.size() - before);
                if (raw_sub > carried) {
                    not_checked += raw_sub - carried;
                    incomplete = true;
                }
            } else {
                // PDF attachment that cannot be opened (password-protected or damaged)
                ++not_checked;
                incomplete = true;
            }
        }
    }
    if (ai < doc.attachments.size()) {
        // stopped at the page limit: the remaining attachments were never checked
        not_checked += static_cast<int>(doc.attachments.size() - ai);
        incomplete = true;
    }
    if (doc.attachments_dropped > 0) {
        not_checked += doc.attachments_dropped;
        incomplete = true;
    }

    const int total_pages = static_cast<int>(vpages.size());
    if (total_pages <= 0) {
        out_error = L"Keine lesbaren Seiten in E-Mail gefunden.";
        return false;
    }

    int p_start = (only_page_index >= 0) ? only_page_index : 0;
    int p_end = (only_page_index >= 0) ? (only_page_index + 1) : total_pages;
    if (p_start >= total_pages) {
        out_error = L"Ung\u00FCltiger E-Mail-Seitenindex.";
        return false;
    }

    for (int p = p_start; p < p_end; ++p) {
        if (is_cancelled()) break;
        const auto& vp = vpages[static_cast<size_t>(p)];
        std::vector<uint8_t> bgra;
        int w = 0, h = 0;
        bool ok_page = false;
        if (vp.kind_tag == 0) {
            ok_page = RenderMailBodyPageToBGRA(body_pages[vp.body_idx], bgra, w, h);
        } else if (vp.kind_tag == 1) {
            const auto& att = *doc.attachments[vp.att_idx];
            ok_page = DecodeImageBytesToBGRA(att.data.data(), att.data.size(), att.ext_low, bgra, w, h, vp.att_frame);
        } else if (vp.kind_tag == 2) {
            const auto& att = *doc.attachments[vp.att_idx];
            int dummy_tot = 0;
            ok_page = RenderPdfPageFromBytesToBGRA(att.data.data(), att.data.size(), vp.pdf_subpage, bgra, w, h, dummy_tot);
        }
        if (ok_page && w > 0 && h > 0) {
            bool cont = on_page(p, total_pages, vp.label, bgra, w, h);
            InferenceEngine::SecureZeroAndVerify(bgra);
            if (!cont) break;
        } else {
            // page that could not be rendered: its content is neither checked nor carried over
            InferenceEngine::SecureZeroAndVerify(bgra);
            ++not_checked;
            incomplete = true;
        }
    }
    if (out_pages_not_checked) *out_pages_not_checked = not_checked;
    if (out_incomplete) *out_incomplete = incomplete;
    return true;
}

// ============================================================================
// Whole-File Document Keyword Detection & Path Exclusion Helpers
// ============================================================================
bool IsPathEqualOrInsideDirKey(const std::wstring& path_key, const std::wstring& dir_key) {
    if (path_key.empty() || dir_key.empty()) return false;
    if (path_key == dir_key) return true;
    if (dir_key.back() == L'\\') {
        return path_key.rfind(dir_key, 0) == 0;
    }
    if (path_key.size() > dir_key.size() &&
        path_key[dir_key.size()] == L'\\' &&
        path_key.compare(0, dir_key.size(), dir_key) == 0) {
        return true;
    }
    return false;
}

GuardFilterMode SanitizeFilterModeInt(int v) {
    if (v == static_cast<int>(GuardFilterMode::HARD_PII_ONLY)) return GuardFilterMode::HARD_PII_ONLY;
    if (v == static_cast<int>(GuardFilterMode::ALL_FINDINGS)) return GuardFilterMode::ALL_FINDINGS;
    return GuardFilterMode::CONTEXT_GDPR;
}

bool TokensContainDocumentKeywords(const std::vector<PS_Token>& toks) {
    if (toks.empty()) return false;

    static const std::unordered_set<std::string_view> kDocKeywords = {
        // Invoices / Receipts / Tax / Finance
        "rechnung", "rechnungsnummer", "rechnungsnr", "rechnungsdatum",
        "quittung", "kassenbon", "beleg", "gutschrift", "mahnung", "lieferschein",
        "iban", "bic", "swift", "kontonummer", "bankverbindung", "kreditkarte",
        "ueberweisung", "lastschrift", "kontoauszug", "kontostand", "buchungsliste",
        "finanzamt", "steuernummer", "steuernr", "steueridentifikationsnummer",
        "mehrwertsteuer", "mwst", "ustidnr",
        "invoice", "receipt", "remittance", "beneficiary", "statement", "payslip", "salary",
        // Identity / Contact / Address / HR / Contracts / Medical
        "geburtsdatum", "geburtsort", "geboren", "anschrift", "wohnort", "wohnhaft",
        "postleitzahl", "hausnummer", "telefonnummer", "mobilnummer", "handynummer",
        "kundennummer", "kundennr", "personalnummer", "personalnr", "mitarbeiternummer",
        "mitarbeiterliste", "teilnehmerliste", "anwesenheitsliste",
        "versicherungsnummer", "versicherungsnr", "sozialversicherungsnummer",
        "ausweisnummer", "ausweisnr", "reisepass", "personalausweis", "fuehrerschein",
        "arbeitsvertrag", "mietvertrag", "kaufvertrag", "kuendigung",
        "gehaltsabrechnung", "lohnabrechnung", "entgeltabrechnung",
        "stundenzettel", "arbeitszeitnachweis", "arbeitszeit",
        "krankmeldung", "arbeitsunfaehigkeit", "arbeitsunfaehigkeitsbescheinigung",
        "diagnose", "patientenakte", "arztbrief",
        "lebenslauf", "bewerbung", "arbeitszeugnis",
        "passport", "birthdate"
    };

    char buf[256] = {0};
    char comp[128] = {0};

    for (const auto& tk : toks) {
        const std::string& raw = tk.text;
        if (raw.empty() || raw.size() > 192) continue;

        size_t len = 0;
        for (size_t i = 0; i < raw.size() && len + 3 < sizeof(buf);) {
            unsigned char c = static_cast<unsigned char>(raw[i]);
            if (c >= 'A' && c <= 'Z') {
                buf[len++] = static_cast<char>(c - 'A' + 'a');
                ++i;
            } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-') {
                buf[len++] = static_cast<char>(c);
                ++i;
            } else if (c == 0xC3u && i + 1 < raw.size()) {
                unsigned char c2 = static_cast<unsigned char>(raw[i + 1]);
                if (c2 == 0x84u || c2 == 0xA4u) { // Ä / ä
                    buf[len++] = 'a';
                    buf[len++] = 'e';
                } else if (c2 == 0x96u || c2 == 0xB6u) { // Ö / ö
                    buf[len++] = 'o';
                    buf[len++] = 'e';
                } else if (c2 == 0x9Cu || c2 == 0xBCu) { // Ü / ü
                    buf[len++] = 'u';
                    buf[len++] = 'e';
                } else if (c2 == 0x9Fu) { // ß
                    buf[len++] = 's';
                    buf[len++] = 's';
                } else {
                    if (len > 0 && buf[len - 1] != ' ') buf[len++] = ' ';
                }
                i += 2;
            } else if (c == 0xCCu && i + 1 < raw.size() &&
                       static_cast<unsigned char>(raw[i + 1]) == 0x88u) {
                // Combining diaeresis after a/o/u (NFD)
                if (len > 0 && (buf[len - 1] == 'a' || buf[len - 1] == 'o' || buf[len - 1] == 'u')) {
                    buf[len++] = 'e';
                }
                i += 2;
            } else if (c == 0xE1u && i + 2 < raw.size() &&
                       static_cast<unsigned char>(raw[i + 1]) == 0xBAu &&
                       static_cast<unsigned char>(raw[i + 2]) == 0x9Eu) { // ẞ
                buf[len++] = 's';
                buf[len++] = 's';
                i += 3;
            } else if (c >= 0x80u) {
                size_t adv = 1;
                if ((c & 0xE0u) == 0xC0u) adv = 2;
                else if ((c & 0xF0u) == 0xE0u) adv = 3;
                else if ((c & 0xF8u) == 0xF0u) adv = 4;
                if (len > 0 && buf[len - 1] != ' ') buf[len++] = ' ';
                i = std::min(raw.size(), i + adv);
            } else {
                // ASCII punctuation / whitespace separator
                if (len > 0 && buf[len - 1] != ' ') buf[len++] = ' ';
                ++i;
            }
        }

        size_t pos = 0;
        while (pos < len) {
            while (pos < len && (buf[pos] == ' ' || buf[pos] == '-')) ++pos;
            size_t end = pos;
            while (end < len && buf[end] != ' ') ++end;
            size_t seg_end = end;
            while (seg_end > pos && buf[seg_end - 1] == '-') --seg_end;

            if (seg_end > pos) {
                std::string_view seg(buf + pos, seg_end - pos);
                if (seg.size() >= 3 && kDocKeywords.count(seg) > 0) {
                    RtlSecureZeroMemory(buf, sizeof(buf));
                    RtlSecureZeroMemory(comp, sizeof(comp));
                    return true;
                }
                if (seg.find('-') != std::string_view::npos) {
                    // Check hyphen-joined form (e.g. "ust-idnr" -> "ustidnr")
                    size_t clen = 0;
                    for (char ch : seg) {
                        if (ch != '-' && clen + 1 < sizeof(comp)) {
                            comp[clen++] = ch;
                        }
                    }
                    if (clen >= 3 && kDocKeywords.count(std::string_view(comp, clen)) > 0) {
                        RtlSecureZeroMemory(buf, sizeof(buf));
                        RtlSecureZeroMemory(comp, sizeof(comp));
                        return true;
                    }
                    // Also check each hyphen-separated part (e.g. "rechnung-2026" -> "rechnung")
                    size_t hp = 0;
                    while (hp < seg.size()) {
                        while (hp < seg.size() && seg[hp] == '-') ++hp;
                        size_t he = hp;
                        while (he < seg.size() && seg[he] != '-') ++he;
                        if (he - hp >= 3 && kDocKeywords.count(seg.substr(hp, he - hp)) > 0) {
                            RtlSecureZeroMemory(buf, sizeof(buf));
                            RtlSecureZeroMemory(comp, sizeof(comp));
                            return true;
                        }
                        hp = he + 1;
                    }
                }
            }
            pos = end + 1;
        }
    }

    RtlSecureZeroMemory(buf, sizeof(buf));
    RtlSecureZeroMemory(comp, sizeof(comp));
    return false;
}

// ============================================================================
// Categorical Summary & Region Sanitization (Zero Plaintext PII at Rest)
// ============================================================================
int CategoryBucketIndex(const std::string& dt) {
    if (dt == "FULL_NAME" || dt == "AMBIGUOUS_NAME") return 0;
    if (dt == "IBAN_ACCOUNT") return 1;
    if (dt == "EMAIL") return 2;
    if (dt == "PHONE_NUMBER") return 3;
    if (dt == "STREET_ADDRESS") return 4;
    if (dt == "DATE_OF_BIRTH") return 5;
    if (dt == "CREDIT_CARD") return 6;
    if (dt == "SSN_TAX_ID") return 7;
    if (dt == "API_KEY_SECRET") return 8;
    return 9;
}

const wchar_t* CategoryBucketLabel(int idx) {
    static const wchar_t* const kLabels[10] = {
        L"Name",
        L"IBAN",
        L"E-Mail",
        L"Telefon",
        L"Adresse",
        L"Geburtsdatum",
        L"Kreditkarte",
        L"Steuer-/SV-ID",
        L"Geheimnis",
        L"Kennung"
    };
    return (idx >= 0 && idx < 10) ? kLabels[idx] : L"Kennung";
}

void RecomputeFindingCountsAndSanitize(GuardFinding& f) {
    int counts[10] = {0};
    int tot_red = 0;
    int tot_rev = 0;

    for (auto& pg : f.pages) {
        int pg_red = 0;
        int pg_rev = 0;
        for (auto& r : pg.regions) {
            // Wipe detected plaintext PII immediately in-memory!
            SecureZeroString(r.text);
            if (r.action == "REDACT") {
                ++pg_red;
                ++counts[CategoryBucketIndex(r.data_type)];
            } else if (r.action == "REVIEW") {
                ++pg_rev;
                ++counts[CategoryBucketIndex(r.data_type)];
            }
        }
        pg.redact_count = pg_red;
        pg.review_count = pg_rev;
        tot_red += pg_red;
        tot_rev += pg_rev;
    }

    f.total_redact = tot_red;
    f.total_review = tot_rev;

    f.name_count = counts[0];
    int hard_sum = 0;
    for (int b = 1; b < 10; ++b) {
        hard_sum += counts[b];
    }
    f.hard_pii_count = hard_sum;
    f.has_hard_pii = (hard_sum > 0);
    f.has_whole_file_context =
        (f.kind == GuardFileKind::MSG || f.kind == GuardFileKind::EML) ||
        f.has_hard_pii ||
        (f.name_count > 0 && f.has_doc_keywords);

    std::wstring sum;
    for (int b = 0; b < 10; ++b) {
        if (counts[b] <= 0) continue;
        if (!sum.empty()) sum += L", ";
        sum += std::to_wstring(counts[b]) + L"\u00D7 " + CategoryBucketLabel(b);
    }
    f.summary = std::move(sum);
}

} // namespace

// ============================================================================
// FileGuardController::Impl
// ============================================================================
struct FileGuardController::Impl {
    struct WatcherNode {
        std::wstring root_path;
        HANDLE stop_event = nullptr;
        HANDLE armed_event = nullptr;
        std::thread worker;
    };

    struct PendingLiveEntry {
        std::wstring full_path;
        std::chrono::steady_clock::time_point last_touch;
        int retry_count = 0;
    };

    mutable std::mutex state_mu_;
    std::mutex eng_mu_;

    InferenceEngine* eng_ = nullptr;
    HWND notify_hwnd_ = nullptr;
    UINT notify_msg_ = 0;
    unsigned category_mask_ = PS_CAT_ALL;
    std::wstring cfg_path_;
    bool initialized_ = false;

    std::vector<std::wstring> watched_roots_;
    std::vector<std::wstring> excluded_folders_;
    GuardFilterMode filter_mode_ = GuardFilterMode::CONTEXT_GDPR;
    GuardReplaceMode replace_mode_ = GuardReplaceMode::COPY_BESIDE;
    std::unordered_set<std::string> ignored_hashes_;
    std::vector<GuardFinding> findings_;
    uint64_t next_uid_ = 1;

    bool live_watching_ = false;
    std::atomic<bool> scanning_{false};
    std::atomic<bool> scan_cancel_{false};
    uint64_t files_checked_ = 0;
    std::wstring current_scan_path_;
    std::thread scan_thread_;

    // Self-trigger suppression map: canonical lowercase path -> expiry time
    std::mutex suppress_mu_;
    std::unordered_map<std::wstring, std::chrono::steady_clock::time_point> suppressed_paths_;

    // Live watcher threads & debounce queue
    std::mutex watcher_mu_;
    std::vector<std::unique_ptr<WatcherNode>> watchers_;

    std::mutex live_q_mu_;
    std::condition_variable live_q_cv_;
    bool live_worker_stop_ = false;
    std::unordered_map<std::wstring, PendingLiveEntry> pending_live_;
    // Path key -> fingerprint of what the live way read last. The live worker alone reads and
    // writes it (one worker at a time, see StartLiveDebounceWorker), so it takes no lock (block N9).
    // A new judgement - another engine, another mask - sets the flag; the worker empties the memory
    // before its next scan, so it is again the one thread that holds it. A learning step moves the
    // engine's count; the scan that sees another count than the memory was read under empties it.
    std::unordered_map<std::wstring, uint64_t> live_read_;
    std::atomic<bool> live_read_reset_ = false;
    uint64_t engine_generation_ = 0;  // the engine's count the memory was last read under
    std::thread live_worker_thread_;

    ~Impl() {
        Shutdown();
    }

    void SuppressPathForMillis(const std::wstring& path, int ms = 6000) {
        std::wstring key = CanonicalPathKey(path);
        if (key.empty()) return;
        auto exp = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
        std::lock_guard<std::mutex> lk(suppress_mu_);
        suppressed_paths_[key] = exp;
    }

    bool IsPathSuppressed(const std::wstring& path) {
        std::wstring key = CanonicalPathKey(path);
        if (key.empty()) return false;
        auto now = std::chrono::steady_clock::now();
        std::lock_guard<std::mutex> lk(suppress_mu_);
        for (auto it = suppressed_paths_.begin(); it != suppressed_paths_.end();) {
            if (now >= it->second) it = suppressed_paths_.erase(it);
            else ++it;
        }
        return suppressed_paths_.find(key) != suppressed_paths_.end();
    }

    void NotifyUi(WPARAM wparam) {
        HWND hwnd = nullptr;
        UINT msg = 0;
        {
            std::lock_guard<std::mutex> lk(state_mu_);
            hwnd = notify_hwnd_;
            msg = notify_msg_;
        }
        if (hwnd && msg != 0 && IsWindow(hwnd)) {
            PostMessageW(hwnd, msg, wparam, 0);
        }
    }

    std::wstring ResolveConfigPath(InferenceEngine* eng) const {
        if (eng) {
            std::wstring hpath = eng->GetHeuristicsDbPath();
            if (!hpath.empty()) {
                std::wstring dir = ParentDirOfPath(hpath);
                CreateDirectoryW(ToExtendedPath(dir).c_str(), nullptr);
                return JoinWinPath(dir, L"privateshot_guard.cfg");
            }
        }
        wchar_t appdata[MAX_PATH] = {0};
        if (GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH) > 0) {
            std::wstring dir = std::wstring(appdata) + L"\\PrivateShot";
            CreateDirectoryW(ToExtendedPath(dir).c_str(), nullptr);
            return dir + L"\\privateshot_guard.cfg";
        }
        // No bare file name: a relative path would be resolved against the current working
        // directory and could pick up a configuration planted by another user.
        wchar_t localapp[MAX_PATH] = {0};
        if (GetEnvironmentVariableW(L"LOCALAPPDATA", localapp, MAX_PATH) > 0) {
            std::wstring dir = std::wstring(localapp) + L"\\PrivateShot";
            CreateDirectoryW(ToExtendedPath(dir).c_str(), nullptr);
            return dir + L"\\privateshot_guard.cfg";
        }
        return std::wstring();
    }

    bool IsPathUnderExcludedFolderLocked(const std::wstring& path) const {
        if (excluded_folders_.empty()) return false;
        std::wstring pkey = CanonicalPathKey(path);
        if (pkey.empty()) return false;
        for (const auto& ex : excluded_folders_) {
            std::wstring ex_key = CanonicalPathKey(ex);
            if (IsPathEqualOrInsideDirKey(pkey, ex_key)) {
                return true;
            }
        }
        return false;
    }

    bool IsPathUnderExcludedFolder(const std::wstring& path) const {
        std::lock_guard<std::mutex> lk(state_mu_);
        return IsPathUnderExcludedFolderLocked(path);
    }

    void LoadConfigLocked() {
        watched_roots_.clear();
        excluded_folders_.clear();
        ignored_hashes_.clear();
        filter_mode_ = GuardFilterMode::CONTEXT_GDPR;
        replace_mode_ = GuardReplaceMode::COPY_BESIDE;
        live_watching_ = false;

        if (cfg_path_.empty()) return;
        std::ifstream ifs(ToExtendedPath(cfg_path_), std::ios::binary);
        if (!ifs) return;

        std::unordered_set<std::wstring> seen_roots;
        std::unordered_set<std::wstring> seen_excludes;

        std::string line;
        while (std::getline(ifs, line)) {
            std::string t = TrimAscii(line);
            if (t.empty() || t[0] == '#') continue;
            if (t.rfind("live_watch=", 0) == 0) {
                live_watching_ = (t.substr(11) == "1" || t.substr(11) == "true");
            } else if (t.rfind("filter_mode=", 0) == 0) {
                int fm = std::atoi(TrimAscii(t.substr(12)).c_str());
                filter_mode_ = SanitizeFilterModeInt(fm);
            } else if (t.rfind("replace_mode=", 0) == 0) {
                replace_mode_ = (std::atoi(TrimAscii(t.substr(13)).c_str()) == 1)
                    ? GuardReplaceMode::REPLACE_ORIGINAL
                    : GuardReplaceMode::COPY_BESIDE;
            } else if (t.rfind("root=", 0) == 0) {
                std::wstring rp = CanonicalizePath(Utf8ToWide(t.substr(5)));
                std::wstring rk = CanonicalPathKey(rp);
                // A configuration file is data: a poisoned entry must not be able to add a
                // watch root that the interactive path would have rejected (drive root,
                // share root). A folder that is currently not mounted stays configured -
                // removable drives come back.
                DWORD rattrs = rp.empty() ? INVALID_FILE_ATTRIBUTES : GetFileAttributesW(ToExtendedPath(rp).c_str());
                bool usable = !rp.empty() && !IsRootLikePath(rp) &&
                              (rattrs == INVALID_FILE_ATTRIBUTES || (rattrs & FILE_ATTRIBUTE_DIRECTORY));
                if (usable && seen_roots.insert(rk).second) {
                    watched_roots_.push_back(rp);
                }
            } else if (t.rfind("exclude=", 0) == 0) {
                std::wstring ep = CanonicalizePath(Utf8ToWide(t.substr(8)));
                std::wstring ek = CanonicalPathKey(ep);
                if (!ep.empty() && !IsRootLikePath(ep) && seen_excludes.insert(ek).second) {
                    excluded_folders_.push_back(ep);
                }
            } else if (t.rfind("ignore=", 0) == 0) {
                std::string hex = ToLowerAscii(TrimAscii(t.substr(7)));
                if (IsValidSha256Hex(hex)) {
                    ignored_hashes_.insert(hex);
                }
            }
        }
    }

    void SaveConfigLocked() const {
        if (cfg_path_.empty()) return;
        std::wstring tmp_cfg = cfg_path_ + L".tmp";
        {
            std::ofstream ofs(ToExtendedPath(tmp_cfg), std::ios::binary | std::ios::trunc);
            if (!ofs) return;
            ofs << "# PrivateShot Guard Configuration (Zero Plaintext PII - Paths & SHA-256 Metadata Hashes Only)\n";
            ofs << "live_watch=" << (live_watching_ ? "1" : "0") << "\n";
            ofs << "filter_mode=" << static_cast<int>(filter_mode_) << "\n";
            ofs << "replace_mode=" << static_cast<int>(replace_mode_) << "\n";
            for (const auto& r : watched_roots_) {
                ofs << "root=" << WideToUtf8(r) << "\n";
            }
            for (const auto& ex : excluded_folders_) {
                ofs << "exclude=" << WideToUtf8(ex) << "\n";
            }
            for (const auto& h : ignored_hashes_) {
                if (IsValidSha256Hex(h)) {
                    ofs << "ignore=" << h << "\n";
                }
            }
            ofs.flush();
        }
        MoveFileExW(ToExtendedPath(tmp_cfg).c_str(), ToExtendedPath(cfg_path_).c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    }

    void StartLiveDebounceWorker() {
        std::lock_guard<std::mutex> lk(live_q_mu_);
        if (live_worker_thread_.joinable()) return;
        live_worker_stop_ = false;
        live_worker_thread_ = std::thread([this]() { LiveDebounceLoop(); });
    }

    void StopLiveDebounceWorker() {
        std::thread th;
        {
            std::lock_guard<std::mutex> lk(live_q_mu_);
            live_worker_stop_ = true;
            pending_live_.clear();
            live_q_cv_.notify_all();
            if (live_worker_thread_.joinable()) {
                th = std::move(live_worker_thread_);
            }
        }
        if (th.joinable()) th.join();
    }

    void StopAllWatchers() {
        std::vector<std::unique_ptr<WatcherNode>> old_nodes;
        {
            std::lock_guard<std::mutex> lk(watcher_mu_);
            old_nodes.swap(watchers_);
        }
        for (auto& n : old_nodes) {
            if (n->stop_event) SetEvent(n->stop_event);
        }
        for (auto& n : old_nodes) {
            if (n->worker.joinable()) n->worker.join();
            if (n->stop_event) CloseHandle(n->stop_event);
            if (n->armed_event) CloseHandle(n->armed_event);
        }
    }

    void SyncWatchers() {
        bool want_live = false;
        std::vector<std::wstring> roots;
        {
            std::lock_guard<std::mutex> lk(state_mu_);
            want_live = live_watching_ && initialized_;
            roots = watched_roots_;
        }

        StopAllWatchers();
        if (!want_live || roots.empty()) return;

        StartLiveDebounceWorker();

        std::vector<HANDLE> armed_handles;
        {
            std::lock_guard<std::mutex> lk(watcher_mu_);
            for (const auto& root : roots) {
                DWORD attrs = GetFileAttributesW(ToExtendedPath(root).c_str());
                if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY)) continue;

                auto node = std::make_unique<WatcherNode>();
                node->root_path = root;
                node->stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
                node->armed_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
                HANDLE stop_ev = node->stop_event;
                HANDLE armed_ev = node->armed_event;
                std::wstring rcopy = root;

                node->worker = std::thread([this, rcopy, stop_ev, armed_ev]() {
                    RunDirectoryWatcherLoop(rcopy, stop_ev, armed_ev);
                });
                if (armed_ev) armed_handles.push_back(armed_ev);
                watchers_.push_back(std::move(node));
            }
        }

        for (HANDLE ev : armed_handles) {
            WaitForSingleObject(ev, 2000);
        }
    }

    void EnqueueLiveCandidate(const std::wstring& full_path) {
        if (IsPathSuppressed(full_path)) return;
        if (IsPathUnderExcludedFolder(full_path)) return;
        GuardFileKind kind{};
        if (!ClassifyFileKind(full_path, kind)) return;

        std::wstring key = CanonicalPathKey(full_path);
        if (key.empty()) return;

        {
            std::lock_guard<std::mutex> lk(live_q_mu_);
            if (live_worker_stop_) return;
            auto& entry = pending_live_[key];
            entry.full_path = CanonicalizePath(full_path);
            entry.last_touch = std::chrono::steady_clock::now();
            entry.retry_count = 0;
        }
        live_q_cv_.notify_one();
    }

    void RunDirectoryWatcherLoop(const std::wstring& root_path, HANDLE stop_event, HANDLE armed_event) {
        const std::wstring root_ext = ToExtendedPath(root_path);
        HANDLE hDir = CreateFileW(
            root_ext.c_str(),
            FILE_LIST_DIRECTORY,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr,
            OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED,
            nullptr
        );
        if (hDir == INVALID_HANDLE_VALUE) {
            if (armed_event) SetEvent(armed_event);
            return;
        }

        HANDLE io_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!io_event) {
            CloseHandle(hDir);
            if (armed_event) SetEvent(armed_event);
            return;
        }

        std::vector<DWORD> buffer(16384, 0); // 64 KB DWORD-aligned buffer
        bool signalled_armed = false;

        while (WaitForSingleObject(stop_event, 0) != WAIT_OBJECT_0) {
            ResetEvent(io_event);
            OVERLAPPED ov{};
            ov.hEvent = io_event;

            BOOL issued = ReadDirectoryChangesW(
                hDir,
                buffer.data(),
                static_cast<DWORD>(buffer.size() * sizeof(DWORD)),
                TRUE,
                FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE |
                    FILE_NOTIFY_CHANGE_SIZE | FILE_NOTIFY_CHANGE_CREATION,
                nullptr,
                &ov,
                nullptr
            );
            DWORD issue_err = issued ? ERROR_SUCCESS : GetLastError();
            if (!signalled_armed) {
                signalled_armed = true;
                if (armed_event) SetEvent(armed_event);
            }
            if (!issued && issue_err != ERROR_IO_PENDING) {
                break;
            }

            HANDLE waits[2] = { stop_event, io_event };
            DWORD wr = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
            if (wr == WAIT_OBJECT_0) {
                CancelIoEx(hDir, &ov);
                DWORD dummy = 0;
                GetOverlappedResult(hDir, &ov, &dummy, TRUE);
                break;
            }
            if (wr != WAIT_OBJECT_0 + 1) {
                CancelIoEx(hDir, &ov);
                DWORD dummy = 0;
                GetOverlappedResult(hDir, &ov, &dummy, TRUE);
                break;
            }

            DWORD bytes_returned = 0;
            if (!GetOverlappedResult(hDir, &ov, &bytes_returned, FALSE) || bytes_returned == 0) {
                continue;
            }

            const uint8_t* ptr = reinterpret_cast<const uint8_t*>(buffer.data());
            size_t offset = 0;
            while (offset + offsetof(FILE_NOTIFY_INFORMATION, FileName) <= bytes_returned) {
                const auto* fni = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(ptr + offset);
                size_t name_chars = fni->FileNameLength / sizeof(wchar_t);
                if (offset + offsetof(FILE_NOTIFY_INFORMATION, FileName) + fni->FileNameLength <= bytes_returned &&
                    name_chars > 0) {
                    if (fni->Action == FILE_ACTION_ADDED ||
                        fni->Action == FILE_ACTION_MODIFIED ||
                        fni->Action == FILE_ACTION_RENAMED_NEW_NAME) {
                        std::wstring rel(fni->FileName, name_chars);
                        if (!RelativePathHasSkippedDir(rel)) {
                            std::wstring full = JoinWinPath(root_path, rel);
                            EnqueueLiveCandidate(full);
                        }
                    }
                }
                if (fni->NextEntryOffset == 0) break;
                offset += fni->NextEntryOffset;
            }
        }

        if (!signalled_armed && armed_event) SetEvent(armed_event);
        CloseHandle(io_event);
        CloseHandle(hDir);
    }

    void LiveDebounceLoop() {
        constexpr auto kDebounceDelay = std::chrono::milliseconds(420);
        while (true) {
            PendingLiveEntry ready_item{};
            bool has_ready = false;

            {
                std::unique_lock<std::mutex> lk(live_q_mu_);
                while (!live_worker_stop_ && pending_live_.empty()) {
                    live_q_cv_.wait(lk);
                }
                if (live_worker_stop_) return;

                auto now = std::chrono::steady_clock::now();
                auto earliest_wake = now + kDebounceDelay;
                std::wstring ready_key;

                for (const auto& kv : pending_live_) {
                    auto due = kv.second.last_touch + kDebounceDelay;
                    if (now >= due) {
                        ready_key = kv.first;
                        ready_item = kv.second;
                        has_ready = true;
                        break;
                    }
                    if (due < earliest_wake) earliest_wake = due;
                }

                if (has_ready) {
                    pending_live_.erase(ready_key);
                } else {
                    live_q_cv_.wait_until(lk, earliest_wake);
                    continue;
                }
            }

        if (!has_ready) continue;
        if (live_read_reset_.exchange(false)) live_read_.clear();
        if (IsPathSuppressed(ready_item.full_path)) continue;
            if (IsPathUnderExcludedFolder(ready_item.full_path)) continue;

            DWORD attrs = GetFileAttributesW(ToExtendedPath(ready_item.full_path).c_str());
            if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY)) continue;

            uint64_t fsz = 0;
            FILETIME ftc{}, fta{}, ftw{};
            DWORD read_err = 0;
            if (!ReadFileMetaAndBytes(ready_item.full_path, false, fsz, ftc, fta, ftw, nullptr, &read_err)) {
                if (read_err == ERROR_SHARING_VIOLATION && ready_item.retry_count < 6) {
                    std::lock_guard<std::mutex> lk(live_q_mu_);
                    if (!live_worker_stop_) {
                        ready_item.last_touch = std::chrono::steady_clock::now();
                        ++ready_item.retry_count;
                        pending_live_[CanonicalPathKey(ready_item.full_path)] = ready_item;
                        live_q_cv_.notify_one();
                    }
                }
                continue;
            }

            bool new_hit = ScanSingleFileInternal(ready_item.full_path, true, nullptr);
            if (new_hit) {
                NotifyUi(1);
            }
        }
    }

    bool ScanSingleFileInternal(
        const std::wstring& raw_path,
        bool from_live_watch,
        const std::atomic<bool>* cancel_flag
    ) {
        if (cancel_flag && cancel_flag->load()) return false;
        std::wstring full_path = CanonicalizePath(raw_path);
        if (IsPathSuppressed(full_path)) return false;
        // The guard's own output goes not through the scanner again, however late it is reported (block N9)
        if (IsRedactedCopyName(full_path)) return false;

        GuardFileKind kind{};
        if (!ClassifyFileKind(full_path, kind)) return false;

        uint64_t fsz = 0;
        FILETIME ftc{}, fta{}, ftw{};
        if (!ReadFileMetaAndBytes(full_path, false, fsz, ftc, fta, ftw, nullptr) || fsz == 0) {
            return false;
        }
        if (kind == GuardFileKind::IMAGE && fsz < kMinGuardImageBytes) {
            return false;
        }

        std::string ignore_hash = ComputeIgnoreMetadataHash(full_path, fsz, ftw);
        unsigned cat_mask = PS_CAT_ALL;
        InferenceEngine* eng = nullptr;
        {
            std::lock_guard<std::mutex> lk(state_mu_);
            if (!initialized_ || !eng_) return false;
            if (IsPathUnderExcludedFolderLocked(full_path)) {
                return false;
            }
            if (!ignore_hash.empty() && ignored_hashes_.count(ignore_hash) > 0) {
                return false;
            }
            cat_mask = category_mask_;
            eng = eng_;
            if (!from_live_watch) {
                ++files_checked_;
                current_scan_path_ = full_path;
            }
        }

        bool fp_ok = false;
        const uint64_t content_fp = QuickContentFingerprint(full_path, fp_ok);
        const std::wstring fkey = CanonicalPathKey(full_path);
        // The live way read this file in this very form under the judgement of then: not a second
        // time (block N9). A learning step moved the engine's count: the memory starts empty.
        if (from_live_watch && fp_ok && content_fp != 0) {
            const uint64_t generation = eng->JudgementGeneration();
            if (generation != engine_generation_) {
                live_read_.clear();
                engine_generation_ = generation;
            }
            auto read = live_read_.find(fkey);
            if (read != live_read_.end() && read->second == content_fp) return false;
        }

        std::vector<GuardPageHit> page_hits;
        int doc_total_pages = 0;
        bool doc_has_keywords = (kind == GuardFileKind::MSG || kind == GuardFileKind::EML);
        std::wstring err;
        bool skipped_tiny_image = false;
        int pages_not_checked = 0;
        bool incomplete = false;

        bool ok_stream = StreamDocumentPages(
            full_path,
            kind,
            -1,
            cancel_flag,
            [&](int p_idx, int tot_pages, const std::wstring& p_label, std::vector<uint8_t>& bgra, int w, int h) -> bool {
                if (cancel_flag && cancel_flag->load()) return false;
                // A tiny page is an icon or a thumbnail: nothing to read in it. It is left out,
                // and a file of nothing but tiny pages is skipped after the stream.
                if (kind == GuardFileKind::IMAGE && IsTinyIconOrThumbnailDimensions(w, h)) {
                    InferenceEngine::SecureZeroAndVerify(bgra);
                    skipped_tiny_image = true;
                    return true;
                }
                doc_total_pages = tot_pages;

                std::vector<PS_Token> toks;
                std::vector<PS_Region> regs;
                {
                    std::lock_guard<std::mutex> elk(eng_mu_);
                    toks = eng->ExtractTokensFromBGRA(bgra, w, h);
                    regs = eng->ClassifyTokens(toks, &bgra, w, h);
                }
                // Immediately zero raw BGRA pixels after scanning this page!
                InferenceEngine::SecureZeroAndVerify(bgra);
                doc_has_keywords = doc_has_keywords || TokensContainDocumentKeywords(toks);
                for (auto& tk : toks) SecureZeroString(tk.text);
                toks.clear();

                InferenceEngine::ApplyCategoryPolicy(regs, cat_mask);
                for (auto& r : regs) {
                    SecureZeroString(r.text);
                }

                GuardPageHit ph;
                ph.page_index = p_idx;
                ph.page_label = p_label;
                ph.width = w;
                ph.height = h;
                ph.regions = std::move(regs);
                page_hits.push_back(std::move(ph));
                return true;
            },
            err,
            &pages_not_checked,
            &incomplete
        );

        if (!ok_stream || (skipped_tiny_image && page_hits.empty()) || (cancel_flag && cancel_flag->load())) {
            return false;
        }

        GuardFinding cand;
        cand.file_path = full_path;
        cand.file_name = FileNameFromPath(full_path);
        cand.kind = kind;
        cand.status = GuardItemStatus::OPEN;
        cand.file_size = fsz;
        cand.ft_create = ftc;
        cand.ft_write = ftw;
        cand.content_fp = fp_ok ? content_fp : 0;
        cand.pages_not_checked = pages_not_checked;
        cand.export_complete = !incomplete;
        cand.total_pages = std::max(1, doc_total_pages > 0 ? doc_total_pages : static_cast<int>(page_hits.size()));
        cand.pages = std::move(page_hits);
        cand.from_live_watch = from_live_watch;
        cand.has_doc_keywords = doc_has_keywords || (kind == GuardFileKind::MSG || kind == GuardFileKind::EML);
        RecomputeFindingCountsAndSanitize(cand);

        const bool has_pii = (cand.total_redact + cand.total_review) > 0;

        bool flagged_now = false;
        {
            std::lock_guard<std::mutex> lk(state_mu_);
            if (IsPathUnderExcludedFolderLocked(full_path)) {
                return false;
            }
            auto it = std::find_if(findings_.begin(), findings_.end(), [&](const GuardFinding& ex) {
                return CanonicalPathKey(ex.file_path) == fkey;
            });

            if (has_pii) {
                if (it != findings_.end()) {
                    cand.uid = it->uid;
                    *it = std::move(cand);
                } else {
                    cand.uid = next_uid_++;
                    findings_.push_back(std::move(cand));
                }
                flagged_now = true;
            } else if (it != findings_.end() && it->status == GuardItemStatus::OPEN) {
                findings_.erase(it);
            }
        }
        // Remembered with the fingerprint from before the scan: a file that changed while it was
        // read differs at its next message and is read again.
        if (from_live_watch && fp_ok && content_fp != 0) {
            constexpr size_t kLiveReadLimit = 4096; // paths; at the limit the memory starts empty, so the file just read keeps its entry
            if (live_read_.size() >= kLiveReadLimit) live_read_.clear();
            live_read_[fkey] = content_fp;
        }
        return flagged_now;
    }

    void RecursiveScanDirectory(const std::wstring& root_dir, std::chrono::steady_clock::time_point& last_ui_tick) {
        std::vector<std::wstring> stack;
        stack.push_back(CanonicalizePath(root_dir));

        while (!stack.empty() && !scan_cancel_.load()) {
            std::wstring dir = std::move(stack.back());
            stack.pop_back();
            if (IsPathUnderExcludedFolder(dir)) continue;

            std::wstring pattern = ToExtendedPath(JoinWinPath(dir, L"*"));
            WIN32_FIND_DATAW ffd{};
            HANDLE hFind = FindFirstFileExW(
                pattern.c_str(),
                FindExInfoBasic,
                &ffd,
                FindExSearchNameMatch,
                nullptr,
                FIND_FIRST_EX_LARGE_FETCH
            );
            if (hFind == INVALID_HANDLE_VALUE) continue;

            struct SubdirCand {
                int prio = 1;
                std::wstring low_name;
                std::wstring full_path;
            };
            std::vector<SubdirCand> subdirs;
            std::vector<std::wstring> files;
            do {
                if (scan_cancel_.load()) break;
                std::wstring name(ffd.cFileName);
                if (name == L"." || name == L"..") continue;

                if (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                    if ((ffd.dwFileAttributes &
                         (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_REPARSE_POINT)) != 0) {
                        continue;
                    }
                    if (ShouldSkipSubdirName(name)) continue;
                    std::wstring sub_full = JoinWinPath(dir, name);
                    if (IsPathUnderExcludedFolder(sub_full)) continue;
                    std::wstring low_nm = ToLowerWide(name);
                    subdirs.push_back({ SubdirScanPriority(dir, low_nm), std::move(low_nm), std::move(sub_full) });
                } else {
                    GuardFileKind k{};
                    if (ClassifyFileKind(name, k)) {
                        uint64_t sz = (static_cast<uint64_t>(ffd.nFileSizeHigh) << 32) |
                                      static_cast<uint64_t>(ffd.nFileSizeLow);
                        const uint64_t min_sz = (k == GuardFileKind::IMAGE) ? kMinGuardImageBytes : 1ULL;
                        if (sz >= min_sz && sz <= kMaxGuardFileBytes) {
                            std::wstring file_full = JoinWinPath(dir, name);
                            if (!IsPathUnderExcludedFolder(file_full)) {
                                files.push_back(std::move(file_full));
                            }
                        }
                    }
                }
            } while (FindNextFileW(hFind, &ffd));
            FindClose(hFind);

            // LIFO stack: sort descending by (prio, low_name) so prio=0 (Users / Desktop / Documents / ...) pops FIRST
            std::sort(subdirs.begin(), subdirs.end(), [](const SubdirCand& a, const SubdirCand& b) {
                if (a.prio != b.prio) return a.prio > b.prio;
                return a.low_name > b.low_name;
            });
            for (auto& sd : subdirs) stack.push_back(std::move(sd.full_path));

            std::sort(files.begin(), files.end());
            for (const auto& fpath : files) {
                if (scan_cancel_.load()) break;
                if (IsPathUnderExcludedFolder(fpath)) continue;
                bool hit = ScanSingleFileInternal(fpath, false, &scan_cancel_);
                auto now = std::chrono::steady_clock::now();
                if (hit || std::chrono::duration_cast<std::chrono::milliseconds>(now - last_ui_tick).count() >= 180) {
                    last_ui_tick = now;
                    NotifyUi(0);
                }
            }
        }
    }

    void StartBatchScan(const std::vector<std::wstring>& roots_to_scan) {
        StopScan();
        if (roots_to_scan.empty()) return;

        {
            std::lock_guard<std::mutex> lk(state_mu_);
            if (!initialized_ || !eng_) return;
            files_checked_ = 0;
            current_scan_path_.clear();
            scan_cancel_.store(false);
            scanning_.store(true);
        }

        scan_thread_ = std::thread([this, roots_to_scan]() {
            auto last_tick = std::chrono::steady_clock::now();
            for (const auto& r : roots_to_scan) {
                if (scan_cancel_.load()) break;
                DWORD attrs = GetFileAttributesW(ToExtendedPath(r).c_str());
                if (attrs == INVALID_FILE_ATTRIBUTES) continue;
                if (attrs & FILE_ATTRIBUTE_DIRECTORY) {
                    RecursiveScanDirectory(r, last_tick);
                } else {
                    ScanSingleFileInternal(r, false, &scan_cancel_);
                }
            }
            {
                std::lock_guard<std::mutex> lk(state_mu_);
                current_scan_path_.clear();
                scanning_.store(false);
            }
            NotifyUi(0);
        });
    }

    void StopScan() {
        scan_cancel_.store(true);
        std::thread th;
        {
            std::lock_guard<std::mutex> lk(state_mu_);
            if (scan_thread_.joinable()) {
                th = std::move(scan_thread_);
            }
        }
        if (th.joinable()) th.join();
        scanning_.store(false);
    }

    void Shutdown() {
        StopScan();
        StopAllWatchers();
        StopLiveDebounceWorker();
        {
            std::lock_guard<std::mutex> lk(state_mu_);
            if (initialized_) {
                SaveConfigLocked();
                initialized_ = false;
            }
            notify_hwnd_ = nullptr;
        }
    }
};

// ============================================================================
// FileGuardController Public API Implementation
// ============================================================================
FileGuardController::FileGuardController() : impl_(new Impl()) {}

FileGuardController::~FileGuardController() {
    if (impl_) {
        impl_->Shutdown();
        delete impl_;
        impl_ = nullptr;
    }
}

void FileGuardController::Initialize(
    InferenceEngine* eng,
    HWND notify_hwnd,
    UINT notify_msg,
    unsigned category_mask
) {
    if (!impl_) return;
    impl_->StopScan();
    impl_->StopAllWatchers();

    bool start_live = false;
    {
        std::lock_guard<std::mutex> lk(impl_->state_mu_);
        impl_->eng_ = eng;
        impl_->live_read_reset_.store(true);
        impl_->notify_hwnd_ = notify_hwnd;
        impl_->notify_msg_ = notify_msg;
        impl_->category_mask_ = category_mask;
        impl_->cfg_path_ = impl_->ResolveConfigPath(eng);
        impl_->initialized_ = (eng != nullptr);
        impl_->LoadConfigLocked();
        start_live = impl_->live_watching_ && !impl_->watched_roots_.empty();
    }
    if (start_live) {
        impl_->SyncWatchers();
    }
}

void FileGuardController::SetCategoryMask(unsigned category_mask) {
    if (!impl_) return;
    {
        std::lock_guard<std::mutex> lk(impl_->state_mu_);
        impl_->category_mask_ = category_mask;
        impl_->live_read_reset_.store(true);
        for (auto& f : impl_->findings_) {
            if (f.status != GuardItemStatus::OPEN) continue;
            for (auto& pg : f.pages) {
                InferenceEngine::ApplyCategoryPolicy(pg.regions, category_mask);
            }
            RecomputeFindingCountsAndSanitize(f);
        }
    }
    impl_->NotifyUi(0);
}

void FileGuardController::Shutdown() {
    if (impl_) impl_->Shutdown();
}

std::vector<GuardDriveInfo> FileGuardController::ListAvailableDrives() {
    std::vector<GuardDriveInfo> out;
    DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if ((mask & (1u << i)) == 0) continue;
        wchar_t root[4] = { static_cast<wchar_t>(L'A' + i), L':', L'\\', L'\0' };
        UINT dt = GetDriveTypeW(root);
        if (dt != DRIVE_FIXED && dt != DRIVE_REMOVABLE && dt != DRIVE_REMOTE && dt != DRIVE_RAMDISK) {
            continue;
        }
        wchar_t vol_name[MAX_PATH] = {0};
        BOOL vol_ok = GetVolumeInformationW(root, vol_name, MAX_PATH, nullptr, nullptr, nullptr, nullptr, 0);

        GuardDriveInfo info;
        info.root_path = root;
        info.is_fixed = (dt == DRIVE_FIXED);
        if (vol_ok && vol_name[0] != L'\0') {
            info.label = std::wstring(root) + L" (" + std::wstring(vol_name) + L")";
        } else if (dt == DRIVE_FIXED) {
            info.label = std::wstring(root) + L" (Lokales Laufwerk)";
        } else if (dt == DRIVE_REMOTE) {
            info.label = std::wstring(root) + L" (Netzlaufwerk)";
        } else {
            info.label = std::wstring(root) + L" (Wechseldatentr\u00E4ger)";
        }
        out.push_back(std::move(info));
    }
    return out;
}

std::vector<std::wstring> FileGuardController::GetWatchedRoots() const {
    if (!impl_) return {};
    std::lock_guard<std::mutex> lk(impl_->state_mu_);
    return impl_->watched_roots_;
}

void FileGuardController::AddWatchedRoot(const std::wstring& path) {
    if (!impl_) return;
    std::wstring canon = CanonicalizePath(path);
    if (canon.empty()) return;
    DWORD attrs = GetFileAttributesW(canon.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || !(attrs & FILE_ATTRIBUTE_DIRECTORY)) return;

    std::wstring key = CanonicalPathKey(canon);
    bool changed = false;
    bool need_sync = false;
    {
        std::lock_guard<std::mutex> lk(impl_->state_mu_);
        bool exists = false;
        for (const auto& r : impl_->watched_roots_) {
            if (CanonicalPathKey(r) == key) {
                exists = true;
                break;
            }
        }
        if (!exists) {
            impl_->watched_roots_.push_back(canon);
            impl_->SaveConfigLocked();
            changed = true;
            need_sync = impl_->live_watching_;
        }
    }
    if (need_sync) impl_->SyncWatchers();
    if (changed) impl_->NotifyUi(0);
}

void FileGuardController::RemoveWatchedRoot(const std::wstring& path) {
    if (!impl_) return;
    std::wstring key = CanonicalPathKey(path);
    bool changed = false;
    bool need_sync = false;
    {
        std::lock_guard<std::mutex> lk(impl_->state_mu_);
        auto it = std::remove_if(impl_->watched_roots_.begin(), impl_->watched_roots_.end(), [&](const std::wstring& r) {
            return CanonicalPathKey(r) == key;
        });
        if (it != impl_->watched_roots_.end()) {
            impl_->watched_roots_.erase(it, impl_->watched_roots_.end());
            impl_->SaveConfigLocked();
            changed = true;
            need_sync = impl_->live_watching_;
        }
    }
    if (need_sync) impl_->SyncWatchers();
    if (changed) impl_->NotifyUi(0);
}

void FileGuardController::ClearWatchedRoots() {
    if (!impl_) return;
    bool need_sync = false;
    {
        std::lock_guard<std::mutex> lk(impl_->state_mu_);
        if (!impl_->watched_roots_.empty()) {
            impl_->watched_roots_.clear();
            impl_->SaveConfigLocked();
            need_sync = impl_->live_watching_;
        }
    }
    if (need_sync) impl_->SyncWatchers();
    impl_->NotifyUi(0);
}

GuardFilterMode FileGuardController::GetFilterMode() const {
    if (!impl_) return GuardFilterMode::CONTEXT_GDPR;
    std::lock_guard<std::mutex> lk(impl_->state_mu_);
    return impl_->filter_mode_;
}

void FileGuardController::SetFilterMode(GuardFilterMode mode) {
    if (!impl_) return;
    GuardFilterMode clean = SanitizeFilterModeInt(static_cast<int>(mode));
    bool changed = false;
    {
        std::lock_guard<std::mutex> lk(impl_->state_mu_);
        if (impl_->filter_mode_ != clean) {
            impl_->filter_mode_ = clean;
            impl_->SaveConfigLocked();
            changed = true;
        }
    }
    if (changed) {
        impl_->NotifyUi(0);
    }
}

GuardReplaceMode FileGuardController::GetReplaceMode() const {
    if (!impl_) return GuardReplaceMode::COPY_BESIDE;
    std::lock_guard<std::mutex> lk(impl_->state_mu_);
    return impl_->replace_mode_;
}

void FileGuardController::SetReplaceMode(GuardReplaceMode mode) {
    if (!impl_) return;
    {
        std::lock_guard<std::mutex> lk(impl_->state_mu_);
        impl_->replace_mode_ = mode;
        impl_->SaveConfigLocked();
    }
    impl_->NotifyUi(0);
}

bool FileGuardController::MatchesFilterMode(const GuardFinding& f, GuardFilterMode mode) {
    if (f.status == GuardItemStatus::REDACTED_REPLACED || f.status == GuardItemStatus::ERROR_STATE ||
        f.status == GuardItemStatus::COPY_CREATED) {
        return true;
    }
    if ((f.total_redact + f.total_review) <= 0) {
        return false;
    }
    switch (mode) {
        case GuardFilterMode::ALL_FINDINGS:
            return true;
        case GuardFilterMode::HARD_PII_ONLY:
            return f.has_hard_pii;
        case GuardFilterMode::CONTEXT_GDPR:
        default:
            return f.has_whole_file_context;
    }
}

std::vector<std::wstring> FileGuardController::GetExcludedFolders() const {
    if (!impl_) return {};
    std::lock_guard<std::mutex> lk(impl_->state_mu_);
    return impl_->excluded_folders_;
}

bool FileGuardController::AddExcludedFolder(const std::wstring& folder_path) {
    if (!impl_) return false;
    std::wstring canon = CanonicalizePath(folder_path);
    if (canon.empty() || IsRootLikePath(canon)) return false;

    std::wstring key = CanonicalPathKey(canon);
    if (key.empty()) return false;

    {
        std::lock_guard<std::mutex> lk(impl_->state_mu_);
        bool exists = false;
        for (const auto& ex : impl_->excluded_folders_) {
            if (CanonicalPathKey(ex) == key) {
                exists = true;
                break;
            }
        }
        if (!exists) {
            impl_->excluded_folders_.push_back(canon);
        }

        auto it = std::remove_if(impl_->findings_.begin(), impl_->findings_.end(), [&](const GuardFinding& f) {
            if (f.status != GuardItemStatus::OPEN) return false;
            return IsPathEqualOrInsideDirKey(CanonicalPathKey(f.file_path), key);
        });
        impl_->findings_.erase(it, impl_->findings_.end());
        impl_->SaveConfigLocked();
    }

    {
        std::lock_guard<std::mutex> qlk(impl_->live_q_mu_);
        for (auto it = impl_->pending_live_.begin(); it != impl_->pending_live_.end();) {
            if (IsPathEqualOrInsideDirKey(it->first, key)) {
                it = impl_->pending_live_.erase(it);
            } else {
                ++it;
            }
        }
    }

    impl_->NotifyUi(0);
    return true;
}

void FileGuardController::RemoveExcludedFolder(const std::wstring& folder_path) {
    if (!impl_) return;
    std::wstring key = CanonicalPathKey(folder_path);
    if (key.empty()) return;

    bool changed = false;
    {
        std::lock_guard<std::mutex> lk(impl_->state_mu_);
        auto it = std::remove_if(impl_->excluded_folders_.begin(), impl_->excluded_folders_.end(), [&](const std::wstring& ex) {
            return CanonicalPathKey(ex) == key;
        });
        if (it != impl_->excluded_folders_.end()) {
            impl_->excluded_folders_.erase(it, impl_->excluded_folders_.end());
            impl_->SaveConfigLocked();
            changed = true;
        }
    }
    if (changed) {
        impl_->NotifyUi(0);
    }
}

void FileGuardController::ClearExcludedFolders() {
    if (!impl_) return;
    bool changed = false;
    {
        std::lock_guard<std::mutex> lk(impl_->state_mu_);
        if (!impl_->excluded_folders_.empty()) {
            impl_->excluded_folders_.clear();
            impl_->SaveConfigLocked();
            changed = true;
        }
    }
    if (changed) {
        impl_->NotifyUi(0);
    }
}

bool FileGuardController::IsLiveWatchEnabled() const {
    if (!impl_) return false;
    std::lock_guard<std::mutex> lk(impl_->state_mu_);
    return impl_->live_watching_;
}

void FileGuardController::SetLiveWatchEnabled(bool enabled) {
    if (!impl_) return;
    {
        std::lock_guard<std::mutex> lk(impl_->state_mu_);
        impl_->live_watching_ = enabled;
        impl_->SaveConfigLocked();
    }
    impl_->SyncWatchers();
    impl_->NotifyUi(0);
}

void FileGuardController::StartScanAllRoots() {
    if (!impl_) return;
    std::vector<std::wstring> roots;
    {
        std::lock_guard<std::mutex> lk(impl_->state_mu_);
        roots = impl_->watched_roots_;
    }
    impl_->StartBatchScan(roots);
}

void FileGuardController::StartScanSingleFolder(const std::wstring& folder_path) {
    if (!impl_) return;
    std::wstring canon = CanonicalizePath(folder_path);
    if (canon.empty()) return;
    impl_->StartBatchScan({ canon });
}

void FileGuardController::StopScan() {
    if (impl_) impl_->StopScan();
}

GuardProgress FileGuardController::GetProgress() const {
    GuardProgress gp{};
    if (!impl_) return gp;
    std::lock_guard<std::mutex> lk(impl_->state_mu_);
    gp.scanning = impl_->scanning_.load();
    gp.live_watching = impl_->live_watching_;
    gp.files_checked = impl_->files_checked_;
    uint64_t flagged = 0;
    for (const auto& f : impl_->findings_) {
        if (f.status == GuardItemStatus::OPEN &&
            FileGuardController::MatchesFilterMode(f, impl_->filter_mode_)) {
            ++flagged;
        }
    }
    gp.files_flagged = flagged;
    gp.current_path = impl_->current_scan_path_;
    return gp;
}

std::vector<GuardFinding> FileGuardController::GetFindingsSnapshot() const {
    if (!impl_) return {};
    std::lock_guard<std::mutex> lk(impl_->state_mu_);
    return impl_->findings_;
}

bool FileGuardController::LoadFindingPageForEditor(
    uint64_t finding_uid,
    int page_index,
    std::vector<uint8_t>& out_bgra,
    int& out_w,
    int& out_h,
    std::vector<PS_Token>& out_tokens,
    std::vector<PS_Region>& out_regions,
    std::wstring& out_error
) {
    out_bgra.clear();
    out_w = 0;
    out_h = 0;
    out_tokens.clear();
    out_regions.clear();
    out_error.clear();
    if (!impl_) {
        out_error = L"Datei-W\u00E4chter nicht initialisiert.";
        return false;
    }

    std::wstring fpath;
    GuardFileKind kind = GuardFileKind::IMAGE;
    GuardItemStatus status = GuardItemStatus::OPEN;
    unsigned cat_mask = PS_CAT_ALL;
    InferenceEngine* eng = nullptr;
    {
        std::lock_guard<std::mutex> lk(impl_->state_mu_);
        eng = impl_->eng_;
        cat_mask = impl_->category_mask_;
        auto it = std::find_if(impl_->findings_.begin(), impl_->findings_.end(), [&](const GuardFinding& f) {
            return f.uid == finding_uid;
        });
        if (it == impl_->findings_.end()) {
            out_error = L"Treffer nicht gefunden.";
            return false;
        }
        fpath = it->file_path;
        kind = it->kind;
        status = it->status;
    }

    if (!eng) {
        out_error = L"Inferenz-Engine nicht verf\u00FCgbar.";
        return false;
    }
    if (status == GuardItemStatus::DELETED) {
        out_error = L"Datei wurde bereits gel\u00F6scht.";
        return false;
    }

    int target_page = std::max(0, page_index);
    bool got_page = false;
    bool stream_ok = StreamDocumentPages(
        fpath,
        kind,
        target_page,
        nullptr,
        [&](int /*p_idx*/, int /*tot*/, const std::wstring& /*lbl*/, std::vector<uint8_t>& bgra, int w, int h) -> bool {
            out_bgra = bgra;
            out_w = w;
            out_h = h;
            got_page = true;
            return false;
        },
        out_error
    );

    if (!stream_ok || !got_page || out_bgra.empty()) {
        InferenceEngine::SecureZeroAndVerify(out_bgra);
        out_bgra.clear();
        if (out_error.empty()) out_error = L"Seite konnte nicht geladen werden.";
        return false;
    }

    {
        std::lock_guard<std::mutex> elk(impl_->eng_mu_);
        out_tokens = eng->ExtractTokensFromBGRA(out_bgra, out_w, out_h);
        out_regions = eng->ClassifyTokens(out_tokens, &out_bgra, out_w, out_h);
    }
    InferenceEngine::ApplyCategoryPolicy(out_regions, cat_mask);
    return true;
}

bool FileGuardController::RedactAndReplaceFinding(
    uint64_t finding_uid,
    int edited_page_index,
    const std::vector<PS_Region>* edited_regions,
    bool delete_original_mail,
    std::wstring& out_result_path,
    std::wstring& out_error,
    bool force_copy,
    bool redact_review_regions,
    const std::vector<v3::AnnotationItem>* edited_annotations,
    const v3::CropRect* edited_crop
) {
    out_result_path.clear();
    out_error.clear();
    if (!impl_) {
        out_error = L"Datei-W\u00E4chter nicht initialisiert.";
        return false;
    }

    GuardFinding snap;
    unsigned cat_mask = PS_CAT_ALL;
    InferenceEngine* eng = nullptr;
    {
        std::lock_guard<std::mutex> lk(impl_->state_mu_);
        eng = impl_->eng_;
        cat_mask = impl_->category_mask_;
        auto it = std::find_if(impl_->findings_.begin(), impl_->findings_.end(), [&](const GuardFinding& f) {
            return f.uid == finding_uid;
        });
        if (it == impl_->findings_.end()) {
            out_error = L"Treffer nicht gefunden.";
            return false;
        }
        snap = *it;
    }

    if (!eng) {
        out_error = L"Inferenz-Engine nicht initialisiert.";
        return false;
    }

    uint64_t orig_size = 0;
    FILETIME ft_create{}, ft_access{}, ft_write{};
    if (!ReadFileMetaAndBytes(snap.file_path, false, orig_size, ft_create, ft_access, ft_write, nullptr)) {
        out_error = L"Originaldatei nicht mehr zugreifbar.";
        return false;
    }

    // The boxes come from the scan and only fit the file that was scanned: refuse anything that changed since.
    // The write guard keeps the file as it is from here until the result is written.
    FileWriteGuard write_guard;
    if (!write_guard.Open(snap.file_path)) {
        out_error = L"Die Datei wird gerade von einem anderen Programm bearbeitet. Bitte sp\u00E4ter erneut versuchen.";
        return false;
    }
    const bool has_scan_time = (snap.ft_write.dwLowDateTime != 0 || snap.ft_write.dwHighDateTime != 0);
    bool fp_ok = false;
    const uint64_t current_fp = QuickContentFingerprint(snap.file_path, fp_ok);
    const bool size_changed = (orig_size != snap.file_size);
    const bool time_changed = (has_scan_time && CompareFileTime(&ft_write, &snap.ft_write) != 0);
    const bool fp_changed = (snap.content_fp != 0 && (!fp_ok || current_fp != snap.content_fp));
    if (size_changed || time_changed || fp_changed) {
        if (!size_changed && !fp_changed && snap.content_fp != 0 && fp_ok && time_changed) {
            out_error = L"Der Zeitstempel der Datei wurde seit der Pr\u00FCfung ge\u00E4ndert (Inhalt unver\u00E4ndert). "
                         L"Bitte den Ordner neu pr\u00FCfen.";
        } else {
            out_error = L"Die Datei wurde seit der Pr\u00FCfung ge\u00E4ndert. Bitte den Ordner neu pr\u00FCfen, "
                         L"damit die Schw\u00E4rzungen zur aktuellen Fassung passen.";
        }
        return false;
    }

    // A copy is the default; the original itself is only replaced when the user switched that on.
    const bool is_mail = (snap.kind == GuardFileKind::MSG || snap.kind == GuardFileKind::EML);
    // A file with several pictures goes out as a PDF with a page for each, the way a mail does:
    // never in place of the original.
    const bool multi_frame = (snap.kind == GuardFileKind::IMAGE && snap.total_pages > 1);
    GuardReplaceMode replace_mode = GuardReplaceMode::COPY_BESIDE;
    {
        std::lock_guard<std::mutex> lk(impl_->state_mu_);
        replace_mode = impl_->replace_mode_;
    }
    // Pages and attachments the scan never saw must not be destroyed with their original: such a file is refused in
    // replace mode (the caller then asks for a copy) and such a mail is never deleted after the export.
    const bool truncated = snap.pages_not_checked > 0 || !snap.export_complete;
    const std::wstring truncated_hint =
        L"Nicht gepr\u00FCft: " + std::to_wstring(snap.pages_not_checked) + L" Seite(n) / Anh\u00E4nge.";
    const bool asks_in_place = !force_copy && !is_mail && replace_mode == GuardReplaceMode::REPLACE_ORIGINAL;
    if (asks_in_place && multi_frame) {
        out_error = ui::Str(ui::UiKey::GuardMultiFrameNotReplaced);
        return false;
    }
    const bool wants_in_place = asks_in_place && !multi_frame;
    if (wants_in_place && truncated) {
        out_error = truncated_hint +
                    L" Das Original wird deshalb nicht ersetzt. Bitte stattdessen eine geschw\u00E4rzte Kopie erstellen.";
        return false;
    }
    if (is_mail && delete_original_mail && truncated) {
        out_error = truncated_hint +
                    L" Das Original wird deshalb nicht gel\u00F6scht. Bitte zun\u00E4chst nur die geschw\u00E4rzte PDF-Kopie erstellen.";
        return false;
    }
    const bool in_place = wants_in_place;
    const std::wstring parent_dir = ParentDirOfPath(snap.file_path);
    const std::wstring stem = StemFromPath(snap.file_path);

    auto resolve_page_regions = [&](int p_idx, const std::vector<uint8_t>& bgra, int w, int h) -> std::vector<PS_Region> {
        // Nobody decided the yellow boxes on this page: in a file that goes out they are redacted
        // rather than left readable. The rule has to hold for every page, not only for the ones
        // that are classified right now - the cached pages of the scan carry the same yellow boxes.
        auto finalize = [&](std::vector<PS_Region> regs) -> std::vector<PS_Region> {
            if (redact_review_regions) {
                v2::PromoteOpenDoubtsToRedact(regs);
            }
            return regs;
        };
        if (edited_regions && p_idx == edited_page_index) {
            // The page the user decided on in the editor keeps their decision.
            return *edited_regions;
        }
        if (p_idx >= 0 && static_cast<size_t>(p_idx) < snap.pages.size()) {
            const auto& cached = snap.pages[static_cast<size_t>(p_idx)];
            if (cached.width == w && cached.height == h) {
                return finalize(cached.regions);
            }
        }
        std::vector<PS_Token> toks;
        std::vector<PS_Region> regs;
        {
            std::lock_guard<std::mutex> elk(impl_->eng_mu_);
            toks = eng->ExtractTokensFromBGRA(bgra, w, h);
            regs = eng->ClassifyTokens(toks, &bgra, w, h);
        }
        for (auto& tk : toks) SecureZeroString(tk.text);
        InferenceEngine::ApplyCategoryPolicy(regs, cat_mask);
        for (auto& r : regs) SecureZeroString(r.text);
        return finalize(regs);
    };

    if (snap.kind == GuardFileKind::IMAGE && !multi_frame) {
        std::wstring out_ext = FileExtensionLower(snap.file_path);
        if (out_ext == L".webp") out_ext = L".png"; // there is no WebP encoder, so the copy is written as PNG
        std::wstring target_path = in_place ? snap.file_path : FindFreeRedactedCopyPath(parent_dir, stem, out_ext);
        std::wstring tmp_path = target_path + L".ps_guard_tmp";
        impl_->SuppressPathForMillis(tmp_path, 8000);
        impl_->SuppressPathForMillis(target_path, 8000);
        impl_->SuppressPathForMillis(snap.file_path, 8000);

        bool saved_ok = false;
        DWORD save_err = 0;

        bool stream_ok = StreamDocumentPages(
            snap.file_path,
            GuardFileKind::IMAGE,
            0,
            nullptr,
            [&](int /*p_idx*/, int /*tot*/, const std::wstring& /*lbl*/, std::vector<uint8_t>& bgra, int w, int h) -> bool {
                auto regs = resolve_page_regions(0, bgra, w, h);
                const std::vector<v3::AnnotationItem> empty_anns;
                const v3::CropRect empty_crop{};
                const bool use_studio = (edited_regions && edited_page_index == 0);
                std::vector<uint8_t> exported;
                int out_w = w, out_h = h;
                if (use_studio && v3::RenderFinalStudioExport(
                        bgra, w, h, regs,
                        edited_annotations ? *edited_annotations : empty_anns,
                        edited_crop ? *edited_crop : empty_crop,
                        exported, out_w, out_h)) {
                    saved_ok = SaveBGRAToImageFile(exported, out_w, out_h, out_ext, tmp_path, &save_err);
                    InferenceEngine::SecureZeroAndVerify(exported);
                } else {
                    PaintBlackRedactionsInPlace(bgra, w, h, regs);
                    saved_ok = SaveBGRAToImageFile(bgra, w, h, out_ext, tmp_path, &save_err);
                }
                InferenceEngine::SecureZeroAndVerify(bgra);
                return false;
            },
            out_error
        );

        if (!stream_ok || !saved_ok) {
            DeleteFileW(ToExtendedPath(tmp_path).c_str());
            if (out_error.empty()) {
                out_error = L"Geschw\u00E4rztes Bild konnte nicht gespeichert werden";
                if (save_err != 0) {
                    out_error += L" (Fehlercode " + std::to_wstring(save_err) + L")";
                }
                out_error += L": " + tmp_path;
            }
            return false;
        }

        if (in_place) {
            write_guard.Close();
            if (!AtomicReplaceFileWithTimestamps(tmp_path, snap.file_path, ft_create, ft_access, ft_write, out_error)) {
                return false;
            }
        } else if (!PublishRedactedCopy(tmp_path, target_path, ft_create, ft_access, ft_write, out_error)) {
            return false;
        }
        out_result_path = target_path;
    } else {
        // PDF, MSG, EML, or an image with several pictures -> Flattened Image-PDF 1.4 (0 copyable text layer underneath!)
        std::wstring target_pdf = in_place ? snap.file_path : FindFreeRedactedCopyPath(parent_dir, stem, L".pdf");
        std::wstring tmp_pdf = target_pdf + L".ps_guard_tmp";

        impl_->SuppressPathForMillis(tmp_pdf, 8000);
        impl_->SuppressPathForMillis(target_pdf, 8000);
        impl_->SuppressPathForMillis(snap.file_path, 8000);

        std::vector<FlattenedPdfPageInput> pdf_pages;
        bool encode_failed = false;
        const double target_dpi = (snap.kind == GuardFileKind::PDF) ? 180.0 : 150.0;

        bool stream_ok = StreamDocumentPages(
            snap.file_path,
            snap.kind,
            -1,
            nullptr,
            [&](int p_idx, int /*tot*/, const std::wstring& /*lbl*/, std::vector<uint8_t>& bgra, int w, int h) -> bool {
                auto regs = resolve_page_regions(p_idx, bgra, w, h);
                const std::vector<v3::AnnotationItem> empty_anns;
                const v3::CropRect empty_crop{};
                const bool use_studio = (edited_regions && p_idx == edited_page_index);
                std::vector<uint8_t> exported;
                int out_w = w, out_h = h;
                bool jpg_ok = false;
                FlattenedPdfPageInput pg;
                pg.dpi = target_dpi;
                if (use_studio && v3::RenderFinalStudioExport(
                        bgra, w, h, regs,
                        edited_annotations ? *edited_annotations : empty_anns,
                        edited_crop ? *edited_crop : empty_crop,
                        exported, out_w, out_h)) {
                    pg.width = out_w;
                    pg.height = out_h;
                    jpg_ok = EncodeBGRAToJpegMemory(exported, out_w, out_h, 95, pg.jpeg_bytes);
                    InferenceEngine::SecureZeroAndVerify(exported);
                } else {
                    PaintBlackRedactionsInPlace(bgra, w, h, regs);
                    pg.width = w;
                    pg.height = h;
                    jpg_ok = EncodeBGRAToJpegMemory(bgra, w, h, 95, pg.jpeg_bytes);
                }
                InferenceEngine::SecureZeroAndVerify(bgra);
                if (!jpg_ok) {
                    encode_failed = true;
                    return false;
                }
                pdf_pages.push_back(std::move(pg));
                return true;
            },
            out_error
        );

        if (!stream_ok || encode_failed || pdf_pages.empty()) {
            if (out_error.empty()) out_error = L"PDF-Seiten konnten nicht geschw\u00E4rzt gerendert werden.";
            return false;
        }

        if (!WriteFlattenedJpegPdf14ToFile(pdf_pages, tmp_pdf)) {
            DeleteFileW(ToExtendedPath(tmp_pdf).c_str());
            out_error = L"Flattened PDF-1.4 konnte nicht geschrieben werden: " + tmp_pdf;
            return false;
        }

        if (in_place) {
            write_guard.Close();
            if (!AtomicReplaceFileWithTimestamps(tmp_pdf, target_pdf, ft_create, ft_access, ft_write, out_error)) {
                return false;
            }
        } else if (!PublishRedactedCopy(tmp_pdf, target_pdf, ft_create, ft_access, ft_write, out_error)) {
            return false;
        }

        // The original mail is only deleted after an export that carries all of it (refused above otherwise)
        if (is_mail && delete_original_mail) {
            write_guard.Close();
            const std::wstring src_ext = ToExtendedPath(snap.file_path);
            DWORD attrs = GetFileAttributesW(src_ext.c_str());
            if (attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_READONLY)) {
                SetFileAttributesW(src_ext.c_str(), attrs & ~FILE_ATTRIBUTE_READONLY);
            }
            if (!DeleteFileW(src_ext.c_str())) {
                out_error = L"_geschwaerzt.pdf erstellt, aber Original-Mail konnte nicht gel\u00F6scht werden.";
                return false;
            }
        }
        out_result_path = target_pdf;
    }

    {
        std::lock_guard<std::mutex> lk(impl_->state_mu_);
        auto it = std::find_if(impl_->findings_.begin(), impl_->findings_.end(), [&](const GuardFinding& f) {
            return f.uid == finding_uid;
        });
        if (it != impl_->findings_.end()) {
            // With the original still on disk the finding stays: it can be deleted or ignored on purpose
            const bool original_gone = in_place || delete_original_mail;
            it->status = original_gone ? GuardItemStatus::REDACTED_REPLACED : GuardItemStatus::COPY_CREATED;
            if (original_gone) {
                it->total_redact = 0;
                it->total_review = 0;
                it->pages.clear();
            }
            it->result_path = out_result_path;
        }
    }
    impl_->NotifyUi(0);
    return true;
}

bool FileGuardController::DeleteFinding(uint64_t finding_uid, bool secure_zero_wipe, std::wstring& out_error) {
    out_error.clear();
    if (!impl_) {
        out_error = L"Datei-W\u00E4chter nicht initialisiert.";
        return false;
    }

    std::wstring fpath;
    {
        std::lock_guard<std::mutex> lk(impl_->state_mu_);
        auto it = std::find_if(impl_->findings_.begin(), impl_->findings_.end(), [&](const GuardFinding& f) {
            return f.uid == finding_uid;
        });
        if (it == impl_->findings_.end()) {
            out_error = L"Treffer nicht gefunden.";
            return false;
        }
        fpath = CanonicalizePath(it->file_path);
    }

    impl_->SuppressPathForMillis(fpath, 8000);

    const std::wstring fpath_ext = ToExtendedPath(fpath);
    DWORD attrs = GetFileAttributesW(fpath_ext.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES) {
        // Already gone on disk
        {
            std::lock_guard<std::mutex> lk(impl_->state_mu_);
            auto it = std::find_if(impl_->findings_.begin(), impl_->findings_.end(), [&](const GuardFinding& f) {
                return f.uid == finding_uid;
            });
            if (it != impl_->findings_.end()) {
                it->status = GuardItemStatus::DELETED;
                it->total_redact = 0;
                it->total_review = 0;
                it->pages.clear();
            }
        }
        impl_->NotifyUi(0);
        return true;
    }

    if (attrs & FILE_ATTRIBUTE_READONLY) {
        SetFileAttributesW(fpath_ext.c_str(), attrs & ~FILE_ATTRIBUTE_READONLY);
    }

    if (!secure_zero_wipe) {
        std::vector<wchar_t> dbl_null(fpath.begin(), fpath.end());
        dbl_null.push_back(L'\0');
        dbl_null.push_back(L'\0');

        SHFILEOPSTRUCTW op{};
        op.wFunc = FO_DELETE;
        op.pFrom = dbl_null.data();
        op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;

        int rc = SHFileOperationW(&op);
        if (rc != 0 || op.fAnyOperationsAborted || GetFileAttributesW(fpath_ext.c_str()) != INVALID_FILE_ATTRIBUTES) {
            out_error = L"Verschieben in den Papierkorb fehlgeschlagen (Code " + std::to_wstring(rc) + L").";
            return false;
        }
    } else {
        HANDLE h = CreateFileW(
            fpath_ext.c_str(),
            GENERIC_READ | GENERIC_WRITE,
            0,
            nullptr,
            OPEN_EXISTING,
            FILE_FLAG_WRITE_THROUGH | FILE_ATTRIBUTE_NORMAL,
            nullptr
        );
        if (h == INVALID_HANDLE_VALUE) {
            h = CreateFileW(
                fpath_ext.c_str(),
                GENERIC_READ | GENERIC_WRITE,
                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                nullptr,
                OPEN_EXISTING,
                FILE_FLAG_WRITE_THROUGH | FILE_ATTRIBUTE_NORMAL,
                nullptr
            );
        }
        if (h == INVALID_HANDLE_VALUE) {
            out_error = L"Datei konnte zum sicheren \u00DCberschreiben nicht ge\u00F6ffnet werden.";
            return false;
        }

        LARGE_INTEGER fsz{};
        bool wipe_ok = true;
        if (GetFileSizeEx(h, &fsz) && fsz.QuadPart > 0) {
            LARGE_INTEGER zero_pos{};
            SetFilePointerEx(h, zero_pos, nullptr, FILE_BEGIN);
            std::vector<uint8_t> zeros(65536, 0x00);
            uint64_t rem = static_cast<uint64_t>(fsz.QuadPart);
            while (rem > 0) {
                DWORD chunk = static_cast<DWORD>(std::min<uint64_t>(rem, zeros.size()));
                DWORD written = 0;
                if (!WriteFile(h, zeros.data(), chunk, &written, nullptr) || written != chunk) {
                    wipe_ok = false;
                    break;
                }
                rem -= written;
            }
            FlushFileBuffers(h);
        }
        CloseHandle(h);

        if (!wipe_ok) {
            out_error = L"Dateiinhalt konnte nicht vollst\u00E4ndig mit 0x00 \u00FCberschrieben werden.";
            return false;
        }
        if (!DeleteFileW(fpath_ext.c_str())) {
            out_error = L"Datei wurde mit 0x00 \u00FCberschrieben, konnte aber nicht entfernt werden.";
            return false;
        }
    }

    {
        std::lock_guard<std::mutex> lk(impl_->state_mu_);
        auto it = std::find_if(impl_->findings_.begin(), impl_->findings_.end(), [&](const GuardFinding& f) {
            return f.uid == finding_uid;
        });
        if (it != impl_->findings_.end()) {
            it->status = GuardItemStatus::DELETED;
            it->total_redact = 0;
            it->total_review = 0;
            it->pages.clear();
        }
    }
    impl_->NotifyUi(0);
    return true;
}

void FileGuardController::IgnoreFinding(uint64_t finding_uid) {
    if (!impl_) return;
    {
        std::lock_guard<std::mutex> lk(impl_->state_mu_);
        auto it = std::find_if(impl_->findings_.begin(), impl_->findings_.end(), [&](const GuardFinding& f) {
            return f.uid == finding_uid;
        });
        if (it == impl_->findings_.end()) return;

        uint64_t fsz = it->file_size;
        FILETIME ftc{}, fta{}, ftw = it->ft_write;
        ReadFileMetaAndBytes(it->file_path, false, fsz, ftc, fta, ftw, nullptr);
        std::string h = ComputeIgnoreMetadataHash(it->file_path, fsz, ftw);
        if (!h.empty()) {
            impl_->ignored_hashes_.insert(h);
        }
        it->status = GuardItemStatus::IGNORED;
        it->pages.clear();
        impl_->SaveConfigLocked();
    }
    impl_->NotifyUi(0);
}

void FileGuardController::IgnoreFindingsMatchingFilter(GuardFilterMode mode) {
    if (!impl_) return;
    GuardFilterMode clean = SanitizeFilterModeInt(static_cast<int>(mode));
    bool changed = false;
    {
        std::lock_guard<std::mutex> lk(impl_->state_mu_);
        for (auto& f : impl_->findings_) {
            if (f.status != GuardItemStatus::OPEN) continue;
            if (!FileGuardController::MatchesFilterMode(f, clean)) continue;

            uint64_t fsz = f.file_size;
            FILETIME ftw = f.ft_write;
            if (fsz == 0 || (ftw.dwLowDateTime == 0 && ftw.dwHighDateTime == 0)) {
                FILETIME ftc{}, fta{};
                ReadFileMetaAndBytes(f.file_path, false, fsz, ftc, fta, ftw, nullptr);
            }
            std::string h = ComputeIgnoreMetadataHash(f.file_path, fsz, ftw);
            if (!h.empty()) {
                impl_->ignored_hashes_.insert(h);
            }
            f.status = GuardItemStatus::IGNORED;
            f.pages.clear();
            changed = true;
        }
        if (changed) {
            impl_->SaveConfigLocked();
        }
    }
    impl_->NotifyUi(0);
}

void FileGuardController::ClearResolvedFindings() {
    if (!impl_) return;
    {
        std::lock_guard<std::mutex> lk(impl_->state_mu_);
        auto it = std::remove_if(impl_->findings_.begin(), impl_->findings_.end(), [](const GuardFinding& f) {
            return f.status != GuardItemStatus::OPEN;
        });
        impl_->findings_.erase(it, impl_->findings_.end());
    }
    impl_->NotifyUi(0);
}

// ============================================================================
// End-to-End Offline Self-Test: RunFileGuardSelfTest()
// ============================================================================
namespace {

void RemoveDirectoryRecursiveBestEffort(const std::wstring& dir) {
    if (dir.empty()) return;
    std::wstring pattern = ToExtendedPath(JoinWinPath(dir, L"*"));
    WIN32_FIND_DATAW ffd{};
    HANDLE hFind = FindFirstFileW(pattern.c_str(), &ffd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            std::wstring name(ffd.cFileName);
            if (name == L"." || name == L"..") continue;
            std::wstring full = JoinWinPath(dir, name);
            std::wstring full_ext = ToExtendedPath(full);
            if (ffd.dwFileAttributes & FILE_ATTRIBUTE_READONLY) {
                SetFileAttributesW(full_ext.c_str(), ffd.dwFileAttributes & ~FILE_ATTRIBUTE_READONLY);
            }
            if (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (!(ffd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                    RemoveDirectoryRecursiveBestEffort(full);
                } else {
                    RemoveDirectoryW(full_ext.c_str());
                }
            } else {
                DeleteFileW(full_ext.c_str());
            }
        } while (FindNextFileW(hFind, &ffd));
        FindClose(hFind);
    }
    RemoveDirectoryW(ToExtendedPath(dir).c_str());
}

bool CreateSyntheticPiiPng(const std::wstring& path, const std::wstring& person_line) {
    EnsureGdiplusStarted();
    const int w = 960;
    const int h = 380;
    std::vector<uint8_t> bgra(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u, 255);
    {
        Gdiplus::Bitmap bmp(w, h, w * 4, PixelFormat32bppARGB, bgra.data());
        Gdiplus::Graphics g(&bmp);
        g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
        g.Clear(Gdiplus::Color(255, 255, 255, 255));

        Gdiplus::FontFamily fam_segoe(L"Segoe UI");
        const Gdiplus::FontFamily* fam = fam_segoe.IsAvailable() ? &fam_segoe : Gdiplus::FontFamily::GenericSansSerif();
        Gdiplus::Font f_title(fam, 20.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font f_body(fam, 20.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::SolidBrush black(Gdiplus::Color(255, 0, 0, 0));

        g.DrawString(L"Synthetischer Testbeleg (Keine Echtdaten)", -1, &f_title, Gdiplus::PointF(48.0f, 44.0f), &black);
        g.DrawString(person_line.c_str(), -1, &f_body, Gdiplus::PointF(48.0f, 108.0f), &black);
        g.DrawString(L"IBAN: DE89370400440532013000", -1, &f_body, Gdiplus::PointF(48.0f, 158.0f), &black);
        g.DrawString(L"E-Mail: markus.weber@beispiel-firma.de", -1, &f_body, Gdiplus::PointF(48.0f, 208.0f), &black);
        g.Flush(Gdiplus::FlushIntentionSync);
    }
    bool ok = SaveBGRAToImageFile(bgra, w, h, L".png", path);
    InferenceEngine::SecureZeroAndVerify(bgra);
    return ok;
}

bool CreateSyntheticEmlFile(const std::wstring& path, bool with_zip_attachment = false) {
    const std::string headers =
        "From: Markus Weber <markus.weber@beispiel-firma.de>\r\n"
        "To: buchhaltung@beispiel-firma.de\r\n"
        "Subject: Synthetische Zahlungsfreigabe\r\n"
        "MIME-Version: 1.0\r\n";
    const std::string body =
        "Guten Tag,\r\n\r\n"
        "Kontakt: Markus Weber\r\n"
        "IBAN: DE89370400440532013000\r\n"
        "E-Mail: markus.weber@beispiel-firma.de\r\n";
    // with_zip_attachment: multipart mail whose ZIP attachment a redacted PDF cannot carry over
    const std::string eml = with_zip_attachment
        ? headers +
              "Content-Type: multipart/mixed; boundary=\"ps-guard-boundary\"\r\n"
              "\r\n"
              "--ps-guard-boundary\r\n"
              "Content-Type: text/plain; charset=\"utf-8\"\r\n"
              "Content-Transfer-Encoding: quoted-printable\r\n"
              "\r\n" +
              body +
              "--ps-guard-boundary\r\n"
              "Content-Type: application/zip; name=\"Anlagen.zip\"\r\n"
              "Content-Disposition: attachment; filename=\"Anlagen.zip\"\r\n"
              "Content-Transfer-Encoding: base64\r\n"
              "\r\n"
              "UEsDBBQAAgAAAAAAAAAAAAAAAAAAAAAAAA==\r\n"
              "--ps-guard-boundary--\r\n"
        : headers +
              "Content-Type: text/plain; charset=\"utf-8\"\r\n"
              "Content-Transfer-Encoding: quoted-printable\r\n"
              "\r\n" +
              body;

    std::ofstream ofs(ToExtendedPath(path), std::ios::binary | std::ios::trunc);
    if (!ofs) return false;
    ofs.write(eml.data(), static_cast<std::streamsize>(eml.size()));
    ofs.flush();
    return ofs.good();
}

bool WriteOleUnicodeProp(IStorage* pStg, const wchar_t* stm_name, const std::wstring& val) {
    IStream* pStm = nullptr;
    HRESULT hr = pStg->CreateStream(
        stm_name,
        STGM_CREATE | STGM_READWRITE | STGM_SHARE_EXCLUSIVE,
        0,
        0,
        &pStm
    );
    if (FAILED(hr) || !pStm) return false;
    ULONG bytes = static_cast<ULONG>((val.size() + 1) * sizeof(wchar_t));
    ULONG written = 0;
    hr = pStm->Write(val.c_str(), bytes, &written);
    pStm->Commit(STGC_DEFAULT);
    pStm->Release();
    return SUCCEEDED(hr) && written == bytes;
}

bool CreateSyntheticMsgFile(const std::wstring& path) {
    ScopedComInit com;
    const std::wstring out_ext = ToExtendedPath(path);
    IStorage* pStg = nullptr;
    ILockBytes* mem_lock = nullptr;
    HRESULT hr = StgCreateDocfile(
        out_ext.c_str(),
        STGM_CREATE | STGM_READWRITE | STGM_SHARE_EXCLUSIVE,
        0,
        &pStg
    );
    if (FAILED(hr) || !pStg) {
        if (SUCCEEDED(CreateILockBytesOnHGlobal(nullptr, TRUE, &mem_lock)) && mem_lock) {
            hr = StgCreateDocfileOnILockBytes(
                mem_lock,
                STGM_CREATE | STGM_READWRITE | STGM_SHARE_EXCLUSIVE,
                0,
                &pStg
            );
        }
    }
    if (FAILED(hr) || !pStg) {
        if (mem_lock) mem_lock->Release();
        return false;
    }

    bool ok =
        WriteOleUnicodeProp(pStg, L"__substg1.0_0037001F", L"Synthetische Buchungsnotiz") &&
        WriteOleUnicodeProp(pStg, L"__substg1.0_0C1F001F", L"markus.weber@beispiel-firma.de") &&
        WriteOleUnicodeProp(
            pStg,
            L"__substg1.0_1000001F",
            L"Kontakt: Markus Weber\r\nIBAN: DE89370400440532013000\r\nE-Mail: markus.weber@beispiel-firma.de\r\n"
        );
    pStg->Commit(STGC_DEFAULT);
    pStg->Release();
    if (mem_lock) {
        if (ok) {
            mem_lock->Flush();
            HGLOBAL hg = nullptr;
            if (SUCCEEDED(GetHGlobalFromILockBytes(mem_lock, &hg)) && hg) {
                const SIZE_T sz = GlobalSize(hg);
                const void* data = GlobalLock(hg);
                if (data && sz > 0) {
                    HANDLE fh = CreateFileW(
                        out_ext.c_str(),
                        GENERIC_WRITE,
                        0,
                        nullptr,
                        CREATE_ALWAYS,
                        FILE_ATTRIBUTE_NORMAL,
                        nullptr
                    );
                    if (fh == INVALID_HANDLE_VALUE) {
                        ok = false;
                    } else {
                        DWORD written = 0;
                        ok = (WriteFile(fh, data, static_cast<DWORD>(sz), &written, nullptr) != FALSE) &&
                             (written == static_cast<DWORD>(sz));
                        if (ok) FlushFileBuffers(fh);
                        CloseHandle(fh);
                    }
                    GlobalUnlock(hg);
                } else {
                    if (data) GlobalUnlock(hg);
                    ok = false;
                }
            } else {
                ok = false;
            }
        }
        mem_lock->Release();
    }
    return ok;
}

bool WaitScanFinished(FileGuardController& ctrl, int timeout_ms = 60000) {
    auto t0 = std::chrono::steady_clock::now();
    while (ctrl.GetProgress().scanning) {
        auto el = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        if (el > timeout_ms) return false;
        Sleep(25);
    }
    return true;
}

void RenderSyntheticTextLinesBGRA(
    int w,
    int h,
    const std::vector<std::tuple<float, float, std::wstring>>& lines,
    std::vector<uint8_t>& out_bgra
) {
    EnsureGdiplusStarted();
    out_bgra.assign(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u, 255);
    {
        Gdiplus::Bitmap bmp(w, h, w * 4, PixelFormat32bppARGB, out_bgra.data());
        Gdiplus::Graphics g(&bmp);
        g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
        g.Clear(Gdiplus::Color(255, 255, 255, 255));

        Gdiplus::FontFamily fam_segoe(L"Segoe UI");
        const Gdiplus::FontFamily* fam = fam_segoe.IsAvailable() ? &fam_segoe : Gdiplus::FontFamily::GenericSansSerif();
        Gdiplus::Font f_body(fam, 22.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::SolidBrush black(Gdiplus::Color(255, 0, 0, 0));

        for (const auto& item : lines) {
            g.DrawString(
                std::get<2>(item).c_str(),
                -1,
                &f_body,
                Gdiplus::PointF(std::get<0>(item), std::get<1>(item)),
                &black
            );
        }
        g.Flush(Gdiplus::FlushIntentionSync);
    }

    // Add subtle bottom-margin micro-gradient so PNG size always exceeds kMinGuardImageBytes (2 KB)
    // even for minimal single-phrase test canvases, without creating any OCR text edges.
    const int strip_y0 = std::max(0, h - 24);
    for (int y = strip_y0; y < h; ++y) {
        uint8_t* row = out_bgra.data() + static_cast<size_t>(y) * static_cast<size_t>(w) * 4u;
        for (int x = 0; x < w; ++x) {
            uint32_t hval = (static_cast<uint32_t>(x) * 2654435761u) ^ (static_cast<uint32_t>(y) * 2246822519u);
            row[x * 4 + 0] = static_cast<uint8_t>(242u + (hval & 0x0Bu));
            row[x * 4 + 1] = static_cast<uint8_t>(242u + ((hval >> 4) & 0x0Bu));
            row[x * 4 + 2] = static_cast<uint8_t>(242u + ((hval >> 8) & 0x0Bu));
            row[x * 4 + 3] = 255u;
        }
    }
}

bool CreateCustomLinesPng(
    const std::wstring& path,
    int w,
    int h,
    const std::vector<std::tuple<float, float, std::wstring>>& lines
) {
    std::vector<uint8_t> bgra;
    RenderSyntheticTextLinesBGRA(w, h, lines, bgra);
    bool ok = SaveBGRAToImageFile(bgra, w, h, L".png", path);
    InferenceEngine::SecureZeroAndVerify(bgra);
    return ok;
}

bool CreateTwoPageContextPdf(const std::wstring& path) {
    std::vector<FlattenedPdfPageInput> pages;
    {
        std::vector<uint8_t> p1_bgra;
        RenderSyntheticTextLinesBGRA(960, 480, { { 56.0f, 72.0f, L"Markus Weber" } }, p1_bgra);
        FlattenedPdfPageInput p1;
        p1.width = 960;
        p1.height = 480;
        p1.dpi = 150.0;
        bool ok1 = EncodeBGRAToJpegMemory(p1_bgra, 960, 480, 95, p1.jpeg_bytes);
        InferenceEngine::SecureZeroAndVerify(p1_bgra);
        if (!ok1) return false;
        pages.push_back(std::move(p1));
    }
    {
        std::vector<uint8_t> p2_bgra;
        RenderSyntheticTextLinesBGRA(
            960,
            480,
            {
                { 56.0f, 260.0f, L"DE89370400440532013000" },
                { 56.0f, 320.0f, L"markus.weber@beispiel-firma.de" }
            },
            p2_bgra
        );
        FlattenedPdfPageInput p2;
        p2.width = 960;
        p2.height = 480;
        p2.dpi = 150.0;
        bool ok2 = EncodeBGRAToJpegMemory(p2_bgra, 960, 480, 95, p2.jpeg_bytes);
        InferenceEngine::SecureZeroAndVerify(p2_bgra);
        if (!ok2) return false;
        pages.push_back(std::move(p2));
    }
    return WriteFlattenedJpegPdf14ToFile(pages, path);
}

// PDF with a name on every page, for the page-limit checks
bool CreateManyPagePdf(const std::wstring& path, int page_count) {
    std::vector<FlattenedPdfPageInput> pages;
    for (int p = 0; p < page_count; ++p) {
        std::vector<uint8_t> bgra;
        RenderSyntheticTextLinesBGRA(640, 320, { { 56.0f, 72.0f, L"Markus Weber" } }, bgra);
        FlattenedPdfPageInput pg;
        pg.width = 640;
        pg.height = 320;
        pg.dpi = 150.0;
        bool ok = EncodeBGRAToJpegMemory(bgra, 640, 320, 95, pg.jpeg_bytes);
        InferenceEngine::SecureZeroAndVerify(bgra);
        if (!ok) return false;
        pages.push_back(std::move(pg));
    }
    return WriteFlattenedJpegPdf14ToFile(pages, path);
}

// Base64 for a mail fixture, in lines of 76 characters the way MIME writes it.
std::string Base64Lines(const std::vector<uint8_t>& bytes) {
    static const char* const kAlphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < bytes.size(); i += 3) {
        const uint32_t a = bytes[i];
        const uint32_t b = (i + 1 < bytes.size()) ? bytes[i + 1] : 0;
        const uint32_t c = (i + 2 < bytes.size()) ? bytes[i + 2] : 0;
        const uint32_t triple = (a << 16) | (b << 8) | c;
        out += kAlphabet[(triple >> 18) & 63u];
        out += kAlphabet[(triple >> 12) & 63u];
        out += (i + 1 < bytes.size()) ? kAlphabet[(triple >> 6) & 63u] : '=';
        out += (i + 2 < bytes.size()) ? kAlphabet[triple & 63u] : '=';
        if (out.size() % 78 == 76) out += "\r\n";
    }
    return out;
}

// A mail whose only finding is on the second picture of its TIFF attachment: the text
// of the mail carries nothing.
bool CreateEmlWithTwoPageTiff(
    const std::wstring& path,
    const std::vector<uint8_t>& first_page,
    const std::vector<uint8_t>& second_page
) {
    const std::wstring tif = path + L".tiff";
    if (!privateshot::imgio::WriteTwoPageTiffForTest(first_page.data(), second_page.data(), 960, 480, tif)) return false;
    std::vector<uint8_t> tif_bytes;
    FILETIME ftc{}, fta{}, ftw{};
    uint64_t sz = 0;
    const bool read = ReadFileMetaAndBytes(tif, true, sz, ftc, fta, ftw, &tif_bytes);
    DeleteFileW(ToExtendedPath(tif).c_str());
    if (!read) return false;
    const std::string eml =
        "From: Buchhaltung\r\n"
        "To: Archiv\r\n"
        "Subject: Beleg mit zwei Seiten\r\n"
        "MIME-Version: 1.0\r\n"
        "Content-Type: multipart/mixed; boundary=\"ps-guard-boundary\"\r\n"
        "\r\n"
        "--ps-guard-boundary\r\n"
        "Content-Type: text/plain; charset=\"utf-8\"\r\n"
        "Content-Transfer-Encoding: quoted-printable\r\n"
        "\r\n"
        "Guten Tag,\r\n\r\nAnbei der Beleg.\r\n"
        "--ps-guard-boundary\r\n"
        "Content-Type: image/tiff; name=\"scan.tif\"\r\n"
        "Content-Disposition: attachment; filename=\"scan.tif\"\r\n"
        "Content-Transfer-Encoding: base64\r\n"
        "\r\n" +
        Base64Lines(tif_bytes) + "\r\n"
        "--ps-guard-boundary--\r\n";
    InferenceEngine::SecureZeroAndVerify(tif_bytes);
    std::ofstream ofs(ToExtendedPath(path), std::ios::binary | std::ios::trunc);
    if (!ofs) return false;
    ofs.write(eml.data(), static_cast<std::streamsize>(eml.size()));
    ofs.flush();
    return ofs.good();
}

} // namespace

int RunFileGuardSelfTest() {
    ScopedComInit com;
    EnsureGdiplusStarted();

    wchar_t prev_heur[MAX_PATH * 2] = {0};
    DWORD prev_heur_len = GetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", prev_heur, MAX_PATH * 2);

    DWORD tmp_needed = GetTempPathW(0, nullptr);
    if (tmp_needed == 0) {
        std::cerr << "[FAIL] GetTempPathW failed.\n";
        return 1;
    }
    std::wstring tmp_base_buf(static_cast<size_t>(tmp_needed) + 1, L'\0');
    DWORD tmp_len = GetTempPathW(tmp_needed + 1, tmp_base_buf.data());
    if (tmp_len == 0 || tmp_len > tmp_needed) {
        std::cerr << "[FAIL] GetTempPathW failed.\n";
        return 1;
    }
    tmp_base_buf.resize(static_cast<size_t>(tmp_len));
    std::wstring tmp_base = CanonicalizePath(tmp_base_buf);
    if (tmp_base.empty()) {
        std::cerr << "[FAIL] Could not normalize %TEMP%.\n";
        return 1;
    }

    std::wstring root_tmp = JoinWinPath(
        tmp_base,
        L"ps_guard_selftest_" + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(GetTickCount64())
    );
    std::wstring cfg_dir = JoinWinPath(root_tmp, L"cfg");
    std::wstring scan_dir = JoinWinPath(root_tmp, L"vault");
    std::wstring extra_dir = JoinWinPath(root_tmp, L"extra");
    CreateDirectoryW(ToExtendedPath(root_tmp).c_str(), nullptr);
    CreateDirectoryW(ToExtendedPath(cfg_dir).c_str(), nullptr);
    CreateDirectoryW(ToExtendedPath(scan_dir).c_str(), nullptr);
    CreateDirectoryW(ToExtendedPath(extra_dir).c_str(), nullptr);

    std::wstring iso_heur = JoinWinPath(cfg_dir, L"privateshot_heuristics.json");
    SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", iso_heur.c_str());

    constexpr UINT kTestNotifyMsg = WM_APP + 45;
    HWND msg_hwnd = CreateWindowExW(
        0, L"STATIC", L"PSGuardSelfTestSink", 0,
        0, 0, 0, 0, HWND_MESSAGE, nullptr, GetModuleHandleW(nullptr), nullptr
    );

    auto cleanup_all = [&](int code) -> int {
        if (msg_hwnd) {
            DestroyWindow(msg_hwnd);
            msg_hwnd = nullptr;
        }
        if (prev_heur_len > 0) {
            SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", prev_heur);
        } else {
            SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", nullptr);
        }
        RemoveDirectoryRecursiveBestEffort(root_tmp);
        return code;
    };

    InferenceEngine eng;
    if (!eng.InitializeFromEmbeddedResources(4, false)) {
        std::cerr << "[FAIL] InferenceEngine failed to initialize.\n";
        return cleanup_all(2);
    }

    std::wstring png_path = JoinWinPath(scan_dir, L"beleg_2022.png");
    std::wstring eml_path = JoinWinPath(scan_dir, L"anfrage.eml");
    std::wstring msg_path = JoinWinPath(scan_dir, L"notiz.msg");

    if (!CreateSyntheticPiiPng(png_path, L"Kontakt: Markus Weber") ||
        !CreateSyntheticEmlFile(eml_path) ||
        !CreateSyntheticMsgFile(msg_path)) {
        std::cerr << "[FAIL] Could not create synthetic PNG/EML/MSG test files.\n";
        return cleanup_all(3);
    }

    // Stamp year-2022 historical FILETIME onto PNG and MSG
    SYSTEMTIME st2022{};
    st2022.wYear = 2022;
    st2022.wMonth = 5;
    st2022.wDay = 14;
    st2022.wHour = 10;
    st2022.wMinute = 30;
    st2022.wSecond = 0;
    FILETIME ft2022{};
    SystemTimeToFileTime(&st2022, &ft2022);
    if (!RestoreFileTimestampsExact(png_path, ft2022, ft2022, ft2022) ||
        !RestoreFileTimestampsExact(msg_path, ft2022, ft2022, ft2022)) {
        std::cerr << "[FAIL] Could not set historical 2022 timestamps.\n";
        return cleanup_all(4);
    }

    uint64_t dummy_sz = 0;
    FILETIME png_ft_create_orig{}, png_ft_acc_orig{}, png_ft_write_orig{};
    FILETIME msg_ft_create_orig{}, msg_ft_acc_orig{}, msg_ft_write_orig{};
    ReadFileMetaAndBytes(png_path, false, dummy_sz, png_ft_create_orig, png_ft_acc_orig, png_ft_write_orig, nullptr);
    ReadFileMetaAndBytes(msg_path, false, dummy_sz, msg_ft_create_orig, msg_ft_acc_orig, msg_ft_write_orig, nullptr);

    FileGuardController ctrl;
    ctrl.Initialize(&eng, msg_hwnd, kTestNotifyMsg, PS_CAT_ALL);

    // 1) Batch scan must detect all 3 files (.png, .eml, .msg) with zero plaintext PII in GuardPageHit::regions
    ctrl.StartScanSingleFolder(scan_dir);
    if (!WaitScanFinished(ctrl)) {
        ctrl.Shutdown();
        std::cerr << "[FAIL] Batch scan timed out.\n";
        return cleanup_all(5);
    }

    auto snap = ctrl.GetFindingsSnapshot();
    uint64_t png_uid = 0, eml_uid = 0, msg_uid = 0;
    for (const auto& f : snap) {
        if (f.total_redact <= 0 || f.summary.empty()) continue;
        for (const auto& pg : f.pages) {
            for (const auto& r : pg.regions) {
                if (!r.text.empty()) {
                    ctrl.Shutdown();
                    std::cerr << "[FAIL] Plaintext PII leaked in GuardPageHit::regions!\n";
                    return cleanup_all(6);
                }
            }
        }
        if (f.kind == GuardFileKind::IMAGE) png_uid = f.uid;
        else if (f.kind == GuardFileKind::EML) eml_uid = f.uid;
        else if (f.kind == GuardFileKind::MSG) msg_uid = f.uid;
    }

    if (png_uid == 0 || eml_uid == 0 || msg_uid == 0) {
        ctrl.Shutdown();
        std::cerr << "[FAIL] Expected all 3 synthetic files flagged (png=" << png_uid
                  << " eml=" << eml_uid << " msg=" << msg_uid << ").\n";
        return cleanup_all(7);
    }

    // Verify LoadFindingPageForEditor works and zero raw buffer immediately
    {
        std::vector<uint8_t> ed_bgra;
        int ew = 0, eh = 0;
        std::vector<PS_Token> ed_toks;
        std::vector<PS_Region> ed_regs;
        std::wstring ed_err;
        bool ed_ok = ctrl.LoadFindingPageForEditor(png_uid, 0, ed_bgra, ew, eh, ed_toks, ed_regs, ed_err);
        bool zero_ok = InferenceEngine::SecureZeroAndVerify(ed_bgra);
        if (!ed_ok || !zero_ok || ew <= 0 || eh <= 0 || ed_regs.empty()) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] LoadFindingPageForEditor failed.\n";
            return cleanup_all(8);
        }
    }

    // 2) Default: redacted copy beside the original. The original stays, the copy is stamped like it, an existing
    //    copy is never overwritten and the finding is marked COPY_CREATED
    {
        std::wstring res_path, err;
        const std::wstring first_copy = JoinWinPath(scan_dir, L"beleg_2022_geschwaerzt.png");
        const std::wstring second_copy = JoinWinPath(scan_dir, L"beleg_2022_geschwaerzt (2).png");
        bool copy_status_ok = false;
        if (ctrl.GetReplaceMode() != GuardReplaceMode::COPY_BESIDE ||
            !ctrl.RedactAndReplaceFinding(png_uid, -1, nullptr, false, res_path, err) ||
            res_path != first_copy) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] Default mode must write a copy beside the original: " << WideToUtf8(err)
                      << " -> " << WideToUtf8(res_path) << "\n";
            return cleanup_all(9);
        }
        for (const auto& f : ctrl.GetFindingsSnapshot()) {
            if (f.uid == png_uid) {
                copy_status_ok = (f.status == GuardItemStatus::COPY_CREATED && f.result_path == first_copy);
            }
        }
        FILETIME ft_c_after{}, ft_a_after{}, ft_w_after{};
        uint64_t orig_sz_after = 0;
        if (!copy_status_ok ||
            !ReadFileMetaAndBytes(png_path, false, orig_sz_after, ft_c_after, ft_a_after, ft_w_after, nullptr) ||
            CompareFileTime(&ft_w_after, &png_ft_write_orig) != 0 ||
            !ReadFileMetaAndBytes(first_copy, false, dummy_sz, ft_c_after, ft_a_after, ft_w_after, nullptr) ||
            CompareFileTime(&ft_w_after, &png_ft_write_orig) != 0) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] Copy mode must leave the original untouched and stamp the copy like it.\n";
            return cleanup_all(10);
        }
        if (!ctrl.RedactAndReplaceFinding(png_uid, -1, nullptr, false, res_path, err) || res_path != second_copy ||
            GetFileAttributesW(ToExtendedPath(first_copy).c_str()) == INVALID_FILE_ATTRIBUTES) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] A second copy must get \" (2)\" instead of overwriting the first one.\n";
            return cleanup_all(10);
        }
    }

    // 2b) A file changed since the scan is refused, even when size and modification time look identical again
    {
        std::vector<uint8_t> png_bytes;
        FILETIME ftc{}, fta{}, ftw{};
        if (!ReadFileMetaAndBytes(png_path, true, dummy_sz, ftc, fta, ftw, &png_bytes) || png_bytes.size() < 64) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] Could not read the PNG fixture back.\n";
            return cleanup_all(10);
        }
        auto write_png_bytes = [&](const std::vector<uint8_t>& bytes) -> bool {
            std::ofstream ofs(ToExtendedPath(png_path), std::ios::binary | std::ios::trunc);
            ofs.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            ofs.flush();
            return ofs.good() && RestoreFileTimestampsExact(png_path, ftc, fta, ftw);
        };
        const size_t flip_at = png_bytes.size() / 2;
        const uint8_t orig_byte = png_bytes[flip_at];
        png_bytes[flip_at] = static_cast<uint8_t>(orig_byte ^ 0x5Au);
        std::wstring res_path, err;
        const bool written = write_png_bytes(png_bytes);
        const bool refused = written && !ctrl.RedactAndReplaceFinding(png_uid, -1, nullptr, false, res_path, err) &&
                             err.find(L"ge\u00E4ndert") != std::wstring::npos;
        png_bytes[flip_at] = orig_byte;
        const bool restored = write_png_bytes(png_bytes);
        InferenceEngine::SecureZeroAndVerify(png_bytes);
        if (!refused || !restored) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] A file changed since the scan must be refused (written=" << written
                      << " restored=" << restored << " err=" << WideToUtf8(err) << ").\n";
            return cleanup_all(10);
        }
    }

    // 2c) Opt-in replace mode: the original itself is replaced atomically with its exact 2022 FILETIME
    ctrl.SetReplaceMode(GuardReplaceMode::REPLACE_ORIGINAL);
    {
        std::wstring res_path, err;
        bool replaced_status_ok = false;
        if (ctrl.GetReplaceMode() != GuardReplaceMode::REPLACE_ORIGINAL ||
            !ctrl.RedactAndReplaceFinding(png_uid, -1, nullptr, false, res_path, err) || res_path != png_path) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] RedactAndReplaceFinding(PNG, replace mode) failed: " << WideToUtf8(err) << "\n";
            return cleanup_all(9);
        }
        for (const auto& f : ctrl.GetFindingsSnapshot()) {
            if (f.uid == png_uid) replaced_status_ok = (f.status == GuardItemStatus::REDACTED_REPLACED);
        }
        FILETIME ft_c_after{}, ft_a_after{}, ft_w_after{};
        if (!replaced_status_ok ||
            !ReadFileMetaAndBytes(png_path, false, dummy_sz, ft_c_after, ft_a_after, ft_w_after, nullptr) ||
            CompareFileTime(&ft_c_after, &png_ft_create_orig) != 0 ||
            CompareFileTime(&ft_w_after, &png_ft_write_orig) != 0) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] PNG 2022 FILETIME was not preserved bit-for-bit!\n";
            return cleanup_all(10);
        }
    }
    ctrl.SetReplaceMode(GuardReplaceMode::COPY_BESIDE);

    // 3) RedactAndReplaceFinding on .msg -> _geschwaerzt.pdf (valid WinRT PdfDocument + 2022 FILETIME + original deleted + 0 PII)
    std::wstring msg_pdf_out;
    {
        std::wstring err;
        if (!ctrl.RedactAndReplaceFinding(msg_uid, -1, nullptr, true, msg_pdf_out, err)) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] RedactAndReplaceFinding(MSG) failed: " << WideToUtf8(err) << "\n";
            return cleanup_all(11);
        }
        if (GetFileAttributesW(ToExtendedPath(msg_path).c_str()) != INVALID_FILE_ATTRIBUTES) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] Original .msg was not deleted when delete_original_mail=true.\n";
            return cleanup_all(12);
        }
        FILETIME pdf_ftc{}, pdf_fta{}, pdf_ftw{};
        std::vector<uint8_t> pdf_bytes;
        if (!ReadFileMetaAndBytes(msg_pdf_out, true, dummy_sz, pdf_ftc, pdf_fta, pdf_ftw, &pdf_bytes) ||
            CompareFileTime(&pdf_ftw, &msg_ft_write_orig) != 0) {
            InferenceEngine::SecureZeroAndVerify(pdf_bytes);
            ctrl.Shutdown();
            std::cerr << "[FAIL] _geschwaerzt.pdf missing or did not preserve original .msg timestamp.\n";
            return cleanup_all(13);
        }
        int pdf_page_cnt = 0;
        bool pdf_valid = QueryPdfPageCountFromBytes(pdf_bytes.data(), pdf_bytes.size(), pdf_page_cnt);
        InferenceEngine::SecureZeroAndVerify(pdf_bytes);
        if (!pdf_valid || pdf_page_cnt < 1) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] _geschwaerzt.pdf could not be loaded by PdfDocument::LoadFromStreamAsync.\n";
            return cleanup_all(14);
        }
    }

    // 4) DeleteFinding(..., true) on .eml -> 0x00 wipe & delete
    {
        std::wstring err;
        if (!ctrl.DeleteFinding(eml_uid, true, err) ||
            GetFileAttributesW(ToExtendedPath(eml_path).c_str()) != INVALID_FILE_ATTRIBUTES) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] DeleteFinding(secure_zero_wipe=true) failed: " << WideToUtf8(err) << "\n";
            return cleanup_all(15);
        }
    }

    // 5) Re-scan scan_dir -> the replaced PNG must have 0 PII. A scan reads the copies under the
    //    guard's own name no more (block N9); the N9 block below holds their bytes to the rule.
    ctrl.ClearResolvedFindings();
    ctrl.StartScanSingleFolder(scan_dir);
    if (!WaitScanFinished(ctrl)) {
        ctrl.Shutdown();
        std::cerr << "[FAIL] Re-scan timed out.\n";
        return cleanup_all(16);
    }
    if (!ctrl.GetFindingsSnapshot().empty()) {
        ctrl.Shutdown();
        std::cerr << "[FAIL] Re-scan found residual PII in a file of the folder (count="
                  << ctrl.GetFindingsSnapshot().size() << ")!\n";
        return cleanup_all(17);
    }
    // Block N9: every scan skips the guard's own output name now, so the folder above no longer
    // reads the copies. They keep being held to the rule: the same bytes under a plain name.
    {
        const std::wstring copies_dir = JoinWinPath(root_tmp, L"vault_n9_copies");
        const std::wstring from[] = { JoinWinPath(scan_dir, L"beleg_2022_geschwaerzt.png"), msg_pdf_out };
        const wchar_t* const as[] = { L"beleg_2022_kopie.png", L"mail_kopie.pdf" };
        CreateDirectoryW(ToExtendedPath(copies_dir).c_str(), nullptr);
        bool copied = true;
        for (int i = 0; i < 2; ++i) {
            copied = CopyFileW(ToExtendedPath(from[i]).c_str(), ToExtendedPath(JoinWinPath(copies_dir, as[i])).c_str(), TRUE) != FALSE && copied;
        }
        if (!copied) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] N9: the redacted copies could not be put under a plain name.\n";
            return cleanup_all(95);
        }
        ctrl.ClearResolvedFindings();
        ctrl.StartScanSingleFolder(copies_dir);
        if (!WaitScanFinished(ctrl)) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] Re-scan of the copies under a plain name timed out.\n";
            return cleanup_all(95);
        }
        if (!ctrl.GetFindingsSnapshot().empty()) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] Re-scan of the redacted copies under a plain name found residual PII (count="
                      << ctrl.GetFindingsSnapshot().size() << ")!\n";
            return cleanup_all(95);
        }
        std::cout << "[PASS] N9 copies: the redacted copies, read under a plain name, carry no finding\n";
    }

    // 5b) Nothing the scan did not check gets destroyed: a 51-page PDF is reported as 50 checked + 1 unchecked and is
    //     refused in replace mode (a copy has the 50 checked pages); a mail with a ZIP attachment keeps its original
    {
        const std::wstring big_pdf = JoinWinPath(extra_dir, L"vertrag.pdf");
        const std::wstring big_copy = JoinWinPath(extra_dir, L"vertrag_geschwaerzt.pdf");
        const std::wstring mail_zip = JoinWinPath(extra_dir, L"anfrage_mit_anhang.eml");
        const std::wstring mail_copy = JoinWinPath(extra_dir, L"anfrage_mit_anhang_geschwaerzt.pdf");
        if (!CreateManyPagePdf(big_pdf, kMaxPdfPagesToScan + 1) || !CreateSyntheticEmlFile(mail_zip, true)) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] Could not create the 51-page PDF / ZIP-attachment EML fixtures.\n";
            return cleanup_all(90);
        }
        ctrl.StartScanSingleFolder(extra_dir);
        if (!WaitScanFinished(ctrl, 120000)) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] Scan of the page-limit fixtures timed out.\n";
            return cleanup_all(91);
        }

        GuardFinding big_f;
        GuardFinding mail_f;
        for (const auto& f : ctrl.GetFindingsSnapshot()) {
            if (CanonicalPathKey(f.file_path) == CanonicalPathKey(big_pdf)) big_f = f;
            if (CanonicalPathKey(f.file_path) == CanonicalPathKey(mail_zip)) mail_f = f;
        }
        if (big_f.uid == 0 || mail_f.uid == 0 || big_f.total_pages != kMaxPdfPagesToScan ||
            big_f.pages_not_checked != 1 || big_f.export_complete || mail_f.pages_not_checked < 1 ||
            mail_f.export_complete) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] Unchecked pages / attachments were not reported (pdf pages=" << big_f.total_pages
                      << " unchecked=" << big_f.pages_not_checked << " complete=" << big_f.export_complete
                      << " | mail unchecked=" << mail_f.pages_not_checked << " complete=" << mail_f.export_complete
                      << ").\n";
            return cleanup_all(92);
        }

        uint64_t big_sz = 0, big_sz_after = 0;
        FILETIME bftc{}, bfta{}, bftw{};
        bool fp_ok = false, fp_ok_after = false;
        ReadFileMetaAndBytes(big_pdf, false, big_sz, bftc, bfta, bftw, nullptr);
        const uint64_t big_fp = QuickContentFingerprint(big_pdf, fp_ok);
        std::wstring res_path, err;

        ctrl.SetReplaceMode(GuardReplaceMode::REPLACE_ORIGINAL);
        const bool refused = !ctrl.RedactAndReplaceFinding(big_f.uid, -1, nullptr, false, res_path, err) &&
                             err.find(L"nicht ersetzt") != std::wstring::npos;
        const bool copied = ctrl.RedactAndReplaceFinding(big_f.uid, -1, nullptr, false, res_path, err, true) &&
                            res_path == big_copy;
        const bool mail_delete_refused =
            !ctrl.RedactAndReplaceFinding(mail_f.uid, -1, nullptr, true, res_path, err) &&
            err.find(L"nicht gel\u00F6scht") != std::wstring::npos &&
            GetFileAttributesW(ToExtendedPath(mail_zip).c_str()) != INVALID_FILE_ATTRIBUTES;
        const bool mail_copied = ctrl.RedactAndReplaceFinding(mail_f.uid, -1, nullptr, false, res_path, err) &&
                                 res_path == mail_copy &&
                                 GetFileAttributesW(ToExtendedPath(mail_zip).c_str()) != INVALID_FILE_ATTRIBUTES;
        ctrl.SetReplaceMode(GuardReplaceMode::COPY_BESIDE);

        const uint64_t big_fp_after = QuickContentFingerprint(big_pdf, fp_ok_after);
        ReadFileMetaAndBytes(big_pdf, false, big_sz_after, bftc, bfta, bftw, nullptr);
        int copy_pages = 0, orig_pages = 0, orig_raw_pages = 0;
        {
            std::vector<uint8_t> bytes;
            FILETIME ftc{}, fta{}, ftw{};
            if (ReadFileMetaAndBytes(big_copy, true, dummy_sz, ftc, fta, ftw, &bytes)) {
                (void)QueryPdfPageCountFromBytes(bytes.data(), bytes.size(), copy_pages);
            }
            InferenceEngine::SecureZeroAndVerify(bytes);
            if (ReadFileMetaAndBytes(big_pdf, true, dummy_sz, ftc, fta, ftw, &bytes)) {
                (void)QueryPdfPageCountFromBytes(bytes.data(), bytes.size(), orig_pages, &orig_raw_pages);
            }
            InferenceEngine::SecureZeroAndVerify(bytes);
        }

        if (!refused || !copied || !fp_ok || !fp_ok_after || big_fp != big_fp_after || big_sz != big_sz_after ||
            copy_pages != kMaxPdfPagesToScan || orig_pages != kMaxPdfPagesToScan ||
            orig_raw_pages != kMaxPdfPagesToScan + 1) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] PDF with unchecked pages: refused=" << refused << " copied=" << copied
                      << " original_unchanged=" << (fp_ok && fp_ok_after && big_fp == big_fp_after && big_sz == big_sz_after)
                      << " copy_pages=" << copy_pages << " orig_pages=" << orig_pages << " orig_raw=" << orig_raw_pages
                      << " err=" << WideToUtf8(err) << "\n";
            return cleanup_all(93);
        }
        if (!mail_delete_refused || !mail_copied) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] Mail with an unsupported attachment: delete refused=" << mail_delete_refused
                      << " copied=" << mail_copied << " err=" << WideToUtf8(err) << "\n";
            return cleanup_all(94);
        }
    }

    // 5c) A file with several pictures is a page per picture. A two-page TIFF whose second page alone carries
    //     the finding is flagged on that page, in a folder and as a mail attachment; the first picture alone is
    //     no finding. The copy is a PDF with a page per picture, never in place of the original, and the
    //     copy carries no finding.
    {
        const std::wstring frames_dir = JoinWinPath(extra_dir, L"frames");
        const std::wstring two_pages = JoinWinPath(frames_dir, L"zwei_seiten.tif");
        const std::wstring two_pages_copy = JoinWinPath(frames_dir, L"zwei_seiten_geschwaerzt.pdf");
        const std::wstring mail_tif = JoinWinPath(frames_dir, L"anfrage_mit_tif.eml");
        const std::wstring mail_tif_copy = JoinWinPath(frames_dir, L"anfrage_mit_tif_geschwaerzt.pdf");
        const std::wstring plain_copy = JoinWinPath(frames_dir, L"pruefung.pdf");
        std::vector<uint8_t> first_page, second_page;
        RenderSyntheticTextLinesBGRA(960, 480, { { 56.0f, 72.0f, L"Synthetischer Testbeleg (Keine Echtdaten)" } }, first_page);
        RenderSyntheticTextLinesBGRA(
            960,
            480,
            {
                { 56.0f, 72.0f, L"Markus Weber" },
                { 56.0f, 260.0f, L"IBAN: DE89370400440532013000" }
            },
            second_page
        );
        CreateDirectoryW(ToExtendedPath(frames_dir).c_str(), nullptr);
        if (!privateshot::imgio::WriteTwoPageTiffForTest(first_page.data(), second_page.data(), 960, 480, two_pages) ||
            !CreateEmlWithTwoPageTiff(mail_tif, first_page, second_page)) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] Could not create the two-page TIFF fixtures.\n";
            return cleanup_all(106);
        }
        ctrl.StartScanSingleFolder(frames_dir);
        if (!WaitScanFinished(ctrl, 120000)) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] Scan of the two-page TIFF fixtures timed out.\n";
            return cleanup_all(107);
        }

        GuardFinding tif_f, mail_f;
        for (const auto& f : ctrl.GetFindingsSnapshot()) {
            if (CanonicalPathKey(f.file_path) == CanonicalPathKey(two_pages)) tif_f = f;
            if (CanonicalPathKey(f.file_path) == CanonicalPathKey(mail_tif)) mail_f = f;
        }
        // Two pictures are two pages; the first alone is no finding, the second is one. Nothing is left unchecked.
        const bool tif_ok = tif_f.uid != 0 && tif_f.total_pages == 2 && tif_f.pages.size() == 2 &&
                            tif_f.pages[0].page_index == 0 && tif_f.pages[0].regions.empty() &&
                            tif_f.pages[1].page_index == 1 && !tif_f.pages[1].regions.empty() &&
                            tif_f.pages_not_checked == 0 && tif_f.export_complete;
        // The mail: its text, the first picture (no finding) and the second picture (the finding).
        const bool mail_ok = mail_f.uid != 0 && mail_f.total_pages == 3 && mail_f.pages.size() == 3 &&
                             mail_f.pages[1].page_index == 1 && mail_f.pages[1].regions.empty() &&
                             mail_f.pages[2].page_index == 2 && !mail_f.pages[2].regions.empty() &&
                             mail_f.pages_not_checked == 0 && mail_f.export_complete;

        // The editor loads the page the finding is on: the second picture.
        std::vector<uint8_t> ed_bgra;
        int ew = 0, eh = 0;
        std::vector<PS_Token> ed_toks;
        std::vector<PS_Region> ed_regs;
        std::wstring res_path, err;
        bool ed_tif_ok = ctrl.LoadFindingPageForEditor(tif_f.uid, 1, ed_bgra, ew, eh, ed_toks, ed_regs, err);
        ed_tif_ok = ed_tif_ok && ew == 960 && eh == 480 && !ed_regs.empty();
        InferenceEngine::SecureZeroAndVerify(ed_bgra);
        bool ed_mail_ok = ctrl.LoadFindingPageForEditor(mail_f.uid, 2, ed_bgra, ew, eh, ed_toks, ed_regs, err);
        ed_mail_ok = ed_mail_ok && ew == 960 && eh == 480 && !ed_regs.empty();
        InferenceEngine::SecureZeroAndVerify(ed_bgra);

        uint64_t tif_sz = 0, tif_sz_after = 0;
        FILETIME tftc{}, tfta{}, tftw{};
        bool tif_fp_ok = false, tif_fp_ok_after = false;
        ReadFileMetaAndBytes(two_pages, false, tif_sz, tftc, tfta, tftw, nullptr);
        const uint64_t tif_fp = QuickContentFingerprint(two_pages, tif_fp_ok);

        // Replace mode is refused with its reason; a copy is a PDF with two pages, with the open doubts
        // redacted the way the confirmation offers; the original stays as it was.
        const std::wstring not_replaced = privateshot::ui::Str(privateshot::ui::UiKey::GuardMultiFrameNotReplaced);
        ctrl.SetReplaceMode(GuardReplaceMode::REPLACE_ORIGINAL);
        const bool tif_not_replaced = !ctrl.RedactAndReplaceFinding(tif_f.uid, -1, nullptr, false, res_path, err) &&
                                      err.find(not_replaced) != std::wstring::npos;
        ctrl.SetReplaceMode(GuardReplaceMode::COPY_BESIDE);
        const bool tif_copied =
            ctrl.RedactAndReplaceFinding(tif_f.uid, -1, nullptr, false, res_path, err, false, true) && res_path == two_pages_copy;
        const bool mail_copied =
            ctrl.RedactAndReplaceFinding(mail_f.uid, -1, nullptr, false, res_path, err) && res_path == mail_tif_copy &&
            GetFileAttributesW(ToExtendedPath(mail_tif).c_str()) != INVALID_FILE_ATTRIBUTES;
        const uint64_t tif_fp_after = QuickContentFingerprint(two_pages, tif_fp_ok_after);
        ReadFileMetaAndBytes(two_pages, false, tif_sz_after, tftc, tfta, tftw, nullptr);

        int tif_copy_pages = 0, mail_copy_pages = 0;
        {
            std::vector<uint8_t> bytes;
            FILETIME ftc{}, fta{}, ftw{};
            if (ReadFileMetaAndBytes(two_pages_copy, true, dummy_sz, ftc, fta, ftw, &bytes)) {
                (void)QueryPdfPageCountFromBytes(bytes.data(), bytes.size(), tif_copy_pages);
            }
            InferenceEngine::SecureZeroAndVerify(bytes);
            if (ReadFileMetaAndBytes(mail_tif_copy, true, dummy_sz, ftc, fta, ftw, &bytes)) {
                (void)QueryPdfPageCountFromBytes(bytes.data(), bytes.size(), mail_copy_pages);
            }
            InferenceEngine::SecureZeroAndVerify(bytes);
        }

        if (!tif_ok || !mail_ok || !ed_tif_ok || !ed_mail_ok || !tif_not_replaced || !tif_copied || !mail_copied ||
            !tif_fp_ok || !tif_fp_ok_after || tif_fp != tif_fp_after || tif_sz != tif_sz_after ||
            tif_copy_pages != 2 || mail_copy_pages != 3) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] Multi-frame images: tif_pages=" << tif_f.total_pages << " mail_pages=" << mail_f.total_pages
                      << " editor_tif=" << ed_tif_ok << " editor_mail=" << ed_mail_ok << " not_replaced=" << tif_not_replaced
                      << " copied=" << tif_copied << " mail_copied=" << mail_copied
                      << " original_unchanged=" << (tif_fp_ok && tif_fp_ok_after && tif_fp == tif_fp_after && tif_sz == tif_sz_after)
                      << " copy_pages=" << tif_copy_pages << " mail_copy_pages=" << mail_copy_pages
                      << " err=" << WideToUtf8(err) << "\n";
            return cleanup_all(108);
        }

        // The copy, read under a plain name, carries no finding: the second picture is redacted in it.
        if (!CopyFileW(ToExtendedPath(two_pages_copy).c_str(), ToExtendedPath(plain_copy).c_str(), FALSE)) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] The copy of the two-page TIFF could not be put under a plain name.\n";
            return cleanup_all(109);
        }
        ctrl.StartScanSingleFolder(frames_dir);
        if (!WaitScanFinished(ctrl, 120000)) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] Re-scan of the two-page TIFF folder timed out.\n";
            return cleanup_all(110);
        }
        bool copy_clean = true;
        for (const auto& f : ctrl.GetFindingsSnapshot()) {
            if (CanonicalPathKey(f.file_path) == CanonicalPathKey(plain_copy)) copy_clean = false;
        }
        if (!copy_clean) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] Multi-frame images: the redacted copy, read under a plain name, carries a finding.\n";
            return cleanup_all(111);
        }
        std::cout << "[PASS] multi-frame images: a page per picture, in a folder and as a mail attachment; "
                     "the copy is a PDF with a page for each, never in place of the original, and carries no finding\n";
    }

    // 6) Live-Watcher real-time event detection + WM_GUARD_UPDATE (wParam == 1)
    if (msg_hwnd) {
        MSG drain{};
        while (PeekMessageW(&drain, msg_hwnd, 0, 0, PM_REMOVE)) {}
    }
    ctrl.AddWatchedRoot(scan_dir);
    ctrl.SetLiveWatchEnabled(true);

    std::wstring live_png = JoinWinPath(scan_dir, L"live_eingang.png");
    if (!CreateSyntheticPiiPng(live_png, L"Kontakt: Sabine Hartmann")) {
        ctrl.Shutdown();
        std::cerr << "[FAIL] Could not create live_eingang.png.\n";
        return cleanup_all(18);
    }

    bool live_detected = false;
    bool got_wm_live_notify = (msg_hwnd == nullptr);
    auto t_live0 = std::chrono::steady_clock::now();
    while (std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t_live0).count() < 20000) {
        if (msg_hwnd) {
            MSG m{};
            while (PeekMessageW(&m, msg_hwnd, kTestNotifyMsg, kTestNotifyMsg, PM_REMOVE)) {
                if (m.wParam == 1) got_wm_live_notify = true;
            }
        }
        auto cur = ctrl.GetFindingsSnapshot();
        for (const auto& f : cur) {
            if (f.from_live_watch && CanonicalPathKey(f.file_path) == CanonicalPathKey(live_png) && f.total_redact > 0) {
                live_detected = true;
                break;
            }
        }
        if (live_detected && got_wm_live_notify) break;
        Sleep(40);
    }

    if (!live_detected || !got_wm_live_notify) {
        ctrl.Shutdown();
        std::cerr << "[FAIL] Live-Watcher event failed (detected=" << live_detected
                  << " wm_notify=" << got_wm_live_notify << ").\n";
        return cleanup_all(19);
    }

    // Block N9: the guard's own output is not scanned, and a file the live way read goes not
    // through the scanner twice while it stays as it is - but again when it changes, and after a
    // new judgement.
    {
        // How long the live find took to be listed, the debounce and the scan of this machine
        // included. A second scan of the file is through in as long again - that is what the parts
        // below wait before they read "nothing came".
        const long long live_first_ms =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t_live0).count();
        const long long live_settle_ms = std::max(3000LL, 2 * live_first_ms);
        const auto drain_live_notify = [&]() {
            bool saw = false;
            if (!msg_hwnd) return false;
            MSG m{};
            while (PeekMessageW(&m, msg_hwnd, kTestNotifyMsg, kTestNotifyMsg, PM_REMOVE)) {
                if (m.wParam == 1) saw = true;
            }
            return saw;
        };
        // Writes `path` again with the bytes it holds: a new change for the watcher, the same file for the scanner
        const auto write_same_bytes = [&](const std::wstring& path) {
            std::vector<uint8_t> bytes;
            uint64_t size = 0;
            FILETIME ftc{}, fta{}, ftw{};
            bool ok = ReadFileMetaAndBytes(path, true, size, ftc, fta, ftw, &bytes) && size > 0;
            if (ok) {
                std::ofstream ofs(ToExtendedPath(path), std::ios::binary | std::ios::trunc);
                ofs.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
                ok = static_cast<bool>(ofs);
            }
            InferenceEngine::SecureZeroAndVerify(bytes);
            return ok;
        };

        // (a) A file under the guard's own output name, holding what the scanner flags
        const std::wstring own_output = JoinWinPath(scan_dir, L"live_eingang_geschwaerzt.png");
        if (!CreateSyntheticPiiPng(own_output, L"Kontakt: Sabine Hartmann")) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] N9 own output: the file under the output name could not be made.\n";
            return cleanup_all(96);
        }
        Sleep(static_cast<DWORD>(live_settle_ms));
        bool own_listed = false;
        for (const auto& f : ctrl.GetFindingsSnapshot()) {
            if (CanonicalPathKey(f.file_path) == CanonicalPathKey(own_output)) own_listed = true;
        }
        DeleteFileW(ToExtendedPath(own_output).c_str());
        if (own_listed) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] N9 own output: a file under the guard's output name went through the scanner.\n";
            return cleanup_all(97);
        }
        std::cout << "[PASS] N9 own output: a file under the guard's output name is not scanned\n";

        // (b) The file of the live find, written again with the very same bytes: no second scan
        drain_live_notify();
        if (!write_same_bytes(live_png)) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] N9: the file of the live find could not be written again.\n";
            return cleanup_all(98);
        }
        // Every message is counted from the write on, and for as long as a second scan of this file
        // takes on this machine: a message dropped in between would let this part pass without the memory.
        bool second_scan = false;
        auto t_quiet0 = std::chrono::steady_clock::now();
        while (!second_scan &&
               std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t_quiet0).count() < live_settle_ms) {
            second_scan = drain_live_notify();
            if (!second_scan) Sleep(40);
        }
        if (second_scan) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] N9 second scan: the same file, unchanged, went through the scanner again.\n";
            return cleanup_all(99);
        }
        std::cout << "[PASS] N9 second scan: a file the live way read goes not through the scanner twice while it stays as it is\n";

        // (c) The same path with other bytes: through the scanner again (the picture keeps its
        // IBAN and mail line, so the changed file is a find for sure)
        if (!CreateSyntheticPiiPng(live_png, L"Kontakt: Berta Langfeld")) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] N9 changed file: could not write the changed live_eingang.png.\n";
            return cleanup_all(100);
        }
        bool changed_hit = msg_hwnd == nullptr;
        auto t_changed0 = std::chrono::steady_clock::now();
        while (!changed_hit &&
               std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t_changed0).count() < 20000) {
            changed_hit = drain_live_notify();
            if (!changed_hit) Sleep(40);
        }
        if (!changed_hit) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] N9 changed file: the changed file did not come through the scanner again.\n";
            return cleanup_all(101);
        }
        std::cout << "[PASS] N9 changed file: the same path with other bytes comes through the scanner again\n";

        // (d) A new judgement empties the memory: after another mask the file just read comes
        //     through the scanner again while it stays as it is
        ctrl.SetCategoryMask(PS_CAT_ALL);
        drain_live_notify();
        if (!write_same_bytes(live_png)) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] N9 new judgement: the changed live_eingang.png could not be written again.\n";
            return cleanup_all(102);
        }
        bool again_hit = msg_hwnd == nullptr;
        auto t_again0 = std::chrono::steady_clock::now();
        while (!again_hit &&
               std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t_again0).count() < live_settle_ms) {
            again_hit = drain_live_notify();
            if (!again_hit) Sleep(40);
        }
        if (!again_hit) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] N9 new judgement: after another mask the file read before did not come through the scanner again.\n";
            return cleanup_all(102);
        }
        std::cout << "[PASS] N9 new judgement: another mask empties the memory, the file read before is read again\n";

        // (e) A learning step empties the memory too: the engine learns the way the editor does on
        //     a save (the profile of this test takes it), and the file read before comes through
        //     the scanner again while it stays as it is
        const uint64_t generation_before = eng.JudgementGeneration();
        int learned_rx = 0;
        bool learned_saved = false;
        {
            std::vector<PS_Token> toks = {
                {0, "Kontakt:", 20, 30, 52, 14, 0.98f, 0, 0},
                {1, "Xqzvorth", 80, 30, 66, 14, 0.97f, 0, 0},
                {2, "Vjeko", 152, 30, 42, 14, 0.97f, 0, 0},
                {3, "ZX-88412", 220, 30, 64, 14, 0.98f, 0, 1},
                {4, "711", 20, 64, 24, 14, 0.98f, 1, 2},
                {5, "123456", 50, 64, 48, 14, 0.98f, 1, 2},
                {6, "Nordwerk", 20, 98, 66, 14, 0.98f, 2, 3},
                {7, "Technik", 92, 98, 56, 14, 0.98f, 2, 3},
            };
            const std::vector<PS_Region> first = eng.ClassifyTokens(toks);
            std::vector<PS_Region> fin = first;
            fin.push_back(PS_Region{ 900, 78, 28, 118, 18, "<manuelle Box>", "MANUAL_REDACTION", 1.0f, "REDACT", "", {}, true });
            fin.push_back(PS_Region{ 901, 218, 28, 68, 18, "<manuelle Box>", "MANUAL_REDACTION", 1.0f, "REDACT", "", {}, true });
            fin.push_back(PS_Region{ 902, 18, 62, 82, 18, "<manuelle Box>", "MANUAL_REDACTION", 1.0f, "REDACT", "", {}, true });
            learned_saved = eng.CommitUserLearningAndSave(first, fin, toks, learned_rx, learned_saved) && learned_saved;
        }
        if (!learned_saved || eng.JudgementGeneration() == generation_before) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] N9 learning step: the engine did not learn (saved=" << learned_saved << ").\n";
            return cleanup_all(103);
        }
        drain_live_notify();
        if (!write_same_bytes(live_png)) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] N9 learning step: live_eingang.png could not be written again.\n";
            return cleanup_all(104);
        }
        bool learned_hit = msg_hwnd == nullptr;
        auto t_learned0 = std::chrono::steady_clock::now();
        while (!learned_hit &&
               std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t_learned0).count() < live_settle_ms) {
            learned_hit = drain_live_notify();
            if (!learned_hit) Sleep(40);
        }
        if (!learned_hit) {
            ctrl.Shutdown();
            std::cerr << "[FAIL] N9 learning step: after the engine learned, the file read before did not come through the scanner again.\n";
            return cleanup_all(105);
        }
        std::cout << "[PASS] N9 learning step: a learning step empties the memory, the file read before is read again\n";
    }

    // Test IgnoreFinding persists SHA-256 hash only (zero plaintext PII in privateshot_guard.cfg)
    uint64_t live_uid = ctrl.GetFindingsSnapshot().front().uid;
    ctrl.IgnoreFinding(live_uid);
    ctrl.Shutdown();

    // 7) v1.9.2 Whole-File GDPR Context Evaluation, Filter Modes & Subfolder Exclusion
    {
        std::wstring ctx_dir = JoinWinPath(root_tmp, L"vault_ctx");
        std::wstring clips_dir = JoinWinPath(ctx_dir, L"clips_noisy");
        CreateDirectoryW(ToExtendedPath(ctx_dir).c_str(), nullptr);
        CreateDirectoryW(ToExtendedPath(clips_dir).c_str(), nullptr);

        std::wstring corners_png = JoinWinPath(ctx_dir, L"weit_entfernt_kontext.png");
        std::wstring twopage_pdf = JoinWinPath(ctx_dir, L"zweiseitig_kontext.pdf");
        std::wstring isolated_png = JoinWinPath(ctx_dir, L"einzelname_spielbild.png");
        std::wstring doc_kw_png = JoinWinPath(ctx_dir, L"rechnung_name.png");
        std::wstring clip_png = JoinWinPath(clips_dir, L"clip_hit.png");

        if (!CreateCustomLinesPng(
                corners_png,
                1400,
                960,
                {
                    { 48.0f, 48.0f, L"Markus Weber" },
                    { 820.0f, 840.0f, L"markus.weber@beispiel-firma.de" }
                }
            ) ||
            !CreateTwoPageContextPdf(twopage_pdf) ||
            !CreateCustomLinesPng(
                isolated_png,
                960,
                380,
                {
                    { 64.0f, 120.0f, L"Max Mustermann" }
                }
            ) ||
            !CreateCustomLinesPng(
                doc_kw_png,
                960,
                380,
                {
                    { 48.0f, 52.0f, L"Rechnung 2026" },
                    { 520.0f, 260.0f, L"Max Mustermann" }
                }
            ) ||
            !CreateSyntheticPiiPng(clip_png, L"Kontakt: Markus Weber")) {
            std::cerr << "[FAIL] Could not create v1.9.2 synthetic whole-file context test files.\n";
            return cleanup_all(22);
        }

        FileGuardController ctrl_ctx;
        ctrl_ctx.Initialize(&eng, msg_hwnd, kTestNotifyMsg, PS_CAT_ALL);
        if (ctrl_ctx.GetFilterMode() != GuardFilterMode::CONTEXT_GDPR) {
            ctrl_ctx.Shutdown();
            std::cerr << "[FAIL] Default GuardFilterMode was not CONTEXT_GDPR.\n";
            return cleanup_all(23);
        }

        ctrl_ctx.StartScanSingleFolder(ctx_dir);
        if (!WaitScanFinished(ctrl_ctx)) {
            ctrl_ctx.Shutdown();
            std::cerr << "[FAIL] Context evaluation scan timed out.\n";
            return cleanup_all(24);
        }

        auto ctx_snap = ctrl_ctx.GetFindingsSnapshot();
        auto find_by_path = [&](const std::wstring& p) -> const GuardFinding* {
            std::wstring k = CanonicalPathKey(p);
            for (const auto& f : ctx_snap) {
                if (CanonicalPathKey(f.file_path) == k) return &f;
            }
            return nullptr;
        };

        const GuardFinding* f_corners = find_by_path(corners_png);
        const GuardFinding* f_pdf2 = find_by_path(twopage_pdf);
        const GuardFinding* f_iso = find_by_path(isolated_png);
        const GuardFinding* f_dockw = find_by_path(doc_kw_png);
        const GuardFinding* f_clip = find_by_path(clip_png);

        if (!f_corners || !f_pdf2 || !f_iso || !f_dockw || !f_clip) {
            ctrl_ctx.Shutdown();
            std::cerr << "[FAIL] Missing expected v1.9.2 findings (corners=" << (f_corners != nullptr)
                      << " pdf2=" << (f_pdf2 != nullptr)
                      << " iso=" << (f_iso != nullptr)
                      << " dockw=" << (f_dockw != nullptr)
                      << " clip=" << (f_clip != nullptr) << ").\n";
            return cleanup_all(25);
        }

        // (a) Opposite corners & 2-page PDF: whole-file context across spatial distance & pages
        if (!f_corners->has_hard_pii || f_corners->name_count < 1 || f_corners->hard_pii_count < 1 ||
            !f_corners->has_whole_file_context ||
            !FileGuardController::MatchesFilterMode(*f_corners, GuardFilterMode::CONTEXT_GDPR) ||
            !FileGuardController::MatchesFilterMode(*f_corners, GuardFilterMode::HARD_PII_ONLY)) {
            ctrl_ctx.Shutdown();
            std::cerr << "[FAIL] Opposite-corners whole-file context check failed.\n";
            return cleanup_all(26);
        }
        if (f_pdf2->total_pages != 2 || !f_pdf2->has_hard_pii || f_pdf2->name_count < 1 ||
            f_pdf2->hard_pii_count < 1 || !f_pdf2->has_whole_file_context ||
            !FileGuardController::MatchesFilterMode(*f_pdf2, GuardFilterMode::CONTEXT_GDPR)) {
            ctrl_ctx.Shutdown();
            std::cerr << "[FAIL] Multi-page PDF whole-file context check failed (pages=" << f_pdf2->total_pages
                      << " names=" << f_pdf2->name_count << " hard=" << f_pdf2->hard_pii_count << ").\n";
            return cleanup_all(27);
        }

        // (b) Isolated name image: hidden in CONTEXT_GDPR & HARD_PII_ONLY, visible in ALL_FINDINGS
        if (f_iso->name_count < 1 || f_iso->has_hard_pii || f_iso->has_doc_keywords ||
            f_iso->has_whole_file_context ||
            FileGuardController::MatchesFilterMode(*f_iso, GuardFilterMode::CONTEXT_GDPR) ||
            FileGuardController::MatchesFilterMode(*f_iso, GuardFilterMode::HARD_PII_ONLY) ||
            !FileGuardController::MatchesFilterMode(*f_iso, GuardFilterMode::ALL_FINDINGS)) {
            ctrl_ctx.Shutdown();
            std::cerr << "[FAIL] Isolated-name filter mode check failed (names=" << f_iso->name_count
                      << " hard=" << f_iso->hard_pii_count << " dockw=" << f_iso->has_doc_keywords << ").\n";
            return cleanup_all(28);
        }

        // (c) Name + Document keyword ("Rechnung 2026" + "Max Mustermann"): matches CONTEXT_GDPR, not HARD_PII_ONLY
        if (f_dockw->name_count < 1 || f_dockw->has_hard_pii || !f_dockw->has_doc_keywords ||
            !f_dockw->has_whole_file_context ||
            !FileGuardController::MatchesFilterMode(*f_dockw, GuardFilterMode::CONTEXT_GDPR) ||
            FileGuardController::MatchesFilterMode(*f_dockw, GuardFilterMode::HARD_PII_ONLY) ||
            !FileGuardController::MatchesFilterMode(*f_dockw, GuardFilterMode::ALL_FINDINGS)) {
            ctrl_ctx.Shutdown();
            std::cerr << "[FAIL] Name + document keyword check failed (names=" << f_dockw->name_count
                      << " dockw=" << f_dockw->has_doc_keywords << " ctx=" << f_dockw->has_whole_file_context << ").\n";
            return cleanup_all(29);
        }

        // Verify live GetProgress().files_flagged reflects active filter_mode_ without rescanning
        if (ctrl_ctx.GetProgress().files_flagged != 4) {
            ctrl_ctx.Shutdown();
            std::cerr << "[FAIL] Expected files_flagged==4 in CONTEXT_GDPR, got "
                      << ctrl_ctx.GetProgress().files_flagged << ".\n";
            return cleanup_all(30);
        }
        ctrl_ctx.SetFilterMode(GuardFilterMode::ALL_FINDINGS);
        if (ctrl_ctx.GetProgress().files_flagged != 5) {
            ctrl_ctx.Shutdown();
            std::cerr << "[FAIL] Expected files_flagged==5 in ALL_FINDINGS.\n";
            return cleanup_all(31);
        }
        ctrl_ctx.SetFilterMode(GuardFilterMode::HARD_PII_ONLY);
        if (ctrl_ctx.GetProgress().files_flagged != 3) {
            ctrl_ctx.Shutdown();
            std::cerr << "[FAIL] Expected files_flagged==3 in HARD_PII_ONLY.\n";
            return cleanup_all(32);
        }
        ctrl_ctx.SetFilterMode(GuardFilterMode::CONTEXT_GDPR);

        // (d) Bare drive root must be rejected; subfolder AddExcludedFolder purges open hits & skips on rescan
        if (ctrl_ctx.AddExcludedFolder(L"C:\\")) {
            ctrl_ctx.Shutdown();
            std::cerr << "[FAIL] AddExcludedFolder unexpectedly accepted bare drive root C:\\.\n";
            return cleanup_all(33);
        }
        if (!ctrl_ctx.AddExcludedFolder(clips_dir) || ctrl_ctx.GetExcludedFolders().size() != 1) {
            ctrl_ctx.Shutdown();
            std::cerr << "[FAIL] AddExcludedFolder failed for subfolder.\n";
            return cleanup_all(34);
        }
        for (const auto& f : ctrl_ctx.GetFindingsSnapshot()) {
            if (CanonicalPathKey(f.file_path) == CanonicalPathKey(clip_png)) {
                ctrl_ctx.Shutdown();
                std::cerr << "[FAIL] AddExcludedFolder did not immediately purge open finding in excluded subfolder.\n";
                return cleanup_all(35);
            }
        }
        if (ctrl_ctx.GetProgress().files_flagged != 3) {
            ctrl_ctx.Shutdown();
            std::cerr << "[FAIL] Expected files_flagged==3 after excluding clips_noisy.\n";
            return cleanup_all(36);
        }
        ctrl_ctx.SetReplaceMode(GuardReplaceMode::REPLACE_ORIGINAL);
        ctrl_ctx.Shutdown();

        // Reload config in fresh controller instance -> verify persisted exclude + filter_mode + replace_mode + skip on rescan
        FileGuardController ctrl_ctx2;
        ctrl_ctx2.Initialize(&eng, msg_hwnd, kTestNotifyMsg, PS_CAT_ALL);
        if (ctrl_ctx2.GetFilterMode() != GuardFilterMode::CONTEXT_GDPR ||
            ctrl_ctx2.GetExcludedFolders().size() != 1 ||
            ctrl_ctx2.GetReplaceMode() != GuardReplaceMode::REPLACE_ORIGINAL) {
            ctrl_ctx2.Shutdown();
            std::cerr << "[FAIL] Persisted filter_mode or excluded_folders failed to reload from cfg.\n";
            return cleanup_all(37);
        }
        ctrl_ctx2.StartScanSingleFolder(ctx_dir);
        if (!WaitScanFinished(ctrl_ctx2)) {
            ctrl_ctx2.Shutdown();
            std::cerr << "[FAIL] Rescan after folder exclusion timed out.\n";
            return cleanup_all(38);
        }
        for (const auto& f : ctrl_ctx2.GetFindingsSnapshot()) {
            if (CanonicalPathKey(f.file_path) == CanonicalPathKey(clip_png)) {
                ctrl_ctx2.Shutdown();
                std::cerr << "[FAIL] Excluded subfolder was scanned on rescan!\n";
                return cleanup_all(39);
            }
        }
        if (ctrl_ctx2.GetFindingsSnapshot().size() != 4 || ctrl_ctx2.GetProgress().files_flagged != 3) {
            ctrl_ctx2.Shutdown();
            std::cerr << "[FAIL] Unexpected finding counts after rescan with excluded subfolder.\n";
            return cleanup_all(40);
        }

        // Verify IgnoreFindingsMatchingFilter(CONTEXT_GDPR) ignores only the 3 context hits and keeps isolated name OPEN
        ctrl_ctx2.IgnoreFindingsMatchingFilter(GuardFilterMode::CONTEXT_GDPR);
        if (ctrl_ctx2.GetProgress().files_flagged != 0) {
            ctrl_ctx2.Shutdown();
            std::cerr << "[FAIL] IgnoreFindingsMatchingFilter(CONTEXT_GDPR) left open context findings.\n";
            return cleanup_all(41);
        }
        ctrl_ctx2.SetFilterMode(GuardFilterMode::ALL_FINDINGS);
        if (ctrl_ctx2.GetProgress().files_flagged != 1) {
            ctrl_ctx2.Shutdown();
            std::cerr << "[FAIL] IgnoreFindingsMatchingFilter(CONTEXT_GDPR) should leave isolated-name finding OPEN.\n";
            return cleanup_all(42);
        }
        ctrl_ctx2.Shutdown();
    }

    {
        std::ifstream cfg_in(ToExtendedPath(JoinWinPath(cfg_dir, L"privateshot_guard.cfg")), std::ios::binary);
        std::string cfg_txt((std::istreambuf_iterator<char>(cfg_in)), std::istreambuf_iterator<char>());
        if (cfg_txt.find("Weber") != std::string::npos ||
            cfg_txt.find("Hartmann") != std::string::npos ||
            cfg_txt.find("Mustermann") != std::string::npos ||
            cfg_txt.find("DE893704") != std::string::npos) {
            std::cerr << "[FAIL] Plaintext PII found in privateshot_guard.cfg!\n";
            return cleanup_all(20);
        }
    }

    // Path guards: an extended-length prefix must not hide a drive root from the checks,
    // and a poisoned configuration file must not add watch roots that the interactive path
    // would have rejected.
    {
        const std::wstring ext_root = CanonicalizePath(L"\\\\?\\C:\\");
        if (!IsDriveRootPath(ext_root) || !IsRootLikePath(ext_root)) {
            std::cerr << "[FAIL] Extended-length drive root was not normalized: " << WideToUtf8(ext_root) << "\n";
            return cleanup_all(43);
        }
        if (!IsUncShareRootPath(L"\\\\server\\share")) {
            std::cerr << "[FAIL] UNC share root was not recognized.\n";
            return cleanup_all(44);
        }
        FileGuardController guard_probe;
        guard_probe.Initialize(&eng, nullptr, 0, PS_CAT_ALL);
        if (guard_probe.AddExcludedFolder(L"\\\\?\\C:")) {
            std::cerr << "[FAIL] Drive root was accepted as excluded folder.\n";
            return cleanup_all(45);
        }
        guard_probe.Shutdown();
    }
    {
        // Poisoned configuration: a drive root and a non-existent folder must be dropped.
        const std::wstring cfg_file = JoinWinPath(cfg_dir, L"privateshot_guard.cfg");
        {
            std::ofstream poisoned(ToExtendedPath(cfg_file), std::ios::binary | std::ios::trunc);
            poisoned << "root=\\\\?\\C:\\\n";
            poisoned << "root=C:\\__ps_missing_root__\n";
            poisoned << "exclude=\\\\?\\C:\n";
        }
        FileGuardController guard_poison;
        guard_poison.Initialize(&eng, nullptr, 0, PS_CAT_ALL);
        std::vector<std::wstring> poisoned_roots = guard_poison.GetWatchedRoots();
        std::vector<std::wstring> poisoned_excludes = guard_poison.GetExcludedFolders();
        guard_poison.Shutdown();
        for (const auto& r : poisoned_roots) {
            if (IsRootLikePath(r)) {
                std::cerr << "[FAIL] Poisoned config root was accepted: " << WideToUtf8(r) << "\n";
                return cleanup_all(46);
            }
        }
        for (const auto& e : poisoned_excludes) {
            if (IsRootLikePath(e)) {
                std::cerr << "[FAIL] Poisoned config exclude was accepted: " << WideToUtf8(e) << "\n";
                return cleanup_all(47);
            }
        }
    }

    std::string net_rep;
    if (!eng.VerifyZeroNetworkActivity(net_rep)) {
        std::cerr << "[FAIL] Network DLL loaded during FileGuard self-test: " << net_rep << "\n";
        return cleanup_all(21);
    }

    int rc = cleanup_all(0);
    std::cout << "[PASS] FileGuard self-test passed (PNG 2022 timestamp preserved, EML secure-wiped, "
                 "OLE2 MSG -> flattened PDF-1.4 verified, 0 residual PII, Live-Watcher verified, "
                 "v1.9.2 whole-file context + isolated-name + doc-keyword + folder-exclusion verified, "
              << net_rep << ").\n";
    return rc;
}

} // namespace guard
} // namespace privateshot
