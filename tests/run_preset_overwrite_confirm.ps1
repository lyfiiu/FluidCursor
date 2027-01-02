$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw "Visual Studio C++ build tools required." }
if (!(Test-Path "$root\build\locales.res")) { throw "Run .\build.ps1 first." }
$vcvars = Join-Path $vs "VC\Auxiliary\Build\vcvars64.bat"
$bat = @"
@echo off
call "$vcvars" >nul 2>&1
if errorlevel 1 exit /b 1
cl.exe /nologo /std:c++23preview /EHsc /utf-8 /O2 /MT /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I src /Fobuild\tests\ /Febuild\tests\preset_overwrite_confirm.exe tests\preset_overwrite_confirm.cpp src\settings_ui.cpp src\motion_engine.cpp src\config.cpp src\custom_skin.cpp src\sdf_rasterizer.cpp src\gpu_tiles.cpp build\locales.res user32.lib gdi32.lib shell32.lib ole32.lib advapi32.lib dwmapi.lib comctl32.lib comdlg32.lib gdiplus.lib shcore.lib d3d11.lib dxgi.lib windowscodecs.lib
if errorlevel 1 exit /b 1
build\tests\preset_overwrite_confirm.exe
exit /b %errorlevel%
"@
Push-Location $root
try {
    $bat | Set-Content -Encoding ASCII build\run_preset_overwrite_confirm.bat
    & cmd.exe /c "build\run_preset_overwrite_confirm.bat"
    if ($LASTEXITCODE -ne 0) { throw "Preset overwrite confirmation test failed with exit code $LASTEXITCODE" }
} finally { Pop-Location }
