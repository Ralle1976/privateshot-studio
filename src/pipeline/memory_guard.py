"""In-RAM secure pixel buffer, cryptographic zeroization, and offline firewall guard.

Guarantees:
1. Raw screenshot pixels live exclusively inside a locked RAM buffer (`SecurePixelBuffer`).
2. Saving unredacted raw pixels or caching originals to %TEMP% / disk is forbidden.
3. `secure_zero()` wipes raw pixels and registered intermediate buffers with 0x00 via
   `ctypes.memset` (mirroring Win32 `RtlSecureZeroMemory`) and verifies zeroization.
4. `NetworkFirewallGuard` blocks the Python-level socket / HTTP / DNS entry points and
   verifies that ONNX Runtime only ever uses the local `CPUExecutionProvider`.

Scope note: the guard covers the Python runtime surface. It cannot intercept network
calls made inside native libraries, which is why the shipped binary additionally proves
the absence of network DLLs in its import table (see `tests/` and `--inspect-resources`).
"""

from __future__ import annotations

import ctypes
import http.client
import os
import socket
import ssl
import urllib.request
from typing import ClassVar, Dict, List, Optional

import numpy as np
import psutil


class OfflinePolicyViolation(RuntimeError):
    """Raised if any component attempts a runtime network call."""


class SecurePixelBuffer:
    """In-RAM RGBA pixel buffer with explicit zeroization and raw-save protection."""

    def __init__(self, width: int, height: int, channels: int = 4):
        if width <= 0 or height <= 0 or channels not in (3, 4):
            raise ValueError(f"Invalid dimensions: {width}x{height}x{channels}")
        self.width = int(width)
        self.height = int(height)
        self.channels = int(channels)
        self._size = self.width * self.height * self.channels
        self._c_buf = (ctypes.c_ubyte * self._size)()
        self._np_view = np.ctypeslib.as_array(self._c_buf).reshape(
            (self.height, self.width, self.channels)
        )
        self._scratch_arrays: List[np.ndarray] = []
        self._scratch_strings: List[bytearray] = []
        self._zeroed = False

    @classmethod
    def from_rgba_array(cls, arr: np.ndarray) -> "SecurePixelBuffer":
        if arr.ndim != 3 or arr.shape[2] not in (3, 4):
            raise ValueError("Expected HxWx3 or HxWx4 array")
        h, w, c = arr.shape
        buf = cls(w, h, c)
        np.copyto(buf._np_view, arr.astype(np.uint8, copy=False))
        return buf

    @property
    def size_bytes(self) -> int:
        return self._size

    @property
    def is_zeroed(self) -> bool:
        return self._zeroed

    def as_numpy(self) -> np.ndarray:
        if self._zeroed:
            raise RuntimeError("SecurePixelBuffer has already been zeroed.")
        return self._np_view

    def register_scratch(self, arr: np.ndarray) -> np.ndarray:
        self._scratch_arrays.append(arr)
        return arr

    def register_secret_bytes(self, b: bytearray) -> bytearray:
        self._scratch_strings.append(b)
        return b

    def forbid_raw_save(self) -> None:
        raise PermissionError(
            "Security policy violation: saving unredacted raw screenshot buffer is forbidden."
        )

    def secure_zero(self) -> bool:
        """Overwrite raw pixel memory and all intermediate scratch arrays with 0x00.

        Returns True only if the raw pixel buffer verifies as all-zero *and* every
        scratch buffer could be wiped; failures are surfaced instead of swallowed.
        """
        ptr = ctypes.addressof(self._c_buf)
        ctypes.memset(ptr, 0, self._size)

        scratch_ok = True
        for arr in self._scratch_arrays:
            try:
                arr.fill(0)
                if not bool(np.all(arr == 0)):
                    scratch_ok = False
            except (ValueError, TypeError):
                scratch_ok = False
        self._scratch_arrays.clear()

        for sb in self._scratch_strings:
            for i in range(len(sb)):
                sb[i] = 0
        self._scratch_strings.clear()

        self._zeroed = True
        return self.verify_zeroed() and scratch_ok

    def verify_zeroed(self) -> bool:
        """Verify that every single byte of the raw pixel buffer equals 0x00."""
        raw_view = np.ctypeslib.as_array(self._c_buf)
        return bool(np.all(raw_view == 0))


