#pragma once

// Win32/GDI+ part of the Pro workflow: clipboard hand-off, PNG export and the
// non-blocking toast state. The pixel work itself stays in redaction_ops.

#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace privateshot {
namespace v2 {

struct ToastState {
    std::wstring text;
    bool success = false;
    std::chrono::steady_clock::time_point until{};
};

// Toast for the status area: no dialog, no blocking call.
void ShowToast(ToastState& toast, std::wstring text, bool success, int duration_ms = 2800);
bool ToastVisible(const ToastState& toast);
int ToastRemainingMs(const ToastState& toast);

// Encodes the already-burned BGRA buffer as PNG. Does not modify or zero the input.
bool SaveBgraToPng(const std::vector<uint8_t>& bgra, int w, int h, const std::wstring& path);

// Writes the burned image to the clipboard as CF_DIB and as a registered "PNG"
// stream (browsers, chats). Retries while another process holds the clipboard.
bool CopyBgraToClipboard(HWND owner, const std::vector<uint8_t>& bgra, int w, int h, std::wstring& out_err);

// First unused path "<dir>\<stem>.png", then "<stem>_2.png" ... Returns empty on
// invalid input. Never overwrites an existing file.
std::wstring MakeUniquePngPath(const std::wstring& dir, const std::wstring& stem);

// "%USERPROFILE%\Pictures\PrivateShot" (falls back to the temp directory).
std::wstring QuickSaveDirectory();

} // namespace v2
} // namespace privateshot
