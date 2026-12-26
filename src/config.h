#pragma once

#include <string>
#include <vector>
#include <cstdint>
#include <Windows.h>

namespace fc {

inline constexpr const wchar_t* kAppVersionW = L"2.3.0";
inline constexpr const char* kAppVersionA = "2.3.0";

// Standard upper-left pointer rest orientation (-116 deg in screen Y-down coords)
inline constexpr float kRestAngleRad = -2.0245819f;

enum class ThemePreset : int {
    Mist     = 0,  // 极简雾银: frosted translucent silver-white, clean minimal comet
    Skydive  = 1,  // 冰蓝流光: OpenAI Skydive ice-blue glow + full high-speed effects
    Obsidian = 2,  // 墨曜高反差: crisp dark ink + pure white rim for light backgrounds
    Pure     = 3,  // 霓虹流体: iridescent fluid vortex + origami PaperPlane showcase
    Custom   = 4,  // 自定义: auto-selected whenever any appearance/feel setting is customized
    Invert   = 5   // 黑白自适应: dual-polarity frosted dark/white contrast for any background
};

enum class CursorStyle : int {
    Skydive    = 0, // Signature rounded stemless Skydive dart
    Classic    = 1, // Sleek modern pointed arrow with refined short stem
    Osu        = 2, // osu! inspired luminous ring + precision center dot
    Dot        = 3, // Minimalist floating orb that stretches into comet trail
    PaperPlane = 4, // Minimalist folded origami paper plane dart
    Lightning  = 5, // Electric jagged lightning bolt pointer
    Native     = 6, // Keep genuine Windows native system pointer + overlay fluid trail
    CustomSkin = 7  // User-imported .cur / .ani / .png cursor skin + trail & morph
};

enum class TrailStyle : int {
    Comet   = 0,   // Seamless tapered liquid comet ribbon
    Neon    = 1,   // Luminous energy ribbon with enhanced outer halo
    Beads   = 2,   // osu! inspired fading luminous orb trail along spline
    Minimal = 3,   // Ultra-slim razor-clean whisper ribbon
    Fluid   = 4    // Iridescent fluid-vortex ribbon with analytical swirl shimmer
};

enum class MorphAnimStyle : int {
    Grow = 0,      // Default: keep current cursor orientation and grow/retract smoothly along its shape
    Spin = 1       // Classic: align to travel direction and spin back along curved arc
};

struct ColorRGBA {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
};

struct ThemeColors {
    ColorRGBA arrowFill;       // Main cursor interior color
    ColorRGBA arrowRim;        // Subtle high-contrast outline / specular rim
    ColorRGBA arrowShadow;     // Soft drop shadow / halo for readability on any background
    ColorRGBA trailCore;       // Main trail ribbon color (RGB, alpha controlled separately)
    ColorRGBA trailEdge;       // Subtle contrast edge / outer glow tint of trail
    ColorRGBA glowColor2{ 0.0f, 0.0f, 0.0f, 0.0f }; // Optional 2nd glow gradient color (a = 1 when enabled)
    float trailAlphaScale = 1.0f;
    float glowBoost = 0.0f;
};

struct AppConfig {
    std::string language = "auto";
    ThemePreset preset = ThemePreset::Invert;
    CursorStyle cursorStyle = CursorStyle::Skydive;
    TrailStyle trailStyle = TrailStyle::Minimal;
    MorphAnimStyle morphAnimation = MorphAnimStyle::Spin;

    // Geometry in logical DIPs (automatically scaled by monitor DPI)
    float arrowSize = 22.0f;        // Overall cursor size in DIPs
    float trailWidth = 16.0f;       // Trail head diameter in DIPs
    float trailDurationMs = 145.0f; // Trail lifetime in milliseconds (or shutter scale in physics mode)
    float trailOpacity = 0.46f;     // Peak trail opacity [0.05..1.0]
    bool speedColors = false;       // Brighten and densify the trail as speed rises
    float arrowOpacity = 0.94f;     // Rest cursor opacity [0.2..1.0]

    // Velocity-driven morph tuning (logical DIPs/sec)
    float morphStartSpeed = 260.0f; // Below this: crisp cursor with zero trail
    float morphFullSpeed = 1050.0f; // Above this: fully morphed into fluid trail
    bool slashEffect = false;       // Fine blade core and directional flare during fast swipes
    float morphInMs = 70.0f;        // Smooth shape-aligned melt into trail on swipe
    float morphOutMs = 125.0f;      // Smooth, natural bloom/grow back on stop

