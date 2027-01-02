// Regression test for the v2.9.0 Win10 regression: with "Hide pointer in screenshots"
// (excludeFromCapture=true) the DirectComposition capture-exclusion overlay
// (WS_EX_NOREDIRECTIONBITMAP | WS_EX_TRANSPARENT | WS_EX_TOPMOST, no WS_EX_LAYERED) swallowed every
// real mouse click on Windows 10, leaving the desktop unclickable.
//
// This test drives the REAL fc::D3DRenderer:
//   1. InitializeOverlayWindow() + SetCaptureExclusion(true) engages the DComp presenter on Win10
//      (or is forced through SetForceDCompCaptureExclusionForTest on systems where the ULW_ALPHA
//      fast path would win).
//   2. A separate process (this exe re-launched as --click-target) owns a topmost window that
//      counts real WM_LBUTTONDOWN messages. Because WM_NCHITTEST->HTTRANSPARENT only works within
//      one thread, the target MUST be another process to mirror FluidCursor over other apps.
//   3. RenderFrame() draws the cursor right above the target's centre, then real SendInput clicks
//      are sent at that point: the target must receive them (before the fix it received 0).
//   4. Capture exclusion: GetWindowDisplayAffinity(overlay) must be WDA_EXCLUDEFROMCAPTURE (0x11)
//      and IsCaptureExclusionActive() true.
//   5. Visual: WDA_EXCLUDEFROMCAPTURE also hides the window from GetPixel/BitBlt, so visibility is
//      checked by clearing WDA (no repaint!) and comparing a BitBlt(SRCCOPY|CAPTUREBLT) snapshot
//      of the tile area with the pre-render baseline: differing pixels prove the DComp visual is
//      being composited. Suspend must restore the baseline; resume must repaint and keep WDA.
//
// Graceful skip in non-interactive environments (CI service session, locked workstation, no real
// input injection): if there is no accessible input desktop, no cursor, the screen is too small,
// or the control click sent BEFORE any overlay exists does not reach the target, the test prints
// "SKIP: ..." and exits 0. Everything it creates (topmost target window, overlay, cursor position)
// is restored on every exit path; the target process also self-terminates after 60 seconds.
#include "../src/config.h"
#include "../src/d3d_renderer.h"
#include "../src/motion_engine.h"

#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <string>
#include <vector>

#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif

namespace {

int gFailures = 0;

void Check(bool cond, const char* msg) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        ++gFailures;
    }
}

// ---------------------------------------------------------------------------------------------
// Click target child mode (separate process)
// ---------------------------------------------------------------------------------------------
int gClicks = 0;
std::wstring gCountPath;
std::wstring gReadyPath;
ULONGLONG gTargetStartTick = 0;

LRESULT CALLBACK TargetProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_LBUTTONDOWN) {
        ++gClicks;
        FILE* f = nullptr;
        if (_wfopen_s(&f, gCountPath.c_str(), L"w") == 0 && f) {
            std::fprintf(f, "%d\n", gClicks);
            std::fclose(f);
        }
        return 0;
    }
    if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    if (m == WM_TIMER) {
        // Safety net: never leave a topmost test window behind if the parent dies.
        if (GetTickCount64() - gTargetStartTick > 60000) PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

int RunTarget(int argc, wchar_t** argv) {
    if (argc < 8) return 2;
    gCountPath = argv[2];
    gReadyPath = argv[3];
    const int x = _wtoi(argv[4]);
    const int y = _wtoi(argv[5]);
    const int w = _wtoi(argv[6]);
    const int h = _wtoi(argv[7]);
    HINSTANCE hi = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{ sizeof(wc) };
    wc.lpfnWndProc = TargetProc;
    wc.hInstance = hi;
    wc.lpszClassName = L"FcDcompClickTargetProc";
    wc.hbrBackground = reinterpret_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    RegisterClassExW(&wc);
    HWND win = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW,
        L"FcDcompClickTargetProc", L"FcDcompClickTarget",
        WS_POPUP | WS_VISIBLE, x, y, w, h, nullptr, nullptr, hi, nullptr);
    if (!win) return 3;
    gTargetStartTick = GetTickCount64();
    SetTimer(win, 1, 500, nullptr);
    FILE* f = nullptr;
    if (_wfopen_s(&f, gReadyPath.c_str(), L"w") == 0 && f) {
        std::fprintf(f, "%lu\n", static_cast<unsigned long>(GetCurrentProcessId()));
        std::fclose(f);
    }
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}

