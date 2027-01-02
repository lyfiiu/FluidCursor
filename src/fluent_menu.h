#pragma once

#include <Windows.h>
#include <dwmapi.h>
#include <objidl.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace Gdiplus {
using std::min;
using std::max;
}
#include <gdiplus.h>

namespace fc {

// Neutral RustFiles + Argus Fluent 2 system theme & dynamic Windows accent helpers
inline bool QueryWindowsDarkMode() {
    DWORD val = 0;
    DWORD sz = sizeof(val);
    if (RegGetValueW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            L"AppsUseLightTheme",
            RRF_RT_REG_DWORD, nullptr, &val, &sz) == ERROR_SUCCESS) {
        return val == 0;
    }
    return true;
}

namespace detail {
inline std::atomic<int>& FluentThemeModeStorage() {
    static std::atomic<int> mode{ 0 }; // 0 = Follow system, 1 = Light, 2 = Dark
    return mode;
}
struct FluentDialogLabels {
    std::mutex mtx;
    std::wstring ok     = L"OK";
    std::wstring yes    = L"Yes";
    std::wstring no     = L"No";
    std::wstring cancel = L"Cancel";
};
inline FluentDialogLabels& FluentDialogLabelsStorage() {
    static FluentDialogLabels labels;
    return labels;
}
} // namespace detail

inline void SetFluentThemeMode(int mode) {
    detail::FluentThemeModeStorage().store(std::clamp(mode, 0, 2), std::memory_order_release);
}

inline int GetFluentThemeMode() {
    return detail::FluentThemeModeStorage().load(std::memory_order_acquire);
}

inline bool ResolveFluentDarkMode() {
    const int mode = detail::FluentThemeModeStorage().load(std::memory_order_acquire);
    if (mode == 1) return false;
    if (mode == 2) return true;
    return QueryWindowsDarkMode();
}

inline void SetFluentDialogButtonLabels(
    const wchar_t* ok,
    const wchar_t* yes,
    const wchar_t* no,
    const wchar_t* cancel) {
    auto& st = detail::FluentDialogLabelsStorage();
    std::lock_guard<std::mutex> lk(st.mtx);
    if (ok && *ok) st.ok = ok;
    if (yes && *yes) st.yes = yes;
    if (no && *no) st.no = no;
    if (cancel && *cancel) st.cancel = cancel;
}

inline void RgbToHsl(float r, float g, float b, float& h, float& s, float& l) {
    const float mx = std::max(r, std::max(g, b));
    const float mn = std::min(r, std::min(g, b));
    l = 0.5f * (mx + mn);
    const float d = mx - mn;
    if (d < 1e-5f) {
        h = 0.0f;
        s = 0.0f;
        return;
    }
    s = (l > 0.5f) ? (d / std::max(2.0f - mx - mn, 1e-5f)) : (d / std::max(mx + mn, 1e-5f));
    if (mx == r)      h = std::fmod((g - b) / d + (g < b ? 6.0f : 0.0f), 6.0f) / 6.0f;
    else if (mx == g) h = ((b - r) / d + 2.0f) / 6.0f;
    else              h = ((r - g) / d + 4.0f) / 6.0f;
}

inline void HslToRgb(float h, float s, float l, float& r, float& g, float& b) {
    if (s < 1e-5f) {
        r = g = b = l;
        return;
    }
    auto hue2rgb = [](float p, float q, float t) {
        if (t < 0.0f) t += 1.0f;
        if (t > 1.0f) t -= 1.0f;
        if (t < 1.0f / 6.0f) return p + (q - p) * 6.0f * t;
        if (t < 1.0f / 2.0f) return q;
        if (t < 2.0f / 3.0f) return p + (q - p) * (2.0f / 3.0f - t) * 6.0f;
        return p;
    };
    const float q = (l < 0.5f) ? (l * (1.0f + s)) : (l + s - l * s);
    const float p = 2.0f * l - q;
    r = hue2rgb(p, q, h + 1.0f / 3.0f);
    g = hue2rgb(p, q, h);
    b = hue2rgb(p, q, h - 1.0f / 3.0f);
}

inline COLORREF QueryWindowsSystemAccent(bool darkMode) {
    DWORD abgr = 0;
    DWORD sz = sizeof(abgr);
    bool ok = (RegGetValueW(
                   HKEY_CURRENT_USER,
                   L"Software\\Microsoft\\Windows\\DWM",
                   L"AccentColor",
                   RRF_RT_REG_DWORD, nullptr, &abgr, &sz) == ERROR_SUCCESS);
    if (!ok) {
        return darkMode ? RGB(96, 205, 255) : RGB(0, 103, 192);
    }
    const float r0 = static_cast<float>(abgr & 0xFFu) / 255.0f;
    const float g0 = static_cast<float>((abgr >> 8) & 0xFFu) / 255.0f;
    const float b0 = static_cast<float>((abgr >> 16) & 0xFFu) / 255.0f;
    float h = 0.0f, s = 0.0f, l = 0.0f;
    RgbToHsl(r0, g0, b0, h, s, l);
    if (s < 0.08f) {
        // Nearly achromatic Windows accent: keep a calm Fluent steel-blue fallback
        return darkMode ? RGB(96, 205, 255) : RGB(0, 103, 192);
    }
    // Derive Fluent 2 high-contrast Light2 (dark mode) / Dark1 (light mode)
    const float targetS = darkMode ? std::clamp(s, 0.42f, 0.88f) : std::clamp(s, 0.50f, 0.92f);
    const float targetL = darkMode ? std::clamp(l + 0.18f, 0.64f, 0.78f) : std::clamp(l - 0.08f, 0.34f, 0.46f);
    float r = 0.0f, g = 0.0f, b = 0.0f;
    HslToRgb(h, targetS, targetL, r, g, b);
    return RGB(
        static_cast<BYTE>(std::clamp(std::lround(r * 255.0f), 0L, 255L)),
        static_cast<BYTE>(std::clamp(std::lround(g * 255.0f), 0L, 255L)),
        static_cast<BYTE>(std::clamp(std::lround(b * 255.0f), 0L, 255L)));
}

inline const wchar_t* PreferredUiFontFamily() {
    static const wchar_t* kCached = []() -> const wchar_t* {
        // Prefer Segoe UI Variable Text (Win11) when installed, otherwise Microsoft YaHei UI
        Gdiplus::FontFamily ff(L"Segoe UI Variable Text");
        if (ff.IsAvailable()) return L"Segoe UI Variable Text";
        Gdiplus::FontFamily ms(L"Microsoft YaHei UI");
        if (ms.IsAvailable()) return L"Microsoft YaHei UI";
        return L"Segoe UI";
    }();
    return kCached;
}

inline const wchar_t* PreferredMonoFontFamily() {
    static const wchar_t* kCached = []() -> const wchar_t* {
        Gdiplus::FontFamily cm(L"Cascadia Mono");
        if (cm.IsAvailable()) return L"Cascadia Mono";
        return L"Consolas";
    }();
    return kCached;
}

struct FluentMenuItem {
    enum class Kind { Action, Separator, Header };
    Kind kind = Kind::Action;
    UINT id = 0;
    std::wstring label;
    std::wstring accel;
    bool checked = false;
    bool enabled = true;
    bool bold = false;
    bool danger = false;
    // Optional secondary inline action on the right (e.g., overwrite or delete a user preset)
    UINT trailingId = 0;
    wchar_t trailingGlyph = 0; // L'×' or L'↻'
    bool trailingDanger = false;
    UINT trailingId2 = 0;
    wchar_t trailingGlyph2 = 0;
    // Optional hover hints for the inline buttons above (empty = no tooltip).
    std::wstring trailingTooltip;
    std::wstring trailingTooltip2;
    std::vector<FluentMenuItem> submenu;

    static FluentMenuItem Separator() {
        FluentMenuItem it;
        it.kind = Kind::Separator;
        it.enabled = false;
        return it;
    }
    static FluentMenuItem Header(std::wstring text) {
        FluentMenuItem it;
        it.kind = Kind::Header;
        it.label = std::move(text);
        it.enabled = false;
        return it;
    }
    static FluentMenuItem Action(
        UINT cmdId, std::wstring text, bool isChecked = false, bool isEnabled = true,
        std::wstring shortcut = {}, bool isBold = false, bool isDanger = false) {
        FluentMenuItem it;
        it.kind = Kind::Action;
        it.id = cmdId;
        it.label = std::move(text);
        it.accel = std::move(shortcut);
        it.checked = isChecked;
        it.enabled = isEnabled;
        it.bold = isBold;
        it.danger = isDanger;
        return it;
    }
    static FluentMenuItem Submenu(std::wstring text, std::vector<FluentMenuItem> children, bool isEnabled = true) {
        FluentMenuItem it;
        it.kind = Kind::Action;
        it.label = std::move(text);
        it.enabled = isEnabled;
        it.submenu = std::move(children);
        return it;
    }
};

