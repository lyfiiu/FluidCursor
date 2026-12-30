$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw "Visual Studio C++ build tools required." }
$vcvars = Join-Path $vs "VC\Auxiliary\Build\vcvars64.bat"
$bat = @"
@echo off
call "$vcvars" >nul 2>&1
if errorlevel 1 exit /b 1
cl.exe /nologo /std:c++23preview /EHsc /utf-8 /O2 /MT /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I src /Fobuild\tests\ /Febuild\tests\physics_blur_stability.exe tests\physics_blur_stability.cpp src\config.cpp src\motion_engine.cpp user32.lib
if errorlevel 1 exit /b 1
build\tests\physics_blur_stability.exe
exit /b %errorlevel%
"@
Push-Location $root
try {
    $bat | Set-Content -Encoding ASCII build\run_physics_blur_stability.bat
    & cmd.exe /c "build\run_physics_blur_stability.bat"
    if ($LASTEXITCODE -ne 0) { throw "Physics blur stability tests failed with exit code $LASTEXITCODE" }
} finally { Pop-Location }
