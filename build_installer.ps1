#Requires -Version 5.1
param(
    [switch]$SkipAppBuild
)

$ErrorActionPreference = "Stop"
$ProjectRoot = Split-Path -Parent $MyInvocation.MyCommand.Path

if (-not $SkipAppBuild -or -not (Test-Path (Join-Path $ProjectRoot "build\FluidCursor.exe"))) {
    & (Join-Path $ProjectRoot "build.ps1")
    if ($LASTEXITCODE -ne 0) {
        throw "build.ps1 failed with exit code $LASTEXITCODE"
    }
}

# Parse application version from src\config.h (single source of truth)
$configHeader = Get-Content (Join-Path $ProjectRoot "src\config.h") -Raw
if ($configHeader -match 'kAppVersionA\s*=\s*"(\d+\.\d+\.\d+)"') {
    $appVersion = $Matches[1]
} else {
    throw "Could not parse kAppVersionA from src\config.h"
}

# Locate Inno Setup 6 compiler (ISCC.exe)
$isccCandidates = @(
    (Join-Path ${env:ProgramFiles(x86)} "Inno Setup 6\ISCC.exe"),
    (Join-Path $env:ProgramFiles "Inno Setup 6\ISCC.exe"),
    (Join-Path $env:LOCALAPPDATA "Programs\Inno Setup 6\ISCC.exe")
)
$iscc = $null
foreach ($c in $isccCandidates) {
    if ($c -and (Test-Path -LiteralPath $c)) {
        $iscc = $c
        break
    }
}
if (-not $iscc) {
    $cmd = Get-Command ISCC.exe -ErrorAction SilentlyContinue
    if ($cmd) { $iscc = $cmd.Source }
}
if (-not $iscc) {
    throw "Inno Setup 6 (ISCC.exe) not found. Install Inno Setup 6 (winget install JRSoftware.InnoSetup) and retry."
}

$distDir = Join-Path $ProjectRoot "dist"
New-Item -ItemType Directory -Force -Path $distDir | Out-Null

$issPath = Join-Path $ProjectRoot "installer\FluidCursor.iss"
Write-Host "Building FluidCursor v$appVersion Windows Installer via $iscc..." -ForegroundColor Cyan
& $iscc "/DMyAppVersion=$appVersion" $issPath
if ($LASTEXITCODE -ne 0) {
    throw "ISCC.exe failed with exit code $LASTEXITCODE"
}

$setupExe = Join-Path $distDir "FluidCursor-win64-setup.exe"
if (-not (Test-Path -LiteralPath $setupExe)) {
    throw "Expected installer output not found: $setupExe"
}

$vi = (Get-Item -LiteralPath $setupExe).VersionInfo
$trimmedProduct = if ($vi.ProductName) { $vi.ProductName.Trim() } else { "" }
if ($trimmedProduct -ne "FluidCursor") {
    throw "Installer PE ProductName mismatch: '$($vi.ProductName)' (expected 'FluidCursor')"
}

Write-Host "Installer build succeeded: $setupExe (ProductName=$trimmedProduct, FileVersion=$($vi.FileVersion))" -ForegroundColor Green
Get-Item -LiteralPath $setupExe | Select-Object Name, Length, LastWriteTime
