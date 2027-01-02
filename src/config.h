#pragma once

#include <string>
#include <vector>
#include <cstdint>
#include <Windows.h>

namespace fc {

inline constexpr const wchar_t* kAppVersionW = L"2.9.1";
inline constexpr const char* kAppVersionA = "2.9.1";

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
    CustomSkin = 7, // User-imported .cur / .ani / .png cursor skin + trail & morph
    CapsA      = 8  // Internal runtime-only CapsLock uppercase 'A' pointer style (never persisted)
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

enum class InvertMode : int {
    Off   = 0,     // Normal user/preset pointer color
    Color = 1,     // Per-pixel full-color real-time background inversion
    BW    = 2      // High-contrast monochrome black/white adaptive inversion (area-averaged luminance)
};

enum class CapsLockPos : int {
    BottomCenter = 0, // Bottom-center of active cursor monitor work area
    Corner       = 1, // Bottom-right corner of active cursor monitor work area
    Cursor       = 2  // Follow near mouse cursor
};

enum class UiThemeMode : int {
    System = 0,       // Follow Windows system dark/light theme
    Light  = 1,       // Always Light mode
    Dark   = 2        // Always Dark mode
};

enum class ParamId : int {
    ArrowSize = 0,
    GlowWidth,
    TrailWidth,
    TrailDurationMs,
    TrailOpacityPct,
    MaxTrailNodes,
    MorphStartSpeed,
    MorphFullSpeed,
    MorphInMs,
    MorphOutMs,
    AutoHideDelaySec,
    RemoteCursorScalePct,
    CustomSkinOffsetX,
    CustomSkinOffsetY,
    ArrowOpacityPct,
    ShakeMaxScale,
    ShadowOpacityPct,
    ShadowBlurPct,
    ClickPulseStrengthPct,
    Count
};

struct ParamRange {
    float minVal;
    float maxVal;
    float step;
};

constexpr ParamRange kParamRanges[static_cast<int>(ParamId::Count)] = {
    {  12.0f,   56.0f,  1.0f }, // ArrowSize (px)
    {  30.0f,  300.0f, 10.0f }, // GlowWidth (%)
    {   3.0f,   32.0f,  0.5f }, // TrailWidth (px)
    {  60.0f,  600.0f,  5.0f }, // TrailDurationMs (ms)
    {   5.0f,  100.0f,  1.0f }, // TrailOpacityPct (%)
    {  12.0f,  128.0f,  4.0f }, // MaxTrailNodes
    {  40.0f, 1200.0f, 10.0f }, // MorphStartSpeed (px/s)
    { 160.0f, 4000.0f, 20.0f }, // MorphFullSpeed (px/s)
    {  15.0f,  300.0f,  5.0f }, // MorphInMs (ms)
    {  30.0f,  500.0f,  5.0f }, // MorphOutMs (ms)
    {   0.0f,  300.0f,  1.0f }, // AutoHideDelaySec (s)
    {  20.0f,  250.0f,  5.0f }, // RemoteCursorScalePct (%)
    { -60.0f,   60.0f,  1.0f }, // CustomSkinOffsetX (px)
    { -60.0f,   60.0f,  1.0f }, // CustomSkinOffsetY (px)
    {  20.0f,  100.0f,  1.0f }, // ArrowOpacity (%)
    {   1.5f,    4.5f,  0.1f }, // ShakeMaxScale (x)
    {   0.0f,  100.0f,  2.0f }, // ShadowOpacityPct (%)
    {  40.0f,  250.0f,  5.0f }, // ShadowBlurPct (%)
    {  30.0f,  250.0f,  5.0f }  // ClickPulseStrengthPct (%)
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
    ColorRGBA clickColor{ 1.0f, 1.0f, 1.0f, 1.0f }; // rgb = click ripple color, a = strength multiplier [0.30..2.50]
    float trailAlphaScale = 1.0f;
    float glowBoost = 0.0f;
};

struct SavedProfile {
    bool operator==(const SavedProfile&) const = default;
    bool valid = false;
    std::string name;
    ThemePreset basePreset = ThemePreset::Invert;
    CursorStyle cursorStyle = CursorStyle::Skydive;
    TrailStyle trailStyle = TrailStyle::Minimal;
    MorphAnimStyle morphAnimation = MorphAnimStyle::Spin;
    bool enableTrail = true;
    bool enableMorph = true;
    bool realInvertCursor = true;
    InvertMode invertMode = InvertMode::Color;
    bool rainbowCursor = false;
    bool breathingEffect = false;
    bool speedColors = false;
    bool slashEffect = false;
    bool sparkParticles = false;
    bool physicsMotionBlur = false;
    bool clickPulse = true;
    float clickPulseStrength = 1.0f;
    bool shakeToLocate = false;
    float shakeMaxScale = 2.6f;
    float arrowSize = 22.0f;
    float arrowOpacity = 0.94f;
    float glowStrength = 0.14f;
    float glowWidth = 1.0f;
    float shadowOpacity = 0.30f;
    float shadowBlur = 1.0f;
    float trailWidth = 16.0f;
    float trailDurationMs = 145.0f;
    float trailOpacity = 0.46f;
    float morphStartSpeed = 260.0f;
    float morphFullSpeed = 1050.0f;
    float morphInMs = 70.0f;
    float morphOutMs = 125.0f;
    int maxTrailNodes = 48;
    std::string customColorHex = "#2E3645";
    std::string customAccentHex = "#FFFFFF";
    std::string customGlowColor2Hex = "";
    std::string customTrailHex = "#EBF2FF";
    std::string customShadowHex = "";
    std::string customClickColorHex = "";
    std::string customSkinPath = "";
    float customSkinOffsetX = 0.0f;
    float customSkinOffsetY = 0.0f;
};

// Hard cap on named user presets (settings_ui.cpp disables "+ Save current as new preset..." at the
// cap; SaveOrUpdateUserPreset() also refuses to append beyond it and returns -1).
inline constexpr size_t kMaxUserPresets = 20;

struct AppConfig {
    bool operator==(const AppConfig&) const = default;
    void RestoreDefaults();
    std::string language = "auto";
    ThemePreset preset = ThemePreset::Invert;
    ThemePreset basePreset = ThemePreset::Invert; // Visual styling source preserved across single-field edits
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
    bool realInvertCursor = true;     // Kept synced with invertMode != InvertMode::Off for backward compatibility
    InvertMode invertMode = InvertMode::Color; // Off / Color (per-pixel) / BW (high-contrast monochrome)
    bool rainbowCursor = false;       // Smooth predictable rainbow-cycling pointer body
    bool breathingEffect = false;     // Subtle sinusoidal breathing glow pulse while resting
    bool pauseInFullscreen = true;
    bool clickPulse = true;
    float clickPulseStrength = 1.0f;  // Click ripple strength/visibility multiplier [0.30..2.50]
    bool directionalRecovery = true;  // CW/CCW curvature-aware bloom & angular settle (in Spin mode)
    bool physicsMotionBlur = false;   // Frame-displacement physical shutter motion blur trail mode
    bool shakeToLocate = false;       // macOS-style shake cursor rapidly to enlarge & locate
    float shakeMaxScale = 2.6f;       // Target enlargement multiplier [1.5..4.5] when shake-to-locate triggers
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
    bool capsLockIndicator = false;   // Optional floating CapsLock ON indicator pill (click to turn off)
    CapsLockPos capsLockIndicatorPos = CapsLockPos::BottomCenter;
    float glowStrength = 0.14f;
    float glowWidth = 1.0f;           // Outer glow / halo thickness multiplier [0.30..3.00]
    float shadowOpacity = 0.30f;      // Drop shadow opacity [0.0..1.0] (0 = off)
    float shadowBlur = 1.0f;          // Drop shadow softness/spread multiplier [0.40..2.50]
    bool sparkParticles = false;      // Emit short-lived sparks behind fast pointer movement
    float autoHideDelaySec = 0.0f;    // 0 = disabled; >0 = smoothly fade out cursor after N idle seconds
    int maxTrailNodes = 48;           // 12..128 spline nodes (higher = zero segmentation on fast wide arcs)
    std::vector<std::string> disabledProcesses; // Foreground process names where FluidCursor pauses automatically

