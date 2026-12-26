# FluidCursor for macOS

<img src="docs/icon-1024.png" width="180" alt="FluidCursor Icon">

Native Swift + Metal port of [lyfiiu/FluidCursor](https://github.com/lyfiiu/FluidCursor) for **macOS 14+ (Apple Silicon & Intel Universal)**, aligned with the Windows edition's visual presets, cursor styles, trail styles, glow customization, physics options, and three-tab Settings UI.

![preview](preview.png)

## Highlights (Windows Parity)

- **6 Primary Visual Presets + 7 Legacy macOS Themes**:
  - Windows-aligned presets: `skydive` (Ice Blue), `mist` (Minimal Silver), `fluid` (Neon Fluid), `obsidian` (Obsidian Contrast), `invert` (Adaptive B/W), and automatic `custom` mode.
  - Preserves all legacy macOS themes (`pure`, `neon`, `aurora`, `ember`, `cyber`, `prism`, `nebula`) for backwards compatibility.
- **8 Cursor Styles**:
  - `skydive` (rounded dart), `classic` (pointed arrow with stem), `osu` (precision ring + center dot), `dot` (minimal orb), `paperplane` (folded two-tone origami plane with crease), `lightning` (electric bolt with hot core), `native` (keep native macOS pointer + trail overlay), and `customskin` (import custom `.png` / `.tiff` / `.icns` image skin with manual X/Y click-point offset calibration).
- **Multi-Shape Detection & Liquid Transitions**:
  - Detects active macOS system cursor shapes (Arrow, V5 Pointing Hand, I-Beam, Horizontal/Vertical/Diagonal Resize, Crosshair, Open Grab, Closed Grabbing) and morphs smoothly in 2D SDF space.
- **5 Trail Styles + Speed Effects**:
  - `comet`, `neon`, `beads`, `minimal`, and `fluid` (iridescent curl-ripple vortex), up to 128 Catmull-Rom spline nodes.
  - Independent switches for **Enable Trail**, **Enable Morph**, **Grow vs. Spin** morph animation, **Speed Colors**, **Space Slash**, **Spark Particles**, **Hard-Stop Flash**, **Physical Motion Blur**, **Click Glow Ripple**, **Breathing Glow**, and **Shake to Locate**.
- **Glow Width & 2-Color Gradient**:
  - Adjust outer glow width (`30%–300%`) and optional 2-color glow gradient (`customGlowColor2`) directly in the Settings window.
- **System Integration**:
  - **Pause in fullscreen** (automatically exempts Safari, Chrome, Edge, Firefox, Arc, Brave, Opera, Vivaldi).
  - **Hide pointer in captures** (`NSWindow.SharingType.none`, disabled by default).
  - **Global hotkeys**: `Ctrl + Opt + M` (pause/resume) and `Ctrl + Opt + S` (open Settings), toggleable via `enableHotkeys`.
  - **Launch at Login** via native `SMAppService.mainApp`, **Idle Auto-Hide**, and foreground `disabledProcesses` blacklist.
  - **Manual Update Check** with SHA-256 + `codesign` verification and atomic app swap while preserving `~/Library/Application Support/FluidCursor/config.json`.

## Quick Start

1. Download `FluidCursor-macos-universal.zip` from [GitHub Releases](https://github.com/lyfiiu/FluidCursor/releases/latest), unzip, and move `FluidCursor.app` to `~/Applications` or `/Applications`.
2. Open `FluidCursor.app` (no Accessibility permission is required for trails and morphing; grant Accessibility optionally to enable left-click glow ripples).
   - If blocked by Gatekeeper on first launch (unsigned/ad-hoc build): right-click → **Open**, or run `xattr -dr com.apple.quarantine FluidCursor.app`.
3. Click the menu bar cursor icon or press **`Ctrl + Opt + S`** to open the 3-tab Settings window (`外观与预设 / 手感微调 / 系统与行为`).
4. Press **`Ctrl + Opt + M`** anytime to pause or resume effects.

## Default Style & Background Cursor Hiding

FluidCursor for macOS ships with the same default visual preset as the Windows edition (**Adaptive B/W `invert` × Skydive Dart × Minimal Trail × Arc Return `spin`**, with `hideSystemArrow: true`). It sets `SetsCursorInBackground` on the SkyLight/CoreGraphics connection, hides the native pointer across active displays, and automatically re-hides with balanced hide counts whenever macOS resets cursor visibility across app switches, Spaces, or wake events. You can restore the native cursor anytime from the menu bar (**恢复系统光标（应急）**), switch to overlay-only mode in Settings, or quit FluidCursor.

## Build from Source

Requires macOS 14+ with Xcode Command Line Tools (`xcode-select --install`):

```bash
cd macos
ARCH=universal ./build.sh      # builds build/FluidCursor.app (arm64 + x86_64)
./build/FluidCursor.app/Contents/MacOS/FluidCursor --selftest
```

## License

[MIT](../LICENSE)
