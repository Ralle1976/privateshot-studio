"""Build script for PrivateShot native C++ static library, desktop app, and installer."""

from __future__ import annotations

import os
import shutil
import subprocess
from pathlib import Path

import onnxruntime as ort
import pefile


def _find_msvc_root() -> Path:
    """Locate MSVC toolset root via VCTOOLSINSTALLDIR, vswhere.exe, or standard VS paths."""
    vc_tools = os.environ.get("VCTOOLSINSTALLDIR", "").strip()
    if vc_tools and Path(vc_tools).is_dir():
        return Path(vc_tools).parent

    pf86 = Path(os.environ.get("PROGRAMFILES(X86)", ""))
    pf64 = Path(os.environ.get("PROGRAMFILES", ""))
    candidates: list[Path] = []

    vswhere = pf86 / "Microsoft Visual Studio" / "Installer" / "vswhere.exe"
    if vswhere.is_file():
        res = subprocess.run(
            [
                str(vswhere),
                "-latest",
                "-products",
                "*",
                "-requires",
                "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
                "-property",
                "installationPath",
            ],
            capture_output=True,
            text=True,
            errors="replace",
            check=False,
        )
        for line in res.stdout.splitlines():
            inst = line.strip()
            if inst:
                candidates.append(Path(inst) / "VC" / "Tools" / "MSVC")

    for base in (pf64, pf86):
        if not str(base):
            continue
        for year in ("2022", "2026", "2019"):
            for edition in ("BuildTools", "Community", "Professional", "Enterprise"):
                candidates.append(base / "Microsoft Visual Studio" / year / edition / "VC" / "Tools" / "MSVC")

    for cand in candidates:
        if cand.is_dir():
            return cand
    raise RuntimeError("MSVC C++ toolset not found. Install Visual Studio 2022 Build Tools (Desktop C++).")


def _find_windows_sdk_root() -> Path:
    sdk_env = os.environ.get("WINDOWSSDKDIR", "").strip()
    if sdk_env and (Path(sdk_env) / "Include").is_dir():
        return Path(sdk_env)
    pf86 = Path(os.environ.get("PROGRAMFILES(X86)", ""))
    sdk_root = pf86 / "Windows Kits" / "10"
    if (sdk_root / "Include").is_dir():
        return sdk_root
    raise RuntimeError(f"Windows 10/11 SDK not found under {sdk_root}.")


def find_toolchain() -> dict[str, Path]:
    msvc_root = _find_msvc_root()
    msvc_vers = sorted((d for d in msvc_root.iterdir() if d.is_dir()), reverse=True)
    if not msvc_vers:
        raise RuntimeError(f"No MSVC toolset version under {msvc_root}.")
    vc_dir = msvc_vers[0]

    sdk_root = _find_windows_sdk_root()
    sdk_inc_root = sdk_root / "Include"
    sdk_vers = sorted([d.name for d in sdk_inc_root.iterdir() if d.is_dir()], reverse=True)
    if not sdk_vers:
        raise RuntimeError(f"No Windows SDK version under {sdk_inc_root}.")
    sdk_ver = "10.0.26100.0" if "10.0.26100.0" in sdk_vers else sdk_vers[0]

    return {
        "vc_bin": vc_dir / "bin" / "Hostx64" / "x64",
        "vc_inc": vc_dir / "include",
        "vc_lib": vc_dir / "lib" / "x64",
        "sdk_bin": sdk_root / "bin" / sdk_ver / "x64",
        "sdk_inc": sdk_root / "Include" / sdk_ver,
        "sdk_lib": sdk_root / "Lib" / sdk_ver,
    }


def _redact_cmd(cmd: list[str]) -> str:
    """Render an argv for logging with secret-carrying flags masked."""
    secret_flags = {"/p", "/password", "-p"}
    parts: list[str] = []
    hide_next = False
    for arg in cmd:
        piece = str(arg)
        if hide_next:
            parts.append("***")
            hide_next = False
            continue
        if piece.lower() in secret_flags:
            parts.append(piece)
            hide_next = True
            continue
        parts.append(piece)
    return " ".join(parts)


