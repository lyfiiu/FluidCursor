#Requires -Version 5.1
# Regression test for issue #110 (hardware pointer animation stuck on one frame).
# Headless: installs no system cursor slots, creates no window and moves no pointer,
# so it is safe on CI and on a non-interactive desktop.
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw "Visual Studio C++ build tools required." }
$vcvars = Join-Path $vs "VC\Auxiliary\Build\vcvars64.bat"
if (-not (Test-Path (Join-Path $root "build\gpu_tiles_cs.h"))) {
    throw "Run .\build.ps1 first (build\gpu_tiles_cs.h missing)."
}
New-Item -ItemType Directory -Force -Path (Join-Path $root "build\tests") | Out-Null
$bat = @"
@echo off
call "$vcvars" >nul 2>&1
if errorlevel 1 exit /b 1
cl.exe /nologo /std:c++23preview /EHsc /utf-8 /O2 /MT /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I src /Fobuild\tests\ /Febuild\tests\hardware_animated_cursor.exe tests\hardware_animated_cursor.cpp src\config.cpp src\motion_engine.cpp src\sdf_rasterizer.cpp src\gpu_tiles.cpp user32.lib gdi32.lib
if errorlevel 1 exit /b 1
build\tests\hardware_animated_cursor.exe
exit /b %errorlevel%
"@
Push-Location $root
try {
    $bat | Set-Content -Encoding ASCII build\run_hardware_animated_cursor.bat
    & cmd.exe /c "build\run_hardware_animated_cursor.bat"
    if ($LASTEXITCODE -ne 0) { throw "Hardware animated cursor tests failed with exit code $LASTEXITCODE" }
} finally { Pop-Location }
