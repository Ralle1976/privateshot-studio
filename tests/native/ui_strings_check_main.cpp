// Runs the catalog's checks on any host with a C++17 compiler.
//
// The catalog needs no Windows, so its checks live with it: RunUiStringsSelfTest is
// the same function the program's --self-test runs. Built and run by
// tests/test_ui_string_catalog.py; never part of PrivateShot.exe.
#include "ui_strings_selftest.h"

int main() {
    return privateshot::ui::RunUiStringsSelfTest();
}
