#include "fluent_menu.h"
#include "localization.h"
#include "settings_ui.h"

#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <objidl.h>
#include <uxtheme.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cwctype>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

namespace Gdiplus {
using std::min;
using std::max;
}
#include <gdiplus.h>

#pragma comment(lib, "uxtheme.lib")

namespace fc {

namespace {

constexpr wchar_t kSettingsClassName[] = L"FluidCursorSettingsWindowClass";
constexpr int kClientWDip = 740;
constexpr int kClientHDip = 640;
// The right-facing language strip is a transient overlay in the content area;
// it must not widen the persistent navigation rail or move its divider.
constexpr int kRailWDip   = 172;

int ClientHeightForWorkArea(const RECT& work, UINT dpi, DWORD style, DWORD exStyle) {
    RECT frame{};
    AdjustWindowRectExForDpi(&frame, style, FALSE, exStyle, dpi);
    const int available = work.bottom - work.top - 16 - (frame.bottom - frame.top);
    return std::clamp(MulDiv(available, 96, dpi), 420, kClientHDip);
}
constexpr RECT kLanguageAnchorDip{ 12, 383, 160, 423 };
constexpr int kLanguagePopupPadDip = 4;
constexpr int kLanguagePopupHeaderDip = 0;
constexpr int kLanguagePopupHeaderGapDip = 0;
constexpr int kLanguagePopupRowDip = 30;
constexpr int kLanguagePopupGapDip = 2;
constexpr int kLanguagePopupSepHDip = 1;
constexpr int kLanguagePopupMaxRows = 11;
constexpr int kLanguagePopupWidthDip = 116;

struct LanguagePopupMetrics {
    int pad;
    int headerHeight;
    int headerGap;
    int rowHeight;
    int rowGap;
    int separatorHeight;
    int listStep;
    int border;
    int shadowOffset;
    int margin;
    int labelInset;
    int checkWidth;
    int viewportMaxDip;
    int surfaceMaxDip;
    int scrollTrackDip;
    int rightGapDip;
};
LanguagePopupMetrics GetLanguagePopupMetrics(float scale);
int LanguagePopupViewport(const std::vector<SettingsUI::LanguageOption>& options, int width, int height,
                          const RECT& anchor, const LanguagePopupMetrics& m);
RECT LanguagePopupSurface(const std::vector<SettingsUI::LanguageOption>& options, int width, int height,
                          const RECT& anchor, const LanguagePopupMetrics& m);
int LanguagePopupViewportHeight(const std::vector<SettingsUI::LanguageOption>& options, int width, int height,
                                const RECT& anchor, const LanguagePopupMetrics& m);
int LanguagePopupScrollbarHeight(const std::vector<SettingsUI::LanguageOption>& options, int width, int height,
                                 const RECT& anchor, const LanguagePopupMetrics& m);
RECT PopupVisibleRow(const std::vector<SettingsUI::LanguageOption>& options, int width, int height,
                     const RECT& anchor, const LanguagePopupMetrics& m, const RECT& surface,
                     size_t index, int scrollTop);
int PopupHitRow(const std::vector<SettingsUI::LanguageOption>& options, int width, int height,
                const RECT& anchor, const LanguagePopupMetrics& m, const RECT& surface,
                int scrollTop, const POINT& pt);
RECT LanguagePopupAnchorHere(const std::vector<SettingsUI::HitItem>& items, UINT dpi);

constexpr int kPreviewTimerId = 1;
constexpr UINT kPreviewTimerMs = 16;

enum ToggleId : int {
    TGL_SPEED_COLORS   = 1,
    TGL_SLASH_EFFECT   = 2,
    TGL_SPARKS         = 3,
    TGL_PHYSICS_BLUR   = 4,
    TGL_CLICK_PULSE    = 5,
    TGL_SHAKE_LOCATE   = 6,
    TGL_HW_CURSOR      = 7,
    TGL_AUTO_REMOTE    = 8,
    TGL_FULLSCREEN     = 9,
    TGL_EXCLUDE_CAP    = 10,
    TGL_HOTKEYS        = 11,
    TGL_AUTOSTART      = 12,
    TGL_HIDE_TRAY      = 13,
    TGL_ENABLE_TRAIL   = 14,
    TGL_ENABLE_MORPH   = 15,
    TGL_BREATHING      = 17,
    TGL_CAPSLOCK_OSD   = 19,
    TGL_AUTO_SAVE      = 20
};

enum Page : int { PointerPage, TrailPage, MotionPage, RenderingPage, SystemPage, PageCount };
constexpr const wchar_t* kPageNames[PageCount] = { L"Cursor", L"Trail", L"Animation", L"Rendering", L"System" };

enum ActionId : int {
    ACT_RESET_DEFAULTS  = 1,
    ACT_OPEN_CONFIG     = 2,
    ACT_RESTORE_CURSOR  = 3,
    ACT_CHECK_UPDATES   = 4,
    ACT_UIACCESS        = 5,
    ACT_LANGUAGE        = 6,
    ACT_PICK_SKIN       = 9,
    ACT_PRESETS         = 10,
    ACT_UNDO_PROFILE    = 12,
    ACT_RETRY_SAVE      = 13,
    ACT_USE_FIXED       = 14,
    ACT_EXCLUSIONS      = 15,
    ACT_RESET_GRADIENT  = 16,
    ACT_SAVE_NOW        = 17,
    ACT_RESET_SHADOW    = 18
};

enum SliderId : int {
    SLD_ARROW_SIZE = 0,
    SLD_GLOW_WIDTH,
    SLD_TRAIL_WIDTH,
    SLD_TRAIL_DUR,
    SLD_TRAIL_OPACITY,
    SLD_TRAIL_NODES,
    SLD_MORPH_SPEED,
    SLD_MORPH_FULL,
    SLD_MORPH_IN,
    SLD_MORPH_OUT,
    SLD_AUTO_HIDE,
    SLD_REMOTE_SCALE,
    SLD_SKIN_OFF_X,
    SLD_SKIN_OFF_Y,
    SLD_ARROW_OPACITY,
    SLD_SHAKE_SCALE,
    SLD_SHADOW_OPACITY,
    SLD_SHADOW_BLUR,
    SLD_CLICK_STRENGTH,
    SLD_COUNT
};

struct SliderSpec {
    const wchar_t* label;
    ParamId paramId;
    bool affectsPreset;
};

constexpr SliderSpec kSliderSpecs[SLD_COUNT] = {
    { L"Pointer size",        ParamId::ArrowSize,            true  },
    { L"Glow width",          ParamId::GlowWidth,            true  },
    { L"Trail width",         ParamId::TrailWidth,           true  },
    { L"Trail duration",      ParamId::TrailDurationMs,      true  },
    { L"Trail opacity",       ParamId::TrailOpacityPct,      true  },
    { L"Path nodes",          ParamId::MaxTrailNodes,        true  },
    { L"Start speed",         ParamId::MorphStartSpeed,      true  },
    { L"Full morph speed",    ParamId::MorphFullSpeed,       true  },
    { L"Morph-in time",       ParamId::MorphInMs,            true  },
    { L"Morph-out time",      ParamId::MorphOutMs,           true  },
    { L"Idle auto-hide",      ParamId::AutoHideDelaySec,     false },
    { L"Remote pointer size", ParamId::RemoteCursorScalePct, false },
    { L"Skin offset X",       ParamId::CustomSkinOffsetX,    true  },
    { L"Skin offset Y",       ParamId::CustomSkinOffsetY,    true  },
    { L"Pointer opacity",     ParamId::ArrowOpacityPct,      true  },
    { L"Shake zoom",          ParamId::ShakeMaxScale,        true  },
    { L"Shadow opacity",      ParamId::ShadowOpacityPct,     true  },
    { L"Shadow softness",     ParamId::ShadowBlurPct,        true  },
    { L"Click ripple strength", ParamId::ClickPulseStrengthPct, true }
};

inline const ParamRange& SliderRange(int sliderId) {
    return kParamRanges[static_cast<int>(kSliderSpecs[sliderId].paramId)];
}
ParamRange EffectiveRange(const AppConfig& cfg, int sliderId) {
    ParamRange range = SliderRange(sliderId);
    if (sliderId == SLD_MORPH_FULL) range.minVal = cfg.morphStartSpeed + 120.0f;
    return range;
}
const wchar_t* CursorShortLabel(int id) {
    switch (static_cast<CursorStyle>(id)) {
    case CursorStyle::Skydive:    return fc::i18n::Tr(L"Skydive");
    case CursorStyle::Classic:    return fc::i18n::Tr(L"Classic");
    case CursorStyle::Osu:        return L"osu!";
    case CursorStyle::Dot:        return fc::i18n::Tr(L"Dot");
    case CursorStyle::PaperPlane: return fc::i18n::Tr(L"Plane");
    case CursorStyle::Lightning:  return fc::i18n::Tr(L"Bolt");
    case CursorStyle::Native:     return fc::i18n::Tr(L"Native");
    case CursorStyle::CustomSkin: return fc::i18n::Tr(L"Skin");
    }
    return L"";
}

const wchar_t* TrailShortLabel(int id) {
    switch (static_cast<TrailStyle>(id)) {
    case TrailStyle::Comet:   return fc::i18n::Tr(L"Comet");
    case TrailStyle::Neon:    return fc::i18n::Tr(L"Neon");
    case TrailStyle::Beads:   return fc::i18n::Tr(L"Beads");
    case TrailStyle::Minimal: return fc::i18n::Tr(L"Line");
    case TrailStyle::Fluid:   return fc::i18n::Tr(L"Fluid");
    }
    return L"";
}

struct Palette {
    Gdiplus::Color railBg;
    Gdiplus::Color railDivider;
    Gdiplus::Color canvasBg;
    Gdiplus::Color cardBg;
    Gdiplus::Color cardBorder;
    Gdiplus::Color tileBg;
    Gdiplus::Color tileHover;
    Gdiplus::Color tileBorder;
    Gdiplus::Color previewBg;
    Gdiplus::Color accent;
    Gdiplus::Color accentSoft;
    Gdiplus::Color accentBorder;
    Gdiplus::Color textPrimary;
    Gdiplus::Color textSecondary;
    Gdiplus::Color textMuted;
    Gdiplus::Color trackBg;
    Gdiplus::Color toggleOffBg;
    Gdiplus::Color toggleOffBorder;
    Gdiplus::Color toggleThumb;
    Gdiplus::Color toggleThumbOff;
    Gdiplus::Color success;
    Gdiplus::Color successSoft;
    Gdiplus::Color popupShadow;
    COLORREF captionColorRef;
    COLORREF borderColorRef;
};

Palette MakePalette(bool dark, COLORREF accentRef) {
    const BYTE ar = GetRValue(accentRef);
    const BYTE ag = GetGValue(accentRef);
    const BYTE ab = GetBValue(accentRef);
    if (dark) {
        return {
            Gdiplus::Color(255, 24, 24, 27),    // railBg (#18181B neutral charcoal)
            Gdiplus::Color(255, 39, 39, 44),    // railDivider (#27272C)
            Gdiplus::Color(255, 19, 19, 22),    // canvasBg (#131316)
            Gdiplus::Color(255, 29, 29, 33),    // cardBg (#1D1D21)
            Gdiplus::Color(255, 44, 44, 51),    // cardBorder (~8% hairline)
            Gdiplus::Color(255, 37, 37, 42),    // tileBg (#25252A)
            Gdiplus::Color(255, 47, 47, 54),    // tileHover (#2F2F36)
            Gdiplus::Color(255, 58, 58, 68),    // tileBorder
            Gdiplus::Color(255, 16, 16, 20),    // previewBg (neutral obsidian)
            Gdiplus::Color(255, ar, ag, ab),    // dynamic Windows system accent
            Gdiplus::Color(30, ar, ag, ab),     // accentSoft
            Gdiplus::Color(220, ar, ag, ab),    // accentBorder
            Gdiplus::Color(255, 243, 243, 245), // textPrimary (#F3F3F5)
            Gdiplus::Color(255, 161, 161, 170), // textSecondary (#A1A1AA)
            Gdiplus::Color(255, 128, 128, 140), // textMuted
            Gdiplus::Color(255, 52, 52, 61),    // trackBg
            Gdiplus::Color(255, 32, 32, 37),    // toggleOffBg (Fluent 2 bordered pill)
            Gdiplus::Color(255, 108, 108, 122), // toggleOffBorder
            Gdiplus::Color(255, 16, 16, 20),    // toggleThumb (dark dot on bright Fluent accent)
            Gdiplus::Color(255, 206, 206, 216), // toggleThumbOff
            Gdiplus::Color(255, 74, 222, 128),  // success
            Gdiplus::Color(30, 34, 197, 94),    // successSoft
            Gdiplus::Color(140, 0, 0, 0),       // floating panel shadow
            RGB(24, 24, 27),
            RGB(44, 44, 51)
        };
    }
    return {
        Gdiplus::Color(255, 240, 242, 247), // railBg (#F0F2F7 soft mist neutral)
        Gdiplus::Color(255, 222, 226, 235), // railDivider
        Gdiplus::Color(255, 246, 247, 251), // canvasBg (#F6F7FB airy alabaster)
        Gdiplus::Color(255, 255, 255, 255), // cardBg (#FFFFFF)
        Gdiplus::Color(255, 220, 224, 234), // cardBorder
        Gdiplus::Color(255, 242, 244, 249), // tileBg
        Gdiplus::Color(255, 232, 236, 244), // tileHover
        Gdiplus::Color(255, 202, 209, 222), // tileBorder
        Gdiplus::Color(255, 205, 214, 228), // previewBg (#CDD6E4 cool frosted mist-slate, crisp contrast for light pointers/trails, zero harsh black!)
        Gdiplus::Color(255, ar, ag, ab),    // dynamic Windows system accent
        Gdiplus::Color(24, ar, ag, ab),     // accentSoft
        Gdiplus::Color(220, ar, ag, ab),    // accentBorder
        Gdiplus::Color(255, 24, 24, 27),    // textPrimary (#18181B)
        Gdiplus::Color(255, 82, 82, 91),    // textSecondary (#52525B)
        Gdiplus::Color(255, 113, 113, 122), // textMuted (#71717A)
        Gdiplus::Color(255, 214, 219, 230), // trackBg
        Gdiplus::Color(255, 244, 245, 249), // toggleOffBg
        Gdiplus::Color(255, 134, 138, 152), // toggleOffBorder
        Gdiplus::Color(255, 255, 255, 255), // toggleThumb
        Gdiplus::Color(255, 86, 90, 104),   // toggleThumbOff
        Gdiplus::Color(255, 21, 128, 61),   // success
        Gdiplus::Color(24, 22, 163, 74),    // successSoft
        Gdiplus::Color(68, 16, 16, 24),     // floating panel shadow
        RGB(240, 242, 247),
        RGB(220, 224, 234)
    };
}

void AddRoundRect(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
    float rr = std::min(r, std::min(w, h) * 0.5f);
    float d = rr * 2.0f;
    if (d <= 0.5f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

void FillRoundRect(Gdiplus::Graphics& g, const Gdiplus::Brush& br, float x, float y, float w, float h, float r) {
    Gdiplus::GraphicsPath p;
    AddRoundRect(p, x, y, w, h, r);
    g.FillPath(&br, &p);
}

void DrawRoundRect(Gdiplus::Graphics& g, const Gdiplus::Pen& pen, float x, float y, float w, float h, float r) {
    Gdiplus::GraphicsPath p;
    AddRoundRect(p, x, y, w, h, r);
    g.DrawPath(&pen, &p);
}

Gdiplus::Color ToGpColor(const ColorRGBA& c, float alphaOverride = -1.0f) {
    float a = (alphaOverride >= 0.0f) ? alphaOverride : c.a;
    return Gdiplus::Color(
        static_cast<BYTE>(std::clamp(std::lround(a * 255.0f), 0L, 255L)),
        static_cast<BYTE>(std::clamp(std::lround(c.r * 255.0f), 0L, 255L)),
        static_cast<BYTE>(std::clamp(std::lround(c.g * 255.0f), 0L, 255L)),
        static_cast<BYTE>(std::clamp(std::lround(c.b * 255.0f), 0L, 255L)));
}

Gdiplus::Color ColorRefToGp(COLORREF c, BYTE alpha = 255) {
    return Gdiplus::Color(alpha, GetRValue(c), GetGValue(c), GetBValue(c));
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    if (len <= 1) return {};
    std::wstring out(static_cast<size_t>(len - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), len);
    return out;
}

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (len <= 1) return {};
    std::string out(static_cast<size_t>(len - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, out.data(), len, nullptr, nullptr);
    return out;
}

// AppConfig::SaveOrUpdateUserPreset() trims ASCII whitespace, names an empty entry
// "Preset N" (N = existing count + 1) and keeps only the first 48 bytes. The preset
// prompts below mirror that rule byte for byte, so the name shown in a confirmation
// box is exactly the stored entry that will be replaced.
std::string PresetNameAsStored(const std::string& rawName, size_t existingCount) {
    size_t begin = 0;
    size_t end = rawName.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(rawName[begin]))) ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(rawName[end - 1]))) --end;
    std::string name = rawName.substr(begin, end - begin);
    if (name.empty()) name = "Preset " + std::to_string(existingCount + 1);
    if (name.size() > 48) name.resize(48);
    return name;
}

// Returns the index of the user preset that SaveOrUpdateUserPreset(storedName) would
// overwrite, or -1 when it would add a new entry.
int FindUserPresetByName(const AppConfig& cfg, const std::string& storedName) {
    for (size_t i = 0; i < cfg.userPresets.size(); ++i) {
        if (cfg.userPresets[i].name == storedName) return static_cast<int>(i);
    }
    return -1;
}

// Same display rule as the "My presets" menu rows: an entry without a name is shown
// as "My preset N".
std::wstring UserPresetDisplayName(const AppConfig& cfg, size_t index) {
    std::wstring name = index < cfg.userPresets.size() ? Utf8ToWide(cfg.userPresets[index].name) : std::wstring{};
    if (name.empty()) name = std::wstring(fc::i18n::Tr(L"My preset")) + L" " + std::to_wstring(index + 1);
    return name;
}

// Confirmation text: a translated question, then the preset name on its own line.
std::wstring PresetConfirmPrompt(const wchar_t* question, const std::wstring& presetName) {
    return std::wstring(fc::i18n::Tr(question)) + L"\n\n" + presetName;
}

void DrawNativeCursorGlyph(Gdiplus::Graphics& g, float cx, float cy, float sz) {
    // Crisp classic Windows system arrow silhouette (white fill + dark charcoal outline)
    const float s = sz * 0.44f;
    const float ox = cx - s * 0.42f;
    const float oy = cy - s * 0.88f;
    Gdiplus::PointF pts[7] = {
        { ox,             oy },
        { ox,             oy + s * 1.56f },
        { ox + s * 0.38f, oy + s * 1.22f },
        { ox + s * 0.68f, oy + s * 1.82f },
        { ox + s * 0.94f, oy + s * 1.69f },
        { ox + s * 0.64f, oy + s * 1.09f },
        { ox + s * 1.12f, oy + s * 1.09f }
    };
    Gdiplus::SolidBrush fillBr(Gdiplus::Color(255, 250, 252, 255));
    Gdiplus::Pen rimPen(Gdiplus::Color(255, 22, 28, 38), std::max(1.4f, sz * 0.048f));
    rimPen.SetLineJoin(Gdiplus::LineJoinMiter);
    g.FillPolygon(&fillBr, pts, 7);
    g.DrawPolygon(&rimPen, pts, 7);
}

void DrawImportSkinGlyph(Gdiplus::Graphics& g, float cx, float cy, float sz, Gdiplus::Color accent, Gdiplus::Color fg) {
    // Crisp folder + plus badge indicating custom .cur/.ani/.png skin import
    const float w = sz * 0.54f;
    const float h = sz * 0.40f;
    const float x = cx - w * 0.5f;
    const float y = cy - h * 0.42f;
    Gdiplus::Pen p(fg, std::max(1.4f, sz * 0.052f));
    p.SetLineJoin(Gdiplus::LineJoinRound);
    Gdiplus::GraphicsPath fp;
    fp.AddLine(x, y + h * 0.16f, x, y - h * 0.12f);
    fp.AddLine(x, y - h * 0.12f, x + w * 0.38f, y - h * 0.12f);
    fp.AddLine(x + w * 0.38f, y - h * 0.12f, x + w * 0.50f, y + h * 0.08f);
    fp.AddLine(x + w * 0.50f, y + h * 0.08f, x + w, y + h * 0.08f);
    fp.AddLine(x + w, y + h * 0.08f, x + w, y + h);
    fp.AddLine(x + w, y + h, x, y + h);
    fp.CloseFigure();
    g.DrawPath(&p, &fp);

    // Subtle '+' accent inside
    Gdiplus::Pen plusP(accent, std::max(1.6f, sz * 0.058f));
    plusP.SetStartCap(Gdiplus::LineCapRound);
    plusP.SetEndCap(Gdiplus::LineCapRound);
    const float pr = sz * 0.11f;
    const float py = cy + sz * 0.04f;
    g.DrawLine(&plusP, cx - pr, py, cx + pr, py);
    g.DrawLine(&plusP, cx, py - pr, cx, py + pr);
}

float GetSliderValue(const AppConfig& cfg, int sliderId) {
    switch (sliderId) {
    case SLD_ARROW_OPACITY: return cfg.arrowOpacity * 100.0f;
    case SLD_ARROW_SIZE:    return cfg.arrowSize;
    case SLD_GLOW_WIDTH:    return cfg.glowWidth * 100.0f;
    case SLD_TRAIL_WIDTH:   return cfg.trailWidth;
    case SLD_TRAIL_DUR:     return cfg.trailDurationMs;
    case SLD_TRAIL_OPACITY: return cfg.trailOpacity * 100.0f;
    case SLD_TRAIL_NODES:   return static_cast<float>(cfg.maxTrailNodes);
    case SLD_MORPH_SPEED:   return cfg.morphStartSpeed;
    case SLD_MORPH_FULL:    return cfg.morphFullSpeed;
    case SLD_MORPH_IN:      return cfg.morphInMs;
    case SLD_MORPH_OUT:     return cfg.morphOutMs;
    case SLD_AUTO_HIDE:     return cfg.autoHideDelaySec;
    case SLD_REMOTE_SCALE:  return cfg.remoteCursorScale * 100.0f;
    case SLD_SKIN_OFF_X:    return cfg.customSkinOffsetX;
    case SLD_SKIN_OFF_Y:    return cfg.customSkinOffsetY;
    case SLD_SHAKE_SCALE:   return cfg.shakeMaxScale;
    case SLD_SHADOW_OPACITY:return cfg.shadowOpacity * 100.0f;
    case SLD_SHADOW_BLUR:   return cfg.shadowBlur * 100.0f;
    case SLD_CLICK_STRENGTH:return cfg.clickPulseStrength * 100.0f;
    default:                return 0.0f;
    }
}

void SetSliderValue(AppConfig& cfg, int sliderId, float val) {
    const ParamRange& r = SliderRange(sliderId);
    val = std::clamp(val, r.minVal, r.maxVal);
    switch (sliderId) {
    case SLD_ARROW_OPACITY: cfg.arrowOpacity = std::round(val) / 100.0f; break;
    case SLD_ARROW_SIZE:    cfg.arrowSize = std::round(val); break;
    case SLD_GLOW_WIDTH:    cfg.glowWidth = std::clamp(std::round(val / 10.0f) * 0.1f, 0.30f, 3.00f); break;
    case SLD_TRAIL_WIDTH:   cfg.trailWidth = std::round(val * 2.0f) * 0.5f; break;
    case SLD_TRAIL_DUR:     cfg.trailDurationMs = std::round(val); break;
    case SLD_TRAIL_OPACITY: cfg.trailOpacity = std::clamp(std::round(val) / 100.0f, 0.05f, 1.0f); break;
    case SLD_TRAIL_NODES:   cfg.maxTrailNodes = std::clamp(static_cast<int>(std::lround(val)), 12, 128); break;
    case SLD_MORPH_SPEED:
        cfg.morphStartSpeed = std::round(val);
        // Only raise morphFullSpeed when required to preserve the >= 120 px/s invariant; never lower it!
        if (cfg.morphFullSpeed < cfg.morphStartSpeed + 120.0f) {
            cfg.morphFullSpeed = cfg.morphStartSpeed + 120.0f;
        }
        break;
    case SLD_MORPH_FULL:
        cfg.morphFullSpeed = std::clamp(std::round(val), cfg.morphStartSpeed + 120.0f, r.maxVal);
        break;
    case SLD_MORPH_IN:      cfg.morphInMs = std::round(val); break;
    case SLD_MORPH_OUT:     cfg.morphOutMs = std::round(val); break;
    case SLD_AUTO_HIDE:     cfg.autoHideDelaySec = std::round(val); break;
    case SLD_REMOTE_SCALE:  cfg.remoteCursorScale = std::clamp(std::round(val) / 100.0f, 0.20f, 2.50f); break;
    case SLD_SKIN_OFF_X:    cfg.customSkinOffsetX = std::clamp(std::round(val), -60.0f, 60.0f); break;
    case SLD_SKIN_OFF_Y:    cfg.customSkinOffsetY = std::clamp(std::round(val), -60.0f, 60.0f); break;
    case SLD_SHAKE_SCALE:   cfg.shakeMaxScale = std::clamp(std::round(val * 10.0f) * 0.1f, 1.5f, 4.5f); break;
    case SLD_SHADOW_OPACITY:cfg.shadowOpacity = std::clamp(std::round(val) / 100.0f, 0.0f, 1.0f); break;
    case SLD_SHADOW_BLUR:   cfg.shadowBlur = std::clamp(std::round(val) / 100.0f, 0.40f, 2.50f); break;
    case SLD_CLICK_STRENGTH:cfg.clickPulseStrength = std::clamp(std::round(val) / 100.0f, 0.30f, 2.50f); break;
    default: break;
    }
}

std::wstring FormatSliderValue(const AppConfig& cfg, int sliderId) {
    wchar_t buf[32]{};
    switch (sliderId) {
    case SLD_ARROW_OPACITY:
        std::swprintf(buf, 32, L"%d%%", static_cast<int>(std::lround(cfg.arrowOpacity * 100.0f)));
        break;
    case SLD_ARROW_SIZE:
        std::swprintf(buf, 32, L"%d px", static_cast<int>(std::lround(cfg.arrowSize)));
        break;
    case SLD_GLOW_WIDTH:
        std::swprintf(buf, 32, L"%d%%", static_cast<int>(std::lround(cfg.glowWidth * 100.0f)));
        break;
    case SLD_TRAIL_WIDTH:
        std::swprintf(buf, 32, L"%.1f px", cfg.trailWidth);
        break;
    case SLD_TRAIL_DUR:
        std::swprintf(buf, 32, L"%d ms", static_cast<int>(std::lround(cfg.trailDurationMs)));
        break;
    case SLD_TRAIL_OPACITY:
        std::swprintf(buf, 32, L"%d%%", static_cast<int>(std::lround(cfg.trailOpacity * 100.0f)));
        break;
    case SLD_TRAIL_NODES:
        std::swprintf(buf, 32, fc::i18n::Tr(L"%d nodes"), cfg.maxTrailNodes);
        break;
    case SLD_MORPH_SPEED:
        std::swprintf(buf, 32, L"%d px/s", static_cast<int>(std::lround(cfg.morphStartSpeed)));
        break;
    case SLD_MORPH_FULL:
        std::swprintf(buf, 32, L"%d px/s", static_cast<int>(std::lround(cfg.morphFullSpeed)));
        break;
    case SLD_MORPH_IN:
        std::swprintf(buf, 32, L"%d ms", static_cast<int>(std::lround(cfg.morphInMs)));
        break;
    case SLD_MORPH_OUT:
        std::swprintf(buf, 32, L"%d ms", static_cast<int>(std::lround(cfg.morphOutMs)));
        break;
    case SLD_AUTO_HIDE:
        if (cfg.autoHideDelaySec < 0.5f) return fc::i18n::Tr(L"Off");
        std::swprintf(buf, 32, fc::i18n::Tr(L"%d sec"), static_cast<int>(std::lround(cfg.autoHideDelaySec)));
        break;
    case SLD_REMOTE_SCALE:
        std::swprintf(buf, 32, L"%d%%", static_cast<int>(std::lround(cfg.remoteCursorScale * 100.0f)));
        break;
    case SLD_SKIN_OFF_X:
        std::swprintf(buf, 32, L"%+d px", static_cast<int>(std::lround(cfg.customSkinOffsetX)));
        break;
    case SLD_SKIN_OFF_Y:
        std::swprintf(buf, 32, L"%+d px", static_cast<int>(std::lround(cfg.customSkinOffsetY)));
        break;
    case SLD_SHAKE_SCALE:
        std::swprintf(buf, 32, L"%.1fx", cfg.shakeMaxScale);
        break;
    case SLD_SHADOW_OPACITY:
        if (cfg.shadowOpacity <= 0.005f) return fc::i18n::Tr(L"Off");
        std::swprintf(buf, 32, L"%d%%", static_cast<int>(std::lround(cfg.shadowOpacity * 100.0f)));
        break;
    case SLD_SHADOW_BLUR:
        std::swprintf(buf, 32, L"%d%%", static_cast<int>(std::lround(cfg.shadowBlur * 100.0f)));
        break;
    case SLD_CLICK_STRENGTH:
        std::swprintf(buf, 32, L"%d%%", static_cast<int>(std::lround(cfg.clickPulseStrength * 100.0f)));
        break;
    default:
        break;
    }
    return buf;
}

std::wstring FormatSliderNumericOnly(const AppConfig& cfg, int sliderId) {
    wchar_t buf[32]{};
    float v = GetSliderValue(cfg, sliderId);
    if (sliderId == SLD_TRAIL_WIDTH || sliderId == SLD_SHAKE_SCALE) {
        std::swprintf(buf, 32, L"%.1f", v);
    } else {
        std::swprintf(buf, 32, L"%d", static_cast<int>(std::lround(v)));
    }
    return buf;
}

enum class DemoPattern {
    AmbientLoop,
    PointerInspect,
    SkinHotspot,
    TrailSweep,
    InvertSplit,
    BreathingRest,
    RainbowRest,
    SpeedGradient,
    SlashWhip,
    SparkArc,
    MorphCycle,
    ClickPulseDemo,
    MotionBlurDash,
    ShakeLocateDemo,
    AutoHideDemo
};

struct DemoSpec {
    AppConfig cfg{};
    DemoPattern pattern = DemoPattern::AmbientLoop;
    std::wstring badge;
    int key = 0;
};

