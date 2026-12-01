# Security Policy

## Supported Versions

| Version | Supported |
| :--- | :--- |
| `2.0.x` | Yes |
| `< 2.0` | No |

## Reporting a Vulnerability

Please **do not** open public GitHub issues for security vulnerabilities.

Instead, report vulnerabilities privately via **GitHub Security Advisories** ("Report a vulnerability" in the repository's **Security** tab) with:
- A clear description of the issue and affected component (`src/native/...`, `src/pipeline/...`, installer, or build script).
- Minimal reproduction steps using **strictly synthetic data** (never attach real screenshots, real personal data, or private documents).
- Expected vs. actual behavior and impact assessment.

## Security Scope

PrivateShot is a local, offline Windows desktop application. In-scope security surfaces include:
- **Offline / zero-network enforcement**: Any unexpected network DLL import in `PrivateShot.exe` IAT or network egress from runtime workers.
- **RAM zeroization & disk hygiene**: Unredacted pixel data written to `%TEMP%`, clipboard, or left unzeroed after export/wipe.
- **Redaction bypasses**: Export paths bypassing `redaction_ops` / `ApplyRedactionsAndZero` or leaking text layers in flattened PDFs.
- **Local IPC & Win32 surfaces**: Named pipe DACL/token bypasses (`diag_pipe.cpp`), window-message memory corruption, DLL search-order hijacking, ReDoS in custom learned regexes.
- **Path traversal & installer safety**: CWE-22 escapes in `model_manifest.py`, File Guard root/exclusion bypasses, unsafe deletion or argument injection in `PrivateShot-Setup.exe`.

## Out of Scope

- OCR recognition limitations of `Windows.Media.Ocr` on heavily compressed or tiny fonts (tracked as regular quality issues).
- Windows SmartScreen warnings on locally self-signed development builds without an OV/EV code-signing certificate.
- Vulnerabilities requiring physical access or existing arbitrary code execution under the same user account outside PrivateShot's documented IPC boundaries.
