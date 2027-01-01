$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw "Visual Studio C++ build tools required." }
$vcvars = Join-Path $vs "VC\Auxiliary\Build\vcvars64.bat"
New-Item -ItemType Directory -Force -Path (Join-Path $root "build\tests") | Out-Null
$bat = @"
@echo off
call "$vcvars" >nul 2>&1
if errorlevel 1 exit /b 1
cl.exe /nologo /std:c++23preview /EHsc /utf-8 /O2 /MT /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I src /Fobuild\tests\ /Febuild\tests\preset_load_migration.exe tests\preset_load_migration.cpp src\config.cpp user32.lib advapi32.lib shell32.lib
if errorlevel 1 exit /b 1
build\tests\preset_load_migration.exe
exit /b %errorlevel%
"@
Push-Location $root
try {
    $bat | Set-Content -Encoding ASCII build\run_preset_load_migration.bat
    & cmd.exe /c "build\run_preset_load_migration.bat"
    if ($LASTEXITCODE -ne 0) { throw "Preset load/migration tests failed with exit code $LASTEXITCODE" }
} finally { Pop-Location }
