# Security & GDPR Verification Guide

PrivateShot Studio is designed so security teams, IT admins, and GDPR officers can verify every claim locally on the binary — without trusting marketing copy.

## 1. Verify Zero Network DLLs (PE Import Table)

Run directly on `PrivateShot.exe`:

```powershell
.\PrivateShot.exe --inspect-resources
```

Confirm `"zero_network_dlls": true`. You can independently inspect the PE Import Address Table with `dumpbin /imports PrivateShot.exe` or Python `pefile` — `ws2_32.dll`, `wininet.dll`, `winhttp.dll`, `mswsock.dll`, and `dnsapi.dll` are absent.

## 2. Verify Operation Under Strict Outbound Firewall Block

```powershell
$exe = (Resolve-Path .\PrivateShot.exe).Path
New-NetFirewallRule -DisplayName "Audit-Block-PrivateShot" -Direction Outbound -Program $exe -Action Block | Out-Null
try {
    $p = Start-Process -FilePath $exe -ArgumentList "--self-test", ".\fw_audit_out.png" -Wait -PassThru -NoNewWindow
    Write-Host "ExitCode=$($p.ExitCode) OutputExists=$(Test-Path .\fw_audit_out.png)"
} finally {
    Remove-NetFirewallRule -DisplayName "Audit-Block-PrivateShot" -ErrorAction SilentlyContinue
}
```

This exact check runs automatically on every commit in GitHub Actions (`.github/workflows/ci.yml`).

## 3. Verify Pixel-Level Burn-Before-Annotate Order

```powershell
.\PrivateShot.exe --test-v2-workflow
.\PrivateShot.exe --test-v3-annotations
```

`--test-v3-annotations` executes 70 assertions including a byte-for-byte proof that overlapping highlighters, flood-fills, arrows, and crops are always composited **after** `Blackout`, `Pixelate`, `Blur`, or `SmartFill` have irreversibly overwritten the underlying PII pixels.

## 4. Verify Zero-PII Knowledge Storage & Portable Footprint

- **Portable mode (`portable.mode`):** Keeps UI settings and local DPAPI-wrapped hashes inside the portable directory — zero writes to Windows Registry or `%APPDATA%`.
- **Standard mode (`%APPDATA%\PrivateShot\privateshot_heuristics.json`):** Stores only keyed 64-bit `HMAC-SHA-256` hashes (key wrapped by Windows DPAPI for the current user) and numeric 24D weights — zero plaintext personal names.
- **Layer-B Knowledge Packs (`--validate-knowledge-pack`):** Hard validator rejects any pack containing `learned_*_hashes`, `hash_key_dpapi`, `@`, plaintext words in regexes, ReDoS nested quantifiers, or poisoned weights (`L2 > 3.2`).

## 5. Verify the Opt-in IP Protection Layer

An IPv4/IPv6 literal is an online identifier (GDPR Art. 4(1)), but the very same shape is a software version in a build log — so the layer is **off by default**.

```powershell
.\PrivateShot.exe --self-test .\ip_layer_out.png
```

The native gate exercises both states of the layer: with the layer off, **no** `IP_ADDRESS` region is produced at all; with the layer on, RFC 5737 literals (`192.0.2.x`, `198.51.100.x`, `203.0.113.x`) are redacted, while version shapes (`1.2.3.4`) and loopback addresses (`127.0.0.1`) stay untouched.

In the UI the layer is the seventh entry of the protection-layer menu (`F4` → *IP-Adressen (IPv4/IPv6-Literale) — Opt-in*). The choice is stored in `privateshot_ui.cfg` (schema version 3); an existing configuration never switches the layer on by itself. For a single run, `PrivateShot.exe --enable-ip-address` switches it on without writing the configuration file.

## 6. Honest Scope & Residual Risks

- OCR detects **printed text only** — faces, signatures, handwriting, and stamps require manual masking (`M`).
- Always review yellow `▲ REVIEW` boxes before exporting or copying sensitive screenshots. Every export path (clipboard `F10`, quick-save `F11`, save dialog, File Guard commit) asks about the open doubts first, and the success message states plainly when they stay visible.
- File Guard (`F9`) inspects images, PDFs (max 50 pages, flattened image-PDF export), `.msg`, and `.eml` — not `.docx`/`.xlsx`/`.pptx` or file metadata (EXIF/PDF properties).
