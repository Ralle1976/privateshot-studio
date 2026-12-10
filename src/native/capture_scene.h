#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>

namespace privateshot {
namespace proof {

// Where the synthetic scene lies, in screen pixels.
struct SceneRects {
    RECT backdrop{};   // the desk: what a proof captures
    RECT document{};   // the document window on the desk
    RECT scrolling{};  // the list inside the document
};

// The desk and the three row backgrounds of the list, as ARGB. A proof reads
// them back to tell the scene from anything that came over it.
constexpr UINT kDeskArgb = 0xFF334155u;
constexpr int kRowCount = 3;
constexpr UINT kRowArgb[kRowCount] = {0xFFFFFFFFu, 0xFFF1F5F9u, 0xFFE2E8F0u};

// The scene in the middle of the primary monitor's work area.
void LayoutScene(RECT& backdrop, RECT& document);

// Runs in a second PrivateShot process: shows the scene and returns when it is
// closed or after a minute, whichever comes first.
int RunSceneProcess(const wchar_t* mode);

// Starts and stops the second process that shows the scene. It is a second
// process because the capture treats the windows of its own process as none.
class Scene {
public:
    Scene() = default;
    ~Scene();
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;

    // mode is "hover" (the list stands still) or "scroll" (the list scrolls by
    // itself). False when the scene did not come up.
    bool Start(const wchar_t* mode);
    const SceneRects& rects() const { return rects_; }

private:
    void Stop();

    HANDLE process_ = nullptr;
    SceneRects rects_;
};

} // namespace proof
} // namespace privateshot
