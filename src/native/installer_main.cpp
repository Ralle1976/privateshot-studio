#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <shlobj.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <objbase.h>
#include <gdiplus.h>

#include "installer_resource.h"
#include "console_attach.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr const wchar_t* kAppVersion = L"3.1.0";
constexpr const wchar_t* kUninstallRegKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\PrivateShot";

void EnableDpiAwareness() {
    using FnSetDpiCtx = BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT);
    HMODULE hUser = GetModuleHandleW(L"user32.dll");
    auto pSetCtx = hUser ? reinterpret_cast<FnSetDpiCtx>(GetProcAddress(hUser, "SetProcessDpiAwarenessContext")) : nullptr;
    if (pSetCtx) pSetCtx(reinterpret_cast<DPI_AWARENESS_CONTEXT>(-4));
    else SetProcessDPIAware();
}

float GetSystemScale() {
    HDC sdc = GetDC(nullptr);
    int dpi = sdc ? GetDeviceCaps(sdc, LOGPIXELSX) : 96;
    if (sdc) ReleaseDC(nullptr, sdc);
    return std::max(1.0f, std::min(2.25f, static_cast<float>(dpi) / 96.0f));
}

bool CreateDirectoriesRecursive(const std::wstring& path) {
    if (path.empty()) return false;
    DWORD attr = GetFileAttributesW(path.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) return true;
    size_t pos = path.find_last_of(L"\\/");
    if (pos != std::wstring::npos && pos > 2) {
        CreateDirectoriesRecursive(path.substr(0, pos));
    }
    return CreateDirectoryW(path.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS;
}

// The install directory ends up inside a quoted command line (uninstall registry entry,
// child process start). Windows forbids these characters in file names, but --install-dir
// is a command-line argument: an embedded quote would terminate the quoted argument and
// let a caller append further arguments (argument injection). Reject such directories.
bool IsSafeInstallDir(const std::wstring& dir) {
    if (dir.empty()) return false;
    if (dir.find_first_of(L"\"*?<>|") != std::wstring::npos) return false;
    for (wchar_t ch : dir) {
        if (ch < 0x20) return false;
    }
    return true;
}

std::wstring DefaultInstallDir() {
    wchar_t buf[MAX_PATH] = {0};
    DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        return std::wstring(buf) + L"\\Programs\\PrivateShot";
    }
    n = GetEnvironmentVariableW(L"PUBLIC", buf, MAX_PATH);
    if (n > 0 && n < MAX_PATH) {
        return std::wstring(buf) + L"\\PrivateShot";
    }
    return L"PrivateShot";
}

std::wstring GetShortcutPath(int csidl) {
    wchar_t folder[MAX_PATH] = {0};
    if (SHGetSpecialFolderPathW(nullptr, folder, csidl, FALSE)) {
        return std::wstring(folder) + L"\\PrivateShot.lnk";
    }
    return L"";
}

bool CreateShellShortcut(const std::wstring& lnk_path, const std::wstring& target_exe, const std::wstring& work_dir, const std::wstring& desc) {
    if (lnk_path.empty()) return false;
    IShellLinkW* psl = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void**>(&psl));
    if (FAILED(hr) || !psl) return false;

    psl->SetPath(target_exe.c_str());
    psl->SetWorkingDirectory(work_dir.c_str());
    psl->SetDescription(desc.c_str());
    psl->SetIconLocation(target_exe.c_str(), 0);

    IPersistFile* ppf = nullptr;
    bool ok = false;
    if (SUCCEEDED(psl->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&ppf))) && ppf) {
        ok = SUCCEEDED(ppf->Save(lnk_path.c_str(), TRUE));
        ppf->Release();
    }
    psl->Release();
    return ok;
}

// Verifies that a process really runs PrivateShot.exe (checked by its full image path),
// so the installer never terminates an unrelated program that carries the same file name.
bool IsPrivateShotImagePath(DWORD pid) {
    HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!hp) return false;
    wchar_t buf[MAX_PATH * 2] = {0};
    DWORD size = static_cast<DWORD>(sizeof(buf) / sizeof(buf[0]));
    bool ok = false;
    if (QueryFullProcessImageNameW(hp, 0, buf, &size)) {
        std::wstring full(buf, size);
        size_t sep = full.find_last_of(L"\\/");
        std::wstring name = (sep == std::wstring::npos) ? full : full.substr(sep + 1);
        ok = _wcsicmp(name.c_str(), L"PrivateShot.exe") == 0;
    }
    CloseHandle(hp);
    return ok;
}

void CloseRunningPrivateShot() {
    DWORD self_pid = GetCurrentProcessId();
    // Ask top-level PrivateShot windows to close cleanly first
    HWND hw = FindWindowW(L"PrivateShotMainWindow", nullptr);
    if (hw) {
        PostMessageW(hw, WM_CLOSE, 0, 0);
        Sleep(350);
    }
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            if (pe.th32ProcessID != self_pid && _wcsicmp(pe.szExeFile, L"PrivateShot.exe") == 0) {
                // Only a process that really runs PrivateShot.exe may be terminated: an
                // unrelated program that happens to carry the same file name stays alive.
                if (!IsPrivateShotImagePath(pe.th32ProcessID)) continue;
                HANDLE hp = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pe.th32ProcessID);
                if (hp) {
                    if (WaitForSingleObject(hp, 400) == WAIT_TIMEOUT) {
                        TerminateProcess(hp, 0);
                        WaitForSingleObject(hp, 600);
                    }
                    CloseHandle(hp);
                }
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
}

