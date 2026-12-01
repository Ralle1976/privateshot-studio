"""Text drawn by Windows itself (GDI with font smoothing): what a screenshot really shows.

PIL's own text rendering has no ClearType; the Windows text recognition reads it noticeably worse
(umlauts get lost), which would make the corpus unfair to the engine.
"""
from __future__ import annotations

import ctypes
from ctypes import wintypes
from typing import NamedTuple

from PIL import Image

_gdi = ctypes.WinDLL("gdi32")
CLEARTYPE = 5  # CLEARTYPE_QUALITY
DURCHSICHTIG = 1  # TRANSPARENT


class Schrift(NamedTuple):
    familie: str
    groesse: int
    fett: bool = False


# PIL file name used in the corpus code -> (Windows family, bold)
FAMILIEN = {
    "segoeui.ttf": ("Segoe UI", False), "segoeuib.ttf": ("Segoe UI", True),
    "calibri.ttf": ("Calibri", False), "calibrib.ttf": ("Calibri", True),
    "arial.ttf": ("Arial", False), "arialbd.ttf": ("Arial", True),
    "consola.ttf": ("Consolas", False), "times.ttf": ("Times New Roman", False), "timesbd.ttf": ("Times New Roman", True),
}


class _Kopf(ctypes.Structure):
    _fields_ = [("biSize", wintypes.DWORD), ("biWidth", wintypes.LONG), ("biHeight", wintypes.LONG), ("biPlanes", wintypes.WORD),
                ("biBitCount", wintypes.WORD), ("biCompression", wintypes.DWORD), ("biSizeImage", wintypes.DWORD),
                ("biXPelsPerMeter", wintypes.LONG), ("biYPelsPerMeter", wintypes.LONG), ("biClrUsed", wintypes.DWORD),
                ("biClrImportant", wintypes.DWORD)]


class _BitmapInfo(ctypes.Structure):
    _fields_ = [("kopf", _Kopf), ("farben", wintypes.DWORD * 3)]


_gdi.CreateCompatibleDC.restype, _gdi.CreateCompatibleDC.argtypes = wintypes.HDC, [wintypes.HDC]
_gdi.CreateDIBSection.restype = wintypes.HBITMAP
_gdi.CreateDIBSection.argtypes = [wintypes.HDC, ctypes.POINTER(_BitmapInfo), wintypes.UINT, ctypes.POINTER(ctypes.c_void_p), wintypes.HANDLE, wintypes.DWORD]
_gdi.SelectObject.restype, _gdi.SelectObject.argtypes = wintypes.HGDIOBJ, [wintypes.HDC, wintypes.HGDIOBJ]
_gdi.CreateFontW.restype = wintypes.HFONT
_gdi.CreateFontW.argtypes = [ctypes.c_int] * 5 + [wintypes.DWORD] * 8 + [wintypes.LPCWSTR]
_gdi.TextOutW.restype, _gdi.TextOutW.argtypes = wintypes.BOOL, [wintypes.HDC, ctypes.c_int, ctypes.c_int, wintypes.LPCWSTR, ctypes.c_int]
_gdi.GetTextExtentPoint32W.restype, _gdi.GetTextExtentPoint32W.argtypes = wintypes.BOOL, [wintypes.HDC, wintypes.LPCWSTR, ctypes.c_int, ctypes.POINTER(wintypes.SIZE)]
_gdi.SetTextColor.argtypes, _gdi.SetBkMode.argtypes = [wintypes.HDC, wintypes.COLORREF], [wintypes.HDC, ctypes.c_int]
_gdi.DeleteObject.argtypes, _gdi.DeleteDC.argtypes = [wintypes.HGDIOBJ], [wintypes.HDC]
_schriften: dict[Schrift, wintypes.HFONT] = {}


def _font(s: Schrift) -> wintypes.HFONT:
    if s not in _schriften:
        _schriften[s] = _gdi.CreateFontW(-s.groesse, 0, 0, 0, 700 if s.fett else 400, 0, 0, 0, 1, 0, 0, CLEARTYPE, 0, s.familie)
    return _schriften[s]


def _leinwand(breite: int, hoehe: int) -> tuple:
    """Top-down 32-bit bitmap in a memory device context: (dc, bitmap, pixel pointer)."""
    dc = _gdi.CreateCompatibleDC(None)
    info = _BitmapInfo()
    info.kopf.biSize, info.kopf.biWidth, info.kopf.biHeight = ctypes.sizeof(_Kopf), breite, -hoehe
    info.kopf.biPlanes, info.kopf.biBitCount = 1, 32
    bits = ctypes.c_void_p()
    bmp = _gdi.CreateDIBSection(dc, ctypes.byref(info), 0, ctypes.byref(bits), None, 0)
    _gdi.SelectObject(dc, bmp)
    _gdi.SetBkMode(dc, DURCHSICHTIG)
    return dc, bmp, bits


def text_breite(s: str, schrift: Schrift) -> int:
    dc, bmp, _ = _leinwand(8, 8)
    _gdi.SelectObject(dc, _font(schrift))
    masse = wintypes.SIZE()
    _gdi.GetTextExtentPoint32W(dc, s, len(s), ctypes.byref(masse))
    _gdi.DeleteObject(bmp)
    _gdi.DeleteDC(dc)
    return masse.cx


def text_zeichnen(im: Image.Image, texte: list) -> Image.Image:
    """Draws (x, y, text, font, (r, g, b)) entries onto a copy of the image."""
    breite, hoehe = im.size
    dc, bmp, bits = _leinwand(breite, hoehe)
    try:
        ctypes.memmove(bits, im.tobytes("raw", "BGRX"), breite * hoehe * 4)
        for x, y, s, schrift, (r, g, b) in texte:
            _gdi.SelectObject(dc, _font(schrift))
            _gdi.SetTextColor(dc, r | g << 8 | b << 16)
            _gdi.TextOutW(dc, int(x), int(y), s, len(s))
        return Image.frombuffer("RGB", (breite, hoehe), ctypes.string_at(bits, breite * hoehe * 4), "raw", "BGRX", 0, 1).copy()
    finally:
        _gdi.DeleteObject(bmp)
        _gdi.DeleteDC(dc)
