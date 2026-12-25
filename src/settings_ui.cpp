#include "localization.h"
#include "settings_ui.h"

#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <objidl.h>
#include <uxtheme.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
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
constexpr int kClientHDip = 620;
// Keep the narrow rail wide enough for its right-facing language control.
// The original 172-DIP rail left only 13 DIP between the button and divider.
constexpr int kRailWDip   = 212;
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

constexpr ThemePreset kPresetOrder[6] = {
    ThemePreset::Skydive,
    ThemePreset::Mist,
    ThemePreset::Pure,
    ThemePreset::Obsidian,
    ThemePreset::Invert,
    ThemePreset::Custom
};

enum ToggleId : int {
    TGL_SPEED_COLORS  = 1,
    TGL_SLASH_EFFECT  = 2,
    TGL_SPARKS        = 3,
    TGL_PHYSICS_BLUR  = 4,
    TGL_CLICK_PULSE   = 5,
    TGL_SHAKE_LOCATE  = 6,
    TGL_HW_CURSOR     = 7,
    TGL_AUTO_REMOTE   = 8,
    TGL_FULLSCREEN    = 9,
    TGL_EXCLUDE_CAP   = 10,
    TGL_HOTKEYS       = 11,
    TGL_AUTOSTART     = 12,
    TGL_HIDE_TRAY     = 13,
    TGL_ENABLE_TRAIL  = 14,
    TGL_ENABLE_MORPH  = 15,
    TGL_REAL_INVERT   = 16,
    TGL_BREATHING     = 17
};

enum ActionId : int {
    ACT_RESET_DEFAULTS = 1,
    ACT_OPEN_CONFIG    = 2,
    ACT_RESTORE_CURSOR = 3,
    ACT_CHECK_UPDATES  = 4,
    ACT_UIACCESS       = 5,
    ACT_LANGUAGE       = 6
};

enum SliderId : int {
    SLD_ARROW_SIZE = 0,
    SLD_GLOW_WIDTH,
    SLD_TRAIL_WIDTH,
    SLD_TRAIL_DUR,
    SLD_TRAIL_OPACITY,
    SLD_TRAIL_NODES,
    SLD_MORPH_SPEED,
    SLD_MORPH_IN,
    SLD_MORPH_OUT,
    SLD_AUTO_HIDE,
    SLD_REMOTE_SCALE,
    SLD_COUNT
};

struct SliderSpec {
    const wchar_t* label;
    float minVal;
    float maxVal;
    float step;
    bool affectsPreset;
};

constexpr SliderSpec kSliderSpecs[SLD_COUNT] = {
    { L"Pointer size",     12.0f,  56.0f,  1.0f, true  },
    { L"Glow width",       30.0f, 300.0f, 10.0f, true  },
    { L"Trail width",       3.0f,  32.0f,  0.5f, true  },
    { L"Trail duration",   60.0f, 500.0f,  5.0f, true  },
    { L"Trail opacity",     5.0f, 100.0f,  1.0f, true  },
    { L"Path nodes",       12.0f, 128.0f,  4.0f, true  },
    { L"Start speed",      40.0f, 800.0f, 10.0f, true  },
    { L"Morph-in time",    15.0f, 200.0f,  5.0f, true  },
    { L"Morph-out time",   30.0f, 300.0f,  5.0f, true  },
    { L"Idle auto-hide",    0.0f,  30.0f,  1.0f, false },
    { L"HW pointer size",  20.0f, 250.0f,  5.0f, false }
};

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
    Gdiplus::Color toggleThumb;
    Gdiplus::Color success;
    Gdiplus::Color successSoft;
    Gdiplus::Color popupShadow;
    COLORREF captionColorRef;
};

Palette MakePalette(bool dark) {
    if (dark) {
        return {
            Gdiplus::Color(255, 18, 21, 28),    // railBg
            Gdiplus::Color(255, 36, 42, 56),    // railDivider
            Gdiplus::Color(255, 22, 26, 35),    // canvasBg
            Gdiplus::Color(255, 29, 34, 46),    // cardBg
            Gdiplus::Color(255, 43, 50, 68),    // cardBorder
            Gdiplus::Color(255, 36, 43, 58),    // tileBg
            Gdiplus::Color(255, 45, 54, 73),    // tileHover
            Gdiplus::Color(255, 56, 66, 88),    // tileBorder
            Gdiplus::Color(255, 13, 17, 25),    // previewBg
            Gdiplus::Color(255, 56, 189, 248),  // accent (#38BDF8)
            Gdiplus::Color(38, 56, 189, 248),   // accentSoft
            Gdiplus::Color(255, 56, 189, 248),  // accentBorder
            Gdiplus::Color(255, 241, 245, 249), // textPrimary
            Gdiplus::Color(255, 160, 174, 194), // textSecondary
            Gdiplus::Color(255, 108, 122, 145), // textMuted
            Gdiplus::Color(255, 48, 56, 74),    // trackBg
            Gdiplus::Color(255, 54, 63, 84),    // toggleOffBg
            Gdiplus::Color(255, 248, 250, 252), // toggleThumb
            Gdiplus::Color(255, 34, 197, 94),   // success
            Gdiplus::Color(36, 34, 197, 94),    // successSoft
            Gdiplus::Color(130, 0, 0, 0),       // floating panel shadow
            RGB(18, 21, 28)
        };
    }
    return {
        Gdiplus::Color(255, 239, 243, 249), // railBg
        Gdiplus::Color(255, 218, 225, 236), // railDivider
        Gdiplus::Color(255, 246, 248, 252), // canvasBg
        Gdiplus::Color(255, 255, 255, 255), // cardBg
        Gdiplus::Color(255, 224, 231, 240), // cardBorder
        Gdiplus::Color(255, 242, 245, 250), // tileBg
        Gdiplus::Color(255, 231, 238, 248), // tileHover
        Gdiplus::Color(255, 206, 216, 230), // tileBorder
        Gdiplus::Color(255, 17, 22, 33),    // previewBg (keep previews crisp dark so glows & origami shine!)
        Gdiplus::Color(255, 2, 132, 199),   // accent (#0284C7)
        Gdiplus::Color(28, 2, 132, 199),    // accentSoft
        Gdiplus::Color(255, 2, 132, 199),   // accentBorder
        Gdiplus::Color(255, 15, 23, 42),    // textPrimary
        Gdiplus::Color(255, 71, 85, 105),   // textSecondary
        Gdiplus::Color(255, 128, 142, 162), // textMuted
        Gdiplus::Color(255, 216, 224, 235), // trackBg
        Gdiplus::Color(255, 196, 206, 220), // toggleOffBg
        Gdiplus::Color(255, 255, 255, 255), // toggleThumb
        Gdiplus::Color(255, 22, 163, 74),   // success
        Gdiplus::Color(28, 22, 163, 74),    // successSoft
        Gdiplus::Color(72, 15, 23, 42),     // floating panel shadow
        RGB(239, 243, 249)
    };
}

bool QueryWindowsDarkMode() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        DWORD val = 0;
        DWORD sz = sizeof(val);
        LONG r = RegQueryValueExW(hKey, L"AppsUseLightTheme", nullptr, nullptr, reinterpret_cast<LPBYTE>(&val), &sz);
        RegCloseKey(hKey);
        if (r == ERROR_SUCCESS) {
            return (val == 0);
        }
    }
    return true;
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

std::string VkToKeyName(WPARAM vk) {
    if (vk >= 'A' && vk <= 'Z') return std::string(1, static_cast<char>(vk));
    if (vk >= '0' && vk <= '9') return std::string(1, static_cast<char>(vk));
    if (vk >= VK_F1 && vk <= VK_F12) return "F" + std::to_string(static_cast<int>(vk - VK_F1 + 1));
    switch (vk) {
    case VK_SPACE:  return "Space";
    case VK_INSERT: return "Insert";
    case VK_DELETE: return "Delete";
    case VK_HOME:   return "Home";
    case VK_END:    return "End";
    case VK_PRIOR:  return "PageUp";
    case VK_NEXT:   return "PageDown";
    case VK_UP:     return "Up";
    case VK_DOWN:   return "Down";
    case VK_LEFT:   return "Left";
    case VK_RIGHT:  return "Right";
    case VK_OEM_3:  return "`";
    default:        return {};
    }
}

float GetSliderValue(const AppConfig& cfg, int sliderId) {
    switch (sliderId) {
    case SLD_ARROW_SIZE:    return cfg.arrowSize;
    case SLD_GLOW_WIDTH:    return cfg.glowWidth * 100.0f;
    case SLD_TRAIL_WIDTH:   return cfg.trailWidth;
    case SLD_TRAIL_DUR:     return cfg.trailDurationMs;
    case SLD_TRAIL_OPACITY: return cfg.trailOpacity * 100.0f;
    case SLD_TRAIL_NODES:   return static_cast<float>(cfg.maxTrailNodes);
    case SLD_MORPH_SPEED:   return cfg.morphStartSpeed;
    case SLD_MORPH_IN:      return cfg.morphInMs;
    case SLD_MORPH_OUT:     return cfg.morphOutMs;
    case SLD_AUTO_HIDE:     return cfg.autoHideDelaySec;
    case SLD_REMOTE_SCALE:  return cfg.remoteCursorScale * 100.0f;
    default:                return 0.0f;
    }
}