    // UI & persistence preferences
    bool autoSaveConfig = true;       // Automatically persist Settings panel edits to config.json
    UiThemeMode uiTheme = UiThemeMode::System; // Settings & popup theme: System / Light / Dark

    // Explicit HEX colors (synchronized transparently by ApplyPreset; edited directly without visual jumps)
    std::string customColorHex = "#2E3645";
    std::string customAccentHex = "#FFFFFF";
    std::string customGlowColor2Hex = "";
    std::string customTrailHex = "#EBF2FF";
    std::string customShadowHex = ""; // Empty = clean automatic shadow tint; #RRGGBB = custom shadow color
    std::string customClickColorHex = ""; // Empty = follow trail color; #RRGGBB = independent click ripple color

    // Optional path to user-imported .cur / .ani / .png cursor skin or folder (active when cursorStyle == CustomSkin)
    std::string customSkinPath = "";
    // Manual click-point / hotspot shift in logical DIPs [-60..+60] for custom PNG/cursor skins
    float customSkinOffsetX = 0.0f;
    float customSkinOffsetY = 0.0f;

    // Legacy single saved snapshot (kept synced with userPresets[0] for backward compatibility)
    SavedProfile savedProfile{};
    // Multiple named user presets saved by the user
    std::vector<SavedProfile> userPresets;