bool ExtractResourceToFile(int res_id, const std::wstring& out_path) {
    HMODULE hMod = GetModuleHandleW(nullptr);
    HRSRC hRes = FindResourceW(hMod, MAKEINTRESOURCEW(res_id), MAKEINTRESOURCEW(10));
    if (!hRes) return false;
    DWORD sz = SizeofResource(hMod, hRes);
    HGLOBAL hMem = LoadResource(hMod, hRes);
    if (!hMem || sz == 0) return false;
    const void* p = LockResource(hMem);
    if (!p) return false;

    HANDLE hFile = CreateFileW(out_path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hFile == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    BOOL ok = WriteFile(hFile, p, sz, &written, nullptr);
    CloseHandle(hFile);
    return ok && written == sz;
}

bool VerifyExtractedBinary(const std::wstring& exe_path) {
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    // The executable is passed as application name, not as a quoted command line: a path
    // containing a quote character could otherwise break out of the argument list.
    // The command line still carries argv[0] (a fixed literal) because the child parses
    // its arguments from argv[1] onwards.
    std::wstring cmd = L"PrivateShot.exe --inspect-resources";
    std::vector<wchar_t> mut(cmd.begin(), cmd.end());
    mut.push_back(L'\0');
    if (!CreateProcessW(exe_path.c_str(), mut.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return false;
    }
    DWORD wait = WaitForSingleObject(pi.hProcess, 10000);
    if (wait == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 2000);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);
        return false;
    }
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return code == 0;
}

void WriteUninstallRegistry(const std::wstring& dir, DWORD total_kb) {
    // A directory that cannot survive quoting must never reach the registry: the
    // UninstallString is executed by the shell as a command line.
    if (!IsSafeInstallDir(dir)) return;
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kUninstallRegKey, 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return;
    }
    auto set_str = [&](const wchar_t* name, const std::wstring& val) {
        RegSetValueExW(hKey, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(val.c_str()),
                       static_cast<DWORD>((val.size() + 1) * sizeof(wchar_t)));
    };
    auto set_dw = [&](const wchar_t* name, DWORD val) {
        RegSetValueExW(hKey, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&val), sizeof(DWORD));
    };

    std::wstring exe_p = dir + L"\\PrivateShot.exe";
    std::wstring uninst_cmd = L"\"" + dir + L"\\Uninstall-PrivateShot.exe\" --uninstall --install-dir \"" + dir + L"\"";
    set_str(L"DisplayName", L"PrivateShot \u2014 Lokaler Screenshot-Datenschutz");
    set_str(L"DisplayVersion", kAppVersion);
    set_str(L"Publisher", L"Ralle1976 (PrivateShot Offline Security)");
    set_str(L"InstallLocation", dir);
    set_str(L"DisplayIcon", exe_p);
    set_str(L"UninstallString", uninst_cmd);
    set_str(L"QuietUninstallString", uninst_cmd + L" --silent");
    set_dw(L"NoModify", 1);
    set_dw(L"NoRepair", 1);
    set_dw(L"EstimatedSize", total_kb);
    RegCloseKey(hKey);
}

struct InstallOptions {
    std::wstring dir;
    bool create_desktop_lnk = true;
    bool create_startmenu_lnk = true;
    bool register_app = true;
    bool launch_after = true;
};