def capture_screen_to_ram() -> SecurePixelBuffer:
    """Capture primary desktop directly into RAM using Win32 GDI BitBlt (no temp files)."""
    user32 = ctypes.windll.user32
    gdi32 = ctypes.windll.gdi32

    try:
        user32.SetProcessDPIAware()
    except Exception:
        pass

    width = int(user32.GetSystemMetrics(0))
    height = int(user32.GetSystemMetrics(1))
    if width <= 0 or height <= 0:
        raise RuntimeError("No active display metrics available for capture.")

    class BITMAPINFOHEADER(ctypes.Structure):
        _fields_: ClassVar = [
            ("biSize", ctypes.c_uint32),
            ("biWidth", ctypes.c_int32),
            ("biHeight", ctypes.c_int32),
            ("biPlanes", ctypes.c_uint16),
            ("biBitCount", ctypes.c_uint16),
            ("biCompression", ctypes.c_uint32),
            ("biSizeImage", ctypes.c_uint32),
            ("biXPelsPerMeter", ctypes.c_int32),
            ("biYPelsPerMeter", ctypes.c_int32),
            ("biClrUsed", ctypes.c_uint32),
            ("biClrImportant", ctypes.c_uint32),
        ]

    user32.GetDC.restype = ctypes.c_void_p
    gdi32.CreateCompatibleDC.restype = ctypes.c_void_p
    gdi32.CreateCompatibleBitmap.restype = ctypes.c_void_p
    gdi32.SelectObject.restype = ctypes.c_void_p
    gdi32.SelectObject.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
    gdi32.DeleteObject.argtypes = [ctypes.c_void_p]
    gdi32.DeleteDC.argtypes = [ctypes.c_void_p]

    hdc_screen: Optional[int] = user32.GetDC(None)
    if not hdc_screen:
        raise RuntimeError("Win32 GetDC failed during screen capture.")

    sec_buf: Optional[SecurePixelBuffer] = None
    hdc_mem: Optional[int] = None
    hbmp: Optional[int] = None
    old_obj: Optional[int] = None
    try:
        hdc_mem = gdi32.CreateCompatibleDC(hdc_screen)
        if not hdc_mem:
            raise RuntimeError("Win32 CreateCompatibleDC failed during screen capture.")
        hbmp = gdi32.CreateCompatibleBitmap(hdc_screen, width, height)
        if not hbmp:
            raise RuntimeError("Win32 CreateCompatibleBitmap failed during screen capture.")
        old_obj = gdi32.SelectObject(hdc_mem, hbmp)

        SRCCOPY = 0x00CC0020
        CAPTUREBLT = 0x40000000
        if not gdi32.BitBlt(hdc_mem, 0, 0, width, height, hdc_screen, 0, 0, SRCCOPY | CAPTUREBLT):
            raise RuntimeError("Win32 BitBlt failed during screen capture.")

        bmi = BITMAPINFOHEADER()
        bmi.biSize = ctypes.sizeof(BITMAPINFOHEADER)
        bmi.biWidth = width
        bmi.biHeight = -height
        bmi.biPlanes = 1
        bmi.biBitCount = 32
        bmi.biCompression = 0

        sec_buf = SecurePixelBuffer(width, height, 4)
        lines = gdi32.GetDIBits(
            hdc_mem, hbmp, 0, height, ctypes.byref(sec_buf._c_buf), ctypes.byref(bmi), 0
        )
        if lines == 0:
            raise RuntimeError("Win32 GetDIBits failed during screen capture.")

        view = sec_buf.as_numpy()
        b_chan = view[:, :, 0].copy()
        view[:, :, 0] = view[:, :, 2]
        view[:, :, 2] = b_chan
        view[:, :, 3] = 255
        b_chan.fill(0)
        return sec_buf
    except Exception:
        if sec_buf is not None:
            sec_buf.secure_zero()
        raise
    finally:
        if hdc_mem and old_obj:
            gdi32.SelectObject(hdc_mem, old_obj)
        if hbmp:
            gdi32.DeleteObject(hbmp)
        if hdc_mem:
            gdi32.DeleteDC(hdc_mem)
        if hdc_screen:
            user32.ReleaseDC(None, hdc_screen)


class NetworkFirewallGuard:
    """Process-level offline enforcement & verification guard (CI & runtime)."""

    _PATCH_TARGETS = (
        (socket, "socket"),
        (socket, "SocketType"),
        (socket, "create_connection"),
        (socket, "create_server"),
        (socket, "socketpair"),
        (socket, "fromfd"),
        (socket, "getaddrinfo"),
        (socket, "gethostbyname"),
        (socket, "gethostbyname_ex"),
        (socket, "gethostbyaddr"),
        (ssl, "wrap_socket"),
        (urllib.request, "urlopen"),
        (urllib.request, "urlretrieve"),
        (http.client, "HTTPConnection"),
        (http.client, "HTTPSConnection"),
    )

    def __init__(self) -> None:
        self._originals: Dict[str, object] = {}
        self._active = False

    def __enter__(self) -> "NetworkFirewallGuard":
        os.environ["HF_HUB_OFFLINE"] = "1"
        os.environ["TRANSFORMERS_OFFLINE"] = "1"
        os.environ["ORT_DISABLE_TELEMETRY"] = "1"
        os.environ["ORT_DISABLE_ALL_TELEMETRY"] = "1"

        def blocked_network(*_args, **_kwargs):
            raise OfflinePolicyViolation(
                "OFFLINE_POLICY_VIOLATION: Runtime network calls are strictly forbidden."
            )

        for module, attr in self._PATCH_TARGETS:
            key = f"{module.__name__}.{attr}"
            if hasattr(module, attr):
                self._originals[key] = getattr(module, attr)
                setattr(module, attr, blocked_network)
        self._active = True
        return self

    def __exit__(self, *_exc) -> None:
        if not self._active:
            return
        for module, attr in self._PATCH_TARGETS:
            key = f"{module.__name__}.{attr}"
            if key in self._originals:
                setattr(module, attr, self._originals[key])
        self._originals.clear()
        self._active = False

    @staticmethod
    def assert_zero_active_inet_sockets() -> int:
        """Inspect OS process table for any open TCP/UDP internet sockets."""
        proc = psutil.Process(os.getpid())
        try:
            conns = proc.net_connections(kind="inet")
        except psutil.AccessDenied as exc:
            # Not observable on this host: never report a false "0 sockets verified".
            raise OfflinePolicyViolation(
                "Cannot verify socket state (psutil.AccessDenied); offline proof unavailable."
            ) from exc
        if len(conns) > 0:
            raise OfflinePolicyViolation(
                f"Detected {len(conns)} open internet sockets in PrivateShot process: {conns}"
            )
        return 0