void SetSliderValue(AppConfig& cfg, int sliderId, float val) {
    switch (sliderId) {
    case SLD_ARROW_SIZE:    cfg.arrowSize = std::round(val); break;
    case SLD_GLOW_WIDTH:    cfg.glowWidth = std::clamp(std::round(val / 10.0f) * 0.1f, 0.30f, 3.00f); break;
    case SLD_TRAIL_WIDTH:   cfg.trailWidth = std::round(val * 2.0f) * 0.5f; break;
    case SLD_TRAIL_DUR:     cfg.trailDurationMs = std::round(val); break;
    case SLD_TRAIL_OPACITY: cfg.trailOpacity = std::clamp(std::round(val) / 100.0f, 0.05f, 1.0f); break;
    case SLD_TRAIL_NODES:   cfg.maxTrailNodes = std::clamp(static_cast<int>(std::lround(val)), 12, 128); break;
    case SLD_MORPH_SPEED:
        cfg.morphStartSpeed = std::round(val);
        cfg.morphFullSpeed = std::max(cfg.morphStartSpeed + 480.0f, 920.0f);
        break;
    case SLD_MORPH_IN:      cfg.morphInMs = std::round(val); break;
    case SLD_MORPH_OUT:     cfg.morphOutMs = std::round(val); break;
    case SLD_AUTO_HIDE:     cfg.autoHideDelaySec = std::round(val); break;
    case SLD_REMOTE_SCALE:  cfg.remoteCursorScale = std::clamp(std::round(val) / 100.0f, 0.20f, 2.50f); break;
    default: break;
    }
}

std::wstring FormatSliderValue(const AppConfig& cfg, int sliderId) {
    wchar_t buf[32]{};
    switch (sliderId) {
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
    default:
        break;
    }
    return buf;
}

void DrawPillToggle(Gdiplus::Graphics& g, float x, float y, float w, float h, bool on, bool hover, const Palette& pal) {
    Gdiplus::Color trackC = on ? pal.accent : (hover ? pal.tileBorder : pal.toggleOffBg);
    Gdiplus::SolidBrush trackBr(trackC);
    FillRoundRect(g, trackBr, x, y, w, h, h * 0.5f);

    float pad = h * 0.16f;
    float knobD = h - pad * 2.0f;
    float kx = on ? (x + w - pad - knobD) : (x + pad);
    float ky = y + pad;
    Gdiplus::SolidBrush knobBr(pal.toggleThumb);
    g.FillEllipse(&knobBr, kx, ky, knobD, knobD);
}

void DrawNavIcon(Gdiplus::Graphics& g, int tabIdx, float cx, float cy, float sz, Gdiplus::Color c) {
    Gdiplus::Pen pen(c, std::max(1.4f, sz * 0.11f));
    pen.SetLineCap(Gdiplus::LineCapRound, Gdiplus::LineCapRound, Gdiplus::DashCapRound);
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    Gdiplus::SolidBrush br(c);

    if (tabIdx == 0) {
        // Sparkle / appearance icon
        Gdiplus::PointF pts[8] = {
            { cx, cy - sz * 0.48f },
            { cx + sz * 0.13f, cy - sz * 0.13f },
            { cx + sz * 0.48f, cy },
            { cx + sz * 0.13f, cy + sz * 0.13f },
            { cx, cy + sz * 0.48f },
            { cx - sz * 0.13f, cy + sz * 0.13f },
            { cx - sz * 0.48f, cy },
            { cx - sz * 0.13f, cy - sz * 0.13f }
        };
        g.DrawPolygon(&pen, pts, 8);
    } else if (tabIdx == 1) {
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

void DrawPresetBadge(Gdiplus::Graphics& g, ThemePreset preset, const AppConfig& liveCfg, float x, float y, float sz) {
    // Crisp dark circular/rounded badge showing the preset's actual 3-color signature
    Gdiplus::SolidBrush darkBr(Gdiplus::Color(255, 14, 18, 28));
    FillRoundRect(g, darkBr, x, y, sz, sz, sz * 0.30f);

    if (preset == ThemePreset::Custom) {
        // Multi-hue spectrum ring representing custom tuning
        const Gdiplus::Color cols[4] = {
            Gdiplus::Color(255, 56, 189, 248),
            Gdiplus::Color(255, 168, 85, 247),
            Gdiplus::Color(255, 244, 114, 182),
            Gdiplus::Color(255, 52, 211, 153)
        };
        float pad = sz * 0.22f;
        float d = sz - pad * 2.0f;
        for (int i = 0; i < 4; ++i) {
            Gdiplus::Pen ap(cols[i], std::max(2.0f, sz * 0.12f));
            g.DrawArc(&ap, x + pad, y + pad, d, d, i * 90.0f - 45.0f, 82.0f);
        }
        Gdiplus::SolidBrush cBr(Gdiplus::Color(255, 241, 245, 249));
        float cd = sz * 0.22f;
        g.FillEllipse(&cBr, x + (sz - cd) * 0.5f, y + (sz - cd) * 0.5f, cd, cd);
        return;
    }

    AppConfig sample = liveCfg;
    sample.ApplyPreset(preset);
    ThemeColors tc = sample.ResolveTheme();

    if (preset == ThemePreset::Invert) {
        // Split light/dark diagonal badge for Invert
        Gdiplus::GraphicsPath clipPath;
        AddRoundRect(clipPath, x, y, sz, sz, sz * 0.30f);
        Gdiplus::GraphicsState st = g.Save();
        g.SetClip(&clipPath);
        Gdiplus::PointF tri[3] = { { x + sz, y }, { x + sz, y + sz }, { x, y + sz } };
        Gdiplus::SolidBrush lightBr(Gdiplus::Color(255, 236, 242, 250));
        g.FillPolygon(&lightBr, tri, 3);
        g.Restore(st);
    } else if (preset == ThemePreset::Obsidian) {
        Gdiplus::SolidBrush lightBg(Gdiplus::Color(255, 234, 239, 246));
        FillRoundRect(g, lightBg, x, y, sz, sz, sz * 0.30f);
    }

    // Mini glowing comet dot + halo inside the badge
    float cx = x + sz * 0.50f;
    float cy = y + sz * 0.50f;
    float rOuter = sz * 0.34f;
    float rInner = sz * 0.20f;
    Gdiplus::SolidBrush glowBr(ToGpColor(tc.trailEdge, 0.55f));
    g.FillEllipse(&glowBr, cx - rOuter, cy - rOuter, rOuter * 2.0f, rOuter * 2.0f);

    Gdiplus::SolidBrush coreBr(ToGpColor(tc.arrowFill, 0.96f));
    g.FillEllipse(&coreBr, cx - rInner, cy - rInner, rInner * 2.0f, rInner * 2.0f);

    Gdiplus::Pen rimP(ToGpColor(tc.arrowRim, 0.92f), std::max(1.2f, sz * 0.065f));
    g.DrawEllipse(&rimP, cx - rInner, cy - rInner, rInner * 2.0f, rInner * 2.0f);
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
    for (auto& b : cursorPreviews_) b.reset();
    customSkinPreview_.reset();
    for (auto& b : trailPreviews_) b.reset();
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

void SettingsUI::RefreshSystemTheme() {
    darkMode_ = QueryWindowsDarkMode();
}

void SettingsUI::ApplyWindowTheme() {
    if (!hwnd_) return;
    BOOL useDark = darkMode_ ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd_, 20, &useDark, sizeof(useDark)); // DWMWA_USE_IMMERSIVE_DARK_MODE
    DWORD cornerPref = 2; // DWMWCP_ROUND
    DwmSetWindowAttribute(hwnd_, 33, &cornerPref, sizeof(cornerPref));
    const Palette pal = MakePalette(darkMode_);
    COLORREF cap = pal.captionColorRef;
    DwmSetWindowAttribute(hwnd_, 35, &cap, sizeof(cap)); // DWMWA_CAPTION_COLOR (Win11+)
    if (tooltipHwnd_) {
        SetWindowTheme(tooltipHwnd_, darkMode_ ? L"DarkMode_Explorer" : nullptr, nullptr);
        DwmSetWindowAttribute(tooltipHwnd_, 20, &useDark, sizeof(useDark));
    }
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
    currentCfg_ = cfg;
    currentAutoStart_ = autoStart;
    currentUIAccess_ = uiAccessActive;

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

    HICON bigIcon = static_cast<HICON>(LoadImageW(
        hInstance_, MAKEINTRESOURCEW(101), IMAGE_ICON,
        GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR));
    HICON smIcon = static_cast<HICON>(LoadImageW(
        hInstance_, MAKEINTRESOURCEW(101), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR));

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = StaticWndProc;
    wc.hInstance = hInstance_;
    wc.hIcon = bigIcon ? bigIcon : (windowIcon ? windowIcon : LoadIconW(nullptr, IDI_APPLICATION));
    wc.hIconSm = smIcon ? smIcon : wc.hIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kSettingsClassName;
    RegisterClassExW(&wc);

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

    RECT wr{ 0, 0, S(kClientWDip), S(kClientHDip) };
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
        RECT r2{ 0, 0, S(kClientWDip), S(kClientHDip) };
        AdjustWindowRectExForDpi(&r2, style, FALSE, exStyle, dpi_);
        int w2 = r2.right - r2.left;
        int h2 = r2.bottom - r2.top;
        int x2 = std::max(mi.rcWork.left + 8, mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - w2) / 2);
        int y2 = std::max(mi.rcWork.top + 8,  mi.rcWork.top  + ((mi.rcWork.bottom - mi.rcWork.top) - h2) / 2);
        SetWindowPos(hwnd_, nullptr, x2, y2, w2, h2, SWP_NOZORDER | SWP_NOACTIVATE);
    }

    tooltipHwnd_ = CreateWindowExW(
        WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr,
        WS_POPUP | TTS_NOPREFIX | TTS_ALWAYSTIP,
        CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
        hwnd_, nullptr, hInstance_, nullptr);
    if (tooltipHwnd_) {
        SendMessageW(tooltipHwnd_, TTM_SETMAXTIPWIDTH, 0, S(260));
        TOOLINFOW ti{};
        ti.cbSize = sizeof(ti);
        ti.uFlags = TTF_SUBCLASS;
        ti.hwnd = hwnd_;
        ti.uId = 1;
        ti.lpszText = const_cast<LPWSTR>(L"");
        SendMessageW(tooltipHwnd_, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&ti));
    }

    ApplyWindowTheme();
    EnsurePreviewBitmaps();
    RebuildLayout();

    ShowWindow(hwnd_, SW_SHOW);
    UpdateWindow(hwnd_);
    SetForegroundWindow(hwnd_);
}