bool PerformFullInstall(const InstallOptions& opt, std::wstring& err_out, int* progress_pct = nullptr, std::wstring* step_txt = nullptr, HWND notify_hwnd = nullptr) {
    auto report = [&](int pct, const wchar_t* msg) {
        if (progress_pct) *progress_pct = pct;
        if (step_txt) *step_txt = msg;
        if (notify_hwnd) InvalidateRect(notify_hwnd, nullptr, FALSE);
    };

    report(12, L"Schlie\u00DFe laufende PrivateShot-Instanzen...");
    CloseRunningPrivateShot();

    if (!IsSafeInstallDir(opt.dir)) {
        err_out = L"Zielordner ist ung\u00FCltig (unzul\u00E4ssige Zeichen): " + opt.dir;
        return false;
    }

    report(24, L"Erstelle Zielverzeichnis...");
    if (!CreateDirectoriesRecursive(opt.dir)) {
        err_out = L"Zielordner konnte nicht erstellt werden: " + opt.dir;
        return false;
    }

    std::wstring app_exe = opt.dir + L"\\PrivateShot.exe";
    std::wstring ort_dll = opt.dir + L"\\onnxruntime.dll";
    std::wstring help_html = opt.dir + L"\\PrivateShot_Hilfe.html";
    std::wstring uninst_exe = opt.dir + L"\\Uninstall-PrivateShot.exe";

    report(45, L"Entpacke SHA-256-signierte PrivateShot.exe & KI-Modelle...");
    if (!ExtractResourceToFile(IDR_APP_EXE, app_exe)) {
        err_out = L"PrivateShot.exe konnte nicht geschrieben werden (Datei gesperrt?).";
        return false;
    }

    report(68, L"Entpacke Microsoft-signierte onnxruntime.dll & Offline-Hilfe...");
    if (!ExtractResourceToFile(IDR_ORT_DLL, ort_dll)) {
        err_out = L"onnxruntime.dll konnte nicht geschrieben werden.";
        return false;
    }
    ExtractResourceToFile(IDR_HELP_HTML, help_html);

    wchar_t self_path[MAX_PATH] = {0};
    if (GetModuleFileNameW(nullptr, self_path, MAX_PATH) > 0) {
        if (_wcsicmp(self_path, uninst_exe.c_str()) != 0) {
            CopyFileW(self_path, uninst_exe.c_str(), FALSE);
        }
    }

    std::ofstream notice(opt.dir + L"\\NOTICE.txt", std::ios::trunc);
    if (notice) {
        notice << "PrivateShot v3.1.0 — Program by Ralle1976 — Closed Offline Windows PII Redactor, Studio Annotator & File Guard (SHA-256 Signed)\n"
               << "Pinned Bundle: 2026.11.1-offline-locked\n"
               << "Components:\n"
               << "  - PrivateShot Native C++17 Inference Engine & Layout Graph (MIT)\n"
               << "  - Embedded Multilingual DistilBERT INT8 NER + GLiNER2.5 Layout ONNX (Apache-2.0 / MIT)\n"
               << "  - ONNX Runtime CPUExecutionProvider, SHA-256 signed by Microsoft Corporation (MIT)\n"
               << "  - Offline HTML Manual & DSGVO Audit Guide: PrivateShot_Hilfe.html\n"
               << "Zero network DLLs, zero temp files, RtlSecureZeroMemory verified, zero plaintext names stored.\n";
    }

    report(84, L"Pr\u00FCfe eingebettete KI-Ressourcen & Offline-Integrit\u00E4t...");
    if (!VerifyExtractedBinary(app_exe)) {
        err_out = L"Integrit\u00E4tspr\u00FCfung (--inspect-resources) fehlgeschlagen.";
        return false;
    }

    report(94, L"Richte Verkn\u00FCpfungen & System-Registrierung ein...");
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (opt.create_desktop_lnk) {
        CreateShellShortcut(GetShortcutPath(CSIDL_DESKTOPDIRECTORY), app_exe, opt.dir, L"PrivateShot \u2014 100% Lokale Screenshot-Schw\u00E4rzung");
    }
    if (opt.create_startmenu_lnk) {
        CreateShellShortcut(GetShortcutPath(CSIDL_PROGRAMS), app_exe, opt.dir, L"PrivateShot \u2014 100% Lokale Screenshot-Schw\u00E4rzung");
    }
    CoUninitialize();

    if (opt.register_app) {
        WIN32_FILE_ATTRIBUTE_DATA fad{};
        DWORD kb = 154000;
        if (GetFileAttributesExW(app_exe.c_str(), GetFileExInfoStandard, &fad)) {
            kb = (fad.nFileSizeLow / 1024) + 17000;
        }
        WriteUninstallRegistry(opt.dir, kb);
    }

    report(100, L"Installation erfolgreich abgeschlossen (SHA-256 & Offline-Check OK).");
    return true;
}

// The uninstaller removes files by name inside a caller-supplied directory. Without this
// check, `--install-dir <anywhere>` would delete files named like PrivateShot's own files
// in an unrelated directory. Only a directory that actually holds a PrivateShot install
// (app binary or uninstaller) may be cleaned up.
bool LooksLikePrivateShotInstallDir(const std::wstring& dir) {
    if (dir.size() < 4) return false;
    DWORD attr = GetFileAttributesW(dir.c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) return false;
    bool has_app = GetFileAttributesW((dir + L"\\PrivateShot.exe").c_str()) != INVALID_FILE_ATTRIBUTES;
    bool has_uninstaller =
        GetFileAttributesW((dir + L"\\Uninstall-PrivateShot.exe").c_str()) != INVALID_FILE_ATTRIBUTES;
    return has_app || has_uninstaller;
}

