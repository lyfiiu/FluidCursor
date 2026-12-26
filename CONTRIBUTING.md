# Contributing to FluidCursor

Thank you for helping improve FluidCursor! This guide outlines how to build, test, and submit changes cleanly for both Windows and macOS.

## Development Setup

### Windows (C++23 + Win32 + Direct3D 11)

- **Requirements**: Windows 10 (1803+) or Windows 11 x64, Visual Studio 2022 with the *Desktop development with C++* workload, and Windows 10/11 SDK.
- **Build**:
  ```powershell
  powershell -ExecutionPolicy Bypass -File .\build.ps1
  ```
- **Run localization & Settings UI layout checks** (audits all 8 languages × 4 DPIs):
  ```powershell
  powershell -ExecutionPolicy Bypass -File .\test_localization.ps1
  ```
- **Run core unit tests** (from an x64 Developer PowerShell after `.\build.ps1`):
  ```powershell
  cl.exe /nologo /std:c++23preview /EHsc /O2 /MT /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /Fobuild\tests\ /Febuild\tests\fullscreen_visibility.exe tests\fullscreen_visibility.cpp
  .\build\tests\fullscreen_visibility.exe

  cl.exe /nologo /std:c++23preview /EHsc /O2 /MT /utf-8 /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /Fobuild\tests\ /Febuild\tests\hybrid_tiles.exe tests\hybrid_tiles.cpp src\config.cpp src\motion_engine.cpp src\sdf_rasterizer.cpp src\gpu_tiles.cpp user32.lib
  .\build\tests\hybrid_tiles.exe --require-gpu
  ```
- **Cursor safety tip**: When testing local builds, exit any running `FluidCursor.exe` gracefully first, or run `.\restore_cursor.ps1` if a debug session terminated unexpectedly.

### macOS (Swift 5 + Metal Universal)

- **Requirements**: macOS 14.0+ and Xcode Command Line Tools (`xcode-select --install`).
- **Build & self-test**:
  ```bash
  cd macos
  ARCH=universal ./build.sh
  ./build/FluidCursor.app/Contents/MacOS/FluidCursor --selftest
  ```

## Translations

Interface catalogs live in `locales/*.json` and are embedded directly into `FluidCursor.exe` at build time. See [locales/README.md](locales/README.md) for formatting rules and always run `.\test_localization.ps1` to verify zero text truncation or overlap across DPIs.

## Coding & Architecture Guidelines

- **Zero external runtime dependencies**: Keep Windows builds self-contained native C++23 + Win32/D3D11 (no `.NET`, Electron, or third-party runtime installers) and macOS builds pure Swift + system frameworks.
- **No background network calls**: Update checks must remain strictly user-initiated; never add telemetry or automatic background requests.
- **Keep CPU and GPU shaders in parity**: Any SDF shape or trail effect change in `src/shaders.h` should match `src/sdf_rasterizer.cpp` (verify with `hybrid_tiles.exe --require-gpu`).
- **Preserve cursor restoration guarantees**: Never suppress system cursors without guaranteeing cleanup on pause, occlusion, desktop switch, exit, or crash.
- **Keep `config.json` backwards compatible**: Existing user settings must load cleanly without silently overwriting or losing keys.

## Submitting Pull Requests

1. Fork the repository and create a focused feature or bugfix branch from `main`.
2. Keep each PR focused on a single bug fix or cohesive feature.
3. Run the relevant build and test commands above and note what you verified in the PR description.
4. For UI changes, include before/after screenshots or verify with `test_localization.ps1`.

All contributions are licensed under the [MIT License](LICENSE).
