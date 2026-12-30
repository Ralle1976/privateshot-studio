#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <sddl.h>
#include <wincrypt.h>
#include <bcrypt.h>
#include <unknwn.h>
#include <objidl.h>
#include <ole2.h>
#include <gdiplus.h>

#ifndef PIPE_REJECT_REMOTE_CLIENTS
#define PIPE_REJECT_REMOTE_CLIENTS 0x00000008
#endif

#pragma comment(lib, "kernel32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "crypt32.lib")

#include "diag_pipe.h"
#include "diag_pipe_answer.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

namespace privateshot {
namespace diag {

namespace {

constexpr DWORD kMaxRequestBytes = 65536;
constexpr DWORD kPipeOutBufferBytes = 262144;
constexpr DWORD kPipeInBufferBytes = 65536;
constexpr DWORD kPipeIoTimeoutMs = 5000;
constexpr const char* kDiagVersion = "3.1.0";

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

std::wstring ParentDirOfPath(const std::wstring& path) {
    size_t pos = path.find_last_of(L"\\/");
    if (pos == std::wstring::npos) return L".";
    if (pos == 2 && path.size() >= 3 && path[1] == L':') return path.substr(0, 3);
    return path.substr(0, pos);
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

void EnsureDirectoryHierarchy(const std::wstring& dir_path) {
    if (dir_path.empty() || dir_path == L".") return;
    std::wstring norm = dir_path;
    for (wchar_t& c : norm) {
        if (c == L'/') c = L'\\';
    }
    size_t pos = 0;
    if (norm.size() >= 3 && norm[1] == L':' && norm[2] == L'\\') {
        pos = 3;
    }
    while (pos < norm.size()) {
        size_t next = norm.find(L'\\', pos);
        std::wstring sub = (next == std::wstring::npos) ? norm : norm.substr(0, next);
        if (!sub.empty()) {
            CreateDirectoryW(sub.c_str(), nullptr);
        }
        if (next == std::wstring::npos) break;
        pos = next + 1;
    }
}

// A diagnostic PNG is written to a path the IPC client picked. Rules: an absolute local
// path only (no UNC, no drive-relative), the parent directory must already exist, and an
// existing file is never overwritten.
bool IsAllowedDiagnosticOutputPath(const std::wstring& path) {
    if (path.size() < 4 || path.size() > 32760) return false;
    if (path.rfind(L"\\\\", 0) == 0) return false;  // UNC path
    if (!(path.size() >= 3 && path[1] == L':' && (path[2] == L'\\' || path[2] == L'/'))) {
        return false;  // must be an absolute drive path
    }
    // No traversal components: the request must name the target file directly, so that a
    // path like "<dir>\..\..\other.png" cannot land outside the intended folder.
    size_t start = 3;
    while (start <= path.size()) {
        size_t sep = path.find_first_of(L"\\/", start);
        std::wstring comp = (sep == std::wstring::npos) ? path.substr(start) : path.substr(start, sep - start);
        if (comp == L".." || comp == L".") return false;
        if (sep == std::wstring::npos) break;
        start = sep + 1;
    }
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return false;  // never overwrite
    std::wstring parent = ParentDirOfPath(path);
    DWORD pattrs = GetFileAttributesW(parent.c_str());
    if (pattrs == INVALID_FILE_ATTRIBUTES || !(pattrs & FILE_ATTRIBUTE_DIRECTORY)) return false;
    return true;
}

// Canonicalizes a path (resolves "." and "..") without touching the file system.
std::wstring CanonicalizeLocalPath(const std::wstring& raw_path) {
    if (raw_path.empty()) return std::wstring();
    std::wstring p = raw_path;
    for (wchar_t& c : p) {
        if (c == L'/') c = L'\\';
    }
    if (p.rfind(L"\\\\?\\UNC\\", 0) == 0) {
        p = L"\\\\" + p.substr(8);
    } else if (p.rfind(L"\\\\?\\", 0) == 0) {
        p = p.substr(4);
    }
    if (p.size() == 2 && p[1] == L':') {
        p.push_back(L'\\');
    }
    DWORD needed = GetFullPathNameW(p.c_str(), 0, nullptr, nullptr);
    if (needed == 0) return std::wstring();
    std::wstring buf(static_cast<size_t>(needed) + 1, L'\0');
    DWORD len = GetFullPathNameW(p.c_str(), needed + 1, buf.data(), nullptr);
    if (len == 0 || len > needed) return std::wstring();
    buf.resize(static_cast<size_t>(len));
    while (buf.size() > 3 && buf.back() == L'\\') {
        buf.pop_back();
    }
    return buf;
}

// True when `path` is `root` itself or lies below it (component-wise, so that
// e.g. \Data does not match \Data2).
bool IsPathEqualOrInsideDir(const std::wstring& path, const std::wstring& root) {
    if (path.empty() || root.empty()) return false;
    std::wstring p = path;
    std::wstring r = root;
    for (wchar_t& c : p) {
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    }
    for (wchar_t& c : r) {
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    }
    if (p == r) {
        return true;
    }
    if (r.back() == L'\\') {
        return p.rfind(r, 0) == 0;
    }
    if (p.size() > r.size() && p[r.size()] == L'\\' && p.compare(0, r.size(), r) == 0) {
        return true;
    }
    return false;
}

bool AtomicWriteBytes(const std::wstring& dst_path, const void* data, size_t len) {
    EnsureDirectoryHierarchy(ParentDirOfPath(dst_path));
    std::wstring tmp_path = dst_path + L".tmp";
    HANDLE h = CreateFileW(
        tmp_path.c_str(),
        GENERIC_WRITE,
        0,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH,
        nullptr
    );
    if (h == INVALID_HANDLE_VALUE) {
        return false;
    }
    const uint8_t* ptr = reinterpret_cast<const uint8_t*>(data);
    size_t off = 0;
    bool ok = true;
    while (off < len) {
        DWORD chunk = static_cast<DWORD>(std::min<size_t>(len - off, 1024u * 1024u));
        DWORD written = 0;
        if (!WriteFile(h, ptr + off, chunk, &written, nullptr) || written != chunk) {
            ok = false;
            break;
        }
        off += written;
    }
    FlushFileBuffers(h);
    CloseHandle(h);
    if (!ok) {
        DeleteFileW(tmp_path.c_str());
        return false;
    }
    if (!MoveFileExW(tmp_path.c_str(), dst_path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp_path.c_str());
        return false;
    }
    return true;
}

void SecureWipeAndDeleteFileBestEffort(const std::wstring& path) {
    if (path.empty()) return;
    DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES) {
        if (attrs & FILE_ATTRIBUTE_READONLY) {
            SetFileAttributesW(path.c_str(), attrs & ~FILE_ATTRIBUTE_READONLY);
        }
        HANDLE h = CreateFileW(
            path.c_str(),
            GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH,
            nullptr
        );
        if (h != INVALID_HANDLE_VALUE) {
            LARGE_INTEGER sz{};
            if (GetFileSizeEx(h, &sz) && sz.QuadPart > 0 && sz.QuadPart <= 1024LL * 1024LL) {
                std::vector<uint8_t> zeros(static_cast<size_t>(sz.QuadPart), 0x00);
                DWORD written = 0;
                WriteFile(h, zeros.data(), static_cast<DWORD>(zeros.size()), &written, nullptr);
                FlushFileBuffers(h);
            }
            CloseHandle(h);
        }
        DeleteFileW(path.c_str());
    }
    std::wstring tmp_path = path + L".tmp";
    DeleteFileW(tmp_path.c_str());
}

bool QueryCurrentProcessUserSidString(std::wstring& out_sid) {
    out_sid.clear();
    HANDLE hToken = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &hToken) || !hToken) {
        return false;
    }
    DWORD needed = 0;
    GetTokenInformation(hToken, TokenUser, nullptr, 0, &needed);
    if (needed == 0) {
        CloseHandle(hToken);
        return false;
    }
    std::vector<uint8_t> buf(needed, 0);
    if (!GetTokenInformation(hToken, TokenUser, buf.data(), needed, &needed)) {
        CloseHandle(hToken);
        return false;
    }
    CloseHandle(hToken);