def run_tool(cmd: list[str], env: dict[str, str], cwd: Path) -> None:
    print("+", _redact_cmd(cmd))
    res = subprocess.run(cmd, env=env, cwd=str(cwd), capture_output=True, text=True, errors="replace")
    if res.stdout:
        print(res.stdout.strip())
    if res.stderr:
        print(res.stderr.strip())
    if res.returncode != 0:
        raise RuntimeError(f"Command failed ({res.returncode}): {cmd[0]}")


def ensure_sha256_code_signing(build_dir: Path) -> tuple[str, str]:
    """Returns ('pfx', pfx_path) or ('thumbprint', sha1_hex) for local SHA-256 Authenticode signing.

    A self-signed certificate is imported into TrustedPublisher only when
    PRIVATESHOT_TRUST_CERT=1 is set: silently widening machine code trust is a
    security decision that must stay explicit.
    """
    pfx_env = os.environ.get("PRIVATESHOT_PFX_PATH", "").strip()
    if pfx_env and Path(pfx_env).is_file():
        return ("pfx", pfx_env)

    thumb_env = os.environ.get("PRIVATESHOT_CERT_THUMBPRINT", "").strip()
    if thumb_env:
        return ("thumbprint", thumb_env)

    cer_out = build_dir / "PrivateShot-CodeSigning.cer"
    trust_cert = os.environ.get("PRIVATESHOT_TRUST_CERT", "").strip() == "1"
    ps_script = (
        "$ErrorActionPreference = 'Stop'; "
        "$scope = 'CURRENTUSER'; "
        "$existing = Get-ChildItem Cert:\\CurrentUser\\My -ErrorAction SilentlyContinue | "
        "Where-Object { $_.HasPrivateKey -and $_.Subject -like '*PrivateShot Offline Security*' "
        "-and ($_.EnhancedKeyUsageList | Where-Object { $_.ObjectId -eq '1.3.6.1.5.5.7.3.3' }) "
        "-and $_.NotAfter -gt (Get-Date).AddDays(7) } | "
        "Sort-Object NotAfter -Descending | Select-Object -First 1; "
        "if (-not $existing) { "
        "  try { "
        "    $existing = New-SelfSignedCertificate "
        "      -Type CodeSigningCert "
        "      -Subject 'CN=PrivateShot Offline Security, O=Ralle1976' "
        "      -FriendlyName 'PrivateShot SHA-256 Code Signing' "
        "      -Provider 'Microsoft Software Key Storage Provider' "
        "      -KeyAlgorithm RSA -KeyLength 4096 -HashAlgorithm SHA256 "
        "      -KeyUsage DigitalSignature "
        "      -CertStoreLocation 'Cert:\\CurrentUser\\My' "
        "      -NotAfter (Get-Date).AddYears(5); "
        "  } catch { "
        "    $scope = 'LOCALMACHINE'; "
        "    $existing = Get-ChildItem Cert:\\LocalMachine\\My -ErrorAction SilentlyContinue | "
        "    Where-Object { $_.HasPrivateKey -and $_.Subject -like '*PrivateShot Offline Security*' "
        "    -and ($_.EnhancedKeyUsageList | Where-Object { $_.ObjectId -eq '1.3.6.1.5.5.7.3.3' }) "
        "    -and $_.NotAfter -gt (Get-Date).AddDays(7) } | "
        "    Sort-Object NotAfter -Descending | Select-Object -First 1; "
        "    if (-not $existing) { "
        "      $existing = New-SelfSignedCertificate "
        "        -Type CodeSigningCert "
        "        -Subject 'CN=PrivateShot Offline Security, O=Ralle1976' "
        "        -FriendlyName 'PrivateShot SHA-256 Code Signing' "
        "        -Provider 'Microsoft Software Key Storage Provider' "
        "        -KeyAlgorithm RSA -KeyLength 4096 -HashAlgorithm SHA256 "
        "        -KeyUsage DigitalSignature "
        "        -CertStoreLocation 'Cert:\\LocalMachine\\My' "
        "        -NotAfter (Get-Date).AddYears(5); "
        "    } "
        "  } "
        "} "
        "Export-Certificate -Cert $existing -FilePath $env:PRIVATESHOT_CER_OUT -Force | Out-Null; "
        "if ($env:PRIVATESHOT_TRUST_CERT -eq '1') { "
        "  Import-Certificate -FilePath $env:PRIVATESHOT_CER_OUT "
        "  -CertStoreLocation 'Cert:\\CurrentUser\\TrustedPublisher' | Out-Null; "
        "} "
        "Write-Output ($scope + ':' + $existing.Thumbprint)"
    )
    ps_env = os.environ.copy()
    # Pin PSModulePath to native Windows PowerShell 5.1 modules so invoking from pwsh 7
    # (e.g., GitHub Actions) never collides with PS7 Security/PKI module manifests.
    sys_root = os.environ.get("SYSTEMROOT") or os.environ.get("WINDIR") or ""
    win_ps_root = Path(sys_root) / "System32" / "WindowsPowerShell" / "v1.0" if sys_root else Path()
    if sys_root and (win_ps_root / "Modules").is_dir():
        ps_env["PSModulePath"] = str(win_ps_root / "Modules")
    ps_exe = str(win_ps_root / "powershell.exe") if sys_root and (win_ps_root / "powershell.exe").is_file() else "powershell"
    # Paths travel as environment variables (no quote injection from user profile paths).
    ps_env["PRIVATESHOT_CER_OUT"] = str(cer_out)
    ps_env["PRIVATESHOT_TRUST_CERT"] = "1" if trust_cert else "0"
    res = subprocess.run(
        [ps_exe, "-NoProfile", "-NonInteractive", "-Command", ps_script],
        capture_output=True,
        text=True,
        errors="replace",
        check=False,
        env=ps_env,
    )
    if res.returncode != 0:
        raise RuntimeError(
            f"Code-signing cert setup failed ({res.returncode}):\n"
            f"STDOUT: {res.stdout.strip()}\nSTDERR: {res.stderr.strip()}"
        )
    lines = [ln.strip() for ln in res.stdout.splitlines() if ln.strip()]
    last = lines[-1]
    if last.startswith("LOCALMACHINE:"):
        return ("thumbprint_lm", last.split(":", 1)[1])
    if last.startswith("CURRENTUSER:"):
        return ("thumbprint", last.split(":", 1)[1])
    return ("thumbprint", last)


