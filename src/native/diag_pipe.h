#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include "privateshot_inference.h"
#include "file_guard.h"

namespace privateshot {
namespace diag {

struct EditorSnapshot {
    bool has_image = false;
    int img_w = 0;
    int img_h = 0;
    int active_tab = 0; // 0 = Screenshot-Editor, 1 = Datei-Waechter
    uint64_t guard_uid = 0;
    int guard_page = 0;
    std::vector<uint8_t> bgra_copy;
    std::vector<PS_Token> tokens;
    std::vector<PS_Region> regions;
};

using FnCaptureEditorSnapshot = std::function<EditorSnapshot(bool include_bgra)>;

class SecureDiagPipeServer {
public:
    SecureDiagPipeServer();
    ~SecureDiagPipeServer();

    bool Start(
        InferenceEngine* eng,
        guard::FileGuardController* guard_ctrl,
        FnCaptureEditorSnapshot editor_cb,
        const std::wstring& config_dir,
        const std::wstring& pipe_suffix = L""
    );
    void Stop();
    bool IsRunning() const;
    std::wstring GetPipeName() const;
    uint64_t GetHandledRequestCount() const;

private:
    struct Impl;
    Impl* impl_ = nullptr;
};

int RunDiagPipeSelfTest();

} // namespace diag
} // namespace privateshot
