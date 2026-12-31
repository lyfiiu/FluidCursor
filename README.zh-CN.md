# FluidCursor

[English](README.md) | **简体中文**

[![Build Windows & macOS](https://github.com/lyfiiu/FluidCursor/actions/workflows/build.yml/badge.svg)](https://github.com/lyfiiu/FluidCursor/actions/workflows/build.yml)
[![Release](https://img.shields.io/github/v/release/lyfiiu/FluidCursor)](https://github.com/lyfiiu/FluidCursor/releases/latest)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

轻量、极致丝滑的跨平台动态变形指针与流光拖尾桌面工具（Windows 采用 **C++23 + 2D 距离场 + 可选 Direct3D 11 计算着色器**，macOS 采用 **原生 Swift + Metal 通用版**）——**快速移动时箭头顺滑融进流线拖尾，停下来再自然舒展恢复为箭头**。

**界面语言：** 简体中文、English、Deutsch、Español、Français、Italiano、Português、Русский。可在设置面板自定义语言栏自由切换，或默认自动跟随系统语言。[参与添加或校对翻译](locales/README.md)。

![FluidCursor 变形与主题预览](preview.png)

> 离线预览依次展示 **极简雾银 × Skydive 圆角箭头 × 彗星流光**、**冰蓝流光 × 经典带柄箭头 × 霓虹丝带**、**自定义 HEX 霓虹粉 × osu! 圆环准星 × 光点尾迹**、**墨曜高反差 × 极简光点**、**冰蓝流光 × 锐利闪电指针 × 流体虹彩** 以及 **黑白自适应 × 折纸飞机** 的速度变形全过程。

![FluidCursor 多形态与自定义样式展示](shapes_preview.png)

> 展示标准箭头、小手、文字竖线（I-Beam）快速移动时平滑收拢融入拖尾，以及浏览器与应用中的抓手从张手到握拳的连续形变。

### 设置面板预览

| 指针 | 拖尾 | 动效 |
| :---: | :---: | :---: |
| ![指针设置](docs/ui_appearance.png) | ![拖尾设置](docs/ui_trail.png) | ![动效设置](docs/ui_motion.png) |

| 渲染 | 系统 |
| :---: | :---: |
| ![渲染设置](docs/ui_engine.png) | ![系统设置](docs/ui_system.png) |

---

## 核心特性

- **统一 2D SDF 液态变形融合**
  - **38 种系统与应用光标形态**：完整适配标准箭头、小手、文字竖线（I-Beam）、文档/编辑器左侧向右行选择箭头、四向窗口拉伸箭头（`↔` / `↕` / `↖↘` / `↗↙`）、精密十字准星、四向移动、加载旋转环（`AppStarting` / `Wait`）、跨应用张手/握拳抓手、中键滚轮平移、缩放镜、表格十字及拖拽角标；无法识别的专属光标（如画笔、游戏准星）自动保留原生显示。
  - **跨形态丝滑过渡**：不同形态切换时在 2D 距离场中连续液态形变（145ms 三次缓动，中途折返无跳变）；窗口边缘滑向四角时沿最短角顺滑旋转。
  - **低速零微移晃动 & 两种拖尾引擎**：低速瞄准时零尾迹不晃眼；高速甩动时平滑融入最高 **128 节点向心 Catmull-Rom 样条**，支持速度驱动拖尾与 **物理运动模糊拖尾** 一键切换。
- **现代 Fluent 2 设置面板与深度自定义**
  - **自适应深浅色五页式 Fluent 2 面板**：采用中性深浅色调并实时同步 Windows 系统强调色，清晰划分为 `指针`、`拖尾`、`动效`、`渲染`、`系统`（支持 `1`–`5` 快捷键切页），全部二级菜单（托盘菜单、我的预设、排除应用）均采用自绘圆角深浅色 Fluent 2 菜单，内置**全选项悬停即刻实时预览**、**32 步多步撤销（`Ctrl+Z`）**与点击数值直接输入。
  - **多命名用户预设**：移除内置预设条，支持保存、切换、覆写与删除最多 **20 个自定义命名预设**，可从顶部菜单或托盘菜单一键切换（自动迁移旧版单配置存档）。
  - **8 种指针模式**：`skydive`（圆角无柄）、`classic`（经典带柄）、`osu`（圆环准星）、`dot`（悬浮光点）、`paperplane`（双色折纸飞机）、`lightning`（锐利闪电）、`native`（保留原生指针仅叠拖尾）、`customskin`（导入 `.cur` / 动态 `.ani` / `.png` 皮肤，自动识别同目录光标包，支持手动微调点击落点 X/Y 偏移）。
  - **5 种拖尾风格 + 独立特效 + 光晕宽度与双色渐变**：`comet`、`neon`、`beads`、`minimal`、`fluid`（流体虹彩涡流），支持独立开关 **拖尾 / 变形 / 随速度变色 / 高速斩击 / 火花粒子 / 静止呼吸光效**，并支持 **`30%–300%` 光晕宽度调节** 与 **双色渐变光晕**。
  - **亚像素抗锯齿实时背景反色**：通过后台异步 512×512 屏幕区域采样实现逐像素抗锯齿实时背景反色，与普通模式同等清晰、无锯齿无掉帧。
  - **硬件指针 & 远程串流适配**：支持全程 32bpp 硬件指针，并支持 Parsec / RDP 远程自动切换与独立倍率缩放，兼容 Apollo SudoVDA 等虚拟显示器。
  - **日常交互优化**：可调倍率的**晃动定位（`1.5x–4.5x`）**与呼吸脉冲、**大写锁定提示**（支持桌面胶囊提示或将指针直接切换为保持标准倾角的 **`A`** 指针皮肤，零掉帧且完整适配变形与拖尾特效）、静止后隐藏（1–300 秒，隐藏期间 0% 占用）、可选截图自动隐藏指针（默认关闭以避免触发 NVIDIA 即时重放的 DRM 拦截）、设置面板直接录制全局快捷键、隐藏托盘图标以及可视化的按应用暂停列表（`disabledProcesses`）。
- **CPU + Direct3D 11 分块混合渲染**
  - 按 16×16 图块仅绘制指针、拖尾与点击波纹覆盖的区域，通过多区域互不重叠的 `UpdateLayeredWindow` 提交，静止平移复用已绘位图。
  - 支持 **CPU + GPU 混渲（推荐，约 11 MB 显存）**、**仅 CPU（约 5 MB 内存、0 显存，卸载 `d3d11.dll`）** 与 **仅 GPU（满载无缝回退 CPU）**。
  - 原生兼容 Win11 自动隐藏任务栏（`NonRudeHWND` + 1px 触发边缘留白）。
- **全面系统界面覆盖（UIAccess）与防丢光标守卫**
  - 绿色便携版免提权即可覆盖任务栏、系统设置与日常应用；内置一键 **UIAccess** 安装（无需 Windows SDK，本地自签名安装至 `C:\Program Files\FluidCursor`，用户配置自动持久化至 `%APPDATA%\FluidCursor\config.json`），稳定覆盖开始菜单、控制栏、任务栏搜索、缩略图预览、Alt+Tab / 任务视图与系统输入法选字框。
  - 独立内核守卫进程 `--cursor-guardian`（支持脱离父级 Job Object）平时 0% CPU 休眠，即便主程序被强杀也会在 1ms 内自动恢复全部系统光标；另附 `restore_cursor.ps1` 应急脚本。
- **原生 macOS 通用版**
  - 原生 **Swift + Metal** 通用架构（Apple Silicon + Intel），与 Windows 版对齐 6 套主预设 + 经典扩展主题、8 种指针样式、5 种拖尾风格、多形态识别、光晕粗细与双色渐变、物理运动模糊、晃动定位、全屏暂停、录屏隐藏与三页式设置窗口。详见 [macos/README.md](macos/README.md)。

---

## 快速上手

1. 前往 [GitHub Releases](https://github.com/lyfiiu/FluidCursor/releases/latest) 下载对应平台安装包：
   - **Windows 10/11 (x64) 安装版（推荐）**：下载并运行 `FluidCursor-win64-setup.exe`，像标准桌面软件一样安装至 `Program Files\FluidCursor`，内置开始菜单快捷方式、可选系统界面覆盖（UIAccess）、支持在 Windows **设置 → 应用** 中标准卸载，且支持**点击「检查更新」自动下载校验并静默升级**（自动保留 `%APPDATA%\FluidCursor\config.json` 配置）。
   - **Windows 10/11 (x64) 绿色便携版**：下载 `FluidCursor-win64-portable.zip` 解压后运行 `FluidCursor.exe`（同样支持应用内自动原地更新）。
   - **macOS 14+ (Apple Silicon & Intel 通用版)**：下载 `FluidCursor-macos-universal.zip` 解压后打开 `FluidCursor.app`（说明见 [macos/README.md](macos/README.md)）
2. **双击右下角托盘图标**（或按 **`Ctrl + Alt + S`**）打开设置面板；**右键托盘图标**快速切换样式。
3. 全局快捷键：
   - **`Ctrl + Alt + M`**：暂停 / 恢复动态变形特效
   - **`Ctrl + Alt + S`**：随时打开设置面板（隐藏托盘图标后也可再次双击 `FluidCursor.exe` 唤出）

### 选择渲染方式（Windows）

在设置窗口左侧切换至 **「渲染」**：

| 模式 | `cpuRendering` | `gpuAcceleration` | 工作方式 |
| --- | :---: | :---: | --- |
| **CPU + GPU 混渲（推荐）** | `true` | `true` | 默认。小范围移动由 CPU 处理，大幅高速拖尾由两者同帧分块协作（约 11 MB 显存），显卡忙时由 CPU 无缝补完当前帧。 |
| **仅 CPU** | `true` | `false` | 全部图块由 CPU 绘制（约 5 MB 内存，0 显存），关闭 GPU 时卸载 `d3d11.dll`，适合极致轻量与办公省电。 |
| **仅 GPU** | `false` | `true` | 优先由 GPU 计算着色器绘制图块，显卡满载或超时自动回退 CPU。 |

### 系统要求

- **Windows**：Windows 10 (1803+) / Windows 11 64 位；GPU 加速需 Direct3D 11 功能级别 11_0（仅 CPU 渲染无需）。
- **macOS**：macOS 14.0+（Apple Silicon 或 Intel，支持 Metal）。

---

## 配置参数 (`config.json`)

绿色便携版直接读写程序同目录的 `config.json`；安装到 `C:\Program Files\FluidCursor`（UIAccess 模式）或只读目录时，程序会自动将配置迁移并持久化保存在 `%APPDATA%\FluidCursor\config.json`（若需在可写目录强制便携模式，可设置环境变量 `FLUIDCURSOR_PORTABLE=1` 或同目录放置 `portable.flag`）。修改保存后实时热加载。

| 参数 | 默认值 | 说明 |
| --- | --- | --- |
| `language` | `"auto"` | 界面语言（`auto`、`zh-CN`、`en`、`de`、`es`、`fr`、`it`、`pt`、`ru`） |
| `preset` | `"invert"` | 快捷视觉预设：`skydive` / `mist` / `fluid` / `obsidian` / `invert` / `custom` |
| `cursorStyle` | `"skydive"` | 指针样式：`skydive` / `classic` / `osu` / `dot` / `paperplane` / `lightning` / `native` / `customskin` |
| `trailStyle` | `"minimal"` | 拖尾风格：`comet` / `neon` / `beads` / `minimal` / `fluid` |
| `morphAnimation` | `"spin"` | 变形动画：`grow`（顺势收展） / `spin`（经典弧线旋正） |
| `arrowSize` | `22.0` | 静止指针逻辑尺寸（DIP，`12–56`） |
| `trailWidth` | `16.0` | 拖尾头部直径（DIP，`3–32`） |
| `trailDurationMs` | `145.0` | 拖尾存留时长（毫秒，`60–600`；物理运动模糊模式下为快门曝光倍率基准） |
| `trailOpacity` | `0.46` | 拖尾基础不透明度（`0.05–1.0`） |
| `arrowOpacity` | `0.94` | 静止指针不透明度（`0.20–1.0`） |
| `glowStrength` | `0.14` | 柔光外晕强度（`0.0–1.0`） |
| `glowWidth` | `1.00` | 光晕扩散粗细倍率（`0.30–3.00`） |
| `morphStartSpeed` / `morphFullSpeed` | `260.0` / `1050.0` | 开始变形与完全融进拖尾的速度阈值（逻辑 px/s） |
| `morphInMs` / `morphOutMs` | `70.0` / `125.0` | 融入拖尾与恢复指针的过渡时长（毫秒） |
| `enableTrail` / `enableMorph` | `true` / `true` | 独立开关流光拖尾与移动变形融合 |
| `realInvertCursor` | `true` | 亚像素抗锯齿实时背景反色指针 |
| `breathingEffect` | `false` | 鼠标静止时柔和的正弦呼吸微光脉动 |
| `speedColors` / `slashEffect` / `sparkParticles` | `false` | 速度分级配色、空间斩击高光与高速火花粒子 |
| `physicsMotionBlur` | `false` | 物理快门运动模糊拖尾模式 |
| `clickPulse` | `true` | 点击微缩按压与柔和光环波纹反馈 |
| `shakeToLocate` | `false` | 快速晃动鼠标放大定位 |
| `pauseInFullscreen` | `true` | 全屏游戏自动暂停（浏览器网页全屏除外） |
| `excludeFromCapture` | `false` | 通过 `WDA_EXCLUDEFROMCAPTURE` 在截屏/录屏中隐藏动态指针层（默认关闭以避免触发 NVIDIA 即时重放的 DRM 保护） |
| `cpuRendering` / `gpuAcceleration` | `true` / `true` | 控制 CPU 与 Direct3D 11 计算着色器图块渲染 |
| `hardwareCursorMode` | `false` | 全程 32bpp 硬件指针（物理 0ms 延迟，叠层仅绘制拖尾） |
| `autoHardwareCursorInRemote` / `remoteCursorScale` | `true` / `0.55` | Parsec / RDP 远程自动切换硬件指针及缩放倍率（`0.20–2.50`） |
| `enableHotkeys` / `toggleHotkey` / `settingsHotkey` | `true` / `"Ctrl+Alt+M"` / `"Ctrl+Alt+S"` | 全局快捷键开关与自定义按键组合 |
| `hideTrayIcon` | `false` | 隐藏右下角系统托盘图标 |
| `autoHideDelaySec` | `0.0` | 静止自动隐藏延迟秒数（`0` 为关闭） |
| `maxTrailNodes` | `48` | 轨迹样条节点上限（`12–128`） |
| `disabledProcesses` | `[]` | 前台进程名黑名单数组（如 `["League of Legends.exe"]`） |
| `customColor` / `customAccent` / `customGlowColor2` / `customTrailColor` | HEX 颜色 | 自定义指针主体、光晕/描边、第二光晕渐变色与拖尾主色 |
| `customSkinPath` | `""` | 自定义光标皮肤路径（支持 `.cur` / `.ani` / `.png` 及光标包目录） |
| `customSkinOffsetX` / `customSkinOffsetY` | `0.0` / `0.0` | 自定义皮肤点击落点水平/垂直偏移（逻辑 DIP，`-60` ~ `+60`） |

---

## 一键覆盖开始菜单 / 控制栏 / 系统输入法（UIAccess 模式）

默认绿色便携版免安装即可覆盖任务栏、托盘弹窗、Windows 设置与日常应用；如需在 **开始菜单、Win11 控制栏、任务栏搜索、缩略图预览、Alt+Tab / 任务视图与系统输入法选字框** 上方也稳定显示动态指针，打开设置 → **渲染** → 点击 **「一键启用」** 即可（内置原生 Win32 资源写入，无需 Windows SDK，仅本机生成自签名证书并安装到 `C:\Program Files\FluidCursor`，随时可在设置中一键卸载）。

也支持使用脚本安装或卸载：

```powershell
powershell -ExecutionPolicy Bypass -File .\install_uiaccess.ps1
# 卸载与移除本地自签名证书：
powershell -ExecutionPolicy Bypass -File .\uninstall_uiaccess.ps1
```

---

## 从源码编译

### Windows

需要 Visual Studio 2022（含「使用 C++ 的桌面开发」工作负载）与 Windows 10/11 SDK：

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1
```

编译产物输出至 `build\FluidCursor.exe`。如需同时打包 Windows 标准安装程序（`dist\FluidCursor-win64-setup.exe`，需安装 Inno Setup 6）：

```powershell
powershell -ExecutionPolicy Bypass -File .\build_installer.ps1
```

运行 8 语言 × 4 DPI 界面布局自检：

```powershell
powershell -ExecutionPolicy Bypass -File .\test_localization.ps1
```

生成离线预览图：

```powershell
.\build\FluidCursor.exe --render-preview preview.png --render-shapes shapes_preview.png
```

### macOS

需要 macOS 14+ 与 Xcode Command Line Tools：

```bash
cd macos
ARCH=universal ./build.sh
./build/FluidCursor.app/Contents/MacOS/FluidCursor --selftest
```

---

## 参与贡献

欢迎提交 Issue、翻译校对与 Pull Request！提交前请阅读 [CONTRIBUTING.md](CONTRIBUTING.md)。

## 代码签名与隐私政策

官方发布构建与 SignPath Foundation 代码签名策略详见英文主页 [Code signing policy](README.md#code-signing-policy)。FluidCursor 不收集任何遥测或个人数据，仅在你主动点击「检查更新」时请求 GitHub Releases API。

## 开源协议

[MIT](LICENSE)
