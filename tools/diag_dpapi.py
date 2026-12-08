"""DPAPI token decryption for PrivateShot diagnostic client.

100% Python standard library + Win32 ctypes (0 third-party dependencies).
"""
from __future__ import annotations

import ctypes
from ctypes import wintypes
from pathlib import Path


class DATA_BLOB(ctypes.Structure):
    _fields_ = [
        ("cbData", wintypes.DWORD),
        ("pbData", ctypes.POINTER(ctypes.c_ubyte)),
    ]


CRYPTPROTECT_UI_FORBIDDEN = 0x1

crypt32 = ctypes.WinDLL("crypt32", use_last_error=True)
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)

crypt32.CryptUnprotectData.argtypes = [
    ctypes.POINTER(DATA_BLOB),
    ctypes.POINTER(wintypes.LPWSTR),
    ctypes.POINTER(DATA_BLOB),
    ctypes.c_void_p,
    ctypes.c_void_p,
    wintypes.DWORD,
    ctypes.POINTER(DATA_BLOB),
]
crypt32.CryptUnprotectData.restype = wintypes.BOOL

kernel32.LocalFree.argtypes = [ctypes.c_void_p]
kernel32.LocalFree.restype = ctypes.c_void_p


def dpapi_unprotect_token(dpapi_path: Path) -> str:
    """Decrypt a DPAPI-protected session token.

    Args:
        dpapi_path: Path to the encrypted token file.

    Returns:
        The decrypted 64-character hex token.

    Raises:
        RuntimeError: If the file is empty or token length is unexpected.
        PermissionError: If CryptUnprotectData fails (wrong user context).
    """
    enc_bytes = dpapi_path.read_bytes()
    if not enc_bytes:
        raise RuntimeError(f"Leere DPAPI-Sitzungsdatei: {dpapi_path}")

    in_buf = (ctypes.c_ubyte * len(enc_bytes)).from_buffer_copy(enc_bytes)
    in_blob = DATA_BLOB(len(enc_bytes), in_buf)
    out_blob = DATA_BLOB()

    ok = crypt32.CryptUnprotectData(
        ctypes.byref(in_blob),
        None,
        None,
        None,
        None,
        CRYPTPROTECT_UI_FORBIDDEN,
        ctypes.byref(out_blob),
    )
    if not ok:
        err = ctypes.get_last_error()
        raise PermissionError(
            f"CryptUnprotectData fehlgeschlagen (Win32 Error {err}) fuer {dpapi_path}. "
            "Zugriff ist strikt auf denselben eingeloggten Windows-Benutzer beschraenkt."
        )

    try:
        raw = ctypes.string_at(out_blob.pbData, out_blob.cbData)
        token = raw.decode("utf-8", errors="strict").strip("\x00\r\n\t ")
    finally:
        if out_blob.pbData:
            ptr = ctypes.cast(out_blob.pbData, ctypes.c_void_p)
            ctypes.memset(ptr, 0, out_blob.cbData)
            kernel32.LocalFree(ptr)

    if len(token) != 64:
        raise RuntimeError(f"Unerwartete Session-Token-Laenge ({len(token)} statt 64 Hex-Zeichen).")
    return token
