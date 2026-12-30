#pragma once

namespace privateshot {
namespace ui {

// The catalog's checks, as pure as the catalog: the language a start implies (M5),
// both versions of the keyboard hint naming all five keys (I7), placeholders that
// fill and never invent (M3), and numbers that follow the language while units stay
// (M7). Runs inside the shipped binary via --self-test, and on any host with a C++
// compiler from tests/native/ui_strings_check_main.cpp.
// Every line it prints is on the list in tests/test_ui_string_catalog.py.
int RunUiStringsSelfTest();

} // namespace ui
} // namespace privateshot
