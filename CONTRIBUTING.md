# Contributing to PrivateShot

Thank you for helping improve PrivateShot. Because PrivateShot is a security- and privacy-critical offline tool, contributions follow strict, lightweight engineering gates.

## Contribution Rules

1. **One issue = one small, focused PR**: Open or comment on an issue before starting large changes so scope and security invariants are aligned upfront.
2. **Developer Certificate of Origin (DCO) required**: Sign off every commit with `git commit -s` (`Signed-off-by: Name <email>`).
3. **Zero real PII & zero leaks**:
   - Never commit real screenshots, real personal names, emails, phone numbers, IBANs, secrets, `.env*` files, private IP addresses, or absolute local file paths.
   - Use exclusively synthetic dummy data (e.g., `Max Mustermann`, `alice@example.com`, RFC-5737 IPs `192.0.2.x`, official test IBANs) and relative paths.
   - Never commit large third-party model weights (`models/ner_mbert_*`, `models/lfm_bpe.bin`) or compiled binaries (`*.exe`, `*.dll`).
4. **Preserve hard security invariants**:
   - `PrivateShot.exe` must never import network DLLs (`ws2_32.dll`, `wininet.dll`, `winhttp.dll`, `mswsock.dll`).
   - All export paths (save, quick-save, clipboard) must continue using the single shared burn path (`src/native/redaction_ops.cpp`) and `SecureZeroAndVerify()`.
   - Never pass raw pointers through Win32 window messages (`PostMessage` / `SendMessage`).
5. **Tests & reproducibility required**: Every bug fix or feature PR must include a deterministic offline test (or reproduction case) and pass all local checks before review.

## Local Verification Checklist

Run these commands from the repository root before opening a PR:

```powershell
python scripts/check_public_hygiene.py
python -m ruff check .
python -m mypy
python scripts/fetch_models.py --verify-only   # or without --verify-only on first run
python build_native.py
python benchmarks/build_bench.py
python -m pytest tests/ -v
```

## Code Style

- **C++17 (`src/native/`)**: Compiles cleanly with MSVC `/std:c++17 /W3 /EHsc /MT /utf-8`. Prefer pure, testable helper modules (`redaction_ops.*`, `monitor_geometry.*`, `quick_export.*`) over growing `main_win32.cpp`.
- **Python (`src/`, `scripts/`, `tests/`)**: Must pass `ruff check .` and `mypy` as configured in `pyproject.toml`.

## Review Policy

All pull requests require maintainer review (`@Ralle1976`) and green CI (`hygiene-and-lint` + `windows-build-and-test`) before merge.
