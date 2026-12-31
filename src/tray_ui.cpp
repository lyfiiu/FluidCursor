#include "fluent_menu.h"
#include "localization.h"
#include "tray_ui.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace fc {

namespace {

constexpr wchar_t kRunRegPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValueName[] = L"FluidCursor";
constexpr WORD kAppIconResId = 101;

float SdRoundedBox2D(float px, float py, float bx, float by, float r) {
    float qx = std::abs(px) - bx + r;
    float qy = std::abs(py) - by + r;
    float mx = std::max(qx, 0.0f);
    float my = std::max(qy, 0.0f);
    return std::min(std::max(qx, qy), 0.0f) + std::hypot(mx, my) - r;
}

float SdTriangle2D(float px, float py, float ax, float ay, float bx, float by, float cx, float cy) {
    auto dot2 = [](float x0, float y0, float x1, float y1) { return x0 * x1 + y0 * y1; };
    float e0x = bx - ax, e0y = by - ay;
    float e1x = cx - bx, e1y = cy - by;
    float e2x = ax - cx, e2y = ay - cy;
    float v0x = px - ax, v0y = py - ay;
    float v1x = px - bx, v1y = py - by;
    float v2x = px - cx, v2y = py - cy;
    float t0 = std::clamp(dot2(v0x, v0y, e0x, e0y) / std::max(dot2(e0x, e0y, e0x, e0y), 1e-6f), 0.0f, 1.0f);
    float t1 = std::clamp(dot2(v1x, v1y, e1x, e1y) / std::max(dot2(e1x, e1y, e1x, e1y), 1e-6f), 0.0f, 1.0f);
    float t2 = std::clamp(dot2(v2x, v2y, e2x, e2y) / std::max(dot2(e2x, e2y, e2x, e2y), 1e-6f), 0.0f, 1.0f);
    float pq0x = v0x - e0x * t0, pq0y = v0y - e0y * t0;
    float pq1x = v1x - e1x * t1, pq1y = v1y - e1y * t1;
    float pq2x = v2x - e2x * t2, pq2y = v2y - e2y * t2;
    float s = (e0x * e2y - e0y * e2x >= 0.0f) ? 1.0f : -1.0f;
    float dMin = std::min(dot2(pq0x, pq0y, pq0x, pq0y), std::min(dot2(pq1x, pq1y, pq1x, pq1y), dot2(pq2x, pq2y, pq2x, pq2y)));
    float inside = std::min(s * (v0x * e0y - v0y * e0x), std::min(s * (v1x * e1y - v1y * e1x), s * (v2x * e2y - v2y * e2x)));
    return std::sqrt(std::max(dMin, 0.0f)) * (inside > 0.0f ? -1.0f : 1.0f);
}

} // namespace

TrayUI::TrayUI() = default;

TrayUI::~TrayUI() {
    Shutdown();
}

