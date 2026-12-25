#Requires -Version 5.1
param(
    [switch]$DebugBuild
)

$ErrorActionPreference = "Stop"
$ProjectRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$BuildDir = Join-Path $ProjectRoot "build"
New-Item -ItemType Directory -Force -Path $BuildDir | Out-Null

$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) {
    throw "vswhere.exe not found. Please install Visual Studio 2022 with C++ Desktop Development workload."
}
$vsInstall = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsInstall) {
    $vsInstall = & $vswhere -latest -products * -property installationPath
}
$vcvars = Join-Path $vsInstall "VC\Auxiliary\Build\vcvars64.bat"
if (-not (Test-Path $vcvars)) {
    throw "vcvars64.bat not found at $vcvars"
}

# Parse application version from src\config.h so PE VERSIONINFO metadata stays in sync
# (required by Windows Explorer properties and SignPath Foundation artifact metadata rules).
$configHeader = Get-Content (Join-Path $ProjectRoot "src\config.h") -Raw
if ($configHeader -match 'kAppVersionA\s*=\s*"(\d+)\.(\d+)\.(\d+)"') {
    $verMajor = [int]$Matches[1]
    $verMinor = [int]$Matches[2]
    $verPatch = [int]$Matches[3]
    $verString = "$verMajor.$verMinor.$verPatch"
} else {
    throw "Could not parse kAppVersionA from src\config.h"
}

# Compile app icon, PE VERSIONINFO metadata, and built-in locale catalogs as read-only resources,
# so the single executable has a crisp multi-res Explorer/tray icon, valid version metadata,
# and retains translations without an external locales directory.
$rcHeader = @"
#include <winver.h>

101 ICON "assets\\FluidCursor.ico"

VS_VERSION_INFO VERSIONINFO
 FILEVERSION $verMajor,$verMinor,$verPatch,0
 PRODUCTVERSION $verMajor,$verMinor,$verPatch,0
 FILEFLAGSMASK VS_FFI_FILEFLAGSMASK
 FILEFLAGS 0x0L
 FILEOS VOS_NT_WINDOWS32
 FILETYPE VFT_APP
 FILESUBTYPE 0x0L
BEGIN
    BLOCK "StringFileInfo"
    BEGIN
        BLOCK "040904B0"
        BEGIN
            VALUE "CompanyName", "FluidCursor Contributors\0"
            VALUE "FileDescription", "FluidCursor - Dynamic Morphing Cursor\0"
            VALUE "FileVersion", "$verString.0\0"
            VALUE "InternalName", "FluidCursor\0"
            VALUE "LegalCopyright", "MIT License - lyfiiu\0"
            VALUE "OriginalFilename", "FluidCursor.exe\0"
            VALUE "ProductName", "FluidCursor\0"
            VALUE "ProductVersion", "$verString\0"
        END
    END
    BLOCK "VarFileInfo"
    BEGIN
        VALUE "Translation", 0x0409, 1200
    END
END
"@
$localeResources = Get-ChildItem (Join-Path $ProjectRoot "locales") -File -Filter "*.json" |
    Sort-Object Name | ForEach-Object {
        if ($_.BaseName -notmatch '^[A-Za-z0-9]+(-[A-Za-z0-9]+)*$' -or $_.BaseName.Length -gt 35) {
            throw "Invalid locale filename: $($_.Name)"
        }
        'LOCALE_{0} FC_LOCALE "locales\\{1}"' -f $_.BaseName.Replace("-", "_"), $_.Name
    }
(@($rcHeader) + $localeResources) | Set-Content -Path (Join-Path $BuildDir "locales.rc") -Encoding ASCII

$sources = @(
    "src\main.cpp",
    "src\config.cpp",
    "src\cursor_guard.cpp",
    "src\custom_skin.cpp",
    "src\motion_engine.cpp",
    "src\sdf_rasterizer.cpp",
    "src\gpu_tiles.cpp",
    "src\d3d_renderer.cpp",
    "src\settings_ui.cpp",
    "src\tray_ui.cpp",
    "src\uiaccess_installer.cpp"
)