    // Behavior & performance toggles
    bool hideSystemArrow = true;
    bool enableTrail = true;          // Render fluid trail behind fast cursor movement
    bool enableMorph = true;          // Melt cursor into trail during fast movement (false = keep crisp cursor)
    bool realInvertCursor = true;     // Subpixel anti-aliased real-time background-inverting cursor
    bool breathingEffect = false;     // Subtle sinusoidal breathing glow pulse while resting
    bool pauseInFullscreen = true;
    bool clickPulse = true;
    bool directionalRecovery = true;  // CW/CCW curvature-aware bloom & angular settle (in Spin mode)
    bool physicsMotionBlur = false;   // Frame-displacement physical shutter motion blur trail mode
    bool shakeToLocate = false;       // macOS-style shake cursor rapidly to enlarge & locate
    bool cpuRendering = true;         // Participate in tile shading while the GPU is running
    bool gpuAcceleration = true;      // Optional D3D11 compute, with same-frame CPU fallback
    bool excludeFromCapture = false;  // Hide overlay cursor from screenshots / screen capture (WDA_EXCLUDEFROMCAPTURE)
    bool hardwareCursorMode = false;  // Synthesize 32bpp ARGB hardware cursors for physical 0ms pointer latency
    bool autoHardwareCursorInRemote = true; // Automatically enable 0ms hardware cursor mode during Parsec / RDP remote sessions
    float remoteCursorScale = 0.55f;  // Scale multiplier [0.20..2.50] for remote hardware cursor sessions (Parsec/RDP)
    bool enableHotkeys = true;        // Register global hotkeys (disable to avoid colliding with other apps)
    std::string toggleHotkey = "Ctrl+Alt+M";
    std::string settingsHotkey = "Ctrl+Alt+S";
    bool hideTrayIcon = false;        // Hide taskbar tray icon (reopen settings via hotkey or re-launching exe)
    float glowStrength = 0.14f;
    float glowWidth = 1.0f;           // Outer glow / halo thickness multiplier [0.30..3.00]
    bool sparkParticles = false;      // Emit short-lived sparks behind fast pointer movement
    float autoHideDelaySec = 0.0f;    // 0 = disabled; >0 = smoothly fade out cursor after N idle seconds
    int maxTrailNodes = 48;           // 12..128 spline nodes (higher = zero segmentation on fast wide arcs)
    std::vector<std::string> disabledProcesses; // Foreground process names where FluidCursor pauses automatically

    // Explicit HEX colors (synchronized transparently by ApplyPreset; edited directly in Custom mode)
    std::string customColorHex = "#1E222B";
    std::string customAccentHex = "#FFFFFF";
    std::string customGlowColor2Hex = "";
    std::string customTrailHex = "#3D4454";

    // Optional path to user-imported .cur / .ani / .png cursor skin or folder (active when cursorStyle == CustomSkin)
    std::string customSkinPath = "";
    // Manual click-point / hotspot shift in logical DIPs [-60..+60] for custom PNG/cursor skins
    float customSkinOffsetX = 0.0f;
    float customSkinOffsetY = 0.0f;

    ThemeColors ResolveTheme() const;
    void ApplyPreset(ThemePreset p);
    ThemePreset DetectMatchingPreset() const;
    void SyncPresetFromValues();
};

class ConfigManager {
public:
    explicit ConfigManager(const std::wstring& path);

    bool Load();
    bool Save() const;
    // Returns true if file timestamp changed and config was reloaded
    bool PollHotReload();

    const AppConfig& Get() const { return config_; }
    AppConfig& Mutable() { return config_; }
    const std::wstring& Path() const { return path_; }

    void SetPreset(ThemePreset preset);
    void SetCursorStyle(CursorStyle style);
    void SetTrailStyle(TrailStyle style);
    void SetMorphAnimation(MorphAnimStyle style);
    void SetAutoHideDelaySec(float sec);
    void UpdateConfig(const AppConfig& cfg, bool saveToDisk);
    void ResetToDefaults();

    static std::wstring GetAppDataDirectory();
    static std::wstring ResolveConfigPath(const std::wstring& exeDir);
    static void ClampConfig(AppConfig& cfg);
    static COLORREF ParseHexToColorRef(const std::string& hex, COLORREF fallback);
    static std::string ColorRefToHex(COLORREF color);
    static bool ParseHotkeySpec(const std::string& spec, UINT& outMods, UINT& outVk);

private:
    void TouchWriteTime();

    mutable std::wstring path_;
    AppConfig config_;
    FILETIME lastWriteTime_{};
    bool hasWriteTime_ = false;
};

const wchar_t* PresetDisplayName(ThemePreset preset);
const wchar_t* PresetShortSubtitle(ThemePreset preset);
std::string PresetKeyName(ThemePreset preset);
ThemePreset ParsePresetKey(const std::string& key);

const wchar_t* CursorStyleDisplayName(CursorStyle style);
std::string CursorStyleKeyName(CursorStyle style);
CursorStyle ParseCursorStyleKey(const std::string& key);

const wchar_t* TrailStyleDisplayName(TrailStyle style);
std::string TrailStyleKeyName(TrailStyle style);
TrailStyle ParseTrailStyleKey(const std::string& key);

const wchar_t* MorphAnimStyleDisplayName(MorphAnimStyle style);
std::string MorphAnimStyleKeyName(MorphAnimStyle style);
MorphAnimStyle ParseMorphAnimStyleKey(const std::string& key);

} // namespace fc
