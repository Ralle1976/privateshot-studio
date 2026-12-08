"""Builds build/bench/bench_eval.exe (engine obj + embedded model resources) for headless benchmarking.

A target is rebuilt when an input is newer or the target is missing - a bench-only
run must never link yesterday's engine over today's sources. The plan of targets
and inputs lives in benchmarks/binary_freshness.py; the test guard reads the same
plan, so the benchmark is stale exactly when this builder would compile again (it
links on every run).
`tests/test_build_bench_stale.py` holds that line.
"""
from __future__ import annotations

import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from build_native import find_toolchain

sys.path.insert(0, str(ROOT / "benchmarks"))
from binary_freshness import ENGINE_MODULES, RESOURCE, bench_plan, stale


def run_tool(cmd: list[str], env: dict[str, str]) -> tuple[int, str]:
    # cl.exe reports in the console code page (German umlauts are not UTF-8 there)
    res = subprocess.run(cmd, env=env, cwd=str(ROOT), capture_output=True)
    raw = res.stdout + res.stderr
    try:
        return res.returncode, raw.decode("utf-8")
    except UnicodeDecodeError:
        return res.returncode, raw.decode("cp1252", errors="replace")


def build_step(cmd: list[str], env: dict[str, str], fehler: str) -> None:
    code, text = run_tool(cmd, env)
    if code != 0:
        print(text)
        raise SystemExit(fehler)
    warn = [line for line in text.splitlines() if "warning" in line or "error" in line]
    if warn:
        print("\n".join(warn[:20]))


def main() -> None:
    tc = find_toolchain()
    out_dir = ROOT / "build" / "bench"
    out_dir.mkdir(parents=True, exist_ok=True)
    native = ROOT / "src" / "native"
    env = os.environ.copy()
    env["PATH"] = f"{tc['vc_bin']};{tc['sdk_bin']};{env.get('PATH', '')}"
    env["INCLUDE"] = ";".join(str(p) for p in [
        tc["vc_inc"], tc["sdk_inc"] / "ucrt", tc["sdk_inc"] / "um", tc["sdk_inc"] / "shared",
        tc["sdk_inc"] / "winrt", tc["sdk_inc"] / "cppwinrt"])
    env["LIB"] = ";".join(str(p) for p in [tc["vc_lib"], tc["sdk_lib"] / "ucrt" / "x64", tc["sdk_lib"] / "um" / "x64"])
    common = [str(tc["vc_bin"] / "cl.exe"), "/nologo", "/c", "/O2", "/EHsc", "/std:c++17",
              "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8", f"/I{native}"]
    rc = str(tc["sdk_bin"] / "rc.exe")
    link = str(tc["vc_bin"] / "link.exe")
    for ziel, eingaenge in bench_plan(ROOT):
        if not any(stale(ziel, q) for q in eingaenge if q.is_file()):
            continue
        quelle = str(eingaenge[0])
        if ziel.suffix == ".res":
            build_step([rc, "/nologo", f"/fo{ziel}", quelle], env, "resource compile failed")
        else:
            build_step([*common, f"/Fo{ziel}", quelle], env, "compile failed")
    res = out_dir.parent / RESOURCE[1]
    objs = [str(out_dir / obj) for _, obj in ENGINE_MODULES]
    code, text = run_tool([link, "/nologo", "/SUBSYSTEM:CONSOLE", f"/OUT:{out_dir / 'bench_eval.exe'}",
                           str(out_dir / "bench_eval.obj"), *objs,
                           str(res),
                           "kernel32.lib", "user32.lib", "gdi32.lib", "ole32.lib", "gdiplus.lib", "windowsapp.lib"], env)
    if code != 0:
        print(text)
        raise SystemExit("link failed")
    dll = out_dir / "onnxruntime.dll"
    if not dll.exists():
        import shutil
        shutil.copy2(ROOT / "build" / "onnxruntime.dll", dll)
    print("bench_eval.exe built")


if __name__ == "__main__":
    main()
