<#
.SYNOPSIS
  Optional, SHA-256-verified downloader for the external LiquidAI/d1-2B-ONNX
  multimodal DeepScan weights used by PrivateShot Studio.

.DESCRIPTION
  PrivateShot.exe is compiled with zero network DLLs in its PE Import Address
  Table and works completely standalone without any external LLM.

  If you choose to install the optional multimodal DeepScan layer
  (LiquidAI/d1-2B-ONNX, ~1.95 GB), run this separate, auditable companion script.
  Every downloaded file is verified against its pinned SHA-256 digest before
  being kept, and `lfm_bpe.bin` (LFMBPE01) is compiled locally from the verified
  `tokenizer.json` with zero Python dependency.

.NOTES
  Upstream source : https://huggingface.co/LiquidAI/d1-2B-ONNX
  Upstream license: LFM Open License v1.0 (source-available; free commercial use
                    only for organizations under $10M USD annual revenue).
#>
[CmdletBinding()]
param(
    [string]$TargetDir = "",
    [switch]$AcceptLfmLicense,
    [switch]$VerifyOnly
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$UpstreamRepo = "https://huggingface.co/LiquidAI/d1-2B-ONNX"
$BaseResolveUrl = "$UpstreamRepo/resolve/main"

# Pinned upstream files and SHA-256 digests from LiquidAI/d1-2B-ONNX
$Manifest = @(
    @{ Rel = "onnx/vision_encoder_q8.onnx";      Sha256 = "ea9421f2a7fa8bc401bee96b1077be522b8d448e82e46c9117f2bc90eb01caac" },
    @{ Rel = "onnx/vision_encoder_q8.onnx_data"; Sha256 = "baff3c8cf1dd0b4d8dd3108850558a7f26fafb55367be7bcf98d02739c162d1d" },
    @{ Rel = "onnx/decoder_q4.onnx";             Sha256 = "00b77894a36d92c0d455db07f39743c0fa814f5855aa060b75b8dace1654065f" },
    @{ Rel = "onnx/decoder_q4.onnx_data";        Sha256 = "e72031f1b00e3273e286b4125d1b58c20b59c7e031bd791796277e0fab65b14b" },
    @{ Rel = "calibration.json";                 Sha256 = "e534464458f485d800fe6cc896ac241590bbc8cd54f5af08f7b3064b0d884d69" },
    @{ Rel = "tokenizer.json";                   Sha256 = "a39eed58008cbcbc09e5b629b81338a654269c64cd13348aaa6090f4db75c7e7" },
    @{ Rel = "config.json";                      Sha256 = "ffdc4c996152d23dbe8a2659a8c6aabe2992aa3fa3a41601dd0fca8771d6f332" }
)

if ([string]::IsNullOrWhiteSpace($TargetDir)) {
    if ([string]::IsNullOrWhiteSpace($env:LOCALAPPDATA)) {
        throw "LOCALAPPDATA is not set. Pass -TargetDir explicitly."
    }
    $TargetDir = Join-Path $env:LOCALAPPDATA "PrivateShot\models\d1-2B-ONNX"
}

function Test-PinnedSha256 {
    param(
        [Parameter(Mandatory = $true)][string]$FilePath,
        [Parameter(Mandatory = $true)][string]$ExpectedSha256
    )
    if (-not (Test-Path -LiteralPath $FilePath -PathType Leaf)) {
        return $false
    }
    $actual = (Get-FileHash -LiteralPath $FilePath -Algorithm SHA256).Hash.ToLowerInvariant()
    return ($actual -eq $ExpectedSha256.ToLowerInvariant())
}

function Build-LfmBpeTable {
    param(
        [Parameter(Mandatory = $true)][string]$TokenizerJsonPath,
        [Parameter(Mandatory = $true)][string]$OutBpePath
    )
    # Build GPT-2 byte-to-unicode table matching HuggingFace ByteLevel BPE
    $bs = New-Object System.Collections.Generic.List[int]
    foreach ($b in (33..126))   { $bs.Add($b) }
    foreach ($b in (161..172))  { $bs.Add($b) }
    foreach ($b in (174..255))  { $bs.Add($b) }
    $cs = New-Object System.Collections.Generic.List[int]
    foreach ($b in $bs) { $cs.Add($b) }
    $n = 0
    for ($b = 0; $b -lt 256; $b++) {
        if (-not $bs.Contains($b)) {
            $bs.Add($b)
            $cs.Add(256 + $n)
            $n++
        }
    }
    $byteToChar = @{}
    for ($i = 0; $i -lt $bs.Count; $i++) {
        $byteToChar[$bs[$i]] = [string][char]$cs[$i]
    }

    Write-Host "[BUILD] Compiling lfm_bpe.bin (LFMBPE01) from verified tokenizer.json ..."
    $raw = [System.IO.File]::ReadAllText($TokenizerJsonPath, [System.Text.Encoding]::UTF8)
    Add-Type -AssemblyName System.Web.Extensions
    $ser = New-Object System.Web.Script.Serialization.JavaScriptSerializer
    $ser.MaxJsonLength = [int]::MaxValue
    $tok = $ser.DeserializeObject($raw)

    $vocab = $tok["model"]["vocab"]
    $merges = $tok["model"]["merges"]

    $byteIds = New-Object uint32[] 256
    for ($b = 0; $b -lt 256; $b++) {
        $ch = $byteToChar[$b]
        if (-not $vocab.ContainsKey($ch)) {
            throw "Missing byte token for byte $b in tokenizer.json"
        }
        $byteIds[$b] = [uint32]$vocab[$ch]
    }

    $mergeTriples = New-Object System.Collections.Generic.List[uint32]
    foreach ($m in $merges) {
        if ($m -is [string]) {
            $parts = $m.Split(' ')
            if ($parts.Length -ne 2) { continue }
            $a = $parts[0]; $bStr = $parts[1]
        } else {
            if ($m.Count -ne 2) { continue }
            $a = [string]$m[0]; $bStr = [string]$m[1]
        }
        $merged = $a + $bStr
        if ($vocab.ContainsKey($a) -and $vocab.ContainsKey($bStr) -and $vocab.ContainsKey($merged)) {
            $mergeTriples.Add([uint32]$vocab[$a])
            $mergeTriples.Add([uint32]$vocab[$bStr])
            $mergeTriples.Add([uint32]$vocab[$merged])
        }
    }

    $numMerges = [uint32]($mergeTriples.Count / 3)
    $tmp = "$OutBpePath.tmp"
    $fs = [System.IO.File]::Open($tmp, [System.IO.FileMode]::Create, [System.IO.FileAccess]::Write)
    $bw = New-Object System.IO.BinaryWriter($fs)
    try {
        $bw.Write([System.Text.Encoding]::ASCII.GetBytes("LFMBPE01"))
        $bw.Write($numMerges)
        for ($b = 0; $b -lt 256; $b++) { $bw.Write($byteIds[$b]) }
        for ($i = 0; $i -lt $mergeTriples.Count; $i++) { $bw.Write($mergeTriples[$i]) }
    } finally {
        $bw.Dispose()
        $fs.Dispose()
    }
    Move-Item -LiteralPath $tmp -Destination $OutBpePath -Force
    Write-Host "[PASS] Compiled $OutBpePath ($numMerges BPE merges)."
}

if ($VerifyOnly) {
    Write-Host "Verifying optional LiquidAI/d1-2B-ONNX model in: $TargetDir"
    $missingOrBad = 0
    foreach ($entry in $Manifest) {
        $dest = Join-Path $TargetDir ($entry.Rel -replace '/', '\')
        if (Test-PinnedSha256 -FilePath $dest -ExpectedSha256 $entry.Sha256) {
            Write-Host "  [OK] $($entry.Rel)"
        } else {
            Write-Host "  [FAIL] $($entry.Rel) missing or SHA-256 mismatch"
            $missingOrBad++
        }
    }
    $bpePath = Join-Path $TargetDir "lfm_bpe.bin"
    if (Test-Path -LiteralPath $bpePath -PathType Leaf) {
        Write-Host "  [OK] lfm_bpe.bin present"
    } else {
        Write-Host "  [WARN] lfm_bpe.bin missing (run without -VerifyOnly to generate from tokenizer.json)"
        $missingOrBad++
    }
    if ($missingOrBad -gt 0) {
        exit 1
    }
    Write-Host "[PASS] All optional LFM-3 files verified."
    exit 0
}

Write-Host "========================================================================"
Write-Host "  PrivateShot Studio — Optional LFM-3 DeepScan Model Installer"
Write-Host "========================================================================"
Write-Host "  Source  : $UpstreamRepo"
Write-Host "  Target  : $TargetDir"
Write-Host "  Size    : ~1.95 GB (7 pinned files)"
Write-Host "  License : LFM Open License v1.0 (free commercial use under `$10M USD"
Write-Host "            annual revenue; not part of PrivateShot's MIT core)."
Write-Host ""
Write-Host "  Note: PrivateShot works 100% offline without this optional model."
Write-Host "========================================================================"

if (-not $AcceptLfmLicense) {
    $ans = Read-Host "Accept LFM Open License v1.0 and download from LiquidAI? [y/N]"
    if ($ans -notin @("y", "Y", "yes", "YES", "j", "J", "ja", "JA")) {
        Write-Host "Aborted. No files were downloaded."
        exit 0
    }
}

New-Item -ItemType Directory -Path (Join-Path $TargetDir "onnx") -Force | Out-Null

foreach ($entry in $Manifest) {
    $dest = Join-Path $TargetDir ($entry.Rel -replace '/', '\')
    if (Test-PinnedSha256 -FilePath $dest -ExpectedSha256 $entry.Sha256) {
        Write-Host "[SKIP] $($entry.Rel) already present and SHA-256 verified."
        continue
    }
    $url = "$BaseResolveUrl/$($entry.Rel)"
    $tmp = "$dest.download"
    Write-Host "[GET]  $url"
    try {
        $ProgressPreference = "SilentlyContinue"
        Invoke-WebRequest -Uri $url -OutFile $tmp -UseBasicParsing
        if (-not (Test-PinnedSha256 -FilePath $tmp -ExpectedSha256 $entry.Sha256)) {
            $got = (Get-FileHash -LiteralPath $tmp -Algorithm SHA256).Hash.ToLowerInvariant()
            Remove-Item -LiteralPath $tmp -Force -ErrorAction SilentlyContinue
            throw "SHA-256 mismatch for $($entry.Rel)! Expected $($entry.Sha256), got $got"
        }
        Move-Item -LiteralPath $tmp -Destination $dest -Force
        Write-Host "[PASS] $($entry.Rel) verified."
    } catch {
        Remove-Item -LiteralPath $tmp -Force -ErrorAction SilentlyContinue
        throw
    }
}

$tokPath = Join-Path $TargetDir "tokenizer.json"
$bpePath = Join-Path $TargetDir "lfm_bpe.bin"
Build-LfmBpeTable -TokenizerJsonPath $tokPath -OutBpePath $bpePath

Write-Host ""
Write-Host "[DONE] Optional LiquidAI/d1-2B-ONNX model installed and SHA-256 verified."
Write-Host "       Restart PrivateShot.exe (or click 'LFM-Scan') to use it offline."
