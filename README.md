# FluidCursor

**English** | [简体中文](README.zh-CN.md)

[![Build Windows & macOS](https://github.com/lyfiiu/FluidCursor/actions/workflows/build.yml/badge.svg)](https://github.com/lyfiiu/FluidCursor/actions/workflows/build.yml)
[![Release](https://img.shields.io/github/v/release/lyfiiu/FluidCursor)](https://github.com/lyfiiu/FluidCursor/releases/latest)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

A lightweight, ultra-smooth desktop cursor overlay built with **C++23 and 2D signed distance fields** (with a native **Swift + Metal** universal edition for macOS). During fast motion, the pointer melts seamlessly into a tapered luminous trail and smoothly reforms when you come to rest.

**Interface languages:** 中文, English, Deutsch, Español, Français, Italiano, Português, Русский. Pick a language from the built-in Settings picker or follow your OS automatically. See [locales/README.md](locales/README.md) to add or improve translations.

![FluidCursor Morph & Theme Preview](preview.png)

> Offline GPU/CPU verification sheet showing velocity-driven morphing across presets and styles: **Minimal Silver × Skydive Dart × Liquid Comet**, **Ice Blue × Classic Arrow × Neon Ribbon**, **Custom Neon Pink × osu! Ring × Bead Trail**, **Obsidian × Minimal Dot**, **Ice Blue × Lightning Bolt × Iridescent Fluid**, and **Adaptive B/W × Origami Paper Plane**.

![FluidCursor Multi-Shape & Custom Style Showcase](shapes_preview.png)

> Smooth cross-shape SDF transitions across standard system pointers, text I-Beams melting cleanly into trails, and open/closed grab hands detected across browsers and desktop apps.

### Settings UI

| Cursor | Trail | Animation |
| :---: | :---: | :---: |
| ![Cursor Settings](docs/ui_appearance.png) | ![Trail Settings](docs/ui_trail.png) | ![Animation Settings](docs/ui_motion.png) |

| Rendering | System |
| :---: | :---: |
| ![Rendering Settings](docs/ui_engine.png) | ![System Settings](docs/ui_system.png) |

---

## Highlights

- **Unified 2D SDF Liquid Morphing**
  - **38 System & App Cursor Shapes**: Adapts arrow, pointing hand, I-Beam, right-pointing line-selection margin arrow, 4-axis window resize arrows, crosshair, 4-way move, animated `AppStarting` / `Wait` spinners, Chromium/Qt open & closed grab hands, middle-click autoscroll pan indicators, zoom lenses, spreadsheet cell crosses, and drag badges. Unrecognized custom app cursors (e.g., art brushes or game reticles) remain native.
  - **Seamless Cross-Shape Transitions**: 145 ms cubic-eased SDF morphing with zero-jump reversal and shortest-arc angle rotation when gliding along window borders and corners.
  - **Zero Micro-Jitter at Rest**: Stationary and slow aiming keeps the resting cursor sharp with zero trail; fast sweeps melt smoothly into a centripetal Catmull-Rom spline (up to 128 nodes) using either velocity-driven trails or **physical per-frame shutter motion blur**.
- **Modern Fluent 2 Settings UI & Deep Customization**
  - **Dark / Light Adaptive 5-Tab Fluent 2 UI**: Neutral dark/light surfaces synced to your Windows system accent color across *Cursor*, *Trail*, *Animation*, *Rendering*, and *System* (`1`–`5` shortcuts), with custom Fluent 2 rounded popup menus (tray, presets, exclusions), an always-on **hover-to-preview** live SDF stage for every toggle and slider, **32-step Undo (`Ctrl+Z`)**, and inline numeric slider input.
  - **Named Multi-User Presets**: Save, switch, overwrite, and delete up to **20 named user presets** right from the header or tray menu (automatically migrating legacy single-slot profiles).
  - **8 Pointer Modes**: `skydive`, `classic`, `osu`, `dot`, `paperplane` (two-tone folded origami), `lightning`, `native` (keep OS pointer + overlay trail only), and `customskin` (import `.cur`, animated `.ani`, or `.png` skins with automatic cursor-pack folder discovery and manual X/Y click-point offset calibration).
  - **5 Trail Styles + Speed Effects + Glow Gradient**: `comet`, `neon`, `beads`, `minimal`, and `fluid` (iridescent vortex), independent toggles for **Speed Colors**, **Space Slash**, **Spark Particles**, **Enable Trail**, **Enable Morph**, **Breathing Glow**, adjustable **Glow Width (`30%–300%`)**, and optional **2-color glow gradient**.
  - **Subpixel Anti-Aliased Real-Time Invert**: Samples desktop pixels asynchronously off-thread (`512×512` screen-space patch) to invert the background beneath the cursor at full subpixel sharpness—zero 1-bit jagged edges and zero frame drops.
  - **0 ms Hardware Cursor & Remote Streaming Support**: Optional 32bpp ARGB hardware pointer mode with automatic DPI matching locally and automatic switching with independent scaling for Parsec / RDP sessions (plus virtual display support such as Apollo SudoVDA).
  - **Everyday Ergonomics**: Configurable **Shake-to-Locate (`1.5×–4.5×`)** with subtle heartbeat pulse, **Caps Lock** indicator (screen pill or native slanted **`A`** cursor skin with full morph & trail effects at zero frame drop), idle auto-hide (`1–300 s`, 0% CPU/GPU while hidden), optional capture exclusion (`WDA_EXCLUDEFROMCAPTURE`, disabled by default for full NVIDIA Instant Replay compatibility), live hotkey rebinding, tray icon hiding, and a visual per-app auto-pause picker (`disabledProcesses`).
- **Hybrid CPU + D3D11 Compute Tile Engine**
  - Divides active dirty regions into 16×16 pixel tiles, updating only pixels touched by the pointer, trail, or click ripple via disjoint `UpdateLayeredWindow` tiles.
  - Supports **CPU + GPU Hybrid** (default, ~11 MB VRAM), **CPU-only** (~5 MB RAM, 0 VRAM, `d3d11.dll` unloaded), and **GPU-first** with instant same-frame CPU fallback.
  - Native Windows 11 auto-hide taskbar compatibility (`NonRudeHWND` + 1 px edge trigger inset).
- **System UI Overlay (UIAccess) & Kernel-Safe Cursor Guardian**
  - Portable builds work over the taskbar, system settings, and everyday desktop apps with no elevation.
  - Built-in one-click **UIAccess** installer (no Windows SDK required) places a locally self-signed copy in `C:\Program Files\FluidCursor` (persisting your settings in `%APPDATA%\FluidCursor\config.json`) so the pointer renders cleanly over the Start Menu, Quick Settings, Search, Taskbar thumbnails, Alt+Tab / Task View, and system IME windows.
  - Background `--cursor-guardian` watchdog (with Job Object breakaway) sleeps at 0% CPU and restores native Windows cursors within 1 ms if the process is ever forcibly terminated.
- **Native macOS Universal Edition**
  - Feature-aligned **Swift + Metal** universal (`arm64` + `x86_64`) build for macOS 14+ with 6 presets + legacy themes, 8 cursor styles, 5 trail styles, multi-shape detection, glow width & gradient, physics motion blur, shake-to-locate, fullscreen auto-pause, capture exclusion, and a three-tab native Settings window. See [macos/README.md](macos/README.md).

---

## Quick Start

1. Download the package for your OS from [GitHub Releases](https://github.com/lyfiiu/FluidCursor/releases/latest):
   - **Windows 10/11 (x64) — Installer (Recommended)**: Download and run `FluidCursor-win64-setup.exe`. Installs cleanly to `Program Files\FluidCursor` with Start Menu integration, optional UIAccess system overlay, standard Windows **Settings → Apps** uninstallation, and **one-click automatic in-app upgrades** (preserves your settings in `%APPDATA%\FluidCursor\config.json`).
   - **Windows 10/11 (x64) — Portable**: Download `FluidCursor-win64-portable.zip`, extract, and run `FluidCursor.exe` (also supports in-place upgrades).
   - **macOS 14+ (Apple Silicon & Intel)**: Download `FluidCursor-macos-universal.zip`, extract, and open `FluidCursor.app` (details in [macos/README.md](macos/README.md)).
2. Double-click the system tray icon (or press **`Ctrl + Alt + S`**) to open Settings; right-click for quick switching.
3. Global shortcuts:
   - **`Ctrl + Alt + M`**: Pause / resume cursor effects
   - **`Ctrl + Alt + S`**: Open Settings (also re-running `FluidCursor.exe` focuses Settings if the tray icon is hidden)

### Choosing a Render Mode (Windows)

Open Settings (`Ctrl + Alt + S`) → **Rendering**:

| Mode | `cpuRendering` | `gpuAcceleration` | Behavior |
| --- | :---: | :---: | --- |
| **CPU + GPU Hybrid (Recommended)** | `true` | `true` | Default. CPU handles small idle/slow frames while CPU and GPU share large fast sweeps (~11 MB VRAM), with instant CPU fallback if the GPU is busy. |
| **CPU Only** | `true` | `false` | All tiles rendered on CPU (~5 MB RAM, 0 VRAM); `d3d11.dll` is unloaded. Ideal for minimal footprint and battery life. |
| **GPU First** | `false` | `true` | Prioritizes D3D11 compute tiles with automatic CPU fallback if unavailable or busy. |

### System Requirements

- **Windows**: Windows 10 (1803+) or Windows 11 64-bit. Direct3D 11 feature level 11_0 is optional (only needed when GPU acceleration is enabled).
- **macOS**: macOS 14.0+ (Apple Silicon or Intel, Metal-capable GPU).

---

## Configuration (`config.json`)

Portable Windows installs read and save `config.json` next to `FluidCursor.exe`. UIAccess installs under `Program Files` (or any read-only folder) automatically store and migrate user settings to `%APPDATA%\FluidCursor\config.json` (set `FLUIDCURSOR_PORTABLE=1` or place a `portable.flag` file beside the exe in a writable folder to force portable storage). Edits hot-reload immediately.

| Key | Default | Description |
| --- | --- | --- |
| `language` | `"auto"` | Interface language (`auto`, `zh-CN`, `en`, `de`, `es`, `fr`, `it`, `pt`, `ru`). |
| `preset` | `"invert"` | Visual preset: `skydive`, `mist`, `fluid`, `obsidian`, `invert`, or `custom`. |
| `cursorStyle` | `"skydive"` | Pointer shape: `skydive`, `classic`, `osu`, `dot`, `paperplane`, `lightning`, `native`, or `customskin`. |
| `trailStyle` | `"minimal"` | Trail renderer: `comet`, `neon`, `beads`, `minimal`, or `fluid`. |
| `morphAnimation` | `"spin"` | Morph style: `grow` (stretch along shape) or `spin` (align to motion and arc back). |
| `arrowSize` | `22.0` | Resting pointer size in logical DIPs (`12–56`). |
| `trailWidth` | `16.0` | Trail head diameter in logical DIPs (`3–32`). |
| `trailDurationMs` | `145.0` | Trail lifetime in milliseconds (`60–600`; shutter exposure scale in motion-blur mode). |
| `trailOpacity` | `0.46` | Peak trail opacity (`0.05–1.0`). |
| `arrowOpacity` | `0.94` | Resting pointer opacity (`0.20–1.0`). |
| `glowStrength` | `0.14` | Outer glow intensity (`0.0–1.0`). |
| `glowWidth` | `1.00` | Outer glow thickness multiplier (`0.30–3.00`). |
| `morphStartSpeed` | `260.0` | Speed threshold (DIPs/s) to begin morphing (`40–1200`). |
| `morphFullSpeed` | `1050.0` | Speed threshold (DIPs/s) for full trail fusion (`morphStartSpeed + 120` to `4000`). |
| `morphInMs` / `morphOutMs` | `70.0` / `125.0` | Transition durations into trail and back to resting shape (ms). |
| `enableTrail` / `enableMorph` | `true` / `true` | Independently enable or disable fluid trails and cursor morphing. |
| `realInvertCursor` | `true` | Subpixel anti-aliased real-time background-inverting cursor. |
| `breathingEffect` | `false` | Gentle sinusoidal breathing glow pulse while resting. |
| `speedColors` / `slashEffect` / `sparkParticles` | `false` | High-speed white-hot core, directional blade flare, and spark particles. |
| `physicsMotionBlur` | `false` | Frame-displacement physical shutter motion blur trail mode. |
| `clickPulse` | `true` | Subtle press shrink and expanding click glow ripple. |
| `shakeToLocate` | `false` | Enlarge pointer when shaking the mouse rapidly. |
| `pauseInFullscreen` | `true` | Auto-pause in fullscreen games while keeping effects active in browser fullscreen video. |
| `excludeFromCapture` | `false` | Apply `WDA_EXCLUDEFROMCAPTURE` to hide the overlay from captures (off by default because NVIDIA Instant Replay treats capture-excluded windows as DRM-protected content). |
| `cpuRendering` / `gpuAcceleration` | `true` / `true` | Toggle CPU and D3D11 compute tile rendering. |
| `hardwareCursorMode` | `false` | Render pointer as a 32bpp ARGB hardware cursor (0 ms latency; overlay draws trails only). |
| `autoHardwareCursorInRemote` / `remoteCursorScale` | `true` / `0.55` | Auto-enable hardware cursor mode in Parsec/RDP with scale factor (`0.20–2.50`). |
| `enableHotkeys` / `toggleHotkey` / `settingsHotkey` | `true` / `"Ctrl+Alt+M"` / `"Ctrl+Alt+S"` | Global shortcut configuration. |
| `hideTrayIcon` | `false` | Hide system tray icon (reopen Settings via hotkey or re-launching `FluidCursor.exe`). |
| `autoHideDelaySec` | `0.0` | Fade pointer out after N idle seconds (`0` disables). |
| `maxTrailNodes` | `48` | Spline node limit (`12–128`). |
| `disabledProcesses` | `[]` | Foreground executable names where FluidCursor pauses automatically (e.g. `["League of Legends.exe"]`). |
| `customColor` / `customAccent` / `customGlowColor2` / `customTrailColor` | HEX strings | Custom pointer fill, glow/rim color, optional 2nd gradient glow color, and trail core color. |
| `customSkinPath` | `""` | Path to a `.cur`, `.ani`, `.png` file or cursor-pack folder when `cursorStyle` is `customskin`. |
| `customSkinOffsetX` / `customSkinOffsetY` | `0.0` / `0.0` | Manual click-point offset in logical DIPs (`-60` to `+60`) for custom skins. |

---

## System UI Overlay (UIAccess Mode)

Standard portable builds render above the taskbar, tray popups, Windows Settings, and regular apps without administrator rights. To also draw above the **Start Menu, Quick Settings, Taskbar Search, Alt+Tab / Task View, and system IME candidate windows**, open Settings → **Rendering** and click **Enable overlay** (embeds the `uiAccess="true"` manifest via pure Win32 APIs and signs a local-only self-signed certificate into `C:\Program Files\FluidCursor`—no Windows SDK required, and fully uninstallable from Settings at any time).

Command-line install / uninstall scripts are also included:

```powershell
powershell -ExecutionPolicy Bypass -File .\install_uiaccess.ps1
# Uninstall Program Files copy and remove local self-signed certificate:
powershell -ExecutionPolicy Bypass -File .\uninstall_uiaccess.ps1
```

---

## Build from Source

### Windows

Requires Visual Studio 2022 (*Desktop development with C++*) and Windows 10/11 SDK:

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1
```

Outputs `build\FluidCursor.exe`. To also package the Windows installer (`dist\FluidCursor-win64-setup.exe`, requires Inno Setup 6):

```powershell
powershell -ExecutionPolicy Bypass -File .\build_installer.ps1
```

Run the localization and layout audit (all 8 languages × 4 DPIs):

```powershell
powershell -ExecutionPolicy Bypass -File .\test_localization.ps1
```

Generate offline verification sheets:

```powershell
.\build\FluidCursor.exe --render-preview preview.png --render-shapes shapes_preview.png
```

### macOS

Requires macOS 14+ and Xcode Command Line Tools:

```bash
cd macos
ARCH=universal ./build.sh
./build/FluidCursor.app/Contents/MacOS/FluidCursor --selftest
```

---

## Contributing

Contributions, bug reports, and translations are welcome! Please read [CONTRIBUTING.md](CONTRIBUTING.md) before opening a pull request.

---

## Code signing policy

- **Code Signing Service**: Free code signing provided by [SignPath.io](https://about.signpath.io), certificate by [SignPath Foundation](https://signpath.org) *(application submitted; portable releases also publish matching `SHA256SUMS.txt` checksums built transparently via GitHub Actions)*.
- **Team Roles**:
  - **Committers and reviewers**: [@lyfiiu](https://github.com/lyfiiu)
  - **Approvers**: [@lyfiiu](https://github.com/lyfiiu)
- **Build Integrity**: Official Windows release binaries are built exclusively from this public source repository via automated GitHub Actions workflows (`.github/workflows/build.yml`) on tagged releases, with manual maintainer approval required for every release signing request.
- **Privacy Policy**: This program will not transfer any information to other networked systems unless specifically requested by the user or the person installing or operating it. FluidCursor collects no telemetry or personal data; the only optional network request queries `api.github.com/repos/lyfiiu/FluidCursor/releases/latest` when the user manually clicks **Check for updates**.
- **Security & Antivirus Notice**: Because FluidCursor uses documented Win32 APIs (`RegisterRawInputDevices`, `SetSystemCursor`) for mouse tracking and cursor replacement, unsigned builds may occasionally trigger heuristic warnings in Windows Defender. Users can verify `SHA256SUMS.txt` or build directly from source with `.\build.ps1`.

## License

[MIT](LICENSE)
