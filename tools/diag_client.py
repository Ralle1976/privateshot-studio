#!/usr/bin/env python3
"""Local SID + DPAPI authenticated diagnostic client for PrivateShot v3.1.0.

100% Python standard library + Win32 ctypes (0 third-party dependencies, 0 network).
Connects exclusively to \\\\.\\pipe\\PrivateShot_Diag_<UserSID> under the same logged-in
Windows user and decrypts <config_dir>\\diag_session.dpapi via CryptUnprotectData.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from typing import Any, Dict

from diag_config import discover_active_session, unique_output_path
from diag_dpapi import dpapi_unprotect_token
from diag_pipe import send_pipe_request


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
        description="Lokales SID+DPAPI-geschuetztes Diagnose-Werkzeug fuer PrivateShot v3.1.0",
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
        help="Liest den aktuellen Screenshot-Editor-Zustand (Koordinaten & Vertrauenswerte; optionales Diagnose-PNG)",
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

        req: Dict[str, Any] = {"auth": auth_token}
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
        # The answer names no path (block N): where the picture went is what this client asked for.
        if resp.get("png_saved") and req.get("out_png"):
            print(f"Diagnose-PNG gespeichert: {req['out_png']}")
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
