<#
.SYNOPSIS
    Acquires the official Xbox Wireless Adapter firmware (FW_ACC_00U.bin).
.DESCRIPTION
    Searches local and Windows DriverStore sources first (offline), then downloads
    the official Microsoft driver cabinet package from Microsoft Windows Update CDN.
    The firmware is hash-verified against the official Microsoft SHA-256 hashes before
    it is accepted. Proprietary firmware cannot be redistributed directly; this retrieves
    it directly from official Microsoft sources, verifying integrity.
#>
[CmdletBinding()]
param(
    [string]$DestinationDir = ""
)

$ErrorActionPreference = "Stop"

# Official Microsoft firmware hashes for FW_ACC_00U.bin:
#   1. Canonical current firmware (v1.0.46.x, 70,620 bytes)
#   2. Original release firmware  (v1.0.0.x, 70,008 bytes)
$ExpectedHashes = @(
    "48084D9FA53B9BB04358F3BB127B7495DC8F7BB0B3CA1437BD24EF2B6EABDF66",
    "080CE4091E53A4EF3E5FE29939F51FD91F46D6A88BE6D67EB6E99A5723B3A223"
)

if ([string]::IsNullOrWhiteSpace($DestinationDir)) {
    $DestinationDir = Resolve-Path "$PSScriptRoot\.."
}

function Test-Hash {
    param([string]$File, [string[]]$Trusted)
    if (-not (Test-Path $File)) { return $false }
    $actual = (Get-FileHash -Path $File -Algorithm SHA256).Hash
    return ($Trusted -contains $actual)
}

function Install-Firmware {
    param([string]$Source, [string]$Destination)
    # Stage to a sibling temp file with a per-install unique name, then rename.
    # A same-volume Move-Item never exposes a half-written destination: a reader
    # sees the old file, a brief gap while -Force replaces an existing
    # destination, or the complete new file - never a torn write.
    $tmpPath = "$Destination.$([System.Guid]::NewGuid().ToString('N')).tmp"
    Copy-Item -Path $Source -Destination $tmpPath -Force
    Move-Item -Path $tmpPath -Destination $Destination -Force
}

if (-not (Test-Path $DestinationDir)) {
    New-Item -ItemType Directory -Path $DestinationDir -Force | Out-Null
}
$finalPath = Join-Path $DestinationDir "FW_ACC_00U.bin"

# --- Source 1: already present in destination ---
if (Test-Hash -File $finalPath -Trusted $ExpectedHashes) {
    Write-Host "[+] Firmware already present and verified: $finalPath" -ForegroundColor Green
    return $finalPath
}

# --- Source 2: local file next to this script / repo root ---
$localFw = Join-Path (Split-Path $MyInvocation.MyCommand.Path) "FW_ACC_00U.bin"
if (Test-Hash -File $localFw -Trusted $ExpectedHashes) {
    Install-Firmware $localFw $finalPath
    Write-Host "[+] Firmware copied from local source: $localFw" -ForegroundColor Green
    return $finalPath
}

# --- Source 3: Windows DriverStore / FileRepository (offline) ---
Write-Host "[*] Searching Windows DriverStore for FW_ACC_00U.bin..." -ForegroundColor Cyan
$storeRoots = @(
    "C:\Windows\System32\DriverStore\FileRepository",
    "C:\Windows\System32\drivers",
    "C:\Windows\System32\DriverStore"
)
$foundStore = $null
foreach ($r in $storeRoots) {
    $foundStore = Get-ChildItem $r -Recurse -Filter "FW_ACC_00U.bin" -ErrorAction SilentlyContinue |
        Where-Object { Test-Hash -File $_.FullName -Trusted $ExpectedHashes } |
        Select-Object -First 1
    if ($foundStore) { break }
}
if ($foundStore) {
    Install-Firmware $foundStore.FullName $finalPath
    Write-Host "[+] Firmware extracted from DriverStore: $($foundStore.FullName)" -ForegroundColor Green
    return $finalPath
}

# --- Source 4: official Microsoft Windows Update CDN ---
# Prefer HTTPS; if TLS to the CDN fails (broken/proxied networks, stale
# root stores), fall back to plain HTTP. Integrity is guaranteed by the
# SHA256 allowlist check below regardless of which scheme succeeded.
$DriverPath = "/c/msdownload/update/driver/drvs/2017/07/1cd6a87c-623f-4407-a52d-c31be49e925c_e19f60808bdcbfbd3c3df6be3e71ffc52e43261e.cab"
$DriverUrls = @(
    "https://download.windowsupdate.com$DriverPath",
    "http://download.windowsupdate.com$DriverPath"
)
$TempCab = Join-Path $env:TEMP "xbox_driver_$([System.Guid]::NewGuid().ToString('N')).cab"
$TempExtract = Join-Path $env:TEMP "xbox_fw_$([System.Guid]::NewGuid().ToString('N'))"

try {
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12

    $downloaded = $false
    foreach ($url in $DriverUrls) {
        Write-Host "[*] Downloading official driver package from Microsoft Windows Update CDN..." -ForegroundColor Cyan
        try {
            # Two attempts x 60 s per request (-TimeoutSec bounds the request up
            # to response headers, not body reads). The C++ caller (src/compat.h)
            # applies a best-effort 150 s wait and terminates this script if it
            # overruns.
            Invoke-WebRequest -Uri $url -OutFile $TempCab -UseBasicParsing -TimeoutSec 60
            $downloaded = $true
            break
        } catch {
            Write-Host "    Download attempt failed: $($_.Exception.Message)" -ForegroundColor Yellow
            if (Test-Path $TempCab) { Remove-Item $TempCab -Force -ErrorAction SilentlyContinue }
        }
    }
    if (-not $downloaded) { throw "All download attempts failed." }

    Write-Host "[*] Extracting FW_ACC_00U.bin using expand.exe..." -ForegroundColor Cyan
    New-Item -ItemType Directory -Path $TempExtract -Force | Out-Null
    & expand.exe "$TempCab" -F:FW_ACC_00U.bin "$TempExtract" | Out-Null
    $extractedFw = Join-Path $TempExtract "FW_ACC_00U.bin"

    if (Test-Hash -File $extractedFw -Trusted $ExpectedHashes) {
        Install-Firmware $extractedFw $finalPath
        Write-Host "[+] Integrity verified, firmware saved to: $finalPath" -ForegroundColor Green
        return $finalPath
    } else {
        throw "Downloaded package did not contain a valid or verified FW_ACC_00U.bin."
    }
} catch {
    Write-Host "    Download/extraction failed: $($_.Exception.Message)" -ForegroundColor Yellow
} finally {
    if (Test-Path $TempCab) { Remove-Item $TempCab -Force -ErrorAction SilentlyContinue }
    if (Test-Path $TempExtract) { Remove-Item $TempExtract -Recurse -Force -ErrorAction SilentlyContinue }
}

Write-Host "ERROR: Could not acquire official firmware (FW_ACC_00U.bin)." -ForegroundColor Red
Write-Host "Please place the official firmware at: $finalPath" -ForegroundColor Red
Write-Host "(Obtain from Microsoft's 'Xbox Wireless Adapter for Windows' driver package.)" -ForegroundColor Red
exit 1
