#!/usr/bin/env python3
"""Local SID + DPAPI authenticated diagnostic client for PrivateShot v1.9.0.

100% Python standard library + Win32 ctypes (0 third-party dependencies, 0 network).
Connects exclusively to \\\\.\\pipe\\PrivateShot_Diag_<UserSID> under the same logged-in
Windows user and decrypts <config_dir>\\diag_session.dpapi via CryptUnprotectData.
"""

from __future__ import annotations

import argparse
import ctypes
import json
import os
import sys
import time
from ctypes import wintypes
from pathlib import Path
from typing import Any, ClassVar

GENERIC_READ = 0x80000000
GENERIC_WRITE = 0x40000000
OPEN_EXISTING = 3
INVALID_HANDLE_VALUE = ctypes.c_void_p(-1).value

ERROR_FILE_NOT_FOUND = 2
ERROR_BROKEN_PIPE = 109
ERROR_PIPE_BUSY = 231
ERROR_MORE_DATA = 234

CRYPTPROTECT_UI_FORBIDDEN = 0x1


class DATA_BLOB(ctypes.Structure):
    _fields_: ClassVar = [
        ("cbData", wintypes.DWORD),
        ("pbData", ctypes.POINTER(ctypes.c_ubyte)),
    ]


kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
crypt32 = ctypes.WinDLL("crypt32", use_last_error=True)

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

kernel32.LocalFree.argtypes = [ctypes.c_void_p]
kernel32.LocalFree.restype = ctypes.c_void_p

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


def candidate_config_dirs(explicit_dir: str | None) -> list[Path]:
    if explicit_dir:
        return [Path(explicit_dir).expanduser().resolve()]

    cands: list[Path] = []

    # 1. Explicit isolated heuristics path environment variable (used by tests & dev runs)
    heur_env = os.environ.get("PRIVATESHOT_HEURISTICS_PATH", "").strip()
    if heur_env:
        hp = Path(heur_env).expanduser()
        cands.append(hp if hp.is_dir() else hp.parent)

    # 2. Portable mode in cwd / project root / build dir
    repo_root = Path(__file__).resolve().parent.parent
    cwd = Path.cwd()
    portable_dirs: list[Path] = []
    fallback_local_dirs: list[Path] = []
    for d in [cwd, repo_root, repo_root / "build"]:
        if (d / "portable.mode").is_file() or (d / "privateshot_heuristics.json").is_file():
            portable_dirs.append(d)
        else:
            fallback_local_dirs.append(d)
    cands.extend(portable_dirs)

    # 3. Standard %APPDATA%\PrivateShot directory
    appdata = os.environ.get("APPDATA", "").strip()
    if appdata:
        cands.append(Path(appdata) / "PrivateShot")

    cands.extend(fallback_local_dirs)

    # Deduplicate while preserving priority order
    seen: set[str] = set()
    unique: list[Path] = []
    for c in cands:
        try:
            key = str(c.resolve()).lower()
        except OSError:
            key = str(c).lower()
        if key not in seen:
            seen.add(key)
            unique.append(c)
    return unique


def discover_active_session(explicit_dir: str | None, wait_ms: int) -> tuple[Path, dict[str, Any], Path]:
    deadline = time.monotonic() + max(0, wait_ms) / 1000.0
    while True:
        dirs = candidate_config_dirs(explicit_dir)
        for cfg_dir in dirs:
            info_file = cfg_dir / "diag_pipe.info"
            if not info_file.is_file():
                continue
            try:
                raw_txt = info_file.read_text(encoding="utf-8").strip()
                if not raw_txt:
                    continue
                if raw_txt.startswith("{"):
                    info = json.loads(raw_txt)
                else:
                    info = {"pipe": raw_txt}
            except (OSError, json.JSONDecodeError):
                continue

            dpapi_rel = info.get("dpapi_file") or "diag_session.dpapi"
            dpapi_path = Path(dpapi_rel)
            if not dpapi_path.is_absolute():
                dpapi_path = cfg_dir / dpapi_path
            if dpapi_path.is_file():
                return cfg_dir, info, dpapi_path

        if time.monotonic() >= deadline:
            checked = ", ".join(str(d) for d in dirs)
            raise FileNotFoundError(
                "Keine aktive PrivateShot Diagnose-Pipe gefunden (diag_pipe.info / diag_session.dpapi fehlt). "
                "Bitte in PrivateShot unter Datei-Waechter [F9] unten links "
                "'Lokale Diagnose-Pipe' aktivieren oder mit '--enable-diag-pipe' starten. "
                f"Gepruefte Ordner: {checked}"
            )
        time.sleep(0.15)


def dpapi_unprotect_token(dpapi_path: Path) -> str:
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


def send_pipe_request(pipe_name: str, payload: dict[str, Any], timeout_ms: int = 5000) -> dict[str, Any]:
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


def unique_output_path(path: Path) -> Path:
    """Pick a free file name next to `path`.

    The app never overwrites an existing file with a diagnostic PNG, so the client
    resolves a free name itself and reports the path the app actually wrote.
    """
    if not path.exists():
        return path
    stem, suffix = path.stem, path.suffix
    for index in range(1, 1000):
        candidate = path.with_name(f"{stem}_{index}{suffix}")
        if not candidate.exists():
            return candidate
    raise FileExistsError(f"Kein freier Dateiname neben {path} gefunden.")


