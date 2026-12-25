#pragma once

// Single C++ source of truth for the shipped application version.
// Keep in lockstep with package_portable.APP_VERSION, resources.rc and installer.rc
// (enforced by tests/test_version_consistency.py).
#define PRIVATESHOT_VERSION_STR  "3.1.0"
#define PRIVATESHOT_VERSION_WSTR L"3.1.0"