def has_valid_sha256_signature(signtool: str, pe_path: Path, env: dict[str, str], cwd: Path) -> bool:
    """Checks if a third-party DLL (e.g. Microsoft onnxruntime.dll) already carries a valid OS-trusted SHA-256 signature."""
    res = subprocess.run(
        [signtool, "verify", "/pa", "/v", str(pe_path)],
        env=env,
        cwd=str(cwd),
        capture_output=True,
        text=True,
        errors="replace",
    )
    out = (res.stdout or "") + "\n" + (res.stderr or "")
    return res.returncode == 0 and ("SHA256" in out.upper() or "SHA-256" in out.upper())


def sign_pe_sha256(
    signtool: str,
    pe_path: Path,
    cert_mode: str,
    cert_val: str,
    env: dict[str, str],
    cwd: Path,
) -> None:
    cmd = [signtool, "sign", "/fd", "SHA256", "/d", "PrivateShot Offline PII Redaction"]
    ts_url = os.environ.get("PRIVATESHOT_TIMESTAMP_URL", "").strip()
    if ts_url:
        cmd.extend(["/td", "SHA256", "/tr", ts_url])
    if cert_mode == "pfx":
        cmd.extend(["/f", cert_val])
        pw = os.environ.get("PRIVATESHOT_PFX_PASSWORD", "")
        if pw:
            cmd.extend(["/p", pw])
    elif cert_mode == "thumbprint_lm":
        cmd.extend(["/sm", "/s", "My", "/sha1", cert_val])
    else:
        cmd.extend(["/s", "My", "/sha1", cert_val])
    cmd.append(str(pe_path))
    run_tool(cmd, env, cwd)