HICON TrayUI::CreateDynamicTrayIcon() {
    const int W = std::max(16, GetSystemMetrics(SM_CXSMICON));
    const int H = std::max(16, GetSystemMetrics(SM_CYSMICON));

    // Prefer our embedded multi-resolution FluidCursor.ico resource for razor-sharp HiDPI tray rendering
    if (HICON resIcon = static_cast<HICON>(LoadImageW(
            GetModuleHandleW(nullptr),
            MAKEINTRESOURCEW(kAppIconResId),
            IMAGE_ICON, W, H, LR_DEFAULTCOLOR))) {
        return resIcon;
    }

    // Fallback: 4x4 SSAA analytical squircle + ice-blue comet + centered Skydive dart
    BITMAPV5HEADER bi{};
    bi.bV5Size = sizeof(bi);
    bi.bV5Width = W;
    bi.bV5Height = -H;
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask   = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask  = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    HDC hdc = GetDC(nullptr);
    void* bits = nullptr;
    HBITMAP colorBmp = CreateDIBSection(hdc, reinterpret_cast<BITMAPINFO*>(&bi), DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, hdc);
    if (!colorBmp || !bits) return LoadIconW(nullptr, IDI_APPLICATION);

    auto* px = static_cast<uint32_t*>(bits);
    std::memset(px, 0, static_cast<size_t>(W) * static_cast<size_t>(H) * sizeof(uint32_t));

    constexpr int kSub = 4;
    constexpr float kInvSub = 1.0f / static_cast<float>(kSub);
    constexpr float kInvSamples = 1.0f / static_cast<float>(kSub * kSub);

    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            float accR = 0.0f, accG = 0.0f, accB = 0.0f, accA = 0.0f;
            for (int sy = 0; sy < kSub; ++sy) {
                for (int sx = 0; sx < kSub; ++sx) {
                    // Normalized coordinates in [-1, 1]
                    const float nx = ((static_cast<float>(x) + (static_cast<float>(sx) + 0.5f) * kInvSub) / static_cast<float>(W)) * 2.0f - 1.0f;
                    const float ny = ((static_cast<float>(y) + (static_cast<float>(sy) + 0.5f) * kInvSub) / static_cast<float>(H)) * 2.0f - 1.0f;

                    float r = 0.0f, g = 0.0f, b = 0.0f, a = 0.0f;
                    const float dBox = SdRoundedBox2D(nx, ny, 0.90f, 0.90f, 0.44f);
                    if (dBox < 0.06f) {
                        const float bgCov = std::clamp((0.03f - dBox) / 0.06f, 0.0f, 1.0f);
                        const float grad = std::clamp((nx + ny + 1.4f) * 0.36f, 0.0f, 1.0f);
                        r = 0.07f + 0.05f * (1.0f - grad);
                        g = 0.10f + 0.08f * (1.0f - grad);
                        b = 0.16f + 0.13f * (1.0f - grad);
                        a = bgCov;

                        // Subtle crisp glowing squircle rim
                        const float rim = std::exp(-std::abs(dBox + 0.03f) * 28.0f) * 0.72f;
                        r += 0.22f * rim;
                        g += 0.74f * rim;
                        b += 0.97f * rim;
                    }

                    // Smooth sweeping cyan-blue comet tail behind centered dart
                    float bestTrail = 0.0f;
                    for (int s = 0; s < 18; ++s) {
                        const float t = static_cast<float>(s) / 17.0f;
                        const float tx = -0.10f + t * 0.72f;
                        const float ty = -0.04f + t * 0.62f + std::sin(t * 3.14159f) * 0.12f;
                        const float rad = 0.22f * std::pow(1.0f - t, 1.15f);
                        const float d = std::hypot(nx - tx, ny - ty) - rad;
                        const float cov = std::clamp((0.04f - d) / 0.08f, 0.0f, 1.0f);
                        const float glow = std::exp(-std::max(d, 0.0f) * 7.5f) * 0.55f;
                        bestTrail = std::max(bestTrail, std::max(cov, glow) * (1.0f - t * 0.85f) * 0.92f);
                    }
                    if (bestTrail > 0.0f && dBox < 0.03f) {
                        r = r * (1.0f - bestTrail) + 0.32f * bestTrail;
                        g = g * (1.0f - bestTrail) + 0.78f * bestTrail;
                        b = b * (1.0f - bestTrail) + 1.00f * bestTrail;
                        a = std::max(a, bestTrail);
                    }

                    // Crisp visually centered Skydive rounded dart (tip top-left, balanced center of mass)
                    const float dTri = SdTriangle2D(nx, ny, -0.46f, -0.52f, 0.44f, -0.02f, -0.08f, 0.48f) - 0.06f;
                    const float dNotch = std::hypot(nx - 0.28f, ny - 0.32f) - 0.28f;
                    const float dDart = std::max(dTri, -dNotch);
                    const float dartCov = std::clamp((0.03f - dDart) / 0.06f, 0.0f, 1.0f);
                    if (dartCov > 0.0f) {
                        r = r * (1.0f - dartCov) + 0.96f * dartCov;
                        g = g * (1.0f - dartCov) + 0.98f * dartCov;
                        b = b * (1.0f - dartCov) + 1.00f * dartCov;
                        a = std::max(a, dartCov);
                    }

                    accR += r * a;
                    accG += g * a;
                    accB += b * a;
                    accA += a;
                }
            }

            const float outA = accA * kInvSamples;
            float outR = 0.0f, outG = 0.0f, outB = 0.0f;
            if (outA > 1e-4f) {
                outR = (accR * kInvSamples) / outA;
                outG = (accG * kInvSamples) / outA;
                outB = (accB * kInvSamples) / outA;
            }
            const uint8_t ub = static_cast<uint8_t>(std::clamp(outB * 255.0f, 0.0f, 255.0f));
            const uint8_t ug = static_cast<uint8_t>(std::clamp(outG * 255.0f, 0.0f, 255.0f));
            const uint8_t ur = static_cast<uint8_t>(std::clamp(outR * 255.0f, 0.0f, 255.0f));
            const uint8_t ua = static_cast<uint8_t>(std::clamp(outA * 255.0f, 0.0f, 255.0f));
            px[y * W + x] = (static_cast<uint32_t>(ua) << 24) |
                            (static_cast<uint32_t>(ur) << 16) |
                            (static_cast<uint32_t>(ug) << 8) |
                            static_cast<uint32_t>(ub);
        }
    }

    HBITMAP maskBmp = CreateBitmap(W, H, 1, 1, nullptr);
    ICONINFO ii{};
    ii.fIcon = TRUE;
    ii.hbmColor = colorBmp;
    ii.hbmMask = maskBmp;
    HICON icon = CreateIconIndirect(&ii);
    DeleteObject(colorBmp);
    DeleteObject(maskBmp);
    return icon ? icon : LoadIconW(nullptr, IDI_APPLICATION);
}

