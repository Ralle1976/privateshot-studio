// Checks on the hand-over of a learning step's banner, built from the shell's own
// functions wherever there is a C++ compiler. The test that builds this file writes
// the three functions into "learn_banner_handover.inc"; what they need of the app is
// a state of two fields and a step that says what it is told to. The Windows build
// carries the hand-over in PrivateShot.exe itself.
#include <cstdio>
#include <string>
#include <utility>

struct AppState {
    std::wstring last_learn_banner;
    bool last_banner_is_success = false;
};
AppState* g_app = nullptr;
using HWND = void*;

namespace ui {
enum class UiKey { LearningNotWrittenAfter, LearningNotWrittenPlain };
inline std::wstring Str(UiKey key, const std::wstring& arg = L"") {
    return key == UiKey::LearningNotWrittenPlain ? L"PLAIN" : L"AFTER[" + arg + L"]";
}
}  // namespace ui

// What the step is told: whether there is something to learn, whether the profile
// takes it, whether it has a line about what it learned.
bool g_pending = false;
bool g_written = true;
bool g_says = false;

bool HasPendingUserLearningEdits() { return g_pending; }
bool CommitActiveScreenLearning(HWND, bool, bool* profile_written) {
    *profile_written = g_written;
    if (!g_written) g_app->last_learn_banner = L"WARNING";
    else if (g_says) g_app->last_learn_banner = L"LEARNED";
    return true;
}

#include "learn_banner_handover.inc"

static int g_failed = 0;

static void Check(bool ok, const char* what) {
    std::printf(ok ? "[OK]   %s\n" : "[FAIL] %s\n", what);
    if (!ok) ++g_failed;
}

int main() {
    AppState app;
    g_app = &app;
    bool written = false;
    std::wstring said;

    g_pending = false;
    app.last_learn_banner = L"OLD";
    said = CommitPendingLearning(nullptr, &written);
    Check(said.empty() && written && app.last_learn_banner.empty(), "nothing to learn: nothing to say");

    // The line about the learning goes to the next screen; the old banner stays with the old image.
    g_pending = true;
    g_written = true;
    g_says = true;
    app.last_learn_banner = L"OLD";
    said = CommitPendingLearning(nullptr, &written);
    Check(said == L"LEARNED" && written && app.last_learn_banner == L"OLD", "learned and stored: the line goes with the step");

    // The banner of the old image is not mistaken for a line of the step.
    g_says = false;
    app.last_learn_banner = L"OLD";
    said = CommitPendingLearning(nullptr, &written);
    Check(said.empty() && written && app.last_learn_banner == L"OLD", "nothing new in the learning: nothing to say");

    g_written = false;
    app.last_learn_banner = L"OLD";
    written = true;
    said = CommitPendingLearning(nullptr, &written);
    Check(said == L"WARNING" && !written && app.last_learn_banner == L"OLD", "not stored: the warning goes with the step");

    app.last_learn_banner.clear();
    ShowLearnStepBanner(std::wstring(), true);
    Check(app.last_learn_banner.empty(), "nothing to say leaves the banner alone");
    ShowLearnStepBanner(L"LEARNED", true);
    Check(app.last_learn_banner == L"LEARNED" && app.last_banner_is_success, "the line about the learning is a success");
    ShowLearnStepBanner(L"WARNING", false);
    Check(app.last_learn_banner == L"WARNING" && !app.last_banner_is_success, "the warning is no success");

    Check(LearningProfileWarning(true, L"TEXT") == L"TEXT", "a stored learning leaves the text alone");
    Check(LearningProfileWarning(false, L"TEXT") == L"AFTER[TEXT]", "a learning in RAM stands in front of the text");
    Check(LearningProfileWarning(false, std::wstring()) == L"PLAIN", "a learning in RAM before no text stands alone");

    if (g_failed) {
        std::printf("%d check(s) failed\n", g_failed);
        return 1;
    }
    std::printf("learn banner checks: all passed\n");
    return 0;
}