void SettingsUI::SyncFromState(bool enabled, const AppConfig& cfg, bool autoStart, bool uiAccessActive) {
    currentEnabled_ = enabled;
    currentCfg_ = cfg;
    currentAutoStart_ = autoStart;
    currentUIAccess_ = uiAccessActive;
    if (!IsOpen()) return;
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

void SettingsUI::Close() {
    if (hwnd_ && IsWindow(hwnd_)) {
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
    tooltipHwnd_ = nullptr;
}

void SettingsUI::RequestRepaint() {
    if (hwnd_ && IsWindow(hwnd_)) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void SettingsUI::SetTooltipText(const std::wstring& text, const RECT& area) {
    if (!tooltipHwnd_) return;
    if (text == lastTooltipText_ && (text.empty() || (area.left == tooltipAnchor_.x && area.top == tooltipAnchor_.y))) return;
    lastTooltipText_ = text;
    tooltipAnchor_ = { area.left, area.top };

    TOOLINFOW ti{};
    ti.cbSize = sizeof(ti);
    ti.hwnd = hwnd_;
    ti.uId = 1;
    ti.rect = area;
    ti.lpszText = const_cast<LPWSTR>(text.c_str());
    SendMessageW(tooltipHwnd_, TTM_NEWTOOLRECTW, 0, reinterpret_cast<LPARAM>(&ti));
    SendMessageW(tooltipHwnd_, TTM_UPDATETIPTEXTW, 0, reinterpret_cast<LPARAM>(&ti));
    SendMessageW(tooltipHwnd_, TTM_ACTIVATE, text.empty() ? FALSE : TRUE, 0);
}

void SettingsUI::EnsurePreviewBitmaps() {
    const float dpiScale = static_cast<float>(dpi_) / 96.0f;
    char keyBuf[640]{};
    std::snprintf(
        keyBuf, sizeof(keyBuf),
        "%d|%s|%s|%s|%s|%s|%.2f|%.2f|%.2f|%u",
        static_cast<int>(currentCfg_.preset),
        currentCfg_.customColorHex.c_str(),
        currentCfg_.customAccentHex.c_str(),
        currentCfg_.customGlowColor2Hex.c_str(),
        currentCfg_.customTrailHex.c_str(),
        currentCfg_.customSkinPath.c_str(),
        currentCfg_.arrowOpacity,
        currentCfg_.glowStrength,
        currentCfg_.glowWidth,
        dpi_);
    if (previewCacheKey_ == keyBuf && cursorPreviews_[0] && trailPreviews_[0]) {
        return;
    }
    previewCacheKey_ = keyBuf;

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

void SettingsUI::RebuildLayout() {
    hitItems_.clear();
    auto add = [&](HitKind k, int id, int x, int y, int w, int h, const wchar_t* tip = L"") {
        RECT r{ S(x), S(y), S(x + w), S(y + h) };
        hitItems_.push_back({ k, id, r, tip ? tip : L"" });
    };

    // --- Left Rail (always visible) ---
    add(HitKind::MasterToggle, 0, 12, 82, 148, 44, fc::i18n::Tr(L"Enable or pause dynamic cursor effects (Ctrl+Alt+M)"));
    add(HitKind::NavTab, 0, 12, 140, 148, 40, fc::i18n::Tr(L"Presets, pointer/trail shapes and colors"));
    add(HitKind::NavTab, 1, 12, 186, 148, 40, fc::i18n::Tr(L"Sizes, trail motion, transitions and physics"));
    add(HitKind::NavTab, 2, 12, 232, 148, 40, fc::i18n::Tr(L"CPU/GPU tile rendering, hardware pointer and system integration"));

    add(HitKind::ActionButton, ACT_LANGUAGE, 12, 383, 148, 40, fc::i18n::Tr(L"Choose interface language"));
    add(HitKind::ActionButton, ACT_RESET_DEFAULTS, 12, 446, 148, 34, fc::i18n::Tr(L"Restore factory defaults"));
    add(HitKind::ActionButton, ACT_OPEN_CONFIG,    12, 486, 148, 34, fc::i18n::Tr(L"Open config.json in an external editor"));
    add(HitKind::ActionButton, ACT_RESTORE_CURSOR, 12, 526, 148, 34, fc::i18n::Tr(L"Restore native Windows cursors now"));
    add(HitKind::ActionButton, ACT_CHECK_UPDATES,  12, 566, 148, 34, fc::i18n::Tr(L"Check GitHub Releases for updates"));

    // --- Right Content Pane (x = 190..722, card width = 532, symmetrical 14px inner margin -> x = 204..708, inner = 504) ---
    if (activeTab_ == 0) {
        // Card 1: 6 Game-Style Presets (2 rows x 3 cols: 3*162 + 2*9 = 504)
        for (int i = 0; i < 6; ++i) {
            int col = i % 3;
            int row = i / 3;
            int px = 204 + col * 171;
            int py = 80 + row * 50;
            const wchar_t* tip = (kPresetOrder[i] == ThemePreset::Custom)
                ? fc::i18n::Tr(L"Changing preset parameters selects Custom and retains your settings")
                : fc::i18n::Tr(L"Switch visual presets without changing engine or system options");
            add(HitKind::PresetTile, i, px, py, 162, 42, tip);
        }

        // Card 2: 8 Pure-Graphical Cursor Tiles (8*58 + 7*6 = 506, x = 203..709) + 5 Trail Tiles + 4 Color Swatches
        for (int i = 0; i < 8; ++i) {
            const wchar_t* tip = CursorStyleDisplayName(static_cast<CursorStyle>(i));
            if (i == static_cast<int>(CursorStyle::Native)) {
                tip = fc::i18n::Tr(L"Keep genuine Windows system cursor and draw fluid trails only");
            } else if (i == static_cast<int>(CursorStyle::CustomSkin)) {
                tip = fc::i18n::Tr(L"Import custom .cur / .ani / .png cursor skin (click again to change)");
            }
            add(HitKind::CursorTile, i, 203 + i * 64, 220, 58, 54, tip);
        }
        for (int i = 0; i < 5; ++i) {
            add(HitKind::TrailTile, i, 205 + i * 102, 302, 94, 54,
                TrailStyleDisplayName(static_cast<TrailStyle>(i)));
        }
        // 4 Color Swatches across 504px (4*120 + 3*8 = 504): Pointer, Glow 1, Glow 2 (gradient), Trail
        add(HitKind::ColorSwatch, 0, 204,       384, 120, 42, fc::i18n::Tr(L"Choose pointer color (switches to Custom)"));
        add(HitKind::ColorSwatch, 1, 204 + 128, 384, 120, 42, fc::i18n::Tr(L"Choose glow/outline color (switches to Custom)"));
        add(HitKind::ColorSwatch, 2, 204 + 256, 384, 120, 42, fc::i18n::Tr(L"Choose second glow color for gradient (right-click to clear)"));
        add(HitKind::ColorSwatch, 3, 204 + 384, 384, 120, 42, fc::i18n::Tr(L"Choose trail color (switches to Custom)"));

        // Card 3: Morph Animation (2 cards) + Speed Effects (3 pills) + Real-time Invert & Breathing Glow (2 pills)
        add(HitKind::MorphTile, 0, 204,       476, 247, 42,
            fc::i18n::Tr(L"Default: stretch along the shape without rotating"));
        add(HitKind::MorphTile, 1, 204 + 257, 476, 247, 42,
            fc::i18n::Tr(L"Classic: rotate toward movement, then return along an arc"));

        add(HitKind::ToggleSwitch, TGL_SPEED_COLORS, 204,       526, 162, 32, fc::i18n::Tr(L"Brighter trail core at higher speeds"));
        add(HitKind::ToggleSwitch, TGL_SLASH_EFFECT, 204 + 171, 526, 162, 32, fc::i18n::Tr(L"Sharp highlight during fast movement"));
        add(HitKind::ToggleSwitch, TGL_SPARKS,       204 + 342, 526, 162, 32, fc::i18n::Tr(L"Small sparks behind fast movement"));

        add(HitKind::ToggleSwitch, TGL_REAL_INVERT,  204,       564, 247, 32, fc::i18n::Tr(L"True Windows hardware XOR background-inverting cursor"));
        add(HitKind::ToggleSwitch, TGL_BREATHING,    204 + 257, 564, 247, 32, fc::i18n::Tr(L"Subtle sinusoidal breathing glow while resting"));
    } else if (activeTab_ == 1) {
        // Card 1: 6 Size, Glow & Trail Sliders (full inner width 504)
        for (int i = 0; i < 6; ++i) {
            const wchar_t* tip = (i == SLD_GLOW_WIDTH)
                ? fc::i18n::Tr(L"Adjust cursor and trail outer glow thickness")
                : fc::i18n::Tr(kSliderSpecs[i].label);
            add(HitKind::Slider, i, 204, 68 + i * 29, 504, 25, tip);
        }
        // Card 2: 5 Morph & Response Sliders
        for (int i = 0; i < 5; ++i) {
            const int sid = i + 6;
            const wchar_t* tip = (sid == SLD_REMOTE_SCALE)
                ? fc::i18n::Tr(L"Adjust hardware pointer size in hardware and remote modes")
                : fc::i18n::Tr(kSliderSpecs[sid].label);
            add(HitKind::Slider, sid, 204, 286 + i * 30, 504, 25, tip);
        }
        // Card 3: Trail/Morph master switches (2 cols) + 3 Physics & Interaction toggles (3 cols)
        add(HitKind::ToggleSwitch, TGL_ENABLE_TRAIL, 204,       488, 247, 38, fc::i18n::Tr(L"Show fluid trail behind fast cursor movement"));
        add(HitKind::ToggleSwitch, TGL_ENABLE_MORPH, 204 + 257, 488, 247, 38, fc::i18n::Tr(L"Melt cursor smoothly into trail during fast movement"));

        add(HitKind::ToggleSwitch, TGL_PHYSICS_BLUR, 204,       536, 162, 40, fc::i18n::Tr(L"Motion blur based on physical movement per frame"));
        add(HitKind::ToggleSwitch, TGL_CLICK_PULSE,  204 + 171, 536, 162, 40, fc::i18n::Tr(L"Brief scale and glow pulse when left-clicking"));
        add(HitKind::ToggleSwitch, TGL_SHAKE_LOCATE, 204 + 342, 536, 162, 40, fc::i18n::Tr(L"Enlarge pointer when shaking the mouse rapidly"));
    } else {
        // Card 1: 3 Render Engine Cards (3*162 + 2*9 = 504)
        add(HitKind::EngineCard, 0, 204,       80, 162, 80, fc::i18n::Tr(L"CPU tile rendering: about 5 MB RAM, no GPU driver loaded"));
        add(HitKind::EngineCard, 1, 204 + 171, 80, 162, 80, fc::i18n::Tr(L"Hybrid CPU/GPU tiles with automatic CPU fallback when GPU is busy"));
        add(HitKind::EngineCard, 2, 204 + 342, 80, 162, 80, fc::i18n::Tr(L"GPU-first tiles, automatic CPU fallback if unavailable or timed out"));

        // Card 2: Hardware Cursor Toggles (full inner width 504)
        add(HitKind::ToggleSwitch, TGL_HW_CURSOR,   204, 212, 504, 30, fc::i18n::Tr(L"Render pointer through the hardware cursor; overlay only draws trails"));
        add(HitKind::ToggleSwitch, TGL_AUTO_REMOTE, 204, 246, 504, 30, fc::i18n::Tr(L"Switch to hardware cursor in Parsec/RDP sessions"));

        // Card 3: System & Behavior Toggles + Live Hotkey Rebind Pills (2-col balanced: 2*247 + 10 = 504)
        add(HitKind::ToggleSwitch, TGL_FULLSCREEN,  204,       322, 247, 30, fc::i18n::Tr(L"Pause in fullscreen games, but retain effects in fullscreen browser video"));
        add(HitKind::ToggleSwitch, TGL_EXCLUDE_CAP, 204 + 257, 322, 247, 30, fc::i18n::Tr(L"Hide dynamic cursor from screen captures and recordings"));
        add(HitKind::ToggleSwitch, TGL_HOTKEYS,     204,       358, 247, 30, fc::i18n::Tr(L"Free Ctrl+Alt+M and Ctrl+Alt+S for other apps"));
        add(HitKind::ToggleSwitch, TGL_AUTOSTART,   204 + 257, 358, 247, 30, fc::i18n::Tr(L"Launch FluidCursor in the background when signing in"));
        add(HitKind::ToggleSwitch, TGL_HIDE_TRAY,   204,       394, 247, 30, fc::i18n::Tr(L"Hide tray icon; run FluidCursor.exe again to open Settings"));

        const wchar_t* hkTip0 = (currentCfg_.enableHotkeys && hotkeyConflict_[0])
            ? fc::i18n::Tr(L"Hotkey conflict: already used by another app (click to change)")
            : fc::i18n::Tr(L"Click and press a new key combination (Esc to cancel)");
        const wchar_t* hkTip1 = (currentCfg_.enableHotkeys && hotkeyConflict_[1])
            ? fc::i18n::Tr(L"Hotkey conflict: already used by another app (click to change)")
            : fc::i18n::Tr(L"Click and press a new key combination (Esc to cancel)");
        add(HitKind::HotkeyPill,   0,               204,       434, 247, 36, hkTip0);
        add(HitKind::HotkeyPill,   1,               204 + 257, 434, 247, 36, hkTip1);

        // Card 4: UIAccess Action Button (right-aligned flush to x = 708)
        add(HitKind::ActionButton, ACT_UIACCESS, 590, 532, 118, 38,
            fc::i18n::Tr(L"Enable system UI overlay over Start, system controls and IME candidate windows"));
    }
}

void SettingsUI::Paint(HDC hdc) {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    PaintCanvas(hdc, rc.right - rc.left, rc.bottom - rc.top);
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

        const Palette pal = MakePalette(darkMode_);
        const ThemeColors liveTheme = currentCfg_.ResolveTheme();
        const ThemePreset activePreset =
            (currentCfg_.preset == ThemePreset::Custom)
                ? ThemePreset::Custom
                : currentCfg_.DetectMatchingPreset();
        const int engineMode = (!currentCfg_.gpuAcceleration) ? 0 : (currentCfg_.cpuRendering ? 1 : 2);

        Gdiplus::FontFamily ff(L"Microsoft YaHei UI");
        Gdiplus::Font fBrand(&ff, Sf(13.0f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fPageTitle(&ff, Sf(15.0f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fCardTitle(&ff, Sf(12.5f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fBody(&ff, Sf(12.0f), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font fBodyBold(&ff, Sf(12.0f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fSmall(&ff, Sf(10.8f), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font fMicro(&ff, Sf(10.0f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::FontFamily ffMono(L"Consolas");
        Gdiplus::Font fMono(&ffMono, Sf(11.2f), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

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

        // 2. Left Rail Branding
        {
            // Glowing mini Skydive emblem
            float bx = Sf(16.0f), by = Sf(20.0f), bsz = Sf(32.0f);
            Gdiplus::SolidBrush embBg(Gdiplus::Color(255, 16, 24, 39));
            FillRoundRect(g, embBg, bx, by, bsz, bsz, Sf(9.0f));
            Gdiplus::Pen embRim(Gdiplus::Color(160, 56, 189, 248), Sf(1.1f));
            DrawRoundRect(g, embRim, bx + 0.5f, by + 0.5f, bsz - 1.0f, bsz - 1.0f, Sf(9.0f));
            if (cursorPreviews_[0]) {
                g.DrawImage(cursorPreviews_[0].get(),
                    Gdiplus::RectF(bx + Sf(1.0f), by + Sf(1.0f), bsz - Sf(2.0f), bsz - Sf(2.0f)));
            }

            drawText(L"FluidCursor", -1, &fBrand,
                Gdiplus::RectF(Sf(56.0f), Sf(18.0f), Sf(106.0f), Sf(20.0f)), &sfLeft, &brPrimary);

            // Version pill
            Gdiplus::SolidBrush vBg(pal.accentSoft);
            FillRoundRect(g, vBg, Sf(56.0f), Sf(39.0f), Sf(46.0f), Sf(16.0f), Sf(8.0f));
            std::wstring vTxt = std::wstring(L"v") + kAppVersionW;
            drawText(vTxt.c_str(), -1, &fMicro,
                Gdiplus::RectF(Sf(56.0f), Sf(39.0f), Sf(46.0f), Sf(16.0f)), &sfCenter, &brAccent);
        }

        // 3. Left Rail Status Summary Pill (shows active Preset + Engine live on every tab!)
        {
            float sx = Sf(12.0f), sy = Sf(296.0f), sw = Sf(148.0f), sh = Sf(78.0f);
            Gdiplus::SolidBrush cardBr(pal.cardBg);
            Gdiplus::Pen cardPen(pal.cardBorder, 1.0f);
            FillRoundRect(g, cardBr, sx, sy, sw, sh, Sf(10.0f));
            DrawRoundRect(g, cardPen, sx + 0.5f, sy + 0.5f, sw - 1.0f, sh - 1.0f, Sf(10.0f));

            drawText(fc::i18n::Tr(L"Current preset"), -1, &fSmall,
                Gdiplus::RectF(sx + Sf(12.0f), sy + Sf(8.0f), sw - Sf(24.0f), Sf(16.0f)), &sfLeft, &brMuted);
            drawText(PresetDisplayName(activePreset), -1, &fBodyBold,
                Gdiplus::RectF(sx + Sf(12.0f), sy + Sf(25.0f), sw - Sf(24.0f), Sf(18.0f)), &sfLeft, &brPrimary);

            const wchar_t* engLabel = (engineMode == 0) ? fc::i18n::Tr(L"CPU only | no VRAM")
                                    : (engineMode == 1) ? fc::i18n::Tr(L"CPU+GPU")
                                                        : fc::i18n::Tr(L"GPU first");
            Gdiplus::SolidBrush eBg(pal.accentSoft);
            FillRoundRect(g, eBg, sx + Sf(10.0f), sy + Sf(49.0f), sw - Sf(20.0f), Sf(20.0f), Sf(6.0f));
            drawText(engLabel, -1, &fMicro,
                Gdiplus::RectF(sx + Sf(10.0f), sy + Sf(49.0f), sw - Sf(20.0f), Sf(20.0f)), &sfCenter, &brAccent);
        }

        // Subtle divider above rail utilities
        g.DrawLine(&divPen, Sf(16.0f), Sf(434.0f), Sf(156.0f), Sf(434.0f));

        // 4. Right Content Area: Page Header + Static Card Shells
        auto drawCardShell = [&](int x, int y, int w, int h, const wchar_t* title, const wchar_t* rightHint = nullptr) {
            Gdiplus::SolidBrush cBr(pal.cardBg);
            Gdiplus::Pen cPen(pal.cardBorder, 1.0f);
            FillRoundRect(g, cBr, Sf(static_cast<float>(x)), Sf(static_cast<float>(y)),
                          Sf(static_cast<float>(w)), Sf(static_cast<float>(h)), Sf(12.0f));
            DrawRoundRect(g, cPen, Sf(static_cast<float>(x)) + 0.5f, Sf(static_cast<float>(y)) + 0.5f,
                          Sf(static_cast<float>(w)) - 1.0f, Sf(static_cast<float>(h)) - 1.0f, Sf(12.0f));
            if (title && *title) {
                drawText(title, -1, &fCardTitle,
                    Gdiplus::RectF(Sf(static_cast<float>(x + 14)), Sf(static_cast<float>(y + 10)),
                                   Sf(220.0f), Sf(20.0f)), &sfLeft, &brPrimary);
            }
            if (rightHint && *rightHint) {
                drawText(rightHint, -1, &fSmall,
                    Gdiplus::RectF(Sf(static_cast<float>(x + 200)), Sf(static_cast<float>(y + 11)),
                                   Sf(static_cast<float>(w - 214)), Sf(18.0f)), &sfRight, &brMuted);
            }
        };

        if (activeTab_ == 0) {
            drawText(fc::i18n::Tr(L"Appearance & presets"), -1, &fPageTitle,
                Gdiplus::RectF(Sf(190.0f), Sf(12.0f), Sf(240.0f), Sf(24.0f)), &sfLeft, &brPrimary);
            drawText(fc::i18n::Tr(L"Changes apply immediately"), -1, &fSmall,
                Gdiplus::RectF(Sf(500.0f), Sf(15.0f), Sf(222.0f), Sf(18.0f)), &sfRight, &brMuted);

            drawCardShell(190, 44, 532, 142, fc::i18n::Tr(L"Visual preset"), fc::i18n::Tr(L"Edits below switch to Custom"));
            {
                Gdiplus::SolidBrush cBr(pal.cardBg);
                Gdiplus::Pen cPen(pal.cardBorder, 1.0f);
                FillRoundRect(g, cBr, Sf(190.0f), Sf(194.0f), Sf(532.0f), Sf(244.0f), Sf(12.0f));
                DrawRoundRect(g, cPen, Sf(190.0f) + 0.5f, Sf(194.0f) + 0.5f, Sf(532.0f) - 1.0f, Sf(244.0f) - 1.0f, Sf(12.0f));
                drawText(fc::i18n::Tr(L"Pointer style"), -1, &fCardTitle, Gdiplus::RectF(Sf(204.0f), Sf(199.0f), Sf(140.0f), Sf(18.0f)), &sfLeft, &brPrimary);
                drawText(fc::i18n::Tr(L"Hover to preview name"), -1, &fSmall, Gdiplus::RectF(Sf(520.0f), Sf(200.0f), Sf(186.0f), Sf(16.0f)), &sfRight, &brMuted);
                drawText(fc::i18n::Tr(L"Trail style"), -1, &fCardTitle, Gdiplus::RectF(Sf(204.0f), Sf(281.0f), Sf(140.0f), Sf(18.0f)), &sfLeft, &brPrimary);
                drawText(fc::i18n::Tr(L"Color tuning"), -1, &fCardTitle, Gdiplus::RectF(Sf(204.0f), Sf(362.0f), Sf(140.0f), Sf(18.0f)), &sfLeft, &brPrimary);
            }
            drawCardShell(190, 446, 532, 160, fc::i18n::Tr(L"Morph & speed effects"));
        } else if (activeTab_ == 1) {
            drawText(fc::i18n::Tr(L"Motion & behavior"), -1, &fPageTitle,
                Gdiplus::RectF(Sf(190.0f), Sf(12.0f), Sf(260.0f), Sf(24.0f)), &sfLeft, &brPrimary);
            drawText(fc::i18n::Tr(L"Drag or scroll to tune | live preview"), -1, &fSmall,
                Gdiplus::RectF(Sf(460.0f), Sf(15.0f), Sf(262.0f), Sf(18.0f)), &sfRight, &brMuted);

            drawCardShell(190, 42,  532, 210, fc::i18n::Tr(L"Size & trail"));
            drawCardShell(190, 260, 532, 184, fc::i18n::Tr(L"Morph & response"));
            drawCardShell(190, 452, 532, 154, fc::i18n::Tr(L"Interactions & physics"));
        } else {
            drawText(fc::i18n::Tr(L"Engine & system integration"), -1, &fPageTitle,
                Gdiplus::RectF(Sf(190.0f), Sf(12.0f), Sf(260.0f), Sf(24.0f)), &sfLeft, &brPrimary);
            drawText(fc::i18n::Tr(L"Low latency | low VRAM | fallback"), -1, &fSmall,
                Gdiplus::RectF(Sf(460.0f), Sf(15.0f), Sf(262.0f), Sf(18.0f)), &sfRight, &brMuted);

            drawCardShell(190, 44,  532, 128, fc::i18n::Tr(L"Rendering mode"), fc::i18n::Tr(L"GPU driver unloaded when GPU mode is off"));
            drawCardShell(190, 180, 532, 100, fc::i18n::Tr(L"Hardware pointer mode"));
            drawCardShell(190, 288, 532, 198, fc::i18n::Tr(L"Behavior & system"));
            drawCardShell(190, 494, 532, 112, nullptr);

            // UIAccess Banner text inside Card 4
            drawText(fc::i18n::Tr(L"System UI overlay (UIAccess)"), -1, &fCardTitle,
                Gdiplus::RectF(Sf(206.0f), Sf(508.0f), Sf(260.0f), Sf(20.0f)), &sfLeft, &brPrimary);
            {
                Gdiplus::SolidBrush stBg(currentUIAccess_ ? pal.successSoft : pal.tileBg);
                Gdiplus::SolidBrush stTxt(currentUIAccess_ ? pal.success : pal.textMuted);
                FillRoundRect(g, stBg, Sf(396.0f), Sf(509.0f), Sf(54.0f), Sf(19.0f), Sf(9.5f));
                drawText(currentUIAccess_ ? fc::i18n::Tr(L"Enabled") : fc::i18n::Tr(L"Disabled"), -1, &fMicro,
                    Gdiplus::RectF(Sf(396.0f), Sf(509.0f), Sf(54.0f), Sf(19.0f)), &sfCenter, &stTxt);
            }
            drawText(fc::i18n::Tr(L"Draw over Start, volume controls and IME windows"), -1, &fSmall,
                Gdiplus::RectF(Sf(206.0f), Sf(536.0f), Sf(368.0f), Sf(20.0f)), &sfLeft, &brSecondary);
            drawText(fc::i18n::Tr(L"Uses a locally trusted self-signed certificate; no extra service"), -1, &fSmall,
                Gdiplus::RectF(Sf(206.0f), Sf(558.0f), Sf(368.0f), Sf(18.0f)), &sfLeft, &brMuted);
        }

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
            case TGL_REAL_INVERT:  return currentCfg_.realInvertCursor;
            case TGL_BREATHING:    return currentCfg_.breathingEffect;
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
            case TGL_REAL_INVERT:  return fc::i18n::Tr(L"Real-time invert");
            case TGL_BREATHING:    return fc::i18n::Tr(L"Breathing glow");
            default: return L"";
            }
        };

        for (size_t idx = 0; idx < hitItems_.size(); ++idx) {
            const auto& item = hitItems_[idx];
            const bool isHover = (static_cast<int>(idx) == hoverIndex_);
            const float x = static_cast<float>(item.rect.left);
            const float y = static_cast<float>(item.rect.top);
            const float w = static_cast<float>(item.rect.right - item.rect.left);
            const float h = static_cast<float>(item.rect.bottom - item.rect.top);

            switch (item.kind) {
            case HitKind::MasterToggle: {
                Gdiplus::SolidBrush bg(isHover ? pal.tileHover : pal.cardBg);
                Gdiplus::Pen bd(currentEnabled_ ? pal.accentBorder : pal.cardBorder, currentEnabled_ ? Sf(1.2f) : 1.0f);
                FillRoundRect(g, bg, x, y, w, h, Sf(10.0f));
                DrawRoundRect(g, bd, x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, Sf(10.0f));
                drawText(fc::i18n::Tr(L"Effects"), -1, &fBodyBold,
                    Gdiplus::RectF(x + Sf(12.0f), y, w - Sf(58.0f), h), &sfLeft, &brPrimary);
                DrawPillToggle(g, x + w - Sf(46.0f), y + (h - Sf(20.0f)) * 0.5f, Sf(36.0f), Sf(20.0f),
                               currentEnabled_, isHover, pal);
                break;
            }

            case HitKind::NavTab: {
                const bool sel = (item.id == activeTab_);
                if (sel || isHover) {
                    Gdiplus::SolidBrush bg(sel ? pal.accentSoft : pal.tileBg);
                    FillRoundRect(g, bg, x, y, w, h, Sf(8.0f));
                }
                if (sel) {
                    Gdiplus::SolidBrush bar(pal.accent);
                    FillRoundRect(g, bar, x + Sf(2.0f), y + Sf(10.0f), Sf(3.0f), h - Sf(20.0f), Sf(1.5f));
                }
                const wchar_t* labels[3] = { fc::i18n::Tr(L"Appearance"), fc::i18n::Tr(L"Motion"), fc::i18n::Tr(L"Engine") };
                Gdiplus::Color ic = sel ? pal.accent : (isHover ? pal.textPrimary : pal.textSecondary);
                DrawNavIcon(g, item.id, x + Sf(22.0f), y + h * 0.5f, Sf(16.0f), ic);
                Gdiplus::SolidBrush tBr(sel ? pal.textPrimary : (isHover ? pal.textPrimary : pal.textSecondary));
                drawText(labels[item.id], -1, sel ? &fBodyBold : &fBody,
                    Gdiplus::RectF(x + Sf(38.0f), y, w - Sf(44.0f), h), &sfLeft, &tBr);
                break;
            }

            case HitKind::PresetTile: {
                const ThemePreset p = kPresetOrder[item.id];
                const bool sel = (activePreset == p);
                Gdiplus::SolidBrush bg(sel ? pal.accentSoft : (isHover ? pal.tileHover : pal.tileBg));
                Gdiplus::Pen bd(sel ? pal.accentBorder : (isHover ? pal.tileBorder : pal.cardBorder),
                                sel ? Sf(1.6f) : 1.0f);
                FillRoundRect(g, bg, x, y, w, h, Sf(9.0f));
                DrawRoundRect(g, bd, x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, Sf(9.0f));

                DrawPresetBadge(g, p, currentCfg_, x + Sf(9.0f), y + (h - Sf(28.0f)) * 0.5f, Sf(28.0f));

                drawText(PresetDisplayName(p), -1, sel ? &fBodyBold : &fBody,
                    Gdiplus::RectF(x + Sf(44.0f), y + Sf(6.0f), w - Sf(54.0f), Sf(18.0f)), &sfLeft, &brPrimary);
                drawText(PresetShortSubtitle(p), -1, &fSmall,
                    Gdiplus::RectF(x + Sf(44.0f), y + Sf(24.0f), w - Sf(54.0f), Sf(16.0f)), &sfLeft,
                    sel ? &brAccent : &brMuted);

                if (sel) {
                    float dr = Sf(4.0f);
                    Gdiplus::SolidBrush dotBr(pal.accent);
                    g.FillEllipse(&dotBr, x + w - Sf(13.0f), y + Sf(8.0f), dr * 2.0f, dr * 2.0f);
                }
                break;
            }

            case HitKind::CursorTile:
            case HitKind::TrailTile: {
                const bool isCursor = (item.kind == HitKind::CursorTile);
                const bool sel = isCursor
                    ? (static_cast<int>(currentCfg_.cursorStyle) == item.id)
                    : (static_cast<int>(currentCfg_.trailStyle) == item.id);

                Gdiplus::SolidBrush stageBr(pal.previewBg);
                FillRoundRect(g, stageBr, x, y, w, h, Sf(9.0f));
                if (sel) {
                    Gdiplus::SolidBrush glow(Gdiplus::Color(26, 56, 189, 248));
                    FillRoundRect(g, glow, x, y, w, h, Sf(9.0f));
                } else if (isHover) {
                    Gdiplus::SolidBrush hov(Gdiplus::Color(20, 255, 255, 255));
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
                    AddRoundRect(clipP, x + 1.0f, y + 1.0f, w - 2.0f, h - 2.0f, Sf(8.0f));
                    Gdiplus::GraphicsState st = g.Save();
                    g.SetClip(&clipP);
                    g.DrawImage(bmp, Gdiplus::RectF(x + 1.0f, y + 1.0f, w - 2.0f, h - 2.0f));
                    g.Restore(st);
                } else if (isCursor && item.id == static_cast<int>(CursorStyle::Native)) {
                    DrawNativeCursorGlyph(g, x + w * 0.5f, y + h * 0.5f, std::min(w, h) * 0.80f);
                } else if (isCursor && item.id == static_cast<int>(CursorStyle::CustomSkin)) {
                    DrawImportSkinGlyph(g, x + w * 0.5f, y + h * 0.5f, std::min(w, h) * 0.86f, pal.accent, Gdiplus::Color(225, 226, 232, 240));
                }

                Gdiplus::Pen bd(sel ? pal.accentBorder : (isHover ? pal.tileBorder : pal.cardBorder),
                                sel ? Sf(1.8f) : 1.0f);
                DrawRoundRect(g, bd, x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, Sf(9.0f));

                if (sel) {
                    float br2 = Sf(6.5f);
                    float bx = x + w - Sf(10.0f);
                    float by = y + h - Sf(10.0f);
                    Gdiplus::SolidBrush cBr(pal.accent);
                    g.FillEllipse(&cBr, bx - br2, by - br2, br2 * 2.0f, br2 * 2.0f);
                    Gdiplus::Pen chk(Gdiplus::Color(255, 255, 255, 255), Sf(1.5f));
                    chk.SetLineCap(Gdiplus::LineCapRound, Gdiplus::LineCapRound, Gdiplus::DashCapRound);
                    g.DrawLine(&chk, bx - Sf(3.0f), by + Sf(0.2f), bx - Sf(0.8f), by + Sf(2.5f));
                    g.DrawLine(&chk, bx - Sf(0.8f), by + Sf(2.5f), bx + Sf(3.2f), by - Sf(2.2f));
                }
                break;
            }

            case HitKind::ColorSwatch: {
                const bool isGradSwatch = (item.id == 2);
                const bool gradOn = isGradSwatch && !currentCfg_.customGlowColor2Hex.empty();
                Gdiplus::SolidBrush bg(isHover ? pal.tileHover : pal.tileBg);
                Gdiplus::Pen bd(gradOn ? pal.accentBorder : (isHover ? pal.accentBorder : pal.tileBorder), 1.0f);
                FillRoundRect(g, bg, x, y, w, h, Sf(8.0f));
                DrawRoundRect(g, bd, x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, Sf(8.0f));

                const wchar_t* tag = (item.id == 0) ? fc::i18n::Tr(L"Pointer")
                                   : (item.id == 1) ? fc::i18n::Tr(L"Glow")
                                   : (item.id == 2) ? fc::i18n::Tr(L"Glow 2")
                                                    : fc::i18n::Tr(L"Trail");
                std::string hexStr = (item.id == 0) ? currentCfg_.customColorHex
                                   : (item.id == 1) ? currentCfg_.customAccentHex
                                   : (item.id == 2) ? currentCfg_.customGlowColor2Hex
                                                    : currentCfg_.customTrailHex;
                COLORREF cr = RGB(220, 228, 240);
                if (item.id == 0) {
                    cr = ConfigManager::ParseHexToColorRef(hexStr, RGB(227, 232, 242));
                } else if (item.id == 1) {
                    cr = ConfigManager::ParseHexToColorRef(hexStr, RGB(71, 163, 250));
                } else if (item.id == 2) {
                    cr = ConfigManager::ParseHexToColorRef(hexStr, RGB(168, 85, 247));
                } else {
                    if (hexStr.empty()) {
                        cr = RGB(
                            static_cast<BYTE>(std::lround(liveTheme.trailCore.r * 255.0f)),
                            static_cast<BYTE>(std::lround(liveTheme.trailCore.g * 255.0f)),
                            static_cast<BYTE>(std::lround(liveTheme.trailCore.b * 255.0f)));
                        hexStr = ConfigManager::ColorRefToHex(cr);
                    } else {
                        cr = ConfigManager::ParseHexToColorRef(hexStr, RGB(184, 227, 255));
                    }
                }

                float d = Sf(18.0f);
                float sx = x + Sf(9.0f);
                float sy = y + (h - d) * 0.5f;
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
                    Gdiplus::Pen swBd(Gdiplus::Color(150, 255, 255, 255), 1.0f);
                    g.FillEllipse(&swBr, sx, sy, d, d);
                    g.DrawEllipse(&swBd, sx, sy, d, d);
                }

                const float textX = x + Sf(33.0f);
                const float topW = gradOn ? (w - Sf(54.0f)) : (w - Sf(40.0f));
                drawText(tag, -1, &fSmall,
                    Gdiplus::RectF(textX, y + Sf(4.0f), topW, Sf(17.0f)), &sfLeft, &brPrimary);
                std::wstring valTxt = (isGradSwatch && !gradOn)
                    ? std::wstring(fc::i18n::Tr(L"Off"))
                    : Utf8ToWide(hexStr);
                drawText(valTxt.c_str(), -1, (isGradSwatch && !gradOn) ? &fSmall : &fMono,
                    Gdiplus::RectF(textX, y + Sf(21.0f), w - Sf(40.0f), Sf(16.0f)), &sfLeft,
                    (isGradSwatch && !gradOn) ? &brMuted : &brSecondary);

                if (gradOn) {
                    // Subtle clear 'x' affordance in top-right corner of active Glow 2 swatch
                    const float cx = x + w - Sf(11.0f);
                    const float cy = y + Sf(11.0f);
                    const float crx = Sf(3.0f);
                    Gdiplus::Pen xPen(isHover ? pal.textPrimary : pal.textMuted, Sf(1.3f));
                    xPen.SetStartCap(Gdiplus::LineCapRound);
                    xPen.SetEndCap(Gdiplus::LineCapRound);
                    g.DrawLine(&xPen, cx - crx, cy - crx, cx + crx, cy + crx);
                    g.DrawLine(&xPen, cx + crx, cy - crx, cx - crx, cy + crx);
                }
                break;
            }

            case HitKind::MorphTile: {
                const MorphAnimStyle ms = (item.id == 0) ? MorphAnimStyle::Grow : MorphAnimStyle::Spin;
                const bool sel = (currentCfg_.morphAnimation == ms);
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

                drawText(ms == MorphAnimStyle::Grow ? fc::i18n::Tr(L"Stretch (default)") : fc::i18n::Tr(L"Arc return (classic)"),
                    -1, sel ? &fBodyBold : &fBody,
                    Gdiplus::RectF(x + Sf(48.0f), y + Sf(6.0f), w - Sf(64.0f), Sf(18.0f)), &sfLeft, &brPrimary);
                drawText(ms == MorphAnimStyle::Grow ? fc::i18n::Tr(L"Keep orientation | stretch along shape") : fc::i18n::Tr(L"Face movement | arc back"),
                    -1, &fSmall,
                    Gdiplus::RectF(x + Sf(48.0f), y + Sf(24.0f), w - Sf(64.0f), Sf(16.0f)), &sfLeft,
                    sel ? &brAccent : &brMuted);
                break;
            }

            case HitKind::ToggleSwitch: {
                const bool on = toggleValue(item.id);
                Gdiplus::SolidBrush bg(isHover ? pal.tileHover : pal.tileBg);
                Gdiplus::Pen bd(on ? pal.accentBorder : (isHover ? pal.tileBorder : pal.cardBorder),
                                on ? Sf(1.1f) : 1.0f);
                FillRoundRect(g, bg, x, y, w, h, Sf(8.0f));
                DrawRoundRect(g, bd, x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, Sf(8.0f));

                drawText(toggleLabel(item.id), -1, &fBody,
                    Gdiplus::RectF(x + Sf(12.0f), y, w - Sf(60.0f), h), &sfLeft, &brPrimary);
                DrawPillToggle(g, x + w - Sf(44.0f), y + (h - Sf(18.0f)) * 0.5f, Sf(34.0f), Sf(18.0f),
                               on, isHover, pal);
                break;
            }

            case HitKind::Slider: {
                const SliderSpec& spec = kSliderSpecs[item.id];
                const float val = GetSliderValue(currentCfg_, item.id);
                const float frac = std::clamp((val - spec.minVal) / std::max(spec.maxVal - spec.minVal, 1e-4f), 0.0f, 1.0f);
                const bool active = (activeSliderId_ == item.id);

                if (isHover || active) {
                    Gdiplus::SolidBrush rowBg(pal.tileBg);
                    FillRoundRect(g, rowBg, x - Sf(6.0f), y, w + Sf(12.0f), h, Sf(7.0f));
                }

                drawText(fc::i18n::Tr(spec.label), -1, &fBody,
                    Gdiplus::RectF(x + Sf(2.0f), y, Sf(148.0f), h), &sfLeft, &brPrimary);

                const float trX = x + Sf(156.0f);
                const float trW = w - Sf(234.0f);
                const float trH = Sf(5.0f);
                const float trY = y + (h - trH) * 0.5f;

                Gdiplus::SolidBrush trBg(pal.trackBg);
                FillRoundRect(g, trBg, trX, trY, trW, trH, trH * 0.5f);

                const float fillW = std::max(trH, trW * frac);
                Gdiplus::SolidBrush trFill(pal.accent);
                FillRoundRect(g, trFill, trX, trY, fillW, trH, trH * 0.5f);

                const float thumbR = (active || isHover) ? Sf(7.5f) : Sf(6.2f);
                const float thumbX = trX + trW * frac;
                const float thumbY = y + h * 0.5f;
                Gdiplus::SolidBrush thOuter(pal.accent);
                Gdiplus::SolidBrush thInner(pal.toggleThumb);
                g.FillEllipse(&thOuter, thumbX - thumbR, thumbY - thumbR, thumbR * 2.0f, thumbR * 2.0f);
                float ir = thumbR * 0.56f;
                g.FillEllipse(&thInner, thumbX - ir, thumbY - ir, ir * 2.0f, ir * 2.0f);

                std::wstring vStr = FormatSliderValue(currentCfg_, item.id);
                Gdiplus::SolidBrush badgeBg(active ? pal.accentSoft : pal.tileBg);
                FillRoundRect(g, badgeBg, x + w - Sf(68.0f), y + Sf(4.0f), Sf(66.0f), h - Sf(8.0f), Sf(6.0f));
                drawText(vStr.c_str(), -1, &fMono,
                    Gdiplus::RectF(x + w - Sf(68.0f), y + Sf(4.0f), Sf(66.0f), h - Sf(8.0f)), &sfCenter,
                    active ? &brAccent : &brSecondary);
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
                drawText(lbl, -1, &fBody,
                    Gdiplus::RectF(x + Sf(10.0f), y, w - Sf(116.0f), h), &sfLeft, &brPrimary);

                const float badgeW = Sf(96.0f);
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
            drawText(label, -1, &fBody, Gdiplus::RectF(x + Sf(8.0f), y, w - Sf(48.0f), h), &sfLeft, &tBr);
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
                if (isPrimary) {
                    Gdiplus::Color fillC = currentUIAccess_
                        ? (isHover ? pal.tileHover : pal.tileBg)
                        : (isHover ? Gdiplus::Color(255, 86, 204, 255) : pal.accent);
                    Gdiplus::SolidBrush bg(fillC);
                    FillRoundRect(g, bg, x, y, w, h, Sf(9.0f));
                    if (currentUIAccess_) {
                        Gdiplus::Pen bd(pal.tileBorder, 1.0f);
                        DrawRoundRect(g, bd, x + 0.5f, y + 0.5f, w - 1.0f, h - 1.0f, Sf(9.0f));
                    }
                    Gdiplus::SolidBrush tBr(currentUIAccess_ ? pal.textPrimary : Gdiplus::Color(255, 12, 18, 28));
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

            const float sepY = static_cast<float>(popup.top + m.pad + m.headerHeight + m.headerGap + m.rowHeight + m.rowGap);
            Gdiplus::Pen sepPen(pal.railDivider, static_cast<float>(m.separatorHeight));
            g.DrawLine(&sepPen, popupX + m.pad + m.labelInset, sepY,
                       popupX + popupW - m.pad - m.labelInset, sepY);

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
                if (selected || focused) {
                    // Focus is a quieter inset border, drawn before the
                    // persistent selected fill/border/checkmark, never after.
                    Gdiplus::SolidBrush rowBr(focused ? pal.tileBg : pal.accentSoft);
                    FillRoundRect(g, rowBr, rowX, rowY, rowW, rowH, Sf(6.0f));
                    Gdiplus::Pen rowPen(focused ? pal.tileBorder : pal.accentBorder, static_cast<float>(m.border));
                    DrawRoundRect(g, rowPen, rowX + m.border * 0.5f, rowY + m.border * 0.5f,
                                  rowW - m.border, rowH - m.border, Sf(6.0f));
                    if (selected && focused) {
                        const int inset = m.border + m.margin;
                        Gdiplus::Pen focusPen(pal.accentBorder, Sf(1.0f));
                        DrawRoundRect(g, focusPen, rowX + inset + Sf(0.5f), rowY + inset + Sf(0.5f),
                                      rowW - 2 * inset - Sf(1.0f), rowH - 2 * inset - Sf(1.0f), Sf(5.0f));
                    }
                }
                if (selected) {
                    // Repaint the selected shell after an inset focus ring;
                    // neither hover nor keyboard focus can replace this badge.
                    Gdiplus::SolidBrush rowBr(pal.accentSoft);
                    FillRoundRect(g, rowBr, rowX, rowY, rowW, rowH, Sf(6.0f));
                    Gdiplus::Pen rowPen(pal.accentBorder, static_cast<float>(m.border));
                    DrawRoundRect(g, rowPen, rowX + m.border * 0.5f, rowY + m.border * 0.5f,
                                  rowW - m.border, rowH - m.border, Sf(6.0f));
                }
                Gdiplus::SolidBrush textBr(selected ? pal.textPrimary : (focused ? pal.textPrimary : pal.textSecondary));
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
                    drawText(L"\u2713", -1, &fBodyBold,
                        Gdiplus::RectF(rowX + rowW - m.margin - m.border - m.checkWidth, rowY + m.rowGap * 0.5f,
                                       static_cast<float>(m.checkWidth), rowH - m.rowGap), &sfCenter, &brAccent);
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

void SettingsUI::NotifyConfigChanged(bool saveToDisk, bool syncPreset) {
    if (syncPreset) {
        currentCfg_.SyncPresetFromValues();
    }
    ConfigManager::ClampConfig(currentCfg_);
    EnsurePreviewBitmaps();
    if (callbacks_.onConfigChanged) {
        callbacks_.onConfigChanged(currentCfg_, saveToDisk);
    }
    RequestRepaint();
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
    if (swatchIdx == 0) currentCfg_.customColorHex = hex;
    else if (swatchIdx == 1) currentCfg_.customAccentHex = hex;
    else if (swatchIdx == 2) currentCfg_.customGlowColor2Hex = hex;
    else currentCfg_.customTrailHex = hex;

    NotifyConfigChanged(true, true);
}

void SettingsUI::UpdateSliderFromX(int sliderId, int mouseX, bool saveToDisk) {
    if (sliderId < 0 || sliderId >= SLD_COUNT) return;
    const HitItem* target = nullptr;
    for (const auto& it : hitItems_) {
        if (it.kind == HitKind::Slider && it.id == sliderId) {
            target = &it;
            break;
        }
    }
    if (!target) return;

    const float trX = static_cast<float>(target->rect.left) + Sf(156.0f);
    const float trW = static_cast<float>(target->rect.right - target->rect.left) - Sf(234.0f);
    if (trW <= 4.0f) return;

    const float frac = std::clamp((static_cast<float>(mouseX) - trX) / trW, 0.0f, 1.0f);
    const SliderSpec& spec = kSliderSpecs[sliderId];
    float raw = spec.minVal + frac * (spec.maxVal - spec.minVal);
    float snapped = spec.minVal + std::round((raw - spec.minVal) / spec.step) * spec.step;
    snapped = std::clamp(snapped, spec.minVal, spec.maxVal);

    SetSliderValue(currentCfg_, sliderId, snapped);
    NotifyConfigChanged(saveToDisk, spec.affectsPreset);
}

void SettingsUI::NudgeSlider(int sliderId, int stepDelta) {
    if (sliderId < 0 || sliderId >= SLD_COUNT) return;
    const SliderSpec& spec = kSliderSpecs[sliderId];
    float cur = GetSliderValue(currentCfg_, sliderId);
    float next = std::clamp(cur + static_cast<float>(stepDelta) * spec.step, spec.minVal, spec.maxVal);
    SetSliderValue(currentCfg_, sliderId, next);
    NotifyConfigChanged(true, spec.affectsPreset);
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
    std::string keyName = VkToKeyName(vk);
    if (keyName.empty()) return false;

    const bool ctrl  = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool alt   = (GetKeyState(VK_MENU) & 0x8000) != 0;
    const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool win   = ((GetKeyState(VK_LWIN) & 0x8000) != 0) || ((GetKeyState(VK_RWIN) & 0x8000) != 0);
    const bool isFn  = (vk >= VK_F1 && vk <= VK_F12);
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
        MessageBoxW(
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
            MessageBoxW(hwnd_, msg.c_str(), fc::i18n::Tr(L"Hotkey conflict"), MB_OK | MB_ICONWARNING);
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

void SettingsUI::HandleClick(const HitItem& item) {
    switch (item.kind) {
    case HitKind::NavTab:
        if (activeTab_ != item.id) {
            activeTab_ = item.id;
            hoverIndex_ = -1;
            capturingHotkeyId_ = -1;
            RebuildLayout();
            SetTooltipText(L"", {});
            RequestRepaint();
        }
        break;

    case HitKind::MasterToggle:
        currentEnabled_ = !currentEnabled_;
        if (callbacks_.onEnabledChanged) callbacks_.onEnabledChanged(currentEnabled_);
        RequestRepaint();
        break;

    case HitKind::PresetTile: {
        const ThemePreset p = kPresetOrder[item.id];
        currentCfg_.ApplyPreset(p);
        NotifyConfigChanged(true, false);
        break;
    }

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
        case TGL_SPEED_COLORS: currentCfg_.speedColors = !currentCfg_.speedColors; affectsPreset = true; break;
        case TGL_SLASH_EFFECT: currentCfg_.slashEffect = !currentCfg_.slashEffect; affectsPreset = true; break;
        case TGL_SPARKS:       currentCfg_.sparkParticles = !currentCfg_.sparkParticles; affectsPreset = true; break;
        case TGL_PHYSICS_BLUR: currentCfg_.physicsMotionBlur = !currentCfg_.physicsMotionBlur; affectsPreset = true; break;
        case TGL_CLICK_PULSE:  currentCfg_.clickPulse = !currentCfg_.clickPulse; affectsPreset = true; break;
        case TGL_SHAKE_LOCATE: currentCfg_.shakeToLocate = !currentCfg_.shakeToLocate; break;
        case TGL_HW_CURSOR:    currentCfg_.hardwareCursorMode = !currentCfg_.hardwareCursorMode; break;
        case TGL_AUTO_REMOTE:  currentCfg_.autoHardwareCursorInRemote = !currentCfg_.autoHardwareCursorInRemote; break;
        case TGL_FULLSCREEN:   currentCfg_.pauseInFullscreen = !currentCfg_.pauseInFullscreen; break;
        case TGL_EXCLUDE_CAP:  currentCfg_.excludeFromCapture = !currentCfg_.excludeFromCapture; break;
        case TGL_HOTKEYS:      currentCfg_.enableHotkeys = !currentCfg_.enableHotkeys; break;
        case TGL_HIDE_TRAY:    currentCfg_.hideTrayIcon = !currentCfg_.hideTrayIcon; break;
        case TGL_ENABLE_TRAIL: currentCfg_.enableTrail = !currentCfg_.enableTrail; break;
        case TGL_ENABLE_MORPH: currentCfg_.enableMorph = !currentCfg_.enableMorph; break;
        case TGL_REAL_INVERT:  currentCfg_.realInvertCursor = !currentCfg_.realInvertCursor; affectsPreset = true; break;
        case TGL_BREATHING:    currentCfg_.breathingEffect = !currentCfg_.breathingEffect; break;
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
        }
        else if (item.id == ACT_RESET_DEFAULTS && callbacks_.onResetDefaults) callbacks_.onResetDefaults();
        else if (item.id == ACT_OPEN_CONFIG && callbacks_.onOpenConfigFile) callbacks_.onOpenConfigFile();
        else if (item.id == ACT_RESTORE_CURSOR && callbacks_.onRestoreCursors) callbacks_.onRestoreCursors();
        else if (item.id == ACT_CHECK_UPDATES && callbacks_.onCheckUpdates) callbacks_.onCheckUpdates();
        else if (item.id == ACT_UIACCESS && callbacks_.onToggleUIAccess) callbacks_.onToggleUIAccess();
        break;

    default:
        break;
    }
}

void SettingsUI::UpdateHover(int x, int y) {
    POINT pt{ x, y };
    int found = -1;
    for (size_t i = 0; i < hitItems_.size(); ++i) {
        if (PtInRect(&hitItems_[i].rect, pt)) {
            found = static_cast<int>(i);
            break;
        }
    }
    if (found != hoverIndex_) {
        hoverIndex_ = found;
        if (found >= 0) {
            SetTooltipText(hitItems_[static_cast<size_t>(found)].tooltip, hitItems_[static_cast<size_t>(found)].rect);
        } else {
            SetTooltipText(L"", {});
        }
        RequestRepaint();
    }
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
    SetTooltipText(L"", {});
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
        SetTooltipText(L"", {});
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
    NotifyConfigChanged(true, false);
    const std::wstring title = std::wstring(L"FluidCursor v") + kAppVersionW + fc::i18n::Tr(L" Settings");
    SetWindowTextW(hwnd_, title.c_str());
    CloseLanguagePopup();
    hoverIndex_ = -1;
    RebuildLayout();
    SetTooltipText(L"", {});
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
            SetCursor(LoadCursorW(nullptr, (LOWORD(lParam) == HTCLIENT && hoverIndex_ < 0 && languagePopupHover_ >= 0) ? IDC_HAND : IDC_ARROW));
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
            POINT screen{};
            if (GetCursorPos(&screen)) {
                POINT cursorClient = screen;
                if (ScreenToClient(hwnd, &cursorClient) && !PtInRect(&client, cursorClient)) pt = cursorClient;
                if (WindowFromPoint(screen) == hwnd) {
                    if (languagePopupHover_ != -1) {
                        languagePopupHover_ = -1;
                        SetCursor(LoadCursorW(nullptr, IDC_ARROW));
                        RequestRepaint();
                    }
                    return 0;
                }
                for (HWND ancestor = GetParent(hwnd); ancestor; ancestor = GetParent(ancestor)) {
                    if (WindowFromPoint(screen) == ancestor) {
                        if (languagePopupHover_ != -1) {
                            languagePopupHover_ = -1;
                            SetCursor(LoadCursorW(nullptr, IDC_ARROW));
                            RequestRepaint();
                        }
                        return 0;
                    }
                }
            }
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
    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC hdc = BeginPaint(hwnd, &ps);
        Paint(hdc);
        EndPaint(hwnd, &ps);
        return 0;
    }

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
            UpdateSliderFromX(activeSliderId_, x, false);
            return 0;
        }
        UpdateHover(x, y);
        return 0;
    }

    case WM_MOUSELEAVE:
        trackingMouse_ = false;
        if (activeSliderId_ < 0 && hoverIndex_ != -1) {
            hoverIndex_ = -1;
            SetTooltipText(L"", {});
            RequestRepaint();
        }
        return 0;

    case WM_LBUTTONDOWN: {
        int x = static_cast<short>(LOWORD(lParam));
        int y = static_cast<short>(HIWORD(lParam));
        UpdateHover(x, y);
        if (hoverIndex_ >= 0) {
            const HitItem& item = hitItems_[static_cast<size_t>(hoverIndex_)];
            if (item.kind != HitKind::HotkeyPill && capturingHotkeyId_ >= 0) {
                capturingHotkeyId_ = -1;
                RequestRepaint();
            }
            if (item.kind == HitKind::Slider) {
                activeSliderId_ = item.id;
                SetCapture(hwnd);
                UpdateSliderFromX(activeSliderId_, x, false);
            } else if (item.kind == HitKind::ColorSwatch && item.id == 2 &&
                       !currentCfg_.customGlowColor2Hex.empty() &&
                       x >= item.rect.right - S(22) && y <= item.rect.top + S(20)) {
                currentCfg_.customGlowColor2Hex.clear();
                NotifyConfigChanged(true, true);
            } else {
                pressedIndex_ = hoverIndex_;
                HandleClick(item);
            }
        } else if (capturingHotkeyId_ >= 0) {
            capturingHotkeyId_ = -1;
            RequestRepaint();
        }
        return 0;
    }

    case WM_RBUTTONUP: {
        int x = static_cast<short>(LOWORD(lParam));
        int y = static_cast<short>(HIWORD(lParam));
        UpdateHover(x, y);
        if (hoverIndex_ >= 0) {
            const HitItem& item = hitItems_[static_cast<size_t>(hoverIndex_)];
            if (item.kind == HitKind::ColorSwatch && item.id == 2 && !currentCfg_.customGlowColor2Hex.empty()) {
                currentCfg_.customGlowColor2Hex.clear();
                NotifyConfigChanged(true, true);
            }
        }
        return 0;
    }

    case WM_LBUTTONUP: {
        int x = static_cast<short>(LOWORD(lParam));
        if (activeSliderId_ >= 0) {
            int sid = activeSliderId_;
            activeSliderId_ = -1;
            ReleaseCapture();
            UpdateSliderFromX(sid, x, true);
        }
        pressedIndex_ = -1;
        return 0;
    }

    case WM_CAPTURECHANGED:
        activeSliderId_ = -1;
        pressedIndex_ = -1;
        RequestRepaint();
        return 0;

    case WM_MOUSEWHEEL: {
        if (hoverIndex_ >= 0 && hitItems_[static_cast<size_t>(hoverIndex_)].kind == HitKind::Slider) {
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            NudgeSlider(hitItems_[static_cast<size_t>(hoverIndex_)].id, delta > 0 ? 1 : -1);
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
        if (wParam == VK_ESCAPE) {
            DestroyWindow(hwnd);
            return 0;
        }
        if (wParam == '1' || wParam == '2' || wParam == '3') {
            int nextTab = static_cast<int>(wParam - '1');
            if (nextTab != activeTab_) {
                activeTab_ = nextTab;
                hoverIndex_ = -1;
                RebuildLayout();
                RequestRepaint();
            }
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
            dpi_ = newDpi;
            if (auto* prc = reinterpret_cast<const RECT*>(lParam)) {
                SetWindowPos(hwnd, nullptr, prc->left, prc->top,
                             prc->right - prc->left, prc->bottom - prc->top,
                             SWP_NOZORDER | SWP_NOACTIVATE);
            }
            EnsurePreviewBitmaps();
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
            SetTooltipText(L"", {});
            RequestRepaint();
        }
        break;

    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        activeSliderId_ = -1;
        hoverIndex_ = -1;
        languagePopupOpen_ = false;
        languagePopupHover_ = -1;
        languagePopupFocus_ = 0;
        languagePopupScroll_ = 0;
        capturingHotkeyId_ = -1;
        trackingMouse_ = false;
        hwnd_ = nullptr;
        tooltipHwnd_ = nullptr;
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
