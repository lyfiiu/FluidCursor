#Requires -Version 5.1
# Regression test for the v2.9.0 Win10 click-swallowing regression: with "Hide pointer in
# screenshots" (excludeFromCapture=true) the DirectComposition overlay must stay click-through.
# Runs the REAL fc::D3DRenderer against a separate-process click target with real SendInput clicks
# and checks WDA_EXCLUDEFROMCAPTURE plus rendered pixels. No interactive desktop (CI service
# session / locked PC / no input injection) -> the test prints "SKIP: ..." and exits 0.
$ErrorActionPreference = "Stop"
$root = Split-Path -Parent $PSScriptRoot
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) { throw "vswhere.exe not found." }
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw "Visual Studio C++ build tools required." }
$vcvars = Join-Path $vs "VC\Auxiliary\Build\vcvars64.bat"
if (-not (Test-Path "$root\build\gpu_tiles_cs.h")) {
    throw "Run .\build.ps1 first (gpu_tiles.cpp includes build\gpu_tiles_cs.h)."
}
New-Item -ItemType Directory -Force -Path "$root\build\tests" | Out-Null
$bat = @"
@echo off
call "$vcvars" >nul 2>&1
if errorlevel 1 exit /b 1
cl.exe /nologo /std:c++23preview /EHsc /utf-8 /O2 /MT /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /I src /Fobuild\tests\ /Febuild\tests\dcomp_overlay_click_through.exe tests\dcomp_overlay_click_through.cpp src\d3d_renderer.cpp src\config.cpp src\motion_engine.cpp src\sdf_rasterizer.cpp src\gpu_tiles.cpp src\custom_skin.cpp user32.lib gdi32.lib shell32.lib ole32.lib oleaut32.lib advapi32.lib dwmapi.lib winmm.lib windowscodecs.lib shcore.lib comctl32.lib comdlg32.lib magnification.lib winhttp.lib bcrypt.lib version.lib gdiplus.lib
if errorlevel 1 exit /b 1
build\tests\dcomp_overlay_click_through.exe
exit /b %errorlevel%
"@
Push-Location $root
try {
    [System.IO.File]::WriteAllText((Join-Path $root "build\run_dcomp_overlay_click_through.bat"), $bat, (New-Object System.Text.ASCIIEncoding))
    & cmd.exe /c "build\run_dcomp_overlay_click_through.bat"
    if ($LASTEXITCODE -ne 0) { throw "Win10 DComp overlay click-through test failed with exit code $LASTEXITCODE" }
} finally { Pop-Location }
