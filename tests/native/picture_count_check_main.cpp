// Runs the checks of the picture count on a host without Windows. The readers
// of Windows answer 0 there, so the own walk has to carry every number alone.
#include "file_guard_multipicture_selftest_parts.h"

int main() {
    return privateshot::guard::selftest::RunPictureCountTests() == 0 ? 0 : 1;
}