DemoSpec BuildDemoSpec(const AppConfig& baseCfg, const std::vector<SettingsUI::HitItem>& items, int hoverIndex, int activeSliderId, int page) {
    DemoSpec spec{};
    spec.cfg = baseCfg;
    spec.cfg.autoHideDelaySec = 0.0f; // Keep normal demos visible unless previewing idle auto-hide
    spec.pattern = (page == TrailPage && baseCfg.enableTrail) ? DemoPattern::TrailSweep
                 : (page == MotionPage && baseCfg.enableMorph) ? DemoPattern::MorphCycle
                 : DemoPattern::AmbientLoop;
    spec.badge = fc::i18n::Tr(L"Live preview");
    spec.key = 0;

    auto markPreview = [](const wchar_t* name, bool overridden) -> std::wstring {
        if (!overridden) return std::wstring(name);
        return std::wstring(name) + fc::i18n::Tr(L" · Preview only");
    };

    SettingsUI::HitKind kind = SettingsUI::HitKind::None;
    int id = 0;
    if (activeSliderId >= 0) {
        kind = SettingsUI::HitKind::Slider;
        id = activeSliderId;
    } else if (hoverIndex >= 0 && static_cast<size_t>(hoverIndex) < items.size()) {
        kind = items[static_cast<size_t>(hoverIndex)].kind;
        id = items[static_cast<size_t>(hoverIndex)].id;
    } else {
        return spec;
    }

    switch (kind) {
    case SettingsUI::HitKind::CursorTile: {
        const auto targetStyle = static_cast<CursorStyle>(id);
        const bool overridden = (baseCfg.cursorStyle != targetStyle);
        spec.cfg.cursorStyle = targetStyle;
        spec.pattern = (spec.cfg.cursorStyle == CursorStyle::CustomSkin) ? DemoPattern::SkinHotspot : DemoPattern::PointerInspect;
        spec.badge = markPreview(CursorStyleDisplayName(spec.cfg.cursorStyle), overridden);
        spec.key = 100 + id;
        break;
    }

    case SettingsUI::HitKind::ColorModeSeg: {
        spec.key = 150 + id;
        spec.cfg.enableMorph = false;
        spec.cfg.enableTrail = false;
        if (id == 0) {
            const bool overridden = (baseCfg.invertMode != InvertMode::Off || baseCfg.rainbowCursor);
            spec.cfg.invertMode = InvertMode::Off;
            spec.cfg.realInvertCursor = false;
            spec.cfg.rainbowCursor = false;
            spec.pattern = DemoPattern::PointerInspect;
            spec.badge = markPreview(fc::i18n::Tr(L"Fixed color"), overridden);
        } else if (id == 1) {
            const bool overridden = (baseCfg.invertMode != InvertMode::Color);
            spec.cfg.invertMode = InvertMode::Color;
            spec.cfg.realInvertCursor = true;
            spec.cfg.rainbowCursor = false;
            spec.pattern = DemoPattern::InvertSplit;
            spec.badge = markPreview(fc::i18n::Tr(L"Color invert"), overridden);
        } else if (id == 2) {
            const bool overridden = (baseCfg.invertMode != InvertMode::BW);
            spec.cfg.invertMode = InvertMode::BW;
            spec.cfg.realInvertCursor = true;
            spec.cfg.rainbowCursor = false;
            spec.pattern = DemoPattern::InvertSplit;
            spec.badge = markPreview(fc::i18n::Tr(L"B&W invert"), overridden);
        } else {
            const bool overridden = !baseCfg.rainbowCursor;
            spec.cfg.rainbowCursor = true;
            spec.cfg.invertMode = InvertMode::Off;
            spec.cfg.realInvertCursor = false;
            spec.pattern = DemoPattern::RainbowRest;
            spec.badge = markPreview(fc::i18n::Tr(L"Rainbow pointer"), overridden);
        }
        break;
    }

    case SettingsUI::HitKind::TrailTile: {
        const auto targetTrail = static_cast<TrailStyle>(id);
        const bool overridden = (!baseCfg.enableTrail || baseCfg.trailStyle != targetTrail);
        spec.cfg.enableTrail = true;
        spec.cfg.trailStyle = targetTrail;
        spec.pattern = DemoPattern::TrailSweep;
        spec.badge = markPreview(TrailStyleDisplayName(spec.cfg.trailStyle), overridden);
        spec.key = 200 + id;
        break;
    }

    case SettingsUI::HitKind::ColorSwatch:
        spec.key = 300 + id;
        if (id == 3) {
            spec.cfg.enableTrail = true;
            spec.pattern = DemoPattern::TrailSweep;
            spec.badge = fc::i18n::Tr(L"Trail");
        } else if (id == 5) {
            spec.cfg.clickPulse = true;
            spec.pattern = DemoPattern::ClickPulseDemo;
            spec.badge = markPreview(fc::i18n::Tr(L"Click ripple"), !baseCfg.clickPulse);
        } else {
            spec.pattern = DemoPattern::PointerInspect;
            spec.badge = (id == 0) ? fc::i18n::Tr(L"Pointer")
                       : (id == 1) ? fc::i18n::Tr(L"Glow")
                       : (id == 2) ? fc::i18n::Tr(L"Glow 2")
                                   : fc::i18n::Tr(L"Shadow");
        }
        break;

    case SettingsUI::HitKind::MorphTile: {
        const MorphAnimStyle targetAnim = (id == 0) ? MorphAnimStyle::Grow : MorphAnimStyle::Spin;
        const bool overridden = (!baseCfg.enableMorph || baseCfg.morphAnimation != targetAnim);
        spec.cfg.enableMorph = true;
        spec.cfg.morphAnimation = targetAnim;
        spec.pattern = DemoPattern::MorphCycle;
        spec.badge = markPreview((id == 0) ? fc::i18n::Tr(L"Stretch (keep orientation)") : fc::i18n::Tr(L"Arc return"), overridden);
        spec.key = 400 + id;
        break;
    }

    case SettingsUI::HitKind::ToggleSwitch: {
        // Hovering any visual effect immediately previews it (even while OFF, tagged "Preview only")
        // so users can inspect speed colors, slash, sparks, motion blur, shake zoom, etc. before enabling.
        auto ensureVividHighSpeedTrail = [&]() {
            spec.cfg.enableTrail = true;
            spec.cfg.morphStartSpeed = std::min(spec.cfg.morphStartSpeed, 220.0f);
            spec.cfg.morphFullSpeed  = std::min(spec.cfg.morphFullSpeed, 820.0f);
            spec.cfg.trailOpacity    = std::max(spec.cfg.trailOpacity, 0.56f);
            spec.cfg.trailDurationMs = std::max(spec.cfg.trailDurationMs, 160.0f);
            spec.cfg.trailWidth      = std::max(spec.cfg.trailWidth, 12.0f);
        };
        auto show = [&](bool currentlyOn, DemoPattern pattern, const wchar_t* label) {
            spec.key = 500 + id;
            spec.pattern = pattern;
            spec.badge = markPreview(fc::i18n::Tr(label), !currentlyOn);
        };
        switch (id) {
        case TGL_BREATHING:
            spec.cfg.breathingEffect = true;
            show(baseCfg.breathingEffect, DemoPattern::BreathingRest, L"Breathing glow");
            break;
        case TGL_ENABLE_TRAIL:
            spec.cfg.enableTrail = true;
            show(baseCfg.enableTrail, DemoPattern::TrailSweep, L"Enable fluid trail");
            break;
        case TGL_SPEED_COLORS:
            ensureVividHighSpeedTrail();
            spec.cfg.speedColors = true;
            show(baseCfg.enableTrail && baseCfg.speedColors, DemoPattern::SpeedGradient, L"Speed colors");
            break;
        case TGL_SLASH_EFFECT:
            ensureVividHighSpeedTrail();
            spec.cfg.slashEffect = true;
            show(baseCfg.enableTrail && baseCfg.slashEffect, DemoPattern::SlashWhip, L"Speed slash");
            break;
        case TGL_SPARKS:
            ensureVividHighSpeedTrail();
            spec.cfg.sparkParticles = true;
            show(baseCfg.enableTrail && baseCfg.sparkParticles, DemoPattern::SparkArc, L"Spark particles");
            break;
        case TGL_ENABLE_MORPH:
            spec.cfg.enableMorph = true;
            show(baseCfg.enableMorph, DemoPattern::MorphCycle, L"Enable move morph");
            break;
        case TGL_CLICK_PULSE:
            spec.cfg.clickPulse = true;
            show(baseCfg.clickPulse, DemoPattern::ClickPulseDemo, L"Click glow pulse");
            break;
        case TGL_PHYSICS_BLUR:
            ensureVividHighSpeedTrail();
            spec.cfg.physicsMotionBlur = true;
            show((baseCfg.enableTrail || baseCfg.enableMorph) && baseCfg.physicsMotionBlur, DemoPattern::MotionBlurDash, L"Motion blur");
            break;
        case TGL_SHAKE_LOCATE:
            spec.cfg.shakeToLocate = true;
            show(baseCfg.shakeToLocate, DemoPattern::ShakeLocateDemo, L"Shake to locate");
            break;
        }
        break;
    }

    case SettingsUI::HitKind::Slider:
        spec.key = 600 + id;
        spec.badge = fc::i18n::Tr(kSliderSpecs[id].label);
        switch (id) {
        case SLD_ARROW_OPACITY:
        case SLD_ARROW_SIZE:
        case SLD_GLOW_WIDTH:
        case SLD_SHADOW_OPACITY:
        case SLD_SHADOW_BLUR:
            spec.pattern = DemoPattern::PointerInspect;
            break;
        case SLD_SKIN_OFF_X:
        case SLD_SKIN_OFF_Y:
            spec.pattern = DemoPattern::SkinHotspot;
            break;
        case SLD_TRAIL_WIDTH:
        case SLD_TRAIL_DUR:
        case SLD_TRAIL_OPACITY:
        case SLD_TRAIL_NODES:
            spec.cfg.enableTrail = true;
            spec.pattern = DemoPattern::TrailSweep;
            break;
        case SLD_MORPH_SPEED:
        case SLD_MORPH_FULL:
        case SLD_MORPH_IN:
        case SLD_MORPH_OUT:
            spec.pattern = baseCfg.enableMorph ? DemoPattern::MorphCycle : DemoPattern::TrailSweep;
            break;
        case SLD_SHAKE_SCALE:
            spec.cfg.shakeToLocate = true;
            spec.pattern = DemoPattern::ShakeLocateDemo;
            spec.badge = markPreview(fc::i18n::Tr(L"Shake zoom"), !baseCfg.shakeToLocate);
            break;
        case SLD_CLICK_STRENGTH:
            spec.cfg.clickPulse = true;
            spec.pattern = DemoPattern::ClickPulseDemo;
            spec.badge = markPreview(fc::i18n::Tr(L"Click ripple strength"), !baseCfg.clickPulse);
            break;
        case SLD_AUTO_HIDE:
            spec.cfg.autoHideDelaySec = 0.80f;
            spec.pattern = DemoPattern::AutoHideDemo;
            spec.badge = std::wstring(fc::i18n::Tr(L"Idle auto-hide")) + fc::i18n::Tr(L" · Fast preview");
            break;
        default:
            spec.key = 0;
            break;
        }
        break;

    default:
        break;
    }
    return spec;
}

void EvaluateDemoPose(DemoPattern pattern, double elapsed, float w, float h, float dpiScale,
                      float& outX, float& outY, bool& outLeftDown) {
    const float cx = w * 0.50f;
    const float cy = h * 0.54f;
    const float ampX = w * 0.40f;
    const float ampY = h * 0.28f;
    outLeftDown = false;

    auto easeInOut = [](float u) {
        u = std::clamp(u, 0.0f, 1.0f);
        return u * u * (3.0f - 2.0f * u);
    };

    switch (pattern) {
    case DemoPattern::PointerInspect: {
        outX = cx + std::sin(static_cast<float>(elapsed) * 1.4f) * (14.0f * dpiScale);
        outY = cy + std::sin(static_cast<float>(elapsed) * 2.8f) * (5.0f * dpiScale);
        break;
    }
    case DemoPattern::SkinHotspot:
    case DemoPattern::BreathingRest: {
        outX = cx;
        outY = cy;
        break;
    }
    case DemoPattern::RainbowRest: {
        outX = cx + std::sin(static_cast<float>(elapsed) * 1.15f) * (18.0f * dpiScale);
        outY = cy + std::sin(static_cast<float>(elapsed) * 2.30f) * (6.0f * dpiScale);
        break;
    }
    case DemoPattern::ClickPulseDemo: {
        const float phase = static_cast<float>(std::fmod(elapsed, 0.88));
        outX = cx + std::sin(static_cast<float>(elapsed) * 0.9f) * (6.0f * dpiScale);
        outY = cy;
        outLeftDown = (phase >= 0.22f && phase < 0.31f);
        break;
    }
    case DemoPattern::InvertSplit: {
        const float s = std::sin(static_cast<float>(elapsed) * 1.55f);
        outX = cx + s * (w * 0.32f);
        outY = cy + std::sin(static_cast<float>(elapsed) * 0.85f) * (h * 0.14f);
        break;
    }
    case DemoPattern::TrailSweep: {
        // High-speed continuous figure-8 (~1800 DIP/s peak) so cursor fully melts into the trail ribbon
        const float a = static_cast<float>(elapsed) * 6.2f;
        outX = cx + std::sin(a) * ampX;
        outY = cy + std::sin(a * 2.0f) * ampY;
        break;
    }
    case DemoPattern::SpeedGradient: {
        // Alternates slow cruise (~400 DIP/s) and blistering whip (~3000 DIP/s) in a closed C1-continuous loop
        const float period = 2.00f;
        const float ph = static_cast<float>(std::fmod(elapsed, period));
        if (ph < 0.95f) {
            const float u = easeInOut(ph / 0.95f);
            outX = w * 0.12f + (w * 0.76f) * u;
            outY = cy + std::sin(u * 3.14159265f) * (ampY * 0.65f);
        } else if (ph < 1.25f) {
            const float u = easeInOut((ph - 0.95f) / 0.30f);
            outX = w * 0.88f - (w * 0.76f) * u;
            outY = cy - std::sin(u * 3.14159265f) * (ampY * 1.15f);
        } else if (ph < 1.55f) {
            const float u = easeInOut((ph - 1.25f) / 0.30f);
            outX = w * 0.12f + (w * 0.76f) * u;
            outY = cy + std::sin(u * 3.14159265f) * (ampY * 1.15f);
        } else {
            const float u = easeInOut((ph - 1.55f) / 0.45f);
            outX = w * 0.88f - (w * 0.76f) * u;
            outY = cy - std::sin(u * 3.14159265f) * (ampY * 0.45f);
        }
        break;
    }
    case DemoPattern::SlashWhip:
    case DemoPattern::MotionBlurDash: {
        // Blistering diagonal whips (~3400 DIP/s peak) so space-slash blade flare & shutter streaks shine vividly
        const float period = 1.10f;
        const float ph = static_cast<float>(std::fmod(elapsed, period));
        const float xL = w * 0.06f;
        const float xR = w * 0.94f;
        const float yT = h * 0.26f;
        const float yB = h * 0.78f;
        if (ph < 0.19f) {
            const float u = easeInOut(ph / 0.19f);
            outX = xL + (xR - xL) * u;
            outY = yB + (yT - yB) * u - std::sin(u * 3.14159265f) * (10.0f * dpiScale);
        } else if (ph < 0.55f) {
            outX = xR;
            outY = yT;
        } else if (ph < 0.74f) {
            const float u = easeInOut((ph - 0.55f) / 0.19f);
            outX = xR + (xL - xR) * u;
            outY = yT + (yB - yT) * u + std::sin(u * 3.14159265f) * (10.0f * dpiScale);
        } else {
            outX = xL;
            outY = yB;
        }
        break;
    }
    case DemoPattern::SparkArc: {
        // Continuous high-velocity Lissajous loop (~3100 DIP/s, well above 1.9*morphFullSpeed) so sparks shower brightly!
        const float a = static_cast<float>(elapsed) * 9.4f;
        outX = cx + std::sin(a) * (w * 0.44f);
        outY = cy + std::sin(a * 2.0f) * (h * 0.28f);
        break;
    }
    case DemoPattern::MorphCycle: {
        // High-speed swipe (~2100 DIP/s -> morph = 1.00 full melt into trail) -> clean pause & reform
        const float period = 2.10f;
        const float ph = static_cast<float>(std::fmod(elapsed, period));
        const float xL = w * 0.12f;
        const float xR = w * 0.88f;
        if (ph < 0.30f) {
            const float u = easeInOut(ph / 0.30f);
            outX = xL + (xR - xL) * u;
            outY = cy + std::sin(u * 3.14159265f) * (-ampY * 1.15f);
        } else if (ph < 1.05f) {
            outX = xR;
            outY = cy;
        } else if (ph < 1.35f) {
            const float u = easeInOut((ph - 1.05f) / 0.30f);
            outX = xR + (xL - xR) * u;
            outY = cy + std::sin(u * 3.14159265f) * (ampY * 1.15f);
        } else {
            outX = xL;
            outY = cy;
        }
        break;
    }
    case DemoPattern::ShakeLocateDemo: {
        // Genuine >=5 reversals with smooth sine bell envelope (exact 0 position & 0 velocity at start/end!)
        // so MotionEngine triggers full ~2.5x shake enlargement with zero snap!
        const float period = 2.40f;
        const float ph = static_cast<float>(std::fmod(elapsed, period));
        const float shakeCy = h * 0.34f;
        if (ph >= 0.14f && ph < 0.94f) {
            const float u = (ph - 0.14f) / 0.80f;
            const float env = std::sin(u * 3.14159265f);
            const float ampShake = std::min(w * 0.36f, 88.0f * dpiScale) * std::min(1.0f, env * 1.35f);
            outX = cx + std::sin(u * 6.2831853f * 4.0f) * ampShake;
            outY = shakeCy + std::sin(u * 6.2831853f * 2.0f) * (5.0f * dpiScale) * env;
        } else {
            outX = cx;
            outY = shakeCy;
        }
        break;
    }
    case DemoPattern::AutoHideDemo: {
        const float period = 2.90f;
        const float ph = static_cast<float>(std::fmod(elapsed, period));
        if (ph < 0.45f) {
            const float u = easeInOut(ph / 0.45f);
            outX = cx - (w * 0.16f) * (1.0f - u);
            outY = cy;
        } else if (ph < 2.35f) {
            outX = cx;
            outY = cy;
        } else {
            const float u = easeInOut((ph - 2.35f) / 0.55f);
            outX = cx - (w * 0.16f) * u;
            outY = cy;
        }
        break;
    }
    case DemoPattern::AmbientLoop:
    default: {
        // Showcase BOTH full-speed melt into fluid trail (~2100 DIP/s -> morph = 1.0) AND crisp resting pointer!
        const float period = 3.00f;
        const float ph = static_cast<float>(std::fmod(elapsed, period));
        const float xL = w * 0.12f;
        const float xR = w * 0.88f;
        if (ph < 0.32f) {
            // Fast upper curved whip left -> right (full melt into trail!)
            const float u = easeInOut(ph / 0.32f);
            outX = xL + (xR - xL) * u;
            outY = cy - std::sin(u * 3.14159265f) * (ampY * 1.12f);
        } else if (ph < 1.15f) {
            // Smooth stop & full bloom back to crisp pointer on the right (shows invert on light side!)
            outX = xR;
            outY = cy;
        } else if (ph < 1.47f) {
            // Fast lower curved whip right -> left (full melt into trail!)
            const float u = easeInOut((ph - 1.15f) / 0.32f);
            outX = xR + (xL - xR) * u;
            outY = cy + std::sin(u * 3.14159265f) * (ampY * 1.12f);
        } else if (ph < 2.30f) {
            // Smooth stop & full bloom back on the left (shows invert on dark side!)
            outX = xL;
            outY = cy;
        } else {
            // Gentle slow glide toward left-start (shows low-speed crisp pointer without trail)
            const float u = easeInOut((ph - 2.30f) / 0.70f);
            outX = xL + std::sin(u * 3.14159265f) * (36.0f * dpiScale);
            outY = cy;
        }
        break;
    }
    }
}

void DrawPillToggle(Gdiplus::Graphics& g, float x, float y, float w, float h, bool on, bool hover, const Palette& pal) {
    // Authentic Windows 11 Fluent 2 pill toggle (bordered quiet track when OFF, system-accent fill when ON)
    Gdiplus::Color trackC = on ? pal.accent : (hover ? pal.tileHover : pal.toggleOffBg);
    Gdiplus::SolidBrush trackBr(trackC);
    FillRoundRect(g, trackBr, x, y, w, h, h * 0.5f);
    if (!on) {
        Gdiplus::Pen bd(hover ? pal.textSecondary : pal.toggleOffBorder, 1.0f);
        DrawRoundRect(g, bd, x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, h * 0.5f);
    }

    const float pad = on ? (h * 0.17f) : (h * 0.22f);
    const float knobD = h - pad * 2.0f;
    const float kx = on ? (x + w - pad - knobD) : (x + pad);
    const float ky = y + pad;
    Gdiplus::SolidBrush knobBr(on ? pal.toggleThumb : pal.toggleThumbOff);
    g.FillEllipse(&knobBr, kx, ky, knobD, knobD);
}

void DrawNavIcon(Gdiplus::Graphics& g, int tabIdx, float cx, float cy, float sz, Gdiplus::Color c) {
    Gdiplus::Pen pen(c, std::max(1.4f, sz * 0.11f));
    pen.SetLineCap(Gdiplus::LineCapRound, Gdiplus::LineCapRound, Gdiplus::DashCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    Gdiplus::SolidBrush br(c);

    if (tabIdx == PointerPage) {
        Gdiplus::PointF pts[] = {
            {cx - sz * .34f, cy - sz * .45f}, {cx + sz * .38f, cy + sz * .09f},
            {cx - sz * .02f, cy + sz * .11f}, {cx - sz * .24f, cy + sz * .44f}
        };
        g.DrawPolygon(&pen, pts, 4);
    } else if (tabIdx == TrailPage) {
        g.DrawBezier(&pen, cx - sz * .46f, cy + sz * .28f, cx, cy + sz * .45f,
                     cx - sz * .08f, cy - sz * .26f, cx + sz * .28f, cy - sz * .26f);
        g.FillEllipse(&br, cx + sz * .12f, cy - sz * .43f, sz * .35f, sz * .35f);
    } else if (tabIdx == MotionPage) {
        for (float dx : { -.38f, 0.0f }) {
            g.DrawLine(&pen, cx + sz * dx, cy - sz * .31f, cx + sz * (dx + .32f), cy);
            g.DrawLine(&pen, cx + sz * dx, cy + sz * .31f, cx + sz * (dx + .32f), cy);
        }
    } else if (tabIdx == SystemPage) {
        // Three horizontal sliders icon
        float x0 = cx - sz * 0.42f;
        float x1 = cx + sz * 0.42f;
        float ys[3] = { cy - sz * 0.30f, cy, cy + sz * 0.30f };
        float ks[3] = { cx - sz * 0.14f, cx + sz * 0.18f, cx - sz * 0.04f };
        float kr = sz * 0.11f;
        for (int i = 0; i < 3; ++i) {
            g.DrawLine(&pen, x0, ys[i], x1, ys[i]);
            g.FillEllipse(&br, ks[i] - kr, ys[i] - kr, kr * 2.0f, kr * 2.0f);
        }
    } else {
        // Chip / engine icon
        float hs = sz * 0.30f;
        DrawRoundRect(g, pen, cx - hs, cy - hs, hs * 2.0f, hs * 2.0f, sz * 0.09f);
        float p0 = hs;
        float p1 = sz * 0.46f;
        float off = sz * 0.14f;
        g.DrawLine(&pen, cx - off, cy - p0, cx - off, cy - p1);
        g.DrawLine(&pen, cx + off, cy - p0, cx + off, cy - p1);
        g.DrawLine(&pen, cx - off, cy + p0, cx - off, cy + p1);
        g.DrawLine(&pen, cx + off, cy + p0, cx + off, cy + p1);
        g.DrawLine(&pen, cx - p0, cy - off, cx - p1, cy - off);
        g.DrawLine(&pen, cx - p0, cy + off, cx - p1, cy + off);
        g.DrawLine(&pen, cx + p0, cy - off, cx + p1, cy - off);
        g.DrawLine(&pen, cx + p0, cy + off, cx + p1, cy + off);
    }
}

void DrawMorphIcon(Gdiplus::Graphics& g, MorphAnimStyle style, const ThemeColors& tc, float cx, float cy, float sz) {
    Gdiplus::Color core = ToGpColor(tc.trailCore, 0.92f);
    Gdiplus::Color edge = ToGpColor(tc.trailEdge, 0.72f);
    Gdiplus::Color fill = ToGpColor(tc.arrowFill, 0.96f);
    Gdiplus::Color rim  = ToGpColor(tc.arrowRim, 0.90f);

    if (style == MorphAnimStyle::Grow) {
        // Directional dotted growth axis + upright crisp mini arrow
        Gdiplus::Pen dashP(edge, std::max(1.3f, sz * 0.07f));
        dashP.SetDashStyle(Gdiplus::DashStyleDot);
        g.DrawLine(&dashP, cx - sz * 0.45f, cy + sz * 0.34f, cx + sz * 0.02f, cy - sz * 0.14f);
        Gdiplus::SolidBrush orbBr(core);
        float r0 = sz * 0.12f;
        g.FillEllipse(&orbBr, cx - sz * 0.45f - r0, cy + sz * 0.34f - r0, r0 * 2.0f, r0 * 2.0f);

        Gdiplus::PointF pts[4] = {
            { cx - sz * 0.04f, cy - sz * 0.38f },
            { cx + sz * 0.42f, cy - sz * 0.02f },
            { cx + sz * 0.16f, cy + sz * 0.06f },
            { cx + sz * 0.06f, cy + sz * 0.32f }
        };
        Gdiplus::SolidBrush fBr(fill);
        Gdiplus::Pen rP(rim, std::max(1.1f, sz * 0.055f));
        rP.SetLineJoin(Gdiplus::LineJoinRound);
        g.FillPolygon(&fBr, pts, 4);
        g.DrawPolygon(&rP, pts, 4);
    } else {
        // Curved spin recovery arc + mini dart
        float ar = sz * 0.38f;
        Gdiplus::Pen arcP(core, std::max(1.6f, sz * 0.08f));
        arcP.SetStartCap(Gdiplus::LineCapRound);
        arcP.SetEndCap(Gdiplus::LineCapRound);
        g.DrawArc(&arcP, cx - ar, cy - ar, ar * 2.0f, ar * 2.0f, 150.0f, 235.0f);

        Gdiplus::PointF pts[3] = {
            { cx + sz * 0.02f, cy - sz * 0.24f },
            { cx + sz * 0.34f, cy + sz * 0.16f },
            { cx - sz * 0.06f, cy + sz * 0.16f }
        };
        Gdiplus::SolidBrush fBr(fill);
        Gdiplus::Pen rP(rim, std::max(1.1f, sz * 0.055f));
        rP.SetLineJoin(Gdiplus::LineJoinRound);
        g.FillPolygon(&fBr, pts, 3);
        g.DrawPolygon(&rP, pts, 3);
    }
}

std::unique_ptr<Gdiplus::Bitmap> RenderSdfBitmap(
    SdfRasterizer& rast,
    int pxW,
    int pxH,
    const MotionSnapshot& snap,
    const AppConfig& cfg,
    bool showArrow) {

    auto bmp = std::make_unique<Gdiplus::Bitmap>(pxW, pxH, PixelFormat32bppPARGB);
    if (!bmp || bmp->GetLastStatus() != Gdiplus::Ok) return nullptr;

    Gdiplus::Rect rc(0, 0, pxW, pxH);
    Gdiplus::BitmapData bd{};
    if (bmp->LockBits(&rc, Gdiplus::ImageLockModeWrite, PixelFormat32bppPARGB, &bd) != Gdiplus::Ok) {
        return nullptr;
    }

    RasterTarget rt{};
    rt.bgra = static_cast<uint8_t*>(bd.Scan0);
    rt.width = pxW;
    rt.height = pxH;
    rt.strideBytes = bd.Stride;
    rt.originX = 0.0f;
    rt.originY = 0.0f;
    rt.clearBeforeDraw = true;

    rast.RenderToBuffer(rt, snap, cfg, showArrow, nullptr);
    bmp->UnlockBits(&bd);
    return bmp;
}

} // namespace

SettingsUI::SettingsUI() {
    Gdiplus::GdiplusStartupInput gsi;
    Gdiplus::GdiplusStartup(&gdiplusToken_, &gsi, nullptr);
    for (int i = 0; i < 16; ++i) {
        customColorSlots_[i] = RGB(220, 228, 240);
    }
}

SettingsUI::~SettingsUI() {
    Close();
    if (inlineEditFont_) {
        DeleteObject(inlineEditFont_);
        inlineEditFont_ = nullptr;
    }
    if (cachedBigIcon_) {
        DestroyIcon(cachedBigIcon_);
        cachedBigIcon_ = nullptr;
    }
    if (cachedSmIcon_) {
        DestroyIcon(cachedSmIcon_);
        cachedSmIcon_ = nullptr;
    }
    for (auto& b : cursorPreviews_) b.reset();
    customSkinPreview_.reset();
    for (auto& b : trailPreviews_) b.reset();
    livePreviewBmp_.reset();
    previewOverlayBuf_.clear();
    previewOverlayBuf_.shrink_to_fit();
    if (gdiplusToken_) {
        Gdiplus::GdiplusShutdown(gdiplusToken_);
        gdiplusToken_ = 0;
    }
}

int SettingsUI::S(int dip) const {
    return MulDiv(dip, static_cast<int>(dpi_), 96);
}

float SettingsUI::Sf(float dip) const {
    return dip * (static_cast<float>(dpi_) / 96.0f);
}

void SettingsUI::SyncDialogLabels() const {
    SetFluentDialogButtonLabels(
        fc::i18n::Tr(L"OK"),
        fc::i18n::Tr(L"Yes"),
        fc::i18n::Tr(L"No"),
        fc::i18n::Tr(L"Cancel"));
}

void SettingsUI::RefreshSystemTheme() {
    SetFluentThemeMode(static_cast<int>(currentCfg_.uiTheme));
    darkMode_ = ResolveFluentDarkMode();
    systemAccent_ = QueryWindowsSystemAccent(darkMode_);
}

void SettingsUI::ApplyWindowTheme() {
    if (!hwnd_) return;
    BOOL useDark = darkMode_ ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd_, 20, &useDark, sizeof(useDark)); // DWMWA_USE_IMMERSIVE_DARK_MODE
    DWORD cornerPref = 2; // DWMWCP_ROUND
    DwmSetWindowAttribute(hwnd_, 33, &cornerPref, sizeof(cornerPref));
    const Palette pal = MakePalette(darkMode_, systemAccent_);
    COLORREF cap = pal.captionColorRef;
    DwmSetWindowAttribute(hwnd_, 35, &cap, sizeof(cap)); // DWMWA_CAPTION_COLOR (Win11+)
    COLORREF brd = pal.borderColorRef;
    DwmSetWindowAttribute(hwnd_, 34, &brd, sizeof(brd)); // DWMWA_BORDER_COLOR (Win11+)
}

void SettingsUI::ShowOrFocus(
    HINSTANCE hInstance,
    HICON windowIcon,
    bool enabled,
    const AppConfig& cfg,
    bool autoStart,
    bool uiAccessActive,
    const SettingsCallbacks& callbacks) {

    callbacks_ = callbacks;
    currentEnabled_ = enabled;
    AdoptConfig(cfg);
    diskSavedCfg_ = cfg;
    hasUnsavedChanges_ = false;
    currentAutoStart_ = autoStart;
    currentUIAccess_ = uiAccessActive;
    SyncDialogLabels();

    if (IsOpen()) {
        RefreshSystemTheme();
        ApplyWindowTheme();
        EnsurePreviewBitmaps();
        RebuildLayout();
        ShowWindow(hwnd_, SW_RESTORE);
        SetForegroundWindow(hwnd_);
        RequestRepaint();
        return;
    }

    hInstance_ = hInstance;
    RefreshSystemTheme();

    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_WIN95_CLASSES };
    InitCommonControlsEx(&icc);

    // Load icons and register the window class ONCE per process lifetime (zero USER object leak on reopen!)
    if (!cachedBigIcon_) {
        cachedBigIcon_ = static_cast<HICON>(LoadImageW(
            hInstance_, MAKEINTRESOURCEW(101), IMAGE_ICON,
            GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
    }
    if (!cachedSmIcon_) {
        cachedSmIcon_ = static_cast<HICON>(LoadImageW(
            hInstance_, MAKEINTRESOURCEW(101), IMAGE_ICON,
            GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));
    }
    if (!wndClassRegistered_) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = StaticWndProc;
        wc.hInstance = hInstance_;
        wc.hIcon = cachedBigIcon_ ? cachedBigIcon_ : (windowIcon ? windowIcon : LoadIconW(nullptr, IDI_APPLICATION));
        wc.hIconSm = cachedSmIcon_ ? cachedSmIcon_ : wc.hIcon;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = nullptr;
        wc.lpszClassName = kSettingsClassName;
        if (RegisterClassExW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
            wndClassRegistered_ = true;
        }
    }

    POINT pt{};
    GetCursorPos(&pt);
    HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(hMon, &mi);

    dpi_ = 96;
    if (HMODULE hUser32 = GetModuleHandleW(L"user32.dll")) {
        using GetDpiForSystemFn = UINT(WINAPI*)();
        if (auto fn = reinterpret_cast<GetDpiForSystemFn>(GetProcAddress(hUser32, "GetDpiForSystem"))) {
            UINT d = fn();
            if (d >= 96) dpi_ = d;
        }
    }

    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    const DWORD exStyle = WS_EX_APPWINDOW;

    clientHDip_ = ClientHeightForWorkArea(mi.rcWork, dpi_, style, exStyle);
    contentScrollY_ = 0;
    minimized_ = false;

    RECT wr{ 0, 0, S(kClientWDip), S(clientHDip_) };
    AdjustWindowRectExForDpi(&wr, style, FALSE, exStyle, dpi_);
    int winW = wr.right - wr.left;
    int winH = wr.bottom - wr.top;
    int posX = std::max(mi.rcWork.left + 8, mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - winW) / 2);
    int posY = std::max(mi.rcWork.top + 8,  mi.rcWork.top  + ((mi.rcWork.bottom - mi.rcWork.top) - winH) / 2);

    std::wstring title = std::wstring(L"FluidCursor v") + kAppVersionW + fc::i18n::Tr(L" Settings");
    hwnd_ = CreateWindowExW(
        exStyle,
        kSettingsClassName,
        title.c_str(),
        style,
        posX, posY, winW, winH,
        nullptr, nullptr, hInstance_, this);
    if (!hwnd_) return;

    UINT actualDpi = GetDpiForWindow(hwnd_);
    if (actualDpi >= 96 && actualDpi != dpi_) {
        dpi_ = actualDpi;
        clientHDip_ = ClientHeightForWorkArea(mi.rcWork, dpi_, style, exStyle);
        RECT r2{ 0, 0, S(kClientWDip), S(clientHDip_) };
        AdjustWindowRectExForDpi(&r2, style, FALSE, exStyle, dpi_);
        int w2 = r2.right - r2.left;
        int h2 = r2.bottom - r2.top;
        int x2 = std::max(mi.rcWork.left + 8, mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - w2) / 2);
        int y2 = std::max(mi.rcWork.top + 8,  mi.rcWork.top  + ((mi.rcWork.bottom - mi.rcWork.top) - h2) / 2);
        SetWindowPos(hwnd_, nullptr, x2, y2, w2, h2, SWP_NOZORDER | SWP_NOACTIVATE);
    }

    ApplyWindowTheme();
    EnsurePreviewBitmaps();
    RebuildLayout();
    SyncPreviewTimer();

    ShowWindow(hwnd_, SW_SHOW);
    UpdateWindow(hwnd_);
    SetForegroundWindow(hwnd_);
}

void SettingsUI::SyncFromState(bool enabled, const AppConfig& cfg, bool autoStart, bool uiAccessActive) {
    currentEnabled_ = enabled;
    const UiThemeMode prevTheme = currentCfg_.uiTheme;
    const bool cfgChanged = (cfg != currentCfg_);
    AdoptConfig(cfg);
    if (cfgChanged) {
        diskSavedCfg_ = cfg;
        hasUnsavedChanges_ = false;
    }
    currentAutoStart_ = autoStart;
    currentUIAccess_ = uiAccessActive;
    SyncDialogLabels();
    if (!IsOpen()) return;
    if (prevTheme != currentCfg_.uiTheme) {
        RefreshSystemTheme();
        ApplyWindowTheme();
        previewCacheKey_.clear();
    }
    const std::wstring title = std::wstring(L"FluidCursor v") + kAppVersionW + fc::i18n::Tr(L" Settings");
    SetWindowTextW(hwnd_, title.c_str());
    EnsurePreviewBitmaps();
    RebuildLayout();
    RequestRepaint();
}