// ---------------------------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------------------------
bool FileExists(const std::wstring& path) {
    return GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

int ReadCount(const std::wstring& path) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"r") != 0 || !f) return 0;
    int n = 0;
    std::fscanf(f, "%d", &n);
    std::fclose(f);
    return n;
}

std::vector<uint32_t> CaptureRect(const RECT& r) {
    const int w = r.right - r.left;
    const int h = r.bottom - r.top;
    std::vector<uint32_t> out(static_cast<size_t>(std::max(w, 1)) * static_cast<size_t>(std::max(h, 1)), 0);
    if (w <= 0 || h <= 0) return out;
    HDC sdc = GetDC(nullptr);
    HDC mdc = CreateCompatibleDC(sdc);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h; // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(mdc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bmp && bits) {
        HGDIOBJ old = SelectObject(mdc, bmp);
        BitBlt(mdc, 0, 0, w, h, sdc, r.left, r.top, SRCCOPY | CAPTUREBLT);
        GdiFlush();
        std::memcpy(out.data(), bits, out.size() * 4u);
        SelectObject(mdc, old);
    }
    if (bmp) DeleteObject(bmp);
    DeleteDC(mdc);
    ReleaseDC(nullptr, sdc);
    return out;
}

int DiffPixels(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b, int threshold = 16) {
    if (a.size() != b.size()) return -1;
    int n = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        const uint32_t x = a[i];
        const uint32_t y = b[i];
        for (int shift = 0; shift < 24; shift += 8) {
            const int dx = static_cast<int>((x >> shift) & 0xFF) - static_cast<int>((y >> shift) & 0xFF);
            if (dx > threshold || dx < -threshold) {
                ++n;
                break;
            }
        }
    }
    return n;
}

