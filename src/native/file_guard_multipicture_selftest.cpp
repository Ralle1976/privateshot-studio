// The file guard with files of several pictures (block P, docs/SPEC_WALL_GUARD.md):
// the count on files built in memory and on disk, then what the guard does with
// them. A file with several pictures is never replaced and never copied, because
// the guard reads the first picture only; a file with one picture still gets its copy.
// Run with: PrivateShot.exe --test-file-guard
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <objidl.h>
#include <shlwapi.h>
#include <gdiplus.h>

#include "file_guard.h"
#include "file_guard_multipicture_selftest_parts.h"
#include "image_decode_count.h"
#include "ui_strings.h"
#include "v2_ui.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace privateshot {
namespace guard {

namespace {

struct ComScope {
    HRESULT hr = E_FAIL;
    ComScope() : hr(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
    ~ComScope() {
        if (hr == S_OK || hr == S_FALSE) CoUninitialize();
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

bool WriteAll(const std::wstring& path, const std::vector<uint8_t>& bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return static_cast<bool>(out);
}

std::vector<uint8_t> ReadAll(const std::wstring& path) {
    std::ifstream in(path, std::ios::binary);
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

// Every file of a folder with its bytes: the proof that nothing was written.
std::map<std::wstring, std::vector<uint8_t>> ReadDirectory(const std::wstring& dir) {
    std::map<std::wstring, std::vector<uint8_t>> out;
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return out;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        out.emplace(fd.cFileName, ReadAll(dir + L"\\" + fd.cFileName));
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return out;
}

void RemoveTreeBestEffort(const std::wstring& dir) {
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            const std::wstring name = fd.cFileName;
            if (name == L"." || name == L"..") continue;
            const std::wstring full = dir + L"\\" + name;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                RemoveTreeBestEffort(full);
            } else {
                DeleteFileW(full.c_str());
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(dir.c_str());
}

} // namespace

int RunFileGuardPictureCountSelfTest() {
    ComScope com;
    EnsureGdiplusStarted();
    int failures = selftest::RunPictureCountTests();
    auto Check = [&](bool ok, const char* what) { selftest::Check(ok, what, failures); };

    wchar_t prev_heur[MAX_PATH * 2] = {0};
    const DWORD prev_heur_len = GetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", prev_heur, MAX_PATH * 2);
    wchar_t tmp_base[MAX_PATH + 1] = {0};
    if (GetTempPathW(MAX_PATH + 1, tmp_base) == 0) {
        std::cerr << "[FAIL] P GetTempPathW failed.\n";
        return 1;
    }
    const std::wstring root = std::wstring(tmp_base) + L"ps_guard_pictures_" + std::to_wstring(GetCurrentProcessId()) + L"_" +
                              std::to_wstring(GetTickCount64());
    const std::wstring vault = root + L"\\vault";
    CreateDirectoryW(root.c_str(), nullptr);
    CreateDirectoryW(vault.c_str(), nullptr);
    SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", (root + L"\\heuristics.json").c_str());
    auto finish = [&](int code) -> int {
        if (prev_heur_len > 0) {
            SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", prev_heur);
        } else {
            SetEnvironmentVariableW(L"PRIVATESHOT_HEURISTICS_PATH", nullptr);
        }
        RemoveTreeBestEffort(root);
        return code;
    };

    // A test document like the one the guard's own self-test draws: a name, an IBAN, an e-mail address.
    const int w = 960, h = 380;
    std::vector<uint8_t> bgra(static_cast<size_t>(w) * h * 4u, 255);
    {
        Gdiplus::Bitmap bmp(w, h, w * 4, PixelFormat32bppARGB, bgra.data());
        Gdiplus::Graphics g(&bmp);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
        g.Clear(Gdiplus::Color(255, 255, 255, 255));
        Gdiplus::FontFamily fam_segoe(L"Segoe UI");
        const Gdiplus::FontFamily* fam = fam_segoe.IsAvailable() ? &fam_segoe : Gdiplus::FontFamily::GenericSansSerif();
        Gdiplus::Font f_body(fam, 20.0f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::SolidBrush black(Gdiplus::Color(255, 0, 0, 0));
        g.DrawString(L"Synthetischer Testbeleg (Keine Echtdaten)", -1, &f_body, Gdiplus::PointF(48.0f, 44.0f), &black);
        g.DrawString(L"Kontakt: Markus Weber", -1, &f_body, Gdiplus::PointF(48.0f, 108.0f), &black);
        g.DrawString(L"IBAN: DE89370400440532013000", -1, &f_body, Gdiplus::PointF(48.0f, 158.0f), &black);
        g.DrawString(L"E-Mail: markus.weber@beispiel-firma.de", -1, &f_body, Gdiplus::PointF(48.0f, 208.0f), &black);
        g.Flush(Gdiplus::FlushIntentionSync);
    }
    const std::wstring single_path = vault + L"\\ein_bild.png";
    const std::wstring three_path = vault + L"\\drei_bilder.png";
    const std::wstring unknown_path = vault + L"\\unbekannt.png";
    if (!v2::SaveBgraToPng(bgra, w, h, single_path)) {
        std::cerr << "[FAIL] P could not write the still picture.\n";
        return finish(1);
    }
    const std::vector<uint8_t> still = ReadAll(single_path);
    std::vector<uint8_t> gif = selftest::GifHeader();
    for (int i = 0; i < 3; ++i) selftest::GifImage(gif);
    gif.push_back(0x3B);
    if (!WriteAll(three_path, selftest::AsAnimation(still, 3)) || !WriteAll(unknown_path, selftest::AsAnimation(still, 0)) ||
        !WriteAll(root + L"\\als_png_benannt.png", gif)) {
        std::cerr << "[FAIL] P could not write the picture files.\n";
        return finish(1);
    }
    pictures::Count from_file;
    Check(pictures::CountPicturesInFile(three_path, from_file) && from_file.total == 3, "pictures: the file on disk counts three");
    Check(pictures::CountPicturesInFile(unknown_path, from_file) && from_file.is_image && from_file.total == 0,
          "pictures: the file with a count of zero is not determinable");
    Check(pictures::CountPicturesInFile(single_path, from_file) && from_file.IsSingle(), "pictures: the still picture is one");
    Check(pictures::CountPicturesInFile(root + L"\\als_png_benannt.png", from_file) && from_file.total == 3,
          "content not name: a GIF that is named .png counts three pictures");

    InferenceEngine eng;
    if (!eng.InitializeFromEmbeddedResources(4, false)) {
        std::cerr << "[FAIL] P InferenceEngine failed to initialize.\n";
        return finish(1);
    }
    HWND msg_hwnd = CreateWindowExW(0, L"STATIC", L"PSGuardPicturesSink", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr,
                                    GetModuleHandleW(nullptr), nullptr);
    {
        FileGuardController ctrl;
        ctrl.Initialize(&eng, msg_hwnd, WM_APP + 46, PS_CAT_ALL);
        ctrl.StartScanSingleFolder(vault);
        const auto scan_t0 = std::chrono::steady_clock::now();
        while (ctrl.GetProgress().scanning && selftest::MillisSince(scan_t0) < 120000) Sleep(25);
        const std::vector<GuardFinding> findings = ctrl.GetFindingsSnapshot();
        bool each_found = findings.size() == 3;
        for (const GuardFinding& f : findings) each_found = each_found && f.total_redact > 0;
        Check(each_found, "scan: three files, each with a finding");

        auto uid_of = [&](const wchar_t* name) -> uint64_t {
            for (const GuardFinding& f : findings) {
                const std::wstring n = name;
                if (f.file_path.size() >= n.size() && f.file_path.compare(f.file_path.size() - n.size(), n.size(), n) == 0) return f.uid;
            }
            return 0;
        };
        const auto before = ReadDirectory(vault);
        Check(before.size() == 3, "no copy: the folder holds the three files before anything is written");

        for (const GuardReplaceMode mode : {GuardReplaceMode::COPY_BESIDE, GuardReplaceMode::REPLACE_ORIGINAL}) {
            ctrl.SetReplaceMode(mode);
            const char* how = mode == GuardReplaceMode::COPY_BESIDE ? "copy" : "replace";
            std::printf("[INFO] P mode %s\n", how);
            for (const wchar_t* name : {L"drei_bilder.png", L"unbekannt.png"}) {
                std::wstring res, err;
                const bool ok = ctrl.RedactAndReplaceFinding(uid_of(name), -1, nullptr, false, res, err);
                Check(!ok && res.empty(), "refused: nothing written, no path returned");
                Check(err.find(name[0] == L'd' ? L"3 Bilder" : L"nicht bestimmbar") != std::wstring::npos,
                      "refused: the catalog names the reason");
            }
            // The editor's way: regions handed over for page 0.
            std::vector<PS_Region> regions;
            std::wstring res, err;
            Check(!ctrl.RedactAndReplaceFinding(uid_of(L"drei_bilder.png"), 0, &regions, false, res, err) && res.empty(),
                  "refused: the editor's way too");
        }
        Check(ReadDirectory(vault) == before, "bytes before = bytes after: no copy, no temp file, the originals untouched");

        ctrl.SetReplaceMode(GuardReplaceMode::COPY_BESIDE);
        std::wstring res, err;
        const bool control_ok = ctrl.RedactAndReplaceFinding(uid_of(L"ein_bild.png"), -1, nullptr, false, res, err);
        Check(control_ok && !res.empty(), "control: a file with one picture gets its copy");
        Check(ReadDirectory(vault).size() == before.size() + 1, "control: exactly one new file in the folder");
        ctrl.Shutdown();
    }
    if (msg_hwnd) DestroyWindow(msg_hwnd);

    // Over the limit of the counter no number is read, only the signature: an image without a
    // number never passes as one picture. The size comes from the end of the file, nothing is written.
    auto over_limit = [&](const wchar_t* name, const uint8_t* head) {
        const std::wstring path = root + L"\\" + name;
        HANDLE h = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        bool made = h != INVALID_HANDLE_VALUE;
        if (made) {
            DWORD wrote = 0;
            WriteFile(h, head, 12, &wrote, nullptr);
            LARGE_INTEGER at{};
            at.QuadPart = 512LL * 1024 * 1024 + 1;
            made = SetFilePointerEx(h, at, nullptr, FILE_BEGIN) && SetEndOfFile(h) && wrote == 12;
            CloseHandle(h);
        }
        selftest::Check(made, "over the limit: the file is made", failures);
        return path;
    };
    const uint8_t tiff_head[12] = {'I', 'I', 42, 0, 8, 0, 0, 0, 0, 0, 0, 0};
    const uint8_t other_head[12] = {'P', 'K', 3, 4, 0, 0, 0, 0, 0, 0, 0, 0};
    pictures::Count big;
    Check(pictures::CountPicturesInFile(over_limit(L"gross.tif", tiff_head), big) && big.is_image && big.total == 0 && !big.IsSingle(),
          "over the limit: an image keeps no number and is never one picture");
    Check(pictures::RefusalText(big).find(L"nicht bestimmbar") != std::wstring::npos,
          "over the limit: the refusal names the unknown number");
    Check(pictures::CountPicturesInFile(over_limit(L"gross.bin", other_head), big) && !big.is_image,
          "over the limit: a file without an image signature is not an image");

    Check(ui::Str(ui::UiKey::GuardMultiPictureCount, ui::Num(3)).find(L"3 Bilder") != std::wstring::npos,
          "catalog: the count names the number");
    Check(!ui::Str(ui::UiKey::GuardMultiPictureUnknown).empty() && !ui::Str(ui::UiKey::GuardMultiPictureTitle).empty(),
          "catalog: the unknown number and the title have their text");
    std::printf("[%s] P picture count: %d checks failed\n", failures == 0 ? "PASS" : "FAIL", failures);
    return finish(failures == 0 ? 0 : 1);
}

} // namespace guard
} // namespace privateshot