    const auto* tu = reinterpret_cast<const TOKEN_USER*>(buf.data());
    LPWSTR sid_wstr = nullptr;
    if (!ConvertSidToStringSidW(tu->User.Sid, &sid_wstr) || !sid_wstr) {
        return false;
    }
    out_sid.assign(sid_wstr);
    LocalFree(sid_wstr);
    return !out_sid.empty();
}

bool GenerateRandomHex64(std::string& out_hex64) {
    uint8_t rnd[32] = {0};
    NTSTATUS st = BCryptGenRandom(nullptr, rnd, sizeof(rnd), BCRYPT_USE_SYSTEM_PREFERRED_RNG);
    if (st != 0) {
        RtlSecureZeroMemory(rnd, sizeof(rnd));
        return false;
    }
    static const char kHex[] = "0123456789abcdef";
    out_hex64.assign(64, '0');
    for (size_t i = 0; i < 32; ++i) {
        out_hex64[i * 2 + 0] = kHex[(rnd[i] >> 4) & 0x0F];
        out_hex64[i * 2 + 1] = kHex[rnd[i] & 0x0F];
    }
    RtlSecureZeroMemory(rnd, sizeof(rnd));
    return true;
}

bool DpapiProtectBytes(const void* plain_data, size_t plain_len, std::vector<uint8_t>& out_cipher) {
    out_cipher.clear();
    if (!plain_data || plain_len == 0 || plain_len > 0x7FFFFFFFu) return false;

    DATA_BLOB in_blob{};
    in_blob.pbData = reinterpret_cast<BYTE*>(const_cast<void*>(plain_data));
    in_blob.cbData = static_cast<DWORD>(plain_len);

    DATA_BLOB out_blob{};
    BOOL ok = CryptProtectData(
        &in_blob,
        L"PrivateShot_Diag_Session_v1",
        nullptr,
        nullptr,
        nullptr,
        CRYPTPROTECT_UI_FORBIDDEN,
        &out_blob
    );
    if (!ok || !out_blob.pbData || out_blob.cbData == 0) {
        return false;
    }
    out_cipher.assign(out_blob.pbData, out_blob.pbData + out_blob.cbData);
    RtlSecureZeroMemory(out_blob.pbData, out_blob.cbData);
    LocalFree(out_blob.pbData);
    return true;
}

bool DpapiUnprotectBytes(const uint8_t* cipher_data, size_t cipher_len, std::string& out_plain) {
    out_plain.clear();
    if (!cipher_data || cipher_len == 0 || cipher_len > 0x7FFFFFFFu) return false;

    DATA_BLOB in_blob{};
    in_blob.pbData = const_cast<BYTE*>(cipher_data);
    in_blob.cbData = static_cast<DWORD>(cipher_len);

    DATA_BLOB out_blob{};
    BOOL ok = CryptUnprotectData(
        &in_blob,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        CRYPTPROTECT_UI_FORBIDDEN,
        &out_blob
    );
    if (!ok || !out_blob.pbData) {
        return false;
    }
    out_plain.assign(reinterpret_cast<const char*>(out_blob.pbData), out_blob.cbData);
    RtlSecureZeroMemory(out_blob.pbData, out_blob.cbData);
    LocalFree(out_blob.pbData);
    return true;
}

// Constant-time comparison for 64-char hex session secret (`diff |= a[i] ^ b[i]`)
bool ConstantTimeAuthMatch(const std::string& candidate, const std::string& expected_hex64) {
    if (expected_hex64.size() != 64) return false;
    uint8_t diff = (candidate.size() == 64) ? 0u : 0xFFu;
    for (size_t i = 0; i < 64; ++i) {
        uint8_t a = (i < candidate.size()) ? static_cast<uint8_t>(candidate[i]) : 0u;
        // Branchless ASCII uppercase A-F -> lowercase a-f normalization
        uint8_t is_upper_af = static_cast<uint8_t>((a >= 'A' && a <= 'F') ? 0x20u : 0x00u);
        a = static_cast<uint8_t>(a | is_upper_af);
        uint8_t b = static_cast<uint8_t>(expected_hex64[i]);
        diff |= static_cast<uint8_t>(a ^ b);
    }
    volatile uint8_t sink = diff;
    return sink == 0u;
}

// ============================================================================
// Minimal Zero-Dependency UTF-8 JSON Escaper & Flat-Object Parser
// ============================================================================
std::string JsonEscapeUtf8(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    static const char kHex[] = "0123456789abcdef";
    for (unsigned char c : s) {
        switch (c) {
            case '\"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20u) {
                    out += "\\u00";
                    out.push_back(kHex[(c >> 4) & 0x0F]);
                    out.push_back(kHex[c & 0x0F]);
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    return out;
}

std::string JsonEscapeWide(const std::wstring& w) {
    return JsonEscapeUtf8(WideToUtf8(w));
}

std::string FormatFloatJson(float v) {
    if (!std::isfinite(v)) return "0.0";
    char buf[64] = {0};
    std::snprintf(buf, sizeof(buf), "%.4f", static_cast<double>(v));
    return std::string(buf);
}

struct JsonFlatRequest {
    std::unordered_map<std::string, std::string> strings;
    std::unordered_map<std::string, int64_t> ints;
    std::unordered_map<std::string, uint64_t> uints;
    std::unordered_map<std::string, bool> bools;

    ~JsonFlatRequest() {
        for (auto& kv : strings) {
            SecureZeroString(kv.second);
        }
    }

    std::string GetString(const char* key, const std::string& def = "") const {
        auto it = strings.find(key);
        return (it != strings.end()) ? it->second : def;
    }

    int64_t GetInt(const char* key, int64_t def = 0) const {
        auto it = ints.find(key);
        if (it != ints.end()) return it->second;
        auto it_s = strings.find(key);
        if (it_s != strings.end() && !it_s->second.empty()) {
            return std::strtoll(it_s->second.c_str(), nullptr, 10);
        }
        return def;
    }

    uint64_t GetUInt(const char* key, uint64_t def = 0) const {
        auto it = uints.find(key);
        if (it != uints.end()) return it->second;
        auto it_i = ints.find(key);
        if (it_i != ints.end() && it_i->second >= 0) return static_cast<uint64_t>(it_i->second);
        auto it_s = strings.find(key);
        if (it_s != strings.end() && !it_s->second.empty()) {
            return std::strtoull(it_s->second.c_str(), nullptr, 10);
        }
        return def;
    }
};

void AppendCodepointUtf8(uint32_t cp, std::string& out) {
    if (cp <= 0x7Fu) {
        out.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FFu) {
        out.push_back(static_cast<char>(0xC0u | ((cp >> 6) & 0x1Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0xFFFFu) {
        out.push_back(static_cast<char>(0xE0u | ((cp >> 12) & 0x0Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    } else if (cp <= 0x10FFFFu) {
        out.push_back(static_cast<char>(0xF0u | ((cp >> 18) & 0x07u)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 12) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | ((cp >> 6) & 0x3Fu)));
        out.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
    }
}

bool ParseHex4(const std::string& s, size_t pos, uint32_t& out_val) {
    if (pos + 4 > s.size()) return false;
    uint32_t v = 0;
    for (size_t i = 0; i < 4; ++i) {
        char c = s[pos + i];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= static_cast<uint32_t>(c - '0');
        else if (c >= 'a' && c <= 'f') v |= static_cast<uint32_t>(10 + (c - 'a'));
        else if (c >= 'A' && c <= 'F') v |= static_cast<uint32_t>(10 + (c - 'A'));
        else return false;
    }
    out_val = v;
    return true;
}

void SkipJsonWs(const std::string& s, size_t& i) {
    // Also skip leading UTF-8 BOM if present
    if (i == 0 && s.size() >= 3 &&
        static_cast<unsigned char>(s[0]) == 0xEFu &&
        static_cast<unsigned char>(s[1]) == 0xBBu &&
        static_cast<unsigned char>(s[2]) == 0xBFu) {
        i = 3;
    }
    while (i < s.size()) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ++i;
        else break;
    }
}

bool ParseJsonStringValue(const std::string& s, size_t& i, std::string& out) {
    out.clear();
    if (i >= s.size() || s[i] != '\"') return false;
    ++i;
    while (i < s.size()) {
        char c = s[i++];
        if (c == '\"') return true;
        if (c == '\\') {
            if (i >= s.size()) return false;
            char esc = s[i++];
            switch (esc) {
                case '\"': out.push_back('\"'); break;
                case '\\': out.push_back('\\'); break;
                case '/':  out.push_back('/'); break;
                case 'b':  out.push_back('\b'); break;
                case 'f':  out.push_back('\f'); break;
                case 'n':  out.push_back('\n'); break;
                case 'r':  out.push_back('\r'); break;
                case 't':  out.push_back('\t'); break;
                case 'u': {
                    uint32_t u1 = 0;
                    if (!ParseHex4(s, i, u1)) return false;
                    i += 4;
                    if (u1 >= 0xD800u && u1 <= 0xDBFFu && i + 6 <= s.size() && s[i] == '\\' && s[i + 1] == 'u') {
                        uint32_t u2 = 0;
                        if (ParseHex4(s, i + 2, u2) && u2 >= 0xDC00u && u2 <= 0xDFFFu) {
                            i += 6;
                            uint32_t cp = 0x10000u + (((u1 - 0xD800u) << 10) | (u2 - 0xDC00u));
                            AppendCodepointUtf8(cp, out);
                            break;
                        }
                    }
                    AppendCodepointUtf8(u1, out);
                    break;
                }
                default:
                    out.push_back(esc);
                    break;
            }
        } else {
            out.push_back(c);
        }
    }
    return false;
}

bool SkipNestedJsonValue(const std::string& s, size_t& i, int depth = 0) {
    if (depth > 32) return false;
    SkipJsonWs(s, i);
    if (i >= s.size()) return false;
    char c = s[i];
    if (c == '\"') {
        std::string dummy;
        return ParseJsonStringValue(s, i, dummy);
    }
    if (c == '{') {
        ++i;
        SkipJsonWs(s, i);
        if (i < s.size() && s[i] == '}') {
            ++i;
            return true;
        }
        while (i < s.size()) {
            std::string k;
            SkipJsonWs(s, i);
            if (!ParseJsonStringValue(s, i, k)) return false;
            SkipJsonWs(s, i);
            if (i >= s.size() || s[i] != ':') return false;
            ++i;
            if (!SkipNestedJsonValue(s, i, depth + 1)) return false;
            SkipJsonWs(s, i);
            if (i < s.size() && s[i] == ',') {
                ++i;
                continue;
            }
            if (i < s.size() && s[i] == '}') {
                ++i;
                return true;
            }
            return false;
        }
        return false;
    }
    if (c == '[') {
        ++i;
        SkipJsonWs(s, i);
        if (i < s.size() && s[i] == ']') {
            ++i;
            return true;
        }
        while (i < s.size()) {
            if (!SkipNestedJsonValue(s, i, depth + 1)) return false;
            SkipJsonWs(s, i);
            if (i < s.size() && s[i] == ',') {
                ++i;
                continue;
            }
            if (i < s.size() && s[i] == ']') {
                ++i;
                return true;
            }
            return false;
        }
        return false;
    }
    while (i < s.size()) {
        char ch = s[i];
        if (ch == ',' || ch == '}' || ch == ']' || ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') break;
        ++i;
    }
    return true;
}

bool ParseFlatJsonObject(const std::string& raw, JsonFlatRequest& out_req) {
    size_t i = 0;
    SkipJsonWs(raw, i);
    if (i >= raw.size() || raw[i] != '{') return false;
    ++i;
    SkipJsonWs(raw, i);
    if (i < raw.size() && raw[i] == '}') {
        ++i;
        return true;
    }

    while (i < raw.size()) {
        SkipJsonWs(raw, i);
        std::string key;
        if (!ParseJsonStringValue(raw, i, key)) return false;
        SkipJsonWs(raw, i);
        if (i >= raw.size() || raw[i] != ':') return false;
        ++i;
        SkipJsonWs(raw, i);
        if (i >= raw.size()) return false;

        char vc = raw[i];
        if (vc == '\"') {
            std::string val;
            if (!ParseJsonStringValue(raw, i, val)) return false;
            out_req.strings[key] = std::move(val);
        } else if (vc == 't' && raw.compare(i, 4, "true") == 0) {
            out_req.bools[key] = true;
            i += 4;
        } else if (vc == 'f' && raw.compare(i, 5, "false") == 0) {
            out_req.bools[key] = false;
            i += 5;
        } else if (vc == 'n' && raw.compare(i, 4, "null") == 0) {
            i += 4;
        } else if (vc == '-' || (vc >= '0' && vc <= '9')) {
            size_t start = i;
            while (i < raw.size()) {
                char nc = raw[i];
                if ((nc >= '0' && nc <= '9') || nc == '-' || nc == '+' || nc == '.' || nc == 'e' || nc == 'E') {
                    ++i;
                } else {
                    break;
                }
            }
            std::string num_s = raw.substr(start, i - start);
            if (!num_s.empty()) {
                if (num_s[0] == '-') {
                    out_req.ints[key] = std::strtoll(num_s.c_str(), nullptr, 10);
                } else {
                    uint64_t uv = std::strtoull(num_s.c_str(), nullptr, 10);
                    out_req.uints[key] = uv;
                    if (uv <= 0x7FFFFFFFFFFFFFFFULL) {
                        out_req.ints[key] = static_cast<int64_t>(uv);
                    }
                }
            }
        } else {
            if (!SkipNestedJsonValue(raw, i, 0)) return false;
        }

        SkipJsonWs(raw, i);
        if (i < raw.size() && raw[i] == ',') {
            ++i;
            continue;
        }
        if (i < raw.size() && raw[i] == '}') {
            ++i;
            return true;
        }
        return false;
    }
    return false;
}

bool HasCompleteJsonLineOrObject(const std::string& buf) {
    if (buf.find('\n') != std::string::npos) return true;
    size_t i = 0;
    SkipJsonWs(buf, i);
    if (i >= buf.size() || buf[i] != '{') return false;
    int depth = 0;
    bool in_str = false;
    bool esc = false;
    for (; i < buf.size(); ++i) {
        char c = buf[i];
        if (in_str) {
            if (esc) {
                esc = false;
            } else if (c == '\\') {
                esc = true;
            } else if (c == '\"') {
                in_str = false;
            }
        } else {
            if (c == '\"') {
                in_str = true;
            } else if (c == '{') {
                ++depth;
            } else if (c == '}') {
                --depth;
                if (depth == 0) return true;
            }
        }
    }
    return false;
}

// ============================================================================
// GDI+ Semi-Transparent Diagnostic Overlay PNG Renderer
// ============================================================================
bool GetPngEncoderClsid(CLSID* out_clsid) {
    EnsureGdiplusStarted();
    UINT num = 0, bytes = 0;
    Gdiplus::GetImageEncodersSize(&num, &bytes);
    if (num == 0 || bytes == 0) return false;
    std::vector<uint8_t> buf(bytes);
    auto* info = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buf.data());
    if (Gdiplus::GetImageEncoders(num, bytes, info) != Gdiplus::Ok) return false;
    for (UINT i = 0; i < num; ++i) {
        if (info[i].MimeType && _wcsicmp(info[i].MimeType, L"image/png") == 0) {
            *out_clsid = info[i].Clsid;
            return true;
        }
    }
    return false;
}

bool RenderDiagnosticOverlayPngAndZero(
    std::vector<uint8_t>& bgra_copy,
    int w,
    int h,
    const std::vector<PS_Region>& regions,
    const std::wstring& out_png_path
) {
    if (w <= 0 || h <= 0 || out_png_path.empty() ||
        bgra_copy.size() < static_cast<size_t>(w) * static_cast<size_t>(h) * 4u) {
        InferenceEngine::SecureZeroAndVerify(bgra_copy);
        return false;
    }
    if (!IsAllowedDiagnosticOutputPath(out_png_path)) {
        InferenceEngine::SecureZeroAndVerify(bgra_copy);
        return false;
    }

    EnsureGdiplusStarted();

    // Ensure opaque base alpha before drawing semi-transparent overlays
    const size_t n_px = static_cast<size_t>(w) * static_cast<size_t>(h);
    for (size_t i = 0; i < n_px; ++i) {
        bgra_copy[i * 4u + 3u] = 255u;
    }

    CLSID png_clsid{};
    if (!GetPngEncoderClsid(&png_clsid)) {
        InferenceEngine::SecureZeroAndVerify(bgra_copy);
        return false;
    }

    bool saved_ok = false;
    // Unique temporary name: a predictable "<target>.tmp" could be pre-created by another
    // process (symlink or hard link) and would then be written through.
    std::string rnd_hex;
    if (!GenerateRandomHex64(rnd_hex)) {
        InferenceEngine::SecureZeroAndVerify(bgra_copy);
        return false;
    }
    std::wstring tmp_png = out_png_path + L".tmp." + Utf8ToWide(rnd_hex);
    {
        Gdiplus::Bitmap bmp(w, h, w * 4, PixelFormat32bppARGB, bgra_copy.data());
        {
            Gdiplus::Graphics g(&bmp);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

            Gdiplus::FontFamily fam_segoe(L"Segoe UI");
            const Gdiplus::FontFamily* fam = fam_segoe.IsAvailable()
                ? &fam_segoe
                : Gdiplus::FontFamily::GenericSansSerif();
            Gdiplus::Font label_font(fam, 11.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::SolidBrush white_text(Gdiplus::Color(255, 255, 255, 255));

            for (const auto& r : regions) {
                int rx1 = std::max(0, r.x - 2);
                int ry1 = std::max(0, r.y - 2);
                int rx2 = std::min(w, r.x + r.w + 2);
                int ry2 = std::min(h, r.y + r.h + 2);
                int rw = rx2 - rx1;
                int rh = ry2 - ry1;
                if (rw <= 0 || rh <= 0) continue;

                Gdiplus::Color fill_col(70, 235, 55, 55);
                Gdiplus::Color border_col(235, 235, 55, 55);
                Gdiplus::Color badge_col(220, 205, 38, 38);
                bool dotted = false;

                if (r.action == "REDACT") {
                    fill_col = Gdiplus::Color(70, 235, 55, 55);
                    border_col = Gdiplus::Color(240, 235, 55, 55);
                    badge_col = Gdiplus::Color(225, 205, 38, 38);
                } else if (r.action == "REVIEW") {
                    fill_col = Gdiplus::Color(70, 245, 190, 35);
                    border_col = Gdiplus::Color(240, 235, 175, 15);
                    badge_col = Gdiplus::Color(225, 180, 120, 0);
                } else {
                    fill_col = Gdiplus::Color(45, 45, 190, 95);
                    border_col = Gdiplus::Color(230, 40, 180, 85);
                    badge_col = Gdiplus::Color(220, 32, 145, 68);
                    dotted = true;
                }

                Gdiplus::SolidBrush fill_brush(fill_col);
                Gdiplus::Pen border_pen(border_col, 2.0f);
                if (dotted) {
                    border_pen.SetDashStyle(Gdiplus::DashStyleDot);
                }

                g.FillRectangle(&fill_brush, rx1, ry1, rw, rh);
                g.DrawRectangle(&border_pen, rx1, ry1, rw, rh);

                std::string dt_str = r.data_type.empty() ? r.action : r.data_type;
                std::wstring lbl = Utf8ToWide(dt_str);
                if (!lbl.empty()) {
                    Gdiplus::RectF mbox{};
                    g.MeasureString(lbl.c_str(), -1, &label_font, Gdiplus::PointF(0.0f, 0.0f), &mbox);
                    float bw = std::max(24.0f, mbox.Width + 6.0f);
                    float bh = std::max(14.0f, mbox.Height + 2.0f);
                    float bx = static_cast<float>(rx1);
                    if (bx + bw > static_cast<float>(w)) {
                        bx = std::max(0.0f, static_cast<float>(w) - bw);
                    }
                    float by = (static_cast<float>(ry1) >= bh + 1.0f)
                        ? (static_cast<float>(ry1) - bh - 1.0f)
                        : static_cast<float>(ry1);

                    Gdiplus::SolidBrush badge_brush(badge_col);
                    g.FillRectangle(&badge_brush, bx, by, bw, bh);
                    g.DrawString(lbl.c_str(), -1, &label_font, Gdiplus::PointF(bx + 3.0f, by + 1.0f), &white_text);
                }
            }
            g.Flush(Gdiplus::FlushIntentionSync);
        }

        if (bmp.Save(tmp_png.c_str(), &png_clsid, nullptr) == Gdiplus::Ok) {
            // No MOVEFILE_REPLACE_EXISTING: an existing target file is never overwritten.
            if (MoveFileExW(tmp_png.c_str(), out_png_path.c_str(), MOVEFILE_WRITE_THROUGH)) {
                saved_ok = true;
            } else {
                DeleteFileW(tmp_png.c_str());
            }
        } else {
            DeleteFileW(tmp_png.c_str());
        }
    }

    InferenceEngine::SecureZeroAndVerify(bgra_copy);
    return saved_ok;
}

// ============================================================================
// JSON Serialization Helpers for Tokens, Regions & Guard Findings
// ============================================================================
const char* GuardKindToStr(guard::GuardFileKind k) {
    switch (k) {
        case guard::GuardFileKind::IMAGE: return "IMAGE";
        case guard::GuardFileKind::PDF:   return "PDF";
        case guard::GuardFileKind::MSG:   return "MSG";
        case guard::GuardFileKind::EML:   return "EML";
        default:                          return "IMAGE";
    }
}

const char* GuardStatusToStr(guard::GuardItemStatus st) {
    switch (st) {
        case guard::GuardItemStatus::OPEN:              return "OPEN";
        case guard::GuardItemStatus::REDACTED_REPLACED: return "REDACTED_REPLACED";
        case guard::GuardItemStatus::IGNORED:           return "IGNORED";
        case guard::GuardItemStatus::DELETED:           return "DELETED";
        case guard::GuardItemStatus::ERROR_STATE:       return "ERROR_STATE";
        default:                                        return "OPEN";
    }
}

const char* GuardFilterModeToStr(guard::GuardFilterMode m) {
    switch (m) {
        case guard::GuardFilterMode::CONTEXT_GDPR:  return "CONTEXT_GDPR";
        case guard::GuardFilterMode::HARD_PII_ONLY: return "HARD_PII_ONLY";
        case guard::GuardFilterMode::ALL_FINDINGS:  return "ALL_FINDINGS";
        default:                                    return "CONTEXT_GDPR";
    }
}

void AppendTokensJson(std::ostringstream& oss, const std::vector<PS_Token>& tokens) {
    oss << "[";
    for (size_t i = 0; i < tokens.size(); ++i) {
        if (i > 0) oss << ",";
        const auto& t = tokens[i];
        oss << "{\"id\":" << t.id
            << ",\"x\":" << t.x
            << ",\"y\":" << t.y
            << ",\"w\":" << t.w
            << ",\"h\":" << t.h
            << ",\"confidence\":" << FormatFloatJson(t.confidence)
            << ",\"line_id\":" << t.line_id
            << ",\"block_id\":" << t.block_id << "}";
    }
    oss << "]";
}

// Coordinates, type, action and confidence. The recognized text stays in the process,
// and so does the reason: two rules of the engine quote the words they recognized.
void AppendRegionsJson(std::ostringstream& oss, const std::vector<PS_Region>& regions) {
    oss << "[";
    for (size_t i = 0; i < regions.size(); ++i) {
        if (i > 0) oss << ",";
        const auto& r = regions[i];
        oss << "{\"id\":" << r.id
            << ",\"x\":" << r.x
            << ",\"y\":" << r.y
            << ",\"w\":" << r.w
            << ",\"h\":" << r.h
            << ",\"data_type\":\"" << JsonEscapeUtf8(r.data_type) << "\""
            << ",\"action\":\"" << JsonEscapeUtf8(r.action) << "\""
            << ",\"confidence\":" << FormatFloatJson(r.confidence) << "}";
    }
    oss << "]";
}

// ============================================================================
// Named Pipe Creation & Overlapped I/O Helpers
// ============================================================================
HANDLE CreateUserRestrictedPipeInstance(const std::wstring& pipe_name, PSECURITY_DESCRIPTOR pSD) {
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.lpSecurityDescriptor = pSD;
    sa.bInheritHandle = FALSE;

    return CreateNamedPipeW(
        pipe_name.c_str(),
        PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED,
        PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
        16,
        kPipeOutBufferBytes,
        kPipeInBufferBytes,
        1000,
        &sa
    );
}

enum class PipeConnectResult { CONNECTED, STOPPED, FAILED };

PipeConnectResult WaitPipeConnectOverlapped(HANDLE hPipe, HANDLE stop_event, HANDLE io_event) {
    ResetEvent(io_event);
    OVERLAPPED ov{};
    ov.hEvent = io_event;

    if (ConnectNamedPipe(hPipe, &ov)) {
        return PipeConnectResult::CONNECTED;
    }
    DWORD err = GetLastError();
    if (err == ERROR_PIPE_CONNECTED) {
        return PipeConnectResult::CONNECTED;
    }
    if (err != ERROR_IO_PENDING) {
        return PipeConnectResult::FAILED;
    }

    HANDLE waits[2] = { stop_event, io_event };
    DWORD wr = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
    if (wr == WAIT_OBJECT_0) {
        CancelIoEx(hPipe, &ov);
        DWORD dummy = 0;
        GetOverlappedResult(hPipe, &ov, &dummy, TRUE);
        return PipeConnectResult::STOPPED;
    }
    if (wr != WAIT_OBJECT_0 + 1) {
        CancelIoEx(hPipe, &ov);
        DWORD dummy = 0;
        GetOverlappedResult(hPipe, &ov, &dummy, TRUE);
        return PipeConnectResult::FAILED;
    }

    DWORD dummy = 0;
    if (!GetOverlappedResult(hPipe, &ov, &dummy, FALSE)) {
        DWORD gerr = GetLastError();
        if (gerr == ERROR_PIPE_CONNECTED) return PipeConnectResult::CONNECTED;
        return PipeConnectResult::FAILED;
    }
    return PipeConnectResult::CONNECTED;
}

bool ReadPipeRequestLineOverlapped(HANDLE hPipe, HANDLE stop_event, HANDLE io_event, std::string& out_req) {
    out_req.clear();
    std::vector<char> chunk(kMaxRequestBytes, '\0');
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(kPipeIoTimeoutMs);

    while (out_req.size() < kMaxRequestBytes) {
        auto now = std::chrono::steady_clock::now();
        if (now >= deadline) {
            RtlSecureZeroMemory(chunk.data(), chunk.size());
            return false;
        }
        DWORD rem_ms = static_cast<DWORD>(
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count()
        );
        if (rem_ms == 0) rem_ms = 1;

        ResetEvent(io_event);
        OVERLAPPED ov{};
        ov.hEvent = io_event;

        DWORD got = 0;
        BOOL ok = ReadFile(hPipe, chunk.data(), static_cast<DWORD>(chunk.size()), &got, &ov);
        DWORD err = ok ? ERROR_SUCCESS : GetLastError();

        if (!ok && err == ERROR_IO_PENDING) {
            HANDLE waits[2] = { stop_event, io_event };
            DWORD wr = WaitForMultipleObjects(2, waits, FALSE, rem_ms);
            if (wr != WAIT_OBJECT_0 + 1) {
                CancelIoEx(hPipe, &ov);
                DWORD dummy = 0;
                GetOverlappedResult(hPipe, &ov, &dummy, TRUE);
                RtlSecureZeroMemory(chunk.data(), chunk.size());
                return false;
            }
            if (!GetOverlappedResult(hPipe, &ov, &got, FALSE)) {
                err = GetLastError();
            } else {
                err = ERROR_SUCCESS;
            }
        }

        if (got > 0) {
            size_t can_take = std::min<size_t>(got, kMaxRequestBytes - out_req.size());
            out_req.append(chunk.data(), can_take);
            if (got > can_take) {
                // Exceeded 64 KB cap
                RtlSecureZeroMemory(chunk.data(), chunk.size());
                SecureZeroString(out_req);
                return false;
            }
        }

        if (err == ERROR_MORE_DATA) {
            continue;
        }
        if (err != ERROR_SUCCESS) {
            break;
        }
        if (HasCompleteJsonLineOrObject(out_req)) {
            break;
        }
    }

    RtlSecureZeroMemory(chunk.data(), chunk.size());
    size_t nl = out_req.find('\n');
    if (nl != std::string::npos) {
        out_req.resize(nl);
    }
    while (!out_req.empty() && (out_req.back() == '\r' || out_req.back() == ' ' || out_req.back() == '\t')) {
        out_req.pop_back();
    }
    return !out_req.empty();
}

bool WritePipeAllOverlapped(HANDLE hPipe, HANDLE stop_event, HANDLE io_event, const std::string& data) {
    size_t off = 0;
    while (off < data.size()) {
        DWORD to_write = static_cast<DWORD>(std::min<size_t>(data.size() - off, kPipeOutBufferBytes));
        ResetEvent(io_event);
        OVERLAPPED ov{};
        ov.hEvent = io_event;

        DWORD written = 0;
        BOOL ok = WriteFile(hPipe, data.data() + off, to_write, &written, &ov);
        if (!ok) {
            DWORD err = GetLastError();
            if (err != ERROR_IO_PENDING) return false;
            HANDLE waits[2] = { stop_event, io_event };
            DWORD wr = WaitForMultipleObjects(2, waits, FALSE, kPipeIoTimeoutMs);
            if (wr != WAIT_OBJECT_0 + 1) {
                CancelIoEx(hPipe, &ov);
                DWORD dummy = 0;
                GetOverlappedResult(hPipe, &ov, &dummy, TRUE);
                return false;
            }
            if (!GetOverlappedResult(hPipe, &ov, &written, FALSE)) {
                return false;
            }
        }
        if (written == 0) return false;
        off += written;
    }
    return true;
}

} // namespace

// ============================================================================
// SecureDiagPipeServer::Impl
// ============================================================================
struct SecureDiagPipeServer::Impl {
    mutable std::mutex mu_;
    std::atomic<bool> running_{false};
    std::atomic<bool> stop_requested_{false};
    std::atomic<uint64_t> handled_requests_{0};

    InferenceEngine* eng_ = nullptr;
    guard::FileGuardController* guard_ctrl_ = nullptr;
    FnCaptureEditorSnapshot editor_cb_;

    std::wstring config_dir_;
    std::wstring dpapi_path_;
    std::wstring info_path_;
    std::wstring user_sid_;
    std::wstring pipe_name_;
    std::string auth_hex_;

    PSECURITY_DESCRIPTOR pSD_ = nullptr;
    HANDLE stop_event_ = nullptr;
    HANDLE worker_done_event_ = nullptr;
    std::thread worker_thread_;

    ~Impl() {
        Stop();
    }

    void CleanupSessionArtifactsAndMemory() {
        SecureZeroString(auth_hex_);
        SecureWipeAndDeleteFileBestEffort(dpapi_path_);
        SecureWipeAndDeleteFileBestEffort(info_path_);
        if (pSD_) {
            LocalFree(pSD_);
            pSD_ = nullptr;
        }
        if (stop_event_) {
            CloseHandle(stop_event_);
            stop_event_ = nullptr;
        }
        if (worker_done_event_) {
            CloseHandle(worker_done_event_);
            worker_done_event_ = nullptr;
        }
    }

    bool Start(
        InferenceEngine* eng,
        guard::FileGuardController* guard_ctrl,
        FnCaptureEditorSnapshot editor_cb,
        const std::wstring& config_dir,
        const std::wstring& pipe_suffix
    ) {
        Stop();

        std::wstring sid;
        if (!QueryCurrentProcessUserSidString(sid)) {
            return false;
        }

        std::wstring sddl = L"D:P(A;;GA;;;" + sid + L")";
        PSECURITY_DESCRIPTOR psd = nullptr;
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &psd, nullptr) || !psd) {
            return false;
        }

        std::string secret_hex;
        if (!GenerateRandomHex64(secret_hex)) {
            LocalFree(psd);
            return false;
        }

        std::vector<uint8_t> dpapi_cipher;
        if (!DpapiProtectBytes(secret_hex.data(), secret_hex.size(), dpapi_cipher)) {
            SecureZeroString(secret_hex);
            LocalFree(psd);
            return false;
        }

        std::wstring cfg = config_dir;
        if (cfg.empty() && eng) {
            cfg = ParentDirOfPath(eng->GetHeuristicsDbPath());
        }
        if (cfg.empty()) {
            cfg = L".";
        }
        EnsureDirectoryHierarchy(cfg);

        std::wstring dpapi_file = JoinWinPath(cfg, L"diag_session.dpapi");
        std::wstring info_file = JoinWinPath(cfg, L"diag_pipe.info");
        std::wstring pname = L"\\\\.\\pipe\\PrivateShot_Diag_" + sid + pipe_suffix;

        if (!AtomicWriteBytes(dpapi_file, dpapi_cipher.data(), dpapi_cipher.size())) {
            InferenceEngine::SecureZeroAndVerify(dpapi_cipher);
            SecureZeroString(secret_hex);
            LocalFree(psd);
            return false;
        }
        InferenceEngine::SecureZeroAndVerify(dpapi_cipher);

        std::ostringstream info_oss;
        info_oss << "{\n"
                 << "  \"pipe\": \"" << JsonEscapeWide(pname) << "\",\n"
                 << "  \"pipe_name\": \"" << JsonEscapeWide(pname) << "\",\n"
                 << "  \"sid\": \"" << JsonEscapeWide(sid) << "\",\n"
                 << "  \"pid\": " << GetCurrentProcessId() << ",\n"
                 << "  \"version\": \"" << kDiagVersion << "\",\n"
                 << "  \"dpapi_file\": \"diag_session.dpapi\"\n"
                 << "}\n";
        std::string info_json = info_oss.str();
        if (!AtomicWriteBytes(info_file, info_json.data(), info_json.size())) {
            SecureWipeAndDeleteFileBestEffort(dpapi_file);
            SecureZeroString(secret_hex);
            LocalFree(psd);
            return false;
        }

        HANDLE hStop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        HANDLE hDone = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!hStop || !hDone) {
            if (hStop) CloseHandle(hStop);
            if (hDone) CloseHandle(hDone);
            SecureWipeAndDeleteFileBestEffort(dpapi_file);
            SecureWipeAndDeleteFileBestEffort(info_file);
            SecureZeroString(secret_hex);
            LocalFree(psd);
            return false;
        }

        HANDLE hInitialPipe = CreateUserRestrictedPipeInstance(pname, psd);
        if (hInitialPipe == INVALID_HANDLE_VALUE) {
            CloseHandle(hStop);
            CloseHandle(hDone);
            SecureWipeAndDeleteFileBestEffort(dpapi_file);
            SecureWipeAndDeleteFileBestEffort(info_file);
            SecureZeroString(secret_hex);
            LocalFree(psd);
            return false;
        }

        {
            std::lock_guard<std::mutex> lk(mu_);
            eng_ = eng;
            guard_ctrl_ = guard_ctrl;
            editor_cb_ = std::move(editor_cb);
            config_dir_ = cfg;
            dpapi_path_ = dpapi_file;
            info_path_ = info_file;
            user_sid_ = sid;
            pipe_name_ = pname;
            auth_hex_ = std::move(secret_hex);
            pSD_ = psd;
            stop_event_ = hStop;
            worker_done_event_ = hDone;
            handled_requests_.store(0);
            stop_requested_.store(false);
            running_.store(true);
            worker_thread_ = std::thread([this, hInitialPipe]() {
                ServerLoop(hInitialPipe);
            });
        }
        return true;
    }

    void Stop() {
        stop_requested_.store(true);
        HANDLE hStop = nullptr;
        HANDLE hDone = nullptr;
        std::thread th;
        {
            std::lock_guard<std::mutex> lk(mu_);
            hStop = stop_event_;
            hDone = worker_done_event_;
            if (worker_thread_.joinable()) {
                th = std::move(worker_thread_);
            }
        }
        if (hStop) {
            SetEvent(hStop);
        }
        if (th.joinable()) {
            // Pump pending cross-thread SendMessageW calls while waiting so UI-thread Stop() cannot deadlock editor_cb
            if (hDone) {
                auto wait_start = std::chrono::steady_clock::now();
                while (true) {
                    DWORD wr = MsgWaitForMultipleObjects(1, &hDone, FALSE, 25, QS_SENDMESSAGE);
                    if (wr == WAIT_OBJECT_0) break;
                    if (wr == WAIT_OBJECT_0 + 1) {
                        MSG msg{};
                        PeekMessageW(&msg, nullptr, 0, 0, PM_NOREMOVE);
                    }
                    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - wait_start
                    ).count();
                    if (elapsed > 150) {
                        HANDLE hThread = static_cast<HANDLE>(th.native_handle());
                        if (hThread) {
                            CancelSynchronousIo(hThread);
                        }
                    }
                    if (elapsed > 6000) break;
                }
            }
            th.join();
        }

        {
            std::lock_guard<std::mutex> lk(mu_);
            running_.store(false);
            CleanupSessionArtifactsAndMemory();
        }
    }

    void ServerLoop(HANDLE hFirstPipe) {
        ScopedComInit com;
        HANDLE io_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        HANDLE hCurrent = hFirstPipe;

        if (!io_event) {
            if (hCurrent != INVALID_HANDLE_VALUE) CloseHandle(hCurrent);
            running_.store(false);
            if (worker_done_event_) SetEvent(worker_done_event_);
            return;
        }

        while (!stop_requested_.load()) {
            if (hCurrent == INVALID_HANDLE_VALUE) {
                std::wstring pname;
                PSECURITY_DESCRIPTOR psd = nullptr;
                {
                    std::lock_guard<std::mutex> lk(mu_);
                    pname = pipe_name_;
                    psd = pSD_;
                }
                hCurrent = CreateUserRestrictedPipeInstance(pname, psd);
                if (hCurrent == INVALID_HANDLE_VALUE) {
                    if (WaitForSingleObject(stop_event_, 50) == WAIT_OBJECT_0) break;
                    continue;
                }
            }

            PipeConnectResult cr = WaitPipeConnectOverlapped(hCurrent, stop_event_, io_event);
            if (cr == PipeConnectResult::STOPPED || stop_requested_.load()) {
                CloseHandle(hCurrent);
                hCurrent = INVALID_HANDLE_VALUE;
                break;
            }
            if (cr == PipeConnectResult::FAILED) {
                CloseHandle(hCurrent);
                hCurrent = INVALID_HANDLE_VALUE;
                continue;
            }

            // Immediately create standby pipe instance so subsequent clients never see ERROR_FILE_NOT_FOUND
            HANDLE hNext = INVALID_HANDLE_VALUE;
            {
                std::wstring pname;
                PSECURITY_DESCRIPTOR psd = nullptr;
                {
                    std::lock_guard<std::mutex> lk(mu_);
                    pname = pipe_name_;
                    psd = pSD_;
                }
                if (!stop_requested_.load() && psd) {
                    hNext = CreateUserRestrictedPipeInstance(pname, psd);
                }
            }

            std::string raw_req;
            if (ReadPipeRequestLineOverlapped(hCurrent, stop_event_, io_event, raw_req) && !stop_requested_.load()) {
                std::string resp = ProcessRequestJson(raw_req);
                SecureZeroString(raw_req);
                // Block N: an answer that carries text, a picture or a path does not leave the process.
                if (AnswerCarriesContent(resp) != nullptr) {
                    SecureZeroString(resp);
                    resp = "{\"ok\":false,\"error\":\"answer_blocked\"}";
                }
                resp.push_back('\n');
                if (WritePipeAllOverlapped(hCurrent, stop_event_, io_event, resp)) {
                    FlushFileBuffers(hCurrent);
                }
                SecureZeroString(resp);
            } else {
                SecureZeroString(raw_req);
            }

            DisconnectNamedPipe(hCurrent);
            CloseHandle(hCurrent);
            hCurrent = hNext;
        }

        if (hCurrent != INVALID_HANDLE_VALUE) {
            CloseHandle(hCurrent);
        }
        CloseHandle(io_event);
        running_.store(false);
        if (worker_done_event_) {
            SetEvent(worker_done_event_);
        }
    }

    std::string ProcessRequestJson(const std::string& raw_req) {
        JsonFlatRequest req;
        if (!ParseFlatJsonObject(raw_req, req)) {
            return "{\"ok\":false,\"error\":\"invalid_json\"}";
        }

        std::string expected_auth;
        std::wstring pname;
        guard::FileGuardController* guard_ctrl = nullptr;
        FnCaptureEditorSnapshot editor_cb;
        {
            std::lock_guard<std::mutex> lk(mu_);
            expected_auth = auth_hex_;
            pname = pipe_name_;
            guard_ctrl = guard_ctrl_;
            editor_cb = editor_cb_;
        }

        std::string cand_auth = req.GetString("auth");
        bool auth_ok = ConstantTimeAuthMatch(cand_auth, expected_auth);
        SecureZeroString(cand_auth);
        SecureZeroString(expected_auth);
        if (!auth_ok) {
            return "{\"ok\":false,\"error\":\"unauthorized\"}";
        }

        const uint64_t req_num = handled_requests_.fetch_add(1) + 1;
        std::string cmd = req.GetString("cmd");

        if (cmd == "ping") {
            std::ostringstream oss;
            oss << "{\"ok\":true,\"version\":\"" << kDiagVersion << "\""
                << ",\"pipe\":\"" << JsonEscapeWide(pname) << "\""
                << ",\"pid\":" << GetCurrentProcessId()
                << ",\"handled_requests\":" << req_num << "}";
            return oss.str();
        }

        if (cmd == "status") {
            guard::GuardProgress gp{};
            guard::GuardFilterMode fmode = guard::GuardFilterMode::CONTEXT_GDPR;
            std::vector<std::wstring> roots;
            std::vector<std::wstring> excluded;
            size_t cnt_total = 0, cnt_open = 0, cnt_replaced = 0, cnt_ignored = 0, cnt_deleted = 0, cnt_err = 0;

            if (guard_ctrl) {
                gp = guard_ctrl->GetProgress();
                fmode = guard_ctrl->GetFilterMode();
                roots = guard_ctrl->GetWatchedRoots();
                excluded = guard_ctrl->GetExcludedFolders();
                auto snap_findings = guard_ctrl->GetFindingsSnapshot();
                cnt_total = snap_findings.size();
                for (const auto& f : snap_findings) {
                    switch (f.status) {
                        case guard::GuardItemStatus::OPEN:              ++cnt_open; break;
                        case guard::GuardItemStatus::REDACTED_REPLACED: ++cnt_replaced; break;
                        case guard::GuardItemStatus::IGNORED:           ++cnt_ignored; break;
                        case guard::GuardItemStatus::DELETED:           ++cnt_deleted; break;
                        case guard::GuardItemStatus::ERROR_STATE:       ++cnt_err; break;
                    }
                }
            }

            EditorSnapshot ed{};
            if (editor_cb && !stop_requested_.load()) {
                ed = editor_cb(false);
                InferenceEngine::SecureZeroAndVerify(ed.bgra_copy);
                for (auto& tk : ed.tokens) SecureZeroString(tk.text);
                for (auto& rg : ed.regions) SecureZeroString(rg.text);
            }

            std::ostringstream oss;
            oss << "{\"ok\":true"
                << ",\"version\":\"" << kDiagVersion << "\""
                << ",\"pipe\":\"" << JsonEscapeWide(pname) << "\""
                << ",\"handled_requests\":" << req_num
                << ",\"scanning\":" << (gp.scanning ? "true" : "false")
                << ",\"live_watching\":" << (gp.live_watching ? "true" : "false")
                << ",\"files_checked\":" << gp.files_checked
                << ",\"files_flagged\":" << gp.files_flagged
                << ",\"filter_mode\":\"" << GuardFilterModeToStr(fmode) << "\""
                << ",\"filter_mode_id\":" << static_cast<int>(fmode)
                << ",\"current_file\":\"" << JsonEscapeWide(LeafName(gp.current_path)) << "\""
                << ",\"guard_progress\":{"
                << "\"scanning\":" << (gp.scanning ? "true" : "false")
                << ",\"live_watching\":" << (gp.live_watching ? "true" : "false")
                << ",\"files_checked\":" << gp.files_checked
                << ",\"files_flagged\":" << gp.files_flagged
                << ",\"current_file\":\"" << JsonEscapeWide(LeafName(gp.current_path)) << "\"}"
                << ",\"watched_root_names\":[";
            for (size_t i = 0; i < roots.size(); ++i) {
                if (i > 0) oss << ",";
                oss << "\"" << JsonEscapeWide(LeafName(roots[i])) << "\"";
            }
            oss << "]"
                << ",\"excluded_folder_names\":[";
            for (size_t i = 0; i < excluded.size(); ++i) {
                if (i > 0) oss << ",";
                oss << "\"" << JsonEscapeWide(LeafName(excluded[i])) << "\"";
            }
            oss << "]"
                << ",\"findings\":{"
                << "\"total\":" << cnt_total
                << ",\"open\":" << cnt_open
                << ",\"replaced\":" << cnt_replaced
                << ",\"ignored\":" << cnt_ignored
                << ",\"deleted\":" << cnt_deleted
                << ",\"error\":" << cnt_err << "}"
                << ",\"active_tab\":" << ed.active_tab
                << ",\"has_image\":" << (ed.has_image ? "true" : "false")
                << ",\"img_w\":" << ed.img_w
                << ",\"img_h\":" << ed.img_h
                << ",\"guard_uid\":" << ed.guard_uid
                << ",\"guard_page\":" << ed.guard_page
                << ",\"editor\":{"
                << "\"active_tab\":" << ed.active_tab
                << ",\"has_image\":" << (ed.has_image ? "true" : "false")
                << ",\"img_w\":" << ed.img_w
                << ",\"img_h\":" << ed.img_h
                << ",\"guard_uid\":" << ed.guard_uid
                << ",\"guard_page\":" << ed.guard_page << "}"
                << "}";
            return oss.str();
        }

        if (cmd == "findings") {
            if (!guard_ctrl) {
                return "{\"ok\":false,\"error\":\"guard_unavailable\"}";
            }
            int64_t raw_limit = req.GetInt("limit", 100);
            size_t limit = (raw_limit <= 0) ? 100u : static_cast<size_t>(std::min<int64_t>(raw_limit, 5000));
            auto all = guard_ctrl->GetFindingsSnapshot();
            size_t take = std::min<size_t>(all.size(), limit);

            std::ostringstream oss;
            oss << "{\"ok\":true,\"total\":" << all.size()
                << ",\"returned\":" << take
                << ",\"findings\":[";
            for (size_t i = 0; i < take; ++i) {
                if (i > 0) oss << ",";
                const auto& f = all[i];
                oss << "{\"uid\":" << f.uid
                    << ",\"file_name\":\"" << JsonEscapeWide(f.file_name) << "\""
                    << ",\"kind\":\"" << GuardKindToStr(f.kind) << "\""
                    << ",\"status\":\"" << GuardStatusToStr(f.status) << "\""
                    << ",\"file_size\":" << f.file_size
                    << ",\"total_pages\":" << f.total_pages
                    << ",\"total_redact\":" << f.total_redact
                    << ",\"total_review\":" << f.total_review
                    << ",\"has_hard_pii\":" << (f.has_hard_pii ? "true" : "false")
                    << ",\"has_doc_keywords\":" << (f.has_doc_keywords ? "true" : "false")
                    << ",\"has_whole_file_context\":" << (f.has_whole_file_context ? "true" : "false")
                    << ",\"name_count\":" << f.name_count
                    << ",\"hard_pii_count\":" << f.hard_pii_count
                    << ",\"summary\":\"" << JsonEscapeWide(f.summary) << "\""
                    << ",\"from_live_watch\":" << (f.from_live_watch ? "true" : "false")
                    << ",\"pages\":[";
                for (size_t pi = 0; pi < f.pages.size(); ++pi) {
                    if (pi > 0) oss << ",";
                    const auto& pg = f.pages[pi];
                    oss << "{\"page_index\":" << pg.page_index
                        << ",\"page_label\":\"" << JsonEscapeWide(pg.page_label) << "\""
                        << ",\"width\":" << pg.width
                        << ",\"height\":" << pg.height
                        << ",\"redact_count\":" << pg.redact_count
                        << ",\"review_count\":" << pg.review_count
                        << ",\"regions\":";
                    AppendRegionsJson(oss, pg.regions);
                    oss << "}";
                }
                oss << "]}";
            }
            oss << "]}";
            return oss.str();
        }

        if (cmd == "inspect_finding" || cmd == "inspect-finding") {
            if (!guard_ctrl) {
                return "{\"ok\":false,\"error\":\"guard_unavailable\"}";
            }
            uint64_t uid = req.GetUInt("uid", 0);
            int page = static_cast<int>(std::max<int64_t>(0, req.GetInt("page", 0)));
            std::string out_png_utf8 = req.GetString("out_png");
            if (out_png_utf8.empty()) {
                out_png_utf8 = req.GetString("out");
            }
            std::wstring out_png_w = Utf8ToWide(out_png_utf8);

            std::vector<uint8_t> bgra;
            int w = 0, h = 0;
            std::vector<PS_Token> toks;
            std::vector<PS_Region> regs;
            std::wstring err_w;

            bool ok = guard_ctrl->LoadFindingPageForEditor(uid, page, bgra, w, h, toks, regs, err_w);
            if (!ok) {
                InferenceEngine::SecureZeroAndVerify(bgra);
                for (auto& tk : toks) SecureZeroString(tk.text);
                for (auto& rg : regs) SecureZeroString(rg.text);
                return "{\"ok\":false,\"error\":\"" + JsonEscapeWide(err_w) + "\"}";
            }

            bool png_saved = false;
            if (!out_png_w.empty()) {
                std::vector<uint8_t> diag_copy = bgra;
                png_saved = RenderDiagnosticOverlayPngAndZero(diag_copy, w, h, regs, out_png_w);
                InferenceEngine::SecureZeroAndVerify(diag_copy);
            }
            InferenceEngine::SecureZeroAndVerify(bgra);

            if (!out_png_w.empty() && !png_saved) {
                for (auto& tk : toks) SecureZeroString(tk.text);
                for (auto& rg : regs) SecureZeroString(rg.text);
                const char* err = IsAllowedDiagnosticOutputPath(out_png_w)
                    ? "failed_to_save_diag_png"
                    : "invalid_out_png_path";
                return std::string("{\"ok\":false,\"error\":\"") + err + "\"}";
            }

            std::ostringstream oss;
            oss << "{\"ok\":true"
                << ",\"uid\":" << uid
                << ",\"page\":" << page
                << ",\"w\":" << w
                << ",\"h\":" << h
                << ",\"img_w\":" << w
                << ",\"img_h\":" << h
                << ",\"png_saved\":" << (png_saved ? "true" : "false")
                << ",\"tokens\":";
            AppendTokensJson(oss, toks);
            oss << ",\"regions\":";
            AppendRegionsJson(oss, regs);
            oss << "}";

            for (auto& tk : toks) SecureZeroString(tk.text);
            for (auto& rg : regs) SecureZeroString(rg.text);
            return oss.str();
        }

        if (cmd == "inspect_editor" || cmd == "inspect-editor") {
            if (!editor_cb || stop_requested_.load()) {
                return "{\"ok\":false,\"error\":\"editor_unavailable\"}";
            }
            std::string out_png_utf8 = req.GetString("out_png");
            if (out_png_utf8.empty()) {
                out_png_utf8 = req.GetString("out");
            }
            std::wstring out_png_w = Utf8ToWide(out_png_utf8);
            const bool want_bgra = !out_png_w.empty();

            EditorSnapshot snap = editor_cb(want_bgra);
            bool png_saved = false;
            if (want_bgra && snap.has_image && snap.img_w > 0 && snap.img_h > 0 &&
                snap.bgra_copy.size() >= static_cast<size_t>(snap.img_w) * static_cast<size_t>(snap.img_h) * 4u) {
                png_saved = RenderDiagnosticOverlayPngAndZero(
                    snap.bgra_copy,
                    snap.img_w,
                    snap.img_h,
                    snap.regions,
                    out_png_w
                );
            }
            InferenceEngine::SecureZeroAndVerify(snap.bgra_copy);

            if (want_bgra && !png_saved && !IsAllowedDiagnosticOutputPath(out_png_w)) {
                return "{\"ok\":false,\"error\":\"invalid_out_png_path\"}";
            }

            std::ostringstream oss;
            oss << "{\"ok\":true"
                << ",\"active_tab\":" << snap.active_tab
                << ",\"has_image\":" << (snap.has_image ? "true" : "false")
                << ",\"img_w\":" << snap.img_w
                << ",\"img_h\":" << snap.img_h
                << ",\"w\":" << snap.img_w
                << ",\"h\":" << snap.img_h
                << ",\"guard_uid\":" << snap.guard_uid
                << ",\"guard_page\":" << snap.guard_page
                << ",\"png_saved\":" << (png_saved ? "true" : "false")
                << ",\"tokens\":";
            AppendTokensJson(oss, snap.tokens);
            oss << ",\"regions\":";
            AppendRegionsJson(oss, snap.regions);
            oss << "}";

            for (auto& tk : snap.tokens) SecureZeroString(tk.text);
            for (auto& rg : snap.regions) SecureZeroString(rg.text);
            return oss.str();
        }

        if (cmd == "control") {
            if (!guard_ctrl) {
                return "{\"ok\":false,\"error\":\"guard_unavailable\"}";
            }
            std::string op = req.GetString("op");
            if (op == "start_scan") {
                guard_ctrl->StartScanAllRoots();
                return "{\"ok\":true,\"op\":\"start_scan\"}";
            }
            if (op == "stop_scan") {
                guard_ctrl->StopScan();
                return "{\"ok\":true,\"op\":\"stop_scan\"}";
            }
            if (op == "scan_folder") {
                std::wstring folder = CanonicalizeLocalPath(Utf8ToWide(req.GetString("path")));
                if (folder.empty()) {
                    return "{\"ok\":false,\"error\":\"invalid_path\"}";
                }
                DWORD fattrs = GetFileAttributesW(folder.c_str());
                if (fattrs == INVALID_FILE_ATTRIBUTES || !(fattrs & FILE_ATTRIBUTE_DIRECTORY)) {
                    return "{\"ok\":false,\"error\":\"invalid_path\"}";
                }
                // An IPC client must not be able to point the scanner at arbitrary
                // directories: only a folder that is already a watch root (or lies inside
                // one) may be scanned.
                std::vector<std::wstring> roots = guard_ctrl->GetWatchedRoots();
                bool inside_watched = false;
                for (const auto& root : roots) {
                    if (IsPathEqualOrInsideDir(folder, CanonicalizeLocalPath(root))) {
                        inside_watched = true;
                        break;
                    }
                }
                if (!inside_watched) {
                    return "{\"ok\":false,\"error\":\"path_not_watched\"}";
                }
                guard_ctrl->StartScanSingleFolder(folder);
                return "{\"ok\":true,\"op\":\"scan_folder\"}";
            }
            if (op == "set_filter_mode") {
                std::string mstr = req.GetString("mode");
                guard::GuardFilterMode m = guard::GuardFilterMode::CONTEXT_GDPR;
                if (mstr == "HARD_PII_ONLY" || req.GetInt("mode", -1) == 1) {
                    m = guard::GuardFilterMode::HARD_PII_ONLY;
                } else if (mstr == "ALL_FINDINGS" || req.GetInt("mode", -1) == 2) {
                    m = guard::GuardFilterMode::ALL_FINDINGS;
                }
                guard_ctrl->SetFilterMode(m);
                return std::string("{\"ok\":true,\"op\":\"set_filter_mode\",\"filter_mode\":\"") +
                       GuardFilterModeToStr(guard_ctrl->GetFilterMode()) + "\"}";
            }
            if (op == "exclude_folder") {
                std::wstring folder = Utf8ToWide(req.GetString("path"));
                if (!guard_ctrl->AddExcludedFolder(folder)) {
                    return "{\"ok\":false,\"error\":\"invalid_or_root_folder\"}";
                }
                return "{\"ok\":true,\"op\":\"exclude_folder\"}";
            }
            return "{\"ok\":false,\"error\":\"unknown_op\"}";
        }

        return "{\"ok\":false,\"error\":\"unknown_cmd\"}";
    }
};

// ============================================================================
// SecureDiagPipeServer Public API
// ============================================================================
SecureDiagPipeServer::SecureDiagPipeServer() : impl_(new Impl()) {}

SecureDiagPipeServer::~SecureDiagPipeServer() {
    if (impl_) {
        impl_->Stop();
        delete impl_;
        impl_ = nullptr;
    }
}

bool SecureDiagPipeServer::Start(
    InferenceEngine* eng,
    guard::FileGuardController* guard_ctrl,
    FnCaptureEditorSnapshot editor_cb,
    const std::wstring& config_dir,
    const std::wstring& pipe_suffix
) {
    if (!impl_) return false;
    return impl_->Start(eng, guard_ctrl, std::move(editor_cb), config_dir, pipe_suffix);
}

void SecureDiagPipeServer::Stop() {
    if (impl_) impl_->Stop();
}

bool SecureDiagPipeServer::IsRunning() const {
    return impl_ ? impl_->running_.load() : false;
}

std::wstring SecureDiagPipeServer::GetPipeName() const {
    if (!impl_) return {};
    std::lock_guard<std::mutex> lk(impl_->mu_);
    return impl_->pipe_name_;
}

uint64_t SecureDiagPipeServer::GetHandledRequestCount() const {
    return impl_ ? impl_->handled_requests_.load() : 0;
}

// ============================================================================
// End-to-End Local Self-Test: RunDiagPipeSelfTest()
// ============================================================================
namespace {

void RemoveDirRecursiveBestEffort(const std::wstring& dir) {
    if (dir.empty()) return;
    std::wstring pattern = JoinWinPath(dir, L"*");
    WIN32_FIND_DATAW ffd{};
    HANDLE hFind = FindFirstFileW(pattern.c_str(), &ffd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            std::wstring name(ffd.cFileName);
            if (name == L"." || name == L"..") continue;
            std::wstring full = JoinWinPath(dir, name);
            if (ffd.dwFileAttributes & FILE_ATTRIBUTE_READONLY) {
                SetFileAttributesW(full.c_str(), ffd.dwFileAttributes & ~FILE_ATTRIBUTE_READONLY);
            }
            if (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (!(ffd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                    RemoveDirRecursiveBestEffort(full);
                } else {
                    RemoveDirectoryW(full.c_str());
                }
            } else {
                DeleteFileW(full.c_str());
            }
        } while (FindNextFileW(hFind, &ffd));
        FindClose(hFind);
    }
    RemoveDirectoryW(dir.c_str());
}

bool CreateSyntheticDiagTestPng(const std::wstring& path) {
    EnsureGdiplusStarted();
    CLSID png_clsid{};
    if (!GetPngEncoderClsid(&png_clsid)) return false;

    const int w = 960;
    const int h = 380;
    std::vector<uint8_t> bgra(static_cast<size_t>(w) * static_cast<size_t>(h) * 4u, 255);
    bool saved = false;
    {
        Gdiplus::Bitmap bmp(w, h, w * 4, PixelFormat32bppARGB, bgra.data());
        {
            Gdiplus::Graphics g(&bmp);
            g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
            g.Clear(Gdiplus::Color(255, 252, 253, 255));

            Gdiplus::Pen border_pen(Gdiplus::Color(255, 190, 200, 215), 2.0f);
            g.DrawRectangle(&border_pen, 18, 18, w - 36, h - 36);

            Gdiplus::FontFamily fam_segoe(L"Segoe UI");
            const Gdiplus::FontFamily* fam = fam_segoe.IsAvailable()
                ? &fam_segoe
                : Gdiplus::FontFamily::GenericSansSerif();
            Gdiplus::Font f_title(fam, 21.0f, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::Font f_body(fam, 20.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::SolidBrush black(Gdiplus::Color(255, 15, 20, 30));

            g.DrawString(L"Synthetischer Diagnose-Beleg v3.1.0 (Keine Echtdaten)", -1, &f_title, Gdiplus::PointF(48.0f, 46.0f), &black);
            g.DrawString(L"Kontakt: Markus Weber", -1, &f_body, Gdiplus::PointF(48.0f, 112.0f), &black);
            g.DrawString(L"IBAN: DE89370400440532013000", -1, &f_body, Gdiplus::PointF(48.0f, 162.0f), &black);
            g.DrawString(L"E-Mail: markus.weber@beispiel-firma.de", -1, &f_body, Gdiplus::PointF(48.0f, 212.0f), &black);
            g.DrawString(L"Referenz: Belegpruefung lokal ueber Named Pipe", -1, &f_body, Gdiplus::PointF(48.0f, 262.0f), &black);
            g.Flush(Gdiplus::FlushIntentionSync);
        }
        saved = (bmp.Save(path.c_str(), &png_clsid, nullptr) == Gdiplus::Ok);
    }
    InferenceEngine::SecureZeroAndVerify(bgra);
    return saved;
}

bool SendPipeClientLine(const std::wstring& pipe_name, const std::string& req_json, std::string& out_resp) {
    out_resp.clear();
    HANDLE hPipe = INVALID_HANDLE_VALUE;
    for (int attempt = 0; attempt < 20; ++attempt) {
        hPipe = CreateFileW(
            pipe_name.c_str(),
            GENERIC_READ | GENERIC_WRITE,
            0,
            nullptr,
            OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL,
            nullptr
        );
        if (hPipe != INVALID_HANDLE_VALUE) break;
        if (GetLastError() == ERROR_PIPE_BUSY) {
            WaitNamedPipeW(pipe_name.c_str(), 500);
        } else {
            Sleep(15);
        }
    }
    if (hPipe == INVALID_HANDLE_VALUE) return false;

    std::string payload = req_json + "\n";
    DWORD written = 0;
    BOOL wok = WriteFile(hPipe, payload.data(), static_cast<DWORD>(payload.size()), &written, nullptr);
    SecureZeroString(payload);
    if (!wok || written == 0) {
        CloseHandle(hPipe);
        return false;
    }

    std::vector<char> buf(16384, '\0');
    while (true) {
        DWORD got = 0;
        BOOL rok = ReadFile(hPipe, buf.data(), static_cast<DWORD>(buf.size()), &got, nullptr);
        DWORD rerr = rok ? ERROR_SUCCESS : GetLastError();
        if (got > 0) {
            out_resp.append(buf.data(), got);
        }
        if (out_resp.find('\n') != std::string::npos) {
            break;
        }
        if (!rok && rerr != ERROR_MORE_DATA) {
            break;
        }
    }
    RtlSecureZeroMemory(buf.data(), buf.size());
    CloseHandle(hPipe);

    while (!out_resp.empty() && (out_resp.back() == '\n' || out_resp.back() == '\r')) {
        out_resp.pop_back();
    }
    return !out_resp.empty();
}

} // namespace

int RunDiagPipeSelfTest() {
    ScopedComInit com;
    EnsureGdiplusStarted();

    wchar_t prev_heur[MAX_PATH * 2] = {0};
    DWORD prev_heur_len = GetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", prev_heur, MAX_PATH * 2);

    wchar_t tmp_base[MAX_PATH] = {0};
    if (GetTempPathW(MAX_PATH, tmp_base) == 0) {
        std::cerr << "[FAIL] GetTempPathW failed.\n";
        return 1;
    }

    std::wstring root_tmp = JoinWinPath(
        tmp_base,
        L"ps_diag_selftest_" + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(GetTickCount64())
    );
    std::wstring cfg_dir = JoinWinPath(root_tmp, L"cfg");
    std::wstring scan_dir = JoinWinPath(root_tmp, L"scan_vault");
    std::wstring out_dir = JoinWinPath(root_tmp, L"diag_out");
    CreateDirectoryW(root_tmp.c_str(), nullptr);
    CreateDirectoryW(cfg_dir.c_str(), nullptr);
    CreateDirectoryW(scan_dir.c_str(), nullptr);
    CreateDirectoryW(out_dir.c_str(), nullptr);

    std::wstring iso_heur = JoinWinPath(cfg_dir, L"privateshot_heuristics.json");
    SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", iso_heur.c_str());

    auto cleanup_all = [&](int code) -> int {
        if (prev_heur_len > 0) {
            SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", prev_heur);
        } else {
            SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", nullptr);
        }
        RemoveDirRecursiveBestEffort(root_tmp);
        return code;
    };

    InferenceEngine eng;
    if (!eng.InitializeFromEmbeddedResources(4, false)) {
        std::cerr << "[FAIL] InferenceEngine failed to initialize.\n";
        return cleanup_all(2);
    }

    guard::FileGuardController guard_ctrl;
    guard_ctrl.Initialize(&eng, nullptr, 0, PS_CAT_ALL);
    // The pipe only scans folders that are already watch roots - register the test folder.
    guard_ctrl.AddWatchedRoot(scan_dir);

    auto editor_cb = [](bool include_bgra) -> EditorSnapshot {
        EditorSnapshot s;
        s.has_image = true;
        s.img_w = 320;
        s.img_h = 120;
        s.active_tab = 1;
        if (include_bgra) {
            s.bgra_copy.assign(static_cast<size_t>(s.img_w) * static_cast<size_t>(s.img_h) * 4u, 250u);
            PS_Region reg{};
            reg.id = 1;
            reg.x = 24;
            reg.y = 24;
            reg.w = 140;
            reg.h = 32;
            reg.data_type = "FULL_NAME";
            reg.action = "REDACT";
            reg.confidence = 0.95f;
            reg.reason = "selftest";
            s.regions.push_back(reg);
        }
        return s;
    };

    SecureDiagPipeServer server;
    const std::wstring selftest_suffix =
        L"_selftest_" + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(GetTickCount64());
    if (!server.Start(&eng, &guard_ctrl, editor_cb, cfg_dir, selftest_suffix) || !server.IsRunning()) {
        guard_ctrl.Shutdown();
        std::cerr << "[FAIL] SecureDiagPipeServer::Start failed.\n";
        return cleanup_all(3);
    }

    const std::wstring pipe_name = server.GetPipeName();
    const std::wstring dpapi_path = JoinWinPath(cfg_dir, L"diag_session.dpapi");
    const std::wstring info_path = JoinWinPath(cfg_dir, L"diag_pipe.info");

    if (pipe_name.rfind(L"\\\\.\\pipe\\PrivateShot_Diag_S-1-", 0) != 0 ||
        GetFileAttributesW(dpapi_path.c_str()) == INVALID_FILE_ATTRIBUTES ||
        GetFileAttributesW(info_path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        server.Stop();
        guard_ctrl.Shutdown();
        std::cerr << "[FAIL] Pipe name or DPAPI/info files missing after Start().\n";
        return cleanup_all(4);
    }

    // Block N: every answer of this run goes through the rule for answers, plus the
    // needles of this case - the words the synthetic picture paints and the folders
    // the run works in. An answer that names one of them ends the test.
    const char* const kPainted[] = {"Markus Weber", "DE89370400440532013000", "markus.weber", "beispiel-firma", "Belegpruefung"};
    const std::string tmp_escaped = JsonEscapeWide(tmp_base);
    const std::string root_escaped = JsonEscapeWide(root_tmp);
    auto send_checked = [&](const std::string& req, std::string& resp) -> bool {
        if (!SendPipeClientLine(pipe_name, req, resp)) return false;
        const char* carries = AnswerCarriesContent(resp);
        for (const char* word : kPainted) {
            if (!carries && resp.find(word) != std::string::npos) carries = "the painted text";
        }
        if (!carries && (resp.find(tmp_escaped) != std::string::npos || resp.find(root_escaped) != std::string::npos)) {
            carries = "a folder of this run";
        }
        if (carries) {
            std::cerr << "[FAIL] DiagPipe answer carries " << carries << ".\n";
            return false;
        }
        return true;
    };

    // The rule itself, once per thing it has to tell: a field, a path inside a free
    // text (either separator), a way to a share at the start of a value, as an element
    // and in the middle of a text, with either slash and escaped, a share or a host behind
    // any scheme but the two of the web, a device that is not the pipe, a picture as base64
    // and raw. A pipe name, an address of the web in both of its schemes and a file name
    // that contains the word of a forbidden field are clean.
    auto rule_names = [](const char* answer, const char* expected) -> bool {
        const char* got = AnswerCarriesContent(answer);
        return got != nullptr && std::strcmp(got, expected) == 0;
    };
    if (!rule_names("{\"tokens\":[{\"text\":\"x\"}]}", "text") ||
        !rule_names("{\"file_path\":\"a.txt\"}", "file_path") ||
        !rule_names("{\"error\":\"open C:\\\\a.txt failed\"}", "path") ||
        !rule_names("{\"error\":\"open C:/a.txt failed\"}", "path") ||
        !rule_names("{\"current_file\":\"\\\\\\\\fileserver/share/a.png\"}", "path") ||
        !rule_names("{\"roots\":[\"\\\\\\\\srv\\\\share\"]}", "path") ||
        !rule_names("{\"error\":\"cannot reach \\\\\\\\srv\\\\share\"}", "path") ||
        !rule_names("{\"current_file\":\"//fileserver/share/a.png\"}", "path") ||
        !rule_names("{\"error\":\"cannot reach \\/\\/srv\\/share\"}", "path") ||
        !rule_names("{\"current_file\":\"smb://fileserver/share/a.png\"}", "path") ||
        !rule_names("{\"error\":\"cannot reach file://fileserver/share\"}", "path") ||
        !rule_names("{\"roots\":[\"ftp://fileserver/share\"]}", "path") ||
        !rule_names("{\"x\":\"\\\\\\\\.\\\\PhysicalDrive0\"}", "path") ||
        !rule_names("{\"png\":\"iVBORw0KGgoAAA\"}", "picture") ||
        !rule_names("{\"png\":\"/9j/4AAQ\"}", "picture") ||
        !rule_names("{\"raw\":\"\x89PNG\"}", "picture") ||
        !rule_names("{\"raw\":\"RIFF4WEBP\"}", "picture") ||
        AnswerCarriesContent("{\"ok\":true,\"pipe\":\"\\\\\\\\.\\\\pipe\\\\PrivateShot_Diag_S-1-5\"}") != nullptr ||
        AnswerCarriesContent("{\"error\":\"see https://example.invalid/x for more\"}") != nullptr ||
        AnswerCarriesContent("{\"error\":\"see http://example.invalid/x for more\"}") != nullptr ||
        AnswerCarriesContent("{\"file_name\":\"reason - notes.txt\"}") != nullptr) {
        server.Stop();
        guard_ctrl.Shutdown();
        std::cerr << "[FAIL] The rule for answers does not tell content from metadata.\n";
        return cleanup_all(28);
    }

    // (a) Wrong token and missing token MUST be rejected with "unauthorized"
    {
        std::string unauth_resp1, unauth_resp2;
        std::string wrong_req =
            "{\"auth\":\"0000000000000000000000000000000000000000000000000000000000000000\",\"cmd\":\"status\"}";
        if (!send_checked(wrong_req, unauth_resp1) ||
            unauth_resp1.find("\"ok\":false") == std::string::npos ||
            unauth_resp1.find("unauthorized") == std::string::npos ||
            !send_checked("{\"cmd\":\"ping\"}", unauth_resp2) ||
            unauth_resp2.find("unauthorized") == std::string::npos) {
            server.Stop();
            guard_ctrl.Shutdown();
            std::cerr << "[FAIL] Unauthorized request was not rejected: " << unauth_resp1 << "\n";
            return cleanup_all(5);
        }
    }

    // (b) Decrypt diag_session.dpapi via CryptUnprotectData and verify diag_pipe.info has zero plaintext secret
    std::string session_token;
    {
        std::ifstream ifs(dpapi_path, std::ios::binary);
        std::vector<uint8_t> cipher((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        if (!DpapiUnprotectBytes(cipher.data(), cipher.size(), session_token) || session_token.size() != 64) {
            server.Stop();
            guard_ctrl.Shutdown();
            std::cerr << "[FAIL] CryptUnprotectData on diag_session.dpapi failed.\n";
            return cleanup_all(6);
        }

        std::ifstream info_ifs(info_path, std::ios::binary);
        std::string info_txt((std::istreambuf_iterator<char>(info_ifs)), std::istreambuf_iterator<char>());
        if (info_txt.find(session_token) != std::string::npos) {
            SecureZeroString(session_token);
            server.Stop();
            guard_ctrl.Shutdown();
            std::cerr << "[FAIL] Plaintext session token leaked in diag_pipe.info!\n";
            return cleanup_all(7);
        }
    }

    // Ping & initial status check
    {
        std::string ping_resp, status_resp;
        if (!send_checked("{\"auth\":\"" + session_token + "\",\"cmd\":\"ping\"}", ping_resp) ||
            ping_resp.find("\"ok\":true") == std::string::npos ||
            ping_resp.find("\"version\":\"3.1.0\"") == std::string::npos ||
            !send_checked("{\"auth\":\"" + session_token + "\",\"cmd\":\"status\"}", status_resp) ||
            status_resp.find("\"ok\":true") == std::string::npos ||
            status_resp.find("\"files_checked\":") == std::string::npos ||
            status_resp.find("\"filter_mode\":\"CONTEXT_GDPR\"") == std::string::npos ||
            status_resp.find("\"excluded_folder_names\":[") == std::string::npos) {
            SecureZeroString(session_token);
            server.Stop();
            guard_ctrl.Shutdown();
            std::cerr << "[FAIL] Authenticated ping/status failed.\n";
            return cleanup_all(8);
        }
    }

    // Create synthetic PII PNG + trigger scan_folder over Named Pipe
    std::wstring test_png = JoinWinPath(scan_dir, L"diag_beleg.png");
    if (!CreateSyntheticDiagTestPng(test_png)) {
        SecureZeroString(session_token);
        server.Stop();
        guard_ctrl.Shutdown();
        std::cerr << "[FAIL] Could not create synthetic test PNG.\n";
        return cleanup_all(9);
    }

    {
        std::string ctrl_req = "{\"auth\":\"" + session_token +
                               "\",\"cmd\":\"control\",\"op\":\"scan_folder\",\"path\":\"" +
                               JsonEscapeWide(scan_dir) + "\"}";
        std::string ctrl_resp;
        if (!send_checked(ctrl_req, ctrl_resp) ||
            ctrl_resp.find("\"ok\":true") == std::string::npos) {
            SecureZeroString(session_token);
            server.Stop();
            guard_ctrl.Shutdown();
            std::cerr << "[FAIL] control scan_folder failed: " << ctrl_resp << "\n";
            return cleanup_all(10);
        }
    }

    // Wait via status polling over pipe until scan completes
    bool scan_done = false;
    auto t0 = std::chrono::steady_clock::now();
    while (std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count() < 60000) {
        std::string st_resp;
        if (send_checked("{\"auth\":\"" + session_token + "\",\"cmd\":\"status\"}", st_resp)) {
            if (st_resp.find("\"scanning\":false") != std::string::npos &&
                st_resp.find("\"files_flagged\":0") == std::string::npos) {
                scan_done = true;
                break;
            }
        }
        Sleep(35);
    }
    if (!scan_done) {
        SecureZeroString(session_token);
        server.Stop();
        guard_ctrl.Shutdown();
        std::cerr << "[FAIL] Scan via DiagPipe did not flag synthetic PNG in time.\n";
        return cleanup_all(11);
    }

    // Query findings and extract uid
    uint64_t found_uid = 0;
    {
        std::string f_resp;
        if (!send_checked("{\"auth\":\"" + session_token + "\",\"cmd\":\"findings\",\"limit\":25}", f_resp) ||
            f_resp.find("\"ok\":true") == std::string::npos ||
            f_resp.find("diag_beleg.png") == std::string::npos ||
            f_resp.find("\"has_hard_pii\":true") == std::string::npos ||
            f_resp.find("\"has_whole_file_context\":true") == std::string::npos) {
            SecureZeroString(session_token);
            server.Stop();
            guard_ctrl.Shutdown();
            std::cerr << "[FAIL] findings command failed: " << f_resp << "\n";
            return cleanup_all(12);
        }
        size_t uid_pos = f_resp.find("\"uid\":");
        if (uid_pos != std::string::npos) {
            found_uid = std::strtoull(f_resp.c_str() + uid_pos + 6, nullptr, 10);
        }
    }
    if (found_uid == 0) {
        SecureZeroString(session_token);
        server.Stop();
        guard_ctrl.Shutdown();
        std::cerr << "[FAIL] Could not extract finding uid from findings JSON.\n";
        return cleanup_all(13);
    }

    // Call inspect_finding with out_png and verify overlay PNG + JSON tokens/regions
    std::wstring diag_png = JoinWinPath(out_dir, L"diag_finding_view.png");
    {
        std::string insp_req = "{\"auth\":\"" + session_token +
                               "\",\"cmd\":\"inspect_finding\",\"uid\":" + std::to_string(found_uid) +
                               ",\"page\":0,\"out_png\":\"" + JsonEscapeWide(diag_png) + "\"}";
        std::string insp_resp;
        if (!send_checked(insp_req, insp_resp) ||
            insp_resp.find("\"ok\":true") == std::string::npos ||
            insp_resp.find("\"w\":960") == std::string::npos ||
            insp_resp.find("\"h\":380") == std::string::npos ||
            insp_resp.find("\"tokens\":[{") == std::string::npos ||
            insp_resp.find("\"regions\":[{") == std::string::npos ||
            insp_resp.find("\"REDACT\"") == std::string::npos) {
            SecureZeroString(session_token);
            server.Stop();
            guard_ctrl.Shutdown();
            std::cerr << "[FAIL] inspect_finding JSON verification failed.\n";
            return cleanup_all(14);
        }
        SecureZeroString(insp_resp);

        std::ifstream png_in(diag_png, std::ios::binary);
        std::vector<uint8_t> png_bytes((std::istreambuf_iterator<char>(png_in)), std::istreambuf_iterator<char>());
        png_in.close();
        const uint8_t kPngSig[8] = { 0x89u, 'P', 'N', 'G', '\r', '\n', 0x1Au, '\n' };
        if (png_bytes.size() < 1024 || std::memcmp(png_bytes.data(), kPngSig, 8) != 0) {
            InferenceEngine::SecureZeroAndVerify(png_bytes);
            SecureZeroString(session_token);
            server.Stop();
            guard_ctrl.Shutdown();
            std::cerr << "[FAIL] Generated diagnostic overlay PNG is invalid or missing.\n";
            return cleanup_all(15);
        }

        // Confirm GDI+ decodes 960x380 (scoped so file lock releases before cleanup)
        UINT vw = 0, vh = 0;
        Gdiplus::Status bmp_st = Gdiplus::GenericError;
        {
            Gdiplus::Bitmap verify_bmp(diag_png.c_str());
            bmp_st = verify_bmp.GetLastStatus();
            vw = verify_bmp.GetWidth();
            vh = verify_bmp.GetHeight();
        }
        InferenceEngine::SecureZeroAndVerify(png_bytes);
        if (bmp_st != Gdiplus::Ok || vw != 960u || vh != 380u) {
            SecureZeroString(session_token);
            server.Stop();
            guard_ctrl.Shutdown();
            std::cerr << "[FAIL] Diagnostic PNG dimensions mismatch.\n";
            return cleanup_all(16);
        }
    }

    // Also verify inspect_editor
    std::wstring ed_png = JoinWinPath(out_dir, L"diag_editor_view.png");
    {
        std::string ed_req = "{\"auth\":\"" + session_token +
                             "\",\"cmd\":\"inspect_editor\",\"out_png\":\"" + JsonEscapeWide(ed_png) + "\"}";
        std::string ed_resp;
        if (!send_checked(ed_req, ed_resp) ||
            ed_resp.find("\"ok\":true") == std::string::npos ||
            ed_resp.find("\"img_w\":320") == std::string::npos ||
            GetFileAttributesW(ed_png.c_str()) == INVALID_FILE_ATTRIBUTES) {
            SecureZeroString(session_token);
            server.Stop();
            guard_ctrl.Shutdown();
            std::cerr << "[FAIL] inspect_editor verification failed.\n";
            return cleanup_all(17);
        }
        SecureZeroString(ed_resp);
    }

    SecureZeroString(session_token);

    if (server.GetHandledRequestCount() < 5) {
        server.Stop();
        guard_ctrl.Shutdown();
        std::cerr << "[FAIL] Unexpected handled request count.\n";
        return cleanup_all(18);
    }

    // Stop server & verify immediate deletion of diag_session.dpapi and diag_pipe.info
    server.Stop();
    if (server.IsRunning() ||
        GetFileAttributesW(dpapi_path.c_str()) != INVALID_FILE_ATTRIBUTES ||
        GetFileAttributesW(info_path.c_str()) != INVALID_FILE_ATTRIBUTES) {
        guard_ctrl.Shutdown();
        std::cerr << "[FAIL] diag_session.dpapi or diag_pipe.info still present after Stop()!\n";
        return cleanup_all(19);
    }

    guard_ctrl.Shutdown();

    // Output path guards: only an absolute local path in an existing directory may be
    // written, and an existing file is never overwritten.
    {
        const std::wstring good_out = JoinWinPath(out_dir, L"guard_check.png");
        if (!IsAllowedDiagnosticOutputPath(good_out)) {
            std::cerr << "[FAIL] Valid diagnostic output path was rejected.\n";
            return cleanup_all(21);
        }
        if (IsAllowedDiagnosticOutputPath(L"\\\\server\\share\\x.png")) {
            std::cerr << "[FAIL] UNC path was accepted as diagnostic output.\n";
            return cleanup_all(22);
        }
        if (IsAllowedDiagnosticOutputPath(L"relative.png")) {
            std::cerr << "[FAIL] Relative path was accepted as diagnostic output.\n";
            return cleanup_all(23);
        }
        if (IsAllowedDiagnosticOutputPath(JoinWinPath(out_dir, L"..\\..\\escape.png"))) {
            std::cerr << "[FAIL] Traversal path was accepted as diagnostic output.\n";
            return cleanup_all(24);
        }
        HANDLE existing = CreateFileW(
            good_out.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr
        );
        if (existing != INVALID_HANDLE_VALUE) {
            CloseHandle(existing);
            if (IsAllowedDiagnosticOutputPath(good_out)) {
                std::cerr << "[FAIL] Existing file was accepted as diagnostic output.\n";
                return cleanup_all(25);
            }
            DeleteFileW(good_out.c_str());
        }
        if (!IsPathEqualOrInsideDir(
                CanonicalizeLocalPath(JoinWinPath(scan_dir, L"inner")),
                CanonicalizeLocalPath(scan_dir))) {
            std::cerr << "[FAIL] Path containment check failed for a subfolder.\n";
            return cleanup_all(26);
        }
        if (IsPathEqualOrInsideDir(
                CanonicalizeLocalPath(scan_dir + L"2"),
                CanonicalizeLocalPath(scan_dir))) {
            std::cerr << "[FAIL] Path containment check matched a sibling folder.\n";
            return cleanup_all(27);
        }
    }

    std::string net_rep;
    if (!eng.VerifyZeroNetworkActivity(net_rep)) {
        std::cerr << "[FAIL] Network DLL loaded during DiagPipe self-test: " << net_rep << "\n";
        return cleanup_all(20);
    }

    int rc = cleanup_all(0);
    std::cout << "[PASS] DiagPipe self-test passed (SID DACL + PIPE_REJECT_REMOTE_CLIENTS + DPAPI 256-bit token verified, "
                 "unauthorized rejected, inspect_finding & inspect_editor overlay PNGs verified, session wiped on Stop, "
                 "output-path guards verified, answers carry no text, picture or path, "
                 "the rule proven on answers that carry each, "
              << net_rep << ").\n";
    return rc;
}

} // namespace diag
} // namespace privateshot
