#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <unknwn.h>
#include <objidl.h>
#include <gdiplus.h>
#include <robuffer.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Globalization.h>
#include <winrt/Windows.Graphics.Imaging.h>
#include <winrt/Windows.Media.Ocr.h>
#include <winrt/Windows.Storage.Streams.h>

#include <bcrypt.h>
#include <wincrypt.h>
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "crypt32.lib")

#include "name_list.h"
#include "privateshot_inference.h"

#include "ip_detect.h"
#include "key_rescue.h"
#include "credential_label.h"
#include "card_glue.h"
#include "label_glue.h"
#include "label_value.h"
#include "fragment_anchor.h"
#include "name_in_filename.h"
#include "segment_reread.h"
#include "redaction_ops.h"
#include "resource.h"

#include <algorithm>
#include <cctype>
#include <climits>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <regex>
#include <set>
#include <sstream>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace privateshot {

namespace {

// What the opt-in IP layer keeps of the last recognised picture: its pixels and the tokens the
// recognition printed, from the recognition until the first classification of exactly these tokens -
// after it only the verdicts of the second readings, per stretch of tokens. The product classifies
// the tokens of a picture without handing the picture over (ClassifyTokens(tokens) right after
// ExtractTokensFromBGRA), so the second reading takes its pixels from here.
struct IpPicture {
    std::vector<uint8_t> bgra;
    std::vector<PS_Token> tokens;
    int w = 0;
    int h = 0;
    // Key: position, size and printed text of every token of the stretch. Value: "IPv4" or "IPv6".
    std::unordered_map<std::string, std::string> verdicts;
};

// Marks two token lists as the same recognition: same count, and position, size and text per token.
bool IpSameTokens(const std::vector<PS_Token>& a, const std::vector<PS_Token>& b) {
    if (a.empty() || a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i].x != b[i].x || a[i].y != b[i].y || a[i].w != b[i].w || a[i].h != b[i].h ||
            a[i].text != b[i].text) return false;
    }
    return true;
}

// True while a second reading recognises a crop of a picture: a crop is not a recognised picture,
// and it is read under the lock of the classification.
thread_local bool t_reading_crop = false;

// Sets t_reading_crop for its lifetime.
struct CropReading {
    CropReading() { t_reading_crop = true; }
    ~CropReading() { t_reading_crop = false; }
    CropReading(const CropReading&) = delete;
    CropReading& operator=(const CropReading&) = delete;
};

static const char* kClassLabels[12] = {
    "NONE",
    "SAFE_FIRST_NAME_ONLY",
    "FULL_NAME",
    "AMBIGUOUS_NAME",
    "EMAIL",
    "PHONE_NUMBER",
    "SSN_TAX_ID",
    "CREDIT_CARD",
    "IBAN_ACCOUNT",
    "STREET_ADDRESS",
    "DATE_OF_BIRTH",
    "API_KEY_SECRET"
};

struct OrtApiBaseC {
    void* (*GetApi)(uint32_t version);
    const char* (*GetVersionString)(void);
};

typedef const char* (*FnGetErrorMessage)(void* status);
typedef void* (*FnCreateEnv)(int log_level, const char* logid, void** out);
typedef void* (*FnDisableTelemetry)(void* env);
typedef void* (*FnCreateSession)(void* env, const wchar_t* model_path, const void* opts, void** out);
typedef void* (*FnCreateSessionFromArray)(void* env, const void* data, size_t len, const void* opts, void** out);
typedef void* (*FnRun)(void* sess, const void* run_opts, const char* const* in_names, const void* const* in_vals, size_t in_len, const char* const* out_names, size_t out_len, void** out_vals);
typedef void* (*FnCreateSessionOptions)(void** out);
typedef void* (*FnSetGraphOpt)(void* opts, int level);
typedef void* (*FnSetIntraOp)(void* opts, int n);
typedef void* (*FnCreateTensorWithData)(const void* mem_info, void* data, size_t data_len, const int64_t* shape, size_t shape_len, int elem_type, void** out);
typedef void* (*FnGetTensorMutableData)(void* val, void** out);
typedef void* (*FnGetTensorElementType)(const void* info, int* out);
typedef void* (*FnGetDimensionsCount)(const void* info, size_t* out);
typedef void* (*FnGetDimensions)(const void* info, int64_t* dim_values, size_t dim_values_length);
typedef void* (*FnGetTensorShapeElementCount)(const void* info, size_t* out);
typedef void* (*FnGetTensorTypeAndShape)(const void* val, void** out);
typedef void* (*FnCreateCpuMemoryInfo)(int alloc_type, int mem_type, void** out);
typedef void (*FnRelease)(void* obj);

static constexpr size_t kMaxCustomStructuralRegexes = 256;
static constexpr size_t kMaxCustomRegexLength = 128;

// Verify ORT output tensor element type (1 = float32), rank, expected dimensions (-1 = wildcard),
// and total element count before reading or memcpy'ing the raw buffer.
bool VerifyOrtFloatTensorShape(
    void* const* api,
    const void* val,
    size_t min_elements,
    const int64_t* expected_dims,
    size_t expected_ndim
) {
    if (!api || !val) return false;
    auto GetTensorElementType = reinterpret_cast<FnGetTensorElementType>(api[60]);
    auto GetDimensionsCount = reinterpret_cast<FnGetDimensionsCount>(api[61]);
    auto GetDimensions = reinterpret_cast<FnGetDimensions>(api[62]);
    auto GetTensorShapeElementCount = reinterpret_cast<FnGetTensorShapeElementCount>(api[64]);
    auto GetTensorTypeAndShape = reinterpret_cast<FnGetTensorTypeAndShape>(api[65]);
    auto ReleaseStatus = reinterpret_cast<FnRelease>(api[93]);
    auto ReleaseShapeInfo = reinterpret_cast<FnRelease>(api[99]);

    void* info = nullptr;
    void* st = GetTensorTypeAndShape(val, &info);
    if (st || !info) {
        if (st) ReleaseStatus(st);
        if (info) ReleaseShapeInfo(info);
        return false;
    }

    bool ok = false;
    int elem_type = 0;
    size_t ndim = 0;
    size_t elem_count = 0;
    void* st_et = GetTensorElementType(info, &elem_type);
    void* st_dc = GetDimensionsCount(info, &ndim);
    void* st_ec = GetTensorShapeElementCount(info, &elem_count);
    if (st_et) ReleaseStatus(st_et);
    if (st_dc) ReleaseStatus(st_dc);
    if (st_ec) ReleaseStatus(st_ec);

    if (!st_et && !st_dc && !st_ec && elem_type == 1 && elem_count >= min_elements) {
        if (expected_dims == nullptr || expected_ndim == 0) {
            ok = true;
        } else if (ndim == expected_ndim) {
            std::vector<int64_t> dims(ndim, 0);
            void* st_dm = GetDimensions(info, dims.data(), ndim);
            if (!st_dm) {
                ok = true;
                for (size_t k = 0; k < ndim; ++k) {
                    if (dims[k] < 0 || (expected_dims[k] >= 0 && dims[k] != expected_dims[k])) {
                        ok = false;
                        break;
                    }
                }
            } else {
                ReleaseStatus(st_dm);
            }
        }
    }
    ReleaseShapeInfo(info);
    return ok;
}

bool LoadEmbeddedResource(int res_id, const uint8_t*& out_ptr, size_t& out_size) {
    HMODULE hMod = GetModuleHandleW(nullptr);
    HRSRC hRes = FindResourceW(hMod, MAKEINTRESOURCEW(res_id), MAKEINTRESOURCEW(10));
    if (!hRes) return false;
    DWORD sz = SizeofResource(hMod, hRes);
    HGLOBAL hMem = LoadResource(hMod, hRes);
    if (!hMem || sz == 0) return false;
    void* p = LockResource(hMem);
    if (!p) return false;
    out_ptr = reinterpret_cast<const uint8_t*>(p);
    out_size = static_cast<size_t>(sz);
    return true;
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

// Legacy (pre-2026.11.2) lexicon key; kept ONLY so one-way hashes learned with older builds still match.
std::string LegacyNormalizeKey(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 4);
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) {
            out.push_back(static_cast<char>(std::tolower(c)));
        } else if (c == 0xC3 && i + 1 < s.size()) {
            unsigned char n = static_cast<unsigned char>(s[i + 1]);
            ++i;
            switch (n) {
            case 0x84: case 0xA4: out += "ae"; break;
            case 0x96: case 0xB6: out += "oe"; break;
            case 0x9C: case 0xBC: out += "ue"; break;
            case 0x9F: out += "ss"; break;
            case 0x80: case 0x81: case 0x82: case 0x83: case 0x85:
            case 0xA0: case 0xA1: case 0xA2: case 0xA3: case 0xA5: out.push_back('a'); break;
            case 0x87: case 0xA7: out.push_back('c'); break;
            case 0x88: case 0x89: case 0x8A: case 0x8B:
            case 0xA8: case 0xA9: case 0xAA: case 0xAB: out.push_back('e'); break;
            case 0x8C: case 0x8D: case 0x8E: case 0x8F:
            case 0xAC: case 0xAD: case 0xAE: case 0xAF: out.push_back('i'); break;
            case 0x91: case 0xB1: out.push_back('n'); break;
            case 0x92: case 0x93: case 0x94: case 0x95:
            case 0xB2: case 0xB3: case 0xB4: case 0xB5: out.push_back('o'); break;
            case 0x99: case 0x9A: case 0x9B:
            case 0xB9: case 0xBA: case 0xBB: out.push_back('u'); break;
            case 0x9D: case 0xBD: case 0xBF: out.push_back('y'); break;
            default: break;
            }
        } else if ((c == 0xC4 || c == 0xC5) && i + 1 < s.size()) {
            ++i;
        }
    }
    return out;
}

// Lowercases ANY script (UTF-16 invariant locale) and folds Latin diacritics to ASCII for closed-class
// lexicon matching (ä->ae, ö->oe, ü->ue, ß->ss, ł->l, đ->d, ø->o, ỗ->o ...). Non-Latin scripts
// (Cyrillic, Greek, CJK, Hangul, Arabic) are preserved lowercased instead of being silently dropped.
std::string NormalizeUtf8German(const std::string& s) {
    bool ascii = true;
    for (unsigned char c : s) { if (c >= 0x80) { ascii = false; break; } }
    if (ascii) {
        std::string out = s;
        for (char& ch : out) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        return out;
    }
    std::wstring w = Utf8ToWide(s);
    if (w.empty()) return std::string();
    std::wstring lw(w.size() + 4, L'\0');
    int ln = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, w.data(), static_cast<int>(w.size()),
                           lw.data(), static_cast<int>(lw.size()), nullptr, nullptr, 0);
    if (ln <= 0) lw = w; else lw.resize(static_cast<size_t>(ln));
    std::wstring out;
    out.reserve(lw.size() + 4);
    for (wchar_t c : lw) {
        switch (c) {
        case 0x00E4: out += L"ae"; continue; // ä
        case 0x00F6: out += L"oe"; continue; // ö
        case 0x00FC: out += L"ue"; continue; // ü
        case 0x00DF: out += L"ss"; continue; // ß
        case 0x00E6: out += L"ae"; continue; // æ
        case 0x0153: out += L"oe"; continue; // œ
        case 0x00F8: out += L"o"; continue;  // ø
        case 0x0142: out += L"l"; continue;  // ł
        case 0x0111: out += L"d"; continue;  // đ
        case 0x00F0: out += L"d"; continue;  // ð
        case 0x00FE: out += L"th"; continue; // þ
        case 0x0131: out += L"i"; continue;  // ı
        default: break;
        }
        if ((c >= 0x00C0 && c <= 0x024F) || (c >= 0x1E00 && c <= 0x1EFF)) {
            wchar_t buf[8] = { 0 };
            int fn = FoldStringW(MAP_COMPOSITE, &c, 1, buf, 8);
            if (fn > 0) {
                for (int k = 0; k < fn; ++k) {
                    if (buf[k] < 0x0300 || buf[k] > 0x036F) out.push_back(buf[k]);
                }
                continue;
            }
        }
        if (c >= 0x0300 && c <= 0x036F) continue; // stray combining marks
        out.push_back(c);
    }
    return WideToUtf8(out);
}

// Unicase scripts have no upper/lower distinction (Han, Hangul, Kana, Arabic, Hebrew, Thai, Devanagari):
// TitleCase shape tests can never fire there, so person slots must accept them explicitly.
bool IsUnicaseLetterCp(wchar_t c) {
    return (c >= 0x4E00 && c <= 0x9FFF) || (c >= 0x3400 && c <= 0x4DBF) || (c >= 0xF900 && c <= 0xFAFF) ||
           (c >= 0xAC00 && c <= 0xD7AF) || (c >= 0x1100 && c <= 0x11FF) || (c >= 0x3130 && c <= 0x318F) ||
           (c >= 0x3040 && c <= 0x30FF) || (c >= 0x31F0 && c <= 0x31FF) ||
           (c >= 0x0600 && c <= 0x06FF) || (c >= 0x0750 && c <= 0x077F) ||
           (c >= 0x0590 && c <= 0x05FF) || (c >= 0x0E00 && c <= 0x0E7F) || (c >= 0x0900 && c <= 0x097F);
}

bool IsUnicaseNameScript(const std::string& cw) {
    std::wstring w = Utf8ToWide(cw);
    if (w.empty() || w.size() > 8) return false;
    int letters = 0;
    for (wchar_t c : w) {
        if (IsUnicaseLetterCp(c)) ++letters;
        else if (c == 0x00B7 || c == 0x30FB || c == L'-') continue;
        else return false;
    }
    return letters >= 1;
}

// Synthetic OCR token for ink that Windows.Media.Ocr could not read (scripts without an installed recognizer)
const char* const kInkTokenText = "\xEF\xBF\xBD";
bool IsInkToken(const PS_Token& t) { return t.text == kInkTokenText; }

std::string ToLower(const std::string& s) {
    return NormalizeUtf8German(s);
}

bool EndsWithUtf8CommaOrLowQuote(const std::string& s) {
    if (s.empty()) return false;
    if (s.back() == ',') return true;
    // UTF-8 German low quote U+201E (\xE2\x80\x9E) or low single quote U+201A (\xE2\x80\x9A) from small-font OCR (e.g. "AD...,")
    if (s.size() >= 3) {
        std::string tail = s.substr(s.size() - 3);
        if (tail == "\xE2\x80\x9E" || tail == "\xE2\x80\x9A") return true;
    }
    return false;
}

int CountUtf8Letters(const std::string& w);
bool StartsWithUpperAlpha(const std::string& w);

// A recogniser prints the sharp s of large type as a capital B ("BergstraBe 41" for
// "Bergstraße 41"), and the fold does not turn the one into the other. The street rule
// reads that printed form as its word: the glyph carries two bowls, and a capital inside
// a lowercase word is no German spelling. One glyph, no more - a second character beside
// it, or a lowercase b, is left as read.
std::string StreetWordAsPrinted(const std::string& cw, const std::string& lw) {
    static const char kPrinted[] = "straBe";
    const size_t n = sizeof(kPrinted) - 1;
    if (cw.size() < n || cw.compare(cw.size() - n, n, kPrinted) != 0) return lw;
    return ToLower(cw.substr(0, cw.size() - n) + "strasse");
}

std::string CleanWord(const std::string& s) {
    std::string out = s;
    auto is_trim_ascii = [](char c) {
        return std::string(" \t\r\n.,:;!?()[]{}\"'<>|/+*#~").find(c) != std::string::npos;
    };
    auto trim_utf8_edge = [&](bool front) -> bool {
        static const char* u8_punct[] = {
            "\xE2\x80\xA6", // …
            "\xE2\x80\x9E", // „
            "\xE2\x80\x9C", // “
            "\xE2\x80\x9D", // ”
            "\xE2\x80\x98", // ‘
            "\xE2\x80\x99", // ’
            "\xE2\x80\x9A", // ‚
            "\xC2\xAB",     // «
            "\xC2\xBB",     // »
            "\xE2\x96\xB8", // ▸
            "\xE2\x96\xBE", // ▾
            "\xE2\x96\xBA", // ►
            "\xE2\x96\xBC", // ▼
            "\xE2\x80\xA2", // •
            "\xC2\xB7",     // ·
            "\xE2\x94\x9C", // ├
            "\xE2\x94\x94", // └
            "\xE2\x94\x80", // ─
            "\xE2\x94\x82", // │
            "\xE2\x80\x93", // –
            "\xE2\x80\x94", // —
        };
        for (const char* p : u8_punct) {
            size_t pl = std::strlen(p);
            if (out.size() >= pl) {
                if (front && out.compare(0, pl, p) == 0) {
                    out.erase(0, pl);
                    return true;
                }
                if (!front && out.compare(out.size() - pl, pl, p) == 0) {
                    out.erase(out.size() - pl, pl);
                    return true;
                }
            }
        }
        return false;
    };
    bool changed = true;
    while (changed && !out.empty()) {
        changed = false;
        while (!out.empty() && is_trim_ascii(out.front())) { out.erase(out.begin()); changed = true; }
        while (!out.empty() && is_trim_ascii(out.back())) { out.pop_back(); changed = true; }
        if (trim_utf8_edge(true)) changed = true;
        if (trim_utf8_edge(false)) changed = true;
    }
    // Strip single leading tree/person icon digit glued onto a TitleCase word ('8Müller' -> 'Müller', '8Mia' -> 'Mia')
    if (out.size() >= 4 && std::isdigit(static_cast<unsigned char>(out[0])) && !std::isdigit(static_cast<unsigned char>(out[1]))) {
        std::string tail = out.substr(1);
        if (StartsWithUpperAlpha(tail) && CountUtf8Letters(tail) >= 3) {
            out = tail;
        }
    }
    // Strip single leading ASCII uppercase icon glyph glued onto a pure TitleCase word ('OMüller' -> 'Müller', 'DSchmidt' -> 'Schmidt')
    if (out.size() >= 6 && static_cast<unsigned char>(out[0]) >= 'A' && static_cast<unsigned char>(out[0]) <= 'Z') {
        std::wstring ws = Utf8ToWide(out);
        if (ws.size() >= 6) {
            std::vector<WORD> ct(ws.size(), 0);
            if (GetStringTypeW(CT_CTYPE1, ws.data(), static_cast<int>(ws.size()), ct.data()) && (ct[1] & C1_UPPER) != 0) {
                bool rest_lower = true;
                for (size_t k = 2; k < ws.size(); ++k) {
                    if ((ct[k] & C1_LOWER) == 0) { rest_lower = false; break; }
                }
                if (rest_lower) out = out.substr(1);
            }
        }
    }
    return out;
}

bool IsCityOrPlacePrefix(const std::string& lw) {
    static const std::unordered_set<std::string> s = {
        "bad", "sankt", "st", "neu", "alt", "gross", "klein", "ober", "unter", "hohen", "nieder",
        "stadt", "markt", "burg", "schloss", "hafen", "flughafen", "bahnhof", "klinikum", "hotel"
    };
    return s.count(lw) > 0;
}

bool IsCamelCaseIdentifier(const std::string& cw) {
    // Rejects software identifiers like 'UserSessionManager' or 'NullPointerException' (uppercase after lowercase without '-'/'_').
    // Allows a single trailing uppercase character (e.g. ERP surname 'DiljiR') when no lowercase follows it.
    std::wstring ws = Utf8ToWide(cw);
    if (ws.size() < 4) return false;
    std::vector<WORD> ct(ws.size(), 0);
    if (!GetStringTypeW(CT_CTYPE1, ws.data(), static_cast<int>(ws.size()), ct.data())) return false;
    int transitions = 0;
    for (size_t i = 2; i < ws.size(); ++i) {
        if ((ct[i] & C1_UPPER) != 0 && (ct[i - 1] & C1_LOWER) != 0) {
            // Allow Scottish/Irish 'McDonald' / 'MacArthur' only when prefix is Mc/Mac
            std::wstring pre = ws.substr(0, i);
            if (pre == L"Mc" || pre == L"Mac") continue;
            ++transitions;
            if ((i + 1 < ws.size() && (ct[i + 1] & C1_LOWER) != 0) || transitions >= 2) {
                return true;
            }
        }
    }
    return false;
}

bool IsTwoUpperPrefixName(const std::string& cw) {
    // ERP user-list surnames with leading initial prefix like 'GAvdylaj' or 'ADilji' (2 uppercase + >= 2 lowercase)
    std::wstring ws = Utf8ToWide(cw);
    if (ws.size() < 4) return false;
    std::vector<WORD> ct(ws.size(), 0);
    if (!GetStringTypeW(CT_CTYPE1, ws.data(), static_cast<int>(ws.size()), ct.data())) return false;
    if ((ct[0] & C1_UPPER) == 0 || (ct[1] & C1_UPPER) == 0) return false;
    int lowers = 0;
    for (size_t i = 2; i < ws.size(); ++i) {
        if ((ct[i] & C1_LOWER) != 0) ++lowers;
        else if (ws[i] != L'-' && ws[i] != L'\'' && (ct[i] & C1_UPPER) == 0) return false;
    }
    return lowers >= 2;
}

int CountUtf8Letters(const std::string& w) {
    if (w.empty()) return 0;
    int wlen = MultiByteToWideChar(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0);
    if (wlen <= 0) return -1;
    std::wstring ws(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), ws.data(), wlen);
    std::vector<WORD> ctypes(static_cast<size_t>(wlen), 0);
    if (!GetStringTypeW(CT_CTYPE1, ws.data(), wlen, ctypes.data())) return -1;

    int count = 0;
    for (int i = 0; i < wlen; ++i) {
        if ((ctypes[i] & C1_ALPHA) != 0) {
            ++count;
        } else if (ws[i] != L'\'' && ws[i] != L'\u2019' && ws[i] != L'-' && ws[i] != L'_') {
            return -1;
        }
    }
    return count;
}

bool IsTitleCase(const std::string& w) {
    if (w.size() < 2) return false;
    int wlen = MultiByteToWideChar(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0);
    if (wlen < 2) return false;
    std::wstring ws(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), ws.data(), wlen);
    std::vector<WORD> ctypes(static_cast<size_t>(wlen), 0);
    if (!GetStringTypeW(CT_CTYPE1, ws.data(), wlen, ctypes.data())) return false;

    if ((ctypes[0] & C1_UPPER) == 0) return false;
    int lower_count = 0;
    for (int i = 1; i < wlen; ++i) {
        if ((ctypes[i] & C1_LOWER) != 0) {
            ++lower_count;
        } else if ((ctypes[i] & C1_UPPER) == 0 && ws[i] != L'\'' && ws[i] != L'\u2019' && ws[i] != L'-' && ws[i] != L'_') {
            return false;
        }
    }
    return lower_count >= 1;
}

bool IsAllUpperNameLetters(const std::string& w) {
    if (w.size() < 2) return false;
    int wlen = MultiByteToWideChar(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0);
    if (wlen < 2) return false;
    std::wstring ws(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), ws.data(), wlen);
    std::vector<WORD> ctypes(static_cast<size_t>(wlen), 0);
    if (!GetStringTypeW(CT_CTYPE1, ws.data(), wlen, ctypes.data())) return false;

    int upper_count = 0;
    for (int i = 0; i < wlen; ++i) {
        if ((ctypes[i] & C1_UPPER) != 0) {
            ++upper_count;
        } else if (ws[i] != L'\'' && ws[i] != L'\u2019' && ws[i] != L'-' && ws[i] != L'_') {
            return false;
        }
    }
    return upper_count >= 2;
}

bool StartsWithUpperAlpha(const std::string& w) {
    if (w.empty()) return false;
    int wlen = MultiByteToWideChar(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0);
    if (wlen < 1) return false;
    std::wstring ws(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), ws.data(), wlen);
    WORD ctype = 0;
    if (!GetStringTypeW(CT_CTYPE1, ws.data(), 1, &ctype)) return false;
    return (ctype & C1_UPPER) != 0;
}

bool HasNonNameAbstractSuffix(const std::string& lw) {
    if (lw.size() < 5) return false;
    static const char* suffixes[] = {
        "ung", "heit", "keit", "schaft", "tion", "taet", "anz", "enz", "nis",
        "plan", "zeit", "liste", "bereich", "modus", "status", "datum", "nummer",
        "fehler", "meldung", "schritt", "schritte", "datei", "dateien", "ordner",
        "konto", "fenster", "leiste", "taste", "anzeige", "ansicht", "speicher",
        "suche", "filter", "hilfe", "system", "version", "abteilung",
        "ische", "liche", "bare", "lose", "hafte", "ierte"
    };
    for (const char* suf : suffixes) {
        size_t sl = std::strlen(suf);
        if (lw.size() >= sl + 2 && lw.compare(lw.size() - sl, sl, suf) == 0) {
            return true;
        }
    }
    return false;
}

// Purely common English dictionary nouns/adjectives/seasons/colors (no personal names stored).
const std::unordered_set<std::string>& AmbiguousDictionaryWords() {
    static const std::unordered_set<std::string> s = {
        "woods", "waters", "may", "hall", "april", "june", "west", "north",
        "stone", "baker", "cook", "hunter", "ford", "lane", "hill", "green",
        "brown", "white", "black", "king", "long", "little", "young", "fox",
        "wolf", "winter", "summer", "rose", "lily", "page", "bell", "cross",
        "marsh", "bush", "rice", "clay", "star", "strong", "swift", "frank",
        "brooks", "reed", "chase", "grant", "park", "gray", "grove", "hart",
        "hope", "joy", "lake", "moon", "moss", "noble", "price", "rich",
        "rock", "snow", "steel", "urban", "vale", "wade", "ward", "wells",
        "wild", "wise", "wren", "paris", "london", "apple"
    };
    return s;
}

const std::unordered_set<std::string>& Honorifics() {
    static const std::unordered_set<std::string> s = {
        "mr", "mrs", "ms", "miss", "dr", "prof", "sir", "madam", "herr", "herrn", "frau", "hr", "fr",
        // closed-class academic/professional title chain parts (Dr. med., Prof. Dr. rer. nat., Dipl.-Ing.)
        "fraeulein", "med", "rer", "nat", "phil", "jur", "dent", "vet", "habil", "dipl", "ing", "dipl-ing",
        "mag", "doktor", "professor", "mme", "mlle", "dott", "sig", "sra", "sr"
    };
    return s;
}

// Title-chain words that are titles/roles themselves (never a name even when standing alone after a salutation)
bool IsTitleChainWord(const std::string& lw) {
    return Honorifics().count(lw) > 0;
}

// Closed-class legal-form / company syntax (any language). Never test-specific head nouns.
bool IsLegalFormToken(const std::string& raw, const std::string& lw) {
    static const std::unordered_set<std::string> lf = {
        "gmbh", "mbh", "kgaa", "ohg", "gbr", "e.k", "e.k.", "e.v", "e.v.", "s.p.a", "s.p.a.", "spa", "s.r.l", "s.r.l.",
        "srl", "s.a", "s.a.", "ltd", "ltd.", "inc", "inc.", "llc", "plc", "corp", "corp.", "co", "co.", "sarl", "s.a.r.l.",
        "b.v", "b.v.", "n.v", "n.v.", "a.g", "a.g.", "s.l", "s.l.", "oy", "aps", "gmbh&co", "ggmbh", "kg,", "ag,"
    };
    std::string r = raw;
    while (!r.empty() && (r.back() == ',' || r.back() == ';')) r.pop_back();
    if (r == "&" || r == "+" || r.find('&') != std::string::npos) return true;
    std::string rl = NormalizeUtf8German(r);
    if (lf.count(rl) || lf.count(lw)) return true;
    // Upper-case-only short legal forms (avoid surnames like 'Ag', 'Kg' typed in TitleCase)
    if (r == "AG" || r == "KG" || r == "UG" || r == "SE" || r == "SA" || r == "NV" || r == "BV" || r == "AB" || r == "AS" || r == "OHG") return true;
    return false;
}

// Placeholder cells meaning "no value" (k. A., n/a, unbekannt, null, NN, -, ...)
bool IsPlaceholderText(const std::string& joined_norm) {
    std::string t;
    for (char c : joined_norm) if (c != ' ') t.push_back(c);
    static const std::unordered_set<std::string> ph = {
        "k.a.", "k.a", "ka", "n/a", "n.a.", "na", "unbekannt", "unknown", "null", "nil", "nn", "n.n.", "-", "--", "---",
        "/", "?", "??", "keine", "keiner", "none", "leer", "empty", "tbd", "xxx", "x", "unbenannt", "anonym", "anonymous",
        "\xE2\x80\x93", "\xE2\x80\x94", "o.a.", "ohne", "entfaellt", "n.v.", "nv",
        "test", "testo", "tester", "tst", "tsttesto", "testotest", "testotester", "dummy"
    };
    if (ph.count(t) > 0) return true;
    if (t.size() >= 6 && t.size() <= 11 &&
        (t.rfind("unb", 0) == 0 || t.rfind("unt", 0) == 0 || t.rfind("uni", 0) == 0) &&
        t.compare(t.size() - 2, 2, "nt") == 0) return true;
    return false;
}

// Contact/attention trigger labels that introduce a person name in free text ("Kontakt: <Name>, Tel. ...")
bool IsPersonTriggerLabel(const std::string& lw) {
    static const std::unordered_set<std::string> s = {
        "kontakt", "ansprechpartner", "ansprechpartnerin", "kontaktperson", "contact", "attn", "attention",
        "bearbeiter", "bearbeiterin", "sachbearbeiter", "sachbearbeiterin", "empfaenger", "empfaengerin",
        "absender", "absenderin", "verfasser", "verfasserin", "autor", "autorin", "inhaber", "inhaberin",
        "vertreter", "vertreterin", "patient", "patientin", "mitarbeiter", "mitarbeiterin", "name", "kunde", "kundin",
        "unterzeichner", "teilnehmer", "teilnehmerin", "beauftragter", "zustaendig", "verantwortlich", "owner", "assignee",
        "pruefer", "prueferin", "erfasser", "erfasserin", "einsender", "antragsteller", "antragstellerin",
        "benutzer", "user", "fahrer", "fahrerin", "vorgesetzter", "vorgesetzte", "projektleiter", "projektleiterin",
        "notfallkontakt"
    };
    return s.count(lw) > 0;
}

// OCR-typo-tolerant check ONLY for colon-terminated form labels (e.g. blurry 'Vertretenn:' for 'Vertreterin:')
bool IsColonPersonTriggerLabel(const std::string& lw) {
    if (IsPersonTriggerLabel(lw)) return true;
    if (lw.size() < 7) return false;
    static const char* const kPrefixes[] = {
        "vertrete", "vertretu", "mitarbeit", "vorgesetz", "sachbearb", "ansprechp", "antragst", "bearbeit"
    };
    for (const char* p : kPrefixes) {
        if (lw.rfind(p, 0) == 0) return true;
    }
    return false;
}

// Name particles (nobiliary / patronymic) that may sit between or before name tokens
bool IsNameParticle(const std::string& lw) {
    static const std::unordered_set<std::string> s = {
        "van", "von", "der", "den", "de", "la", "le", "da", "das", "dos", "do", "del", "della", "di", "du", "des",
        "zu", "zur", "ter", "ten", "te", "al", "el", "bin", "ibn", "bint", "ben", "y", "e", "af", "av", "o", "oe", "mac", "st", "dei"
    };
    return s.count(lw) > 0;
}

const std::unordered_set<std::string>& GreetingOrRole() {
    static const std::unordered_set<std::string> s = {
        "hi", "hey", "hello", "dear", "thanks", "assigned", "author", "reviewer",
        "owner", "agent", "nurse", "from", "to", "cc", "by", "ping", "ask",
        "attention", "attn", "hola", "hallo", "guten", "liebe", "lieber", "danke"
    };
    return s;
}

const std::unordered_set<std::string>& UIStopwords() {
    static const std::unordered_set<std::string> s = {
        "save", "cancel", "submit", "settings", "profile", "invoice", "dashboard",
        "first", "last", "name", "given", "family", "email", "phone", "address",
        "street", "billing", "shipping", "status", "open", "closed", "comment",
        "search", "file", "edit", "view", "help", "home", "inbox", "slack",
        "teams", "jira", "linear", "patient", "portal", "order", "total",
        "amount", "balance", "account", "transfer", "wire", "bank", "card",
        "credit", "debit", "tax", "ssn", "dob", "date", "birth", "born",
        "assigned", "author", "reviewer", "owner", "manager", "department",
        "role", "title", "company", "city", "state", "zip", "country", "id",
        "key", "token", "secret", "password", "login", "sign", "please",
        "verify", "check", "review", "confirm", "approve", "reject", "redact",
        "export", "doctor", "nurse", "agent", "client", "customer", "employee",
        "signed", "witness", "today", "acme", "corp", "system", "empty", "none",
        "blank", "n/a", "null", "true", "false", "welcome", "hello", "hey", "hi",
        // German UI, departments, shift schedules, timecodes, cities, generic nouns & grammar words (zero personal names)
        "abteilung", "abteilungen", "abteilungsname", "abteilungsleitung", "bereich", "bereiche",
        "team", "teams", "teamleitung", "gruppe", "gruppen", "leitung",
        "geschaeftsfuehrung", "vorstand", "vertrieb", "verkauf", "einkauf", "beschaffung",
        "buchhaltung", "rechnungswesen", "finanzen", "controlling", "personal",
        "personalabteilung", "hr", "human", "resources", "marketing", "kommunikation",
        "produktion", "fertigung", "logistik", "lager", "versand", "disposition",
        "support", "service", "kundenservice", "kundendienst", "it-support", "it-abteilung",
        "edv", "technik", "entwicklung", "forschung", "verwaltung", "administration",
        "empfang", "zentrale", "sekretariat", "assistenz", "standort", "filiale",
        "niederlassung", "werk", "recht", "rechtsabteilung", "qualitaet",
        "qualitaetssicherung", "qualitaetsmanagement", "innendienst", "aussendienst",
        "betriebsrat", "projektmanagement", "beratung", "consulting", "kasse", "pflege",
        "station", "labor", "praxis", "kanzlei", "organisation", "struktur", "uebersicht",
        "mitarbeiter", "mitarbeiterin", "mitarbeiterliste", "telefonliste", "ansprechpartner", "kontakt",
        "kontakte", "funktion", "position", "stelle", "kostenstelle", "vorname", "rufname",
        "nachname", "familienname", "zuname", "telefon", "mobil", "handy", "durchwahl", "fax",
        "e-mail", "mail", "adresse", "anschrift", "wohnort", "geburtsdatum", "geburtstag",
        "raum", "etage", "buero", "aktiv", "inaktiv", "online", "offline", "abwesend",
        "verfuegbar", "beschaeftigt", "privateshot", "demo", "in-ram", "beispiel",
        "dokument", "dokumente", "datei", "dateien", "bearbeiten", "ansicht", "hilfe", "speichern", "loeschen",
        "suche", "suchen", "filter", "einstellungen", "profil", "konto", "passwort",
        "anmelden", "abmelden", "schliessen", "oeffnen", "drucken", "teilen", "weiter",
        "zurueck", "bestaetigen", "uebernehmen", "abbrechen", "vorschau", "optionen", "eigenschaften",
        "details", "menue", "ordner", "fenster", "registerkarte", "bildschirm", "bereich",
        "ok", "ja", "nein", "gmbh", "mbh", "ohg", "kgaa", "ag", "kg", "ug", "inc", "llc", "ltd",
        "sap", "edv", "crm", "erp", "pdf", "png", "jpg", "csv", "xml", "json", "html",
        "http", "https", "url", "api", "sql", "usb", "cpu", "ram", "gpu", "vpn", "lan",
        "iban", "bic", "ust", "mwst", "din", "iso", "eu", "usa", "uk", "de", "ch", "at",
        "plz", "str", "tel", "nr", "abt", "std", "min", "sek", "kw", "kalenderwoche",
        "sachbearbeiter", "bearbeiter", "benutzer", "kunde", "kunden", "kundin", "empfaenger", "absender", "verfasser",
        "kollege", "kollegin", "kollegen", "vorgesetzter", "vorgesetzte",
        "cluster", "server", "production", "staging", "environment", "gateway", "timeout",
        "auftrag", "schicht", "regulaere", "normalzeit", "gebucht", "geprueft",
        "projekte", "auftraege", "rechnungen", "berichte", "nachrichten", "termine", "kalender", "produkte", "artikel", "bestellungen",
        "feste", "fest", "pause", "pausen", "pa", "pausenzeiten", "pausenzeit",
        "schicht", "schichten", "schichtplan", "dienstplan", "einsatzplan", "personalplan",
        "wochenplan", "monatsplan", "tagesplan", "fruehschicht", "spaetschicht", "nachtschicht",
        "tagschicht", "frueh", "spaet", "nacht", "zwischendienst", "dienst", "bereitschaft",
        "rufbereitschaft", "urlaub", "resturlaub", "sonderurlaub", "krank", "krankheit",
        "krankmeldung", "frei", "freizeit", "ausgleich", "gleittag", "ausfall", "vertretung",
        "springer", "reserve", "vollzeit", "teilzeit", "minijob", "aushilfe", "azubi",
        "mo-fr", "mo-do", "mo-sa", "mo-so", "sa-so", "woe", "objektleitung", "putzkraft",
        "manuell", "veraendert", "abholung", "schnittstelle", "verrundet", "gesperrt", "unterbrechung", "tagessaldo", "legende",
        "auszubildende", "werkstudent", "praktikant", "vz", "tz", "stunde", "stunden",
        "beginn", "ende", "start", "stopp", "dauer", "gesamt", "summe", "saldo", "soll",
        "ist", "differenz", "mittag", "mittagspause", "arbeitszeit", "kernzeit", "gleitzeit",
        "ueberstunden", "feiertag", "wochenende", "anwesend", "geplant", "genehmigt",
        "erledigt", "storniert", "intern", "extern", "sonstiges", "hinweis", "hinweise", "bemerkung",
        "notiz", "notizen", "info", "wartezeit", "normale", "regulaer", "extra", "spezial", "flexibel",
        "fix", "tag", "tage", "woche", "monat", "monate", "monaten", "monats", "jahr", "jahre", "jahres", "datum", "uhr", "uhrzeit",
        "neue", "neuer", "neues", "alte", "erste", "zweite", "letzte", "aktuelle", "offene", "weitere", "alle", "keine",
        "schritte", "aufgaben", "punkte", "version", "inhalt", "kapitel", "bilder", "downloads",
        "der", "die", "das", "ein", "eine", "einer", "einem", "einen", "eines", "des", "dem", "den",
        "und", "oder", "mit", "bei", "von", "zu", "zur", "zum", "vom", "fuer", "ueber", "unter", "auf", "aus", "nach", "als",
        "the", "and", "for", "with", "from", "this", "that", "your", "our", "new", "all",
        "windows", "microsoft", "google", "chrome", "edge", "firefox", "safari", "adobe", "acrobat",
        "visual", "studio", "code", "word", "excel", "powerpoint", "outlook", "explorer", "defender", "office", "git", "github", "snagit",
        "mo", "di", "mi", "do", "fr", "sa", "so",
        "deutschland", "germany", "oesterreich", "schweiz", "berlin", "muenchen",
        "hamburg", "koeln", "frankfurt", "stuttgart", "duesseldorf", "dortmund",
        "essen", "leipzig", "bremen", "dresden", "hannover", "nuernberg", "karlsruhe",
        "mannheim", "augsburg", "wiesbaden", "bonn", "muenster", "freiburg",
        "januar", "februar", "maerz", "juni", "juli", "august", "september",
        "oktober", "november", "dezember", "montag", "dienstag", "mittwoch",
        "donnerstag", "freitag", "samstag", "sonntag", "heute", "gestern", "morgen",
        "monday", "tuesday", "wednesday", "thursday", "friday", "saturday", "sunday",
        "january", "february", "march", "july", "august", "september", "october", "november", "december",
        "world", "welt", "timer", "slider", "editor", "monitor", "monitore",
        "tagdienst", "fruehdienst", "spaetdienst", "nachtdienst", "bereitschaft",
        "interne", "interner", "chat-notiz", "teil-angaben", "angaben", "pruefhinweise",
        "projekt", "geb", "erstellt", "freigabe", "entwurf", "unterzeichnet",
        "abgekuerzt", "kontrolle", "zeuge", "personal-", "einsatzuebersicht",
        "kompakt", "auswahl", "daten", "tabelle", "bericht", "seite", "rot", "gelb", "gruen",
        // Generic organisational-function nouns (departments / desks / sites; closed business vocabulary, no names)
        "datenschutz", "wareneingang", "warenausgang", "arbeitsschutz", "arbeitssicherheit", "quality", "assurance",
        "desk", "helpdesk", "servicedesk", "lagerhalle", "halle", "poststelle", "pforte", "hausmeister", "hausverwaltung",
        "facility", "management", "sales", "purchasing", "procurement", "accounting", "finance", "legal", "operations",
        "reception", "frontdesk", "geschaeftsleitung", "betriebsleitung", "werksleitung", "kundenbetreuung",
        "qualitaetskontrolle", "instandhaltung", "werkstatt", "zentrallager", "sued", "nord", "mitte", "ost",
        "rechnungspruefung", "personalwesen", "rezeption", "office", "backoffice", "hotline", "callcenter",
        "unbekannt", "anonym", "fraeulein", "doktor", "professor",
        "montage", "anlegen", "entfernen", "drucken", "auswertungen", "freigabemanager", "monatsabschluss",
        "jahresabschluss", "ueberstunden", "ausbezahlen", "anwesenheitsliste", "tagesuebersicht", "buchungsliste",
        "zeitplaner", "urlaubsplaner", "urlaubsantraege", "stammdaten", "zeiterfassung", "suchtext", "eingeben",
        "ausgeschieden", "schueler", "auszubildender", "facharbeiter", "kuechenchef", "meister", "servicekraft",
        "bauleiter", "buerokraft", "festanstellung", "minijob", "mini-job", "wochen", "monatsmodell", "modell",
        "assistenz", "gf", "a-werkstatt", "test", "testo", "tester", "tst",
        "personalakte", "patientenakte", "mitarbeiterakte", "kundenakte", "fallakte", "akte", "stammblatt", "datenblatt", "modul",
        // English software, AI/CLI tooling, web/DOM & game UI vocabulary (zero personal names)
        "setup", "automation", "automations", "object", "spread", "hook", "hooks", "plugin", "plugins",
        "claude", "openai", "gemini", "copilot", "browser", "button", "buttons", "setting", "settings",
        "config", "configuration", "default", "defaults", "custom", "install", "installer", "uninstall",
        "update", "updates", "upgrade", "download", "upload", "import", "export", "folder", "folders",
        "screen", "screenshot", "window", "panel", "sidebar", "toolbar", "header", "footer", "modal",
        "dialog", "popup", "menu", "submenu", "theme", "agent", "agents", "model", "models", "prompt",
        "prompts", "output", "outputs", "input", "inputs", "result", "results", "example", "examples",
        "sample", "samples", "readme", "license", "changelog", "feature", "features", "syntax",
        "function", "functions", "method", "methods", "variable", "array", "boolean", "async", "await",
        "lure", "bolt", "quest", "quests", "skill", "skills", "damage", "armor", "weapon", "weapons",
        "mana", "stamina", "guild", "inventory", "respawn"
    };
    return s;
}

const std::unordered_set<std::string>& StreetSuffixes() {
    static const std::unordered_set<std::string> s = {
        "st", "street", "ave", "avenue", "blvd", "boulevard", "rd", "road",
        "dr", "drive", "ln", "lane", "way", "ct", "court", "pl", "plaza",
        "terrace", "pkwy", "str", "strasse", "platz", "allee", "weg", "gasse",
        "ring", "damm", "ufer", "chaussee", "apt", "suite", "ste"
    };
    return s;
}

bool HasPunctLabelBoundary(const std::string& raw) {
    if (raw.empty()) return true;
    char f = raw.front();
    char b = raw.back();
    if (f == '(' || f == '[' || f == '{' || f == '/' || f == '|' ||
        f == '*' || f == '#' || f == '>' || f == '<' || f == '~' ||
        f == '+' || f == '=' || f == '`') {
        return true;
    }
    if (b == ':' || b == '-' || b == '/' || b == '|') return true;
    return false;
}

// Hyphen/dot compound parts must each be a plausible name word. 'Anna-Lena' passes
// ('Anna' + 'Lena'); recogniser debris like 'Hil-i' (a ClearType misread of 'Hilfe')
// fails on the one-letter remainder, and a file name like 'Protokoll.pdf' fails
// because a real part is TitleCase with at least three letters.
bool CompoundPartsPlausible(const std::string& cw) {
    int wlen = MultiByteToWideChar(CP_UTF8, 0, cw.data(), static_cast<int>(cw.size()), nullptr, 0);
    if (wlen <= 0) return false;
    std::wstring ws(static_cast<size_t>(wlen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, cw.data(), static_cast<int>(cw.size()), ws.data(), wlen);
    std::vector<WORD> ctypes(static_cast<size_t>(wlen), 0);
    if (!GetStringTypeW(CT_CTYPE1, ws.data(), wlen, ctypes.data())) return false;
    int part_start = 0;
    int part_len = 0;
    bool split_seen = false;
    bool all_ok = true;
    for (int i = 0; i <= wlen; ++i) {
        if (i == wlen || ws[i] == L'-' || ws[i] == L'.') {
            split_seen = true;
            if (part_len < 3 || (ctypes[part_start] & C1_UPPER) == 0) all_ok = false;
            for (int j = part_start; j < part_start + part_len; ++j) {
                if ((ctypes[j] & C1_ALPHA) == 0) all_ok = false;
            }
            part_start = i + 1;
            part_len = 0;
        } else {
            ++part_len;
        }
    }
    if (!split_seen) return true;
    return all_ok;
}

// ClearType can damage the label too ('Gebur1sdatum' for 'Geburtsdatum'): an exact
// match OR the same length with exactly one substitution counts as a DOB label hit.
//
// The substitution must be a DIGIT: ClearType turns a letter into a digit ('t' -> '1'),
// not into another letter. A letter-for-letter swap is a different word, and one letter
// is enough to make a first name look like a label - 'Birte' is one letter from 'birth',
// and a chat timestamp behind it would be redacted as a date of birth.
bool DobLabelHit(const std::string& w) {
    static const std::unordered_set<std::string> dob_labels = {
        "dob", "birth", "born", "geburtsdatum", "geburtstag", "geb", "geboren"
    };
    if (dob_labels.count(w)) return true;
    for (const std::string& lbl : dob_labels) {
        if (lbl.size() != w.size()) continue;
        int subs = 0;
        bool ziffer_gtauscht = false;
        for (size_t j = 0; j < w.size(); ++j) {
            if (w[j] == lbl[j]) continue;
            ++subs;
            if (subs > 1) break;
            if (std::isdigit(static_cast<unsigned char>(w[j])) !=
                std::isdigit(static_cast<unsigned char>(lbl[j]))) {
                ziffer_gtauscht = true;
            }
        }
        // 'break', not 'return': the labels live in an unordered set, so an early
        // return would make the verdict depend on the iteration order.
        if (subs == 1 && ziffer_gtauscht) return true;
    }
    return false;
}

// A date of birth is a date. The shapes are the ones the engine treats as a date
// everywhere else: '27.07.1991', '1991-07-27' and the compact '27071991'.
// A clock time ('09:21') is not a date - it must never become a date-of-birth region.
bool IstDatumsform(const std::string& cw) {
    static const std::regex re_datum(
        R"(^(?:\d{2}[/\-.]\d{2}[/\-.]\d{4}|\d{4}[/\-.]\d{2}[/\-.]\d{2}|\d{8})$)");
    return std::regex_match(cw, re_datum);
}

bool IsNameShape(const PS_Token& t, int min_letters = 3) {
    if (HasPunctLabelBoundary(t.text)) return false;
    std::string cw = CleanWord(t.text);
    // ClearType reads the hyphen of 'Anna-Lena' as a dot ('Anna.Lena'); a dot is not a
    // name character for the letter-count and titlecase gates. A dotted compound is
    // accepted only when every part is a real name word, which rejects file names
    // ('Protokoll.pdf') and keeps the hyphen gate for debris ('Hil-i').
    bool dotted_compound = cw.find('.') != std::string::npos && CompoundPartsPlausible(cw);
    if (!dotted_compound) {
        int letters = CountUtf8Letters(cw);
        if (letters < min_letters) return false;
    }
    if (IsCamelCaseIdentifier(cw)) return false;
    std::string lw = NormalizeUtf8German(cw);
    if (static_cast<int>(lw.size()) < min_letters) return false;
    if (UIStopwords().count(lw) || Honorifics().count(lw) || GreetingOrRole().count(lw) || HasNonNameAbstractSuffix(lw)) return false;
    if (IsTitleCase(cw)) return CompoundPartsPlausible(cw);
    return dotted_compound;
}

bool IsCommaNameCandidate(const PS_Token& t) {
    if (HasPunctLabelBoundary(t.text)) return false;
    std::string cw = CleanWord(t.text);
    int letters = CountUtf8Letters(cw);
    if (letters < 2) return false;
    if (IsCamelCaseIdentifier(cw)) return false;
    std::string lw = NormalizeUtf8German(cw);
    if (lw.size() < 2) return false;
    if (UIStopwords().count(lw) || Honorifics().count(lw) || GreetingOrRole().count(lw) || HasNonNameAbstractSuffix(lw)) return false;
    return StartsWithUpperAlpha(cw) && (IsTitleCase(cw) || IsAllUpperNameLetters(cw) || letters >= 2);
}

bool IsFlexibleNameToken(const PS_Token& t, int min_letters = 3) {
    if (IsNameShape(t, min_letters)) return true;
    if (HasPunctLabelBoundary(t.text)) return false;
    std::string cw = CleanWord(t.text);
    int letters = CountUtf8Letters(cw);
    if (letters < min_letters) return false;
    std::string lw = NormalizeUtf8German(cw);
    if (UIStopwords().count(lw) || Honorifics().count(lw) || GreetingOrRole().count(lw) || HasNonNameAbstractSuffix(lw)) return false;
    return IsAllUpperNameLetters(cw);
}

// The name-shape test for a plain word (the file name parts are not OCR tokens).
bool IsNameShapeText(const std::string& word) {
    PS_Token stub{0, word, 0, 0, 0, 0, 1.0f, 0, 0};
    return IsNameShape(stub);
}

} // namespace

bool IsNameShapeWord(const std::string& word) { return IsNameShapeText(word); }

namespace {

// The separator bars of the '_' in a word: the anchors for a name inside a file name.
// Only words that carry an underscore are measured - the ink analysis needs the box
// of the word, and a word without a separator has no sub-word name to place.
void AnnotateSeparatorBars(const std::vector<uint8_t>& bgra, int w, int h, std::vector<PS_Token>& tokens) {
    for (PS_Token& tok : tokens) {
        if (tok.text.find('_') == std::string::npos) continue;
        if (tok.w <= 0 || tok.h <= 0) continue;
        tok.sep_bars = FindSeparatorBars(bgra.data(), w, h, tok.x, tok.y, tok.w, tok.h);
    }
}

// Initial token: 'J.' / 'J.-P.' / 'M.' (explicit period required; a bare OCR pipe 'I' / 'l' is never an initial)
bool IsInitialToken(const std::string& raw) {
    std::string r = raw;
    while (!r.empty() && (r.back() == ',' || r.back() == ';')) r.pop_back();
    if (r.size() == 2 && std::isupper(static_cast<unsigned char>(r[0])) && r[1] == '.') return true;
    if (r.size() == 5 && std::isupper(static_cast<unsigned char>(r[0])) && r[1] == '.' && r[2] == '-' &&
        std::isupper(static_cast<unsigned char>(r[3])) && r[4] == '.') return true;
    return false;
}

// Sort number or alphanumeric code prefix ('0001', '00001', 'A01', 'D0062', '50014', 'OOO1') - never part of a person name
bool IsSortOrCodeToken(const std::string& cw) {
    if (cw.empty()) return false;
    int digits = 0, alphas = 0, lowers = 0, zero_like = 0;
    for (unsigned char ch : cw) {
        if (std::isdigit(ch)) { ++digits; if (ch == '0' || ch == '1') ++zero_like; }
        else if (std::isalpha(ch)) {
            ++alphas;
            if (std::islower(ch)) ++lowers;
            if (ch == 'O' || ch == 'o' || ch == 'I' || ch == 'l') ++zero_like;
        }
    }
    if (digits > 0 && alphas == 0) return true;
    if (digits >= 2) return true;
    // Do NOT misclassify OCR-garbled TitleCase names with a stray trailing digit ('Hadda4' for 'Haddad,', 'Meier1') as sort codes!
    if (digits == 1 && lowers >= 3 && std::isupper(static_cast<unsigned char>(cw[0])) &&
        cw.find_first_of("-_/") == std::string::npos) {
        return false;
    }
    if (digits == 1 && (!std::isalpha(static_cast<unsigned char>(cw[0])) || cw.size() <= 4 ||
                        std::isdigit(static_cast<unsigned char>(cw[0])) || std::isdigit(static_cast<unsigned char>(cw.back())))) return true;
    if (cw.size() >= 3 && zero_like == static_cast<int>(cw.size())) return true;
    return false;
}

// Lenient person-slot token test (used ONLY inside structurally confirmed person slots: typed person columns,
// title chains, 'Kontakt:' triggers, address-block recipient lines). Accepts any script, unicase runs,
// OCR-garbled non-Latin words ('Mop03' for 'Мороз' when no Cyrillic recognizer is installed) and unreadable ink.
bool IsPersonSlotToken(const PS_Token& t, const std::string& cw, const std::string& lw) {
    if (IsInkToken(t)) return true;
    if (cw.empty() || t.text.find('@') != std::string::npos) return false;
    if (!t.text.empty() && t.text.back() == ':') return false;
    if (UIStopwords().count(lw) || GreetingOrRole().count(lw)) return false;
    if (IsUnicaseNameScript(cw)) return true;
    if (IsInitialToken(t.text)) return true;
    std::wstring w = Utf8ToWide(cw);
    if (w.empty()) return false;
    std::vector<WORD> ct(w.size(), 0);
    if (!GetStringTypeW(CT_CTYPE1, w.data(), static_cast<int>(w.size()), ct.data())) return false;
    int letters = 0, digits = 0, other = 0;
    for (size_t k = 0; k < w.size(); ++k) {
        if (ct[k] & C1_ALPHA) ++letters;
        else if (ct[k] & C1_DIGIT) ++digits;
        else if (w[k] >= 0x0300 && w[k] <= 0x036F) continue; // decomposed diacritics (Hồ, Đỗ in NFD)
        else if (w[k] == L'\'' || w[k] == L'\u2019' || w[k] == L'-' || w[k] == L'_' || w[k] == L'.') continue;
        else ++other;
    }
    if (letters >= 1 && w.size() == 1 && (!t.text.empty() && t.text.back() == ',')) return true; // 1-glyph OCR of CJK surname ('ß,')
    if (letters < 1 || (letters < 2 && w.size() < 2)) return false;
    if (digits > 0 && digits > letters) return false;
    if (other > 1) return false;
    return true;
}

// Strip leading digits/separators, trailing stray icon digit ('Meier1'), glued single icon glyphs ('DSchmidt'/'vMüller'),
// and 1-2 internal OCR digit glitches ('Müll3r1' -> 'Müller')
std::string CleanLfmAlphaToken(const std::string& raw) {
    std::string s = CleanWord(raw);
    // Strip leading digits and separators ('00001-Müller' -> 'Müller')
    size_t p = 0;
    while (p < s.size() && (std::isdigit(static_cast<unsigned char>(s[p])) || s[p] == '-' || s[p] == '_' || s[p] == '.' || s[p] == '/')) ++p;
    if (p > 0) s = s.substr(p);

    const bool no_code_sep = (s.find_first_of("-_/@") == std::string::npos);
    // Strip trailing single stray digit when preceded by >= 3 alpha letters ('Meier1' / 'Müll3r1')
    if (no_code_sep && s.size() >= 4 && std::isdigit(static_cast<unsigned char>(s.back())) &&
        !std::isdigit(static_cast<unsigned char>(s[s.size() - 2]))) {
        int pre_l = 0;
        for (size_t k = 0; k + 1 < s.size(); ++k) {
            unsigned char ch = static_cast<unsigned char>(s[k]);
            if (std::isalpha(ch) || ch >= 0x80) ++pre_l;
        }
        if (pre_l >= 3) s.pop_back();
    }

    // Strip glued single ASCII uppercase icon char ('OMüller', 'DSchmidt', 'PMai')
    if (s.size() >= 4 && static_cast<unsigned char>(s[0]) >= 'A' && static_cast<unsigned char>(s[0]) <= 'Z') {
        std::wstring ws = Utf8ToWide(s);
        if (ws.size() >= 4) {
            std::vector<WORD> ct(ws.size(), 0);
            if (GetStringTypeW(CT_CTYPE1, ws.data(), static_cast<int>(ws.size()), ct.data()) && (ct[1] & C1_UPPER) != 0) {
                bool rest_lower = true;
                for (size_t k = 2; k < ws.size(); ++k) {
                    if ((ct[k] & C1_LOWER) == 0) { rest_lower = false; break; }
                }
                if (rest_lower) s = s.substr(1);
            }
        }
    }

    // Strip glued lowercase tree-expander glyph ('v', 'o', 'i', 'l', 'c', 'u', 'e', 'x', 's', 'a') before [Upper][lower]{3,}
    if (no_code_sep && s.size() >= 5 &&
        std::string("voilcuexsa").find(s[0]) != std::string::npos) {
        static const std::unordered_set<std::string> kTechCamel = {
            "iphone", "icloud", "ebay", "email", "ebook", "vcard", "jquery", "oauth",
            "dbase", "csharp", "fsharp", "xaxis", "yaxis", "zaxis", "mrna", "trna",
            "pvalue", "zscore"
        };
        if (!kTechCamel.count(ToLower(s))) {
            std::wstring ws = Utf8ToWide(s);
            if (ws.size() >= 5) {
                std::vector<WORD> ct(ws.size(), 0);
                if (GetStringTypeW(CT_CTYPE1, ws.data(), static_cast<int>(ws.size()), ct.data()) && (ct[1] & C1_UPPER) != 0) {
                    bool rest_lower = true;
                    for (size_t k = 2; k < ws.size(); ++k) {
                        if ((ct[k] & C1_LOWER) == 0) { rest_lower = false; break; }
                    }
                    if (rest_lower) s = s.substr(1);
                }
            }
        }
    }

    // Clean internal/trailing RDP-blur OCR punctuation glitches inside TitleCase words ('Va;entin'->'Valentin', "No.'ak"->'Noak', 'Petra«'->'Petra', 'Ndoc('->'Ndoc')
    if (no_code_sep && raw.find("://") == std::string::npos && (raw.empty() || raw.back() != ':') && s.size() >= 4) {
        std::wstring ws = Utf8ToWide(s);
        if (ws.size() >= 3) {
            std::vector<WORD> ct(ws.size(), 0);
            if (GetStringTypeW(CT_CTYPE1, ws.data(), static_cast<int>(ws.size()), ct.data()) && (ct[0] & C1_UPPER) != 0) {
                int a_cnt = 0;
                for (size_t k = 0; k < ws.size(); ++k) if (ct[k] & C1_ALPHA) ++a_cnt;
                if (a_cnt >= 3) {
                    std::wstring cleaned;
                    for (size_t k = 0; k < ws.size(); ++k) {
                        wchar_t wc = ws[k];
                        if ((ct[k] & (C1_ALPHA | C1_DIGIT)) != 0 || wc == L'-') {
                            cleaned.push_back(wc);
                        } else if (wc == L';' && k > 0 && k + 1 < ws.size()) {
                            cleaned.push_back(L'l');
                        }
                        // drop stray OCR noise like '.', '\'', '(', ')', '«', '»', '•'
                    }
                    if (cleaned.size() >= 3 && cleaned != ws) {
                        int ulen = WideCharToMultiByte(CP_UTF8, 0, cleaned.data(), static_cast<int>(cleaned.size()), nullptr, 0, nullptr, nullptr);
                        if (ulen > 0) {
                            std::string ns(static_cast<size_t>(ulen), '\0');
                            WideCharToMultiByte(CP_UTF8, 0, cleaned.data(), static_cast<int>(cleaned.size()), ns.data(), ulen, nullptr, nullptr);
                            s = ns;
                        }
                    }
                }
            }
        }
    }

    // Substitute 1-2 internal OCR digit glitches ('0'->'o', '1'->'l', '3'->'e', '5'->'s') when surrounded by letters
    if (no_code_sep && s.size() >= 4 && StartsWithUpperAlpha(s)) {
        int alphas = 0, digs = 0;
        for (unsigned char ch : s) {
            if (std::isdigit(ch)) ++digs;
            else if (std::isalpha(ch) || ch >= 0x80) ++alphas;
        }
        if (digs >= 1 && digs <= 2 && alphas >= 3) {
            std::string cand = s;
            int fixed = 0;
            for (size_t i = 1; i + 1 < cand.size(); ++i) {
                char c = cand[i];
                if (c != '0' && c != '1' && c != '3' && c != '5') continue;
                unsigned char pc = static_cast<unsigned char>(cand[i - 1]);
                unsigned char nc = static_cast<unsigned char>(cand[i + 1]);
                bool pa = std::isalpha(pc) || pc >= 0x80;
                bool na = std::isalpha(nc) || nc >= 0x80;
                if (!pa || !na) continue;
                if (c == '0') cand[i] = 'o';
                else if (c == '1') cand[i] = 'l';
                else if (c == '3') cand[i] = 'e';
                else if (c == '5') cand[i] = 's';
                ++fixed;
            }
            if (fixed == digs && CountUtf8Letters(cand) >= 3) s = std::move(cand);
        }
    }
    return s;
}

// Recover lowercase alpha key when Windows OCR injects stray apostrophe, '0'/'1', or internal 'I' inside a letter run
// (e.g. "Hrv'0je" -> "hrvoje", "MiIler" -> "miller", "Ma1er" -> "maler")
std::string OcrConfusionAlphaKey(const std::string& raw) {
    std::string s = CleanLfmAlphaToken(raw);
    if (s.size() < 3 || s.find_first_of("-_/@") != std::string::npos) return "";
    std::string t;
    t.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        size_t apos_len = 0;
        if (s[i] == '\'') apos_len = 1;
        else if (i + 2 < s.size() && static_cast<unsigned char>(s[i]) == 0xE2 &&
                 static_cast<unsigned char>(s[i + 1]) == 0x80 &&
                 (static_cast<unsigned char>(s[i + 2]) == 0x98 || static_cast<unsigned char>(s[i + 2]) == 0x99)) {
            apos_len = 3;
        }
        if (apos_len > 0 && i > 0 && i + apos_len < s.size()) {
            unsigned char nx = static_cast<unsigned char>(s[i + apos_len]);
            bool trailing_possessive = (nx == 's' && i + apos_len + 1 == s.size());
            if (!trailing_possessive && (nx == '0' || nx == '1' || std::islower(nx))) {
                i += apos_len;
                continue;
            }
        }
        t.push_back(s[i++]);
    }
    int subs = 0;
    std::string out = t;
    for (size_t i = 0; i < out.size(); ++i) {
        if (out[i] == '0' || out[i] == '1') {
            if (i == 0 || i + 1 >= out.size()) return "";
            unsigned char prev_c = static_cast<unsigned char>(out[i - 1]);
            unsigned char next_c = static_cast<unsigned char>(out[i + 1]);
            bool prev_alpha = std::isalpha(prev_c) || prev_c >= 0x80;
            bool next_alpha = std::isalpha(next_c) || next_c >= 0x80;
            if (!prev_alpha || !next_alpha) return "";
            if (out[i] == '0') out[i] = 'o';
            else if (std::islower(next_c) || next_c >= 0x80 || (std::isupper(prev_c) && std::isupper(next_c))) out[i] = 'l';
            else return "";
            if (++subs > 2) return "";
        } else if (out[i] == 'I' && i > 0 && i + 1 < out.size()) {
            unsigned char prev_c = static_cast<unsigned char>(out[i - 1]);
            unsigned char next_c = static_cast<unsigned char>(out[i + 1]);
            bool prev_alpha = std::isalpha(prev_c) || prev_c >= 0x80;
            if (prev_alpha && std::islower(next_c)) {
                out[i] = 'l';
                if (++subs > 2) return "";
            }
        }
    }
    for (unsigned char c : out) {
        if (std::isdigit(c)) return "";
    }
    if (subs == 0 && out == s) return "";
    if (!StartsWithUpperAlpha(out) || CountUtf8Letters(out) < 3) return "";
    return ToLower(out);
}

// Generate secondary lowercase ASCII lookup keys for learned_name_hashes so minor OCR diacritic drops
// (e.g. "Krämer" <-> "Kramer") or dropped hyphens/apostrophes ("Jean-Luc" <-> "jeanluc") still match cleanly.
std::vector<std::string> FoldedNameLookupKeys(const std::string& raw_clean, const std::string& low_utf8) {
    std::vector<std::string> out;
    auto push_unique = [&](const std::string& k) {
        if (k.empty() || k == low_utf8 || CountUtf8Letters(k) < 2) return;
        if (std::find(out.begin(), out.end(), k) == out.end()) out.push_back(k);
    };

    bool has_non_ascii = false;
    for (unsigned char c : raw_clean) {
        if (c >= 0x80) { has_non_ascii = true; break; }
    }
    if (has_non_ascii) {
        std::wstring w = Utf8ToWide(raw_clean);
        if (!w.empty()) {
            std::wstring lw(w.size() + 4, L'\0');
            int ln = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, w.data(), static_cast<int>(w.size()),
                                   lw.data(), static_cast<int>(lw.size()), nullptr, nullptr, 0);
            if (ln <= 0) lw = w; else lw.resize(static_cast<size_t>(ln));
            std::wstring dot_drop;
            dot_drop.reserve(lw.size() + 2);
            for (wchar_t c : lw) {
                switch (c) {
                case 0x00E4: dot_drop.push_back(L'a'); continue; // ä -> a
                case 0x00F6: dot_drop.push_back(L'o'); continue; // ö -> o
                case 0x00FC: dot_drop.push_back(L'u'); continue; // ü -> u
                case 0x00DF: dot_drop += L"ss"; continue;        // ß -> ss
                case 0x00E6: dot_drop += L"ae"; continue;
                case 0x0153: dot_drop += L"oe"; continue;
                case 0x00F8: dot_drop.push_back(L'o'); continue;
                case 0x0142: dot_drop.push_back(L'l'); continue;
                case 0x0111: case 0x00F0: dot_drop.push_back(L'd'); continue;
                case 0x00FE: dot_drop += L"th"; continue;
                case 0x0131: dot_drop.push_back(L'i'); continue;
                default: break;
                }
                if ((c >= 0x00C0 && c <= 0x024F) || (c >= 0x1E00 && c <= 0x1EFF)) {
                    wchar_t buf[8] = { 0 };
                    int fn = FoldStringW(MAP_COMPOSITE, &c, 1, buf, 8);
                    if (fn > 0) {
                        for (int k = 0; k < fn; ++k) {
                            if (buf[k] < 0x0300 || buf[k] > 0x036F) dot_drop.push_back(buf[k]);
                        }
                        continue;
                    }
                }
                if (c >= 0x0300 && c <= 0x036F) continue;
                dot_drop.push_back(c);
            }
            push_unique(WideToUtf8(dot_drop));
        }
    }

    if (low_utf8.find_first_of("-'") != std::string::npos) {
        std::string no_punct;
        no_punct.reserve(low_utf8.size());
        for (char c : low_utf8) {
            if (c != '-' && c != '\'') no_punct.push_back(c);
        }
        if (CountUtf8Letters(no_punct) >= 3) push_unique(no_punct);
    }
    return out;
}

// ---------------------------------------------------------------------------------------------------
// Number-run primitives shared by the phone scanner (ClassifyTokens) and shape learning (CommitUserLearningAndSave)
// ---------------------------------------------------------------------------------------------------
enum { PK_OTHER = 0, PK_DIGIT = 1, PK_SEP = 2 };

// Classifies one OCR token as digit group / separator / other and returns its normalized ASCII form
// (typographic dashes -> '-', no-break and thin spaces -> ' ', OCR letter 'O' inside digits -> '0').
// Dates, times, decimals with comma and anything containing letters are PK_OTHER.
// Check digits of number types that have their own detectors (cards, German tax ids) and of 13-digit article
// numbers (GS1), so that none of them is taken for a phone number.
bool LuhnOk(const std::string& z) {
    int summe = 0;
    bool verdoppeln = false;
    for (int k = static_cast<int>(z.size()) - 1; k >= 0; --k) {
        int w = z[static_cast<size_t>(k)] - '0';
        if (verdoppeln) { w *= 2; if (w > 9) w -= 9; }
        summe += w;
        verdoppeln = !verdoppeln;
    }
    return !z.empty() && summe % 10 == 0;
}

bool Ean13Ok(const std::string& z) {
    if (z.size() != 13) return false;
    int summe = 0;
    for (size_t k = 0; k < 12; ++k) summe += (z[k] - '0') * ((k % 2) ? 3 : 1);
    return (10 - summe % 10) % 10 == z[12] - '0';
}

// German tax id: eleven digits, the last one is the ISO 7064 mod 11,10 check digit of the first ten
bool SteuerIdOk(const std::string& z) {
    if (z.size() != 11 || z[0] == '0') return false;
    int produkt = 10;
    for (size_t k = 0; k < 10; ++k) {
        int s = (z[k] - '0' + produkt) % 10;
        produkt = (s == 0 ? 10 : s) * 2 % 11;
    }
    return (11 - produkt) % 10 == z[10] - '0';
}

// ISO 13616 Mod-97 IBAN check digit validation (case-insensitive ASCII input)
bool IbanMod97Ok(const std::string& compact) {
    if (compact.size() < 15 || compact.size() > 34) return false;
    auto up = [](unsigned char c) -> char {
        return (c >= 'a' && c <= 'z') ? static_cast<char>(c - 32) : static_cast<char>(c);
    };
    char c0 = up(static_cast<unsigned char>(compact[0]));
    char c1 = up(static_cast<unsigned char>(compact[1]));
    if (c0 < 'A' || c0 > 'Z' || c1 < 'A' || c1 > 'Z') return false;
    if (!std::isdigit(static_cast<unsigned char>(compact[2])) || !std::isdigit(static_cast<unsigned char>(compact[3]))) return false;
    int total = 0;
    for (size_t idx = 4; idx < compact.size() + 4; ++idx) {
        char ch = up(static_cast<unsigned char>(compact[idx % compact.size()]));
        if (ch >= '0' && ch <= '9') {
            total = (total * 10 + (ch - '0')) % 97;
        } else if (ch >= 'A' && ch <= 'Z') {
            total = (total * 100 + (ch - 'A' + 10)) % 97;
        } else {
            return false;
        }
    }
    return total == 1;
}

int PhoneishToken(const std::string& raw, std::string& norm, int& digits) {
    static const std::regex re_ph_date(R"(^(?:\d{1,2}[./\-]\d{1,2}[./\-](?:\d{2}|\d{4})|\d{4}[./\-]\d{1,2}[./\-]\d{1,2})$)");
    static const std::regex re_ph_compact_date(R"(^(?:0[1-9]|[12]\d|3[01])(?:0[1-9]|1[0-2])(?:19\d\d|20\d\d)$)");
    static const std::regex re_ph_only_digits(R"(^\d{13,19}$)");
    norm.clear();
    digits = 0;
    std::string s;
    for (size_t k = 0; k < raw.size(); ++k) {
        unsigned char c = static_cast<unsigned char>(raw[k]);
        if (c == 0xC2 && k + 1 < raw.size() && static_cast<unsigned char>(raw[k + 1]) == 0xA0) { s.push_back(' '); ++k; continue; }
        if (c == 0xE2 && k + 2 < raw.size()) {
            unsigned char c1 = static_cast<unsigned char>(raw[k + 1]), c2 = static_cast<unsigned char>(raw[k + 2]);
            if (c1 == 0x80 && c2 >= 0x90 && c2 <= 0x95) { s.push_back('-'); k += 2; continue; }                  // hyphens, en/em dash
            if (c1 == 0x88 && c2 == 0x92) { s.push_back('-'); k += 2; continue; }                                  // minus sign
            if (c1 == 0x80 && (c2 == 0xAF || c2 == 0x89 || c2 == 0x88)) { s.push_back(' '); k += 2; continue; }   // thin spaces
        }
        s.push_back(static_cast<char>(c));
    }
    while (!s.empty() && (s.back() == ' ' || std::string(".,;:!?").find(s.back()) != std::string::npos)) s.pop_back();
    while (!s.empty() && s.front() == ' ') s.erase(s.begin());
    if (s.empty()) return PK_OTHER;
    int dg = 0, oh = 0, il = 0;
    for (unsigned char c : s) {
        if (std::isdigit(c)) ++dg;
        else if (c == 'O' || c == 'o') ++oh;
        else if (c == 'I' || c == 'l') ++il;
        else if (std::string("+()/-. ").find(static_cast<char>(c)) == std::string::npos) return PK_OTHER;
    }
    if (oh > 0) {
        if (dg < 2 && s != "(O)" && s != "(o)") return PK_OTHER;
        for (char& ch : s) if (ch == 'O' || ch == 'o') ch = '0';
        dg += oh;
    }
    if (il > 0) {
        if (dg - oh < 2) return PK_OTHER;
        for (char& ch : s) if (ch == 'I' || ch == 'l') ch = '1';
        dg += il;
    }
    if (dg == 0) {
        if (s.size() > 2) return PK_OTHER;
        for (char ch : s) if (ch != '/' && ch != '-' && ch != '(' && ch != ')') return PK_OTHER;
        norm = s;
        return PK_SEP;
    }
    if (s.find("..") != std::string::npos) return PK_OTHER;
    size_t plus = s.find('+');
    if (plus != std::string::npos && !(plus == 0 || (plus == 1 && s[0] == '('))) return PK_OTHER;
    if (plus != std::string::npos && s.find('+', plus + 1) != std::string::npos) return PK_OTHER;
    if (std::regex_match(s, re_ph_date) || std::regex_match(s, re_ph_compact_date)) return PK_OTHER;
    // Article numbers with a valid GS1 check digit and card numbers with a valid Luhn digit have their own
    // detectors. Numbers with a leading zero stay phone candidates ('0049 ...', '0176 ...').
    if (s[0] != '0' && std::regex_match(s, re_ph_only_digits) &&
        ((dg == 13 && Ean13Ok(s)) || (dg >= 13 && dg <= 19 && LuhnOk(s)))) return PK_OTHER;
    norm = s;
    digits = dg;
    return PK_DIGIT;
}

// Anonymized shape of a number run: head class (P = '+', Z = leading zero, N = other) plus the digit-group
// lengths, e.g. '0711 / 12 34 56' -> "#shape:Z:4,2,2,2". Contains no digit of the original value.
const char* const kShapeRulePrefix = "#shape:";
std::string NumberShapeOfRun(const std::vector<std::string>& norms, int* out_groups = nullptr, int* out_digits = nullptr) {
    std::string groups;
    char head = 0;
    int ng = 0, nd = 0, cur = 0;
    auto close = [&]() {
        if (cur == 0) return;
        if (!groups.empty()) groups += ",";
        groups += std::to_string(cur);
        ++ng; cur = 0;
    };
    for (const auto& s : norms) {
        for (unsigned char c : s) {
            if (!head && c != '(' && c != ' ') head = (c == '+') ? 'P' : (c == '0' ? 'Z' : 'N');
            if (std::isdigit(c)) { ++cur; ++nd; } else close();
        }
        close();
    }
    if (out_groups) *out_groups = ng;
    if (out_digits) *out_digits = nd;
    if (!head || ng == 0) return "";
    return std::string(kShapeRulePrefix) + head + ":" + groups;
}

// Canonical per-entity contact keys for keyed one-way safe-hash whitelisting (2x Green hysteresis).
// Returns "" if the span does not form a valid phone number / e-mail address so literal values are never hashed loosely.
std::string CanonicalPhoneHashInput(const std::vector<std::string>& raw_toks) {
    if (raw_toks.empty()) return "";
    std::string compact;
    for (const auto& rt : raw_toks) {
        std::string nm;
        int dg = 0;
        int kind = PhoneishToken(rt, nm, dg);
        if (kind == PK_OTHER) {
            std::string s;
            for (size_t k = 0; k < rt.size(); ++k) {
                unsigned char c = static_cast<unsigned char>(rt[k]);
                if (c == 0xC2 && k + 1 < rt.size() && static_cast<unsigned char>(rt[k + 1]) == 0xA0) { ++k; continue; }
                if (c == 0xE2 && k + 2 < rt.size()) {
                    unsigned char c1 = static_cast<unsigned char>(rt[k + 1]), c2 = static_cast<unsigned char>(rt[k + 2]);
                    if ((c1 == 0x80 && c2 >= 0x90 && c2 <= 0x95) || (c1 == 0x88 && c2 == 0x92)) { k += 2; continue; }
                    if (c1 == 0x80 && (c2 == 0xAF || c2 == 0x89 || c2 == 0x88)) { k += 2; continue; }
                }
                if (c == ' ' || c == '(' || c == ')' || c == '-') continue;
                s.push_back(static_cast<char>(c));
            }
            if (s.empty()) continue;
            int nd = 0;
            for (unsigned char c : s) if (std::isdigit(c)) ++nd;
            for (char& ch : s) {
                if (ch == '+' || std::isdigit(static_cast<unsigned char>(ch))) continue;
                if ((ch == 'O' || ch == 'o') && nd >= 2) { ch = '0'; continue; }
                if ((ch == 'I' || ch == 'l') && nd >= 2) { ch = '1'; continue; }
                return "";
            }
            nm = s;
        }
        for (unsigned char c : nm) {
            if (std::isdigit(c) || c == '+' || c == '(' || c == ')') compact.push_back(static_cast<char>(c));
        }
    }
    if (compact.empty()) return "";
    if (compact.size() >= 3 && compact[0] == '0' && compact[1] == '0' &&
        std::isdigit(static_cast<unsigned char>(compact[2])) && compact[2] != '0') {
        compact.replace(0, 2, "+");
    }
    if (compact[0] == '+' && compact.size() >= 6 && std::isdigit(static_cast<unsigned char>(compact[1])) && compact[1] != '0') {
        for (size_t cc_len = 1; cc_len <= 3; ++cc_len) {
            if (compact.size() <= 1 + cc_len + 3) break;
            bool all_dig = true;
            for (size_t k = 1; k < 1 + cc_len; ++k) {
                if (!std::isdigit(static_cast<unsigned char>(compact[k]))) { all_dig = false; break; }
            }
            if (all_dig && compact.compare(1 + cc_len, 3, "(0)") == 0 &&
                std::isdigit(static_cast<unsigned char>(compact[1 + cc_len + 3]))) {
                compact.erase(1 + cc_len, 3);
                break;
            }
        }
    }
    std::string canon;
    canon.reserve(compact.size());
    for (size_t k = 0; k < compact.size(); ++k) {
        char ch = compact[k];
        if (ch == '+' && canon.empty()) canon.push_back('+');
        else if (std::isdigit(static_cast<unsigned char>(ch))) canon.push_back(ch);
    }
    if (canon.rfind("+490", 0) == 0 && canon.size() >= 6 && std::isdigit(static_cast<unsigned char>(canon[4]))) {
        canon = canon.substr(3);
    } else if (canon.rfind("+49", 0) == 0 && canon.size() >= 5 && canon[3] >= '1' && canon[3] <= '9') {
        canon = "0" + canon.substr(3);
    }
    int total_digits = 0;
    for (unsigned char c : canon) if (std::isdigit(c)) ++total_digits;
    if (total_digits < 4) return "";
    return "tel:" + canon;
}

std::string CanonicalEmailHashInput(const std::vector<std::string>& raw_toks) {
    if (raw_toks.empty()) return "";
    std::string joined;
    for (const auto& rt : raw_toks) {
        for (unsigned char c : rt) {
            if (c <= ' ') continue;
            joined.push_back(static_cast<char>(c));
        }
    }
    auto is_trim = [](char ch) {
        return std::string("<>()[],;:\"'").find(ch) != std::string::npos;
    };
    while (!joined.empty() && is_trim(joined.front())) joined.erase(joined.begin());
    while (!joined.empty() && is_trim(joined.back())) joined.pop_back();
    if (joined.size() < 5) return "";
    for (char& ch : joined) {
        unsigned char c = static_cast<unsigned char>(ch);
        if (c < 0x21 || c == 0x7F) return "";
        if (c >= 'A' && c <= 'Z') ch = static_cast<char>(c + 32);
    }
    size_t at_p = joined.find('@');
    if (at_p == std::string::npos || at_p == 0 || joined.find('@', at_p + 1) != std::string::npos) return "";
    size_t last_dot = joined.rfind('.');
    if (last_dot == std::string::npos || last_dot <= at_p + 1 || last_dot + 2 >= joined.size()) return "";
    int tld_alpha = 0;
    for (size_t k = last_dot + 1; k < joined.size(); ++k) {
        char ch = joined[k];
        if (ch < 'a' || ch > 'z') return "";
        ++tld_alpha;
    }
    if (tld_alpha < 2) return "";
    return "mail:" + joined;
}

// Label vocabulary for number runs: +1 = phone label, -1 = identifier / reference label, 0 = neutral.
// lw = cleaned lower-case word, rw = raw token text.
int NumberLabelState(const std::string& lw, const std::string& rw) {
    if (lw.size() < 2) return 0;
    auto starts = [&](const char* p) { return lw.rfind(p, 0) == 0; };
    auto ends = [&](const char* p) { size_t l = std::strlen(p); return lw.size() >= l && lw.compare(lw.size() - l, l, p) == 0; };
    auto has = [&](const char* p) { return lw.find(p) != std::string::npos; };
    if (starts("tel") || ends("fon") || has("phone") || starts("mobil") || starts("handy") || ends("fax") || starts("fax") ||
        starts("durchwahl") || lw == "dw" || starts("rufn") || has("ckruf") || starts("hotline") || starts("zentrale") ||
        starts("whatsapp") || starts("festnetz") || starts("notruf")) return 1;
    static const std::unordered_set<std::string> neg_eq = {
        "nr", "no", "id", "plz", "iban", "bic", "blz", "ean", "isbn", "version", "build", "konto", "kto", "pos",
        "sn", "code", "ref", "az", "aktenzeichen", "uid", "guid", "hash", "pin", "tan", "seed" };
    if (neg_eq.count(lw) || ends("nr") || has("nummer") || ends("-id") || ends("_id") || ends("-no") ||
        starts("auftrag") || starts("bestell") || starts("rechnung") || starts("artikel") || starts("beleg") ||
        starts("liefer") || starts("kunden") || starts("vorgang") || starts("ticket") || starts("steuer") ||
        starts("kosten") || starts("ust") || starts("charge") || starts("serien") || starts("matrikel") ||
        starts("personal") || starts("vertrag") || starts("police") || starts("invoice") || starts("order")) return -1;
    if (rw.size() >= 3 && rw.compare(rw.size() - 2, 2, "ID") == 0) return -1;
    return 0;
}

// Digit-group runs that are still an open question after the fast scan: not redacted, 6..15 digits
// (two or more groups, or one group of at least 7), and not sitting behind an identifier label
// ('Auftrags-Nr. 0815 4711 2026'). Shared by the automatic deep-scan trigger and the deep scan's number question.
std::vector<std::vector<int>> CollectOpenNumberRuns(const std::vector<PS_Token>& tokens, const std::vector<PS_Region>& regions) {
    std::vector<std::vector<int>> out;
    std::map<int, std::vector<int>> by_line;
    for (size_t i = 0; i < tokens.size(); ++i) by_line[tokens[i].line_id].push_back(static_cast<int>(i));
    auto redacted = [&](const PS_Token& tk) {
        int cx = tk.x + tk.w / 2, cy = tk.y + tk.h / 2;
        for (const auto& r : regions) {
            if (r.action == "REDACT" && cx >= r.x - 2 && cx <= r.x + r.w + 2 && cy >= r.y - 2 && cy <= r.y + r.h + 2) return true;
        }
        return false;
    };
    for (auto& kv : by_line) {
        auto& lt = kv.second;
        std::sort(lt.begin(), lt.end(), [&](int a, int b) { return tokens[a].x < tokens[b].x; });
        std::vector<int> run, kinds;
        std::vector<std::string> norms;
        size_t pos0 = 0;
        auto flush = [&]() {
            while (!run.empty() && kinds.back() == PK_SEP) { run.pop_back(); kinds.pop_back(); norms.pop_back(); }
            size_t lead = 0;
            while (lead < run.size() && kinds[lead] == PK_SEP) ++lead;
            if (lead > 0) {
                run.erase(run.begin(), run.begin() + lead);
                kinds.erase(kinds.begin(), kinds.begin() + lead);
                norms.erase(norms.begin(), norms.begin() + lead);
                pos0 += lead;
            }
            int ng = 0, nd = 0;
            if (!run.empty()) NumberShapeOfRun(norms, &ng, &nd);
            bool ok = !run.empty() && nd >= 6 && nd <= 15 && (ng >= 2 || nd >= 7);
            if (ok) for (int ti : run) if (redacted(tokens[ti])) { ok = false; break; }
            if (ok) {
                const int first = run[0];
                const int h = std::max(1, tokens[first].h);
                int seen = 0;
                for (size_t p = pos0; p-- > 0 && seen < 2;) {
                    int o = lt[p];
                    if (tokens[first].x - tokens[o].x2() > 14 * h) break;
                    std::string cw = CleanWord(tokens[o].text);
                    if (IsInkToken(tokens[o]) || CountUtf8Letters(cw) < 2) continue;
                    ++seen;
                    int st = NumberLabelState(ToLower(cw), tokens[o].text);
                    if (st < 0) ok = false;
                    if (st != 0) break;
                }
            }
            if (ok) out.push_back(run);
            run.clear(); kinds.clear(); norms.clear();
        };
        for (size_t pos = 0; pos < lt.size(); ++pos) {
            int ti = lt[pos];
            if (IsInkToken(tokens[ti])) continue;
            std::string nm; int dg = 0;
            int kind = PhoneishToken(tokens[ti].text, nm, dg);
            if (kind == PK_OTHER) { flush(); continue; }
            if (!run.empty()) {
                int pv = run.back();
                int max_adj = std::max(30, static_cast<int>(std::round(tokens[pv].h * 2.4f)));
                if (tokens[ti].block_id != tokens[pv].block_id || tokens[ti].x - tokens[pv].x2() > max_adj) flush();
            }
            if (run.empty()) pos0 = pos;
            run.push_back(ti); kinds.push_back(kind); norms.push_back(nm);
        }
        flush();
    }
    return out;
}

// Synthesize an anonymized structural regex (containing at least one digit group; NEVER pure or OCR-garbled alphabetic names)
std::string SynthesizeAnonymizedCodeRegex(const std::string& raw) {
    std::string cw = CleanWord(raw);
    if (cw.size() < 4 || cw.size() > 28) return "";
    bool has_digit = false, has_alpha_or_sep = false, has_alpha_or_hyphen = false, has_slash_or_dot = false;
    int n_lower = 0, n_digit = 0;
    for (unsigned char c : cw) {
        if (c >= 0x80) return ""; // skip Unicode words/names
        if (std::isdigit(c)) { has_digit = true; ++n_digit; }
        else if (std::isalpha(c)) { has_alpha_or_sep = true; has_alpha_or_hyphen = true; if (std::islower(c)) ++n_lower; }
        else if (c == '-') { has_alpha_or_sep = true; has_alpha_or_hyphen = true; }
        else if (c == '_') { has_alpha_or_sep = true; }
        else if (c == '/' || c == '.') { has_alpha_or_sep = true; has_slash_or_dot = true; }
        else return "";
    }
    if (!has_digit) return "";
    bool has_code_sep = (cw.find_first_of("-_/") != std::string::npos);
    // Reject OCR-garbled names/words with >=3 lowercase letters + 1-2 stray OCR digits (even if OCR inserted a stray '.')
    if (n_lower >= 3 && !has_code_sep && n_digit <= 2) return "";
    if (has_slash_or_dot && !has_alpha_or_hyphen) return ""; // reject plain dates/decimals like 12.04.2026
    if (!has_alpha_or_sep && (cw.size() < 6 || cw.size() > 14)) return "";

    std::string rx = "^";
    size_t i = 0;
    while (i < cw.size()) {
        unsigned char c = static_cast<unsigned char>(cw[i]);
        if (std::isupper(c)) {
            size_t j = i;
            while (j < cw.size() && std::isupper(static_cast<unsigned char>(cw[j]))) ++j;
            size_t cnt = j - i;
            rx += (cnt == 1) ? "[A-Z]" : ("[A-Z]{" + std::to_string(cnt) + "}");
            i = j;
        } else if (std::islower(c)) {
            size_t j = i;
            while (j < cw.size() && std::islower(static_cast<unsigned char>(cw[j]))) ++j;
            size_t cnt = j - i;
            rx += (cnt == 1) ? "[a-z]" : ("[a-z]{" + std::to_string(cnt) + "}");
            i = j;
        } else if (std::isdigit(c)) {
            size_t j = i;
            while (j < cw.size() && std::isdigit(static_cast<unsigned char>(cw[j]))) ++j;
            size_t cnt = j - i;
            rx += (cnt == 1) ? "\\d" : ("\\d{" + std::to_string(cnt) + "}");
            i = j;
        } else {
            if (c == '-') rx += "-";
            else if (c == '_') rx += "_";
            else if (c == '/') rx += "/";
            else if (c == '.') rx += "\\.";
            ++i;
        }
    }
    rx += "$";
    return rx;
}

int GetPngEncoderClsid(CLSID* pClsid) {
    UINT num = 0, size = 0;
    Gdiplus::GetImageEncodersSize(&num, &size);
    if (size == 0) return -1;
    std::vector<uint8_t> buf(size);
    auto* pInfo = reinterpret_cast<Gdiplus::ImageCodecInfo*>(buf.data());
    Gdiplus::GetImageEncoders(num, size, pInfo);
    for (UINT j = 0; j < num; ++j) {
        if (wcscmp(pInfo[j].MimeType, L"image/png") == 0) {
            *pClsid = pInfo[j].Clsid;
            return static_cast<int>(j);
        }
    }
    return -1;
}

static constexpr int kS1FeatureDim = 24;
static constexpr float kS1RmsDecayConst = 0.92f;
static constexpr float kS1GradSqFloorConst = 0.04f;
static constexpr float kS1GradSqCeilConst = 6.0f;
static constexpr float kS1MaxL2NormConst = 3.2f;

// Monotonic / sign-safe bounds for every System-1 residual-logit dimension (anti-poisoning invariant).
float ClampS1WeightGlobal(int idx, float v) {
    if (!std::isfinite(v)) return 0.0f;
    float lo = -1.2f;
    float hi = 1.2f;
    if (idx == 0 || idx == 3) {
        lo = 0.0f;
    } else if (idx == 4 || idx == 7 || idx == 8 || idx == 9 ||
               idx == 10 || idx == 11 || idx == 13 || idx == 14) {
        lo = -0.05f;
    } else if (idx == 16) {
        lo = 0.0f; hi = 0.85f;
    } else if (idx == 17) {
        lo = 0.0f; hi = 0.90f;
    } else if (idx == 18) {
        lo = -0.60f; hi = 0.40f;
    } else if (idx == 19) {
        lo = -0.05f; hi = 0.55f;
    } else if (idx == 20) {
        lo = -1.20f; hi = 0.0f;
    } else if (idx == 21) {
        lo = -0.10f; hi = 0.50f;
    } else if (idx == 22) {
        lo = -0.05f; hi = 0.85f;
    } else if (idx == 23) {
        lo = -1.10f; hi = 0.0f;
    }
    if (idx == 9 || idx == 13) {
        hi = 0.45f;
    }
    return std::max(lo, std::min(hi, v));
}

void EnforceS1NormCeilingGlobal(float w[kS1FeatureDim]) {
    float sq = 0.0f;
    for (int i = 0; i < kS1FeatureDim; ++i) {
        w[i] = ClampS1WeightGlobal(i, w[i]);
        sq += w[i] * w[i];
    }
    float norm = std::sqrt(sq);
    if (norm > kS1MaxL2NormConst && norm > 1e-6f) {
        float scale = kS1MaxL2NormConst / norm;
        for (int i = 0; i < kS1FeatureDim; ++i) {
            w[i] = ClampS1WeightGlobal(i, w[i] * scale);
        }
    }
}

float ComputeS1PriorLogit24(const float phi[kS1FeatureDim]) {
    return -0.65f
        + 2.10f * phi[0]
        + 0.90f * phi[3]
        + 0.45f * phi[7]
        + 0.35f * phi[13]
        + 0.30f * phi[14]
        - 0.85f * phi[12]
        + 0.35f * phi[16]
        + 0.40f * phi[17]
        - 0.55f * phi[20]
        + 0.20f * phi[22]
        - 0.30f * phi[23];
}

float ComputeS1DocumentContextScore(const std::vector<PS_Token>& tokens, const std::vector<std::string>& low_words) {
    static const std::unordered_set<std::string> kDocCtx = {
        "rechnung", "rechnungsnummer", "rechnungsnr", "quittung", "beleg", "mahnung",
        "lieferschein", "iban", "bic", "kontonummer", "bankverbindung", "kreditkarte",
        "buchungsliste", "steuernummer", "steuernr", "steueridentifikationsnummer",
        "invoice", "receipt", "payslip", "salary", "statement",
        "geburtsdatum", "anschrift", "wohnort", "telefonnummer", "mobilnummer",
        "kundennummer", "kundennr", "personalnummer", "personalnr", "mitarbeiterliste",
        "teilnehmerliste", "anwesenheitsliste", "arbeitsvertrag", "mietvertrag",
        "kaufvertrag", "gehaltsabrechnung", "lohnabrechnung", "stundenzettel",
        "arbeitszeit", "krankmeldung", "diagnose", "patientenakte", "arztbrief",
        "lebenslauf", "bewerbung", "arbeitszeugnis", "personalbogen", "antragsformular",
        "dienstplan", "kundenkonto", "personalstruktur", "sachbearbeiter", "ansprechpartner",
        "betreff", "posteingang", "direktnachrichten", "kundenprofil", "stammdaten"
    };
    std::unordered_set<std::string> matched;
    for (size_t i = 0; i < tokens.size() && matched.size() < 4; ++i) {
        const std::string& lw = low_words[i];
        if (lw.size() >= 3 && kDocCtx.count(lw)) {
            matched.insert(lw);
        }
    }
    return std::min(1.0f, static_cast<float>(matched.size()) * 0.5f);
}

bool IsNonPersonColonLabel(const std::string& lw) {
    static const std::unordered_set<std::string> kNonPers = {
        "firma", "company", "unternehmen", "ort", "stadt", "city", "standort", "standorte",
        "abteilung", "abteilungen", "department", "bereich", "status", "volumen", "betrag",
        "betreff", "subject", "environment", "umgebung", "lieferanten", "lieferant",
        "systemmodule", "termine", "termin", "schichtstatus", "schicht", "pause",
        "projekt", "produkt", "kategorie", "datum", "date", "zeit", "uhrzeit", "kostenstelle",
        "belegnr", "zeitmodell", "bemerkung", "hinweis", "notiz", "nachricht", "thema",
        "kanale", "kanaele", "server", "cluster", "version", "build"
    };
    return kNonPers.count(lw) > 0;
}

bool IsPersonHeaderHintWord(const std::string& lw) {
    static const std::unordered_set<std::string> kPersHdr = {
        "name", "vorname", "nachname", "mitarbeiter", "ansprechpartner", "sachbearbeiter",
        "bearbeiter", "kontakt", "kunde", "patient", "empfaenger", "absender", "first",
        "last", "owner", "assignee", "reporter", "vorgesetzter", "vertretung", "person",
        "teilnehmer", "bewerber", "autor", "reviewer", "von", "inhaber", "empfanger"
    };
    return kPersHdr.count(lw) > 0;
}

bool IsNonPersonHeaderHintWord(const std::string& lw) {
    static const std::unordered_set<std::string> kNonPersHdr = {
        "firma", "company", "ort", "stadt", "city", "abteilung", "department", "status",
        "datum", "date", "betrag", "projekt", "schicht", "pause", "bereich", "kostenstelle",
        "belegnr", "standort", "zeitmodell", "bemerkung", "qualifikation", "tag", "kommen",
        "gehen", "soll", "ist", "saldo", "iban", "phone", "telefon", "email"
    };
    return kNonPersHdr.count(lw) > 0;
}

std::vector<int> ComputeS1ColumnHints(
    const std::vector<PS_Token>& tokens,
    const std::vector<std::string>& low_words,
    const std::map<int, std::vector<int>>& lines,
    const std::vector<int>& ordered_lids
) {
    const size_t n = tokens.size();
    std::vector<int> hints(n, 0);
    if (ordered_lids.size() < 2) return hints;
    const size_t hdr_scan_lines = std::min<size_t>(ordered_lids.size(), 6);
    std::vector<std::tuple<int, int, int>> hdrs; // (x, y, kind: +1 person, -1 non-person)
    for (size_t li = 0; li < hdr_scan_lines; ++li) {
        const auto& idxs = lines.at(ordered_lids[li]);
        if (idxs.size() < 2) continue;
        int p_hits = 0, np_hits = 0;
        for (int ti : idxs) {
            if (IsPersonHeaderHintWord(low_words[ti])) ++p_hits;
            else if (IsNonPersonHeaderHintWord(low_words[ti])) ++np_hits;
        }
        if (p_hits + np_hits >= 2) {
            for (int ti : idxs) {
                if (IsPersonHeaderHintWord(low_words[ti])) hdrs.emplace_back(tokens[ti].x, tokens[ti].y, 1);
                else if (IsNonPersonHeaderHintWord(low_words[ti])) hdrs.emplace_back(tokens[ti].x, tokens[ti].y, -1);
            }
        }
    }
    if (hdrs.empty()) return hints;
    for (size_t i = 0; i < n; ++i) {
        int best_dx = 46;
        int best_kind = 0;
        for (const auto& h : hdrs) {
            int hx = std::get<0>(h), hy = std::get<1>(h), hk = std::get<2>(h);
            if (tokens[i].y <= hy + 6) continue;
            int dx = std::abs(tokens[i].x - hx);
            if (dx <= best_dx) {
                best_dx = dx;
                best_kind = hk;
            }
        }
        hints[i] = best_kind;
    }
    return hints;
}

float ComputeS1UiCodeFpPenalty(
    const std::vector<int>& sp,
    const std::vector<PS_Token>& tokens,
    const std::vector<std::string>& clean_words,
    const std::vector<std::string>& low_words,
    const std::vector<int>& ltoks
) {
    if (sp.empty()) return 0.0f;
    float pen = 0.0f;
    int head = sp[0];
    for (int ti : sp) {
        const std::string& raw = tokens[ti].text;
        const std::string& cw = clean_words[ti];
        const std::string& lw = low_words[ti];
        if (IsCamelCaseIdentifier(cw)) pen = std::max(pen, 1.0f);
        if (HasNonNameAbstractSuffix(lw)) pen = std::max(pen, 0.85f);
        if (IsCityOrPlacePrefix(lw)) pen = std::max(pen, 0.90f);
        if (IsLegalFormToken(raw, lw) || IsPlaceholderText(lw) || UIStopwords().count(lw)) pen = std::max(pen, 1.0f);
        if (raw.find('(') != std::string::npos || raw.find(')') != std::string::npos ||
            raw.find("::") != std::string::npos || raw.find("->") != std::string::npos ||
            raw.find(".cpp") != std::string::npos || raw.find(".py") != std::string::npos ||
            raw.find(".java") != std::string::npos || raw.find(".ts") != std::string::npos ||
            raw.find('=') != std::string::npos || raw.find('/') != std::string::npos ||
            raw.find('\\') != std::string::npos) {
            pen = std::max(pen, 0.95f);
        }
    }
    int legal_in_blk = 0, code_in_line = 0;
    for (int li_t : ltoks) {
        const std::string& r = tokens[li_t].text;
        if (tokens[li_t].block_id == tokens[head].block_id && IsLegalFormToken(r, low_words[li_t])) {
            ++legal_in_blk;
        }
        if (IsCamelCaseIdentifier(clean_words[li_t]) || r.find(".cpp") != std::string::npos ||
            r.find(".py") != std::string::npos || r.find('(') != std::string::npos) {
            ++code_in_line;
        }
    }
    if (legal_in_blk > 0) pen = std::max(pen, 0.95f);
    if (code_in_line >= 2) pen = std::max(pen, 0.85f);
    return std::min(1.0f, pen);
}

// Strict Zero-PII Knowledge Pack regex gate: ONLY verified #shape:[PZN]:<lens> or pure character-class \d skeletons.
// Mathematically impossible to carry names, companies, emails, or raw digit sequences.
bool IsZeroPiiKnowledgePackRegex(const std::string& rx) {
    if (rx.empty() || rx.size() > kMaxCustomRegexLength) return false;
    if (!InferenceEngine::IsSafeCustomStructuralRegex(rx)) return false;

    static const std::regex re_shape_strict(R"(^#shape:[PZN]:(\d{1,2})(?:,(\d{1,2})){1,7}$)");
    if (rx.rfind(kShapeRulePrefix, 0) == 0) {
        if (!std::regex_match(rx, re_shape_strict)) return false;
        size_t pos = rx.find(':', 7);
        if (pos == std::string::npos) return false;
        std::stringstream ss(rx.substr(pos + 1));
        std::string g;
        int total = 0, ng = 0;
        while (std::getline(ss, g, ',')) {
            int len = 0;
            try { len = std::stoi(g); } catch (...) { return false; }
            if (len < 1 || len > 20) return false;
            total += len;
            ++ng;
        }
        return (ng >= 2 && ng <= 8 && total >= 4 && total <= 24);
    }

    if (rx.size() < 4 || rx.front() != '^' || rx.back() != '$') return false;
    if (rx.find("\\d") == std::string::npos) return false;

    size_t i = 1;
    const size_t end = rx.size() - 1;
    bool has_digit_class = false;
    while (i < end) {
        if (rx.compare(i, 2, "\\d") == 0) {
            has_digit_class = true;
            i += 2;
        } else if (rx.compare(i, 5, "[A-Z]") == 0 || rx.compare(i, 5, "[a-z]") == 0 || rx.compare(i, 5, "[0-9]") == 0) {
            if (rx.compare(i, 5, "[0-9]") == 0) has_digit_class = true;
            i += 5;
        } else if (rx.compare(i, 8, "[A-Za-z]") == 0) {
            i += 8;
        } else if (rx.compare(i, 2, "\\/") == 0 || rx.compare(i, 2, "\\.") == 0 || rx.compare(i, 2, "\\-") == 0) {
            i += 2;
            continue;
        } else if (rx[i] == '-' || rx[i] == '_' || rx[i] == '/') {
            ++i;
            continue;
        } else {
            return false; // rejects any literal letters (names!) or raw digits!
        }
        if (i < end && rx[i] == '{') {
            size_t rb = rx.find('}', i + 1);
            if (rb == std::string::npos || rb >= end || rb == i + 1) return false;
            std::string q = rx.substr(i + 1, rb - i - 1);
            size_t cm = q.find(',');
            try {
                if (cm == std::string::npos) {
                    int n1 = std::stoi(q);
                    if (n1 < 1 || n1 > 24 || std::to_string(n1) != q) return false;
                } else {
                    std::string s1 = q.substr(0, cm), s2 = q.substr(cm + 1);
                    int n1 = std::stoi(s1), n2 = std::stoi(s2);
                    if (n1 < 1 || n2 < n1 || n2 > 24 || std::to_string(n1) != s1 || std::to_string(n2) != s2) return false;
                }
            } catch (...) {
                return false;
            }
            i = rb + 1;
        }
    }
    if (!has_digit_class) return false;
    try {
        std::regex compiled(rx);
        (void)compiled;
    } catch (...) {
        return false;
    }
    return true;
}

struct ParsedKnowledgePack {
    int pack_version = 0;
    int schema_version = 4;
    int s1_dim = kS1FeatureDim;
    float s1_seed_confidence = 0.35f;
    float s1_delta_w[kS1FeatureDim] = {0.0f};
    float s1_grad_sq[kS1FeatureDim] = {
        0.15f, 0.15f, 0.15f, 0.15f, 0.15f, 0.15f, 0.15f, 0.15f,
        0.15f, 0.15f, 0.15f, 0.15f, 0.15f, 0.15f, 0.15f, 0.15f,
        0.15f, 0.15f, 0.15f, 0.15f, 0.15f, 0.15f, 0.15f, 0.15f
    };
    float ner_sensitivity_bias = 0.0f;
    float adj_gap_multiplier = 2.1f;
    int min_name_letters = 3;
    bool auto_promote_ambiguous_initials = false;
    bool auto_promote_honorific_single = false;
    bool auto_promote_truncated = false;
    bool auto_promote_wide_gap = false;
    std::vector<std::string> custom_structural_regexes;
};

// Strict recursive-descent Zero-PII Knowledge Pack parser & validator (Layer B only).
bool ParseAndValidateKnowledgePackJson(
    const std::string& json_text,
    ParsedKnowledgePack& out_pack,
    PS_KnowledgePackReport& out_report
) {
    out_report = PS_KnowledgePackReport{};
    out_pack = ParsedKnowledgePack{};
    if (json_text.empty() || json_text.size() > 262144) {
        out_report.error = "Knowledge pack is empty or exceeds 256 KB size limit.";
        return false;
    }

    // Hard pre-scan for forbidden Layer-A keys, fingerprint hashes, emails, and absolute paths
    static const char* kForbiddenSubstrings[] = {
        "learned_name_hashes", "learned_safe_hashes", "learned_pair_hashes",
        "legacy_name_hashes", "legacy_safe_hashes", "safe_dismiss_counts",
        "hash_key_dpapi", "hash_scheme"
    };
    for (const char* forb : kForbiddenSubstrings) {
        if (json_text.find(forb) != std::string::npos) {
            out_report.error = std::string("Zero-PII violation: forbidden Layer-A token detected: ") + forb;
            return false;
        }
    }
    // Reject any Windows drive path ([A-Za-z]:\ or [A-Za-z]:/), a way to a share, or Unix home
    // directory prefix. The way to a share is two backslashes once the JSON escaping is undone,
    // wherever they stand - a value, an element of a rule, the middle of a text. Two forward
    // slashes are that way too, as Win32 takes it - as they stand or with the slash escaped,
    // a backslash before it in the text. An address of the web is a drive path here already.
    static const std::regex re_win_abs_path(R"([A-Za-z]:(?:\\\\|\\|/))");
    static const std::regex re_unc_path(R"(\\\\\\\\)");
    static const std::regex re_unc_fwd_path(R"(//|\\/)");
    static const std::regex re_unix_abs_path(std::string("/") + "(?:home|Users)/");
    if (std::regex_search(json_text, re_win_abs_path) || std::regex_search(json_text, re_unc_path) ||
        std::regex_search(json_text, re_unc_fwd_path) || std::regex_search(json_text, re_unix_abs_path)) {
        out_report.error = "Zero-PII violation: absolute filesystem path detected in knowledge pack.";
        return false;
    }
    static const std::regex re_hash_fp(R"(\bh_[0-9a-fA-F]{8,}\b)");
    if (std::regex_search(json_text, re_hash_fp)) {
        out_report.error = "Zero-PII violation: hash fingerprint token (h_<hex>) found in knowledge pack.";
        return false;
    }
    if (json_text.find('@') != std::string::npos) {
        out_report.error = "Zero-PII violation: '@' character (email/handle) is forbidden in knowledge pack.";
        return false;
    }

    size_t pos = 0;
    const size_t len = json_text.size();
    auto skip_ws = [&]() {
        while (pos < len && (json_text[pos] == ' ' || json_text[pos] == '\t' || json_text[pos] == '\r' || json_text[pos] == '\n')) ++pos;
    };
    auto parse_string = [&](std::string& out) -> bool {
        skip_ws();
        if (pos >= len || json_text[pos] != '"') return false;
        ++pos;
        out.clear();
        while (pos < len) {
            char c = json_text[pos++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos >= len) return false;
                char e = json_text[pos++];
                if (e == '"' || e == '\\' || e == '/') out.push_back(e);
                else if (e == 'n') out.push_back('\n');
                else if (e == 'r') out.push_back('\r');
                else if (e == 't') out.push_back('\t');
                else return false;
            } else if (static_cast<unsigned char>(c) < 0x20) {
                return false;
            } else {
                out.push_back(c);
            }
        }
        return false;
    };
    auto parse_number = [&](double& out, bool& is_int) -> bool {
        skip_ws();
        size_t start = pos;
        is_int = true;
        if (pos < len && (json_text[pos] == '-' || json_text[pos] == '+')) ++pos;
        size_t dstart = pos;
        while (pos < len && std::isdigit(static_cast<unsigned char>(json_text[pos]))) ++pos;
        if (pos == dstart) return false;
        if (pos < len && json_text[pos] == '.') {
            is_int = false;
            ++pos;
            size_t fstart = pos;
            while (pos < len && std::isdigit(static_cast<unsigned char>(json_text[pos]))) ++pos;
            if (pos == fstart) return false;
        }
        if (pos < len && (json_text[pos] == 'e' || json_text[pos] == 'E')) {
            is_int = false;
            ++pos;
            if (pos < len && (json_text[pos] == '-' || json_text[pos] == '+')) ++pos;
            size_t estart = pos;
            while (pos < len && std::isdigit(static_cast<unsigned char>(json_text[pos]))) ++pos;
            if (pos == estart) return false;
        }
        try {
            out = std::stod(json_text.substr(start, pos - start));
        } catch (...) {
            return false;
        }
        return std::isfinite(out);
    };
    auto parse_bool = [&](bool& out) -> bool {
        skip_ws();
        if (json_text.compare(pos, 4, "true") == 0) { out = true; pos += 4; return true; }
        if (json_text.compare(pos, 5, "false") == 0) { out = false; pos += 5; return true; }
        return false;
    };
    auto parse_float_array = [&](std::vector<float>& out) -> bool {
        skip_ws();
        if (pos >= len || json_text[pos] != '[') return false;
        ++pos;
        out.clear();
        skip_ws();
        if (pos < len && json_text[pos] == ']') { ++pos; return true; }
        while (pos < len) {
            double v = 0.0; bool is_i = false;
            if (!parse_number(v, is_i)) return false;
            out.push_back(static_cast<float>(v));
            skip_ws();
            if (pos < len && json_text[pos] == ',') { ++pos; continue; }
            if (pos < len && json_text[pos] == ']') { ++pos; return true; }
            return false;
        }
        return false;
    };

    skip_ws();
    if (pos >= len || json_text[pos] != '{') {
        out_report.error = "Invalid JSON: expected top-level object.";
        return false;
    }
    ++pos;

    bool has_format = false, has_version = false, has_dw = false, has_gsq = false;
    std::vector<float> dw_vec, gsq_vec;
    std::unordered_set<std::string> seen_keys;
    static const std::unordered_set<std::string> kAllowedTopKeys = {
        "pack_format", "pack_version", "schema_version", "privacy_guarantee",
        "s1_dim", "s1_seed_confidence", "s1_delta_w", "s1_grad_sq",
        "ner_sensitivity_bias", "adj_gap_multiplier", "min_name_letters",
        "auto_promote_ambiguous_initials", "auto_promote_honorific_single",
        "auto_promote_truncated", "auto_promote_wide_gap",
        "custom_structural_regexes", "meta"
    };
    static const std::unordered_set<std::string> kAllowedMetaKeys = {
        "training_samples", "benchmark_f1", "benchmark_precision",
        "benchmark_recall", "corpus_type", "generator"
    };
    static const std::regex re_safe_meta_str(R"(^[a-z0-9_.\-]{1,48}$)");
    static const std::regex re_raw_digits4(R"(\d{4,})");

    skip_ws();
    if (pos < len && json_text[pos] == '}') {
        out_report.error = "Empty knowledge pack object.";
        return false;
    }

    while (pos < len) {
        std::string key;
        if (!parse_string(key)) {
            out_report.error = "Malformed JSON key.";
            return false;
        }
        if (!kAllowedTopKeys.count(key)) {
            out_report.error = "Unknown or disallowed key in knowledge pack: " + key;
            return false;
        }
        if (!seen_keys.insert(key).second) {
            out_report.error = "Duplicate key in knowledge pack: " + key;
            return false;
        }
        skip_ws();
        if (pos >= len || json_text[pos] != ':') {
            out_report.error = "Expected ':' after key: " + key;
            return false;
        }
        ++pos;
        skip_ws();

        if (key == "pack_format") {
            std::string val;
            if (!parse_string(val) || val != "privateshot_knowledge_pack_v1") {
                out_report.error = "Invalid pack_format (expected privateshot_knowledge_pack_v1).";
                return false;
            }
            has_format = true;
        } else if (key == "privacy_guarantee") {
            std::string val;
            if (!parse_string(val) || val != "ZERO_PII_NO_HASHES_NO_NAMES_NO_RAW_DIGITS") {
                out_report.error = "Invalid privacy_guarantee string.";
                return false;
            }
        } else if (key == "pack_version" || key == "schema_version" || key == "s1_dim" || key == "min_name_letters") {
            double v = 0.0; bool is_i = false;
            if (!parse_number(v, is_i) || !is_i) {
                out_report.error = "Expected integer for key: " + key;
                return false;
            }
            int iv = static_cast<int>(v);
            if (key == "pack_version") {
                if (iv < 1 || iv > 100000) { out_report.error = "pack_version out of range [1, 100000]."; return false; }
                out_pack.pack_version = iv;
                has_version = true;
            } else if (key == "schema_version") {
                if (iv < 3 || iv > 10) { out_report.error = "schema_version out of range."; return false; }
                out_pack.schema_version = iv;
            } else if (key == "s1_dim") {
                if (iv != 16 && iv != kS1FeatureDim) { out_report.error = "s1_dim must be 16 or 24."; return false; }
                out_pack.s1_dim = iv;
            } else if (key == "min_name_letters") {
                if (iv < 2 || iv > 4) { out_report.error = "min_name_letters out of range [2, 4]."; return false; }
                out_pack.min_name_letters = iv;
            }
        } else if (key == "s1_seed_confidence" || key == "ner_sensitivity_bias" || key == "adj_gap_multiplier") {
            double v = 0.0; bool is_i = false;
            if (!parse_number(v, is_i)) {
                out_report.error = "Expected finite number for key: " + key;
                return false;
            }
            float fv = static_cast<float>(v);
            if (key == "s1_seed_confidence") {
                if (fv < 0.05f || fv > 1.0f) { out_report.error = "s1_seed_confidence out of range [0.05, 1.0]."; return false; }
                out_pack.s1_seed_confidence = fv;
            } else if (key == "ner_sensitivity_bias") {
                if (fv < -0.04f || fv > 0.25f) { out_report.error = "ner_sensitivity_bias out of safe bounds [-0.04, 0.25]."; return false; }
                out_pack.ner_sensitivity_bias = fv;
            } else if (key == "adj_gap_multiplier") {
                if (fv < 1.8f || fv > 2.35f) { out_report.error = "adj_gap_multiplier out of safe bounds [1.8, 2.35]."; return false; }
                out_pack.adj_gap_multiplier = fv;
            }
        } else if (key == "auto_promote_ambiguous_initials" || key == "auto_promote_honorific_single" ||
                   key == "auto_promote_truncated" || key == "auto_promote_wide_gap") {
            bool bv = false;
            if (!parse_bool(bv)) { out_report.error = "Expected boolean for key: " + key; return false; }
            if (key == "auto_promote_ambiguous_initials") out_pack.auto_promote_ambiguous_initials = bv;
            else if (key == "auto_promote_honorific_single") out_pack.auto_promote_honorific_single = bv;
            else if (key == "auto_promote_truncated") out_pack.auto_promote_truncated = bv;
            else out_pack.auto_promote_wide_gap = bv;
        } else if (key == "s1_delta_w") {
            if (!parse_float_array(dw_vec)) { out_report.error = "Malformed s1_delta_w float array."; return false; }
            has_dw = true;
        } else if (key == "s1_grad_sq") {
            if (!parse_float_array(gsq_vec)) { out_report.error = "Malformed s1_grad_sq float array."; return false; }
            has_gsq = true;
        } else if (key == "custom_structural_regexes") {
            if (pos >= len || json_text[pos] != '[') { out_report.error = "Expected array for custom_structural_regexes."; return false; }
            ++pos;
            skip_ws();
            if (pos < len && json_text[pos] == ']') {
                ++pos;
            } else {
                while (pos < len) {
                    std::string rx;
                    if (!parse_string(rx)) { out_report.error = "Malformed string in custom_structural_regexes."; return false; }
                    if (out_pack.custom_structural_regexes.size() >= kMaxCustomStructuralRegexes) {
                        out_report.error = "custom_structural_regexes exceeds maximum count.";
                        return false;
                    }
                    if (!IsZeroPiiKnowledgePackRegex(rx)) {
                        out_report.error = "Zero-PII regex validator rejected rule: " + rx;
                        return false;
                    }
                    if (std::find(out_pack.custom_structural_regexes.begin(), out_pack.custom_structural_regexes.end(), rx) ==
                        out_pack.custom_structural_regexes.end()) {
                        out_pack.custom_structural_regexes.push_back(rx);
                    }
                    skip_ws();
                    if (pos < len && json_text[pos] == ',') { ++pos; continue; }
                    if (pos < len && json_text[pos] == ']') { ++pos; break; }
                    out_report.error = "Malformed custom_structural_regexes array.";
                    return false;
                }
            }
        } else if (key == "meta") {
            if (pos >= len || json_text[pos] != '{') { out_report.error = "Expected object for meta."; return false; }
            ++pos;
            skip_ws();
            if (pos < len && json_text[pos] == '}') {
                ++pos;
            } else {
                while (pos < len) {
                    std::string mkey;
                    if (!parse_string(mkey) || !kAllowedMetaKeys.count(mkey)) {
                        out_report.error = "Unknown or disallowed key in meta: " + mkey;
                        return false;
                    }
                    skip_ws();
                    if (pos >= len || json_text[pos] != ':') { out_report.error = "Malformed meta entry."; return false; }
                    ++pos;
                    skip_ws();
                    if (mkey == "corpus_type" || mkey == "generator") {
                        std::string mv;
                        if (!parse_string(mv) || !std::regex_match(mv, re_safe_meta_str) || std::regex_search(mv, re_raw_digits4)) {
                            out_report.error = "Unsafe string value in meta." + mkey;
                            return false;
                        }
                    } else {
                        double mv = 0.0; bool mi = false;
                        if (!parse_number(mv, mi)) { out_report.error = "Expected number for meta." + mkey; return false; }
                    }
                    skip_ws();
                    if (pos < len && json_text[pos] == ',') { ++pos; continue; }
                    if (pos < len && json_text[pos] == '}') { ++pos; break; }
                    out_report.error = "Malformed meta object.";
                    return false;
                }
            }
        }

        skip_ws();
        if (pos < len && json_text[pos] == ',') { ++pos; continue; }
        if (pos < len && json_text[pos] == '}') { ++pos; break; }
        out_report.error = "Expected ',' or '}' in top-level JSON object.";
        return false;
    }

    skip_ws();
    if (pos != len) {
        out_report.error = "Trailing data after JSON object.";
        return false;
    }
    if (!has_format || !has_version || !has_dw || !has_gsq) {
        out_report.error = "Missing required fields (pack_format, pack_version, s1_delta_w, s1_grad_sq).";
        return false;
    }
    if ((dw_vec.size() != 16 && dw_vec.size() != kS1FeatureDim) || gsq_vec.size() != dw_vec.size()) {
        out_report.error = "s1_delta_w and s1_grad_sq must have matching length 16 or 24.";
        return false;
    }
    out_pack.s1_dim = static_cast<int>(dw_vec.size());
    float l2sq = 0.0f;
    for (size_t j = 0; j < dw_vec.size(); ++j) {
        float w = dw_vec[j];
        float cw = ClampS1WeightGlobal(static_cast<int>(j), w);
        if (!std::isfinite(w) || std::abs(w - cw) > 1e-4f) {
            out_report.error = "s1_delta_w[" + std::to_string(j) + "] violates anti-poisoning bounds.";
            return false;
        }
        float g = gsq_vec[j];
        if (!std::isfinite(g) || g < 0.01f || g > 1000.0f) {
            out_report.error = "s1_grad_sq[" + std::to_string(j) + "] out of valid range [0.01, 1000.0].";
            return false;
        }
        out_pack.s1_delta_w[j] = cw;
        out_pack.s1_grad_sq[j] = std::max(kS1GradSqFloorConst, std::min(kS1GradSqCeilConst, g));
        l2sq += cw * cw;
    }
    if (std::sqrt(l2sq) > kS1MaxL2NormConst + 1e-3f) {
        out_report.error = "s1_delta_w L2 norm exceeds safe ceiling (3.2).";
        return false;
    }

    out_report.ok = true;
    out_report.pack_version = out_pack.pack_version;
    out_report.s1_dim = out_pack.s1_dim;
    out_report.regex_count = static_cast<int>(out_pack.custom_structural_regexes.size());
    out_report.s1_seed_confidence = out_pack.s1_seed_confidence;
    return true;
}

} // namespace

struct InferenceEngine::Impl {
    const uint8_t* gliner_ptr = nullptr;
    size_t gliner_size = 0;
    const uint8_t* ocr_onnx_ptr = nullptr;
    size_t ocr_onnx_size = 0;
    const uint8_t* ocr_bin_ptr = nullptr;
    size_t ocr_bin_size = 0;
    const uint8_t* manifest_ptr = nullptr;
    size_t manifest_size = 0;

    void EnsureHashKey() const {
        if (hash_key.size() == 32) return;
        hash_key.assign(32, 0);
        if (BCryptGenRandom(nullptr, hash_key.data(), 32, BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) hash_key.clear();
    }

    // Scheme 2: "h_" + first 64 bits of HMAC-SHA-256(installation key, word). Fails closed (empty) without a key.
    std::string KeyedNameHashHex(const std::string& lower_clean) const {
        if (lower_clean.empty()) return "";
        EnsureHashKey();
        if (hash_key.size() != 32) return "";
        if (!hmac_alg && BCryptOpenAlgorithmProvider(&hmac_alg, BCRYPT_SHA256_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG) != 0) {
            hmac_alg = nullptr;
            return "";
        }
        uint8_t mac[32] = {0};
        if (BCryptHash(hmac_alg, hash_key.data(), 32, reinterpret_cast<PUCHAR>(const_cast<char*>(lower_clean.data())),
                       static_cast<ULONG>(lower_clean.size()), mac, 32) != 0) return "";
        char buf[24];
        snprintf(buf, sizeof(buf), "h_%02x%02x%02x%02x%02x%02x%02x%02x", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5], mac[6], mac[7]);
        return std::string(buf);
    }

    // Fingerprint used by all lookups and by learning. A word that is still known only under its scheme-1
    // fingerprint is moved to the keyed scheme here, the moment its plaintext is in RAM anyway.
    std::string NameHash(const std::string& lower_clean) {
        std::string h = KeyedNameHashHex(lower_clean);
        if (!h.empty() && (!legacy_name_hashes.empty() || !legacy_safe_hashes.empty())) {
            std::string old = LegacyNameHashHex(lower_clean);
            if (legacy_name_hashes.erase(old) > 0) {
                learned_name_hashes.insert(h);
                // A learned pair is stored in both orders ('first_last' and 'last_first'): re-key the mirror entry too
                size_t us = lower_clean.find('_');
                if (us != std::string::npos && us > 0 && us + 1 < lower_clean.size()) {
                    std::string mirror = lower_clean.substr(us + 1) + "_" + lower_clean.substr(0, us);
                    if (legacy_name_hashes.erase(LegacyNameHashHex(mirror)) > 0) {
                        std::string hm = KeyedNameHashHex(mirror);
                        if (!hm.empty()) learned_name_hashes.insert(hm);
                    }
                }
            }
            if (legacy_safe_hashes.erase(old) > 0) learned_safe_hashes.insert(h);
        }
        return h;
    }

    // Scheme 1 (kept only to recognise entries of older files): unkeyed 64-bit FNV-1a + SplitMix64. Anyone holding the
    // file could test it against a name list, which is why new entries are never written in this scheme.
    static std::string LegacyNameHashHex(const std::string& lower_clean) {
        if (lower_clean.empty()) return "";
        uint64_t h1 = 14695981039346656037ULL ^ 0x5052495653484F54ULL;
        uint64_t h2 = 0x9E3779B97F4A7C15ULL;
        for (unsigned char c : lower_clean) {
            h1 ^= c;
            h1 *= 1099511628211ULL;
            h2 = (h2 ^ c) * 0xBF58476D1CE4E5B9ULL;
            h2 ^= (h2 >> 30);
        }
        auto splitmix = [](uint64_t x) -> uint64_t {
            x += 0x9E3779B97F4A7C15ULL;
            x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
            x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
            return x ^ (x >> 31);
        };
        uint64_t v = splitmix(h1) ^ splitmix(h2);
        char buf[24];
        snprintf(buf, sizeof(buf), "h_%016llx", static_cast<unsigned long long>(v));
        return std::string(buf);
    }

    HMODULE ort_dll = nullptr;
    void* const* api = nullptr;
    void* env = nullptr;
    void* opts = nullptr;
    void* lfm_opts = nullptr;
    void* sess = nullptr;
    void* ocr_sess = nullptr;
    void* ner_sess = nullptr;
    void* lfm_vis_sess = nullptr;
    void* lfm_dec_sess = nullptr;
    void* mem_info = nullptr;
    ULONG_PTR gdiplus_token = 0;

    std::unordered_map<std::string, int32_t> ner_vocab;
    bool lfm_bpe_loaded = false;
    uint32_t lfm_byte_ids[256] = {0};
    std::unordered_map<uint64_t, uint64_t> lfm_merges;
    bool lfm_num_ids_loaded = false;
    std::vector<int32_t> lfm_num_ids[1000];

    // Update-safe local structural heuristic calibration, anonymized code regexes & one-way hashes (%APPDATA%\PrivateShot\privateshot_heuristics.json)
    static constexpr int kS1Dim = kS1FeatureDim;
    bool auto_promote_ambiguous_initials = false;
    bool auto_promote_honorific_single = false;
    bool auto_promote_truncated = false;
    bool auto_promote_wide_gap = false;
    int min_name_letters = 3;
    float adj_gap_multiplier = 2.1f;
    float ner_sensitivity_bias = 0.0f;
    int review_to_redact_promotions = 0;
    int lfm_teacher_distillations = 0;
    int lfm_hard_negative_distillations = 0;
    int s1_commit_count = 0;
    int applied_seed_version = 0;
    int loaded_s1_dim = 0;
    bool heuristics_file_existed = false;
    bool seed_knowledge_active = false;
    bool has_embedded_seed = false;
    ParsedKnowledgePack embedded_seed_pack;
    float s1_delta_w[kS1Dim] = {0.0f};
    float s1_prior_w[kS1Dim] = {0.0f};
    float s1_grad_sq[kS1Dim] = {
        0.15f, 0.15f, 0.15f, 0.15f, 0.15f, 0.15f, 0.15f, 0.15f,
        0.15f, 0.15f, 0.15f, 0.15f, 0.15f, 0.15f, 0.15f, 0.15f,
        0.15f, 0.15f, 0.15f, 0.15f, 0.15f, 0.15f, 0.15f, 0.15f
    };
    std::vector<std::string> custom_structural_regexes;
    // Guards the learned sets against the background deep scan reading them while learning rewrites them
    std::mutex heur_mu;
    // Serialises ClassifyTokens against learning/reset: the file-guard thread and the UI thread share one engine
    std::mutex state_mu;
    // Opt-in IP protection layer (off by default). Atomic so a toggle never races a running scan.
    std::atomic<bool> ip_protection_enabled{false};
    // Moves whenever the learned judgement changed (learning step, merged pack, reset), whether or
    // not the profile took it. Atomic: the file guard's live thread asks while the UI thread learns.
    std::atomic<uint64_t> judgement_generation{1};
    // The IP layer's memory of the last recognised picture (IpPicture). Its own mutex, so that a
    // recognition on another thread never waits for a running classification.
    std::mutex ip_picture_mu;
    IpPicture ip_picture;
    // Keyed name fingerprints (hash scheme 2): HMAC-SHA-256 under a random per-installation key that is stored only
    // DPAPI-wrapped for this Windows user. Without the key a copied heuristics file cannot be tested against a name list.
    mutable std::vector<uint8_t> hash_key;
    mutable BCRYPT_ALG_HANDLE hmac_alg = nullptr;
    // Scheme-1 fingerprints (unkeyed 64-bit) from older files: still recognised, re-keyed the first time the word is seen again
    std::unordered_set<std::string> legacy_name_hashes, legacy_safe_hashes;
    std::unordered_set<std::string> learned_name_hashes;
    std::unordered_set<std::string> learned_safe_hashes;
    std::unordered_map<std::string, int> safe_dismiss_counts;

    static float ClampS1Weight(int idx, float v) {
        return ClampS1WeightGlobal(idx, v);
    }

    static void EnforceS1NormCeiling(float w[kS1Dim]) {
        EnforceS1NormCeilingGlobal(w);
    }

    static std::wstring ReadEnvVarDynamic(const wchar_t* name) {
        DWORD needed = GetEnvironmentVariableW(name, nullptr, 0);
        if (needed == 0) return std::wstring();
        std::wstring buf(static_cast<size_t>(needed), L'\0');
        DWORD len = GetEnvironmentVariableW(name, buf.data(), needed);
        if (len == 0 || len >= needed) return std::wstring();
        buf.resize(static_cast<size_t>(len));
        return buf;
    }

    // Whether the profile can be saved in that folder, asked with the steps of the save: a file
    // beside its place, and the step into it. A folder that lets a file be created but not moved
    // or taken away says no.
    static bool FolderTakesFiles(const std::wstring& dir) {
        const std::wstring target = dir + L".privateshot_probe";
        const std::wstring beside = target + L".tmp";
        DeleteFileW(target.c_str()); // what a question that broke off left behind
        const HANDLE place = CreateFileW(target.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_HIDDEN, nullptr);
        if (place == INVALID_HANDLE_VALUE) return false;
        CloseHandle(place);
        const HANDLE file = CreateFileW(beside.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_HIDDEN, nullptr);
        bool answer = false;
        if (file != INVALID_HANDLE_VALUE) {
            CloseHandle(file);
            answer = MoveFileExW(beside.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE;
        }
        DeleteFileW(beside.c_str());
        // What cannot be taken away says no as well: something else holds the folder. Taken away
        // it is in either case - nothing of the question stays in the folder.
        const bool gone = DeleteFileW(target.c_str()) != FALSE;
        return answer && gone;
    }

    // The variable that names a profile of its own: a self-test, the bench or the developer diagnosis.
    static inline const wchar_t* const kProfileVariable = L"PRIVATESHOT_HEURISTICS_PATH";

    static std::wstring HeuristicsFilePath() {
        std::wstring custom_p = ReadEnvVarDynamic(kProfileVariable);
        if (!custom_p.empty()) {
            return custom_p;
        }
        wchar_t exe_p[MAX_PATH] = {0};
        if (GetModuleFileNameW(nullptr, exe_p, MAX_PATH) > 0) {
            std::wstring ep(exe_p);
            size_t sl = ep.find_last_of(L"\\/");
            if (sl != std::wstring::npos) {
                std::wstring exe_dir = ep.substr(0, sl + 1);
                const bool portable = GetFileAttributesW((exe_dir + L"portable.mode").c_str()) != INVALID_FILE_ATTRIBUTES ||
                    GetFileAttributesW((exe_dir + L"privateshot_heuristics.json").c_str()) != INVALID_FILE_ATTRIBUTES;
                if (portable) {
                    const std::wstring beside = exe_dir + L"privateshot_heuristics.json";
                    // A profile that lies there is read, whatever the medium allows. Only when there
                    // is none the folder is asked - once - whether it takes one: a copy on a medium
                    // nobody writes keeps its profile under %APPDATA% then, read and written alike,
                    // so what was learned comes back at the next start.
                    if (GetFileAttributesW(beside.c_str()) != INVALID_FILE_ATTRIBUTES) return beside;
                    static const bool takes_files = FolderTakesFiles(exe_dir);
                    if (takes_files) return beside;
                }
            }
        }
        std::wstring appdata = ReadEnvVarDynamic(L"APPDATA");
        if (!appdata.empty()) {
            std::wstring dir = appdata + L"\\PrivateShot";
            CreateDirectoryW(dir.c_str(), nullptr);
            return dir + L"\\privateshot_heuristics.json";
        }
        // No bare file name: a relative path would be resolved against the current working
        // directory, so a started-from-elsewhere session would read someone else's file.
        std::wstring localapp = ReadEnvVarDynamic(L"LOCALAPPDATA");
        if (!localapp.empty()) {
            std::wstring dir = localapp + L"\\PrivateShot";
            CreateDirectoryW(dir.c_str(), nullptr);
            return dir + L"\\privateshot_heuristics.json";
        }
        return std::wstring();
    }

    // Catastrophic backtracking shape: a quantified group whose content ends in a
    // variable-length quantifier, e.g. "(\d+)+". std::regex is a backtracking engine, so
    // such a pattern would block the UI thread on a long digit run.
    static bool HasNestedQuantifier(const std::string& rx) {
        int depth = 0;
        bool group_has_quantifier = false;
        bool in_class = false;
        for (size_t i = 0; i < rx.size(); ++i) {
            char c = rx[i];
            if (c == '\\') { ++i; continue; }
            if (in_class) {
                if (c == ']') in_class = false;
                continue;
            }
            if (c == '[') { in_class = true; continue; }
            if (c == '(') {
                ++depth;
                group_has_quantifier = false;
                continue;
            }
            if (c == ')') {
                if (depth > 0) --depth;
                char next = (i + 1 < rx.size()) ? rx[i + 1] : '\0';
                if ((next == '+' || next == '*') && group_has_quantifier) return true;
                continue;
            }
            if ((c == '+' || c == '*') && depth > 0) {
                group_has_quantifier = true;
            }
        }
        return false;
    }

    void LoadHeuristics() {
        heuristics_file_existed = false;
        loaded_s1_dim = 0;
        std::ifstream ifs(HeuristicsFilePath());
        if (!ifs) return;
        heuristics_file_existed = true;
        std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        auto read_bool = [&](const char* key, bool def) {
            size_t p = content.find(key);
            if (p == std::string::npos) return def;
            size_t c = content.find(':', p);
            if (c == std::string::npos) return def;
            std::string sub = content.substr(c + 1, 16);
            if (sub.find("true") != std::string::npos) return true;
            if (sub.find("false") != std::string::npos) return false;
            return def;
        };
        auto read_int = [&](const char* key, int def) {
            size_t p = content.find(key);
            if (p == std::string::npos) return def;
            size_t c = content.find(':', p);
            if (c == std::string::npos) return def;
            try { return std::stoi(content.substr(c + 1, 16)); } catch (...) { return def; }
        };
        auto read_float = [&](const char* key, float def) {
            size_t p = content.find(key);
            if (p == std::string::npos) return def;
            size_t c = content.find(':', p);
            if (c == std::string::npos) return def;
            try { return std::stof(content.substr(c + 1, 16)); } catch (...) { return def; }
        };
        auto read_float_arr = [&](const char* key, float* out_arr, int n_dim, float min_v, float max_v) -> int {
            size_t ap = content.find(key);
            if (ap == std::string::npos) return 0;
            size_t lb = content.find('[', ap);
            size_t rb = (lb != std::string::npos) ? content.find(']', lb) : std::string::npos;
            if (lb == std::string::npos || rb == std::string::npos || rb <= lb) return 0;
            std::stringstream ss(content.substr(lb + 1, rb - lb - 1));
            std::string item;
            int idx = 0;
            while (idx < n_dim && std::getline(ss, item, ',')) {
                try {
                    float v = std::stof(item);
                    if (std::isfinite(v)) out_arr[idx] = std::max(min_v, std::min(max_v, v));
                } catch (...) {}
                ++idx;
            }
            return idx;
        };
        auto_promote_ambiguous_initials = read_bool("\"auto_promote_ambiguous_initials\"", false);
        auto_promote_honorific_single = read_bool("\"auto_promote_honorific_single\"", false);
        auto_promote_truncated = read_bool("\"auto_promote_truncated\"", false);
        auto_promote_wide_gap = read_bool("\"auto_promote_wide_gap\"", false);
        min_name_letters = std::max(2, std::min(4, read_int("\"min_name_letters\"", 3)));
        float raw_adj = read_float("\"adj_gap_multiplier\"", 2.1f);
        adj_gap_multiplier = std::max(1.8f, std::min(2.35f, raw_adj));
        float raw_bias = read_float("\"ner_sensitivity_bias\"", 0.0f);
        ner_sensitivity_bias = std::max(-0.04f, std::min(0.25f, raw_bias));
        bool healed_poisoned = (raw_bias < -0.045f || raw_adj > 2.36f);
        review_to_redact_promotions = std::max(0, read_int("\"review_to_redact_promotions\"", 0));
        lfm_teacher_distillations = std::max(0, read_int("\"lfm_teacher_distillations\"", 0));
        lfm_hard_negative_distillations = std::max(0, read_int("\"lfm_hard_negative_distillations\"", 0));
        s1_commit_count = std::max(0, read_int("\"s1_commit_count\"", 0));
        applied_seed_version = std::max(0, read_int("\"applied_seed_version\"", 0));
        for (int j = 0; j < kS1Dim; ++j) {
            s1_delta_w[j] = 0.0f;
            s1_prior_w[j] = 0.0f;
            s1_grad_sq[j] = 0.15f;
        }
        loaded_s1_dim = read_float_arr("\"s1_delta_w\"", s1_delta_w, kS1Dim, -1.2f, 1.2f);
        for (int j = 0; j < kS1Dim; ++j) {
            float cw = ClampS1Weight(j, s1_delta_w[j]);
            if (std::abs(cw - s1_delta_w[j]) > 1e-4f) {
                s1_delta_w[j] = cw;
                healed_poisoned = true;
            }
        }
        EnforceS1NormCeiling(s1_delta_w);
        read_float_arr("\"s1_prior_w\"", s1_prior_w, kS1Dim, -1.2f, 1.2f);
        for (int j = 0; j < kS1Dim; ++j) {
            s1_prior_w[j] = ClampS1Weight(j, s1_prior_w[j]);
        }
        int loaded_gsq = read_float_arr("\"s1_grad_sq\"", s1_grad_sq, kS1Dim, 0.01f, 1000.0f);
        for (int j = 0; j < loaded_gsq; ++j) {
            // Heal frozen legacy cumulative AdaGrad accumulators into bounded EMA-RMSProp range
            s1_grad_sq[j] = std::max(kS1GradSqFloorConst, std::min(kS1GradSqCeilConst, s1_grad_sq[j]));
        }
        if (applied_seed_version > 0) {
            seed_knowledge_active = true;
        }

        custom_structural_regexes.clear();
        static const std::regex re_shape_rule(R"(^#shape:[PZN]:\d+(?:,\d+)*$)");
        size_t arr_p = content.find("\"custom_structural_regexes\"");
        if (arr_p != std::string::npos) {
            size_t lb = content.find('[', arr_p);
            size_t rb = std::string::npos;
            if (lb != std::string::npos) {
                bool in_q = false, esc = false;
                for (size_t k = lb + 1; k < content.size(); ++k) {
                    char ch = content[k];
                    if (esc) { esc = false; continue; }
                    if (ch == '\\') { esc = true; continue; }
                    if (ch == '"') { in_q = !in_q; continue; }
                    if (!in_q && ch == ']') { rb = k; break; }
                }
            }
            if (lb != std::string::npos && rb != std::string::npos && rb > lb) {
                std::string body = content.substr(lb + 1, rb - lb - 1);
                size_t cur = 0;
                while (cur < body.size()) {
                    size_t q1 = body.find('"', cur);
                    if (q1 == std::string::npos) break;
                    std::string val;
                    size_t q2 = q1 + 1;
                    while (q2 < body.size()) {
                        if (body[q2] == '\\' && q2 + 1 < body.size()) {
                            val.push_back(body[q2 + 1]);
                            q2 += 2;
                        } else if (body[q2] == '"') {
                            break;
                        } else {
                            val.push_back(body[q2]);
                            ++q2;
                        }
                    }
                    // Safety invariant: only load anonymized regexes containing digit-class tokens (\d) or verified #shape: rules
                    // Also purge legacy separator-less multi-lowercase regexes generated by OCR-garbled names (e.g. ^[A-Z][a-z]{4}[A-Z]\d$).
                    // Note: ignore '-' inside character classes like [A-Z] / [a-z] when checking for literal separators!
                    bool is_shape_rule = (val.rfind(kShapeRulePrefix, 0) == 0 && std::regex_match(val, re_shape_rule));
                    bool has_literal_sep = false;
                    bool in_char_cls = false;
                    for (size_t ci = 0; ci < val.size(); ++ci) {
                        char ch = val[ci];
                        if (ch == '\\' && ci + 1 < val.size()) {
                            ++ci;
                            continue;
                        }
                        if (ch == '[') { in_char_cls = true; continue; }
                        if (ch == ']') { in_char_cls = false; continue; }
                        if (!in_char_cls && (ch == '-' || ch == '_' || ch == '/')) {
                            has_literal_sep = true;
                            break;
                        }
                    }
                    bool looks_like_garbled_name_rx =
                        (val.find("\\d") != std::string::npos) && !has_literal_sep &&
                        (val.find("[a-z]{3") != std::string::npos || val.find("[a-z]{4") != std::string::npos ||
                         val.find("[a-z]{5") != std::string::npos || val.find("[a-z]{6") != std::string::npos);
                    if (custom_structural_regexes.size() < kMaxCustomStructuralRegexes &&
                        !val.empty() && val.size() <= kMaxCustomRegexLength &&
                        !HasNestedQuantifier(val) &&
                        ((val.find("\\d") != std::string::npos && !looks_like_garbled_name_rx) || is_shape_rule)) {
                        if (std::find(custom_structural_regexes.begin(), custom_structural_regexes.end(), val) == custom_structural_regexes.end()) {
                            custom_structural_regexes.push_back(val);
                        }
                    } else if (looks_like_garbled_name_rx) {
                        healed_poisoned = true;
                    }
                    cur = q2 + 1;
                }
            }
        }
        learned_name_hashes.clear();
        learned_safe_hashes.clear();
        safe_dismiss_counts.clear();
        auto read_hash_array = [&](const char* key, std::unordered_set<std::string>& out_set) {
            size_t ap = content.find(key);
            if (ap == std::string::npos) return;
            size_t lb = content.find('[', ap);
            size_t rb = (lb != std::string::npos) ? content.find(']', lb) : std::string::npos;
            if (lb == std::string::npos || rb == std::string::npos || rb <= lb) return;
            std::string body = content.substr(lb + 1, rb - lb - 1);
            size_t cur = 0;
            while (cur < body.size()) {
                size_t q1 = body.find('"', cur);
                if (q1 == std::string::npos) break;
                size_t q2 = body.find('"', q1 + 1);
                if (q2 == std::string::npos) break;
                std::string hv = body.substr(q1 + 1, q2 - q1 - 1);
                if (hv.rfind("h_", 0) == 0 && hv.size() == 18) {
                    out_set.insert(hv);
                }
                cur = q2 + 1;
            }
        };
        read_hash_array("\"learned_name_hashes\"", learned_name_hashes);
        read_hash_array("\"learned_safe_hashes\"", learned_safe_hashes);

        size_t dc_p = content.find("\"safe_dismiss_counts\"");
        if (dc_p != std::string::npos) {
            size_t lb = content.find('{', dc_p);
            size_t rb = (lb != std::string::npos) ? content.find('}', lb) : std::string::npos;
            if (lb != std::string::npos && rb != std::string::npos && rb > lb) {
                std::string body = content.substr(lb + 1, rb - lb - 1);
                size_t cur = 0;
                while (cur < body.size()) {
                    size_t q1 = body.find('"', cur);
                    if (q1 == std::string::npos) break;
                    size_t q2 = body.find('"', q1 + 1);
                    if (q2 == std::string::npos) break;
                    std::string hv = body.substr(q1 + 1, q2 - q1 - 1);
                    size_t cl = body.find(':', q2 + 1);
                    if (cl == std::string::npos) break;
                    if (hv.rfind("h_", 0) == 0 && hv.size() == 18) {
                        try { safe_dismiss_counts[hv] = std::max(1, std::stoi(body.substr(cl + 1, 12))); } catch (...) {}
                    }
                    size_t cm = body.find(',', cl + 1);
                    if (cm == std::string::npos) break;
                    cur = cm + 1;
                }
            }
        }

        // Hash scheme + installation key
        legacy_name_hashes.clear();
        legacy_safe_hashes.clear();
        hash_key.clear();
        const int scheme = read_int("\"hash_scheme\"", 1);
        bool key_ok = false;
        size_t kp = content.find("\"hash_key_dpapi\"");
        if (scheme >= 2 && kp != std::string::npos) {
            size_t q1 = content.find('"', content.find(':', kp));
            size_t q2 = (q1 != std::string::npos) ? content.find('"', q1 + 1) : std::string::npos;
            if (q1 != std::string::npos && q2 != std::string::npos && (q2 - q1 - 1) % 2 == 0) {
                std::string hex = content.substr(q1 + 1, q2 - q1 - 1);
                std::vector<uint8_t> blob;
                bool hex_ok = !hex.empty();
                for (size_t i = 0; hex_ok && i + 1 < hex.size(); i += 2) {
                    unsigned v = 0;
                    if (sscanf_s(hex.c_str() + i, "%2x", &v) != 1) hex_ok = false;
                    blob.push_back(static_cast<uint8_t>(v));
                }
                DATA_BLOB in_b{ static_cast<DWORD>(blob.size()), blob.data() }, out_b{ 0, nullptr };
                if (hex_ok && CryptUnprotectData(&in_b, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out_b)) {
                    if (out_b.cbData == 32) { hash_key.assign(out_b.pbData, out_b.pbData + 32); key_ok = true; }
                    if (out_b.pbData) { SecureZeroMemory(out_b.pbData, out_b.cbData); LocalFree(out_b.pbData); }
                }
            }
        }
        if (scheme < 2) {
            // Older file: everything in it is scheme 1. Keep it recognisable, write nothing new in that scheme.
            legacy_name_hashes.swap(learned_name_hashes);
            legacy_safe_hashes.swap(learned_safe_hashes);
            safe_dismiss_counts.clear();
        } else {
            read_hash_array("\"legacy_name_hashes\"", legacy_name_hashes);
            read_hash_array("\"legacy_safe_hashes\"", legacy_safe_hashes);
            if (!key_ok) {
                // Key cannot be unwrapped (other Windows user or machine): keyed entries can never match again
                learned_name_hashes.clear();
                learned_safe_hashes.clear();
                safe_dismiss_counts.clear();
            } else if (healed_poisoned) {
                // Repair poisoned negative bias / PER weights on disk immediately upon startup load
                SaveHeuristics();
            }
        }
    }

    // Writes the profile as it is in memory to a file beside its place and moves it into that
    // place in one step: a save that breaks off (no space, ended meanwhile) leaves the profile as
    // it was, never half of one. False when the place did not take it; nothing is left beside.
    bool SaveHeuristicsTo(const std::wstring& target) const {
        const std::wstring tmp = target + L".tmp";
        std::ofstream ofs(tmp, std::ios::trunc);
        if (!ofs) return false;
        // The installation key leaves RAM only wrapped by DPAPI (current Windows user)
        std::string key_hex;
        EnsureHashKey();
        if (hash_key.size() == 32) {
            DATA_BLOB in_b{ 32, hash_key.data() }, out_b{ 0, nullptr };
            if (CryptProtectData(&in_b, L"PrivateShot name fingerprint key", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out_b)) {
                static const char* hx = "0123456789abcdef";
                for (DWORD i = 0; i < out_b.cbData; ++i) { key_hex.push_back(hx[out_b.pbData[i] >> 4]); key_hex.push_back(hx[out_b.pbData[i] & 15]); }
                LocalFree(out_b.pbData);
            }
        }
        const bool can_keep_keyed = !key_hex.empty(); // without a wrapped key the keyed entries would be dead on reload
        ofs << "{\n"
            << "  \"schema_version\": 4,\n"
            << "  \"s1_dim\": " << kS1Dim << ",\n"
            << "  \"applied_seed_version\": " << applied_seed_version << ",\n"
            << "  \"hash_scheme\": 2,\n"
            << "  \"hash_key_dpapi\": \"" << key_hex << "\",\n"
            << "  \"privacy_guarantee\": \"ZERO_PERSONAL_NAMES_STORED_HASHED_NUMBERS_ONLY\",\n"
            << "  \"auto_promote_ambiguous_initials\": " << (auto_promote_ambiguous_initials ? "true" : "false") << ",\n"
            << "  \"auto_promote_honorific_single\": " << (auto_promote_honorific_single ? "true" : "false") << ",\n"
            << "  \"auto_promote_truncated\": " << (auto_promote_truncated ? "true" : "false") << ",\n"
            << "  \"auto_promote_wide_gap\": " << (auto_promote_wide_gap ? "true" : "false") << ",\n"
            << "  \"min_name_letters\": " << min_name_letters << ",\n"
            << "  \"adj_gap_multiplier\": " << adj_gap_multiplier << ",\n"
            << "  \"ner_sensitivity_bias\": " << ner_sensitivity_bias << ",\n"
            << "  \"review_to_redact_promotions\": " << review_to_redact_promotions << ",\n"
            << "  \"lfm_teacher_distillations\": " << lfm_teacher_distillations << ",\n"
            << "  \"lfm_hard_negative_distillations\": " << lfm_hard_negative_distillations << ",\n"
            << "  \"s1_commit_count\": " << s1_commit_count << ",\n"
            << "  \"s1_delta_w\": [";
        for (int i = 0; i < kS1Dim; ++i) {
            if (i > 0) ofs << ", ";
            ofs << s1_delta_w[i];
        }
        ofs << "],\n  \"s1_prior_w\": [";
        for (int i = 0; i < kS1Dim; ++i) {
            if (i > 0) ofs << ", ";
            ofs << s1_prior_w[i];
        }
        ofs << "],\n  \"s1_grad_sq\": [";
        for (int i = 0; i < kS1Dim; ++i) {
            if (i > 0) ofs << ", ";
            ofs << s1_grad_sq[i];
        }
        ofs << "],\n  \"custom_structural_regexes\": [";
        for (size_t i = 0; i < custom_structural_regexes.size(); ++i) {
            if (i > 0) ofs << ", ";
            ofs << "\"";
            for (char c : custom_structural_regexes[i]) {
                if (c == '\\' || c == '"') ofs << '\\';
                ofs << c;
            }
            ofs << "\"";
        }
        ofs << "],\n  \"learned_name_hashes\": [";
        bool first_h = true;
        static const std::unordered_set<std::string> kNoHashes;
        for (const auto& h : (can_keep_keyed ? learned_name_hashes : kNoHashes)) {
            if (!first_h) ofs << ", ";
            first_h = false;
            ofs << "\"" << h << "\"";
        }
        ofs << "],\n  \"learned_safe_hashes\": [";
        first_h = true;
        for (const auto& h : (can_keep_keyed ? learned_safe_hashes : kNoHashes)) {
            if (!first_h) ofs << ", ";
            first_h = false;
            ofs << "\"" << h << "\"";
        }
        ofs << "],\n  \"legacy_name_hashes\": [";
        first_h = true;
        for (const auto& h : legacy_name_hashes) {
            if (!first_h) ofs << ", ";
            first_h = false;
            ofs << "\"" << h << "\"";
        }
        ofs << "],\n  \"legacy_safe_hashes\": [";
        first_h = true;
        for (const auto& h : legacy_safe_hashes) {
            if (!first_h) ofs << ", ";
            first_h = false;
            ofs << "\"" << h << "\"";
        }
        ofs << "],\n  \"safe_dismiss_counts\": {";
        first_h = true;
        for (const auto& kv : safe_dismiss_counts) {
            if (kv.first.rfind("h_", 0) != 0 || kv.first.size() != 18) continue;
            if (!first_h) ofs << ", ";
            first_h = false;
            ofs << "\"" << kv.first << "\": " << kv.second;
        }
        ofs << "}\n}\n";
        ofs.flush();
        const bool whole = static_cast<bool>(ofs);
        ofs.close();
        if (!whole) {
            DeleteFileW(tmp.c_str());
            return false;
        }
        // The old profile gives way only to a whole new one; one that cannot be replaced stays.
        if (MoveFileExW(tmp.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
        DeleteFileW(tmp.c_str());
        return false;
    }

    bool SaveHeuristics() const {
        std::wstring target = HeuristicsFilePath();
        if (target.empty()) return false;
        if (SaveHeuristicsTo(target)) return true;
        // A profile the variable named is not given way: the variable isolates a self-test, the
        // bench or the developer diagnosis from the profile of the user, and %APPDATA% is where
        // that lies. Not written is the whole answer then.
        if (!ReadEnvVarDynamic(kProfileVariable).empty()) return false;
        // The place did not take the profile: a medium that became closed after the start, or one
        // that lets a file be created but not moved. %APPDATA%\PrivateShot takes it then.
        wchar_t appdata[MAX_PATH] = {0};
        if (GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH) > 0) {
            const std::wstring dir = std::wstring(appdata) + L"\\PrivateShot";
            CreateDirectoryW(dir.c_str(), nullptr);
            const std::wstring fallback = dir + L"\\privateshot_heuristics.json";
            if (fallback != target) return SaveHeuristicsTo(fallback);
        }
        return false;
    }

    // Confidence-weighted Layer-B merge: local Layer-A DPAPI hashes/dismissals are NEVER modified or deleted.
    void ApplyKnowledgePackMerge(const ParsedKnowledgePack& pack, bool is_startup_seed, int& out_new_regexes) {
        out_new_regexes = 0;
        const float c_seed = std::max(0.05f, std::min(1.0f, pack.s1_seed_confidence));
        const int local_n = std::max(0, s1_commit_count);
        const float alpha_local = (local_n <= 0)
            ? 0.0f
            : (static_cast<float>(local_n) / (static_cast<float>(local_n) + 4.0f * c_seed));
        const int eff_dim = std::min(kS1Dim, pack.s1_dim);

        for (int j = 0; j < eff_dim; ++j) {
            float pw = ClampS1Weight(j, pack.s1_delta_w[j]);
            s1_prior_w[j] = pw;
            // On 16D -> 24D legacy migration, dimensions 16..23 had no local observations -> adopt pack directly
            float a_j = (loaded_s1_dim > 0 && loaded_s1_dim < kS1Dim && j >= loaded_s1_dim) ? 0.0f : alpha_local;
            s1_delta_w[j] = ClampS1Weight(j, a_j * s1_delta_w[j] + (1.0f - a_j) * pw);
            float pg = std::max(kS1GradSqFloorConst, std::min(kS1GradSqCeilConst, pack.s1_grad_sq[j]));
            s1_grad_sq[j] = std::max(kS1GradSqFloorConst, std::min(kS1GradSqCeilConst, a_j * s1_grad_sq[j] + (1.0f - a_j) * pg));
        }
        EnforceS1NormCeiling(s1_delta_w);

        ner_sensitivity_bias = std::max(-0.04f, std::min(0.25f,
            alpha_local * ner_sensitivity_bias + (1.0f - alpha_local) * pack.ner_sensitivity_bias));
        adj_gap_multiplier = std::max(1.8f, std::min(2.35f,
            alpha_local * adj_gap_multiplier + (1.0f - alpha_local) * pack.adj_gap_multiplier));
        min_name_letters = (local_n <= 0)
            ? std::max(2, std::min(4, pack.min_name_letters))
            : std::max(2, std::min(min_name_letters, pack.min_name_letters));
        auto_promote_ambiguous_initials = auto_promote_ambiguous_initials || pack.auto_promote_ambiguous_initials;
        auto_promote_honorific_single = auto_promote_honorific_single || pack.auto_promote_honorific_single;
        auto_promote_truncated = auto_promote_truncated || pack.auto_promote_truncated;
        auto_promote_wide_gap = auto_promote_wide_gap || pack.auto_promote_wide_gap;

        for (const auto& rx : pack.custom_structural_regexes) {
            if (custom_structural_regexes.size() >= kMaxCustomStructuralRegexes) break;
            if (IsZeroPiiKnowledgePackRegex(rx) &&
                std::find(custom_structural_regexes.begin(), custom_structural_regexes.end(), rx) == custom_structural_regexes.end()) {
                custom_structural_regexes.push_back(rx);
                ++out_new_regexes;
            }
        }
        applied_seed_version = std::max(applied_seed_version, pack.pack_version);
        seed_knowledge_active = true;
        if (!is_startup_seed) {
            loaded_s1_dim = kS1Dim;
        }
    }

    // Layer-B ONLY export: strictly ZERO hashes, ZERO DPAPI keys, ZERO plaintext names, ZERO raw digits.
    std::string SerializeKnowledgePack(float seed_confidence) const {
        float conf = std::max(0.05f, std::min(1.0f, std::isfinite(seed_confidence) ? seed_confidence : 0.45f));
        float export_w[kS1Dim];
        for (int i = 0; i < kS1Dim; ++i) export_w[i] = ClampS1Weight(i, s1_delta_w[i]);
        EnforceS1NormCeiling(export_w);

        std::vector<std::string> safe_regexes;
        for (const auto& rx : custom_structural_regexes) {
            if (IsZeroPiiKnowledgePackRegex(rx) &&
                std::find(safe_regexes.begin(), safe_regexes.end(), rx) == safe_regexes.end()) {
                safe_regexes.push_back(rx);
            }
        }

        std::ostringstream oss;
        oss << "{\n"
            << "  \"pack_format\": \"privateshot_knowledge_pack_v1\",\n"
            << "  \"pack_version\": " << std::max(1, applied_seed_version + (s1_commit_count > 0 ? 1 : 0)) << ",\n"
            << "  \"schema_version\": 4,\n"
            << "  \"privacy_guarantee\": \"ZERO_PII_NO_HASHES_NO_NAMES_NO_RAW_DIGITS\",\n"
            << "  \"s1_dim\": " << kS1Dim << ",\n"
            << "  \"s1_seed_confidence\": " << conf << ",\n"
            << "  \"s1_delta_w\": [";
        for (int i = 0; i < kS1Dim; ++i) {
            if (i > 0) oss << ", ";
            oss << export_w[i];
        }
        oss << "],\n  \"s1_grad_sq\": [";
        for (int i = 0; i < kS1Dim; ++i) {
            if (i > 0) oss << ", ";
            // Keep exported accumulator moderate [0.12, 0.45] so recipient installations keep learning flexibly
            float exp_g = std::max(0.12f, std::min(0.45f, s1_grad_sq[i] * 0.5f + 0.10f));
            oss << exp_g;
        }
        oss << "],\n  \"ner_sensitivity_bias\": " << std::max(-0.04f, std::min(0.25f, ner_sensitivity_bias)) << ",\n"
            << "  \"adj_gap_multiplier\": " << std::max(1.8f, std::min(2.35f, adj_gap_multiplier)) << ",\n"
            << "  \"min_name_letters\": " << std::max(2, std::min(4, min_name_letters)) << ",\n"
            << "  \"auto_promote_ambiguous_initials\": " << (auto_promote_ambiguous_initials ? "true" : "false") << ",\n"
            << "  \"auto_promote_honorific_single\": " << (auto_promote_honorific_single ? "true" : "false") << ",\n"
            << "  \"auto_promote_truncated\": " << (auto_promote_truncated ? "true" : "false") << ",\n"
            << "  \"auto_promote_wide_gap\": " << (auto_promote_wide_gap ? "true" : "false") << ",\n"
            << "  \"custom_structural_regexes\": [";
        for (size_t i = 0; i < safe_regexes.size(); ++i) {
            if (i > 0) oss << ", ";
            oss << "\"";
            for (char c : safe_regexes[i]) {
                if (c == '\\' || c == '"') oss << '\\';
                oss << c;
            }
            oss << "\"";
        }
        oss << "],\n  \"meta\": {\n"
            << "    \"training_samples\": " << std::max(0, s1_commit_count) << ",\n"
            << "    \"corpus_type\": \"exported_layer_b\"\n"
            << "  }\n}\n";
        return oss.str();
    }

    ~Impl() {
        if (hmac_alg) BCryptCloseAlgorithmProvider(hmac_alg, 0);
        if (!hash_key.empty()) SecureZeroMemory(hash_key.data(), hash_key.size());
        if (api) {
            auto rel_mem = reinterpret_cast<FnRelease>(api[94]);
            auto rel_sess = reinterpret_cast<FnRelease>(api[95]);
            auto rel_opts = reinterpret_cast<FnRelease>(api[100]);
            auto rel_env = reinterpret_cast<FnRelease>(api[92]);
            if (mem_info && rel_mem) rel_mem(mem_info);
            if (lfm_dec_sess && rel_sess) rel_sess(lfm_dec_sess);
            if (lfm_vis_sess && rel_sess) rel_sess(lfm_vis_sess);
            if (ner_sess && rel_sess) rel_sess(ner_sess);
            if (ocr_sess && rel_sess) rel_sess(ocr_sess);
            if (sess && rel_sess) rel_sess(sess);
            if (lfm_opts && rel_opts) rel_opts(lfm_opts);
            if (opts && rel_opts) rel_opts(opts);
            if (env && rel_env) rel_env(env);
        }
        if (ort_dll) FreeLibrary(ort_dll);
        if (gdiplus_token) Gdiplus::GdiplusShutdown(gdiplus_token);
    }

    void LoadNerVocab(const uint8_t* data, size_t size) {
        ner_vocab.clear();
        if (!data || size == 0) return;
        ner_vocab.reserve(125000);
        int32_t id = 0;
        size_t pos = 0;
        while (pos < size) {
            size_t eol = pos;
            while (eol < size && data[eol] != '\n' && data[eol] != '\r') ++eol;
            if (eol > pos) {
                ner_vocab.emplace(std::string(reinterpret_cast<const char*>(data + pos), eol - pos), id);
            }
            ++id;
            pos = eol;
            while (pos < size && (data[pos] == '\n' || data[pos] == '\r')) ++pos;
        }
    }

    std::vector<int32_t> WordPieceEncodeWord(const std::string& w) const {
        std::vector<int32_t> out;
        if (w.empty() || ner_vocab.empty()) return out;
        // Split basic piece into contiguous ASCII punctuation chars vs UTF-8 word chunks (cased!)
        auto utf8_next = [](const std::string& s, size_t p) -> size_t {
            if (p >= s.size()) return s.size();
            unsigned char b = static_cast<unsigned char>(s[p]);
            size_t len = (b < 0x80) ? 1 : ((b & 0xE0) == 0xC0 ? 2 : ((b & 0xF0) == 0xE0 ? 3 : 4));
            return std::min(s.size(), p + len);
        };
        auto is_ascii_punct = [](char ch) -> bool {
            return (ch >= 33 && ch <= 47) || (ch >= 58 && ch <= 64) || (ch >= 91 && ch <= 96) || (ch >= 123 && ch <= 126);
        };

        std::vector<std::string> pieces;
        size_t i = 0;
        while (i < w.size()) {
            unsigned char b = static_cast<unsigned char>(w[i]);
            if (b <= ' ') { ++i; continue; }
            if (b < 0x80 && is_ascii_punct(static_cast<char>(b))) {
                pieces.emplace_back(1, static_cast<char>(b));
                ++i;
            } else {
                size_t j = i;
                while (j < w.size()) {
                    unsigned char bj = static_cast<unsigned char>(w[j]);
                    if (bj <= ' ' || (bj < 0x80 && is_ascii_punct(static_cast<char>(bj)))) break;
                    j = utf8_next(w, j);
                }
                if (j > i) pieces.push_back(w.substr(i, j - i));
                i = j;
            }
        }

        for (const std::string& pc : pieces) {
            if (pc.size() > 100) { out.push_back(100); continue; }
            auto direct = ner_vocab.find(pc);
            if (direct != ner_vocab.end()) {
                out.push_back(direct->second);
                continue;
            }
            size_t start = 0;
            bool ok_word = true;
            std::vector<int32_t> subs;
            while (start < pc.size()) {
                size_t end = pc.size();
                int32_t found_id = -1;
                while (end > start) {
                    std::string sub = (start > 0 ? "##" : "") + pc.substr(start, end - start);
                    auto it = ner_vocab.find(sub);
                    if (it != ner_vocab.end()) {
                        found_id = it->second;
                        break;
                    }
                    // Step back one UTF-8 character
                    --end;
                    while (end > start && (static_cast<unsigned char>(pc[end]) & 0xC0) == 0x80) --end;
                }
                if (found_id < 0) { ok_word = false; break; }
                subs.push_back(found_id);
                start = end;
            }
            if (!ok_word) out.push_back(100);
            else out.insert(out.end(), subs.begin(), subs.end());
        }
        return out;
    }

    struct NerScore { float per = 0.0f; float org = 0.0f; float loc = 0.0f; };

    // Contrastive DistilBERT NER (id2label verified: O,B-DATE,I-DATE,B-PER,I-PER,B-ORG,I-ORG,B-LOC,I-LOC).
    // Row context is cell-separated with ';' (a '.' bleeds I-PER across columns) and typed noise
    // (IDs, digits, e-mails, dates, unreadable ink) is skipped so table columns don't distract the model.
    std::vector<NerScore> ComputeDistilBertScores(
        const std::vector<PS_Token>& tokens,
        const std::vector<int>& ordered_lids,
        const std::map<int, std::vector<int>>& lines,
        const std::vector<int>& seg_key,
        const std::vector<char>& skip
    ) const {
        std::vector<NerScore> scores(tokens.size());
        if (!ner_sess || !api || !mem_info || ner_vocab.empty() || ordered_lids.empty()) return scores;

        auto CreateTensor = reinterpret_cast<FnCreateTensorWithData>(api[49]);
        auto Run = reinterpret_cast<FnRun>(api[9]);
        auto GetMutableData = reinterpret_cast<FnGetTensorMutableData>(api[51]);
        auto ReleaseVal = reinterpret_cast<FnRelease>(api[96]);
        auto ReleaseStatus = reinterpret_cast<FnRelease>(api[93]);

        // Process lines in batches of up to 32 rows
        const size_t batch_limit = 32;
        const size_t max_seq = 128;
        int32_t sep_id = ner_vocab.count(";") ? ner_vocab.at(";") : (ner_vocab.count(".") ? ner_vocab.at(".") : 119);

        for (size_t b0 = 0; b0 < ordered_lids.size(); b0 += batch_limit) {
            size_t b1 = std::min(ordered_lids.size(), b0 + batch_limit);
            size_t bs = b1 - b0;
            std::vector<std::vector<int64_t>> rows_ids(bs);
            struct WordSpanMap { size_t row; int tok_idx; size_t sw_start; size_t sw_end; };
            std::vector<WordSpanMap> spans;
            size_t seq_max = 2;

            for (size_t r = 0; r < bs; ++r) {
                int lid = ordered_lids[b0 + r];
                const auto& idxs = lines.at(lid);
                auto& seq = rows_ids[r];
                seq.push_back(101); // [CLS]
                int prev_seg = INT_MIN;
                for (size_t pos = 0; pos < idxs.size(); ++pos) {
                    int ti = idxs[pos];
                    if (ti < static_cast<int>(skip.size()) && skip[ti]) continue;
                    int sk = (ti < static_cast<int>(seg_key.size())) ? seg_key[ti] : tokens[ti].block_id;
                    if (prev_seg != INT_MIN && sk != prev_seg && seq.size() + 2 < max_seq) {
                        seq.push_back(sep_id); // disconnected cells/columns: clause boundary without PER bleed
                    }
                    prev_seg = sk;
                    auto wps = WordPieceEncodeWord(tokens[ti].text);
                    if (wps.empty()) continue;
                    if (seq.size() + wps.size() + 1 >= max_seq) break;
                    size_t s0 = seq.size();
                    for (int32_t tid : wps) seq.push_back(tid);
                    spans.push_back({ r, ti, s0, seq.size() });
                }
                seq.push_back(102); // [SEP]
                seq_max = std::max(seq_max, seq.size());
            }

            std::vector<int64_t> flat_ids(bs * seq_max, 0);
            std::vector<int64_t> flat_mask(bs * seq_max, 0);
            for (size_t r = 0; r < bs; ++r) {
                for (size_t c = 0; c < rows_ids[r].size(); ++c) {
                    flat_ids[r * seq_max + c] = rows_ids[r][c];
                    flat_mask[r * seq_max + c] = 1;
                }
            }

            int64_t dims[2] = { static_cast<int64_t>(bs), static_cast<int64_t>(seq_max) };
            void *id_val = nullptr, *mask_val = nullptr;
            // ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64 == 7
            void* st1 = CreateTensor(mem_info, flat_ids.data(), flat_ids.size() * sizeof(int64_t), dims, 2, 7, &id_val);
            void* st2 = CreateTensor(mem_info, flat_mask.data(), flat_mask.size() * sizeof(int64_t), dims, 2, 7, &mask_val);
            if (!st1 && !st2 && id_val && mask_val) {
                const char* in_names[2] = { "input_ids", "attention_mask" };
                const void* in_vals[2] = { id_val, mask_val };
                const char* out_names[1] = { "logits" };
                void* out_vals[1] = { nullptr };
                void* st_run = Run(ner_sess, nullptr, in_names, in_vals, 2, out_names, 1, out_vals);
                if (!st_run && out_vals[0]) {
                    const int64_t exp_dims[3] = { static_cast<int64_t>(bs), static_cast<int64_t>(seq_max), 9 };
                    float* lp = nullptr;
                    if (VerifyOrtFloatTensorShape(api, out_vals[0], bs * seq_max * 9, exp_dims, 3)) {
                        GetMutableData(out_vals[0], reinterpret_cast<void**>(&lp));
                    }
                    if (lp) {
                        for (const auto& sp : spans) {
                            NerScore best;
                            for (size_t c = sp.sw_start; c < sp.sw_end; ++c) {
                                const float* lrow = lp + (sp.row * seq_max + c) * 9;
                                float mx = *std::max_element(lrow, lrow + 9);
                                double e[9];
                                double sum_e = 0.0;
                                for (int k = 0; k < 9; ++k) { e[k] = std::exp(static_cast<double>(lrow[k] - mx)); sum_e += e[k]; }
                                sum_e = std::max(1e-12, sum_e);
                                best.per = std::max(best.per, static_cast<float>((e[3] + e[4]) / sum_e));
                                best.org = std::max(best.org, static_cast<float>((e[5] + e[6]) / sum_e));
                                best.loc = std::max(best.loc, static_cast<float>((e[7] + e[8]) / sum_e));
                            }
                            scores[sp.tok_idx] = best;
                        }
                    }
                } else if (st_run) {
                    ReleaseStatus(st_run);
                }
                if (out_vals[0]) ReleaseVal(out_vals[0]);
            } else {
                if (st1) ReleaseStatus(st1);
                if (st2) ReleaseStatus(st2);
            }
            if (id_val) ReleaseVal(id_val);
            if (mask_val) ReleaseVal(mask_val);
        }
        return scores;
    }
};

InferenceEngine::InferenceEngine() : impl_(new Impl()) {
    Gdiplus::GdiplusStartupInput gsi;
    Gdiplus::GdiplusStartup(&impl_->gdiplus_token, &gsi, nullptr);
}

InferenceEngine::~InferenceEngine() {
    delete impl_;
}

bool InferenceEngine::InitializeFromEmbeddedResources(int intra_op_threads, bool load_user_heuristics) {
    // 1. Load embedded Layer-B Zero-PII Seed Knowledge Pack from PE RCDATA (and optional newer exe-dir sidecar)
    const uint8_t* seed_ptr = nullptr;
    size_t seed_sz = 0;
    ParsedKnowledgePack active_seed{};
    bool have_seed = false;
    if (LoadEmbeddedResource(IDR_SEED_KNOWLEDGE, seed_ptr, seed_sz) && seed_ptr && seed_sz > 0) {
        res_info_.seed_knowledge_bytes = seed_sz;
        std::string seed_str(reinterpret_cast<const char*>(seed_ptr), seed_sz);
        PS_KnowledgePackReport srep{};
        if (ParseAndValidateKnowledgePackJson(seed_str, active_seed, srep)) {
            have_seed = true;
            res_info_.seed_knowledge_loaded = true;
            res_info_.seed_knowledge_version = active_seed.pack_version;
        }
    }
    // Check optional newer sidecar seed next to executable (never relative CWD)
    {
        wchar_t exe_p[MAX_PATH] = {0};
        if (GetModuleFileNameW(nullptr, exe_p, MAX_PATH) > 0) {
            std::wstring ep(exe_p);
            size_t sl = ep.find_last_of(L"\\/");
            if (sl != std::wstring::npos) {
                std::wstring sidecar = ep.substr(0, sl + 1) + L"privateshot_seed_knowledge.json";
                std::ifstream sfs(sidecar, std::ios::binary);
                if (sfs) {
                    std::string sstr((std::istreambuf_iterator<char>(sfs)), std::istreambuf_iterator<char>());
                    ParsedKnowledgePack ext_seed{};
                    PS_KnowledgePackReport erep{};
                    if (ParseAndValidateKnowledgePackJson(sstr, ext_seed, erep) &&
                        (!have_seed || ext_seed.pack_version > active_seed.pack_version)) {
                        active_seed = std::move(ext_seed);
                        have_seed = true;
                        res_info_.seed_knowledge_loaded = true;
                        res_info_.seed_knowledge_version = active_seed.pack_version;
                    }
                }
            }
        }
    }
    impl_->has_embedded_seed = have_seed;
    if (have_seed) {
        impl_->embedded_seed_pack = active_seed;
    }

    if (load_user_heuristics) {
        impl_->LoadHeuristics();
    }

    // Confidence-weighted startup seed merge (unless explicitly disabled for A/B cold-start benchmarking)
    wchar_t disable_seed[8] = {0};
    bool seed_disabled = (GetEnvironmentVariableW(L"PRIVATESHOT_DISABLE_SEED", disable_seed, 8) > 0 && disable_seed[0] == L'1');
    if (have_seed && !seed_disabled) {
        // Always anchor online regularization prior to the seed pack
        for (int j = 0; j < std::min(Impl::kS1Dim, active_seed.s1_dim); ++j) {
            impl_->s1_prior_w[j] = Impl::ClampS1Weight(j, active_seed.s1_delta_w[j]);
        }
        if (impl_->applied_seed_version < active_seed.pack_version) {
            int new_seed_rx = 0;
            impl_->ApplyKnowledgePackMerge(active_seed, true, new_seed_rx);
            // Only persist on startup if the user already has a local DB on disk (keep fresh portable runs zero-footprint)
            if (load_user_heuristics && impl_->heuristics_file_existed) {
                impl_->SaveHeuristics();
            }
        }
    }
    // The judgement of this engine begins here; what a watcher read before is read again.
    ++impl_->judgement_generation;

    bool ok1 = LoadEmbeddedResource(IDR_GLINER_ONNX, impl_->gliner_ptr, impl_->gliner_size);
    bool ok2 = LoadEmbeddedResource(IDR_OCR_ONNX, impl_->ocr_onnx_ptr, impl_->ocr_onnx_size);
    bool ok3 = LoadEmbeddedResource(IDR_OCR_WEIGHTS, impl_->ocr_bin_ptr, impl_->ocr_bin_size);
    bool ok4 = LoadEmbeddedResource(IDR_MODEL_MANIFEST, impl_->manifest_ptr, impl_->manifest_size);

    res_info_.gliner_bytes = impl_->gliner_size;
    res_info_.ocr_onnx_bytes = impl_->ocr_onnx_size;
    res_info_.ocr_bin_bytes = impl_->ocr_bin_size;
    res_info_.manifest_bytes = impl_->manifest_size;

    if (!ok1 || !ok2 || !ok3 || !ok4) {
        return false;
    }

    std::string manifest_str(reinterpret_cast<const char*>(impl_->manifest_ptr), impl_->manifest_size);
    res_info_.manifest_valid = (manifest_str.find("gliner25_pii_layout.onnx") != std::string::npos) &&
                               (manifest_str.find("CPUExecutionProvider") != std::string::npos);
    res_info_.bundle_version = "2026.11.1-offline-locked";

    wchar_t exe_path[MAX_PATH] = {0};
    GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
    std::wstring dir(exe_path);
    size_t slash = dir.find_last_of(L"\\/");
    if (slash != std::wstring::npos) {
        std::wstring ort_path = dir.substr(0, slash + 1) + L"onnxruntime.dll";
        // Absolute path + restricted search: the dependencies of onnxruntime.dll must not be
        // picked up from the current working directory or from PATH.
        impl_->ort_dll = LoadLibraryExW(
            ort_path.c_str(),
            nullptr,
            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32
        );
    }
    if (!impl_->ort_dll) {
        // No unqualified fallback: a bare name would be searched in the working directory
        // first, so a planted onnxruntime.dll would run in this process.
        impl_->ort_dll = LoadLibraryExW(
            L"onnxruntime.dll",
            nullptr,
            LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32
        );
    }

    if (impl_->ort_dll) {
        using FnOrtGetApiBase = const OrtApiBaseC* (*)();
        auto pGetBase = reinterpret_cast<FnOrtGetApiBase>(GetProcAddress(impl_->ort_dll, "OrtGetApiBase"));
        if (pGetBase) {
            const OrtApiBaseC* base = pGetBase();
            if (base && base->GetApi) {
                res_info_.ort_version = base->GetVersionString ? base->GetVersionString() : "unknown";
                impl_->api = reinterpret_cast<void* const*>(base->GetApi(17));
                if (impl_->api) {
                    auto CreateEnv = reinterpret_cast<FnCreateEnv>(impl_->api[3]);
                    auto DisableTelemetry = reinterpret_cast<FnDisableTelemetry>(impl_->api[6]);
                    auto CreateSessionOptions = reinterpret_cast<FnCreateSessionOptions>(impl_->api[10]);
                    auto SetGraphOpt = reinterpret_cast<FnSetGraphOpt>(impl_->api[23]);
                    auto SetIntraOp = reinterpret_cast<FnSetIntraOp>(impl_->api[24]);
                    auto CreateSessionFromArray = reinterpret_cast<FnCreateSessionFromArray>(impl_->api[8]);
                    auto CreateCpuMemoryInfo = reinterpret_cast<FnCreateCpuMemoryInfo>(impl_->api[69]);
                    auto ReleaseStatus = reinterpret_cast<FnRelease>(impl_->api[93]);

                    void* st = CreateEnv(3, "PrivateShot", &impl_->env);
                    if (st) { ReleaseStatus(st); return false; }
                    st = DisableTelemetry(impl_->env);
                    if (st) { ReleaseStatus(st); }
                    st = CreateSessionOptions(&impl_->opts);
                    if (st) { ReleaseStatus(st); return false; }
                    SetIntraOp(impl_->opts, intra_op_threads);
                    SetGraphOpt(impl_->opts, 99);
                    st = CreateSessionFromArray(impl_->env, impl_->gliner_ptr, impl_->gliner_size, impl_->opts, &impl_->sess);
                    if (st) { ReleaseStatus(st); return false; }
                    st = CreateSessionFromArray(impl_->env, impl_->ocr_onnx_ptr, impl_->ocr_onnx_size, impl_->opts, &impl_->ocr_sess);
                    if (st) { ReleaseStatus(st); return false; }

                    // Load System-1 Multilingual DistilBERT NER Decision Model + WordPiece vocab from PE RCDATA
                    const uint8_t *p0_ptr = nullptr, *p1_ptr = nullptr, *voc_ptr = nullptr;
                    size_t p0_sz = 0, p1_sz = 0, voc_sz = 0;
                    if (LoadEmbeddedResource(IDR_NER_MBERT_P0, p0_ptr, p0_sz) &&
                        LoadEmbeddedResource(IDR_NER_MBERT_P1, p1_ptr, p1_sz) &&
                        LoadEmbeddedResource(IDR_NER_VOCAB, voc_ptr, voc_sz) &&
                        p0_sz > 0 && p1_sz > 0 && voc_sz > 0) {
                        std::vector<uint8_t> ner_buf(p0_sz + p1_sz);
                        std::memcpy(ner_buf.data(), p0_ptr, p0_sz);
                        std::memcpy(ner_buf.data() + p0_sz, p1_ptr, p1_sz);
                        void* st_ner = CreateSessionFromArray(impl_->env, ner_buf.data(), ner_buf.size(), impl_->opts, &impl_->ner_sess);
                        RtlSecureZeroMemory(ner_buf.data(), ner_buf.size());
                        if (!st_ner && impl_->ner_sess) {
                            impl_->LoadNerVocab(voc_ptr, voc_sz);
                            res_info_.ner_mbert_bytes = p0_sz + p1_sz;
                            res_info_.ner_mbert_loaded = true;
                        } else if (st_ner) {
                            ReleaseStatus(st_ner);
                            impl_->ner_sess = nullptr;
                        }
                    }

                    st = CreateCpuMemoryInfo(0, 0, &impl_->mem_info);
                    if (st) { ReleaseStatus(st); return false; }
                    res_info_.ort_loaded = true;
                }
            }
        }
    }
    return res_info_.manifest_valid;
}

std::vector<PS_Region> InferenceEngine::ClassifyTokens(const std::vector<PS_Token>& tokens,
                                                       const std::vector<uint8_t>* bgra,
                                                       int img_w, int img_h) {
    return ClassifyTokensInternal(tokens, nullptr, bgra, img_w, img_h);
}

std::vector<PS_S1CandidateSample> InferenceEngine::ExtractS1Candidates(const std::vector<PS_Token>& tokens) {
    std::vector<PS_S1CandidateSample> samples;
    (void)ClassifyTokensInternal(tokens, &samples, nullptr, 0, 0);
    return samples;
}

std::vector<PS_Region> InferenceEngine::ClassifyTokensInternal(
    const std::vector<PS_Token>& raw_tokens,
    std::vector<PS_S1CandidateSample>* out_s1_samples,
    const std::vector<uint8_t>* bgra,
    int img_w,
    int img_h
) {
    std::vector<PS_Region> regions;
    std::lock_guard<std::mutex> state_lock(impl_->state_mu);

    // Persisted user structural code regexes (%APPDATA%\PrivateShot\privateshot_heuristics.json)
    std::vector<std::regex> compiled_custom_rx;
    for (size_t ri = 0; ri < impl_->custom_structural_regexes.size() && compiled_custom_rx.size() < kMaxCustomStructuralRegexes; ++ri) {
        const auto& rx_s = impl_->custom_structural_regexes[ri];
        if (rx_s.rfind(kShapeRulePrefix, 0) == 0) continue; // shape rules are applied by the number scanner
        if (rx_s.size() > kMaxCustomRegexLength) continue;
        try {
            compiled_custom_rx.emplace_back(rx_s, std::regex_constants::ECMAScript | std::regex_constants::icase);
        } catch (...) {}
    }

    // A label printed without a space is one OCR word ('Telefon:0176 12345678'), and every rule
    // starts at the value word. The word is split here; the regions are folded back at the end.
    std::vector<int> label_origin;
    const std::vector<PS_Token> tokens = SplitGluedLabelTokens(raw_tokens, CleanWord, [&](const std::string& word) {
        const std::string norm_cw = NormalizeStructuralDashes(word);
        for (const auto& rx : compiled_custom_rx) {
            if (std::regex_match(norm_cw, rx)) return true;
        }
        return false;
    }, label_origin);
    const size_t n = tokens.size();
    if (n == 0) return regions;

    std::vector<float> tok_feats(n * 24, 0.0f);
    std::vector<float> nbr_feats(n * 16, 0.0f);

    struct Meta {
        int pair_with = -1;
        std::vector<int> span_tokens;
        std::string reason = "ONNX token classification";
        std::string forced_type;
        std::string forced_action;
    };
    std::vector<Meta> meta(n);
    std::vector<std::string> clean_words(n), low_words(n);
    for (size_t i = 0; i < n; ++i) {
        meta[i].span_tokens = { static_cast<int>(i) };
        clean_words[i] = CleanWord(tokens[i].text);
        low_words[i] = ToLower(clean_words[i]);
    }

    std::map<int, std::vector<int>> lines;
    for (size_t i = 0; i < n; ++i) lines[tokens[i].line_id].push_back(static_cast<int>(i));
    for (auto& kv : lines) {
        std::sort(kv.second.begin(), kv.second.end(), [&](int a, int b) { return tokens[a].x < tokens[b].x; });
    }
    std::vector<int> ordered_lids;
    for (const auto& kv : lines) ordered_lids.push_back(kv.first);
    std::sort(ordered_lids.begin(), ordered_lids.end(), [&](int la, int lb) {
        return tokens[lines[la][0]].y < tokens[lines[lb][0]].y;
    });

    int med_h = 16;
    {
        std::vector<int> hs;
        for (size_t i = 0; i < n; ++i) if (!IsInkToken(tokens[i]) && CountUtf8Letters(clean_words[i]) >= 2) hs.push_back(tokens[i].h);
        if (!hs.empty()) {
            std::nth_element(hs.begin(), hs.begin() + hs.size() / 2, hs.end());
            med_h = std::max(6, hs[hs.size() / 2]);
        }
    }

    // ===================================================================================================
    // STAGE 1: Layout graph (pure geometry + closed header vocabulary, zero name lists)
    //   header row -> column intervals (left-edge boundaries, no blind +/-240px windows) -> row bands
    //   (anchor column; wrapped continuation lines join the row above) -> cells -> column semantics.
    // ===================================================================================================
    int table_header_y = -1;
    enum ColKind { COL_UNTYPED = 0, COL_PERSON_FULL = 1, COL_PERSON_FIRST = 2, COL_PERSON_LAST = 3, COL_FREE_TEXT = 4, COL_ATOMIC = 5, COL_ID = 6 };
    auto header_kind = [](std::string lab) -> int {
        while (!lab.empty() && (lab.back() == '.' || lab.back() == ' ')) lab.pop_back();
        static const std::unordered_set<std::string> k_full = {
            "name", "namen", "voller name", "vollstaendiger name", "ansprechpartner", "ansprechpartnerin", "ansprechpartner/in",
            "kontakt", "kontaktperson", "kontaktname", "mitarbeiter", "mitarbeiterin", "mitarbeiter/in", "person", "personen",
            "empfaenger", "absender", "bearbeiter", "bearbeiterin", "sachbearbeiter", "sachbearbeiterin", "kunde", "kundin",
            "kundenname", "patient", "patientin", "patientenname", "inhaber", "inhaberin", "teilnehmer", "teilnehmerin",
            "vertreter", "verantwortlich", "zustaendig", "full name", "contact", "contact person", "employee", "owner",
            "assignee", "customer", "customer name", "attendee", "requester", "reporter", "author", "autor", "verfasser"
        };
        static const std::unordered_set<std::string> k_first = { "vorname", "vornamen", "rufname", "first name", "firstname", "given name", "forename" };
        static const std::unordered_set<std::string> k_last = { "nachname", "familienname", "zuname", "last name", "lastname", "surname", "family name" };
        static const std::unordered_set<std::string> k_free = {
            "notiz", "notizen", "bemerkung", "bemerkungen", "kommentar", "kommentare", "text", "beschreibung", "hinweis",
            "hinweise", "anmerkung", "anmerkungen", "nachricht", "betreff", "freitext", "note", "notes", "comment", "comments",
            "description", "remarks", "message", "subject", "details", "info"
        };
        static const std::unordered_set<std::string> k_id = {
            "kundennummer", "kundennr", "kunden-nr", "kd-nr", "nummer", "nr", "id", "personalnummer", "personalnr",
            "personal-nr", "addison personalnummer", "mitgliedsnummer", "vertragsnummer", "rechnungsnummer", "bestellnummer",
            "auftragsnummer", "artikelnummer", "ticket", "ticket-nr", "referenz", "aktenzeichen", "az", "customer id",
            "account", "kennung", "code", "sku", "kuerzel"
        };
        static const std::unordered_set<std::string> k_atomic = {
            "firma", "unternehmen", "company", "organisation", "organization", "abteilung", "abteilungen", "department", "bereich", "team",
            "ort", "stadt", "wohnort", "city", "plz", "postleitzahl", "zip", "land", "country", "strasse", "adresse",
            "anschrift", "address", "telefon", "tel", "phone", "telefonnummer", "mobil", "fax", "e-mail", "email", "mail",
            "e-mail-adresse", "email-adresse", "datum", "date", "geburtsdatum", "geburtstag", "einstelldatum", "eintrittsdatum",
            "austrittsdatum", "iban", "bic", "betrag", "summe", "preis", "status", "position", "qualifikation", "zeitmodell",
            "arbeitszeit", "wochenstunden", "funktion", "rolle", "role", "titel", "feld", "wert", "field", "value", "produkt",
            "artikel", "menge", "kategorie", "typ", "art", "uhrzeit", "zeit", "anzahl", "branche", "kostenstelle", "kostenstellen",
            "projekt", "standort", "gebaeude", "raum", "web app", "report1", "app2", "evo2",
            "kommen", "gehen", "pause", "soll", "ist", "saldo", "differenz", "buchung", "buchungen", "zeitbuchung",
            "zeitbuchungen", "normalzeit", "gleitzeit", "kernzeit", "tag", "wochentag", "kw", "beginn", "ende", "dauer",
            "beginndatum", "enddatum", "von", "bis", "auftrag", "auftraege", "leistung", "leistungen", "taetigkeit",
            "geraet", "geraetetyp", "terminal",
            "belegnr", "buchungskreis", "konto", "kreditor", "debitor", "steuercode", "waehrung"
        };
        if (k_full.count(lab)) return COL_PERSON_FULL;
        if (k_first.count(lab)) return COL_PERSON_FIRST;
        if (k_last.count(lab)) return COL_PERSON_LAST;
        if (k_free.count(lab)) return COL_FREE_TEXT;
        if (k_id.count(lab)) return COL_ID;
        if (k_atomic.count(lab)) return COL_ATOMIC;
        return -1;
    };

    auto is_generic_name_hdr = [](std::string s) -> bool {
        while (!s.empty() && (s.back() == '.' || s.back() == ' ')) s.pop_back();
        return s == "name" || s == "namen";
    };

    std::vector<int> tok_table(n, -1), tok_col(n, -1), tok_row(n, -1), tok_kind(n, COL_UNTYPED);
    std::vector<char> name_blocked(n, 0), tok_is_header(n, 0);
    struct TCol { int x_left; int kind; bool generic_name_hdr = false; };
    struct TTable { std::vector<TCol> cols; bool has_first = false; bool has_last = false; bool has_full = false; int nrows = 0; };
    std::vector<TTable> tables;
    std::map<std::tuple<int, int, int>, std::vector<int>> cells; // (table,row,col) -> tokens (reading order)
    {
        std::vector<char> line_in_table(ordered_lids.size(), 0);
        for (size_t li = 0; li < ordered_lids.size(); ++li) {
            if (line_in_table[li]) continue;
            const auto& idxs = lines[ordered_lids[li]];
            // Header pieces: split at OCR blocks AND at inter-word gaps > 1.2 x height (narrow adjacent header cells such as
            // 'Geburtsdatum  PLZ  Ort' often share one OCR block). Unreadable ink pieces still mark a column boundary;
            // 1px vertical table border pipes ('I' / 'l' / '|', w <= 3) are ignored.
            std::vector<std::vector<int>> blks;
            std::vector<char> blk_ink;
            for (size_t q = 0; q < idxs.size(); ++q) {
                int i = idxs[q];
                if (tokens[i].w <= 3 && tokens[i].h >= 6 && (tokens[i].text == "I" || tokens[i].text == "l" || tokens[i].text == "|" || tokens[i].text == "1")) continue;
                bool ink_i = IsInkToken(tokens[i]);
                bool new_piece = blks.empty();
                if (!new_piece) {
                    int pv = blks.back().back();
                    int g = tokens[i].x - tokens[pv].x2();
                    if (tokens[pv].block_id != tokens[i].block_id || g > static_cast<int>(1.2f * std::max(tokens[pv].h, tokens[i].h)) ||
                        ink_i != static_cast<bool>(blk_ink.back())) new_piece = true;
                }
                if (new_piece) { blks.push_back({}); blk_ink.push_back(ink_i ? 1 : 0); }
                blks.back().push_back(i);
            }
            int n_hdr = 0, n_text_pieces = 0, n_person_hdr = 0;
            std::vector<int> kinds;
            std::vector<int> hx;
            std::vector<char> gen_name_hdrs;
            std::vector<std::vector<int>> hblks;
            for (size_t bi = 0; bi < blks.size(); ++bi) {
                const auto& b = blks[bi];
                if (blk_ink[bi]) { kinds.push_back(-2); hx.push_back(tokens[b[0]].x); gen_name_hdrs.push_back(0); hblks.push_back(b); continue; }
                std::string lab;
                bool colon = false;
                for (int i : b) {
                    if (!lab.empty()) lab += ' ';
                    lab += low_words[i];
                    if (!tokens[i].text.empty() && tokens[i].text.back() == ':') colon = true;
                }
                int k = (colon || b.size() > 3) ? -1 : header_kind(lab);
                bool is_gen_nm = (k == COL_PERSON_FULL && is_generic_name_hdr(lab));
                // Strip leading/trailing OCR table-border pipe characters glued to header words ('IE-Mail' -> 'e-mail', 'IOrt' -> 'ort')
                if (k < 0 && !colon && lab.size() >= 4 && (lab[0] == 'i' || lab[0] == 'l' || lab[0] == '1' || lab[0] == '|')) {
                    k = header_kind(lab.substr(1));
                    if (k == COL_PERSON_FULL && is_generic_name_hdr(lab.substr(1))) is_gen_nm = true;
                }
                // Tolerate OCR noise on header words ('Kurdennurnrner', 'Nacmame', 'Vomame', 'puz', 'lott', 'E -Masl')
                if (k < 0 && !colon && b.size() <= 3 && lab.size() >= 3) {
                    std::string norm;
                    for (size_t ci = 0; ci < lab.size(); ++ci) {
                        if (ci + 1 < lab.size() && lab[ci] == 'r' && lab[ci + 1] == 'n') { norm += 'm'; ++ci; }
                        else if (std::isalnum(static_cast<unsigned char>(lab[ci])) || lab[ci] == '-') norm += lab[ci];
                    }
                    if (!norm.empty() && (norm[0] == 'i' || norm[0] == 'l') && header_kind(norm.substr(1)) >= 0) {
                        k = header_kind(norm.substr(1));
                        if (k == COL_PERSON_FULL && is_generic_name_hdr(norm.substr(1))) is_gen_nm = true;
                    } else if (header_kind(norm) >= 0) {
                        k = header_kind(norm);
                        if (k == COL_PERSON_FULL && is_generic_name_hdr(norm)) is_gen_nm = true;
                    } else if (norm.find("numm") != std::string::npos ||
                               ((norm.rfind("kunden", 0) == 0 || norm.rfind("kurden", 0) == 0) &&
                                (norm.find("num") != std::string::npos || norm.find("nr") != std::string::npos || norm.find("id") != std::string::npos)) ||
                               norm.find("personalnr") != std::string::npos || norm.find("kuerzel") != std::string::npos) {
                        k = COL_ID;
                    } else if (norm.rfind("nachn", 0) == 0 || norm.rfind("nachm", 0) == 0 || norm.rfind("nacma", 0) == 0 || norm.rfind("famili", 0) == 0) {
                        k = COL_PERSON_LAST;
                    } else if (norm.rfind("vorn", 0) == 0 || norm.rfind("vorm", 0) == 0 || norm.rfind("voma", 0) == 0 || norm.rfind("rufn", 0) == 0) {
                        k = COL_PERSON_FIRST;
                    } else if (norm.find("datum") != std::string::npos || norm.find("geburt") != std::string::npos ||
                               norm == "puz" || norm == "pl2" || norm == "p1z" || norm == "lott" || norm == "0rt" ||
                               norm.find("mail") != std::string::npos || norm.find("masl") != std::string::npos || norm == "e-mall" ||
                               (b.size() == 1 && (norm.find("abteilung") != std::string::npos || norm.find("qualifikation") != std::string::npos ||
                                norm.find("zeitmodell") != std::string::npos || norm.find("status") != std::string::npos))) {
                        k = COL_ATOMIC;
                    } else if (norm.rfind("ansprech", 0) == 0) {
                        k = COL_PERSON_FULL;
                    }
                }
                    // Or any multi-word header piece ('First Name Last Name', 'PLZ Ort') composed of 1- or 2-word headers
                    if (k < 0 && !colon && b.size() >= 2) {
                        std::vector<int> sub_k, sub_x;
                        std::vector<std::vector<int>> sub_b;
                        size_t idx_p = 0;
                        bool ok_split = true;
                        while (idx_p < b.size()) {
                            int hk2 = (idx_p + 1 < b.size()) ? header_kind(low_words[b[idx_p]] + " " + low_words[b[idx_p + 1]]) : -1;
                            if (hk2 >= 0) {
                                sub_k.push_back(hk2); sub_x.push_back(tokens[b[idx_p]].x); sub_b.push_back({ b[idx_p], b[idx_p + 1] });
                                idx_p += 2;
                            } else {
                                int hk1 = header_kind(low_words[b[idx_p]]);
                                if (hk1 < 0) { ok_split = false; break; }
                                sub_k.push_back(hk1); sub_x.push_back(tokens[b[idx_p]].x); sub_b.push_back({ b[idx_p] });
                                ++idx_p;
                            }
                        }
                        if (ok_split && sub_k.size() >= 2) {
                            for (size_t si = 0; si < sub_k.size(); ++si) {
                                std::string sub_lab = (sub_b[si].size() == 2)
                                    ? (low_words[sub_b[si][0]] + " " + low_words[sub_b[si][1]])
                                    : low_words[sub_b[si][0]];
                                kinds.push_back(sub_k[si]); hx.push_back(sub_x[si]); hblks.push_back(sub_b[si]);
                                gen_name_hdrs.push_back((sub_k[si] == COL_PERSON_FULL && is_generic_name_hdr(sub_lab)) ? 1 : 0);
                                ++n_hdr; ++n_text_pieces;
                                if (sub_k[si] == COL_PERSON_FULL || sub_k[si] == COL_PERSON_FIRST || sub_k[si] == COL_PERSON_LAST) ++n_person_hdr;
                            }
                            continue;
                        }
                    }
                ++n_text_pieces;
                kinds.push_back(k);
                hx.push_back(tokens[b[0]].x);
                gen_name_hdrs.push_back(is_gen_nm ? 1 : 0);
                hblks.push_back(b);
                if (k >= 0) {
                    ++n_hdr;
                    if (k == COL_PERSON_FULL || k == COL_PERSON_FIRST || k == COL_PERSON_LAST) ++n_person_hdr;
                }
            }
            // Mail list ('Von | Betreff | Empfangen'): 'von' alone counts as an ordinary column because it is also the
            // start of a range ('von ... bis'); next to a subject column it is the sender column.
            auto stueck_label = [&](const std::vector<int>& b) {
                std::string lab;
                for (int i : b) { if (!lab.empty()) lab += ' '; lab += low_words[i]; }
                return lab;
            };
            {
                bool hat_betreff = false;
                for (const auto& b : hblks) if (stueck_label(b) == "betreff" || stueck_label(b) == "subject") hat_betreff = true;
                if (hat_betreff) {
                    for (size_t b = 0; b < hblks.size(); ++b) {
                        if (kinds[b] == COL_ATOMIC && stueck_label(hblks[b]) == "von") { kinds[b] = COL_PERSON_FULL; ++n_person_hdr; }
                    }
                }
            }
            // Trim unrelated left-pane sidebar/TreeView blocks sitting across a wide horizontal gutter (>130px) before a dense right-hand table
            while (hblks.size() >= 4 && n_hdr >= 3 && kinds[0] < 0) {
                int right_edge_0 = tokens[hblks[0].back()].x2();
                if (hx[1] - right_edge_0 > std::max(130, 8 * med_h)) {
                    hblks.erase(hblks.begin());
                    hx.erase(hx.begin());
                    kinds.erase(kinds.begin());
                    gen_name_hdrs.erase(gen_name_hdrs.begin());
                    --n_text_pieces;
                } else {
                    break;
                }
            }
            // Trim unrelated right-pane blocks (e.g. Outlook reading pane next to inbox table) sitting across a wide splitter gutter,
            // only when no further recognized column headers appear to the right.
            {
                int seen_hdrs = 0;
                for (size_t b = 0; b < hblks.size(); ++b) {
                    if (b > 0 && seen_hdrs >= 2 && kinds[b] < 0) {
                        int prev_right = tokens[hblks[b - 1].back()].x2();
                        bool any_hdr_after = false;
                        for (size_t b2 = b + 1; b2 < hblks.size(); ++b2) {
                            if (kinds[b2] >= 0) { any_hdr_after = true; break; }
                        }
                        if (!any_hdr_after && hx[b] - prev_right > std::max(200, 12 * med_h)) {
                            hblks.resize(b);
                            hx.resize(b);
                            kinds.resize(b);
                            gen_name_hdrs.resize(b);
                            n_text_pieces = static_cast<int>(b);
                            break;
                        }
                    }
                    if (kinds[b] >= 0) ++seen_hdrs;
                }
            }

            // A 2-up Key-Value form row ('Vorname | Tomasz | Nachname | Wisniewski') alternates [label, value, label, value]
            // and is never a horizontal 4-column table header.
            if (hblks.size() == 4 && kinds[0] >= 0 && kinds[1] < 0 && kinds[2] >= 0 && kinds[3] < 0) continue;

            bool has_both_person_cols = (n_person_hdr >= 2 && n_hdr >= 2);
            bool dense_typed_grid = (n_hdr >= 3 && n_hdr * 2 >= n_text_pieces);
            bool multi = n_text_pieces >= 2 &&
                         (has_both_person_cols || dense_typed_grid ||
                          (idxs.size() <= 14 &&
                           (n_hdr >= 2 || (n_hdr >= 1 && n_person_hdr >= 1 && n_text_pieces <= 4)) &&
                           (n_hdr * 3 >= n_text_pieces || (n_hdr >= 3 && n_person_hdr >= 1))));
            bool single = n_text_pieces == 1 && n_hdr == 1 && hblks.size() <= 2;
            if (!multi && !single) continue;

            TTable tb;
            for (size_t b = 0; b < hblks.size(); ++b) {
                int k = kinds[b] >= 0 ? kinds[b] : COL_UNTYPED;
                tb.cols.push_back({ hx[b], k, gen_name_hdrs[b] != 0 });
                if (k == COL_PERSON_FIRST) tb.has_first = true;
                if (k == COL_PERSON_LAST) tb.has_last = true;
                if (k == COL_PERSON_FULL) tb.has_full = true;
            }
            const int tol = std::max(6, static_cast<int>(std::round(med_h * 0.8f)));
            auto col_of = [&](int x) -> int {
                if (x < tb.cols[0].x_left - static_cast<int>(2.5f * med_h)) return -1;
                int c = 0;
                for (size_t k = 0; k < tb.cols.size(); ++k) if (x >= tb.cols[k].x_left - tol) c = static_cast<int>(k);
                return c;
            };
            int hdr_y2 = 0;
            for (int i : idxs) hdr_y2 = std::max(hdr_y2, tokens[i].y2());
            std::vector<size_t> tlines;
            std::vector<int> dys;
            int prev_y = tokens[idxs[0]].y;
            int unaligned_streak = 0;
            for (size_t lj = li + 1; lj < ordered_lids.size(); ++lj) {
                const auto& jd = lines[ordered_lids[lj]];
                int ly = INT_MAX;
                for (int i : jd) ly = std::min(ly, tokens[i].y);
                int dy = ly - prev_y;
                if (dy < -med_h) continue; // skip out-of-order noise line
                double ref = 2.4 * med_h;
                if (dys.size() >= 2) {
                    std::vector<int> tmp = dys;
                    std::nth_element(tmp.begin(), tmp.begin() + tmp.size() / 2, tmp.end());
                    ref = tmp[tmp.size() / 2];
                }
                if (dy > std::max(2.5 * ref, 2.6 * med_h)) break;
                bool aligned = false;
                if (single) {
                    int single_tol = std::max(10, static_cast<int>(std::round(med_h * 1.15f)));
                    if (!jd.empty() && std::abs(tokens[jd[0]].x - tb.cols[0].x_left) <= single_tol) aligned = true;
                } else {
                    for (int i : jd) {
                        int c = col_of(tokens[i].x);
                        if (c >= 0 && std::abs(tokens[i].x - tb.cols[c].x_left) <= 3 * tol) { aligned = true; break; }
                    }
                }
                if (!aligned && multi && jd.size() >= 3) {
                    // In a multi-column table where OCR missed the leftmost header, a data row with >=3 separated columns still belongs
                    int n_blks = 1;
                    for (size_t q = 1; q < jd.size(); ++q) if (tokens[jd[q]].block_id != tokens[jd[q - 1]].block_id) ++n_blks;
                    if (n_blks >= 3) aligned = true;
                }
                if (!aligned) {
                    if (++unaligned_streak >= 2) break;
                    continue;
                }
                unaligned_streak = 0;
                tlines.push_back(lj);
                if (dy >= 0.8 * ref) dys.push_back(dy);
                prev_y = ly;
            }
            if (tlines.size() < 2 || (single && tlines.size() < 3)) continue;

            // Reject vertical Key-Value forms ('Kunde | ...', 'Name | Petra Nowak') where column 0 of the rows
            // below also contains known field/header labels instead of data entries.
            if (kinds.size() >= 2 && kinds[0] >= 0 && kinds[1] < 0) {
                int col0_labels = 0;
                for (size_t lj : tlines) {
                    const auto& jd = lines[ordered_lids[lj]];
                    std::string c0_lab;
                    for (int i : jd) {
                        if (std::abs(tokens[i].x - tb.cols[0].x_left) <= 3 * tol ||
                            (tokens[i].x > tb.cols[0].x_left && tokens[i].x < tb.cols[1].x_left - 2 * tol && tokens[i].block_id == tokens[jd[0]].block_id)) {
                            if (!c0_lab.empty()) c0_lab += ' ';
                            c0_lab += low_words[i];
                        }
                    }
                    if (!c0_lab.empty() && header_kind(c0_lab) >= 0) ++col0_labels;
                }
                if (col0_labels >= 2) continue;
            } else if (single && kinds.size() == 1 && kinds[0] >= 0) {
                int col0_labels = 0;
                for (size_t lj : tlines) {
                    const auto& jd = lines[ordered_lids[lj]];
                    std::string c0_lab;
                    for (int i : jd) {
                        if (std::abs(tokens[i].x - tb.cols[0].x_left) <= 3 * tol && tokens[i].block_id == tokens[jd[0]].block_id) {
                            if (!c0_lab.empty()) c0_lab += ' ';
                            c0_lab += low_words[i];
                        }
                    }
                    if (!c0_lab.empty() && header_kind(c0_lab) >= 0) ++col0_labels;
                }
                if (col0_labels >= 3) continue;
            }

            // If OCR missed one or more header cells in a multi-column table (e.g. a low-res scan where only 1-2 header
            // labels survived), infer the full column x-grid from cell-start clusters across the data rows, then map any
            // known header label onto the matching cluster and infer the rest from content statistics (ID/date/phone/email
            // vs company legal suffixes vs paired single-word person columns).
            if (tlines.size() >= 6) {
                // Do not expand a multi-column right-pane table across a wide splitter into a separate left-pane sidebar/TreeView
                // or right-pane reading pane across a wide splitter gutter.
                const int min_allowed_table_x = (tb.cols.size() >= 2)
                    ? std::max(0, tb.cols[0].x_left - std::max(130, 8 * med_h))
                    : 0;
                const int max_allowed_xcluster_x = (tb.cols.size() >= 2)
                    ? (tb.cols.back().x_left + std::max(440, 28 * med_h))
                    : INT_MAX;
                struct XClust { int x; std::set<size_t> rows; };
                std::vector<XClust> xcs;
                for (size_t lj : tlines) {
                    const auto& jd = lines[ordered_lids[lj]];
                    for (size_t q = 0; q < jd.size(); ++q) {
                        int i = jd[q];
                        if (tokens[i].x < min_allowed_table_x || tokens[i].x > max_allowed_xcluster_x) continue;
                        if (q > 0 && tokens[jd[q - 1]].block_id == tokens[i].block_id &&
                            tokens[i].x - tokens[jd[q - 1]].x2() <= static_cast<int>(1.6f * med_h)) continue;
                        bool placed = false;
                        for (auto& xc : xcs) {
                            if (std::abs(tokens[i].x - xc.x) <= 2 * tol) { xc.rows.insert(lj); placed = true; break; }
                        }
                        if (!placed) xcs.push_back({ tokens[i].x, { lj } });
                    }
                }
                std::vector<int> gx;
                for (const auto& xc : xcs) {
                    if (xc.rows.size() * 4 >= tlines.size()) gx.push_back(xc.x);
                }
                std::sort(gx.begin(), gx.end());
                if (gx.size() > tb.cols.size()) {
                    std::vector<TCol> nc;
                    for (int x : gx) {
                        if (!nc.empty() && x - nc.back().x_left > std::max(440, 28 * med_h)) break;
                        int k = COL_UNTYPED;
                        bool gen_nm = false;
                        for (const auto& oc : tb.cols) {
                            if (std::abs(oc.x_left - x) <= 3 * tol && oc.kind != COL_UNTYPED) {
                                k = oc.kind;
                                gen_nm = oc.generic_name_hdr;
                                break;
                            }
                        }
                        nc.push_back({ x, k, gen_nm });
                    }
                    if (nc.size() >= tb.cols.size()) {
                        tb.cols.swap(nc);
                        tb.has_first = false; tb.has_last = false; tb.has_full = false;
                        for (const auto& c : tb.cols) {
                            if (c.kind == COL_PERSON_FIRST) tb.has_first = true;
                            if (c.kind == COL_PERSON_LAST) tb.has_last = true;
                            if (c.kind == COL_PERSON_FULL) tb.has_full = true;
                        }
                    }
                }
            }

            // Anchor column = most frequent column on multi-cell lines (wrapped continuation lines are single-cell)
            std::vector<int> col_cnt(tb.cols.size(), 0);
            for (size_t lj : tlines) {
                std::set<int> cs;
                for (int i : lines[ordered_lids[lj]]) { int c = col_of(tokens[i].x); if (c >= 0) cs.insert(c); }
                if (cs.size() >= 2 || tb.cols.size() == 1) for (int c : cs) ++col_cnt[c];
            }
            int anchor = static_cast<int>(std::max_element(col_cnt.begin(), col_cnt.end()) - col_cnt.begin());
            int t_id = static_cast<int>(tables.size());
            int row = -1;
            int prev_line_y2 = hdr_y2;
            double med_dy = 2.0 * med_h;
            if (!dys.empty()) {
                std::vector<int> tmp = dys;
                std::nth_element(tmp.begin(), tmp.begin() + tmp.size() / 2, tmp.end());
                med_dy = std::max(static_cast<double>(med_h), static_cast<double>(tmp[tmp.size() / 2]));
            }
            for (size_t lj : tlines) {
                const auto& jd = lines[ordered_lids[lj]];
                std::set<int> cs;
                bool has_anchor = false;
                int ly = INT_MAX, ly2 = 0;
                for (int i : jd) {
                    int c = col_of(tokens[i].x);
                    if (c >= 0) cs.insert(c);
                    if (c == anchor) has_anchor = true;
                    ly = std::min(ly, tokens[i].y);
                    ly2 = std::max(ly2, tokens[i].y2());
                }
                bool only_ink_anchor = true;
                for (int i : jd) if (!IsInkToken(tokens[i])) { only_ink_anchor = false; break; }
                if (only_ink_anchor && cs.size() <= 1 && has_anchor && tb.cols.size() > 1) continue;
                // A wrapped continuation sits tighter than a normal row pitch (dy_gap < 0.7 * pitch) and has no anchor cell
                double pitch_gap = med_dy - med_h;
                bool same_baseline = false;
                if (row >= 0 && tb.cols.size() > 1 && ly < prev_line_y2 - med_h / 3) {
                    same_baseline = true;
                    for (int c_chk : cs) {
                        if (cells.count({ t_id, row, c_chk })) { same_baseline = false; break; }
                    }
                }
                bool continuation = same_baseline || (row >= 0 && tb.cols.size() > 1 && !has_anchor && cs.size() <= 1 &&
                                    (ly - prev_line_y2) < static_cast<int>(std::min(1.2 * med_h, std::max(4.0, 0.75 * pitch_gap))));
                if (!continuation) { ++row; prev_line_y2 = ly2; }
                else { prev_line_y2 = std::max(prev_line_y2, ly2); }
                for (int i : jd) {
                    int c = col_of(tokens[i].x);
                    if (c < 0) continue;
                    // Do not swallow a separate right-hand pane block (e.g. Outlook reading pane) into the rightmost table column
                    if (c == static_cast<int>(tb.cols.size()) - 1 && tb.cols.size() >= 2) {
                        int blk_x0 = tokens[i].x;
                        for (int bi : jd) {
                            if (tokens[bi].block_id == tokens[i].block_id) blk_x0 = std::min(blk_x0, tokens[bi].x);
                        }
                        if (blk_x0 - tb.cols.back().x_left > std::max(220, 12 * med_h)) continue;
                    }
                    tok_table[i] = t_id;
                    tok_col[i] = c;
                    tok_row[i] = row;
                    tok_kind[i] = tb.cols[c].kind;
                    cells[{ t_id, row, c }].push_back(i);
                }
                line_in_table[lj] = 1;
            }
            tb.nrows = row + 1;
            // Content-stat fallback for columns whose header label was unreadable in a low-res scan
            std::vector<char> col_is_plz(tb.cols.size(), 0), col_is_email(tb.cols.size(), 0);
            for (size_t c = 0; c < tb.cols.size(); ++c) {
                int n_cells = 0, n_id = 0, n_num = 0, n_plz = 0, n_mail = 0, n_legal = 0, n_dept = 0, n_one_word = 0, n_two_word = 0;
                for (int r = 0; r < tb.nrows; ++r) {
                    auto it = cells.find({ t_id, r, static_cast<int>(c) });
                    if (it == cells.end() || it->second.empty()) continue;
                    ++n_cells;
                    bool has_legal = false, has_mail = false, has_id = false, has_num = false, has_plz = false, has_dept = false;
                    int words = 0;
                    for (int i : it->second) {
                        const std::string& rt = tokens[i].text;
                        if (rt.find('@') != std::string::npos || rt.find("example") != std::string::npos || rt.find(".de") != std::string::npos ||
                            rt.find(".org") != std::string::npos || rt.find(".com") != std::string::npos || rt.find(".net") != std::string::npos) has_mail = true;
                        if (rt.find("-20") != std::string::npos || rt.rfind("KD", 0) == 0) has_id = true;
                        int dg = 0;
                        for (unsigned char ch : rt) if (std::isdigit(ch)) ++dg;
                        if (dg >= 4) has_num = true;
                        if (dg == 5 && clean_words[i].size() == 5) has_plz = true;
                        if (IsLegalFormToken(rt, low_words[i])) has_legal = true;
                        if (UIStopwords().count(low_words[i])) has_dept = true;
                        if (!clean_words[i].empty() || IsInkToken(tokens[i])) ++words;
                    }
                    if (has_mail) ++n_mail;
                    else if (has_id) ++n_id;
                    else if (has_num) ++n_num;
                    if (has_plz) ++n_plz;
                    if (has_legal) ++n_legal;
                    if (has_dept) ++n_dept;
                    if (words == 1) ++n_one_word;
                    else if (words >= 2) ++n_two_word;
                }
                if (n_cells < 3) continue;
                if (n_plz * 3 >= n_cells) col_is_plz[c] = 1;
                if (n_mail * 3 >= n_cells) col_is_email[c] = 1;
                if (tb.cols[c].kind != COL_UNTYPED) continue;
                if (n_id * 3 >= n_cells) tb.cols[c].kind = COL_ID;
                else if ((n_mail + n_num) * 3 >= n_cells || (n_legal >= 4 && n_two_word > n_one_word * 2)) tb.cols[c].kind = COL_ATOMIC;
            }
            // A column right after a 5-digit PLZ column is the City/Ort column (atomic, never a person column)
            for (size_t c = 0; c + 1 < tb.cols.size(); ++c) {
                if (col_is_plz[c] && tb.cols[c + 1].kind == COL_UNTYPED) {
                    tb.cols[c + 1].kind = COL_ATOMIC;
                }
            }
            // In an identified Email column, ensure any fragmented/dotless email cell tokens are marked as EMAIL
            for (size_t c = 0; c < tb.cols.size(); ++c) {
                if (!col_is_email[c]) continue;
                for (int r = 0; r < tb.nrows; ++r) {
                    auto it = cells.find({ t_id, r, static_cast<int>(c) });
                    if (it == cells.end() || it->second.empty()) continue;
                    std::vector<int> em_toks;
                    bool looks_email = false;
                    for (int i : it->second) {
                        if (tokens[i].w <= 3 && (tokens[i].text == "I" || tokens[i].text == "l" || tokens[i].text == "|")) continue;
                        if (tok_is_header[i]) continue;  // the column label 'E-Mail' itself is no address
                        if (tokens[i].text.find('@') == std::string::npos &&
                            (low_words[i] == "e-mail" || low_words[i] == "email" || low_words[i] == "mail")) continue;
                        em_toks.push_back(i);
                        const std::string& rt = low_words[i];
                        if (tokens[i].text.find('@') != std::string::npos ||
                            rt.find("example") != std::string::npos || rt.find("mail") != std::string::npos ||
                            rt.find(".de") != std::string::npos || rt.find(".org") != std::string::npos ||
                            rt.find(".com") != std::string::npos || rt.find(".net") != std::string::npos) {
                            looks_email = true;
                        }
                    }
                    if (em_toks.empty() || !looks_email) continue;
                    int h0 = em_toks[0];
                    meta[h0].forced_type = "EMAIL";
                    meta[h0].span_tokens = em_toks;
                    meta[h0].reason = "E-Mail-Tabellenspalte";
                    for (size_t k = 1; k < em_toks.size(); ++k) meta[em_toks[k]].forced_type = "NONE";
                }
            }
            // If a table has Nachname without Vorname, or Vorname without Nachname (e.g. 'Nacmame' OCR glitch), or two
            // adjacent untyped columns before a date/PLZ column when no person column was read, pair them cleanly
            if (!tb.has_full) {
                for (size_t c = 0; c < tb.cols.size(); ++c) {
                    if (tb.cols[c].kind == COL_PERSON_LAST && !tb.has_first) {
                        if (c + 1 < tb.cols.size() && tb.cols[c + 1].kind == COL_UNTYPED) {
                            tb.cols[c + 1].kind = COL_PERSON_FIRST;
                            tb.has_first = true;
                        } else if (c >= 1 && tb.cols[c - 1].kind == COL_UNTYPED) {
                            tb.cols[c - 1].kind = COL_PERSON_FIRST;
                            tb.has_first = true;
                        }
                        for (size_t c2 = c + 1; c2 < tb.cols.size(); ++c2) {
                            if (tb.cols[c2].kind == COL_UNTYPED) tb.cols[c2].kind = COL_ATOMIC;
                        }
                        break;
                    }
                    if (tb.cols[c].kind == COL_PERSON_FIRST && !tb.has_last) {
                        if (c >= 1 && tb.cols[c - 1].kind == COL_UNTYPED) {
                            tb.cols[c - 1].kind = COL_PERSON_LAST;
                            tb.has_last = true;
                        } else if (c + 1 < tb.cols.size() && tb.cols[c + 1].kind == COL_UNTYPED) {
                            tb.cols[c + 1].kind = COL_PERSON_LAST;
                            tb.has_last = true;
                        }
                        for (size_t c2 = c + 1; c2 < tb.cols.size(); ++c2) {
                            if (tb.cols[c2].kind == COL_UNTYPED) tb.cols[c2].kind = COL_ATOMIC;
                        }
                        break;
                    }
                }
                if (!tb.has_first && !tb.has_last) {
                    auto col_looks_like_person_words = [&](size_t col_idx) -> bool {
                        int n_c = 0, n_tit = 0;
                        for (int r = 0; r < tb.nrows; ++r) {
                            auto it = cells.find({ t_id, r, static_cast<int>(col_idx) });
                            if (it == cells.end() || it->second.empty()) continue;
                            ++n_c;
                            int t0 = it->second[0];
                            if (!HasPunctLabelBoundary(tokens[t0].text) &&
                                CountUtf8Letters(clean_words[t0]) >= 2 && StartsWithUpperAlpha(clean_words[t0]) &&
                                !UIStopwords().count(low_words[t0]) && !HasNonNameAbstractSuffix(low_words[t0]) &&
                                !IsSortOrCodeToken(clean_words[t0])) {
                                ++n_tit;
                            }
                        }
                        return n_c >= 3 && n_tit * 5 >= n_c * 2;
                    };
                    for (size_t c = 0; c + 1 < tb.cols.size(); ++c) {
                        if (tb.cols[c].kind == COL_UNTYPED && tb.cols[c + 1].kind == COL_UNTYPED &&
                            col_looks_like_person_words(c) && col_looks_like_person_words(c + 1)) {
                            tb.cols[c].kind = COL_PERSON_LAST;
                            tb.cols[c + 1].kind = COL_PERSON_FIRST;
                            tb.has_last = true;
                            tb.has_first = true;
                            for (size_t c2 = c + 2; c2 < tb.cols.size(); ++c2) {
                                if (tb.cols[c2].kind == COL_UNTYPED) tb.cols[c2].kind = COL_ATOMIC;
                            }
                            break;
                        }
                    }
                }
                if (tb.has_first && tb.has_last) {
                    for (size_t c2 = 0; c2 < tb.cols.size(); ++c2) {
                        if (tb.cols[c2].kind == COL_UNTYPED) tb.cols[c2].kind = COL_ATOMIC;
                    }
                }
            }
            for (const auto& kv : cells) {
                if (std::get<0>(kv.first) != t_id) continue;
                int c = std::get<2>(kv.first);
                for (int i : kv.second) tok_kind[i] = tb.cols[c].kind;
            }
            for (int i : idxs) {
                int c = col_of(tokens[i].x);
                if (c < 0) continue;
                if (c == static_cast<int>(tb.cols.size()) - 1 && tb.cols.size() >= 2) {
                    int blk_x0 = tokens[i].x;
                    for (int bi : idxs) {
                        if (tokens[bi].block_id == tokens[i].block_id) blk_x0 = std::min(blk_x0, tokens[bi].x);
                    }
                    if (blk_x0 - tb.cols.back().x_left > std::max(220, 12 * med_h)) continue;
                }
                tok_is_header[i] = 1;
                name_blocked[i] = 1;
            }
            line_in_table[li] = 1;
            table_header_y = std::max(table_header_y, hdr_y2);
            tables.push_back(tb);
        }
    }

    // Form-field pairing (with colon 'Vorname:'/'Nachname:', or colon-less form labels outside Stage-1 tables)
    const int max_form_lbl_gap = std::max(95, med_h * 6);
    const int max_colonless_form_gap = std::max(180, med_h * 14);
    std::vector<int> form_first, form_last;
    for (int lid : ordered_lids) {
        const auto& idxs = lines[lid];
        for (size_t pos = 0; pos < idxs.size(); ++pos) {
            int i = idxs[pos];
            if (tok_is_header[i] || tok_table[i] >= 0) continue;
            const std::string& lw = low_words[i];
            const std::string& raw_i = tokens[i].text;
            std::string next_lw = (pos + 1 < idxs.size()) ? low_words[idxs[pos + 1]] : "";
            std::string next_raw = (pos + 1 < idxs.size()) ? tokens[idxs[pos + 1]].text : "";

            auto accept_val = [&](int lbl_end_x, int vi, bool has_colon) -> bool {
                int gap = tokens[vi].x - lbl_end_x;
                int lim = has_colon ? max_form_lbl_gap : max_colonless_form_gap;
                if (gap < 0 || gap >= lim) return false;
                if (!has_colon && tokens[vi].block_id == tokens[i].block_id && gap < std::max(12, med_h)) return false;
                if (CountUtf8Letters(clean_words[vi]) < 2 || UIStopwords().count(low_words[vi])) return false;
                if (!has_colon && header_kind(low_words[vi]) >= 0) return false;
                return StartsWithUpperAlpha(clean_words[vi]) || IsAllUpperNameLetters(clean_words[vi]);
            };

            if ((lw == "vorname" || lw == "rufname") && !raw_i.empty() && pos + 1 < idxs.size()) {
                bool has_colon = (raw_i.back() == ':');
                int vi = idxs[pos + 1];
                if (accept_val(tokens[i].x2(), vi, has_colon)) form_first.push_back(vi);
            } else if ((lw == "nachname" || lw == "familienname" || lw == "zuname") && !raw_i.empty() && pos + 1 < idxs.size()) {
                bool has_colon = (raw_i.back() == ':');
                int vi = idxs[pos + 1];
                if (accept_val(tokens[i].x2(), vi, has_colon)) form_last.push_back(vi);
            } else if ((lw == "first" || lw == "given") && next_lw.rfind("name", 0) == 0 && pos + 2 < idxs.size()) {
                bool has_colon = (!next_raw.empty() && next_raw.back() == ':');
                int vi = idxs[pos + 2];
                if (accept_val(tokens[idxs[pos + 1]].x2(), vi, has_colon)) form_first.push_back(vi);
            } else if ((lw == "last" || lw == "family" || lw == "surname") && next_lw.rfind("name", 0) == 0 && pos + 2 < idxs.size()) {
                bool has_colon = (!next_raw.empty() && next_raw.back() == ':');
                int vi = idxs[pos + 2];
                if (accept_val(tokens[idxs[pos + 1]].x2(), vi, has_colon)) form_last.push_back(vi);
            }
        }
    }

    std::unordered_set<int> paired_form_first, paired_form_last, isolated_form_first;
    for (int fi : form_first) {
        int best_li = -1;
        float best_dist = 1e9f;
        for (int li : form_last) {
            float dy = std::abs(tokens[li].cy() - tokens[fi].cy());
            float dx = static_cast<float>(std::abs(tokens[li].x - tokens[fi].x));
            if ((dy <= std::max(24.0f, med_h * 1.6f) && dx <= std::max(760.0f, med_h * 75.0f)) ||
                (tokens[li].y - tokens[fi].y > 0 && tokens[li].y - tokens[fi].y <= std::max(95, med_h * 6) && dx <= std::max(160.0f, med_h * 12.0f))) {
                float dist = dy * 2.0f + dx;
                if (dist < best_dist) { best_dist = dist; best_li = li; }
            }
        }
        if (best_li >= 0) {
            paired_form_first.insert(fi);
            paired_form_last.insert(best_li);
            meta[fi].forced_type = "FULL_NAME";
            meta[best_li].forced_type = "FULL_NAME";
            meta[fi].reason = "Layout-paired First Name + Last Name form field";
            meta[best_li].reason = "Layout-paired Last Name + First Name form field";
        } else {
            isolated_form_first.insert(fi);
            meta[fi].forced_type = "SAFE_FIRST_NAME_ONLY";
            meta[fi].reason = "Isolated First Name field (Last Name blank/absent)";
        }
    }
    for (int li : form_last) {
        if (!paired_form_last.count(li)) {
            meta[li].forced_type = "AMBIGUOUS_NAME";
            meta[li].reason = "Isolated Last Name field (First Name blank/absent)";
        }
    }

    // Apply persisted user structural code regexes (%APPDATA%\PrivateShot\privateshot_heuristics.json)
    if (!compiled_custom_rx.empty()) {
        for (size_t i = 0; i < n; ++i) {
            if (!meta[i].forced_type.empty() || UIStopwords().count(low_words[i])) continue;
            if (clean_words[i].size() > 64) continue;
            const std::string norm_cw = NormalizeStructuralDashes(clean_words[i]);
            for (const auto& rx : compiled_custom_rx) {
                if (std::regex_match(norm_cw, rx)) {
                    meta[i].forced_type = "CUSTOM_PATTERN_REGEX";
                    meta[i].reason = "Gespeicherte Struktur-Regex (AppData-Regelbank)";
                    break;
                }
            }
        }
    }

    // ===================================================================================================
    // Opt-in IP protection layer (GDPR Art. 4(1)). An IPv4/IPv6 literal is an online identifier, but the
    // very same shape is a software version in a build log - so the layer is off by default and only runs
    // when the user switched it on. It runs before the number scanners: a token that already carries a
    // forced type is never claimed by them, so an address can not end up being reported as a phone number.
    // ===================================================================================================
    if (impl_->ip_protection_enabled.load()) {
        // Up to 0.9 of a sign: pieces of one word; up to 2.2: the neighbourhood a space reaches.
        constexpr float kIpTouch = 0.9f;
        constexpr float kIpSpace = 2.2f;
        constexpr int kMaxIpRereads = 64;          // second readings per picture
        constexpr size_t kMaxIpPieces = 8;
        const IpDetectPolicy ip_policy;
        // Rows of this layer. The recognition can cut a printed row into two lines: a sign it
        // saw as two bars ('listen = '), or the rest of a literal behind a piece it could not
        // read ('[2001:db8' / '::1]:443'). Lines whose bands lie over each other by half at
        // least and that share a stretch of the page are one row here, read from left to right;
        // what lies side by side stays two rows.
        std::vector<std::vector<int>> ip_zeilen;
        std::vector<int> ip_zeile_von(n, -1);
        {
            struct Band { int x0 = INT_MAX, y0 = INT_MAX, x1 = INT_MIN, y1 = INT_MIN; };
            std::vector<Band> baender;
            for (int lid : ordered_lids) {
                Band b;
                for (int t : lines[lid]) {
                    b.x0 = std::min(b.x0, tokens[t].x);
                    b.y0 = std::min(b.y0, tokens[t].y);
                    b.x1 = std::max(b.x1, tokens[t].x2());
                    b.y1 = std::max(b.y1, tokens[t].y2());
                }
                size_t ziel = ip_zeilen.size();
                for (size_t r = 0; r < ip_zeilen.size(); ++r) {
                    const Band& a = baender[r];
                    const int ueber = std::min(a.y1, b.y1) - std::max(a.y0, b.y0);
                    const int flach = std::min(a.y1 - a.y0, b.y1 - b.y0);
                    if (flach > 0 && 2 * ueber >= flach && b.x0 < a.x1 && a.x0 < b.x1) {
                        ziel = r;
                        break;
                    }
                }
                if (ziel == ip_zeilen.size()) {
                    ip_zeilen.emplace_back();
                    baender.push_back(b);
                }
                Band& a = baender[ziel];
                a.x0 = std::min(a.x0, b.x0);
                a.y0 = std::min(a.y0, b.y0);
                a.x1 = std::max(a.x1, b.x1);
                a.y1 = std::max(a.y1, b.y1);
                for (int t : lines[lid]) {
                    ip_zeilen[ziel].push_back(t);
                    ip_zeile_von[t] = static_cast<int>(ziel);
                }
            }
            for (std::vector<int>& z : ip_zeilen) {
                std::sort(z.begin(), z.end(), [&](int l, int r) { return tokens[l].x < tokens[r].x; });
            }
        }
        // The word printed right in front of the token on its row: a bare quad behind a word
        // that ends in "version" ('Version 2.3.4.5') is a software version, not an address.
        auto ip_cue = [&](int i) -> std::string {
            const std::vector<int>& row = ip_zeilen[ip_zeile_von[i]];
            const size_t col = static_cast<size_t>(std::find(row.begin(), row.end(), i) - row.begin());
            return col > 0 ? low_words[row[col - 1]] : std::string();
        };
        auto ip_mark = [&](const std::vector<int>& span, const std::string& kind) {
            meta[span[0]].forced_type = "IP_ADDRESS";
            meta[span[0]].reason = (kind == "IPv6") ? "IP-Adresse (IPv6-Literal)" : "IP-Adresse (IPv4-Literal)";
            meta[span[0]].span_tokens = span;
            for (size_t k = 1; k < span.size(); ++k) meta[span[k]].forced_type = "NONE";
        };
        // Every token as printed, without the signs around it: a piece of a literal keeps the dot
        // and the colon ('192.', '2.5:'), which the token cleaner takes away.
        std::vector<std::string> ip_text(n);
        for (size_t i = 0; i < n; ++i) ip_text[i] = IpPiece(tokens[i].text);
        // The width of one sign of a line, from its words of four signs and more; a space is
        // wider than the gap the recognition leaves inside a word.
        auto ip_pitch = [&](const std::vector<int>& row) -> float {
            std::vector<float> breiten;
            for (int t : row) {
                if (IsInkToken(tokens[t])) continue;
                const size_t zeichen = static_cast<size_t>(std::count_if(tokens[t].text.begin(), tokens[t].text.end(),
                    [](char c) { return (c & 0xC0) != 0x80; }));
                if (zeichen >= 4) breiten.push_back((tokens[t].w + 1.0f) / static_cast<float>(zeichen));
            }
            if (breiten.empty()) return 0.85f * static_cast<float>(med_h);
            std::nth_element(breiten.begin(), breiten.begin() + breiten.size() / 2, breiten.end());
            return breiten[breiten.size() / 2];
        };
        // Where the recognition may have cut a literal: behind a dot, a colon, an '@', a bracket
        // or a slash, or in front of a dot, a colon, a closing bracket or a slash.
        auto ip_cut = [](const std::string& vor, const std::string& nach) -> bool {
            const std::string kVor = ".:@[/\\", kNach = ".:]/\\";
            return (!vor.empty() && kVor.find(vor.back()) != std::string::npos) ||
                   (!nach.empty() && kNach.find(nach.front()) != std::string::npos);
        };

        // Second reading. A stretch of a line the first reading could not read - ink it printed no
        // text for (a whole address at 1x), or pieces that start a literal and do not make one -
        // is read again, alone and magnified (segment_reread.cpp). What that reading prints
        // decides; is it no literal either, the first reading stands. It needs the picture - handed
        // over with the tokens, or kept by the recognition for exactly these tokens (IpPicture).
        // A small print comes out differently at every magnification (a slashed zero as 'O' at
        // one step and as '@' at the next), so the stretch goes through a short ladder of them
        // from unmagnified up, and the first step that prints a literal ends it. The step of 0 is
        // no magnification: a large print that the recognition can not read at its size comes
        // back empty or cut there and magnified ('http://:[' without the literal behind it), and
        // whole reduced to the size of a small one - so it is read once more at 13 px, between
        // its own size and the first magnification.
        constexpr float kIpLadder[] = {1.0f, 0.0f, 1.3f, 1.6f, 2.5f};
        constexpr float kIpRereadMaxHeight = 44.0f;   // print of 2x, magnified further, comes back empty
        constexpr float kIpGrossdruck = 24.0f;        // above this a stretch is a large print (a print of 2x)
        constexpr float kIpKleindruck = 13.0f;        // the print size the large one is reduced to
        IpDetectPolicy ip_any;                        // the same grammar without the exclusions
        ip_any.exclude_version_like = ip_any.exclude_version_context = ip_any.exclude_loopback = false;
        int ip_rereads = 0;
        // What the recognition kept is taken here: its pixels live until the end of this
        // classification, and the verdicts stand in for them from here on. A classification without
        // pixels (a refresh of the editor) replays them, so its regions stay the same.
        IpPicture ip_speicher;
        {
            std::lock_guard<std::mutex> ip_lock(impl_->ip_picture_mu);
            if (IpSameTokens(raw_tokens, impl_->ip_picture.tokens)) ip_speicher = std::move(impl_->ip_picture);
        }
        const std::vector<uint8_t>* ip_bild = bgra;
        int ip_breite = img_w, ip_hoehe = img_h;
        if (ip_bild == nullptr && !ip_speicher.bgra.empty()) {
            ip_bild = &ip_speicher.bgra;
            ip_breite = ip_speicher.w;
            ip_hoehe = ip_speicher.h;
        }
        for (const std::vector<int>& row : ip_zeilen) {
            const float pitch = ip_pitch(row);
            for (size_t p = 0; p < row.size() && ip_rereads < kMaxIpRereads; ++p) {
                if (!meta[row[p]].forced_type.empty()) continue;
                size_t e = p;
                while (e + 1 < row.size() && meta[row[e + 1]].forced_type.empty() &&
                       static_cast<float>(tokens[row[e + 1]].x - tokens[row[e]].x2()) <= kIpTouch * pitch) ++e;
                // A candidate is a stretch with unreadable ink (2.5 signs wide at least), with a
                // piece that starts a literal, or with three cuts behind a dot or a colon or in
                // front of one ('192.', '@.', '2', '.5CPreferred'): a literal the recognition cut
                // to pieces. The crop starts at the first piece that starts a literal and at the
                // dotted pieces in front of it, or - with ink in front of them - with the stretch.
                bool ink = false, starts = false;
                int schnitte = 0;
                size_t ab = p;
                for (size_t q = p; q <= e; ++q) {
                    const PS_Token& t = tokens[row[q]];
                    if (IsInkToken(t)) ink = ink || 2.5f * static_cast<float>(t.h) <= t.w;
                    else {
                        if (q > p && ip_cut(ip_text[row[q - 1]], ip_text[row[q]])) ++schnitte;
                        if (!starts && IpPieceStartsLiteral(ip_text[row[q]])) {
                            starts = true;
                            ab = q;
                            while (ab > p && !ip_text[row[ab - 1]].empty() &&
                                   (ip_text[row[ab - 1]].back() == '.' || ip_text[row[ab - 1]].back() == ':')) --ab;
                            if (ink) ab = p;
                        }
                    }
                }
                std::vector<int> abschnitt(row.begin() + ab, row.begin() + e + 1);
                std::vector<std::string> stuecke;
                for (int t : abschnitt) stuecke.push_back(ip_text[t]);
                // A literal that runs over the end of the line is completed by the line-break pass
                // below; reading the last piece of the line again can not reach its rest.
                const bool zeilenende = abschnitt.back() == row.back() && IpPieceStartsLiteral(ip_text[abschnitt.back()]);
                if (abschnitt.size() > 24 || (!ink && !starts && schnitte < 3) ||
                    (!ink && (zeilenende || !IpPiecesKind(stuecke, ip_cue(abschnitt[0]), ip_policy).empty()))) {
                    p = e;
                    continue;
                }
                int links = tokens[abschnitt[0]].x, rechts = tokens[abschnitt[0]].x2();
                int oben = tokens[abschnitt[0]].y, unten = tokens[abschnitt[0]].y2();
                for (int t : abschnitt) {
                    links = std::min(links, tokens[t].x);
                    rechts = std::max(rechts, tokens[t].x2());
                    oben = std::min(oben, tokens[t].y);
                    unten = std::max(unten, tokens[t].y2());
                }
                const int hoehe = unten - oben;
                std::vector<float> ip_skalen;
                for (const float stufe : kIpLadder) {
                    float s = stufe;
                    if (stufe <= 0.0f) {   // the reduced print: from a large print only
                        if (static_cast<float>(hoehe) <= kIpGrossdruck) continue;
                        s = kIpKleindruck / static_cast<float>(hoehe);
                    } else {
                        s = std::min(stufe, kIpRereadMaxHeight / static_cast<float>(hoehe));
                    }
                    if (ip_skalen.empty() || std::fabs(s - ip_skalen.back()) > 0.05f) ip_skalen.push_back(s);
                }
                // What a refresh of the same tokens finds again: position, size and printed
                // text of every token of the stretch.
                std::string ip_schluessel;
                for (int t : abschnitt) {
                    ip_schluessel += std::to_string(tokens[t].x) + " " + std::to_string(tokens[t].y) + " " +
                                     std::to_string(tokens[t].w) + " " + std::to_string(tokens[t].h) + " " +
                                     tokens[t].text + "\x1f";
                }
                // The verdict of one reading: the kind of the literal (the longest run of the
                // reading that is one), "-" for a complete shape that only the exclusions keep
                // from being an address (the loopback of a local log, a version behind its word -
                // no step will change that), and "" for no complete shape (the next step).
                auto ip_urteil = [&](const std::vector<std::string>& worte) -> std::string {
                    size_t von = 0, bis = 0;
                    std::string art, form;
                    for (size_t x = 0; x < worte.size(); ++x) {
                        for (size_t y = worte.size(); y > x && y - x > bis - von; --y) {
                            const std::vector<std::string> lauf(worte.begin() + x, worte.begin() + y);
                            // The word in front of the run as the token cleaner leaves it: a label
                            // keeps its colon in a piece ('Version:').
                            const std::string cue = x > 0 ? ToLower(CleanWord(worte[x - 1])) : ip_cue(abschnitt[0]);
                            const std::string kind = IpPiecesKind(lauf, cue, ip_policy);
                            if (!kind.empty()) { von = x; bis = y; art = kind; break; }
                            if (form.empty()) form = IpPiecesKind(lauf, cue, ip_any);
                        }
                    }
                    if (!art.empty()) return art;
                    return form.empty() ? "" : "-";
                };
                std::string ip_art;
                const auto ip_alt = ip_speicher.verdicts.find(ip_schluessel);
                if (ip_alt != ip_speicher.verdicts.end()) ip_art = ip_alt->second;
                for (size_t versuch = 0; ip_bild != nullptr && ip_alt == ip_speicher.verdicts.end() &&
                                         versuch < ip_skalen.size() && ip_rereads < kMaxIpRereads; ++versuch) {
                    const float scale = ip_skalen[versuch];
                    ++ip_rereads;
                    std::vector<uint8_t> ausschnitt;
                    int bw = 0, bh = 0;
                    if (!privateshot::reread::BuildIsolatedCrop(*ip_bild, ip_breite, ip_hoehe, links, rechts, oben,
                                                                hoehe, scale, ausschnitt, bw, bh)) break;
                    std::vector<PS_Token> gelesen;
                    {
                        const CropReading im_ausschnitt;
                        gelesen = ExtractTokensFromBGRA(ausschnitt, bw, bh);
                    }
                    std::sort(gelesen.begin(), gelesen.end(), [](const PS_Token& a, const PS_Token& b) { return a.x < b.x; });
                    stuecke.clear();
                    bool unlesbar = gelesen.empty();
                    for (const PS_Token& t : gelesen) {
                        unlesbar = unlesbar || IsInkToken(t);
                        stuecke.push_back(IpPiece(t.text));
                    }
                    if (unlesbar) continue;
                    ip_art = ip_urteil(stuecke);
                    if (!ip_art.empty()) break;
                }
                if (!ip_art.empty() && ip_art != "-") {
                    ip_speicher.verdicts[ip_schluessel] = ip_art;
                    ip_mark(abschnitt, ip_art);
                }
                p = e;
            }
        }

        // Pieces of one literal on one line ('192.', 'O.', '2.5' -> 192.0.2.5). A piece continues
        // the one in front of it where a literal can be cut, without a space in between; over a
        // space only behind a piece that already starts a literal, so the items of a numbered list
        // ('10. 20. 30. 40') are not read as one number. The longest run that is a literal wins.
        for (const std::vector<int>& row : ip_zeilen) {
            const float pitch = ip_pitch(row);
            for (size_t p = 0; p < row.size(); ++p) {
                if (!meta[row[p]].forced_type.empty() || IsInkToken(tokens[row[p]])) continue;
                std::vector<std::string> lauf(1, ip_text[row[p]]);
                size_t best = p;
                std::string art;
                for (size_t q = p + 1; q < row.size() && q <= p + kMaxIpPieces; ++q) {
                    const PS_Token& t = tokens[row[q]];
                    if (!meta[row[q]].forced_type.empty() || IsInkToken(t) || ip_text[row[q]].empty()) break;
                    const float gap = static_cast<float>(t.x - tokens[row[q - 1]].x2());
                    if (gap > kIpSpace * pitch || !ip_cut(lauf.back(), ip_text[row[q]])) break;
                    if (gap > kIpTouch * pitch && !IpPieceStartsLiteral(lauf.back())) break;
                    lauf.push_back(ip_text[row[q]]);
                    const std::string kind = IpPiecesKind(lauf, ip_cue(row[p]), ip_policy);
                    if (!kind.empty()) { best = q; art = kind; }
                }
                if (best > p) ip_mark(std::vector<int>(row.begin() + p, row.begin() + best + 1), art);
            }
        }

        // A literal printed over the end of the line ('... admin@198.51.100.' / '7 -i ...',
        // '[2001:db8::1]:' / '443'): the last piece of a line that starts a literal is continued
        // with the first piece of the next line, when that line starts below the start of this one.
        // It runs before the single tokens: a piece that is a literal on its own ('[2001:db8::1]:')
        // must not be claimed without its rest.
        // The rest has to be a rest: where the literal can be cut between the two pieces, and
        // where the last piece is no literal yet. A URL at the end of a line is one
        // ('https://192.0.2.5/admin'), and the first word of the next line - the prompt of a
        // terminal, the label of a table - is no part of its host.
        for (size_t li = 0; li + 1 < ip_zeilen.size(); ++li) {
            const std::vector<int>& vor = ip_zeilen[li];
            const std::vector<int>& nach = ip_zeilen[li + 1];
            if (vor.empty() || nach.empty()) continue;
            const int a = vor.back(), b = nach.front();
            if (!meta[a].forced_type.empty() || !meta[b].forced_type.empty() || IsInkToken(tokens[b])) continue;
            if (!IpPieceStartsLiteral(ip_text[a])) continue;
            if (!ip_cut(ip_text[a], ip_text[b]) || !IpPiecesKind({ip_text[a]}, ip_cue(a), ip_policy).empty()) continue;
            const float h = static_cast<float>(tokens[a].h);
            const float dy = static_cast<float>(tokens[b].y - tokens[a].y2());
            if (dy < -0.5f * h || dy > 1.2f * h) continue;
            if (static_cast<float>(tokens[b].x - tokens[vor.front()].x) > kIpSpace * ip_pitch(vor)) continue;
            const std::string kind = IpPiecesKind({ip_text[a], ip_text[b]}, ip_cue(a), ip_policy);
            if (!kind.empty()) ip_mark({a, b}, kind);
        }

        // One token, as before the pieces were read.
        for (size_t i = 0; i < n; ++i) {
            if (!meta[i].forced_type.empty()) continue;
            const std::string kind = IpTokenKind(clean_words[i], tokens[i].text, ip_cue(static_cast<int>(i)), ip_policy);
            if (kind.empty()) continue;
            meta[i].forced_type = "IP_ADDRESS";
            meta[i].reason = (kind == "IPv6") ? "IP-Adresse (IPv6-Literal)" : "IP-Adresse (IPv4-Literal)";
        }

        // The pixels are not needed any more: what stays is the verdict per stretch, for the next
        // classification of the same tokens. It goes back only into a slot that is still free - a
        // recognition of another picture meanwhile has filled it with its own.
        if (!ip_speicher.tokens.empty()) {
            ip_speicher.bgra.clear();
            ip_speicher.bgra.shrink_to_fit();
            std::lock_guard<std::mutex> ip_lock(impl_->ip_picture_mu);
            if (impl_->ip_picture.tokens.empty()) impl_->ip_picture = std::move(ip_speicher);
        }
    }

    // ===================================================================================================
    // Phone scanner (line / cell level). A number is one run of adjacent digit-group and separator tokens
    // ('+49 (0) 711 / 12 34 56 - 0'), bounded by the text line, the block and the table cell. Table columns
    // and stacked lists are used as evidence (header 'Telefon', majority of cells are phones), never as a
    // blanket veto. Dates, times, amounts and ID-labelled values are rejected explicitly.
    // ===================================================================================================
    std::vector<int> phone_span_of(n, -1);
    std::vector<char> phone_rev_tok(n, 0);
    std::vector<std::vector<int>> phone_spans;
    std::vector<std::vector<int>> phone_review_spans;
    std::vector<std::vector<int>> shape_spans;
    {
        std::vector<std::string> pn(n);
        std::vector<int> pk(n, PK_OTHER), pdig(n, 0);

        for (size_t i = 0; i < n; ++i) {
            if (IsInkToken(tokens[i]) || !meta[i].forced_type.empty() || tok_is_header[i]) continue;
            pk[i] = PhoneishToken(tokens[i].text, pn[i], pdig[i]);
        }

        auto strict_head = [&](int i) -> bool {
            const std::string& s = pn[i];
            size_t k = (!s.empty() && s[0] == '(') ? 1 : 0;
            if (k < s.size() && s[k] == '+') return k + 1 < s.size() && std::isdigit(static_cast<unsigned char>(s[k + 1]));
            if (s.size() >= k + 2 && s[k] == '0') {
                unsigned char d1 = static_cast<unsigned char>(s[k + 1]);
                if (std::isdigit(d1) && d1 != '0') return pdig[i] >= 3;                       // 0711, 030, (0171)
                if (d1 == '0' && s.size() >= k + 4 && std::isdigit(static_cast<unsigned char>(s[k + 2])) && s[k + 2] != '0') return pdig[i] >= 4; // 0049...
            }
            return false;
        };
        auto has_plus = [&](int i) { return !pn[i].empty() && (pn[i][0] == '+' || (pn[i].size() > 1 && pn[i][0] == '(' && pn[i][1] == '+')); };

        auto label_state = [&](int i) -> int { return NumberLabelState(low_words[i], tokens[i].text); };

        // Column header verdict per (table, column): header tokens sit on the nearest header line above the table body
        std::map<std::pair<int, int>, int> col_label;
        if (!tables.empty()) {
            std::vector<int> t_min_y(tables.size(), INT_MAX);
            for (size_t i = 0; i < n; ++i) if (tok_table[i] >= 0) t_min_y[tok_table[i]] = std::min(t_min_y[tok_table[i]], tokens[i].y);
            for (size_t i = 0; i < n; ++i) {
                if (!tok_is_header[i]) continue;
                int best_t = -1, best_d = INT_MAX;
                for (size_t t = 0; t < tables.size(); ++t) {
                    if (t_min_y[t] == INT_MAX) continue;
                    int d = t_min_y[t] - tokens[i].y;
                    if (d > 0 && d < best_d) { best_d = d; best_t = static_cast<int>(t); }
                }
                if (best_t < 0) continue;
                const auto& cols = tables[best_t].cols;
                int tol = std::max(6, tokens[i].h);
                int c = -1;
                for (size_t k = 0; k < cols.size(); ++k) if (tokens[i].x >= cols[k].x_left - tol) c = static_cast<int>(k);
                if (c < 0) continue;
                int st = label_state(static_cast<int>(i));
                int& slot = col_label[{ best_t, c }];
                if (st == 1 || (st == -1 && slot == 0)) slot = st;
            }
        }

        struct PRun { std::vector<int> toks; int lid; size_t pos0; };
        std::vector<PRun> runs;
        for (int lid : ordered_lids) {
            const auto& idxs = lines[lid];
            PRun cur; cur.lid = lid; cur.pos0 = 0;
            auto flush = [&]() {
                while (!cur.toks.empty() && pk[cur.toks.back()] == PK_SEP) cur.toks.pop_back();
                size_t lead = 0;
                while (lead < cur.toks.size() && pk[cur.toks[lead]] == PK_SEP) ++lead;
                if (lead > 0) { cur.toks.erase(cur.toks.begin(), cur.toks.begin() + lead); cur.pos0 += lead; }
                if (!cur.toks.empty()) runs.push_back(cur);
                cur.toks.clear();
            };
            for (size_t pos = 0; pos < idxs.size(); ++pos) {
                int i = idxs[pos];
                if (pk[i] == PK_OTHER) { flush(); continue; }
                if (!cur.toks.empty()) {
                    int p = cur.toks.back();
                    int max_adj = std::max(30, static_cast<int>(std::round(tokens[p].h * 2.4f)));
                    if (tokens[i].block_id != tokens[p].block_id || tokens[i].x - tokens[p].x2() > max_adj ||
                        tok_table[i] != tok_table[p] || tok_col[i] != tok_col[p] || tok_row[i] != tok_row[p]) flush();
                }
                if (cur.toks.empty()) cur.pos0 = pos;
                cur.toks.push_back(i);
            }
            flush();
        }

        static const std::unordered_set<std::string> unit_words = {
            "eur", "euro", "\xE2\x82\xAC", "usd", "chf", "gbp", "stk", "st", "kg", "g", "mm", "cm", "km", "%", "ms", "mb", "gb", "kb", "uhr", "h" };

        auto process = [&](const PRun& run, bool relaxed) -> bool {
            const auto& idxs = lines[run.lid];
            const int first = run.toks[0];
            for (int t : run.toks) if (phone_span_of[t] >= 0 || phone_rev_tok[t]) return false;
            const int h = std::max(1, tokens[first].h);
            const int max_adj = std::max(30, static_cast<int>(std::round(h * 2.4f)));
            // A digit-bearing word glued to the left ('DE89 3704 ...', 'K-20431 0815') makes this the tail of a code
            if (run.pos0 > 0) {
                int lft = idxs[run.pos0 - 1];
                if (tokens[lft].block_id == tokens[first].block_id && tokens[first].x - tokens[lft].x2() <= max_adj && !IsInkToken(tokens[lft])) {
                    // Runs are maximal, so a digit group glued to the left can only have been cut off by a table cell
                    // border: this is the tail of a longer sequence (an IBAN under a phone column), not a cell value.
                    if (pk[lft] == PK_DIGIT) return false;
                    if (pk[lft] == PK_OTHER) for (unsigned char c : tokens[lft].text) if (std::isdigit(c)) return false;
                }
            }
            for (size_t nx_pos = run.pos0 + run.toks.size(); nx_pos < idxs.size(); ++nx_pos) {
                int rgt = idxs[nx_pos];
                const int last = run.toks.back();
                if (tokens[rgt].block_id != tokens[last].block_id || tokens[rgt].x - tokens[last].x2() > 2 * max_adj) break;
                if (pk[rgt] == PK_SEP) continue;      // a separator that was trimmed off the run
                if (pk[rgt] == PK_DIGIT) return false; // same on the right side
                break;
            }
            // Context label: nearest decisive word to the left on the line (same cell inside tables), then the column header
            int label = 0, seen = 0;
            for (size_t p = run.pos0; p-- > 0 && seen < 2;) {
                int o = idxs[p];
                if (tokens[first].x - tokens[o].x2() > 14 * h) break;
                if (tok_table[first] >= 0 && (tok_table[o] != tok_table[first] || tok_col[o] != tok_col[first] || tok_row[o] != tok_row[first])) break;
                if (IsInkToken(tokens[o]) || CountUtf8Letters(clean_words[o]) < 2) continue;
                ++seen;
                label = label_state(o);
                if (label != 0) break;
            }
            const int line_label = label;
            if (label == 0 && tok_table[first] >= 0) {
                auto it = col_label.find({ tok_table[first], tok_col[first] });
                if (it != col_label.end()) label = it->second;
            }
            if (label < 0) return false;
            const bool rel = relaxed || label > 0;
            if (tok_kind[first] == COL_ID && label <= 0 && !has_plus(first)) return false;
            if (!rel && !strict_head(first)) return false;

            // Split 'number number' on one line: a new strict head starts a second number only if both halves are complete
            std::vector<std::pair<size_t, size_t>> segs;
            size_t seg0 = 0;
            int total = 0;
            for (size_t q = 0; q < run.toks.size(); ++q) {
                int t = run.toks[q];
                if (q > seg0 && pk[t] == PK_DIGIT && strict_head(t) && total >= 7) {
                    int tail = 0;
                    for (size_t r = q; r < run.toks.size(); ++r) tail += pdig[run.toks[r]];
                    if (tail >= 7) { segs.push_back({ seg0, q }); seg0 = q; total = 0; }
                }
                total += pdig[t];
            }
            segs.push_back({ seg0, run.toks.size() });

            bool any = false;
            for (auto sg : segs) {
                size_t a = sg.first, b = sg.second;
                while (b > a && pk[run.toks[b - 1]] == PK_SEP) --b;
                if (b <= a) continue;
                int d = 0;
                for (size_t q = a; q < b; ++q) d += pdig[run.toks[q]];
                // '0815 12 Stk', '0711 50 EUR': a unit right behind the digits makes it a quantity
                size_t end_pos = run.pos0 + b;
                if (end_pos < idxs.size()) {
                    int nx = idxs[end_pos];
                    if (tokens[nx].block_id == tokens[run.toks[b - 1]].block_id && tokens[nx].x - tokens[run.toks[b - 1]].x2() <= max_adj &&
                        unit_words.count(low_words[nx])) continue;
                }
                if (!relaxed && line_label > 0 && d >= 3 && d <= 5) {
                    phone_review_spans.emplace_back(run.toks.begin() + a, run.toks.begin() + b);
                    for (size_t q = a; q < b; ++q) phone_rev_tok[run.toks[q]] = 1;
                    any = true;
                    continue;
                }
                int head = run.toks[a];
                bool plus = has_plus(head);
                bool has_sep = (b - a) > 1 || pn[head].find_first_of(" -/().") != std::string::npos;
                int min_d = rel ? 6 : (plus ? 8 : 7);
                if (!has_sep && !plus && !rel) {
                    if (tok_table[head] >= 0) continue; // bare digit run in a table needs column evidence
                    min_d = 9;
                }
                if (d < min_d || d > 15) continue;
                // Do not claim 4x4 card groups or Luhn-valid non-0-prefixed 13..15 digit card numbers as phone numbers
                {
                    std::string all_digs;
                    std::vector<int> grp_lens;
                    for (size_t q = a; q < b; ++q) {
                        if (pk[run.toks[q]] != PK_DIGIT) continue;
                        int gl = 0;
                        for (unsigned char c : pn[run.toks[q]]) {
                            if (std::isdigit(c)) { all_digs.push_back(static_cast<char>(c)); ++gl; }
                        }
                        if (gl > 0) grp_lens.push_back(gl);
                    }
                    bool is_4x4 = (grp_lens.size() == 4 && grp_lens[0] == 4 && grp_lens[1] == 4 && grp_lens[2] == 4 && grp_lens[3] == 4);
                    bool is_card_luhn = (all_digs.size() >= 13 && all_digs.size() <= 15 && all_digs[0] != '0' &&
                                         !Ean13Ok(all_digs) && LuhnOk(all_digs) && line_label <= 0);
                    if (is_4x4 || is_card_luhn) continue;
                }
                // A date the recogniser split into two tokens ('03.1' + '1.2026') is not a
                // phone number. Mirror of the reference rule (pii_patterns.is_phone_number,
                // which excludes date-like shapes before the phone grammar runs).
                {
                    std::string joined;
                    for (size_t q = a; q < b; ++q) joined += pn[run.toks[q]];
                    static const std::regex re_datumsform(
                        R"(^(?:\d{1,2}[./\-]\d{1,2}[./\-](?:\d{2}|\d{4})|\d{4}[./\-]\d{1,2}[./\-]\d{1,2})$)");
                    if (std::regex_match(joined, re_datumsform)) continue;
                }
                int sid = static_cast<int>(phone_spans.size());
                phone_spans.emplace_back(run.toks.begin() + a, run.toks.begin() + b);
                for (size_t q = a; q < b; ++q) phone_span_of[run.toks[q]] = sid;
                any = true;
            }
            return any;
        };

        std::vector<char> run_done(runs.size(), 0);
        for (size_t r = 0; r < runs.size(); ++r) run_done[r] = process(runs[r], false) ? 1 : 0;

        // Vertical coherence 1: a table column whose cells are mostly phones is a phone column
        if (!tables.empty()) {
            std::map<std::pair<int, int>, std::set<int>> rows_all, rows_ph;
            for (size_t i = 0; i < n; ++i) {
                if (tok_table[i] < 0 || tok_is_header[i] || IsInkToken(tokens[i])) continue;
                rows_all[{ tok_table[i], tok_col[i] }].insert(tok_row[i]);
                if (phone_span_of[i] >= 0) rows_ph[{ tok_table[i], tok_col[i] }].insert(tok_row[i]);
            }
            for (size_t r = 0; r < runs.size(); ++r) {
                if (run_done[r]) continue;
                int f = runs[r].toks[0];
                if (tok_table[f] < 0) continue;
                std::pair<int, int> key{ tok_table[f], tok_col[f] };
                size_t np = rows_ph.count(key) ? rows_ph[key].size() : 0;
                if (np >= 2 && np * 2 >= rows_all[key].size()) run_done[r] = process(runs[r], true) ? 1 : 0;
            }
        }
        // Vertical coherence 2: a free-standing stack of left- or right-aligned numbers ('+49 ...' / '0711 ...' / '711 ...')
        {
            std::vector<std::pair<int, int>> heads;
            for (const auto& sp : phone_spans) {
                if (!sp.empty() && tok_table[sp.front()] < 0) heads.push_back({ sp.front(), sp.back() });
            }
            for (int pass_s = 0; pass_s < 3 && !heads.empty(); ++pass_s) {
                bool progress = false;
                for (size_t step = 0; step < runs.size(); ++step) {
                    size_t r = (pass_s % 2 == 0) ? step : (runs.size() - 1 - step);
                    if (run_done[r] || runs[r].toks.empty()) continue;
                    int f = runs[r].toks.front();
                    int l = runs[r].toks.back();
                    if (tok_table[f] >= 0) continue;
                    int hh = std::max(1, tokens[f].h);
                    int x_tol = std::max(12, hh * 2);
                    int aligned_wide = 0, aligned_adj = 0;
                    for (const auto& hd : heads) {
                        bool left_al = std::abs(tokens[hd.first].x - tokens[f].x) <= x_tol;
                        bool right_al = std::abs(tokens[hd.second].x2() - tokens[l].x2()) <= x_tol;
                        if (!left_al && !right_al) continue;
                        int dy = std::abs(tokens[hd.first].y - tokens[f].y);
                        if (dy <= 8 * hh) ++aligned_wide;
                        if (dy <= 4 * hh) ++aligned_adj;
                    }
                    int non_run_words = 0;
                    std::unordered_set<int> run_set(runs[r].toks.begin(), runs[r].toks.end());
                    for (int t : lines[runs[r].lid]) {
                        if (!run_set.count(t) && CountUtf8Letters(clean_words[t]) >= 2) ++non_run_words;
                    }
                    bool multi_grp = (runs[r].toks.size() >= 2) || (pn[f].find_first_of(" -/().") != std::string::npos);
                    if (aligned_wide >= 2 || (aligned_adj >= 1 && multi_grp && non_run_words <= 1)) {
                        if (process(runs[r], true)) {
                            run_done[r] = 1;
                            heads.push_back({ f, l });
                            progress = true;
                        }
                    }
                }
                if (!progress) break;
            }
        }
        // Learned number shapes (user marked such a run once): phone if it passes the relaxed phone rules,
        // otherwise a learned custom number. Matches on the anonymized shape only, never on stored digits.
        std::unordered_set<std::string> shapes;
        for (const auto& rx_s : impl_->custom_structural_regexes) if (rx_s.rfind(kShapeRulePrefix, 0) == 0) shapes.insert(rx_s);
        if (!shapes.empty()) {
            for (size_t r = 0; r < runs.size(); ++r) {
                if (run_done[r]) continue;
                bool taken = false;
                std::vector<std::string> norms;
                for (int t : runs[r].toks) { norms.push_back(pn[t]); if (phone_span_of[t] >= 0 || phone_rev_tok[t]) taken = true; }
                if (taken || !shapes.count(NumberShapeOfRun(norms))) continue;
                if (process(runs[r], true)) { run_done[r] = 1; continue; }
                shape_spans.push_back(runs[r].toks);
                run_done[r] = 1;
            }
        }
    }

    static const std::regex re_email(R"(^[A-Za-z0-9._%+\-']+@[A-Za-z0-9.\-]+\.[A-Za-z]{2,}$)");
    static const std::regex re_ssn(R"(^(?:\d{3}-\d{2}-\d{4}|TIN-\d{6,9}|\d{2}-\d{7}|\d{2,3}/\d{3}/\d{4,5})$)");
    static const std::regex re_iban(R"(^[A-Z]{2}\d{2}[A-Z0-9]{10,28}$)");
    static const std::regex re_iban_head(R"(^[A-Z]{2}\d{2}[A-Z0-9]{0,4}$)");
    static const std::regex re_dob(R"(^(?:\d{2}[/\-.]\d{2}[/\-.]\d{4}|\d{4}[/\-.]\d{2}[/\-.]\d{2})$)");
    static const std::regex re_secret(R"(^(?:sk-[A-Za-z0-9_\-]{12,}|ghp_[A-Za-z0-9]{12,}|AKIA[0-9A-Za-z]{12,}|xox[bpas]-[A-Za-z0-9\-]{10,}))");
    static const std::regex re_plz(R"(^\d{5}$)");
    static const std::regex re_houseno(R"(^\d{1,4}[a-zA-Z]?(?:[-/]\d{1,3}[a-zA-Z]?)?$)");

    auto norm_iban_chunk = [](const std::string& raw, bool& ok_alnum) {
        std::string out;
        ok_alnum = !raw.empty();
        for (size_t k = 0; k < raw.size(); ++k) {
            unsigned char c = static_cast<unsigned char>(raw[k]);
            if (c == 0xC3 && k + 1 < raw.size()) {
                unsigned char c2 = static_cast<unsigned char>(raw[k + 1]);
                if (c2 == 0xB8 || c2 == 0x98) { // UTF-8 ø / Ø from small-font OCR zero
                    out.push_back('0');
                    ++k;
                    continue;
                }
            }
            if (c == 0xEF && k + 2 < raw.size() &&
                static_cast<unsigned char>(raw[k + 1]) == 0xBF &&
                static_cast<unsigned char>(raw[k + 2]) == 0xBD) { // UTF-8 U+FFFD (unreadable glyph, e.g. monospace slashed zero)
                out.push_back('0');
                k += 2;
                continue;
            }
            if (!std::isalnum(c)) { ok_alnum = false; break; }
            if (c >= 'a' && c <= 'z') c = static_cast<unsigned char>(c - 32);
            out.push_back(static_cast<char>(c));
        }
        return out;
    };

    for (size_t i = 0; i < n; ++i) {
        float* tf = &tok_feats[i * 24];
        const std::string& raw = tokens[i].text;
        const std::string& cw = clean_words[i];
        const std::string& lw = low_words[i];
        int digits = 0, alphas = 0;
        for (unsigned char c : raw) {
            if (std::isdigit(c)) ++digits;
            if (std::isalpha(c)) ++alphas;
        }
        bool is_dual = AmbiguousDictionaryWords().count(lw) > 0;
        tf[0] = IsTitleCase(cw) ? 1.0f : 0.0f;
        tf[1] = (cw.size() >= 2 && IsAllUpperNameLetters(cw)) ? 1.0f : 0.0f;
        // Initial requires an explicit period ('J.', 'J.-P.'); a bare 1-letter OCR table border/pipe ('I', 'l') is never an initial
        tf[2] = IsInitialToken(raw) ? 1.0f : 0.0f;
        // Purely structural role priors (populated definitively in Pass B without name lists)
        tf[3] = (isolated_form_first.count(static_cast<int>(i)) || paired_form_first.count(static_cast<int>(i))) ? 0.92f : 0.0f;
        tf[4] = paired_form_last.count(static_cast<int>(i)) ? 0.92f : 0.0f;
        tf[5] = is_dual ? 1.0f : 0.0f;
        tf[6] = Honorifics().count(lw) ? 1.0f : 0.0f;
        tf[7] = GreetingOrRole().count(lw) ? 1.0f : 0.0f;
        static const std::regex re_compact_date(R"(^(?:0[1-9]|[12]\d|3[01])\.?(?:0[1-9]|1[0-2])\.?(?:19\d\d|20\d\d)$)");
        bool is_compact_dob = std::regex_match(cw, re_compact_date);
        bool is_trunc_tok = (raw.find("...") != std::string::npos || raw.find("..") != std::string::npos || raw.find("\xE2\x80\xA6") != std::string::npos);
        size_t at_p = cw.find('@');
        bool is_trunc_email = is_trunc_tok && at_p != std::string::npos && at_p >= 2 && at_p + 2 < cw.size();
        std::string handle_sub = (!lw.empty() && lw[0] == '@') ? lw.substr(1) : lw;
        tf[8] = (!raw.empty() && raw[0] == '@' && cw.find('.') == std::string::npos && !UIStopwords().count(handle_sub)) ? 1.0f : 0.0f;
        tf[9] = (std::regex_match(cw, re_email) || is_trunc_email || (!raw.empty() && raw[0] == '@' && cw.find('.') != std::string::npos)) ? 1.0f : 0.0f;
        {
            // Single-token phone as decided by the line-level phone scanner above (multi-token numbers are forced spans)
            bool ph = phone_span_of[i] >= 0 && phone_spans[phone_span_of[i]].size() == 1;
            tf[10] = ph ? 1.0f : 0.0f;
        }
        tf[11] = std::regex_match(cw, re_ssn) ? 1.0f : 0.0f;
        tf[12] = (digits >= 13 && digits <= 19 && !Ean13Ok(cw)) ? 1.0f : 0.0f;
        {
            bool iban_ok = false;
            std::string cw_up = norm_iban_chunk(cw, iban_ok);
            int iban_digs = 0;
            if (iban_ok) {
                for (char ch : cw_up) {
                    if (std::isdigit(static_cast<unsigned char>(ch))) ++iban_digs;
                }
            }
            tf[13] = (iban_ok && iban_digs >= 6 && std::regex_match(cw_up, re_iban)) ? 1.0f : 0.0f;
        }
        tf[14] = (StreetSuffixes().count(lw) && !Honorifics().count(lw)) ? 1.0f : 0.0f;
        tf[15] = (std::regex_match(cw, re_dob) || is_compact_dob) ? 1.0f : 0.0f;
        tf[16] = std::regex_match(cw, re_secret) ? 1.0f : 0.0f;
        tf[17] = std::max(0.0f, std::min(1.0f, tokens[i].confidence));
        tf[18] = (raw.find("...") != std::string::npos || raw.find("..") != std::string::npos || raw.find("\xE2\x80\xA6") != std::string::npos) ? 1.0f : 0.0f;
        tf[19] = std::min<float>(static_cast<float>(raw.size()), 32.0f) / 32.0f;
        tf[20] = static_cast<float>(digits) / std::max<size_t>(raw.size(), 1);
        tf[21] = static_cast<float>(alphas) / std::max<size_t>(raw.size(), 1);
        tf[22] = EndsWithUtf8CommaOrLowQuote(raw) ? 1.0f : 0.0f;
        tf[23] = UIStopwords().count(lw) ? 1.0f : 0.0f;
    }

    // Track tokens already assigned to a multi-token span so smaller pairwise passes don't split them
    std::unordered_set<int> span_assigned;
    for (const auto& sp : phone_spans) {
        meta[sp[0]].forced_type = "PHONE_NUMBER";
        meta[sp[0]].span_tokens = sp;
        meta[sp[0]].reason = sp.size() > 1 ? "Mehrteilige Telefonnummer" : "Telefonnummer";
        for (size_t k = 1; k < sp.size(); ++k) meta[sp[k]].forced_type = "NONE";
        for (int sid : sp) span_assigned.insert(sid);
    }
    for (const auto& sp : phone_review_spans) {
        meta[sp[0]].forced_type = "PHONE_NUMBER";
        meta[sp[0]].forced_action = "REVIEW";
        meta[sp[0]].span_tokens = sp;
        meta[sp[0]].reason = "Kurze Durchwahl nach Telefon-Label (bitte pr\u00FCfen)";
        for (size_t k = 1; k < sp.size(); ++k) meta[sp[k]].forced_type = "NONE";
        for (int sid : sp) span_assigned.insert(sid);
    }
    for (const auto& sp : shape_spans) {
        meta[sp[0]].forced_type = "CUSTOM_PATTERN_REGEX";
        meta[sp[0]].span_tokens = sp;
        meta[sp[0]].reason = "Gelernte Ziffernfolge (Formregel)";
        for (size_t k = 1; k < sp.size(); ++k) meta[sp[k]].forced_type = "NONE";
        for (int sid : sp) span_assigned.insert(sid);
    }

    // ===================================================================================================
    // STAGE 2a: Contrastive DistilBERT NER {p_per, p_org, p_loc} on cell-separated, noise-stripped rows
    // ===================================================================================================
    std::vector<Impl::NerScore> ner;
    std::vector<char> ner_skip(n, 0);
    {
        std::vector<int> seg_key(n, 0);
        for (size_t i = 0; i < n; ++i) {
            seg_key[i] = (tok_table[i] >= 0) ? (1000000 + tok_table[i] * 1000 + tok_col[i]) : tokens[i].block_id;
            const float* tf = &tok_feats[i * 24];
            bool has_digit = false;
            for (unsigned char c : tokens[i].text) if (std::isdigit(c)) { has_digit = true; break; }
            if (IsInkToken(tokens[i]) || tf[9] > 0.5f || tf[10] > 0.5f || tf[13] > 0.5f || tf[15] > 0.5f ||
                tok_kind[i] == COL_ID || tok_kind[i] == COL_ATOMIC || tok_is_header[i] ||
                tokens[i].text.find('@') != std::string::npos ||
                (has_digit && (CountUtf8Letters(clean_words[i]) < 2 || tokens[i].text.find('-') != std::string::npos))) {
                ner_skip[i] = 1;
            }
        }
        if (res_info_.ner_mbert_loaded && impl_->ner_sess && !impl_->ner_vocab.empty()) {
            ner = impl_->ComputeDistilBertScores(tokens, ordered_lids, lines, seg_key, ner_skip);
        }
    }
    const bool ner_ok = ner.size() == n;
    // 'Danke Yusuf! Und danke': an exclamation or question mark closes the name (a period may belong to an initial)
    auto closes_sentence = [&](int i) {
        return !tokens[i].text.empty() && (tokens[i].text.back() == '!' || tokens[i].text.back() == '?');
    };
    auto per_of = [&](int i) -> float { return (ner_ok && !ner_skip[i]) ? ner[i].per : 0.0f; };
    auto orgloc_of = [&](int i) -> float { return (ner_ok && !ner_skip[i]) ? std::max(ner[i].org, ner[i].loc) : 0.0f; };
    auto per_margin = [&](int i) -> float { return per_of(i) - orgloc_of(i); };
    auto is_all_digits = [&](int i) {
        const std::string& c = clean_words[i];
        if (c.empty()) return false;
        for (unsigned char ch : c) if (!std::isdigit(ch)) return false;
        return true;
    };
    auto is_plain_lowercase_word = [&](int i) {
        std::wstring w = Utf8ToWide(clean_words[i]);
        if (w.empty()) return false;
        std::vector<WORD> ct(w.size(), 0);
        if (!GetStringTypeW(CT_CTYPE1, w.data(), static_cast<int>(w.size()), ct.data())) return false;
        for (WORD c : ct) if ((c & C1_LOWER) == 0) return false;
        return true;
    };

    // Closed-class veto for a candidate person span: legal form/'&' company syntax, placeholder, pure digits,
    // organisational-function majority, or NER ORG/LOC clearly dominating PER. No test-specific head nouns.
    // mode 0 = typed person column (structural prior is strong: only an overwhelming ORG verdict vetoes; LOC never does,
    //          since many given names are also place names), mode 1 = title chain / label trigger, mode 2 = weak context.
    auto span_veto = [&](const std::vector<int>& toks, std::string& why, int mode) -> bool {
        std::string joined, joined_raw;
        bool has_ink = false, has_text = false;
        int content = 0, stop = 0, ner_n = 0;
        float per_sum = 0.0f, ol_sum = 0.0f, org_sum = 0.0f;
        for (int i : toks) {
            if (!joined.empty()) joined += ' ';
            joined += low_words[i];
            if (!joined_raw.empty()) joined_raw += ' ';
            joined_raw += NormalizeUtf8German(tokens[i].text);
            if (IsInkToken(tokens[i])) { has_ink = true; continue; }
            has_text = true;
            if (IsLegalFormToken(tokens[i].text, low_words[i])) { why = "Rechtsform/Firmensyntax"; return true; }
            if (is_all_digits(static_cast<int>(i))) { why = "Ziffern in Namensfeld"; return true; }
            if (clean_words[i].empty() || IsTitleChainWord(low_words[i]) || IsNameParticle(low_words[i])) continue;
            ++content;
            if (UIStopwords().count(low_words[i])) ++stop;
            if (ner_ok && !ner_skip[i]) { per_sum += ner[i].per; ol_sum += std::max(ner[i].org, ner[i].loc); org_sum += ner[i].org; ++ner_n; }
        }
        if (IsPlaceholderText(joined) || IsPlaceholderText(joined_raw)) { why = "Platzhalter (keine Angabe)"; return true; }
        if (content > 0 && stop * 2 > content) { why = "Organisations-/Funktionsbegriff"; return true; }
        if (ner_n > 0) {
            float p = per_sum / ner_n, o = ol_sum / ner_n, og = org_sum / ner_n;
            // When OCR text is mixed with an unreadable ink suffix ('Hotel Seeblick [ink]', 'Maschinenbau Kern [ink]'),
            // the trailing word (frequently a legal suffix in small font) was unreadable -> allow a moderately strong ORG veto
            bool v = (mode == 0) ? (content >= 2 && ((has_ink && has_text) ? (og >= 0.45f && og > p) : (og >= 0.85f && p < 0.1f)))
                                 : (mode == 1) ? (o >= 0.75f && p < 0.15f) : (o >= 0.5f && o > p + 0.2f);
            if (v) { why = "KI-Kontrast: Organisation/Ort statt Person"; return true; }
        }
        return false;
    };

    // ===================================================================================================
    // STAGE 2b: Typed table cells (person columns accept any script / garbled OCR / unreadable ink unless vetoed;
    //           atomic & ID columns never yield names; row coherence kills 'Firma | Abteilung' pseudo-pairs)
    // ===================================================================================================
    // Demote generic "Name"/"Namen" columns that actually list technical features/items (e.g. "Object spread", "Array flat")
    // rather than people, while preserving genuine employee "Name" columns ("Markus Weber", "von Berg, Anna").
    for (size_t t = 0; t < tables.size(); ++t) {
        TTable& tb = tables[t];
        bool demoted_any = false;
        for (size_t c = 0; c < tb.cols.size(); ++c) {
            if (tb.cols[c].kind != COL_PERSON_FULL || !tb.cols[c].generic_name_hdr) continue;
            int multi_word_cells = 0;
            int tech_cells = 0;
            int strong_per_cells = 0;
            for (int r = 0; r < tb.nrows; ++r) {
                auto it = cells.find({ static_cast<int>(t), r, static_cast<int>(c) });
                if (it == cells.end() || it->second.empty()) continue;
                int word_cnt = 0;
                bool is_tech = false;
                bool has_strong_per = false;
                for (int ti : it->second) {
                    if (clean_words[ti].empty() && !IsInkToken(tokens[ti])) continue;
                    ++word_cnt;
                    if (IsInkToken(tokens[ti])) continue;
                    if (IsNameParticle(low_words[ti]) || IsTitleChainWord(low_words[ti])) continue;
                    if (UIStopwords().count(low_words[ti]) > 0) {
                        is_tech = true;
                    } else if (!IsUnicaseNameScript(clean_words[ti]) &&
                               !StartsWithUpperAlpha(clean_words[ti]) &&
                               CountUtf8Letters(clean_words[ti]) >= 3) {
                        is_tech = true;
                    } else if (ner_ok && !ner_skip[ti] &&
                               ner[ti].per >= 0.60f && ner[ti].per > std::max(ner[ti].org, ner[ti].loc)) {
                        has_strong_per = true;
                    }
                }
                if (word_cnt >= 2) {
                    ++multi_word_cells;
                    if (is_tech) ++tech_cells;
                    if (has_strong_per) ++strong_per_cells;
                }
            }
            bool col_has_strong_per = (multi_word_cells > 0 && strong_per_cells * 3 >= multi_word_cells);
            if (multi_word_cells >= 1 && tech_cells * 2 >= multi_word_cells && !col_has_strong_per) {
                tb.cols[c].kind = COL_ATOMIC;
                demoted_any = true;
                for (int r = 0; r < tb.nrows; ++r) {
                    auto it = cells.find({ static_cast<int>(t), r, static_cast<int>(c) });
                    if (it == cells.end()) continue;
                    for (int ti : it->second) {
                        tok_kind[ti] = COL_ATOMIC;
                        name_blocked[ti] = 1;
                    }
                }
            }
        }
        if (demoted_any) {
            tb.has_full = false;
            for (const auto& col : tb.cols) {
                if (col.kind == COL_PERSON_FULL) tb.has_full = true;
            }
        }
    }

    std::map<std::pair<int, int>, std::vector<int>> accepted_row_tokens;
    for (size_t t = 0; t < tables.size(); ++t) {
        const TTable& tb = tables[t];
        for (int r = 0; r < tb.nrows; ++r) {
            struct PC { int kind = 0; std::vector<int> toks, content; bool vetoed = false, strong = false; std::string why; float per = 0.0f; };
            std::vector<PC> pcs;
            for (size_t c = 0; c < tb.cols.size(); ++c) {
                auto it = cells.find({ static_cast<int>(t), r, static_cast<int>(c) });
                if (it == cells.end()) continue;
                const int kind = tb.cols[c].kind;
                if (kind == COL_ATOMIC || kind == COL_ID) {
                    for (int i : it->second) name_blocked[i] = 1;
                    continue;
                }
                if (kind != COL_PERSON_FULL && kind != COL_PERSON_FIRST && kind != COL_PERSON_LAST) continue;
                PC pc;
                pc.kind = kind;
                for (size_t idx_c = 0; idx_c < it->second.size(); ++idx_c) {
                    int i = it->second[idx_c];
                    if (clean_words[i].empty() && !IsInkToken(tokens[i])) continue; // pure punctuation
                    // Strip a leading sort/item prefix ('0001 Friedrich Müller') only when followed solely by alphabetic name words
                    if (pc.toks.empty() && idx_c + 1 < it->second.size() && !IsInkToken(tokens[i]) &&
                        (is_all_digits(i) || IsSortOrCodeToken(clean_words[i]))) {
                        bool rest_alpha = true;
                        for (size_t rem = idx_c + 1; rem < it->second.size(); ++rem) {
                            if (CountUtf8Letters(clean_words[it->second[rem]]) < 2) { rest_alpha = false; break; }
                        }
                        if (rest_alpha) continue;
                    }
                    pc.toks.push_back(i);
                    if (IsTitleChainWord(low_words[i]) || IsNameParticle(low_words[i])) continue;
                    pc.content.push_back(i);
                }
                if (pc.toks.empty()) continue;
                if (span_veto(pc.toks, pc.why, 0)) { pc.vetoed = true; pc.strong = true; }
                if (!pc.vetoed && pc.content.empty()) { pc.vetoed = true; pc.why = "Nur Anrede/Titel"; }
                if (!pc.vetoed) {
                    for (int i : pc.content) {
                        if (!IsPersonSlotToken(tokens[i], clean_words[i], low_words[i])) { pc.vetoed = true; pc.why = "Kein Namensmuster"; break; }
                    }
                }
                if (!pc.vetoed && pc.kind == COL_PERSON_FULL) {
                    bool all_ink_or_tiny = true;
                    int sum_w = 0, max_w = 0;
                    for (int i : pc.content) {
                        if (!IsInkToken(tokens[i]) && CountUtf8Letters(clean_words[i]) >= 2) { all_ink_or_tiny = false; break; }
                        sum_w += tokens[i].w;
                        max_w = std::max(max_w, tokens[i].w);
                    }
                    if (all_ink_or_tiny && sum_w < static_cast<int>(std::round(med_h * 1.45f)) && max_w < med_h) {
                        pc.vetoed = true;
                        pc.why = "Unleserliches Kurzzeichen";
                    }
                }
                float ps = 0.0f; int pn = 0;
                for (int i : pc.content) if (!IsInkToken(tokens[i]) && !ner_skip[i]) { ps += per_of(i); ++pn; }
                pc.per = pn ? ps / pn : 0.0f;
                pcs.push_back(pc);
            }
            if (pcs.empty()) continue;
            if (pcs.size() == 2 && !pcs[0].vetoed && !pcs[1].vetoed &&
                pcs[0].content.size() == 1 && pcs[1].content.size() == 1 &&
                IsInkToken(tokens[pcs[0].content[0]]) && IsInkToken(tokens[pcs[1].content[0]])) {
                const auto& t0 = tokens[pcs[0].content[0]];
                const auto& t1 = tokens[pcs[1].content[0]];
                if (t0.w == t1.w && t0.h == t1.h && std::abs(t0.confidence - t1.confidence) < 1e-6f) {
                    pcs[0].vetoed = pcs[1].vetoed = true;
                    pcs[0].why = pcs[1].why = "Wiederholter Platzhalter";
                }
            }
            bool any_strong_veto = false;
            for (const auto& pc : pcs) if (pc.vetoed && pc.strong) any_strong_veto = true;
            for (auto& pc : pcs) {
                if (!pc.vetoed && any_strong_veto && pc.per < 0.8f) { pc.vetoed = true; pc.why = "Zeilenkoh\u00E4renz: Partnerzelle ist Firma/Platzhalter"; }
            }
            int valid = 0;
            for (const auto& pc : pcs) if (!pc.vetoed) ++valid;
            for (auto& pc : pcs) {
                if (pc.vetoed) {
                    for (int i : pc.toks) { name_blocked[i] = 1; span_assigned.insert(i); }
                    continue;
                }
                bool unicase_or_ink = false;
                for (int i : pc.content) if (IsInkToken(tokens[i]) || IsUnicaseNameScript(clean_words[i])) unicase_or_ink = true;
                std::string type, reason;
                if (pc.kind == COL_PERSON_FULL) {
                    if (pc.content.size() >= 2 || unicase_or_ink) {
                        type = "FULL_NAME"; reason = "Personenspalte (Kopfzeile): vollst\u00E4ndiger Name";
                    } else if (pc.toks.size() > pc.content.size()) {
                        type = "AMBIGUOUS_NAME"; reason = "Personenspalte: Anrede/Titel + Einzelname (Pr\u00FCfung)";
                    } else if (per_margin(pc.content[0]) >= 0.4f) {
                        type = "AMBIGUOUS_NAME"; reason = "Personenspalte: Einzelname mit KI-PER (Pr\u00FCfung)";
                    } else {
                        continue;
                    }
                } else if (valid >= 2) {
                    type = "FULL_NAME"; reason = "Tabellenspalten Vor- + Nachname (gleiche Zeile)";
                } else if (pc.kind == COL_PERSON_FIRST && !tb.has_last && !tb.has_full) {
                    type = "SAFE_FIRST_NAME_ONLY"; reason = "Reine Vornamen-Spalte";
                } else {
                    type = "AMBIGUOUS_NAME"; reason = "Tabellenzeile mit fehlendem Gegenpart (Pr\u00FCfung)";
                }
                int head = pc.toks[0];
                meta[head].forced_type = type;
                meta[head].span_tokens = pc.toks;
                meta[head].reason = reason;
                for (size_t k = 1; k < pc.toks.size(); ++k) meta[pc.toks[k]].forced_type = "NONE";
                for (int i : pc.toks) span_assigned.insert(i);
                if (type == "SAFE_FIRST_NAME_ONLY") tok_feats[head * 24 + 3] = 0.92f;
                if (type == "FULL_NAME") for (int i : pc.content) accepted_row_tokens[{ static_cast<int>(t), r }].push_back(i);
            }
        }
    }
    // Same-row coreference: a confirmed person name repeated in another cell of that row ('Rückruf bei <Name>', '25h Woche (Yvonne)')
    for (const auto& kv : cells) {
        int t = std::get<0>(kv.first), r = std::get<1>(kv.first), c = std::get<2>(kv.first);
        int ck = tables[t].cols[c].kind;
        if (ck != COL_FREE_TEXT && ck != COL_ATOMIC) continue;
        auto it = accepted_row_tokens.find({ t, r });
        if (it == accepted_row_tokens.end()) continue;
        std::unordered_set<std::string> known;
        for (int i : it->second) if (!IsInkToken(tokens[i]) && CountUtf8Letters(clean_words[i]) >= 2) known.insert(low_words[i]);
        for (int i : kv.second) {
            if (span_assigned.count(i) || !meta[i].forced_type.empty() || !known.count(low_words[i])) continue;
            meta[i].forced_type = "FULL_NAME";
            meta[i].span_tokens = { i };
            meta[i].reason = "Freitext derselben Zeile nennt best\u00E4tigten Namen (Koreferenz)";
            span_assigned.insert(i);
        }
    }
    // Pass A: Multi-token structured PII (spaced IBAN, spaced phone, German street+number, PLZ+City)
    for (int lid : ordered_lids) {
        const auto& idxs = lines[lid];
        for (size_t pos = 0; pos < idxs.size(); ++pos) {
            int i = idxs[pos];
            if (span_assigned.count(i)) continue;
            const std::string& cw = clean_words[i];
            const std::string& lw = low_words[i];
            int max_adj = std::max(30, static_cast<int>(std::round(tokens[i].h * 2.4f)));

            // @-split e-mails: ["user", "@", "domain.tld"], ["user@", "domain.tld"], ["user", "@domain.tld"]
            if (pos + 1 < idxs.size()) {
                auto trim_email_cand = [](std::string s) {
                    auto is_etrim = [](char ch) {
                        return std::string("<>()[]{}\"',;:.").find(ch) != std::string::npos;
                    };
                    while (!s.empty() && is_etrim(s.front())) s.erase(s.begin());
                    while (!s.empty() && is_etrim(s.back())) s.pop_back();
                    return s;
                };
                int n1 = idxs[pos + 1];
                std::vector<int> em_span;
                std::string em_joined;
                if (pos + 2 < idxs.size() && tokens[n1].text == "@") {
                    int n2 = idxs[pos + 2];
                    if (tokens[n1].block_id == tokens[i].block_id && tokens[n2].block_id == tokens[i].block_id &&
                        tok_col[n1] == tok_col[i] && tok_col[n2] == tok_col[i] &&
                        tokens[n1].x - tokens[i].x2() <= max_adj && tokens[n2].x - tokens[n1].x2() <= max_adj) {
                        em_joined = trim_email_cand(tokens[i].text + "@" + tokens[n2].text);
                        em_span = { i, n1, n2 };
                    }
                } else if (tokens[n1].block_id == tokens[i].block_id && tok_col[n1] == tok_col[i] &&
                           tokens[n1].x - tokens[i].x2() <= max_adj &&
                           ((!tokens[i].text.empty() && tokens[i].text.back() == '@') ||
                            (!tokens[n1].text.empty() && tokens[n1].text.front() == '@'))) {
                    em_joined = trim_email_cand(tokens[i].text + tokens[n1].text);
                    em_span = { i, n1 };
                }
                if (!em_span.empty() && em_joined.size() <= 128 && std::regex_match(em_joined, re_email)) {
                    bool any_taken = false;
                    for (int sid : em_span) if (span_assigned.count(sid) || !meta[sid].forced_type.empty()) { any_taken = true; break; }
                    if (!any_taken) {
                        meta[em_span[0]].forced_type = "EMAIL";
                        meta[em_span[0]].span_tokens = em_span;
                        meta[em_span[0]].reason = "Mehrteilige E-Mail-Adresse (@-getrennt)";
                        for (size_t k = 1; k < em_span.size(); ++k) meta[em_span[k]].forced_type = "NONE";
                        for (int sid : em_span) span_assigned.insert(sid);
                        pos += em_span.size() - 1;
                        continue;
                    }
                }
            }

            // Explicit "IBAN:" label + spaced alphanumeric chunks (tolerant to OCR O/0/ø/Ø glitches and lowercase)
            if (lw == "iban" && pos + 3 < idxs.size()) {
                int c1 = idxs[pos + 1];
                bool c1_ok = false;
                std::string c1_n = norm_iban_chunk(clean_words[c1], c1_ok);
                if (c1_ok && tokens[c1].block_id == tokens[i].block_id && tokens[c1].x - tokens[i].x2() <= max_adj &&
                    c1_n.size() >= 2 && c1_n.size() <= 6 &&
                    std::isupper(static_cast<unsigned char>(c1_n[0])) && std::isupper(static_cast<unsigned char>(c1_n[1]))) {
                    std::vector<int> span = { c1 };
                    size_t total_len = c1_n.size();
                    for (size_t p = pos + 2; p < idxs.size() && p <= pos + 8; ++p) {
                        int nxt = idxs[p];
                        if (tokens[nxt].block_id != tokens[i].block_id) break;
                        if (tokens[nxt].x - tokens[span.back()].x2() > max_adj) break;
                        bool alnum = false;
                        std::string nxt_n = norm_iban_chunk(clean_words[nxt], alnum);
                        if (!alnum || nxt_n.size() > 6) break;
                        total_len += nxt_n.size();
                        span.push_back(nxt);
                    }
                    if (span.size() >= 4 && total_len >= 14) {
                        meta[c1].forced_type = "IBAN_ACCOUNT";
                        meta[c1].span_tokens = span;
                        meta[c1].reason = "IBAN-Kennzeichen + Kontonummer";
                        for (size_t k = 1; k < span.size(); ++k) meta[span[k]].forced_type = "NONE";
                        for (int sid : span) span_assigned.insert(sid);
                        continue;
                    }
                }
            }

            // Spaced IBAN: e.g. DE89 3704 0044 0532 0130 00 (case-insensitive, including OCR ø/Ø as 0). Prefer longest
            // prefix with a valid Mod-97 checksum, otherwise longest structurally valid IBAN with >= 6 digits.
            bool cw_iban_ok = false;
            std::string cw_iban_up = norm_iban_chunk(cw, cw_iban_ok);
            if (cw_iban_ok && std::regex_match(cw_iban_up, re_iban_head)) {
                std::vector<int> span = { i };
                std::vector<std::string> stuecke = { cw_iban_up };
                for (size_t p = pos + 1; p < idxs.size() && p <= pos + 8; ++p) {
                    int nxt = idxs[p];
                    if (tokens[nxt].block_id != tokens[i].block_id) break;
                    if (tokens[nxt].x - tokens[span.back()].x2() > max_adj) break;
                    bool alnum = false;
                    std::string nxt_n = norm_iban_chunk(clean_words[nxt], alnum);
                    if (!alnum || nxt_n.size() > 9) break;
                    stuecke.push_back(nxt_n);
                    span.push_back(nxt);
                }
                size_t genutzt = 0;
                size_t genutzt_mod97 = 0;
                for (size_t k = span.size(); k >= 2; --k) {
                    std::string joined;
                    for (size_t q = 0; q < k; ++q) joined += stuecke[q];
                    int iban_digs = 0;
                    for (unsigned char ch : joined) if (std::isdigit(ch)) ++iban_digs;
                    if (iban_digs >= 6 && std::regex_match(joined, re_iban)) {
                        if (genutzt == 0) genutzt = k;
                        if (IbanMod97Ok(joined)) { genutzt_mod97 = k; break; }
                    }
                }
                if (genutzt_mod97 >= 2) genutzt = genutzt_mod97;
                if (genutzt >= 2) {
                    span.resize(genutzt);
                    meta[i].forced_type = "IBAN_ACCOUNT";
                    meta[i].span_tokens = span;
                    meta[i].reason = genutzt < stuecke.size() ? "IBAN (mehrteilig, Rest nicht gelesen)" : "Vollst\u00E4ndige IBAN (mehrteilig)";
                    for (size_t k = 1; k < span.size(); ++k) meta[span[k]].forced_type = "NONE";
                    for (int sid : span) span_assigned.insert(sid);
                    continue;
                }
            }

            // German Street Address: "...straße 12", "...str. 12", or "Berliner Str. 4" / "Main St. 10"
            const std::string street_lw = StreetWordAsPrinted(cw, lw);
            auto ends_with = [&](const char* suf) {
                size_t sl = std::strlen(suf);
                return street_lw.size() >= sl + 2 && street_lw.compare(street_lw.size() - sl, sl, suf) == 0;
            };
            bool has_dot = (tokens[i].text.find('.') != std::string::npos);
            bool is_de_street_word = (street_lw.size() >= 7 && (ends_with("strasse") || ends_with("platz") || ends_with("allee") || ends_with("gasse"))) ||
                                     (street_lw.size() >= 6 && IsTitleCase(cw) && (ends_with("weg") || ends_with("ring") || ends_with("damm") ||
                                      ends_with("ufer") || ends_with("promenade") || ends_with("chaussee") || ends_with("steig") || ends_with("pfad") ||
                                      ends_with("berg") || ends_with("hof") || ends_with("graben") || ends_with("hain") ||
                                      ends_with("horst") || ends_with("stieg") || ends_with("wall") ||
                                      (ends_with("str") && (has_dot || lw.size() >= 7))));
            if (is_de_street_word && pos + 1 < idxs.size()) {
                int nxt = idxs[pos + 1];
                if (tokens[nxt].block_id == tokens[i].block_id && tok_col[nxt] == tok_col[i] &&
                    tokens[nxt].x - tokens[i].x2() <= max_adj &&
                    std::regex_match(clean_words[nxt], re_houseno)) {
                    meta[i].forced_type = "STREET_ADDRESS";
                    meta[i].span_tokens = { i, nxt };
                    meta[nxt].forced_type = "NONE";
                    meta[i].reason = "Stra\u00DFe + Hausnummer";
                    span_assigned.insert(i);
                    span_assigned.insert(nxt);
                    continue;
                }
            }
            // Two-word street + (full or abbreviated) suffix + house number ('Berliner Str. 4', 'Main St. 10')
            if (pos + 2 < idxs.size() && IsTitleCase(cw) && CountUtf8Letters(cw) >= 2 &&
                !Honorifics().count(lw) && !UIStopwords().count(lw) && !GreetingOrRole().count(lw)) {
                int s1 = idxs[pos + 1];
                int h2 = idxs[pos + 2];
                if (!span_assigned.count(s1) && !span_assigned.count(h2) &&
                    tokens[s1].block_id == tokens[i].block_id && tokens[h2].block_id == tokens[i].block_id &&
                    tok_col[s1] == tok_col[i] && tok_col[h2] == tok_col[i] &&
                    tokens[s1].x - tokens[i].x2() <= max_adj && tokens[h2].x - tokens[s1].x2() <= max_adj &&
                    StreetSuffixes().count(low_words[s1]) && !Honorifics().count(low_words[s1]) &&
                    std::regex_match(clean_words[h2], re_houseno)) {
                    meta[i].forced_type = "STREET_ADDRESS";
                    meta[i].span_tokens = { i, s1, h2 };
                    meta[s1].forced_type = "NONE";
                    meta[h2].forced_type = "NONE";
                    meta[i].reason = "Stra\u00DFe (abgek\u00FCrzt/mehrteilig) + Hausnummer";
                    span_assigned.insert(i);
                    span_assigned.insert(s1);
                    span_assigned.insert(h2);
                    pos += 2;
                    continue;
                }
            }

            // 5-digit German PLZ + City (free text OR inside the same non-ID table cell; never match sort codes '00001')
            if (std::regex_match(cw, re_plz) && !(cw[0] == '0' && cw[1] == '0') && pos + 1 < idxs.size() &&
                (tok_table[i] < 0 || tok_kind[i] != COL_ID)) {
                int nxt = idxs[pos + 1];
                bool same_cell = (tok_table[i] < 0) || (tok_table[nxt] == tok_table[i] && tok_col[nxt] == tok_col[i] && tok_row[nxt] == tok_row[i]);
                bool followed_by_surname = (pos + 2 < idxs.size() &&
                    tokens[idxs[pos + 2]].block_id == tokens[nxt].block_id &&
                    tokens[idxs[pos + 2]].x - tokens[nxt].x2() <= max_adj &&
                    IsFlexibleNameToken(tokens[idxs[pos + 2]], 2));
                bool nxt_is_per = (ner_ok && !ner_skip[nxt] && ner[nxt].per > ner[nxt].loc + 0.1f);
                if (same_cell && !followed_by_surname && !nxt_is_per &&
                    tokens[nxt].block_id == tokens[i].block_id && tok_col[nxt] == tok_col[i] &&
                    tokens[nxt].x - tokens[i].x2() <= max_adj &&
                    IsNameShape(tokens[nxt], impl_->min_name_letters)) {
                    meta[i].forced_type = "STREET_ADDRESS";
                    meta[i].span_tokens = { i, nxt };
                    meta[nxt].forced_type = "NONE";
                    meta[i].reason = "PLZ + Ort";
                    span_assigned.insert(i);
                    span_assigned.insert(nxt);
                    continue;
                }
            }
        }
    }

    // ===================================================================================================
    // Deterministic number and date findings that do not depend on the layout net:
    //   - card numbers split into groups (Luhn) and 11-digit German tax ids (ISO 7064 mod 11,10)
    //   - date of birth in a column headed Geburtsdatum / Date of birth (the net only looks at words
    //     left of the date in the same line, so a date below its column header never became a finding)
    // ===================================================================================================
    {
        auto ist_zifferntok = [&](int i) {
            const std::string& z = clean_words[i];
            return !z.empty() && z.size() <= 6 && z.find_first_not_of("0123456789") == std::string::npos;
        };
        // Digits and printed groups of a word that is only digits and hyphens
        // ('4012-8888-8888-1881'); the logic is self-tested in card_glue.cpp.
        auto extrahiere_kartenziffern = [&](int i, std::string& out_digs, std::vector<int>& out_grps) -> bool {
            return privateshot::ParseDigitRun(clean_words[i], out_digs, out_grps);
        };
        // The recogniser glues the first group onto the label when the gap is tight
        // ('Kartennummer:5555 4444 3333 1111'): the run then starts behind the
        // label, inside the word.
        auto klebt_an_label = [&](int i, std::string& out_digs, std::vector<int>& out_grps) -> bool {
            std::string label, lauf;
            if (!privateshot::SplitGluedDigitRun(clean_words[i], label, lauf)) return false;
            return privateshot::ParseDigitRun(lauf, out_digs, out_grps);
        };
        auto ist_steuer_label = [&](int i) {
            return low_words[i].find("steuer") != std::string::npos || low_words[i].find("idnr") != std::string::npos ||
                   low_words[i] == "tin" || low_words[i] == "tax" || low_words[i] == "tax-id" || low_words[i] == "taxid";
        };
        auto erzwingen = [&](const std::vector<int>& lauf, const char* typ, const char* grund, const char* aktion = nullptr) {
            meta[lauf[0]].forced_type = typ;
            meta[lauf[0]].reason = grund;
            if (aktion) meta[lauf[0]].forced_action = aktion;
            meta[lauf[0]].span_tokens = lauf;
            for (size_t k = 1; k < lauf.size(); ++k) meta[lauf[k]].forced_type = "NONE";
            for (int sid : lauf) span_assigned.insert(sid);
        };

        for (int lid : ordered_lids) {
            const auto& idxs = lines[lid];
            for (size_t p = 0; p < idxs.size(); ++p) {
                int i = idxs[p];
                if (!meta[i].forced_type.empty() || span_assigned.count(i)) continue;

                // A word the OCR could not read must not stay in the clear.
                // Windows.Media.Ocr drops a whole word when its glyphs defeat the binarisation:
                // measured on the corpus scene S16 the API key came back as ONE unreadable token
                // and stayed readable in the redacted screenshot (the ClearType fringes of light
                // text on a dark panel are what the binarisation trips over). When such a word
                // stands directly behind a label that names a credential ("Artefakt-Schluessel:",
                // "API Key:"), the label says what the word is and the picture proves that a word
                // is there - so it is a secret and gets redacted.
                if (IsInkToken(tokens[i]) && tokens[i].w >= std::max(40, med_h * 3)) {
                    const int prev = (p > 0) ? idxs[p - 1] : -1;
                    int lbl = -1;
                    for (size_t q = p; q-- > 0;) {
                        if (IsInkToken(tokens[idxs[q]])) continue;
                        lbl = idxs[q];
                        break;
                    }
                    const int luecke = (prev >= 0) ? (tokens[i].x - tokens[prev].x2()) : (1 << 30);
                    // The label may overlap the word by a pixel or two (the OCR box
                    // is an estimate), so a small negative gap is still the
                    // "Label: value" shape.
                    if (lbl >= 0 && luecke >= -med_h && luecke <= std::max(24, med_h * 2) &&
                        privateshot::IsCredentialLabel(low_words[lbl])) {
                        erzwingen({ i }, "API_KEY_SECRET",
                                  "Geheimwert hinter einer Geheimnis-Beschriftung (das Wort selbst konnte nicht gelesen werden)");
                        continue;
                    }
                }

                // Hyphenated or multi-group credit card numbers ('4012-8888-8888-1881', '4012 - 8888 - 8888 - 1881', '3782 822463 10005'),
                // also a first group glued onto the label ('Kartennummer:5555 4444 3333 1111').
                // The checksum is judged over the whole run first. A run of sixteen digits is then
                // judged by SHAPE as well: the recogniser splits a group ('1119' as '111 1') and
                // merges two ('55554444'), so the printed groups are walked, not counted as four
                // words of four digits. A stray digit behind the card (a border read as '1') must
                // not hide it: the shape is judged over the words up to the one that completes the
                // sixteenth digit, and only those words become the region.
                {
                    std::string d0;
                    std::vector<int> g0;
                    if (extrahiere_kartenziffern(i, d0, g0) || klebt_an_label(i, d0, g0)) {
                        std::vector<int> klauf = { i };
                        std::vector<std::vector<int>> grps = { g0 };   // per word of the run; empty for a lone hyphen
                        std::string kz = d0;
                        for (size_t q = p + 1; q < idxs.size() && kz.size() < 19; ++q) {
                            int j = idxs[q];
                            int luecke = tokens[j].x - tokens[klauf.back()].x2();
                            if (!meta[j].forced_type.empty() || span_assigned.count(j) ||
                                tokens[j].block_id != tokens[i].block_id || luecke > std::max(24, 3 * tokens[i].h)) break;
                            if (clean_words[j] == "-" && q + 1 < idxs.size()) {
                                klauf.push_back(j);
                                grps.emplace_back();
                                continue;
                            }
                            std::string dj;
                            std::vector<int> gj;
                            if (!extrahiere_kartenziffern(j, dj, gj)) break;
                            klauf.push_back(j);
                            kz += dj;
                            grps.push_back(gj);
                        }
                        while (!klauf.empty() && clean_words[klauf.back()] == "-") {
                            klauf.pop_back();
                            grps.pop_back();
                        }
                        if (kz.size() >= 13 && kz.size() <= 19 && kz[0] != '0' && !Ean13Ok(kz) && LuhnOk(kz)) {
                            erzwingen(klauf, "CREDIT_CARD", "Kartennummer (Pr\u00FCfziffer passt)");
                            continue;
                        }
                        std::vector<int> form_lauf;
                        std::vector<int> form_grps;
                        int gesehen = 0;
                        for (size_t t = 0; t < klauf.size() && gesehen < 16; ++t) {
                            if (grps[t].empty()) continue;
                            form_lauf.push_back(klauf[t]);
                            for (int g : grps[t]) {
                                form_grps.push_back(g);
                                gesehen += g;
                            }
                        }
                        const std::string kz16 = kz.substr(0, 16);
                        if (gesehen == 16 && privateshot::IsCardShape(kz16, form_grps)) {
                            if (LuhnOk(kz16)) {
                                erzwingen(form_lauf, "CREDIT_CARD", "Kartennummer (Pr\u00FCfziffer passt)");
                            } else {
                                erzwingen(form_lauf, "CREDIT_CARD",
                                          "Kartennummer in vier Gruppen, Pr\u00FCfziffer passt nicht (bitte pr\u00FCfen)", "REVIEW");
                            }
                            continue;
                        }
                    }
                }

                if (!ist_zifferntok(i)) continue;
                std::vector<int> lauf = { i };
                std::string ziffern = clean_words[i];
                for (size_t q = p + 1; q < idxs.size() && ziffern.size() < 19; ++q) {
                    int j = idxs[q];
                    int luecke = tokens[j].x - tokens[lauf.back()].x2();
                    if (!ist_zifferntok(j) || !meta[j].forced_type.empty() || span_assigned.count(j) ||
                        tokens[j].block_id != tokens[i].block_id || luecke > std::max(24, 3 * tokens[i].h)) break;
                    lauf.push_back(j);
                    ziffern += clean_words[j];
                }
                if (ziffern.size() == 11) {
                    // German tax id: 11 digits, usually written in groups 2-3-3-3 (or 3-3-3-2)
                    bool gruppiert = lauf.size() == 4 &&
                        ((clean_words[lauf[0]].size() == 2 && clean_words[lauf[3]].size() == 3) ||
                         (clean_words[lauf[0]].size() == 3 && clean_words[lauf[3]].size() == 2));
                    bool beschriftet = (p >= 1 && ist_steuer_label(idxs[p - 1])) || (p >= 2 && ist_steuer_label(idxs[p - 2]));
                    bool non_tax_veto = false;
                    if (!beschriftet) {
                        for (size_t k = 1; k <= 2 && p >= k; ++k) {
                            int lbl_i = idxs[p - k];
                            if (tokens[lbl_i].block_id != tokens[i].block_id ||
                                tokens[i].x - tokens[lbl_i].x2() > 14 * std::max(1, tokens[i].h)) break;
                            int lst = NumberLabelState(low_words[lbl_i], tokens[lbl_i].text);
                            if (lst != 0) { non_tax_veto = true; break; }
                        }
                    }
                    if (!non_tax_veto && (gruppiert || beschriftet) && SteuerIdOk(ziffern)) {
                        erzwingen(lauf, "SSN_TAX_ID", "Steuer-ID (Pr\u00FCfziffer passt)");
                        continue;
                    }
                    // one unread digit must not leak a tax number: behind its label it is redacted without a valid check digit
                    if (gruppiert && beschriftet) {
                        erzwingen(lauf, "SSN_TAX_ID", "Steuernummer hinter Beschriftung");
                        continue;
                    }
                }
                if (lauf.size() == 1 && ziffern.size() >= 13 && ziffern.size() <= 19 && LuhnOk(ziffern)) {
                    erzwingen(lauf, "CREDIT_CARD", "Kartennummer (Pr\u00FCfziffer passt)");
                }
            }
        }

        static const std::regex re_kompakt_datum(R"(^(?:0[1-9]|[12]\d|3[01])\.?(?:0[1-9]|1[0-2])\.?(?:19\d\d|20\d\d)$)");
        struct Geburtskopf { int x1, x2, y2; };
        std::vector<Geburtskopf> koepfe;
        for (size_t h = 0; h < n; ++h) {
            bool englisch = low_words[h] == "date" && h + 2 < n && low_words[h + 1] == "of" && low_words[h + 2] == "birth" &&
                            tokens[h + 1].line_id == tokens[h].line_id && tokens[h + 2].line_id == tokens[h].line_id;
            if (low_words[h].rfind("geburt", 0) == 0) koepfe.push_back({ tokens[h].x, tokens[h].x2(), tokens[h].y2() });
            else if (englisch) koepfe.push_back({ tokens[h].x, tokens[h + 2].x2(), tokens[h].y2() });
        }
        if (!koepfe.empty()) {
            std::map<int, int> tabelle_oben;   // table -> top edge of its first row
            for (size_t i = 0; i < n; ++i) {
                if (tok_table[i] >= 0 && !tok_is_header[i]) {
                    auto it = tabelle_oben.find(tok_table[i]);
                    if (it == tabelle_oben.end() || tokens[i].y < it->second) tabelle_oben[tok_table[i]] = tokens[i].y;
                }
            }
            for (size_t i = 0; i < n; ++i) {
                if (tok_is_header[i] || IsInkToken(tokens[i]) || !meta[i].forced_type.empty() || span_assigned.count(static_cast<int>(i))) continue;
                if (!std::regex_match(clean_words[i], re_dob) && !std::regex_match(clean_words[i], re_kompakt_datum)) continue;
                float cx = tokens[i].x + 0.5f * tokens[i].w;
                for (const auto& k : koepfe) {
                    int abstand = tokens[i].y - k.y2;
                    if (abstand < 0 || cx < k.x1 - 3 || cx > k.x2 + 3) continue;
                    if (tok_table[i] >= 0) {   // the header has to sit right above the table the date belongs to
                        auto it = tabelle_oben.find(tok_table[i]);
                        if (it == tabelle_oben.end() || std::abs(it->second - k.y2) > 3 * std::max(6, tokens[i].h)) continue;
                    } else if (abstand > 30 * std::max(6, tokens[i].h)) {
                        continue;
                    }
                    erzwingen({ static_cast<int>(i) }, "DATE_OF_BIRTH", "Geburtsdatum unter Spalten\u00FCberschrift");
                    break;
                }
            }
        }
    }

    // Atomic/ID table columns, header rows and vetoed person cells never yield names in any later pass
    for (size_t i = 0; i < n; ++i) if (name_blocked[i]) span_assigned.insert(static_cast<int>(i));

    // ===================================================================================================
    // STAGE 2c: Free-text person slots (cell-/line-scoped token sequences)
    //   - label triggers ('Kontakt:', 'Ansprechpartner:', 'z. Hd.') + 1..4 name tokens (any script / ink)
    //   - prepositional triggers ('bei', 'an', 'von', ...) + >=2 TitleCase tokens with NER PER margin
    //   - address-block recipient line (line above 'Street No' followed by 'PLZ City' / 'Tel.')
    // ===================================================================================================
    std::vector<std::vector<int>> seqs;
    {
        std::map<std::tuple<int, int, int>, size_t> cell_seq;
        for (int lid : ordered_lids) {
            std::vector<int> free_line;
            for (int i : lines[lid]) {
                if (tok_table[i] >= 0) {
                    int k = tok_kind[i];
                    if (k != COL_FREE_TEXT && k != COL_UNTYPED) continue;
                    auto key = std::make_tuple(tok_table[i], tok_row[i], tok_col[i]);
                    auto it = cell_seq.find(key);
                    if (it == cell_seq.end()) { cell_seq[key] = seqs.size(); seqs.push_back({ i }); }
                    else seqs[it->second].push_back(i);
                } else {
                    free_line.push_back(i);
                }
            }
            if (!free_line.empty()) seqs.push_back(free_line);
        }
    }
    auto seq_adjacent = [&](int prev, int cur) -> bool {
        if (tokens[cur].line_id == tokens[prev].line_id) {
            if (tokens[cur].block_id != tokens[prev].block_id && tok_table[cur] < 0) return false;
            int g = tokens[cur].x - tokens[prev].x2();
            return g >= -2 && g <= std::max(64, static_cast<int>(std::round(std::max(tokens[prev].h, tokens[cur].h) * 3.6f)));
        }
        // wrapped continuation inside the same cell/block (next line, small vertical gap)
        int dy = tokens[cur].y - tokens[prev].y2();
        return dy >= -4 && dy <= static_cast<int>(1.3f * med_h) && tokens[cur].x <= tokens[prev].x2();
    };
    // Collect [title chain] + 1..4 name tokens starting at seq[p]; stops after a clause comma ('Górski,').
    auto collect_person_span = [&](const std::vector<int>& seq, size_t p, int prev_tok, std::vector<int>& span, std::vector<int>& content, bool require_upper) {
        span.clear();
        content.clear();
        int prev = prev_tok;
        while (p < seq.size()) {
            int i = seq[p];
            if (span_assigned.count(i) || !meta[i].forced_type.empty()) break;
            if (prev >= 0 && !seq_adjacent(prev, i)) break;
            if (!IsTitleChainWord(low_words[i])) break;
            span.push_back(i); prev = i; ++p;
        }
        while (p < seq.size() && content.size() < 4) {
            int i = seq[p];
            if (span_assigned.count(i) || !meta[i].forced_type.empty()) break;
            if (prev >= 0 && !seq_adjacent(prev, i)) break;
            if (IsNameParticle(low_words[i]) && p + 1 < seq.size()) {
                span.push_back(i); prev = i; ++p;
                continue;
            }
            if (!IsPersonSlotToken(tokens[i], clean_words[i], low_words[i])) break;
            if (require_upper && is_plain_lowercase_word(i)) break;
            span.push_back(i); content.push_back(i); prev = i; ++p;
            const std::string& rt = tokens[i].text;
            if (!rt.empty() && (rt.back() == ';' || rt.back() == ')')) break;
            if (!rt.empty() && rt.back() == ',') {
                bool allow_comma_given = (content.size() == 1 && p < seq.size() &&
                    tokens[seq[p]].line_id == tokens[i].line_id &&
                    tokens[seq[p]].block_id == tokens[i].block_id &&
                    !is_plain_lowercase_word(seq[p]) &&
                    !UIStopwords().count(low_words[seq[p]]) &&
                    !IsPersonTriggerLabel(low_words[seq[p]]) &&
                    IsPersonSlotToken(tokens[seq[p]], clean_words[seq[p]], low_words[seq[p]]) &&
                    (tokens[seq[p]].text.empty() || tokens[seq[p]].text.back() != ':'));
                if (!allow_comma_given) break;
            }
        }
        while (!span.empty() && (IsNameParticle(low_words[span.back()]) && std::find(content.begin(), content.end(), span.back()) == content.end())) span.pop_back();
    };
    auto commit_person_span = [&](const std::vector<int>& span, const std::string& type, const std::string& reason) {
        if (span.empty()) return;
        int head = span[0];
        meta[head].forced_type = type;
        meta[head].span_tokens = span;
        meta[head].reason = reason;
        for (size_t k = 1; k < span.size(); ++k) meta[span[k]].forced_type = "NONE";
        for (int s : span) span_assigned.insert(s);
    };
    auto has_unicase_or_ink = [&](const std::vector<int>& content) {
        for (int i : content) if (IsInkToken(tokens[i]) || IsUnicaseNameScript(clean_words[i])) return true;
        return false;
    };
    for (const auto& seq : seqs) {
        for (size_t p = 0; p < seq.size(); ++p) {
            int i = seq[p];
            if (span_assigned.count(i) || !meta[i].forced_type.empty()) continue;
            const std::string& raw = tokens[i].text;
            const std::string& lw = low_words[i];
            size_t start = 0;
            bool label = false, prep = false, kv_form_label = false;
            if (!raw.empty() && raw.back() == ':' && IsColonPersonTriggerLabel(lw)) {
                // 'First Name:' / 'Last Name:' form labels are handled by the form-field logic
                if (lw == "name" && p > 0) {
                    const std::string& pl = low_words[seq[p - 1]];
                    if (pl == "first" || pl == "last" || pl == "given" || pl == "family" || pl == "full" || pl == "user") continue;
                }
                label = true; start = p + 1;
            } else if (p == 0 && p + 1 < seq.size() && tok_table[i] < 0 && IsColonPersonTriggerLabel(lw) &&
                       tokens[seq[p + 1]].line_id == tokens[i].line_id &&
                       tokens[seq[p + 1]].x - tokens[i].x2() >= std::max(12, med_h) &&
                       tokens[seq[p + 1]].x - tokens[i].x2() <= std::max(460, med_h * 28)) {
                label = true; kv_form_label = true; start = p + 1;
            } else if (lw == "z" && p + 1 < seq.size() && low_words[seq[p + 1]] == "hd") {
                label = true; start = p + 2;
            } else if (lw == "bei" || lw == "an" || lw == "von" || lw == "mit" || lw == "fuer" || lw == "durch" ||
                       lw == "via" || lw == "from" || lw == "by" || lw == "with" || lw == "per") {
                prep = true; start = p + 1;
            } else {
                continue;
            }
            if (start >= seq.size()) continue;
            int anchor_tok = kv_form_label ? -1 : seq[start - 1];
            std::vector<int> span, content;
            collect_person_span(seq, start, anchor_tok, span, content, prep || kv_form_label);
            if (content.empty()) continue;
            if (kv_form_label && content.size() < 2 && !has_unicase_or_ink(content)) continue;
            if (form_first.end() != std::find(form_first.begin(), form_first.end(), content[0]) ||
                form_last.end() != std::find(form_last.begin(), form_last.end(), content[0])) continue;
            std::string why;
            if (span_veto(span, why, prep ? 2 : 1)) continue;
            bool uni = has_unicase_or_ink(content);
            if (prep) {
                if (content.size() < 2 && !uni) continue;
                float ps = 0.0f, ms = 0.0f, max_p = 0.0f, max_m = 0.0f, max_ol = 0.0f;
                int pn = 0;
                for (int c : content) {
                    if (IsInkToken(tokens[c]) || IsUnicaseNameScript(clean_words[c])) continue;
                    if (is_plain_lowercase_word(c) || !StartsWithUpperAlpha(clean_words[c])) { pn = -1000; break; }
                    float pc = per_of(c), mc = per_margin(c), ol = orgloc_of(c);
                    ps += pc; ms += mc; ++pn;
                    max_p = std::max(max_p, pc);
                    max_m = std::max(max_m, mc);
                    max_ol = std::max(max_ol, ol);
                }
                if (pn < 0) continue;
                bool strong_anchor_pair = (pn >= 2 && max_p >= 0.70f && max_m >= 0.45f && max_ol < 0.55f);
                if (pn > 0 && !strong_anchor_pair && (ps / pn < 0.5f || ms / pn < 0.35f)) continue;
                commit_person_span(span, "FULL_NAME", "Pr\u00E4position '" + clean_words[i] + "' + Name (KI-PER best\u00E4tigt)");
            } else {
                if (content.size() >= 2 || uni) {
                    commit_person_span(span, "FULL_NAME", "Kontakt-/Empf\u00E4ngerangabe '" + clean_words[i] + "' + Name");
                } else {
                    commit_person_span(span, "AMBIGUOUS_NAME", "Kontakt-/Empf\u00E4ngerangabe + Einzelname (Pr\u00FCfung)");
                }
            }
        }
    }
    // Address-block recipient slot: line directly above 'Street No' (followed by 'PLZ City' or phone, or itself
    // starting with a salutation). Vetoes (legal form, org-function words, NER ORG) still apply.
    for (size_t k = 1; k < ordered_lids.size(); ++k) {
        const auto& L = lines[ordered_lids[k]];
        if (L.empty() || meta[L[0]].forced_type != "STREET_ADDRESS") continue;
        const auto& P = lines[ordered_lids[k - 1]];
        if (P.empty()) continue;
        int p_y2 = 0;
        for (int i : P) p_y2 = std::max(p_y2, tokens[i].y2());
        if (tokens[L[0]].y - p_y2 > static_cast<int>(1.6f * med_h) || std::abs(tokens[P[0]].x - tokens[L[0]].x) > 2 * med_h) continue;
        bool next_ok = false;
        if (k + 1 < ordered_lids.size()) {
            const auto& N = lines[ordered_lids[k + 1]];
            for (int i : N) {
                const std::string& ft = meta[i].forced_type;
                if (ft == "STREET_ADDRESS" || ft == "PHONE_NUMBER" || tok_feats[i * 24 + 10] > 0.5f) { next_ok = true; break; }
                if (low_words[i] == "tel" || low_words[i] == "telefon" || low_words[i] == "phone") { next_ok = true; break; }
            }
        }
        bool salut = IsTitleChainWord(low_words[P[0]]);
        if (!next_ok && !salut) continue;
        std::vector<int> span, content;
        collect_person_span(P, 0, -1, span, content, !salut);
        if (content.empty()) continue;
        // the whole recipient line must be the name (no trailing words)
        if (span.size() != P.size()) continue;
        std::string why;
        if (span_veto(span, why, 2)) continue;
        if (content.size() >= 2 || has_unicase_or_ink(content)) {
            commit_person_span(span, "FULL_NAME", "Adressblock: Empf\u00E4ngerzeile \u00FCber Stra\u00DFe/PLZ");
        } else {
            commit_person_span(span, "AMBIGUOUS_NAME", "Adressblock: Empf\u00E4nger-Einzelname (Pr\u00FCfung)");
        }
    }

    // Strong person word (DistilBERT): name-shaped, PER >= 0.5, no ORG/LOC. In German every noun is capitalised,
    // so capitalisation alone never separates 'Rafael Vogel' from 'Microsoft Windows'.
    auto is_person_word = [&](int i) -> bool {
        return ner_ok && !ner_skip[i] && ner[i].per >= 0.5f && std::max(ner[i].org, ner[i].loc) < 0.3f &&
               IsFlexibleNameToken(tokens[i], impl_->min_name_letters) && !IsCityOrPlacePrefix(low_words[i]) &&
               !IsPlaceholderText(low_words[i]) && !IsLegalFormToken(tokens[i].text, low_words[i]);
    };

    // Pass B0: list of complete names ('Rafael Vogel, Lena Winkler, Jonas Sommer'). The model marks every word of
    // such a run PER, but Pass B pairs across the comma ('Vogel, Lena') and leaves the real surname unboxed.
    if (ner_ok) {
        NameListInput nl;
        nl.person.resize(n, 0);
        nl.taken.resize(n, 0);
        nl.comma.resize(n, 0);
        for (size_t i = 0; i < n; ++i) {
            nl.person[i] = is_person_word(static_cast<int>(i)) ? 1 : 0;
            nl.taken[i] = (span_assigned.count(static_cast<int>(i)) || !meta[i].forced_type.empty()) ? 1 : 0;
            nl.comma[i] = tok_feats[i * 24 + 22] > 0.5f ? 1 : 0;
        }
        nl.adj_gap_multiplier = impl_->adj_gap_multiplier;
        for (int lid : ordered_lids) {
            for (const auto& sp : FindNameListSpans(tokens, low_words, lines[lid], nl)) {
                std::string why;
                if (!span_veto(sp, why, 2)) commit_person_span(sp, "FULL_NAME", "Namensaufz\u00E4hlung (vollst\u00E4ndiger Name zwischen Kommas)");
            }
        }
    }

    // Pass B: Pure Structural Neighborhood Features & Multi-Token Name Grouping (Zero Hardcoded Names)
    for (int lid : ordered_lids) {
        const auto& idxs = lines[lid];
        const int min_len = impl_->min_name_letters;
        const float gap_mult = impl_->adj_gap_multiplier;

        // Precompute contiguous TitleCase/Upper run length within same block to distinguish 5+ word UI headings from 2-3 word person names
        std::vector<int> run_len_at(idxs.size(), 0);
        for (size_t pos = 0; pos < idxs.size(); ) {
            if (!IsFlexibleNameToken(tokens[idxs[pos]], min_len) || tok_feats[idxs[pos] * 24 + 22] > 0.5f) {
                ++pos;
                continue;
            }
            size_t end = pos + 1;
            while (end < idxs.size()) {
                int prev_i = idxs[end - 1];
                int cur_i = idxs[end];
                int g = tokens[cur_i].x - tokens[prev_i].x2();
                int adj_lim = std::max(28, static_cast<int>(std::round(tokens[prev_i].h * gap_mult)));
                if (tokens[cur_i].block_id == tokens[prev_i].block_id && g >= 0 && g <= adj_lim &&
                    IsFlexibleNameToken(tokens[cur_i], min_len) && tok_feats[cur_i * 24 + 22] < 0.5f) {
                    ++end;
                } else {
                    break;
                }
            }
            int len = static_cast<int>(end - pos);
            for (size_t k = pos; k < end; ++k) run_len_at[k] = len;
            pos = end;
        }

        for (size_t pos = 0; pos < idxs.size(); ++pos) {
            int i = idxs[pos];
            float* tf = &tok_feats[i * 24];
            float* nf = &nbr_feats[i * 16];
            int left_i = (pos > 0) ? idxs[pos - 1] : -1;
            int right_i = (pos + 1 < idxs.size()) ? idxs[pos + 1] : -1;
            int max_adj = std::max(28, static_cast<int>(std::round(tokens[i].h * gap_mult)));
            int gap_l = (left_i >= 0) ? (tokens[i].x - tokens[left_i].x2()) : 9999;
            int gap_r = (right_i >= 0) ? (tokens[right_i].x - tokens[i].x2()) : 9999;

            for (size_t k = (pos >= 3 ? pos - 3 : 0); k < pos; ++k) {
                const std::string& w = low_words[idxs[k]];
                if (DobLabelHit(w)) nf[12] = 1.0f;
                if (w == "address" || w == "street" || w == "shipping" || w == "billing" || w == "adresse" || w == "anschrift" || w == "wohnort") nf[13] = 1.0f;
                if (w == "ssn" || w == "tax" || w == "iban" || w == "card" || w == "api" || w == "token") nf[14] = 1.0f;
            }
            if (left_i >= 0 && gap_l <= max_adj && GreetingOrRole().count(low_words[left_i])) {
                // 'Liebe Kolleginnen und Kollegen': a word followed by 'und'/'oder' opens a plural salutation
                bool plural_salutation = right_i >= 0 && IsNameListConnector(low_words[right_i]);
                // 'Danke Yusuf! Und …': a comma, exclamation or question mark ends the name, whatever follows
                char last_ch = tokens[i].text.empty() ? '\0' : tokens[i].text.back();
                bool name_closed = last_ch == ',' || last_ch == '!' || last_ch == '?';
                bool has_right_name = !name_closed && right_i >= 0 && gap_r <= max_adj &&
                    tokens[right_i].block_id == tokens[right_i].block_id && IsFlexibleNameToken(tokens[right_i], min_len);
                if (!plural_salutation && !has_right_name && IsNameShape(tokens[i], min_len)) {
                    nf[4] = 1.0f;
                    tf[3] = std::max(tf[3], 0.92f);
                    meta[i].reason = "Greeting/role prefix '" + tokens[left_i].text + "' + isolated first name";
                }
            }
            if (!tokens[i].text.empty() && tokens[i].text[0] == '@' && clean_words[i].find('.') == std::string::npos &&
                !UIStopwords().count(low_words[i]) && !UIStopwords().count(low_words[i].substr(1))) {
                nf[4] = 1.0f;
                tf[3] = std::max(tf[3], 0.92f);
                meta[i].reason = "Single @handle without surname";
            }
            if (paired_form_first.count(i) || paired_form_last.count(i)) {
                nf[8] = 1.0f;
                if (paired_form_first.count(i)) tf[3] = 0.92f;
                if (paired_form_last.count(i)) tf[4] = 0.92f;
            }
            if (isolated_form_first.count(i)) {
                nf[9] = 1.0f;
                tf[3] = 0.92f;
            }
            if (tokens[i].confidence < 0.65f || tf[18] > 0.5f) {
                nf[15] = 1.0f;
                if (meta[i].reason == "ONNX token classification") {
                    meta[i].reason = "Low OCR confidence or truncated token (manual review)";
                }
            }

            if (span_assigned.count(i) || !meta[i].forced_type.empty()) continue;

            // 1. Salutation/Title chain + follower(s): strip (Herr|Frau|Dr.|Prof.|med.|rer.|nat.|...)+ then inspect followers F.
            //    |F| == 0 ('Frau Doktor', 'Herr Professor') -> nothing; |F| >= 2 or unicase/ink -> FULL_NAME;
            //    |F| == 1 -> AMBIGUOUS_NAME, but only with contrastive PER evidence when NER is available ('Dr. Pepper').
            if (Honorifics().count(low_words[i])) {
                std::vector<int> hspan, hcontent;
                collect_person_span(idxs, pos, -1, hspan, hcontent, true);
                std::string why;
                if (!hcontent.empty() && !span_veto(hspan, why, 1)) {
                    if (hcontent.size() >= 2 || has_unicase_or_ink(hcontent)) {
                        commit_person_span(hspan, "FULL_NAME", "Titel/Anrede + vollst\u00E4ndiger Name");
                        continue;
                    }
                    int f = hcontent[0];
                    if (!ner_ok || ner_skip[f] || per_margin(f) >= 0.25f) {
                        nbr_feats[f * 16 + 5] = 1.0f;
                        commit_person_span(hspan, impl_->auto_promote_honorific_single ? "FULL_NAME" : "AMBIGUOUS_NAME",
                            impl_->auto_promote_honorific_single
                                ? "Anrede + Einzelname (AppData-Regel: auto-schw\u00E4rzen)"
                                : ("Honorific '" + tokens[i].text + "' + single surname (ambiguous)"));
                        continue;
                    }
                }
            }

            // 2. Comma-inverted: "Nachname, Vorname [Zweitname]" (incl. ALL-CAPS / mixed-case like "MÜLLER, Stefan", "ADler, Amit", "AD..., Amit")
            //    Prose guards: no parenthesised enumerations, no plural/meta category nouns ('Ortsnamen, Doppelnamen).'),
            //    multi-comma prose lines need NER PER evidence on both sides.
            int comma_gap_lim = std::max(64, static_cast<int>(std::round(tokens[i].h * 3.6f)));
            auto is_meta_plural = [](const std::string& w) {
                static const char* sufs[] = { "namen", "spalten", "werten", "werte", "daten", "listen", "zeilen", "felder",
                                              "nummern", "typen", "arten", "sorten", "begriffe", "texte", "angaben", "eintraege",
                                              "zeichen", "woerter", "bloecke", "tabellen", "seiten", "varianten", "quellen" };
                for (const char* s : sufs) {
                    size_t sl = std::strlen(s);
                    if (w.size() >= sl && w.compare(w.size() - sl, sl, s) == 0) return true;
                }
                return false;
            };
            bool comma_prose_guard = false;
            if (tf[22] > 0.5f && right_i >= 0) {
                const std::string& rr = tokens[right_i].text;
                if ((!tokens[i].text.empty() && tokens[i].text[0] == '(') || rr.find(')') != std::string::npos || rr.find('(') != std::string::npos ||
                    is_meta_plural(low_words[i]) || is_meta_plural(low_words[right_i])) {
                    comma_prose_guard = true;
                }
                int commas = 0;
                int blk_alpha_words = 0;
                for (int t2 : idxs) {
                    if (tokens[t2].block_id == tokens[i].block_id) {
                        if (tok_feats[t2 * 24 + 22] > 0.5f) ++commas;
                        if (CountUtf8Letters(clean_words[t2]) >= 2) ++blk_alpha_words;
                    }
                }
                if (IsCityOrPlacePrefix(low_words[i]) || IsCityOrPlacePrefix(low_words[right_i]) ||
                    IsPlaceholderText(low_words[i]) || IsPlaceholderText(low_words[right_i])) {
                    comma_prose_guard = true;
                }
                if (ner_ok && !comma_prose_guard) {
                    float pa = per_of(i), pb = per_of(right_i);
                    float max_og = std::max(ner_skip[i] ? 0.0f : ner[i].org, ner_skip[right_i] ? 0.0f : ner[right_i].org);
                    float max_lc = std::max(ner_skip[i] ? 0.0f : ner[i].loc, ner_skip[right_i] ? 0.0f : ner[right_i].loc);
                    bool ner_pair = std::max(pa, pb) >= 0.5f && std::min(pa, pb) >= 0.2f && (per_margin(i) + per_margin(right_i)) * 0.5f >= 0.1f;
                    // Short TreeView/ListView/Card entry ('Molke, Matthias', 'Heck, Roland', 'Filzek, Peter'):
                    // one side is a strong PER given name while the surname may be a rare/noun word, with single comma and low ORG/LOC
                    bool short_list_comma_name = (commas == 1 && blk_alpha_words <= 4 && std::max(pa, pb) >= 0.42f &&
                                                  max_og < 0.45f && max_lc < 0.45f &&
                                                  !is_plain_lowercase_word(i) && !is_plain_lowercase_word(right_i));
                    int comma_col_peers = 0;
                    int comma_per_peers = 0;
                    bool both_ol_high = (std::min(ner_skip[i] ? 0.0f : std::max(ner[i].org, ner[i].loc),
                                                  ner_skip[right_i] ? 0.0f : std::max(ner[right_i].org, ner[right_i].loc)) >= 0.65f);
                    if (commas == 1 && blk_alpha_words <= 4 && !short_list_comma_name &&
                        !is_plain_lowercase_word(i) && !is_plain_lowercase_word(right_i)) {
                        int peer_x_tol = std::max(48, med_h * 3);
                        for (int olid : ordered_lids) {
                            if (olid == lid) continue;
                            const auto& oidxs = lines[olid];
                            for (size_t op = 0; op + 1 < oidxs.size(); ++op) {
                                int oi = oidxs[op], oright = oidxs[op + 1];
                                if (std::abs(tokens[oi].x - tokens[i].x) <= peer_x_tol && tok_feats[oi * 24 + 22] > 0.5f &&
                                    tokens[oright].block_id == tokens[oi].block_id &&
                                    !is_plain_lowercase_word(oi) && !is_plain_lowercase_word(oright) &&
                                    (IsFlexibleNameToken(tokens[oright], min_len) ||
                                     (StartsWithUpperAlpha(clean_words[oright]) && CountUtf8Letters(clean_words[oright]) >= min_len &&
                                      !UIStopwords().count(low_words[oright]) && !HasNonNameAbstractSuffix(low_words[oright])))) {
                                    ++comma_col_peers;
                                    if (std::max(per_of(oi), per_of(oright)) >= 0.42f &&
                                        std::max(orgloc_of(oi), orgloc_of(oright)) < 0.55f) {
                                        ++comma_per_peers;
                                    }
                                    break;
                                }
                            }
                        }
                    }
                    bool aligned_comma_stack =
                        (!both_ol_high && comma_col_peers >= 2 && max_og < 0.72f && max_lc < 0.72f) ||
                        (!both_ol_high && comma_col_peers >= 3 && comma_per_peers >= 2) ||
                        (comma_col_peers >= 4 && comma_per_peers >= 2 &&
                         !IsCityOrPlacePrefix(low_words[i]) && !IsLegalFormToken(tokens[i].text, low_words[i]) &&
                         !IsLegalFormToken(tokens[right_i].text, low_words[right_i]));
                    if (!ner_pair && !short_list_comma_name && !aligned_comma_stack &&
                        (commas >= 2 || run_len_at[pos] >= 3 || tok_table[i] < 0)) {
                        comma_prose_guard = true;
                    }
                }
            }
            // 'Rafael Vogel, Lena Winkler': a surname that continues a person word on its left ends a name, so the
            // comma is the list separator. The right part of a 'Last, First' pair does not count (inverted lists).
            bool continues_left_name = left_i >= 0 && is_person_word(left_i) && gap_l >= 0 && gap_l <= max_adj &&
                                       tokens[left_i].block_id == tokens[i].block_id &&
                                       (!span_assigned.count(left_i) || meta[left_i].forced_type != "NONE");
            if (!comma_prose_guard && !continues_left_name && tf[22] > 0.5f && right_i >= 0 && gap_r >= 0 && gap_r <= comma_gap_lim && !span_assigned.count(right_i)) {
                bool r_name_like = IsFlexibleNameToken(tokens[right_i], min_len) ||
                    (StartsWithUpperAlpha(clean_words[right_i]) && CountUtf8Letters(clean_words[right_i]) >= min_len &&
                     !HasPunctLabelBoundary(tokens[right_i].text) &&
                     !UIStopwords().count(low_words[right_i]) && !HasNonNameAbstractSuffix(low_words[right_i]));
                if (IsCommaNameCandidate(tokens[i]) && r_name_like) {
                    std::vector<int> span = { i, right_i };
                    if (pos + 2 < idxs.size()) {
                        int t2 = idxs[pos + 2];
                        int g2 = tokens[t2].x - tokens[right_i].x2();
                        if (tokens[t2].block_id == tokens[right_i].block_id && g2 >= 0 && g2 <= max_adj && IsFlexibleNameToken(tokens[t2], min_len)) {
                            span.push_back(t2);
                        }
                    }
                    nf[3] = 1.0f;
                    nbr_feats[right_i * 16 + 2] = 1.0f;
                    tf[4] = 0.92f;
                    tok_feats[right_i * 24 + 3] = 0.92f;
                    meta[i].forced_type = "FULL_NAME";
                    meta[i].span_tokens = span;
                    meta[i].reason = "Nachname, Vorname (Komma-Struktur)";
                    for (size_t k = 1; k < span.size(); ++k) meta[span[k]].forced_type = "NONE";
                    for (int sid : span) span_assigned.insert(sid);
                    continue;
                }
            }

            // 3. Initial or Truncated ambiguity: "Sarah J.", "J. Weber", "Nadia K..."
            if (right_i >= 0 && gap_r >= 0 && gap_r <= max_adj && tokens[i].block_id == tokens[right_i].block_id && !span_assigned.count(right_i)) {
                float* rtf = &tok_feats[right_i * 24];
                float* rnf = &nbr_feats[right_i * 16];
                if (IsNameShape(tokens[i], min_len) && rtf[2] > 0.5f) {
                    nf[6] = 1.0f; rnf[7] = 1.0f; nf[4] = 0.0f;
                    meta[i].forced_type = impl_->auto_promote_ambiguous_initials ? "FULL_NAME" : "AMBIGUOUS_NAME";
                    meta[i].pair_with = right_i;
                    meta[right_i].forced_type = "NONE";
                    meta[i].reason = impl_->auto_promote_ambiguous_initials
                        ? "Vorname + Initial (AppData-Regel: auto-schw\u00E4rzen)"
                        : "First name + single initial (ambiguous)";
                    meta[right_i].reason = meta[i].reason;
                    span_assigned.insert(i);
                    span_assigned.insert(right_i);
                    continue;
                } else if (tf[2] > 0.5f && IsNameShape(tokens[right_i], min_len)) {
                    // Chain guard ('J. Anna-Lena Fuchs'): a free name-shaped successor after
                    // the surname means the initial belongs to a following full pair; pairing
                    // here would steal the surname. Fall through so the direct-sequence rule
                    // can pair 'Anna-Lena Fuchs' (Python mirror: return without pairing).
                    bool succ_candidate = false;
                    if (pos + 2 < idxs.size()) {
                        int succ_i = idxs[pos + 2];
                        int succ_gap = tokens[succ_i].x - tokens[right_i].x2();
                        int succ_max_gap = std::max(28, static_cast<int>(std::round(tokens[right_i].h * 2.2)));
                        succ_candidate = !span_assigned.count(succ_i) &&
                            succ_gap >= 0 && succ_gap <= succ_max_gap &&
                            tokens[right_i].block_id == tokens[succ_i].block_id &&
                            IsNameShape(tokens[succ_i], min_len);
                    }
                    if (!succ_candidate) {
                        nf[6] = 1.0f; rnf[7] = 1.0f;
                        meta[i].forced_type = impl_->auto_promote_ambiguous_initials ? "FULL_NAME" : "AMBIGUOUS_NAME";
                        meta[i].pair_with = right_i;
                        meta[right_i].forced_type = "NONE";
                        meta[i].reason = impl_->auto_promote_ambiguous_initials
                            ? "Initial + Nachname (AppData-Regel: auto-schw\u00E4rzen)"
                            : "Initial + surname (ambiguous)";
                        meta[right_i].reason = meta[i].reason;
                        span_assigned.insert(i);
                        span_assigned.insert(right_i);
                        continue;
                    }
                } else if (IsNameShape(tokens[i], min_len) && rtf[18] > 0.5f && !HasPunctLabelBoundary(tokens[right_i].text) && StartsWithUpperAlpha(clean_words[right_i]) && !UIStopwords().count(low_words[right_i])) {
                    nf[15] = 1.0f; rnf[15] = 1.0f; nf[4] = 0.0f;
                    meta[i].forced_type = impl_->auto_promote_truncated ? "FULL_NAME" : "AMBIGUOUS_NAME";
                    meta[i].pair_with = right_i;
                    meta[right_i].forced_type = "NONE";
                    meta[i].reason = impl_->auto_promote_truncated
                        ? "Abgek\u00FCrzter Name (AppData-Regel: auto-schw\u00E4rzen)"
                        : "Vorname + abgek\u00FCrzter Nachname (Pr\u00FCfung)";
                    meta[right_i].reason = meta[i].reason;
                    span_assigned.insert(i);
                    span_assigned.insert(right_i);
                    continue;
                }
            }

            // 4. Direct Name Sequence: "Vorname [von/van/de/zu] Nachname" (strictly structural, run_len < 4 guard)
            if (tf[22] == 0.0f && IsFlexibleNameToken(tokens[i], min_len) && right_i >= 0 && gap_r >= 0 && gap_r <= max_adj &&
                tokens[i].block_id == tokens[right_i].block_id && !span_assigned.count(right_i)) {
                float* rtf = &tok_feats[right_i * 24];
                float* rnf = &nbr_feats[right_i * 16];

                // Handle "Vorname von/van der/de la/da/zu Nachname" (multi-word nobiliary particles)
                if (IsNameParticle(low_words[right_i]) && is_plain_lowercase_word(right_i)) {
                    std::vector<int> pspan = { i, right_i };
                    size_t q = pos + 2;
                    while (q < idxs.size() && pspan.size() < 4 && IsNameParticle(low_words[idxs[q]]) && is_plain_lowercase_word(idxs[q]) &&
                           tokens[idxs[q]].block_id == tokens[i].block_id && tokens[idxs[q]].x - tokens[pspan.back()].x2() <= max_adj) {
                        pspan.push_back(idxs[q]);
                        ++q;
                    }
                    if (q < idxs.size()) {
                        int t2 = idxs[q];
                        int g2 = tokens[t2].x - tokens[pspan.back()].x2();
                        bool pgate = !ner_ok || std::max(per_of(i), per_of(t2)) >= 0.4f;
                        if (pgate && tokens[t2].block_id == tokens[i].block_id && g2 >= 0 && g2 <= max_adj && !span_assigned.count(t2) &&
                            IsFlexibleNameToken(tokens[t2], min_len)) {
                            pspan.push_back(t2);
                            commit_person_span(pspan, "FULL_NAME", "Vollst\u00E4ndiger Name mit Namenszusatz");
                            continue;
                        }
                    }
                }

                float dual = std::max(tf[5], rtf[5]);
                // Only pair when contiguous TitleCase/Upper run is a 2-3 token name phrase. German capitalises every noun,
                // so with the NER loaded a free-text pair additionally needs contrastive PER evidence ('Zwei Spalten' -> O).
                const bool in_person_col = false;
                bool has_sort_prefix = (left_i >= 0 && (is_all_digits(left_i) || IsSortOrCodeToken(clean_words[left_i]) || clean_words[left_i].size() <= 1));
                int blk_words = 0;
                for (int bw_t : idxs) if (tokens[bw_t].block_id == tokens[i].block_id && CountUtf8Letters(clean_words[bw_t]) >= 2) ++blk_words;
                bool aligned_list_row = false;
                if (blk_words <= 3 && !IsCityOrPlacePrefix(low_words[i]) && !IsCityOrPlacePrefix(low_words[right_i]) &&
                    !IsPlaceholderText(low_words[i]) && !IsPlaceholderText(low_words[right_i])) {
                    int x_peers = 0;
                    for (int olid : ordered_lids) {
                        if (olid == lid) continue;
                        for (int ot : lines[olid]) {
                            if (std::abs(tokens[ot].x - tokens[i].x) <= 24 && CountUtf8Letters(clean_words[ot]) >= 2 && StartsWithUpperAlpha(clean_words[ot])) {
                                ++x_peers;
                                break;
                            }
                        }
                        if (x_peers >= 2) { aligned_list_row = true; break; }
                    }
                }
                bool ner_gate = true;
                if (ner_ok && dual < 0.7f) {
                    float pa = per_of(i), pb = per_of(right_i);
                    float max_og = std::max(ner_skip[i] ? 0.0f : ner[i].org, ner_skip[right_i] ? 0.0f : ner[right_i].org);
                    float max_lc = std::max(ner_skip[i] ? 0.0f : ner[i].loc, ner_skip[right_i] ? 0.0f : ner[right_i].loc);
                    float sb = impl_->ner_sensitivity_bias;
                    ner_gate = (std::min(pa, pb) >= std::max(0.14f, 0.3f - sb) && (pa + pb) * 0.5f >= std::max(0.32f, 0.5f - sb) && (per_margin(i) + per_margin(right_i)) * 0.5f >= 0.2f - 0.5f * sb) ||
                               (std::max(pa, pb) >= std::max(0.45f, 0.62f - sb) && orgloc_of(i) < 0.25f && orgloc_of(right_i) < 0.25f && (pa + pb) * 0.5f >= std::max(0.28f, 0.38f - 0.5f * sb)) ||
                               (has_sort_prefix && std::max(pa, pb) >= 0.35f && max_og < 0.42f && max_lc < 0.42f) ||
                               (aligned_list_row && std::max(pa, pb) >= 0.78f && std::max(per_margin(i), per_margin(right_i)) >= 0.52f && max_og < 0.45f && max_lc < 0.45f);
                } else if (ner_ok) {
                    float pa = per_of(i), pb = per_of(right_i);
                    ner_gate = (std::max(pa, pb) >= 0.16f && (pa + pb) >= 0.22f);
                }
                // Clipped surname at end of row after a compound hyphenated/underscored given name ('Mark-Peter Ja', 'Mark_Peter JA')
                bool is_compound_given = clean_words[i].find_first_of("-_") != std::string::npos && CountUtf8Letters(clean_words[i]) >= 5;
                // with the person model loaded a sort prefix alone is no evidence ('Zeiterfassung — Musterwerke ERP' in a title bar)
                bool right_is_clipped_surname = (pos + 1 == idxs.size() - 1) &&
                    (is_compound_given || (ner_ok && per_of(i) >= 0.68f && per_margin(i) >= 0.40f) ||
                     (has_sort_prefix && (!ner_ok || per_of(i) >= 0.3f))) &&
                    StartsWithUpperAlpha(clean_words[right_i]) &&
                    CountUtf8Letters(clean_words[right_i]) >= 2 && CountUtf8Letters(clean_words[right_i]) <= 3 &&
                    !IsSortOrCodeToken(clean_words[right_i]) && !IsLegalFormToken(tokens[right_i].text, low_words[right_i]) &&
                    low_words[right_i] != "und" && low_words[right_i] != "oder" && low_words[right_i] != "von";
                // a trailing comma on the LAST token of 'First Last,' is a clause end, not a 'Last, First' inversion;
                // after a person word it closes this name ('Rafael Vogel, Lena')
                bool r_comma_ok = tok_feats[right_i * 24 + 22] == 0.0f ||
                    (pos + 2 >= idxs.size() || !IsFlexibleNameToken(tokens[idxs[pos + 2]], min_len)) ||
                    is_person_word(i);
                // 'Danke Yusuf! Und danke': an exclamation or question mark ends the name (a period may belong to an initial)
                if ((!closes_sentence(i) && ner_gate && IsFlexibleNameToken(tokens[right_i], min_len) && r_comma_ok && (run_len_at[pos] < 4 || in_person_col)) ||
                    right_is_clipped_surname) {
                    std::vector<int> block_name_span = { i, right_i };
                    if (pos + 2 < idxs.size()) {
                        int t2 = idxs[pos + 2];
                        int g2 = tokens[t2].x - tokens[right_i].x2();
                        // no third word after a period ('Birte Albrecht. Bitte …'), and the model must see a person in it
                        bool second_ends_sentence = !tokens[right_i].text.empty() && tokens[right_i].text.back() == '.';
                        if (tokens[t2].block_id == tokens[i].block_id && g2 >= 0 && g2 <= max_adj &&
                            tok_feats[t2 * 24 + 22] == 0.0f && !second_ends_sentence && (!ner_ok || per_of(t2) >= 0.3f) &&
                            ((IsFlexibleNameToken(tokens[t2], min_len) && (run_len_at[pos] == 3 || in_person_col)) ||
                             (pos + 2 == idxs.size() - 1 && StartsWithUpperAlpha(clean_words[t2]) &&
                              CountUtf8Letters(clean_words[t2]) >= 2 && CountUtf8Letters(clean_words[t2]) <= 3 &&
                              !IsSortOrCodeToken(clean_words[t2]) && !IsLegalFormToken(tokens[t2].text, low_words[t2])))) {
                            block_name_span.push_back(t2);
                        }
                    }

                    if (block_name_span.size() == 2 && dual >= 0.7f) {
                        nf[11] = dual; rnf[11] = dual; nf[4] = 0.0f;
                        meta[i].forced_type = "AMBIGUOUS_NAME";
                        meta[i].pair_with = right_i;
                        meta[right_i].forced_type = "NONE";
                        meta[i].reason = "Doppeldeutiges Wortpaar '" + clean_words[i] + " " + clean_words[right_i] + "'";
                        meta[right_i].reason = meta[i].reason;
                        span_assigned.insert(i);
                        span_assigned.insert(right_i);
                        continue;
                    }
                    if (block_name_span.size() == 2 && (rtf[18] > 0.5f || tokens[right_i].confidence < 0.65f)) {
                        nf[15] = 1.0f; rnf[15] = 1.0f; nf[4] = 0.0f;
                        meta[i].forced_type = impl_->auto_promote_truncated ? "FULL_NAME" : "AMBIGUOUS_NAME";
                        meta[i].pair_with = right_i;
                        meta[right_i].forced_type = "NONE";
                        meta[i].reason = "Abgek\u00FCrzter oder unsicherer Nachname (Pr\u00FCfung)";
                        meta[right_i].reason = meta[i].reason;
                        span_assigned.insert(i);
                        span_assigned.insert(right_i);
                        continue;
                    }
                    nf[1] = 0.92f;
                    rnf[0] = 0.92f;
                    tf[3] = 0.92f;
                    rtf[4] = 0.92f;
                    nf[4] = 0.0f;
                    meta[i].forced_type = "FULL_NAME";
                    meta[i].span_tokens = block_name_span;
                    meta[i].reason = in_person_col ? "Name in Personen-Tabellenspalte" : "Vollst\u00E4ndiger Vor- & Nachname (Struktur)";
                    for (size_t k = 1; k < block_name_span.size(); ++k) meta[block_name_span[k]].forced_type = "NONE";
                    for (int sid : block_name_span) span_assigned.insert(sid);
                    continue;
                }
            }

            // 5. Wide intra-block gap between two clean unassigned name-shaped tokens (never cross separate table blocks!)
            bool wide_ner_gate = !ner_ok || (right_i >= 0 && per_of(i) >= 0.5f && per_of(right_i) >= 0.5f &&
                                             per_margin(i) >= 0.2f && per_margin(right_i) >= 0.2f);
            if (wide_ner_gate && right_i >= 0 && !span_assigned.count(right_i) && tokens[i].block_id == tokens[right_i].block_id &&
                gap_r > max_adj && gap_r <= 145 && !paired_form_first.count(i) && !paired_form_last.count(right_i) &&
                IsNameShape(tokens[i], min_len) && IsNameShape(tokens[right_i], min_len) && run_len_at[pos] < 4) {
                nf[10] = 1.0f; nbr_feats[right_i * 16 + 10] = 1.0f;
                meta[i].forced_type = impl_->auto_promote_wide_gap ? "FULL_NAME" : "AMBIGUOUS_NAME";
                meta[i].pair_with = right_i;
                meta[right_i].forced_type = "NONE";
                meta[i].reason = "Tabellen-/Spaltenabstand zwischen m\u00F6glichen Namen";
                meta[right_i].reason = meta[i].reason;
                span_assigned.insert(i);
                span_assigned.insert(right_i);
            }
        }
    }

    // 5b. Avatar rows whose first name the OCR destroyed ('p p#ra Nowak'): an avatar
    //     initial, one damaged word and a clean surname on one printed row. The strict
    //     pair shapes cannot claim a damaged first name, so the surname would stay
    //     readable. The initial is located by geometry, not engine line ids: the row
    //     band is seeded at its smallest cy, so a 1px artefact token can push the
    //     initial into the neighbouring engine row while the printed row is one.
    //     AMBIGUOUS (manual review) - the same never-silent treatment as the
    //     preposition person slots.
    auto damaged_name_word = [&](const PS_Token& t) -> bool {
        // 'p#ra' for 'Petra', 'Toma=' for 'Tomasz': exactly one alien character among
        // letters, no digits, and not a clean name shape - so a hyphenated first name
        // ('Anna-Lena') or an undamaged UI word ('Monate') never counts as damaged.
        std::string raw = t.text;
        while (!raw.empty() && std::isspace(static_cast<unsigned char>(raw.back()))) raw.pop_back();
        size_t b = 0;
        while (b < raw.size() && std::isspace(static_cast<unsigned char>(raw[b]))) ++b;
        raw = raw.substr(b);
        if (raw.size() < 3) return false;
        int wlen = MultiByteToWideChar(CP_UTF8, 0, raw.data(), static_cast<int>(raw.size()), nullptr, 0);
        if (wlen <= 0) return false;
        std::wstring ws(static_cast<size_t>(wlen), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, raw.data(), static_cast<int>(raw.size()), ws.data(), wlen);
        std::vector<WORD> ctypes(static_cast<size_t>(wlen), 0);
        if (!GetStringTypeW(CT_CTYPE1, ws.data(), wlen, ctypes.data())) return false;
        int non_alpha = 0;
        for (int ci = 0; ci < wlen; ++ci) {
            if ((ctypes[ci] & C1_DIGIT) != 0) return false;
            if ((ctypes[ci] & C1_ALPHA) == 0) ++non_alpha;
        }
        return non_alpha == 1 && !IsNameShape(t, impl_->min_name_letters);
    };
    auto avatar_initial_left_of = [&](int j) -> int {
        // Rightmost initial left of the damaged word within one printed row: same
        // block, cy within 14px, x-gap at most max(28, 2.2*h) - the same row
        // tolerance the pair rules use, without relying on engine line ids.
        int best = -1;
        for (size_t ti = 0; ti < tokens.size(); ++ti) {
            if (tokens[ti].block_id != tokens[j].block_id) continue;
            if (std::fabs(tokens[ti].cy() - tokens[j].cy()) > 14.0f) continue;
            int gap = tokens[j].x - tokens[ti].x2();
            if (gap < 0 || gap > std::max(28, static_cast<int>(std::lround(tokens[j].h * 2.2)))) continue;
            if (tok_feats[ti * 24 + 2] > 0.5f && (best < 0 || tokens[ti].x2() > tokens[best].x2())) best = static_cast<int>(ti);
        }
        return best;
    };
    for (size_t li = 0; li < ordered_lids.size(); ++li) {
        const std::vector<int>& idxs = lines[ordered_lids[li]];
        for (size_t pos = 0; pos + 1 < idxs.size(); ++pos) {
            int j = idxs[pos], k = idxs[pos + 1];
            bool unclaimed_pair = true;
            for (int t : { j, k }) {
                if (span_assigned.count(t) || !meta[t].forced_type.empty() || meta[t].pair_with != -1) unclaimed_pair = false;
            }
            if (!unclaimed_pair || !damaged_name_word(tokens[j]) || !IsNameShape(tokens[k], impl_->min_name_letters)) continue;
            int av = avatar_initial_left_of(j);
            if (av < 0) continue;
            nbr_feats[j * 16 + 15] = 1.0f;
            const std::string reason = "Avatar initial + damaged first name + surname (manual review)";
            meta[av].reason = reason;
            meta[j].reason = reason;
            meta[k].reason = reason;
            meta[av].span_tokens = { av, j, k };
            meta[av].forced_type = "AMBIGUOUS_NAME";
            span_assigned.insert(av);
            span_assigned.insert(j);
            span_assigned.insert(k);
        }
    }

    // 6. Header-less multi-column alignment: only for PER-dominant tokens (contrastive NER) outside typed tables.
    //    Without NER evidence x-aligned TitleCase words (products, cities, weekdays) would flood a grid.
    if (ner_ok) {
        struct CandEntry { int row_idx; int tok_idx; int x1; int cx; };
        std::vector<CandEntry> all_cands;
        for (size_t li = 0; li < ordered_lids.size(); ++li) {
            for (int i : lines[ordered_lids[li]]) {
                if (!span_assigned.count(i) && meta[i].forced_type.empty() &&
                    IsNameShape(tokens[i], impl_->min_name_letters) &&
                    nbr_feats[i * 16 + 4] < 0.5f && tok_feats[i * 24 + 22] < 0.5f &&
                    (tok_table[i] < 0 || tok_kind[i] == COL_UNTYPED) &&
                    per_of(i) >= std::max(0.38f, 0.6f - impl_->ner_sensitivity_bias) &&
                    per_margin(i) >= std::max(0.18f, 0.3f - 0.5f * impl_->ner_sensitivity_bias)) {
                    all_cands.push_back({ static_cast<int>(li), i, tokens[i].x, static_cast<int>(std::round(tokens[i].x + 0.5f * tokens[i].w)) });
                }
            }
        }

        // Cluster vertically aligned X-columns appearing across >= 2 distinct rows
        struct ColCluster { int rep_x; int rep_cx; std::vector<size_t> members; };
        std::vector<ColCluster> cols;
        for (size_t ci = 0; ci < all_cands.size(); ++ci) {
            bool placed = false;
            for (auto& col : cols) {
                if (std::abs(all_cands[ci].x1 - col.rep_x) <= 46 || std::abs(all_cands[ci].cx - col.rep_cx) <= 46) {
                    col.members.push_back(ci);
                    placed = true;
                    break;
                }
            }
            if (!placed) cols.push_back({ all_cands[ci].x1, all_cands[ci].cx, { ci } });
        }

        // Map each candidate token index -> valid multi-row column id (>= 2 distinct rows)
        std::unordered_map<int, int> tok_to_col;
        int valid_cols = 0;
        for (size_t k = 0; k < cols.size(); ++k) {
            std::unordered_set<int> rset;
            for (size_t m : cols[k].members) rset.insert(all_cands[m].row_idx);
            if (rset.size() >= 2) {
                ++valid_cols;
                for (size_t m : cols[k].members) tok_to_col[all_cands[m].tok_idx] = static_cast<int>(k);
            }
        }

        if (valid_cols >= 2) {
            std::map<std::pair<int, int>, int> pair_counts;
            for (size_t li = 0; li < ordered_lids.size(); ++li) {
                std::vector<int> row_col_toks;
                std::vector<int> row_cols_vec;
                std::unordered_set<int> row_cols_seen;
                for (int i : lines[ordered_lids[li]]) {
                    auto it = tok_to_col.find(i);
                    if (it != tok_to_col.end()) {
                        row_col_toks.push_back(i);
                        if (row_cols_seen.insert(it->second).second) row_cols_vec.push_back(it->second);
                    }
                }
                if (row_cols_seen.size() >= 2 && row_col_toks.size() >= 2) {
                    for (size_t a = 0; a < row_cols_vec.size(); ++a) {
                        for (size_t b = a + 1; b < row_cols_vec.size(); ++b) {
                            int c1 = std::min(row_cols_vec[a], row_cols_vec[b]);
                            int c2 = std::max(row_cols_vec[a], row_cols_vec[b]);
                            ++pair_counts[{ c1, c2 }];
                        }
                    }
                    // Pair every column-aligned name token on this row (each gets its own cell box so middle columns remain readable)
                    for (int tidx : row_col_toks) {
                        if (span_assigned.count(tidx)) continue;
                        span_assigned.insert(tidx);
                        meta[tidx].forced_type = "FULL_NAME";
                        meta[tidx].span_tokens = { tidx };
                        meta[tidx].reason = "Tabellen-Spaltenpaar (abstandsunabh\u00E4ngig)";
                    }
                }
            }
            // Structural Column-Pair Completion: if two X-columns co-occur as confirmed PER pairs across >= 2 rows
            // (e.g. 'Nachname | Vorname' in DIGI-SOLUTION-ONE when header was cropped or missed), any other row with
            // clean non-vetoed NameShape tokens at those exact two X-columns is also a person row ('Maagk | Lara', 'Nißen | Melina')
            for (const auto& kv : pair_counts) {
                if (kv.second < 2) continue;
                int xA = cols[kv.first.first].rep_x;
                int xB = cols[kv.first.second].rep_x;
                if (xA > xB) std::swap(xA, xB);
                for (size_t li = 0; li < ordered_lids.size(); ++li) {
                    const auto& ridxs = lines[ordered_lids[li]];
                    std::vector<int> tokA, tokB;
                    for (int i : ridxs) {
                        if (tok_table[i] >= 0 && tok_kind[i] != COL_UNTYPED) continue;
                        if (name_blocked[i] || IsSortOrCodeToken(clean_words[i])) continue;
                        if (std::abs(tokens[i].x - xA) <= 36 && IsFlexibleNameToken(tokens[i], 2)) tokA.push_back(i);
                        else if (std::abs(tokens[i].x - xB) <= 36 && IsFlexibleNameToken(tokens[i], 2)) tokB.push_back(i);
                    }
                    if (!tokA.empty() && !tokB.empty()) {
                        std::string whyA, whyB;
                        if (span_veto(tokA, whyA, 0) || span_veto(tokB, whyB, 0)) continue;
                        for (int ta : tokA) {
                            if (span_assigned.count(ta)) continue;
                            span_assigned.insert(ta);
                            meta[ta].forced_type = "FULL_NAME";
                            meta[ta].span_tokens = { ta };
                            meta[ta].reason = "Spaltenpaar-Struktur (Nachname + Vorname)";
                        }
                        for (int tb_i : tokB) {
                            if (span_assigned.count(tb_i)) continue;
                            span_assigned.insert(tb_i);
                            meta[tb_i].forced_type = "FULL_NAME";
                            meta[tb_i].span_tokens = { tb_i };
                            meta[tb_i].reason = "Spaltenpaar-Struktur (Nachname + Vorname)";
                        }
                    }
                }
            }
        }
    }

    // 7. Line-wrapped First Name + Last Name across two consecutive rows. Only isolated single-token cells qualify
    //    (never a heading word + the next prose line like 'Variante' / 'Nur'), and with NER both need PER evidence.
    auto isolated_in_block = [&](int ti) {
        for (int o : lines[tokens[ti].line_id]) {
            if (o != ti && tokens[o].block_id == tokens[ti].block_id) return false;
        }
        return true;
    };
    for (size_t li = 0; li + 1 < ordered_lids.size(); ++li) {
        const auto& ra = lines[ordered_lids[li]];
        const auto& rb = lines[ordered_lids[li + 1]];
        for (int ia : ra) {
            if (span_assigned.count(ia) || !IsNameShape(tokens[ia], impl_->min_name_letters)) continue;
            if (!isolated_in_block(ia) || (tok_table[ia] >= 0 && tok_kind[ia] != COL_UNTYPED)) continue;
            float* tf_a = &tok_feats[ia * 24];
            float* nf_a = &nbr_feats[ia * 16];
            if (nf_a[1] > 0.0f || nf_a[4] > 0.0f || nf_a[6] > 0.0f || nf_a[8] > 0.0f || nf_a[9] > 0.0f || tf_a[22] > 0.0f || meta[ia].pair_with >= 0) continue;
            for (int ib : rb) {
                if (span_assigned.count(ib) || !IsNameShape(tokens[ib], impl_->min_name_letters)) continue;
                if (!isolated_in_block(ib) || (tok_table[ib] >= 0 && tok_kind[ib] != COL_UNTYPED)) continue;
                if (ner_ok && !(per_of(ia) + per_of(ib) >= 0.9f && per_margin(ia) >= 0.2f && per_margin(ib) >= 0.2f)) continue;
                float* nf_b = &nbr_feats[ib * 16];
                if (nf_b[5] > 0.0f || nf_b[0] > 0.0f || nf_b[8] > 0.0f || meta[ib].pair_with >= 0) continue;
                int dy = tokens[ib].y - tokens[ia].y2();
                if (dy >= 0 && dy <= std::max(24, static_cast<int>(1.8f * tokens[ia].h)) && std::abs(tokens[ib].x - tokens[ia].x) <= 45) {
                    bool is_vertical_menu = false;
                    if (li + 2 < ordered_lids.size()) {
                        for (int ic : lines[ordered_lids[li + 2]]) {
                            int dy2 = tokens[ic].y - tokens[ib].y2();
                            if (dy2 >= 0 && dy2 <= std::max(28, static_cast<int>(2.0f * tokens[ib].h)) &&
                                std::abs(tokens[ic].x - tokens[ib].x) <= 20 && IsTitleCase(clean_words[ic])) {
                                is_vertical_menu = true;
                                break;
                            }
                        }
                    }
                    if (!is_vertical_menu) {
                        nf_a[8] = 1.0f; nf_b[8] = 1.0f;
                        tf_a[3] = 0.92f; tok_feats[ib * 24 + 4] = 0.92f;
                        meta[ia].forced_type = "FULL_NAME";
                        meta[ia].pair_with = ib;
                        meta[ib].forced_type = "NONE";
                        meta[ia].reason = "Mehrzeiliger Vor- & Nachname";
                        meta[ib].reason = meta[ia].reason;
                        span_assigned.insert(ia);
                        span_assigned.insert(ib);
                        break;
                    }
                }
            }
        }
    }

    // 8. System-1 AI Decision NER (computed above in Stage 2a, contrastive) + Update-Resilient One-Way Hash DB
    std::vector<float> ner_per;
    if (ner_ok) {
        ner_per.resize(n, 0.0f);
        for (size_t i = 0; i < n; ++i) ner_per[i] = per_of(static_cast<int>(i));
    }
    auto alpha_low_key = [&](int ti) -> std::string {
        std::string an = CleanLfmAlphaToken(tokens[ti].text);
        if (an.empty() || CountUtf8Letters(an) < 2) return "";
        return ToLower(an);
    };
    // One-way hash lookup: current key, Cleaned LFM alpha fallback ('00001-Müller' -> 'müller'), legacy key, plus folded keys for names
    auto hash_in = [&](const std::unordered_set<std::string>& db, int ti) {
        if (db.empty()) return false;
        if (db.count(impl_->NameHash(low_words[ti]))) return true;
        std::string legacy = LegacyNormalizeKey(clean_words[ti]);
        if (!legacy.empty() && legacy != low_words[ti] && db.count(impl_->NameHash(legacy)) > 0) return true;
        std::string akey = alpha_low_key(ti);
        if (!akey.empty() && akey != low_words[ti] && db.count(impl_->NameHash(akey)) > 0) return true;
        if (&db == &impl_->learned_name_hashes || &db == &impl_->legacy_name_hashes) {
            for (const auto& fk : FoldedNameLookupKeys(clean_words[ti], low_words[ti])) {
                if (db.count(impl_->NameHash(fk)) > 0) return true;
            }
            if (!akey.empty()) {
                for (const auto& fk : FoldedNameLookupKeys(CleanLfmAlphaToken(tokens[ti].text), akey)) {
                    if (db.count(impl_->NameHash(fk)) > 0) return true;
                }
            }
        }
        return false;
    };
    auto ocr_hash_in_name = [&](int ti) {
        if (impl_->learned_name_hashes.empty() && impl_->legacy_name_hashes.empty()) return false;
        std::string ok = OcrConfusionAlphaKey(tokens[ti].text);
        return !ok.empty() && impl_->learned_name_hashes.count(impl_->NameHash(ok)) > 0;
    };

    // 8a. Apply user-learned One-Way Hash DB (%APPDATA%\PrivateShot\privateshot_heuristics.json, zero plaintext names stored)
    if (!impl_->learned_safe_hashes.empty() || !impl_->learned_name_hashes.empty() || !impl_->legacy_safe_hashes.empty() || !impl_->legacy_name_hashes.empty()) {
        // First match multi-token learned name spans across adjacent tokens, table columns, and 1-token middle separators/initials
        if (!impl_->learned_name_hashes.empty() || !impl_->legacy_name_hashes.empty()) {
            auto collect_keys = [&](int ti) {
                std::vector<std::string> ks;
                auto add_k = [&](const std::string& k) {
                    if (!k.empty() && std::find(ks.begin(), ks.end(), k) == ks.end()) ks.push_back(k);
                };
                if (!low_words[ti].empty() && CountUtf8Letters(clean_words[ti]) >= 2) add_k(low_words[ti]);
                for (const auto& fk : FoldedNameLookupKeys(clean_words[ti], low_words[ti])) add_k(fk);
                std::string ak = alpha_low_key(ti);
                if (!ak.empty()) {
                    add_k(ak);
                    for (const auto& fk : FoldedNameLookupKeys(CleanLfmAlphaToken(tokens[ti].text), ak)) add_k(fk);
                }
                add_k(OcrConfusionAlphaKey(tokens[ti].text));
                return ks;
            };
            auto already_multi_name = [&](int ti) {
                return meta[ti].forced_type == "FULL_NAME" &&
                       (meta[ti].span_tokens.size() >= 2 || meta[ti].pair_with >= 0);
            };
            for (int lid : ordered_lids) {
                const auto& idxs = lines[lid];
                for (size_t pos = 0; pos + 1 < idxs.size(); ++pos) {
                    int ia = idxs[pos];
                    if (already_multi_name(ia) || meta[ia].forced_type == "NONE") continue;
                    auto ks_a = collect_keys(ia);
                    if (ks_a.empty()) continue;

                    size_t matched_skip = 0;
                    for (size_t skip = 1; skip <= 2 && pos + skip < idxs.size(); ++skip) {
                        if (skip == 2) {
                            int im = idxs[pos + 1];
                            if (!(clean_words[im].empty() || CountUtf8Letters(clean_words[im]) <= 2 || IsInitialToken(tokens[im].text))) {
                                continue;
                            }
                        }
                        int ib = idxs[pos + skip];
                        if (already_multi_name(ib) || meta[ib].forced_type == "NONE") continue;
                        auto ks_b = collect_keys(ib);
                        if (ks_b.empty()) continue;
                        int ref_h = std::max(10, std::max(tokens[ia].h, tokens[ib].h));
                        int max_g = std::max(320, static_cast<int>(std::round(ref_h * std::max(impl_->adj_gap_multiplier * 4.0f, 14.0f))));
                        if (tokens[ib].x - tokens[ia].x2() > max_g) continue;

                        bool pair_hit = false;
                        for (const auto& ka : ks_a) {
                            for (const auto& kb : ks_b) {
                                if (impl_->learned_name_hashes.count(impl_->NameHash(ka + "_" + kb)) > 0) {
                                    pair_hit = true;
                                    break;
                                }
                            }
                            if (pair_hit) break;
                        }
                        if (pair_hit) {
                            meta[ia].forced_type = "FULL_NAME";
                            meta[ia].span_tokens = { ia, ib };
                            if (skip == 2 && CountUtf8Letters(clean_words[idxs[pos + 1]]) >= 1) {
                                meta[ia].span_tokens = { ia, idxs[pos + 1], ib };
                                meta[idxs[pos + 1]].forced_type = "NONE";
                                meta[idxs[pos + 1]].span_tokens = { idxs[pos + 1] };
                                span_assigned.insert(idxs[pos + 1]);
                            }
                            meta[ia].pair_with = -1;
                            meta[ia].reason = "Gelernte Hash-Regel (manuell best\u00E4tigter Name)";
                            meta[ib].forced_type = "NONE";
                            meta[ib].span_tokens = { ib };
                            meta[ib].pair_with = -1;
                            span_assigned.insert(ia);
                            span_assigned.insert(ib);
                            matched_skip = skip;
                            break;
                        }
                    }
                    if (matched_skip > 0) pos += matched_skip;
                }
            }
        }

        for (size_t i = 0; i < n; ++i) {
            const std::string& cw = clean_words[i];
            const std::string& lw = low_words[i];
            std::string an = CleanLfmAlphaToken(tokens[i].text);
            std::string alw = an.empty() ? "" : ToLower(an);
            if ((cw.empty() || CountUtf8Letters(cw) < 2) && CountUtf8Letters(an) < 2) continue;
            if (UIStopwords().count(lw) || (!alw.empty() && UIStopwords().count(alw))) continue;
            const float* tf = &tok_feats[i * 24];
            if (tf[9] > 0.5f || tf[10] > 0.5f || tf[11] > 0.5f || tf[12] > 0.5f || tf[13] > 0.5f || tf[16] > 0.5f) continue;

            if (hash_in(impl_->learned_safe_hashes, static_cast<int>(i))) {
                if (meta[i].forced_type == "AMBIGUOUS_NAME" || meta[i].forced_type == "SAFE_FIRST_NAME_ONLY" ||
                    meta[i].forced_type == "CUSTOM_PATTERN_REGEX" || meta[i].forced_type.empty()) {
                    meta[i].forced_type = "SAFE_FIRST_NAME_ONLY";
                    meta[i].reason = "Gelernte Hash-Regel: Als sicher gemerkt";
                    nbr_feats[i * 16 + 0] = 0.0f;
                    nbr_feats[i * 16 + 1] = 0.0f;
                    nbr_feats[i * 16 + 8] = 0.0f;
                    span_assigned.insert(static_cast<int>(i));
                } else if (meta[i].forced_type == "FULL_NAME") {
                    std::vector<int> check_ids = meta[i].span_tokens;
                    if (meta[i].pair_with >= 0) check_ids.push_back(meta[i].pair_with);
                    if (check_ids.empty()) check_ids.push_back(static_cast<int>(i));
                    bool all_safe = true;
                    for (int tid : check_ids) {
                        if (tid < 0 || tid >= static_cast<int>(n)) continue;
                        if (CountUtf8Letters(clean_words[tid]) < 2 || UIStopwords().count(low_words[tid])) continue;
                        if (!hash_in(impl_->learned_safe_hashes, tid)) {
                            all_safe = false;
                            break;
                        }
                    }
                    if (all_safe) {
                        meta[i].forced_type = "SAFE_FIRST_NAME_ONLY";
                        meta[i].reason = "Gelernte Hash-Regel: Als sicher gemerkt";
                        meta[i].pair_with = -1;
                        nbr_feats[i * 16 + 0] = 0.0f;
                        nbr_feats[i * 16 + 1] = 0.0f;
                        nbr_feats[i * 16 + 8] = 0.0f;
                    }
                }
            } else if (hash_in(impl_->learned_name_hashes, static_cast<int>(i)) || ocr_hash_in_name(static_cast<int>(i))) {
                // Respect the Isolated-First-Name privacy rule ('Hi Vjeko,' / 'Vorname: Vjeko' with blank surname stays SAFE)
                if (isolated_form_first.count(static_cast<int>(i)) || nbr_feats[i * 16 + 4] > 0.5f) continue;
                const std::string& alpha_chk = (CountUtf8Letters(an) >= 2) ? an : cw;
                bool is_prose_lc = false;
                if (!StartsWithUpperAlpha(alpha_chk) && !IsAllUpperNameLetters(alpha_chk) && meta[i].forced_type.empty()) {
                    int blk_words = 0, blk_lc = 0;
                    auto it_l = lines.find(tokens[i].line_id);
                    if (it_l != lines.end()) {
                        for (int ti : it_l->second) {
                            if (tokens[ti].block_id == tokens[i].block_id && CountUtf8Letters(clean_words[ti]) >= 2) {
                                ++blk_words;
                                if (!StartsWithUpperAlpha(clean_words[ti]) && !IsAllUpperNameLetters(clean_words[ti])) ++blk_lc;
                            }
                        }
                    }
                    if (blk_words >= 4 && blk_lc >= 2) is_prose_lc = true;
                }
                if (meta[i].forced_type != "NONE" && meta[i].forced_type != "FULL_NAME" && !is_prose_lc) {
                    meta[i].forced_type = "FULL_NAME";
                    meta[i].reason = "Gelernte Hash-Regel (manuell als sensibel markiert)";
                    if (meta[i].span_tokens.empty()) meta[i].span_tokens = { static_cast<int>(i) };
                    tok_feats[i * 24 + 3] = 0.99f;
                    tok_feats[i * 24 + 4] = 0.99f;
                    nbr_feats[i * 16 + 0] = 1.0f;
                    span_assigned.insert(static_cast<int>(i));
                    // 'Tm Brandt': an upper-case fragment of one or two letters directly in front of the learned
                    // word is a clipped first name or an initial ('J. Weber') and belongs to the same box
                    auto it_l = lines.find(tokens[i].line_id);
                    if (it_l != lines.end()) {
                        const auto& lidx = it_l->second;
                        size_t p = static_cast<size_t>(std::find(lidx.begin(), lidx.end(), static_cast<int>(i)) - lidx.begin());
                        if (p > 0) {
                            int fr = lidx[p - 1];
                            int g = tokens[i].x - tokens[fr].x2();
                            int lim = std::max(28, static_cast<int>(std::round(tokens[fr].h * impl_->adj_gap_multiplier)));
                            if (!span_assigned.count(fr) && meta[fr].forced_type.empty() && tokens[fr].block_id == tokens[i].block_id &&
                                g >= 0 && g <= lim && CountUtf8Letters(clean_words[fr]) >= 1 && CountUtf8Letters(clean_words[fr]) <= 2 &&
                                StartsWithUpperAlpha(clean_words[fr]) && !HasPunctLabelBoundary(tokens[fr].text)) {
                                meta[fr].forced_type = "FULL_NAME";
                                meta[fr].reason = meta[i].reason;
                                meta[fr].span_tokens = { fr, static_cast<int>(i) };
                                meta[i].forced_type = "NONE";
                                meta[i].span_tokens = { static_cast<int>(i) };
                                span_assigned.insert(fr);
                            }
                        }
                    }
                }
            }
        }
    }

    // 8b. System-1 AI Decision Fusion (DistilBERT NER B-PER/I-PER on row context)
    if (ner_per.size() == n) {
        auto is_ner_person_cand = [&](int ti) -> bool {
            if (ti < 0 || ti >= static_cast<int>(n)) return false;
            if (span_assigned.count(ti) || !meta[ti].forced_type.empty()) return false;
            if (isolated_form_first.count(ti) || nbr_feats[ti * 16 + 4] > 0.5f) return false;
            const std::string& cw = clean_words[ti];
            const std::string& lw = low_words[ti];
            if (cw.empty() || CountUtf8Letters(cw) < 2) return false;
            if (UIStopwords().count(lw) || Honorifics().count(lw) || GreetingOrRole().count(lw)) return false;
            if (!tokens[ti].text.empty() && tokens[ti].text.back() == ':') return false;
            if (!StartsWithUpperAlpha(cw) && !IsAllUpperNameLetters(cw)) return false;
            const float* tf = &tok_feats[ti * 24];
            if (tf[9] > 0.5f || tf[10] > 0.5f || tf[11] > 0.5f || tf[12] > 0.5f || tf[13] > 0.5f || tf[16] > 0.5f) return false;
            if (hash_in(impl_->learned_safe_hashes, ti)) return false;
            // contrastive: PER must beat ORG/LOC for this token (cities, companies, products stay unflagged)
            if (ner_skip[ti] || orgloc_of(ti) >= per_of(ti)) return false;
            return true;
        };
        auto is_nobiliary_particle = [&](int ti) -> bool {
            if (ti < 0 || ti >= static_cast<int>(n) || span_assigned.count(ti) || !meta[ti].forced_type.empty()) return false;
            const std::string& lw = low_words[ti];
            return lw == "van" || lw == "von" || lw == "der" || lw == "den" || lw == "de" ||
                   lw == "la" || lw == "el" || lw == "al" || lw == "bin" || lw == "da";
        };

        for (int lid : ordered_lids) {
            const auto& idxs = lines[lid];
            // Step 1: Adjacent DistilBERT PER spans (e.g. "Tanaka Kenji", "Sahin, Mehmet", "Lukasz Kowalczyk", "Jan van Berg")
            for (size_t pos = 0; pos + 1 < idxs.size(); ++pos) {
                int ia = idxs[pos];
                if (!is_ner_person_cand(ia)) continue;
                if (closes_sentence(ia)) continue;
                int ib = idxs[pos + 1];

                float max_gap = std::max(46.0f, static_cast<float>(std::max(tokens[ia].h, tokens[ib].h)) * impl_->adj_gap_multiplier * 1.35f);
                if (tokens[ib].x - tokens[ia].x2() > max_gap) continue;

                if (is_nobiliary_particle(ib) && pos + 2 < idxs.size()) {
                    int ic = idxs[pos + 2];
                    float gap_bc = static_cast<float>(tokens[ic].x - tokens[ib].x2());
                    if (is_ner_person_cand(ic) && gap_bc <= max_gap &&
                        !HasNonNameAbstractSuffix(low_words[ia]) && !HasNonNameAbstractSuffix(low_words[ic]) &&
                        ner_per[ia] >= 0.25f && ner_per[ic] >= 0.25f &&
                        (ner_per[ia] >= 0.40f || ner_per[ic] >= 0.40f) && (ner_per[ia] + ner_per[ic] >= 0.90f)) {
                        meta[ia].forced_type = "FULL_NAME";
                        meta[ia].span_tokens = { ia, ib, ic };
                        meta[ia].reason = "KI-Entscheidungsmodell (DistilBERT PER + Namenszusatz)";
                        meta[ib].forced_type = "NONE";
                        meta[ic].forced_type = "NONE";
                        span_assigned.insert(ia); span_assigned.insert(ib); span_assigned.insert(ic);
                        pos += 2;
                        continue;
                    }
                }

                if (!is_ner_person_cand(ib)) continue;
                bool both_per = (ner_per[ia] >= 0.42f && ner_per[ib] >= 0.42f);
                bool strong_pair = (std::max(ner_per[ia], ner_per[ib]) >= 0.68f && std::min(ner_per[ia], ner_per[ib]) >= 0.22f);
                if (both_per || strong_pair) {
                    std::vector<int> span = { ia, ib };
                    if (pos + 2 < idxs.size()) {
                        int ic = idxs[pos + 2];
                        float gap_bc = static_cast<float>(tokens[ic].x - tokens[ib].x2());
                        if (is_ner_person_cand(ic) && gap_bc <= max_gap && ner_per[ic] >= 0.40f) {
                            span.push_back(ic);
                            ++pos;
                        }
                    }
                    meta[ia].forced_type = "FULL_NAME";
                    meta[ia].span_tokens = span;
                    meta[ia].reason = "KI-Entscheidungsmodell (DistilBERT PER-Paar)";
                    for (size_t k = 1; k < span.size(); ++k) meta[span[k]].forced_type = "NONE";
                    for (int sid : span) span_assigned.insert(sid);
                    ++pos;
                }
            }

            // Step 2: Wide/Disparate Table Column DistilBERT PER matches on the same row (must sit in >=2 distinct non-prose blocks!)
            int row_per_hits = 0;
            std::vector<int> wide_per_toks;
            std::unordered_set<int> row_per_blks;
            auto is_nonprose_cell_blk = [&](int blk_id) {
                int wc = 0, lcc = 0;
                for (int t_b : idxs) {
                    if (tokens[t_b].block_id != blk_id) continue;
                    if (CountUtf8Letters(clean_words[t_b]) >= 2) {
                        ++wc;
                        if (is_plain_lowercase_word(t_b) && !IsNameParticle(low_words[t_b])) ++lcc;
                    }
                }
                return wc <= 3 && lcc == 0;
            };
            for (int ti : idxs) {
                if (meta[ti].forced_type == "FULL_NAME" || paired_form_first.count(ti) || paired_form_last.count(ti)) {
                    ++row_per_hits;
                    row_per_blks.insert(tokens[ti].block_id);
                } else if (is_ner_person_cand(ti) && (tok_table[ti] < 0 || tok_kind[ti] == COL_UNTYPED) &&
                           is_nonprose_cell_blk(tokens[ti].block_id) &&
                           ner_per[ti] >= 0.6f && per_margin(ti) >= 0.3f) {
                    wide_per_toks.push_back(ti);
                    row_per_blks.insert(tokens[ti].block_id);
                }
            }
            if (row_per_hits + static_cast<int>(wide_per_toks.size()) >= 2 && row_per_blks.size() >= 2 && !wide_per_toks.empty()) {
                for (int ti : wide_per_toks) {
                    meta[ti].forced_type = "FULL_NAME";
                    meta[ti].span_tokens = { ti };
                    meta[ti].reason = "KI-Entscheidungsmodell (DistilBERT Tabellen-Spaltenpaar)";
                    span_assigned.insert(ti);
                }
            } else if (wide_per_toks.size() == 1 && tok_table[wide_per_toks[0]] >= 0 && tok_kind[wide_per_toks[0]] == COL_UNTYPED &&
                       ner_per[wide_per_toks[0]] >= 0.78f && per_margin(wide_per_toks[0]) >= 0.5f) {
                int ti = wide_per_toks[0];
                meta[ti].forced_type = "AMBIGUOUS_NAME";
                meta[ti].span_tokens = { ti };
                meta[ti].reason = "KI-Entscheidungsmodell (einzelner Name in Tabelle -> Pr\u00FCfung)";
                span_assigned.insert(ti);
            }
        }

        // 8b.3. TreeView & Indented Person-List Sibling Completion:
        // In a TreeView or vertical employee list (with or without leading sort codes '00001' / tree icons '+/-/>/v'),
        // once >= 2 sibling lines at the same X-indentation are confirmed FULL_NAMEs, rescue sibling nodes where one
        // half had rare/clipped spelling (e.g. 'Filzek Peter', 'Heck Roland', 'Seesemann Ina', 'Mark-Peter Ja').
        struct TreeRowInfo {
            int lid = -1;
            int y = 0;
            int anchor_x = -1;
            int line_min_x = -1;
            bool has_prefix = false;
            bool has_comma = false;
            bool has_confirmed_person = false;
            bool has_learned_person = false;
            std::vector<int> alpha_span;
        };
        std::vector<TreeRowInfo> tree_rows;
        tree_rows.reserve(ordered_lids.size());
        auto eff_cw_tok = [&](int ti) -> std::string {
            if (CountUtf8Letters(clean_words[ti]) >= 2) return clean_words[ti];
            std::string an = CleanLfmAlphaToken(tokens[ti].text);
            return (CountUtf8Letters(an) >= 2) ? an : clean_words[ti];
        };
        auto is_tree_glyph_tok = [&](int ti) -> bool {
            if (IsInkToken(tokens[ti])) return tokens[ti].w <= std::max(28, med_h * 2);
            const std::string& rt = tokens[ti].text;
            const std::string& cw = clean_words[ti];
            if (IsSortOrCodeToken(cw)) return true;
            if (cw.empty() && !rt.empty()) return true; // '+', '-', '|', '▸', '▾', '•'
            int lcnt = CountUtf8Letters(cw);
            if (lcnt >= 0 && lcnt <= 1 && !IsInitialToken(rt)) return true;
            return false;
        };
        for (int lid : ordered_lids) {
            const auto& idxs = lines[lid];
            if (idxs.empty()) continue;
            TreeRowInfo tr;
            tr.lid = lid;
            tr.y = tokens[idxs[0]].y;
            tr.line_min_x = tokens[idxs[0]].x;
            size_t p = 0;
            while (p < idxs.size() && is_tree_glyph_tok(idxs[p])) {
                tr.has_prefix = true;
                ++p;
            }
            if (p >= idxs.size()) continue;
            int first_t = idxs[p];
            if (tok_table[first_t] >= 0 && tok_kind[first_t] != COL_UNTYPED && tok_kind[first_t] != COL_PERSON_FULL) continue;
            if (!tr.has_prefix) {
                std::string raw_cw = CleanWord(tokens[first_t].text);
                std::string clean_lfm = CleanLfmAlphaToken(tokens[first_t].text);
                if (clean_words[first_t] != tokens[first_t].text &&
                    (!tokens[first_t].text.empty() && (std::isdigit(static_cast<unsigned char>(tokens[first_t].text[0])) || clean_lfm.size() < raw_cw.size()))) {
                    tr.has_prefix = true;
                } else if (!clean_lfm.empty() && clean_lfm.size() < raw_cw.size()) {
                    tr.has_prefix = true;
                }
            }
            tr.anchor_x = tokens[first_t].x;
            int blk0 = tokens[first_t].block_id;
            int same_blk_words = 0, same_blk_lc = 0;
            for (size_t q = p; q < idxs.size(); ++q) {
                int ti = idxs[q];
                if (tokens[ti].block_id != blk0) break;
                std::string ecw = eff_cw_tok(ti);
                if (CountUtf8Letters(ecw) >= 2) {
                    ++same_blk_words;
                    if (is_plain_lowercase_word(ti) && ecw == clean_words[ti] && !IsNameParticle(low_words[ti])) ++same_blk_lc;
                }
            }
            for (int ti : idxs) {
                if ((tokens[ti].block_id == blk0 ||
                     (same_blk_words <= 2 && same_blk_lc == 0 && tokens[ti].x >= tr.anchor_x &&
                      tokens[ti].x <= tr.anchor_x + std::max(220, med_h * 11))) &&
                    meta[ti].forced_type == "FULL_NAME") {
                    tr.has_confirmed_person = true;
                    if (hash_in(impl_->learned_name_hashes, ti) || ocr_hash_in_name(ti) ||
                        meta[ti].reason.find("Hash-Regel") != std::string::npos) {
                        tr.has_learned_person = true;
                    }
                }
            }
            // Prose sentences / UI captions (5+ words in one block or plain lowercase prose words) are never TreeView person nodes
            int blk2_id = -1;
            if (!tr.has_confirmed_person && same_blk_words <= 4 && same_blk_lc == 0) {
                for (size_t q = p; q < idxs.size() && tr.alpha_span.size() < 4; ++q) {
                    int ti = idxs[q];
                    if (tokens[ti].block_id != blk0) {
                        if (same_blk_words > 2 || tr.alpha_span.size() != 1) break;
                        if (tok_table[ti] >= 0 && tok_kind[ti] != COL_UNTYPED && tok_kind[ti] != COL_PERSON_FULL) break;
                        // Never cross a split-pane gutter from a left TreeView into a right-pane table/panel
                        int cross_gap = tokens[ti].x - tokens[tr.alpha_span.back()].x2();
                        if (cross_gap > std::max(64, med_h * 4)) break;
                        if (blk2_id < 0) blk2_id = tokens[ti].block_id;
                        if (tokens[ti].block_id != blk2_id) break;
                        int b2_words = 0, b2_lc = 0;
                        for (size_t qb = q; qb < idxs.size() && tokens[idxs[qb]].block_id == blk2_id; ++qb) {
                            int tb = idxs[qb];
                            std::string ecwb = eff_cw_tok(tb);
                            if (CountUtf8Letters(ecwb) >= 2) {
                                ++b2_words;
                                if (is_plain_lowercase_word(tb) && ecwb == clean_words[tb] && !IsNameParticle(low_words[tb])) ++b2_lc;
                            }
                        }
                        if (b2_words != 1 || b2_lc > 0) break;
                    }
                    if (name_blocked[ti] || tok_is_header[ti] || hash_in(impl_->learned_safe_hashes, ti)) break;
                    if (!tr.alpha_span.empty()) {
                        int prev_t = tr.alpha_span.back();
                        int gap = tokens[ti].x - tokens[prev_t].x2();
                        int max_g = (tokens[ti].block_id != blk0)
                            ? std::max(64, med_h * 4)
                            : std::max(40, static_cast<int>(std::round(std::max(tokens[prev_t].h, tokens[ti].h) * impl_->adj_gap_multiplier * 1.25f)));
                        if (gap < 0 || gap > max_g) break;
                    }
                    const std::string ecw = eff_cw_tok(ti);
                    const std::string elw = ecw.empty() ? "" : ToLower(ecw);
                    if (!tr.alpha_span.empty() && q + 1 < idxs.size() && IsNameParticle(elw)) {
                        tr.alpha_span.push_back(ti);
                        continue;
                    }
                    int letters = CountUtf8Letters(ecw);
                    if (letters < 2 || UIStopwords().count(elw) || IsPlaceholderText(elw) || IsLegalFormToken(tokens[ti].text, elw)) break;
                    if (!IsTitleCase(ecw) && !IsAllUpperNameLetters(ecw) && !IsTwoUpperPrefixName(ecw)) break;
                    const float* tf = &tok_feats[ti * 24];
                    if (tf[9] > 0.5f || tf[10] > 0.5f || tf[11] > 0.5f || tf[12] > 0.5f || tf[13] > 0.5f || tf[16] > 0.5f) break;
                    tr.alpha_span.push_back(ti);
                }
                while (!tr.alpha_span.empty()) {
                    std::string tail_lw = ToLower(eff_cw_tok(tr.alpha_span.back()));
                    if (!IsNameParticle(tail_lw)) break;
                    tr.alpha_span.pop_back();
                }
                if (tr.alpha_span.size() > 3) tr.alpha_span.resize(3);
            }
            if (p < idxs.size() && !tokens[idxs[p]].text.empty() && tokens[idxs[p]].text.back() == ',') {
                tr.has_comma = true;
            }
            tree_rows.push_back(tr);
        }

        const int tree_pane_x_tol = std::max(84, med_h * 5);
        for (int pass_tr = 0; pass_tr < 2; ++pass_tr) {
        for (size_t idx_r = 0; idx_r < tree_rows.size(); ++idx_r) {
            auto& cand_r = tree_rows[idx_r];
            if (cand_r.has_confirmed_person || cand_r.alpha_span.size() < 2) continue;
            // Count confirmed / prefixed / learned sibling rows at same indent and across parent/child TreeView levels
            int same_indent_siblings = 0;
            int tree_pane_siblings = 0;
            int prefixed_siblings = 0;
            int learned_siblings = 0;
            int comma_confirmed_siblings = 0;
            int total_stack_rows = 0;
            for (size_t j = 0; j < tree_rows.size(); ++j) {
                if (std::abs(tree_rows[j].y - cand_r.y) > std::max(1000, med_h * 55)) continue;
                int dx_anchor = std::abs(tree_rows[j].anchor_x - cand_r.anchor_x);
                bool same_pane_left = (std::abs(cand_r.anchor_x - cand_r.line_min_x) <= tree_pane_x_tol &&
                                       std::abs(tree_rows[j].anchor_x - tree_rows[j].line_min_x) <= tree_pane_x_tol &&
                                       dx_anchor <= tree_pane_x_tol &&
                                       (tree_rows[j].has_prefix || cand_r.has_prefix));
                if (dx_anchor <= 36 || same_pane_left) {
                    if (tree_rows[j].has_confirmed_person || tree_rows[j].alpha_span.size() >= 2) {
                        ++total_stack_rows;
                    }
                    if (j != idx_r && tree_rows[j].has_confirmed_person) {
                        if (dx_anchor <= 36) ++same_indent_siblings;
                        ++tree_pane_siblings;
                        if (tree_rows[j].has_prefix) ++prefixed_siblings;
                        if (tree_rows[j].has_learned_person) ++learned_siblings;
                        if (tree_rows[j].has_comma) ++comma_confirmed_siblings;
                    }
                }
            }
            int confirmed_siblings = (cand_r.has_prefix || prefixed_siblings >= 2 || (same_indent_siblings >= 1 && tree_pane_siblings >= 3))
                ? std::max(same_indent_siblings, tree_pane_siblings)
                : same_indent_siblings;
            bool small_prefixed_crop = (tree_rows.size() <= 3 && cand_r.has_prefix && prefixed_siblings >= 1);
            if (confirmed_siblings < 2 && !small_prefixed_crop && learned_siblings < 1) continue;
            // In a predominantly 'Last, First' comma-formatted TreeView, non-comma rows that are parent-level
            // (less indented than the comma-separated employee rows) OR contain folder markers like '(Mo-Fr)' /
            // digits / short all-caps group codes ('MW3', 'MA', 'UR') are folder headers — never propagate to them,
            // while still rescuing same-indent employee rows where tiny-font OCR dropped the comma (e.g. 'Finke Torben').
            if (!cand_r.has_comma && comma_confirmed_siblings >= 3 &&
                comma_confirmed_siblings * 5 >= confirmed_siblings * 3) {
                bool row_has_folder_marker = false;
                for (int rti : lines[cand_r.lid]) {
                    const std::string& rt = tokens[rti].text;
                    if (rt.find('(') != std::string::npos || rt.find(')') != std::string::npos) {
                        row_has_folder_marker = true;
                        break;
                    }
                    bool has_dig = false;
                    for (unsigned char ch : rt) if (std::isdigit(ch)) { has_dig = true; break; }
                    if (has_dig) { row_has_folder_marker = true; break; }
                    std::string cw = CleanWord(rt);
                    if (cw.size() >= 2 && cw.size() <= 3 && IsAllUpperNameLetters(cw)) {
                        row_has_folder_marker = true;
                        break;
                    }
                }
                int comma_more_indented = 0;
                int comma_same_indent = 0;
                for (size_t j = 0; j < tree_rows.size(); ++j) {
                    if (tree_rows[j].has_confirmed_person && tree_rows[j].has_comma) {
                        if (tree_rows[j].anchor_x >= cand_r.anchor_x + 12) ++comma_more_indented;
                        else if (std::abs(tree_rows[j].anchor_x - cand_r.anchor_x) <= 10) ++comma_same_indent;
                    }
                }
                if (row_has_folder_marker || (comma_more_indented >= 3 && comma_same_indent == 0)) {
                    continue;
                }
            }

            float best_per = 0.0f, max_org = 0.0f, max_loc = 0.0f, sum_org = 0.0f;
            bool has_clean_per_anchor = false;
            for (int ti : cand_r.alpha_span) {
                float pr = per_of(ti);
                float og = (!ner_skip[ti]) ? ner[ti].org : 0.0f;
                float lc = (!ner_skip[ti]) ? ner[ti].loc : 0.0f;
                best_per = std::max(best_per, pr);
                max_org = std::max(max_org, og);
                max_loc = std::max(max_loc, lc);
                sum_org += og;
                if (pr >= 0.32f && pr > std::max(og, lc)) has_clean_per_anchor = true;
            }
            float avg_org = sum_org / static_cast<float>(cand_r.alpha_span.size());

            std::string first_lw_tr = ToLower(eff_cw_tok(cand_r.alpha_span[0]));
            std::string last_lw_tr = ToLower(eff_cw_tok(cand_r.alpha_span.back()));
            // 'Hallo Claudia,' / 'Viele Grüße': a salutation or closing line is not a list entry; Pass B keeps the
            // first name of a greeting green, and a closing holds no name at all
            if (IsSalutationWord(NormalizeUtf8German(eff_cw_tok(cand_r.alpha_span[0])))) continue;
            bool strong_person_stack =
                !IsCityOrPlacePrefix(first_lw_tr) &&
                !HasNonNameAbstractSuffix(first_lw_tr) &&
                !HasNonNameAbstractSuffix(last_lw_tr) &&
                ((confirmed_siblings >= 4 && confirmed_siblings * 5 >= total_stack_rows * 3) ||
                 (cand_r.has_prefix && prefixed_siblings >= 3) ||
                 (best_per >= 0.12f &&
                  ((confirmed_siblings >= 3 && confirmed_siblings * 5 >= total_stack_rows * 3) ||
                   (cand_r.has_prefix && prefixed_siblings >= 2 && confirmed_siblings >= 2) ||
                   (learned_siblings >= 2 && confirmed_siblings * 2 >= total_stack_rows))));

            std::string why;
            if (span_veto(cand_r.alpha_span, why, strong_person_stack ? 0 : 1)) continue;

            if (!strong_person_stack) {
                // Outside a dominant person stack, veto pure cities/companies (e.g. 'Bad Homburg', 'Rotkäppchen Sekt')
                if (max_loc >= 0.55f && best_per < 0.45f) continue;
                if (max_org >= 0.55f && best_per < 0.45f) continue;
            } else if (avg_org >= 0.55f && best_per < 0.25f) {
                continue;
            }

            bool prefixed_tree_match = ((cand_r.has_prefix && prefixed_siblings >= 2 && best_per >= 0.14f) ||
                                        (small_prefixed_crop && best_per >= 0.20f));
            bool indented_per_match = (confirmed_siblings >= 2 &&
                                       (has_clean_per_anchor || (best_per >= 0.22f && max_org < 0.35f && max_loc < 0.35f)));
            bool learned_tree_match = (learned_siblings >= 1 && (cand_r.has_prefix || confirmed_siblings >= 2) &&
                                       (has_clean_per_anchor || (best_per >= 0.18f && max_org < 0.40f && max_loc < 0.40f)));
            if (prefixed_tree_match || indented_per_match || strong_person_stack || learned_tree_match) {
                int head = cand_r.alpha_span[0];
                // Clear any prior SAFE_FIRST_NAME_ONLY / AMBIGUOUS_NAME on individual tokens of this sibling span
                meta[head].forced_type = "FULL_NAME";
                meta[head].span_tokens = cand_r.alpha_span;
                meta[head].pair_with = -1;
                meta[head].reason = "TreeView-Geschwisterknoten (Personenliste)";
                span_assigned.insert(head);
                for (size_t k = 1; k < cand_r.alpha_span.size(); ++k) {
                    int st = cand_r.alpha_span[k];
                    meta[st].forced_type = "NONE";
                    meta[st].span_tokens = { st };
                    meta[st].pair_with = -1;
                    span_assigned.insert(st);
                }
                cand_r.has_confirmed_person = true;
            }
        }
        }

        // Rescue blurred / partially-unread 2-3 token employee leaf rows inside a dominant TreeView person stack
        // (e.g. ['Hoxha,', InkToken], [InkToken, 'Dragana'], ['ABara', 'ml', 'Amend'], ['Sommer.', "n'i,a"]) where
        // at least one word is a clean TitleCase/TwoUpperPrefix name and >= 2 siblings at the exact same leaf indent
        // are already confirmed persons.
        for (auto& cand_r : tree_rows) {
            if (cand_r.has_confirmed_person) continue;
            const auto& idxs = lines[cand_r.lid];
            size_t p = 0;
            // Only skip small <= 22px icon glyphs here — do NOT skip word-sized InkTokens (width >= 26px)!
            while (p < idxs.size()) {
                int ti = idxs[p];
                if (IsInkToken(tokens[ti])) {
                    if (tokens[ti].w <= std::max(22, med_h + 6)) { ++p; continue; }
                    break;
                }
                if (is_tree_glyph_tok(ti)) { ++p; continue; }
                break;
            }
            if (p >= idxs.size()) continue;
            int row_anchor_x = tokens[idxs[p]].x;

            int exact_indent_confirmed = 0;
            int pane_confirmed = 0;
            for (const auto& peer_r : tree_rows) {
                if (peer_r.lid == cand_r.lid || !peer_r.has_confirmed_person) continue;
                if (std::abs(peer_r.y - cand_r.y) > std::max(1000, med_h * 55)) continue;
                if (std::abs(peer_r.anchor_x - row_anchor_x) <= 28) ++exact_indent_confirmed;
                if (std::abs(peer_r.anchor_x - row_anchor_x) <= tree_pane_x_tol) ++pane_confirmed;
            }
            if (exact_indent_confirmed < 1 || (exact_indent_confirmed < 2 && pane_confirmed < 5) || pane_confirmed < 4) continue;

            int blk0 = tokens[idxs[p]].block_id;
            std::vector<int> leaf_span;
            bool bad_leaf = false;
            int clean_name_words = 0;
            for (size_t q = p; q < idxs.size(); ++q) {
                int ti = idxs[q];
                if (tokens[ti].block_id != blk0) break;
                if (name_blocked[ti] || tok_is_header[ti] || hash_in(impl_->learned_safe_hashes, ti)) { bad_leaf = true; break; }
                const std::string& rt = tokens[ti].text;
                if (rt.find('(') != std::string::npos || rt.find(')') != std::string::npos ||
                    rt.find('@') != std::string::npos || (!rt.empty() && rt.back() == ':')) {
                    bad_leaf = true; break;
                }
                bool has_dig = false;
                for (unsigned char ch : rt) if (std::isdigit(ch)) { has_dig = true; break; }
                if (IsSortOrCodeToken(clean_words[ti]) || (has_dig && CountUtf8Letters(CleanLfmAlphaToken(rt)) < 3)) {
                    bad_leaf = true; break;
                }
                if (!leaf_span.empty()) {
                    int gap = tokens[ti].x - tokens[leaf_span.back()].x2();
                    if (gap < 0 || gap > std::max(56, med_h * 4)) break;
                }
                if (!IsInkToken(tokens[ti])) {
                    std::string ecw = eff_cw_tok(ti);
                    std::string elw = ecw.empty() ? "" : NormalizeUtf8German(ecw);
                    if (UIStopwords().count(elw) || IsLegalFormToken(rt, elw) || IsCityOrPlacePrefix(elw) ||
                        HasNonNameAbstractSuffix(elw) || IsPlaceholderText(elw) || IsSalutationWord(elw)) {
                        bad_leaf = true; break;
                    }
                    if (ecw.size() >= 2 && ecw.size() <= 3 && IsAllUpperNameLetters(ecw)) {
                        bad_leaf = true; break; // folder code like 'UR', 'MA'
                    }
                    float max_ol_leaf = (pane_confirmed >= 5 && exact_indent_confirmed >= 2) ? 0.85f : 0.55f;
                    if (CountUtf8Letters(ecw) >= 3 && (IsTitleCase(ecw) || IsTwoUpperPrefixName(ecw)) &&
                        (orgloc_of(ti) < max_ol_leaf || (!rt.empty() && rt.back() == ','))) {
                        ++clean_name_words;
                    }
                }
                leaf_span.push_back(ti);
            }
            if (bad_leaf || leaf_span.size() < 2 || leaf_span.size() > 4 || clean_name_words < 1) continue;
            std::string why_lf;
            if (span_veto(leaf_span, why_lf, 0)) continue;

            int head = -1;
            for (int st : leaf_span) {
                if (!IsInkToken(tokens[st])) { head = st; break; }
            }
            if (head < 0) continue;
            meta[head].forced_type = "FULL_NAME";
            meta[head].span_tokens = leaf_span;
            meta[head].pair_with = -1;
            meta[head].reason = "TreeView-Geschwisterknoten (Personenliste inkl. Unsch\u00E4rfe-Schutz)";
            span_assigned.insert(head);
            for (int st : leaf_span) {
                if (st == head) continue;
                meta[st].forced_type = "NONE";
                meta[st].span_tokens = { st };
                meta[st].pair_with = -1;
                span_assigned.insert(st);
            }
            cand_r.has_confirmed_person = true;
        }

        // Complete an unredacted sibling partner directly adjacent to a single-token confirmed FULL_NAME on a
        // TreeView row (either [clean left + FULL_NAME right] or [FULL_NAME left + clean right]) when sibling
        // structure or learned name confirmation supports it.
        auto is_single_full_name_tok = [&](int ti) -> bool {
            return meta[ti].forced_type == "FULL_NAME" && meta[ti].span_tokens.size() <= 1 && meta[ti].pair_with < 0;
        };
        auto is_clean_partner_tok = [&](int ti) -> bool {
            if (ti < 0 || ti >= static_cast<int>(n)) return false;
            if (!(meta[ti].forced_type.empty() || meta[ti].forced_type == "AMBIGUOUS_NAME" ||
                  meta[ti].forced_type == "SAFE_FIRST_NAME_ONLY")) {
                return false;
            }
            if (name_blocked[ti] || tok_is_header[ti] || isolated_form_first.count(ti) ||
                nbr_feats[ti * 16 + 4] > 0.5f || hash_in(impl_->learned_safe_hashes, ti)) {
                return false;
            }
            const std::string ecw = eff_cw_tok(ti);
            const std::string elw = ecw.empty() ? "" : ToLower(ecw);
            if (CountUtf8Letters(ecw) < 2 || UIStopwords().count(elw) || Honorifics().count(elw) ||
                GreetingOrRole().count(elw) || IsPlaceholderText(elw) || IsLegalFormToken(tokens[ti].text, elw)) {
                return false;
            }
            if (!tokens[ti].text.empty() && tokens[ti].text.back() == ':') return false;
            if (!StartsWithUpperAlpha(ecw) && !IsAllUpperNameLetters(ecw)) return false;
            const float* tf = &tok_feats[ti * 24];
            if (tf[9] > 0.5f || tf[10] > 0.5f || tf[11] > 0.5f || tf[12] > 0.5f || tf[13] > 0.5f || tf[16] > 0.5f) return false;
            if (orgloc_of(ti) >= 0.45f) return false;
            return true;
        };
        for (auto& cand_r : tree_rows) {
            const auto& idxs = lines[cand_r.lid];
            size_t p = 0;
            while (p < idxs.size() && is_tree_glyph_tok(idxs[p])) ++p;
            if (p + 1 >= idxs.size()) continue;
            int first_t = idxs[p];
            int rt = idxs[p + 1];
            int gap = tokens[rt].x - tokens[first_t].x2();
            int max_partner_gap = (tokens[rt].block_id == tokens[first_t].block_id)
                ? std::max(96, med_h * 6)
                : std::max(64, med_h * 4);
            if (gap < 0 || gap > max_partner_gap) continue;

            int confirmed_t = -1, partner_t = -1;
            if (is_clean_partner_tok(first_t) && !span_assigned.count(first_t) && is_single_full_name_tok(rt)) {
                confirmed_t = rt; partner_t = first_t; // Case A: [unredacted left + single-token FULL_NAME right]
            } else if (is_single_full_name_tok(first_t) && is_clean_partner_tok(rt) &&
                       (p + 2 == idxs.size() || tokens[idxs[p + 2]].block_id != tokens[rt].block_id ||
                        !StartsWithUpperAlpha(eff_cw_tok(idxs[p + 2])))) {
                confirmed_t = first_t; partner_t = rt; // Case B: [single-token FULL_NAME left + unredacted right]
            }
            if (confirmed_t < 0) continue;

            std::string why_pair;
            if (span_veto({ first_t, rt }, why_pair, 1)) continue;

            int paired_siblings_at_anchor = 0;
            for (const auto& peer_r : tree_rows) {
                if (peer_r.lid == cand_r.lid || !peer_r.has_confirmed_person) continue;
                int x_lim = (cand_r.has_prefix && peer_r.has_prefix) ? tree_pane_x_tol : 36;
                if (std::abs(peer_r.anchor_x - cand_r.anchor_x) > x_lim ||
                    std::abs(peer_r.y - cand_r.y) > std::max(1000, med_h * 55)) {
                    continue;
                }
                for (int pi : lines[peer_r.lid]) {
                    if (std::abs(tokens[pi].x - peer_r.anchor_x) <= 36 && meta[pi].forced_type == "FULL_NAME" &&
                        (meta[pi].span_tokens.size() >= 2 || meta[pi].pair_with >= 0)) {
                        ++paired_siblings_at_anchor;
                        break;
                    }
                }
            }
            bool confirmed_by_hash = hash_in(impl_->learned_name_hashes, confirmed_t) || ocr_hash_in_name(confirmed_t) ||
                                     meta[confirmed_t].reason.find("Hash-Regel") != std::string::npos;
            bool clean_learned_row = (confirmed_by_hash && idxs.size() - p == 2 && orgloc_of(partner_t) < 0.35f);
            if (paired_siblings_at_anchor >= 2 || (paired_siblings_at_anchor >= 1 && confirmed_by_hash) || clean_learned_row) {
                meta[first_t].forced_type = "FULL_NAME";
                meta[first_t].span_tokens = { first_t, rt };
                meta[first_t].pair_with = -1;
                meta[first_t].reason = "TreeView-Geschwisterknoten (Spalten-Vervollst\u00E4ndigung)";
                meta[rt].forced_type = "NONE";
                meta[rt].span_tokens = { rt };
                meta[rt].pair_with = -1;
                span_assigned.insert(first_t);
                span_assigned.insert(rt);
                cand_r.has_confirmed_person = true;
            }
        }
        // Complete a leading unredacted name word before an already-confirmed 2-word FULL_NAME on a 3-word TreeView leaf
        // (e.g. 'Hadda4' + 'Tariq Nabil' where OCR turned 'd,' into '4' on 'Haddad, Tariq Nabil')
        for (auto& cand_r : tree_rows) {
            const auto& idxs = lines[cand_r.lid];
            size_t p = 0;
            while (p < idxs.size() && is_tree_glyph_tok(idxs[p])) ++p;
            if (p + 2 >= idxs.size()) continue;
            int t0 = idxs[p], t1 = idxs[p + 1], t2 = idxs[p + 2];
            if (tokens[t1].block_id != tokens[t0].block_id || tokens[t2].block_id != tokens[t0].block_id) continue;
            if (!span_assigned.count(t0) && is_clean_partner_tok(t0) &&
                meta[t1].forced_type == "FULL_NAME" && meta[t1].span_tokens.size() == 2 &&
                meta[t1].span_tokens[0] == t1 && meta[t1].span_tokens[1] == t2) {
                int gap01 = tokens[t1].x - tokens[t0].x2();
                if (gap01 >= 0 && gap01 <= std::max(64, med_h * 4)) {
                    meta[t0].forced_type = "FULL_NAME";
                    meta[t0].span_tokens = { t0, t1, t2 };
                    meta[t0].pair_with = -1;
                    meta[t0].reason = meta[t1].reason;
                    meta[t1].forced_type = "NONE";
                    meta[t1].span_tokens = { t1 };
                    meta[t1].pair_with = -1;
                    span_assigned.insert(t0);
                }
            }
        }

        // 8b.4. Same-Document Surname Coreference:
        // When 'Honorific + SingleSurname' (e.g. 'Frau Weinert') appears in the same screenshot as a confirmed
        // FULL_NAME sharing that surname (e.g. 'Claudia Weinert' in the inbox/header), promote AMBIGUOUS_NAME -> FULL_NAME.
        std::unordered_set<std::string> doc_confirmed_surnames;
        for (int li : paired_form_last) {
            if (CountUtf8Letters(clean_words[li]) >= 3) doc_confirmed_surnames.insert(low_words[li]);
        }
        for (size_t i = 0; i < n; ++i) {
            if (meta[i].forced_type != "FULL_NAME") continue;
            std::vector<int> sp = meta[i].span_tokens.empty() ? std::vector<int>{ static_cast<int>(i) } : meta[i].span_tokens;
            if (meta[i].pair_with >= 0) sp.push_back(meta[i].pair_with);
            std::vector<int> content_toks;
            for (int ti : sp) {
                if (ti >= 0 && ti < static_cast<int>(n) && !Honorifics().count(low_words[ti]) && !IsNameParticle(low_words[ti]) &&
                    CountUtf8Letters(clean_words[ti]) >= 3) {
                    content_toks.push_back(ti);
                }
            }
            if (content_toks.size() >= 2) {
                doc_confirmed_surnames.insert(low_words[content_toks.front()]);
                doc_confirmed_surnames.insert(low_words[content_toks.back()]);
            }
        }
        if (!doc_confirmed_surnames.empty()) {
            for (size_t i = 0; i < n; ++i) {
                if (meta[i].forced_type != "AMBIGUOUS_NAME" || meta[i].span_tokens.size() < 2) continue;
                int first_t = meta[i].span_tokens.front();
                int last_t = meta[i].span_tokens.back();
                if (Honorifics().count(low_words[first_t]) && doc_confirmed_surnames.count(low_words[last_t])) {
                    meta[i].forced_type = "FULL_NAME";
                    meta[i].reason = "Anrede + im Dokument best\u00E4tigter Nachname (Koreferenz)";
                }
            }
        }
    }

    // 8c. Stage-3 System-1 Residual-Logit Adapter (24D Bounded EMA-RMSProp + Prior-Anchored Seed Knowledge)
    if (impl_->s1_commit_count > 0 || impl_->seed_knowledge_active || out_s1_samples != nullptr) {
        float max_abs_dw = 0.0f;
        for (int j = 0; j < Impl::kS1Dim; ++j) max_abs_dw = std::max(max_abs_dw, std::abs(impl_->s1_delta_w[j]));
        const bool adapter_active = ((impl_->s1_commit_count > 0 || impl_->seed_knowledge_active) && max_abs_dw >= 0.02f);
        if (adapter_active || out_s1_samples != nullptr) {
            std::vector<int> col_align_peers(n, 0);
            std::vector<float> col_peer_per_avg(n, 0.0f);
            for (size_t i = 0; i < n; ++i) {
                if (clean_words[i].empty() || CountUtf8Letters(clean_words[i]) < 2 || !StartsWithUpperAlpha(clean_words[i])) continue;
                int peers = 0;
                float psum = 0.0f;
                for (size_t j = 0; j < n; ++j) {
                    if (tokens[j].line_id == tokens[i].line_id) continue;
                    if (std::abs(tokens[j].x - tokens[i].x) <= 24 && CountUtf8Letters(clean_words[j]) >= 2 && StartsWithUpperAlpha(clean_words[j])) {
                        ++peers;
                        psum += per_of(static_cast<int>(j));
                    }
                }
                col_align_peers[i] = peers;
                col_peer_per_avg[i] = (peers > 0) ? (psum / peers) : 0.0f;
            }

            std::vector<int> s1_col_hints = ComputeS1ColumnHints(tokens, low_words, lines, ordered_lids);
            for (size_t i = 0; i < n; ++i) {
                if (tok_table[i] >= 0) {
                    if (tok_kind[i] == COL_PERSON_FULL || tok_kind[i] == COL_PERSON_FIRST || tok_kind[i] == COL_PERSON_LAST) {
                        s1_col_hints[i] = 1;
                    } else if (tok_kind[i] == COL_ID || tok_kind[i] == COL_ATOMIC || tok_kind[i] == COL_FREE_TEXT) {
                        s1_col_hints[i] = -1;
                    }
                }
            }
            const float doc_ctx_score = ComputeS1DocumentContextScore(tokens, low_words);
            std::unordered_map<int, int> lid_rank;
            for (size_t li = 0; li < ordered_lids.size(); ++li) lid_rank[ordered_lids[li]] = static_cast<int>(li);

            auto raw_per_of = [&](int ti) -> float {
                return (ner_ok && ti >= 0 && ti < static_cast<int>(n) && !ner_skip[ti]) ? ner[ti].per : 0.0f;
            };

            auto s1_eff_word = [&](int ti) -> std::string {
                const std::string& cw = clean_words[ti];
                if (CountUtf8Letters(cw) >= 2) return cw;
                const std::string& raw = tokens[ti].text;
                if (raw.find_first_of("()[]{}/\\=:@<>|`~+*0123456789") != std::string::npos) return "";
                std::string an = CleanLfmAlphaToken(raw);
                if (CountUtf8Letters(an) >= 3 && StartsWithUpperAlpha(an)) return an;
                return "";
            };

            auto s1_hard_blocked = [&](int ti) -> bool {
                if (ti < 0 || ti >= static_cast<int>(n)) return true;
                if (name_blocked[ti] || tok_is_header[ti] || isolated_form_first.count(ti)) return true;
                if (tok_table[ti] >= 0 && (tok_kind[ti] == COL_ID || tok_kind[ti] == COL_ATOMIC)) return true;
                if (HasPunctLabelBoundary(tokens[ti].text)) return true;
                const std::string ew = s1_eff_word(ti);
                if (ew.empty() || CountUtf8Letters(ew) < 2 || IsSortOrCodeToken(ew)) return true;
                const std::string lw = ToLower(ew);
                if (UIStopwords().count(lw) || Honorifics().count(lw) || GreetingOrRole().count(lw)) return true;
                if (IsPlaceholderText(lw) || IsLegalFormToken(tokens[ti].text, lw)) return true;
                if (!tokens[ti].text.empty() && tokens[ti].text.back() == ':') return true;
                if (closes_sentence(ti)) return true;
                const float* tf = &tok_feats[ti * 24];
                if (tf[9] > 0.5f || tf[10] > 0.5f || tf[11] > 0.5f || tf[12] > 0.5f || tf[13] > 0.5f || tf[16] > 0.5f) return true;
                if (hash_in(impl_->learned_safe_hashes, ti)) return true;
                return false;
            };

            auto eval_s1_span = [&](const std::vector<int>& sp, float out_phi[Impl::kS1Dim], float& out_z0, float& out_z_delta, float& out_prob) {
                float p_sum = 0.0f, o_sum = 0.0f, l_sum = 0.0f, m_sum = 0.0f, conf_sum = 0.0f;
                bool all_tit = true, any_up = false, any_hyph = false, col_al = false, any_ocr_noise = false;
                float peer_p = 0.0f;
                int col_hint_val = 0;
                for (int ti : sp) {
                    float pr = per_of(ti);
                    float og = (ner_ok && !ner_skip[ti]) ? ner[ti].org : 0.0f;
                    float lc = (ner_ok && !ner_skip[ti]) ? ner[ti].loc : 0.0f;
                    p_sum += pr; o_sum += og; l_sum += lc;
                    m_sum += std::max(-1.0f, std::min(1.0f, pr - std::max(og, lc)));
                    conf_sum += std::max(0.0f, std::min(1.0f, tokens[ti].confidence));
                    const std::string ew_ti = s1_eff_word(ti);
                    if (!IsTitleCase(ew_ti)) all_tit = false;
                    if (IsAllUpperNameLetters(ew_ti)) any_up = true;
                    if (ew_ti.find('-') != std::string::npos || ew_ti.find('_') != std::string::npos) any_hyph = true;
                    if (col_align_peers[ti] >= 2) { col_al = true; peer_p = std::max(peer_p, col_peer_per_avg[ti]); }
                    if (s1_col_hints[ti] != 0) col_hint_val = (s1_col_hints[ti] > 0 || col_hint_val == 0) ? s1_col_hints[ti] : col_hint_val;
                    std::string ok = OcrConfusionAlphaKey(tokens[ti].text);
                    if ((!ok.empty() && ok != low_words[ti]) || (ew_ti != clean_words[ti]) ||
                        tokens[ti].text.find("\xEF\xBF\xBD") != std::string::npos) {
                        any_ocr_noise = true;
                    }
                }
                float inv = 1.0f / static_cast<float>(sp.size());
                int head = sp[0];
                const auto& ltoks = lines[tokens[head].line_id];
                bool after_sort = false, row_partner = false, after_honorific = false;
                float colon_prox = 0.0f;
                int single_blk_words = 0, lc_words = 0;
                for (size_t lp = 0; lp < ltoks.size(); ++lp) {
                    int li_t = ltoks[lp];
                    if (li_t == head && lp > 0) {
                        int prev_t = ltoks[lp - 1];
                        if (IsSortOrCodeToken(clean_words[prev_t])) after_sort = true;
                        if (Honorifics().count(low_words[prev_t])) after_honorific = true;
                        if (!tokens[prev_t].text.empty() && tokens[prev_t].text.back() == ':') {
                            if (IsColonPersonTriggerLabel(low_words[prev_t]) || IsPersonHeaderHintWord(low_words[prev_t])) {
                                colon_prox = 1.0f;
                            } else if (IsNonPersonColonLabel(low_words[prev_t])) {
                                colon_prox = -1.0f;
                            }
                        }
                    }
                    if (std::find(sp.begin(), sp.end(), li_t) == sp.end() && tokens[li_t].block_id != tokens[head].block_id) {
                        if (meta[li_t].forced_type == "FULL_NAME" || per_of(li_t) >= 0.48f) row_partner = true;
                    }
                    if (tokens[li_t].block_id == tokens[head].block_id) {
                        ++single_blk_words;
                        if (is_plain_lowercase_word(li_t)) ++lc_words;
                    }
                }
                float is_prose = (single_blk_words >= 6 && lc_words >= 2) ? 1.0f : 0.0f;
                float prose_density = (single_blk_words >= 4)
                    ? std::min(1.0f, static_cast<float>(lc_words) / static_cast<float>(std::max(1, single_blk_words)))
                    : 0.0f;

                // Neighbor-span vertical coherence within +-3 lines
                float nbr_coh = 0.0f;
                auto it_rk = lid_rank.find(tokens[head].line_id);
                if (it_rk != lid_rank.end()) {
                    int rk = it_rk->second;
                    int checked = 0, per_hits = 0;
                    for (int dr = -3; dr <= 3; ++dr) {
                        if (dr == 0) continue;
                        int nr = rk + dr;
                        if (nr < 0 || nr >= static_cast<int>(ordered_lids.size())) continue;
                        const auto& ntoks = lines[ordered_lids[static_cast<size_t>(nr)]];
                        bool line_aligned = false, line_per = false;
                        for (int nt : ntoks) {
                            if (std::abs(tokens[nt].x - tokens[head].x) <= 36) {
                                line_aligned = true;
                                if (meta[nt].forced_type == "FULL_NAME" || per_of(nt) >= 0.48f) line_per = true;
                            }
                        }
                        if (line_aligned) { ++checked; if (line_per) ++per_hits; }
                    }
                    if (checked > 0) nbr_coh = std::min(1.0f, static_cast<float>(per_hits) / static_cast<float>(checked));
                }

                float ocr_noise = std::max(0.0f, std::min(1.0f, (1.0f - conf_sum * inv) * 1.5f + (any_ocr_noise ? 0.35f : 0.0f)));
                float fp_pen = ComputeS1UiCodeFpPenalty(sp, tokens, clean_words, low_words, ltoks);

                bool has_comma_inv = (sp.size() >= 2 && !tokens[sp[0]].text.empty() && tokens[sp[0]].text.back() == ',');
                bool tight_pair = false;
                if (sp.size() >= 2) {
                    int gap = tokens[sp[1]].x - tokens[sp[0]].x2();
                    int ref_h = std::max(8, std::max(tokens[sp[0]].h, tokens[sp[1]].h));
                    tight_pair = (gap >= 0 && gap <= static_cast<int>(std::round(ref_h * 1.85f)) && all_tit);
                }
                float multi_struct = (has_comma_inv || after_honorific) ? 1.0f : (tight_pair ? 0.65f : 0.0f);

                float phi_local[Impl::kS1Dim] = {
                    p_sum * inv,
                    o_sum * inv,
                    l_sum * inv,
                    m_sum * inv,
                    all_tit ? 1.0f : 0.0f,
                    any_up ? 1.0f : 0.0f,
                    any_hyph ? 1.0f : 0.0f,
                    (sp.size() >= 2) ? 1.0f : 0.0f,
                    col_al ? 1.0f : 0.0f,
                    peer_p,
                    after_sort ? 1.0f : 0.0f,
                    row_partner ? 1.0f : 0.0f,
                    is_prose,
                    (col_al ? 1.0f : 0.0f) * peer_p,
                    (after_sort && all_tit) ? 1.0f : 0.0f,
                    0.5f,
                    static_cast<float>(col_hint_val),
                    colon_prox,
                    ocr_noise,
                    nbr_coh,
                    fp_pen,
                    doc_ctx_score,
                    multi_struct,
                    prose_density
                };
                for (int j = 0; j < Impl::kS1Dim; ++j) out_phi[j] = phi_local[j];
                out_z0 = ComputeS1PriorLogit24(phi_local);
                out_z_delta = 0.0f;
                for (int j = 0; j < Impl::kS1Dim; ++j) out_z_delta += impl_->s1_delta_w[j] * phi_local[j];
                out_prob = 1.0f / (1.0f + std::exp(-(out_z0 + out_z_delta)));
            };

            auto record_s1_sample = [&](const std::vector<int>& sp, const char* kind, const float phi[Impl::kS1Dim], float z0, float zd, float pr) {
                if (!out_s1_samples || sp.empty()) return;
                PS_S1CandidateSample s{};
                int x1 = tokens[sp[0]].x, y1 = tokens[sp[0]].y, x2 = tokens[sp[0]].x2(), y2 = tokens[sp[0]].y2();
                float max_rp = 0.0f, max_ol = 0.0f;
                for (size_t k = 0; k < sp.size(); ++k) {
                    int ti = sp[k];
                    x1 = std::min(x1, tokens[ti].x); y1 = std::min(y1, tokens[ti].y);
                    x2 = std::max(x2, tokens[ti].x2()); y2 = std::max(y2, tokens[ti].y2());
                    if (k > 0) s.text.push_back(' ');
                    s.text += tokens[ti].text;
                    max_rp = std::max(max_rp, raw_per_of(ti));
                    max_ol = std::max(max_ol, orgloc_of(ti));
                }
                s.x = x1; s.y = y1; s.w = x2 - x1; s.h = y2 - y1;
                s.stage_kind = kind;
                s.raw_per = max_rp;
                s.orgloc = max_ol;
                s.z0 = z0;
                s.z_delta = zd;
                s.prob = pr;
                for (int j = 0; j < Impl::kS1Dim; ++j) s.phi[j] = phi[j];
                out_s1_samples->push_back(std::move(s));
            };

            // 0) When dumping features for offline seed training, also record confirmed FULL_NAME spans
            //    so the trainer learns from real positive OCR+DistilBERT+Layout 24D distributions (0 train/serve skew).
            if (out_s1_samples != nullptr) {
                for (size_t i = 0; i < n; ++i) {
                    if (meta[i].forced_type != "FULL_NAME") continue;
                    std::vector<int> sp = meta[i].span_tokens.empty() ? std::vector<int>{ static_cast<int>(i) } : meta[i].span_tokens;
                    float phi[Impl::kS1Dim] = {0.0f};
                    float z0 = 0.0f, zd = 0.0f, pr = 0.5f;
                    eval_s1_span(sp, phi, z0, zd, pr);
                    record_s1_sample(sp, "full_name", phi, z0, zd, pr);
                }
            }

            // 1) Adjust existing REVIEW (AMBIGUOUS_NAME) spans via learned System-1 adapter
            for (size_t i = 0; i < n; ++i) {
                if (meta[i].forced_type != "AMBIGUOUS_NAME" || hash_in(impl_->learned_safe_hashes, static_cast<int>(i))) continue;
                std::vector<int> sp = meta[i].span_tokens.empty() ? std::vector<int>{ static_cast<int>(i) } : meta[i].span_tokens;
                bool any_blk = false;
                for (int ti : sp) if (name_blocked[ti] || IsPlaceholderText(low_words[ti])) { any_blk = true; break; }
                if (any_blk) continue;
                // Preserve 3-Zone REVIEW spec for initial-abbreviated ('Sarah J.') or isolated honorific ('Dr. Kowalski')
                // spans on cold start until the user explicitly trains promotions locally (s1_commit_count > 0).
                bool is_spec_ambiguous_review = (sp.size() < 2);
                if (!is_spec_ambiguous_review) {
                    int content_words = 0;
                    for (int ti : sp) {
                        if (Honorifics().count(low_words[ti])) continue;
                        if (CountUtf8Letters(clean_words[ti]) >= 2 && tokens[ti].text.find("...") == std::string::npos) {
                            ++content_words;
                        }
                    }
                    if (content_words < 2) is_spec_ambiguous_review = true;
                }
                float phi[Impl::kS1Dim] = {0.0f};
                float z0 = 0.0f, zd = 0.0f, pr = 0.5f;
                eval_s1_span(sp, phi, z0, zd, pr);
                if (!is_spec_ambiguous_review || impl_->s1_commit_count > 0) {
                    record_s1_sample(sp, "review", phi, z0, zd, pr);
                }
                if (adapter_active && (!is_spec_ambiguous_review || impl_->s1_commit_count > 0)) {
                    if (zd >= 0.28f && pr >= 0.68f && phi[20] < 0.45f) {
                        meta[i].forced_type = "FULL_NAME";
                        meta[i].reason = "System-1 Adapter (gelerntes Muster -> Schw\u00E4rzen)";
                    } else if (zd <= -0.45f && pr <= 0.24f) {
                        meta[i].forced_type = "SAFE_FIRST_NAME_ONLY";
                        meta[i].reason = "System-1 Adapter (gelerntes Muster -> Sicher)";
                    }
                }
            }

            // 2) Promote unflagged structural/NER candidates when boosted by learned System-1 adapter
            for (int lid : ordered_lids) {
                const auto& idxs = lines[lid];
                for (size_t pos = 0; pos < idxs.size(); ++pos) {
                    int ia = idxs[pos];
                    if (s1_hard_blocked(ia)) continue;
                    bool ia_open = (!span_assigned.count(ia) && meta[ia].forced_type.empty());
                    bool ia_safe_first = (meta[ia].forced_type == "SAFE_FIRST_NAME_ONLY" &&
                                          !tokens[ia].text.empty() &&
                                          tokens[ia].text.back() != ',' && tokens[ia].text.back() != '!' &&
                                          tokens[ia].text.back() != '?' && tokens[ia].text.back() != '.');
                    if (ia_safe_first && pos > 0 && GreetingOrRole().count(low_words[idxs[pos - 1]])) {
                        ia_safe_first = false;
                    }
                    if (!ia_open && !ia_safe_first) continue;
                    const std::string ew_a = s1_eff_word(ia);
                    if (!StartsWithUpperAlpha(ew_a) && !IsAllUpperNameLetters(ew_a)) continue;

                    if (pos + 1 < idxs.size()) {
                        int ib = idxs[pos + 1];
                        const std::string ew_b = s1_eff_word(ib);
                        float max_g = std::max(44.0f, static_cast<float>(std::max(tokens[ia].h, tokens[ib].h)) * impl_->adj_gap_multiplier * 1.25f);
                        bool strong_a_with_surname = (raw_per_of(ia) >= 0.55f && orgloc_of(ia) < 0.25f &&
                                                      !IsCityOrPlacePrefix(low_words[ia]) && !IsCityOrPlacePrefix(ToLower(ew_b)) &&
                                                      !IsLegalFormToken(tokens[ib].text, ToLower(ew_b)) &&
                                                      !HasNonNameAbstractSuffix(ToLower(ew_b)));
                        bool strong_b_with_first = (raw_per_of(ib) >= 0.60f && orgloc_of(ib) < 0.25f &&
                                                    !IsCityOrPlacePrefix(ToLower(ew_a)) && !IsCityOrPlacePrefix(ToLower(ew_b)) &&
                                                    !IsLegalFormToken(tokens[ia].text, ToLower(ew_a)) &&
                                                    !HasNonNameAbstractSuffix(ToLower(ew_a)));
                        bool orgloc_ok = (std::max(orgloc_of(ia), orgloc_of(ib)) < 0.55f) ||
                                         strong_a_with_surname || strong_b_with_first;
                        float min_per_gate = (out_s1_samples != nullptr) ? 0.0f : 0.24f;
                        if (!span_assigned.count(ib) && meta[ib].forced_type.empty() && !s1_hard_blocked(ib) &&
                            tokens[ib].block_id == tokens[ia].block_id &&
                            tokens[ib].x - tokens[ia].x2() <= max_g &&
                            (StartsWithUpperAlpha(ew_b) || IsAllUpperNameLetters(ew_b)) &&
                            std::max(raw_per_of(ia), raw_per_of(ib)) >= min_per_gate &&
                            (orgloc_ok || out_s1_samples != nullptr)) {
                            std::vector<int> sp2 = { ia, ib };
                            std::string why;
                            bool vetoed = span_veto(sp2, why, 1);
                            if (!vetoed || out_s1_samples != nullptr) {
                                float phi[Impl::kS1Dim] = {0.0f};
                                float z0 = 0.0f, zd = 0.0f, pr = 0.0f;
                                eval_s1_span(sp2, phi, z0, zd, pr);
                                record_s1_sample(sp2, vetoed ? "vetoed_pair" : "unflagged_pair", phi, z0, zd, pr);
                                if (!vetoed && adapter_active && std::max(raw_per_of(ia), raw_per_of(ib)) >= 0.24f &&
                                    orgloc_ok && zd >= 0.16f && pr >= 0.68f && phi[20] < 0.45f) {
                                    meta[ia].forced_type = "FULL_NAME";
                                    meta[ia].span_tokens = sp2;
                                    meta[ia].reason = "System-1 Adapter (gelernte Layout-/NER-Gewichte)";
                                    meta[ib].forced_type = "NONE";
                                    span_assigned.insert(ia);
                                    span_assigned.insert(ib);
                                    ++pos;
                                    continue;
                                }
                            }
                        }
                    }

                    if (!ia_open) continue;

                    // Single-token TreeView / column-aligned candidate: an isolated single word without a name partner
                    // may NEVER become FULL_NAME outside a typed person column or a genuine hyphenated double-name,
                    // AND always requires strong unbiased raw NER PER >= 0.62 (preventing 'Claude', 'Hooks', 'Luch', 'Pause').
                    bool in_person_col_s1 = (tok_table[ia] >= 0 &&
                        (tok_kind[ia] == COL_PERSON_FULL || tok_kind[ia] == COL_PERSON_FIRST || tok_kind[ia] == COL_PERSON_LAST));
                    bool is_hyphen_double_name = false;
                    if (clean_words[ia].find('-') != std::string::npos && CountUtf8Letters(clean_words[ia]) >= 6) {
                        bool any_stop_part = false;
                        size_t hpos = 0;
                        int valid_parts = 0;
                        while (hpos < low_words[ia].size()) {
                            size_t nxt = low_words[ia].find('-', hpos);
                            std::string part = (nxt == std::string::npos) ? low_words[ia].substr(hpos) : low_words[ia].substr(hpos, nxt - hpos);
                            if (part.size() >= 2) ++valid_parts;
                            if (!part.empty() && UIStopwords().count(part) > 0) { any_stop_part = true; break; }
                            if (nxt == std::string::npos) break;
                            hpos = nxt + 1;
                        }
                        is_hyphen_double_name = (!any_stop_part && valid_parts >= 2);
                    }
                    if ((in_person_col_s1 || is_hyphen_double_name) &&
                        (col_align_peers[ia] >= 2 || is_hyphen_double_name) &&
                        raw_per_of(ia) >= 0.62f && raw_per_of(ia) > orgloc_of(ia)) {
                        std::vector<int> sp1 = { ia };
                        std::string why;
                        if (!span_veto(sp1, why, 1)) {
                            float phi[Impl::kS1Dim] = {0.0f};
                            float z0 = 0.0f, zd = 0.0f, pr = 0.0f;
                            eval_s1_span(sp1, phi, z0, zd, pr);
                            record_s1_sample(sp1, "unflagged_single", phi, z0, zd, pr);
                            if (adapter_active && zd >= 0.26f && pr >= 0.74f && phi[20] < 0.45f) {
                                meta[ia].forced_type = "FULL_NAME";
                                meta[ia].span_tokens = sp1;
                                meta[ia].reason = "System-1 Adapter (gelernte Spalten-/TreeView-Gewichte)";
                                span_assigned.insert(ia);
                            }
                        }
                    }
                }
            }
        }
    }

    // 8d. Atomic 'Last, First [Middle]' Comma-Name Unification (post-Adapter):
    // If ANY token of a compact 'Last, First [Middle]' tuple on the same line is already FULL_NAME (from Step 2,
    // Step 8a hash, Step 8b.3 TreeView, or Step 8c Adapter), unify the entire tuple into ONE FULL_NAME span so
    // half-redacted names ('Berisha, [BLACK]', '[BLACK] Snjezana', '[BLACK] Razzak') can never leak.
    {
        auto is_comma_tuple_word = [&](int ti) -> bool {
            if (ti < 0 || ti >= static_cast<int>(n)) return false;
            if (name_blocked[ti] || tok_is_header[ti] || hash_in(impl_->learned_safe_hashes, ti)) return false;
            const std::string& raw = tokens[ti].text;
            if (HasPunctLabelBoundary(raw)) return false;
            std::string cw = CleanWord(raw);
            if (CountUtf8Letters(cw) < 2) {
                std::string an = CleanLfmAlphaToken(raw);
                if (CountUtf8Letters(an) >= 2) cw = an;
                else return false;
            }
            if (IsCamelCaseIdentifier(cw)) return false;
            std::string lw = NormalizeUtf8German(cw);
            if (lw.size() < 2 || UIStopwords().count(lw) || Honorifics().count(lw) ||
                GreetingOrRole().count(lw) || IsPlaceholderText(lw) ||
                IsLegalFormToken(raw, lw) || IsCityOrPlacePrefix(lw) || HasNonNameAbstractSuffix(lw)) {
                return false;
            }
            if (!StartsWithUpperAlpha(cw) && !IsAllUpperNameLetters(cw) && !IsTwoUpperPrefixName(cw)) return false;
            const float* tf = &tok_feats[ti * 24];
            if (tf[9] > 0.5f || tf[10] > 0.5f || tf[11] > 0.5f || tf[12] > 0.5f || tf[13] > 0.5f || tf[16] > 0.5f) return false;
            return true;
        };
        auto tok_is_redacted_name = [&](int ti) -> bool {
            if (meta[ti].forced_type == "FULL_NAME") return true;
            if (meta[ti].forced_type == "NONE" && span_assigned.count(ti)) {
                // Check if this token is part of an existing FULL_NAME span
                for (size_t k = 0; k < n; ++k) {
                    if (meta[k].forced_type == "FULL_NAME") {
                        if (meta[k].pair_with == ti) return true;
                        for (int st : meta[k].span_tokens) if (st == ti) return true;
                    }
                }
            }
            return false;
        };
        for (int lid : ordered_lids) {
            const auto& idxs = lines[lid];
            for (size_t pos = 0; pos + 1 < idxs.size(); ++pos) {
                int ia = idxs[pos];
                int ib = idxs[pos + 1];
                if (tokens[ia].text.empty() || tokens[ia].text.back() != ',') continue;
                int gap_ab = tokens[ib].x - tokens[ia].x2();
                int max_gap_ab = (tokens[ib].block_id == tokens[ia].block_id)
                    ? std::max(44, static_cast<int>(std::round(std::max(tokens[ia].h, tokens[ib].h) * impl_->adj_gap_multiplier * 1.35f)))
                    : std::max(48, std::max(tokens[ia].h, tokens[ib].h) * 3);
                if (gap_ab < 0 || gap_ab > max_gap_ab) continue;
                if (!is_comma_tuple_word(ia) || !is_comma_tuple_word(ib)) continue;
                // 'Rafael Vogel, Lena Winkler': a comma word that closes the name on its left, or that is followed by
                // a name continuing to its right, is a list separator and never the inversion 'Vogel, Lena'
                if (meta[ia].forced_type == "NONE") continue;

                std::vector<int> tup = { ia, ib };
                if (pos + 2 < idxs.size()) {
                    int ic = idxs[pos + 2];
                    int gap_bc = tokens[ic].x - tokens[ib].x2();
                    if (tokens[ic].block_id == tokens[ib].block_id && gap_bc >= 0 && gap_bc <= max_gap_ab &&
                        is_comma_tuple_word(ic) &&
                        (tokens[ic].text.empty() || tokens[ic].text.back() != ',') &&
                        (pos + 3 == idxs.size() || tokens[idxs[pos + 3]].block_id != tokens[ic].block_id ||
                         tokens[idxs[pos + 3]].x - tokens[ic].x2() > max_gap_ab)) {
                        tup.push_back(ic);
                    }
                }
                std::vector<int> rest(tup.begin() + 1, tup.end());
                if (meta[ib].forced_type != "NONE" && meta[ib].span_tokens.size() > 1 && meta[ib].span_tokens != rest) continue;
                bool any_full = false;
                bool all_already_in_same_head = (meta[ia].forced_type == "FULL_NAME" && meta[ia].span_tokens.size() == tup.size());
                for (int ti : tup) {
                    if (tok_is_redacted_name(ti)) { any_full = true; break; }
                }
                if (!any_full || all_already_in_same_head) continue;

                // Clear any secondary FULL_NAME heads inside tup and unify under ia
                meta[ia].forced_type = "FULL_NAME";
                meta[ia].span_tokens = tup;
                meta[ia].pair_with = -1;
                if (meta[ia].reason.empty()) meta[ia].reason = "Nachname, Vorname (Komma-Vervollst\u00E4ndigung)";
                span_assigned.insert(ia);
                for (size_t k = 1; k < tup.size(); ++k) {
                    int st = tup[k];
                    meta[st].forced_type = "NONE";
                    meta[st].span_tokens = { st };
                    meta[st].pair_with = -1;
                    span_assigned.insert(st);
                }
                pos += tup.size() - 1;
            }

            // Also absorb an adjacent word-sized unreadable InkToken (U+FFFD) on the same compact 2-3 token TreeView/list
            // block next to a confirmed FULL_NAME so half-unread names can never stay half-visible.
            for (size_t pos = 0; pos < idxs.size(); ++pos) {
                int ih = idxs[pos];
                if (meta[ih].forced_type != "FULL_NAME") continue;
                std::vector<int> sp = meta[ih].span_tokens.empty() ? std::vector<int>{ ih } : meta[ih].span_tokens;
                int blk_h = tokens[ih].block_id;
                int blk_cnt = 0;
                for (int ti : idxs) if (tokens[ti].block_id == blk_h) ++blk_cnt;
                if (blk_cnt > 4) continue;
                int min_ink_w = std::max(26, med_h * 2);
                int max_ink_w = std::max(180, med_h * 11);
                int max_ink_gap = std::max(36, med_h * 3);
                int first_sp = sp.front(), last_sp = sp.back();
                for (int ti : idxs) {
                    if (!IsInkToken(tokens[ti]) || tokens[ti].block_id != blk_h || span_assigned.count(ti)) continue;
                    if (tokens[ti].w < min_ink_w || tokens[ti].w > max_ink_w) continue;
                    int gap_left = tokens[first_sp].x - tokens[ti].x2();
                    int gap_right = tokens[ti].x - tokens[last_sp].x2();
                    if ((gap_left >= 0 && gap_left <= max_ink_gap) || (gap_right >= 0 && gap_right <= max_ink_gap)) {
                        sp.push_back(ti);
                        std::sort(sp.begin(), sp.end(), [&](int a, int b) { return tokens[a].x < tokens[b].x; });
                        first_sp = sp.front();
                        last_sp = sp.back();
                        span_assigned.insert(ti);
                        meta[ti].forced_type = "NONE";
                    }
                }
                if (sp.size() > meta[ih].span_tokens.size()) {
                    int new_head = ih;
                    for (int st : sp) {
                        if (!IsInkToken(tokens[st])) { new_head = st; break; }
                    }
                    std::string rsn = meta[ih].reason;
                    if (new_head != ih) {
                        meta[ih].forced_type = "NONE";
                        meta[ih].span_tokens = { ih };
                        meta[ih].pair_with = -1;
                    }
                    meta[new_head].forced_type = "FULL_NAME";
                    meta[new_head].span_tokens = sp;
                    meta[new_head].pair_with = -1;
                    meta[new_head].reason = rsn;
                    span_assigned.insert(new_head);
                }
            }
        }
    }

    std::vector<float> logits(n * 12, 0.0f);
    std::vector<float> confs(n * 3, 0.0f);
    bool ort_ok = false;

    if (res_info_.ort_loaded && impl_->sess && impl_->api) {
        auto CreateTensor = reinterpret_cast<FnCreateTensorWithData>(impl_->api[49]);
        auto Run = reinterpret_cast<FnRun>(impl_->api[9]);
        auto GetMutableData = reinterpret_cast<FnGetTensorMutableData>(impl_->api[51]);
        auto ReleaseVal = reinterpret_cast<FnRelease>(impl_->api[96]);
        auto ReleaseStatus = reinterpret_cast<FnRelease>(impl_->api[93]);

        int64_t t_shape[2] = { static_cast<int64_t>(n), 24 };
        int64_t n_shape[2] = { static_cast<int64_t>(n), 16 };
        void *t_val = nullptr, *n_val = nullptr;
        void* st1 = CreateTensor(impl_->mem_info, tok_feats.data(), tok_feats.size() * sizeof(float), t_shape, 2, 1, &t_val);
        void* st2 = CreateTensor(impl_->mem_info, nbr_feats.data(), nbr_feats.size() * sizeof(float), n_shape, 2, 1, &n_val);
        if (!st1 && !st2 && t_val && n_val) {
            const char* in_names[2] = { "token_features", "neighbor_features" };
            const void* in_vals[2] = { t_val, n_val };
            const char* out_names[2] = { "class_logits", "confidence_scores" };
            void* out_vals[2] = { nullptr, nullptr };
            void* st_run = Run(impl_->sess, nullptr, in_names, in_vals, 2, out_names, 2, out_vals);
            if (!st_run && out_vals[0] && out_vals[1]) {
                const int64_t l_dims[2] = { static_cast<int64_t>(n), 12 };
                const int64_t c_dims[2] = { static_cast<int64_t>(n), 3 };
                void *lp = nullptr, *cp = nullptr;
                if (VerifyOrtFloatTensorShape(impl_->api, out_vals[0], logits.size(), l_dims, 2) &&
                    VerifyOrtFloatTensorShape(impl_->api, out_vals[1], confs.size(), c_dims, 2)) {
                    GetMutableData(out_vals[0], &lp);
                    GetMutableData(out_vals[1], &cp);
                }
                if (lp && cp) {
                    std::memcpy(logits.data(), lp, logits.size() * sizeof(float));
                    std::memcpy(confs.data(), cp, confs.size() * sizeof(float));
                    ort_ok = true;
                }
            } else if (st_run) {
                ReleaseStatus(st_run);
            }
            if (out_vals[0]) ReleaseVal(out_vals[0]);
            if (out_vals[1]) ReleaseVal(out_vals[1]);
        } else {
            if (st1) ReleaseStatus(st1);
            if (st2) ReleaseStatus(st2);
        }
        if (t_val) ReleaseVal(t_val);
        if (n_val) ReleaseVal(n_val);
    }

    std::unordered_set<std::string> safe_hashes_local;
    {
        std::lock_guard<std::mutex> heur_lock(impl_->heur_mu);
        safe_hashes_local = impl_->learned_safe_hashes;
        if (!safe_hashes_local.empty()) (void)impl_->KeyedNameHashHex("warmup");
    }

    std::unordered_set<int> consumed;
    int reg_id = 0;

    for (size_t i = 0; i < n; ++i) {
        if (consumed.count(static_cast<int>(i))) continue;

        int cid = 0;
        float p_red = 0.0f, p_rev = 0.0f, p_safe = 1.0f;
        if (ort_ok) {
            const float* row_l = &logits[i * 12];
            cid = static_cast<int>(std::max_element(row_l, row_l + 12) - row_l);
            p_red = confs[i * 3 + 0];
            p_rev = confs[i * 3 + 1];
            p_safe = confs[i * 3 + 2];
        } else {
            const float* tf = &tok_feats[i * 24];
            const float* nf = &nbr_feats[i * 16];
            if (tf[9] > 0.5f) { cid = 4; p_red = 0.99f; }
            else if (tf[10] > 0.5f) { cid = 5; p_red = 0.97f; }
            else if (tf[11] > 0.5f) { cid = 6; p_red = 0.99f; }
            else if (tf[12] > 0.5f) { cid = 7; p_red = 0.98f; }
            else if (tf[13] > 0.5f) { cid = 8; p_red = 0.99f; }
            else if (tf[16] > 0.5f) { cid = 11; p_red = 0.99f; }
            else if (tf[15] > 0.5f && nf[12] > 0.5f) { cid = 10; p_red = 0.96f; }
            else if (nf[5] > 0.5f || nf[6] > 0.5f || nf[7] > 0.5f || nf[10] > 0.5f || nf[11] > 0.5f || (nf[15] > 0.5f && tf[3] >= 0.4f)) {
                cid = 3; p_rev = 0.90f;
            } else if (nf[0] > 0.0f || nf[1] > 0.0f || nf[2] > 0.5f || nf[3] > 0.5f || nf[8] > 0.5f) {
                cid = 2; p_red = 0.97f;
            } else if (tf[3] >= 0.6f) {
                cid = 1; p_safe = 0.98f;
            }
        }

        std::string cls_name = !meta[i].forced_type.empty() ? meta[i].forced_type : std::string(kClassLabels[cid]);
        if (cls_name == "NONE") continue;

        // Validate unconstrained ONNX predictions against structured token features (prevents punctuation like "/" turning into STREET_ADDRESS)
        if (meta[i].forced_type.empty()) {
            const float* tf_chk = &tok_feats[i * 24];
            const float* nf_chk = &nbr_feats[i * 16];
            if (cls_name == "EMAIL" && tf_chk[9] < 0.5f) continue;
            if (cls_name == "PHONE_NUMBER" && tf_chk[10] < 0.5f) continue;
            if (cls_name == "SSN_TAX_ID" && tf_chk[11] < 0.5f) continue;
            if (cls_name == "CREDIT_CARD" && tf_chk[12] < 0.5f) continue;
            if (cls_name == "IBAN_ACCOUNT" && tf_chk[13] < 0.5f) continue;
            if (cls_name == "STREET_ADDRESS") {
                // a lone street-suffix word ('Weg') is not an address: it needs a house number right next to it
                if (tf_chk[14] < 0.5f) continue;
                bool has_no = false;
                for (int o : lines[tokens[i].line_id]) {
                    if (o == static_cast<int>(i) || tokens[o].block_id != tokens[i].block_id) continue;
                    if (std::abs(tokens[o].x - tokens[i].x2()) <= 2 * tokens[i].h || std::abs(tokens[i].x - tokens[o].x2()) <= 2 * tokens[i].h) {
                        if (std::regex_match(clean_words[o], re_houseno)) { has_no = true; break; }
                    }
                }
                if (!has_no) continue;
            }
            if (cls_name == "API_KEY_SECRET" && tf_chk[16] < 0.5f) continue;
            // Stage-2 ONNX guard: the layout classifier may NEVER create a name class on its own. Only a structural
            // first-name slot (greeting/@handle/form field, tf[3]/nf[4]/nf[9]) keeps its SAFE first-name verdict.
            if (cls_name == "SAFE_FIRST_NAME_ONLY" || cls_name == "FULL_NAME" || cls_name == "AMBIGUOUS_NAME") {
                bool first_slot = tf_chk[3] >= 0.6f || nf_chk[4] > 0.5f || nf_chk[9] > 0.5f;
                if (!first_slot || name_blocked[i] || IsInkToken(tokens[i])) continue;
                cls_name = "SAFE_FIRST_NAME_ONLY";
            }
            if (IsInkToken(tokens[i])) continue;
        }

        std::string action;
        float conf = 0.0f;
        if (!meta[i].forced_action.empty()) {
            action = meta[i].forced_action;
            conf = (action == "REVIEW") ? 0.65f : std::max(p_red, 0.90f);
        } else if (cls_name == "SAFE_FIRST_NAME_ONLY") {
            if (nbr_feats[i * 16 + 0] > 0.0f || nbr_feats[i * 16 + 1] > 0.0f || nbr_feats[i * 16 + 8] > 0.0f) {
                cls_name = "FULL_NAME";
                action = "REDACT";
                conf = std::max(p_red, 0.85f);
            } else {
                action = "SAFE";
                conf = p_safe;
            }
        } else if (cls_name == "AMBIGUOUS_NAME") {
            action = "REVIEW";
            conf = p_rev;
        } else {
            if (cls_name == "DATE_OF_BIRTH" && meta[i].forced_type.empty() && nbr_feats[i * 16 + 12] < 0.5f) continue;
            // A date of birth is a date: the model may label a clock time ('09:21') as
            // DATE_OF_BIRTH, and a chat timestamp is not personal data.
            if (cls_name == "DATE_OF_BIRTH" && meta[i].forced_type.empty() && !IstDatumsform(clean_words[i])) continue;
            action = "REDACT";
            conf = std::max(p_red, 0.90f);
        }

        std::vector<int> span = meta[i].span_tokens;
        int pw = meta[i].pair_with;
        if (pw >= 0 && std::find(span.begin(), span.end(), pw) == span.end()) {
            const PS_Token& pt = tokens[pw];
            bool same_row = std::abs(pt.cy() - tokens[i].cy()) <= 14.0f && std::abs(pt.x - tokens[i].x2()) <= 140;
            bool wrapped = (pt.y - tokens[i].y2() > 0 && pt.y - tokens[i].y2() <= 40 && std::abs(pt.x - tokens[i].x) <= 50);
            if (same_row || wrapped) span.push_back(pw);
        }

        std::vector<int> active_span;
        for (int sid : span) if (!consumed.count(sid)) active_span.push_back(sid);
        if (active_span.empty()) continue;
        for (int sid : active_span) consumed.insert(sid);
        std::sort(active_span.begin(), active_span.end());

        // One box per text line: a span wrapped across lines ('Rückruf bei Rami / Jamil', 'Maschinenbau Kern / GmbH')
        // must not black out the unrelated words that sit inside the union rectangle.
        std::map<int, std::vector<int>> by_line;
        for (int sid : active_span) by_line[tokens[sid].line_id].push_back(sid);
        for (auto& lg : by_line) {
        const std::vector<int>& line_span = lg.second;
        int x1 = tokens[line_span[0]].x, y1 = tokens[line_span[0]].y;
        int x2 = tokens[line_span[0]].x2(), y2 = tokens[line_span[0]].y2();
        std::string text;
        for (size_t k = 0; k < line_span.size(); ++k) {
            const PS_Token& tk = tokens[line_span[k]];
            x1 = std::min(x1, tk.x);
            y1 = std::min(y1, tk.y);
            x2 = std::max(x2, tk.x2());
            y2 = std::max(y2, tk.y2());
            if (k > 0) text += " ";
            text += tk.text;
        }

        std::string line_action = action;
        float line_conf = conf;
        std::string line_reason = meta[i].reason;
        if ((cls_name == "PHONE_NUMBER" || cls_name == "EMAIL") && line_action != "SAFE" && !safe_hashes_local.empty()) {
            std::vector<std::string> raw_line_toks;
            raw_line_toks.reserve(line_span.size());
            for (int sid : line_span) raw_line_toks.push_back(tokens[sid].text);
            std::string ckey = (cls_name == "PHONE_NUMBER") ? CanonicalPhoneHashInput(raw_line_toks) : CanonicalEmailHashInput(raw_line_toks);
            if (!ckey.empty()) {
                std::string ch = impl_->KeyedNameHashHex(ckey);
                if (!ch.empty() && safe_hashes_local.count(ch) > 0) {
                    line_action = "SAFE";
                    line_conf = 0.95f;
                    line_reason = "Gelernte Freigabe (2x als sicher best\u00E4tigt)";
                }
            }
        }

        PS_Region r;
        r.id = reg_id++;
        r.x = x1; r.y = y1; r.w = std::max(1, x2 - x1); r.h = std::max(1, y2 - y1);
        r.text = text;
        r.data_type = cls_name;
        r.confidence = line_conf;
        r.action = line_action;
        r.reason = line_reason;
        r.token_ids = line_span;
        regions.push_back(r);
        }
    }

    // A person name inside a file name: 'Bewerbung_Anna-Lena_Fuchs.pdf' is one word for
    // the OCR, so the name inside it stayed readable. The region covers the name only,
    // anchored at the separators in the picture. When the anchors cannot be proven the
    // whole word is covered instead - too much is a cosmetic loss, a readable name is a
    // data leak.
    for (size_t i = 0; i < n; ++i) {
        const PS_Token& tok = tokens[i];
        if (tok.sep_bars.empty()) continue;
        if (consumed.count(static_cast<int>(i))) continue;
        FileNameName fname;
        if (!DetectFileNameName(tok.text, &IsNameShapeText, fname)) {
            // The recogniser lost a separator: the picture shows more bars than the
            // text has underscores ('Bewerbung_Anna-Lena_Fuchs.pdf' comes back as
            // 'Baverbung/nna-Lena_Fuchs.pdf'), so the parts cannot be trusted and the
            // name rule cannot run. That is the same unprovable position the geometry
            // fails safe on - cover the whole word, but only when it actually carries a
            // name-shaped part, so a plain document file name stays readable.
            const size_t underscores = static_cast<size_t>(std::count(tok.text.begin(), tok.text.end(), '_'));
            if (tok.sep_bars.size() < underscores) continue;
            if (tok.sep_bars.size() == underscores) {
                // Picture and text agree on the separators, so every part sits in
                // a box of its own - only the reading of a part is destroyed
                // ('kJndenliste_/nja_Schroedeccw' where the picture shows
                // 'Kundenliste_Anja_Schroeder'). A second reading of those boxes is
                // the one thing that can tell a name from a document name here; a
                // text rule on the destroyed parts could not. The step is
                // segment_reread.cpp; the reference lives in
                // src/pipeline/post_passes.py.
                if (bgra == nullptr) continue;  // no picture on this call: nothing to re-read
                const auto teile = SplitFileNameParts(tok.text);
                std::vector<std::string> seitenteile;
                seitenteile.reserve(teile.size());
                for (const FileNamePart& part : teile) seitenteile.push_back(part.text);
                const auto boxen = privateshot::reread::SegmentBoxes(tok.x, tok.w, tok.sep_bars);
                const privateshot::reread::CropReader leser =
                    [this, bgra, img_w, img_h](const std::vector<uint8_t>& crop, int cw, int ch) {
                        std::string text;
                        const CropReading im_ausschnitt;
                        for (const PS_Token& t : ExtractTokensFromBGRA(crop, cw, ch)) text += t.text;
                        return text;
                    };
                const auto lesungen = privateshot::reread::ReadSegmentCrops(
                    *bgra, img_w, img_h, boxen, tok.y, tok.h, leser);
                privateshot::reread::RereadName region;
                if (!privateshot::reread::RereadFileNameName(seitenteile, lesungen, boxen,
                                                             tok.y, tok.h, &IsNameShapeText, region)) {
                    continue;
                }
                PS_Region r;
                r.id = reg_id++;
                r.x = region.x;
                r.y = region.y;
                r.w = std::max(1, region.w);
                r.h = std::max(1, region.h);
                r.text = region.text;
                r.data_type = "FULL_NAME";
                r.confidence = 0.90f;
                r.action = "REDACT";
                r.reason = "Personenname im Dateinamen (zweite Lesung der Segment-Boxen)";
                r.token_ids = { static_cast<int>(i) };
                r.sub_token = true;
                regions.push_back(r);
                continue;
            }
            if (tok.sep_bars.size() > underscores) {
            bool shaped = false;
            for (const FileNamePart& part : SplitFileNameParts(tok.text)) {
                if (IsNameShapeText(part.text)) { shaped = true; break; }
            }
            if (!shaped) continue;
            PS_Region lost;
            lost.id = reg_id++;
            lost.x = tok.x;
            lost.y = tok.y;
            lost.w = std::max(1, tok.w);
            lost.h = std::max(1, tok.h);
            lost.text = tok.text;
            lost.data_type = "FULL_NAME";
            lost.confidence = 0.90f;
            lost.action = "REDACT";
            lost.reason = "Personenname im Dateinamen (Trenner vom OCR verloren, Wort gesichert geschwaerzt)";
            lost.token_ids = { static_cast<int>(i) };
            regions.push_back(lost);
            continue;
            }
        }
        int left = 0;
        int right = 0;
        const bool proven = FileNamePixelRange(tok.text, fname, tok.sep_bars, tok.x, tok.w, left, right);
        PS_Region r;
        r.id = reg_id++;
        r.y = tok.y;
        r.h = std::max(1, tok.h);
        if (proven) {
            r.x = left;
            r.w = std::max(1, right - left);
            r.sub_token = true;
        } else {
            r.x = tok.x;
            r.w = std::max(1, tok.w);
        }
        r.text = tok.text.substr(static_cast<size_t>(fname.start), static_cast<size_t>(fname.end - fname.start));
        r.data_type = "FULL_NAME";
        r.confidence = 0.90f;
        r.action = "REDACT";
        r.reason = proven ? "Personenname im Dateinamen (Sub-Token-Region)"
                          : "Personenname im Dateinamen (Wort gesichert geschwaerzt)";
        r.token_ids = { static_cast<int>(i) };
        regions.push_back(r);
    }

    // An API key whose OCR word garbled the body: the provider prefix still proves
    // it. Scene S16 measured the shape on both front-ends - the key stayed readable
    // in the redacted screenshot because the clean-read secret regex never matches a
    // punctured body. The structural rule re-claims the word (prefix exact, body
    // long, mostly token charset and with a digit). Whole word box: too much is a
    // cosmetic loss, a readable credential is a leak.
    for (size_t i = 0; i < n; ++i) {
        const PS_Token& tok = tokens[i];
        if (consumed.count(static_cast<int>(i))) continue;
        if (!DetectGarbledSecretWord(tok.text)) continue;
        PS_Region r;
        r.id = reg_id++;
        r.x = tok.x;
        r.y = tok.y;
        r.w = std::max(1, tok.w);
        r.h = std::max(1, tok.h);
        r.text = tok.text;
        r.data_type = "API_KEY_SECRET";
        r.confidence = 0.90f;
        r.action = "REDACT";
        r.reason = "API-Schluessel mit entstelltem OCR-Text (Praefix-Anker)";
        r.token_ids = { static_cast<int>(i) };
        regions.push_back(r);
    }

    // A printed value behind the label that names it. Measured on the token path: 78 pairs
    // of a secret label with a value that carries no structure of its own gave no region for
    // 58 with the label apart and for 65 with it glued, and the word stayed readable in the
    // redacted screenshot. The label is the proof. The word behind it belongs to nobody, and
    // the interface words that follow such a label are listed in label_value.h. A login name
    // behind its label is a question to the user, a secret is burned. Whole word box: too
    // much is a cosmetic loss, a readable secret is a leak.
    {
        const auto claimed = [&consumed](int id) { return consumed.count(id) > 0; };
        for (const LabelledValue& lv : ValuesBehindLabel(tokens, low_words, label_origin, claimed)) {
            const PS_Token& tok = tokens[static_cast<size_t>(lv.value)];
            PS_Region r;
            r.id = reg_id++;
            r.x = tok.x;
            r.y = tok.y;
            r.w = std::max(1, tok.w);
            r.h = std::max(1, tok.h);
            r.text = tok.text;
            if (lv.kind == LabelValueKind::kSecret) {
                r.data_type = "API_KEY_SECRET";
                r.confidence = 0.90f;
                r.action = "REDACT";
                r.reason = "Geheimwert hinter einer Geheimnis-Beschriftung (der Wert traegt keine eigene Struktur)";
            } else {
                r.data_type = "AMBIGUOUS_NAME";
                r.confidence = 0.60f;
                r.action = "REVIEW";
                r.reason = "Anmeldename hinter einer Anmelde-Beschriftung (Pruefung)";
            }
            r.token_ids = { lv.value };
            regions.push_back(r);
            consumed.insert(lv.value);
        }
    }

    // A damaged piece of a name next to the mailbox that carries it: the anchor is a
    // region the passes above already claimed, so this runs last. The fragment gets its
    // own box - a region that swallowed its anchor would hide the anchor's own span.
    {
        const std::vector<PS_Region> fragment_regionen =
            FragmentAnkerRegions(tokens, consumed, regions, reg_id);
        regions.insert(regions.end(), fragment_regionen.begin(), fragment_regionen.end());
    }

    // The caller's tokens are the ones it will show and index: back into their space.
    FoldGluedLabelRegions(regions, raw_tokens, label_origin);
    return regions;
}

bool InferenceEngine::CaptureRectToRAM(int src_x, int src_y, int w, int h, std::vector<uint8_t>& out_bgra, int& out_w, int& out_h) {
    using FnSetDpiCtx = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
    static HMODULE hUser = GetModuleHandleW(L"user32.dll");
    static auto pSetCtx = hUser ? reinterpret_cast<FnSetDpiCtx>(GetProcAddress(hUser, "SetProcessDpiAwarenessContext")) : nullptr;
    if (pSetCtx) pSetCtx(reinterpret_cast<DPI_AWARENESS_CONTEXT>(-4));
    else SetProcessDPIAware();
    if (w <= 0 || h <= 0) return false;
    // The picture gets its memory before the screen is asked for it: when the memory does
    // not suffice this throws, and nothing of the screen's is taken yet.
    out_bgra.resize(static_cast<size_t>(w) * static_cast<size_t>(h) * 4);

    HDC hdcScreen = GetDC(nullptr);
    HDC hdcMem = CreateCompatibleDC(hdcScreen);
    HBITMAP hBmp = CreateCompatibleBitmap(hdcScreen, w, h);
    HGDIOBJ hOld = SelectObject(hdcMem, hBmp);
    BitBlt(hdcMem, 0, 0, w, h, hdcScreen, src_x, src_y, SRCCOPY | CAPTUREBLT);

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    int rows = GetDIBits(hdcMem, hBmp, 0, h, out_bgra.data(), &bmi, DIB_RGB_COLORS);

    SelectObject(hdcMem, hOld);
    DeleteObject(hBmp);
    DeleteDC(hdcMem);
    ReleaseDC(nullptr, hdcScreen);

    if (rows == 0) {
        SecureZeroAndVerify(out_bgra);
        return false;
    }
    for (size_t i = 3; i < out_bgra.size(); i += 4) out_bgra[i] = 255;
    out_w = w;
    out_h = h;
    return true;
}

bool InferenceEngine::CaptureDesktopToRAM(std::vector<uint8_t>& out_bgra, int& out_w, int& out_h) {
    using FnSetDpiCtx = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
    static HMODULE hUser = GetModuleHandleW(L"user32.dll");
    static auto pSetCtx = hUser ? reinterpret_cast<FnSetDpiCtx>(GetProcAddress(hUser, "SetProcessDpiAwarenessContext")) : nullptr;
    if (pSetCtx) pSetCtx(reinterpret_cast<DPI_AWARENESS_CONTEXT>(-4));
    else SetProcessDPIAware();
    int w = GetSystemMetrics(SM_CXSCREEN);
    int h = GetSystemMetrics(SM_CYSCREEN);
    return CaptureRectToRAM(0, 0, w, h, out_bgra, out_w, out_h);
}

bool InferenceEngine::SecureZeroAndVerify(std::vector<uint8_t>& buf) {
    if (!buf.empty()) {
        RtlSecureZeroMemory(buf.data(), buf.size());
    }
    for (uint8_t b : buf) {
        if (b != 0) return false;
    }
    return true;
}

bool InferenceEngine::IsSafeCustomStructuralRegex(const std::string& pattern) {
    return !Impl::HasNestedQuantifier(pattern);
}

bool InferenceEngine::ApplyRedactionsAndZero(
    std::vector<uint8_t>& raw_bgra,
    int w,
    int h,
    const std::vector<PS_Region>& regions,
    const std::wstring& out_png_path,
    bool& out_zero_verified
) {
    out_zero_verified = false;
    if (w <= 0 || h <= 0) return false;
    if (raw_bgra.size() < static_cast<size_t>(w) * static_cast<size_t>(h) * 4) return false;

    // One burn path for save, clipboard and quick-save: the same effect boxes and
    // the same irreversible pixel operations are used everywhere.
    const std::vector<v2::Box> boxes = v2::BuildEffectBoxes(regions, w, h, raw_bgra);
    std::vector<uint8_t> redacted;
    if (!v2::RenderRedactedCopy(raw_bgra, w, h, boxes, redacted)) {
        out_zero_verified = SecureZeroAndVerify(raw_bgra);
        return false;
    }

    CLSID pngClsid{};
    if (GetPngEncoderClsid(&pngClsid) < 0) {
        SecureZeroAndVerify(redacted);
        out_zero_verified = SecureZeroAndVerify(raw_bgra);
        return false;
    }

    Gdiplus::Bitmap bmp(w, h, w * 4, PixelFormat32bppARGB, redacted.data());
    Gdiplus::Status st = bmp.Save(out_png_path.c_str(), &pngClsid, nullptr);

    SecureZeroAndVerify(redacted);
    out_zero_verified = SecureZeroAndVerify(raw_bgra);
    return (st == Gdiplus::Ok) && out_zero_verified;
}

bool InferenceEngine::VerifyZeroNetworkActivity(std::string& report) const {
    bool has_wininet = GetModuleHandleW(L"wininet.dll") != nullptr;
    bool has_winhttp = GetModuleHandleW(L"winhttp.dll") != nullptr;
    bool has_ws2 = GetModuleHandleW(L"ws2_32.dll") != nullptr;
    std::ostringstream oss;
    oss << "wininet=" << (has_wininet ? 1 : 0)
        << " winhttp=" << (has_winhttp ? 1 : 0)
        << " ws2_32=" << (has_ws2 ? 1 : 0);
    report = oss.str();
    return !has_wininet && !has_winhttp && !has_ws2;
}

namespace {

struct Run1D {
    int start;
    int end;
};

std::vector<Run1D> Find1DRuns(const std::vector<uint8_t>& active, int min_gap, int min_len) {
    std::vector<Run1D> merged;
    const int n = static_cast<int>(active.size());
    int i = 0;
    while (i < n) {
        if (!active[i]) {
            ++i;
            continue;
        }
        int s = i;
        while (i < n && active[i]) ++i;
        int e = i;
        if (!merged.empty() && (s - merged.back().end) < min_gap) {
            merged.back().end = e;
        } else {
            merged.push_back({s, e});
        }
    }
    std::vector<Run1D> out;
    out.reserve(merged.size());
    for (const auto& r : merged) {
        if ((r.end - r.start) >= min_len) {
            out.push_back(r);
        }
    }
    return out;
}

bool IsNumericOrCodeFrag(const std::string& text) {
    if (text.empty()) return false;
    for (unsigned char c : text) {
        if (std::isdigit(c)) return true;
    }
    return text == "+" || text == "-" || text == "/" || text == "|";
}

void ExtractGlyphFeature(
    const std::vector<float>& diff,
    int img_w,
    int crop_x0,
    int crop_x1,
    int crop_y0,
    int crop_y1_incl,
    int line_top,
    int line_bot_incl,
    float* out_262
) {
    const int ch = crop_y1_incl - crop_y0 + 1;
    const int cw = crop_x1 - crop_x0;
    if (ch <= 0 || cw <= 0) {
        std::fill(out_262, out_262 + 262, 0.0f);
        return;
    }

    std::vector<float> tmp_row(static_cast<size_t>(ch) * 16, 0.0f);
    double sum_diff = 0.0;

    const float scale_x = static_cast<float>(cw) / 16.0f;
    const float support_x = std::max(1.0f, scale_x);
    for (int ry = 0; ry < ch; ++ry) {
        size_t src_row = static_cast<size_t>(crop_y0 + ry) * img_w;
        for (int dx = 0; dx < 16; ++dx) {
            float center = (static_cast<float>(dx) + 0.5f) * scale_x;
            int xmin = std::max(0, static_cast<int>(std::floor(center - support_x)));
            int xmax = std::min(cw, static_cast<int>(std::ceil(center + support_x)));
            float acc = 0.0f;
            float wsum = 0.0f;
            for (int sx = xmin; sx < xmax; ++sx) {
                float d = std::abs((static_cast<float>(sx) + 0.5f - center) / support_x);
                if (d < 1.0f) {
                    float wt = 1.0f - d;
                    float dv = diff[src_row + crop_x0 + sx];
                    float qv = static_cast<float>(static_cast<int>(std::min(255.0f, std::max(0.0f, dv * 255.0f))));
                    acc += wt * qv;
                    wsum += wt;
                }
            }
            tmp_row[static_cast<size_t>(ry) * 16 + dx] = (wsum > 0.0f) ? (acc / wsum) : 0.0f;
        }
        for (int sx = 0; sx < cw; ++sx) {
            sum_diff += static_cast<double>(diff[src_row + crop_x0 + sx]);
        }
    }

    const float scale_y = static_cast<float>(ch) / 16.0f;
    const float support_y = std::max(1.0f, scale_y);
    float mx = 0.0f;
    for (int dy = 0; dy < 16; ++dy) {
        float center = (static_cast<float>(dy) + 0.5f) * scale_y;
        int ymin = std::max(0, static_cast<int>(std::floor(center - support_y)));
        int ymax = std::min(ch, static_cast<int>(std::ceil(center + support_y)));
        for (int dx = 0; dx < 16; ++dx) {
            float acc = 0.0f;
            float wsum = 0.0f;
            for (int sy = ymin; sy < ymax; ++sy) {
                float d = std::abs((static_cast<float>(sy) + 0.5f - center) / support_y);
                if (d < 1.0f) {
                    float wt = 1.0f - d;
                    acc += wt * tmp_row[static_cast<size_t>(sy) * 16 + dx];
                    wsum += wt;
                }
            }
            float val = (wsum > 0.0f) ? ((acc / wsum) / 255.0f) : 0.0f;
            out_262[dy * 16 + dx] = val;
            if (val > mx) mx = val;
        }
    }

    if (mx > 1e-4f) {
        for (int i = 0; i < 256; ++i) out_262[i] /= mx;
    }

    const float line_h = std::max(static_cast<float>(line_bot_incl - line_top + 1), 1.0f);
    out_262[256] = static_cast<float>(crop_y0 - line_top) / line_h;
    out_262[257] = static_cast<float>(crop_y1_incl - line_top) / line_h;
    out_262[258] = std::min(static_cast<float>(cw) / line_h, 2.0f) / 2.0f;
    out_262[259] = std::min(static_cast<float>(ch) / line_h, 1.5f) / 1.5f;
    out_262[260] = std::min(static_cast<float>(cw) / std::max(static_cast<float>(ch), 1.0f), 3.0f) / 3.0f;
    out_262[261] = static_cast<float>(sum_diff / static_cast<double>(ch * cw));
}

std::vector<PS_Token> RunWindowsMediaOcr(const std::vector<uint8_t>& bgra, int w, int h) {
    static std::mutex s_ocr_mtx;
    std::lock_guard<std::mutex> ocr_lk(s_ocr_mtx);
    struct RawOcrLine {
        std::vector<PS_Token> words;
        float cy = 0.0f;
        float h = 0.0f;
        int x1 = 0;
        int x2 = 0;
    };
    std::vector<RawOcrLine> ocr_lines;

    std::thread worker([&]() {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        {
            try {
                using namespace winrt::Windows::Globalization;
                using namespace winrt::Windows::Graphics::Imaging;
                using namespace winrt::Windows::Media::Ocr;
                using namespace winrt::Windows::Storage::Streams;

                OcrEngine ocr = OcrEngine::TryCreateFromUserProfileLanguages();
                if (!ocr) {
                    Language de_lang(L"de-DE");
                    if (OcrEngine::IsLanguageSupported(de_lang)) {
                        ocr = OcrEngine::TryCreateFromLanguage(de_lang);
                    }
                }
                if (!ocr) {
                    Language en_lang(L"en-US");
                    if (OcrEngine::IsLanguageSupported(en_lang)) {
                        ocr = OcrEngine::TryCreateFromLanguage(en_lang);
                    }
                }
                if (!ocr) return;

                const int max_dim = static_cast<int>(OcrEngine::MaxImageDimension());
                // Seamless border margin so tight/shifted crops touching x=0 / y=0 never clip outer glyphs in Windows.Media.Ocr
                const int pad = (w < 1100 || h < 1100) ? 16 : 10;
                const int pw = w + 2 * pad;
                const int ph = h + 2 * pad;

                // Estimate actual text band height from horizontal contrast transitions, filtering out tall vertical borders
                float est_text_h = 0.0f;
                float avg_edge_jump = 100.0f;
                if (w >= 48 && h >= 20) {
                    std::vector<int> col_edges(static_cast<size_t>(w), 0);
                    int64_t jump_sum = 0;
                    int64_t jump_cnt = 0;
                    for (int y = 0; y < h; ++y) {
                        const uint8_t* srow = bgra.data() + static_cast<size_t>(y) * w * 4;
                        int prev_g = (srow[2] * 77 + srow[1] * 150 + srow[0] * 29) >> 8;
                        for (int x = 1; x < w; ++x) {
                            const uint8_t* p = srow + static_cast<size_t>(x) * 4;
                            int g = (p[2] * 77 + p[1] * 150 + p[0] * 29) >> 8;
                            int dg = std::abs(g - prev_g);
                            if (dg >= 26) {
                                ++col_edges[static_cast<size_t>(x)];
                                jump_sum += dg;
                                ++jump_cnt;
                            }
                            prev_g = g;
                        }
                    }
                    if (jump_cnt >= 50) {
                        avg_edge_jump = static_cast<float>(static_cast<double>(jump_sum) / static_cast<double>(jump_cnt));
                    }
                    std::vector<int> row_edges(static_cast<size_t>(h), 0);
                    for (int y = 0; y < h; ++y) {
                        const uint8_t* srow = bgra.data() + static_cast<size_t>(y) * w * 4;
                        int prev_g = (srow[2] * 77 + srow[1] * 150 + srow[0] * 29) >> 8;
                        int cnt = 0;
                        for (int x = 1; x < w; ++x) {
                            const uint8_t* p = srow + static_cast<size_t>(x) * 4;
                            int g = (p[2] * 77 + p[1] * 150 + p[0] * 29) >> 8;
                            if (x >= 2 && x < w - 2 && col_edges[static_cast<size_t>(x)] * 10 < h * 8 &&
                                std::abs(g - prev_g) >= 26) {
                                ++cnt;
                            }
                            prev_g = g;
                        }
                        row_edges[static_cast<size_t>(y)] = cnt;
                    }
                    int min_edges = std::max(3, std::min(18, w / 22));
                    std::vector<int> band_hs;
                    int y = 0;
                    while (y < h) {
                        if (row_edges[static_cast<size_t>(y)] < min_edges) { ++y; continue; }
                        int y0 = y;
                        while (y < h && row_edges[static_cast<size_t>(y)] >= min_edges) ++y;
                        int bh = y - y0;
                        if (bh >= 6 && bh <= 40) band_hs.push_back(bh);
                    }
                    if (!band_hs.empty()) {
                        size_t q_idx = (w >= 1400 || h >= 1400) ? (band_hs.size() / 4) : (band_hs.size() / 2);
                        std::nth_element(band_hs.begin(), band_hs.begin() + q_idx, band_hs.end());
                        est_text_h = static_cast<float>(band_hs[q_idx]);
                    }
                }

                const double px_area = static_cast<double>(std::max(1, w)) * static_cast<double>(std::max(1, h));
                const float area_scale = static_cast<float>(std::sqrt(16000000.0 / px_area));
                float desired_scale = (est_text_h > 0.0f)
                    ? std::max(1.50f, std::min(3.25f, 33.0f / est_text_h))
                    : std::min((px_area < 2.2e6) ? 3.25f : 2.50f, std::max(1.50f, area_scale));
                // Keep full-page benchmark scans crisp while preventing >2.8x ClearType blur on tiny crops of large fonts
                if (px_area >= 1.5e6 && px_area < 2.2e6) {
                    desired_scale = std::max(desired_scale, std::min(3.25f, area_scale));
                }
                // On 1440p / 4K / stretched Remote-Desktop captures, ensure small/medium UI text receives >= 2.50x tiled OCR
                if ((w >= 1400 || h >= 1400) && est_text_h <= 22.0f) {
                    desired_scale = std::max(desired_scale, 2.50f);
                }
                desired_scale = std::max(1.50f, std::min(3.25f, std::round(desired_scale * 4.0f) * 0.25f));

                // Per-coordinate edge strip medians so split dark/light layouts pad seamlessly along each border
                std::vector<uint8_t> left_bg(static_cast<size_t>(h) * 3, 255);
                std::vector<uint8_t> right_bg(static_cast<size_t>(h) * 3, 255);
                std::vector<uint8_t> top_bg(static_cast<size_t>(w) * 3, 255);
                std::vector<uint8_t> bot_bg(static_cast<size_t>(w) * 3, 255);
                auto compute_strip_median = [&](int x0, int x1, int y0, int y1, uint8_t* dst3) {
                    uint8_t ch[3][32];
                    int cnt = 0;
                    for (int sy = std::max(0, y0); sy <= std::min(h - 1, y1) && cnt < 32; ++sy) {
                        for (int sx = std::max(0, x0); sx <= std::min(w - 1, x1) && cnt < 32; ++sx) {
                            const uint8_t* p = bgra.data() + (static_cast<size_t>(sy) * w + sx) * 4;
                            ch[0][cnt] = p[0]; ch[1][cnt] = p[1]; ch[2][cnt] = p[2];
                            ++cnt;
                        }
                    }
                    if (cnt > 0) {
                        for (int c = 0; c < 3; ++c) {
                            std::nth_element(ch[c], ch[c] + cnt / 2, ch[c] + cnt);
                            dst3[c] = ch[c][cnt / 2];
                        }
                    }
                };
                if (w >= 1 && h >= 1) {
                    int sx_depth = std::min(3, w) - 1;
                    int sy_depth = std::min(3, h) - 1;
                    for (int y = 0; y < h; ++y) {
                        compute_strip_median(0, sx_depth, y - 4, y + 4, &left_bg[static_cast<size_t>(y) * 3]);
                        compute_strip_median(w - 1 - sx_depth, w - 1, y - 4, y + 4, &right_bg[static_cast<size_t>(y) * 3]);
                    }
                    for (int x = 0; x < w; ++x) {
                        compute_strip_median(x - 4, x + 4, 0, sy_depth, &top_bg[static_cast<size_t>(x) * 3]);
                        compute_strip_median(x - 4, x + 4, h - 1 - sy_depth, h - 1, &bot_bg[static_cast<size_t>(x) * 3]);
                    }
                }

                auto sample_src_rgb = [&](int sx, int sy) -> const uint8_t* {
                    if (sx >= 0 && sx < w && sy >= 0 && sy < h) {
                        return bgra.data() + (static_cast<size_t>(sy) * w + sx) * 4;
                    }
                    int cx = std::max(0, std::min(w - 1, sx));
                    int cy = std::max(0, std::min(h - 1, sy));
                    if (sx < 0) return &left_bg[static_cast<size_t>(cy) * 3];
                    if (sx >= w) return &right_bg[static_cast<size_t>(cy) * 3];
                    if (sy < 0) return &top_bg[static_cast<size_t>(cx) * 3];
                    return &bot_bg[static_cast<size_t>(cx) * 3];
                };

                // Break Windows.Media.Ocr's 4096px MaxImageDimension ceiling on 1080p / 1440p / 4K / multi-monitor
                // captures via overlapping tiles so small 8-11px TreeView fonts always receive the full 3.0-3.25x scale!
                const float fscale = desired_scale;
                struct OcrTile { int x0, y0, x1, y1; };
                std::vector<OcrTile> tiles;
                if (std::floor(pw * fscale) <= max_dim && std::floor(ph * fscale) <= max_dim) {
                    tiles.push_back({0, 0, w, h});
                } else {
                    const int max_tile_src = std::max(256, static_cast<int>(std::floor(max_dim / fscale)) - 2 * pad);
                    const int overlap = std::min(180, max_tile_src / 3);
                    const int step = std::max(128, max_tile_src - overlap);
                    auto build_spans = [&](int full_len) {
                        std::vector<std::pair<int, int>> spans;
                        if (full_len <= max_tile_src) {
                            spans.push_back({0, full_len});
                            return spans;
                        }
                        for (int s0 = 0; s0 < full_len; s0 += step) {
                            int s1 = std::min(full_len, s0 + max_tile_src);
                            if (s1 == full_len) {
                                int adj0 = std::max(0, full_len - max_tile_src);
                                if (spans.empty() || spans.back().second < full_len) {
                                    spans.push_back({adj0, full_len});
                                }
                                break;
                            }
                            spans.push_back({s0, s1});
                        }
                        return spans;
                    };
                    auto xs = build_spans(w);
                    auto ys = build_spans(h);
                    for (const auto& yp : ys) {
                        for (const auto& xp : xs) {
                            tiles.push_back({xp.first, yp.first, xp.second, yp.second});
                        }
                    }
                }

                struct TileWord {
                    PS_Token tok;
                    int tile_idx = 0;
                    int line_seq = 0;
                    int seam_dist = 100000;
                    bool keep = true;
                };
                std::vector<TileWord> all_tile_words;
                int global_line_seq = 0;

                auto count_alpha_cp = [](const std::string& part) -> int {
                    std::wstring wp = Utf8ToWide(part);
                    if (wp.empty()) return 0;
                    std::vector<WORD> ct(wp.size(), 0);
                    if (!GetStringTypeW(CT_CTYPE1, wp.data(), static_cast<int>(wp.size()), ct.data())) return 0;
                    int c = 0;
                    for (size_t i = 0; i < wp.size(); ++i) if (ct[i] & C1_ALPHA) ++c;
                    return c;
                };

                for (size_t ti_idx = 0; ti_idx < tiles.size(); ++ti_idx) {
                    const auto& tl = tiles[ti_idx];
                    const int tw = tl.x1 - tl.x0;
                    const int th = tl.y1 - tl.y0;
                    const int tpw = tw + 2 * pad;
                    const int tph = th + 2 * pad;
                    const int uw = std::max(1, std::min(max_dim, static_cast<int>(std::floor(tpw * fscale))));
                    const int uh = std::max(1, std::min(max_dim, static_cast<int>(std::floor(tph * fscale))));

                    const uint32_t byte_len = static_cast<uint32_t>(uw) * static_cast<uint32_t>(uh) * 4u;
                    Buffer ibuf(byte_len);
                    ibuf.Length(byte_len);
                    auto byte_access = ibuf.as<::Windows::Storage::Streams::IBufferByteAccess>();
                    uint8_t* raw_dst = nullptr;
                    if (FAILED(byte_access->Buffer(&raw_dst)) || !raw_dst) continue;

                    for (int dy = 0; dy < uh; ++dy) {
                        float sy_f = static_cast<float>(tl.y0) + (static_cast<float>(dy) + 0.5f) / fscale - 0.5f - static_cast<float>(pad);
                        int sy0 = static_cast<int>(std::floor(sy_f));
                        int sy1 = sy0 + 1;
                        float fy = std::max(0.0f, std::min(1.0f, sy_f - sy0));
                        uint8_t* drow = raw_dst + static_cast<size_t>(dy) * uw * 4;
                        for (int dx = 0; dx < uw; ++dx) {
                            float sx_f = static_cast<float>(tl.x0) + (static_cast<float>(dx) + 0.5f) / fscale - 0.5f - static_cast<float>(pad);
                            int sx0 = static_cast<int>(std::floor(sx_f));
                            int sx1 = sx0 + 1;
                            float fx = std::max(0.0f, std::min(1.0f, sx_f - sx0));
                            const uint8_t* p00 = sample_src_rgb(sx0, sy0);
                            const uint8_t* p10 = sample_src_rgb(sx1, sy0);
                            const uint8_t* p01 = sample_src_rgb(sx0, sy1);
                            const uint8_t* p11 = sample_src_rgb(sx1, sy1);
                            uint8_t* dp = drow + static_cast<size_t>(dx) * 4;
                            for (int c = 0; c < 3; ++c) {
                                float v0 = p00[c] * (1.0f - fx) + p10[c] * fx;
                                float v1 = p01[c] * (1.0f - fx) + p11[c] * fx;
                                dp[c] = static_cast<uint8_t>(std::min(255.0f, std::max(0.0f, v0 * (1.0f - fy) + v1 * fy)));
                            }
                            dp[3] = 255;
                        }
                    }

                    // Crisp edge-preserving 3x3 unsharp mask ONLY on blurred high-res / Remote-Desktop captures (avg_edge_jump < 82)
                    // so native crisp ClearType screenshots stay untouched while JPEG/bilinear-blurred 8-11px fonts recover clean contrast.
                    if ((w >= 1400 || h >= 1400) && avg_edge_jump < 82.0f && uw >= 8 && uh >= 8) {
                        std::vector<uint8_t> tmp_buf(raw_dst, raw_dst + byte_len);
                        for (int dy = 1; dy + 1 < uh; ++dy) {
                            const uint8_t* r_prev = tmp_buf.data() + static_cast<size_t>(dy - 1) * uw * 4;
                            const uint8_t* r_curr = tmp_buf.data() + static_cast<size_t>(dy) * uw * 4;
                            const uint8_t* r_next = tmp_buf.data() + static_cast<size_t>(dy + 1) * uw * 4;
                            uint8_t* drow = raw_dst + static_cast<size_t>(dy) * uw * 4;
                            for (int dx = 1; dx + 1 < uw; ++dx) {
                                size_t o = static_cast<size_t>(dx) * 4;
                                for (int c = 0; c < 3; ++c) {
                                    int center = r_curr[o + c];
                                    int blur = (r_prev[o - 4 + c] + 2 * r_prev[o + c] + r_prev[o + 4 + c] +
                                                2 * r_curr[o - 4 + c] + 4 * center + 2 * r_curr[o + 4 + c] +
                                                r_next[o - 4 + c] + 2 * r_next[o + c] + r_next[o + 4 + c] + 8) >> 4;
                                    int diff = center - blur;
                                    if (std::abs(diff) >= 5) {
                                        int sharp = center + ((diff * 3) >> 2); // +0.75 unsharp mask
                                        drow[o + c] = static_cast<uint8_t>(std::max(0, std::min(255, sharp)));
                                    }
                                }
                            }
                        }
                        RtlSecureZeroMemory(tmp_buf.data(), tmp_buf.size());
                    }

                    SoftwareBitmap soft_bmp = SoftwareBitmap::CreateCopyFromBuffer(
                        ibuf, BitmapPixelFormat::Bgra8, uw, uh, BitmapAlphaMode::Ignore
                    );
                    RtlSecureZeroMemory(raw_dst, byte_len);

                    OcrResult res = ocr.RecognizeAsync(soft_bmp).get();
                    soft_bmp.Close();

                    for (auto const& line : res.Lines()) {
                        int cur_lseq = global_line_seq++;
                        double sum_cy = 0.0, sum_h = 0.0;
                        size_t line_wcnt = 0;
                        for (auto const& word : line.Words()) {
                            std::string utf8 = winrt::to_string(word.Text());
                            if (utf8.empty()) continue;
                            auto r = word.BoundingRect();
                            int rx = std::max(0, std::min(w - 1, tl.x0 + static_cast<int>(std::round(r.X / fscale)) - pad));
                            int ry = std::max(0, std::min(h - 1, tl.y0 + static_cast<int>(std::round(r.Y / fscale)) - pad));
                            int rx2 = std::max(rx + 1, std::min(w, tl.x0 + static_cast<int>(std::round((r.X + r.Width) / fscale)) - pad));
                            int ry2 = std::max(ry + 1, std::min(h, tl.y0 + static_cast<int>(std::round((r.Y + r.Height) / fscale)) - pad));
                            int rw = std::max(1, rx2 - rx);
                            int rh = std::max(1, ry2 - ry);

                            int sdist = 100000;
                            if (tl.x0 > 0) sdist = std::min(sdist, rx - tl.x0);
                            if (tl.x1 < w) sdist = std::min(sdist, tl.x1 - rx2);
                            if (tl.y0 > 0) sdist = std::min(sdist, ry - tl.y0);
                            if (tl.y1 < h) sdist = std::min(sdist, tl.y1 - ry2);

                            // Drop words clipped directly on an internal seam (< 2px margin) since the overlapping neighbor tile has >= ~140px margin
                            if (tiles.size() > 1 && sdist < 2) continue;

                            auto push_tw = [&](const PS_Token& tk) {
                                if (line_wcnt > 0) {
                                    float ref_cy = static_cast<float>(sum_cy / line_wcnt);
                                    float ref_h = static_cast<float>(sum_h / line_wcnt);
                                    if (std::abs(tk.cy() - ref_cy) > 0.85f * std::max(ref_h, static_cast<float>(tk.h))) {
                                        cur_lseq = global_line_seq++;
                                        sum_cy = 0.0; sum_h = 0.0; line_wcnt = 0;
                                    }
                                }
                                sum_cy += tk.cy();
                                sum_h += static_cast<double>(tk.h);
                                ++line_wcnt;
                                all_tile_words.push_back({tk, static_cast<int>(ti_idx), cur_lseq, sdist, true});
                            };

                            // If OCR glues "Last,First" without a space (e.g. "AD...,Amit", "Weber,Hannah", "01Weber,Hannah"), split at the comma
                            size_t comma_pos = utf8.find(',');
                            if (utf8.find('@') == std::string::npos &&
                                comma_pos != std::string::npos && comma_pos >= 1 && comma_pos + 2 <= utf8.size()) {
                                std::string left_part = utf8.substr(0, comma_pos + 1);
                                std::string right_part = utf8.substr(comma_pos + 1);
                                if (count_alpha_cp(left_part) >= 2 && count_alpha_cp(right_part) >= 2) {
                                    int lw_px = std::max(1, static_cast<int>(std::round(rw * (static_cast<double>(comma_pos + 1) / utf8.size()))));
                                    int rw_px = std::max(1, rw - lw_px);
                                    push_tw(PS_Token{0, left_part, rx, ry, lw_px, rh, 0.96f, 0, 0});
                                    push_tw(PS_Token{0, right_part, rx + lw_px, ry, rw_px, rh, 0.96f, 0, 0});
                                    continue;
                                }
                            }
                            push_tw(PS_Token{0, utf8, rx, ry, rw, rh, 0.96f, 0, 0});
                        }
                    }
                }

                // Deduplicate overlapping detections across tile seams, preferring words furthest from internal seams
                if (tiles.size() > 1 && all_tile_words.size() > 1) {
                    std::vector<size_t> order(all_tile_words.size());
                    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
                    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
                        if (all_tile_words[a].seam_dist != all_tile_words[b].seam_dist) {
                            return all_tile_words[a].seam_dist > all_tile_words[b].seam_dist;
                        }
                        return all_tile_words[a].tok.w * all_tile_words[a].tok.h >
                               all_tile_words[b].tok.w * all_tile_words[b].tok.h;
                    });
                    for (size_t oi = 0; oi < order.size(); ++oi) {
                        auto& wa = all_tile_words[order[oi]];
                        if (!wa.keep) continue;
                        for (size_t oj = oi + 1; oj < order.size(); ++oj) {
                            auto& wb = all_tile_words[order[oj]];
                            if (!wb.keep || wb.tile_idx == wa.tile_idx) continue;
                            int iy = std::min(wa.tok.y2(), wb.tok.y2()) - std::max(wa.tok.y, wb.tok.y);
                            int min_h = std::max(1, std::min(wa.tok.h, wb.tok.h));
                            if (iy * 2 < min_h) continue;
                            int ix = std::min(wa.tok.x2(), wb.tok.x2()) - std::max(wa.tok.x, wb.tok.x);
                            int min_w = std::max(1, std::min(wa.tok.w, wb.tok.w));
                            float cbx = wb.tok.x + wb.tok.w * 0.5f;
                            bool center_inside = (cbx >= wa.tok.x && cbx <= wa.tok.x2());
                            if (ix * 20 >= min_w * 9 || center_inside) {
                                wb.keep = false;
                            }
                        }
                    }
                }

                // Reassemble kept words into RawOcrLines in original line order
                int prev_lseq = -1;
                RawOcrLine cur_ol;
                double sum_cy = 0.0, sum_h = 0.0;
                int min_x = 1000000, max_x = -1;
                auto flush_ol = [&]() {
                    if (!cur_ol.words.empty()) {
                        cur_ol.cy = static_cast<float>(sum_cy / cur_ol.words.size());
                        cur_ol.h = static_cast<float>(sum_h / cur_ol.words.size());
                        cur_ol.x1 = min_x;
                        cur_ol.x2 = max_x;
                        ocr_lines.push_back(std::move(cur_ol));
                        cur_ol = RawOcrLine{};
                        sum_cy = 0.0; sum_h = 0.0;
                        min_x = 1000000; max_x = -1;
                    }
                };
                for (const auto& tw : all_tile_words) {
                    if (!tw.keep) continue;
                    if (tw.line_seq != prev_lseq) {
                        flush_ol();
                        prev_lseq = tw.line_seq;
                    }
                    sum_cy += tw.tok.cy();
                    sum_h += static_cast<double>(tw.tok.h);
                    min_x = std::min(min_x, tw.tok.x);
                    max_x = std::max(max_x, tw.tok.x2());
                    cur_ol.words.push_back(tw.tok);
                }
                flush_ol();
            } catch (...) {
                ocr_lines.clear();
            }
        }
        // Release cached WinRT activation factories before RoUninitialize so subsequent OCR calls never dereference unloaded DLL vtables
        winrt::clear_factory_cache();
        winrt::uninit_apartment();
    });
    worker.join();

    if (ocr_lines.empty()) return {};

    // Preserve each Windows OcrLine intact; merge separate OcrLines on the exact same horizontal row (e.g. table columns)
    std::sort(ocr_lines.begin(), ocr_lines.end(), [](const RawOcrLine& a, const RawOcrLine& b) {
        if (std::abs(a.cy - b.cy) > 5.0f) return a.cy < b.cy;
        return a.x1 < b.x1;
    });

    std::vector<std::vector<PS_Token>> merged_rows;
    std::vector<float> row_cys;
    std::vector<float> row_hs;
    for (const auto& ol : ocr_lines) {
        int best_row = -1;
        float best_dy = 1e9f;
        for (size_t ri = 0; ri < merged_rows.size(); ++ri) {
            float dy = std::abs(ol.cy - row_cys[ri]);
            float tol = std::max(5.0f, 0.45f * std::max(row_hs[ri], ol.h));
            if (dy <= tol && dy < best_dy) {
                // Ensure horizontal intervals don't strongly overlap (separate columns on same row)
                bool overlaps = false;
                for (const auto& ex : merged_rows[ri]) {
                    if (!(ol.x2 <= ex.x || ol.x1 >= ex.x2())) {
                        overlaps = true;
                        break;
                    }
                }
                if (!overlaps) {
                    best_dy = dy;
                    best_row = static_cast<int>(ri);
                }
            }
        }
        if (best_row >= 0) {
            auto& dst = merged_rows[static_cast<size_t>(best_row)];
            dst.insert(dst.end(), ol.words.begin(), ol.words.end());
        } else {
            merged_rows.push_back(ol.words);
            row_cys.push_back(ol.cy);
            row_hs.push_back(ol.h);
        }
    }

    std::vector<PS_Token> out;
    for (size_t lid = 0; lid < merged_rows.size(); ++lid) {
        auto& row = merged_rows[lid];
        std::sort(row.begin(), row.end(), [](const PS_Token& a, const PS_Token& b) { return a.x < b.x; });
        int block_id = 0;
        for (size_t k = 0; k < row.size(); ++k) {
            PS_Token tok = row[k];
            if (!out.empty() && out.back().line_id == static_cast<int>(lid)) {
                int gap = tok.x - out.back().x2();
                if ((tok.text == "," || tok.text == "." || tok.text == ":" || tok.text == "...") && gap <= 12) {
                    out.back().text += tok.text;
                    out.back().w = std::max(out.back().x2(), tok.x2()) - out.back().x;
                    continue;
                }
                // Rejoin split hyphenated ID/code tokens (e.g. 'P-' + '24' -> 'P-24', 'P—' + '34' -> 'P-34')
                auto is_ascii_code_part = [](const std::string& s, bool& out_has_digit) {
                    out_has_digit = false;
                    if (s.empty() || s.size() > 14) return false;
                    for (unsigned char c : s) {
                        if (std::isdigit(c)) out_has_digit = true;
                        else if (!(std::isalpha(c) || c == '-' || c == '_')) return false;
                    }
                    return true;
                };
                if ((tok.text == "-" || tok.text == "\xE2\x80\x93" || tok.text == "\xE2\x80\x94") &&
                    gap >= -2 && gap <= 6 && k + 1 < row.size()) {
                    bool dummy_d = false;
                    if (out.back().text.size() <= 6 && is_ascii_code_part(out.back().text, dummy_d) &&
                        row[k + 1].x - tok.x2() <= 6) {
                        bool next_d = false;
                        if (is_ascii_code_part(row[k + 1].text, next_d) && next_d) {
                            out.back().text += "-";
                            out.back().w = std::max(out.back().x2(), tok.x2()) - out.back().x;
                            continue;
                        }
                    }
                }
                const std::string& prev_t = out.back().text;
                size_t dlen = 0;
                if (!prev_t.empty() && prev_t.back() == '-') dlen = 1;
                else if (prev_t.size() >= 3 &&
                         (prev_t.compare(prev_t.size() - 3, 3, "\xE2\x80\x93") == 0 ||
                          prev_t.compare(prev_t.size() - 3, 3, "\xE2\x80\x94") == 0)) dlen = 3;
                if (dlen > 0 && prev_t.size() > dlen && prev_t.size() - dlen <= 10 &&
                    gap >= -2 && gap <= std::max(8, out.back().h / 2)) {
                    std::string p_head = prev_t.substr(0, prev_t.size() - dlen);
                    std::string t_tail = tok.text;
                    std::string punct_end;
                    if (!t_tail.empty() && (t_tail.back() == ',' || t_tail.back() == ';')) {
                        punct_end = t_tail.back();
                        t_tail.pop_back();
                    }
                    bool head_d = false, tail_d = false;
                    if (is_ascii_code_part(p_head, head_d) && is_ascii_code_part(t_tail, tail_d) && tail_d) {
                        int nx2 = std::max(out.back().x2(), tok.x2());
                        int ny1 = std::min(out.back().y, tok.y);
                        int ny2 = std::max(out.back().y2(), tok.y2());
                        out.back().text = p_head + "-" + t_tail + punct_end;
                        out.back().y = ny1;
                        out.back().w = nx2 - out.back().x;
                        out.back().h = ny2 - ny1;
                        continue;
                    }
                }
                int ref_h = std::max(out.back().h, tok.h);
                int max_word_gap = std::max(58, static_cast<int>(std::round(ref_h * 3.4f)));
                if (gap > max_word_gap) {
                    ++block_id;
                }
            }
            tok.line_id = static_cast<int>(lid);
            tok.block_id = block_id;
            tok.id = static_cast<int>(out.size());
            out.push_back(tok);
        }
    }
    return out;
}

// Fail-closed ink recovery: Windows.Media.Ocr silently drops scripts without an installed recognizer (Han, Hangul,
// Kana, ...). Ink blobs that no OCR word covers are emitted as synthetic low-confidence tokens (U+FFFD) so the
// classifier can still redact them when they sit in a structurally confirmed person slot (person column, title
// chain, 'Kontakt:' trigger, address-block recipient line). They never create names on their own.
void AppendUnreadableInkTokens(const std::vector<uint8_t>& bgra, int w, int h, std::vector<PS_Token>& toks) {
    if (toks.size() < 3 || w < 32 || h < 32) return;
    std::vector<int> hs;
    for (const auto& t : toks) if (CountUtf8Letters(CleanWord(t.text)) >= 2) hs.push_back(t.h);
    if (hs.size() < 3) return;
    std::nth_element(hs.begin(), hs.begin() + hs.size() / 2, hs.end());
    const int med_h = hs[hs.size() / 2];
    if (med_h < 7 || med_h > 120) return;

    const size_t total = static_cast<size_t>(w) * static_cast<size_t>(h);
    std::vector<uint8_t> gray(total);
    for (size_t i = 0; i < total; ++i) {
        gray[i] = static_cast<uint8_t>((bgra[i * 4 + 2] * 77 + bgra[i * 4 + 1] * 150 + bgra[i * 4 + 0] * 29) >> 8);
    }
    // Local background = per-tile median; a pixel is ink if it differs strongly from ALL neighbouring tile medians
    const int tile = std::max(16, med_h * 2);
    const int gw = (w + tile - 1) / tile, gh = (h + tile - 1) / tile;
    std::vector<uint8_t> bg(static_cast<size_t>(gw) * gh, 255);
    {
        int hist[256];
        for (int gy = 0; gy < gh; ++gy) {
            for (int gx = 0; gx < gw; ++gx) {
                std::fill(hist, hist + 256, 0);
                int cnt = 0;
                for (int y = gy * tile; y < std::min(h, (gy + 1) * tile); y += 2) {
                    for (int x = gx * tile; x < std::min(w, (gx + 1) * tile); x += 2) { ++hist[gray[static_cast<size_t>(y) * w + x]]; ++cnt; }
                }
                int acc = 0, med = 255;
                for (int v = 0; v < 256; ++v) { acc += hist[v]; if (acc * 2 >= cnt) { med = v; break; } }
                bg[static_cast<size_t>(gy) * gw + gx] = static_cast<uint8_t>(med);
            }
        }
    }
    std::vector<uint8_t> fg(total, 0);
    for (int y = 0; y < h; ++y) {
        int gy = y / tile;
        for (int x = 0; x < w; ++x) {
            int gx = x / tile;
            int v = gray[static_cast<size_t>(y) * w + x];
            int md = 255;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    int ty = gy + dy, tx = gx + dx;
                    if (ty < 0 || tx < 0 || ty >= gh || tx >= gw) continue;
                    md = std::min(md, std::abs(v - static_cast<int>(bg[static_cast<size_t>(ty) * gw + tx])));
                }
            }
            if (md > 70) fg[static_cast<size_t>(y) * w + x] = 1;
        }
    }
    RtlSecureZeroMemory(gray.data(), gray.size());
    // Mask every OCR word (with margin for diacritics/descenders)
    const int mx = std::max(2, med_h / 4), my = std::max(2, (med_h * 9) / 20);
    for (const auto& t : toks) {
        int x0 = std::max(0, t.x - mx), x1 = std::min(w, t.x2() + mx);
        int y0 = std::max(0, t.y - my), y1 = std::min(h, t.y2() + my);
        for (int y = y0; y < y1; ++y) std::memset(&fg[static_cast<size_t>(y) * w + x0], 0, static_cast<size_t>(std::max(0, x1 - x0)));
    }
    // Remove long rules / borders
    const int hrun = std::max(40, med_h * 4), vrun = std::max(24, (med_h * 5) / 2);
    for (int y = 0; y < h; ++y) {
        int x = 0;
        while (x < w) {
            if (!fg[static_cast<size_t>(y) * w + x]) { ++x; continue; }
            int s = x;
            while (x < w && fg[static_cast<size_t>(y) * w + x]) ++x;
            if (x - s >= hrun) std::memset(&fg[static_cast<size_t>(y) * w + s], 0, static_cast<size_t>(x - s));
        }
    }
    for (int x = 0; x < w; ++x) {
        int y = 0;
        while (y < h) {
            if (!fg[static_cast<size_t>(y) * w + x]) { ++y; continue; }
            int s = y;
            while (y < h && fg[static_cast<size_t>(y) * w + x]) ++y;
            if (y - s >= vrun) for (int k = s; k < y; ++k) fg[static_cast<size_t>(k) * w + x] = 0;
        }
    }
    // Connected components (8-neighbourhood)
    struct Box { int x0, y0, x1, y1; int px; };
    std::vector<Box> comps;
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            size_t p = static_cast<size_t>(y) * w + x;
            if (fg[p] != 1) continue;
            Box b{ x, y, x, y, 0 };
            fg[p] = 2;
            std::vector<size_t> st;
            st.push_back(p);
            while (!st.empty()) {
                size_t q = st.back(); st.pop_back();
                int qy = static_cast<int>(q / w), qx = static_cast<int>(q % w);
                ++b.px;
                b.x0 = std::min(b.x0, qx); b.x1 = std::max(b.x1, qx);
                b.y0 = std::min(b.y0, qy); b.y1 = std::max(b.y1, qy);
                for (int dy = -1; dy <= 1; ++dy) {
                    int ny = qy + dy;
                    if (ny < 0 || ny >= h) continue;
                    for (int dx = -1; dx <= 1; ++dx) {
                        int nx = qx + dx;
                        if (nx < 0 || nx >= w) continue;
                        size_t r = static_cast<size_t>(ny) * w + nx;
                        if (fg[r] == 1) { fg[r] = 2; st.push_back(r); }
                    }
                }
            }
            int bw = b.x1 - b.x0 + 1, bh = b.y1 - b.y0 + 1;
            if (bh <= 2 * med_h && bw <= 3 * med_h && b.px >= 3) comps.push_back(b);
            if (comps.size() > 6000) break;
        }
        if (comps.size() > 6000) break;
    }
    RtlSecureZeroMemory(fg.data(), fg.size());
    if (comps.empty() || comps.size() > 6000) return; // graphics-heavy capture: no ink recovery
    // Merge strokes into glyphs (Han/Hangul glyphs consist of several disconnected strokes)
    const int gx_gap = std::max(1, med_h / 6), gy_gap = std::max(1, med_h / 3);
    bool changed = true;
    while (changed) {
        changed = false;
        for (size_t a = 0; a < comps.size(); ++a) {
            for (size_t b = a + 1; b < comps.size(); ++b) {
                const Box& A = comps[a]; const Box& B = comps[b];
                if (B.x0 > A.x1 + gx_gap || A.x0 > B.x1 + gx_gap || B.y0 > A.y1 + gy_gap || A.y0 > B.y1 + gy_gap) continue;
                Box M{ std::min(A.x0, B.x0), std::min(A.y0, B.y0), std::max(A.x1, B.x1), std::max(A.y1, B.y1), A.px + B.px };
                if (M.y1 - M.y0 + 1 > 2 * med_h) continue;
                comps[a] = M;
                comps.erase(comps.begin() + static_cast<long long>(b));
                changed = true;
                --b;
            }
        }
    }
    // Group glyphs into words on the same baseline band
    std::sort(comps.begin(), comps.end(), [](const Box& a, const Box& b) { return a.x0 < b.x0; });
    std::vector<Box> words;
    std::vector<char> used(comps.size(), 0);
    for (size_t a = 0; a < comps.size(); ++a) {
        if (used[a]) continue;
        Box W = comps[a];
        used[a] = 1;
        for (size_t b = a + 1; b < comps.size(); ++b) {
            if (used[b]) continue;
            const Box& B = comps[b];
            if (B.x0 > W.x1 + (med_h * 7) / 10) break;
            int ov = std::min(W.y1, B.y1) - std::max(W.y0, B.y0);
            int minh = std::min(W.y1 - W.y0, B.y1 - B.y0) + 1;
            if (ov * 2 < minh) continue;
            W = Box{ W.x0, std::min(W.y0, B.y0), std::max(W.x1, B.x1), std::max(W.y1, B.y1), W.px + B.px };
            used[b] = 1;
        }
        words.push_back(W);
    }
    // Keep glyph-like words only: full text height, stroke-like fill, not a solid block
    struct RowRef { float cy; float hh; int lid; };
    std::map<int, RowRef> rows;
    for (const auto& t : toks) {
        auto it = rows.find(t.line_id);
        if (it == rows.end()) rows[t.line_id] = { t.cy(), static_cast<float>(t.h), t.line_id };
    }
    int next_lid = 0;
    for (const auto& t : toks) next_lid = std::max(next_lid, t.line_id + 1);
    std::vector<PS_Token> ink;
    for (const auto& W : words) {
        int bw = W.x1 - W.x0 + 1, bh = W.y1 - W.y0 + 1;
        if (bh < (med_h * 6) / 10 || bh > (med_h * 8) / 5 || bw < std::max(4, (med_h * 5) / 10)) continue;
        float fill = static_cast<float>(W.px) / static_cast<float>(bw * bh);
        if (fill < 0.06f || fill > 0.68f) continue;
        PS_Token t{ 0, kInkTokenText, W.x0, W.y0, bw, bh, 0.01f + 0.00001f * static_cast<float>(std::min(999, W.px)), -1, 0 };
        ink.push_back(t);
        if (ink.size() > 600) return; // photo/graphics: do not flood
    }
    if (ink.empty()) return;
    // Attach ink words to existing OCR rows (same baseline band) or open new rows
    std::vector<std::pair<float, int>> new_rows; // cy -> lid
    for (auto& t : ink) {
        int best = -1; float bd = 1e9f;
        for (const auto& kv : rows) {
            float d = std::abs(kv.second.cy - t.cy());
            if (d <= 0.5f * std::max(kv.second.hh, static_cast<float>(t.h)) && d < bd) { bd = d; best = kv.first; }
        }
        if (best < 0) {
            for (const auto& nr : new_rows) {
                float d = std::abs(nr.first - t.cy());
                if (d <= 0.5f * t.h && d < bd) { bd = d; best = nr.second; }
            }
        }
        if (best < 0) { best = next_lid++; new_rows.push_back({ t.cy(), best }); }
        t.line_id = best;
    }
    toks.insert(toks.end(), ink.begin(), ink.end());
    // Re-number rows top-down, re-sort each row by x and recompute block ids with the OCR gap rule
    std::map<int, std::vector<PS_Token>> by_lid;
    for (auto& t : toks) by_lid[t.line_id].push_back(t);
    std::vector<std::pair<float, int>> order;
    for (auto& kv : by_lid) {
        double s = 0.0;
        for (auto& t : kv.second) s += t.cy();
        order.push_back({ static_cast<float>(s / kv.second.size()), kv.first });
    }
    std::sort(order.begin(), order.end());
    std::vector<PS_Token> out;
    out.reserve(toks.size());
    for (size_t r = 0; r < order.size(); ++r) {
        auto& row = by_lid[order[r].second];
        std::sort(row.begin(), row.end(), [](const PS_Token& a, const PS_Token& b) { return a.x < b.x; });
        int block_id = 0;
        for (size_t k = 0; k < row.size(); ++k) {
            PS_Token t = row[k];
            if (k > 0) {
                int gap = t.x - row[k - 1].x2();
                int ref_h = std::max(row[k - 1].h, t.h);
                if (gap > std::max(58, static_cast<int>(std::round(ref_h * 3.4f)))) ++block_id;
            }
            t.line_id = static_cast<int>(r);
            t.block_id = block_id;
            t.id = static_cast<int>(out.size());
            out.push_back(t);
        }
    }
    toks.swap(out);
}

} // namespace

namespace {

// Keeps a recognised picture for the second reading of the IP layer (IpPicture). Never the crop of
// a second reading, and nothing without tokens. The copy is made in front of the lock, so a
// classification that runs meanwhile is not held up by it.
void KeepIpPicture(IpPicture& slot, std::mutex& mu, const std::vector<uint8_t>& bgra, int w, int h,
                   const std::vector<PS_Token>& tokens) {
    if (t_reading_crop || tokens.empty()) return;
    IpPicture frisch;
    frisch.bgra = bgra;
    frisch.tokens = tokens;
    frisch.w = w;
    frisch.h = h;
    std::lock_guard<std::mutex> lock(mu);
    // Zeroize the raw pixels the slot held before, so unredacted BGRA does not
    // linger in memory after the slot is replaced (Issue #26).
    if (!slot.bgra.empty()) RtlSecureZeroMemory(slot.bgra.data(), slot.bgra.size());
    slot = std::move(frisch);
}

} // namespace

std::vector<PS_Token> InferenceEngine::ExtractTokensFromBGRA(const std::vector<uint8_t>& bgra, int w, int h) {
    if (w <= 0 || h <= 0 || bgra.size() < static_cast<size_t>(w) * static_cast<size_t>(h) * 4) {
        return {};
    }

    // The wave-17 measurement switch: force the ONNX fallback even where this
    // Windows has a media OCR, so the detector axis measures the fallback branch
    // (ACCEPTANCE_TESTS.md Block E) on the machine that ships the Windows path.
    // Read per call - no ini, no registry, nothing written.
#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4996) // getenv is deprecated by name; this reads one test switch and writes nothing
#endif
    const char* ocr_aus = std::getenv("PRIVATESHOT_DISABLE_WINDOWS_OCR");
#if defined(_MSC_VER)
#pragma warning(pop)
#endif
    auto winrt_tokens = (ocr_aus && ocr_aus[0] && ocr_aus[0] != '0')
                            ? std::vector<PS_Token>{} : RunWindowsMediaOcr(bgra, w, h);
    if (!winrt_tokens.empty()) {
        AppendUnreadableInkTokens(bgra, w, h, winrt_tokens);
        AnnotateSeparatorBars(bgra, w, h, winrt_tokens);
        // Kept only while the opt-in layer is on, and only until its first classification.
        if (impl_->ip_protection_enabled.load()) KeepIpPicture(impl_->ip_picture, impl_->ip_picture_mu, bgra, w, h, winrt_tokens);
        return winrt_tokens;
    }

    if (!res_info_.ort_loaded || !impl_->ocr_sess || !impl_->api) {
        return {};
    }

    const size_t total_px = static_cast<size_t>(w) * static_cast<size_t>(h);
    std::vector<float> gray(total_px);
    for (size_t i = 0; i < total_px; ++i) {
        float b = static_cast<float>(bgra[i * 4 + 0]);
        float g = static_cast<float>(bgra[i * 4 + 1]);
        float r = static_cast<float>(bgra[i * 4 + 2]);
        gray[i] = 0.299f * r + 0.587f * g + 0.114f * b;
    }

    const int tile = 16;
    const int gh = (h + tile - 1) / tile;
    const int gw = (w + tile - 1) / tile;
    std::vector<float> med(static_cast<size_t>(gh) * gw, 0.0f);
    float block[256];
    for (int gy = 0; gy < gh; ++gy) {
        for (int gx = 0; gx < gw; ++gx) {
            for (int ty = 0; ty < tile; ++ty) {
                int py = std::min(gy * tile + ty, h - 1);
                for (int tx = 0; tx < tile; ++tx) {
                    int px = std::min(gx * tile + tx, w - 1);
                    block[ty * tile + tx] = gray[static_cast<size_t>(py) * w + px];
                }
            }
            std::nth_element(block, block + 128, block + 256);
            float hi = block[128];
            float lo = *std::max_element(block, block + 128);
            med[static_cast<size_t>(gy) * gw + gx] = 0.5f * (lo + hi);
        }
    }

    std::vector<float> diff(total_px, 0.0f);
    std::vector<uint8_t> fg_mask(total_px, 0);
    for (int gy = 0; gy < gh; ++gy) {
        int gy_dn = (gy + 1) % gh;
        int gy_up = (gy + gh - 1) % gh;
        for (int gx = 0; gx < gw; ++gx) {
            int gx_rt = (gx + 1) % gw;
            int gx_lt = (gx + gw - 1) % gw;
            float m0 = med[static_cast<size_t>(gy) * gw + gx];
            float m1 = med[static_cast<size_t>(gy_dn) * gw + gx];
            float m2 = med[static_cast<size_t>(gy_up) * gw + gx];
            float m3 = med[static_cast<size_t>(gy) * gw + gx_rt];
            float m4 = med[static_cast<size_t>(gy) * gw + gx_lt];
            int y_end = std::min(h, (gy + 1) * tile);
            int x_end = std::min(w, (gx + 1) * tile);
            for (int py = gy * tile; py < y_end; ++py) {
                size_t row_off = static_cast<size_t>(py) * w;
                for (int px = gx * tile; px < x_end; ++px) {
                    float v = gray[row_off + px];
                    float md = std::min({
                        std::abs(v - m0), std::abs(v - m1), std::abs(v - m2),
                        std::abs(v - m3), std::abs(v - m4)
                    });
                    float d = std::min(1.0f, std::max(0.0f, md / 145.0f));
                    diff[row_off + px] = d;
                    fg_mask[row_off + px] = (d > 0.34f) ? 1 : 0;
                }
            }
        }
    }

    RtlSecureZeroMemory(gray.data(), gray.size() * sizeof(float));
    gray.clear();

    for (int y = 0; y < h; ++y) {
        size_t row_off = static_cast<size_t>(y) * w;
        int rsum = 0;
        for (int x = 0; x < w; ++x) rsum += fg_mask[row_off + x];
        if (rsum > 120) {
            int x = 0;
            while (x < w) {
                if (!fg_mask[row_off + x]) { ++x; continue; }
                int s = x;
                while (x < w && fg_mask[row_off + x]) ++x;
                if (x - s >= 70) {
                    for (int k = s; k < x; ++k) fg_mask[row_off + k] = 0;
                }
            }
        }
    }
    for (int x = 0; x < w; ++x) {
        int csum = 0;
        for (int y = 0; y < h; ++y) csum += fg_mask[static_cast<size_t>(y) * w + x];
        if (csum > 80) {
            int y = 0;
            while (y < h) {
                if (!fg_mask[static_cast<size_t>(y) * w + x]) { ++y; continue; }
                int s = y;
                while (y < h && fg_mask[static_cast<size_t>(y) * w + x]) ++y;
                if (y - s >= 60) {
                    for (int k = s; k < y; ++k) fg_mask[static_cast<size_t>(k) * w + x] = 0;
                }
            }
        }
    }

    std::vector<uint8_t> row_has_ink(h, 0);
    for (int y = 0; y < h; ++y) {
        size_t row_off = static_cast<size_t>(y) * w;
        int rsum = 0;
        for (int x = 0; x < w; ++x) rsum += fg_mask[row_off + x];
        if (rsum >= 2) row_has_ink[y] = 1;
    }
    auto y_lines = Find1DRuns(row_has_ink, 3, 5);

    struct WordSpec {
        int x, y, w, h, line_id, block_id, n_chars;
    };
    const int max_chars = 4500;
    std::vector<float> char_feats;
    std::vector<WordSpec> word_specs;
    int num_chars = 0;
    int line_counter = 0;

    for (const auto& yl : y_lines) {
        int y0 = yl.start, y1 = yl.end;
        int line_h = y1 - y0;
        if (line_h > 48 || line_h < 5) continue;

        std::vector<uint8_t> col_ink(w, 0);
        for (int x = 0; x < w; ++x) {
            for (int y = y0; y < y1; ++y) {
                if (fg_mask[static_cast<size_t>(y) * w + x]) {
                    col_ink[x] = 1;
                    break;
                }
            }
        }
        auto block_runs = Find1DRuns(col_ink, 24, 2);

        for (size_t b_idx = 0; b_idx < block_runs.size(); ++b_idx) {
            int bx0 = block_runs[b_idx].start;
            int bx1 = block_runs[b_idx].end;
            int ly0 = -1, ly1 = -1;
            for (int y = y0; y < y1; ++y) {
                for (int x = bx0; x < bx1; ++x) {
                    if (fg_mask[static_cast<size_t>(y) * w + x]) {
                        if (ly0 < 0) ly0 = y;
                        ly1 = y + 1;
                        break;
                    }
                }
            }
            if (ly0 < 0) continue;
            int local_h = ly1 - ly0;
            if (local_h < 5 || local_h > 44) continue;

            int word_gap = std::max(4, std::min(5, static_cast<int>(std::llround(local_h * 0.28))));
            std::vector<uint8_t> local_col_ink(bx1 - bx0, 0);
            for (int x = bx0; x < bx1; ++x) {
                for (int y = ly0; y < ly1; ++y) {
                    if (fg_mask[static_cast<size_t>(y) * w + x]) {
                        local_col_ink[x - bx0] = 1;
                        break;
                    }
                }
            }
            auto word_runs = Find1DRuns(local_col_ink, word_gap, 1);

            int line_id = line_counter;
            int block_id = static_cast<int>(b_idx);
            for (const auto& wr : word_runs) {
                int wx0 = bx0 + wr.start;
                int wx1 = bx0 + wr.end;
                int tight_y0 = -1, tight_y1 = -1;
                for (int y = ly0; y < ly1; ++y) {
                    for (int x = wx0; x < wx1; ++x) {
                        if (fg_mask[static_cast<size_t>(y) * w + x]) {
                            if (tight_y0 < 0) tight_y0 = y;
                            tight_y1 = y + 1;
                            break;
                        }
                    }
                }
                if (tight_y0 < 0) continue;

                int ww = wx1 - wx0;
                std::vector<uint8_t> char_col_ink(ww, 0);
                for (int x = wx0; x < wx1; ++x) {
                    for (int y = ly0; y < ly1; ++y) {
                        if (diff[static_cast<size_t>(y) * w + x] > 0.44f) {
                            char_col_ink[x - wx0] = 1;
                            break;
                        }
                    }
                }
                bool use_diff = true;
                auto char_runs = Find1DRuns(char_col_ink, 1, 1);
                if (char_runs.empty()) {
                    use_diff = false;
                    std::fill(char_col_ink.begin(), char_col_ink.end(), 0);
                    for (int x = wx0; x < wx1; ++x) {
                        for (int y = ly0; y < ly1; ++y) {
                            if (fg_mask[static_cast<size_t>(y) * w + x]) {
                                char_col_ink[x - wx0] = 1;
                                break;
                            }
                        }
                    }
                    char_runs = Find1DRuns(char_col_ink, 1, 1);
                }

                int added_chars = 0;
                for (const auto& cr : char_runs) {
                    if (num_chars >= max_chars) break;
                    int cx0 = wx0 + cr.start;
                    int cx1 = wx0 + cr.end;
                    int cy0 = -1, cy1_incl = -1;
                    for (int y = ly0; y < ly1; ++y) {
                        for (int x = cx0; x < cx1; ++x) {
                            bool hit = use_diff
                                ? (diff[static_cast<size_t>(y) * w + x] > 0.44f)
                                : (fg_mask[static_cast<size_t>(y) * w + x] != 0);
                            if (hit) {
                                if (cy0 < 0) cy0 = y;
                                cy1_incl = y;
                                break;
                            }
                        }
                    }
                    if (cy0 < 0 || cx1 <= cx0) continue;

                    size_t off = char_feats.size();
                    char_feats.resize(off + 262, 0.0f);
                    ExtractGlyphFeature(diff, w, cx0, cx1, cy0, cy1_incl, ly0, ly1 - 1, char_feats.data() + off);
                    ++num_chars;
                    ++added_chars;
                }
                if (added_chars > 0) {
                    word_specs.push_back({wx0, tight_y0, wx1 - wx0, tight_y1 - tight_y0, line_id, block_id, added_chars});
                }
            }
            ++line_counter;
        }
    }

    RtlSecureZeroMemory(diff.data(), diff.size() * sizeof(float));
    RtlSecureZeroMemory(fg_mask.data(), fg_mask.size());

    if (num_chars == 0) {
        return {};
    }

    auto CreateTensor = reinterpret_cast<FnCreateTensorWithData>(impl_->api[49]);
    auto Run = reinterpret_cast<FnRun>(impl_->api[9]);
    auto GetMutableData = reinterpret_cast<FnGetTensorMutableData>(impl_->api[51]);
    auto ReleaseVal = reinterpret_cast<FnRelease>(impl_->api[96]);
    auto ReleaseStatus = reinterpret_cast<FnRelease>(impl_->api[93]);

    int64_t in_shape[2] = { static_cast<int64_t>(num_chars), 262 };
    void* in_val = nullptr;
    void* st1 = CreateTensor(impl_->mem_info, char_feats.data(), char_feats.size() * sizeof(float), in_shape, 2, 1, &in_val);
    if (st1 || !in_val) {
        if (st1) ReleaseStatus(st1);
        if (in_val) ReleaseVal(in_val);
        return {};
    }

    const char* in_names[1] = { "patch_feat" };
    const void* in_vals[1] = { in_val };
    const char* out_names[1] = { "glyph_logits" };
    void* out_vals[1] = { nullptr };
    void* st_run = Run(impl_->ocr_sess, nullptr, in_names, in_vals, 1, out_names, 1, out_vals);

    std::vector<float> logits(static_cast<size_t>(num_chars) * 94, 0.0f);
    bool ocr_ok = false;
    if (!st_run && out_vals[0]) {
        const int64_t ocr_dims[2] = { static_cast<int64_t>(num_chars), 94 };
        void* lp = nullptr;
        if (VerifyOrtFloatTensorShape(impl_->api, out_vals[0], logits.size(), ocr_dims, 2)) {
            GetMutableData(out_vals[0], &lp);
        }
        if (lp) {
            std::memcpy(logits.data(), lp, logits.size() * sizeof(float));
            ocr_ok = true;
        }
    } else if (st_run) {
        ReleaseStatus(st_run);
    }
    if (out_vals[0]) ReleaseVal(out_vals[0]);
    ReleaseVal(in_val);

    if (!ocr_ok) {
        return {};
    }

    std::vector<char> pred_chars(num_chars, '?');
    std::vector<float> pred_confs(num_chars, 0.0f);
    for (int i = 0; i < num_chars; ++i) {
        const float* row = &logits[static_cast<size_t>(i) * 94];
        float mx = *std::max_element(row, row + 94);
        double exp_sum = 0.0;
        int best_id = 0;
        float best_val = row[0];
        for (int c = 0; c < 94; ++c) {
            if (row[c] > best_val) {
                best_val = row[c];
                best_id = c;
            }
            exp_sum += std::exp(static_cast<double>(row[c] - mx));
        }
        pred_chars[i] = static_cast<char>(33 + best_id);
        pred_confs[i] = (exp_sum > 0.0) ? static_cast<float>(std::exp(static_cast<double>(best_val - mx)) / exp_sum) : 0.0f;
    }

    std::vector<PS_Token> tokens;
    tokens.reserve(word_specs.size());
    int cursor = 0;
    for (size_t wi = 0; wi < word_specs.size(); ++wi) {
        const auto& ws = word_specs[wi];
        std::string txt;
        txt.reserve(ws.n_chars);
        double conf_sum = 0.0;
        for (int k = 0; k < ws.n_chars; ++k) {
            txt.push_back(pred_chars[cursor + k]);
            conf_sum += pred_confs[cursor + k];
        }
        cursor += ws.n_chars;
        float conf = (ws.n_chars > 0) ? static_cast<float>(conf_sum / ws.n_chars) : 0.0f;
        tokens.push_back({
            static_cast<int>(wi),
            txt,
            ws.x,
            ws.y,
            ws.w,
            ws.h,
            conf,
            ws.line_id,
            ws.block_id
        });
    }

    if (tokens.size() <= 1) {
        return tokens;
    }

    std::vector<PS_Token> merged;
    merged.reserve(tokens.size());
    merged.push_back(tokens[0]);
    for (size_t i = 1; i < tokens.size(); ++i) {
        PS_Token& prev = merged.back();
        const PS_Token& tok = tokens[i];
        int gap = tok.x - prev.x2();
        if (prev.line_id == tok.line_id &&
            prev.block_id == tok.block_id &&
            gap >= 0 && gap <= 5 &&
            IsNumericOrCodeFrag(prev.text) &&
            IsNumericOrCodeFrag(tok.text) &&
            (prev.text.empty() || prev.text.back() != ':')) {
            int nx2 = std::max(prev.x2(), tok.x2());
            int ny1 = std::min(prev.y, tok.y);
            int ny2 = std::max(prev.y2(), tok.y2());
            prev.text += tok.text;
            prev.y = ny1;
            prev.w = nx2 - prev.x;
            prev.h = ny2 - ny1;
            prev.confidence = std::min(prev.confidence, tok.confidence);
        } else {
            merged.push_back(tok);
        }
    }
    for (size_t i = 0; i < merged.size(); ++i) {
        merged[i].id = static_cast<int>(i);
    }
    AnnotateSeparatorBars(bgra, w, h, merged);
    if (impl_->ip_protection_enabled.load()) KeepIpPicture(impl_->ip_picture, impl_->ip_picture_mu, bgra, w, h, merged);
    return merged;
}

std::vector<PS_Region> InferenceEngine::AnalyzeBGRA(const std::vector<uint8_t>& bgra, int w, int h) {
    auto tokens = ExtractTokensFromBGRA(bgra, w, h);
    return ClassifyTokens(tokens, &bgra, w, h);
}

bool InferenceEngine::CommitUserLearningAndSave(
    const std::vector<PS_Region>& initial_regions,
    const std::vector<PS_Region>& final_regions,
    const std::vector<PS_Token>& tokens,
    int& out_new_regex_count,
    bool& out_rules_updated
) {
    out_new_regex_count = 0;
    out_rules_updated = false;
    if (!impl_) return false;
    std::lock_guard<std::mutex> state_lock(impl_->state_mu);
    std::lock_guard<std::mutex> heur_lock(impl_->heur_mu);
    bool changed = false;
    const size_t n = tokens.size();

    int med_th = 14;
    if (!tokens.empty()) {
        std::vector<int> hs;
        hs.reserve(n);
        for (const auto& tk : tokens) if (tk.h > 4) hs.push_back(tk.h);
        if (!hs.empty()) {
            std::nth_element(hs.begin(), hs.begin() + hs.size() / 2, hs.end());
            med_th = std::max(8, hs[hs.size() / 2]);
        }
    }

    auto collect_covered = [&](const PS_Region& r) {
        std::vector<int> covered;
        std::unordered_set<int> seen;
        const bool keep_unbound_ids = (!r.user_overridden && r.data_type != "MANUAL_REDACTION" && r.data_type != "LEARNED_MANUAL_BOX");
        for (int tid : r.token_ids) {
            if (tid < 0 || tid >= static_cast<int>(n) || seen.count(tid)) continue;
            if (keep_unbound_ids) {
                covered.push_back(tid);
                seen.insert(tid);
            } else {
                const auto& tk = tokens[tid];
                int ox1 = std::max(tk.x, r.x), oy1 = std::max(tk.y, r.y);
                int ox2 = std::min(tk.x2(), r.x + r.w), oy2 = std::min(tk.y2(), r.y + r.h);
                if (ox2 > ox1 && oy2 > oy1 && (oy2 - oy1) * 100 >= std::max(1, tk.h) * 45) {
                    covered.push_back(tid);
                    seen.insert(tid);
                }
            }
        }
        std::unordered_map<int, float> max_vy_by_line;
        float best_line_vy = 0.0f;
        for (size_t ti = 0; ti < n; ++ti) {
            const auto& tk = tokens[ti];
            int ox1 = std::max(tk.x, r.x), oy1 = std::max(tk.y, r.y);
            int ox2 = std::min(tk.x2(), r.x + r.w), oy2 = std::min(tk.y2(), r.y + r.h);
            if (ox2 <= ox1 || oy2 <= oy1) continue;
            float vx = static_cast<float>(ox2 - ox1) / static_cast<float>(std::max(1, tk.w));
            float vy = static_cast<float>(oy2 - oy1) / static_cast<float>(std::max(1, tk.h));
            int cx = tk.x + tk.w / 2;
            if ((cx >= r.x - 2 && cx <= r.x + r.w + 2) || vx >= 0.25f) {
                float& cur = max_vy_by_line[tk.line_id];
                cur = std::max(cur, vy);
                best_line_vy = std::max(best_line_vy, cur);
            }
        }
        const bool single_line_box = (r.h <= std::max(28, static_cast<int>(std::round(med_th * 2.15f)))) && (best_line_vy >= 0.65f);
        for (size_t ti = 0; ti < n; ++ti) {
            if (seen.count(static_cast<int>(ti))) continue;
            const auto& tk = tokens[ti];
            int cx = tk.x + tk.w / 2;
            int cy = tk.y + tk.h / 2;
            int ox1 = std::max(tk.x, r.x), oy1 = std::max(tk.y, r.y);
            int ox2 = std::min(tk.x2(), r.x + r.w), oy2 = std::min(tk.y2(), r.y + r.h);
            if (ox2 <= ox1 || oy2 <= oy1) {
                if (cx >= r.x - 2 && cx <= r.x + r.w + 2 && cy >= r.y - 2 && cy <= r.y + r.h + 2) {
                    covered.push_back(static_cast<int>(ti));
                    seen.insert(static_cast<int>(ti));
                }
                continue;
            }
            if (single_line_box) {
                auto it_lv = max_vy_by_line.find(tk.line_id);
                if (it_lv != max_vy_by_line.end() && it_lv->second < 0.55f) continue;
            }
            float vx = static_cast<float>(ox2 - ox1) / static_cast<float>(std::max(1, tk.w));
            float vy = static_cast<float>(oy2 - oy1) / static_cast<float>(std::max(1, tk.h));
            bool vert_ok = (vy >= 0.50f) || (!single_line_box && cy >= r.y - 2 && cy <= r.y + r.h + 2);
            bool horiz_ok = (cx >= r.x - 2 && cx <= r.x + r.w + 2) || (vx >= 0.25f) ||
                            (CountUtf8Letters(CleanWord(tk.text)) >= 4 && (ox2 - ox1) >= 10 && vy >= 0.60f);
            if (vert_ok && horiz_ok) {
                covered.push_back(static_cast<int>(ti));
                seen.insert(static_cast<int>(ti));
            }
        }
        std::sort(covered.begin(), covered.end());
        return covered;
    };

    // Precompute token words, line grouping & contrastive DistilBERT scores for 16D System-1 feature extraction
    std::vector<std::string> clean_words(n), low_words(n);
    std::map<int, std::vector<int>> lines;
    for (size_t i = 0; i < n; ++i) {
        clean_words[i] = CleanWord(tokens[i].text);
        low_words[i] = ToLower(clean_words[i]);
        lines[tokens[i].line_id].push_back(static_cast<int>(i));
    }
    std::vector<int> ordered_lids;
    for (auto& kv : lines) {
        std::sort(kv.second.begin(), kv.second.end(), [&](int a, int b) { return tokens[a].x < tokens[b].x; });
        ordered_lids.push_back(kv.first);
    }
    std::sort(ordered_lids.begin(), ordered_lids.end(), [&](int la, int lb) {
        return tokens[lines[la][0]].y < tokens[lines[lb][0]].y;
    });

    std::vector<int> seg_key(n, 0);
    std::vector<char> ner_skip(n, 0);
    for (size_t i = 0; i < n; ++i) {
        seg_key[i] = tokens[i].block_id;
        if (IsInkToken(tokens[i]) || IsSortOrCodeToken(clean_words[i])) ner_skip[i] = 1;
    }
    std::vector<Impl::NerScore> ner = impl_->ComputeDistilBertScores(tokens, ordered_lids, lines, seg_key, ner_skip);
    bool ner_ok = !ner.empty() && impl_->ner_sess != nullptr;

    std::vector<int> col_align_peers(n, 0);
    std::vector<float> col_peer_per_avg(n, 0.0f);
    for (size_t i = 0; i < n; ++i) {
        if (clean_words[i].empty() || CountUtf8Letters(clean_words[i]) < 2 || !StartsWithUpperAlpha(clean_words[i])) continue;
        int peers = 0;
        float psum = 0.0f;
        for (size_t j = 0; j < n; ++j) {
            if (tokens[j].line_id == tokens[i].line_id) continue;
            if (std::abs(tokens[j].x - tokens[i].x) <= 24 && CountUtf8Letters(clean_words[j]) >= 2 && StartsWithUpperAlpha(clean_words[j])) {
                ++peers;
                psum += (ner_ok && !ner_skip[j]) ? ner[j].per : 0.0f;
            }
        }
        col_align_peers[i] = peers;
        col_peer_per_avg[i] = (peers > 0) ? (psum / peers) : 0.0f;
    }

    std::vector<int> s1_col_hints = ComputeS1ColumnHints(tokens, low_words, lines, ordered_lids);
    const float doc_ctx_score = ComputeS1DocumentContextScore(tokens, low_words);
    std::unordered_map<int, int> lid_rank;
    for (size_t li = 0; li < ordered_lids.size(); ++li) lid_rank[ordered_lids[li]] = static_cast<int>(li);

    // 24D Bounded EMA-RMSProp + Prior-Anchored Trust-Region Online Update (drift-safe & freeze-free)
    auto update_s1_online = [&](const std::vector<int>& alpha_sp, float y_target, float sample_weight, bool is_teacher) {
        if (alpha_sp.empty() || alpha_sp.size() > 6) return;
        float p_sum = 0.0f, o_sum = 0.0f, l_sum = 0.0f, m_sum = 0.0f, conf_sum = 0.0f;
        bool all_tit = true, any_up = false, any_hyph = false, col_al = false, any_ocr_noise = false;
        float peer_p = 0.0f;
        int col_hint_val = 0;
        for (int ti : alpha_sp) {
            float pr = (ner_ok && !ner_skip[ti]) ? std::min(1.0f, std::max(0.0f, ner[ti].per + impl_->ner_sensitivity_bias)) : 0.0f;
            float og = (ner_ok && !ner_skip[ti]) ? ner[ti].org : 0.0f;
            float lc = (ner_ok && !ner_skip[ti]) ? ner[ti].loc : 0.0f;
            p_sum += pr; o_sum += og; l_sum += lc;
            m_sum += std::max(-1.0f, std::min(1.0f, pr - std::max(og, lc)));
            conf_sum += std::max(0.0f, std::min(1.0f, tokens[ti].confidence));
            if (!IsTitleCase(clean_words[ti])) all_tit = false;
            if (IsAllUpperNameLetters(clean_words[ti])) any_up = true;
            if (clean_words[ti].find('-') != std::string::npos || clean_words[ti].find('_') != std::string::npos) any_hyph = true;
            if (col_align_peers[ti] >= 2) { col_al = true; peer_p = std::max(peer_p, col_peer_per_avg[ti]); }
            if (s1_col_hints[ti] != 0) col_hint_val = (s1_col_hints[ti] > 0 || col_hint_val == 0) ? s1_col_hints[ti] : col_hint_val;
            std::string ok = OcrConfusionAlphaKey(tokens[ti].text);
            if ((!ok.empty() && ok != low_words[ti]) || tokens[ti].text.find("\xEF\xBF\xBD") != std::string::npos) {
                any_ocr_noise = true;
            }
        }
        float inv = 1.0f / static_cast<float>(alpha_sp.size());
        int head = alpha_sp[0];
        const auto& ltoks = lines[tokens[head].line_id];
        bool after_sort = false, row_partner = false, after_honorific = false;
        float colon_prox = 0.0f;
        int single_blk_words = 0, lc_words = 0;
        for (size_t lp = 0; lp < ltoks.size(); ++lp) {
            int li_t = ltoks[lp];
            if (li_t == head && lp > 0) {
                int prev_t = ltoks[lp - 1];
                if (IsSortOrCodeToken(clean_words[prev_t])) after_sort = true;
                if (Honorifics().count(low_words[prev_t])) after_honorific = true;
                if (!tokens[prev_t].text.empty() && tokens[prev_t].text.back() == ':') {
                    if (IsColonPersonTriggerLabel(low_words[prev_t]) || IsPersonHeaderHintWord(low_words[prev_t])) {
                        colon_prox = 1.0f;
                    } else if (IsNonPersonColonLabel(low_words[prev_t])) {
                        colon_prox = -1.0f;
                    }
                }
            }
            if (std::find(alpha_sp.begin(), alpha_sp.end(), li_t) == alpha_sp.end() && tokens[li_t].block_id != tokens[head].block_id) {
                float opr = (ner_ok && !ner_skip[li_t]) ? ner[li_t].per : 0.0f;
                if (opr >= 0.45f) row_partner = true;
            }
            if (tokens[li_t].block_id == tokens[head].block_id) {
                ++single_blk_words;
                if (!clean_words[li_t].empty() && !StartsWithUpperAlpha(clean_words[li_t]) && !IsAllUpperNameLetters(clean_words[li_t])) ++lc_words;
            }
        }
        float is_prose = (single_blk_words >= 6 && lc_words >= 2) ? 1.0f : 0.0f;
        float prose_density = (single_blk_words >= 4)
            ? std::min(1.0f, static_cast<float>(lc_words) / static_cast<float>(std::max(1, single_blk_words)))
            : 0.0f;

        float nbr_coh = 0.0f;
        auto it_rk = lid_rank.find(tokens[head].line_id);
        if (it_rk != lid_rank.end()) {
            int rk = it_rk->second;
            int checked = 0, per_hits = 0;
            for (int dr = -3; dr <= 3; ++dr) {
                if (dr == 0) continue;
                int nr = rk + dr;
                if (nr < 0 || nr >= static_cast<int>(ordered_lids.size())) continue;
                const auto& ntoks = lines[ordered_lids[static_cast<size_t>(nr)]];
                bool line_aligned = false, line_per = false;
                for (int nt : ntoks) {
                    if (std::abs(tokens[nt].x - tokens[head].x) <= 36) {
                        line_aligned = true;
                        float npr = (ner_ok && !ner_skip[nt]) ? ner[nt].per : 0.0f;
                        if (npr >= 0.48f) line_per = true;
                    }
                }
                if (line_aligned) { ++checked; if (line_per) ++per_hits; }
            }
            if (checked > 0) nbr_coh = std::min(1.0f, static_cast<float>(per_hits) / static_cast<float>(checked));
        }

        float ocr_noise = std::max(0.0f, std::min(1.0f, (1.0f - conf_sum * inv) * 1.5f + (any_ocr_noise ? 0.35f : 0.0f)));
        float fp_pen = ComputeS1UiCodeFpPenalty(alpha_sp, tokens, clean_words, low_words, ltoks);
        bool has_comma_inv = (alpha_sp.size() >= 2 && !tokens[alpha_sp[0]].text.empty() && tokens[alpha_sp[0]].text.back() == ',');
        bool tight_pair = false;
        if (alpha_sp.size() >= 2) {
            int gap = tokens[alpha_sp[1]].x - tokens[alpha_sp[0]].x2();
            int ref_h = std::max(8, std::max(tokens[alpha_sp[0]].h, tokens[alpha_sp[1]].h));
            tight_pair = (gap >= 0 && gap <= static_cast<int>(std::round(ref_h * 1.85f)) && all_tit);
        }
        float multi_struct = (has_comma_inv || after_honorific) ? 1.0f : (tight_pair ? 0.65f : 0.0f);

        float phi[Impl::kS1Dim] = {
            p_sum * inv,
            o_sum * inv,
            l_sum * inv,
            m_sum * inv,
            all_tit ? 1.0f : 0.0f,
            any_up ? 1.0f : 0.0f,
            any_hyph ? 1.0f : 0.0f,
            (alpha_sp.size() >= 2) ? 1.0f : 0.0f,
            col_al ? 1.0f : 0.0f,
            peer_p,
            after_sort ? 1.0f : 0.0f,
            row_partner ? 1.0f : 0.0f,
            is_prose,
            (col_al ? 1.0f : 0.0f) * peer_p,
            (after_sort && all_tit) ? 1.0f : 0.0f,
            0.5f,
            static_cast<float>(col_hint_val),
            colon_prox,
            ocr_noise,
            nbr_coh,
            fp_pen,
            doc_ctx_score,
            multi_struct,
            prose_density
        };
        float z0 = ComputeS1PriorLogit24(phi);
        float zd = 0.0f;
        for (int j = 0; j < Impl::kS1Dim; ++j) zd += impl_->s1_delta_w[j] * phi[j];
        float p_hat = 1.0f / (1.0f + std::exp(-(z0 + zd)));
        float err = p_hat - std::max(0.0f, std::min(1.0f, y_target));
        float sw = std::max(0.25f, std::min(2.0f, sample_weight));
        // Bounded adaptive step rate: responsive forever (never freezes after 100+ sessions)
        float eta = 0.08f + (0.24f - 0.08f) / (1.0f + 0.05f * static_cast<float>(std::max(0, impl_->s1_commit_count)));
        constexpr float kLambda = 0.02f;
        const float max_step = is_teacher ? 0.18f : 0.14f;
        for (int j = 0; j < Impl::kS1Dim; ++j) {
            float reg = kLambda * (impl_->s1_delta_w[j] - impl_->s1_prior_w[j]);
            float g = std::max(-1.0f, std::min(1.0f, sw * err * phi[j] + reg));
            if (std::abs(g) < 1e-5f) continue;
            // Bounded EMA-RMSProp (Decay-AdaGrad): prevents both gradient explosion and long-term freezing
            impl_->s1_grad_sq[j] = std::max(
                kS1GradSqFloorConst,
                std::min(kS1GradSqCeilConst, kS1RmsDecayConst * impl_->s1_grad_sq[j] + (1.0f - kS1RmsDecayConst) * (g * g))
            );
            float raw_step = (eta / std::sqrt(impl_->s1_grad_sq[j] + 1e-4f)) * g;
            float step = std::max(-max_step, std::min(max_step, raw_step));
            float nw = Impl::ClampS1Weight(j, impl_->s1_delta_w[j] - step);
            if (std::abs(nw - impl_->s1_delta_w[j]) > 1e-5f) {
                impl_->s1_delta_w[j] = nw;
                changed = true;
            }
        }
        Impl::EnforceS1NormCeiling(impl_->s1_delta_w);
    };

    auto was_initially_redacted = [&](const PS_Region& r) {
        int cx = r.x + r.w / 2, cy = r.y + r.h / 2;
        for (const auto& ir : initial_regions) {
            if (ir.action == "REDACT" && cx >= ir.x - 4 && cx <= ir.x + ir.w + 4 && cy >= ir.y - 4 && cy <= ir.y + ir.h + 4) {
                return true;
            }
        }
        return false;
    };

    auto is_redacted_in_final = [&](const PS_Region& ir) {
        int cx = ir.x + ir.w / 2, cy = ir.y + ir.h / 2;
        int ir_area = std::max(1, ir.w * ir.h);
        for (const auto& fr : final_regions) {
            if (fr.action != "REDACT") continue;
            if (cx >= fr.x - 4 && cx <= fr.x + fr.w + 4 && cy >= fr.y - 4 && cy <= fr.y + fr.h + 4) {
                return true;
            }
            int ox1 = std::max(ir.x, fr.x), oy1 = std::max(ir.y, fr.y);
            int ox2 = std::min(ir.x + ir.w, fr.x + fr.w), oy2 = std::min(ir.y + ir.h, fr.y + fr.h);
            if (ox2 > ox1 && oy2 > oy1) {
                int inter = (ox2 - ox1) * (oy2 - oy1);
                if (inter * 2 >= std::min(ir_area, std::max(1, fr.w * fr.h))) return true;
            }
        }
        return false;
    };

    bool any_user_diff = false;
    auto dismiss_contact_span = [&](const PS_Region& reg, const std::vector<int>& cov) {
        if (reg.data_type != "PHONE_NUMBER" && reg.data_type != "EMAIL") return;
        const std::vector<int>& ids = !reg.token_ids.empty() ? reg.token_ids : cov;
        std::unordered_set<int> lines_seen;
        std::vector<std::string> raws;
        raws.reserve(ids.size());
        for (int ti : ids) {
            if (ti < 0 || ti >= static_cast<int>(n)) continue;
            lines_seen.insert(tokens[ti].line_id);
            raws.push_back(tokens[ti].text);
        }
        if (raws.empty() || lines_seen.size() > 2) return;
        std::string ckey = (reg.data_type == "PHONE_NUMBER") ? CanonicalPhoneHashInput(raws) : CanonicalEmailHashInput(raws);
        if (ckey.empty()) return;
        any_user_diff = true;
        std::string h = impl_->NameHash(ckey);
        if (h.empty()) return;
        int cnt = ++impl_->safe_dismiss_counts[h];
        changed = true;
        if (cnt >= 2 && impl_->learned_safe_hashes.insert(h).second) changed = true;
    };

    std::unordered_set<int> final_redacted_toks;
    for (const auto& fr : final_regions) {
        if (fr.action != "REDACT") continue;
        for (int tid : collect_covered(fr)) {
            final_redacted_toks.insert(tid);
        }
    }

    auto erase_learned_name_variants = [&](int ti) {
        std::vector<std::string> ks = { low_words[ti] };
        for (const auto& fk : FoldedNameLookupKeys(clean_words[ti], low_words[ti])) ks.push_back(fk);
        std::string ok = OcrConfusionAlphaKey(tokens[ti].text);
        if (!ok.empty()) ks.push_back(ok);
        for (const auto& k : ks) {
            if (k.empty()) continue;
            std::string hv = impl_->NameHash(k);
            if (!hv.empty() && impl_->learned_name_hashes.erase(hv) > 0) changed = true;
        }
    };

    // 1. Dismissals (M_init REDACT/REVIEW -> M_final SAFE or deleted via right-click)
    if (!initial_regions.empty()) {
        for (const auto& ir : initial_regions) {
            if (ir.action != "REDACT" && ir.action != "REVIEW") continue;
            if (is_redacted_in_final(ir)) continue;
            // For REVIEW regions left untouched as REVIEW, do not treat as dismissal unless user explicitly marked SAFE or deleted
            bool untouched_review = false;
            if (ir.action == "REVIEW") {
                int cx = ir.x + ir.w / 2, cy = ir.y + ir.h / 2;
                for (const auto& fr : final_regions) {
                    if (fr.action == "REVIEW" && !fr.user_overridden &&
                        cx >= fr.x - 4 && cx <= fr.x + fr.w + 4 && cy >= fr.y - 4 && cy <= fr.y + fr.h + 4) {
                        untouched_review = true;
                        break;
                    }
                }
            }
            if (untouched_review) continue;

            auto covered = collect_covered(ir);
            std::vector<int> alpha_toks;
            std::unordered_set<int> d_lines;
            for (int ti : covered) {
                if (ti < 0 || ti >= static_cast<int>(n) || final_redacted_toks.count(ti)) continue;
                d_lines.insert(tokens[ti].line_id);
                if (CountUtf8Letters(clean_words[ti]) >= 2 && !UIStopwords().count(low_words[ti])) {
                    alpha_toks.push_back(ti);
                }
            }
            if (!alpha_toks.empty() && alpha_toks.size() <= 6 && d_lines.size() <= 2) {
                any_user_diff = true;
                bool lfm_cleared = false;
                {
                    int cx = ir.x + ir.w / 2, cy = ir.y + ir.h / 2;
                    for (const auto& fr : final_regions) {
                        if (fr.action == "SAFE" &&
                            (fr.reason.find("LFM3") != std::string::npos || fr.reason.find("LFM") != std::string::npos ||
                             fr.reason.find("Tiefenscan") != std::string::npos) &&
                            cx >= fr.x - 4 && cx <= fr.x + fr.w + 4 && cy >= fr.y - 4 && cy <= fr.y + fr.h + 4) {
                            lfm_cleared = true;
                            break;
                        }
                    }
                }
                if (lfm_cleared) {
                    update_s1_online(alpha_toks, 0.02f, 1.15f, true);
                    ++impl_->lfm_teacher_distillations;
                    ++impl_->lfm_hard_negative_distillations;
                    changed = true;
                } else {
                    update_s1_online(alpha_toks, 0.0f, 1.15f, false);
                }
                bool any_hysteresis_reached = false;
                for (int ti : alpha_toks) {
                    erase_learned_name_variants(ti);
                    std::string h = impl_->NameHash(low_words[ti]);
                    int cnt = ++impl_->safe_dismiss_counts[h];
                    changed = true;
                    // Hysteresis: only permanently whitelist as SAFE (or shift global sensitivity) on >= 2 dismissals
                    if (cnt >= 2) {
                        any_hysteresis_reached = true;
                        if (impl_->learned_safe_hashes.insert(h).second) changed = true;
                    }
                }
                if (ir.data_type == "FULL_NAME" && any_hysteresis_reached && impl_->ner_sensitivity_bias > -0.04f) {
                    impl_->ner_sensitivity_bias = std::max(-0.04f, impl_->ner_sensitivity_bias - 0.02f);
                    changed = true;
                }
            }
            dismiss_contact_span(ir, covered);
        }
        // Also learn negative feedback when LFM-3 (Second Brain) added a region not in M_init and the user overruled it to SAFE,
        // OR when LFM-3 explicitly rejected an unflagged candidate as SAFE (hard-negative teacher distillation).
        for (const auto& fr : final_regions) {
            bool is_lfm_reason = (fr.reason.find("LFM3") != std::string::npos || fr.reason.find("LFM") != std::string::npos ||
                                  fr.reason.find("Tiefenscan") != std::string::npos);
            if (fr.action != "SAFE" || fr.data_type == "MANUAL_REDACTION") continue;
            if (!fr.user_overridden && !is_lfm_reason) continue;
            bool was_in_init = false;
            int cx = fr.x + fr.w / 2, cy = fr.y + fr.h / 2;
            for (const auto& ir : initial_regions) {
                if ((ir.action == "REDACT" || ir.action == "REVIEW") &&
                    cx >= ir.x - 4 && cx <= ir.x + ir.w + 4 && cy >= ir.y - 4 && cy <= ir.y + ir.h + 4) {
                    was_in_init = true;
                    break;
                }
            }
            if (was_in_init) continue;
            auto covered = collect_covered(fr);
            std::vector<int> alpha_toks;
            std::unordered_set<int> d_lines;
            for (int ti : covered) {
                if (ti < 0 || ti >= static_cast<int>(n) || final_redacted_toks.count(ti)) continue;
                d_lines.insert(tokens[ti].line_id);
                if (CountUtf8Letters(clean_words[ti]) >= 2 && !UIStopwords().count(low_words[ti])) {
                    alpha_toks.push_back(ti);
                }
            }
            if (!alpha_toks.empty() && alpha_toks.size() <= 6 && d_lines.size() <= 2) {
                any_user_diff = true;
                if (is_lfm_reason && fr.user_overridden) {
                    // User overruled an LFM-3 false positive -> strong hard-negative correction
                    update_s1_online(alpha_toks, 0.0f, 1.35f, true);
                    ++impl_->lfm_hard_negative_distillations;
                    changed = true;
                } else if (is_lfm_reason) {
                    // LFM-3 teacher explicitly cleared candidate as SAFE -> hard-negative teacher distillation
                    update_s1_online(alpha_toks, 0.02f, 1.15f, true);
                    ++impl_->lfm_teacher_distillations;
                    ++impl_->lfm_hard_negative_distillations;
                    changed = true;
                } else {
                    update_s1_online(alpha_toks, 0.0f, 1.15f, false);
                }
                if (fr.user_overridden) {
                    for (int ti : alpha_toks) {
                        erase_learned_name_variants(ti);
                        std::string h = impl_->NameHash(low_words[ti]);
                        int cnt = ++impl_->safe_dismiss_counts[h];
                        changed = true;
                        if (cnt >= 2 && impl_->learned_safe_hashes.insert(h).second) {
                            changed = true;
                        }
                    }
                }
            }
            if (fr.user_overridden) {
                dismiss_contact_span(fr, covered);
            }
        }
    } else {
        // Legacy fallback when initial_regions was omitted
        for (const auto& r : final_regions) {
            bool is_lfm_reason = (r.reason.find("LFM3") != std::string::npos || r.reason.find("LFM") != std::string::npos ||
                                  r.reason.find("Tiefenscan") != std::string::npos);
            if (r.action == "SAFE" && (r.user_overridden || is_lfm_reason) && r.data_type != "MANUAL_REDACTION") {
                auto covered = collect_covered(r);
                std::vector<int> alpha_toks;
                for (int ti : covered) {
                    if (ti < 0 || ti >= static_cast<int>(n) || final_redacted_toks.count(ti)) continue;
                    if (CountUtf8Letters(clean_words[ti]) < 2 || UIStopwords().count(low_words[ti])) continue;
                    alpha_toks.push_back(ti);
                    if (r.user_overridden) {
                        erase_learned_name_variants(ti);
                        std::string h = impl_->NameHash(low_words[ti]);
                        if (impl_->learned_safe_hashes.insert(h).second) changed = true;
                    }
                }
                if (!alpha_toks.empty() && alpha_toks.size() <= 6) {
                    any_user_diff = true;
                    if (is_lfm_reason) {
                        update_s1_online(alpha_toks, r.user_overridden ? 0.0f : 0.02f, r.user_overridden ? 1.35f : 1.15f, true);
                        ++impl_->lfm_teacher_distillations;
                        ++impl_->lfm_hard_negative_distillations;
                        changed = true;
                    } else {
                        update_s1_online(alpha_toks, 0.0f, 1.15f, false);
                    }
                }
                if (r.user_overridden) {
                    dismiss_contact_span(r, covered);
                }
            }
        }
    }

    // 2. Positive User Additions / Promotions & LFM-3 Teacher-Student Distillation in M_final
    //    (Multi-row drags automatically decompose line-by-line into individual entity rows while still skipping prose sentences!)
    for (const auto& r : final_regions) {
        if (r.action != "REDACT") continue;
        bool is_lfm_teacher = (r.reason.find("LFM3") != std::string::npos || r.reason.find("LFM") != std::string::npos);
        bool is_new_pos = initial_regions.empty()
            ? (r.data_type == "MANUAL_REDACTION" || r.user_overridden || r.data_type == "AMBIGUOUS_NAME" || is_lfm_teacher)
            : (!was_initially_redacted(r) || r.user_overridden || r.data_type == "MANUAL_REDACTION" || is_lfm_teacher);
        if (!is_new_pos) continue;

        auto covered = collect_covered(r);
        std::map<int, std::vector<int>> by_cov_line;
        for (int ti : covered) {
            if (ti < 0 || ti >= static_cast<int>(n)) continue;
            by_cov_line[tokens[ti].line_id].push_back(ti);
        }
        for (auto& kv : by_cov_line) {
            std::sort(kv.second.begin(), kv.second.end(), [&](int a, int b) { return tokens[a].x < tokens[b].x; });
        }

        if (by_cov_line.size() > 120 || covered.size() > 450) continue;
        bool is_multi_line_bulk = (covered.size() > 6 || by_cov_line.size() > 2);
        bool is_manual_or_lfm = (r.data_type == "MANUAL_REDACTION" || is_lfm_teacher);
        if (is_multi_line_bulk && !is_manual_or_lfm && !r.user_overridden) continue;

        any_user_diff = true;
        if (is_lfm_teacher) {
            ++impl_->lfm_teacher_distillations;
            changed = true;
        }
        if (r.data_type == "AMBIGUOUS_NAME") {
            if ((r.reason.find("initial") != std::string::npos || r.reason.find("Initial") != std::string::npos) && !impl_->auto_promote_ambiguous_initials) {
                impl_->auto_promote_ambiguous_initials = true; changed = true;
            }
            if ((r.reason.find("Honorific") != std::string::npos || r.reason.find("Anrede") != std::string::npos) && !impl_->auto_promote_honorific_single) {
                impl_->auto_promote_honorific_single = true; changed = true;
            }
            if ((r.reason.find("truncated") != std::string::npos || r.reason.find("abgek") != std::string::npos) && !impl_->auto_promote_truncated) {
                impl_->auto_promote_truncated = true; changed = true;
            }
            if ((r.reason.find("gap") != std::string::npos || r.reason.find("abstand") != std::string::npos) && !impl_->auto_promote_wide_gap) {
                impl_->auto_promote_wide_gap = true; changed = true;
            }
            ++impl_->review_to_redact_promotions;
            changed = true;
        }

        int total_new_name_tokens = 0;
        auto process_slice = [&](const std::vector<int>& slice_cov, bool from_bulk) {
            if (slice_cov.empty()) return;
            if (from_bulk) {
                if (slice_cov.size() > 6) return;
                int prose_lc = 0;
                for (int ti : slice_cov) {
                    const std::string& cw = clean_words[ti];
                    if (!IsSortOrCodeToken(cw) && CountUtf8Letters(cw) >= 2 &&
                        !StartsWithUpperAlpha(cw) && !IsAllUpperNameLetters(cw)) {
                        ++prose_lc;
                    }
                }
                if (slice_cov.size() >= 5 && prose_lc >= 3) return;
            }

            std::vector<int> alpha_toks;
            std::unordered_map<int, std::string> eff_clean, eff_low;
            for (int ti : slice_cov) {
                const std::string& cw = clean_words[ti];
                const std::string& lw = low_words[ti];
                if (!IsSortOrCodeToken(cw) && CountUtf8Letters(cw) >= 2 &&
                    !UIStopwords().count(lw) && !Honorifics().count(lw) && !GreetingOrRole().count(lw) &&
                    !IsPlaceholderText(lw) && !IsLegalFormToken(tokens[ti].text, lw)) {
                    eff_clean[ti] = cw;
                    eff_low[ti] = lw;
                    alpha_toks.push_back(ti);
                } else {
                    std::string an = CleanLfmAlphaToken(tokens[ti].text);
                    std::string alw = an.empty() ? "" : ToLower(an);
                    if (!an.empty() && !IsSortOrCodeToken(an) && CountUtf8Letters(an) >= 2 &&
                        !UIStopwords().count(alw) && !Honorifics().count(alw) && !GreetingOrRole().count(alw) &&
                        !IsPlaceholderText(alw) && !IsLegalFormToken(an, alw)) {
                        eff_clean[ti] = an;
                        eff_low[ti] = alw;
                        alpha_toks.push_back(ti);
                    }
                }
            }

            if (!alpha_toks.empty()) {
                if (is_lfm_teacher) {
                    float y_teacher = std::max(0.75f, std::min(0.98f, (r.confidence > 0.0f) ? r.confidence : 0.90f));
                    update_s1_online(alpha_toks, y_teacher, 1.25f, true);
                } else {
                    update_s1_online(alpha_toks, 1.0f, 1.0f, false);
                }
            }

            if (is_manual_or_lfm || r.user_overridden) {
                const std::vector<int>& c_ids = !r.token_ids.empty() ? r.token_ids : slice_cov;
                std::vector<std::string> contact_raws;
                contact_raws.reserve(c_ids.size());
                for (int ti : c_ids) {
                    if (ti >= 0 && ti < static_cast<int>(n)) contact_raws.push_back(tokens[ti].text);
                }
                std::string ckey = CanonicalPhoneHashInput(contact_raws);
                if (ckey.empty()) ckey = CanonicalEmailHashInput(contact_raws);
                if (!ckey.empty()) {
                    std::string ch = impl_->NameHash(ckey);
                    if (!ch.empty()) {
                        if (impl_->safe_dismiss_counts.erase(ch) > 0) changed = true;
                        if (impl_->learned_safe_hashes.erase(ch) > 0) changed = true;
                    }
                }
            }

            // Shape rule over the whole marked number ('711 123456', '0711 / 12 34 56', '4711 0815 22'): one rule for
            // the run instead of one regex per token. Dates, times and amounts never classify as digit groups.
            std::unordered_set<int> shape_toks; // tokens that belong to a multi-group number run: no per-token regex
            const bool policy_phone_exception = (r.data_type == "PHONE_NUMBER" && !r.policy_prev_action.empty());
            if ((is_manual_or_lfm || r.user_overridden) && !policy_phone_exception && slice_cov.size() <= 14) {
                std::map<int, std::vector<int>> by_line;
                for (int ti : slice_cov) by_line[tokens[ti].line_id].push_back(ti);
                for (auto& bl : by_line) {
                    auto& lt = bl.second;
                    std::sort(lt.begin(), lt.end(), [&](int a, int b) { return tokens[a].x < tokens[b].x; });
                    std::vector<std::string> norms;
                    std::vector<int> kinds, run_ids;
                    int prev = -1;
                    auto flush_run = [&]() {
                        while (!kinds.empty() && kinds.back() == PK_SEP) { kinds.pop_back(); norms.pop_back(); }
                        size_t lead = 0;
                        while (lead < kinds.size() && kinds[lead] == PK_SEP) ++lead;
                        if (lead > 0) norms.erase(norms.begin(), norms.begin() + lead);
                        int ng = 0, nd = 0;
                        std::string shape = norms.empty() ? "" : NumberShapeOfRun(norms, &ng, &nd);
                        if (!shape.empty() && ng >= 2 && nd >= 5 && nd <= 20) {
                            for (int id : run_ids) shape_toks.insert(id);
                            if (shape.size() <= kMaxCustomRegexLength &&
                                std::find(impl_->custom_structural_regexes.begin(), impl_->custom_structural_regexes.end(), shape) == impl_->custom_structural_regexes.end()) {
                                if (impl_->custom_structural_regexes.size() >= kMaxCustomStructuralRegexes) {
                                    impl_->custom_structural_regexes.erase(impl_->custom_structural_regexes.begin());
                                }
                                impl_->custom_structural_regexes.push_back(shape);
                                ++out_new_regex_count;
                                changed = true;
                            }
                        }
                        norms.clear(); kinds.clear(); run_ids.clear(); prev = -1;
                    };
                    for (int ti : lt) {
                        std::string nm; int dg = 0;
                        int kind = PhoneishToken(tokens[ti].text, nm, dg);
                        if (kind == PK_OTHER) { flush_run(); continue; }
                        if (prev >= 0) {
                            int max_adj = std::max(30, static_cast<int>(std::round(tokens[prev].h * 2.4f)));
                            if (tokens[ti].block_id != tokens[prev].block_id || tokens[ti].x - tokens[prev].x2() > max_adj) flush_run();
                        }
                        norms.push_back(nm); kinds.push_back(kind); run_ids.push_back(ti); prev = ti;
                    }
                    flush_run();
                }
            }

            for (int ti : slice_cov) {
                if ((is_manual_or_lfm || r.user_overridden) && !policy_phone_exception && slice_cov.size() <= 5 && !shape_toks.count(ti)) {
                    std::string rx = SynthesizeAnonymizedCodeRegex(tokens[ti].text);
                    if (!rx.empty() && rx.size() <= kMaxCustomRegexLength &&
                        std::find(impl_->custom_structural_regexes.begin(), impl_->custom_structural_regexes.end(), rx) == impl_->custom_structural_regexes.end()) {
                        if (impl_->custom_structural_regexes.size() >= kMaxCustomStructuralRegexes) {
                            impl_->custom_structural_regexes.erase(impl_->custom_structural_regexes.begin());
                        }
                        impl_->custom_structural_regexes.push_back(rx);
                        ++out_new_regex_count;
                        changed = true;
                    }
                    int len = CountUtf8Letters(clean_words[ti]);
                    if (len == 2 && impl_->min_name_letters > 2) {
                        impl_->min_name_letters = 2;
                        changed = true;
                    }
                }
            }

            std::vector<int> learned_alpha_toks;
            std::unordered_map<int, std::vector<std::string>> learned_tok_keys;
            for (int ti : alpha_toks) {
                const std::string& cw = eff_clean[ti];
                const std::string& lwk = eff_low[ti];
                if (CountUtf8Letters(cw) >= 2 &&
                    (StartsWithUpperAlpha(cw) || IsAllUpperNameLetters(cw) || !r.token_ids.empty() || is_manual_or_lfm || r.user_overridden)) {
                    std::vector<std::string> tkeys = { lwk };
                    for (const auto& fk : FoldedNameLookupKeys(cw, lwk)) tkeys.push_back(fk);
                    std::string ok = OcrConfusionAlphaKey(tokens[ti].text);
                    if (!ok.empty() && std::find(tkeys.begin(), tkeys.end(), ok) == tkeys.end()) tkeys.push_back(ok);
                    for (const auto& tk_key : tkeys) {
                        std::string h = impl_->NameHash(tk_key);
                        if (h.empty()) continue;
                        if (impl_->safe_dismiss_counts.erase(h) > 0) changed = true;
                        if (impl_->learned_safe_hashes.erase(h) > 0) changed = true;
                        if (impl_->learned_name_hashes.insert(h).second) { changed = true; ++total_new_name_tokens; }
                    }
                    learned_tok_keys[ti] = std::move(tkeys);
                    learned_alpha_toks.push_back(ti);
                }
            }
            if (learned_alpha_toks.size() >= 2 && learned_alpha_toks.size() <= 4) {
                for (size_t p = 0; p < learned_alpha_toks.size(); ++p) {
                    for (size_t q = p + 1; q < learned_alpha_toks.size(); ++q) {
                        const auto& ksp = learned_tok_keys[learned_alpha_toks[p]];
                        const auto& ksq = learned_tok_keys[learned_alpha_toks[q]];
                        for (const auto& lp : ksp) {
                            for (const auto& lq : ksq) {
                                if (lp.empty() || lq.empty()) continue;
                                std::string hp1 = impl_->NameHash(lp + "_" + lq);
                                std::string hp2 = impl_->NameHash(lq + "_" + lp);
                                if (impl_->learned_name_hashes.insert(hp1).second) changed = true;
                                if (impl_->learned_name_hashes.insert(hp2).second) changed = true;
                            }
                        }
                    }
                }
            }
            if ((is_manual_or_lfm || r.user_overridden) && slice_cov.size() >= 2 && slice_cov.size() <= 3 && alpha_toks.size() >= 2) {
                for (size_t k = 0; k + 1 < alpha_toks.size(); ++k) {
                    int ta = alpha_toks[k], tb = alpha_toks[k + 1];
                    int g = std::abs(tokens[tb].x - tokens[ta].x2());
                    int href = std::max(10, std::max(tokens[ta].h, tokens[tb].h));
                    float ratio = static_cast<float>(g) / static_cast<float>(href);
                    if (ratio > impl_->adj_gap_multiplier && ratio <= 3.8f) {
                        impl_->adj_gap_multiplier = std::min(3.8f, ratio + 0.15f);
                        changed = true;
                    }
                }
            }
        };

        if (by_cov_line.size() <= 1 && !is_multi_line_bulk) {
            process_slice(covered, false);
        } else {
            for (const auto& kv : by_cov_line) {
                process_slice(kv.second, is_multi_line_bulk);
            }
        }
        bool is_name_pos_edit = (r.data_type == "FULL_NAME" || r.data_type == "AMBIGUOUS_NAME" ||
                                 r.data_type == "MANUAL_REDACTION" || r.data_type == "LEARNED_MANUAL_BOX");
        if ((is_manual_or_lfm || (r.user_overridden && is_name_pos_edit)) &&
            (total_new_name_tokens >= 1 || r.user_overridden) &&
            impl_->ner_sensitivity_bias < 0.25f) {
            impl_->ner_sensitivity_bias = std::min(0.25f, impl_->ner_sensitivity_bias + 0.04f);
            changed = true;
        }
    }

    if (any_user_diff || changed) {
        ++impl_->s1_commit_count;
        // The judgement moved, whether or not the profile takes it: the file guard reads its files again
        ++impl_->judgement_generation;
        out_rules_updated = impl_->SaveHeuristics();
        return out_rules_updated;
    }
    return true;
}

bool InferenceEngine::LearnFromUserRegionsAndSave(
    const std::vector<PS_Region>& regions,
    const std::vector<PS_Token>& tokens,
    int& out_new_regex_count,
    bool& out_rules_updated
) {
    return CommitUserLearningAndSave({}, regions, tokens, out_new_regex_count, out_rules_updated);
}

std::wstring InferenceEngine::GetHeuristicsDbPath() const {
    return Impl::HeuristicsFilePath();
}

std::string InferenceEngine::GetHeuristicsSummary() const {
    char bias_buf[96];
    if (impl_->lfm_teacher_distillations > 0) {
        snprintf(bias_buf, sizeof(bias_buf), "%+.2f (S1:%d • Seed:v%d • LFM:%d)",
                 impl_->ner_sensitivity_bias, impl_->s1_commit_count, impl_->applied_seed_version, impl_->lfm_teacher_distillations);
    } else if (impl_->applied_seed_version > 0) {
        snprintf(bias_buf, sizeof(bias_buf), "%+.2f (S1:%d • Seed:v%d)",
                 impl_->ner_sensitivity_bias, impl_->s1_commit_count, impl_->applied_seed_version);
    } else {
        snprintf(bias_buf, sizeof(bias_buf), "%+.2f (S1:%d)",
                 impl_->ner_sensitivity_bias, impl_->s1_commit_count);
    }
    return std::to_string(impl_->custom_structural_regexes.size()) + " Regex / " +
           std::to_string(impl_->learned_name_hashes.size() + impl_->learned_safe_hashes.size()) + " Hashes / Bias " +
           std::string(bias_buf);
}

PS_HeuristicsStats InferenceEngine::GetHeuristicsStats() const {
    PS_HeuristicsStats st{};
    if (!impl_) return st;
    st.s1_dim = Impl::kS1Dim;
    st.s1_commit_count = impl_->s1_commit_count;
    st.applied_seed_version = impl_->applied_seed_version;
    st.seed_knowledge_active = impl_->seed_knowledge_active;
    st.lfm_teacher_distillations = impl_->lfm_teacher_distillations;
    st.lfm_hard_negative_distillations = impl_->lfm_hard_negative_distillations;
    st.review_to_redact_promotions = impl_->review_to_redact_promotions;
    st.learned_name_hash_count = static_cast<int>(impl_->learned_name_hashes.size() + impl_->legacy_name_hashes.size());
    st.learned_safe_hash_count = static_cast<int>(impl_->learned_safe_hashes.size() + impl_->legacy_safe_hashes.size());
    int pend = 0;
    for (const auto& kv : impl_->safe_dismiss_counts) {
        if (kv.second == 1 && !impl_->learned_safe_hashes.count(kv.first)) ++pend;
    }
    st.pending_hysteresis_count = pend;
    st.custom_regex_count = static_cast<int>(impl_->custom_structural_regexes.size());
    st.ner_sensitivity_bias = impl_->ner_sensitivity_bias;
    st.adj_gap_multiplier = impl_->adj_gap_multiplier;
    st.min_name_letters = impl_->min_name_letters;
    st.auto_promote_ambiguous_initials = impl_->auto_promote_ambiguous_initials;
    st.auto_promote_honorific_single = impl_->auto_promote_honorific_single;
    st.auto_promote_truncated = impl_->auto_promote_truncated;
    st.auto_promote_wide_gap = impl_->auto_promote_wide_gap;
    float l2 = 0.0f, mx = 0.0f;
    for (int i = 0; i < Impl::kS1Dim; ++i) {
        float w = impl_->s1_delta_w[i];
        l2 += w * w;
        mx = std::max(mx, std::abs(w));
    }
    st.s1_weight_l2_norm = std::sqrt(l2);
    st.s1_weight_max_abs = mx;
    st.s1_ner_weight = impl_->s1_delta_w[0];
    st.s1_contrast_weight = impl_->s1_delta_w[3];
    st.s1_col_peer_weight = impl_->s1_delta_w[8] + impl_->s1_delta_w[13];
    st.s1_prose_guard_weight = impl_->s1_delta_w[12];
    st.s1_table_header_weight = impl_->s1_delta_w[16];
    st.s1_colon_label_weight = impl_->s1_delta_w[17];
    st.s1_fp_penalty_weight = impl_->s1_delta_w[20];
    for (size_t i = 0; i < impl_->custom_structural_regexes.size() && i < 4; ++i) {
        st.sample_regexes.push_back(impl_->custom_structural_regexes[i]);
    }
    return st;
}

uint64_t InferenceEngine::JudgementGeneration() const { return impl_ ? impl_->judgement_generation.load() : 0; }

bool InferenceEngine::ResetHeuristics() {
    if (!impl_) return false;
    std::lock_guard<std::mutex> state_lock(impl_->state_mu);
    std::lock_guard<std::mutex> heur_lock(impl_->heur_mu);
    impl_->auto_promote_ambiguous_initials = false;
    impl_->auto_promote_honorific_single = false;
    impl_->auto_promote_truncated = false;
    impl_->auto_promote_wide_gap = false;
    impl_->min_name_letters = 3;
    impl_->adj_gap_multiplier = 2.1f;
    impl_->ner_sensitivity_bias = 0.0f;
    impl_->review_to_redact_promotions = 0;
    impl_->lfm_teacher_distillations = 0;
    impl_->lfm_hard_negative_distillations = 0;
    impl_->s1_commit_count = 0;
    impl_->applied_seed_version = 0;
    impl_->seed_knowledge_active = false;
    for (int i = 0; i < Impl::kS1Dim; ++i) {
        impl_->s1_delta_w[i] = 0.0f;
        impl_->s1_prior_w[i] = 0.0f;
        impl_->s1_grad_sq[i] = 0.15f;
    }
    impl_->custom_structural_regexes.clear();
    impl_->learned_name_hashes.clear(); impl_->legacy_name_hashes.clear(); impl_->legacy_safe_hashes.clear();
    impl_->learned_safe_hashes.clear();
    impl_->safe_dismiss_counts.clear();
    // Restore clean factory seed baseline (Layer B only; zero user hashes/regexes)
    wchar_t disable_seed[8] = {0};
    bool seed_disabled = (GetEnvironmentVariableW(L"PRIVATESHOT_DISABLE_SEED", disable_seed, 8) > 0 && disable_seed[0] == L'1');
    if (impl_->has_embedded_seed && !seed_disabled) {
        int new_rx = 0;
        impl_->ApplyKnowledgePackMerge(impl_->embedded_seed_pack, true, new_rx);
    }
    ++impl_->judgement_generation;
    return impl_->SaveHeuristics();
}

bool InferenceEngine::ValidateKnowledgePackJson(const std::string& json_text, PS_KnowledgePackReport& out_report) {
    ParsedKnowledgePack parsed{};
    return ParseAndValidateKnowledgePackJson(json_text, parsed, out_report);
}

bool InferenceEngine::ValidateKnowledgePackFile(const std::wstring& path, PS_KnowledgePackReport& out_report) {
    out_report = PS_KnowledgePackReport{};
    if (path.empty()) {
        out_report.error = "Empty knowledge pack file path.";
        return false;
    }
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        out_report.error = "Could not open knowledge pack file for reading.";
        return false;
    }
    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    return ValidateKnowledgePackJson(content, out_report);
}

bool InferenceEngine::ExportKnowledgePack(
    const std::wstring& out_path,
    PS_KnowledgePackReport& out_report,
    float seed_confidence
) const {
    out_report = PS_KnowledgePackReport{};
    if (!impl_ || out_path.empty()) {
        out_report.error = "Invalid engine state or empty export path.";
        return false;
    }
    std::string payload;
    {
        std::lock_guard<std::mutex> state_lock(impl_->state_mu);
        std::lock_guard<std::mutex> heur_lock(impl_->heur_mu);
        payload = impl_->SerializeKnowledgePack(seed_confidence);
    }
    // Self-verify exported Layer-B JSON against the hard Zero-PII gate BEFORE writing to disk
    if (!ValidateKnowledgePackJson(payload, out_report)) {
        return false;
    }
    std::ofstream ofs(out_path, std::ios::binary | std::ios::trunc);
    if (!ofs) {
        out_report.ok = false;
        out_report.error = "Could not open output path for writing knowledge pack.";
        return false;
    }
    ofs.write(payload.data(), static_cast<std::streamsize>(payload.size()));
    ofs.flush();
    if (!ofs) {
        out_report.ok = false;
        out_report.error = "Write error while saving knowledge pack.";
        return false;
    }
    return true;
}

bool InferenceEngine::MergeKnowledgePackFile(
    const std::wstring& in_path,
    PS_KnowledgePackReport& out_report,
    bool save_after
) {
    out_report = PS_KnowledgePackReport{};
    if (!impl_ || in_path.empty()) {
        out_report.error = "Invalid engine state or empty knowledge pack path.";
        return false;
    }
    std::ifstream ifs(in_path, std::ios::binary);
    if (!ifs) {
        out_report.error = "Could not open knowledge pack file for reading.";
        return false;
    }
    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    ParsedKnowledgePack parsed{};
    if (!ParseAndValidateKnowledgePackJson(content, parsed, out_report)) {
        return false;
    }
    {
        std::lock_guard<std::mutex> state_lock(impl_->state_mu);
        std::lock_guard<std::mutex> heur_lock(impl_->heur_mu);
        // What the merge moves - every member ApplyKnowledgePackMerge writes. It goes back when the
        // profile cannot be written: an import refused at its end leaves the judgement as it was,
        // so memory and profile say one thing.
        float prior_w[Impl::kS1Dim], delta_w[Impl::kS1Dim], grad_sq[Impl::kS1Dim];
        std::copy(impl_->s1_prior_w, impl_->s1_prior_w + Impl::kS1Dim, prior_w);
        std::copy(impl_->s1_delta_w, impl_->s1_delta_w + Impl::kS1Dim, delta_w);
        std::copy(impl_->s1_grad_sq, impl_->s1_grad_sq + Impl::kS1Dim, grad_sq);
        const float ner_bias = impl_->ner_sensitivity_bias;
        const float gap_multiplier = impl_->adj_gap_multiplier;
        const int min_letters = impl_->min_name_letters;
        const bool promote_initials = impl_->auto_promote_ambiguous_initials;
        const bool promote_honorific = impl_->auto_promote_honorific_single;
        const bool promote_truncated = impl_->auto_promote_truncated;
        const bool promote_wide_gap = impl_->auto_promote_wide_gap;
        const int seed_version = impl_->applied_seed_version;
        const bool seed_active = impl_->seed_knowledge_active;
        const int dim_loaded = impl_->loaded_s1_dim;
        const std::vector<std::string> regexes = impl_->custom_structural_regexes;
        int new_rx = 0;
        impl_->ApplyKnowledgePackMerge(parsed, false, new_rx);
        if (save_after && !impl_->SaveHeuristics()) {
            std::copy(prior_w, prior_w + Impl::kS1Dim, impl_->s1_prior_w);
            std::copy(delta_w, delta_w + Impl::kS1Dim, impl_->s1_delta_w);
            std::copy(grad_sq, grad_sq + Impl::kS1Dim, impl_->s1_grad_sq);
            impl_->ner_sensitivity_bias = ner_bias;
            impl_->adj_gap_multiplier = gap_multiplier;
            impl_->min_name_letters = min_letters;
            impl_->auto_promote_ambiguous_initials = promote_initials;
            impl_->auto_promote_honorific_single = promote_honorific;
            impl_->auto_promote_truncated = promote_truncated;
            impl_->auto_promote_wide_gap = promote_wide_gap;
            impl_->applied_seed_version = seed_version;
            impl_->seed_knowledge_active = seed_active;
            impl_->loaded_s1_dim = dim_loaded;
            impl_->custom_structural_regexes = regexes;
            out_report.ok = false;
            out_report.error = "The pack was not imported: the local learning profile could not be written. Nothing changed.";
            return false;
        }
        out_report.merged_new_regex_count = new_rx;
        ++impl_->judgement_generation;
    }
    return true;
}

namespace {

std::wstring FindLocalD1ModelDir() {
    wchar_t exe_buf[MAX_PATH] = {0};
    GetModuleFileNameW(nullptr, exe_buf, MAX_PATH);
    std::wstring exe_dir(exe_buf);
    size_t sl = exe_dir.find_last_of(L"\\/");
    exe_dir = (sl != std::wstring::npos) ? exe_dir.substr(0, sl + 1) : L"";

    std::vector<std::wstring> cands;
    if (!exe_dir.empty()) {
        cands.push_back(exe_dir + L"models\\d1-2B-ONNX");
        cands.push_back(exe_dir + L"d1-2B-ONNX");
        cands.push_back(exe_dir + L"..\\models\\d1-2B-ONNX");
    }
    wchar_t local_app[MAX_PATH] = {0};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", local_app, MAX_PATH) > 0) {
        cands.push_back(std::wstring(local_app) + L"\\PrivateShot\\models\\d1-2B-ONNX");
    }
    for (const auto& c : cands) {
        std::wstring vis = c + L"\\onnx\\vision_encoder_q8.onnx";
        std::wstring dec = c + L"\\onnx\\decoder_q4.onnx";
        if (GetFileAttributesW(vis.c_str()) != INVALID_FILE_ATTRIBUTES &&
            GetFileAttributesW(dec.c_str()) != INVALID_FILE_ATTRIBUTES) {
            return c;
        }
    }
    return L"";
}

float CalibrateLfmMultiple(float raw_py) {
    static const float kKnots[14][2] = {
        {0.00166279f, 0.0f},
        {0.00828624f, 0.00248139f},
        {0.01328434f, 0.00495050f},
        {0.01787762f, 0.01500000f},
        {0.02379333f, 0.01851852f},
        {0.03199312f, 0.03398058f},
        {0.04889508f, 0.05459057f},
        {0.07631002f, 0.07407407f},
        {0.10610537f, 0.12621359f},
        {0.15167460f, 0.15865385f},
        {0.23046794f, 0.21393035f},
        {0.37486141f, 0.34170854f},
        {0.66898728f, 0.70000000f},
        {0.97699434f, 0.96907216f}
    };
    if (raw_py <= kKnots[0][0]) return kKnots[0][1];
    if (raw_py >= kKnots[13][0]) return kKnots[13][1];
    for (int i = 1; i < 14; ++i) {
        if (raw_py <= kKnots[i][0]) {
            float a = kKnots[i - 1][0], pa = kKnots[i - 1][1];
            float b = kKnots[i][0], pb = kKnots[i][1];
            if (std::abs(b - a) < 1e-9f) return pb;
            return pa + (raw_py - a) * (pb - pa) / (b - a);
        }
    }
    return raw_py;
}

float CalibrateLfmFoundBoxes(float raw_p) {
    static const float kKnots[6][2] = {
        {0.00228869f, 0.0f},
        {0.11311488f, 0.08910891f},
        {0.39857997f, 0.37864078f},
        {0.81821586f, 0.85148515f},
        {0.98010491f, 0.97029703f},
        {0.99810220f, 1.0f}
    };
    if (raw_p <= kKnots[0][0]) return kKnots[0][1];
    if (raw_p >= kKnots[5][0]) return kKnots[5][1];
    for (int i = 1; i < 6; ++i) {
        if (raw_p <= kKnots[i][0]) {
            float a = kKnots[i - 1][0], pa = kKnots[i - 1][1];
            float b = kKnots[i][0], pb = kKnots[i][1];
            if (std::abs(b - a) < 1e-9f) return pb;
            return pa + (raw_p - a) * (pb - pa) / (b - a);
        }
    }
    return raw_p;
}

} // namespace

unsigned InferenceEngine::CategoryOfType(const std::string& t) {
    if (t == "FULL_NAME" || t == "AMBIGUOUS_NAME") return PS_CAT_NAMES;
    if (t == "PHONE_NUMBER") return PS_CAT_PHONE;
    if (t == "EMAIL") return PS_CAT_EMAIL;
    if (t == "IBAN_ACCOUNT" || t == "CREDIT_CARD" || t == "SSN_TAX_ID" || t == "API_KEY_SECRET") return PS_CAT_FINANCE;
    if (t == "STREET_ADDRESS" || t == "DATE_OF_BIRTH") return PS_CAT_ADDRESS;
    if (t == "CUSTOM_PATTERN_REGEX") return PS_CAT_CUSTOM;
    if (t == "IP_ADDRESS") return PS_CAT_IP;
    return 0;
}

void InferenceEngine::SetIpProtectionEnabled(bool enabled) {
    // The layer is part of the judgement: a file read under the other setting is read again. The
    // usual caller changes the mask too, which empties the memory on its own; this covers a caller
    // that switches the layer alone.
    if (impl_->ip_protection_enabled.exchange(enabled) != enabled) {
        ++impl_->judgement_generation;
    }
    if (!enabled) {
        std::lock_guard<std::mutex> lock(impl_->ip_picture_mu);
        impl_->ip_picture.bgra.clear();
        impl_->ip_picture.bgra.shrink_to_fit();
    }
}

bool InferenceEngine::IpProtectionEnabled() const {
    return impl_->ip_protection_enabled.load();
}

int InferenceEngine::ApplyCategoryPolicy(std::vector<PS_Region>& regions, unsigned enabled_mask) {
    int changed = 0;
    for (auto& r : regions) {
        const unsigned cat = CategoryOfType(r.data_type);
        if (cat == 0) continue;
        if ((enabled_mask & cat) == 0) {
            // Layer off: keep the finding, park the engine's verdict, show it as SAFE
            if (r.policy_prev_action.empty() && !r.user_overridden && (r.action == "REDACT" || r.action == "REVIEW")) {
                r.policy_prev_action = r.action;
                r.action = "SAFE";
                ++changed;
            }
        } else if (!r.policy_prev_action.empty()) {
            // Layer back on: restore the verdict unless the user decided for this region meanwhile
            if (r.action == "SAFE" && !r.user_overridden) r.action = r.policy_prev_action;
            r.policy_prev_action.clear();
            ++changed;
        }
    }
    return changed;
}

bool InferenceEngine::HasLocalD1ModelFiles() {
    return !FindLocalD1ModelDir().empty();
}

// Open multi-group numbers the fast scan could not settle. Stricter than the deep scan's candidate rule
// (two or more groups and at least 7 digits): a lone '250 000' is neither shown as a doubt nor worth a model call.
std::vector<PS_Region> InferenceEngine::BuildOpenNumberReviewRegions(const std::vector<PS_Token>& tokens, const std::vector<PS_Region>& regions) const {
    std::vector<PS_Region> out;
    for (const auto& run : CollectOpenNumberRuns(tokens, regions)) {
        std::vector<std::string> norms;
        PS_Region r{};
        int x1 = INT_MAX, y1 = INT_MAX, x2 = 0, y2 = 0;
        bool already = false;
        for (int ti : run) {
            const auto& tk = tokens[ti];
            std::string nm; int dg = 0;
            PhoneishToken(tk.text, nm, dg);
            norms.push_back(nm);
            x1 = std::min(x1, tk.x); y1 = std::min(y1, tk.y);
            x2 = std::max(x2, tk.x2()); y2 = std::max(y2, tk.y2());
            if (!r.text.empty()) r.text += " ";
            r.text += tk.text;
            int cx = tk.x + tk.w / 2, cy = tk.y + tk.h / 2;
            for (const auto& ex : regions) {
                if (cx >= ex.x - 2 && cx <= ex.x + ex.w + 2 && cy >= ex.y - 2 && cy <= ex.y + ex.h + 2) { already = true; break; }
            }
        }
        int ng = 0, nd = 0;
        NumberShapeOfRun(norms, &ng, &nd);
        if (already || ng < 2 || nd < 7) continue;
        r.id = static_cast<int>(out.size());
        r.x = x1; r.y = y1; r.w = std::max(1, x2 - x1); r.h = std::max(1, y2 - y1);
        r.data_type = "PHONE_NUMBER";
        r.action = "REVIEW";
        r.confidence = 0.5f;
        r.reason = "Zweifelsfall: Nummer ohne Vorwahl oder Beschriftung (Tiefenscan kl\u00E4rt)";
        r.token_ids = run;
        out.push_back(r);
    }
    return out;
}

PS_DeepScanNeed InferenceEngine::AssessDeepScanNeed(const std::vector<PS_Token>& tokens, const std::vector<PS_Region>& regions) const {
    PS_DeepScanNeed need{};
    need.model_available = HasLocalD1ModelFiles();
    for (const auto& r : regions) {
        if (r.action == "REVIEW" && r.data_type == "PHONE_NUMBER") { ++need.open_number_runs; continue; }
        if (r.action == "REVIEW") ++need.review_regions;
    }
    need.open_number_runs += static_cast<int>(BuildOpenNumberReviewRegions(tokens, regions).size());
    return need;
}

PS_DeepScanReport InferenceEngine::RunNativeLfmDeepScan(
    const std::vector<uint8_t>& bgra,
    int w,
    int h,
    const std::vector<PS_Token>& tokens,
    const std::vector<PS_Region>& existing_regions,
    const PS_DeepScanOptions& opt
) {
    PS_DeepScanReport rep{};
    auto t0 = std::chrono::steady_clock::now();
    auto ms_since = [](std::chrono::steady_clock::time_point a) {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - a).count();
    };
    auto is_cancelled = [&]() { return opt.cancel && opt.cancel->load(); };
    std::unordered_set<std::string> safe_hashes_snap; // copy: learning may run on the UI thread meanwhile
    if (impl_) {
        std::lock_guard<std::mutex> heur_lock(impl_->heur_mu);
        safe_hashes_snap = impl_->learned_safe_hashes;
        if (!safe_hashes_snap.empty()) (void)impl_->KeyedNameHashHex("warmup");
    }
    if (!impl_ || bgra.empty() || w <= 0 || h <= 0) {
        rep.error = "Kein Bild im RAM.";
        return rep;
    }

    // 1. Build prioritized candidates (exact port of build_candidates_from_tokens_and_regions)
    struct CandItem {
        std::string id;
        int reg_idx = -1;
        int x = 0, y = 0, w = 0, h = 0;
        std::string text;
        std::string ctx;
        std::string kind;
        int prio = 0;
        int person_peers = 0;
        bool had_pref = false;
        bool has_comma = false;
        bool aligned = false;
        std::vector<int> tok_indices;
    };

    auto is_redacted = [&](int rx, int ry, int rw, int rh) {
        int cx = rx + rw / 2, cy = ry + rh / 2;
        for (const auto& r : existing_regions) {
            if (r.action == "REDACT" && cx >= r.x - 2 && cx <= r.x + r.w + 2 && cy >= r.y - 2 && cy <= r.y + r.h + 2) {
                return true;
            }
        }
        return false;
    };
    auto is_person_redacted = [&](int rx, int ry, int rw, int rh) {
        int cx = rx + rw / 2, cy = ry + rh / 2;
        for (const auto& r : existing_regions) {
            if (r.action == "REDACT" &&
                (r.data_type == "FULL_NAME" || r.data_type == "MANUAL_REDACTION" ||
                 r.data_type == "LEARNED_MANUAL_BOX" || r.user_overridden) &&
                cx >= r.x - 2 && cx <= r.x + r.w + 2 && cy >= r.y - 2 && cy <= r.y + r.h + 2) {
                return true;
            }
        }
        return false;
    };

    std::map<int, std::vector<int>> by_line;
    for (size_t i = 0; i < tokens.size(); ++i) {
        by_line[tokens[i].line_id].push_back(static_cast<int>(i));
    }
    std::map<int, std::string> line_summary;
    std::map<int, int> line_first_alpha_x;
    std::map<int, bool> line_has_person;
    std::vector<std::pair<int, int>> all_alpha_xs;

    for (auto& kv : by_line) {
        int lid = kv.first;
        auto& ltoks = kv.second;
        std::sort(ltoks.begin(), ltoks.end(), [&](int a, int b) { return tokens[a].x < tokens[b].x; });
        std::string s_txt;
        bool has_p = false;
        for (int ti : ltoks) {
            const auto& tk = tokens[ti];
            if (IsInkToken(tk)) continue;
            if (!s_txt.empty()) s_txt += " ";
            s_txt += tk.text;
            if (is_person_redacted(tk.x, tk.y, tk.w, tk.h)) has_p = true;
            std::string cl = CleanLfmAlphaToken(tk.text);
            int alphas = CountUtf8Letters(cl);
            int digits = 0;
            for (unsigned char c : cl) if (std::isdigit(c)) ++digits;
            if (alphas >= 2 && digits == 0) {
                if (!line_first_alpha_x.count(lid)) line_first_alpha_x[lid] = tk.x;
                if (StartsWithUpperAlpha(cl)) all_alpha_xs.push_back({lid, tk.x});
            }
        }
        if (s_txt.size() > 68) s_txt.resize(68);
        line_summary[lid] = s_txt;
        line_has_person[lid] = has_p;
    }

    auto peer_stats = [&](int lid, int x) -> std::pair<bool, int> {
        int fx = line_first_alpha_x.count(lid) ? line_first_alpha_x[lid] : x;
        std::unordered_set<int> tok_peers, line_peers, union_peers;
        for (const auto& pr : all_alpha_xs) {
            if (pr.first != lid && std::abs(pr.second - x) <= 26) {
                tok_peers.insert(pr.first);
                union_peers.insert(pr.first);
            }
        }
        for (const auto& pr : line_first_alpha_x) {
            if (pr.first != lid && std::abs(pr.second - fx) <= 26) {
                line_peers.insert(pr.first);
                union_peers.insert(pr.first);
            }
        }
        int p_peers = 0;
        for (int ol : union_peers) {
            if (line_has_person[ol]) ++p_peers;
        }
        bool aligned = (tok_peers.size() >= 2) || (line_peers.size() >= 2);
        return {aligned, p_peers};
    };

    std::set<std::tuple<int, int, int, int>> seen_boxes;
    std::vector<CandItem> review_cands, unmarked_cands;

    for (size_t idx = 0; idx < existing_regions.size(); ++idx) {
        const auto& r = existing_regions[idx];
        if (r.action == "REVIEW" && !r.text.empty() && r.data_type != "PHONE_NUMBER") {
            seen_boxes.insert({r.x, r.y, r.w, r.h});
            CandItem ci{};
            ci.id = "rev_" + std::to_string(idx);
            ci.reg_idx = static_cast<int>(idx);
            ci.x = r.x; ci.y = r.y; ci.w = r.w; ci.h = r.h;
            ci.text = r.text;
            ci.kind = "review";
            ci.prio = 100;
            ci.tok_indices = r.token_ids;
            review_cands.push_back(ci);
        }
    }

    std::vector<int> ordered_lids;
    for (const auto& kv : by_line) ordered_lids.push_back(kv.first);
    std::sort(ordered_lids.begin(), ordered_lids.end(), [&](int a, int b) {
        return tokens[by_line[a][0]].y < tokens[by_line[b][0]].y;
    });

    int cid = 0;
    for (int lid : ordered_lids) {
        const auto& ltoks = by_line[lid];
        struct WItem {
            bool sep = false;
            int ti = -1;
            std::string clean;
            bool red = false;
            bool pref = false;
            bool has_paren = false;
            bool has_comma = false;
        };
        std::vector<WItem> word_items;
        bool had_sort_prefix = false;
        for (int ti : ltoks) {
            const std::string& raw = tokens[ti].text;
            if (raw.empty() || IsInkToken(tokens[ti])) continue;
            if (raw.find('@') != std::string::npos || raw.back() == ':') {
                had_sort_prefix = false;
                word_items.push_back({true});
                continue;
            }
            int digits = 0, alphas = CountUtf8Letters(raw);
            for (unsigned char c : raw) if (std::isdigit(c)) ++digits;
            if (alphas == 0 && digits == 0) {
                if (raw.find_first_of("()[]|/") != std::string::npos) word_items.push_back({true});
                continue;
            }
            if (digits >= 2 && alphas <= 2 && raw.size() <= 8) {
                had_sort_prefix = true;
                word_items.push_back({true});
                continue;
            }
            std::string cl = CleanLfmAlphaToken(raw);
            int cl_alphas = CountUtf8Letters(cl);
            int cl_digits = 0;
            for (unsigned char c : cl) if (std::isdigit(c)) ++cl_digits;
            if (cl_alphas < 2 || cl_digits > 0) {
                if (raw.size() > 2) {
                    had_sort_prefix = false;
                    word_items.push_back({true});
                }
                continue;
            }
            WItem wi{};
            wi.sep = false;
            wi.ti = ti;
            wi.clean = cl;
            wi.red = is_redacted(tokens[ti].x, tokens[ti].y, tokens[ti].w, tokens[ti].h);
            wi.pref = had_sort_prefix;
            wi.has_paren = (raw.find('(') != std::string::npos || raw.find(')') != std::string::npos);
            wi.has_comma = (raw.find(',') != std::string::npos);
            word_items.push_back(wi);
            had_sort_prefix = false;
            if (raw.back() == ')' || raw.back() == ']') {
                word_items.push_back({true});
            }
        }

        auto is_chrome_word = [&](const std::string& w) {
            std::string lw = NormalizeUtf8German(w);
            return UIStopwords().count(lw) || GreetingOrRole().count(lw) ||
                   IsPlaceholderText(lw) || IsLegalFormToken(w, lw);
        };

        std::vector<std::vector<WItem>> groups;
        for (const auto& wi : word_items) {
            if (wi.sep) {
                if (!groups.empty() && !groups.back().empty()) groups.push_back({});
                continue;
            }
            if (groups.empty() || groups.back().empty()) {
                if (groups.empty()) groups.push_back({wi});
                else groups.back().push_back(wi);
            } else {
                const auto& prev_it = groups.back().back();
                const auto& prev_t = tokens[prev_it.ti];
                const auto& cur_t = tokens[wi.ti];
                int gap = cur_t.x - (prev_t.x + prev_t.w);
                bool cross_col_pair = (groups.back().size() == 1 &&
                                       StartsWithUpperAlpha(prev_it.clean) && StartsWithUpperAlpha(wi.clean) &&
                                       !is_chrome_word(prev_it.clean) && !is_chrome_word(wi.clean));
                int max_g = cross_col_pair
                    ? std::max(160, static_cast<int>(std::max(prev_t.h, cur_t.h) * 8.5f))
                    : std::max(38, static_cast<int>(std::max(prev_t.h, cur_t.h) * 2.8f));
                if (gap >= 0 && gap <= max_g && !wi.has_paren) {
                    groups.back().push_back(wi);
                } else {
                    groups.push_back({wi});
                }
            }
        }

        auto emit_span = [&](const std::vector<WItem>& items) {
            if (items.empty()) return;
            bool all_red = true, any_up = false, any_non_hon = false;
            bool all_learned_safe = !safe_hashes_snap.empty();
            for (const auto& it : items) {
                if (!it.red) all_red = false;
                if (StartsWithUpperAlpha(it.clean)) any_up = true;
                std::string nl = NormalizeUtf8German(it.clean);
                if (!Honorifics().count(nl)) any_non_hon = true;
                if (all_learned_safe && safe_hashes_snap.count(impl_->KeyedNameHashHex(nl)) == 0) {
                    all_learned_safe = false;
                }
                if (is_chrome_word(it.clean)) return;
            }
            if (all_red || !any_up || !any_non_hon || all_learned_safe) return;

            const auto& t0 = tokens[items[0].ti];
            auto [aligned, p_peers] = peer_stats(lid, t0.x);
            bool had_pref = false, has_comma = false, is_comp = false;
            for (const auto& it : items) {
                if (it.pref) had_pref = true;
                if (it.has_comma) has_comma = true;
                if ((it.clean.find('-') != std::string::npos || it.clean.find('_') != std::string::npos) && it.clean.size() >= 5) is_comp = true;
            }
            if (items.size() == 1 && !(is_comp || had_pref || aligned)) return;

            int x0 = INT_MAX, y0 = INT_MAX, x1 = INT_MIN, y1 = INT_MIN;
            std::vector<int> t_idxs;
            for (const auto& it : items) {
                const auto& tk = tokens[it.ti];
                x0 = std::min(x0, tk.x);
                y0 = std::min(y0, tk.y);
                x1 = std::max(x1, tk.x + tk.w);
                y1 = std::max(y1, tk.y + tk.h);
                t_idxs.push_back(it.ti);
            }
            std::tuple<int, int, int, int> bx = {x0, y0, x1 - x0, y1 - y0};
            if (seen_boxes.count(bx)) return;
            seen_boxes.insert(bx);

            int prio = (p_peers >= 1 ? 40 : 0) + std::min(20, p_peers * 5) +
                       (items.size() >= 2 ? 20 : 0) + (had_pref ? 15 : 0) +
                       (has_comma ? 12 : 0) + (aligned ? 10 : 0);

            std::string ctx;
            if (p_peers >= 1) {
                ctx = "[tree/list peer of " + std::to_string(p_peers) + " persons]";
            } else if (had_pref) {
                ctx = "[code-prefixed node]";
            } else if (ltoks.size() > items.size() + 1 && !line_summary[lid].empty()) {
                std::string rs = line_summary[lid];
                if (rs.size() > 42) rs.resize(42);
                ctx = "[row: '" + rs + "']";
            }

            std::string span_txt;
            if (has_comma && items.size() == 2 && items[0].has_comma) {
                span_txt = items[0].clean + ", " + items[1].clean;
            } else {
                for (size_t k = 0; k < items.size(); ++k) {
                    if (k > 0) span_txt += " ";
                    span_txt += items[k].clean;
                }
            }

            CandItem ci{};
            ci.id = "new_" + std::to_string(cid++);
            ci.x = x0; ci.y = y0; ci.w = x1 - x0; ci.h = y1 - y0;
            ci.text = span_txt;
            ci.ctx = ctx;
            ci.kind = "unmarked";
            ci.prio = prio;
            ci.person_peers = p_peers;
            ci.had_pref = had_pref;
            ci.has_comma = has_comma;
            ci.aligned = aligned;
            ci.tok_indices = t_idxs;
            unmarked_cands.push_back(ci);
        };

        for (const auto& grp : groups) {
            if (grp.empty()) continue;
            if (grp.size() <= 3) {
                if (grp.size() == 3 && is_chrome_word(grp[2].clean)) {
                    emit_span({grp[0], grp[1]});
                } else if (grp.size() == 3 && is_chrome_word(grp[0].clean)) {
                    emit_span({grp[1], grp[2]});
                } else {
                    emit_span(grp);
                }
            } else {
                for (size_t k = 0; k + 1 < grp.size(); ++k) {
                    if (StartsWithUpperAlpha(grp[k].clean) && StartsWithUpperAlpha(grp[k + 1].clean) &&
                        !is_chrome_word(grp[k].clean) && !is_chrome_word(grp[k + 1].clean)) {
                        emit_span({grp[k], grp[k + 1]});
                    }
                }
            }
        }
    }

    std::sort(unmarked_cands.begin(), unmarked_cands.end(), [](const CandItem& a, const CandItem& b) {
        if (a.prio != b.prio) return a.prio > b.prio;
        if (a.y != b.y) return a.y < b.y;
        return a.x < b.x;
    });

    const size_t max_candidates = 64;
    size_t keep_n = (review_cands.size() < max_candidates) ? (max_candidates - review_cands.size()) : 0;
    if (unmarked_cands.size() > keep_n) unmarked_cands.resize(keep_n);
    std::sort(unmarked_cands.begin(), unmarked_cands.end(), [](const CandItem& a, const CandItem& b) {
        if (a.y != b.y) return a.y < b.y;
        return a.x < b.x;
    });

    std::vector<CandItem> cands = review_cands;
    cands.insert(cands.end(), unmarked_cands.begin(), unmarked_cands.end());
    if (cands.size() > max_candidates) cands.resize(max_candidates);

    // 1b. Number candidates: digit-group runs that the deterministic scanner left unredacted (no trunk prefix, no
    //     label, unusual grouping). They get their own question below; the name question never sees digits.
    std::vector<CandItem> num_cands;
    constexpr size_t kMaxNumberCands = 32;
    for (const auto& run : CollectOpenNumberRuns(tokens, existing_regions)) {
        if (num_cands.size() >= kMaxNumberCands) break;
        int x1 = INT_MAX, y1 = INT_MAX, x2 = 0, y2 = 0;
        std::string txt;
        std::vector<std::string> raws;
        raws.reserve(run.size());
        for (int ti : run) {
            const auto& tk = tokens[ti];
            x1 = std::min(x1, tk.x); y1 = std::min(y1, tk.y);
            x2 = std::max(x2, tk.x2()); y2 = std::max(y2, tk.y2());
            if (!txt.empty()) txt += " ";
            txt += tk.text;
            raws.push_back(tk.text);
        }
        bool user_safe = false;
        const int rcx = x1 + (x2 - x1) / 2, rcy = y1 + (y2 - y1) / 2;
        for (const auto& ex : existing_regions) {
            if (ex.action == "SAFE" && ex.user_overridden &&
                rcx >= ex.x - 2 && rcx <= ex.x + ex.w + 2 && rcy >= ex.y - 2 && rcy <= ex.y + ex.h + 2) {
                user_safe = true;
                break;
            }
        }
        if (!user_safe && !safe_hashes_snap.empty()) {
            std::string ckey = CanonicalPhoneHashInput(raws);
            if (!ckey.empty() && safe_hashes_snap.count(impl_->KeyedNameHashHex(ckey)) > 0) {
                user_safe = true;
            }
        }
        if (user_safe) continue;
        CandItem ci{};
        ci.id = "num_" + std::to_string(num_cands.size());
        ci.x = x1; ci.y = y1; ci.w = x2 - x1; ci.h = y2 - y1;
        ci.text = txt;
        ci.ctx = "[line: " + line_summary[tokens[run[0]].line_id] + "]";
        ci.kind = "number";
        ci.tok_indices = run;
        num_cands.push_back(ci);
    }

    if (!opt.ask_names) cands.clear();
    if (!opt.ask_numbers) num_cands.clear();
    rep.candidates = static_cast<int>(cands.size() + num_cands.size());

    // 2. Load embedded / local LFM BPE table & check if d1-2B-ONNX vision+decoder graphs are present
    auto ensure_lfm_bpe = [&]() -> bool {
        if (impl_->lfm_bpe_loaded) return true;
        const uint8_t* bpe_ptr = nullptr;
        size_t bpe_sz = 0;
        std::vector<uint8_t> disk_buf;
        if (!LoadEmbeddedResource(IDR_LFM_BPE, bpe_ptr, bpe_sz) || bpe_sz < 1036) {
            std::wstring mdir = FindLocalD1ModelDir();
            if (!mdir.empty()) {
                std::ifstream ifs(mdir + L"\\lfm_bpe.bin", std::ios::binary);
                if (ifs) {
                    disk_buf.assign((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
                    bpe_ptr = disk_buf.data();
                    bpe_sz = disk_buf.size();
                }
            }
        }
        if (!bpe_ptr || bpe_sz < 1036 || std::memcmp(bpe_ptr, "LFMBPE01", 8) != 0) return false;
        uint32_t num_merges = 0;
        std::memcpy(&num_merges, bpe_ptr + 8, 4);
        if (bpe_sz < 12 + 256 * 4 + static_cast<size_t>(num_merges) * 12) return false;
        std::memcpy(impl_->lfm_byte_ids, bpe_ptr + 12, 256 * 4);
        impl_->lfm_merges.clear();
        impl_->lfm_merges.reserve(num_merges);
        const uint32_t* mp = reinterpret_cast<const uint32_t*>(bpe_ptr + 12 + 256 * 4);
        for (uint32_t r = 0; r < num_merges; ++r) {
            uint32_t ia = mp[r * 3 + 0];
            uint32_t ib = mp[r * 3 + 1];
            uint32_t im = mp[r * 3 + 2];
            uint64_t key = (static_cast<uint64_t>(ia) << 32) | ib;
            uint64_t val = (static_cast<uint64_t>(r) << 32) | im;
            impl_->lfm_merges.emplace(key, val);
        }
        impl_->lfm_bpe_loaded = true;
        return true;
    };

    auto bpe_encode_chunk = [&](const std::string& utf8_chunk, std::vector<int64_t>& out_ids) {
        if (utf8_chunk.empty()) return;
        std::vector<uint32_t> ids;
        ids.reserve(utf8_chunk.size());
        for (unsigned char b : utf8_chunk) {
            ids.push_back(impl_->lfm_byte_ids[b]);
        }
        while (ids.size() >= 2) {
            uint32_t best_rank = UINT32_MAX;
            uint32_t best_merged = 0;
            size_t best_idx = SIZE_MAX;
            for (size_t i = 0; i + 1 < ids.size(); ++i) {
                uint64_t key = (static_cast<uint64_t>(ids[i]) << 32) | ids[i + 1];
                auto it = impl_->lfm_merges.find(key);
                if (it != impl_->lfm_merges.end()) {
                    uint32_t r = static_cast<uint32_t>(it->second >> 32);
                    if (r < best_rank) {
                        best_rank = r;
                        best_merged = static_cast<uint32_t>(it->second & 0xFFFFFFFFu);
                        best_idx = i;
                    }
                }
            }
            if (best_idx == SIZE_MAX) break;
            ids[best_idx] = best_merged;
            ids.erase(ids.begin() + static_cast<ptrdiff_t>(best_idx + 1));
        }
        for (uint32_t id : ids) out_ids.push_back(static_cast<int64_t>(id));
    };

    auto lfm_encode_text = [&](const std::string& text) -> std::vector<int64_t> {
        std::vector<int64_t> out;
        std::wstring w = Utf8ToWide(text);
        if (w.empty()) return out;
        std::vector<WORD> ct(w.size(), 0);
        GetStringTypeW(CT_CTYPE1, w.data(), static_cast<int>(w.size()), ct.data());
        auto is_L = [&](size_t idx) { return (ct[idx] & C1_ALPHA) != 0; };
        auto is_N = [&](size_t idx) { return (ct[idx] & C1_DIGIT) != 0; };
        auto is_S = [&](size_t idx) { return (ct[idx] & C1_SPACE) != 0 || w[idx] == L' ' || w[idx] == L'\t' || w[idx] == L'\r' || w[idx] == L'\n'; };

        size_t i = 0, n = w.size();
        while (i < n) {
            if (w[i] == L'\'' && i + 1 < n) {
                wchar_t c1 = static_cast<wchar_t>(::towlower(w[i + 1]));
                wchar_t c2 = (i + 2 < n) ? static_cast<wchar_t>(::towlower(w[i + 2])) : 0;
                if ((c1 == L'r' && c2 == L'e') || (c1 == L'v' && c2 == L'e') || (c1 == L'l' && c2 == L'l')) {
                    bpe_encode_chunk(WideToUtf8(w.substr(i, 3)), out); i += 3; continue;
                }
                if (c1 == L's' || c1 == L't' || c1 == L'm' || c1 == L'd') {
                    bpe_encode_chunk(WideToUtf8(w.substr(i, 2)), out); i += 2; continue;
                }
            }
            if (is_L(i)) {
                size_t j = i + 1;
                while (j < n && is_L(j)) ++j;
                bpe_encode_chunk(WideToUtf8(w.substr(i, j - i)), out); i = j; continue;
            }
            if (w[i] != L'\r' && w[i] != L'\n' && !is_L(i) && !is_N(i) && (i + 1 < n && is_L(i + 1))) {
                size_t j = i + 2;
                while (j < n && is_L(j)) ++j;
                bpe_encode_chunk(WideToUtf8(w.substr(i, j - i)), out); i = j; continue;
            }
            if (is_N(i)) {
                size_t j = i + 1;
                while (j < n && (j - i) < 3 && is_N(j)) ++j;
                bpe_encode_chunk(WideToUtf8(w.substr(i, j - i)), out); i = j; continue;
            }
            if ((w[i] == L' ' && i + 1 < n && !is_S(i + 1) && !is_L(i + 1) && !is_N(i + 1)) ||
                (!is_S(i) && !is_L(i) && !is_N(i))) {
                size_t j = (w[i] == L' ') ? (i + 1) : i;
                while (j < n && !is_S(j) && !is_L(j) && !is_N(j)) ++j;
                while (j < n && (w[j] == L'\r' || w[j] == L'\n')) ++j;
                bpe_encode_chunk(WideToUtf8(w.substr(i, j - i)), out); i = j; continue;
            }
            if (is_S(i)) {
                size_t j = i;
                bool has_nl = false;
                while (j < n && is_S(j)) {
                    if (w[j] == L'\r' || w[j] == L'\n') {
                        has_nl = true;
                        ++j;
                        while (j < n && (w[j] == L'\r' || w[j] == L'\n')) ++j;
                        break;
                    }
                    ++j;
                }
                if (!has_nl && j < n && (is_L(j) || (!is_S(j) && !is_L(j) && !is_N(j))) && (j - i) > 1 && w[j - 1] == L' ') {
                    --j;
                }
                bpe_encode_chunk(WideToUtf8(w.substr(i, j - i)), out); i = j; continue;
            }
            bpe_encode_chunk(WideToUtf8(w.substr(i, 1)), out); ++i;
        }
        return out;
    };

    std::wstring d1_dir = FindLocalD1ModelDir();
    bool d1_ready = false;
    if (!d1_dir.empty() && impl_->api && impl_->env && impl_->opts && ensure_lfm_bpe()) {
        if (!impl_->lfm_opts) {
            auto CreateSessionOptions = reinterpret_cast<FnCreateSessionOptions>(impl_->api[10]);
            auto SetGraphOpt = reinterpret_cast<FnSetGraphOpt>(impl_->api[23]);
            auto SetIntraOp = reinterpret_cast<FnSetIntraOp>(impl_->api[24]);
            auto ReleaseStatus = reinterpret_cast<FnRelease>(impl_->api[93]);
            void* st_o = CreateSessionOptions(&impl_->lfm_opts);
            if (st_o) {
                ReleaseStatus(st_o);
                impl_->lfm_opts = nullptr;
            }
            if (impl_->lfm_opts) {
                int lfm_threads = std::max(4, std::min(12, static_cast<int>(std::thread::hardware_concurrency())));
                SetIntraOp(impl_->lfm_opts, lfm_threads);
                SetGraphOpt(impl_->lfm_opts, 99);
            }
        }
        void* lfm_sess_opts = impl_->lfm_opts ? impl_->lfm_opts : impl_->opts;
        if (!impl_->lfm_vis_sess || !impl_->lfm_dec_sess) {
            auto CreateSession = reinterpret_cast<FnCreateSession>(impl_->api[7]);
            auto ReleaseStatus = reinterpret_cast<FnRelease>(impl_->api[93]);
            std::wstring vis_p = d1_dir + L"\\onnx\\vision_encoder_q8.onnx";
            std::wstring dec_p = d1_dir + L"\\onnx\\decoder_q4.onnx";
            if (!impl_->lfm_vis_sess) {
                void* st = CreateSession(impl_->env, vis_p.c_str(), lfm_sess_opts, &impl_->lfm_vis_sess);
                if (st) {
                    ReleaseStatus(st);
                    impl_->lfm_vis_sess = nullptr;
                }
            }
            if (!impl_->lfm_dec_sess) {
                void* st = CreateSession(impl_->env, dec_p.c_str(), lfm_sess_opts, &impl_->lfm_dec_sess);
                if (st) {
                    ReleaseStatus(st);
                    impl_->lfm_dec_sess = nullptr;
                }
            }
        }
        d1_ready = (impl_->lfm_vis_sess != nullptr && impl_->lfm_dec_sess != nullptr);
    }

    if (d1_ready) {
        auto CreateTensor = reinterpret_cast<FnCreateTensorWithData>(impl_->api[49]);
        auto Run = reinterpret_cast<FnRun>(impl_->api[9]);
        auto GetMutableData = reinterpret_cast<FnGetTensorMutableData>(impl_->api[51]);
        auto ReleaseVal = reinterpret_cast<FnRelease>(impl_->api[96]);
        auto ReleaseStatus = reinterpret_cast<FnRelease>(impl_->api[93]);

        // Dynamically resolve single-token yes/no IDs from LFM BPE table (fallback to known IDs if needed)
        std::vector<int64_t> yes_ids, no_ids;
        for (const char* s : {"yes", "Yes", "YES"}) {
            auto v = lfm_encode_text(s);
            if (v.size() == 1 && std::find(yes_ids.begin(), yes_ids.end(), v[0]) == yes_ids.end()) {
                yes_ids.push_back(v[0]);
            }
        }
        for (const char* s : {"no", "No", "NO"}) {
            auto v = lfm_encode_text(s);
            if (v.size() == 1 && std::find(no_ids.begin(), no_ids.end(), v[0]) == no_ids.end()) {
                no_ids.push_back(v[0]);
            }
        }
        if (yes_ids.empty()) yes_ids = {11683, 12447};
        if (no_ids.empty()) no_ids = {2243, 4547, 19598};

        auto run_vision_encode = [&](int rx0, int ry0, int rw, int rh, int max_pixels, void*& out_vval, float*& out_feats, int& out_ntoks) -> bool {
            out_vval = nullptr;
            out_feats = nullptr;
            out_ntoks = 0;
            const int factor = 32;
            int hb_px = std::max(factor, static_cast<int>(std::round(static_cast<double>(rh) / factor)) * factor);
            int wb_px = std::max(factor, static_cast<int>(std::round(static_cast<double>(rw) / factor)) * factor);
            if (hb_px * wb_px > max_pixels) {
                double beta = std::sqrt(static_cast<double>(rh * rw) / max_pixels);
                hb_px = std::max(factor, static_cast<int>(std::floor(rh / beta / factor)) * factor);
                wb_px = std::max(factor, static_cast<int>(std::floor(rw / beta / factor)) * factor);
            }

            std::vector<uint8_t> resized_bgra(static_cast<size_t>(wb_px) * hb_px * 4, 0);
            {
                Gdiplus::Bitmap srcBmp(w, h, w * 4, PixelFormat32bppARGB, const_cast<uint8_t*>(bgra.data()));
                Gdiplus::Bitmap dstBmp(wb_px, hb_px, wb_px * 4, PixelFormat32bppARGB, resized_bgra.data());
                Gdiplus::Graphics gr(&dstBmp);
                gr.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                gr.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
                gr.DrawImage(&srcBmp, Gdiplus::Rect(0, 0, wb_px, hb_px), rx0, ry0, rw, rh, Gdiplus::UnitPixel);
            }

            int gh = hb_px / 16, gw = wb_px / 16;
            int hb = gh / 2, wb = gw / 2;
            out_ntoks = hb * wb;
            std::vector<float> patches(static_cast<size_t>(hb) * wb * 2 * 2 * 1536, 0.0f);
            for (int bi = 0; bi < hb; ++bi) {
                for (int bj = 0; bj < wb; ++bj) {
                    for (int si = 0; si < 2; ++si) {
                        for (int sj = 0; sj < 2; ++sj) {
                            float* dst = patches.data() + ((((bi * wb + bj) * 2 + si) * 2 + sj) * 1536);
                            int py0 = (bi * 2 + si) * 16;
                            int px0 = (bj * 2 + sj) * 16;
                            for (int c_idx = 0; c_idx < 3; ++c_idx) {
                                int bgra_ch = (c_idx == 0) ? 2 : (c_idx == 1 ? 1 : 0);
                                for (int dy = 0; dy < 16; ++dy) {
                                    const uint8_t* srow = resized_bgra.data() + (static_cast<size_t>(py0 + dy) * wb_px + px0) * 4;
                                    for (int dx = 0; dx < 16; ++dx) {
                                        float v = (static_cast<float>(srow[dx * 4 + bgra_ch]) / 255.0f - 0.5f) / 0.5f;
                                        dst[c_idx * 256 + dy * 16 + dx] = v;
                                    }
                                }
                            }
                            std::memcpy(dst + 768, dst, 768 * sizeof(float));
                        }
                    }
                }
            }
            RtlSecureZeroMemory(resized_bgra.data(), resized_bgra.size());

            int64_t vis_dims[5] = {hb, wb, 2, 2, 1536};
            void* vis_in = nullptr;
            void* st_v = CreateTensor(impl_->mem_info, patches.data(), patches.size() * sizeof(float), vis_dims, 5, 1, &vis_in);
            bool ok_vis = false;
            if (!st_v && vis_in) {
                const char* v_in_names[1] = {"pixel_values"};
                const void* v_in_vals[1] = {vis_in};
                const char* v_out_names[1] = {"image_features"};
                void* v_out_vals[1] = {nullptr};
                void* st_vrun = Run(impl_->lfm_vis_sess, nullptr, v_in_names, v_in_vals, 1, v_out_names, 1, v_out_vals);
                if (!st_vrun && v_out_vals[0]) {
                    const int64_t v_dims[2] = { static_cast<int64_t>(out_ntoks), 2048 };
                    if (VerifyOrtFloatTensorShape(impl_->api, v_out_vals[0], static_cast<size_t>(out_ntoks) * 2048, v_dims, 2)) {
                        GetMutableData(v_out_vals[0], reinterpret_cast<void**>(&out_feats));
                    }
                    if (out_feats) {
                        out_vval = v_out_vals[0];
                        ok_vis = true;
                    } else {
                        ReleaseVal(v_out_vals[0]);
                    }
                } else {
                    if (st_vrun) ReleaseStatus(st_vrun);
                    if (v_out_vals[0]) ReleaseVal(v_out_vals[0]);
                }
            } else if (st_v) {
                ReleaseStatus(st_v);
            }
            if (vis_in) ReleaseVal(vis_in);
            RtlSecureZeroMemory(patches.data(), patches.size() * sizeof(float));
            return ok_vis;
        };

        auto run_decoder_slots = [&](const std::vector<int64_t>& ids, size_t state_len,
                                     const std::vector<int64_t>& slot_positions,
                                     float* img_feats_ptr, int n_img_toks,
                                     void*& out_dval, float*& out_logits) -> bool {
            out_dval = nullptr;
            out_logits = nullptr;
            size_t seq_len = ids.size();
            std::vector<int64_t> attn_mask(seq_len, 1);
            std::vector<int64_t> pos_ids(seq_len, 0);
            std::vector<int64_t> question_ids(seq_len, 1);
            for (size_t k = 0; k < seq_len; ++k) {
                pos_ids[k] = static_cast<int64_t>(k);
                question_ids[k] = (k < state_len) ? -1 : 1; // exact LiquidAI attention.py state=-1 / q=1 convention
            }
            float dummy_vid = 0.0f;
            int64_t seq_dims[2] = {1, static_cast<int64_t>(seq_len)};
            int64_t img_dims[2] = {static_cast<int64_t>(n_img_toks), 2048};
            int64_t vid_dims[2] = {0, 2048};
            int64_t slot_dims[1] = {static_cast<int64_t>(slot_positions.size())};

            void *t_in_ids = nullptr, *t_mask = nullptr, *t_pos = nullptr, *t_img = nullptr, *t_vid = nullptr, *t_qid = nullptr, *t_slots = nullptr;
            CreateTensor(impl_->mem_info, const_cast<int64_t*>(ids.data()), ids.size() * sizeof(int64_t), seq_dims, 2, 7, &t_in_ids);
            CreateTensor(impl_->mem_info, attn_mask.data(), attn_mask.size() * sizeof(int64_t), seq_dims, 2, 7, &t_mask);
            CreateTensor(impl_->mem_info, pos_ids.data(), pos_ids.size() * sizeof(int64_t), seq_dims, 2, 7, &t_pos);
            CreateTensor(impl_->mem_info, img_feats_ptr, static_cast<size_t>(n_img_toks) * 2048 * sizeof(float), img_dims, 2, 1, &t_img);
            CreateTensor(impl_->mem_info, &dummy_vid, 0, vid_dims, 2, 1, &t_vid);
            CreateTensor(impl_->mem_info, question_ids.data(), question_ids.size() * sizeof(int64_t), seq_dims, 2, 7, &t_qid);
            CreateTensor(impl_->mem_info, const_cast<int64_t*>(slot_positions.data()), slot_positions.size() * sizeof(int64_t), slot_dims, 1, 7, &t_slots);

            bool dec_ok = false;
            if (t_in_ids && t_mask && t_pos && t_img && t_vid && t_qid && t_slots) {
                const char* d_in_names[7] = {
                    "input_ids", "attention_mask", "position_ids",
                    "image_features", "video_features", "question_ids", "slot_positions"
                };
                const void* d_in_vals[7] = {t_in_ids, t_mask, t_pos, t_img, t_vid, t_qid, t_slots};
                const char* d_out_names[1] = {"logits"};
                void* d_out_vals[1] = {nullptr};
                void* st_drun = Run(impl_->lfm_dec_sess, nullptr, d_in_names, d_in_vals, 7, d_out_names, 1, d_out_vals);
                if (!st_drun && d_out_vals[0]) {
                    const int64_t d_dims[2] = { static_cast<int64_t>(slot_positions.size()), 128000 };
                    if (VerifyOrtFloatTensorShape(impl_->api, d_out_vals[0], slot_positions.size() * 128000, d_dims, 2)) {
                        GetMutableData(d_out_vals[0], reinterpret_cast<void**>(&out_logits));
                    }
                    if (out_logits) {
                        out_dval = d_out_vals[0];
                        dec_ok = true;
                    } else {
                        ReleaseVal(d_out_vals[0]);
                    }
                } else {
                    if (st_drun) ReleaseStatus(st_drun);
                    if (d_out_vals[0]) ReleaseVal(d_out_vals[0]);
                }
            }
            if (t_in_ids) ReleaseVal(t_in_ids);
            if (t_mask) ReleaseVal(t_mask);
            if (t_pos) ReleaseVal(t_pos);
            if (t_img) ReleaseVal(t_img);
            if (t_vid) ReleaseVal(t_vid);
            if (t_qid) ReleaseVal(t_qid);
            if (t_slots) ReleaseVal(t_slots);
            return dec_ok;
        };

        // Auto-crop onto active candidate bounding box (+-80px) when it meaningfully focuses attention
        int cx0 = 0, cy0 = 0, cx1 = w, cy1 = h;
        if ((!cands.empty() || !num_cands.empty()) && w * h >= 600 * 600) {
            int min_x = w, min_y = h, max_x = 0, max_y = 0;
            for (const auto* cl : { &cands, &num_cands }) {
                for (const auto& c : *cl) {
                    min_x = std::min(min_x, c.x);
                    min_y = std::min(min_y, c.y);
                    max_x = std::max(max_x, c.x + c.w);
                    max_y = std::max(max_y, c.y + c.h);
                }
            }
            int tx0 = std::max(0, min_x - 80);
            int ty0 = std::max(0, min_y - 80);
            int tx1 = std::min(w, max_x + 80);
            int ty1 = std::min(h, max_y + 80);
            int carea = (tx1 - tx0) * (ty1 - ty0);
            if (carea > 0 && carea <= static_cast<int>(0.65 * w * h)) {
                cx0 = tx0; cy0 = ty0; cx1 = tx1; cy1 = ty1;
            }
        }
        int cw = std::max(1, cx1 - cx0);
        int ch = std::max(1, cy1 - cy0);

        void* v_out_val = nullptr;
        float* img_feats_ptr = nullptr;
        int n_img_toks = 0;
        rep.prep_ms = ms_since(t0);
        const bool numbers_need_image = !num_cands.empty() && !opt.numbers_text_only;
        const bool need_image = !cands.empty() || numbers_need_image || (opt.ask_names && opt.visual_fallback && cands.empty() && num_cands.empty());
        auto t_vis = std::chrono::steady_clock::now();
        const bool have_img = need_image && !is_cancelled() &&
                              run_vision_encode(cx0, cy0, cw, ch, 896 * 896, v_out_val, img_feats_ptr, n_img_toks);
        if (need_image) rep.vision_ms = ms_since(t_vis);
        if (have_img || (!num_cands.empty() && opt.numbers_text_only)) {
            const int n_img_toks_all = have_img ? n_img_toks : 0;
            // One Choice(multiple) round: image + question + one answer slot per option -> raw P(yes) per option.
            // Shared by the name question and the number question so both speak the exact same protocol.
            auto ask_choice = [&](const std::string& q_body, size_t batch_n, std::vector<float>& raw_py, bool with_image) -> bool {
                if (is_cancelled()) return false;
                const int n_img_toks = with_image ? n_img_toks_all : 0;
                std::vector<int64_t> ids;
                ids.reserve(static_cast<size_t>(n_img_toks) + 768);
                // <|startoftext|><|im_start|>user\n<|vision_start|><|image|>...<|vision_end|>
                ids.push_back(124894);
                ids.push_back(124899);
                ids.push_back(5922);
                ids.push_back(207);
                if (with_image) {
                    ids.push_back(125009);
                    for (int k = 0; k < n_img_toks; ++k) ids.push_back(125030);
                    ids.push_back(125010);
                }
                size_t state_len = ids.size();

                auto q_ids_vec = lfm_encode_text(q_body);
                ids.insert(ids.end(), q_ids_vec.begin(), q_ids_vec.end());

                // Mid: <|im_end|>\n<|im_start|>assistant\n<think></think>
                const int64_t mid_toks[7] = {124900, 207, 124899, 63514, 207, 124901, 124902};
                ids.insert(ids.end(), std::begin(mid_toks), std::end(mid_toks));

                // Official marked_suffix slots: "\"c0\":\n\"c1\":\n...\"cK\":" (exact colon token position!)
                std::vector<int64_t> slot_positions;
                slot_positions.reserve(batch_n);
                for (size_t idx = 0; idx < batch_n; ++idx) {
                    std::string seg = "\"c" + std::to_string(idx) + "\":" + ((idx + 1 < batch_n) ? "\n" : "");
                    auto s_toks = lfm_encode_text(seg);
                    ids.insert(ids.end(), s_toks.begin(), s_toks.end());
                    if (!ids.empty()) slot_positions.push_back(static_cast<int64_t>(ids.size() - 1));
                }

                void* dec_val = nullptr;
                float* logits_ptr = nullptr;
                bool ok = run_decoder_slots(ids, state_len, slot_positions, img_feats_ptr, n_img_toks, dec_val, logits_ptr);
                if (ok) {
                    raw_py.assign(batch_n, 0.0f);
                    for (size_t idx = 0; idx < batch_n; ++idx) {
                        const float* row = logits_ptr + idx * 128000;
                        // Official LiquidAI/d1-2B Choice(multiple=True) uses UNTEMPERED (T=1.0) logits before calibration
                        float sy = -1e9f, sn = -1e9f;
                        for (int64_t yi : yes_ids) if (yi >= 0 && yi < 128000) sy = std::max(sy, row[yi]);
                        for (int64_t ni : no_ids) if (ni >= 0 && ni < 128000) sn = std::max(sn, row[ni]);
                        float m = std::max(sy, sn);
                        raw_py[idx] = std::exp(sy - m) / (std::exp(sy - m) + std::exp(sn - m));
                    }
                }
                if (dec_val) ReleaseVal(dec_val);
                return ok;
            };

            bool any_hit = false;
            bool choice_ran = cands.empty() || !have_img;
            auto t_names = std::chrono::steady_clock::now();

            if (!cands.empty() && have_img) {
                // Deduplicate identical candidates by (kind, lower_text, is_peer) for speed without losing hits
                std::vector<CandItem> unique_reps;
                std::vector<size_t> cand_to_rep(cands.size(), 0);
                std::map<std::tuple<std::string, std::string, bool>, size_t> dedup_map;
                for (size_t i = 0; i < cands.size(); ++i) {
                    bool is_peer = (cands[i].ctx.rfind("[tree/list peer", 0) == 0);
                    auto key = std::make_tuple(cands[i].kind, ToLower(cands[i].text), is_peer);
                    auto it = dedup_map.find(key);
                    if (it == dedup_map.end()) {
                        size_t uidx = unique_reps.size();
                        dedup_map[key] = uidx;
                        unique_reps.push_back(cands[i]);
                        cand_to_rep[i] = uidx;
                    } else {
                        cand_to_rep[i] = it->second;
                    }
                }

                std::vector<float> rep_probs(unique_reps.size(), 0.0f);
                const size_t kChunkSz = 32;
                choice_ran = true;
                for (size_t c0 = 0; c0 < unique_reps.size(); c0 += kChunkSz) {
                    size_t batch_n = std::min(kChunkSz, unique_reps.size() - c0);
                    std::string opts_lines;
                    for (size_t idx = 0; idx < batch_n; ++idx) {
                        if (idx > 0) opts_lines += "\n";
                        opts_lines += "\"c" + std::to_string(idx) + "\": " + unique_reps[c0 + idx].text;
                        if (!unique_reps[c0 + idx].ctx.empty()) opts_lines += "  " + unique_reps[c0 + idx].ctx;
                    }
                    std::string q_body =
                        "Look at the screenshot layout (employee lists, tables, tree views, forms, German/international documents) and classify each candidate span: "
                        "is it a real human person's name (full name, 'Lastname, Firstname', honorific + surname, rare/foreign surname, or list/column person entry) "
                        "that must be redacted as personal data? Candidates marked '[tree/list peer of N persons]' or aligned in a person column sit alongside other people. "
                        "Answer no for companies (GmbH/AG/KG), cities, departments, software menus, or dummy placeholders (Testo/Tester/Muster).\n\n"
                        "Options:\n" + opts_lines + "\n\nReply with yes or no for each option.";

                    std::vector<float> raw_py;
                    if (ask_choice(q_body, batch_n, raw_py, true)) {
                        for (size_t idx = 0; idx < batch_n; ++idx) {
                            float py = CalibrateLfmMultiple(raw_py[idx]);
                            rep_probs[c0 + idx] = py;
                            if (py >= 0.35f) any_hit = true;
                        }
                    } else {
                        choice_ran = false;
                    }
                    if (!choice_ran) break;
                }

                if (choice_ran) {
                    for (size_t idx = 0; idx < cands.size(); ++idx) {
                        float py = rep_probs[cand_to_rep[idx]];
                        PS_DeepScanHit hit{};
                        hit.id = cands[idx].id;
                        hit.reg_idx = cands[idx].reg_idx;
                        hit.x = cands[idx].x;
                        hit.y = cands[idx].y;
                        hit.w = cands[idx].w;
                        hit.h = cands[idx].h;
                        hit.text = cands[idx].text;
                        hit.kind = cands[idx].kind;
                        hit.prob = py;
                        rep.max_prob = std::max(rep.max_prob, py);
                        rep.results.push_back(hit);
                    }
                    rep.ok = true;
                    rep.used_d1_2b_onnx = true;
                    rep.model_label = "LiquidAI/d1-2B-ONNX (Nativ C++17 ORT CPU \u2022 0 Python)";
                }
            }

            rep.names_ms = ms_since(t_names);
            // Number question: asked separately so the wording, the negative examples and the returned class are
            // specific to contact numbers. Each option carries its text line as context; in text-only mode the
            // image tokens are left out, which is what makes the automatic run short.
            auto t_nums = std::chrono::steady_clock::now();
            const bool num_with_image = have_img && !opt.numbers_text_only;
            if (!num_cands.empty() && !is_cancelled()) {
                const size_t kChunkSz = 32;
                for (size_t c0 = 0; c0 < num_cands.size(); c0 += kChunkSz) {
                    size_t batch_n = std::min(kChunkSz, num_cands.size() - c0);
                    std::string opts_lines;
                    for (size_t idx = 0; idx < batch_n; ++idx) {
                        if (idx > 0) opts_lines += "\n";
                        opts_lines += "\"c" + std::to_string(idx) + "\": " + num_cands[c0 + idx].text + "  " + num_cands[c0 + idx].ctx;
                    }
                    std::string q_num =
                        std::string(num_with_image
                            ? "Look at the screenshot (contact lists, tables, forms, e-mail signatures, German/international documents) and classify each candidate digit sequence: "
                            : "The following digit sequences were read from a screenshot (contact lists, tables, forms, e-mail signatures, German/international documents). Classify each candidate digit sequence: ") +
                        "is it a telephone, mobile or fax number of a person or company contact (with or without country code, area code or extension; "
                        "groups may be separated by spaces, slashes or dashes) that must be redacted as contact data? "
                        "The text in brackets is the line the candidate appears in. "
                        "Answer no for dates, times, amounts of money, quantities, measurements, percentages, versions, page numbers, postal codes, "
                        "and for order, invoice, article, customer, personnel or serial numbers.\n\n"
                        "Options:\n" + opts_lines + "\n\nReply with yes or no for each option.";
                    std::vector<float> raw_py;
                    if (!ask_choice(q_num, batch_n, raw_py, num_with_image)) break;
                    for (size_t idx = 0; idx < batch_n; ++idx) {
                        const auto& c = num_cands[c0 + idx];
                        PS_DeepScanHit hit{};
                        hit.id = c.id;
                        hit.reg_idx = -1;
                        hit.x = c.x; hit.y = c.y; hit.w = c.w; hit.h = c.h;
                        hit.text = c.text;
                        hit.kind = "number";
                        hit.data_type = "PHONE_NUMBER";
                        hit.prob = CalibrateLfmMultiple(raw_py[idx]);
                        rep.results.push_back(hit);
                    }
                    rep.ok = true;
                    rep.used_d1_2b_onnx = true;
                    rep.model_label = "LiquidAI/d1-2B-ONNX (Nativ C++17 ORT CPU \u2022 0 Python)";
                }
            }

            rep.numbers_ms = ms_since(t_nums);
            // Official Boxes Visual Fallback: runs when OCR candidates are empty OR Choice(multiple) found zero hits >= 0.35
            auto t_fb = std::chrono::steady_clock::now();
            if (opt.ask_names && opt.visual_fallback && have_img && !is_cancelled() && (cands.empty() || (choice_ran && !any_hit))) {
                void* full_v_val = nullptr;
                float* full_feats_ptr = img_feats_ptr;
                int full_ntoks = n_img_toks;
                bool cropped = (cx0 > 0 || cy0 > 0 || cw < w || ch < h);
                if (cropped) {
                    if (!run_vision_encode(0, 0, w, h, 768 * 768, full_v_val, full_feats_ptr, full_ntoks)) {
                        full_feats_ptr = nullptr;
                    }
                }
                if (full_feats_ptr && full_ntoks > 0) {
                    if (!impl_->lfm_num_ids_loaded) {
                        for (int k = 0; k < 1000; ++k) {
                            auto v1 = lfm_encode_text(std::to_string(k));
                            if (v1.size() == 1) impl_->lfm_num_ids[k].push_back(static_cast<int32_t>(v1[0]));
                            auto v2 = lfm_encode_text(" " + std::to_string(k));
                            if (v2.size() == 1 && (v1.size() != 1 || v2[0] != v1[0])) {
                                impl_->lfm_num_ids[k].push_back(static_cast<int32_t>(v2[0]));
                            }
                        }
                        impl_->lfm_num_ids_loaded = true;
                    }
                    constexpr int kMaxVisualBoxes = 12;
                    std::string q_boxes =
                        "Every real human person's full name visible in the picture.\n\n"
                        "Every one of them, 16 at most, in reading order (left edge, then top). "
                        "Present k is yes when there are at least k. "
                        "Each edge is a number from 0 to 999, in thousandths of the picture: top and bottom from its top edge, "
                        "left and right from its left edge. Reply with yes or no at each present, then its top, bottom, left and right.";

                    std::vector<int64_t> ids;
                    ids.reserve(static_cast<size_t>(full_ntoks) + 512);
                    ids.push_back(124894);
                    ids.push_back(124899);
                    ids.push_back(5922);
                    ids.push_back(207);
                    ids.push_back(125009);
                    for (int k = 0; k < full_ntoks; ++k) ids.push_back(125030);
                    ids.push_back(125010);
                    size_t state_len_b = ids.size();

                    auto qb_ids = lfm_encode_text(q_boxes);
                    ids.insert(ids.end(), qb_ids.begin(), qb_ids.end());
                    const int64_t mid_toks[7] = {124900, 207, 124899, 63514, 207, 124901, 124902};
                    ids.insert(ids.end(), std::begin(mid_toks), std::end(mid_toks));

                    std::vector<int64_t> slot_positions;
                    slot_positions.reserve(kMaxVisualBoxes * 5);
                    static const char* kEdgeNames[5] = {"present", "top", "bottom", "left", "right"};
                    for (int bk = 1; bk <= kMaxVisualBoxes; ++bk) {
                        for (int e = 0; e < 5; ++e) {
                            std::string seg = std::string(kEdgeNames[e]) + " " + std::to_string(bk) + ":\n";
                            auto s_toks = lfm_encode_text(seg);
                            ids.insert(ids.end(), s_toks.begin(), s_toks.end());
                            if (!ids.empty()) slot_positions.push_back(static_cast<int64_t>(ids.size() - 1));
                        }
                    }

                    void* dec_b_val = nullptr;
                    float* b_logits = nullptr;
                    if (run_decoder_slots(ids, state_len_b, slot_positions, full_feats_ptr, full_ntoks, dec_b_val, b_logits)) {
                        float below = 1.0f;
                        for (int bk = 0; bk < kMaxVisualBoxes; ++bk) {
                            const float* prow = b_logits + static_cast<size_t>(bk * 5) * 128000;
                            float sy = -1e9f, sn = -1e9f;
                            for (int64_t yi : yes_ids) if (yi >= 0 && yi < 128000) sy = std::max(sy, prow[yi]);
                            for (int64_t ni : no_ids) if (ni >= 0 && ni < 128000) sn = std::max(sn, prow[ni]);
                            float m = std::max(sy, sn);
                            float raw_p = std::exp(sy - m) / (std::exp(sy - m) + std::exp(sn - m));
                            float p_found = std::min(below, CalibrateLfmFoundBoxes(raw_p));
                            below = p_found;
                            if (p_found < 0.48f) break;

                            float edges_f[4] = {0.0f, 0.0f, 0.0f, 0.0f};
                            for (int e_off = 0; e_off < 4; ++e_off) {
                                const float* erow = b_logits + static_cast<size_t>(bk * 5 + 1 + e_off) * 128000;
                                double scores_b[1000];
                                double mx_s = -1e18;
                                for (int k = 0; k < 1000; ++k) {
                                    double best_v = -1e9;
                                    for (int32_t tid : impl_->lfm_num_ids[k]) {
                                        if (tid >= 0 && tid < 128000) best_v = std::max(best_v, static_cast<double>(erow[tid]));
                                    }
                                    scores_b[k] = best_v;
                                    if (best_v > mx_s) mx_s = best_v;
                                }
                                double sum_exp = 0.0;
                                for (int k = 0; k < 1000; ++k) {
                                    scores_b[k] = std::exp(scores_b[k] - mx_s);
                                    sum_exp += scores_b[k];
                                }
                                double cum = 0.0;
                                int med_bin = 0;
                                for (int k = 0; k < 1000; ++k) {
                                    cum += scores_b[k] / std::max(1e-12, sum_exp);
                                    if (cum >= 0.5) { med_bin = k; break; }
                                }
                                edges_f[e_off] = static_cast<float>(med_bin) / 1000.0f;
                            }
                            float top_f = std::min(edges_f[0], edges_f[1]);
                            float bot_f = std::max(edges_f[0], edges_f[1]);
                            float left_f = std::min(edges_f[2], edges_f[3]);
                            float right_f = std::max(edges_f[2], edges_f[3]);
                            int bx = std::max(0, static_cast<int>(std::round(left_f * w)));
                            int by = std::max(0, static_cast<int>(std::round(top_f * h)));
                            int bw = std::min(w - bx, static_cast<int>(std::round((right_f - left_f) * w)));
                            int bh = std::min(h - by, static_cast<int>(std::round((bot_f - top_f) * h)));
                            if (bw >= 16 && bh >= 8 && bh <= std::max(96, static_cast<int>(h * 0.22))) {
                                PS_DeepScanHit hit{};
                                hit.id = "vbox_" + std::to_string(bk);
                                hit.x = bx; hit.y = by; hit.w = bw; hit.h = bh;
                                hit.text = "<LFM Visueller Name>";
                                hit.kind = "visual_box";
                                hit.prob = p_found;
                                rep.max_prob = std::max(rep.max_prob, p_found);
                                rep.results.push_back(hit);
                            }
                        }
                        rep.ok = true;
                        rep.used_d1_2b_onnx = true;
                        rep.model_label = "LiquidAI/d1-2B-ONNX (Nativ C++17 ORT CPU \u2022 0 Python)";
                    }
                    if (dec_b_val) ReleaseVal(dec_b_val);
                }
                if (full_v_val) ReleaseVal(full_v_val);
            }
            rep.fallback_ms = ms_since(t_fb);
        }
        if (v_out_val) ReleaseVal(v_out_val);
        if (is_cancelled()) rep.cancelled = true;
    }

    // 3. Zero-External-File Embedded C++17 Contrastive DeepScan Fallback (if d1-2B-ONNX folder is absent)
    if (!rep.ok && !rep.cancelled && opt.ask_names) {
        std::vector<int> seg_key(tokens.size(), 0);
        std::vector<char> ner_skip(tokens.size(), 0);
        for (size_t i = 0; i < tokens.size(); ++i) {
            seg_key[i] = tokens[i].block_id;
            if (IsInkToken(tokens[i])) ner_skip[i] = 1;
        }
        auto ner = impl_->ComputeDistilBertScores(tokens, ordered_lids, by_line, seg_key, ner_skip);
        bool ner_ok = !ner.empty();

        for (size_t idx = 0; idx < cands.size(); ++idx) {
            const auto& c = cands[idx];
            float p_sum = 0.0f, o_sum = 0.0f, l_sum = 0.0f;
            int cnt = 0;
            for (int ti : c.tok_indices) {
                if (ner_ok && ti >= 0 && ti < static_cast<int>(ner.size())) {
                    p_sum += ner[ti].per;
                    o_sum += ner[ti].org;
                    l_sum += ner[ti].loc;
                    ++cnt;
                }
            }
            float p_avg = (cnt > 0) ? (p_sum / cnt) : 0.35f;
            float ol_max = (cnt > 0) ? std::max(o_sum / cnt, l_sum / cnt) : 0.0f;
            float score = p_avg - 0.55f * ol_max;
            if (c.person_peers >= 2) score += 0.38f;
            else if (c.person_peers == 1) score += 0.24f;
            if (c.had_pref && c.tok_indices.size() >= 2) score += 0.22f;
            if (c.has_comma && c.tok_indices.size() == 2) score += 0.20f;
            if (c.kind == "review") score = std::max(score, 0.52f);
            float py = std::max(0.02f, std::min(0.98f, score));

            PS_DeepScanHit hit{};
            hit.id = c.id;
            hit.reg_idx = c.reg_idx;
            hit.x = c.x; hit.y = c.y; hit.w = c.w; hit.h = c.h;
            hit.text = c.text;
            hit.kind = c.kind;
            hit.prob = py;
            rep.max_prob = std::max(rep.max_prob, py);
            rep.results.push_back(hit);
        }
        rep.ok = true;
        rep.used_d1_2b_onnx = false;
        rep.model_label = "Eingebetteter C++17 Kontrastiv-Tiefenscan (0 Python)";
    }

    auto t1 = std::chrono::steady_clock::now();
    rep.elapsed_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return rep;
}

} // namespace privateshot
