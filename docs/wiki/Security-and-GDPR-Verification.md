# Security & GDPR Verification Guide

PrivateShot Studio is built so security teams, IT admins, and GDPR officers can verify every claim locally on the compiled binary (`main` @ Waves 16–20 + opt-in IP protection layer) without trusting marketing prose.

---

## 1. Verify Zero Network DLLs (PE Import Table)

Run directly on `PrivateShot.exe`:

```powershell
.\PrivateShot.exe --inspect-resources
```

Confirm `"zero_network_dlls": true`. You can independently inspect the PE Import Address Table with `dumpbin /imports PrivateShot.exe` or Python `pefile` — `ws2_32.dll`, `wininet.dll`, `winhttp.dll`, `mswsock.dll`, and `dnsapi.dll` are absent (14 clean Windows/CRT/GDI+ DLL imports only).

---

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

This exact check runs in GitHub Actions (`.github/workflows/ci.yml`), alongside Python-level socket blocking tests (`tests/test_hardening_infra.py`).

---

## 3. Verify Pixel Destruction, Export Order & Adaptive Blur

```powershell
.\PrivateShot.exe --test-v2-workflow
.\PrivateShot.exe --test-v3-annotations
.\PrivateShot.exe --test-blur-scale
.\PrivateShot.exe --test-export-policy
```

- **`--test-v3-annotations` (`70/70` checks):** Byte-for-byte proof that overlapping highlighters, flood-fills, arrows, and crops always composite **after** `Blackout`, `Pixelate`, `Blur`, or `SmartFill` have overwritten the underlying PII pixels.
- **`--test-blur-scale` (Wave 20, `12/12` checks):** Verifies that the Gaussian/box blur radius scales proportionally with the box height (`radius = clamp(box_h / 2, 12, 72)`) rather than staying fixed, preventing legible large-font text through blurred boxes.
- **Wave 19 Export-Reread Gate (`benchmarks/studio_export_leak_gate.py`):** Runs real scenes through `PrivateShot.exe --redact-png` (`ApplyRedactionsAndZero`) and verifies both deterministic pixel destruction and an independent OCR model family pass over the written output.

---

## 4. Verify Unified Export Doubt Gate & Clipboard Privacy

- All four export paths — **Clipboard (`F10`)**, **Quick-Save (`F11`)**, **Save Dialog**, and **File Guard (`F9`) Commit** — route through one gate (`ResolveExportDoubts`).
- If any yellow `▲ REVIEW` box remains open, export pauses and asks: **Yes** (redact doubts), **No** (export visible with explicit warning in completion message), or **Cancel**.
- `F10` clipboard copy clears history/cloud exclusion formats (`ExcludeClipboardContentFromMonitorProcessing`, `CanIncludeInClipboardHistory`) so redacted or intermediate content is not uploaded to Windows Cloud Clipboard.

---

## 5. Verify Zero-PII Knowledge Storage & Portable Footprint

- **Portable mode (`portable.mode` beside `PrivateShot.exe`):** Keeps `privateshot_ui.cfg` and local DPAPI-wrapped hashes inside the portable directory — zero writes to Windows Registry or `%APPDATA%`.
- **Standard mode (`%APPDATA%\PrivateShot\privateshot_heuristics.json`):** Stores only keyed 64-bit `HMAC-SHA-256` hashes (key wrapped by Windows DPAPI for the current user) and numeric 24D weights — zero plaintext personal names.
- **Layer-B Knowledge Packs (`--validate-knowledge-pack`):** Hard validator rejects any pack containing `learned_*_hashes`, `hash_key_dpapi`, `@`, plaintext words in regexes, ReDoS nested quantifiers, or poisoned weights (`L2 > 3.2`).
- **Refused packs write nothing (`--test-knowledge-pack`, part `win32_knowledge_pack_reject.h`):** The self-test drives the import way itself (`MergeKnowledgePackFile`), not the validator alone. A valid pack proves first that the way does write; then ten refused packs follow — keys and hashes of another installation, a foreign format name, a weight outside its bounds, a rule with raw digits (the validator refuses four or more in a row), a share path behind two forward slashes (both raw and JSON-escaped), words behind the pack, an empty file, a missing file, and a valid pack whose profile cannot be written (rolled back in memory without touching a user profile under `%APPDATA%`) — and after each the learning file is read back byte for byte and every field of the stats is compared. A profile from another user or machine is opened the way a start opens it: its keyed hashes are dropped, its commits stay, and its key is not in the file the next learning step writes. Expected lines: `knowledge pack: 10 packs refused on the import way, the profile as it was after each (block N8)` and the pass line of the caller, which ends `refused packs leave the profile as it was (N8)`. **Honest limits:** a pack carries no checksum and nothing that says where it comes from, so a change inside its bounds is a valid pack and is taken; the self-test measures that limit instead of hiding it.
- **Image file opening & Scroll capture:** Opened files (`Ctrl+O` / drag & drop) never touch `"Recent"` lists, show only the bare file name in banners, and overwrite raw buffers with `RtlSecureZeroMemory` + `0x00` byte verification (`SecureZeroAndVerify`) before release.

---

## 6. Verify the Session Boundaries