void SettingsUI::SetHotkeyConflicts(bool toggleConflict, bool settingsConflict) {
    if (hotkeyConflict_[0] == toggleConflict && hotkeyConflict_[1] == settingsConflict) return;
    hotkeyConflict_[0] = toggleConflict;
    hotkeyConflict_[1] = settingsConflict;
    if (IsOpen()) {
        RebuildLayout();
        RequestRepaint();
    }
}

void SettingsUI::SetConfigSaveState(bool saveFailed, bool autoSavePaused) {
    if (configSaveFailed_ == saveFailed && configAutoSavePaused_ == autoSavePaused) return;
    configSaveFailed_ = saveFailed;
    configAutoSavePaused_ = autoSavePaused;
    if (IsOpen()) {
        RebuildLayout();
        RequestRepaint();
    }
}

void SettingsUI::SetHardwareStatus(HwPointerStatus status) {
    if (hwStatus_ == status) return;
    hwStatus_ = status;
    if (IsOpen() && activeTab_ == RenderingPage) {
        RequestRepaint();
    }
}

void SettingsUI::Close() {
    CommitSliderInlineEdit(false);
    if (hwnd_ && IsWindow(hwnd_)) {
        if (previewTimerRunning_) {
            KillTimer(hwnd_, kPreviewTimerId);
            previewTimerRunning_ = false;
        }
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
}

void SettingsUI::RequestRepaint() {
    if (hwnd_ && IsWindow(hwnd_)) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

RECT SettingsUI::LivePreviewStageRect() const {
    if (activeTab_ <= MotionPage) {
        const bool warning = configSaveFailed_ || configAutoSavePaused_;
        const int y = warning ? 92 : 56;
        return { S(190), S(y), S(722), S(y + (warning ? 72 : clientHDip_ < 540 ? 84 : 108)) };
    }
    return { 0, 0, 0, 0 };
}

void SettingsUI::RequestPreviewRepaint() {
    if (!hwnd_ || !IsWindow(hwnd_) || minimized_) return;
    if (languagePopupOpen_) return;
    const RECT pr = LivePreviewStageRect();
    if (pr.right > pr.left && pr.bottom > pr.top && pr.bottom > 0 && pr.top < S(clientHDip_)) {
        InvalidateRect(hwnd_, &pr, FALSE);
    }
}

void SettingsUI::SyncPreviewTimer() {
    if (!hwnd_ || !IsWindow(hwnd_)) return;
    const bool wantTimer = !minimized_ && (activeTab_ <= MotionPage);
    if (wantTimer && !previewTimerRunning_) {
        SetTimer(hwnd_, kPreviewTimerId, kPreviewTimerMs, nullptr);
        previewTimerRunning_ = true;
        LARGE_INTEGER freq{}, now{};
        QueryPerformanceFrequency(&freq);
        QueryPerformanceCounter(&now);
        previewLastTickSec_ = (freq.QuadPart > 0) ? (static_cast<double>(now.QuadPart) / static_cast<double>(freq.QuadPart)) : 0.0;
    } else if (!wantTimer && previewTimerRunning_) {
        KillTimer(hwnd_, kPreviewTimerId);
        previewTimerRunning_ = false;
    }
}

int SettingsUI::EffectivePreviewHover(ULONGLONG nowMs) const {
    const int direct = (previewHoverIndex_ >= 0) ? previewHoverIndex_ : hoverIndex_;
    if (direct >= 0 && static_cast<size_t>(direct) < hitItems_.size()) {
        return direct;
    }
    if (previewHoldHoverIndex_ >= 0 &&
        static_cast<size_t>(previewHoldHoverIndex_) < hitItems_.size() &&
        nowMs <= previewHoldUntilMs_) {
        return previewHoldHoverIndex_;
    }
    return -1;
}

void SettingsUI::StepLivePreview(double dtSec) {
    const RECT sr = LivePreviewStageRect();
    const int sw = sr.right - sr.left;
    const int sh = sr.bottom - sr.top;
    if (sw <= 8 || sh <= 8) return;

    const ULONGLONG nowMs = GetTickCount64();
    const float dpiScale = static_cast<float>(dpi_) / 96.0f;
    const int demoHover = EffectivePreviewHover(nowMs);
    const DemoSpec spec = BuildDemoSpec(currentCfg_, hitItems_, demoHover, activeSliderId_, activeTab_);

    const auto findClosestPhase = [&](DemoPattern pat, float curX, float curY) -> double {
        double period = 0.0;
        switch (pat) {
        case DemoPattern::AmbientLoop:    period = 3.00; break;
        case DemoPattern::TrailSweep:     period = 6.283185307 / 6.2; break;
        case DemoPattern::SparkArc:       period = 6.283185307 / 9.4; break;
        case DemoPattern::InvertSplit:    period = 6.283185307 / 1.55; break;
        case DemoPattern::PointerInspect: period = 6.283185307 / 1.4; break;
        case DemoPattern::RainbowRest:    period = 6.283185307 / 1.15; break;
        default:                          return 0.0; // event-driven demos start from phase 0
        }
        double bestT = 0.0;
        float bestD2 = 1e30f;
        constexpr int kSamples = 24;
        for (int i = 0; i < kSamples; ++i) {
            const double t = period * (static_cast<double>(i) / static_cast<double>(kSamples));
            float tx = 0.0f, ty = 0.0f;
            bool td = false;
            EvaluateDemoPose(pat, t, static_cast<float>(sw), static_cast<float>(sh), dpiScale, tx, ty, td);
            const float dx = tx - curX;
            const float dy = ty - curY;
            const float d2 = dx * dx + dy * dy;
            if (d2 < bestD2) {
                bestD2 = d2;
                bestT = t;
            }
        }
        return bestT;
    };

    // Cold initialization ONLY once when preview opens (never reset on hover/leave/pattern changes!).
    if (!previewMotionInit_ || previewLastPattern_ < 0 || previewSnap_.dpiScale <= 0.01f) {
        previewMotionInit_ = true;
        previewLastDemoKey_ = spec.key;
        previewLastPattern_ = static_cast<int>(spec.pattern);
        previewPendingPattern_ = -1;
        previewDemoElapsed_ = 0.0;
        previewPrevDown_ = false;
        previewBlendElapsed_ = 1.0;
        previewBlendDur_ = 0.24;
        float x0 = 0.0f, y0 = 0.0f;
        bool d0 = false;
        EvaluateDemoPose(spec.pattern, 0.0, static_cast<float>(sw), static_cast<float>(sh), dpiScale, x0, y0, d0);
        previewClockSec_ = 1.0;
        previewCurX_ = x0;
        previewCurY_ = y0;
        previewBlendStartX_ = x0;
        previewBlendStartY_ = y0;
        previewMotion_.Reset(x0, y0, previewClockSec_, dpiScale, CursorShape::Arrow);
        for (int k = 0; k < 18; ++k) {
            constexpr double step = 1.0 / 60.0;
            previewDemoElapsed_ += step;
            previewClockSec_ += step;
            float px = 0.0f, py = 0.0f;
            bool down = false;
            EvaluateDemoPose(spec.pattern, previewDemoElapsed_, static_cast<float>(sw), static_cast<float>(sh), dpiScale, px, py, down);
            previewCurX_ = px;
            previewCurY_ = py;
            previewMotion_.PushSample(px, py, previewClockSec_);
            if (down != previewPrevDown_) {
                previewMotion_.OnMouseButton(down, px, py, previewClockSec_);
                previewPrevDown_ = down;
            }
            previewMotion_.StepInto(previewClockSec_, dpiScale, spec.cfg, true, CursorShape::Arrow, previewSnap_);
        }
        return;
    }

    const int wantPattern = static_cast<int>(spec.pattern);
    if (wantPattern != previewLastPattern_) {
        const bool immediateSwitch = (activeSliderId_ >= 0);
        bool commitSwitch = immediateSwitch;
        if (!immediateSwitch) {
            if (previewPendingPattern_ != wantPattern) {
                previewPendingPattern_ = wantPattern;
                previewPendingSinceMs_ = nowMs;
            }
            if (nowMs - previewPendingSinceMs_ >= 55) {
                commitSwitch = true;
            }
        }
        if (commitSwitch) {
            // Smooth C2-continuous trajectory handoff: NEVER call previewMotion_.Reset()!
            // Capture exact current cursor position and glide smoothly into the new pattern.
            previewLastPattern_ = wantPattern;
            previewPendingPattern_ = -1;
            previewBlendStartX_ = std::clamp(previewCurX_, 0.0f, static_cast<float>(sw));
            previewBlendStartY_ = std::clamp(previewCurY_, 0.0f, static_cast<float>(sh));
            previewDemoElapsed_ = findClosestPhase(spec.pattern, previewBlendStartX_, previewBlendStartY_);
            float tx0 = 0.0f, ty0 = 0.0f;
            bool td0 = false;
            EvaluateDemoPose(spec.pattern, previewDemoElapsed_, static_cast<float>(sw), static_cast<float>(sh), dpiScale, tx0, ty0, td0);
            const float dist = std::hypot(tx0 - previewBlendStartX_, ty0 - previewBlendStartY_);
            previewBlendDur_ = std::clamp(0.16 + static_cast<double>(dist) / (1100.0 * std::max(dpiScale, 0.75f)), 0.16, 0.30);
            previewBlendElapsed_ = 0.0;
        }
    } else {
        previewPendingPattern_ = -1;
    }

    previewLastDemoKey_ = spec.key;

    const DemoPattern activePat = static_cast<DemoPattern>(previewLastPattern_);
    const double clampedDt = std::clamp(dtSec, 0.002, 0.050);
    previewDemoElapsed_ += clampedDt;
    previewClockSec_ += clampedDt;

    float tx = 0.0f, ty = 0.0f;
    bool down = false;
    EvaluateDemoPose(activePat, previewDemoElapsed_, static_cast<float>(sw), static_cast<float>(sh), dpiScale, tx, ty, down);

    float px = tx;
    float py = ty;
    if (previewBlendElapsed_ < previewBlendDur_) {
        previewBlendElapsed_ = std::min(previewBlendDur_, previewBlendElapsed_ + clampedDt);
        const float s = static_cast<float>(std::clamp(previewBlendElapsed_ / std::max(previewBlendDur_, 1e-4), 0.0, 1.0));
        // Quintic smootherstep: exact 0 velocity & 0 acceleration at both endpoints -> 100% seamless glide!
        const float alpha = s * s * s * (s * (s * 6.0f - 15.0f) + 10.0f);
        px = previewBlendStartX_ + (tx - previewBlendStartX_) * alpha;
        py = previewBlendStartY_ + (ty - previewBlendStartY_) * alpha;
        if (s < 0.75f) down = false;
    }

    previewCurX_ = px;
    previewCurY_ = py;
    previewMotion_.PushSample(px, py, previewClockSec_);
    if (down != previewPrevDown_) {
        previewMotion_.OnMouseButton(down, px, py, previewClockSec_);
        previewPrevDown_ = down;
    }
    previewMotion_.StepInto(previewClockSec_, dpiScale, spec.cfg, true, CursorShape::Arrow, previewSnap_);
}

void SettingsUI::DrawLivePreviewStage(
    Gdiplus::Graphics& g,
    const RECT& stageRect,
    const TextAudit& /*audit*/,
    const std::function<void(const wchar_t*, float, float, float, float, bool)>& drawBadge) {

    const int sw = stageRect.right - stageRect.left;
    const int sh = stageRect.bottom - stageRect.top;
    if (sw <= 8 || sh <= 8) return;

    const int demoHover = EffectivePreviewHover(GetTickCount64());
    const DemoSpec spec = BuildDemoSpec(currentCfg_, hitItems_, demoHover, activeSliderId_, activeTab_);
    if (previewLastPattern_ < 0 || previewSnap_.dpiScale <= 0.01f) {
        StepLivePreview(1.0 / 60.0);
    }

    const bool isGlowOrTrailDemo =
        (spec.pattern == DemoPattern::TrailSweep ||
         spec.pattern == DemoPattern::SpeedGradient ||
         spec.pattern == DemoPattern::SlashWhip ||
         spec.pattern == DemoPattern::SparkArc ||
         spec.pattern == DemoPattern::MotionBlurDash ||
         spec.pattern == DemoPattern::BreathingRest ||
         spec.pattern == DemoPattern::RainbowRest);
    const bool useSplitBackdrop = (spec.cfg.invertMode != InvertMode::Off) && !isGlowOrTrailDemo;
    // Build/refresh the synthetic BackdropSnapshot matching our exact stage background pixels (dark & light aware!)
    if (previewBackdropW_ != sw || previewBackdropH_ != sh ||
        previewBackdropSplit_ != useSplitBackdrop || previewBackdropDark_ != darkMode_ ||
        !previewSplitBackdrop_.Valid()) {
        previewBackdropW_ = sw;
        previewBackdropH_ = sh;
        previewBackdropSplit_ = useSplitBackdrop;
        previewBackdropDark_ = darkMode_;
        previewSplitBackdrop_.originX = 0;
        previewSplitBackdrop_.originY = 0;
        previewSplitBackdrop_.width = sw;
        previewSplitBackdrop_.height = sh;
        previewSplitBackdrop_.bgra.resize(static_cast<size_t>(sw) * static_cast<size_t>(sh) * 4u);
        const int splitX = sw / 2;
        const int splitY = sh / 2;
        const int gridStep = std::max(8, S(16));
        for (int y = 0; y < sh; ++y) {
            for (int x = 0; x < sw; ++x) {
                uint8_t r = darkMode_ ? 16 : 206;
                uint8_t gr = darkMode_ ? 16 : 215;
                uint8_t b = darkMode_ ? 20 : 229;
                if (useSplitBackdrop) {
                    if (x < splitX) {
                        // Deep neutral-indigo (top) / deep slate (bottom); slightly softer charcoal-slate in Light Mode
                        if (darkMode_) {
                            if (y < splitY) { r = 24; gr = 34; b = 64; }
                            else            { r = 18; gr = 42; b = 46; }
                            if ((x % gridStep == 0) && (y % gridStep == 0)) { r = 46; gr = 56; b = 82; }
                        } else {
                            if (y < splitY) { r = 52; gr = 64; b = 92; }
                            else            { r = 44; gr = 72; b = 78; }
                            if ((x % gridStep == 0) && (y % gridStep == 0)) { r = 78; gr = 92; b = 118; }
                        }
                    } else {
                        // Bright cool ivory (top) / warm alabaster (bottom): light luminance > 0.90
                        if (y < splitY) { r = 232; gr = 239; b = 250; }
                        else            { r = 250; gr = 238; b = 226; }
                        if ((x % gridStep == 0) && (y % gridStep == 0)) { r = 204; gr = 211; b = 224; }
                    }
                } else {
                    if ((x % gridStep == 0) && (y % gridStep == 0)) {
                        if (darkMode_) { r = 38; gr = 38; b = 46; }
                        else           { r = 182; gr = 194; b = 212; }
                    }
                }
                const size_t off = (static_cast<size_t>(y) * static_cast<size_t>(sw) + static_cast<size_t>(x)) * 4u;
                previewSplitBackdrop_.bgra[off + 0] = b;
                previewSplitBackdrop_.bgra[off + 1] = gr;
                previewSplitBackdrop_.bgra[off + 2] = r;
                previewSplitBackdrop_.bgra[off + 3] = 255;
            }
        }
    }

    if (!livePreviewBmp_ || livePreviewBmp_->GetWidth() != static_cast<UINT>(sw) || livePreviewBmp_->GetHeight() != static_cast<UINT>(sh)) {
        livePreviewBmp_ = std::make_unique<Gdiplus::Bitmap>(sw, sh, PixelFormat32bppPARGB);
    }

    if (livePreviewBmp_ && livePreviewBmp_->GetLastStatus() == Gdiplus::Ok) {
        Gdiplus::Rect rc(0, 0, sw, sh);
        Gdiplus::BitmapData bd{};
        if (livePreviewBmp_->LockBits(&rc, Gdiplus::ImageLockModeWrite, PixelFormat32bppPARGB, &bd) == Gdiplus::Ok) {
            const size_t rowBytes = static_cast<size_t>(sw) * 4u;
            // 1. Copy backdrop directly into preview buffer
            for (int y = 0; y < sh; ++y) {
                std::memcpy(
                    static_cast<uint8_t*>(bd.Scan0) + static_cast<size_t>(y) * static_cast<size_t>(bd.Stride),
                    previewSplitBackdrop_.bgra.data() + static_cast<size_t>(y) * rowBytes,
                    rowBytes);
            }

            // 2. Render live cursor + trail via the EXACT SdfRasterizer (reuse persistent scratch buffer!)
            const size_t needBytes = static_cast<size_t>(sw) * static_cast<size_t>(sh) * 4u;
            if (previewOverlayBuf_.size() != needBytes) {
                previewOverlayBuf_.resize(needBytes);
            }
            std::memset(previewOverlayBuf_.data(), 0, needBytes);
            RasterTarget rt{};
            rt.bgra = previewOverlayBuf_.data();
            rt.width = sw;
            rt.height = sh;
            rt.strideBytes = sw * 4;
            rt.originX = 0.0f;
            rt.originY = 0.0f;
            rt.clearBeforeDraw = false;

            const bool isNative = (spec.cfg.cursorStyle == CursorStyle::Native);
            const bool isCustom = (spec.cfg.cursorStyle == CursorStyle::CustomSkin);
            const bool sdfCursor = !isNative && !isCustom;
            const BackdropSnapshot* invSnap = (spec.cfg.invertMode != InvertMode::Off && sdfCursor) ? &previewSplitBackdrop_ : nullptr;
            previewRast_.RenderToBuffer(rt, previewSnap_, spec.cfg, sdfCursor, nullptr, invSnap);

            if (isCustom && previewSnap_.masterOpacity > 0.01f) {
                if (const SkinFrame* fr = previewSkin_.SampleFrame(CursorShape::Arrow, previewClockSec_)) {
                    const float dpiScale = static_cast<float>(dpi_) / 96.0f;
                    const float targetPx = spec.cfg.arrowSize * dpiScale * previewSnap_.clickScale;
                    const float hx = previewSnap_.headX + spec.cfg.customSkinOffsetX * dpiScale;
                    const float hy = previewSnap_.headY + spec.cfg.customSkinOffsetY * dpiScale;
                    CustomSkinManager::CompositeFrame(rt, *fr, hx, hy, targetPx, previewSnap_.masterOpacity * (1.0f - previewSnap_.morph));
                }
            }

            // Premultiplied SrcOver composite previewOverlayBuf_ onto backdrop
            for (int y = 0; y < sh; ++y) {
                uint8_t* dstRow = static_cast<uint8_t*>(bd.Scan0) + static_cast<size_t>(y) * static_cast<size_t>(bd.Stride);
                const uint8_t* srcRow = previewOverlayBuf_.data() + static_cast<size_t>(y) * rowBytes;
                for (int x = 0; x < sw; ++x) {
                    const size_t o = static_cast<size_t>(x) * 4u;
                    const uint32_t sa = srcRow[o + 3];
                    if (sa == 0) continue;
                    const uint32_t invA = 255u - sa;
                    dstRow[o + 0] = static_cast<uint8_t>(std::min<uint32_t>(255u, srcRow[o + 0] + (dstRow[o + 0] * invA + 127u) / 255u));
                    dstRow[o + 1] = static_cast<uint8_t>(std::min<uint32_t>(255u, srcRow[o + 1] + (dstRow[o + 1] * invA + 127u) / 255u));
                    dstRow[o + 2] = static_cast<uint8_t>(std::min<uint32_t>(255u, srcRow[o + 2] + (dstRow[o + 2] * invA + 127u) / 255u));
                    dstRow[o + 3] = 255u;
                }
            }

            // Analytical subpixel anti-aliased rounded-rectangle SDF alpha mask directly in PARGB pixels!
            // Avoids GDI+'s 1-bit non-antialiased Graphics::SetClip(GraphicsPath*) corner stair-stepping
            // and bicubic edge fringe on Light Mode backgrounds.
            const float halfW = static_cast<float>(sw) * 0.5f;
            const float halfH = static_cast<float>(sh) * 0.5f;
            const float radius = std::min(Sf(12.0f), std::min(halfW, halfH) - 1.0f);
            const float boxHalfW = halfW - 0.5f - radius;
            const float boxHalfH = halfH - 0.5f - radius;
            const int cornerMargin = static_cast<int>(std::ceil(radius)) + 3;
            for (int y = 0; y < sh; ++y) {
                const bool nearY = (y < cornerMargin || y >= sh - cornerMargin);
                uint8_t* dstRow = static_cast<uint8_t*>(bd.Scan0) + static_cast<size_t>(y) * static_cast<size_t>(bd.Stride);
                const float py = std::abs((static_cast<float>(y) + 0.5f) - halfH);
                for (int x = 0; x < sw; ++x) {
                    if (!nearY && x >= 2 && x < sw - 2) {
                        x = sw - 3;
                        continue;
                    }
                    const float px = std::abs((static_cast<float>(x) + 0.5f) - halfW);
                    const float qx = px - boxHalfW;
                    const float qy = py - boxHalfH;
                    const float ox = std::max(qx, 0.0f);
                    const float oy = std::max(qy, 0.0f);
                    const float sd = std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0f) - radius;
                    if (sd <= -0.75f) continue;
                    const size_t o = static_cast<size_t>(x) * 4u;
                    if (sd >= 0.75f) {
                        dstRow[o + 0] = 0u;
                        dstRow[o + 1] = 0u;
                        dstRow[o + 2] = 0u;
                        dstRow[o + 3] = 0u;
                    } else {
                        const float t = std::clamp((sd + 0.75f) / 1.5f, 0.0f, 1.0f);
                        const float cov = 1.0f - (t * t * (3.0f - 2.0f * t));
                        const uint32_t a = static_cast<uint32_t>(std::lround(cov * 255.0f));
                        dstRow[o + 0] = static_cast<uint8_t>((dstRow[o + 0] * a + 127u) / 255u);
                        dstRow[o + 1] = static_cast<uint8_t>((dstRow[o + 1] * a + 127u) / 255u);
                        dstRow[o + 2] = static_cast<uint8_t>((dstRow[o + 2] * a + 127u) / 255u);
                        dstRow[o + 3] = static_cast<uint8_t>(a);
                    }
                }
            }
            livePreviewBmp_->UnlockBits(&bd);
        }
    }

    const float sx = static_cast<float>(stageRect.left);
    const float sy = static_cast<float>(stageRect.top);
    const float fw = static_cast<float>(sw);
    const float fh = static_cast<float>(sh);
    const Palette pal = MakePalette(darkMode_, systemAccent_);

    // 1:1 native pixel blit with ZERO bicubic edge bleeding and ZERO jagged SetClip!
    if (livePreviewBmp_) {
        const auto prevInterp = g.GetInterpolationMode();
        const auto prevOffset = g.GetPixelOffsetMode();
        g.SetInterpolationMode(Gdiplus::InterpolationModeNearestNeighbor);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeNone);
        g.DrawImage(livePreviewBmp_.get(), static_cast<INT>(stageRect.left), static_cast<INT>(stageRect.top));
        g.SetInterpolationMode(prevInterp);
        g.SetPixelOffsetMode(prevOffset);
    }
    if (spec.cfg.cursorStyle == CursorStyle::Native && previewSnap_.masterOpacity > 0.02f) {
        const float sz = std::clamp(Sf(spec.cfg.arrowSize * 1.15f), Sf(18.0f), Sf(44.0f));
        DrawNativeCursorGlyph(g, sx + previewSnap_.headX + sz * 0.18f, sy + previewSnap_.headY + sz * 0.36f, sz);
    }
    if (spec.pattern == DemoPattern::SkinHotspot) {
        // Subtle target crosshair showing exact click hotspot while adjusting CustomSkin offset X/Y
        const float hx = sx + previewSnap_.headX;
        const float hy = sy + previewSnap_.headY;
        const float arm = Sf(9.0f);
        Gdiplus::Pen crossP(pal.accentBorder, Sf(1.2f));
        g.DrawLine(&crossP, hx - arm, hy, hx + arm, hy);
        g.DrawLine(&crossP, hx, hy - arm, hx, hy + arm);
    }

    // Crisp anti-aliased stage border aligned exactly with the SDF rounded mask
    Gdiplus::Pen borderPen(spec.key != 0 ? pal.accentBorder : pal.cardBorder, spec.key != 0 ? Sf(1.2f) : 1.0f);
    DrawRoundRect(g, borderPen, sx + 0.5f, sy + 0.5f, fw - 1.0f, fh - 1.0f, Sf(12.0f));

    // Compact top-left live status pill inside stage (shows hovered option name or "Live preview")
    if (drawBadge) {
        drawBadge(currentEnabled_ ? spec.badge.c_str() : fc::i18n::Tr(L"Preview · Effects paused"),
                  sx + Sf(10), sy + Sf(8), Sf(248), Sf(20), spec.key != 0);
    }
}

void SettingsUI::ReleasePreviewResources() {
    livePreviewBmp_.reset();
    previewOverlayBuf_.clear();
    previewOverlayBuf_.shrink_to_fit();
    for (auto& b : cursorPreviews_) b.reset();
    for (auto& b : trailPreviews_) b.reset();
    previewSplitBackdrop_.bgra.clear();
    previewSplitBackdrop_.bgra.shrink_to_fit();
    previewSplitBackdrop_.width = 0;
    previewSplitBackdrop_.height = 0;
    previewBackdropW_ = 0;
    previewBackdropH_ = 0;
    previewCacheKey_.clear();
    previewMotionInit_ = false;
    previewBlendElapsed_ = 1.0;
    previewLastDemoKey_ = -1;
    previewLastPattern_ = -1;
    previewPendingPattern_ = -1;
    previewHoldHoverIndex_ = -1;
    previewHoldUntilMs_ = 0;
}

void SettingsUI::EnsurePreviewBitmaps() {
    const float dpiScale = static_cast<float>(dpi_) / 96.0f;
    char keyBuf[768]{};
    std::snprintf(
        keyBuf, sizeof(keyBuf),
        "%d|%d|%s|%s|%s|%s|%s|%d|%.2f|%.2f|%.2f|%.2f|%.2f|%d|%d|%u|",
        static_cast<int>(currentCfg_.preset), static_cast<int>(currentCfg_.basePreset),
        currentCfg_.customColorHex.c_str(),
        currentCfg_.customAccentHex.c_str(),
        currentCfg_.customGlowColor2Hex.c_str(),
        currentCfg_.customTrailHex.c_str(),
        currentCfg_.customShadowHex.c_str(),
        static_cast<int>(currentCfg_.invertMode),
        currentCfg_.arrowOpacity,
        currentCfg_.glowStrength,
        currentCfg_.glowWidth,
        currentCfg_.shadowOpacity,
        currentCfg_.shadowBlur,
        currentCfg_.rainbowCursor ? 1 : 0,
        darkMode_ ? 1 : 0,
        dpi_);
    const auto key = keyBuf + currentCfg_.customSkinPath;
    if (previewCacheKey_ == key && cursorPreviews_[0] && trailPreviews_[0]) {
        return;
    }
    previewCacheKey_ = key;

    const int curTileW = std::max(36, S(56));
    const int curTileH = std::max(32, S(52));
    const int trailTileW = std::max(48, S(91));
    const int trailTileH = std::max(32, S(52));

    // Render all 6 SDF CursorStyle tiles using the EXACT live SdfRasterizer (100% pixel-faithful!)
    for (int i = 0; i < 6; ++i) {
        AppConfig sampleCfg = currentCfg_;
        sampleCfg.cursorStyle = static_cast<CursorStyle>(i);
        sampleCfg.trailStyle = TrailStyle::Comet;
        sampleCfg.arrowSize = 24.0f;
        sampleCfg.glowStrength = std::max(sampleCfg.glowStrength, 0.24f);
        sampleCfg.speedColors = false;
        sampleCfg.slashEffect = false;
        sampleCfg.sparkParticles = false;
        sampleCfg.breathingEffect = false;

        MotionSnapshot snap{};
        snap.dpiScale = dpiScale;
        const float cursorPx = sampleCfg.arrowSize * dpiScale;
        const bool centered = (i == static_cast<int>(CursorStyle::Osu) || i == static_cast<int>(CursorStyle::Dot));
        if (centered) {
            snap.headX = curTileW * 0.50f;
            snap.headY = curTileH * 0.50f;
        } else {
            snap.headX = curTileW * 0.50f - cursorPx * 0.23f;
            snap.headY = curTileH * 0.50f - cursorPx * 0.44f;
        }
        snap.morph = 0.0f;
        snap.arrowAngle = kRestAngleRad;
        snap.clickScale = 1.0f;
        snap.prevShape = 0;
        snap.currShape = 0;
        snap.shapeBlend = 1.0f;
        snap.masterOpacity = 1.0f;
        snap.timeSec = 0.5f;

        cursorPreviews_[static_cast<size_t>(i)] = RenderSdfBitmap(previewRast_, curTileW, curTileH, snap, sampleCfg, true);
    }

    // Render CustomSkin tile preview if a valid skin file is configured
    customSkinPreview_.reset();
    if (!currentCfg_.customSkinPath.empty()) {
        std::wstring wSkin = Utf8ToWide(currentCfg_.customSkinPath);
        if (!wSkin.empty() && previewSkin_.LoadFromPath(wSkin)) {
            if (const SkinFrame* fr = previewSkin_.SampleFrame(CursorShape::Arrow, 0.0f)) {
                auto bmp = std::make_unique<Gdiplus::Bitmap>(curTileW, curTileH, PixelFormat32bppPARGB);
                if (bmp && bmp->GetLastStatus() == Gdiplus::Ok) {
                    Gdiplus::Rect rc(0, 0, curTileW, curTileH);
                    Gdiplus::BitmapData bd{};
                    if (bmp->LockBits(&rc, Gdiplus::ImageLockModeWrite, PixelFormat32bppPARGB, &bd) == Gdiplus::Ok) {
                        std::memset(bd.Scan0, 0, static_cast<size_t>(bd.Stride) * static_cast<size_t>(curTileH));
                        RasterTarget rt{};
                        rt.bgra = static_cast<uint8_t*>(bd.Scan0);
                        rt.width = curTileW;
                        rt.height = curTileH;
                        rt.strideBytes = bd.Stride;
                        const float targetSz = std::min(curTileW, curTileH) * 0.68f;
                        const float scale = targetSz / static_cast<float>(std::max(fr->width, fr->height));
                        const float hx = (curTileW - fr->width * scale) * 0.5f + fr->hotX * scale;
                        const float hy = (curTileH - fr->height * scale) * 0.5f + fr->hotY * scale;
                        CustomSkinManager::CompositeFrame(rt, *fr, hx, hy, targetSz, 1.0f);
                        bmp->UnlockBits(&bd);
                        customSkinPreview_ = std::move(bmp);
                    }
                }
            }
        }
    }

    // Render all 5 TrailStyle tiles using the EXACT live SdfRasterizer along an S-curve spline!
    for (int i = 0; i < 5; ++i) {
        AppConfig sampleCfg = currentCfg_;
        sampleCfg.trailStyle = static_cast<TrailStyle>(i);
        sampleCfg.trailWidth = (sampleCfg.trailStyle == TrailStyle::Minimal) ? 7.5f : 11.5f;
        sampleCfg.trailOpacity = std::max(0.72f, sampleCfg.trailOpacity);
        sampleCfg.glowStrength = std::max(sampleCfg.glowStrength, 0.34f);
        sampleCfg.speedColors = (sampleCfg.trailStyle == TrailStyle::Comet || sampleCfg.trailStyle == TrailStyle::Neon);
        sampleCfg.slashEffect = false;
        sampleCfg.sparkParticles = false;
        sampleCfg.breathingEffect = false;

        MotionSnapshot snap{};
        snap.dpiScale = dpiScale;
        snap.morph = 1.0f;
        snap.speedDip = 1250.0f;
        snap.arrowAngle = -0.35f;
        snap.clickScale = 1.0f;
        snap.masterOpacity = 1.0f;
        snap.timeSec = 1.15f;

        const int count = (sampleCfg.trailStyle == TrailStyle::Beads) ? 14 : 26;
        const float x0 = trailTileW * 0.16f;
        const float y0 = trailTileH * 0.72f;
        const float x1 = trailTileW * 0.84f;
        const float y1 = trailTileH * 0.28f;
        const float headR = (sampleCfg.trailWidth * 0.46f) * dpiScale;
        snap.trail.reserve(static_cast<size_t>(count));
        for (int k = 0; k < count; ++k) {
            // Index 0 = head (upper-right), index count-1 = tail (lower-left)
            const float u = 1.0f - static_cast<float>(k) / static_cast<float>(count - 1);
            const float px = x0 + (x1 - x0) * u;
            const float py = y0 + (y1 - y0) * u + std::sin(u * 3.14159265f * 1.35f) * (trailTileH * 0.14f);
            const float taper = std::pow(u, 0.88f);
            const float rad = std::max(0.8f * dpiScale, headR * (0.20f + 0.80f * taper));
            const float alp = std::clamp(0.14f + 0.86f * std::pow(u, 0.75f), 0.0f, 1.0f);
            snap.trail.push_back({ px, py, rad, alp });
        }
        snap.headX = snap.trail.front().x;
        snap.headY = snap.trail.front().y;

        trailPreviews_[static_cast<size_t>(i)] = RenderSdfBitmap(previewRast_, trailTileW, trailTileH, snap, sampleCfg, false);
    }
}

void SettingsUI::ClampScrollOffset() {
    if (contentMaxScrollY_ <= 0) {
        contentScrollY_ = 0;
    } else {
        contentScrollY_ = std::clamp(contentScrollY_, 0, contentMaxScrollY_);
    }
}