bool TrayUI::Initialize(HWND hostHwnd, bool visible) {
    hostHwnd_ = hostHwnd;
    if (!icon_) {
        icon_ = CreateDynamicTrayIcon();
    }
    std::memset(&nid_, 0, sizeof(nid_));
    nid_.cbSize = sizeof(nid_);
    nid_.hWnd = hostHwnd_;
    nid_.uID = 1;
    nid_.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid_.uCallbackMessage = WM_TRAY_ICON;
    nid_.hIcon = icon_;
    std::wstring initTip = std::wstring(L"FluidCursor v") + kAppVersionW + fc::i18n::Tr(L" - Double-click for settings / right-click for menu");
    wcsncpy_s(nid_.szTip, initTip.c_str(), _TRUNCATE);

    if (visible) {
        added_ = Shell_NotifyIconW(NIM_ADD, &nid_) != FALSE;
        return added_;
    }
    added_ = false;
    return true;
}

void TrayUI::SetVisible(bool visible, bool enabled, const AppConfig& cfg) {
    if (!hostHwnd_) return;
    if (visible && !added_) {
        nid_.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
        nid_.hIcon = icon_;
        added_ = Shell_NotifyIconW(NIM_ADD, &nid_) != FALSE;
        if (added_) {
            UpdateTooltip(enabled, cfg);
        }
    } else if (!visible && added_) {
        Shell_NotifyIconW(NIM_DELETE, &nid_);
        added_ = false;
    }
}

void TrayUI::Shutdown() {
    if (added_) {
        Shell_NotifyIconW(NIM_DELETE, &nid_);
        added_ = false;
    }
    if (icon_) {
        DestroyIcon(icon_);
        icon_ = nullptr;
    }
    hostHwnd_ = nullptr;
}

void TrayUI::UpdateTooltip(bool enabled, const AppConfig& cfg) {
    if (!added_) return;
    std::wstring tip = std::wstring(L"FluidCursor v") + kAppVersionW + L" - ";
    tip += enabled ? cfg.FormatActivePresetLabel() : fc::i18n::Tr(L"Paused");
    wcsncpy_s(nid_.szTip, tip.c_str(), _TRUNCATE);
    nid_.uFlags = NIF_TIP;
    Shell_NotifyIconW(NIM_MODIFY, &nid_);
}