namespace detail {

inline void AddRoundRectPathMenu(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
    r = std::min(r, std::min(w, h) * 0.5f);
    if (r <= 0.5f) {
        path.AddRectangle(Gdiplus::RectF(x, y, w, h));
        return;
    }
    const float d = r * 2.0f;
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

struct FluentMenuSession {
    struct Panel {
        HWND hwnd = nullptr;
        const std::vector<FluentMenuItem>* items = nullptr;
        std::vector<RECT> rowRects;
        std::vector<RECT> trailRect1;
        std::vector<RECT> trailRect2;
        int hoverRow = -1;
        int hoverTrail = 0; // 0=row, 1=trailing1, 2=trailing2
        int openSubRow = -1;
        int width = 0;
        int height = 0;
        int scrollY = 0;
        int maxScrollY = 0;
    };

    HWND owner = nullptr;
    UINT dpi = 96;
    bool darkMode = true;
    COLORREF accentRef = RGB(96, 205, 255);
    std::vector<std::unique_ptr<Panel>> panels;
    UINT chosenCmd = 0;
    bool done = false;

    // Delayed hover hint for inline trailing buttons. One periodic thread timer polls the
    // cursor while a target is active, so the hint also disappears when the pointer leaves
    // the popup (moving onto another application sends this thread no WM_MOUSEMOVE).
    static constexpr UINT_PTR kTooltipTimerId = 0xFC71;
    static constexpr UINT kTooltipDelayMs = 550;
    static constexpr UINT kTooltipPollMs = 50;
    HWND tooltipHwnd = nullptr;
    int tooltipTargetPanel = -1;
    int tooltipTargetRow = -1;
    int tooltipTargetTrail = 0;
    std::wstring tooltipText;
    bool tooltipShown = false;
    bool tooltipTimerRunning = false;
    UINT_PTR tooltipTimerId = 0; // id SetTimer actually assigned (thread timers may renumber)
    ULONGLONG tooltipStartTick = 0;

    int S(int dip) const { return MulDiv(dip, static_cast<int>(dpi), 96); }
    float Sf(float dip) const { return dip * (static_cast<float>(dpi) / 96.0f); }

    ~FluentMenuSession() {
        ResetTooltipTarget();
        if (tooltipHwnd && IsWindow(tooltipHwnd)) {
            DestroyWindow(tooltipHwnd);
            tooltipHwnd = nullptr;
        }
    }

    bool IsMenuWindow(HWND h) const {
        for (const auto& p : panels) {
            if (p && p->hwnd == h) return true;
        }
        return false;
    }

    int FindPanelIndex(HWND h) const {
        for (size_t i = 0; i < panels.size(); ++i) {
            if (panels[i] && panels[i]->hwnd == h) return static_cast<int>(i);
        }
        return -1;
    }

    std::wstring TrailingTooltipText(int panelIdx, int row, int trail) const {
        if (panelIdx < 0 || static_cast<size_t>(panelIdx) >= panels.size()) return {};
        const Panel& p = *panels[static_cast<size_t>(panelIdx)];
        if (row < 0 || static_cast<size_t>(row) >= p.items->size()) return {};
        const auto& it = (*p.items)[static_cast<size_t>(row)];
        if (it.kind != FluentMenuItem::Kind::Action || !it.enabled) return {};
        if (trail == 1 && it.trailingId != 0) return it.trailingTooltip;
        if (trail == 2 && it.trailingId2 != 0) return it.trailingTooltip2;
        return {};
    }

    void ResetTooltipTarget() {
        if (tooltipTimerRunning) {
            KillTimer(nullptr, tooltipTimerId);
            tooltipTimerRunning = false;
        }
        tooltipTimerId = 0;
        if (tooltipHwnd && IsWindow(tooltipHwnd) && IsWindowVisible(tooltipHwnd)) {
            ShowWindow(tooltipHwnd, SW_HIDE);
        }
        tooltipShown = false;
        tooltipTargetPanel = -1;
        tooltipTargetRow = -1;
        tooltipTargetTrail = 0;
        tooltipText.clear();
        tooltipStartTick = 0;
    }

    void UpdateTooltipTarget(int panelIdx, int row, int trail) {
        const std::wstring text = TrailingTooltipText(panelIdx, row, trail);
        const bool eligible = !text.empty();
        const int np = eligible ? panelIdx : -1;
        const int nr = eligible ? row : -1;
        const int nt = eligible ? trail : 0;
        if (np == tooltipTargetPanel && nr == tooltipTargetRow &&
            nt == tooltipTargetTrail && text == tooltipText) {
            return;
        }
        ResetTooltipTarget();
        if (!eligible) return;
        tooltipTargetPanel = np;
        tooltipTargetRow = nr;
        tooltipTargetTrail = nt;
        tooltipText = text;
        tooltipStartTick = GetTickCount64();
        tooltipTimerId = SetTimer(nullptr, kTooltipTimerId, kTooltipPollMs, nullptr);
        tooltipTimerRunning = tooltipTimerId != 0;
    }

    void OnTooltipTimer() {
        if (tooltipTargetPanel < 0 || tooltipTargetRow < 0 ||
            static_cast<size_t>(tooltipTargetPanel) >= panels.size()) {
            ResetTooltipTarget();
            return;
        }
        Panel& p = *panels[static_cast<size_t>(tooltipTargetPanel)];
        POINT sp{};
        GetCursorPos(&sp);
        POINT cp = sp;
        ScreenToClient(p.hwnd, &cp);
        int r = -1, tr = 0;
        HitTestPanel(p, cp, r, tr);
        if (r != tooltipTargetRow || tr != tooltipTargetTrail) {
            UpdateTooltipTarget(tooltipTargetPanel, r, tr);
            return;
        }
        if (!tooltipShown && GetTickCount64() - tooltipStartTick >= kTooltipDelayMs) {
            tooltipShown = ShowTooltip();
        }
    }

    void EnsureTooltipWindow() {
        if (tooltipHwnd && IsWindow(tooltipHwnd)) return;
        HINSTANCE hInst = GetModuleHandleW(nullptr);
        static bool tooltipClassRegistered = false;
        if (!tooltipClassRegistered) {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.lpfnWndProc = StaticTooltipWndProc;
            wc.hInstance = hInst;
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            wc.style = CS_DROPSHADOW;
            wc.lpszClassName = L"FluidCursorFluentTooltipClass";
            if (RegisterClassExW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
                tooltipClassRegistered = true;
            }
        }
        tooltipHwnd = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT,
            L"FluidCursorFluentTooltipClass", L"", WS_POPUP,
            0, 0, 10, 10, nullptr, nullptr, hInst, this);
        if (!tooltipHwnd) return;
        const DWORD cornerPref = DWMWCP_ROUND;
        DwmSetWindowAttribute(tooltipHwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &cornerPref, sizeof(cornerPref));
        const COLORREF bCol = darkMode ? RGB(56, 56, 64) : RGB(224, 224, 230);
        DwmSetWindowAttribute(tooltipHwnd, 34 /* DWMWA_BORDER_COLOR */, &bCol, sizeof(bCol));
    }

    bool ShowTooltip() {
        if (tooltipText.empty() || tooltipTargetPanel < 0 ||
            static_cast<size_t>(tooltipTargetPanel) >= panels.size()) return false;
        const Panel& p = *panels[static_cast<size_t>(tooltipTargetPanel)];
        if (tooltipTargetRow < 0 || static_cast<size_t>(tooltipTargetRow) >= p.items->size()) return false;
        if (tooltipTargetTrail != 1 && tooltipTargetTrail != 2) return false;
        EnsureTooltipWindow();
        if (!tooltipHwnd) return false;
        RECT btn = tooltipTargetTrail == 1
            ? p.trailRect1[static_cast<size_t>(tooltipTargetRow)]
            : p.trailRect2[static_cast<size_t>(tooltipTargetRow)];
        OffsetRect(&btn, 0, -p.scrollY);
        POINT tl{ btn.left, btn.top }, br{ btn.right, btn.bottom };
        ClientToScreen(p.hwnd, &tl);
        ClientToScreen(p.hwnd, &br);
        RECT btnScreen{ tl.x, tl.y, br.x, br.y };

        int textW = 0, textH = 0;
        HDC screen = GetDC(nullptr);
        if (screen) {
            Gdiplus::Graphics g(screen);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
            Gdiplus::Font f(PreferredUiFontFamily(), Sf(12.0f), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::StringFormat sf(Gdiplus::StringFormatFlagsNoWrap);
            Gdiplus::RectF box{};
            g.MeasureString(tooltipText.c_str(), -1, &f, Gdiplus::PointF(0, 0), &sf, &box);
            textW = static_cast<int>(std::ceil(box.Width));
            textH = static_cast<int>(std::ceil(box.Height));
            ReleaseDC(nullptr, screen);
        }
        const int w = std::max(S(36), textW + S(18));
        const int h = std::max(S(26), textH + S(8));

        HMONITOR mon = MonitorFromRect(&btnScreen, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        RECT work{ 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
        if (GetMonitorInfoW(mon, &mi)) work = mi.rcWork;
        int x = (btnScreen.left + btnScreen.right - w) / 2;
        int y = btnScreen.bottom + S(6);
        if (y + h > work.bottom - S(4)) y = btnScreen.top - h - S(6);
        const int minX = work.left + S(4);
        const int maxX = std::max(minX, static_cast<int>(work.right - w - S(4)));
        const int minY = work.top + S(4);
        const int maxY = std::max(minY, static_cast<int>(work.bottom - h - S(4)));
        x = std::clamp(x, minX, maxX);
        y = std::clamp(y, minY, maxY);

        SetWindowTextW(tooltipHwnd, tooltipText.c_str());
        ShowWindow(tooltipHwnd, SW_SHOWNOACTIVATE);
        SetWindowPos(tooltipHwnd, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        InvalidateRect(tooltipHwnd, nullptr, FALSE);
        return true;
    }

    void PaintTooltip(HDC hdc) {
        RECT cr{};
        GetClientRect(tooltipHwnd, &cr);
        const int w = cr.right, h = cr.bottom;
        if (w <= 0 || h <= 0) return;
        HDC memDC = CreateCompatibleDC(hdc);
        HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
        HGDIOBJ oldBmp = SelectObject(memDC, bmp);
        {
            Gdiplus::Graphics g(memDC);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
            const Gdiplus::Color bgC = darkMode
                ? Gdiplus::Color(255, 32, 32, 36)
                : Gdiplus::Color(255, 255, 255, 255);
            const Gdiplus::Color borderC = darkMode
                ? Gdiplus::Color(255, 56, 56, 64)
                : Gdiplus::Color(255, 224, 224, 230);
            const Gdiplus::Color textC = darkMode
                ? Gdiplus::Color(255, 243, 243, 245)
                : Gdiplus::Color(255, 24, 24, 27);
            Gdiplus::SolidBrush bgBr(bgC);
            g.FillRectangle(&bgBr, 0, 0, w, h);
            Gdiplus::Pen bd(borderC, 1.0f);
            g.DrawRectangle(&bd, 0.5f, 0.5f, static_cast<float>(w) - 1.0f, static_cast<float>(h) - 1.0f);
            Gdiplus::Font f(PreferredUiFontFamily(), Sf(12.0f), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::StringFormat sf(Gdiplus::StringFormatFlagsNoWrap);
            sf.SetAlignment(Gdiplus::StringAlignmentNear);
            sf.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            sf.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
            Gdiplus::SolidBrush tb(textC);
            g.DrawString(tooltipText.c_str(), -1, &f,
                         Gdiplus::RectF(static_cast<float>(S(9)), 0.0f,
                                        static_cast<float>(w - S(18)), static_cast<float>(h)),
                         &sf, &tb);
        }
        BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
        SelectObject(memDC, oldBmp);
        DeleteObject(bmp);
        DeleteDC(memDC);
    }

    static LRESULT CALLBACK StaticTooltipWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        FluentMenuSession* self = nullptr;
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            self = static_cast<FluentMenuSession*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        } else {
            self = reinterpret_cast<FluentMenuSession*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }
        switch (msg) {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_NCHITTEST:
            return HTTRANSPARENT;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            if (self) self->PaintTooltip(hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }
    }

    void CloseFromLevel(size_t level) {
        ResetTooltipTarget();
        while (panels.size() > level) {
            if (panels.back()->hwnd && IsWindow(panels.back()->hwnd)) {
                DestroyWindow(panels.back()->hwnd);
            }
            panels.pop_back();
        }
        if (level > 0 && level - 1 < panels.size()) {
            panels[level - 1]->openSubRow = -1;
        }
    }

    void ComputePanelGeometry(Panel& panel, int minWidthDip, int maxHeightPx) {
        HDC screen = GetDC(nullptr);
        Gdiplus::Graphics g(screen);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

        const wchar_t* fontName = PreferredUiFontFamily();
        const float bodyPt = Sf(13.0f);
        const float accelPt = Sf(11.0f);
        Gdiplus::Font fReg(fontName, bodyPt, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font fBold(fontName, bodyPt, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fHeader(fontName, Sf(11.0f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::Font fAccel(PreferredMonoFontFamily(), accelPt, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::StringFormat sf(Gdiplus::StringFormatFlagsNoWrap);
        sf.SetTrimming(Gdiplus::StringTrimmingNone);

        const int padX = S(5);
        const int padY = S(5);
        const int rowH = S(30);
        const int headerH = S(24);
        const int sepH = S(9);
        const int rowGap = S(2);
        const int checkColW = S(26);
        const int rightPadW = S(12);
        const int trailBtnW = S(26);

        int maxContentW = S(minWidthDip);
        int y = padY;
        const size_t n = panel.items->size();
        panel.rowRects.assign(n, RECT{});
        panel.trailRect1.assign(n, RECT{});
        panel.trailRect2.assign(n, RECT{});

        for (size_t i = 0; i < n; ++i) {
            const auto& it = (*panel.items)[i];
            if (it.kind == FluentMenuItem::Kind::Separator) {
                panel.rowRects[i] = { padX, y, 0, y + sepH };
                y += sepH;
                continue;
            }
            if (it.kind == FluentMenuItem::Kind::Header) {
                Gdiplus::RectF box{};
                g.MeasureString(it.label.c_str(), -1, &fHeader, Gdiplus::PointF(0, 0), &sf, &box);
                const int needW = padX * 2 + S(12) + static_cast<int>(std::ceil(box.Width)) + S(14);
                maxContentW = std::max(maxContentW, needW);
                panel.rowRects[i] = { padX, y, 0, y + headerH };
                y += headerH + rowGap;
                continue;
            }
            Gdiplus::RectF lblBox{}, accBox{};
            g.MeasureString(it.label.c_str(), -1, it.bold ? &fBold : &fReg, Gdiplus::PointF(0, 0), &sf, &lblBox);
            int rightExtra = rightPadW;
            if (!it.accel.empty()) {
                g.MeasureString(it.accel.c_str(), -1, &fAccel, Gdiplus::PointF(0, 0), &sf, &accBox);
                rightExtra += S(18) + static_cast<int>(std::ceil(accBox.Width));
            }
            if (!it.submenu.empty()) {
                rightExtra += S(18);
            }
            if (it.trailingId != 0) rightExtra += trailBtnW + S(2);
            if (it.trailingId2 != 0) rightExtra += trailBtnW + S(2);

            const int needW = padX * 2 + checkColW + static_cast<int>(std::ceil(lblBox.Width)) + rightExtra + S(8);
            maxContentW = std::max(maxContentW, needW);
            panel.rowRects[i] = { padX, y, 0, y + rowH };
            y += rowH + rowGap;
        }
        ReleaseDC(nullptr, screen);

        panel.width = std::clamp(maxContentW, S(minWidthDip), S(390));
        const int totalH = y + padY - (n > 0 ? rowGap : 0);
        panel.height = std::min(totalH, std::max(S(120), maxHeightPx));
        panel.maxScrollY = std::max(0, totalH - panel.height);
        panel.scrollY = 0;

        for (size_t i = 0; i < n; ++i) {
            panel.rowRects[i].right = panel.width - padX;
            const auto& it = (*panel.items)[i];
            if (it.kind != FluentMenuItem::Kind::Action) continue;
            int rx = panel.rowRects[i].right - S(4);
            const int ry0 = panel.rowRects[i].top + S(3);
            const int ry1 = panel.rowRects[i].bottom - S(3);
            if (it.trailingId != 0) {
                panel.trailRect1[i] = { rx - trailBtnW, ry0, rx, ry1 };
                rx -= trailBtnW + S(2);
            }
            if (it.trailingId2 != 0) {
                panel.trailRect2[i] = { rx - trailBtnW, ry0, rx, ry1 };
            }
        }
    }

    void PaintPanel(Panel& panel, HDC hdc) {
        const int w = panel.width;
        const int h = panel.height;
        if (w <= 0 || h <= 0) return;

        HDC memDC = CreateCompatibleDC(hdc);
        HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
        HGDIOBJ oldBmp = SelectObject(memDC, bmp);

        {
            Gdiplus::Graphics g(memDC);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

            const Gdiplus::Color bgC = darkMode
                ? Gdiplus::Color(255, 32, 32, 36)
                : Gdiplus::Color(255, 255, 255, 255);
            const Gdiplus::Color borderC = darkMode
                ? Gdiplus::Color(255, 56, 56, 64)
                : Gdiplus::Color(255, 224, 224, 230);
            const Gdiplus::Color hoverC = darkMode
                ? Gdiplus::Color(255, 46, 46, 53)
                : Gdiplus::Color(255, 240, 240, 245);
            const Gdiplus::Color dangerHoverC = darkMode
                ? Gdiplus::Color(48, 248, 113, 113)
                : Gdiplus::Color(32, 220, 38, 38);
            const Gdiplus::Color dangerTxtC = darkMode
                ? Gdiplus::Color(255, 248, 130, 130)
                : Gdiplus::Color(255, 200, 36, 36);
            const Gdiplus::Color sepC = darkMode
                ? Gdiplus::Color(255, 50, 50, 58)
                : Gdiplus::Color(255, 232, 232, 238);
            const Gdiplus::Color textPrimary = darkMode
                ? Gdiplus::Color(255, 243, 243, 245)
                : Gdiplus::Color(255, 24, 24, 27);
            const Gdiplus::Color textMuted = darkMode
                ? Gdiplus::Color(255, 146, 146, 158)
                : Gdiplus::Color(255, 116, 116, 128);
            const Gdiplus::Color textDisabled = darkMode
                ? Gdiplus::Color(255, 102, 102, 114)
                : Gdiplus::Color(255, 166, 166, 176);
            const Gdiplus::Color accentC(255, GetRValue(accentRef), GetGValue(accentRef), GetBValue(accentRef));

            Gdiplus::SolidBrush bgBr(bgC);
            g.FillRectangle(&bgBr, 0, 0, w, h);

            const wchar_t* fontName = PreferredUiFontFamily();
            Gdiplus::Font fReg(fontName, Sf(13.0f), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font fBold(fontName, Sf(13.0f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::Font fHeader(fontName, Sf(11.0f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::Font fAccel(PreferredMonoFontFamily(), Sf(11.0f), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);

            Gdiplus::StringFormat sfL(Gdiplus::StringFormatFlagsNoWrap);
            sfL.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            sfL.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

            Gdiplus::StringFormat sfR(Gdiplus::StringFormatFlagsNoWrap);
            sfR.SetAlignment(Gdiplus::StringAlignmentFar);
            sfR.SetLineAlignment(Gdiplus::StringAlignmentCenter);

            const float rad = Sf(5.5f);
            const int checkColW = S(26);

            g.SetClip(Gdiplus::Rect(1, 1, w - 2, h - 2));
            for (size_t i = 0; i < panel.items->size(); ++i) {
                const auto& it = (*panel.items)[i];
                RECT r = panel.rowRects[i];
                OffsetRect(&r, 0, -panel.scrollY);
                if (r.bottom < 0 || r.top > h) continue;

                if (it.kind == FluentMenuItem::Kind::Separator) {
                    Gdiplus::Pen sp(sepC, 1.0f);
                    const float sy = static_cast<float>((r.top + r.bottom) / 2) + 0.5f;
                    g.DrawLine(&sp, static_cast<float>(r.left + S(6)), sy, static_cast<float>(r.right - S(6)), sy);
                    continue;
                }
                if (it.kind == FluentMenuItem::Kind::Header) {
                    Gdiplus::SolidBrush hb(textMuted);
                    Gdiplus::RectF hr(static_cast<float>(r.left + S(10)), static_cast<float>(r.top),
                                      static_cast<float>(r.right - r.left - S(16)), static_cast<float>(r.bottom - r.top));
                    g.DrawString(it.label.c_str(), -1, &fHeader, hr, &sfL, &hb);
                    continue;
                }

                const bool isHovered = (panel.hoverRow == static_cast<int>(i)) && it.enabled;
                const bool isSubOpen = (panel.openSubRow == static_cast<int>(i));
                if (isHovered || isSubOpen) {
                    Gdiplus::GraphicsPath hp;
                    AddRoundRectPathMenu(hp, static_cast<float>(r.left), static_cast<float>(r.top),
                                         static_cast<float>(r.right - r.left), static_cast<float>(r.bottom - r.top), rad);
                    Gdiplus::SolidBrush hbr((it.danger && isHovered && panel.hoverTrail == 0) ? dangerHoverC : hoverC);
                    g.FillPath(&hbr, &hp);
                }

                // Crisp vector checkmark (or subtle accent pill when checked)
                if (it.checked) {
                    Gdiplus::Pen cp(it.enabled ? accentC : textDisabled, Sf(1.8f));
                    cp.SetStartCap(Gdiplus::LineCapRound);
                    cp.SetEndCap(Gdiplus::LineCapRound);
                    cp.SetLineJoin(Gdiplus::LineJoinRound);
                    const float cx = static_cast<float>(r.left + S(10));
                    const float cy = static_cast<float>(r.top + r.bottom) * 0.5f;
                    Gdiplus::PointF pts[3] = {
                        { cx, cy + Sf(0.2f) },
                        { cx + Sf(3.4f), cy + Sf(3.6f) },
                        { cx + Sf(9.4f), cy - Sf(3.6f) }
                    };
                    g.DrawLines(&cp, pts, 3);
                }

                int rightLimit = r.right - S(10);
                if (!it.submenu.empty()) {
                    const float cx = static_cast<float>(r.right - S(12));
                    const float cy = static_cast<float>(r.top + r.bottom) * 0.5f;
                    Gdiplus::Pen ap(it.enabled ? textMuted : textDisabled, Sf(1.5f));
                    ap.SetStartCap(Gdiplus::LineCapRound);
                    ap.SetEndCap(Gdiplus::LineCapRound);
                    ap.SetLineJoin(Gdiplus::LineJoinRound);
                    Gdiplus::PointF pts[3] = {
                        { cx - Sf(2.2f), cy - Sf(4.0f) },
                        { cx + Sf(2.2f), cy },
                        { cx - Sf(2.2f), cy + Sf(4.0f) }
                    };
                    g.DrawLines(&ap, pts, 3);
                    rightLimit -= S(14);
                }

                // Optional inline trailing action buttons (e.g., overwrite ↻ and delete ×)
                auto drawTrailingBtn = [&](const RECT& rawTr, wchar_t glyph, bool isDangerBtn, bool hot) {
                    RECT tr = rawTr;
                    OffsetRect(&tr, 0, -panel.scrollY);
                    if (hot) {
                        Gdiplus::GraphicsPath tp;
                        AddRoundRectPathMenu(tp, static_cast<float>(tr.left), static_cast<float>(tr.top),
                                             static_cast<float>(tr.right - tr.left), static_cast<float>(tr.bottom - tr.top), Sf(4.0f));
                        Gdiplus::SolidBrush tbr(isDangerBtn ? dangerHoverC
                            : (darkMode ? Gdiplus::Color(255, 62, 62, 72) : Gdiplus::Color(255, 226, 226, 234)));
                        g.FillPath(&tbr, &tp);
                    }
                    const float cx = static_cast<float>(tr.left + tr.right) * 0.5f;
                    const float cy = static_cast<float>(tr.top + tr.bottom) * 0.5f;
                    const Gdiplus::Color gc = hot ? (isDangerBtn ? dangerTxtC : textPrimary) : textMuted;
                    Gdiplus::Pen gp(gc, Sf(1.5f));
                    gp.SetStartCap(Gdiplus::LineCapRound);
                    gp.SetEndCap(Gdiplus::LineCapRound);
                    if (glyph == L'×') {
                        const float d = Sf(3.6f);
                        g.DrawLine(&gp, cx - d, cy - d, cx + d, cy + d);
                        g.DrawLine(&gp, cx + d, cy - d, cx - d, cy + d);
                    } else {
                        // Circular refresh/update arrow glyph
                        const float radA = Sf(4.5f);
                        g.DrawArc(&gp, cx - radA, cy - radA, radA * 2.0f, radA * 2.0f, -60.0f, 275.0f);
                        g.DrawLine(&gp, cx + Sf(2.2f), cy - Sf(4.6f), cx + Sf(4.8f), cy - Sf(2.6f));
                        g.DrawLine(&gp, cx + Sf(2.2f), cy - Sf(4.6f), cx + Sf(1.2f), cy - Sf(1.6f));
                    }
                    rightLimit = std::min(rightLimit, static_cast<int>(tr.left) - S(4));
                };
                if (it.trailingId != 0 && (isHovered || it.checked)) {
                    drawTrailingBtn(panel.trailRect1[i], it.trailingGlyph, it.trailingDanger,
                                    isHovered && panel.hoverTrail == 1);
                } else if (it.trailingId != 0) {
                    rightLimit = std::min(rightLimit, static_cast<int>(panel.trailRect1[i].left) - S(4));
                }
                if (it.trailingId2 != 0 && (isHovered || it.checked)) {
                    drawTrailingBtn(panel.trailRect2[i], it.trailingGlyph2, false,
                                    isHovered && panel.hoverTrail == 2);
                } else if (it.trailingId2 != 0) {
                    rightLimit = std::min(rightLimit, static_cast<int>(panel.trailRect2[i].left) - S(4));
                }

                if (!it.accel.empty()) {
                    Gdiplus::SolidBrush ab(it.enabled ? textMuted : textDisabled);
                    Gdiplus::RectF ar(static_cast<float>(r.left + checkColW), static_cast<float>(r.top),
                                      static_cast<float>(rightLimit - (r.left + checkColW)), static_cast<float>(r.bottom - r.top));
                    g.DrawString(it.accel.c_str(), -1, &fAccel, ar, &sfR, &ab);
                    Gdiplus::RectF accM{};
                    g.MeasureString(it.accel.c_str(), -1, &fAccel, Gdiplus::PointF(0, 0), &sfL, &accM);
                    rightLimit -= static_cast<int>(std::ceil(accM.Width)) + S(10);
                }

                const Gdiplus::Color labelC = !it.enabled ? textDisabled
                    : ((it.danger && isHovered && panel.hoverTrail == 0) ? dangerTxtC : textPrimary);
                Gdiplus::SolidBrush lb(labelC);
                Gdiplus::RectF lr(static_cast<float>(r.left + checkColW), static_cast<float>(r.top),
                                  static_cast<float>(std::max<int>(10, static_cast<int>(rightLimit - (r.left + checkColW)))),
                                  static_cast<float>(r.bottom - r.top));
                g.DrawString(it.label.c_str(), -1, it.bold ? &fBold : &fReg, lr, &sfL, &lb);
            }

            // Subtle scroll indicators when tall menu overflows monitor work area
            if (panel.maxScrollY > 0) {
                const float trackH = static_cast<float>(h - S(12));
                const float thumbH = std::max(Sf(24.0f), trackH * (static_cast<float>(h) / static_cast<float>(h + panel.maxScrollY)));
                const float thumbY = Sf(6.0f) + (trackH - thumbH) * (static_cast<float>(panel.scrollY) / static_cast<float>(panel.maxScrollY));
                Gdiplus::SolidBrush sb(darkMode ? Gdiplus::Color(90, 255, 255, 255) : Gdiplus::Color(70, 0, 0, 0));
                Gdiplus::GraphicsPath sp;
                AddRoundRectPathMenu(sp, static_cast<float>(w - S(5)), thumbY, Sf(3.0f), thumbH, Sf(1.5f));
                g.FillPath(&sb, &sp);
            }

            g.ResetClip();
            Gdiplus::Pen bp(borderC, 1.0f);
            g.DrawRectangle(&bp, 0.5f, 0.5f, static_cast<float>(w) - 1.0f, static_cast<float>(h) - 1.0f);
        }

        BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
        SelectObject(memDC, oldBmp);
        DeleteObject(bmp);
        DeleteDC(memDC);
    }

    static bool EnsureMenuClass(HINSTANCE hInst) {
        static bool registered = false;
        if (registered) return true;
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = StaticMenuWndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.style = CS_DROPSHADOW;
        wc.lpszClassName = L"FluidCursorFluentMenuClass";
        if (RegisterClassExW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
            registered = true;
        }
        return registered;
    }

    bool OpenPanel(const std::vector<FluentMenuItem>& items, POINT anchorScreen, bool alignBottom,
                   int minWidthDip, const RECT* parentRowScreen = nullptr) {
        HMONITOR mon = MonitorFromPoint(anchorScreen, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        RECT work{ 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
        if (GetMonitorInfoW(mon, &mi)) work = mi.rcWork;

        auto panel = std::make_unique<Panel>();
        panel->items = &items;
        ComputePanelGeometry(*panel, minWidthDip, (work.bottom - work.top) - S(16));

        int x = anchorScreen.x;
        int y = alignBottom ? (anchorScreen.y - panel->height) : anchorScreen.y;
        if (parentRowScreen) {
            x = parentRowScreen->right - S(2);
            y = parentRowScreen->top - S(5);
            if (x + panel->width > work.right - S(4)) {
                x = parentRowScreen->left - panel->width + S(2);
            }
        }
        x = std::clamp(x, static_cast<int>(work.left + S(4)),
                       std::max(static_cast<int>(work.left + S(4)), static_cast<int>(work.right - panel->width - S(4))));
        y = std::clamp(y, static_cast<int>(work.top + S(4)),
                       std::max(static_cast<int>(work.top + S(4)), static_cast<int>(work.bottom - panel->height - S(4))));

        HINSTANCE hInst = GetModuleHandleW(nullptr);
        if (!EnsureMenuClass(hInst)) return false;

        HWND hwnd = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            L"FluidCursorFluentMenuClass",
            L"",
            WS_POPUP,
            x, y, panel->width, panel->height,
            owner, nullptr, hInst, this);
        if (!hwnd) return false;

        const DWORD cornerPref = DWMWCP_ROUND;
        DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &cornerPref, sizeof(cornerPref));
        const COLORREF bCol = darkMode ? RGB(56, 56, 64) : RGB(224, 224, 230);
        DwmSetWindowAttribute(hwnd, 34 /* DWMWA_BORDER_COLOR */, &bCol, sizeof(bCol));

        panel->hwnd = hwnd;
        panels.push_back(std::move(panel));
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        UpdateWindow(hwnd);
        return true;
    }

    void OpenSubmenuFor(int panelIdx, int rowIdx) {
        if (panelIdx < 0 || static_cast<size_t>(panelIdx) >= panels.size()) return;
        Panel& p = *panels[static_cast<size_t>(panelIdx)];
        if (p.openSubRow == rowIdx) return;
        CloseFromLevel(static_cast<size_t>(panelIdx) + 1);
        if (rowIdx < 0 || static_cast<size_t>(rowIdx) >= p.items->size()) return;
        const auto& it = (*p.items)[static_cast<size_t>(rowIdx)];
        if (!it.enabled || it.submenu.empty()) return;

        RECT r = p.rowRects[static_cast<size_t>(rowIdx)];
        OffsetRect(&r, 0, -p.scrollY);
        POINT tl{ r.left, r.top }, br{ r.right, r.bottom };
        ClientToScreen(p.hwnd, &tl);
        ClientToScreen(p.hwnd, &br);
        RECT screenRow{ tl.x, tl.y, br.x, br.y };
        p.openSubRow = rowIdx;
        InvalidateRect(p.hwnd, nullptr, FALSE);
        OpenPanel(it.submenu, { screenRow.right, screenRow.top }, false, 168, &screenRow);
    }

    void HitTestPanel(Panel& p, POINT clientPt, int& outRow, int& outTrail) const {
        outRow = -1;
        outTrail = 0;
        for (size_t i = 0; i < p.rowRects.size(); ++i) {
            RECT r = p.rowRects[i];
            OffsetRect(&r, 0, -p.scrollY);
            if (!PtInRect(&r, clientPt)) continue;
            const auto& it = (*p.items)[i];
            if (it.kind != FluentMenuItem::Kind::Action || !it.enabled) return;
            outRow = static_cast<int>(i);
            if (it.trailingId != 0) {
                RECT tr = p.trailRect1[i];
                OffsetRect(&tr, 0, -p.scrollY);
                if (PtInRect(&tr, clientPt)) { outTrail = 1; return; }
            }
            if (it.trailingId2 != 0) {
                RECT tr = p.trailRect2[i];
                OffsetRect(&tr, 0, -p.scrollY);
                if (PtInRect(&tr, clientPt)) { outTrail = 2; return; }
            }
            return;
        }
    }

    void MoveHover(int delta) {
        if (panels.empty()) return;
        Panel& p = *panels.back();
        const int n = static_cast<int>(p.items->size());
        if (n <= 0) return;
        int idx = p.hoverRow;
        for (int step = 0; step < n; ++step) {
            idx = (idx < 0) ? (delta > 0 ? 0 : n - 1) : ((idx + delta + n) % n);
            const auto& it = (*p.items)[static_cast<size_t>(idx)];
            if (it.kind == FluentMenuItem::Kind::Action && it.enabled) {
                p.hoverRow = idx;
                p.hoverTrail = 0;
                ResetTooltipTarget();
                const RECT& r = p.rowRects[static_cast<size_t>(idx)];
                if (r.top < p.scrollY) p.scrollY = std::max(0, static_cast<int>(r.top) - S(4));
                else if (r.bottom > p.scrollY + p.height) p.scrollY = std::min(p.maxScrollY, static_cast<int>(r.bottom) - p.height + S(4));
                InvalidateRect(p.hwnd, nullptr, FALSE);
                return;
            }
        }
    }

    void ActivateHovered(int panelIdx) {
        if (panelIdx < 0 || static_cast<size_t>(panelIdx) >= panels.size()) return;
        Panel& p = *panels[static_cast<size_t>(panelIdx)];
        if (p.hoverRow < 0 || static_cast<size_t>(p.hoverRow) >= p.items->size()) return;
        const auto& it = (*p.items)[static_cast<size_t>(p.hoverRow)];
        if (!it.enabled) return;
        if (p.hoverTrail == 1 && it.trailingId != 0) {
            chosenCmd = it.trailingId;
            done = true;
            return;
        }
        if (p.hoverTrail == 2 && it.trailingId2 != 0) {
            chosenCmd = it.trailingId2;
            done = true;
            return;
        }
        if (!it.submenu.empty()) {
            OpenSubmenuFor(panelIdx, p.hoverRow);
            if (panels.size() > static_cast<size_t>(panelIdx) + 1) MoveHover(1);
            return;
        }
        if (it.id != 0) {
            chosenCmd = it.id;
            done = true;
        }
    }

    static LRESULT CALLBACK StaticMenuWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        FluentMenuSession* self = nullptr;
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            self = static_cast<FluentMenuSession*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        } else {
            self = reinterpret_cast<FluentMenuSession*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }
        if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);

        switch (msg) {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            const int idx = self->FindPanelIndex(hwnd);
            if (idx >= 0) {
                self->PaintPanel(*self->panels[static_cast<size_t>(idx)], hdc);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }
    }
};

} // namespace detail

inline UINT TrackFluentPopupMenu(
    HWND owner,
    const std::vector<FluentMenuItem>& items,
    POINT anchorScreen,
    bool alignBottom = false,
    int minWidthDip = 188,
    UINT dpiOverride = 0) {

    if (items.empty()) return 0;

    // Ensure GDI+ is active even if called from TrayUI before SettingsUI ever opens
    ULONG_PTR gdipToken = 0;
    Gdiplus::GdiplusStartupInput gdipIn{};
    const bool startedGdip = (Gdiplus::GdiplusStartup(&gdipToken, &gdipIn, nullptr) == Gdiplus::Ok);

    UINT retCmd = 0;
    {
        detail::FluentMenuSession sess;
        sess.owner = owner;
        sess.darkMode = ResolveFluentDarkMode();
        sess.accentRef = QueryWindowsSystemAccent(sess.darkMode);
        if (dpiOverride >= 72) {
            sess.dpi = dpiOverride;
        } else {
            UINT monDpi = 96;
            if (owner && IsWindow(owner)) {
                monDpi = GetDpiForWindow(owner);
            }
            if (monDpi < 72) {
                HDC dc = GetDC(nullptr);
                if (dc) {
                    monDpi = static_cast<UINT>(GetDeviceCaps(dc, LOGPIXELSX));
                    ReleaseDC(nullptr, dc);
                }
            }
            sess.dpi = std::max(monDpi, 96u);
        }

        // A topmost popup created while this process is not the foreground
        // process lands at the bottom of the topmost band: below the taskbar
        // and its tray overflow flyout (measured on Windows 10 19045: menu
        // z=57, Shell_TrayWnd z=26, NotifyIconOverflowWindow z=30; all
        // topmost, band 1). Claim foreground for the owner FIRST, then show
        // the menu, which is created at the top of the topmost band.
        if (owner && IsWindow(owner)) {
            SetForegroundWindow(owner);
        }
        if (sess.OpenPanel(items, anchorScreen, alignBottom, minWidthDip)) {
            // Track mouse/keyboard cleanly across all cascading panels until click or dismiss
            MSG msg{};
            while (!sess.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
                if (msg.message == WM_QUIT) {
                    PostQuitMessage(static_cast<int>(msg.wParam));
                    break;
                }
                if (msg.message == WM_ACTIVATEAPP && msg.wParam == FALSE) {
                    sess.done = true;
                    break;
                }
                if (msg.message == WM_CANCELMODE ||
                    (msg.message == WM_ACTIVATE && LOWORD(msg.wParam) == WA_INACTIVE &&
                     !sess.IsMenuWindow(reinterpret_cast<HWND>(msg.lParam)) &&
                     reinterpret_cast<HWND>(msg.lParam) != owner)) {
                    sess.done = true;
                    break;
                }
                if (msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN) {
                    const WPARAM vk = msg.wParam;
                    if (vk == VK_ESCAPE) {
                        if (sess.panels.size() > 1) {
                            sess.CloseFromLevel(sess.panels.size() - 1);
                            InvalidateRect(sess.panels.back()->hwnd, nullptr, FALSE);
                        } else {
                            sess.done = true;
                        }
                        continue;
                    }
                    if (vk == VK_DOWN)  { sess.MoveHover(1); continue; }
                    if (vk == VK_UP)    { sess.MoveHover(-1); continue; }
                    if (vk == VK_RIGHT) {
                        const int pi = static_cast<int>(sess.panels.size()) - 1;
                        if (pi >= 0) {
                            auto& p = *sess.panels[static_cast<size_t>(pi)];
                            if (p.hoverRow >= 0 && !(*p.items)[static_cast<size_t>(p.hoverRow)].submenu.empty()) {
                                sess.OpenSubmenuFor(pi, p.hoverRow);
                                sess.MoveHover(1);
                            }
                        }
                        continue;
                    }
                    if (vk == VK_LEFT) {
                        if (sess.panels.size() > 1) {
                            sess.CloseFromLevel(sess.panels.size() - 1);
                            InvalidateRect(sess.panels.back()->hwnd, nullptr, FALSE);
                        }
                        continue;
                    }
                    if (vk == VK_RETURN || vk == VK_SPACE) {
                        sess.ActivateHovered(static_cast<int>(sess.panels.size()) - 1);
                        continue;
                    }
                    continue;
                }
                if (msg.message == WM_TIMER && msg.hwnd == nullptr && sess.tooltipTimerRunning &&
                    msg.wParam == sess.tooltipTimerId) {
                    sess.OnTooltipTimer();
                    continue;
                }
                if (msg.message == WM_MOUSEMOVE) {
                    POINT sp{};
                    GetCursorPos(&sp);
                    int hitPanel = -1;
                    for (int pi = static_cast<int>(sess.panels.size()) - 1; pi >= 0; --pi) {
                        RECT wr{};
                        GetWindowRect(sess.panels[static_cast<size_t>(pi)]->hwnd, &wr);
                        if (PtInRect(&wr, sp)) { hitPanel = pi; break; }
                    }
                    if (hitPanel >= 0) {
                        auto& p = *sess.panels[static_cast<size_t>(hitPanel)];
                        POINT cp = sp;
                        ScreenToClient(p.hwnd, &cp);
                        int r = -1, tr = 0;
                        sess.HitTestPanel(p, cp, r, tr);
                        if (r != p.hoverRow || tr != p.hoverTrail) {
                            p.hoverRow = r;
                            p.hoverTrail = tr;
                            InvalidateRect(p.hwnd, nullptr, FALSE);
                        }
                        sess.UpdateTooltipTarget(hitPanel, r, tr);
                        if (r >= 0 && !(*p.items)[static_cast<size_t>(r)].submenu.empty()) {
                            sess.OpenSubmenuFor(hitPanel, r);
                        } else if (r >= 0 && p.openSubRow != -1) {
                            sess.CloseFromLevel(static_cast<size_t>(hitPanel) + 1);
                            InvalidateRect(p.hwnd, nullptr, FALSE);
                        }
                    } else {
                        sess.UpdateTooltipTarget(-1, -1, 0);
                    }
                    continue;
                }
                if (msg.message == WM_MOUSEWHEEL) {
                    POINT sp{};
                    GetCursorPos(&sp);
                    for (int pi = static_cast<int>(sess.panels.size()) - 1; pi >= 0; --pi) {
                        auto& p = *sess.panels[static_cast<size_t>(pi)];
                        RECT wr{};
                        GetWindowRect(p.hwnd, &wr);
                        if (PtInRect(&wr, sp)) {
                            if (p.maxScrollY > 0) {
                                const int delta = GET_WHEEL_DELTA_WPARAM(msg.wParam);
                                p.scrollY = std::clamp(p.scrollY - (delta > 0 ? sess.S(36) : -sess.S(36)), 0, p.maxScrollY);
                                sess.ResetTooltipTarget();
                                InvalidateRect(p.hwnd, nullptr, FALSE);
                            }
                            break;
                        }
                    }
                    continue;
                }
                if (msg.message == WM_LBUTTONDOWN || msg.message == WM_RBUTTONDOWN ||
                    msg.message == WM_NCLBUTTONDOWN || msg.message == WM_NCRBUTTONDOWN) {
                    POINT sp{};
                    GetCursorPos(&sp);
                    int hitPanel = -1;
                    for (int pi = static_cast<int>(sess.panels.size()) - 1; pi >= 0; --pi) {
                        RECT wr{};
                        GetWindowRect(sess.panels[static_cast<size_t>(pi)]->hwnd, &wr);
                        if (PtInRect(&wr, sp)) { hitPanel = pi; break; }
                    }
                    if (hitPanel < 0) {
                        sess.done = true;
                        break;
                    }
                    auto& p = *sess.panels[static_cast<size_t>(hitPanel)];
                    POINT cp = sp;
                    ScreenToClient(p.hwnd, &cp);
                    int r = -1, tr = 0;
                    sess.HitTestPanel(p, cp, r, tr);
                    p.hoverRow = r;
                    p.hoverTrail = tr;
                    sess.UpdateTooltipTarget(hitPanel, r, tr);
                    if (msg.message == WM_LBUTTONDOWN && r >= 0) {
                        sess.ActivateHovered(hitPanel);
                    }
                    continue;
                }
                if (msg.message == WM_LBUTTONUP || msg.message == WM_RBUTTONUP) {
                    continue;
                }

                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            retCmd = sess.chosenCmd;
            sess.CloseFromLevel(0);
        }
    }

    if (startedGdip) {
        Gdiplus::GdiplusShutdown(gdipToken);
    }
    return retCmd;
}

// Clean Fluent 2 dark/light rounded text input dialog (for naming new user presets — zero native white box!)
inline bool ShowFluentInputDialog(
    HWND owner,
    const std::wstring& title,
    const std::wstring& placeholder,
    const std::wstring& initialText,
    const std::wstring& confirmLabel,
    const std::wstring& cancelLabel,
    std::wstring& outText) {

    ULONG_PTR gdipToken = 0;
    Gdiplus::GdiplusStartupInput gdipIn{};
    const bool startedGdip = (Gdiplus::GdiplusStartup(&gdipToken, &gdipIn, nullptr) == Gdiplus::Ok);

    struct State {
        bool darkMode = true;
        COLORREF accent = RGB(96, 205, 255);
        UINT dpi = 96;
        std::wstring title;
        std::wstring confirmLabel;
        std::wstring cancelLabel;
        std::wstring result;
        bool accepted = false;
        bool done = false;
        HWND hwnd = nullptr;
        HWND edit = nullptr;
        HFONT editFont = nullptr;
        HBRUSH editBgBrush = nullptr;
        RECT okRect{};
        RECT cancelRect{};
        RECT editBoxRect{};
        int hoverBtn = 0; // 0=none, 1=ok, 2=cancel
        WNDPROC origEditProc = nullptr;
        int S(int d) const { return MulDiv(d, static_cast<int>(dpi), 96); }
        float Sf(float d) const { return d * (static_cast<float>(dpi) / 96.0f); }
    } st;

    st.darkMode = ResolveFluentDarkMode();
    st.accent = QueryWindowsSystemAccent(st.darkMode);
    st.dpi = (owner && IsWindow(owner)) ? std::max(GetDpiForWindow(owner), 96u) : 96u;
    st.title = title;
    st.confirmLabel = confirmLabel;
    st.cancelLabel = cancelLabel;

    auto editSubclass = [](HWND hEdit, UINT msg, WPARAM wp, LPARAM lp) -> LRESULT {
        auto* s = reinterpret_cast<State*>(GetWindowLongPtrW(hEdit, GWLP_USERDATA));
        if (s) {
            if (msg == WM_KEYDOWN && wp == VK_RETURN) {
                wchar_t buf[128]{};
                GetWindowTextW(hEdit, buf, 128);
                s->result = buf;
                s->accepted = true;
                s->done = true;
                return 0;
            }
            if (msg == WM_KEYDOWN && wp == VK_ESCAPE) {
                s->accepted = false;
                s->done = true;
                return 0;
            }
            return CallWindowProcW(s->origEditProc, hEdit, msg, wp, lp);
        }
        return DefWindowProcW(hEdit, msg, wp, lp);
    };

    auto dlgProc = [](HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) -> LRESULT {
        State* s = nullptr;
        if (msg == WM_NCCREATE) {
            s = static_cast<State*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
        } else {
            s = reinterpret_cast<State*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }
        if (!s) return DefWindowProcW(hwnd, msg, wp, lp);

        switch (msg) {
        case WM_CTLCOLOREDIT: {
            HDC edc = reinterpret_cast<HDC>(wp);
            SetTextColor(edc, s->darkMode ? RGB(243, 243, 245) : RGB(24, 24, 27));
            SetBkColor(edc, s->darkMode ? RGB(22, 22, 26) : RGB(255, 255, 255));
            return reinterpret_cast<LRESULT>(s->editBgBrush);
        }
        case WM_MOUSEMOVE: {
            POINT pt{ static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)) };
            int nh = PtInRect(&s->okRect, pt) ? 1 : (PtInRect(&s->cancelRect, pt) ? 2 : 0);
            if (nh != s->hoverBtn) {
                s->hoverBtn = nh;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONDOWN: {
            POINT pt{ static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)) };
            if (PtInRect(&s->okRect, pt)) {
                wchar_t buf[128]{};
                GetWindowTextW(s->edit, buf, 128);
                s->result = buf;
                s->accepted = true;
                s->done = true;
                return 0;
            }
            if (PtInRect(&s->cancelRect, pt)) {
                s->accepted = false;
                s->done = true;
                return 0;
            }
            return 0;
        }
        case WM_CLOSE:
            s->accepted = false;
            s->done = true;
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT cr{};
            GetClientRect(hwnd, &cr);
            const int w = cr.right, h = cr.bottom;
            HDC memDC = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
            HGDIOBJ old = SelectObject(memDC, bmp);
            {
                Gdiplus::Graphics g(memDC);
                g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

                const Gdiplus::Color bg = s->darkMode ? Gdiplus::Color(255, 32, 32, 36) : Gdiplus::Color(255, 250, 250, 252);
                const Gdiplus::Color bd = s->darkMode ? Gdiplus::Color(255, 58, 58, 66) : Gdiplus::Color(255, 222, 222, 230);
                const Gdiplus::Color editBg = s->darkMode ? Gdiplus::Color(255, 22, 22, 26) : Gdiplus::Color(255, 255, 255, 255);
                const Gdiplus::Color accentC(255, GetRValue(s->accent), GetGValue(s->accent), GetBValue(s->accent));
                const Gdiplus::Color txt = s->darkMode ? Gdiplus::Color(255, 243, 243, 245) : Gdiplus::Color(255, 24, 24, 27);
                const Gdiplus::Color okTxt = s->darkMode ? Gdiplus::Color(255, 16, 18, 22) : Gdiplus::Color(255, 255, 255, 255);

                Gdiplus::SolidBrush bgBr(bg);
                g.FillRectangle(&bgBr, 0, 0, w, h);

                const wchar_t* fn = PreferredUiFontFamily();
                Gdiplus::Font fTitle(fn, s->Sf(14.5f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
                Gdiplus::Font fBtn(fn, s->Sf(13.0f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
                Gdiplus::StringFormat sfL(Gdiplus::StringFormatFlagsNoWrap);
                Gdiplus::StringFormat sfC(Gdiplus::StringFormatFlagsNoWrap);
                sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
                sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);

                Gdiplus::SolidBrush tBr(txt);
                g.DrawString(s->title.c_str(), -1, &fTitle,
                             Gdiplus::RectF(s->Sf(18), s->Sf(16), static_cast<float>(w - s->S(36)), s->Sf(24)), &sfL, &tBr);

                // Input frame
                Gdiplus::GraphicsPath ep;
                detail::AddRoundRectPathMenu(ep, static_cast<float>(s->editBoxRect.left), static_cast<float>(s->editBoxRect.top),
                                             static_cast<float>(s->editBoxRect.right - s->editBoxRect.left),
                                             static_cast<float>(s->editBoxRect.bottom - s->editBoxRect.top), s->Sf(6.0f));
                Gdiplus::SolidBrush eBr(editBg);
                g.FillPath(&eBr, &ep);
                Gdiplus::Pen ePen(accentC, 1.25f);
                g.DrawPath(&ePen, &ep);

                // Cancel button
                {
                    Gdiplus::GraphicsPath cp;
                    detail::AddRoundRectPathMenu(cp, static_cast<float>(s->cancelRect.left), static_cast<float>(s->cancelRect.top),
                                                 static_cast<float>(s->cancelRect.right - s->cancelRect.left),
                                                 static_cast<float>(s->cancelRect.bottom - s->cancelRect.top), s->Sf(6.0f));
                    Gdiplus::SolidBrush cb(s->hoverBtn == 2
                        ? (s->darkMode ? Gdiplus::Color(255, 52, 52, 60) : Gdiplus::Color(255, 232, 232, 238))
                        : (s->darkMode ? Gdiplus::Color(255, 42, 42, 48) : Gdiplus::Color(255, 242, 242, 246)));
                    g.FillPath(&cb, &cp);
                    Gdiplus::Pen cPen(bd, 1.0f);
                    g.DrawPath(&cPen, &cp);
                    g.DrawString(s->cancelLabel.c_str(), -1, &fBtn,
                                 Gdiplus::RectF(static_cast<float>(s->cancelRect.left), static_cast<float>(s->cancelRect.top),
                                                static_cast<float>(s->cancelRect.right - s->cancelRect.left),
                                                static_cast<float>(s->cancelRect.bottom - s->cancelRect.top)),
                                 &sfC, &tBr);
                }

                // OK button (accent filled)
                {
                    Gdiplus::GraphicsPath op;
                    detail::AddRoundRectPathMenu(op, static_cast<float>(s->okRect.left), static_cast<float>(s->okRect.top),
                                                 static_cast<float>(s->okRect.right - s->okRect.left),
                                                 static_cast<float>(s->okRect.bottom - s->okRect.top), s->Sf(6.0f));
                    Gdiplus::SolidBrush ob(accentC);
                    g.FillPath(&ob, &op);
                    Gdiplus::SolidBrush otBr(okTxt);
                    g.DrawString(s->confirmLabel.c_str(), -1, &fBtn,
                                 Gdiplus::RectF(static_cast<float>(s->okRect.left), static_cast<float>(s->okRect.top),
                                                static_cast<float>(s->okRect.right - s->okRect.left),
                                                static_cast<float>(s->okRect.bottom - s->okRect.top)),
                                 &sfC, &otBr);
                }

                Gdiplus::Pen bPen(bd, 1.0f);
                g.DrawRectangle(&bPen, 0.5f, 0.5f, static_cast<float>(w) - 1.0f, static_cast<float>(h) - 1.0f);
            }
            BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
            SelectObject(memDC, old);
            DeleteObject(bmp);
            DeleteDC(memDC);
            EndPaint(hwnd, &ps);
            return 0;
        }
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
        }
    };

    HINSTANCE hInst = GetModuleHandleW(nullptr);
    static bool dlgReg = false;
    if (!dlgReg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = dlgProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.style = CS_DROPSHADOW;
        wc.lpszClassName = L"FluidCursorFluentInputDlgClass";
        if (RegisterClassExW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) dlgReg = true;
    }

    const int dlgW = st.S(336);
    const int dlgH = st.S(144);
    RECT ownerR{};
    if (owner && IsWindow(owner)) GetWindowRect(owner, &ownerR);
    else { ownerR = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) }; }
    const int x = (ownerR.left + ownerR.right - dlgW) / 2;
    const int y = (ownerR.top + ownerR.bottom - dlgH) / 2;

    st.editBoxRect = { st.S(18), st.S(50), dlgW - st.S(18), st.S(84) };
    st.okRect      = { dlgW - st.S(18) - st.S(88), dlgH - st.S(16) - st.S(32), dlgW - st.S(18), dlgH - st.S(16) };
    st.cancelRect  = { st.okRect.left - st.S(8) - st.S(84), st.okRect.top, st.okRect.left - st.S(8), st.okRect.bottom };
    st.editBgBrush = CreateSolidBrush(st.darkMode ? RGB(22, 22, 26) : RGB(255, 255, 255));
    st.editFont = CreateFontW(-st.S(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                              DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                              DEFAULT_PITCH | FF_DONTCARE, PreferredUiFontFamily());

    st.hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        L"FluidCursorFluentInputDlgClass",
        title.c_str(),
        WS_POPUP,
        x, y, dlgW, dlgH,
        owner, nullptr, hInst, &st);

    if (st.hwnd) {
        const DWORD cp = DWMWCP_ROUND;
        DwmSetWindowAttribute(st.hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &cp, sizeof(cp));
        const COLORREF bCol = st.darkMode ? RGB(58, 58, 66) : RGB(222, 222, 230);
        DwmSetWindowAttribute(st.hwnd, 34 /* DWMWA_BORDER_COLOR */, &bCol, sizeof(bCol));

        st.edit = CreateWindowExW(
            0, L"EDIT", initialText.c_str(),
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
            st.editBoxRect.left + st.S(10), st.editBoxRect.top + st.S(7),
            (st.editBoxRect.right - st.editBoxRect.left) - st.S(20),
            (st.editBoxRect.bottom - st.editBoxRect.top) - st.S(14),
            st.hwnd, nullptr, hInst, nullptr);
        if (st.edit) {
            SendMessageW(st.edit, WM_SETFONT, reinterpret_cast<WPARAM>(st.editFont), TRUE);
            SendMessageW(st.edit, EM_SETLIMITTEXT, 40, 0);
            if (!placeholder.empty()) {
                SendMessageW(st.edit, 0x1501 /* EM_SETCUEBANNER */, TRUE, reinterpret_cast<LPARAM>(placeholder.c_str()));
            }
            SetWindowLongPtrW(st.edit, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&st));
            st.origEditProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
                st.edit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(static_cast<WNDPROC>(editSubclass))));
        }

        if (owner && IsWindow(owner)) EnableWindow(owner, FALSE);
        ShowWindow(st.hwnd, SW_SHOW);
        SetForegroundWindow(st.hwnd);
        if (st.edit) {
            SetFocus(st.edit);
            SendMessageW(st.edit, EM_SETSEL, 0, -1);
        }

        MSG msg{};
        while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (msg.message == WM_QUIT) {
                PostQuitMessage(static_cast<int>(msg.wParam));
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        if (owner && IsWindow(owner)) {
            EnableWindow(owner, TRUE);
            SetForegroundWindow(owner);
        }
        DestroyWindow(st.hwnd);
    }

    if (st.editFont) DeleteObject(st.editFont);
    if (st.editBgBrush) DeleteObject(st.editBgBrush);
    if (startedGdip) Gdiplus::GdiplusShutdown(gdipToken);

    if (st.accepted) {
        outText = st.result;
        return true;
    }
    return false;
}

// Fluent 2 dark/light rounded modal dialog matching SettingsUI & TrackFluentPopupMenu
// (replaces legacy Win32 white MessageBoxW popups throughout the application).
inline int ShowFluentMessageBox(
    HWND owner,
    const wchar_t* text,
    const wchar_t* title,
    UINT flags = MB_OK | MB_ICONINFORMATION) {

    const std::wstring bodyText = text ? std::wstring(text) : std::wstring{};
    const std::wstring titleText = (title && *title) ? std::wstring(title) : std::wstring(L"FluidCursor");

    std::wstring lblOk, lblYes, lblNo, lblCancel;
    {
        auto& stLbl = detail::FluentDialogLabelsStorage();
        std::lock_guard<std::mutex> lk(stLbl.mtx);
        lblOk = stLbl.ok;
        lblYes = stLbl.yes;
        lblNo = stLbl.no;
        lblCancel = stLbl.cancel;
    }

    struct BtnDef {
        int id = IDOK;
        std::wstring label;
        RECT rect{};
        bool primary = false;
    };

    std::vector<BtnDef> buttons;
    int escapeResult = IDOK;
    switch (flags & MB_TYPEMASK) {
    case MB_OKCANCEL:
        buttons.push_back({ IDOK, lblOk, {}, false });
        buttons.push_back({ IDCANCEL, lblCancel, {}, false });
        escapeResult = IDCANCEL;
        break;
    case MB_YESNO:
        buttons.push_back({ IDYES, lblYes, {}, false });
        buttons.push_back({ IDNO, lblNo, {}, false });
        escapeResult = IDNO;
        break;
    case MB_YESNOCANCEL:
        buttons.push_back({ IDYES, lblYes, {}, false });
        buttons.push_back({ IDNO, lblNo, {}, false });
        buttons.push_back({ IDCANCEL, lblCancel, {}, false });
        escapeResult = IDCANCEL;
        break;
    default:
        buttons.push_back({ IDOK, lblOk, {}, false });
        escapeResult = IDOK;
        break;
    }

    size_t defaultIdx = 0;
    const UINT defMask = flags & MB_DEFMASK;
    if (defMask == MB_DEFBUTTON2 && buttons.size() >= 2) defaultIdx = 1;
    else if (defMask == MB_DEFBUTTON3 && buttons.size() >= 3) defaultIdx = 2;
    buttons[defaultIdx].primary = true;

    ULONG_PTR gdipToken = 0;
    Gdiplus::GdiplusStartupInput gdipIn{};
    const bool startedGdip = (Gdiplus::GdiplusStartup(&gdipToken, &gdipIn, nullptr) == Gdiplus::Ok);

    struct State {
        bool darkMode = true;
        COLORREF accent = RGB(96, 205, 255);
        UINT dpi = 96;
        UINT iconType = 0;
        std::wstring title;
        std::wstring body;
        std::vector<BtnDef> buttons;
        int focusIdx = 0;
        int hoverIdx = -1;
        int escapeResult = IDOK;
        int result = IDOK;
        bool done = false;
        HWND hwnd = nullptr;
        RECT closeBtnRect{};
        bool hoverClose = false;
        bool dragging = false;
        POINT dragStartScreen{};
        POINT dragWinStart{};
        int headerH = 0;
        int bodyLeft = 0;
        int bodyTop = 0;
        int bodyW = 0;
        int bodyH = 0;
        int footerTop = 0;
        int S(int d) const { return MulDiv(d, static_cast<int>(dpi), 96); }
        float Sf(float d) const { return d * (static_cast<float>(dpi) / 96.0f); }
    } st;

    st.darkMode = ResolveFluentDarkMode();
    st.accent = QueryWindowsSystemAccent(st.darkMode);
    if (owner && IsWindow(owner)) {
        st.dpi = std::max(GetDpiForWindow(owner), 96u);
    } else {
        HDC sdc = GetDC(nullptr);
        if (sdc) {
            st.dpi = std::max<UINT>(static_cast<UINT>(GetDeviceCaps(sdc, LOGPIXELSX)), 96u);
            ReleaseDC(nullptr, sdc);
        }
    }
    st.iconType = flags & MB_ICONMASK;
    st.title = titleText;
    st.body = bodyText;
    st.buttons = std::move(buttons);
    st.focusIdx = static_cast<int>(defaultIdx);
    st.escapeResult = escapeResult;
    st.result = escapeResult;

    // Measure wrapped body text to compute crisp, unclipped dialog dimensions
    const int dlgW = st.S(416);
    const int padX = st.S(20);
    const bool hasIcon = (st.iconType != 0);
    const int iconColW = hasIcon ? st.S(42) : 0;
    st.headerH = st.S(46);
    st.bodyLeft = padX + iconColW;
    st.bodyTop = st.headerH + st.S(4);
    st.bodyW = dlgW - st.bodyLeft - padX;

    int measuredBodyH = st.S(42);
    {
        HDC sdc = GetDC(nullptr);
        Gdiplus::Graphics g(sdc);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
        Gdiplus::Font fBody(PreferredUiFontFamily(), st.Sf(13.0f), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::StringFormat sf;
        sf.SetAlignment(Gdiplus::StringAlignmentNear);
        sf.SetLineAlignment(Gdiplus::StringAlignmentNear);
        Gdiplus::RectF box{};
        g.MeasureString(st.body.c_str(), -1, &fBody,
                        Gdiplus::RectF(0.0f, 0.0f, static_cast<float>(st.bodyW), static_cast<float>(st.S(360))),
                        &sf, &box);
        measuredBodyH = std::max(st.S(38), static_cast<int>(std::ceil(box.Height)) + st.S(8));
        ReleaseDC(nullptr, sdc);
    }
    st.bodyH = std::min(measuredBodyH, st.S(340));
    const int footerH = st.S(58);
    st.footerTop = st.bodyTop + st.bodyH + st.S(16);
    const int dlgH = st.footerTop + footerH;

    st.closeBtnRect = { dlgW - st.S(38), st.S(10), dlgW - st.S(10), st.S(38) };

    // Layout right-aligned footer buttons cleanly (sized to label width with minimum 80 DIP)
    {
        HDC sdc = GetDC(nullptr);
        Gdiplus::Graphics g(sdc);
        Gdiplus::Font fBtn(PreferredUiFontFamily(), st.Sf(13.0f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
        Gdiplus::StringFormat sf(Gdiplus::StringFormatFlagsNoWrap);
        const int btnH = st.S(32);
        const int btnY = st.footerTop + (footerH - btnH) / 2;
        const int gap = st.S(8);
        int rightX = dlgW - padX;
        for (int i = static_cast<int>(st.buttons.size()) - 1; i >= 0; --i) {
            Gdiplus::RectF m{};
            g.MeasureString(st.buttons[static_cast<size_t>(i)].label.c_str(), -1, &fBtn,
                            Gdiplus::PointF(0, 0), &sf, &m);
            const int bw = std::clamp(static_cast<int>(std::ceil(m.Width)) + st.S(30), st.S(80), st.S(124));
            st.buttons[static_cast<size_t>(i)].rect = { rightX - bw, btnY, rightX, btnY + btnH };
            rightX -= bw + gap;
        }
        ReleaseDC(nullptr, sdc);
    }

    auto dlgProc = [](HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) -> LRESULT {
        State* s = nullptr;
        if (msg == WM_NCCREATE) {
            s = static_cast<State*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
        } else {
            s = reinterpret_cast<State*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }
        if (!s) return DefWindowProcW(hwnd, msg, wp, lp);

        switch (msg) {
        case WM_KEYDOWN: {
            const int n = static_cast<int>(s->buttons.size());
            if (wp == VK_ESCAPE) {
                s->result = s->escapeResult;
                s->done = true;
                return 0;
            }
            if (wp == VK_RETURN || wp == VK_SPACE) {
                if (s->focusIdx >= 0 && s->focusIdx < n) {
                    s->result = s->buttons[static_cast<size_t>(s->focusIdx)].id;
                }
                s->done = true;
                return 0;
            }
            if ((wp == VK_TAB || wp == VK_RIGHT || wp == VK_LEFT) && n > 1) {
                const bool back = (wp == VK_LEFT) || (wp == VK_TAB && (GetKeyState(VK_SHIFT) & 0x8000) != 0);
                s->focusIdx = (s->focusIdx + (back ? -1 : 1) + n) % n;
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            POINT pt{ static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)) };
            if (s->dragging) {
                POINT sp{};
                GetCursorPos(&sp);
                SetWindowPos(hwnd, nullptr,
                             s->dragWinStart.x + (sp.x - s->dragStartScreen.x),
                             s->dragWinStart.y + (sp.y - s->dragStartScreen.y),
                             0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                return 0;
            }
            int nh = -1;
            for (size_t i = 0; i < s->buttons.size(); ++i) {
                if (PtInRect(&s->buttons[i].rect, pt)) { nh = static_cast<int>(i); break; }
            }
            const bool nClose = PtInRect(&s->closeBtnRect, pt) != FALSE;
            if (nh != s->hoverIdx || nClose != s->hoverClose) {
                s->hoverIdx = nh;
                s->hoverClose = nClose;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONDOWN: {
            POINT pt{ static_cast<short>(LOWORD(lp)), static_cast<short>(HIWORD(lp)) };
            if (PtInRect(&s->closeBtnRect, pt)) {
                s->result = s->escapeResult;
                s->done = true;
                return 0;
            }
            for (size_t i = 0; i < s->buttons.size(); ++i) {
                if (PtInRect(&s->buttons[i].rect, pt)) {
                    s->result = s->buttons[i].id;
                    s->done = true;
                    return 0;
                }
            }
            if (pt.y < s->headerH) {
                s->dragging = true;
                GetCursorPos(&s->dragStartScreen);
                RECT wr{};
                GetWindowRect(hwnd, &wr);
                s->dragWinStart = { wr.left, wr.top };
                SetCapture(hwnd);
            }
            return 0;
        }
        case WM_LBUTTONUP:
        case WM_CAPTURECHANGED:
            if (s->dragging) {
                s->dragging = false;
                if (GetCapture() == hwnd) ReleaseCapture();
            }
            return 0;
        case WM_CLOSE:
            s->result = s->escapeResult;
            s->done = true;
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT cr{};
            GetClientRect(hwnd, &cr);
            const int w = cr.right, h = cr.bottom;
            HDC memDC = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
            HGDIOBJ old = SelectObject(memDC, bmp);
            {
                Gdiplus::Graphics g(memDC);
                g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

                const Gdiplus::Color bg = s->darkMode ? Gdiplus::Color(255, 32, 32, 36) : Gdiplus::Color(255, 252, 252, 254);
                const Gdiplus::Color footerBg = s->darkMode ? Gdiplus::Color(255, 25, 25, 29) : Gdiplus::Color(255, 243, 244, 248);
                const Gdiplus::Color bd = s->darkMode ? Gdiplus::Color(255, 58, 58, 66) : Gdiplus::Color(255, 218, 221, 230);
                const Gdiplus::Color sepC = s->darkMode ? Gdiplus::Color(255, 44, 44, 52) : Gdiplus::Color(255, 228, 231, 238);
                const Gdiplus::Color accentC(255, GetRValue(s->accent), GetGValue(s->accent), GetBValue(s->accent));
                const Gdiplus::Color txtPrimary = s->darkMode ? Gdiplus::Color(255, 243, 243, 245) : Gdiplus::Color(255, 24, 24, 27);
                const Gdiplus::Color txtBody = s->darkMode ? Gdiplus::Color(255, 204, 204, 214) : Gdiplus::Color(255, 63, 63, 70);
                const Gdiplus::Color primaryBtnTxt = s->darkMode ? Gdiplus::Color(255, 16, 18, 22) : Gdiplus::Color(255, 255, 255, 255);

                Gdiplus::SolidBrush bgBr(bg);
                g.FillRectangle(&bgBr, 0, 0, w, h);
                Gdiplus::SolidBrush ftBr(footerBg);
                g.FillRectangle(&ftBr, 0, s->footerTop, w, h - s->footerTop);
                Gdiplus::Pen sepPen(sepC, 1.0f);
                g.DrawLine(&sepPen, 0.0f, static_cast<float>(s->footerTop) + 0.5f, static_cast<float>(w), static_cast<float>(s->footerTop) + 0.5f);

                const wchar_t* fn = PreferredUiFontFamily();
                Gdiplus::Font fTitle(fn, s->Sf(14.5f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
                Gdiplus::Font fBody(fn, s->Sf(13.0f), Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
                Gdiplus::Font fBtn(fn, s->Sf(13.0f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

                Gdiplus::StringFormat sfTitle(Gdiplus::StringFormatFlagsNoWrap);
                sfTitle.SetLineAlignment(Gdiplus::StringAlignmentCenter);
                sfTitle.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);

                Gdiplus::StringFormat sfBody;
                sfBody.SetAlignment(Gdiplus::StringAlignmentNear);
                sfBody.SetLineAlignment(Gdiplus::StringAlignmentNear);

                Gdiplus::StringFormat sfCenter(Gdiplus::StringFormatFlagsNoWrap);
                sfCenter.SetAlignment(Gdiplus::StringAlignmentCenter);
                sfCenter.SetLineAlignment(Gdiplus::StringAlignmentCenter);

                // Title
                Gdiplus::SolidBrush titleBr(txtPrimary);
                g.DrawString(s->title.c_str(), -1, &fTitle,
                             Gdiplus::RectF(s->Sf(20.0f), s->Sf(8.0f), static_cast<float>(w - s->S(64)), s->Sf(32.0f)),
                             &sfTitle, &titleBr);

                // Close '×' button in header
                if (s->hoverClose) {
                    Gdiplus::GraphicsPath cp;
                    detail::AddRoundRectPathMenu(cp, static_cast<float>(s->closeBtnRect.left), static_cast<float>(s->closeBtnRect.top),
                                                 static_cast<float>(s->closeBtnRect.right - s->closeBtnRect.left),
                                                 static_cast<float>(s->closeBtnRect.bottom - s->closeBtnRect.top), s->Sf(5.0f));
                    Gdiplus::SolidBrush cBg(s->darkMode ? Gdiplus::Color(255, 50, 50, 58) : Gdiplus::Color(255, 232, 234, 240));
                    g.FillPath(&cBg, &cp);
                }
                {
                    const float cx = static_cast<float>(s->closeBtnRect.left + s->closeBtnRect.right) * 0.5f;
                    const float cy = static_cast<float>(s->closeBtnRect.top + s->closeBtnRect.bottom) * 0.5f;
                    const float d = s->Sf(4.2f);
                    Gdiplus::Pen xp(s->hoverClose ? txtPrimary : txtBody, s->Sf(1.45f));
                    xp.SetStartCap(Gdiplus::LineCapRound);
                    xp.SetEndCap(Gdiplus::LineCapRound);
                    g.DrawLine(&xp, cx - d, cy - d, cx + d, cy + d);
                    g.DrawLine(&xp, cx + d, cy - d, cx - d, cy + d);
                }

                // Vector icon badge on the left of the message body
                if (s->iconType != 0) {
                    const float ix = s->Sf(20.0f);
                    const float iy = static_cast<float>(s->bodyTop) + s->Sf(2.0f);
                    const float id = s->Sf(28.0f);
                    Gdiplus::Color badgeBg, badgeFg;
                    if (s->iconType == MB_ICONERROR) {
                        badgeBg = s->darkMode ? Gdiplus::Color(48, 248, 113, 113) : Gdiplus::Color(32, 220, 38, 38);
                        badgeFg = s->darkMode ? Gdiplus::Color(255, 248, 130, 130) : Gdiplus::Color(255, 198, 36, 36);
                    } else if (s->iconType == MB_ICONWARNING) {
                        badgeBg = s->darkMode ? Gdiplus::Color(48, 245, 158, 11) : Gdiplus::Color(34, 217, 119, 6);
                        badgeFg = s->darkMode ? Gdiplus::Color(255, 251, 191, 74) : Gdiplus::Color(255, 180, 96, 8);
                    } else {
                        badgeBg = s->darkMode
                            ? Gdiplus::Color(44, GetRValue(s->accent), GetGValue(s->accent), GetBValue(s->accent))
                            : Gdiplus::Color(30, GetRValue(s->accent), GetGValue(s->accent), GetBValue(s->accent));
                        badgeFg = accentC;
                    }
                    Gdiplus::SolidBrush ibBg(badgeBg);
                    g.FillEllipse(&ibBg, ix, iy, id, id);

                    const float cx = ix + id * 0.5f;
                    const float cy = iy + id * 0.5f;
                    Gdiplus::Pen ip(badgeFg, s->Sf(1.9f));
                    ip.SetStartCap(Gdiplus::LineCapRound);
                    ip.SetEndCap(Gdiplus::LineCapRound);
                    Gdiplus::SolidBrush iDot(badgeFg);
                    if (s->iconType == MB_ICONERROR) {
                        const float r = s->Sf(4.8f);
                        g.DrawLine(&ip, cx - r, cy - r, cx + r, cy + r);
                        g.DrawLine(&ip, cx + r, cy - r, cx - r, cy + r);
                    } else if (s->iconType == MB_ICONWARNING) {
                        g.DrawLine(&ip, cx, cy - s->Sf(5.6f), cx, cy + s->Sf(1.4f));
                        g.FillEllipse(&iDot, cx - s->Sf(1.3f), cy + s->Sf(4.0f), s->Sf(2.6f), s->Sf(2.6f));
                    } else if (s->iconType == MB_ICONQUESTION) {
                        Gdiplus::Font fQ(fn, s->Sf(15.0f), Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
                        g.DrawString(L"?", -1, &fQ, Gdiplus::RectF(ix, iy, id, id), &sfCenter, &iDot);
                    } else {
                        g.FillEllipse(&iDot, cx - s->Sf(1.3f), cy - s->Sf(6.0f), s->Sf(2.6f), s->Sf(2.6f));
                        g.DrawLine(&ip, cx, cy - s->Sf(1.4f), cx, cy + s->Sf(5.6f));
                    }
                }

                // Wrapped message body
                Gdiplus::SolidBrush bodyBr(txtBody);
                g.DrawString(s->body.c_str(), -1, &fBody,
                             Gdiplus::RectF(static_cast<float>(s->bodyLeft), static_cast<float>(s->bodyTop),
                                            static_cast<float>(s->bodyW), static_cast<float>(s->bodyH)),
                             &sfBody, &bodyBr);

                // Footer buttons
                for (size_t i = 0; i < s->buttons.size(); ++i) {
                    const auto& b = s->buttons[i];
                    const bool isPrimary = b.primary;
                    const bool isHover = (static_cast<int>(i) == s->hoverIdx);
                    const bool isFocus = (static_cast<int>(i) == s->focusIdx);
                    Gdiplus::GraphicsPath bp;
                    const float bx = static_cast<float>(b.rect.left);
                    const float by = static_cast<float>(b.rect.top);
                    const float bw = static_cast<float>(b.rect.right - b.rect.left);
                    const float bh = static_cast<float>(b.rect.bottom - b.rect.top);
                    detail::AddRoundRectPathMenu(bp, bx, by, bw, bh, s->Sf(6.0f));
                    if (isPrimary) {
                        Gdiplus::Color fill = accentC;
                        if (isHover) {
                            fill = Gdiplus::Color(255,
                                static_cast<BYTE>(std::min(255, static_cast<int>(accentC.GetR()) + (s->darkMode ? 14 : -14))),
                                static_cast<BYTE>(std::min(255, static_cast<int>(accentC.GetG()) + (s->darkMode ? 14 : -14))),
                                static_cast<BYTE>(std::min(255, static_cast<int>(accentC.GetB()) + (s->darkMode ? 14 : -14))));
                        }
                        Gdiplus::SolidBrush ob(fill);
                        g.FillPath(&ob, &bp);
                        if (isFocus && s->buttons.size() > 1) {
                            Gdiplus::Pen fp(s->darkMode ? Gdiplus::Color(200, 255, 255, 255) : Gdiplus::Color(180, 15, 23, 42), s->Sf(1.4f));
                            g.DrawPath(&fp, &bp);
                        }
                        Gdiplus::SolidBrush tb(primaryBtnTxt);
                        g.DrawString(b.label.c_str(), -1, &fBtn, Gdiplus::RectF(bx, by, bw, bh), &sfCenter, &tb);
                    } else {
                        Gdiplus::SolidBrush nb(isHover
                            ? (s->darkMode ? Gdiplus::Color(255, 52, 52, 60) : Gdiplus::Color(255, 230, 233, 240))
                            : (s->darkMode ? Gdiplus::Color(255, 42, 42, 48) : Gdiplus::Color(255, 255, 255, 255)));
                        g.FillPath(&nb, &bp);
                        Gdiplus::Pen np(isFocus ? accentC : bd, isFocus ? s->Sf(1.4f) : 1.0f);
                        g.DrawPath(&np, &bp);
                        g.DrawString(b.label.c_str(), -1, &fBtn, Gdiplus::RectF(bx, by, bw, bh), &sfCenter, &titleBr);
                    }
                }

                Gdiplus::Pen bPen(bd, 1.0f);
                g.DrawRectangle(&bPen, 0.5f, 0.5f, static_cast<float>(w) - 1.0f, static_cast<float>(h) - 1.0f);
            }
            BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
            SelectObject(memDC, old);
            DeleteObject(bmp);
            DeleteDC(memDC);
            EndPaint(hwnd, &ps);
            return 0;
        }
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
        }
    };

    HINSTANCE hInst = GetModuleHandleW(nullptr);
    static bool msgBoxReg = false;
    if (!msgBoxReg) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = dlgProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.style = CS_DROPSHADOW;
        wc.lpszClassName = L"FluidCursorFluentMsgBoxClass";
        if (RegisterClassExW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) msgBoxReg = true;
    }

    RECT anchorR{};
    if (owner && IsWindow(owner) && IsWindowVisible(owner)) {
        GetWindowRect(owner, &anchorR);
    } else {
        POINT cur{};
        GetCursorPos(&cur);
        HMONITOR mon = MonitorFromPoint(cur, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{ sizeof(mi) };
        if (GetMonitorInfoW(mon, &mi)) anchorR = mi.rcWork;
        else anchorR = { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) };
    }
    const int x = (anchorR.left + anchorR.right - dlgW) / 2;
    const int y = (anchorR.top + anchorR.bottom - dlgH) / 2;

    // Only attach Win32 owner / modal disable when owner belongs to the calling UI thread
    // (prevents cross-thread Win32 input-queue deadlocks when called from background workers).
    const bool sameThreadOwner =
        owner && IsWindow(owner) && (GetWindowThreadProcessId(owner, nullptr) == GetCurrentThreadId());
    HWND validOwner = sameThreadOwner ? owner : nullptr;
    st.hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        L"FluidCursorFluentMsgBoxClass",
        titleText.c_str(),
        WS_POPUP,
        x, y, dlgW, dlgH,
        validOwner, nullptr, hInst, &st);

    if (st.hwnd) {
        const DWORD cp = DWMWCP_ROUND;
        DwmSetWindowAttribute(st.hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &cp, sizeof(cp));
        const COLORREF bCol = st.darkMode ? RGB(58, 58, 66) : RGB(218, 221, 230);
        DwmSetWindowAttribute(st.hwnd, 34 /* DWMWA_BORDER_COLOR */, &bCol, sizeof(bCol));

        if (validOwner) EnableWindow(validOwner, FALSE);
        ShowWindow(st.hwnd, SW_SHOW);
        SetForegroundWindow(st.hwnd);
        SetFocus(st.hwnd);

        MSG msg{};
        while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (msg.message == WM_QUIT) {
                PostQuitMessage(static_cast<int>(msg.wParam));
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        if (validOwner && IsWindow(validOwner)) {
            EnableWindow(validOwner, TRUE);
            SetForegroundWindow(validOwner);
        }
        DestroyWindow(st.hwnd);
    }

    if (startedGdip) Gdiplus::GdiplusShutdown(gdipToken);
    return st.result;
}

} // namespace fc
