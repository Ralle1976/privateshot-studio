"""Named Pipe communication for PrivateShot diagnostic client.

100% Python standard library + Win32 ctypes (0 third-party dependencies).
"""
from __future__ import annotations

import ctypes
import json
import time
from ctypes import wintypes
from typing import Any, Dict

GENERIC_READ = 0x80000000
GENERIC_WRITE = 0x40000000
OPEN_EXISTING = 3
INVALID_HANDLE_VALUE = ctypes.c_void_p(-1).value

ERROR_FILE_NOT_FOUND = 2
ERROR_BROKEN_PIPE = 109
ERROR_PIPE_BUSY = 231
ERROR_MORE_DATA = 234

kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)

kernel32.CreateFileW.argtypes = [
    wintypes.LPCWSTR,
    wintypes.DWORD,
    wintypes.DWORD,
    ctypes.c_void_p,
    wintypes.DWORD,
    wintypes.DWORD,
    wintypes.HANDLE,
]
kernel32.CreateFileW.restype = wintypes.HANDLE

kernel32.WaitNamedPipeW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD]
kernel32.WaitNamedPipeW.restype = wintypes.BOOL

kernel32.WriteFile.argtypes = [
    wintypes.HANDLE,
    ctypes.c_void_p,
    wintypes.DWORD,
    ctypes.POINTER(wintypes.DWORD),
    ctypes.c_void_p,
]
kernel32.WriteFile.restype = wintypes.BOOL

kernel32.FlushFileBuffers.argtypes = [wintypes.HANDLE]
kernel32.FlushFileBuffers.restype = wintypes.BOOL

kernel32.ReadFile.argtypes = [
    wintypes.HANDLE,
    ctypes.c_void_p,
    wintypes.DWORD,
    ctypes.POINTER(wintypes.DWORD),
    ctypes.c_void_p,
]
kernel32.ReadFile.restype = wintypes.BOOL

kernel32.CloseHandle.argtypes = [wintypes.HANDLE]
kernel32.CloseHandle.restype = wintypes.BOOL


def send_pipe_request(pipe_name: str, payload: Dict[str, Any], timeout_ms: int = 5000) -> Dict[str, Any]:
    """Send a JSON request to the PrivateShot diagnostic pipe and return the parsed response.

    Args:
        pipe_name: The named pipe path (e.g., "\\\\.\\pipe\\PrivateShot_Diag_<SID>").
        payload: Request dictionary to send as JSON.
        timeout_ms: Maximum time to wait for connection and response.

    Returns:
        Parsed JSON response dictionary.

    Raises:
        ConnectionError: If the pipe cannot be opened.
        TimeoutError: If connection or read times out.
        OSError: If WriteFile or ReadFile fails.
        RuntimeError: If empty response received.
    """
    deadline = time.monotonic() + max(200, timeout_ms) / 1000.0
    handle = INVALID_HANDLE_VALUE

    while True:
        h = kernel32.CreateFileW(
            pipe_name,
            GENERIC_READ | GENERIC_WRITE,
            0,
            None,
            OPEN_EXISTING,
            0,
            None,
        )
        if h is not None and h != INVALID_HANDLE_VALUE and h != 0:
            handle = h
            break

        err = ctypes.get_last_error()
        if err == ERROR_PIPE_BUSY:
            rem_ms = max(50, int((deadline - time.monotonic()) * 1000))
            kernel32.WaitNamedPipeW(pipe_name, min(1000, rem_ms))
        elif err == ERROR_FILE_NOT_FOUND and time.monotonic() < deadline:
            time.sleep(0.1)
        else:
            if time.monotonic() >= deadline:
                raise ConnectionError(f"Named Pipe '{pipe_name}' konnte nicht geoeffnet werden (Win32 Error {err}).")
            time.sleep(0.1)

        if time.monotonic() >= deadline:
            raise TimeoutError(f"Zeitueberschreitung beim Verbinden mit Named Pipe '{pipe_name}'.")

    try:
        wire_line = (json.dumps(payload, ensure_ascii=False, separators=(",", ":")) + "\n").encode("utf-8")
        written = wintypes.DWORD(0)
        if not kernel32.WriteFile(handle, wire_line, len(wire_line), ctypes.byref(written), None):
            err = ctypes.get_last_error()
            raise OSError(f"WriteFile auf Named Pipe fehlgeschlagen (Win32 Error {err}).")
        kernel32.FlushFileBuffers(handle)

        chunks: list[bytes] = []
        buf = ctypes.create_string_buffer(65536)
        while True:
            n_read = wintypes.DWORD(0)
            ok = kernel32.ReadFile(handle, buf, len(buf), ctypes.byref(n_read), None)
            err = ctypes.get_last_error() if not ok else 0
            if ok or err == ERROR_MORE_DATA:
                if n_read.value > 0:
                    piece = buf.raw[: n_read.value]
                    chunks.append(piece)
                    if b"\n" in piece and err != ERROR_MORE_DATA:
                        break
                elif ok:
                    break
            elif err == ERROR_BROKEN_PIPE:
                break
            else:
                raise OSError(f"ReadFile von Named Pipe fehlgeschlagen (Win32 Error {err}).")
    finally:
        kernel32.CloseHandle(handle)

    resp_text = b"".join(chunks).decode("utf-8", errors="replace").strip()
    if not resp_text:
        raise RuntimeError("Leere Antwort von PrivateShot Diagnose-Pipe erhalten.")
    first_line = resp_text.splitlines()[0].strip()
    return json.loads(first_line)