int SendLeftClick(int x, int y) {
    SetCursorPos(x, y);
    Sleep(150);
    INPUT in[2]{};
    in[0].type = INPUT_MOUSE;
    in[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    in[1].type = INPUT_MOUSE;
    in[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
    const UINT sent = SendInput(2, in, sizeof(INPUT));
    Sleep(500);
    return static_cast<int>(sent);
}

fc::MotionSnapshot MakeSnap(float cx, float cy) {
    fc::MotionSnapshot s{};
    s.headX = cx;
    s.headY = cy;
    s.dpiScale = 1.0f;
    s.morph = 0.0f;
    s.clickScale = 1.0f;
    s.clickPulse = 0.0f;
    s.shapeBlend = 1.0f;
    s.masterOpacity = 1.0f;
    s.currShape = 0; // CursorShape::Arrow
    s.prevShape = 0;
    s.prevCursorStyle = -1;
    s.arrowAngle = -2.0245819f;
    s.minX = cx - 64.0f;
    s.maxX = cx + 64.0f;
    s.minY = cy - 64.0f;
    s.maxY = cy + 64.0f;
    s.trailMinX = s.minX;
    s.trailMaxX = s.maxX;
    s.trailMinY = s.minY;
    s.trailMaxY = s.maxY;
    return s;
}

struct CursorRestore {
    POINT saved{};
    bool armed = false;
    ~CursorRestore() {
        if (armed) SetCursorPos(saved.x, saved.y);
    }
};

struct ChildGuard {
    HANDLE process = nullptr;
    DWORD pid = 0;
    std::wstring dir;
    ~ChildGuard() {
        if (process) {
            TerminateProcess(process, 0);
            WaitForSingleObject(process, 2000);
            CloseHandle(process);
        }
        if (!dir.empty()) {
            DeleteFileW((dir + L"\\count.txt").c_str());
            DeleteFileW((dir + L"\\ready.txt").c_str());
            RemoveDirectoryW(dir.c_str());
        }
    }
};

void ClickMustReachTarget(int cx, int cy, const std::wstring& countPath, const char* label) {
    const int before = ReadCount(countPath);
    const int sent = SendLeftClick(cx, cy);
    const int after = ReadCount(countPath);
    std::printf("  click [%s]: SendInput=%d target received %d new WM_LBUTTONDOWN (before=%d after=%d)\n",
                label, sent, after - before, before, after);
    Check(sent == 2, "SendInput must inject the real left click");
    Check(after == before + 1, "real cross-process left click must reach the window under the overlay (not swallowed)");
}

// Drives one full renderer lifecycle against the live click target.
void RunScenario(
    bool defaultStartupPath,
    int cx,
    int cy,
    int parkX,
    int parkY,
    const std::wstring& countPath) {

    const char* label = defaultStartupPath
        ? "default startup: InitializeOverlayWindow(excludeFromCapture=true)"
        : "forced DComp presenter: SetForceDCompCaptureExclusionForTest(true) + SetCaptureExclusion(true)";
    std::printf("[scenario] %s\n", label);

    // Park the mouse (and therefore any live FluidCursor overlay) far away from the sampled
    // target area before capturing the clean baseline; it is restored on exit.
    SetCursorPos(parkX, parkY);
    Sleep(500);

    HINSTANCE hi = GetModuleHandleW(nullptr);
    fc::D3DRenderer renderer;

    bool initialized = false;
    if (defaultStartupPath) {
        initialized = renderer.InitializeOverlayWindow(hi, true);
    } else {
        initialized = renderer.InitializeOverlayWindow(hi, false);
        if (initialized) {
            renderer.SetForceDCompCaptureExclusionForTest(true);
            renderer.SetCaptureExclusion(true);
        }
    }
    Check(initialized, "InitializeOverlayWindow must succeed");
    if (!initialized) return;

    const bool dcomp = renderer.IsDCompPresenterActive();
    std::printf("  DComp presenter active=%d captureExclusionActive=%d\n",
                dcomp ? 1 : 0, renderer.IsCaptureExclusionActive() ? 1 : 0);

    const auto& overlays = renderer.GetOverlayWindows();
    Check(!overlays.empty(), "an overlay window must exist");
    if (overlays.empty()) return;
    HWND ov = overlays[0];
    Check(IsWindow(ov), "overlay HWND must be a live window");

    const LONG_PTR ex = GetWindowLongPtrW(ov, GWL_EXSTYLE);
    std::printf("  overlay exStyle=0x%llX\n", static_cast<unsigned long long>(ex));
    Check((ex & WS_EX_TRANSPARENT) != 0, "overlay must carry WS_EX_TRANSPARENT");
    Check((ex & WS_EX_TOPMOST) != 0, "overlay must carry WS_EX_TOPMOST");
    if (dcomp) {
        Check((ex & WS_EX_NOREDIRECTIONBITMAP) != 0, "DComp overlay must keep WS_EX_NOREDIRECTIONBITMAP");
        // THE FIX: after binding WDA on the non-layered window, WS_EX_LAYERED is added so that
        // WS_EX_TRANSPARENT makes it click-through across processes on Windows 10.
        Check((ex & WS_EX_LAYERED) != 0,
              "DComp overlay must carry WS_EX_LAYERED (bound WDA first, then layered) for Win10 click-through");
        DWORD aff = 0;
        GetWindowDisplayAffinity(ov, &aff);
        std::printf("  overlay WDA=0x%lX\n", static_cast<unsigned long>(aff));
        Check(aff == WDA_EXCLUDEFROMCAPTURE, "DComp overlay must keep WDA_EXCLUDEFROMCAPTURE (0x11) after adding WS_EX_LAYERED");
        Check(renderer.IsCaptureExclusionActive(), "IsCaptureExclusionActive() must report the verified WDA binding");
    }

    fc::AppConfig cfg{};
    cfg.preset = fc::ThemePreset::Mist;
    cfg.invertMode = fc::InvertMode::Off;
    cfg.realInvertCursor = false;
    cfg.cursorStyle = fc::CursorStyle::Skydive;
    cfg.arrowSize = 24.0f;
    cfg.gpuAcceleration = false;
    cfg.cpuRendering = true;
    const fc::MotionSnapshot snap = MakeSnap(static_cast<float>(cx), static_cast<float>(cy));
    const RECT sample{ cx - 90, cy - 90, cx + 90, cy + 90 };

    // The overlay is still a transparent 1x1 window: capture the clean baseline of the target
    // window area (the mouse pointer sits far away in a corner during this check).
    const std::vector<uint32_t> baseline = CaptureRect(sample);
    Check(renderer.RenderFrame(snap, cfg, true, true, true), "RenderFrame must succeed");
    Sleep(400);
    RECT tileRect{};
    GetWindowRect(ov, &tileRect);
    std::printf("  overlay rect after RenderFrame: %ld,%ld,%ld,%ld\n",
                tileRect.left, tileRect.top, tileRect.right, tileRect.bottom);
    Check((tileRect.right - tileRect.left) > 4 && (tileRect.bottom - tileRect.top) > 4,
          "RenderFrame must expand the overlay over the rendered cursor tile");

    if (dcomp) {
        // Visibility check: WDA hides the window from GDI capture, so clear WDA without repainting
        // and sample the screen. Pixels that differ from the baseline prove the DComp visual was
        // composited all along.
        Check(SetWindowDisplayAffinity(ov, WDA_NONE) != FALSE, "clearing WDA on the layered DComp overlay must succeed");
        Sleep(150);
        const int diffShown = DiffPixels(baseline, CaptureRect(sample));
        std::printf("  visual: %d pixels differ from baseline after clearing WDA (no repaint)\n", diffShown);
        Check(diffShown >= 30, "DComp visual must be composited on screen while WDA_EXCLUDEFROMCAPTURE is active");
        Check(SetWindowDisplayAffinity(ov, WDA_EXCLUDEFROMCAPTURE) != FALSE,
              "re-applying WDA_EXCLUDEFROMCAPTURE on the layered DComp overlay must succeed");
        DWORD aff = 0;
        GetWindowDisplayAffinity(ov, &aff);
        Check(aff == WDA_EXCLUDEFROMCAPTURE, "WDA must be 0x11 again after re-applying");

        // Suspend must hide the overlay and restore the baseline; resume must keep WDA and repaint.
        renderer.SetOverlaySuspended(true);
        Sleep(300);
        const int diffHidden = DiffPixels(baseline, CaptureRect(sample));
        std::printf("  suspend: %d pixels differ from baseline while hidden\n", diffHidden);
        Check(diffHidden <= 4, "SetOverlaySuspended(true) must hide the DComp overlay from the screen");
        renderer.SetOverlaySuspended(false);
        DWORD affResume = 0;
        GetWindowDisplayAffinity(ov, &affResume);
        std::printf("  resume: WDA=0x%lX\n", static_cast<unsigned long>(affResume));
        Check(affResume == WDA_EXCLUDEFROMCAPTURE, "WDA must stay 0x11 across hide/show of the layered DComp overlay");
        Check(renderer.RenderFrame(snap, cfg, true, true, true), "RenderFrame after resume must succeed");
        Sleep(400);
        Check(SetWindowDisplayAffinity(ov, WDA_NONE) != FALSE, "clearing WDA after resume must succeed");
        Sleep(150);
        const int diffShown2 = DiffPixels(baseline, CaptureRect(sample));
        std::printf("  visual after resume: %d pixels differ from baseline\n", diffShown2);
        Check(diffShown2 >= 30, "DComp visual must render again after hide/show");
        Check(SetWindowDisplayAffinity(ov, WDA_EXCLUDEFROMCAPTURE) != FALSE, "re-applying WDA after resume must succeed");
        GetWindowDisplayAffinity(ov, &aff);
        Check(aff == WDA_EXCLUDEFROMCAPTURE, "WDA must be 0x11 after resume + re-apply");
    }

    // Real cross-process clicks while the cursor tile is rendered above the target's centre.
    ClickMustReachTarget(cx, cy, countPath, "cursor tile rendered above target");

    // Re-asserting the exclusion setting must not break click-through or WDA.
    renderer.SetCaptureExclusion(true);
    if (dcomp) {
        DWORD aff = 0;
        GetWindowDisplayAffinity(ov, &aff);
        Check(aff == WDA_EXCLUDEFROMCAPTURE, "WDA must stay 0x11 after SetCaptureExclusion(true) is re-asserted");
    }
    ClickMustReachTarget(cx, cy, countPath, "after SetCaptureExclusion(true) re-assert");

    if (dcomp) {
        // Turning the setting off must release the DComp presenter and fall back to the classic
        // ULW_ALPHA layered overlay, which must also stay click-through.
        renderer.SetCaptureExclusion(false);
        Check(!renderer.IsDCompPresenterActive(), "SetCaptureExclusion(false) must release the DComp presenter");
        Check(renderer.RenderFrame(snap, cfg, true, true, true), "RenderFrame on the ULW_ALPHA fallback must succeed");
        Sleep(400);
        const auto& fallback = renderer.GetOverlayWindows();
        Check(!fallback.empty(), "fallback overlay window must exist");
        if (!fallback.empty()) {
            const LONG_PTR fex = GetWindowLongPtrW(fallback[0], GWL_EXSTYLE);
            Check((fex & WS_EX_LAYERED) != 0, "ULW_ALPHA fallback must be WS_EX_LAYERED");
            Check((fex & WS_EX_NOREDIRECTIONBITMAP) == 0, "ULW_ALPHA fallback must not be NOREDIRECTIONBITMAP");
        }
        ClickMustReachTarget(cx, cy, countPath, "ULW_ALPHA fallback after disabling capture exclusion");
    }

    renderer.DestroyOverlayWindow();
    Check(!IsWindow(ov), "DestroyOverlayWindow must destroy the overlay window (no topmost overlay left behind)");
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    // Match FluidCursor.exe's Per-Monitor V2 DPI awareness so GetSystemMetrics, window rects,
    // SetCursorPos, and BitBlt(GetDC(nullptr)) all share exact 1:1 physical desktop coordinates
    // on HiDPI displays (e.g. 125%/150%/200% scaling).
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    if (argc >= 2 && std::wcscmp(argv[1], L"--click-target") == 0) {
        return RunTarget(argc, argv);
    }

    // --- Graceful skip when there is no interactive desktop (CI service session, locked PC). ---
    const int screenW = GetSystemMetrics(SM_CXSCREEN);
    const int screenH = GetSystemMetrics(SM_CYSCREEN);
    if (screenW < 800 || screenH < 600) {
        std::printf("SKIP: no usable interactive desktop (%dx%d)\n", screenW, screenH);
        return 0;
    }
    HDESK desk = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS | DESKTOP_SWITCHDESKTOP);
    if (!desk) {
        std::printf("SKIP: input desktop not accessible (locked workstation or non-interactive session), err=%lu\n", GetLastError());
        return 0;
    }
    CloseDesktop(desk);
    CursorRestore cursorRestore;
    if (!GetCursorPos(&cursorRestore.saved)) {
        std::printf("SKIP: no cursor position available (non-interactive desktop)\n");
        return 0;
    }
    cursorRestore.armed = true;
    CURSORINFO ci{ sizeof(ci) };
    if (!GetCursorInfo(&ci)) {
        std::printf("SKIP: GetCursorInfo failed (non-interactive desktop)\n");
        return 0;
    }

    const int TW = 360;
    const int TH = 260;
    const int TX = (screenW - TW) / 2;
    const int TY = (screenH - TH) / 2;
    const int CX = TX + TW / 2;
    const int CY = TY + TH / 2;

    wchar_t tmp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmp);
    ChildGuard child;
    child.dir = std::wstring(tmp) + L"fluidcursor_dcomp_click_" + std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(child.dir.c_str(), nullptr);
    const std::wstring countPath = child.dir + L"\\count.txt";
    const std::wstring readyPath = child.dir + L"\\ready.txt";

    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    std::wstring cmd = L"\"" + std::wstring(exePath) + L"\" --click-target \"" + countPath + L"\" \"" + readyPath + L"\" " +
                       std::to_wstring(TX) + L" " + std::to_wstring(TY) + L" " + std::to_wstring(TW) + L" " + std::to_wstring(TH);
    STARTUPINFOW si{ sizeof(si) };
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exePath, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        std::printf("SKIP: could not start the click target process, err=%lu\n", GetLastError());
        return 0;
    }
    child.process = pi.hProcess;
    child.pid = pi.dwProcessId;
    CloseHandle(pi.hThread);
    bool ready = false;
    for (int i = 0; i < 300; ++i) {
        if (FileExists(readyPath)) { ready = true; break; }
        Sleep(20);
    }
    if (!ready) {
        std::printf("SKIP: click target process did not become ready (no interactive desktop?)\n");
        return 0;
    }
    Sleep(150);

    // Control click BEFORE any overlay exists. If real input injection is unavailable in this
    // session (service desktop, UIPI-blocked, remote CI agent), skip instead of failing.
    const int controlBefore = ReadCount(countPath);
    SendLeftClick(CX, CY);
    const int controlAfter = ReadCount(countPath);
    if (controlAfter != controlBefore + 1) {
        std::printf("SKIP: real input injection not available in this session (control click: before=%d after=%d)\n",
                    controlBefore, controlAfter);
        return 0;
    }
    std::printf("control click reached the click target without any overlay (%d)\n", controlAfter);

    // Park the mouse far from the sampled area so no cursor overlay (this test's or the user's
    // running FluidCursor) sits inside the tile region during the visual check. Restored on exit.
    const int parkX = screenW / 2;
    const int parkY = 6;
    SetCursorPos(parkX, parkY);
    Sleep(800);

    RunScenario(true, CX, CY, parkX, parkY, countPath);
    RunScenario(false, CX, CY, parkX, parkY, countPath);

    if (gFailures == 0) {
        std::printf("PASS: Win10 DComp capture-exclusion overlay is click-through, keeps WDA_EXCLUDEFROMCAPTURE, and renders\n");
        return 0;
    }
    std::fprintf(stderr, "TOTAL FAILURES: %d\n", gFailures);
    return 1;
}