void SettingsUI::RecomputeHoverFromCursor() {
    if (!hwnd_ || !IsWindow(hwnd_) || !IsWindowVisible(hwnd_)) {
        hoverIndex_ = -1;
        previewHoverIndex_ = -1;
        return;
    }
    POINT pt{};
    if (GetCursorPos(&pt) && ScreenToClient(hwnd_, &pt)) {
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        if (PtInRect(&rc, pt)) {
            hoverIndex_ = HitTestAt(pt.x, pt.y);
            previewHoverIndex_ = -1;
            for (size_t i = 0; i < hitItems_.size(); ++i) {
                const auto& item = hitItems_[i];
                if ((!item.scrolls || pt.y >= scrollTopPx_) && PtInRect(&item.rect, pt)) {
                    previewHoverIndex_ = static_cast<int>(i);
                    break;
                }
            }
            return;
        }
    }
    hoverIndex_ = -1;
    previewHoverIndex_ = -1;
}

bool SettingsUI::IsItemEnabled(const HitItem& item) const {
    const bool trail = currentCfg_.enableTrail;
    const bool moving = trail || currentCfg_.enableMorph;
    switch (item.kind) {
    case HitKind::TrailTile: return trail;
    case HitKind::ColorSwatch: return (item.id != 3 || trail) && (item.id != 5 || currentCfg_.clickPulse);
    case HitKind::MorphTile: return currentCfg_.enableMorph;
    case HitKind::HotkeyPill: return currentCfg_.enableHotkeys;
    case HitKind::ToggleSwitch:
        if (item.id == TGL_SPEED_COLORS || item.id == TGL_SLASH_EFFECT ||
            item.id == TGL_SPARKS) return trail;
        if (item.id == TGL_PHYSICS_BLUR) return moving;
        break;
    case HitKind::Slider:
        switch (item.id) {
        case SLD_TRAIL_WIDTH: case SLD_TRAIL_DUR: case SLD_TRAIL_OPACITY: case SLD_TRAIL_NODES:
            return trail;
        case SLD_MORPH_SPEED: case SLD_MORPH_FULL: case SLD_MORPH_IN: case SLD_MORPH_OUT:
            return moving;
        case SLD_SHAKE_SCALE:
            return currentCfg_.shakeToLocate;
        case SLD_SHADOW_BLUR:
            return currentCfg_.shadowOpacity > 0.005f;
        case SLD_CLICK_STRENGTH:
            return currentCfg_.clickPulse;
        }
        break;
    case HitKind::ActionButton:
        // Keep this in sync with UndoChange(): a click during a slider drag is
        // ignored there, so the button must not look clickable.
        if (item.id == ACT_UNDO_PROFILE) return !history_.empty() && activeSliderId_ < 0;
        break;
    }
    return true;
}

void SettingsUI::RebuildLayout() {
    hitItems_.clear();
    sections_.clear();
    auto add = [&](HitKind k, int id, int x, int y, int w, int h, bool scrolls = true) {
        hitItems_.push_back({ k, id, { S(x), S(y), S(x + w), S(y + h) }, scrolls });
    };
    // Compact the rail on short work areas. All commands stay reachable at 420 DIP.
    const int extra = std::clamp(clientHDip_ - 420, 0, 220);
    const int navStep = 32 + extra / 16;
    const int utilityStep = 28 + extra / 18;
    const int masterY = 62 + extra / 16;
    const int navY = masterY + 40 + extra / 13;
    add(HitKind::MasterToggle, 0, 12, masterY, 148, navStep, false);
    for (int i = 0; i < PageCount; ++i)
        add(HitKind::NavTab, i, 12, navY + navStep * i, 148, navStep - 3, false);
    constexpr int utilities[]{ACT_LANGUAGE, ACT_OPEN_CONFIG, ACT_RESTORE_CURSOR, ACT_CHECK_UPDATES, ACT_RESET_DEFAULTS};
    for (int i = 0; i < 5; ++i)
        add(HitKind::ActionButton, utilities[i], 12, clientHDip_ - 9 - (5 - i) * utilityStep,
            148, utilityStep - 3, false);

    // Clean RustFiles/Argus page header: Page Title + Save state on left; Save, My Presets & Undo on right
    add(HitKind::ActionButton, ACT_SAVE_NOW, 418, 12, 68, 32, false);
    add(HitKind::ActionButton, ACT_PRESETS, 492, 12, 156, 32, false);
    add(HitKind::ActionButton, ACT_UNDO_PROFILE, 654, 12, 68, 32, false);
    const bool warning = configSaveFailed_ || configAutoSavePaused_;
    if (warning) add(HitKind::ActionButton, ACT_RETRY_SAVE, 618, 54, 104, 28, false);
    const int top = activeTab_ <= MotionPage ? MulDiv(LivePreviewStageRect().bottom, 96, dpi_) + 12
                                             : (warning ? 92 : 56);
    scrollTopPx_ = S(top - 5);
    int bottom = top;
    auto section = [&](int height, const wchar_t* title, const wchar_t* hint = nullptr) {
        const int y = bottom;
        sections_.push_back({ y, height, title, hint });
        bottom += height + 12;
        return y;
    };
    auto slider = [&](int id, int y) { add(HitKind::Slider, id, 204, y, 504, 32); };
    auto pair = [&](int left, int right, int y) {
        add(HitKind::ToggleSwitch, left, 204, y, 247, 34);
        add(HitKind::ToggleSwitch, right, 461, y, 247, 34);
    };
    const bool native = currentCfg_.cursorStyle == CursorStyle::Native;
    const bool skin = currentCfg_.cursorStyle == CursorStyle::CustomSkin;
    const bool fixed = currentCfg_.invertMode == InvertMode::Off && !currentCfg_.rainbowCursor;
    switch (activeTab_) {
    case PointerPage: {
        const int y = section(native ? 148 : skin ? 208 : 176, L"Pointer style", L"Click a value to edit");
        for (int i = 0; i < 8; ++i) add(HitKind::CursorTile, i, 203 + i * 64, y + 34, 58, 66);
        if (skin) {
            add(HitKind::ActionButton, ACT_PICK_SKIN, 568, y + 106, 140, 28);
            slider(SLD_SKIN_OFF_X, y + 138);
            slider(SLD_SKIN_OFF_Y, y + 170);
        } else if (!native) {
            slider(SLD_ARROW_SIZE, y + 106);
            slider(SLD_ARROW_OPACITY, y + 138);
        }
        const bool showPointerSwatch = fixed && !native && !skin;
        const int rowOff = (native || skin) ? 34 : 70;
        const int card2H = rowOff + 184;
        const int c = section(card2H, native || skin ? L"Glow & shadow" : L"Color & shadow");
        if (!native && !skin) {
            for (int i = 0; i < 4; ++i) add(HitKind::ColorModeSeg, i, 204 + i * 127, c + 32, 123, 30);
        }
        if (!currentCfg_.customGlowColor2Hex.empty())
            add(HitKind::ActionButton, ACT_RESET_GRADIENT, 554, c + 6, 154, 22);
        const int row = c + rowOff;
        if (showPointerSwatch) {
            // 4 swatches in one balanced horizontal row (Pointer | Glow | Glow 2 | Shadow)
            add(HitKind::ColorSwatch, 0, 204, row, 120, 44);
            add(HitKind::ColorSwatch, 1, 332, row, 120, 44);
            add(HitKind::ColorSwatch, 2, 460, row, 120, 44);
            add(HitKind::ColorSwatch, 4, 588, row, 120, 44);
        } else {
            add(HitKind::ColorSwatch, 1, 204, row, 162, 44);
            add(HitKind::ColorSwatch, 2, 375, row, 162, 44);
            add(HitKind::ColorSwatch, 4, 546, row, 162, 44);
        }
        const int afterSw = row + 48;
        slider(SLD_GLOW_WIDTH,     afterSw);
        slider(SLD_SHADOW_OPACITY, afterSw + 33);
        slider(SLD_SHADOW_BLUR,    afterSw + 66);
        add(HitKind::ToggleSwitch, TGL_BREATHING, 204, afterSw + 100, 504, 32);
        break;
    }
    case TrailPage: {
        const int y = section(140, L"Trail style");
        add(HitKind::ToggleSwitch, TGL_ENABLE_TRAIL, 453, y + 7, 255, 34);
        for (int i = 0; i < 5; ++i) add(HitKind::TrailTile, i, 205 + i * 102, y + 50, 94, 76);
        const int t = section(292, L"Trail & effects", currentCfg_.enableTrail ? L"Click a value to edit" : L"Trail off · Settings retained");
        slider(SLD_TRAIL_WIDTH, t + 33);
        slider(SLD_TRAIL_DUR, t + 67);
        slider(SLD_TRAIL_OPACITY, t + 101);
        slider(SLD_TRAIL_NODES, t + 135);
        add(HitKind::ColorSwatch, 3, 204, t + 177, 247, 48);
        add(HitKind::ToggleSwitch, TGL_SPEED_COLORS, 461, t + 177, 247, 48);
        pair(TGL_SLASH_EFFECT, TGL_SPARKS, t + 238);
        break;
    }
    case MotionPage: {
        const int y = section(106, L"Morph animation");
        add(HitKind::ToggleSwitch, TGL_ENABLE_MORPH, 453, y + 7, 255, 34);
        for (int i = 0; i < 2; ++i) add(HitKind::MorphTile, i, 204 + i * 257, y + 48, 247, 44);
        const int t = section(192, L"Morph & response", L"Shared by trail and morph");
        slider(SLD_MORPH_SPEED, t + 37);
        slider(SLD_MORPH_FULL, t + 73);
        slider(SLD_MORPH_IN, t + 109);
        slider(SLD_MORPH_OUT, t + 145);
        const int b = section(236, L"Interactions");
        add(HitKind::ToggleSwitch, TGL_PHYSICS_BLUR, 204, b + 36, 162, 34);
        add(HitKind::ToggleSwitch, TGL_CLICK_PULSE, 375, b + 36, 162, 34);
        add(HitKind::ToggleSwitch, TGL_SHAKE_LOCATE, 546, b + 36, 162, 34);
        slider(SLD_AUTO_HIDE, b + 77);
        slider(SLD_SHAKE_SCALE, b + 111);
        slider(SLD_CLICK_STRENGTH, b + 145);
        add(HitKind::ColorSwatch, 5, 204, b + 181, 247, 44);
        break;
    }
    case RenderingPage: {
        const int y = section(138, L"Rendering mode", L"GPU driver unloaded when GPU mode is off");
        for (int i = 0; i < 3; ++i) add(HitKind::EngineCard, i, 204 + i * 171, y + 42, 162, 81);
        const bool scale = currentCfg_.hardwareCursorMode || currentCfg_.autoHardwareCursorInRemote;
        const int h = section(scale ? 210 : 170, L"Hardware pointer mode");
        if (scale && !native && !skin && !fixed)
            add(HitKind::ActionButton, ACT_USE_FIXED, 516, h + 7, 192, 26);
        add(HitKind::ToggleSwitch, TGL_HW_CURSOR, 204, h + 72, 504, 36);
        add(HitKind::ToggleSwitch, TGL_AUTO_REMOTE, 204, h + 118, 504, 36);
        if (scale) slider(SLD_REMOTE_SCALE, h + 164);
        const int o = section(104, nullptr);
        add(HitKind::ActionButton, ACT_UIACCESS, 590, o + 33, 118, 38);
        break;
    }
    case SystemPage: {
        const int y = section(296, L"Behavior & system");
        pair(TGL_AUTOSTART, TGL_HIDE_TRAY, y + 40);
        pair(TGL_FULLSCREEN, TGL_EXCLUDE_CAP, y + 82);
        add(HitKind::ToggleSwitch, TGL_AUTO_SAVE, 204, y + 124, 504, 34);
        for (int i = 0; i < 3; ++i) add(HitKind::UiThemeSeg, i, 204 + i * 171, y + 188, 162, 32);
        add(HitKind::ActionButton, ACT_EXCLUSIONS, 204, y + 234, 504, 48);
        const int h = section(178, L"Shortcuts");
        add(HitKind::ToggleSwitch, TGL_HOTKEYS, 453, h + 8, 255, 34);
        for (int i = 0; i < 2; ++i) add(HitKind::HotkeyPill, i, 204, h + 52 + i * 46, 504, 38);
        const int c = section(currentCfg_.capsLockIndicator ? 103 : 58, L"Caps Lock");
        add(HitKind::ToggleSwitch, TGL_CAPSLOCK_OSD, 453, c + 10, 255, 36);
        if (currentCfg_.capsLockIndicator) {
            for (int i = 0; i < 3; ++i) add(HitKind::CapsPosSeg, i, 204 + i * 171, c + 56, 162, 32);
        }
        break;
    }
    }
    contentMaxScrollY_ = std::max(0, S(bottom) - S(clientHDip_));
    ClampScrollOffset();
    bool hasFocus = false;
    for (auto& it : hitItems_) {
        if (it.scrolls) OffsetRect(&it.rect, 0, -contentScrollY_);
        if (it.kind == focusKind_ && it.id == focusId_ && IsItemEnabled(it)) hasFocus = true;
    }
    if (!hasFocus) {
        focusKind_ = HitKind::None;
        focusId_ = -1;
    }
    RecomputeHoverFromCursor();
}

