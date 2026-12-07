"""Builds build/bench/bench_eval.exe (engine obj + embedded model resources) for headless benchmarking.

An object is rebuilt when its source is newer or the object is missing - a
bench-only run must never link yesterday's engine over today's sources.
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

# The engine objects the benchmark links, in link order.
ENGINE_MODULES = (
    ("privateshot_inference.cpp", "psi.obj"),
    ("name_list.cpp", "name_list.obj"),
    ("name_in_filename.cpp", "name_in_filename.obj"),
    ("key_rescue.cpp", "key_rescue.obj"),
    ("credential_label.cpp", "credential_label.obj"),
    ("card_glue.cpp", "card_glue.obj"),
    ("label_glue.cpp", "label_glue.obj"),
    ("label_value.cpp", "label_value.obj"),
    ("fragment_anchor.cpp", "fragment_anchor.obj"),
    ("redaction_ops.cpp", "redaction_ops.obj"),
    ("ip_detect.cpp", "ip_detect.obj"),
)

# The embedded model resources the link eats, compiled with rc.exe like
# build_native.py does. Stale alongside the objects: yesterday's resources
# behind today's engine would benchmark the wrong vocabulary.
RESOURCE = ("resources.rc", "resources.res")


def _stale(obj: Path, src: Path) -> bool:
    """A missing object, or one older than its source, would make the link stale."""
    return not obj.exists() or obj.stat().st_mtime < src.stat().st_mtime


def run_tool(cmd: list[str], env: dict[str, str]) -> tuple[int, str]:
    # cl.exe reports in the console code page (German umlauts are not UTF-8 there)
    res = subprocess.run(cmd, env=env, cwd=str(ROOT), capture_output=True)
    raw = res.stdout + res.stderr
    try:
        return res.returncode, raw.decode("utf-8")
    except UnicodeDecodeError:
        return res.returncode, raw.decode("cp1252", errors="replace")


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
    cl = str(tc["vc_bin"] / "cl.exe")
    link = str(tc["vc_bin"] / "link.exe")
    res = out_dir.parent / RESOURCE[1]
    if _stale(res, native / RESOURCE[0]):
        rc = str(tc["sdk_bin"] / "rc.exe")
        code, text = run_tool([rc, "/nologo", f"/fo{res}", str(native / RESOURCE[0])], env)
        if code != 0:
            print(text)
            raise SystemExit("resource compile failed")
    common = [cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8", f"/I{native}"]
    jobs = []
    for src, obj in ENGINE_MODULES:
        if _stale(out_dir / obj, native / src):
            jobs.append([*common, f"/Fo{out_dir / obj}", str(native / src)])
    if _stale(out_dir / "bench_eval.obj", ROOT / "benchmarks" / "bench_eval.cpp"):
        jobs.append([*common, f"/Fo{out_dir / 'bench_eval.obj'}", str(ROOT / "benchmarks" / "bench_eval.cpp")])
    for cmd in jobs:
        code, text = run_tool(cmd, env)
        if code != 0:
            print(text)
            raise SystemExit("compile failed")
        warn = [line for line in text.splitlines() if "warning" in line or "error" in line]
        if warn:
            print("\n".join(warn[:20]))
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
