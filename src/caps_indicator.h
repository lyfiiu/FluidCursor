#pragma once

#include "config.h"
#include "localization.h"

#include <Windows.h>
#include <objidl.h>
#include <dwmapi.h>
#include <algorithm>
#include <cmath>
#include <string>

namespace Gdiplus {
using std::min;
using std::max;
}
#include <gdiplus.h>

#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif

namespace fc {

// Lightweight optional CapsLock ON indicator pill (Issue #80 / #90).
// - Zero HWNDs / zero timers when disabled.
// - Uses an invisible HWND_MESSAGE timer window while enabled & CapsLock is OFF, and only
//   creates the visible WS_POPUP pill while CapsLock is actually ON (destroying it immediately
//   when CapsLock turns OFF). That guarantees zero DWM hidden-window ghost frames when changing
//   indicator position or settings while CapsLock is OFF (#90).
// - Clicking the pill turns CapsLock OFF immediately.
class CapsLockIndicator {
public:
    CapsLockIndicator() = default;
    ~CapsLockIndicator() { Shutdown(); }

    CapsLockIndicator(const CapsLockIndicator&) = delete;
    CapsLockIndicator& operator=(const CapsLockIndicator&) = delete;

    void Configure(HINSTANCE hInst, bool enabled, CapsLockPos pos, bool excludeFromCapture) {
        hInst_ = hInst;
        const bool exclChanged = (excludeFromCapture_ != excludeFromCapture);
        const bool changed = (enabled_ != enabled) || (pos_ != pos) || exclChanged;
        enabled_ = enabled;
        pos_ = pos;
        excludeFromCapture_ = excludeFromCapture;

        // Cursor mode renders an uppercase 'A' directly inside the 144Hz+ SDF cursor pipeline
        // with zero extra HWND, zero DWM SetWindowPos overhead, and zero frame drops.
        if (!enabled_ || pos_ == CapsLockPos::Cursor) {
            DestroyPillWindow();
            DestroyTimerWindow();
            return;
        }
        EnsureTimerWindow();
        if (changed) {
            if (pillHwnd_ && IsWindow(pillHwnd_) && exclChanged) {
                ApplyCaptureExclusion();
            }
            lastMon_ = nullptr;
            lastRect_ = {};
            SyncNow(true);
        }
    }

    void RefreshLanguage() {
        if (!enabled_ || pos_ == CapsLockPos::Cursor || !timerHwnd_) return;
        lastMon_ = nullptr;
        cachedMeasureDpi_ = 0;
        SyncNow(true);
    }

    void PollTick() {
        if (!enabled_ || pos_ == CapsLockPos::Cursor) return;
        SyncNow(false);
    }

    void Shutdown() {
        enabled_ = false;
        DestroyPillWindow();
        DestroyTimerWindow();
    }

private:
    static constexpr wchar_t kTimerClassName[] = L"FluidCursorCapsTimerClass";
    static constexpr wchar_t kPillClassName[]  = L"FluidCursorCapsPillClass";
    static constexpr UINT_PTR kTimerId = 41;
    static constexpr UINT kPollMs = 150;

    static LRESULT CALLBACK StaticTimerWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        CapsLockIndicator* self = nullptr;
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            self = static_cast<CapsLockIndicator*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        } else {
            self = reinterpret_cast<CapsLockIndicator*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }
        if (self && msg == WM_TIMER && wParam == kTimerId) {
            self->SyncNow(false);
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    static LRESULT CALLBACK StaticPillWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        CapsLockIndicator* self = nullptr;
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            self = static_cast<CapsLockIndicator*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        } else {
            self = reinterpret_cast<CapsLockIndicator*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        }
        if (self) return self->PillWndProc(hwnd, msg, wParam, lParam);
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    static bool IsCapsLockOn() {
        return (GetKeyState(VK_CAPITAL) & 1) != 0;
    }

    static void TurnCapsLockOff() {
        if (!IsCapsLockOn()) return;
        INPUT inputs[2]{};
        inputs[0].type = INPUT_KEYBOARD;
        inputs[0].ki.wVk = VK_CAPITAL;
        inputs[1].type = INPUT_KEYBOARD;
        inputs[1].ki.wVk = VK_CAPITAL;
        inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
        SendInput(2, inputs, sizeof(INPUT));
    }

    static UINT QueryDpiForMonitor(HMONITOR hMon) {
        using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
        static GetDpiForMonitorFn fn = []() -> GetDpiForMonitorFn {
            HMODULE hShcore = GetModuleHandleW(L"shcore.dll");
            if (!hShcore) hShcore = LoadLibraryW(L"shcore.dll");
            return hShcore ? reinterpret_cast<GetDpiForMonitorFn>(GetProcAddress(hShcore, "GetDpiForMonitor")) : nullptr;
        }();
        UINT dx = 96, dy = 96;
        if (fn && SUCCEEDED(fn(hMon, 0 /*MDT_EFFECTIVE_DPI*/, &dx, &dy)) && dx >= 96) {
            return dx;
        }
        return 96;
    }

