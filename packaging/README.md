# Packaging templates — winget & Scoop

Status:
- **winget (`microsoft/winget-pkgs` PR `#500041`)**: submitted for `v3.1.0` portable zip (`PrivateShot-Studio-v3.1.0-Portable-win64.zip`, `PrivateShot_Portable_v3.1.0\PrivateShot.exe`), mirroring the exact upstream manifest and verified release hash.
- **Scoop**: `v3.1.0` portable zip hash populated from the published `v3.1.0` release; bucket submission remains `waiting_go`.

These manifests target release **v3.1.0** and its published artifacts:

- `PrivateShot-Studio-v3.1.0-Setup.exe` (user-space installer, no admin rights)
- `PrivateShot-Studio-v3.1.0-Portable-win64.zip` (zero-footprint portable)
- `SHA256SUMS.txt` (hashes of both artifacts)

## Verify hashes against the release

At every release update, verify the SHA-256 of the published artifact from `SHA256SUMS.txt` against the downloaded file itself:

```powershell
Get-FileHash .\PrivateShot-Studio-v3.1.0-Setup.exe   # must match SHA256SUMS.txt
Get-FileHash .\PrivateShot-Studio-v3.1.0-Portable-win64.zip
```

Never submit a hash that was not taken from the published `SHA256SUMS.txt` or
verified against the downloaded artifact.

## winget (microsoft/winget-pkgs)

Tree: `winget/manifests/r/Ralle1976/PrivateShotStudio/3.1.0/` (three files,
schema `ManifestVersion: 1.6.0`, synced with `microsoft/winget-pkgs` PR `#500041`):

| File | Purpose |
|------|---------|
| `Ralle1976.PrivateShotStudio.yaml` | version manifest |
| `Ralle1976.PrivateShotStudio.installer.yaml` | installer manifest (`zip` / nested `portable` -> `PrivateShot_Portable_v3.1.0\PrivateShot.exe`) |
| `Ralle1976.PrivateShotStudio.locale.en-US.yaml` | metadata, MIT license, description, tags |

Update steps for new versions:

1. Fork or sync `microsoft/winget-pkgs`.
2. Copy the `winget/manifests/r/Ralle1976/PrivateShotStudio/<version>/` tree into the fork.
3. Update `PackageVersion`, `InstallerUrl`, and `InstallerSha256` from the published `SHA256SUMS.txt`.
4. Validate locally: `winget validate --manifest <path-to-manifest-dir>`.
5. Open the PR against `microsoft/winget-pkgs` with the manifest PR template (note: PR `#500041` tracks `3.1.0` using `PrivateShot-Studio-v3.1.0-Portable-win64.zip`).

## Scoop

File: `scoop/privateshot-studio.json` — a single JSON manifest for the portable
zip (`PrivateShot_Portable_v3.1.0\PrivateShot.exe` plus `portable.mode` marker), verified
against `package_portable.py`.

Two ways to publish:

1. Own bucket: create a repo (e.g. `Ralle1976/scoop-bucket`), add the manifest
   under `bucket/privateshot-studio.json`, then users add with
   `scoop bucket add ralle1976 https://github.com/Ralle1976/scoop-bucket`.
2. Community bucket PR (e.g. `ScoopInstaller/Main` or `Extras`) — their
   inclusion rules (maintained project, stable URLs) apply.

The `autoupdate.hash` block reads future hashes from each release's
`SHA256SUMS.txt` (`extract` picks the line for the portable zip); `3.1.0` already
carries the verified `SHA256SUMS.txt` digest.
