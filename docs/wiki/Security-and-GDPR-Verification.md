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

The native gate exercises both states of the layer: with the layer off, **no** `IP_ADDRESS` region is produced at all; with the layer on, RFC 5737 literals (`192.0.2.x`, `198.51.100.x`, `203.0.113.x`) are redacted, while version shapes (`1.2.3.4`) and loopback addresses (`127.0.0.1`) stay untouched. The engine self-test also pins the version rule from both sides: `Version 2.3.4.5` stays untouched, the same quad alone on its line and behind any other word (`2.3.4.5 release`) is redacted, and the word does not reach a quad with a port (`2.3.4.5:8443` behind it is redacted). Both engines fold that word before they compare it, so a cue word with an accent (`Versión 2.3.4.5`) and a glued label with a misread letter (`versiøn:2.3.4.5`) leave the quad untouched as well. A login is not split from its host, and its name is read in lower-case letters only: behind one with a misread letter (`versiøn@2.3.4.5`) the quad is redacted as an address. A quad built only from 0 and 1 that ends in 1 (`0.0.0.1`) and one that repeats its first digit (`0.0.0.5`) are redacted as well, although they have the version shape — it is the shape of the public resolvers. The bracketed form (`[2001:db8::1]:443`, `[203.0.113.9]:443`) is redacted as well; only a valid port (1–65535) may follow the closing bracket, and the version-shape and loopback rules apply to the host inside.

An address is also read the way tools print it, not only as a bare literal: as the host of a URL (`https://192.0.2.5/admin`), behind a label printed without a space (`Host:198.51.100.7:443`), with a path behind it (`192.0.2.5/admin`, `192.0.2.0/24`), with a remark in brackets printed without a space (`192.0.2.5(Preferred)`, the way `ipconfig` prints the address it works with), behind a login (`user@192.0.2.5`, `root@203.0.113.5:/etc/config`, `user@192.0.2.5:~$`) and as a Windows network path (`\\192.0.2.5\share`). An address in the path of a URL (`https://server/192.0.2.5`) names no host and is not flagged. A zero that the text recognition read as another sign is read as a zero inside the digit groups of the literal — octets, port, hextets and the dotted quad at the end of an IPv6 literal, where `e` stays the hex digit it always was. `ø` and `Ø` are read the same way by the IBAN rule. The signs are the ones a probe of the Windows text recognition produced (12 to 32 px, light and dark sheets): `e`, `ø` and `Ø` in Consolas (`192.e.2.5`, `192.ø.2.5`), `@` in Cascadia Mono (`192.@.2.5`), `o` and `O` in Courier New, Segoe UI and Calibri (`root@203.O.113.5`). They count nowhere else: the `@` between a login and its host stays the separator, whichever `@` of the word it is (`user@2@3.@.113.5`, `@user@192.0.2.5`), and a version or a loopback address is still left out when its zero was misread (`1.e.3.4`, `127.e.e.1`). A sign inside a word makes the word no label of the IP layer (`H@st:198.51.100.7:443`), so the address behind it stays readable without being flagged. A number behind the colon of a login is a port and must be valid, read with these signs as well: an invalid one hides the address (`user@192.0.2.5:8@443`), anything else behind the colon leaves the host an address (`user@192.0.2.5:22a`). Nothing else is repaired, because nothing checks a digit put in the place of another sign. `tests/test_native_ip_address.py` covers the URL forms, `tests/test_ip_version_context.py` the glued labels, `tests/test_ip_notations.py` the path, bracketed remark, login and network-path forms and `tests/test_ip_notation_rules.py` the token rules of the Python pipeline on their own; the last two scene files run every scene through both engines on the same token boxes.

In the UI the layer is the seventh entry of the protection-layer menu (`F4` → *IP-Adressen (IPv4/IPv6-Literale) — Opt-in*). The choice is stored in `privateshot_ui.cfg` (schema version 3); an existing configuration never switches the layer on by itself. For a single run, `PrivateShot.exe --enable-ip-address` switches it on without writing the configuration file.

## 6. Honest Scope & Residual Risks

- OCR detects **printed text only** — faces, signatures, handwriting, and stamps require manual masking (`M`).
- The opt-in IP layer leaves three things readable without flagging them: loopback addresses (`127.0.0.1`, `::1`); a dotted quad of four single-digit groups led by 0 or 1 (`1.2.3.4`), with or without a port, read as a software version — a quad built only from 0 and 1 that ends in 1 and one that repeats its first digit are addresses; and a literal followed by a number that is no valid port (`203.0.113.9:0`, `203.0.113.9:99999`).
- The layer trusts **one** cue: a bare dotted quad printed right behind a word that ends in "version" (`Version 2.3.4.5`), behind a label glued to it (`version=2.3.4.5`) with a path behind it (`2.3.4.5/x64`) or with a remark in brackets behind it (`5.15.0.56(x64)`) is read as a software version and stays readable. An address printed directly behind such a word is neither redacted nor flagged — mask it by hand (`M`). The word counts only where the text recognition puts it in front of the quad on the same line: lost by the reading, printed on a line of its own (`Version:` above the quad) or one word away (`Version 15 of 2.3.4.5`), the quad is an address unless it has the version shape.
- The layer finds what the text recognition read. A zero it read as another sign is repaired inside the digit groups (section 5). Anything else it misreads in an address stays readable without being flagged: another digit read as a letter (`5` as `s` in Courier New at 12 px), an unreadable glyph, a literal it splits into touching tokens (`[2001`, `:db8::`, `1` from a bracketed IPv6 address in a monospace font), and an address it does not read at all — the German OCR language of the test node does not read IPv6 lines with `::` at most sizes. Joining touching tokens and a second reading of an unreadable crop are not built.
- Always review yellow `▲ REVIEW` boxes before exporting or copying sensitive screenshots. Every export path (clipboard `F10`, quick-save `F11`, save dialog, File Guard commit) asks about the open doubts first, and the success message states plainly when they stay visible.
- File Guard (`F9`) inspects images, PDFs (max 50 pages, flattened image-PDF export), `.msg`, and `.eml` — not `.docx`/`.xlsx`/`.pptx` or file metadata (EXIF/PDF properties).