    void EnsureTimerWindow() {
        if (timerHwnd_ && IsWindow(timerHwnd_)) return;
        if (!timerClassRegistered_) {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.lpfnWndProc = StaticTimerWndProc;
            wc.hInstance = hInst_;
            wc.lpszClassName = kTimerClassName;
            if (RegisterClassExW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
                timerClassRegistered_ = true;
            }
        }
        timerHwnd_ = CreateWindowExW(
            0, kTimerClassName, L"", 0,
            0, 0, 0, 0,
            HWND_MESSAGE, nullptr, hInst_, this);
        if (timerHwnd_) {
            SetTimer(timerHwnd_, kTimerId, kPollMs, nullptr);
        }
    }

    void DestroyTimerWindow() {
        if (timerHwnd_ && IsWindow(timerHwnd_)) {
            KillTimer(timerHwnd_, kTimerId);
            DestroyWindow(timerHwnd_);
        }
        timerHwnd_ = nullptr;
    }

    void EnsurePillWindow(int x, int y, int w, int h) {
        if (pillHwnd_ && IsWindow(pillHwnd_)) return;
        if (!pillClassRegistered_) {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.style = CS_HREDRAW | CS_VREDRAW;
            wc.lpfnWndProc = StaticPillWndProc;
            wc.hInstance = hInst_;
            wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
            wc.lpszClassName = kPillClassName;
            if (RegisterClassExW(&wc) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS) {
                pillClassRegistered_ = true;
            }
        }
        pillHwnd_ = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            kPillClassName,
            L"CapsLock",
            WS_POPUP,
            x, y, w, h,
            nullptr, nullptr, hInst_, this);
        if (pillHwnd_) {
            DWORD cornerPref = 2; // DWMWCP_ROUND on Windows 11
            DwmSetWindowAttribute(pillHwnd_, 33, &cornerPref, sizeof(cornerPref));
            ShowWindow(pillHwnd_, SW_SHOWNOACTIVATE);
            ApplyCaptureExclusion();
        }
    }

    void ApplyCaptureExclusion() {
        if (!pillHwnd_ || !IsWindow(pillHwnd_)) return;
        SetWindowDisplayAffinity(pillHwnd_, excludeFromCapture_ ? WDA_EXCLUDEFROMCAPTURE : WDA_NONE);
    }

    void DestroyPillWindow() {
        if (pillHwnd_ && IsWindow(pillHwnd_)) {
            DestroyWindow(pillHwnd_);
        }
        pillHwnd_ = nullptr;
        lastMon_ = nullptr;
    }

    void SyncNow(bool forceLayout) {
        if (!enabled_ || pos_ == CapsLockPos::Cursor) {
            DestroyPillWindow();
            return;
        }
        const bool capsOn = IsCapsLockOn();
        if (!capsOn) {
            DestroyPillWindow();
            return;
        }

        POINT pt{};
        if (!GetCursorPos(&pt)) return;
        HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
        const bool alreadyOpen = (pillHwnd_ != nullptr && IsWindow(pillHwnd_));
        if (!forceLayout && alreadyOpen && hMon == lastMon_) {
            return;
        }

        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (!GetMonitorInfoW(hMon, &mi)) return;

        dpi_ = QueryDpiForMonitor(hMon);
        const float scale = static_cast<float>(dpi_) / 96.0f;
        const std::wstring text = fc::i18n::Tr(L"CAPS LOCK");

        if (cachedMeasureDpi_ != dpi_ || cachedMeasureText_ != text) {
            int w = static_cast<int>(std::lround(138.0f * scale));
            int h = static_cast<int>(std::lround(32.0f * scale));
            HDC hdc = GetDC(nullptr);
            if (hdc) {
                Gdiplus::Graphics g(hdc);
                Gdiplus::FontFamily ff(L"Microsoft YaHei UI");
                Gdiplus::Font font(&ff, 12.5f * scale, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
                Gdiplus::RectF box{};
                g.MeasureString(text.c_str(), -1, &font, Gdiplus::PointF(0, 0), &box);
                w = std::max(static_cast<int>(std::lround(112.0f * scale)),
                             static_cast<int>(std::ceil(box.Width + 46.0f * scale)));
                ReleaseDC(nullptr, hdc);
            }
            cachedPillW_ = w;
            cachedPillH_ = h;
            cachedMeasureDpi_ = dpi_;
            cachedMeasureText_ = text;
        }
        const int w = cachedPillW_;
        const int h = cachedPillH_;

        const RECT& wa = mi.rcWork;
        const int margin = static_cast<int>(std::lround(18.0f * scale));
        int x = wa.left + ((wa.right - wa.left) - w) / 2;
        int y = wa.bottom - h - margin;

        if (pos_ == CapsLockPos::Corner) {
            x = wa.right - w - margin;
            y = wa.bottom - h - margin;
        }

        lastMon_ = hMon;
        const RECT nextRect{ x, y, x + w, y + h };
        const bool rectChanged = (nextRect.left != lastRect_.left || nextRect.top != lastRect_.top ||
                                  nextRect.right != lastRect_.right || nextRect.bottom != lastRect_.bottom);
        lastRect_ = nextRect;

        if (!alreadyOpen) {
            EnsurePillWindow(x, y, w, h);
        } else if (rectChanged || forceLayout) {
            SetWindowPos(pillHwnd_, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE);
            InvalidateRect(pillHwnd_, nullptr, FALSE);
        }
    }

    void Paint(HDC hdc) {
        if (!pillHwnd_) return;
        RECT rc{};
        GetClientRect(pillHwnd_, &rc);
        const int W = rc.right - rc.left;
        const int H = rc.bottom - rc.top;
        if (W <= 0 || H <= 0) return;

        HDC memDC = CreateCompatibleDC(hdc);
        HBITMAP memBmp = CreateCompatibleBitmap(hdc, W, H);
        HGDIOBJ oldBmp = SelectObject(memDC, memBmp);
        {
            Gdiplus::Graphics g(memDC);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);

            const float scale = static_cast<float>(dpi_) / 96.0f;
            Gdiplus::SolidBrush bg(Gdiplus::Color(255, 22, 101, 52)); // Crisp deep emerald green
            g.FillRectangle(&bg, 0, 0, W, H);
            Gdiplus::Pen border(Gdiplus::Color(255, 74, 222, 128), std::max(1.0f, 1.2f * scale));
            g.DrawRectangle(&border, 0.5f, 0.5f, static_cast<float>(W) - 1.0f, static_cast<float>(H) - 1.0f);

            // Keycap badge "A"
            const float bs = 19.0f * scale;
            const float bx = 8.0f * scale;
            const float by = (static_cast<float>(H) - bs) * 0.5f;
            Gdiplus::SolidBrush badgeBg(Gdiplus::Color(255, 240, 253, 244));
            g.FillRectangle(&badgeBg, bx, by, bs, bs);

            Gdiplus::FontFamily ff(L"Microsoft YaHei UI");
            Gdiplus::Font fKey(&ff, 11.5f * scale, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::Font fTxt(&ff, 12.2f * scale, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);
            Gdiplus::SolidBrush darkBr(Gdiplus::Color(255, 20, 83, 45));
            Gdiplus::SolidBrush whiteBr(Gdiplus::Color(255, 248, 250, 252));

            Gdiplus::StringFormat sfC;
            sfC.SetAlignment(Gdiplus::StringAlignmentCenter);
            sfC.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            sfC.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
            g.DrawString(L"A", -1, &fKey, Gdiplus::RectF(bx, by, bs, bs), &sfC, &darkBr);

            Gdiplus::StringFormat sfL;
            sfL.SetAlignment(Gdiplus::StringAlignmentNear);
            sfL.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            sfL.SetFormatFlags(Gdiplus::StringFormatFlagsNoWrap);
            const std::wstring text = fc::i18n::Tr(L"CAPS LOCK");
            const float tx = bx + bs + 8.0f * scale;
            g.DrawString(text.c_str(), -1, &fTxt,
                         Gdiplus::RectF(tx, 0.0f, static_cast<float>(W) - tx - 6.0f * scale, static_cast<float>(H)),
                         &sfL, &whiteBr);
        }
        BitBlt(hdc, 0, 0, W, H, memDC, 0, 0, SRCCOPY);
        SelectObject(memDC, oldBmp);
        DeleteObject(memBmp);
        DeleteDC(memDC);
    }

    LRESULT PillWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
        switch (msg) {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            Paint(hdc);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN:
            TurnCapsLockOff();
            DestroyPillWindow();
            return 0;
        default:
            break;
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    HINSTANCE hInst_ = nullptr;
    HWND timerHwnd_ = nullptr;
    HWND pillHwnd_ = nullptr;
    bool timerClassRegistered_ = false;
    bool pillClassRegistered_ = false;
    bool enabled_ = false;
    bool excludeFromCapture_ = false;
    CapsLockPos pos_ = CapsLockPos::BottomCenter;
    UINT dpi_ = 96;
    UINT cachedMeasureDpi_ = 0;
    std::wstring cachedMeasureText_;
    int cachedPillW_ = 138;
    int cachedPillH_ = 32;
    HMONITOR lastMon_ = nullptr;
    RECT lastRect_{};
};

} // namespace fc