def build_arg_parser() -> argparse.ArgumentParser:
    sub_common = argparse.ArgumentParser(add_help=False)
    sub_common.add_argument(
        "--config-dir",
        default=argparse.SUPPRESS,
        help="Optionales Verzeichnis mit diag_pipe.info und diag_session.dpapi",
    )
    sub_common.add_argument(
        "--wait-ms",
        type=int,
        default=argparse.SUPPRESS,
        help="Maximale Wartezeit in ms, falls PrivateShot gerade erst startet (Standard: 6000)",
    )

    parser = argparse.ArgumentParser(
        prog="diag_client.py",
        description="Lokales SID+DPAPI-geschuetztes Diagnose-Werkzeug fuer PrivateShot v1.9.0",
    )
    parser.add_argument(
        "--config-dir",
        default=None,
        help="Optionales Verzeichnis mit diag_pipe.info und diag_session.dpapi",
    )
    parser.add_argument(
        "--wait-ms",
        type=int,
        default=6000,
        help="Maximale Wartezeit in ms, falls PrivateShot gerade erst startet (Standard: 6000)",
    )
    sub = parser.add_subparsers(dest="subcmd", required=True)

    sub.add_parser("ping", parents=[sub_common], help="Prueft Erreichbarkeit und Version der lokalen Pipe")
    sub.add_parser("status", parents=[sub_common], help="Liest Live-Status von Datei-Waechter & Screenshot-Editor")

    p_findings = sub.add_parser("findings", parents=[sub_common], help="Listet aktuelle Datei-Waechter-Treffer auf")
    p_findings.add_argument("--limit", type=int, default=50, help="Maximale Trefferanzahl (Standard: 50)")

    p_ins_f = sub.add_parser(
        "inspect-finding",
        parents=[sub_common],
        help="Analysiert eine gefundene Datei/Seite im Detail und speichert optional ein Diagnose-PNG",
    )
    p_ins_f.add_argument("--uid", type=int, required=True, help="UID des Treffers aus 'findings'")
    p_ins_f.add_argument("--page", type=int, default=0, help="0-basierter Seitenindex (Standard: 0)")
    p_ins_f.add_argument("--out", default=None, help="Optionaler Zielpfad fuer halbtransparentes Diagnose-PNG")

    p_ins_e = sub.add_parser(
        "inspect-editor",
        parents=[sub_common],
        help="Liest den aktuellen Screenshot-Editor-Zustand (Tokens, Regionen & optionales Diagnose-PNG)",
    )
    p_ins_e.add_argument("--out", default=None, help="Optionaler Zielpfad fuer halbtransparentes Diagnose-PNG")

    p_ctrl = sub.add_parser(
        "control",
        parents=[sub_common],
        help="Steuert den Datei-Waechter-Scanner (start_scan, stop_scan, scan_folder)",
    )
    p_ctrl.add_argument(
        "--op",
        choices=["start_scan", "stop_scan", "scan_folder"],
        required=True,
        help="Auszufuehrende Steueroperation",
    )
    p_ctrl.add_argument("--path", default=None, help="Zielordner fuer --op scan_folder (muss in einem ueberwachten Ordner liegen)")

    return parser


def main(argv: list[str] | None = None) -> int:
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    if hasattr(sys.stderr, "reconfigure"):
        sys.stderr.reconfigure(encoding="utf-8")

    parser = build_arg_parser()
    args = parser.parse_args(argv)

    if args.subcmd == "control" and args.op == "scan_folder" and not args.path:
        parser.error("--op scan_folder erfordert --path <ordner>")

    try:
        cfg_dir, info, dpapi_path = discover_active_session(args.config_dir, args.wait_ms)
        pipe_name = str(info.get("pipe") or info.get("pipe_name") or "").strip()
        if not pipe_name:
            raise RuntimeError(f"Ungueltige diag_pipe.info ohne Pipe-Namen in {cfg_dir}")

        auth_token = dpapi_unprotect_token(dpapi_path)

        req: dict[str, Any] = {"auth": auth_token}
        if args.subcmd == "ping":
            req["cmd"] = "ping"
        elif args.subcmd == "status":
            req["cmd"] = "status"
        elif args.subcmd == "findings":
            req["cmd"] = "findings"
            req["limit"] = max(1, int(args.limit))
        elif args.subcmd == "inspect-finding":
            req["cmd"] = "inspect_finding"
            req["uid"] = int(args.uid)
            req["page"] = max(0, int(args.page))
            if args.out:
                out_p = Path(args.out).expanduser().resolve()
                out_p.parent.mkdir(parents=True, exist_ok=True)
                req["out_png"] = str(unique_output_path(out_p))
        elif args.subcmd == "inspect-editor":
            req["cmd"] = "inspect_editor"
            if args.out:
                out_p = Path(args.out).expanduser().resolve()
                out_p.parent.mkdir(parents=True, exist_ok=True)
                req["out_png"] = str(unique_output_path(out_p))
        elif args.subcmd == "control":
            req["cmd"] = "control"
            req["op"] = args.op
            if args.path:
                req["path"] = str(Path(args.path).expanduser().resolve())

        resp = send_pipe_request(pipe_name, req, timeout_ms=max(5000, args.wait_ms))
        print(json.dumps(resp, ensure_ascii=False, indent=2))
        return 0 if resp.get("ok", True) else 1
    except Exception as exc:
        err_obj = {
            "ok": False,
            "error": str(exc),
            "error_type": type(exc).__name__,
        }
        print(json.dumps(err_obj, ensure_ascii=False, indent=2))
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
