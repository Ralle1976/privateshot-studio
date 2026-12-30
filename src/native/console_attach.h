// The standard C streams of a process without a console of its own. AttachConsole() gives a GUI
// process the console of its parent, but stdout, stderr and stdin keep pointing nowhere until they
// are reopened on the console devices. This is the one place the sources call freopen: MSVC notes
// it as C4996, and the parts of the app shell may hold no directive to silence that
// (tests/test_native_unit_split.py). Header-only and nothing but <cstdio>
// (tests/test_console_attach.py).
#ifndef PRIVATESHOT_CONSOLE_ATTACH_H
#define PRIVATESHOT_CONSOLE_ATTACH_H

#include <cstdio>

#if defined(_MSC_VER)
#pragma warning(push)
#pragma warning(disable : 4996) // freopen on a standard stream is the documented way to attach it to the console
#endif

inline void ReopenConsoleOutput(FILE* stream) { freopen("CONOUT$", "w", stream); }
inline void ReopenConsoleInput() { freopen("CONIN$", "r", stdin); }

#if defined(_MSC_VER)
#pragma warning(pop)
#endif

#endif // PRIVATESHOT_CONSOLE_ATTACH_H