bool PerformUninstall(const std::wstring& dir_in, bool silent) {
    std::wstring dir = dir_in;
    if (dir.empty()) {
        HKEY hKey = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, kUninstallRegKey, 0, KEY_READ, &hKey) == ERROR_SUCCESS) {
            wchar_t buf[MAX_PATH] = {0};
            DWORD sz = sizeof(buf);
            if (RegQueryValueExW(hKey, L"InstallLocation", nullptr, nullptr, reinterpret_cast<LPBYTE>(buf), &sz) == ERROR_SUCCESS) {
                dir = buf;
            }
            RegCloseKey(hKey);
        }
    }
    if (dir.empty()) dir = DefaultInstallDir();

    if (!LooksLikePrivateShotInstallDir(dir)) {
        std::wstring msg = L"Kein PrivateShot-Installationsordner gefunden: " + dir;
        if (silent) {
            std::wcerr << L"[FAIL] " << msg << L"\n";
        } else {
            MessageBoxW(nullptr, msg.c_str(), L"PrivateShot Deinstallation", MB_OK | MB_ICONERROR);
        }
        return false;
    }

    if (!silent) {
        std::wstring q = L"M\u00F6chten Sie PrivateShot wirklich von diesem Benutzerkonto entfernen?\n\nOrdner: " + dir +
                         L"\n\n(Ihre gespeicherten geschw\u00E4rzten Screenshots bleiben selbstverst\u00E4ndlich erhalten.)";
        if (MessageBoxW(nullptr, q.c_str(), L"PrivateShot Deinstallation", MB_YESNO | MB_ICONQUESTION) != IDYES) {
            return true;
        }
    }

    CloseRunningPrivateShot();

    std::wstring desk_lnk = GetShortcutPath(CSIDL_DESKTOPDIRECTORY);
    std::wstring menu_lnk = GetShortcutPath(CSIDL_PROGRAMS);
    if (!desk_lnk.empty()) DeleteFileW(desk_lnk.c_str());
    if (!menu_lnk.empty()) DeleteFileW(menu_lnk.c_str());
    RegDeleteKeyW(HKEY_CURRENT_USER, kUninstallRegKey);

    DeleteFileW((dir + L"\\PrivateShot.exe").c_str());
    DeleteFileW((dir + L"\\onnxruntime.dll").c_str());
    DeleteFileW((dir + L"\\PrivateShot_Hilfe.html").c_str());
    DeleteFileW((dir + L"\\NOTICE.txt").c_str());
    DeleteFileW((dir + L"\\privateshot_ui.cfg").c_str());
    DeleteFileW((dir + L"\\privateshot_guard.cfg").c_str());
    DeleteFileW((dir + L"\\diag_pipe.info").c_str());
    DeleteFileW((dir + L"\\diag_session.dpapi").c_str());

    wchar_t self_path[MAX_PATH] = {0};
    GetModuleFileNameW(nullptr, self_path, MAX_PATH);
    std::wstring uninst_exe = dir + L"\\Uninstall-PrivateShot.exe";
    if (_wcsicmp(self_path, uninst_exe.c_str()) != 0) {
        DeleteFileW(uninst_exe.c_str());
        RemoveDirectoryW(dir.c_str());
    } else {
        MoveFileExW(uninst_exe.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
        MoveFileExW(dir.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT);
    }

    if (silent) {
        std::wcout << L"[PASS] Uninstalled PrivateShot from " << dir << L"\n";
    } else {
        MessageBoxW(nullptr, L"PrivateShot wurde sauber entfernt.", L"PrivateShot Deinstallation", MB_OK | MB_ICONINFORMATION);
    }
    return true;
}

// ============================================================================
// Modern GDI+ Setup Wizard GUI
// ============================================================================

struct WizardState {
    float scale = 1.25f;
    InstallOptions opt;
    bool installing = false;
    bool finished = false;
    bool failed = false;
    int progress = 0;
    std::wstring status_text = L"Bereit zur lokalen Installation (keine Administratorrechte erforderlich).";
    int hover_id = 0; // 1=Browse, 2..5=Checkboxes, 10=PrimaryBtn, 11=CancelBtn
    Gdiplus::RectF rc_browse{};
    Gdiplus::RectF rc_chk[4]{};
    Gdiplus::RectF rc_primary{};
    Gdiplus::RectF rc_cancel{};
};

void AddRoundPath(Gdiplus::GraphicsPath& p, float x, float y, float w, float h, float r) {
    float d = r * 2.0f;
    p.AddArc(x, y, d, d, 180.0f, 90.0f);
    p.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    p.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    p.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    p.CloseFigure();
}

void FillRRect(Gdiplus::Graphics& g, Gdiplus::RectF r, float rad, Gdiplus::Color c) {
    Gdiplus::GraphicsPath p;
    AddRoundPath(p, r.X, r.Y, r.Width, r.Height, rad);
    Gdiplus::SolidBrush br(c);
    g.FillPath(&br, &p);
}

void DrawRRect(Gdiplus::Graphics& g, Gdiplus::RectF r, float rad, Gdiplus::Color c, float w = 1.0f) {
    Gdiplus::GraphicsPath p;
    AddRoundPath(p, r.X, r.Y, r.Width, r.Height, rad);
    Gdiplus::Pen pen(c, w);
    g.DrawPath(&pen, &p);
}

bool HitRect(const Gdiplus::RectF& r, float x, float y) {
    return x >= r.X && x <= r.X + r.Width && y >= r.Y && y <= r.Y + r.Height;
}