What the program does when a session reaches its edge — a raised start, a second instance, a lock, standby, a changed monitor setup, a damaged settings file — is tabulated in [Einstellungen & Schutzebenen](Einstellungen-und-Schutzebenen.md). Four of those rules are measured on the shipped binary:

```powershell
.\PrivateShot.exe --test-diag-pipe
.\PrivateShot.exe --test-knowledge-pack
.\PrivateShot.exe --test-file-guard
.\PrivateShot.exe --test-session-limits
.\PrivateShot.exe --test-settings
```

- **`--test-diag-pipe`:** Expected line `[PASS] DiagPipe self-test passed (SID DACL + PIPE_REJECT_REMOTE_CLIENTS + DPAPI 256-bit token verified, … answers carry no text, picture or path …)`. Every answer of the run is measured against a block list — fields with recognized text or reason, path and picture fields, drive paths, picture signatures; the list itself is proven on answers that carry each of the three.
- **`--test-knowledge-pack`:** See section 5 — refused packs leave the learning file as it was.
- **`--test-file-guard`:** Expected lines `[PASS] N9 copies:`, `[PASS] N9 own output:`, `[PASS] N9 second scan:`, `[PASS] N9 changed file:`, `[PASS] N9 new judgement:` and `[PASS] N9 learning step:`, plus `[PASS] multi-frame images:` (on the real watcher). The guard's own output (`<name>_geschwaerzt`) goes through no scan again, however late a synchroniser reports it; a file the live way read is not read twice while it stays as it is, and another mask, engine, or learning step empties that memory. "Nothing came" is read after a measured time only: three seconds at the least, or as long again as the live find took.
- **`--test-session-limits`:** Expected line `session limits: this run is raised` or `… not raised`. The line says what the token of this very run is, nothing more — it predicts nothing about a plain start. The switch lies before the start gate, so the self-test runs raised too, and the line says so then.
- **`--test-settings`:** A settings file with rubbish in every place ends up at the defaults: a value outside its bounds costs its field the default, a value that cannot be read ends the reading, so that field and the ones after it keep theirs. The save goes through a file beside the old one and leaves either the old or the new file, never half of one. No desktop needed — the exit code is the verdict.

A lock, standby and a real monitor change cannot be raised by a self-test: it exercises their abort paths on the windows, the system event itself stays a hand test.

---

## 7. Verify the Opt-in IP Protection Layer

An IPv4/IPv6 literal is an online identifier (GDPR Art. 4(1)), but the identical syntax represents a software version in developer logs — so the layer is **off by default**.

```powershell
.\PrivateShot.exe --self-test .\ip_layer_out.png
```

- With the layer **off**, zero `IP_ADDRESS` regions are emitted.
- With the layer **on** (`F4` → *IP-Adressen (IPv4/IPv6-Literale) — Opt-in*, persisted in `privateshot_ui.cfg` schema v3, or `--enable-ip-address` for one run without saving), RFC 5737 literals and bracketed port forms (`[2001:db8::1]:443`, `[203.0.113.9]:443`) are redacted while version-prefixed quads (`Version 2.3.4.5`) and loopback addresses stay untouched.
- Zero `ws2_32.dll` / `inet_pton` calls: pure deterministic string parsing in `src/native/ip_detect.cpp`.

---

## 8. Honest Scope, Threat Boundaries & Residual Risks

- **T6 — Pagefile & Hibernation (Honest Limit of "RAM-only"):** User-mode `VirtualLock` is not applied globally to multi-megabyte screen buffers; Windows pagefile (`pagefile.sys`) or hibernation (`hiberfil.sys`) on an unencrypted OS drive can still capture process pages under memory pressure. Enable BitLocker / encrypted pagefile in enterprise deployments.
- **Windows Error Reporting:** The OS may write process memory into crash reports (WER/minidumps). On managed desks suppress error reports for PrivateShot.
- **Knowledge packs carry no origin:** A pack has no checksum and nothing that says where it comes from — a change inside its bounds is a valid pack. Import packs from your own source only.
- **The file guard decides by name:** Every file of the form `<name>_geschwaerzt` (also with ` (2)` or a number behind it) counts as the guard's own copy and is never scanned, wherever it comes from. Rename it to have it scanned.
- **Printed Text Scope:** OCR detects printed text only — faces, signatures, handwriting, and graphical stamps require manual masking (`M`).
- **Large-Font & `ß` Edge Cases:** Large headers or unusual foreground/background contrasts can split glyphs on the OCR frontend (`S16`, `S28` documented corpus status). Always review yellow `▲ REVIEW` boxes before exporting.
- **File Guard (`F9`) Scope:** Inspects images (a multi-page TIFF or an animated GIF is a page per picture, also as a mail attachment), PDFs (max 50 pages, exported as flattened image-PDFs), `.msg`, and `.eml` — not `.docx`/`.xlsx`/`.pptx` or hidden container EXIF/PDF metadata streams beyond pixel flattening.
- **Older Release Advisory:** Public tag `v3.0.0` predates the export doubt gate, ink growth fix, IP layer, and Wave 20 adaptive blur fix (`v3.1.0` predates Wave 20 adaptive blur). Always inspect release checksums (`SHA256SUMS.txt`) and use the current build or `Schwärzen` / `Smart-Fill` for highest certainty.
