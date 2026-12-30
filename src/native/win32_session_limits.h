// The limits of a session at its start (block N): PrivateShot does not run
// raised, and one process per session owns it - the capture hotkey and the
// settings file have no second owner. Both are decided before anything of the
// program exists: no window, no hotkey, no settings file.
// A part of the app's one translation unit: main_win32.cpp includes it in
// definition order, nothing else does.
#ifndef PRIVATESHOT_WIN32_SESSION_LIMITS_H
#define PRIVATESHOT_WIN32_SESSION_LIMITS_H

namespace {

// One mutex per session: its name is what a second process finds.
constexpr wchar_t kSessionMutexName[] = L"Local\\PrivateShotStudio.Session";

// Whether this start is raised, as the process token says. A token that cannot
// be asked counts as not raised: refusing to start for a reason nobody can see
// would be the worse half.
bool StartIsRaised() {
    HANDLE token{};
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return false;
    TOKEN_ELEVATION elevation{};
    DWORD got = 0;
    const bool known = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &got) != FALSE;
    CloseHandle(token);
    return known && elevation.TokenIsElevated != 0;
}

// Opens the mutex of that name. Returns false and leaves the handle open in
// `handle` when this process is the first; returns true when another process
// of the session already has it. The handle lives until the process ends.
bool SessionIsTaken(const wchar_t* name, HANDLE& handle) {
    handle = CreateMutexW(nullptr, FALSE, name);
    // A mutex that cannot be opened is no second instance: refusing to start for a reason nobody
    // can see would be the worse half, as with the token above.
    if (handle == nullptr) return false;
    if (GetLastError() != ERROR_ALREADY_EXISTS) return false;
    CloseHandle(handle);
    handle = nullptr;
    return true;
}

enum class StartGate {
    Go,
    RaisedStart,     // N1: the start was "as administrator"
    SecondInstance,  // N5: another process of this session owns the program
};

StartGate CheckStartGate(HANDLE& session_mutex) {
    if (StartIsRaised()) return StartGate::RaisedStart;
    if (SessionIsTaken(kSessionMutexName, session_mutex)) return StartGate::SecondInstance;
    return StartGate::Go;
}

// The mutex mechanics under a name of its own, so a running PrivateShot does
// not decide the outcome, and what the token of this run says.
int RunSessionLimitsSelfTest() {
    int failures = 0;
    const auto check = [&failures](bool ok, const char* text) {
        printf(ok ? "[OK]   %s\n" : "[FAIL] %s\n", text);
        if (!ok) ++failures;
    };
    wchar_t name[96] = {};
    swprintf_s(name, L"Local\\PrivateShotStudio.SelfTest.%lu", GetCurrentProcessId());
    HANDLE first = nullptr;
    check(!SessionIsTaken(name, first) && first != nullptr, "the first process to open the session mutex owns it");
    HANDLE second = nullptr;
    check(SessionIsTaken(name, second) && second == nullptr, "a second process finds the session taken and holds nothing");
    CloseHandle(first);
    HANDLE again = nullptr;
    check(!SessionIsTaken(name, again) && again != nullptr, "once the owner is gone the session is free again");
    if (again) CloseHandle(again);
    printf("session limits: this run is %s\n", StartIsRaised() ? "raised" : "not raised");
    return failures == 0 ? 0 : 1;
}

} // namespace

#endif // PRIVATESHOT_WIN32_SESSION_LIMITS_H