    ThemeColors ResolveTheme() const;
    void ApplyPreset(ThemePreset p);
    ThemePreset DetectMatchingPreset() const;
    void SyncPresetFromValues();
    std::wstring FormatActivePresetLabel() const;
    SavedProfile CurrentProfile() const;
    void SaveCurrentToProfile();
    bool ApplySavedProfile();
    void ClearSavedProfile();
    int FindMatchingUserPreset() const;
    // Returns the index of the saved/updated preset, or -1 when a NEW name cannot be added because
    // the list is already at kMaxUserPresets (existing presets are never overwritten in that case).
    int SaveOrUpdateUserPreset(const std::string& name);
    bool ApplyUserPreset(size_t index);
    bool DeleteUserPreset(size_t index);
    static bool ProfileMatchesAppearance(const SavedProfile& a, const SavedProfile& b);
};

class ConfigManager {
public:
    explicit ConfigManager(const std::wstring& path);

    bool Load();
    bool Save(bool forceOverwrite = false);
    bool EnsureFileExistsForOpen();
    // Returns true if file timestamp changed and valid config was reloaded
    bool PollHotReload();

    const AppConfig& Get() const { return config_; }
    AppConfig& Mutable() { return config_; }
    const std::wstring& Path() const { return path_; }
    bool IsAutoSavePaused() const { return autoSavePaused_; }
    bool LastSaveFailed() const { return lastSaveFailed_; }

    bool SetPreset(ThemePreset preset);
    bool SetCursorStyle(CursorStyle style);
    bool SetTrailStyle(TrailStyle style);
    bool SetMorphAnimation(MorphAnimStyle style);
    bool SetAutoHideDelaySec(float sec);
    bool UpdateConfig(const AppConfig& cfg, bool saveToDisk, bool forceOverwrite = false);
    bool ResetToDefaults();

    static std::wstring GetAppDataDirectory();
    static std::wstring ResolveConfigPath(const std::wstring& exeDir);
    static void ClampConfig(AppConfig& cfg);
    static COLORREF ParseHexToColorRef(const std::string& hex, COLORREF fallback);
    static std::string ColorRefToHex(COLORREF color);
    static bool ParseHotkeySpec(const std::string& spec, UINT& outMods, UINT& outVk);
    static std::string VkToHotkeyName(UINT vk);

private:
    void TouchWriteTime();

    std::wstring path_;
    AppConfig config_;
    std::vector<std::pair<std::string, std::string>> unknownTopFields_;
    FILETIME lastWriteTime_{};
    bool hasWriteTime_ = false;
    bool autoSavePaused_ = false;
    bool lastSaveFailed_ = false;
    int hotReloadFailCount_ = 0;
    FILETIME failedWriteTime_{};
    bool hasFailedWriteTime_ = false;
};

const wchar_t* CapsLockPosDisplayName(CapsLockPos pos);
std::string CapsLockPosKeyName(CapsLockPos pos);
CapsLockPos ParseCapsLockPosKey(const std::string& key);

const wchar_t* UiThemeModeDisplayName(UiThemeMode mode);
std::string UiThemeModeKeyName(UiThemeMode mode);
UiThemeMode ParseUiThemeModeKey(const std::string& key);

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