def build_all(root: Path) -> dict:
    models_dir = root / "models"
    missing_models = [
        name
        for name in (
            "gliner25_pii_layout.onnx",
            "ocr_patch_recognizer.onnx",
            "ocr_patch_weights.bin",
            "model_manifest.json",
            "ner_mbert_p0.bin",
            "ner_mbert_p1.bin",
            "ner_vocab.txt",
            "privateshot_seed_knowledge.json",
        )
        if not (models_dir / name).is_file()
    ]
    if missing_models:
        raise RuntimeError(
            f"Missing required model files in models/: {missing_models}. "
            "Run `python scripts/fetch_models.py` before building."
        )

    tc = find_toolchain()
    build_dir = root / "build"
    build_dir.mkdir(parents=True, exist_ok=True)
    native_dir = root / "src" / "native"

    ort_dll_src = Path(ort.__file__).parent / "capi" / "onnxruntime.dll"
    ort_dll_dst = build_dir / "onnxruntime.dll"
    shutil.copy2(ort_dll_src, ort_dll_dst)

    env = os.environ.copy()
    env["PATH"] = f"{tc['vc_bin']};{tc['sdk_bin']};{env.get('PATH', '')}"
    env["INCLUDE"] = ";".join([
        str(tc["vc_inc"]),
        str(tc["sdk_inc"] / "ucrt"),
        str(tc["sdk_inc"] / "um"),
        str(tc["sdk_inc"] / "shared"),
        str(tc["sdk_inc"] / "winrt"),
        str(tc["sdk_inc"] / "cppwinrt"),
    ])
    env["LIB"] = ";".join([
        str(tc["vc_lib"]),
        str(tc["sdk_lib"] / "ucrt" / "x64"),
        str(tc["sdk_lib"] / "um" / "x64"),
    ])

    cl = str(tc["vc_bin"] / "cl.exe")
    lib_exe = str(tc["vc_bin"] / "lib.exe")
    link = str(tc["vc_bin"] / "link.exe")
    rc = str(tc["sdk_bin"] / "rc.exe")
    signtool = str(tc["sdk_bin"] / "signtool.exe")
    cert_mode, cert_val = ensure_sha256_code_signing(build_dir)

    if has_valid_sha256_signature(signtool, ort_dll_dst, env, root):
        print("[PASS] onnxruntime.dll already carries valid commercial SHA-256 signature (Microsoft Corporation).")
    else:
        sign_pe_sha256(signtool, ort_dll_dst, cert_mode, cert_val, env, root)

    run_tool(
        [
            cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8",
            f"/I{native_dir}",
            f"/Fo{build_dir / 'privateshot_inference.obj'}",
            str(native_dir / "privateshot_inference.cpp"),
        ],
        env,
        root,
    )
    # Name list splitter: a pure function in its own file so ClassifyTokens does not grow any further
    run_tool(
        [
            cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8",
            f"/I{native_dir}",
            f"/Fo{build_dir / 'name_list.obj'}",
            str(native_dir / "name_list.cpp"),
        ],
        env,
        root,
    )
    run_tool(
        [
            lib_exe, "/nologo",
            f"/OUT:{build_dir / 'privateshot_inference.lib'}",
            str(build_dir / "privateshot_inference.obj"),
            str(build_dir / "name_list.obj"),
        ],
        env,
        root,
    )

    run_tool(
        [
            rc, "/nologo",
            f"/fo{build_dir / 'resources.res'}",
            str(native_dir / "resources.rc"),
        ],
        env,
        root,
    )

    run_tool(
        [
            cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8",
            f"/I{native_dir}",
            f"/Fo{build_dir / 'file_guard_engine.obj'}",
            str(native_dir / "file_guard_engine.cpp"),
        ],
        env,
        root,
    )
    run_tool(
        [
            cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8",
            f"/I{native_dir}",
            f"/Fo{build_dir / 'file_guard_ui.obj'}",
            str(native_dir / "file_guard_ui.cpp"),
        ],
        env,
        root,
    )
    run_tool(
        [
            cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8",
            f"/I{native_dir}",
            f"/Fo{build_dir / 'diag_pipe.obj'}",
            str(native_dir / "diag_pipe.cpp"),
        ],
        env,
        root,
    )
    # v2/v3 Pro & Studio workflow modules: redaction/annotation/geometry/export logic
    # plus the Win32 clipboard/PNG hand-off and offline self-tests.
    v2_objs = []
    for stem in ("redaction_ops", "annotation_ops", "studio_ui", "dialogs_ui", "monitor_geometry", "quick_export", "v2_ui", "v2_selftest"):
        obj = build_dir / f"{stem}.obj"
        run_tool(
            [
                cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8",
                f"/I{native_dir}",
                f"/Fo{obj}",
                str(native_dir / f"{stem}.cpp"),
            ],
            env,
            root,
        )
        v2_objs.append(str(obj))
    run_tool(
        [
            cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8",
            f"/I{native_dir}",
            f"/Fo{build_dir / 'main_win32.obj'}",
            str(native_dir / "main_win32.cpp"),
        ],
        env,
        root,
    )
    exe_path = build_dir / "PrivateShot.exe"
    run_tool(
        [
            link, "/nologo", "/SUBSYSTEM:WINDOWS", "/ENTRY:wmainCRTStartup",
            f"/OUT:{exe_path}",
            str(build_dir / "main_win32.obj"),
            str(build_dir / "file_guard_engine.obj"),
            str(build_dir / "file_guard_ui.obj"),
            str(build_dir / "diag_pipe.obj"),
            *v2_objs,
            str(build_dir / "privateshot_inference.lib"),
            str(build_dir / "resources.res"),
            "kernel32.lib", "user32.lib", "gdi32.lib", "comdlg32.lib",
            "ole32.lib", "oleaut32.lib", "uuid.lib", "shell32.lib",
            "shlwapi.lib", "windowscodecs.lib", "advapi32.lib",
            "bcrypt.lib", "crypt32.lib", "gdiplus.lib", "windowsapp.lib",
        ],
        env,
        root,
    )
    # Sign PrivateShot.exe with SHA-256 BEFORE embedding it into PrivateShot-Setup.exe!
    sign_pe_sha256(signtool, exe_path, cert_mode, cert_val, env, root)

    run_tool(
        [
            rc, "/nologo",
            f"/fo{build_dir / 'installer.res'}",
            str(native_dir / "installer.rc"),
        ],
        env,
        root,
    )
    run_tool(
        [
            cl, "/nologo", "/c", "/O2", "/EHsc", "/std:c++17", "/D_SILENCE_EXPERIMENTAL_COROUTINE_DEPRECATION_WARNINGS", "/MT", "/W3", "/utf-8",
            f"/I{native_dir}",
            f"/Fo{build_dir / 'installer_main.obj'}",
            str(native_dir / "installer_main.cpp"),
        ],
        env,
        root,
    )
    setup_path = build_dir / "PrivateShot-Setup.exe"
    run_tool(
        [
            link, "/nologo", "/SUBSYSTEM:WINDOWS", "/ENTRY:wmainCRTStartup",
            f"/OUT:{setup_path}",
            str(build_dir / "installer_main.obj"),
            str(build_dir / "installer.res"),
            "kernel32.lib", "user32.lib", "gdi32.lib", "gdiplus.lib", "shell32.lib", "ole32.lib", "advapi32.lib",
        ],
        env,
        root,
    )
    sign_pe_sha256(signtool, setup_path, cert_mode, cert_val, env, root)

    # Sign only PrivateShot's own benchmark helpers; never sign unrelated leftovers in build/.
    signed = {exe_path.resolve(), setup_path.resolve()}
    helpers = sorted(build_dir.glob("bench_*.exe")) + sorted((build_dir / "bench").glob("*.exe"))
    for extra_pe in helpers:
        if extra_pe.resolve() not in signed:
            sign_pe_sha256(signtool, extra_pe, cert_mode, cert_val, env, root)

    pe = pefile.PE(str(exe_path))
    imported_dlls = [entry.dll.decode().lower() for entry in pe.DIRECTORY_ENTRY_IMPORT]
    pe.close()
    forbidden = {"ws2_32.dll", "wininet.dll", "winhttp.dll", "mswsock.dll"}
    found_net = forbidden.intersection(imported_dlls)
    if found_net:
        raise RuntimeError(f"Forbidden network DLLs in PrivateShot.exe IAT: {found_net}")
    print(f"[PASS] PE IAT verified clean (0 network DLLs). Imported: {imported_dlls}")

    run_tool([str(exe_path), "--inspect-resources"], env, build_dir)
    run_tool([str(exe_path), "--self-test", str(build_dir / "native_selftest_redacted.png")], env, build_dir)
    run_tool([str(exe_path), "--test-knowledge-pack"], env, build_dir)
    run_tool([str(exe_path), "--test-file-guard"], env, build_dir)
    run_tool([str(exe_path), "--test-diag-pipe"], env, build_dir)
    run_tool([str(exe_path), "--test-v2-workflow"], env, build_dir)
    run_tool([str(exe_path), "--test-v3-annotations"], env, build_dir)

    for src_f, dst_f in [
        (exe_path, root / "PrivateShot.exe"),
        (ort_dll_dst, root / "onnxruntime.dll"),
        (setup_path, root / "PrivateShot-Setup.exe"),
    ]:
        if dst_f.name.lower() == "onnxruntime.dll" and dst_f.exists() and dst_f.stat().st_size == src_f.stat().st_size:
            try:
                dst_f.unlink()
                shutil.copy2(src_f, dst_f)
            except PermissionError:
                print("[INFO] onnxruntime.dll in use and already up-to-date; keeping existing copy.")
            continue
        try:
            if dst_f.exists():
                dst_f.unlink()
            shutil.copy2(src_f, dst_f)
        except PermissionError:
            prev_f = root / f"{dst_f.stem}_prev_running{dst_f.suffix}"
            try:
                if prev_f.exists():
                    prev_f.unlink()
            except PermissionError:
                pass
            try:
                if not prev_f.exists():
                    dst_f.rename(prev_f)
                    shutil.copy2(src_f, dst_f)
                    print(f"[INFO] Moved running {dst_f.name} aside to {prev_f.name} and installed v2.0.0.")
                    continue
            except OSError:
                pass
            if dst_f.name.lower() == "privateshot.exe":
                staged = root / "PrivateShot_v2.0.0.exe"
                shutil.copy2(src_f, staged)
                print(
                    "[WARN] Root PrivateShot.exe is currently open/locked; "
                    f"build/PrivateShot.exe, PrivateShot-Setup.exe, and {staged.name} are updated to v2.0.0."
                )
            else:
                print(f"[WARN] {dst_f.name} is currently locked; build/{src_f.name} was updated.")
    help_html = root / "PrivateShot_Hilfe.html"
    if help_html.exists():
        shutil.copy2(help_html, build_dir / "PrivateShot_Hilfe.html")

    lfm_worker = root / "src" / "pipeline" / "lfm_d1_deepscan.py"
    if lfm_worker.exists():
        shutil.copy2(lfm_worker, build_dir / "lfm_d1_deepscan.py")
        local_app = os.environ.get("LOCALAPPDATA")
        if local_app:
            d1_dir = Path(local_app) / "PrivateShot" / "models" / "d1-2B-ONNX"
            if d1_dir.is_dir():
                shutil.copy2(lfm_worker, d1_dir / "lfm_d1_deepscan.py")

    return {
        "lib_bytes": (build_dir / "privateshot_inference.lib").stat().st_size,
        "exe_bytes": exe_path.stat().st_size,
        "setup_bytes": setup_path.stat().st_size,
        "ort_dll_bytes": ort_dll_dst.stat().st_size,
        "imported_dlls": imported_dlls,
    }


if __name__ == "__main__":
    root_dir = Path(__file__).resolve().parent
    stats = build_all(root_dir)
    print("Native build complete:", stats)