void TrayUI::ShowContextMenu(
    HWND hostHwnd,
    bool enabled,
    const AppConfig& cfg,
    bool uiAccessActive,
    const std::function<void(bool)>& onMenuOpenState) {

    auto narrowToWide = [](const std::string& s) {
        if (s.empty()) return std::wstring{};
        int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
        if (len <= 1) return std::wstring{};
        std::wstring out(static_cast<size_t>(len - 1), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, out.data(), len);
        return out;
    };
    auto hotkeyLabel = [&](const std::string& hotkeySpec) -> std::wstring {
        UINT m = 0, vk = 0;
        if (cfg.enableHotkeys && ConfigManager::ParseHotkeySpec(hotkeySpec, m, vk)) {
            return narrowToWide(hotkeySpec);
        }
        return {};
    };

    std::vector<FluentMenuItem> items;
    items.push_back(FluentMenuItem::Action(
        CMD_OPEN_SETTINGS, fc::i18n::Tr(L"Open Settings..."), false, true, hotkeyLabel(cfg.settingsHotkey), true));
    items.push_back(FluentMenuItem::Action(
        CMD_TOGGLE_ENABLE, fc::i18n::Tr(L"Dynamic cursor effects"), enabled, true, hotkeyLabel(cfg.toggleHotkey)));
    items.push_back(FluentMenuItem::Separator());

    // User-saved presets (built-in presets removed per user request)
    if (!cfg.userPresets.empty()) {
        std::vector<FluentMenuItem> presetItems;
        const int activeUserIdx = cfg.FindMatchingUserPreset();
        const size_t lim = std::min<size_t>(cfg.userPresets.size(), 20);
        for (size_t i = 0; i < lim; ++i) {
            std::wstring nm = narrowToWide(cfg.userPresets[i].name);
            if (nm.empty()) nm = std::wstring(fc::i18n::Tr(L"My preset")) + L" " + std::to_wstring(i + 1);
            presetItems.push_back(FluentMenuItem::Action(
                static_cast<UINT>(CMD_USER_PRESET_BASE + i), nm, activeUserIdx == static_cast<int>(i)));
        }
        items.push_back(FluentMenuItem::Submenu(fc::i18n::Tr(L"My presets"), std::move(presetItems)));
    }

    items.push_back(FluentMenuItem::Submenu(fc::i18n::Tr(L"Pointer style"), {
        FluentMenuItem::Action(CMD_STYLE_SKYDIVE, fc::i18n::Tr(L"Skydive Rounded Arrow"), cfg.cursorStyle == CursorStyle::Skydive),
        FluentMenuItem::Action(CMD_STYLE_CLASSIC, fc::i18n::Tr(L"Classic Arrow"), cfg.cursorStyle == CursorStyle::Classic),
        FluentMenuItem::Action(CMD_STYLE_OSU, fc::i18n::Tr(L"osu! Ring"), cfg.cursorStyle == CursorStyle::Osu),
        FluentMenuItem::Action(CMD_STYLE_DOT, fc::i18n::Tr(L"Minimal Dot"), cfg.cursorStyle == CursorStyle::Dot),
        FluentMenuItem::Action(CMD_STYLE_PAPERPLANE, fc::i18n::Tr(L"Paper Plane"), cfg.cursorStyle == CursorStyle::PaperPlane),
        FluentMenuItem::Action(CMD_STYLE_LIGHTNING, fc::i18n::Tr(L"Lightning Bolt"), cfg.cursorStyle == CursorStyle::Lightning),
        FluentMenuItem::Action(CMD_STYLE_NATIVE, fc::i18n::Tr(L"Native Cursor"), cfg.cursorStyle == CursorStyle::Native),
        FluentMenuItem::Action(CMD_STYLE_CUSTOMSKIN, fc::i18n::Tr(L"Custom Skin"), cfg.cursorStyle == CursorStyle::CustomSkin),
    }));

    items.push_back(FluentMenuItem::Submenu(fc::i18n::Tr(L"Trail style"), {
        FluentMenuItem::Action(CMD_TRAIL_COMET, fc::i18n::Tr(L"Liquid Comet (default)"), cfg.trailStyle == TrailStyle::Comet, cfg.enableTrail),
        FluentMenuItem::Action(CMD_TRAIL_NEON, fc::i18n::Tr(L"Neon Ribbon"), cfg.trailStyle == TrailStyle::Neon, cfg.enableTrail),
        FluentMenuItem::Action(CMD_TRAIL_BEADS, fc::i18n::Tr(L"osu! Bead Trail"), cfg.trailStyle == TrailStyle::Beads, cfg.enableTrail),
        FluentMenuItem::Action(CMD_TRAIL_MINIMAL, fc::i18n::Tr(L"Fine Line"), cfg.trailStyle == TrailStyle::Minimal, cfg.enableTrail),
        FluentMenuItem::Action(CMD_TRAIL_FLUID, fc::i18n::Tr(L"Iridescent Fluid"), cfg.trailStyle == TrailStyle::Fluid, cfg.enableTrail),
    }));

    items.push_back(FluentMenuItem::Submenu(fc::i18n::Tr(L"Morph animation"), {
        FluentMenuItem::Action(CMD_MORPH_GROW, fc::i18n::Tr(L"Stretch (keep orientation, default)"), cfg.morphAnimation == MorphAnimStyle::Grow, cfg.enableMorph),
        FluentMenuItem::Action(CMD_MORPH_SPIN, fc::i18n::Tr(L"Arc Return (classic spin)"), cfg.morphAnimation == MorphAnimStyle::Spin, cfg.enableMorph),
    }));

    const bool ahOff = (cfg.autoHideDelaySec < 0.5f);
    const bool ah2   = (cfg.autoHideDelaySec >= 0.5f && cfg.autoHideDelaySec < 3.5f);
    const bool ah5   = (cfg.autoHideDelaySec >= 3.5f && cfg.autoHideDelaySec < 7.5f);
    const bool ah10  = (cfg.autoHideDelaySec >= 7.5f);
    items.push_back(FluentMenuItem::Submenu(fc::i18n::Tr(L"Idle auto-hide"), {
        FluentMenuItem::Action(CMD_AUTOHIDE_OFF, fc::i18n::Tr(L"Off (always visible)"), ahOff),
        FluentMenuItem::Action(CMD_AUTOHIDE_2S,  fc::i18n::Tr(L"Fade after 2 seconds"), ah2),
        FluentMenuItem::Action(CMD_AUTOHIDE_5S,  fc::i18n::Tr(L"Fade after 5 seconds"), ah5),
        FluentMenuItem::Action(CMD_AUTOHIDE_10S, fc::i18n::Tr(L"Fade after 10 seconds"), ah10),
    }));

    const wchar_t* invLabel = (cfg.invertMode == InvertMode::BW)
        ? fc::i18n::Tr(L"B&W invert")
        : (cfg.invertMode == InvertMode::Color ? fc::i18n::Tr(L"Color invert") : fc::i18n::Tr(L"Real-time invert"));
    items.push_back(FluentMenuItem::Submenu(fc::i18n::Tr(L"Speed effects"), {
        FluentMenuItem::Action(CMD_TOGGLE_SPEED_COLORS, fc::i18n::Tr(L"Speed colors"), cfg.speedColors, cfg.enableTrail),
        FluentMenuItem::Action(CMD_TOGGLE_SLASH_EFFECT, fc::i18n::Tr(L"Speed slash"), cfg.slashEffect, cfg.enableTrail),
        FluentMenuItem::Action(CMD_TOGGLE_SPARKS, fc::i18n::Tr(L"Spark particles"), cfg.sparkParticles, cfg.enableTrail),
        FluentMenuItem::Separator(),
        FluentMenuItem::Action(CMD_TOGGLE_ENABLE_TRAIL, fc::i18n::Tr(L"Enable fluid trail"), cfg.enableTrail),
        FluentMenuItem::Action(CMD_TOGGLE_ENABLE_MORPH, fc::i18n::Tr(L"Enable move morph"), cfg.enableMorph),
        FluentMenuItem::Action(CMD_TOGGLE_REAL_INVERT, invLabel, cfg.invertMode != InvertMode::Off),
        FluentMenuItem::Action(CMD_TOGGLE_RAINBOW_CURSOR, fc::i18n::Tr(L"Rainbow pointer"), cfg.rainbowCursor),
        FluentMenuItem::Action(CMD_TOGGLE_BREATHING, fc::i18n::Tr(L"Breathing glow"), cfg.breathingEffect),
    }));

    items.push_back(FluentMenuItem::Separator());
    items.push_back(FluentMenuItem::Action(CMD_TOGGLE_HARDWARE_CURSOR, fc::i18n::Tr(L"Hardware pointer (trail only)"), cfg.hardwareCursorMode));
    items.push_back(FluentMenuItem::Action(CMD_TOGGLE_AUTO_REMOTE_HW, fc::i18n::Tr(L"Auto hardware cursor (Parsec/RDP)"), cfg.autoHardwareCursorInRemote));
    items.push_back(FluentMenuItem::Action(CMD_TOGGLE_PHYSICS_BLUR, fc::i18n::Tr(L"Physical motion blur (per frame movement)"),
                                           cfg.physicsMotionBlur, cfg.enableTrail || cfg.enableMorph));
    items.push_back(FluentMenuItem::Action(CMD_TOGGLE_SHAKE_LOCATE, fc::i18n::Tr(L"Shake to locate"), cfg.shakeToLocate));
    items.push_back(FluentMenuItem::Action(CMD_TOGGLE_CAPSLOCK_OSD, fc::i18n::Tr(L"CapsLock indicator"), cfg.capsLockIndicator));
    items.push_back(FluentMenuItem::Action(CMD_TOGGLE_EXCLUDE_CAPTURE, fc::i18n::Tr(L"Hide pointer in screenshots"), cfg.excludeFromCapture));
    items.push_back(FluentMenuItem::Action(CMD_TOGGLE_CLICK_PULSE, fc::i18n::Tr(L"Click glow feedback"), cfg.clickPulse));
    items.push_back(FluentMenuItem::Action(CMD_TOGGLE_FULLSCREEN, fc::i18n::Tr(L"Pause in fullscreen (except browsers)"), cfg.pauseInFullscreen));
    items.push_back(FluentMenuItem::Action(CMD_TOGGLE_HOTKEYS, fc::i18n::Tr(L"Enable global hotkeys"), cfg.enableHotkeys));
    items.push_back(FluentMenuItem::Separator());

    items.push_back(FluentMenuItem::Action(
        CMD_INSTALL_UIACCESS,
        uiAccessActive ? fc::i18n::Tr(L"System UI overlay enabled (click to uninstall)...")
                       : fc::i18n::Tr(L"Enable system UI overlay (Start/controls/IME)..."),
        uiAccessActive));
    items.push_back(FluentMenuItem::Action(CMD_TOGGLE_HIDE_TRAY, fc::i18n::Tr(L"Hide tray icon (run exe to open settings)"), cfg.hideTrayIcon));
    items.push_back(FluentMenuItem::Action(CMD_OPEN_CONFIG, fc::i18n::Tr(L"Edit config.json...")));
    items.push_back(FluentMenuItem::Action(CMD_TOGGLE_AUTOSTART, fc::i18n::Tr(L"Start with Windows"), IsAutoStartEnabled()));
    std::wstring updLabel = std::wstring(fc::i18n::Tr(L"Check updates (v")) + kAppVersionW + L")...";
    switch (updateState) {
    case UpdateState::Checking:
        items.push_back(FluentMenuItem::Action(0, fc::i18n::Tr(L"Checking for updates..."), false, false));
        break;
    case UpdateState::Downloading:
        items.push_back(FluentMenuItem::Action(0, fc::i18n::Tr(L"Downloading update..."), false, false));
        break;
    case UpdateState::Ready:
        items.push_back(FluentMenuItem::Action(CMD_UPDATE_RESTART, fc::i18n::Tr(L"Update and restart")));
        break;
    default:
        items.push_back(FluentMenuItem::Action(CMD_CHECK_UPDATES, updLabel));
        break;
    }
    items.push_back(FluentMenuItem::Action(CMD_RESTORE_CURSOR, fc::i18n::Tr(L"Restore cursors")));
    items.push_back(FluentMenuItem::Separator());
    items.push_back(FluentMenuItem::Action(CMD_EXIT, fc::i18n::Tr(L"Exit and restore native cursor"), false, true, {}, false, true));

    POINT pt{};
    GetCursorPos(&pt);

    if (onMenuOpenState) onMenuOpenState(true);
    const UINT cmd = TrackFluentPopupMenu(hostHwnd, items, pt, true, 236);
    if (onMenuOpenState) onMenuOpenState(false);

    if (cmd != 0) {
        PostMessageW(hostHwnd, WM_COMMAND, MAKEWPARAM(cmd, 0), 0);
    }
}

bool TrayUI::IsAutoStartEnabled() {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunRegPath, 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0;
    DWORD size = 0;
    bool exists = (RegQueryValueExW(hKey, kRunValueName, nullptr, &type, nullptr, &size) == ERROR_SUCCESS);
    RegCloseKey(hKey);
    return exists;
}

bool TrayUI::SetAutoStartEnabled(bool enable) {
    HKEY hKey = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunRegPath, 0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS) {
        return false;
    }
    bool ok = false;
    if (enable) {
        wchar_t exePath[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        std::wstring val = L"\"";
        val += exePath;
        val += L"\"";
        ok = (RegSetValueExW(
                  hKey, kRunValueName, 0, REG_SZ,
                  reinterpret_cast<const BYTE*>(val.c_str()),
                  static_cast<DWORD>((val.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS);
    } else {
        LSTATUS st = RegDeleteValueW(hKey, kRunValueName);
        ok = (st == ERROR_SUCCESS || st == ERROR_FILE_NOT_FOUND);
    }
    RegCloseKey(hKey);
    return ok;
}

} // namespace fc
