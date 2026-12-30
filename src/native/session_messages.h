// The messages that end a running capture when the world under it changes
// (block N): the session is locked, logged off or cut, the computer goes to
// standby, the monitors or their DPI change. Every capture window asks the
// same function here, and the self-tests feed the same tables to each of them.
#ifndef PRIVATESHOT_SESSION_MESSAGES_H
#define PRIVATESHOT_SESSION_MESSAGES_H

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
#include <wtsapi32.h>

namespace privateshot {
namespace session {

// A message as the self-tests send it, with the words they print.
struct CaptureMessage {
    UINT msg;
    WPARAM wp;
    const char* name;
};

// What ends the capture. WM_DISPLAYCHANGE carries the colour depth, so the
// tests send one with a depth a monitor would really report.
constexpr CaptureMessage kEndMessages[] = {
    {WM_WTSSESSION_CHANGE, WTS_SESSION_LOCK, "the session is locked"},
    {WM_WTSSESSION_CHANGE, WTS_SESSION_LOGOFF, "the session is logged off"},
    {WM_WTSSESSION_CHANGE, WTS_REMOTE_DISCONNECT, "the RDP line is cut"},
    {WM_POWERBROADCAST, PBT_APMSUSPEND, "the computer goes to standby"},
    {WM_DISPLAYCHANGE, 32, "the monitors change"},
    {WM_DPICHANGED, 0, "the DPI changes"},
};

// What comes back: it finds nothing to continue and leaves a capture as it is.
constexpr CaptureMessage kResumeMessages[] = {
    {WM_WTSSESSION_CHANGE, WTS_SESSION_UNLOCK, "the session is unlocked"},
    {WM_WTSSESSION_CHANGE, WTS_REMOTE_CONNECT, "the RDP line comes back"},
    {WM_POWERBROADCAST, PBT_APMRESUMEAUTOMATIC, "the computer wakes up"},
};

inline bool EndsCapture(UINT msg, WPARAM wp) {
    switch (msg) {
    case WM_WTSSESSION_CHANGE: return wp == WTS_SESSION_LOCK || wp == WTS_SESSION_LOGOFF || wp == WTS_REMOTE_DISCONNECT;
    case WM_POWERBROADCAST: return wp == PBT_APMSUSPEND;
    case WM_DISPLAYCHANGE:
    case WM_DPICHANGED: return true;
    default: return false;
    }
}

} // namespace session
} // namespace privateshot

#endif // PRIVATESHOT_SESSION_MESSAGES_H
