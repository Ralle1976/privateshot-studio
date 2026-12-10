// Runs the scroll stitcher's self-test on any host with a C++17 compiler.
//
// The stitcher needs no Windows. The one thing it borrows from the app is the
// zeroing of its buffer, which stands in here. Built and run by
// tests/test_scroll_capture.py; never part of PrivateShot.exe.

#include "privateshot_inference.h"
#include "scroll_stitch.h"

namespace privateshot {
bool InferenceEngine::SecureZeroAndVerify(std::vector<uint8_t>& buf) {
    for (auto& byte : buf) byte = 0;
    return true;
}
} // namespace privateshot

int main() {
    return privateshot::stitch::RunScrollStitchSelfTest();
}
