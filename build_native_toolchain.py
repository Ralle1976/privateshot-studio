"""MSVC/Windows SDK discovery, process runner and SHA-256 code signing for the native build.

Split out of build_native.py so the release script keeps one responsibility per file.
build_native.py re-exports these names, so existing imports keep working.
"""

from __future__ import annotations

import os
import subprocess
from pathlib import Path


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


# HasPrivateKey only reports that a certificate carries key provider info; it stays
# True when the key container itself is gone. signtool then drops the certificate at
# its private-key filter with "No certificates were found that met all the given
# criteria" and the build dies at its first sign step. Only a test signature proves
# the key is usable.
_TEST_KEY_SIGNATURE_PS = (
    "function Test-KeyUsable($cert) { "
    "  try { "
    "    $rsa = [System.Security.Cryptography.X509Certificates.RSACertificateExtensions]::GetRSAPrivateKey($cert); "
    "    if ($null -eq $rsa) { return $false }; "
    "    $null = $rsa.SignData([byte[]](1,2,3), [System.Security.Cryptography.HashAlgorithmName]::SHA256, "
    "[System.Security.Cryptography.RSASignaturePadding]::Pkcs1); "
    "    return $true "
    "  } catch { return $false } "
    "} "
)

# Windows PowerShell queries every drive at startup and blocks while one is
# unresponsive, so waiting for it without a limit looks like a hung build.
_POWERSHELL_TIMEOUT_SECONDS = 180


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
        + _TEST_KEY_SIGNATURE_PS
        + "$scope = 'CURRENTUSER'; "
        "$existing = Get-ChildItem Cert:\\CurrentUser\\My -ErrorAction SilentlyContinue | "
        "Where-Object { $_.HasPrivateKey -and $_.Subject -like '*PrivateShot Offline Security*' "
        "-and ($_.EnhancedKeyUsageList | Where-Object { $_.ObjectId -eq '1.3.6.1.5.5.7.3.3' }) "
        "-and $_.NotAfter -gt (Get-Date).AddDays(7) } | "
        "Where-Object { Test-KeyUsable $_ } | "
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
        "    if (-not (Test-KeyUsable $existing)) { throw 'new CURRENTUSER code signing key cannot sign' }; "
        "  } catch { "
        "    $scope = 'LOCALMACHINE'; "
        "    $existing = Get-ChildItem Cert:\\LocalMachine\\My -ErrorAction SilentlyContinue | "
        "    Where-Object { $_.HasPrivateKey -and $_.Subject -like '*PrivateShot Offline Security*' "
        "    -and ($_.EnhancedKeyUsageList | Where-Object { $_.ObjectId -eq '1.3.6.1.5.5.7.3.3' }) "
        "    -and $_.NotAfter -gt (Get-Date).AddDays(7) } | "
        "    Where-Object { Test-KeyUsable $_ } | "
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
        "      if (-not (Test-KeyUsable $existing)) { throw 'new LOCALMACHINE code signing key cannot sign' }; "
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
    try:
        res = subprocess.run(
            [ps_exe, "-NoProfile", "-NonInteractive", "-Command", ps_script],
            capture_output=True,
            text=True,
            errors="replace",
            check=False,
            env=ps_env,
            timeout=_POWERSHELL_TIMEOUT_SECONDS,
        )
    except subprocess.TimeoutExpired as exc:
        raise RuntimeError(
            "Code-signing cert setup: Windows PowerShell did not answer within "
            f"{_POWERSHELL_TIMEOUT_SECONDS} seconds. It queries every drive at startup and blocks while one "
            "is unresponsive; check for a stuck or disconnected drive, then rebuild."
        ) from exc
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