void SettingsUI::Paint(HDC hdc, const RECT* dirtyRect) {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    const int W = rc.right - rc.left;
    const int H = rc.bottom - rc.top;
    if (W <= 0 || H <= 0) return;

    // Fast 60 FPS preview-only partial repaint path: blits ONLY the preview box when timer ticks!
    if (dirtyRect && !languagePopupOpen_ && (activeTab_ <= MotionPage)) {
        const RECT pr = LivePreviewStageRect();
        if (pr.right > pr.left && pr.bottom > pr.top &&
            dirtyRect->left >= pr.left && dirtyRect->top >= pr.top &&
            dirtyRect->right <= pr.right && dirtyRect->bottom <= pr.bottom) {
            const int pw = pr.right - pr.left;
            const int ph = pr.bottom - pr.top;
            HDC memDC = CreateCompatibleDC(hdc);
            HBITMAP memBmp = CreateCompatibleBitmap(hdc, pw, ph);
            HGDIOBJ oldBmp = SelectObject(memDC, memBmp);
            {
                Gdiplus::Graphics g(memDC);
                g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
                const Palette pal = MakePalette(darkMode_, systemAccent_);
                // Use g.Clear (not FillRectangle with AntiAlias) so row y=0 and col x=0 never
                // half-blend against uninitialized black bitmap memory (eliminates top/left 1px hairline!).
                g.Clear(pal.canvasBg);
                Gdiplus::FontFamily ff(PreferredUiFontFamily());
                Gdiplus::Font fMicro(&ff, Sf(10.5f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
                Gdiplus::StringFormat sfLeft;
                sfLeft.SetAlignment(Gdiplus::StringAlignmentNear);
                sfLeft.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                sfLeft.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
                auto drawBadge = [&](const wchar_t* text, float x, float y, float w, float h, bool active) {
                    if (!text || !*text) return;
                    Gdiplus::RectF measured{};
                    g.MeasureString(text, -1, &fMicro, Gdiplus::RectF(0, 0, w, h), &sfLeft, &measured);
                    const float pillW = std::clamp(measured.Width + Sf(14.0f), Sf(44.0f), w);
                    const Gdiplus::Color pillBgC = darkMode_
                        ? (active ? Gdiplus::Color(220, 22, 22, 27) : Gdiplus::Color(190, 20, 20, 24))
                        : (active ? Gdiplus::Color(242, 255, 255, 255) : Gdiplus::Color(228, 250, 251, 254));
                    const Gdiplus::Color pillBdC = active ? pal.accentBorder
                        : (darkMode_ ? Gdiplus::Color(120, 86, 86, 98) : Gdiplus::Color(185, 196, 204, 218));
                    const Gdiplus::Color pillTxtC = active ? pal.accent
                        : (darkMode_ ? Gdiplus::Color(232, 224, 224, 232) : pal.textPrimary);
                    Gdiplus::SolidBrush pBg(pillBgC);
                    Gdiplus::Pen pBd(pillBdC, 1.0f);
                    FillRoundRect(g, pBg, x, y, pillW, h, h * 0.5f);
                    DrawRoundRect(g, pBd, x + 0.5f, y + 0.5f, pillW - 1.0f, h - 1.0f, h * 0.5f);
                    Gdiplus::SolidBrush tBr(pillTxtC);
                    g.DrawString(text, -1, &fMicro, Gdiplus::RectF(x + Sf(7.0f), y, pillW - Sf(10.0f), h), &sfLeft, &tBr);
                };
                RECT localRect{ 0, 0, pw, ph };
                DrawLivePreviewStage(g, localRect, {}, drawBadge);
            }
            BitBlt(hdc, pr.left, pr.top, pw, ph, memDC, 0, 0, SRCCOPY);
            SelectObject(memDC, oldBmp);
            DeleteObject(memBmp);
            DeleteDC(memDC);
            return;
        }
    }

    PaintCanvas(hdc, W, H);
}

void SettingsUI::PaintCanvas(HDC hdc, int W, int H, const TextAudit& audit) {
    if (W <= 0 || H <= 0) return;

    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, W, H);
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

    {
        Gdiplus::Graphics g(memDC);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

        const Palette pal = MakePalette(darkMode_, systemAccent_);
        const ThemeColors liveTheme = currentCfg_.ResolveTheme();
        const int engineMode = (!currentCfg_.gpuAcceleration) ? 0 : (currentCfg_.cpuRendering ? 1 : 2);

        Gdiplus::FontFamily ff(PreferredUiFontFamily());
        Gdiplus::Font fPageTitle(&ff, Sf(16.5f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fBrand(&ff, Sf(13.0f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fCardTitle(&ff, Sf(13.5f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fBody(&ff, Sf(12.5f), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font fBodyBold(&ff, Sf(12.5f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fSmall(&ff, Sf(11.5f), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font fMicro(&ff, Sf(10.5f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::FontFamily ffMono(PreferredMonoFontFamily());
        Gdiplus::Font fMono(&ffMono, Sf(11.8f), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

        Gdiplus::SolidBrush brPrimary(pal.textPrimary);
        Gdiplus::SolidBrush brSecondary(pal.textSecondary);
        Gdiplus::SolidBrush brMuted(pal.textMuted);
        Gdiplus::SolidBrush brAccent(pal.accent);

        Gdiplus::StringFormat sfLeft;
        sfLeft.SetAlignment(Gdiplus::StringAlignmentNear);
        sfLeft.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        sfLeft.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
        sfLeft.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

        Gdiplus::StringFormat sfCenter;
        sfCenter.SetAlignment(Gdiplus::StringAlignmentCenter);
        sfCenter.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        sfCenter.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

        Gdiplus::StringFormat sfRight;
        sfRight.SetAlignment(Gdiplus::StringAlignmentFar);
        sfRight.SetLineAlignment(Gdiplus::StringAlignmentCenter);
        sfRight.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);

        auto drawText = [&](const wchar_t* text, INT len, const Gdiplus::Font* font,
                            const Gdiplus::RectF& rect, const Gdiplus::StringFormat* format,
                            const Gdiplus::Brush* brush) {
            if (!text || !*text || rect.Width <= 0 || rect.Height <= 0) return;
            Gdiplus::StringFormat fmt(format);
            fmt.SetTrimming(Gdiplus::StringTrimmingNone);
            const INT count = len < 0 ? static_cast<INT>(wcslen(text)) : len;
            Gdiplus::FontFamily family;
            font->GetFamily(&family);
            const float size = font->GetSize();
            const auto flags = format->GetFormatFlags();
            for (float pt = size; pt >= std::min(size, Sf(9.0f)) - 0.1f; pt -= 0.5f) {
                Gdiplus::Font candidate(&family, pt, font->GetStyle(), font->GetUnit());
                for (int wrap = 0; wrap <= 1; ++wrap) {
                    fmt.SetFormatFlags(wrap ? ((flags & ~Gdiplus::StringFormatFlagsNoWrap) | Gdiplus::StringFormatFlagsLineLimit) : (flags | Gdiplus::StringFormatFlagsNoWrap));
                    Gdiplus::RectF measured;
                    INT fitted = 0, lines = 0;
                    // Measure against an unconstrained height (and width for a single line).
                    // Measuring inside the destination rect itself can report clipped bounds.
                    Gdiplus::RectF probe(0.0f, 0.0f, wrap ? rect.Width : 16384.0f, 16384.0f);
                    g.MeasureString(text, count, &candidate, probe, &fmt, &measured, &fitted, &lines);
                    if (fitted >= count && measured.Width <= rect.Width - 1.0f && measured.Height <= rect.Height + 0.5f) {
                        if (audit) {
                            Gdiplus::RectF bounds{};
                            INT actualFit = 0, actualLines = 0;
                            auto status = g.MeasureString(text, count, &candidate, rect, &fmt,
                                                          &bounds, &actualFit, &actualLines);
                            audit(std::wstring_view(text, count),
                                  {bounds.X, bounds.Y, bounds.Width, bounds.Height},
                                  status == Gdiplus::Ok && actualFit >= count &&
                                  bounds.Width > 0 && bounds.Height > 0);
                        }
                        g.DrawString(text, count, &candidate, rect, &fmt, brush);
                        return;
                    }
                }
            }
            if (audit) audit(std::wstring_view(text, count), {rect.X, rect.Y, rect.Width, rect.Height}, false);
            // Keep a readable minimum size and wrap long community translations; the control has a full tooltip.
            Gdiplus::Font minimum(&family, std::min(size, Sf(9.0f)), font->GetStyle(), font->GetUnit());
            fmt.SetFormatFlags(flags & ~Gdiplus::StringFormatFlagsNoWrap);
            g.DrawString(text, count, &minimum, rect, &fmt, brush);
        };

        // 1. Background split: Left Navigation Rail + Right Canvas
        Gdiplus::SolidBrush canvasBr(pal.canvasBg);
        g.FillRectangle(&canvasBr, 0, 0, W, H);
        Gdiplus::SolidBrush railBr(pal.railBg);
        g.FillRectangle(&railBr, 0, 0, S(kRailWDip) - 1, H);
        Gdiplus::Pen divPen(pal.railDivider, 1.0f);
        g.DrawLine(&divPen, static_cast<float>(S(kRailWDip)), 0.0f, static_cast<float>(S(kRailWDip)), static_cast<float>(H));

        // 2. Left Rail Branding (harmonious emblem matching Dark/Light theme + version pill)
        {
            float bx = Sf(16.0f), by = Sf(20.0f), bsz = Sf(32.0f);
            Gdiplus::SolidBrush embBg(darkMode_ ? Gdiplus::Color(255, 20, 20, 24) : pal.previewBg);
            FillRoundRect(g, embBg, bx, by, bsz, bsz, Sf(8.0f));
            Gdiplus::Pen embRim(pal.accentBorder, Sf(1.0f));
            DrawRoundRect(g, embRim, bx + 0.5f, by + 0.5f, bsz - 1.0f, bsz - 1.0f, Sf(8.0f));
            if (cursorPreviews_[0]) {
                g.DrawImage(cursorPreviews_[0].get(),
                    Gdiplus::RectF(bx + Sf(1.0f), by + Sf(1.0f), bsz - Sf(2.0f), bsz - Sf(2.0f)));
            }

            drawText(L"FluidCursor", -1, &fBrand,
                Gdiplus::RectF(Sf(56.0f), Sf(18.0f), Sf(106.0f), Sf(20.0f)), &sfLeft, &brPrimary);

            Gdiplus::SolidBrush vBg(pal.tileBg);
            Gdiplus::Pen vBd(pal.cardBorder, 1.0f);
            FillRoundRect(g, vBg, Sf(56.0f), Sf(39.0f), Sf(46.0f), Sf(16.0f), Sf(8.0f));
            DrawRoundRect(g, vBd, Sf(56.0f) + 0.5f, Sf(39.0f) + 0.5f, Sf(46.0f) - 1.0f, Sf(16.0f) - 1.0f, Sf(8.0f));
            std::wstring vTxt = std::wstring(L"v") + kAppVersionW;
            drawText(vTxt.c_str(), -1, &fMicro,
                Gdiplus::RectF(Sf(56.0f), Sf(39.0f), Sf(46.0f), Sf(16.0f)), &sfCenter, &brSecondary);
        }

        const int utilityStep = 28 + std::clamp(clientHDip_ - 420, 0, 220) / 18;
        const float dividerY = static_cast<float>(S(clientHDip_ - 14 - 5 * utilityStep));
        g.DrawLine(&divPen, Sf(16.0f), dividerY, Sf(156.0f), dividerY);
        // 4. Right Content Area: Clip to right viewport & apply vertical scroll offset
        const float syOff = -static_cast<float>(contentScrollY_);
        Gdiplus::GraphicsState rightClipState = g.Save();
        g.SetClip(Gdiplus::Rect(S(kRailWDip), 0, std::max(0, W - S(kRailWDip)), H));

        auto drawCardShell = [&](int x, int y, int w, int h, const wchar_t* title, const wchar_t* rightHint = nullptr) {
            const float fy = Sf(static_cast<float>(y)) + syOff;
            const float fh = Sf(static_cast<float>(h));
            if (fy + fh < 0.0f || fy > static_cast<float>(H)) return;
            Gdiplus::SolidBrush cBr(pal.cardBg);
            Gdiplus::Pen cPen(pal.cardBorder, 1.0f);
            FillRoundRect(g, cBr, Sf(static_cast<float>(x)), fy,
                          Sf(static_cast<float>(w)), fh, Sf(10.0f));
            DrawRoundRect(g, cPen, Sf(static_cast<float>(x)) + 0.5f, fy + 0.5f,
                          Sf(static_cast<float>(w)) - 1.0f, fh - 1.0f, Sf(10.0f));
            if (title && *title) {
                drawText(title, -1, &fCardTitle,
                    Gdiplus::RectF(Sf(static_cast<float>(x + 14)), fy + Sf(10.0f),
                                   Sf(222.0f), Sf(22.0f)), &sfLeft, &brPrimary);
            }
            if (rightHint && *rightHint) {
                drawText(rightHint, -1, &fSmall,
                    Gdiplus::RectF(Sf(static_cast<float>(x + 242)), fy + Sf(11.0f),
                                   Sf(static_cast<float>(w - 256)), Sf(20.0f)), &sfRight, &brMuted);
            }
        };

        auto drawPreviewBadge = [&](const wchar_t* text, float x, float y, float w, float h, bool active) {
            if (!text || !*text) return;
            Gdiplus::RectF measured{};
            g.MeasureString(text, -1, &fMicro, Gdiplus::RectF(0, 0, w, h), &sfLeft, &measured);
            const float pillW = std::clamp(measured.Width + Sf(14.0f), Sf(44.0f), w);
            const Gdiplus::Color pillBgC = darkMode_
                ? (active ? Gdiplus::Color(220, 22, 22, 27) : Gdiplus::Color(190, 20, 20, 24))
                : (active ? Gdiplus::Color(242, 255, 255, 255) : Gdiplus::Color(228, 250, 251, 254));
            const Gdiplus::Color pillBdC = active ? pal.accentBorder
                : (darkMode_ ? Gdiplus::Color(120, 86, 86, 98) : Gdiplus::Color(185, 196, 204, 218));
            const Gdiplus::Color pillTxtC = active ? pal.accent
                : (darkMode_ ? Gdiplus::Color(232, 224, 224, 232) : pal.textPrimary);
            Gdiplus::SolidBrush pBg(pillBgC);
            Gdiplus::Pen pBd(pillBdC, 1.0f);
            FillRoundRect(g, pBg, x, y, pillW, h, h * 0.5f);
            DrawRoundRect(g, pBd, x + 0.5f, y + 0.5f, pillW - 1.0f, h - 1.0f, h * 0.5f);
            Gdiplus::SolidBrush tBr(pillTxtC);
            drawText(text, -1, &fMicro, Gdiplus::RectF(x + Sf(7.0f), y, pillW - Sf(10.0f), h), &sfLeft, &tBr);
        };

        // Clean RustFiles/Argus Page Header: bold Page Title + subtle live save indicator on left
        drawText(fc::i18n::Tr(kPageNames[activeTab_]), -1, &fPageTitle,
                 Gdiplus::RectF(Sf(192.0f), Sf(12.0f), Sf(114.0f), Sf(32.0f)), &sfLeft, &brPrimary);

        const bool showSaveBanner = (configSaveFailed_ || configAutoSavePaused_);
        if (showSaveBanner) {
            const float bx = Sf(190.0f), by = Sf(54.0f), bw = Sf(420.0f), bh = Sf(28.0f);
            Gdiplus::SolidBrush bBg(Gdiplus::Color(38, 245, 158, 11));
            Gdiplus::Pen bBd(Gdiplus::Color(150, 245, 158, 11), 1.0f);
            FillRoundRect(g, bBg, bx, by, bw, bh, Sf(7.0f));
            DrawRoundRect(g, bBd, bx + 0.5f, by + 0.5f, bw - 1.0f, bh - 1.0f, Sf(7.0f));
            Gdiplus::SolidBrush warnBr(darkMode_ ? Gdiplus::Color(255, 251, 191, 74) : Gdiplus::Color(255, 137, 77, 8));
            const wchar_t* warnMsg = configAutoSavePaused_
                ? fc::i18n::Tr(L"config.json invalid · Auto-save paused")
                : fc::i18n::Tr(L"Applied locally · Failed to save");
            drawText(warnMsg, -1, &fSmall,
                Gdiplus::RectF(bx + Sf(10.0f), by, bw - Sf(20.0f), bh), &sfLeft, &warnBr);
        }

        if (!showSaveBanner) {
            const bool editing = activeSliderId_ >= 0 || inlineEditHwnd_;
            const Gdiplus::Color warnC = darkMode_ ? Gdiplus::Color(255, 251, 191, 74) : Gdiplus::Color(255, 180, 96, 8);
            const Gdiplus::Color dotC = hasUnsavedChanges_ ? warnC : (editing ? pal.accent : pal.success);
            Gdiplus::SolidBrush dotBr(dotC);
            const float dotR = Sf(3.0f);
            g.FillEllipse(&dotBr, Sf(314.0f) - dotR, Sf(28.0f) - dotR, dotR * 2.0f, dotR * 2.0f);
            Gdiplus::SolidBrush state(hasUnsavedChanges_ ? warnC : (editing ? pal.textSecondary : pal.textMuted));
            const wchar_t* statusLbl = hasUnsavedChanges_ ? L"Unsaved"
                : editing ? L"Previewing"
                : (currentCfg_.autoSaveConfig ? L"Auto-save" : L"Saved");
            drawText(fc::i18n::Tr(statusLbl), -1, &fSmall,
                     Gdiplus::RectF(Sf(322.0f), Sf(12.0f), Sf(90.0f), Sf(32.0f)), &sfLeft, &state);
        }
        if (activeTab_ <= MotionPage) DrawLivePreviewStage(g, LivePreviewStageRect(), audit, drawPreviewBadge);
        const Gdiplus::Rect viewport(S(kRailWDip), scrollTopPx_, std::max(0, W - S(kRailWDip)), std::max(0, H - scrollTopPx_));
        g.SetClip(viewport);
        for (const auto& s : sections_) {
            drawCardShell(190, s.top, 532, s.height, s.title ? fc::i18n::Tr(s.title) : nullptr,
                          s.hint ? fc::i18n::Tr(s.hint) : nullptr);
        }
        if (activeTab_ == PointerPage) {
            const float y = Sf(static_cast<float>(sections_[0].top + 106)) + syOff;
            if (currentCfg_.cursorStyle == CursorStyle::CustomSkin) {
                std::wstring name = std::filesystem::path(Utf8ToWide(currentCfg_.customSkinPath)).filename().wstring();
                if (name.empty()) name = fc::i18n::Tr(L"No skin file selected");
                drawText(name.c_str(), -1, &fBody, Gdiplus::RectF(Sf(204), y, Sf(350), Sf(28)), &sfLeft, &brSecondary);
            } else if (currentCfg_.cursorStyle == CursorStyle::Native) {
                drawText(fc::i18n::Tr(L"Native pointer appearance is controlled by Windows"), -1, &fBody,
                         Gdiplus::RectF(Sf(204), y, Sf(504), Sf(28)), &sfLeft, &brSecondary);
            }
        } else if (activeTab_ == SystemPage) {
            drawText(fc::i18n::Tr(L"Interface theme"), -1, &fSmall,
                Gdiplus::RectF(Sf(204), Sf(static_cast<float>(sections_[0].top + 165)) + syOff,
                               Sf(504), Sf(18)), &sfLeft, &brSecondary);
            const bool risk = currentCfg_.hideTrayIcon &&
                (!currentCfg_.enableHotkeys || hotkeyConflict_[1]);
            const bool conflict = currentCfg_.enableHotkeys && (hotkeyConflict_[0] || hotkeyConflict_[1]);
            const wchar_t* help = risk ? L"Run FluidCursor.exe again to reopen Settings" :
                conflict ? L"Hotkey conflict: already used by another app (click to change)" : L"Click a shortcut to change it";
            Gdiplus::SolidBrush helpBr(risk || conflict ? (darkMode_ ? Gdiplus::Color(255, 251, 191, 74)
                : Gdiplus::Color(255, 137, 77, 8)) : pal.textSecondary);
            if (risk || currentCfg_.enableHotkeys) {
                drawText(fc::i18n::Tr(help), -1, &fSmall,
                    Gdiplus::RectF(Sf(204), Sf(static_cast<float>(sections_[1].top + 143)) + syOff,
                                   Sf(504), Sf(22)), &sfLeft, &helpBr);
            }
        } else if (activeTab_ == RenderingPage) {
            // Live self-explanatory Hardware Pointer status line inside Card 2
            {
                const wchar_t* hwLine = nullptr;
                bool hwActiveGreen = false;
                if (currentCfg_.cursorStyle == CursorStyle::Native) {
                    hwLine = fc::i18n::Tr(L"Active: Native Windows pointer (trails via overlay)");
                } else if (currentCfg_.cursorStyle == CursorStyle::CustomSkin) {
                    hwLine = fc::i18n::Tr(L"Active: Software pointer · Custom skin requires overlay");
                } else if (currentCfg_.invertMode == InvertMode::Color) {
                    hwLine = fc::i18n::Tr(L"Active: Software pointer · Color invert reads backdrop");
                } else if (currentCfg_.invertMode == InvertMode::BW) {
                    hwLine = fc::i18n::Tr(L"Active: Software pointer · B&W invert reads backdrop");
                } else if (currentCfg_.rainbowCursor) {
                    hwLine = fc::i18n::Tr(L"Active: Software pointer · Rainbow mode uses SDF shader");
                } else if (hwStatus_ == HwPointerStatus::HardwareRemote) {
                    hwLine = fc::i18n::Tr(L"Active: 0ms hardware pointer (remote session detected)");
                    hwActiveGreen = true;
                } else if (hwStatus_ == HwPointerStatus::HardwareLocal) {
                    hwLine = fc::i18n::Tr(L"Active: 0ms hardware pointer (trails via overlay)");
                    hwActiveGreen = true;
                } else if (currentCfg_.hardwareCursorMode || hwStatus_ == HwPointerStatus::SoftwareFallback) {
                    hwLine = fc::i18n::Tr(L"Hardware pointer inactive");
                } else {
                    hwLine = fc::i18n::Tr(L"Active: Software SDF pointer (hardware mode off)");
                }
                Gdiplus::SolidBrush hwTxtBr(hwActiveGreen ? pal.success : pal.textSecondary);
                drawText(hwLine, -1, &fSmall,
                    Gdiplus::RectF(Sf(204), Sf(static_cast<float>(sections_[1].top + 39)) + syOff,
                                   Sf(504), Sf(24)), &sfLeft, &hwTxtBr);
            }

            const float c4y = Sf(static_cast<float>(sections_[2].top)) + syOff;
            drawText(fc::i18n::Tr(L"System UI overlay (UIAccess)"), -1, &fCardTitle,
                Gdiplus::RectF(Sf(206.0f), c4y + Sf(12.0f), Sf(274.0f), Sf(20.0f)), &sfLeft, &brPrimary);
            {
                Gdiplus::SolidBrush stBg(currentUIAccess_ ? pal.successSoft : pal.tileBg);
                Gdiplus::SolidBrush stTxt(currentUIAccess_ ? pal.success : pal.textMuted);
                FillRoundRect(g, stBg, Sf(486.0f), c4y + Sf(13.0f), Sf(88.0f), Sf(19.0f), Sf(9.5f));
                drawText(currentUIAccess_ ? fc::i18n::Tr(L"Enabled") : fc::i18n::Tr(L"Disabled"), -1, &fMicro,
                    Gdiplus::RectF(Sf(486.0f), c4y + Sf(13.0f), Sf(88.0f), Sf(19.0f)), &sfCenter, &stTxt);
            }
            drawText(fc::i18n::Tr(L"Draw over Start, volume controls and IME windows"), -1, &fSmall,
                Gdiplus::RectF(Sf(206.0f), c4y + Sf(39.0f), Sf(372.0f), Sf(20.0f)), &sfLeft, &brSecondary);
            drawText(fc::i18n::Tr(L"Uses a locally trusted self-signed certificate; no extra service"), -1, &fSmall,
                Gdiplus::RectF(Sf(206.0f), c4y + Sf(61.0f), Sf(372.0f), Sf(22.0f)), &sfLeft, &brMuted);
        }

        // Restore full-canvas clip before rail items, then re-clip right-pane items per item
        g.Restore(rightClipState);

        // 5. Render Interactive HitItems
        auto toggleValue = [&](int tid) -> bool {
            switch (tid) {
            case TGL_SPEED_COLORS: return currentCfg_.speedColors;
            case TGL_SLASH_EFFECT: return currentCfg_.slashEffect;
            case TGL_SPARKS:       return currentCfg_.sparkParticles;
            case TGL_PHYSICS_BLUR: return currentCfg_.physicsMotionBlur;
            case TGL_CLICK_PULSE:  return currentCfg_.clickPulse;
            case TGL_SHAKE_LOCATE: return currentCfg_.shakeToLocate;
            case TGL_HW_CURSOR:    return currentCfg_.hardwareCursorMode;
            case TGL_AUTO_REMOTE:  return currentCfg_.autoHardwareCursorInRemote;
            case TGL_FULLSCREEN:   return currentCfg_.pauseInFullscreen;
            case TGL_EXCLUDE_CAP:  return currentCfg_.excludeFromCapture;
            case TGL_HOTKEYS:      return currentCfg_.enableHotkeys;
            case TGL_AUTOSTART:    return currentAutoStart_;
            case TGL_HIDE_TRAY:    return currentCfg_.hideTrayIcon;
            case TGL_ENABLE_TRAIL: return currentCfg_.enableTrail;
            case TGL_ENABLE_MORPH: return currentCfg_.enableMorph;
            case TGL_BREATHING:      return currentCfg_.breathingEffect;
            case TGL_CAPSLOCK_OSD:   return currentCfg_.capsLockIndicator;
            case TGL_AUTO_SAVE:      return currentCfg_.autoSaveConfig;
            default: return false;
            }
        };

        auto toggleLabel = [&](int tid) -> const wchar_t* {
            switch (tid) {
            case TGL_SPEED_COLORS: return fc::i18n::Tr(L"Speed colors");
            case TGL_SLASH_EFFECT: return fc::i18n::Tr(L"Speed slash");
            case TGL_SPARKS:       return fc::i18n::Tr(L"Spark particles");
            case TGL_PHYSICS_BLUR: return fc::i18n::Tr(L"Motion blur");
            case TGL_CLICK_PULSE:  return fc::i18n::Tr(L"Click glow pulse");
            case TGL_SHAKE_LOCATE: return fc::i18n::Tr(L"Shake to locate");
            case TGL_HW_CURSOR:    return fc::i18n::Tr(L"Hardware pointer throughout (overlay trail only)");
            case TGL_AUTO_REMOTE:  return fc::i18n::Tr(L"Auto hardware pointer in remote sessions (Parsec/RDP)");
            case TGL_FULLSCREEN:   return fc::i18n::Tr(L"Pause in fullscreen");
            case TGL_EXCLUDE_CAP:  return fc::i18n::Tr(L"Hide pointer in captures");
            case TGL_HOTKEYS:      return fc::i18n::Tr(L"Enable global hotkeys");
            case TGL_AUTOSTART:    return fc::i18n::Tr(L"Start with Windows");
            case TGL_HIDE_TRAY:    return fc::i18n::Tr(L"Hide tray icon");
            case TGL_ENABLE_TRAIL: return fc::i18n::Tr(L"Enable fluid trail");
            case TGL_ENABLE_MORPH: return fc::i18n::Tr(L"Enable move morph");
            case TGL_BREATHING:      return fc::i18n::Tr(L"Breathing glow");
            case TGL_CAPSLOCK_OSD:   return fc::i18n::Tr(L"CapsLock indicator");
            case TGL_AUTO_SAVE:      return fc::i18n::Tr(L"Auto-save settings");
            default: return L"";
            }
        };

        for (size_t idx = 0; idx < hitItems_.size(); ++idx) {
            const auto& item = hitItems_[idx];
            const bool isHover = (static_cast<int>(idx) == hoverIndex_);
            const bool isFocused = (focusKind_ == item.kind && focusId_ == item.id);
            const float x = static_cast<float>(item.rect.left);
            const float y = static_cast<float>(item.rect.top);
            const float w = static_cast<float>(item.rect.right - item.rect.left);
            const float h = static_cast<float>(item.rect.bottom - item.rect.top);
            if (y + h < 0.0f || y > static_cast<float>(H)) continue;

            Gdiplus::GraphicsState itemClip = g.Save();
            if (item.scrolls) g.SetClip(viewport);

            switch (item.kind) {
            case HitKind::MasterToggle: {
                Gdiplus::SolidBrush bg(isHover ? pal.tileHover : pal.cardBg);
                Gdiplus::Pen bd(isHover ? pal.tileBorder : pal.cardBorder, 1.0f);
                FillRoundRect(g, bg, x, y, w, h, Sf(8.0f));
                DrawRoundRect(g, bd, x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, Sf(8.0f));
                drawText(fc::i18n::Tr(L"Effects"), -1, &fBodyBold,
                    Gdiplus::RectF(x + Sf(12.0f), y, w - Sf(58.0f), h), &sfLeft, &brPrimary);
                DrawPillToggle(g, x + w - Sf(46.0f), y + (h - Sf(20.0f)) * 0.5f, Sf(36.0f), Sf(20.0f),
                               currentEnabled_, isHover, pal);
                break;
            }

            case HitKind::NavTab: {
                // Iconic RustFiles + Argus Fluent 2 navigation item: quiet neutral pill + 3px rounded left accent bar
                const bool sel = (item.id == activeTab_);
                if (sel || isHover) {
                    Gdiplus::SolidBrush bg(sel ? pal.tileHover : pal.tileBg);
                    FillRoundRect(g, bg, x, y, w, h, Sf(6.0f));
                }
                if (sel) {
                    Gdiplus::SolidBrush bar(pal.accent);
                    FillRoundRect(g, bar, x + Sf(2.0f), y + Sf(8.0f), Sf(3.0f), h - Sf(16.0f), Sf(1.5f));
                }
                Gdiplus::Color ic = sel ? pal.accent : (isHover ? pal.textPrimary : pal.textSecondary);
                DrawNavIcon(g, item.id, x + Sf(22.0f), y + h * 0.5f, Sf(15.5f), ic);
                Gdiplus::SolidBrush tBr(sel ? pal.textPrimary : (isHover ? pal.textPrimary : pal.textSecondary));
                drawText(fc::i18n::Tr(kPageNames[item.id]), -1, sel ? &fBodyBold : &fBody,
                    Gdiplus::RectF(x + Sf(38.0f), y, w - Sf(44.0f), h), &sfLeft, &tBr);
                break;
            }

            case HitKind::CursorTile:
            case HitKind::TrailTile: {
                const bool isCursor = (item.kind == HitKind::CursorTile);

                const bool sel = isCursor
                    ? (static_cast<int>(currentCfg_.cursorStyle) == item.id)
                    : (static_cast<int>(currentCfg_.trailStyle) == item.id);

                const float labelH = Sf(16.0f);
                const float imgH = std::max(Sf(24.0f), h - labelH - Sf(2.0f));

                Gdiplus::SolidBrush stageBr(pal.previewBg);
                FillRoundRect(g, stageBr, x, y, w, h, Sf(9.0f));
                if (sel) {
                    Gdiplus::SolidBrush glow(pal.accentSoft);
                    FillRoundRect(g, glow, x, y, w, h, Sf(9.0f));
                } else if (isHover) {
                    Gdiplus::SolidBrush hov(darkMode_ ? Gdiplus::Color(20, 255, 255, 255) : Gdiplus::Color(18, 15, 23, 42));
                    FillRoundRect(g, hov, x, y, w, h, Sf(9.0f));
                }

                Gdiplus::Bitmap* bmp = nullptr;
                if (isCursor) {
                    if (item.id >= 0 && item.id < 6) {
                        bmp = cursorPreviews_[static_cast<size_t>(item.id)].get();
                    } else if (item.id == static_cast<int>(CursorStyle::CustomSkin)) {
                        bmp = customSkinPreview_.get();
                    }
                } else {
                    bmp = trailPreviews_[static_cast<size_t>(item.id)].get();
                }

                if (bmp) {
                    Gdiplus::GraphicsPath clipP;
                    AddRoundRect(clipP, x + 1.0f, y + 1.0f, w - 2.0f, imgH, Sf(8.0f));
                    Gdiplus::GraphicsState st = g.Save();
                    g.SetClip(&clipP);
                    g.DrawImage(bmp, Gdiplus::RectF(x + 1.0f, y + 1.0f, w - 2.0f, imgH));
                    g.Restore(st);
                } else if (isCursor && item.id == static_cast<int>(CursorStyle::Native)) {
                    DrawNativeCursorGlyph(g, x + w * 0.5f, y + imgH * 0.52f, std::min(w, imgH) * 0.80f);
                } else if (isCursor && item.id == static_cast<int>(CursorStyle::CustomSkin)) {
                    DrawImportSkinGlyph(g, x + w * 0.5f, y + imgH * 0.52f, std::min(w, imgH) * 0.84f, pal.accent,
                                        darkMode_ ? Gdiplus::Color(225, 226, 232, 240) : pal.textSecondary);
                }

                // Short readable label under the graphic tile (adapts cleanly to both Dark & Light surfaces)
                const wchar_t* tileLbl = isCursor ? CursorShortLabel(item.id) : TrailShortLabel(item.id);
                const Gdiplus::Color lblColor = darkMode_
                    ? (sel ? pal.accent : Gdiplus::Color(235, 226, 226, 234))
                    : (sel ? pal.accent : pal.textPrimary);
                Gdiplus::SolidBrush lblBr(lblColor);
                drawText(tileLbl, -1, &fMicro,
                    Gdiplus::RectF(x + Sf(2.0f), y + imgH, w - Sf(4.0f), labelH), &sfCenter, &lblBr);

                Gdiplus::Pen bd(sel || isFocused ? pal.accentBorder : (isHover ? pal.tileBorder : pal.cardBorder),
                                sel || isFocused ? Sf(1.8f) : 1.0f);
                DrawRoundRect(g, bd, x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, Sf(9.0f));

                if (sel) {
                    float br2 = Sf(5.5f);
                    float bx = x + w - Sf(9.0f);
                    float by = y + Sf(9.0f);
                    Gdiplus::SolidBrush cBr(pal.accent);
                    g.FillEllipse(&cBr, bx - br2, by - br2, br2 * 2.0f, br2 * 2.0f);
                    Gdiplus::Pen chk(Gdiplus::Color(255, 255, 255, 255), Sf(1.4f));
                    chk.SetLineCap(Gdiplus::LineCapRound, Gdiplus::LineCapRound, Gdiplus::DashCapRound);
                    g.DrawLine(&chk, bx - Sf(2.6f), by + Sf(0.1f), bx - Sf(0.6f), by + Sf(2.1f));
                    g.DrawLine(&chk, bx - Sf(0.6f), by + Sf(2.1f), bx + Sf(2.8f), by - Sf(1.9f));
                }
                break;
            }

            case HitKind::ColorModeSeg: {
                const int activeMode =
                    (currentCfg_.invertMode == InvertMode::Color) ? 1 :
                    (currentCfg_.invertMode == InvertMode::BW)    ? 2 :
                    (currentCfg_.rainbowCursor)                   ? 3 : 0;
                const bool sel = (item.id == activeMode);
                Gdiplus::SolidBrush bg(sel ? pal.accentSoft : (isHover ? pal.tileHover : pal.tileBg));
                Gdiplus::Pen bd((sel || isFocused) ? pal.accentBorder : (isHover ? pal.tileBorder : pal.cardBorder),
                                sel ? Sf(1.4f) : 1.0f);
                FillRoundRect(g, bg, x, y, w, h, Sf(7.0f));
                DrawRoundRect(g, bd, x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, Sf(7.0f));
                const wchar_t* segLabels[4] = {
                    fc::i18n::Tr(L"Fixed color"),
                    fc::i18n::Tr(L"Color invert"),
                    fc::i18n::Tr(L"B&W invert"),
                    fc::i18n::Tr(L"Rainbow")
                };
                drawText(segLabels[item.id], -1, sel ? &fBodyBold : &fSmall,
                    Gdiplus::RectF(x + Sf(4.0f), y, w - Sf(8.0f), h), &sfCenter, sel ? &brAccent : &brPrimary);
                break;
            }

            case HitKind::CapsPosSeg: {
                const bool sel = (static_cast<int>(currentCfg_.capsLockIndicatorPos) == item.id);
                Gdiplus::SolidBrush bg(sel ? pal.accentSoft : (isHover ? pal.tileHover : pal.tileBg));
                Gdiplus::Pen bd((sel || isFocused) ? pal.accentBorder : (isHover ? pal.tileBorder : pal.cardBorder),
                                sel ? Sf(1.3f) : 1.0f);
                FillRoundRect(g, bg, x, y, w, h, Sf(6.0f));
                DrawRoundRect(g, bd, x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, Sf(6.0f));
                drawText(CapsLockPosDisplayName(static_cast<CapsLockPos>(item.id)), -1, sel ? &fMicro : &fSmall,
                    Gdiplus::RectF(x + Sf(4.0f), y, w - Sf(8.0f), h), &sfCenter, sel ? &brAccent : &brSecondary);
                break;
            }

            case HitKind::UiThemeSeg: {
                const bool sel = (static_cast<int>(currentCfg_.uiTheme) == item.id);
                Gdiplus::SolidBrush bg(sel ? pal.accentSoft : (isHover ? pal.tileHover : pal.tileBg));
                Gdiplus::Pen bd((sel || isFocused) ? pal.accentBorder : (isHover ? pal.tileBorder : pal.cardBorder),
                                sel ? Sf(1.3f) : 1.0f);
                FillRoundRect(g, bg, x, y, w, h, Sf(6.0f));
                DrawRoundRect(g, bd, x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, Sf(6.0f));
                drawText(UiThemeModeDisplayName(static_cast<UiThemeMode>(item.id)), -1, sel ? &fMicro : &fSmall,
                    Gdiplus::RectF(x + Sf(4.0f), y, w - Sf(8.0f), h), &sfCenter, sel ? &brAccent : &brSecondary);
                break;
            }

            case HitKind::ColorSwatch: {
                const bool isGradSwatch = (item.id == 2);
                const bool isShadowSwatch = (item.id == 4);
                const bool isClickSwatch = (item.id == 5);
                const bool gradOn = isGradSwatch && !currentCfg_.customGlowColor2Hex.empty();
                const bool customShadowOn = isShadowSwatch && !currentCfg_.customShadowHex.empty();
                const bool customClickOn = isClickSwatch && !currentCfg_.customClickColorHex.empty();
                Gdiplus::SolidBrush bg(isHover ? pal.tileHover : pal.tileBg);
                Gdiplus::Pen bd((gradOn || customShadowOn || customClickOn || isHover) ? pal.accentBorder : pal.tileBorder, 1.0f);
                FillRoundRect(g, bg, x, y, w, h, Sf(8.0f));
                DrawRoundRect(g, bd, x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, Sf(8.0f));

                const wchar_t* tag = (item.id == 0) ? fc::i18n::Tr(L"Pointer")
                                   : (item.id == 1) ? fc::i18n::Tr(L"Glow")
                                   : (item.id == 2) ? fc::i18n::Tr(L"Glow 2")
                                   : (item.id == 4) ? fc::i18n::Tr(L"Shadow")
                                   : (item.id == 5) ? fc::i18n::Tr(L"Click ripple")
                                                    : fc::i18n::Tr(L"Trail");
                std::string hexStr = (item.id == 0) ? currentCfg_.customColorHex
                                   : (item.id == 1) ? currentCfg_.customAccentHex
                                   : (item.id == 2) ? currentCfg_.customGlowColor2Hex
                                   : (item.id == 4) ? currentCfg_.customShadowHex
                                   : (item.id == 5) ? currentCfg_.customClickColorHex
                                                    : currentCfg_.customTrailHex;
                COLORREF cr = RGB(220, 228, 240);
                auto rgbaToCr = [](const ColorRGBA& c) -> COLORREF {
                    return RGB(
                        static_cast<BYTE>(std::clamp(std::lround(c.r * 255.0f), 0L, 255L)),
                        static_cast<BYTE>(std::clamp(std::lround(c.g * 255.0f), 0L, 255L)),
                        static_cast<BYTE>(std::clamp(std::lround(c.b * 255.0f), 0L, 255L)));
                };
                // The editor shows the stored color, including when contrast correction
                // adjusts its rendered rim. The swatch and color dialog must agree.
                const auto fallback = item.id == 0 ? liveTheme.arrowFill :
                                      item.id == 3 ? liveTheme.trailCore :
                                      item.id == 4 ? liveTheme.arrowShadow :
                                      item.id == 5 ? liveTheme.clickColor : liveTheme.arrowRim;
                cr = ConfigManager::ParseHexToColorRef(hexStr, rgbaToCr(fallback));
                hexStr = ConfigManager::ColorRefToHex(cr);
                const bool compactSw = (w < Sf(140.0f));
                const float d = compactSw ? Sf(18.0f) : Sf(22.0f);
                const float sx = x + (compactSw ? Sf(9.0f) : Sf(12.0f));
                const float sy = y + (h - d) * 0.5f;
                if (isGradSwatch && !gradOn) {
                    Gdiplus::Pen dashBd(pal.textMuted, Sf(1.2f));
                    dashBd.SetDashStyle(Gdiplus::DashStyleDash);
                    g.DrawEllipse(&dashBd, sx, sy, d, d);
                } else if (isGradSwatch && gradOn) {
                    COLORREF cr1 = ConfigManager::ParseHexToColorRef(currentCfg_.customAccentHex, RGB(71, 163, 250));
                    Gdiplus::LinearGradientBrush gradBr(
                        Gdiplus::PointF(sx, sy),
                        Gdiplus::PointF(sx + d, sy + d),
                        ColorRefToGp(cr1),
                        ColorRefToGp(cr));
                    g.FillEllipse(&gradBr, sx, sy, d, d);
                    Gdiplus::Pen swBd(Gdiplus::Color(160, 255, 255, 255), 1.0f);
                    g.DrawEllipse(&swBd, sx, sy, d, d);
                } else {
                    Gdiplus::SolidBrush swBr(ColorRefToGp(cr));
                    Gdiplus::Pen swBd(darkMode_ ? Gdiplus::Color(120, 255, 255, 255) : pal.tileBorder, 1.0f);
                    g.FillEllipse(&swBr, sx, sy, d, d);
                    g.DrawEllipse(&swBd, sx, sy, d, d);
                }

                const float textOff = compactSw ? Sf(34.0f) : Sf(44.0f);
                const float textX = x + textOff;
                const float textW = w - textOff - Sf(6.0f);
                const float mid = y + h * 0.5f;
                drawText(tag, -1, compactSw ? &fSmall : &fBody,
                    Gdiplus::RectF(textX, mid - Sf(17.5f), textW, Sf(17.0f)), &sfLeft, &brPrimary);
                const bool off = isGradSwatch && !gradOn;
                const bool autoSwatch = (isShadowSwatch && !customShadowOn) || (isClickSwatch && !customClickOn);
                const std::wstring value = off ? fc::i18n::Tr(L"Off")
                    : autoSwatch ? fc::i18n::Tr(L"Auto")
                    : Utf8ToWide(hexStr);
                drawText(value.c_str(), -1, (off || autoSwatch) ? &fSmall : &fMono,
                    Gdiplus::RectF(textX, mid + Sf(0.5f), textW, Sf(17.0f)), &sfLeft, (off || autoSwatch) ? &brMuted : &brSecondary);
                break;
            }

            case HitKind::MorphTile: {
                const MorphAnimStyle ms = (item.id == 0) ? MorphAnimStyle::Grow : MorphAnimStyle::Spin;
                const bool morphDim = !currentCfg_.enableMorph;
                const bool sel = currentCfg_.morphAnimation == ms;
                Gdiplus::SolidBrush bg(sel ? pal.accentSoft : (isHover ? pal.tileHover : pal.tileBg));
                Gdiplus::Pen bd(sel ? pal.accentBorder : (isHover ? pal.tileBorder : pal.cardBorder),
                                sel ? Sf(1.6f) : 1.0f);
                FillRoundRect(g, bg, x, y, w, h, Sf(9.0f));
                DrawRoundRect(g, bd, x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, Sf(9.0f));

                // Mini dark preview pill on left
                float bx = x + Sf(8.0f), by = y + Sf(7.0f), bw = Sf(32.0f), bh = h - Sf(14.0f);
                Gdiplus::SolidBrush pBg(pal.previewBg);
                FillRoundRect(g, pBg, bx, by, bw, bh, Sf(7.0f));
                DrawMorphIcon(g, ms, liveTheme, bx + bw * 0.5f, by + bh * 0.5f, Sf(22.0f));

                drawText(ms == MorphAnimStyle::Grow ? fc::i18n::Tr(L"Stretch (keep orientation)") : fc::i18n::Tr(L"Arc return"),
                    -1, sel ? &fBodyBold : &fBody,
                    Gdiplus::RectF(x + Sf(48.0f), y + Sf(6.0f), w - Sf(58.0f), Sf(18.0f)), &sfLeft,
                    morphDim ? &brMuted : &brPrimary);
                drawText(ms == MorphAnimStyle::Grow ? fc::i18n::Tr(L"Keep orientation | stretch along shape") : fc::i18n::Tr(L"Face movement | arc back"),
                    -1, &fSmall,
                    Gdiplus::RectF(x + Sf(48.0f), y + Sf(24.0f), w - Sf(58.0f), Sf(16.0f)), &sfLeft,
                    sel ? &brAccent : &brMuted);
                break;
            }

            case HitKind::ToggleSwitch: {
                const bool on = toggleValue(item.id);
                if (isHover || w < Sf(400)) {
                    Gdiplus::SolidBrush bg(isHover ? pal.tileHover : pal.tileBg);
                    FillRoundRect(g, bg, x, y, w, h, Sf(8.0f));
                }
                const float inset = w < Sf(400) ? Sf(10) : Sf(2);
                drawText(toggleLabel(item.id), -1, &fBody,
                    Gdiplus::RectF(x + inset, y, w - inset * 2 - Sf(40), h), &sfLeft, &brPrimary);
                DrawPillToggle(g, x + w - inset - Sf(34), y + (h - Sf(18)) * 0.5f, Sf(34), Sf(18),
                               on, isHover, pal);
                break;
            }

            case HitKind::Slider: {
                const SliderSpec& spec = kSliderSpecs[item.id];
                const ParamRange range = EffectiveRange(currentCfg_, item.id);
                const float val = GetSliderValue(currentCfg_, item.id);
                const float frac = std::clamp((val - range.minVal) / std::max(range.maxVal - range.minVal, 1e-4f), 0.0f, 1.0f);
                const bool active = (activeSliderId_ == item.id);

                if (isHover || active || isFocused) {
                    Gdiplus::SolidBrush rowBg(pal.tileBg);
                    FillRoundRect(g, rowBg, x - Sf(6.0f), y, w + Sf(12.0f), h, Sf(7.0f));
                }
                if (isFocused) {
                    Gdiplus::Pen fPen(pal.accentBorder, 1.0f);
                    DrawRoundRect(g, fPen, x - Sf(5.5f), y + 0.5f, w + Sf(11.0f), h - 1.0f, Sf(7.0f));
                }

                drawText(fc::i18n::Tr(spec.label), -1, &fBody,
                    Gdiplus::RectF(x + Sf(2.0f), y, Sf(148.0f), h), &sfLeft, &brPrimary);

                const float trX = x + Sf(156.0f);
                const float trW = w - Sf(246.0f);
                const float trH = Sf(4.0f);
                const float trY = y + (h - trH) * 0.5f;

                Gdiplus::SolidBrush trBg(pal.trackBg);
                FillRoundRect(g, trBg, trX, trY, trW, trH, trH * 0.5f);

                const float fillW = std::max(trH, trW * frac);
                Gdiplus::SolidBrush trFill(pal.accent);
                FillRoundRect(g, trFill, trX, trY, fillW, trH, trH * 0.5f);

                // Win11 Fluent 2 double-ring slider thumb
                const float thumbR = (active || isHover) ? Sf(7.4f) : Sf(6.4f);
                const float thumbX = trX + trW * frac;
                const float thumbY = y + h * 0.5f;
                Gdiplus::SolidBrush thOuter(darkMode_ ? Gdiplus::Color(255, 58, 58, 66) : Gdiplus::Color(255, 255, 255, 255));
                Gdiplus::Pen thRim(pal.tileBorder, 1.0f);
                Gdiplus::SolidBrush thInner(pal.accent);
                g.FillEllipse(&thOuter, thumbX - thumbR, thumbY - thumbR, thumbR * 2.0f, thumbR * 2.0f);
                g.DrawEllipse(&thRim, thumbX - thumbR, thumbY - thumbR, thumbR * 2.0f, thumbR * 2.0f);
                const float ir = (active || isHover) ? (thumbR * 0.58f) : (thumbR * 0.48f);
                g.FillEllipse(&thInner, thumbX - ir, thumbY - ir, ir * 2.0f, ir * 2.0f);

                if (editingSliderId_ != item.id) {
                    std::wstring vStr = FormatSliderValue(currentCfg_, item.id);
                    const float bx = x + w - Sf(80.0f);
                    const float by = y + Sf(2.0f);
                    const float bw = Sf(78.0f);
                    const float bh = h - Sf(4.0f);
                    Gdiplus::SolidBrush badgeBg(active ? pal.accentSoft : pal.tileBg);
                    FillRoundRect(g, badgeBg, bx, by, bw, bh, Sf(6.0f));
                    Gdiplus::Pen badgeBd(active ? pal.accentBorder : (isHover ? pal.tileBorder : pal.cardBorder), 1.0f);
                    DrawRoundRect(g, badgeBd, bx + 0.5f, by + 0.5f, bw - 1.0f, bh - 1.0f, Sf(6.0f));
                    drawText(vStr.c_str(), -1, &fMono,
                        Gdiplus::RectF(bx, by, bw, bh), &sfCenter,
                        active ? &brAccent : &brSecondary);
                }
                break;
            }

            case HitKind::EngineCard: {
                const bool sel = (engineMode == item.id);
                Gdiplus::SolidBrush bg(sel ? pal.accentSoft : (isHover ? pal.tileHover : pal.tileBg));
                Gdiplus::Pen bd(sel ? pal.accentBorder : (isHover ? pal.tileBorder : pal.cardBorder),
                                sel ? Sf(1.6f) : 1.0f);
                FillRoundRect(g, bg, x, y, w, h, Sf(10.0f));
                DrawRoundRect(g, bd, x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, Sf(10.0f));

                const wchar_t* titles[3] = { fc::i18n::Tr(L"CPU only"), fc::i18n::Tr(L"CPU+GPU"), fc::i18n::Tr(L"GPU first") };
                const wchar_t* stat1[3]  = { fc::i18n::Tr(L"About 5 MB | no VRAM"), fc::i18n::Tr(L"4K | 11 MB VRAM"), fc::i18n::Tr(L"Lowest CPU load") };
                const wchar_t* stat2[3]  = { fc::i18n::Tr(L"No GPU driver loaded"), fc::i18n::Tr(L"Shared tiles | fallback"), fc::i18n::Tr(L"CPU fallback under load") };

                drawText(titles[item.id], -1, &fBodyBold,
                    Gdiplus::RectF(x + Sf(12.0f), y + Sf(12.0f), w - Sf(24.0f), Sf(20.0f)), &sfLeft, &brPrimary);
                if (item.id == 1) {
                    Gdiplus::SolidBrush recBg(pal.accent);
                    FillRoundRect(g, recBg, x + w - Sf(40.0f), y + Sf(12.0f), Sf(30.0f), Sf(16.0f), Sf(8.0f));
                    Gdiplus::SolidBrush recTxt(Gdiplus::Color(255, 12, 18, 28));
                    drawText(fc::i18n::Tr(L"Best"), -1, &fMicro,
                        Gdiplus::RectF(x + w - Sf(40.0f), y + Sf(12.0f), Sf(30.0f), Sf(16.0f)), &sfCenter, &recTxt);
                }
                drawText(stat1[item.id], -1, &fSmall,
                    Gdiplus::RectF(x + Sf(12.0f), y + Sf(38.0f), w - Sf(24.0f), Sf(18.0f)), &sfLeft,
                    sel ? &brAccent : &brSecondary);
                drawText(stat2[item.id], -1, &fSmall,
                    Gdiplus::RectF(x + Sf(12.0f), y + Sf(54.0f), w - Sf(24.0f), Sf(18.0f)), &sfLeft, &brMuted);
                break;
            }

            case HitKind::HotkeyPill: {
                const bool capturing = (capturingHotkeyId_ == item.id);
                const bool conflicted = !capturing && currentCfg_.enableHotkeys && hotkeyConflict_[item.id];
                const Gdiplus::Color warnColor(255, 232, 140, 48);
                Gdiplus::SolidBrush bg(capturing ? pal.accentSoft : (isHover ? pal.tileHover : pal.tileBg));
                Gdiplus::Pen bd(capturing ? pal.accentBorder : (conflicted ? warnColor : (isHover ? pal.tileBorder : pal.cardBorder)),
                                (capturing || conflicted) ? Sf(1.5f) : 1.0f);
                FillRoundRect(g, bg, x, y, w, h, Sf(8.0f));
                DrawRoundRect(g, bd, x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, Sf(8.0f));

                const wchar_t* lbl = (item.id == 0) ? fc::i18n::Tr(L"Toggle hotkey") : fc::i18n::Tr(L"Settings hotkey");
                const float badgeW = Sf(224.0f);
                drawText(lbl, -1, &fBody,
                    Gdiplus::RectF(x + Sf(12), y, w - badgeW - Sf(28), h), &sfLeft, &brPrimary);
                const float badgeH = h - Sf(10.0f);
                const float bx = x + w - badgeW - Sf(8.0f);
                const float by = y + Sf(5.0f);
                Gdiplus::SolidBrush bBg(capturing ? pal.accent : pal.cardBg);
                Gdiplus::Pen bBd(capturing ? pal.accent : (conflicted ? warnColor : pal.tileBorder), 1.0f);
                FillRoundRect(g, bBg, bx, by, badgeW, badgeH, Sf(6.0f));
                DrawRoundRect(g, bBd, bx + 0.5f, by + 0.5f, badgeW - 1.0f, badgeH - 1.0f, Sf(6.0f));

                std::wstring keyTxt = capturing
                    ? std::wstring(fc::i18n::Tr(L"Press keys..."))
                    : ((conflicted ? L"! " : L"") + Utf8ToWide(item.id == 0 ? currentCfg_.toggleHotkey : currentCfg_.settingsHotkey));
                Gdiplus::SolidBrush kBr(capturing ? Gdiplus::Color(255, 12, 18, 28) : (conflicted ? warnColor : pal.accent));
                drawText(keyTxt.c_str(), -1, capturing ? &fMicro : &fMono,
                    Gdiplus::RectF(bx + Sf(4.0f), by, badgeW - Sf(8.0f), badgeH), &sfCenter, &kBr);
                break;
            }

            case HitKind::ActionButton: {
                const bool isPrimary = (item.id == ACT_UIACCESS);
                if (item.id == ACT_LANGUAGE) {
                    Gdiplus::SolidBrush bg(languagePopupOpen_ ? pal.tileHover : pal.tileBg);
                    FillRoundRect(g, bg, x, y, w, h, Sf(8.0f));
                    Gdiplus::Pen bd(languagePopupOpen_ ? pal.accentBorder : pal.tileBorder, 1.0f);
                    DrawRoundRect(g, bd, x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, Sf(8.0f));
                    const wchar_t* label = fc::i18n::Tr(L"Language");
                    Gdiplus::SolidBrush tBr(languagePopupOpen_ || isHover ? pal.textPrimary : pal.textSecondary);
                    drawText(label, -1, &fBody, Gdiplus::RectF(x + Sf(12.0f), y, w - Sf(52.0f), h), &sfLeft, &tBr);
                    Gdiplus::Pen arrow(languagePopupOpen_ ? pal.accent : pal.textSecondary, Sf(1.7f));
                    arrow.SetLineCap(Gdiplus::LineCapRound, Gdiplus::LineCapRound, Gdiplus::DashCapRound);
                    arrow.SetLineJoin(Gdiplus::LineJoinRound);
                    const float cy = y + h * 0.5f;
                    const float tailX = x + w - Sf(20.0f);
                    const float tipX = x + w - Sf(6.0f);
                    Gdiplus::PointF shaft[] = { { tailX, cy }, { tipX, cy } };
                    Gdiplus::PointF wings[] = { { tipX - Sf(4.5f), cy - Sf(4.5f) }, { tipX, cy },
                                                { tipX - Sf(4.5f), cy + Sf(4.5f) } };
                    g.DrawLines(&arrow, shaft, static_cast<INT>(std::size(shaft)));
                    g.DrawLines(&arrow, wings, static_cast<INT>(std::size(wings)));
                    break;
                }
                if (item.id == ACT_PRESETS || item.id == ACT_EXCLUSIONS) {
                    const bool preset = item.id == ACT_PRESETS;
                    Gdiplus::SolidBrush bg(isHover ? pal.tileHover : (preset ? pal.cardBg : pal.tileBg));
                    Gdiplus::Pen bd(isHover ? pal.accentBorder : pal.tileBorder, 1.0f);
                    FillRoundRect(g, bg, x, y, w, h, Sf(7.0f));
                    DrawRoundRect(g, bd, x + .5f, y + .5f, w - 1, h - 1, Sf(7.0f));
                    if (preset) {
                        const int activeIdx = currentCfg_.FindMatchingUserPreset();
                        std::wstring label;
                        if (activeIdx >= 0 && static_cast<size_t>(activeIdx) < currentCfg_.userPresets.size()) {
                            label = Utf8ToWide(currentCfg_.userPresets[static_cast<size_t>(activeIdx)].name);
                            if (label.empty()) label = fc::i18n::Tr(L"My preset");
                        } else if (!currentCfg_.userPresets.empty()) {
                            label = std::wstring(fc::i18n::Tr(L"My presets")) + L" (" +
                                    std::to_wstring(currentCfg_.userPresets.size()) + L")";
                        } else {
                            label = fc::i18n::Tr(L"My presets");
                        }
                        // Crisp bookmark/preset indicator dot on left
                        const float dotR = Sf(3.5f);
                        Gdiplus::SolidBrush dotBr(activeIdx >= 0 ? pal.accent : pal.textMuted);
                        g.FillEllipse(&dotBr, x + Sf(13.0f) - dotR, y + h * 0.5f - dotR, dotR * 2.0f, dotR * 2.0f);
                        drawText(label.c_str(), -1, activeIdx >= 0 ? &fBodyBold : &fBody,
                                 Gdiplus::RectF(x + Sf(24.0f), y, w - Sf(50.0f), h), &sfLeft,
                                 activeIdx >= 0 ? &brPrimary : &brSecondary);
                    } else {
                        const std::wstring label = std::wstring(fc::i18n::Tr(L"Pause in these apps")) +
                            L"  (" + std::to_wstring(currentCfg_.disabledProcesses.size()) + L")";
                        drawText(label.c_str(), -1, &fBody, Gdiplus::RectF(x + Sf(12), y, w - Sf(42), h), &sfLeft, &brPrimary);
                    }
                    const float cx = x + w - Sf(15), cy = y + h / 2;
                    Gdiplus::Pen arrow(pal.textSecondary, Sf(1.5f));
                    arrow.SetStartCap(Gdiplus::LineCapRound);
                    arrow.SetEndCap(Gdiplus::LineCapRound);
                    Gdiplus::PointF pts[] = {{cx - Sf(3.5f), cy - Sf(1.8f)}, {cx, cy + Sf(1.8f)}, {cx + Sf(3.5f), cy - Sf(1.8f)}};
                    g.DrawLines(&arrow, pts, 3);
                    break;
                }
                if (item.id == ACT_SAVE_NOW) {
                    const bool dirty = hasUnsavedChanges_;
                    if (dirty) {
                        Gdiplus::SolidBrush bg(pal.accent);
                        FillRoundRect(g, bg, x, y, w, h, Sf(7.0f));
                        Gdiplus::SolidBrush txtBr(darkMode_ ? Gdiplus::Color(255, 16, 18, 22) : Gdiplus::Color(255, 255, 255, 255));
                        drawText(fc::i18n::Tr(L"Save"), -1, &fBodyBold, Gdiplus::RectF(x + Sf(4), y, w - Sf(8), h),
                            &sfCenter, &txtBr);
                    } else {
                        Gdiplus::SolidBrush bg(isHover ? pal.tileHover : pal.cardBg);
                        Gdiplus::Pen bd(isHover ? pal.tileBorder : pal.cardBorder, 1.0f);
                        FillRoundRect(g, bg, x, y, w, h, Sf(7.0f));
                        DrawRoundRect(g, bd, x + .5f, y + .5f, w - 1, h - 1, Sf(7.0f));
                        drawText(fc::i18n::Tr(L"Save"), -1, &fBody, Gdiplus::RectF(x + Sf(4), y, w - Sf(8), h),
                            &sfCenter, isHover ? &brPrimary : &brSecondary);
                    }
                    break;
                }
                if (item.id == ACT_UNDO_PROFILE || item.id == ACT_RETRY_SAVE ||
                    item.id == ACT_PICK_SKIN || item.id == ACT_USE_FIXED || item.id == ACT_RESET_GRADIENT) {
                    const bool highlight = item.id == ACT_USE_FIXED;
                    Gdiplus::SolidBrush bg(isHover ? pal.tileHover : (highlight ? pal.accentSoft : pal.cardBg));
                    Gdiplus::Pen bd(isHover ? pal.tileBorder : pal.cardBorder, 1.0f);
                    FillRoundRect(g, bg, x, y, w, h, Sf(7.0f));
                    DrawRoundRect(g, bd, x + .5f, y + .5f, w - 1, h - 1, Sf(7.0f));
                    const wchar_t* label = item.id == ACT_UNDO_PROFILE ? L"Undo"
                        : item.id == ACT_RETRY_SAVE ? (configAutoSavePaused_ ? L"Overwrite" : L"Retry")
                        : item.id == ACT_USE_FIXED ? L"Use fixed color"
                        : item.id == ACT_RESET_GRADIENT ? L"Remove gradient" : L"Change skin";
                    drawText(fc::i18n::Tr(label), -1, &fBody, Gdiplus::RectF(x + Sf(4), y, w - Sf(8), h),
                        &sfCenter, highlight ? &brAccent : &brPrimary);
                    break;
                }
                if (isPrimary) {
                    Gdiplus::Color fillC = currentUIAccess_ || isHover ? pal.tileHover : pal.accentSoft;
                    Gdiplus::SolidBrush bg(fillC);
                    FillRoundRect(g, bg, x, y, w, h, Sf(9.0f));
                    if (currentUIAccess_) {
                        Gdiplus::Pen bd(pal.tileBorder, 1.0f);
                        DrawRoundRect(g, bd, x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, Sf(9.0f));
                    }
                    Gdiplus::SolidBrush tBr(currentUIAccess_ ? pal.textPrimary : pal.accent);
                    drawText(currentUIAccess_ ? fc::i18n::Tr(L"Uninstall overlay") : fc::i18n::Tr(L"Enable overlay"), -1, &fBodyBold,
                        Gdiplus::RectF(x, y, w, h), &sfCenter, &tBr);
                } else {
                    Gdiplus::SolidBrush bg(isHover ? pal.tileHover : Gdiplus::Color(0, 0, 0, 0));
                    if (isHover) FillRoundRect(g, bg, x, y, w, h, Sf(7.0f));
                    const wchar_t* txt = L"";
                    if (item.id == ACT_RESET_DEFAULTS) txt = fc::i18n::Tr(L"Restore defaults");
                    else if (item.id == ACT_OPEN_CONFIG) txt = fc::i18n::Tr(L"Open config file");
                    else if (item.id == ACT_RESTORE_CURSOR) txt = fc::i18n::Tr(L"Restore cursors");
                    else if (item.id == ACT_CHECK_UPDATES) txt = fc::i18n::Tr(L"Check for updates");
                    Gdiplus::SolidBrush tBr(isHover ? pal.textPrimary : pal.textSecondary);
                    drawText(txt, -1, &fBody,
                        Gdiplus::RectF(x + Sf(12.0f), y, w - Sf(20.0f), h), &sfLeft, &tBr);
                }
                break;
            }

            default:
                break;
            }
            if (!IsItemEnabled(item)) {
                const auto dim = item.kind == HitKind::TrailTile ? pal.previewBg : pal.cardBg;
                Gdiplus::SolidBrush veil(Gdiplus::Color(110, dim.GetR(), dim.GetG(), dim.GetB()));
                FillRoundRect(g, veil, x, y, w, h, Sf(7));
            } else if (isFocused && item.kind != HitKind::Slider && GetFocus() == hwnd_) {
                Gdiplus::Pen ring(pal.accentBorder, Sf(1.3f));
                DrawRoundRect(g, ring, x + .5f, y + .5f, w - 1, h - 1, Sf(8));
            }
            g.Restore(itemClip);
        }

        // Subtle thin scrollbar when right content exceeds current monitor-clamped viewport height
        if (contentMaxScrollY_ > 0 && !languagePopupOpen_) {
            const float trackX = static_cast<float>(W) - Sf(7.0f);
            const float trackY = static_cast<float>(scrollTopPx_);
            const float trackH = std::max(Sf(28), static_cast<float>(H) - trackY - Sf(8));
            const float totalH = trackH + static_cast<float>(contentMaxScrollY_);
            const float thumbH = std::max(Sf(28.0f), trackH * trackH / totalH);
            const float frac = static_cast<float>(contentScrollY_) / static_cast<float>(contentMaxScrollY_);
            const float thumbY = trackY + (trackH - thumbH) * frac;
            Gdiplus::SolidBrush trBr(pal.railDivider);
            FillRoundRect(g, trBr, trackX, trackY, Sf(4.0f), trackH, Sf(2.0f));
            Gdiplus::SolidBrush thBr(pal.textMuted);
            FillRoundRect(g, thBr, trackX, thumbY, Sf(4.0f), thumbH, Sf(2.0f));
        }

        if (languagePopupOpen_) {
            const auto options = LanguageOptions();
            const RECT popup = LanguagePopupBounds(W, H);
            const LanguagePopupMetrics m = GetLanguagePopupMetrics(Sf(1.0f));
            const RECT anchor = LanguagePopupAnchorHere(hitItems_, dpi_);
            const float popupX = static_cast<float>(popup.left);
            const float popupY = static_cast<float>(popup.top);
            const float popupW = static_cast<float>(popup.right - popup.left);
            const float popupH = static_cast<float>(popup.bottom - popup.top);
            const float radius = Sf(10.0f);
            for (int layer = 2; layer >= 1; --layer) {
                const float spread = Sf(layer * 2.0f);
                const auto alpha = static_cast<BYTE>(pal.popupShadow.GetA() / 3);
                Gdiplus::SolidBrush shadow(Gdiplus::Color(alpha, 0, 0, 0));
                FillRoundRect(g, shadow, popupX - spread * 0.5f + Sf(1.5f), popupY - spread * 0.5f + Sf(2.0f),
                              popupW + spread, popupH + spread, radius + spread * 0.5f);
            }
            Gdiplus::SolidBrush popupBr(pal.cardBg);
            FillRoundRect(g, popupBr, popupX, popupY, popupW, popupH, radius);
            Gdiplus::Pen popupPen(pal.tileBorder, static_cast<float>(m.border));
            DrawRoundRect(g, popupPen, popupX + m.border * 0.5f, popupY + m.border * 0.5f,
                          popupW - m.border, popupH - m.border, radius);

            const int contentTop = popup.top + m.pad + m.headerHeight + m.headerGap;
            const int contentHeight = LanguagePopupViewportHeight(options, W, H, anchor, m) + m.listStep;
            Gdiplus::GraphicsState clipped = g.Save();
            g.SetClip(Gdiplus::RectF(popupX, static_cast<float>(contentTop), popupW, static_cast<float>(contentHeight)),
                      Gdiplus::CombineModeReplace);
            for (size_t i = 0; i < options.size(); ++i) {
                const RECT ir = PopupVisibleRow(options, W, H, anchor, m, popup, i, languagePopupScroll_);
                if (IsRectEmpty(&ir)) continue;
                const bool selected = options[i].id == currentCfg_.language;
                const bool focused = languagePopupHover_ >= 0
                    ? static_cast<int>(i) == languagePopupHover_
                    : static_cast<int>(i) == languagePopupFocus_;
                const float rowX = static_cast<float>(ir.left);
                const float rowY = static_cast<float>(ir.top);
                const float rowW = static_cast<float>(ir.right - ir.left);
                const float rowH = static_cast<float>(ir.bottom - ir.top);
                if (selected) {
                    Gdiplus::SolidBrush rowBr(pal.tileHover);
                    FillRoundRect(g, rowBr, rowX, rowY, rowW, rowH, Sf(6.0f));
                    Gdiplus::Pen rowPen(pal.accentBorder, Sf(1.6f));
                    DrawRoundRect(g, rowPen, rowX + Sf(0.8f), rowY + Sf(0.8f),
                                  rowW - Sf(1.6f), rowH - Sf(1.6f), Sf(6.0f));
                } else if (focused) {
                    Gdiplus::SolidBrush rowBr(pal.tileBg);
                    FillRoundRect(g, rowBr, rowX, rowY, rowW, rowH, Sf(6.0f));
                    Gdiplus::Pen rowPen(pal.tileBorder, Sf(1.0f));
                    DrawRoundRect(g, rowPen, rowX + Sf(0.5f), rowY + Sf(0.5f),
                                  rowW - Sf(1.0f), rowH - Sf(1.0f), Sf(6.0f));
                }
                Gdiplus::SolidBrush textBr(selected ? pal.accent : (focused ? pal.textPrimary : pal.textSecondary));
                const float textW = rowW - m.labelInset - m.margin - m.border;
                const float textY = rowY + m.rowGap * 0.5f;
                const float textH = rowH - m.rowGap;
                const Gdiplus::RectF labelRect(rowX + m.labelInset, textY, textW, textH);
                if (!selected) {
                    drawText(options[i].label.c_str(), -1, &fBody, labelRect, &sfLeft, &textBr);
                } else {
                    Gdiplus::FontFamily family;
                    fBody.GetFamily(&family);
                    const float minimum = std::min(fBody.GetSize(), Sf(10.0f));
                    Gdiplus::StringFormat fitted;
                    fitted.SetAlignment(sfLeft.GetAlignment());
                    fitted.SetLineAlignment(sfLeft.GetLineAlignment());
                    fitted.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
                    fitted.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap | Gdiplus::StringFormatFlagsLineLimit);
                    const INT count = static_cast<INT>(wcslen(options[i].label.c_str()));
                    auto sizeToFit = [&](float pointSize, Gdiplus::RectF& measured, int& chars, int& lines) {
                        Gdiplus::Font candidate(&family, pointSize, fBody.GetStyle(), fBody.GetUnit());
                        const Gdiplus::RectF probe(0.0f, 0.0f, 16384.0f, textH);
                        g.MeasureString(options[i].label.c_str(), count, &candidate, probe, &fitted, &measured, &chars, &lines);
                        return chars >= count && measured.Width <= textW - 0.5f && measured.Height <= textH + 0.5f;
                    };
                    float pointSize = fBody.GetSize();
                    Gdiplus::RectF measured{};
                    int chars = 0, lines = 0;
                    bool fits = sizeToFit(pointSize, measured, chars, lines);
                    while (!fits && pointSize > minimum) {
                        pointSize = std::max(minimum, pointSize - 0.5f);
                        fits = sizeToFit(pointSize, measured, chars, lines);
                    }
                    Gdiplus::Font candidate(&family, fits ? pointSize : minimum, fBody.GetStyle(), fBody.GetUnit());
                    g.MeasureString(options[i].label.c_str(), count, &candidate, labelRect, &fitted, &measured, &chars, &lines);
                    if (audit) {
                        audit(options[i].label, { measured.X, measured.Y, measured.Width, measured.Height },
                              fits && chars >= count && measured.Width > 0 && measured.Height > 0 && lines <= 1);
                    }
                    g.DrawString(options[i].label.c_str(), count, &candidate, labelRect, &fitted, &textBr);
                }
                if (selected) {
                    const float checkX = rowX + rowW - m.margin - m.border - m.checkWidth;
                    const float checkMidY = rowY + rowH * 0.5f;
                    Gdiplus::PointF check[] = {
                        { checkX + Sf(3.0f), checkMidY },
                        { checkX + Sf(6.5f), checkMidY + Sf(3.5f) },
                        { checkX + Sf(12.5f), checkMidY - Sf(4.0f) }
                    };
                    Gdiplus::Pen checkPen(pal.accent, Sf(1.8f));
                    checkPen.SetLineCap(Gdiplus::LineCapRound, Gdiplus::LineCapRound, Gdiplus::DashCapRound);
                    g.DrawLines(&checkPen, check, 3);
                }
            }
            g.Restore(clipped);
            const int maxScroll = std::max(0, static_cast<int>(options.size()) * m.listStep - contentHeight);
            if (maxScroll > 0) {
                const RECT rail = { popup.right - m.scrollTrackDip, popup.top + m.pad + m.headerHeight + m.headerGap,
                                    popup.right - m.border, popup.bottom - m.pad };
                const int railHeight = rail.bottom - rail.top;
                const int thumbHeight = std::min(railHeight, LanguagePopupScrollbarHeight(options, W, H, anchor, m));
                const int thumbY = rail.top + static_cast<int>((railHeight - thumbHeight) *
                    std::clamp(languagePopupScroll_, 0, maxScroll) / std::max(1, maxScroll));
                Gdiplus::SolidBrush railBg(pal.railDivider);
                FillRoundRect(g, railBg, static_cast<float>(rail.left), static_cast<float>(rail.top),
                              static_cast<float>(rail.right - rail.left), static_cast<float>(railHeight), Sf(2.0f));
                Gdiplus::SolidBrush thumbBg(pal.textMuted);
                FillRoundRect(g, thumbBg, static_cast<float>(rail.left), static_cast<float>(thumbY),
                              static_cast<float>(rail.right - rail.left), static_cast<float>(thumbHeight), Sf(2.0f));
            }
        }
    }

    BitBlt(hdc, 0, 0, W, H, memDC, 0, 0, SRCCOPY);
    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

// State can also arrive from the tray, hotkeys or a config file reload. Repainting
// hardware status echoes our own edits and must not invalidate an in-progress drag.
void SettingsUI::AdoptConfig(const AppConfig& cfg) {
    if (cfg == currentCfg_) return;
    activeSliderId_ = -1;
    sliderDirtyPending_ = false;
    if (hwnd_ && GetCapture() == hwnd_) ReleaseCapture();
    CommitSliderInlineEdit(false);
    capturingHotkeyId_ = -1;
    // An external replace (tray/hotkey preset, config.json hot-reload) must stay
    // undoable in Settings: push the previously committed state instead of
    // dropping the whole stack. The very first adopt of a window session has an
    // empty stack and a default committedCfg_, so it must not become a fake
    // Undo step; a sync that resolves to what is already committed is a no-op
    // and needs no step either.
    if (!history_.empty() && committedCfg_ != cfg) {
        constexpr size_t maxUndo = 32;
        if (history_.size() == maxUndo) history_.erase(history_.begin());
        history_.push_back(std::move(committedCfg_));
    }
    committedCfg_ = currentCfg_ = cfg;
}

void SettingsUI::NotifyConfigChanged(bool saveToDisk, bool syncPreset) {
    ConfigManager::ClampConfig(currentCfg_);
    if (syncPreset) currentCfg_.SyncPresetFromValues();
    if (saveToDisk) {
        if (committedCfg_ == currentCfg_) {
            RequestRepaint();
            return;
        }
        constexpr size_t maxUndo = 32;
        if (history_.size() == maxUndo) history_.erase(history_.begin());
        history_.push_back(std::move(committedCfg_));
        committedCfg_ = currentCfg_;
    }
    // Preview tiles can wait for mouse-up. The animated stage uses live settings.
    if (activeSliderId_ < 0) {
        EnsurePreviewBitmaps();
        RebuildLayout();
    }
    const bool writeNow = saveToDisk && currentCfg_.autoSaveConfig;
    bool savedOk = false;
    if (callbacks_.onConfigChanged) {
        savedOk = callbacks_.onConfigChanged(currentCfg_, writeNow);
    }
    if (writeNow) {
        if (savedOk) {
            diskSavedCfg_ = currentCfg_;
            hasUnsavedChanges_ = false;
        } else {
            hasUnsavedChanges_ = (currentCfg_ != diskSavedCfg_);
        }
    } else if (saveToDisk) {
        hasUnsavedChanges_ = (currentCfg_ != diskSavedCfg_);
    }
    RequestRepaint();
}

void SettingsUI::SaveNow() {
    FinishSliderDrag(false);
    CommitSliderInlineEdit(true);
    ConfigManager::ClampConfig(currentCfg_);
    if (configAutoSavePaused_) {
        if (callbacks_.onRetrySave) {
            int ans = ShowFluentMessageBox(
                hwnd_,
                fc::i18n::Tr(L"config.json currently has a syntax error. Overwrite it with the active valid settings?"),
                fc::i18n::Tr(L"Overwrite config.json"),
                MB_YESNO | MB_ICONWARNING);
            if (ans == IDYES && callbacks_.onRetrySave(true)) {
                diskSavedCfg_ = currentCfg_;
                hasUnsavedChanges_ = false;
            }
        }
        RequestRepaint();
        return;
    }
    if (callbacks_.onConfigChanged && callbacks_.onConfigChanged(currentCfg_, true)) {
        diskSavedCfg_ = currentCfg_;
        hasUnsavedChanges_ = false;
    }
    RequestRepaint();
}

bool SettingsUI::ConfirmDiscardOrSaveBeforeClose() {
    if (!hasUnsavedChanges_ || !hwnd_ || !IsWindowVisible(hwnd_)) {
        return true;
    }
    SyncDialogLabels();
    const int ans = ShowFluentMessageBox(
        hwnd_,
        fc::i18n::Tr(L"You have unsaved changes. Save before closing?"),
        fc::i18n::Tr(L"Unsaved changes"),
        MB_YESNOCANCEL | MB_ICONQUESTION);
    if (ans == IDCANCEL) {
        return false;
    }
    if (ans == IDYES) {
        SaveNow();
        return true;
    }
    // Discard unsaved edits: revert live app state back to last saved disk config
    currentCfg_ = diskSavedCfg_;
    committedCfg_ = diskSavedCfg_;
    hasUnsavedChanges_ = false;
    SetFluentThemeMode(static_cast<int>(currentCfg_.uiTheme));
    if (callbacks_.onConfigChanged) {
        callbacks_.onConfigChanged(diskSavedCfg_, false);
    }
    return true;
}

void SettingsUI::UndoChange() {
    if (history_.empty() || activeSliderId_ >= 0) return;
    const UiThemeMode prevTheme = currentCfg_.uiTheme;
    currentCfg_ = std::move(history_.back());
    history_.pop_back();
    const bool languageChanged = currentCfg_.language != committedCfg_.language;
    committedCfg_ = currentCfg_;
    if (languageChanged) {
        fc::i18n::Select(currentCfg_.language);
        SyncDialogLabels();
        const std::wstring title = std::wstring(L"FluidCursor v") + kAppVersionW + fc::i18n::Tr(L" Settings");
        SetWindowTextW(hwnd_, title.c_str());
    }
    if (prevTheme != currentCfg_.uiTheme) {
        RefreshSystemTheme();
        ApplyWindowTheme();
        previewCacheKey_.clear();
    }
    EnsurePreviewBitmaps();
    RebuildLayout();
    const bool writeNow = currentCfg_.autoSaveConfig;
    bool savedOk = false;
    if (callbacks_.onConfigChanged) {
        savedOk = callbacks_.onConfigChanged(currentCfg_, writeNow);
    }
    if (writeNow && savedOk) {
        diskSavedCfg_ = currentCfg_;
        hasUnsavedChanges_ = false;
    } else {
        hasUnsavedChanges_ = (currentCfg_ != diskSavedCfg_);
    }
    RequestRepaint();
}

void SettingsUI::FinishSliderDrag(bool cancel) {
    if (activeSliderId_ < 0) return;
    activeSliderId_ = -1; // ReleaseCapture sends WM_CAPTURECHANGED synchronously.
    const bool dirty = sliderDirtyPending_;
    sliderDirtyPending_ = false;
    if (hwnd_ && GetCapture() == hwnd_) ReleaseCapture();
    if (!dirty || committedCfg_ == currentCfg_) {
        RequestRepaint();
        return;
    }
    if (cancel) currentCfg_ = committedCfg_;
    NotifyConfigChanged(!cancel, false);
}

void SettingsUI::PickColor(int swatchIdx) {
    COLORREF initial = RGB(220, 228, 240);
    if (swatchIdx == 0) {
        initial = ConfigManager::ParseHexToColorRef(currentCfg_.customColorHex, RGB(227, 232, 242));
    } else if (swatchIdx == 1) {
        initial = ConfigManager::ParseHexToColorRef(currentCfg_.customAccentHex, RGB(71, 163, 250));
    } else if (swatchIdx == 2) {
        initial = currentCfg_.customGlowColor2Hex.empty()
            ? RGB(244, 114, 182)
            : ConfigManager::ParseHexToColorRef(currentCfg_.customGlowColor2Hex, RGB(244, 114, 182));
    } else if (swatchIdx == 4) {
        ThemeColors t = currentCfg_.ResolveTheme();
        COLORREF fallback = RGB(
            static_cast<BYTE>(std::lround(t.arrowShadow.r * 255.0f)),
            static_cast<BYTE>(std::lround(t.arrowShadow.g * 255.0f)),
            static_cast<BYTE>(std::lround(t.arrowShadow.b * 255.0f)));
        initial = currentCfg_.customShadowHex.empty()
            ? fallback
            : ConfigManager::ParseHexToColorRef(currentCfg_.customShadowHex, fallback);
    } else if (swatchIdx == 5) {
        ThemeColors t = currentCfg_.ResolveTheme();
        COLORREF fallback = RGB(
            static_cast<BYTE>(std::lround(t.clickColor.r * 255.0f)),
            static_cast<BYTE>(std::lround(t.clickColor.g * 255.0f)),
            static_cast<BYTE>(std::lround(t.clickColor.b * 255.0f)));
        initial = currentCfg_.customClickColorHex.empty()
            ? fallback
            : ConfigManager::ParseHexToColorRef(currentCfg_.customClickColorHex, fallback);
    } else {
        ThemeColors t = currentCfg_.ResolveTheme();
        COLORREF fallback = RGB(
            static_cast<BYTE>(std::lround(t.trailCore.r * 255.0f)),
            static_cast<BYTE>(std::lround(t.trailCore.g * 255.0f)),
            static_cast<BYTE>(std::lround(t.trailCore.b * 255.0f)));
        initial = currentCfg_.customTrailHex.empty()
            ? fallback
            : ConfigManager::ParseHexToColorRef(currentCfg_.customTrailHex, fallback);
    }

    CHOOSECOLORW cc{};
    cc.lStructSize = sizeof(cc);
    cc.hwndOwner = hwnd_;
    cc.rgbResult = initial;
    cc.lpCustColors = customColorSlots_;
    cc.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (!ChooseColorW(&cc)) return;

    std::string hex = ConfigManager::ColorRefToHex(cc.rgbResult);
    if (swatchIdx == 0) {
        currentCfg_.customColorHex = hex;
    } else if (swatchIdx == 1) {
        currentCfg_.customAccentHex = hex;
    } else if (swatchIdx == 2) {
        currentCfg_.customGlowColor2Hex = hex;
    } else if (swatchIdx == 4) {
        currentCfg_.customShadowHex = hex;
    } else if (swatchIdx == 5) {
        currentCfg_.customClickColorHex = hex;
    } else {
        currentCfg_.customTrailHex = hex;
    }

    NotifyConfigChanged(true, true);
}

bool SettingsUI::UpdateSliderFromX(int sliderId, int mouseX) {
    if (sliderId < 0 || sliderId >= SLD_COUNT) return false;
    const HitItem* target = nullptr;
    for (const auto& it : hitItems_) {
        if (it.kind == HitKind::Slider && it.id == sliderId) {
            target = &it;
            break;
        }
    }
    if (!target || !IsItemEnabled(*target)) return false;

    const float trX = static_cast<float>(target->rect.left) + Sf(156.0f);
    const float trW = static_cast<float>(target->rect.right - target->rect.left) - Sf(246.0f);
    if (trW <= 4.0f) return false;

    const float frac = std::clamp((static_cast<float>(mouseX) - trX) / trW, 0.0f, 1.0f);
    const SliderSpec& spec = kSliderSpecs[sliderId];
    const ParamRange range = EffectiveRange(currentCfg_, sliderId);
    float raw = range.minVal + frac * (range.maxVal - range.minVal);
    float snapped = range.minVal + std::round((raw - range.minVal) / range.step) * range.step;
    snapped = frac >= 1.0f ? range.maxVal : std::clamp(snapped, range.minVal, range.maxVal);

    const float prevVal = GetSliderValue(currentCfg_, sliderId);
    const float thumb = trX + trW * (prevVal - range.minVal) / (range.maxVal - range.minVal);
    if (std::abs(snapped - prevVal) <= 1e-4f ||
        (!sliderDirtyPending_ && std::abs(thumb - static_cast<float>(mouseX)) < 0.6f)) return false;
    // A start-speed drag may temporarily raise full speed. Returning left must
    // restore the original upper threshold without accumulating intermediate values.
    if (sliderId == SLD_MORPH_SPEED) currentCfg_.morphFullSpeed = committedCfg_.morphFullSpeed;
    SetSliderValue(currentCfg_, sliderId, snapped);
    sliderDirtyPending_ = true;
    NotifyConfigChanged(false, spec.affectsPreset);
    return true;
}

void SettingsUI::NudgeSlider(int sliderId, int stepDelta) {
    if (sliderId < 0 || sliderId >= SLD_COUNT || stepDelta == 0 ||
        !IsItemEnabled({HitKind::Slider, sliderId})) return;
    const SliderSpec& spec = kSliderSpecs[sliderId];
    const ParamRange range = EffectiveRange(currentCfg_, sliderId);
    const float cur = GetSliderValue(currentCfg_, sliderId);
    // Wheel / arrow nudge honors the FULL legal config range [minVal, maxVal] (never truncates e.g. 590ms -> 500ms!)
    const float next = std::clamp(cur + static_cast<float>(stepDelta) * range.step, range.minVal, range.maxVal);
    if (std::abs(next - cur) <= 1e-4f) return;
    SetSliderValue(currentCfg_, sliderId, next);
    NotifyConfigChanged(true, spec.affectsPreset);
}

LRESULT CALLBACK SettingsUI::StaticInlineEditProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* self = reinterpret_cast<SettingsUI*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    if (msg == WM_GETDLGCODE) return DLGC_WANTALLKEYS;
    if (msg == WM_KEYDOWN) {
        if (wParam == VK_RETURN || wParam == VK_TAB) {
            self->CommitSliderInlineEdit(true);
            SetFocus(self->hwnd_);
            if (wParam == VK_TAB) self->MoveKeyboardFocus(GetKeyState(VK_SHIFT) & 0x8000 ? -1 : 1);
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            self->CommitSliderInlineEdit(false);
            SetFocus(self->hwnd_);
            return 0;
        }
    } else if (msg == WM_KILLFOCUS) {
        self->CommitSliderInlineEdit(true);
        return 0;
    }
    WNDPROC orig = self->origEditProc_;
    return orig ? CallWindowProcW(orig, hwnd, msg, wParam, lParam) : DefWindowProcW(hwnd, msg, wParam, lParam);
}

void SettingsUI::BeginSliderInlineEdit(int sliderId, const RECT& badgeRect) {
    CommitSliderInlineEdit(true);
    if (!hwnd_ || sliderId < 0 || sliderId >= SLD_COUNT) return;
    editingSliderId_ = sliderId;
    focusKind_ = HitKind::Slider;
    focusId_ = sliderId;

    const std::wstring initTxt = FormatSliderNumericOnly(currentCfg_, sliderId);
    inlineEditHwnd_ = CreateWindowExW(
        WS_EX_CLIENTEDGE,
        L"EDIT",
        initTxt.c_str(),
        WS_CHILD | WS_VISIBLE | ES_CENTER | ES_AUTOHSCROLL,
        badgeRect.left, badgeRect.top,
        badgeRect.right - badgeRect.left,
        badgeRect.bottom - badgeRect.top,
        hwnd_, nullptr, hInstance_, nullptr);
    if (!inlineEditHwnd_) {
        editingSliderId_ = -1;
        return;
    }
    SendMessageW(inlineEditHwnd_, EM_SETLIMITTEXT, 32, 0);
    if (inlineEditFont_) {
        DeleteObject(inlineEditFont_);
        inlineEditFont_ = nullptr;
    }
    inlineEditFont_ = CreateFontW(
        -std::max(11, S(11)), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
        FIXED_PITCH | FF_MODERN, L"Consolas");
    if (inlineEditFont_) {
        SendMessageW(inlineEditHwnd_, WM_SETFONT, reinterpret_cast<WPARAM>(inlineEditFont_), TRUE);
    }
    SetWindowLongPtrW(inlineEditHwnd_, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    origEditProc_ = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(inlineEditHwnd_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(StaticInlineEditProc)));
    SetFocus(inlineEditHwnd_);
    SendMessageW(inlineEditHwnd_, EM_SETSEL, 0, -1);
    RequestRepaint();
}

void SettingsUI::CommitSliderInlineEdit(bool applyValue) {
    if (!inlineEditHwnd_) {
        editingSliderId_ = -1;
        return;
    }
    HWND edit = inlineEditHwnd_;
    const int sid = editingSliderId_;
    WNDPROC prevProc = origEditProc_;
    inlineEditHwnd_ = nullptr;
    editingSliderId_ = -1;
    origEditProc_ = nullptr;

    // Restore original EDIT WndProc BEFORE reading text so WM_GETTEXT reaches the real EDIT proc
    // and DestroyWindow cannot re-enter StaticInlineEditProc via WM_KILLFOCUS!
    if (prevProc) {
        SetWindowLongPtrW(edit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(prevProc));
    }
    wchar_t buf[64]{};
    GetWindowTextW(edit, buf, 64);
    DestroyWindow(edit);

    if (applyValue && sid >= 0 && sid < SLD_COUNT) {
        wchar_t* endPtr = nullptr;
        double parsed = std::wcstod(buf, &endPtr);
        const bool hasNumber = endPtr != buf;
        while (std::iswspace(*endPtr)) ++endPtr;
        if (hasNumber && !*endPtr && std::isfinite(parsed)) {
            const SliderSpec& spec = kSliderSpecs[sid];
            const ParamRange& range = SliderRange(sid);
            const float val = std::clamp(static_cast<float>(parsed), range.minVal, range.maxVal);
            SetSliderValue(currentCfg_, sid, val);
            NotifyConfigChanged(true, spec.affectsPreset);
            return;
        }
    }
    RequestRepaint();
}

bool SettingsUI::PickCustomSkinFile() {
    wchar_t fileBuf[MAX_PATH * 2]{};
    if (!currentCfg_.customSkinPath.empty()) {
        std::wstring existing = Utf8ToWide(currentCfg_.customSkinPath);
        wcsncpy_s(fileBuf, existing.c_str(), _TRUNCATE);
    }
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd_;
    ofn.lpstrFilter = L"Cursor Skins (*.cur;*.ani;*.png)\0*.cur;*.ani;*.png\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = static_cast<DWORD>(std::size(fileBuf));
    ofn.lpstrTitle = fc::i18n::Tr(L"Select Cursor Skin (.cur / .ani / .png)");
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&ofn)) {
        return false;
    }
    std::wstring chosen(fileBuf);
    {
        std::error_code ec;
        std::filesystem::path absPath = std::filesystem::weakly_canonical(std::filesystem::path(chosen), ec);
        if (ec || absPath.empty()) {
            absPath = std::filesystem::absolute(std::filesystem::path(chosen), ec);
        }
        if (!ec && !absPath.empty()) {
            chosen = absPath.wstring();
        }
    }
    if (!previewSkin_.LoadFromPath(chosen)) {
        return false;
    }
    currentCfg_.customSkinPath = WideToUtf8(chosen);
    previewCacheKey_.clear();
    return true;
}

bool SettingsUI::HandleHotkeyCaptureKey(WPARAM vk) {
    if (capturingHotkeyId_ < 0) return false;
    if (vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL ||
        vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU ||
        vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT ||
        vk == VK_LWIN || vk == VK_RWIN) {
        return false;
    }
    std::string keyName = ConfigManager::VkToHotkeyName(static_cast<UINT>(vk));
    if (keyName.empty()) return false;

    const bool ctrl  = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool alt   = (GetKeyState(VK_MENU) & 0x8000) != 0;
    const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool win   = ((GetKeyState(VK_LWIN) & 0x8000) != 0) || ((GetKeyState(VK_RWIN) & 0x8000) != 0);
    const bool isFn  = (vk >= VK_F1 && vk <= VK_F24);
    if (!ctrl && !alt && !shift && !win && !isFn) {
        return false;
    }

    std::string spec;
    if (ctrl)  spec += "Ctrl+";
    if (alt)   spec += "Alt+";
    if (shift) spec += "Shift+";
    if (win)   spec += "Win+";
    spec += keyName;

    UINT testMods = 0, testVk = 0;
    if (!ConfigManager::ParseHotkeySpec(spec, testMods, testVk)) {
        return false;
    }

    // Check internal duplicate against the other FluidCursor shortcut
    const std::string& otherSpec = (capturingHotkeyId_ == 0) ? currentCfg_.settingsHotkey : currentCfg_.toggleHotkey;
    UINT otherMods = 0, otherVk = 0;
    if (ConfigManager::ParseHotkeySpec(otherSpec, otherMods, otherVk) &&
        otherMods == testMods && otherVk == testVk) {
        capturingHotkeyId_ = -1;
        RequestRepaint();
        ShowFluentMessageBox(
            hwnd_,
            fc::i18n::Tr(L"This hotkey conflicts with the other FluidCursor shortcut. Please choose a different key combination."),
            fc::i18n::Tr(L"Hotkey conflict"),
            MB_OK | MB_ICONWARNING);
        return false;
    }

    // Test OS-level RegisterHotKey before accepting so conflicts with other apps never fail silently
    const int targetSlot = capturingHotkeyId_;
    if (currentCfg_.enableHotkeys && callbacks_.onTryRegisterHotkey) {
        if (!callbacks_.onTryRegisterHotkey(targetSlot == 1, spec)) {
            capturingHotkeyId_ = -1;
            RequestRepaint();
            std::wstring msg = std::wstring(fc::i18n::Tr(L"Hotkey is already in use by another application: ")) +
                               Utf8ToWide(spec) +
                               fc::i18n::Tr(L"\n\nPlease choose a different key combination.");
            ShowFluentMessageBox(hwnd_, msg.c_str(), fc::i18n::Tr(L"Hotkey conflict"), MB_OK | MB_ICONWARNING);
            return false;
        }
    }

    if (targetSlot == 0) {
        currentCfg_.toggleHotkey = spec;
    } else {
        currentCfg_.settingsHotkey = spec;
    }
    hotkeyConflict_[targetSlot] = false;
    capturingHotkeyId_ = -1;
    NotifyConfigChanged(true, false);
    return true;
}

void SettingsUI::ShowPresetMenu(const RECT& anchor) {
    // Custom Fluent 2 dark/light multi-user preset menu (NO built-in presets, NO ugly native white box!)
    // Command IDs:
    //   1..20   = Apply userPresets[cmd - 1]
    //   101..120 = Overwrite userPresets[cmd - 101] with current settings
    //   201..220 = Delete userPresets[cmd - 201]
    //   300     = Save current as new named preset
    std::vector<FluentMenuItem> items;
    const int activeIdx = currentCfg_.FindMatchingUserPreset();
    const auto saved = currentCfg_.userPresets;
    if (saved.empty()) {
        items.push_back(FluentMenuItem::Header(fc::i18n::Tr(L"No saved presets yet")));
    } else {
        for (size_t i = 0; i < saved.size() && i < 20; ++i) {
            std::wstring nm = Utf8ToWide(saved[i].name);
            if (nm.empty()) nm = std::wstring(fc::i18n::Tr(L"My preset")) + L" " + std::to_wstring(i + 1);
            auto row = FluentMenuItem::Action(static_cast<UINT>(i + 1), nm, activeIdx == static_cast<int>(i));
            row.trailingId = static_cast<UINT>(201 + i);
            row.trailingGlyph = L'×';
            row.trailingDanger = true;
            row.trailingTooltip = fc::i18n::Tr(L"Delete preset");
            row.trailingId2 = static_cast<UINT>(101 + i);
            row.trailingGlyph2 = L'↻';
            row.trailingTooltip2 = fc::i18n::Tr(L"Overwrite preset");
            items.push_back(std::move(row));
        }
    }
    items.push_back(FluentMenuItem::Separator());
    const bool presetLimitReached = saved.size() >= kMaxUserPresets;
    items.push_back(FluentMenuItem::Action(300, fc::i18n::Tr(L"+ Save current as new preset..."), false, !presetLimitReached));
    // A greyed-out row alone reads as a broken button, and this custom menu has no
    // hover tooltips, so the limit is spelled out in a header row instead.
    if (presetLimitReached) {
        items.push_back(FluentMenuItem::Header(fc::i18n::Tr(L"Preset limit reached (20) - delete one to save a new preset")));
    }

    POINT pt{ anchor.left, anchor.bottom + S(4) };
    ClientToScreen(hwnd_, &pt);
    const UINT cmd = TrackFluentPopupMenu(hwnd_, items, pt, false, 232, dpi_);

    // Applying a preset stays a single menu click and lands in the Settings Undo
    // history (NotifyConfigChanged keeps 32 complete AppConfig snapshots, userPresets
    // included), so the header Undo button restores it. Overwriting and deleting a
    // saved preset both ask first, as does saving over an existing name.
    if (cmd >= 1 && cmd <= saved.size()) {
        if (currentCfg_.ApplyUserPreset(cmd - 1)) {
            NotifyConfigChanged(true, false);
        }
    } else if (cmd >= 101 && cmd <= 100 + saved.size()) {
        ConfirmOverwriteUserPreset(cmd - 101);
    } else if (cmd >= 201 && cmd <= 200 + saved.size()) {
        const size_t idx = cmd - 201;
        if (idx < currentCfg_.userPresets.size()) {
            if (ShowFluentMessageBox(hwnd_,
                            PresetConfirmPrompt(L"Delete this saved preset?",
                                                UserPresetDisplayName(currentCfg_, idx)).c_str(),
                            fc::i18n::Tr(L"Delete preset"),
                            MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) == IDYES &&
                currentCfg_.DeleteUserPreset(idx)) {
                NotifyConfigChanged(true, false);
            }
        }
    } else if (cmd == 300) {
        const std::wstring defaultName =
            std::wstring(fc::i18n::Tr(L"My preset")) + L" " + std::to_wstring(currentCfg_.userPresets.size() + 1);
        std::wstring entered;
        if (ShowFluentInputDialog(
                hwnd_,
                fc::i18n::Tr(L"Save preset"),
                fc::i18n::Tr(L"Enter preset name"),
                defaultName,
                fc::i18n::Tr(L"Save"),
                fc::i18n::Tr(L"Cancel"),
                entered)) {
            // SaveOrUpdateUserPreset treats an existing name as "overwrite that preset",
            // so ask before replacing one. It stores the name trimmed (or as "Preset N"
            // when empty) and cut to 48 bytes; compare with the same rule, or a name that
            // only differs by surrounding spaces would replace a preset without a prompt.
            const std::string rawName = WideToUtf8(entered);
            const std::string storedName = PresetNameAsStored(rawName, currentCfg_.userPresets.size());
            const int sameNameIdx = FindUserPresetByName(currentCfg_, storedName);
            const bool overwrite =
                sameNameIdx >= 0 &&
                ShowFluentMessageBox(
                    hwnd_,
                    PresetConfirmPrompt(L"A saved preset with this name already exists. Overwrite it with the current settings?",
                                        Utf8ToWide(currentCfg_.userPresets[static_cast<size_t>(sameNameIdx)].name)).c_str(),
                    fc::i18n::Tr(L"Save preset"),
                    MB_YESNO | MB_ICONQUESTION) == IDYES;
            if (sameNameIdx < 0 || overwrite) {
                currentCfg_.SaveOrUpdateUserPreset(rawName);
                NotifyConfigChanged(true, false);
            }
        }
    } else {
        RecomputeHoverFromCursor();
        RequestRepaint();
    }
}

bool SettingsUI::ConfirmOverwriteUserPreset(size_t idx) {
    if (idx >= currentCfg_.userPresets.size()) return false;
    const std::string keepName = currentCfg_.userPresets[idx].name;
    // The question names the preset, like the delete and same-name save prompts.
    if (ShowFluentMessageBox(hwnd_,
                    PresetConfirmPrompt(L"Overwrite this saved preset with the current settings?",
                                        UserPresetDisplayName(currentCfg_, idx)).c_str(),
                    fc::i18n::Tr(L"Overwrite preset"),
                    MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) != IDYES) {
        return false;
    }
    // config.json can hot-reload while the prompt is open: only replace the same
    // preset in the same slot, not whatever moved into it meanwhile.
    if (idx >= currentCfg_.userPresets.size() || currentCfg_.userPresets[idx].name != keepName) {
        return false;
    }
    if (currentCfg_.SaveOrUpdateUserPreset(keepName) < 0) return false;
    NotifyConfigChanged(true, false);
    return true;
}

void SettingsUI::ShowExclusionsMenu(const RECT& anchor) {
    // Custom Fluent 2 dark/light popup menu (replaces native white Win32 TrackPopupMenu)
    std::vector<FluentMenuItem> items;
    items.push_back(FluentMenuItem::Action(1, fc::i18n::Tr(L"Add application…")));
    const auto entries = currentCfg_.disabledProcesses;
    if (!entries.empty()) {
        items.push_back(FluentMenuItem::Separator());
        for (size_t i = 0; i < entries.size(); ++i) {
            std::wstring name = Utf8ToWide(entries[i]);
            auto row = FluentMenuItem::Action(static_cast<UINT>(i + 2), name, false, true, {}, false, true);
            row.trailingId = static_cast<UINT>(i + 2);
            row.trailingGlyph = L'×';
            row.trailingDanger = true;
            items.push_back(std::move(row));
        }
    }

    POINT pt{ anchor.left, anchor.bottom + S(4) };
    ClientToScreen(hwnd_, &pt);
    const UINT command = TrackFluentPopupMenu(hwnd_, items, pt, false, 240, dpi_);
    auto& list = currentCfg_.disabledProcesses;
    if (command == 1) {
        wchar_t file[32768]{};
        OPENFILENAMEW ofn{ sizeof(ofn) };
        ofn.hwndOwner = hwnd_;
        ofn.lpstrFilter = L"*.exe\0*.exe\0";
        ofn.lpstrFile = file;
        ofn.nMaxFile = static_cast<DWORD>(std::size(file));
        ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
        if (!GetOpenFileNameW(&ofn)) return;
        const auto name = std::filesystem::path(file).filename();
        if (_wcsicmp(name.extension().c_str(), L".exe") != 0) return;
        for (const auto& entry : list) {
            const auto old = Utf8ToWide(entry);
            if (!_wcsicmp(old.c_str(), name.c_str()) || !_wcsicmp(old.c_str(), name.stem().c_str())) return;
        }
        list.push_back(WideToUtf8(name.wstring()));
    } else if (command >= 2 && command - 2 < entries.size() && entries == list) {
        list.erase(list.begin() + (command - 2));
    } else {
        RecomputeHoverFromCursor();
        RequestRepaint();
        return;
    }
    NotifyConfigChanged(true, false);
}

void SettingsUI::HandleClick(HitItem item) {
    if (!IsItemEnabled(item)) return;
    focusKind_ = item.kind;
    focusId_ = item.id;
    switch (item.kind) {
    case HitKind::NavTab:
        if (item.id >= 0 && item.id < PageCount && activeTab_ != item.id) {
            CommitSliderInlineEdit(true);
            wheelAccum_ = 0;
            scrollRemainder_ = 0;
            activeTab_ = item.id;
            contentScrollY_ = 0;
            hoverIndex_ = -1;
            previewHoverIndex_ = -1;
            previewHoldHoverIndex_ = -1;
            previewHoldUntilMs_ = 0;
            capturingHotkeyId_ = -1;
            previewPendingPattern_ = -1;
            RebuildLayout();
            SyncPreviewTimer();
            RequestRepaint();
        }
        break;

    case HitKind::MasterToggle:
        currentEnabled_ = !currentEnabled_;
        if (callbacks_.onEnabledChanged) callbacks_.onEnabledChanged(currentEnabled_);
        RequestRepaint();
        break;

    case HitKind::CursorTile:
        if (item.id == static_cast<int>(CursorStyle::CustomSkin)) {
            if (currentCfg_.cursorStyle == CursorStyle::CustomSkin || currentCfg_.customSkinPath.empty()) {
                if (PickCustomSkinFile()) {
                    currentCfg_.cursorStyle = CursorStyle::CustomSkin;
                    NotifyConfigChanged(true, true);
                }
            } else {
                currentCfg_.cursorStyle = CursorStyle::CustomSkin;
                NotifyConfigChanged(true, true);
            }
            break;
        }
        currentCfg_.cursorStyle = static_cast<CursorStyle>(item.id);
        NotifyConfigChanged(true, true);
        break;

    case HitKind::ColorModeSeg:
        if (item.id == 0) {
            currentCfg_.invertMode = InvertMode::Off;
            currentCfg_.realInvertCursor = false;
            currentCfg_.rainbowCursor = false;
        } else if (item.id == 1) {
            currentCfg_.invertMode = InvertMode::Color;
            currentCfg_.realInvertCursor = true;
            currentCfg_.rainbowCursor = false;
        } else if (item.id == 2) {
            currentCfg_.invertMode = InvertMode::BW;
            currentCfg_.realInvertCursor = true;
            currentCfg_.rainbowCursor = false;
        } else {
            currentCfg_.invertMode = InvertMode::Off;
            currentCfg_.realInvertCursor = false;
            currentCfg_.rainbowCursor = true;
        }
        NotifyConfigChanged(true, true);
        break;

    case HitKind::CapsPosSeg:
        currentCfg_.capsLockIndicatorPos = static_cast<CapsLockPos>(std::clamp(item.id, 0, 2));
        NotifyConfigChanged(true, false);
        break;

    case HitKind::UiThemeSeg:
        currentCfg_.uiTheme = static_cast<UiThemeMode>(std::clamp(item.id, 0, 2));
        RefreshSystemTheme();
        ApplyWindowTheme();
        previewCacheKey_.clear();
        NotifyConfigChanged(true, false);
        RedrawWindow(hwnd_, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW | RDW_FRAME);
        break;

    case HitKind::TrailTile:
        currentCfg_.trailStyle = static_cast<TrailStyle>(item.id);
        NotifyConfigChanged(true, true);
        break;

    case HitKind::ColorSwatch:
        PickColor(item.id);
        break;

    case HitKind::MorphTile:
        currentCfg_.morphAnimation = (item.id == 0) ? MorphAnimStyle::Grow : MorphAnimStyle::Spin;
        NotifyConfigChanged(true, true);
        break;

    case HitKind::EngineCard:
        if (item.id == 0) {
            currentCfg_.cpuRendering = true;
            currentCfg_.gpuAcceleration = false;
        } else if (item.id == 1) {
            currentCfg_.cpuRendering = true;
            currentCfg_.gpuAcceleration = true;
        } else {
            currentCfg_.cpuRendering = false;
            currentCfg_.gpuAcceleration = true;
        }
        NotifyConfigChanged(true, false);
        break;

    case HitKind::ToggleSwitch: {
        bool affectsPreset = false;
        switch (item.id) {
        case TGL_SPEED_COLORS:
            currentCfg_.speedColors = !currentCfg_.speedColors;
            affectsPreset = true;
            break;
        case TGL_SLASH_EFFECT:
            currentCfg_.slashEffect = !currentCfg_.slashEffect;
            affectsPreset = true;
            break;
        case TGL_SPARKS:
            currentCfg_.sparkParticles = !currentCfg_.sparkParticles;
            affectsPreset = true;
            break;
        case TGL_PHYSICS_BLUR: currentCfg_.physicsMotionBlur = !currentCfg_.physicsMotionBlur; affectsPreset = true; break;
        case TGL_CLICK_PULSE:  currentCfg_.clickPulse = !currentCfg_.clickPulse; affectsPreset = true; break;
        case TGL_SHAKE_LOCATE: currentCfg_.shakeToLocate = !currentCfg_.shakeToLocate; affectsPreset = true; break;
        case TGL_HW_CURSOR:    currentCfg_.hardwareCursorMode = !currentCfg_.hardwareCursorMode; break;
        case TGL_AUTO_REMOTE:  currentCfg_.autoHardwareCursorInRemote = !currentCfg_.autoHardwareCursorInRemote; break;
        case TGL_FULLSCREEN:   currentCfg_.pauseInFullscreen = !currentCfg_.pauseInFullscreen; break;
        case TGL_EXCLUDE_CAP:  currentCfg_.excludeFromCapture = !currentCfg_.excludeFromCapture; break;
        case TGL_HOTKEYS:      currentCfg_.enableHotkeys = !currentCfg_.enableHotkeys; break;
        case TGL_HIDE_TRAY:
            if (!currentCfg_.hideTrayIcon && (!currentCfg_.enableHotkeys || hotkeyConflict_[1])) {
                ShowFluentMessageBox(
                    hwnd_,
                    fc::i18n::Tr(L"Tray icon will be hidden while hotkeys are disabled or conflicted. You can run FluidCursor.exe again anytime to reopen Settings."),
                    fc::i18n::Tr(L"Hide tray icon"),
                    MB_OK | MB_ICONINFORMATION);
            }
            currentCfg_.hideTrayIcon = !currentCfg_.hideTrayIcon;
            break;
        case TGL_CAPSLOCK_OSD: currentCfg_.capsLockIndicator = !currentCfg_.capsLockIndicator; break;
        case TGL_AUTO_SAVE: {
            currentCfg_.autoSaveConfig = !currentCfg_.autoSaveConfig;
            // Persist the auto-save preference immediately (turning ON also flushes pending edits).
            committedCfg_ = currentCfg_;
            if (callbacks_.onConfigChanged && callbacks_.onConfigChanged(currentCfg_, true)) {
                diskSavedCfg_ = currentCfg_;
                hasUnsavedChanges_ = false;
            }
            RebuildLayout();
            RequestRepaint();
            return;
        }
        case TGL_ENABLE_TRAIL: currentCfg_.enableTrail = !currentCfg_.enableTrail; affectsPreset = true; break;
        case TGL_ENABLE_MORPH: currentCfg_.enableMorph = !currentCfg_.enableMorph; affectsPreset = true; break;
        case TGL_BREATHING:    currentCfg_.breathingEffect = !currentCfg_.breathingEffect; affectsPreset = true; break;
        case TGL_AUTOSTART:
            currentAutoStart_ = !currentAutoStart_;
            if (callbacks_.onAutoStartChanged) callbacks_.onAutoStartChanged(currentAutoStart_);
            RequestRepaint();
            return;
        default:
            return;
        }
        NotifyConfigChanged(true, affectsPreset);
        break;
    }

    case HitKind::HotkeyPill:
        capturingHotkeyId_ = (capturingHotkeyId_ == item.id) ? -1 : item.id;
        RequestRepaint();
        break;

    case HitKind::ActionButton:
        if (item.id == ACT_LANGUAGE) {
            OpenLanguagePopup();
        } else if (item.id == ACT_SAVE_NOW) {
            SaveNow();
        } else if (item.id == ACT_PRESETS) {
            ShowPresetMenu(item.rect);
        } else if (item.id == ACT_EXCLUSIONS) {
            ShowExclusionsMenu(item.rect);
        } else if (item.id == ACT_USE_FIXED) {
            HandleClick({HitKind::ColorModeSeg, 0});
        } else if (item.id == ACT_RESET_GRADIENT) {
            currentCfg_.customGlowColor2Hex.clear();
            NotifyConfigChanged(true, true);
        } else if (item.id == ACT_RESET_SHADOW) {
            currentCfg_.customShadowHex.clear();
            NotifyConfigChanged(true, true);
        } else if (item.id == ACT_UNDO_PROFILE) {
            UndoChange();
        } else if (item.id == ACT_RETRY_SAVE) {
            if (callbacks_.onRetrySave) {
                if (configAutoSavePaused_) {
                    int ans = ShowFluentMessageBox(
                        hwnd_,
                        fc::i18n::Tr(L"config.json currently has a syntax error. Overwrite it with the active valid settings?"),
                        fc::i18n::Tr(L"Overwrite config.json"),
                        MB_YESNO | MB_ICONWARNING);
                    if (ans != IDYES) return;
                }
                if (callbacks_.onRetrySave(configAutoSavePaused_)) {
                    diskSavedCfg_ = currentCfg_;
                    hasUnsavedChanges_ = false;
                }
            }
        } else if (item.id == ACT_PICK_SKIN) {
            if (PickCustomSkinFile()) {
                currentCfg_.cursorStyle = CursorStyle::CustomSkin;
                NotifyConfigChanged(true, true);
            }
        } else if (item.id == ACT_RESET_DEFAULTS) {
            if (ShowFluentMessageBox(hwnd_, fc::i18n::Tr(L"Reset settings? Language and saved profile will be kept."),
                            fc::i18n::Tr(L"Restore defaults"), MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) == IDYES) {
                currentCfg_.RestoreDefaults();
                NotifyConfigChanged(true, false);
            }
        }
        else if (item.id == ACT_OPEN_CONFIG && callbacks_.onOpenConfigFile) callbacks_.onOpenConfigFile();
        else if (item.id == ACT_RESTORE_CURSOR && callbacks_.onRestoreCursors) callbacks_.onRestoreCursors();
        else if (item.id == ACT_CHECK_UPDATES && callbacks_.onCheckUpdates) callbacks_.onCheckUpdates();
        else if (item.id == ACT_UIACCESS && callbacks_.onToggleUIAccess) callbacks_.onToggleUIAccess();
        break;

    default:
        break;
    }
}

int SettingsUI::HitTestAt(int x, int y) const {
    POINT pt{ x, y };
    for (size_t i = 0; i < hitItems_.size(); ++i) {
        const auto& item = hitItems_[i];
        if ((!item.scrolls || y >= scrollTopPx_) && PtInRect(&item.rect, pt) && IsItemEnabled(item)) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void SettingsUI::UpdateHover(int x, int y) {
    const int found = HitTestAt(x, y);
    int rawHover = -1;
    POINT pt{ x, y };
    for (size_t i = 0; i < hitItems_.size(); ++i) {
        const auto& item = hitItems_[i];
        if ((!item.scrolls || y >= scrollTopPx_) && PtInRect(&item.rect, pt)) {
            rawHover = static_cast<int>(i);
            break;
        }
    }
    if (rawHover >= 0) {
        previewHoldHoverIndex_ = rawHover;
        previewHoldUntilMs_ = GetTickCount64() + 110;
    }
    if (found != hoverIndex_ || rawHover != previewHoverIndex_) {
        hoverIndex_ = found;
        previewHoverIndex_ = rawHover;
        // Let the 60 FPS preview timer advance motion smoothly (no synchronous teleport step on mousemove!).
        RequestRepaint();
    }
}

void SettingsUI::MoveKeyboardFocus(int delta) {
    if (hitItems_.empty()) return;
    int curIdx = -1;
    for (size_t i = 0; i < hitItems_.size(); ++i) {
        if (hitItems_[i].kind == focusKind_ && hitItems_[i].id == focusId_) {
            curIdx = static_cast<int>(i);
            break;
        }
    }
    const int n = static_cast<int>(hitItems_.size());
    int nextIdx = (curIdx < 0) ? (delta > 0 ? 0 : n - 1) : ((curIdx + delta) % n + n) % n;
    for (int i = 0; i < n && !IsItemEnabled(hitItems_[nextIdx]); ++i)
        nextIdx = (nextIdx + delta + n) % n;
    const auto& next = hitItems_[nextIdx];
    focusKind_ = next.kind;
    focusId_ = next.id;
    if (next.scrolls) {
        const int above = next.rect.top - scrollTopPx_ - S(4);
        const int below = next.rect.bottom + S(4) - S(clientHDip_);
        if (above < 0 || below > 0) {
            contentScrollY_ += above < 0 ? above : below;
            RebuildLayout();
        }
    }
    RequestRepaint();
}

bool SettingsUI::HandleFocusedKey(WPARAM vk) {
    if (focusKind_ == HitKind::None) return false;
    const HitItem* focused = nullptr;
    for (const auto& it : hitItems_) {
        if (it.kind == focusKind_ && it.id == focusId_) {
            focused = &it;
            break;
        }
    }
    if (!focused || !IsItemEnabled(*focused)) return false;

    if (focused->kind == HitKind::Slider) {
        if (vk == VK_LEFT || vk == VK_DOWN) {
            NudgeSlider(focused->id, -1);
            return true;
        }
        if (vk == VK_RIGHT || vk == VK_UP) {
            NudgeSlider(focused->id, 1);
            return true;
        }
        if (vk == VK_RETURN || vk == VK_SPACE) {
            const RECT badgeRc{
                focused->rect.right - S(80), focused->rect.top + S(1),
                focused->rect.right - S(2), focused->rect.bottom - S(1)
            };
            BeginSliderInlineEdit(focused->id, badgeRc);
            return true;
        }
        return false;
    }

    if (vk == VK_LEFT || vk == VK_RIGHT) {
        // Cycle within sibling group (ColorModeSeg, CursorTile, TrailTile, EngineCard, CapsPosSeg, UiThemeSeg, MorphTile)
        if (focused->kind == HitKind::ColorModeSeg || focused->kind == HitKind::CursorTile ||
            focused->kind == HitKind::TrailTile || focused->kind == HitKind::EngineCard ||
            focused->kind == HitKind::CapsPosSeg || focused->kind == HitKind::UiThemeSeg ||
            focused->kind == HitKind::MorphTile) {
            std::vector<const HitItem*> group;
            int pos = -1;
            for (const auto& it : hitItems_) {
                if (it.kind == focused->kind) {
                    if (it.id == focused->id) pos = static_cast<int>(group.size());
                    group.push_back(&it);
                }
            }
            if (!group.empty() && pos >= 0) {
                const int dir = (vk == VK_RIGHT) ? 1 : -1;
                const int next = (pos + dir + static_cast<int>(group.size())) % static_cast<int>(group.size());
                HandleClick(*group[static_cast<size_t>(next)]);
                return true;
            }
        }
    }

    if (vk == VK_SPACE || vk == VK_RETURN) {
        HandleClick(*focused);
        return true;
    }
    return false;
}

std::vector<SettingsUI::LanguageOption> SettingsUI::LanguageOptions() const {
    std::vector<LanguageOption> options;
    options.push_back({ "auto", fc::i18n::Tr(L"System language") });
    for (const auto& id : fc::i18n::languages) {
        std::string code;
        for (wchar_t ch : id) code.push_back(static_cast<char>(ch));
        options.push_back({ code, fc::i18n::LanguageName(id) });
    }
    return options;
}

namespace {

// Visible rect intersected with the viewport, never a hidden list item's rect.
RECT VisiblePopupItem(const RECT& viewport, RECT item) {
    const bool visible = item.right > item.left && item.bottom > item.top &&
                         item.right > viewport.left && item.left < viewport.right &&
                         item.bottom > viewport.top && item.top < viewport.bottom;
    if (visible) {
        item.left = std::max(item.left, viewport.left);
        item.top = std::max(item.top, viewport.top);
        item.right = std::min(item.right, viewport.right);
        item.bottom = std::min(item.bottom, viewport.bottom);
    } else {
        item = {};
    }
    return item;
}

RECT LanguagePopupAnchorHere(const std::vector<SettingsUI::HitItem>& items, UINT dpi) {
    for (const auto& item : items) {
        if (item.kind == SettingsUI::HitKind::ActionButton && item.id == ACT_LANGUAGE) return item.rect;
    }
    // Keep the pixel rounding identical to the rail anchor at every DPI.
    const auto snap = [dpi](int x) { return MulDiv(x, static_cast<int>(dpi), 96); };
    return { snap(kLanguageAnchorDip.left), snap(kLanguageAnchorDip.top),
             snap(kLanguageAnchorDip.right), snap(kLanguageAnchorDip.bottom) };
}

LanguagePopupMetrics GetLanguagePopupMetrics(float scale) {
    const auto px = [scale](int dip) { return std::max(1, static_cast<int>(std::lround(dip * scale))); };
    const int pad = px(kLanguagePopupPadDip);
    const int headerHeight = 0;
    const int headerGap = 0;
    const int rowHeight = std::max(px(kLanguagePopupRowDip), static_cast<int>(std::ceil(12.0f * scale)));
    const int rowGap = px(kLanguagePopupGapDip);
    const int separatorHeight = px(kLanguagePopupSepHDip);
    const int margin = px(2);
    const int labelInset = px(6);
    const int checkWidth = px(14);
    const int scrollTrackDip = px(3);
    const int rightGapDip = px(6);
    return { pad, headerHeight, headerGap, rowHeight, rowGap, separatorHeight,
             rowHeight + std::max(rowGap, separatorHeight), px(1), px(6),
             margin, labelInset, checkWidth, kClientHDip - 2 * kLanguagePopupPadDip,
             kLanguagePopupWidthDip, scrollTrackDip, rightGapDip };
}

// Logical bounds are independent of the placement rule at the current DPI.
// Keep one viewport budget for paint, measurement, hit testing and wheel/key scroll.
int LanguagePopupViewport(const std::vector<SettingsUI::LanguageOption>& options, int width, int height,
                          const RECT& anchor, const LanguagePopupMetrics& m) {
    (void)width;
    (void)anchor;
    const float scale = static_cast<float>(m.pad) / static_cast<float>(kLanguagePopupPadDip);
    const int dpiHeight = std::max(m.headerHeight + m.headerGap + m.rowHeight,
                                   static_cast<int>(lround(m.viewportMaxDip * scale)) - m.shadowOffset);
    const int heightCap = std::min(std::max(0, height - m.pad * 2 - m.shadowOffset), dpiHeight);
    const int maximumByHeight = (heightCap - m.pad * 2 - m.listStep) / m.listStep;
    const int maxRows = std::min(kLanguagePopupMaxRows, std::max(0, maximumByHeight));
    const int rows = std::clamp(static_cast<int>(options.size()) - 1, 0, maxRows);
    return rows * m.listStep;
}

RECT LanguagePopupSurface(const std::vector<SettingsUI::LanguageOption>& options,
                          int width, int height, const RECT& anchor,
                          const LanguagePopupMetrics& m) {
    const int topLimit = m.pad + m.shadowOffset;
    const int smallestHeight = m.pad * 2 + m.listStep;
    const float scale = static_cast<float>(m.pad) / static_cast<float>(kLanguagePopupPadDip);
    int surfaceWidth = std::clamp(static_cast<int>(std::lround(m.surfaceMaxDip * scale)),
                                        m.checkWidth + m.labelInset + 2 * m.margin + 2 * m.pad,
                                        std::max(m.checkWidth + m.labelInset + 2 * m.margin + 2 * m.pad,
                                                 width - 2 * m.pad - m.shadowOffset));
    const int surfaceHeight = std::max(0, std::min(height - m.shadowOffset - topLimit,
        m.pad * 2 + m.listStep + LanguagePopupViewport(options, width, height, anchor, m)));
    const int gap = m.rightGapDip;
    const int centerY = anchor.top + (anchor.bottom - anchor.top) / 2;
    RECT surface{ anchor.right + gap, centerY - surfaceHeight / 2, 0, 0 };
    surface.right = surface.left + surfaceWidth;
    surface.bottom = surface.top + surfaceHeight;
    // If the right-side strip is exceptionally cramped, pull its left edge
    // toward the button rather than moving the panel to the left or crossing
    // the button. Never make a strip that cannot remain right of the button.
    const int minimumWidth = m.border * 2 + m.rowHeight + m.scrollTrackDip;
    if (surface.right > width) {
        const int maxLeft = std::max<int>(anchor.right, width - minimumWidth);
        if (maxLeft < width) {
            const LONG newLeft = std::min<LONG>(std::max<LONG>(surface.left, anchor.right), static_cast<LONG>(maxLeft));
            surface.left = newLeft;
            surfaceWidth = std::max(0, std::min({ surfaceWidth,
                                                 width - static_cast<int>(newLeft),
                                                 width - static_cast<int>(anchor.right) }));
            surface.right = newLeft + surfaceWidth;
        } else {
            const int railWidth = static_cast<int>(std::lround(kRailWDip * scale));
            const int railsSpace = std::max(0, width - railWidth);
            surfaceWidth = std::min(surfaceWidth, std::max(0, railsSpace - m.pad - m.shadowOffset));
            surface.left = static_cast<LONG>(width - m.pad - m.shadowOffset - surfaceWidth);
            surface.right = surface.left + surfaceWidth;
        }
    }
    if (surface.bottom + m.shadowOffset > height) ::OffsetRect(&surface, 0, height - m.shadowOffset - surface.bottom);
    if (surface.top < topLimit) ::OffsetRect(&surface, 0, topLimit - surface.top);
    if (surface.top + smallestHeight > height) surface.top = std::max(0, height - smallestHeight);
    if (surface.bottom > height && surface.top > 0) surface.top = std::max<int>(0, height - surface.bottom);
    return surface;
}

int LanguagePopupViewportHeight(const std::vector<SettingsUI::LanguageOption>& options, int width, int height,
                                const RECT& anchor, const LanguagePopupMetrics& m) {
    return LanguagePopupViewport(options, width, height, anchor, m);
}

int LanguagePopupScrollbarHeight(const std::vector<SettingsUI::LanguageOption>& options, int width, int height,
                                 const RECT& anchor, const LanguagePopupMetrics& m) {
    const int contentHeight = LanguagePopupViewportHeight(options, width, height, anchor, m) + m.listStep;
    const int maxScroll = std::max(0, static_cast<int>(options.size()) * m.listStep - contentHeight);
    if (maxScroll <= 0) return contentHeight;
    const int preferred = contentHeight * contentHeight / std::max(1, maxScroll);
    return std::clamp(preferred, std::min(maxScroll, 2 * m.listStep), maxScroll);
}

int ClampPopupScroll(const std::vector<SettingsUI::LanguageOption>& options, int width, int height,
                     const RECT& anchor, const LanguagePopupMetrics& m, int scrollTop) {
    const int contentHeight = LanguagePopupViewportHeight(options, width, height, anchor, m) + m.listStep;
    const int maxScroll = std::max(0, static_cast<int>(options.size()) * m.listStep - contentHeight);
    return std::clamp(scrollTop, 0, maxScroll);
}

int ScrollPopupToFocus(const std::vector<SettingsUI::LanguageOption>& options, int width, int height,
                       const RECT& anchor, const LanguagePopupMetrics& m, int focus, int scrollTop) {
    const int contentHeight = LanguagePopupViewportHeight(options, width, height, anchor, m) + m.listStep;
    const int maxScroll = std::max(0, static_cast<int>(options.size()) * m.listStep - contentHeight);
    scrollTop = std::clamp(scrollTop, 0, maxScroll);
    const int offset = std::max(0, focus) * m.listStep;
    if (offset < scrollTop) scrollTop = offset;
    if (offset + m.listStep > scrollTop + contentHeight) scrollTop = offset + m.listStep - contentHeight;
    return ClampPopupScroll(options, width, height, anchor, m, scrollTop);
}

RECT PopupVisibleRow(const std::vector<SettingsUI::LanguageOption>& options, int width, int height,
                     const RECT& anchor, const LanguagePopupMetrics& m, const RECT& surface,
                     size_t index, int scrollTop) {
    if (index >= options.size()) return {};
    const int contentTop = surface.top + m.pad + m.headerHeight + m.headerGap;
    const int contentHeight = LanguagePopupViewport(options, width, height, anchor, m) + m.listStep;
    const int offset = static_cast<int>(index) * m.listStep - scrollTop;
    const RECT viewport{ surface.left + m.pad, contentTop, surface.right - m.pad, contentTop + contentHeight };
    RECT row{ viewport.left + m.margin, contentTop + offset,
              viewport.right - m.margin, contentTop + offset + m.rowHeight };
    return VisiblePopupItem(viewport, row);
}

int PopupHitRow(const std::vector<SettingsUI::LanguageOption>& options, int width, int height,
                const RECT& anchor, const LanguagePopupMetrics& m, const RECT& surface, int scrollTop, const POINT& pt) {
    if (!PtInRect(&surface, pt)) return -1;
    for (size_t index = 0; index < options.size(); ++index) {
        const RECT row = PopupVisibleRow(options, width, height, anchor, m, surface, index, scrollTop);
        if (PtInRect(&row, pt)) {
            return static_cast<int>(index);
        }
    }
    return -1;
}

} // namespace

RECT SettingsUI::LanguagePopupBounds(int width, int height) {
    if (hitItems_.empty()) RebuildLayout();
    const RECT anchor = LanguagePopupAnchorHere(hitItems_, dpi_);
    return LanguagePopupSurface(LanguageOptions(), width, height, anchor, GetLanguagePopupMetrics(Sf(1.0f)));
}

RECT SettingsUI::LanguagePopupItemRect(int width, int height, size_t optionIndex) {
    const auto options = LanguageOptions();
    if (optionIndex >= options.size()) return {};
    if (hitItems_.empty()) RebuildLayout();
    const RECT anchor = LanguagePopupAnchorHere(hitItems_, dpi_);
    const LanguagePopupMetrics m = GetLanguagePopupMetrics(Sf(1.0f));
    return PopupVisibleRow(options, width, height, anchor, m,
                           LanguagePopupSurface(options, width, height, anchor, m), optionIndex, 0);
}

void SettingsUI::OpenLanguagePopup() {
    if (!hwnd_ || !IsWindow(hwnd_)) return;
    if (languagePopupOpen_) {
        CloseLanguagePopup();
        return;
    }
    activeSliderId_ = -1;
    pressedIndex_ = -1;
    capturingHotkeyId_ = -1;
    if (GetCapture() == hwnd_) ReleaseCapture();
    languagePopupOpen_ = true;
    languagePopupHover_ = -1;
    hoverIndex_ = -1;
    languagePopupScroll_ = 0;
    const auto options = LanguageOptions();
    languagePopupFocus_ = 0;
    for (size_t i = 0; i < options.size(); ++i) {
        if (options[i].id == currentCfg_.language) {
            languagePopupFocus_ = static_cast<int>(i);
            break;
        }
    }
    RECT client{};
    GetClientRect(hwnd_, &client);
    if (hitItems_.empty()) RebuildLayout();
    languagePopupScroll_ = ScrollPopupToFocus(options, client.right, client.bottom, LanguagePopupAnchorHere(hitItems_, dpi_),
                                               GetLanguagePopupMetrics(Sf(1.0f)), languagePopupFocus_, 0);
    RequestRepaint();
}

void SettingsUI::CloseLanguagePopup() {
    if (!languagePopupOpen_) return;
    languagePopupOpen_ = false;
    languagePopupHover_ = -1;
    if (hwnd_ && IsWindow(hwnd_) && IsWindowVisible(hwnd_)) {
        POINT pt{};
        if (GetCursorPos(&pt) && ScreenToClient(hwnd_, &pt)) {
            UpdateHover(pt.x, pt.y);
        } else {
            hoverIndex_ = -1;
        }
    }
    RequestRepaint();
}

void SettingsUI::SelectLanguageOption(size_t optionIndex) {
    const auto options = LanguageOptions();
    if (optionIndex >= options.size()) return;
    currentCfg_.language = options[optionIndex].id;
    fc::i18n::Select(currentCfg_.language);
    SyncDialogLabels();
    NotifyConfigChanged(true, false);
    const std::wstring title = std::wstring(L"FluidCursor v") + kAppVersionW + fc::i18n::Tr(L" Settings");
    SetWindowTextW(hwnd_, title.c_str());
    CloseLanguagePopup();
    hoverIndex_ = -1;
    RebuildLayout();
    RequestRepaint();
}

void SettingsUI::MoveLanguagePopupFocus(int delta) {
    const int count = static_cast<int>(LanguageOptions().size());
    if (count <= 0) return;
    languagePopupFocus_ = ((languagePopupFocus_ + delta) % count + count) % count;
    languagePopupHover_ = -1;
    if (hwnd_ && IsWindow(hwnd_) && IsWindowVisible(hwnd_)) {
        const auto options = LanguageOptions();
        RECT client{};
        GetClientRect(hwnd_, &client);
        languagePopupScroll_ = ScrollPopupToFocus(options, client.right, client.bottom, LanguagePopupAnchorHere(hitItems_, dpi_),
            GetLanguagePopupMetrics(Sf(1.0f)), languagePopupFocus_, languagePopupScroll_);
        RequestRepaint();
    }
}

LRESULT CALLBACK SettingsUI::StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    SettingsUI* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = static_cast<SettingsUI*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<SettingsUI*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (self) return self->WndProc(hwnd, msg, wParam, lParam);
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT SettingsUI::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    // The in-window popup is modal for this window. Consume activation,
    // pointer, wheel, and dialog commands before they can reach a base control.
    if (languagePopupOpen_ && msg != WM_PAINT && msg != WM_PRINTCLIENT &&
        msg != WM_ERASEBKGND && msg != WM_NCCALCSIZE && msg != WM_NCHITTEST &&
        msg != WM_NCACTIVATE && msg != WM_ACTIVATE && msg != WM_CLOSE &&
        msg != WM_DESTROY && msg != WM_NCDESTROY) {
        POINT pt{};
        const UINT command = (msg == WM_SYSCOMMAND) ? static_cast<UINT>(wParam & 0xFFF0u)
                                                    : static_cast<UINT>(wParam);
        if (msg == WM_SYSCOMMAND) {
            if (command == SC_CLOSE) {
                CloseLanguagePopup();
                return DefWindowProcW(hwnd, msg, wParam, lParam);
            }
            return (command == SC_SIZE || command == SC_MOVE || command == SC_MINIMIZE ||
                    command == SC_MAXIMIZE || command == SC_RESTORE || command == SC_SCREENSAVE ||
                    command == SC_KEYMENU) ? 0 : DefWindowProcW(hwnd, msg, wParam, lParam);
        }
        if (msg == WM_COMMAND && LOWORD(wParam) == IDCANCEL) {
            CloseLanguagePopup();
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }
        if (msg == WM_SETFOCUS && GetCursorPos(&pt) && ScreenToClient(hwnd, &pt)) {
            RECT client{};
            GetClientRect(hwnd, &client);
            const int row = PopupHitRow(LanguageOptions(), client.right, client.bottom,
                LanguagePopupAnchorHere(hitItems_, dpi_), GetLanguagePopupMetrics(Sf(1.0f)),
                LanguagePopupBounds(client.right, client.bottom), languagePopupScroll_, pt);
            if (row != languagePopupHover_) {
                languagePopupHover_ = row;
                RequestRepaint();
            }
            return 0;
        }
        if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
            switch (wParam) {
            case VK_ESCAPE: if (msg == WM_KEYDOWN) CloseLanguagePopup(); break;
            case VK_UP: if (msg == WM_KEYDOWN) MoveLanguagePopupFocus(-1); break;
            case VK_DOWN: if (msg == WM_KEYDOWN) MoveLanguagePopupFocus(1); break;
            case VK_F4: {
                if (msg == WM_KEYDOWN || (GetKeyState(VK_MENU) & 0x8000) == 0) break;
                // Alt+F4 and the taskbar close command dismiss only the
                // transient picker. Focus must be delivered to this HWND.
                if (GetForegroundWindow() == hwnd || GetFocus() == hwnd) {
                    CloseLanguagePopup();
                }
                return 0;
            }
            case VK_HOME: {
                if (msg == WM_SYSKEYDOWN) break;
                const int count = static_cast<int>(LanguageOptions().size());
                if (count > 0) {
                    languagePopupFocus_ = 0;
                    languagePopupHover_ = -1;
                    RECT client{};
                    GetClientRect(hwnd, &client);
                    if (client.right > client.left && client.bottom > client.top) {
                        languagePopupScroll_ = ScrollPopupToFocus(LanguageOptions(), client.right, client.bottom,
                            LanguagePopupAnchorHere(hitItems_, dpi_), GetLanguagePopupMetrics(Sf(1.0f)), 0, languagePopupScroll_);
                    }
                    RequestRepaint();
                }
                break;
            }
            case VK_END: {
                if (msg == WM_SYSKEYDOWN) break;
                const int count = static_cast<int>(LanguageOptions().size());
                if (count > 0) {
                    languagePopupFocus_ = count - 1;
                    languagePopupHover_ = -1;
                    RECT client{};
                    GetClientRect(hwnd, &client);
                    if (client.right > client.left && client.bottom > client.top) {
                        languagePopupScroll_ = ScrollPopupToFocus(LanguageOptions(), client.right, client.bottom,
                            LanguagePopupAnchorHere(hitItems_, dpi_), GetLanguagePopupMetrics(Sf(1.0f)),
                            languagePopupFocus_, languagePopupScroll_);
                    }
                    RequestRepaint();
                }
                break;
            }
            case VK_RETURN: {
                if (msg == WM_SYSKEYDOWN) break;
                const int last = static_cast<int>(LanguageOptions().size()) - 1;
                if (!(lParam & (1LL << 30))) SelectLanguageOption(static_cast<size_t>(std::clamp(languagePopupFocus_, 0, last)));
                break;
            }
            default: break;
            }
            return 0;
        }
        if (msg == WM_SETCURSOR) {
            SetCursor(LoadCursorW(nullptr, (LOWORD(lParam) == HTCLIENT && languagePopupHover_ >= 0) ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        RECT client{};
        GetClientRect(hwnd, &client);
        if (msg == WM_MOUSEMOVE || msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_RBUTTONUP ||
            msg == WM_RBUTTONDBLCLK || msg == WM_LBUTTONDBLCLK) {
            pt = { static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)) };
        } else if (msg == WM_MOUSELEAVE) {
            if (languagePopupHover_ != -1) {
                languagePopupHover_ = -1;
                RequestRepaint();
            }
            return 0;
        } else if (msg == WM_MOUSEWHEEL) {
            if (!ScreenToClient(hwnd, &pt)) return 0;
            // Wheel stays disabled while the picker is modal; move only
            // through keyboard scrolling. Returning zero consumes it without
            // moving a range control or changing the popup scroll position.
        } else {
            if (!GetCursorPos(&pt) || !ScreenToClient(hwnd, &pt)) return 0;
        }
        const auto options = LanguageOptions();
        const RECT popup = LanguagePopupBounds(client.right, client.bottom);
        const RECT anchor = LanguagePopupAnchorHere(hitItems_, dpi_);
        const LanguagePopupMetrics m = GetLanguagePopupMetrics(Sf(1.0f));
        const int found = PopupHitRow(options, client.right, client.bottom, anchor, m, popup, languagePopupScroll_, pt);
        const bool overPopup = PtInRect(&popup, pt) != FALSE;
        if (msg == WM_MOUSEMOVE) {
            if (!trackingMouse_) {
                TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd, 0 };
                TrackMouseEvent(&tme);
                trackingMouse_ = true;
            }
            if (found != languagePopupHover_) {
                languagePopupHover_ = found;
                RequestRepaint();
            }
        } else if (msg == WM_LBUTTONDOWN) {
            if (languagePopupHover_ != -1) {
                languagePopupHover_ = -1;
                RequestRepaint();
            }
            if (found >= 0) {
                SelectLanguageOption(static_cast<size_t>(found));
                return 0;
            }
            if (overPopup) return 0;
            CloseLanguagePopup();
            // This dismissing click is consumed by the popup branch and never
            // reaches the normal WM_LBUTTONDOWN blank-click path, so clear the
            // language button's focus ring here too. Otherwise the first
            // outside click only closed the popup and left the ring behind,
            // unlike every other button.
            if (focusKind_ != HitKind::None || focusId_ != -1) {
                focusKind_ = HitKind::None;
                focusId_ = -1;
                RequestRepaint();
            }
            // Let this click activate the underlying control, not a popup
            // selection made while dismissing it.
        } else if ((msg == WM_RBUTTONDOWN || msg == WM_RBUTTONDBLCLK) && !overPopup) {
            CloseLanguagePopup();
            // Forward the right-button click that dismissed the popup.
        }
        if (msg == WM_RBUTTONUP) {
            if (overPopup) return 0;
            UINT hit = HTCAPTION;
            if (LOWORD(DefWindowProcW(hwnd, WM_NCHITTEST, 0, lParam)) == HTCLIENT) hit = HTCLIENT;
            return DefWindowProcW(hwnd, WM_NCLBUTTONUP, hit, lParam);
        }
        if (msg == WM_LBUTTONUP || msg == WM_MOUSEWHEEL || msg == WM_MOUSELEAVE || msg == WM_MOUSEMOVE ||
               msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK || msg == WM_SYSCHAR ||
               msg == WM_SYSKEYUP || msg == WM_MBUTTONDOWN || msg == WM_MBUTTONUP ||
               msg == WM_XBUTTONDOWN || msg == WM_XBUTTONUP || msg == WM_MOUSEHWHEEL ||
               msg == WM_IME_CHAR) return 0;
        if (msg == WM_KEYUP && wParam != VK_ESCAPE) return 0;
        if (msg == WM_LBUTTONDBLCLK) return 0;
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    switch (msg) {
    case WM_GETDLGCODE:
        return DLGC_WANTALLKEYS;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        Paint(hdc, &ps.rcPaint);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_TIMER:
        if (wParam == kPreviewTimerId && !languagePopupOpen_ && (activeTab_ <= MotionPage)) {
            LARGE_INTEGER freq{}, now{};
            QueryPerformanceFrequency(&freq);
            QueryPerformanceCounter(&now);
            const double nowSec = (freq.QuadPart > 0) ? (static_cast<double>(now.QuadPart) / static_cast<double>(freq.QuadPart)) : 0.0;
            const double dt = (previewLastTickSec_ > 0.0) ? (nowSec - previewLastTickSec_) : (1.0 / 60.0);
            previewLastTickSec_ = nowSec;
            StepLivePreview(dt);
            RequestPreviewRepaint();
            return 0;
        }
        break;

    case WM_PRINTCLIENT:
        if (wParam) {
            Paint(reinterpret_cast<HDC>(wParam));
            return 0;
        }
        break;

    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT) {
            SetCursor(LoadCursorW(nullptr, (hoverIndex_ >= 0 || languagePopupHover_ >= 0) ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        break;

    case WM_MOUSEMOVE: {
        int x = static_cast<short>(LOWORD(lParam));
        int y = static_cast<short>(HIWORD(lParam));
        if (!trackingMouse_) {
            TRACKMOUSEEVENT tme{ sizeof(tme), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
            trackingMouse_ = true;
        }
        if (activeSliderId_ >= 0) {
            UpdateSliderFromX(activeSliderId_, x);
            return 0;
        }
        UpdateHover(x, y);
        return 0;
    }

    case WM_MOUSELEAVE:
        trackingMouse_ = false;
        if (activeSliderId_ < 0 && (hoverIndex_ != -1 || previewHoverIndex_ != -1)) {
            hoverIndex_ = -1;
            previewHoverIndex_ = -1;
            previewHoldHoverIndex_ = -1;
            previewHoldUntilMs_ = 0;
            RequestRepaint();
        }
        return 0;

    case WM_SIZE:
        minimized_ = (wParam == SIZE_MINIMIZED);
        SyncPreviewTimer();
        return 0;

    case WM_LBUTTONDOWN: {
        CommitSliderInlineEdit(true);
        // Clicking a control gives the window keyboard focus right away so the
        // focus ring can be painted during this click, not only after the
        // mouse later moves and triggers a repaint.
        SetFocus(hwnd_);
        RequestRepaint();
        int x = static_cast<short>(LOWORD(lParam));
        int y = static_cast<short>(HIWORD(lParam));
        UpdateHover(x, y);
        if (hoverIndex_ >= 0 && static_cast<size_t>(hoverIndex_) < hitItems_.size()) {
            const HitItem item = hitItems_[static_cast<size_t>(hoverIndex_)];
            if (item.kind != HitKind::HotkeyPill && capturingHotkeyId_ >= 0) {
                capturingHotkeyId_ = -1;
                RequestRepaint();
            }
            if (item.kind == HitKind::Slider) {
                focusKind_ = HitKind::Slider;
                focusId_ = item.id;
                const int trLeft = item.rect.left + S(148);
                const int trRight = item.rect.right - S(84);
                const int badgeLeft = item.rect.right - S(80);
                if (x >= badgeLeft) {
                    // Clicking the right value badge opens inline numeric editing across full config range
                    const RECT badgeRc{
                        item.rect.right - S(80), item.rect.top + S(1),
                        item.rect.right - S(2), item.rect.bottom - S(1)
                    };
                    BeginSliderInlineEdit(item.id, badgeRc);
                } else if (x >= trLeft && x <= trRight) {
                    // Only the track & thumb zone initiates dragging (clicking label just focuses!)
                    activeSliderId_ = item.id;
                    sliderDirtyPending_ = false;
                    SetCapture(hwnd);
                    UpdateSliderFromX(activeSliderId_, x);
                } else {
                    RequestRepaint();
                }
            } else {
                pressedIndex_ = hoverIndex_;
                HandleClick(item);
            }
        } else {
            if (capturingHotkeyId_ >= 0) {
                capturingHotkeyId_ = -1;
                RequestRepaint();
            }
            // Clicking blank space drops the focus ring; previously the stale
            // focusKind_/focusId_ stayed set and the ring could never be
            // dismissed with the mouse.
            if (focusKind_ != HitKind::None || focusId_ != -1) {
                focusKind_ = HitKind::None;
                focusId_ = -1;
                RequestRepaint();
            }
        }
        return 0;
    }

    case WM_RBUTTONUP: {
        int x = static_cast<short>(LOWORD(lParam));
        int y = static_cast<short>(HIWORD(lParam));
        UpdateHover(x, y);
        if (hoverIndex_ >= 0 && static_cast<size_t>(hoverIndex_) < hitItems_.size()) {
            const HitItem& item = hitItems_[static_cast<size_t>(hoverIndex_)];
            if (item.kind == HitKind::ColorSwatch && item.id == 2 && !currentCfg_.customGlowColor2Hex.empty()) {
                currentCfg_.customGlowColor2Hex.clear();
                NotifyConfigChanged(true, true);
            } else if (item.kind == HitKind::ColorSwatch && item.id == 4 && !currentCfg_.customShadowHex.empty()) {
                currentCfg_.customShadowHex.clear();
                NotifyConfigChanged(true, true);
            } else if (item.kind == HitKind::ColorSwatch && item.id == 5 && !currentCfg_.customClickColorHex.empty()) {
                currentCfg_.customClickColorHex.clear();
                NotifyConfigChanged(true, true);
            }
        }
        return 0;
    }

    case WM_LBUTTONUP: {
        int x = static_cast<short>(LOWORD(lParam));
        if (activeSliderId_ >= 0) {
            UpdateSliderFromX(activeSliderId_, x);
            FinishSliderDrag(false);
        }
        pressedIndex_ = -1;
        // Some click targets (e.g. the already-active nav tab) do not repaint
        // on their own; repaint here so the focus ring appears on release
        // instead of waiting for the next mouse move.
        RequestRepaint();
        return 0;
    }

    case WM_CAPTURECHANGED:
        FinishSliderDrag(false);
        pressedIndex_ = -1;
        RequestRepaint();
        return 0;

    case WM_MOUSEWHEEL: {
        POINT pt{ static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)) };
        ScreenToClient(hwnd, &pt);
        if (activeSliderId_ >= 0) return 0;
        CommitSliderInlineEdit(true);
        const int hitIdx = HitTestAt(pt.x, pt.y);
        const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
        if (hitIdx >= 0 && hitItems_[hitIdx].kind == HitKind::Slider &&
            (contentMaxScrollY_ == 0 || (GET_KEYSTATE_WPARAM(wParam) & MK_CONTROL))) {
            if (wheelSliderId_ != hitItems_[hitIdx].id) {
                wheelSliderId_ = hitItems_[hitIdx].id;
                wheelAccum_ = 0;
            }
            wheelAccum_ += delta;
            const int steps = wheelAccum_ / WHEEL_DELTA;
            if (steps != 0) {
                wheelAccum_ -= steps * WHEEL_DELTA;
                NudgeSlider(hitItems_[static_cast<size_t>(hitIdx)].id, steps);
            }
            return 0;
        }
        if (contentMaxScrollY_ > 0 && pt.x >= S(kRailWDip)) {
            wheelAccum_ = 0;
            const int stepPx = std::max(16, S(36));
            const int prevScroll = contentScrollY_;
            scrollRemainder_ += delta * stepPx;
            contentScrollY_ = std::clamp(contentScrollY_ - scrollRemainder_ / WHEEL_DELTA, 0, contentMaxScrollY_);
            scrollRemainder_ %= WHEEL_DELTA;
            if (contentScrollY_ != prevScroll) {
                focusKind_ = HitKind::None;
                RebuildLayout();
                RequestRepaint();
            }
            return 0;
        }
        return 0;
    }

    case WM_KEYDOWN:
    case WM_SYSKEYDOWN:
        if (capturingHotkeyId_ >= 0) {
            if (wParam == VK_ESCAPE) {
                capturingHotkeyId_ = -1;
                RequestRepaint();
                return 0;
            }
            HandleHotkeyCaptureKey(wParam);
            return 0;
        }
        if (msg == WM_SYSKEYDOWN) break;
        if (activeSliderId_ >= 0) {
            if (wParam == VK_ESCAPE) FinishSliderDrag(true);
            return 0;
        }
        if (wParam == 'Z' && (GetKeyState(VK_CONTROL) & 0x8000)) {
            UndoChange();
            return 0;
        }
        if (wParam == 'S' && (GetKeyState(VK_CONTROL) & 0x8000)) {
            SaveNow();
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            if (inlineEditHwnd_) {
                CommitSliderInlineEdit(false);
                return 0;
            }
            if (ConfirmDiscardOrSaveBeforeClose()) {
                DestroyWindow(hwnd);
            }
            return 0;
        }
        if (wParam == VK_TAB) {
            const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            MoveKeyboardFocus(shift ? -1 : 1);
            return 0;
        }
        if (HandleFocusedKey(wParam)) {
            return 0;
        }
        if (wParam >= '1' && wParam < '1' + PageCount) {
            HandleClick({HitKind::NavTab, static_cast<int>(wParam - '1')});
            return 0;
        }
        break;

    case WM_COMMAND:
        if (LOWORD(wParam) == IDCANCEL) {
            DestroyWindow(hwnd);
            return 0;
        }
        break;

    case WM_SETTINGCHANGE:
    case WM_DWMCOLORIZATIONCOLORCHANGED:
        RefreshSystemTheme();
        ApplyWindowTheme();
        RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW | RDW_FRAME);
        return 0;

    case WM_THEMECHANGED:
        ApplyWindowTheme();
        RedrawWindow(hwnd, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW | RDW_FRAME);
        return 0;

    case WM_DPICHANGED: {
        UINT newDpi = HIWORD(wParam);
        if (newDpi >= 96 && newDpi != dpi_) {
            FinishSliderDrag(false);
            CommitSliderInlineEdit(true);
            contentScrollY_ = MulDiv(contentScrollY_, newDpi, dpi_);
            dpi_ = newDpi;
            if (auto* prc = reinterpret_cast<const RECT*>(lParam)) {
                MONITORINFO mi{ sizeof(mi) };
                if (GetMonitorInfoW(MonitorFromRect(prc, MONITOR_DEFAULTTONEAREST), &mi)) {
                    const auto style = static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_STYLE));
                    const auto exStyle = static_cast<DWORD>(GetWindowLongPtrW(hwnd, GWL_EXSTYLE));
                    clientHDip_ = ClientHeightForWorkArea(mi.rcWork, dpi_, style, exStyle);
                    RECT size{ 0, 0, S(kClientWDip), S(clientHDip_) };
                    AdjustWindowRectExForDpi(&size, style, FALSE, exStyle, dpi_);
                    const int width = size.right - size.left, height = size.bottom - size.top;
                    const int left = std::max(mi.rcWork.left, std::min(prc->left, mi.rcWork.right - width));
                    const int top = std::max(mi.rcWork.top, std::min(prc->top, mi.rcWork.bottom - height));
                    SetWindowPos(hwnd, nullptr, left, top, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
                }
            }
            EnsurePreviewBitmaps();
            livePreviewBmp_.reset();
            previewLastDemoKey_ = -1;
            RebuildLayout();
            if (languagePopupOpen_) {
                RECT client{};
                GetClientRect(hwnd, &client);
                languagePopupScroll_ = ScrollPopupToFocus(LanguageOptions(), client.right, client.bottom,
                    LanguagePopupAnchorHere(hitItems_, dpi_), GetLanguagePopupMetrics(Sf(1.0f)), languagePopupFocus_, languagePopupScroll_);
            }
            RequestRepaint();
        }
        return 0;
    }

    case WM_ACTIVATE:
        if (LOWORD(wParam) == WA_INACTIVE && languagePopupOpen_) {
            CloseLanguagePopup();
            hoverIndex_ = -1;
            previewHoverIndex_ = -1;
            RequestRepaint();
        }
        break;

    case WM_CLOSE:
        FinishSliderDrag(false);
        CommitSliderInlineEdit(true);
        if (!ConfirmDiscardOrSaveBeforeClose()) {
            return 0;
        }
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        CommitSliderInlineEdit(false);
        if (previewTimerRunning_) {
            KillTimer(hwnd, kPreviewTimerId);
            previewTimerRunning_ = false;
        }
        ReleasePreviewResources();
        SetProcessWorkingSetSizeEx(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1), 0);
        history_.clear();
        activeSliderId_ = -1;
        sliderDirtyPending_ = false;
        wheelAccum_ = 0;
        scrollRemainder_ = 0;
        hoverIndex_ = -1;
        previewHoverIndex_ = -1;
        focusKind_ = HitKind::None;
        focusId_ = -1;
        minimized_ = false;
        languagePopupOpen_ = false;
        languagePopupHover_ = -1;
        languagePopupFocus_ = 0;
        languagePopupScroll_ = 0;
        capturingHotkeyId_ = -1;
        trackingMouse_ = false;
        hwnd_ = nullptr;
        if (callbacks_.onSettingsClosed) {
            callbacks_.onSettingsClosed();
        }
        return 0;

    default:
        break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace fc
