"""Regression for the code-signing reuse gate: a certificate whose key container is gone.

`build_native_toolchain.ensure_sha256_code_signing` reused a stored PrivateShot
code-signing certificate on `HasPrivateKey` alone. That property only reports that
the certificate carries key provider information; it stays True when the key
container itself is missing. signtool then drops the certificate at its private-key
filter ("No certificates were found that met all the given criteria") and the build
dies at its first sign step. Reuse is now decided by a test signature.

The certificates here live in memory only: the test needs no store, writes none and
leaves nothing behind.
"""

from __future__ import annotations

import os
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

import build_native_toolchain

POWERSHELL = (
    Path(os.environ.get("SYSTEMROOT") or r"C:\Windows") / "System32" / "WindowsPowerShell" / "v1.0" / "powershell.exe"
)

pytestmark = pytest.mark.skipif(
    sys.platform != "win32" or not POWERSHELL.is_file(),
    reason="the signing gate runs in Windows PowerShell 5.1",
)

# CERT_KEY_PROV_INFO_PROP_ID is what HasPrivateKey reads. A container name that was
# never created puts an in-memory certificate into exactly the broken store state.
_ATTACH_MISSING_KEY_INFO = r"""
Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Security.Cryptography.X509Certificates;

public static class MissingKeyInfo {
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct KeyProvInfo {
        [MarshalAs(UnmanagedType.LPWStr)] public string ContainerName;
        [MarshalAs(UnmanagedType.LPWStr)] public string ProviderName;
        public uint ProviderType, Flags, ProvParamCount;
        public IntPtr ProvParam;
        public uint KeySpec;
    }

    [DllImport("crypt32.dll", SetLastError = true)]
    static extern bool CertSetCertificateContextProperty(IntPtr context, uint propertyId, uint flags, IntPtr data);

    public static void Attach(X509Certificate2 certificate, string container) {
        var info = new KeyProvInfo {
            ContainerName = container,
            ProviderName = "Microsoft Software Key Storage Provider",
        };
        IntPtr buffer = Marshal.AllocHGlobal(Marshal.SizeOf(info));
        try {
            Marshal.StructureToPtr(info, buffer, false);
            if (!CertSetCertificateContextProperty(certificate.Handle, 2, 0, buffer))
                throw new Win32Exception(Marshal.GetLastWin32Error());
        } finally { Marshal.FreeHGlobal(buffer); }
    }
}
'@
"""

_EXERCISE = r"""
$ErrorActionPreference = 'Stop'
$request = New-Object System.Security.Cryptography.X509Certificates.CertificateRequest('CN=PrivateShot Gate Test', [System.Security.Cryptography.RSA]::Create(2048), [System.Security.Cryptography.HashAlgorithmName]::SHA256, [System.Security.Cryptography.RSASignaturePadding]::Pkcs1)
$usable = $request.CreateSelfSigned([DateTimeOffset]::Now.AddDays(-1), [DateTimeOffset]::Now.AddDays(1))
$publicOnly = New-Object System.Security.Cryptography.X509Certificates.X509Certificate2(,$usable.RawData)
$orphaned = New-Object System.Security.Cryptography.X509Certificates.X509Certificate2(,$usable.RawData)
[MissingKeyInfo]::Attach($orphaned, 'PrivateShotGateTest-' + [Guid]::NewGuid())
foreach ($name in 'usable', 'publicOnly', 'orphaned') {
    $certificate = Get-Variable -Name $name -ValueOnly
    '{0}: hasKey={1} gate={2}' -f $name, $certificate.HasPrivateKey, (Test-KeyUsable $certificate)
}
"""


@pytest.fixture(scope="module")
def verdicts(tmp_path_factory) -> dict[str, dict[str, bool]]:
    """Certificate case -> what HasPrivateKey says and what the gate decides."""
    script = tmp_path_factory.mktemp("signing_gate") / "gate.ps1"
    script.write_text(
        build_native_toolchain._TEST_KEY_SIGNATURE_PS + _ATTACH_MISSING_KEY_INFO + _EXERCISE, encoding="utf-8"
    )
    proc = subprocess.run(
        [str(POWERSHELL), "-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File", str(script)],
        capture_output=True,
        text=True,
        errors="replace",
        timeout=180,
        check=False,
    )
    assert proc.returncode == 0, proc.stdout + proc.stderr
    out: dict[str, dict[str, bool]] = {}
    for line in proc.stdout.splitlines():
        name, _, fields = line.partition(": ")
        out[name] = {key: value == "True" for key, value in (field.split("=") for field in fields.split())}
    assert list(out) == ["usable", "publicOnly", "orphaned"], proc.stdout
    return out


def test_gate_accepts_a_signing_key(verdicts):
    assert verdicts["usable"] == {"hasKey": True, "gate": True}


def test_gate_rejects_a_public_only_certificate(verdicts):
    assert verdicts["publicOnly"] == {"hasKey": False, "gate": False}


def test_gate_rejects_a_key_container_that_is_gone(verdicts):
    """The state the old filter trusted: HasPrivateKey is True, the key cannot sign."""
    assert verdicts["orphaned"] == {"hasKey": True, "gate": False}


def test_build_decides_reuse_by_the_tested_gate(monkeypatch, tmp_path):
    """The gate under test is the one the build runs, in both store lookups."""
    captured = {}

    def capture_run(cmd, **_kwargs):
        captured["script"] = cmd[-1]
        return subprocess.CompletedProcess(cmd, 0, stdout="CURRENTUSER:ABC\n", stderr="")

    monkeypatch.setattr(subprocess, "run", capture_run)
    for name in ("PRIVATESHOT_PFX_PATH", "PRIVATESHOT_CERT_THUMBPRINT"):
        monkeypatch.delenv(name, raising=False)

    assert build_native_toolchain.ensure_sha256_code_signing(tmp_path) == ("thumbprint", "ABC")

    script = captured["script"]
    assert script.count("Where-Object { Test-KeyUsable $_ }") == 2
    assert build_native_toolchain._TEST_KEY_SIGNATURE_PS.strip() in script


def test_build_fails_fast_when_powershell_hangs(monkeypatch, tmp_path):
    """Windows PowerShell queries every drive at startup and blocks while one is stuck."""
    captured = {}

    def hang(cmd, **kwargs):
        captured["timeout"] = kwargs.get("timeout")
        raise subprocess.TimeoutExpired(cmd, captured["timeout"])

    monkeypatch.setattr(subprocess, "run", hang)
    for name in ("PRIVATESHOT_PFX_PATH", "PRIVATESHOT_CERT_THUMBPRINT"):
        monkeypatch.delenv(name, raising=False)

    with pytest.raises(RuntimeError, match="did not answer within"):
        build_native_toolchain.ensure_sha256_code_signing(tmp_path)
    assert captured["timeout"] == build_native_toolchain._POWERSHELL_TIMEOUT_SECONDS