$outExe = Join-Path $BuildDir "FluidCursor.exe"
# Keep global /fp:precise so config.cpp std::isfinite & VBlank timing retain strict IEEE-754 guarantees.
$optFlags = if ($DebugBuild) { "/Od /Zi /D_DEBUG /MDd" } else { "/O2 /GL /Gw /GF /DNDEBUG /MT" }
$delayLoadDlls = @(
    "gdiplus.dll",
    "comctl32.dll",
    "comdlg32.dll",
    "winhttp.dll",
    "bcrypt.dll",
    "version.dll",
    "magnification.dll",
    "dwmapi.dll",
    "winmm.dll",
    "api-ms-win-shcore-scaling-l1-1-1.dll",
    "shell32.dll",
    "ole32.dll",
    "oleaut32.dll"
)
$delayLoadFlags = ($delayLoadDlls | ForEach-Object { "/DELAYLOAD:$_" }) -join " "
$linkFlags = if ($DebugBuild) {
    "/DEBUG /SUBSYSTEM:WINDOWS $delayLoadFlags"
} else {
    "/LTCG /OPT:REF /OPT:ICF /SUBSYSTEM:WINDOWS $delayLoadFlags"
}

$libs = @(
    "user32.lib",
    "gdi32.lib",
    "shell32.lib",
    "ole32.lib",
    "oleaut32.lib",
    "advapi32.lib",
    "dwmapi.lib",
    "winmm.lib",
    "windowscodecs.lib",
    "shcore.lib",
    "comctl32.lib",
    "comdlg32.lib",
    "magnification.lib",
    "winhttp.lib",
    "bcrypt.lib",
    "version.lib",
    "gdiplus.lib",
    "delayimp.lib"
) -join " "

$stdFlag = "/std:c++23preview"
$clCmd = "cl.exe /nologo $stdFlag /EHsc /W4 /WX- /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN $optFlags /Fo`"build\\`" /Fe`"build\FluidCursor.exe`" $($sources -join ' ') build\locales.res /link $linkFlags $libs"

$batFile = Join-Path $BuildDir "run_build.bat"
@"
@echo off
call "$vcvars" >nul 2>&1
if errorlevel 1 exit /b 1
cl.exe /nologo $stdFlag /EHsc /utf-8 /MT /Fobuild\compile_tiles.obj /Febuild\compile_tiles.exe tools\compile_tiles.cpp d3dcompiler.lib
if errorlevel 1 exit /b 1
build\compile_tiles.exe > build\gpu_tiles_cs.h
if errorlevel 1 exit /b 1
rc.exe /nologo /fo build\locales.res build\locales.rc
if errorlevel 1 exit /b 1
$clCmd
"@ | Set-Content -Path $batFile -Encoding ASCII

Write-Host "Building FluidCursor (C++23 / CPU + optional GPU compute tiles)..." -ForegroundColor Cyan
Push-Location $ProjectRoot
try {
    & cmd.exe /c "build\run_build.bat"
    if ($LASTEXITCODE -ne 0) {
        throw "Build failed with exit code $LASTEXITCODE"
    }
} finally {
    Pop-Location
}

$srcCfg = Join-Path $ProjectRoot "config.json"
$dstCfg = Join-Path $BuildDir "config.json"
if ((Test-Path $srcCfg) -and (-not (Test-Path $dstCfg))) {
    Copy-Item $srcCfg $dstCfg
}

Write-Host "Build succeeded: $outExe" -ForegroundColor Green
Get-Item $outExe | Select-Object Name, Length, LastWriteTime

Copy-Item -Path (Join-Path $ProjectRoot "locales") -Destination $BuildDir -Recurse -Force
