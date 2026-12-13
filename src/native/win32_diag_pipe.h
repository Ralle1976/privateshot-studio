// The local diagnostic pipe: the directory it reads its config from, and
// switching the pipe on and off.
// A part of the app's one translation unit: main_win32.cpp includes it in
// definition order, nothing else does.
#ifndef PRIVATESHOT_WIN32_DIAG_PIPE_H
#define PRIVATESHOT_WIN32_DIAG_PIPE_H

namespace {

void EnsureDirHierarchy(const std::wstring& dir) {
    if (dir.empty()) return;
    DWORD attr = GetFileAttributesW(dir.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY)) return;
    size_t pos = dir.find_last_of(L"\\/");
    if (pos != std::wstring::npos && pos > 2) {
        EnsureDirHierarchy(dir.substr(0, pos));
    }
    CreateDirectoryW(dir.c_str(), nullptr);
}

std::wstring ResolveDiagConfigDir() {
    if (g_app) {
        std::wstring db_path = g_app->engine.GetHeuristicsDbPath();
        size_t sl = db_path.find_last_of(L"\\/");
        if (sl != std::wstring::npos) {
            std::wstring dir = db_path.substr(0, sl);
            if (dir.size() == 2 && dir[1] == L':') dir += L"\\";
            EnsureDirHierarchy(dir);
            return dir;
        }
    }
    wchar_t exe_p[MAX_PATH] = {0};
    if (GetModuleFileNameW(nullptr, exe_p, MAX_PATH) > 0) {
        std::wstring ep(exe_p);
        size_t sl = ep.find_last_of(L"\\/");
        if (sl != std::wstring::npos) return ep.substr(0, sl);
    }
    return L".";
}

bool SetDiagPipeEnabled(HWND hwnd, bool enable, std::wstring* out_err) {
    if (!g_app) return false;
    if (!enable) {
        g_app->diag_pipe.Stop();
        if (hwnd && IsWindow(hwnd)) {
            KillTimer(hwnd, kDiagPollTimerId);
        }
        return true;
    }
    if (g_app->diag_pipe.IsRunning()) {
        return true;
    }
    std::wstring cfg_dir = ResolveDiagConfigDir();
    auto editor_cb = [hwnd](bool include_bgra) -> privateshot::diag::EditorSnapshot {
        privateshot::diag::EditorSnapshot snap{};
        if (!hwnd || !IsWindow(hwnd) || g_window_closing.load(std::memory_order_acquire)) {
            return snap;
        }
        uint64_t req_id = 0;
        {
            std::lock_guard<std::mutex> lk(g_diag_snapshot.mu);
            req_id = ++g_diag_snapshot.req_id;
            g_diag_snapshot.pending = true;
        }
        if (GetWindowThreadProcessId(hwnd, nullptr) == GetCurrentThreadId()) {
            SendMessageW(hwnd, WM_DIAG_SNAPSHOT, include_bgra ? 1 : 0, static_cast<LPARAM>(req_id));
        } else {
            DWORD_PTR res = 0;
            SendMessageTimeoutW(
                hwnd,
                WM_DIAG_SNAPSHOT,
                include_bgra ? 1 : 0,
                static_cast<LPARAM>(req_id),
                SMTO_NORMAL | SMTO_ABORTIFHUNG,
                2000,
                &res
            );
        }
        {
            std::lock_guard<std::mutex> lk(g_diag_snapshot.mu);
            snap = std::move(g_diag_snapshot.buf);
            // The bridge buffer must not keep a copy of the screen in memory.
            g_diag_snapshot.buf = privateshot::diag::EditorSnapshot{};
            g_diag_snapshot.pending = false;
        }
        return snap;
    };
    bool ok = g_app->diag_pipe.Start(
        &g_app->engine,
        g_guard_ui.IsInitialized() ? g_guard_ui.GetController() : nullptr,
        editor_cb,
        cfg_dir
    );
    if (!ok) {
        if (out_err) *out_err = L"Lokale Named Pipe konnte nicht erstellt werden.";
        return false;
    }
    g_app->last_diag_req_count = g_app->diag_pipe.GetHandledRequestCount();
    if (hwnd && IsWindow(hwnd)) {
        SetTimer(hwnd, kDiagPollTimerId, 900, nullptr);
    }
    return true;
}

} // namespace

#endif // PRIVATESHOT_WIN32_DIAG_PIPE_H