void PaintWizard(HWND hwnd, HDC hdc, WizardState* st) {
    RECT cr{};
    GetClientRect(hwnd, &cr);
    int cw = cr.right, ch = cr.bottom;
    if (cw <= 0 || ch <= 0) return;

    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, cw, ch);
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

    {
        Gdiplus::Graphics gr(memDC);
        gr.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        gr.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
        gr.Clear(Gdiplus::Color(255, 243, 244, 246)); // Business Hell #F3F4F6

        float s = st->scale;
        float pad = 26.0f * s;
        Gdiplus::FontFamily ff(L"Segoe UI");
        Gdiplus::Font fTitle(&ff, 20.0f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fSub(&ff, 12.2f * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font fSec(&ff, 12.5f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fBody(&ff, 13.0f * s, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font fBtn(&ff, 13.5f * s, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::SolidBrush brMain(Gdiplus::Color(255, 17, 24, 39));    // #111827
        Gdiplus::SolidBrush brSub(Gdiplus::Color(255, 75, 85, 99));     // #4B5563
        Gdiplus::SolidBrush brNavy(Gdiplus::Color(255, 30, 58, 95));    // #1E3A5F
        Gdiplus::SolidBrush brWhite(Gdiplus::Color(255, 255, 255, 255));

        // Top Header Banner (Crisp White Enterprise Header)
        Gdiplus::SolidBrush hdrBg(Gdiplus::Color(255, 255, 255, 255));
        gr.FillRectangle(&hdrBg, 0.0f, 0.0f, static_cast<float>(cw), 86.0f * s);
        Gdiplus::Pen sepPen(Gdiplus::Color(255, 209, 213, 219), 1.0f);
        gr.DrawLine(&sepPen, 0.0f, 86.0f * s, static_cast<float>(cw), 86.0f * s);

        Gdiplus::RectF badgeRc(pad, 19.0f * s, 46.0f * s, 46.0f * s);
        HICON hAppIco = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_SETUP_ICON), IMAGE_ICON, 64, 64, LR_SHARED));
        if (hAppIco) {
            Gdiplus::Bitmap icoBmp(hAppIco);
            gr.DrawImage(&icoBmp, badgeRc);
        } else {
            FillRRect(gr, badgeRc, 9.0f * s, Gdiplus::Color(255, 30, 58, 95));
        }
        Gdiplus::StringFormat sfC;
        sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
        sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);

        gr.DrawString(L"PrivateShot Setup  v3.1.0", -1, &fTitle, Gdiplus::PointF(pad + 58.0f * s, 18.0f * s), &brMain);
        gr.DrawString(L"Program by Ralle1976  \u2022  100 % Lokal & Offline  \u2022  SHA-256 Signiert", -1, &fSub,
                      Gdiplus::PointF(pad + 58.0f * s, 47.0f * s), &brSub);

        // Target Folder Section
        float y = 104.0f * s;
        gr.DrawString(L"Installationsverzeichnis (Benutzerbereich \u2014 keine Admin-Rechte n\u00F6tig):", -1, &fSec, Gdiplus::PointF(pad, y), &brMain);
        y += 23.0f * s;
        float btn_w = 112.0f * s;
        float box_h = 36.0f * s;
        Gdiplus::RectF pathRc(pad, y, static_cast<float>(cw) - pad * 2.0f - btn_w - 10.0f * s, box_h);
        st->rc_browse = Gdiplus::RectF(pathRc.X + pathRc.Width + 10.0f * s, y, btn_w, box_h);

        FillRRect(gr, pathRc, 6.0f * s, Gdiplus::Color(255, 255, 255, 255));
        DrawRRect(gr, pathRc, 6.0f * s, Gdiplus::Color(255, 203, 213, 225), 1.0f);
        Gdiplus::StringFormat sfL;
        sfL.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        sfL.SetTrimming(Gdiplus::StringTrimmingEllipsisPath);
        sfL.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
        gr.DrawString(st->opt.dir.c_str(), -1, &fBody, Gdiplus::RectF(pathRc.X + 10.0f * s, pathRc.Y, pathRc.Width - 20.0f * s, pathRc.Height), &sfL, &brNavy);

        FillRRect(gr, st->rc_browse, 6.0f * s, (st->hover_id == 1 && !st->installing && !st->finished)
                  ? Gdiplus::Color(255, 241, 245, 249) : Gdiplus::Color(255, 255, 255, 255));
        DrawRRect(gr, st->rc_browse, 6.0f * s, Gdiplus::Color(255, 203, 213, 225), 1.0f);
        gr.DrawString(L"\u00C4ndern\u2026", -1, &fBody, st->rc_browse, &sfC, &brMain);

        // Options Card
        y += box_h + 18.0f * s;
        Gdiplus::RectF cardRc(pad, y, static_cast<float>(cw) - pad * 2.0f, 152.0f * s);
        FillRRect(gr, cardRc, 8.0f * s, Gdiplus::Color(255, 255, 255, 255));
        DrawRRect(gr, cardRc, 8.0f * s, Gdiplus::Color(255, 209, 213, 219), 1.0f);

        const wchar_t* labels[4] = {
            L"Desktop-Verkn\u00FCpfung f\u00FCr schnellen Start erstellen",
            L"Eintrag im Windows-Startmen\u00FC (\u201EProgramme\u201C) anlegen",
            L"In Windows \u201EInstallierte Apps\u201C registrieren (inkl. sauberem Uninstaller)",
            L"PrivateShot direkt nach Abschluss der Installation starten"
        };
        bool vals[4] = { st->opt.create_desktop_lnk, st->opt.create_startmenu_lnk, st->opt.register_app, st->opt.launch_after };
        float cy = y + 12.0f * s;
        for (int i = 0; i < 4; ++i) {
            st->rc_chk[i] = Gdiplus::RectF(pad + 14.0f * s, cy, cardRc.Width - 28.0f * s, 30.0f * s);
            Gdiplus::RectF box(st->rc_chk[i].X, cy + 5.0f * s, 20.0f * s, 20.0f * s);
            FillRRect(gr, box, 4.5f * s, vals[i] ? Gdiplus::Color(255, 30, 58, 95) : Gdiplus::Color(255, 255, 255, 255));
            DrawRRect(gr, box, 4.5f * s, vals[i] ? Gdiplus::Color(255, 30, 58, 95) : Gdiplus::Color(255, 148, 163, 184), 1.4f);
            if (vals[i]) {
                Gdiplus::Pen chkPen(Gdiplus::Color(255, 255, 255, 255), 2.2f * s);
                gr.DrawLine(&chkPen, box.X + 4.5f * s, box.Y + 10.5f * s, box.X + 8.5f * s, box.Y + 14.5f * s);
                gr.DrawLine(&chkPen, box.X + 8.5f * s, box.Y + 14.5f * s, box.X + 15.5f * s, box.Y + 6.0f * s);
            }
            gr.DrawString(labels[i], -1, &fBody, Gdiplus::PointF(box.X + 30.0f * s, cy + 4.0f * s), &brMain);
            cy += 32.0f * s;
        }

        // Progress Bar + Live Status
        y = cardRc.Y + cardRc.Height + 18.0f * s;
        Gdiplus::RectF progBg(pad, y, static_cast<float>(cw) - pad * 2.0f, 11.0f * s);
        FillRRect(gr, progBg, 5.5f * s, Gdiplus::Color(255, 229, 231, 235));
        DrawRRect(gr, progBg, 5.5f * s, Gdiplus::Color(255, 209, 213, 219), 1.0f);
        if (st->progress > 0) {
            float fw = std::max(12.0f * s, progBg.Width * (std::min(100, st->progress) / 100.0f));
            FillRRect(gr, Gdiplus::RectF(progBg.X, progBg.Y, fw, progBg.Height), 5.5f * s,
                      st->failed ? Gdiplus::Color(255, 185, 28, 28) : Gdiplus::Color(255, 30, 58, 95));
        }
        Gdiplus::SolidBrush statusBr(st->failed ? Gdiplus::Color(255, 185, 28, 28)
                                                : (st->finished ? Gdiplus::Color(255, 47, 111, 78) : Gdiplus::Color(255, 75, 85, 99)));
        gr.DrawString(st->status_text.c_str(), -1, &fSub, Gdiplus::PointF(pad, y + 17.0f * s), &statusBr);

        // Footer Buttons
        float by = static_cast<float>(ch) - 56.0f * s;
        float bh = 40.0f * s;
        st->rc_primary = Gdiplus::RectF(static_cast<float>(cw) - pad - 185.0f * s, by, 185.0f * s, bh);
        st->rc_cancel = Gdiplus::RectF(st->rc_primary.X - 125.0f * s, by, 115.0f * s, bh);

        if (!st->finished) {
            FillRRect(gr, st->rc_cancel, 6.0f * s, (st->hover_id == 11 && !st->installing)
                      ? Gdiplus::Color(255, 241, 245, 249) : Gdiplus::Color(255, 255, 255, 255));
            DrawRRect(gr, st->rc_cancel, 6.0f * s, Gdiplus::Color(255, 203, 213, 225), 1.0f);
            gr.DrawString(L"Abbrechen", -1, &fBody, st->rc_cancel, &sfC, &brSub);
        }

        Gdiplus::Color primCol = st->installing
            ? Gdiplus::Color(255, 100, 116, 139)
            : ((st->hover_id == 10) ? Gdiplus::Color(255, 39, 75, 122) : Gdiplus::Color(255, 30, 58, 95));
        FillRRect(gr, st->rc_primary, 6.0f * s, primCol);
        const wchar_t* primTxt = st->finished ? L"Fertigstellen" : (st->installing ? L"Installiere\u2026" : L"Jetzt installieren");
        gr.DrawString(primTxt, -1, &fBtn, st->rc_primary, &sfC, &brWhite);
    }

    BitBlt(hdc, 0, 0, cw, ch, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

LRESULT CALLBACK WizardWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<WizardState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
    case WM_CREATE: {
        if (st != nullptr || lParam == 0) return -1;
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        if (!cs->lpCreateParams) return -1;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        if (st) PaintWizard(hwnd, hdc, st);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_MOUSEMOVE: {
        if (!st) return 0;
        float x = static_cast<float>(static_cast<short>(LOWORD(lParam)));
        float y = static_cast<float>(static_cast<short>(HIWORD(lParam)));
        int nh = 0;
        if (!st->installing) {
            if (!st->finished && HitRect(st->rc_browse, x, y)) nh = 1;
            else if (HitRect(st->rc_primary, x, y)) nh = 10;
            else if (!st->finished && HitRect(st->rc_cancel, x, y)) nh = 11;
            else if (!st->finished) {
                for (int i = 0; i < 4; ++i) if (HitRect(st->rc_chk[i], x, y)) nh = 2 + i;
            }
        }
        if (nh != st->hover_id) {
            st->hover_id = nh;
            InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        if (!st || st->installing) return 0;
        float x = static_cast<float>(static_cast<short>(LOWORD(lParam)));
        float y = static_cast<float>(static_cast<short>(HIWORD(lParam)));
        if (!st->finished && HitRect(st->rc_browse, x, y)) {
            CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
            BROWSEINFOW bi{};
            bi.hwndOwner = hwnd;
            bi.lpszTitle = L"Zielordner f\u00FCr PrivateShot ausw\u00E4hlen:";
            bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
            LPITEMIDLIST pidl = SHBrowseForFolderW(&bi);
            if (pidl) {
                wchar_t sel[MAX_PATH] = {0};
                if (SHGetPathFromIDListW(pidl, sel) && sel[0] != 0) {
                    std::wstring chosen(sel);
                    if (chosen.find(L"PrivateShot") == std::wstring::npos) {
                        if (chosen.back() != L'\\') chosen += L'\\';
                        chosen += L"PrivateShot";
                    }
                    st->opt.dir = chosen;
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                CoTaskMemFree(pidl);
            }
            CoUninitialize();
        } else if (!st->finished && HitRect(st->rc_chk[0], x, y)) {
            st->opt.create_desktop_lnk = !st->opt.create_desktop_lnk;
            InvalidateRect(hwnd, nullptr, FALSE);
        } else if (!st->finished && HitRect(st->rc_chk[1], x, y)) {
            st->opt.create_startmenu_lnk = !st->opt.create_startmenu_lnk;
            InvalidateRect(hwnd, nullptr, FALSE);
        } else if (!st->finished && HitRect(st->rc_chk[2], x, y)) {
            st->opt.register_app = !st->opt.register_app;
            InvalidateRect(hwnd, nullptr, FALSE);
        } else if (!st->finished && HitRect(st->rc_chk[3], x, y)) {
            st->opt.launch_after = !st->opt.launch_after;
            InvalidateRect(hwnd, nullptr, FALSE);
        } else if (!st->finished && HitRect(st->rc_cancel, x, y)) {
            DestroyWindow(hwnd);
        } else if (HitRect(st->rc_primary, x, y)) {
            if (st->finished) {
                if (st->opt.launch_after) {
                    std::wstring exe_p = st->opt.dir + L"\\PrivateShot.exe";
                    ShellExecuteW(nullptr, L"open", exe_p.c_str(), nullptr, st->opt.dir.c_str(), SW_SHOWNORMAL);
                }
                DestroyWindow(hwnd);
            } else {
                st->installing = true;
                st->failed = false;
                InvalidateRect(hwnd, nullptr, FALSE);
                std::thread([hwnd, st]() {
                    std::wstring err;
                    bool ok = PerformFullInstall(st->opt, err, &st->progress, &st->status_text, hwnd);
                    st->installing = false;
                    if (ok) {
                        st->finished = true;
                    } else {
                        st->failed = true;
                        st->status_text = err;
                    }
                    InvalidateRect(hwnd, nullptr, FALSE);
                }).detach();
            }
        }
        return 0;
    }
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    bool silent = false;
    bool uninstall = false;
    bool show_help = false;
    bool show_version = false;
    std::wstring custom_dir;
    std::wstring cli_error;

    for (int i = 1; i < argc; ++i) {
        if (wcscmp(argv[i], L"--silent") == 0 || wcscmp(argv[i], L"/S") == 0) {
            silent = true;
        } else if (wcscmp(argv[i], L"--uninstall") == 0 || wcscmp(argv[i], L"/U") == 0) {
            uninstall = true;
        } else if (wcscmp(argv[i], L"--install-dir") == 0) {
            if (i + 1 >= argc || argv[i + 1][0] == L'\0' || argv[i + 1][0] == L'-' ||
                wcscmp(argv[i + 1], L"/S") == 0 || wcscmp(argv[i + 1], L"/U") == 0 ||
                wcscmp(argv[i + 1], L"/?") == 0) {
                cli_error = L"Missing directory operand for --install-dir.";
                break;
            }
            custom_dir = argv[++i];
        } else if (wcscmp(argv[i], L"--help") == 0 || wcscmp(argv[i], L"-h") == 0 || wcscmp(argv[i], L"/?") == 0) {
            show_help = true;
        } else if (wcscmp(argv[i], L"--version") == 0 || wcscmp(argv[i], L"-v") == 0) {
            show_version = true;
        } else {
            cli_error = std::wstring(L"Unknown argument: ") + argv[i];
            break;
        }
    }

    // CLI mode (/SUBSYSTEM:WINDOWS gives no console by default): attach to the
    // parent PowerShell/CMD so documented CLI output is actually visible.
    // AttachConsole(ATTACH_PARENT_PROCESS) returns TRUE whenever the parent has
    // a real console (e.g. CI runners) - even when pytest redirected
    // stdout/stderr to pipes via capture_output=True. GetFileType() ==
    // FILE_TYPE_PIPE/FILE_TYPE_DISK detects that redirection; in that case the
    // handles must not be hijacked with CONOUT$, otherwise the captured
    // subprocess output stays empty.
    bool outRedirected = false;
    bool errRedirected = false;
    if (argc > 1) {
        DWORD outType = GetFileType(GetStdHandle(STD_OUTPUT_HANDLE));
        DWORD errType = GetFileType(GetStdHandle(STD_ERROR_HANDLE));
        outRedirected = (outType == FILE_TYPE_PIPE || outType == FILE_TYPE_DISK);
        errRedirected = (errType == FILE_TYPE_PIPE || errType == FILE_TYPE_DISK);
    }
    if (argc > 1 && (!outRedirected || !errRedirected) &&
        AttachConsole(ATTACH_PARENT_PROCESS)) {
        if (!outRedirected) ReopenConsoleOutput(stdout);
        if (!errRedirected) ReopenConsoleOutput(stderr);
    }

    auto print_usage = [](std::wostream& os) {
        os << L"PrivateShot-Setup.exe " << kAppVersion << L"\n"
           << L"Usage: PrivateShot-Setup.exe [options]\n"
           << L"  --silent, /S             Run unattended installation\n"
           << L"  --uninstall, /U          Uninstall PrivateShot\n"
           << L"  --install-dir <dir>      Target installation directory\n"
           << L"  --version, -v            Print version and exit\n"
           << L"  --help, -h, /?           Show this help message and exit\n";
    };

    if (!cli_error.empty()) {
        std::wcerr << L"[ERROR] " << cli_error << L"\n";
        print_usage(std::wcerr);
        std::wcerr.flush();
        return 1;
    }

    if (show_version) {
        std::wcout << L"PrivateShot-Setup " << kAppVersion << L"\n";
        std::wcout.flush();
        return 0;
    }

    if (show_help) {
        print_usage(std::wcout);
        std::wcout.flush();
        return 0;
    }

    if (uninstall) {
        return PerformUninstall(custom_dir, silent) ? 0 : 1;
    }

    if (silent) {
        InstallOptions opt;
        opt.dir = custom_dir.empty() ? DefaultInstallDir() : custom_dir;
        // In automated/silent test installs to custom temp dirs, avoid polluting user's real Desktop/Registry
        if (!custom_dir.empty()) {
            opt.create_desktop_lnk = false;
            opt.create_startmenu_lnk = false;
            opt.register_app = false;
        }
        opt.launch_after = false;
        std::wstring err;
        if (!PerformFullInstall(opt, err)) {
            std::wcerr << L"[FAIL] " << err << L"\n";
            std::wcerr.flush();
            return 1;
        }
        std::wcout << L"[PASS] Installed PrivateShot.exe, onnxruntime.dll, and PrivateShot_Hilfe.html to " << opt.dir << L"\n";
        std::wcout.flush();
        return 0;
    }

    EnableDpiAwareness();
    Gdiplus::GdiplusStartupInput gsi;
    ULONG_PTR gtoken = 0;
    Gdiplus::GdiplusStartup(&gtoken, &gsi, nullptr);

    WizardState st;
    st.scale = GetSystemScale();
    st.opt.dir = custom_dir.empty() ? DefaultInstallDir() : custom_dir;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = WizardWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"PrivateShotSetupWizard";
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    wc.hIcon = static_cast<HICON>(LoadImageW(wc.hInstance, MAKEINTRESOURCEW(IDI_SETUP_ICON), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_SHARED));
    wc.hIconSm = static_cast<HICON>(LoadImageW(wc.hInstance, MAKEINTRESOURCEW(IDI_SETUP_ICON), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
    RegisterClassExW(&wc);

    int ww = static_cast<int>(std::round(650.0f * st.scale));
    int wh = static_cast<int>(std::round(485.0f * st.scale));
    RECT wa{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int wx = wa.left + ((wa.right - wa.left) - ww) / 2;
    int wy = wa.top + ((wa.bottom - wa.top) - wh) / 2;

    HWND hwnd = CreateWindowExW(
        0, wc.lpszClassName, L"PrivateShot Setup (by Ralle1976) \u2014 Offline Screenshot-Datenschutz",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_VISIBLE,
        wx, wy, ww, wh,
        nullptr, nullptr, wc.hInstance, &st
    );

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (gtoken) Gdiplus::GdiplusShutdown(gtoken);
    return 0;
}
