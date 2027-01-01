// Regression test: a Fluent popup must be the topmost window the moment it opens.
//
// TrackFluentPopupMenu used to show the popup first and only then call
// SetForegroundWindow(owner). A topmost popup created with SW_SHOWNOACTIVATE
// while the process is NOT the foreground process lands at the bottom of the
// topmost band: below the taskbar and its tray overflow flyout. Measured on
// Windows 10 22H2 (19045), right-clicking the tray icon while Chrome was in
// front: menu z=57, Shell_TrayWnd z=26, NotifyIconOverflowWindow z=30 (all
// topmost, band 1). Only the next popup, after the process had become
// foreground, came out on top (z=19). The fix claims foreground for the owner
// BEFORE OpenPanel shows the menu.
//
// The test reproduces the precondition: a hidden owner window that was never
// shown (like FluidCursorHostWindowClass) plus an ordinary topmost "blocker"
// window standing in for the taskbar, shown without activation beforehand.
// It does not touch the real tray icon or the real taskbar, so it is safe to
// run anywhere.
#include "../src/fluent_menu.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>
#include <vector>

namespace {

std::atomic<bool> g_ready{false};
std::atomic<HWND> g_blocker{nullptr};
std::atomic<HWND> g_owner{nullptr};
std::atomic<HWND> g_menu{nullptr};
std::atomic<bool> g_done{false};
std::atomic<DWORD> g_workerTid{0};

LRESULT CALLBACK BlockerProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    return DefWindowProcW(hwnd, msg, wp, lp);
}

// Z-order rank among all top-level windows, 0 = topmost. -1 when not found.
int ZRank(HWND target) {
    int rank = 0;
    for (HWND h = GetTopWindow(nullptr); h != nullptr; h = GetWindow(h, GW_HWNDNEXT), ++rank) {
        if (h == target) return rank;
    }
    return -1;
}

HWND FindMenuWindow() {
    struct Ctx { HWND found; } ctx{nullptr};
    EnumWindows([](HWND h, LPARAM lp) -> BOOL {
        auto* c = reinterpret_cast<Ctx*>(lp);
        wchar_t cls[64]{};
        GetClassNameW(h, cls, 64);
        if (wcscmp(cls, L"FluidCursorFluentMenuClass") == 0 && IsWindowVisible(h)) {
            DWORD pid = 0;
            GetWindowThreadProcessId(h, &pid);
            if (pid == GetCurrentProcessId()) { c->found = h; return FALSE; }
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));
    return ctx.found;
}

} // namespace

int main() {
    HINSTANCE hInst = GetModuleHandleW(nullptr);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = BlockerProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"FcFluentMenuZOrderBlocker";
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        std::printf("FAIL: RegisterClassExW (%lu)\n", GetLastError());
        return 1;
    }

    // A real Windows app opens the tray popup from a hidden owner window
    // (FluidCursorHostWindowClass) that was never shown and is not foreground
    // when the user right-clicks the tray icon. The regression only reproduces
    // with such an owner; a nullptr owner is a different code path.
    WNDCLASSEXW ownerWc{};
    ownerWc.cbSize = sizeof(ownerWc);
    ownerWc.lpfnWndProc = BlockerProc;
    ownerWc.hInstance = hInst;
    ownerWc.lpszClassName = L"FcFluentMenuZOrderOwner";
    RegisterClassExW(&ownerWc);

    std::thread worker([&] {
        g_workerTid.store(GetCurrentThreadId());
        HWND owner = CreateWindowExW(
            0, L"FcFluentMenuZOrderOwner", L"", WS_OVERLAPPEDWINDOW,
            0, 0, 0, 0, nullptr, nullptr, hInst, nullptr);
        g_owner.store(owner);
        // Stand-in for a topmost shell window (taskbar / overflow flyout):
        // shown without activation, present before the menu is created.
        HWND blocker = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            L"FcFluentMenuZOrderBlocker", L"", WS_POPUP,
            60, 60, 80, 80, nullptr, nullptr, hInst, nullptr);
        g_blocker.store(blocker);
        if (blocker) {
            ShowWindow(blocker, SW_SHOWNOACTIVATE);
            SetWindowPos(blocker, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        }
        g_ready.store(true);

        std::vector<fc::FluentMenuItem> items;
        items.push_back(fc::FluentMenuItem::Action(1, L"Probe item"));
        items.push_back(fc::FluentMenuItem::Action(2, L"Probe item 2"));
        fc::TrackFluentPopupMenu(owner, items, POINT{300, 300}, false, 200);
        g_done.store(true);
    });

    // Wait for the blocker to exist, then for the menu to appear.
    for (int i = 0; i < 200 && !g_ready.load(); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));

    HWND menu = nullptr;
    for (int i = 0; i < 400 && !menu; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        menu = FindMenuWindow();
    }
    if (!menu) {
        std::printf("FAIL: menu window never appeared (blocker=%p)\n", (void*)g_blocker.load());
        PostThreadMessageW(g_workerTid.load(), WM_QUIT, 0, 0);
        worker.join();
        return 1;
    }
    // Let OpenPanel finish its show sequence, then measure the settled z-order.
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    HWND blocker = g_blocker.load();
    const int menuRank = ZRank(menu);
    const int blockerRank = ZRank(blocker);
    const bool above = menuRank >= 0 && blockerRank >= 0 && menuRank < blockerRank;
    std::printf("%s: menu z=%d, topmost blocker z=%d (menu must be above)\n",
                above ? "PASS" : "FAIL", menuRank, blockerRank);

    // Dismiss with ESC (handled by the tracking loop), with a WM_QUIT watchdog.
    PostMessageW(menu, WM_KEYDOWN, VK_ESCAPE, 0);
    for (int i = 0; i < 300 && !g_done.load(); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    if (!g_done.load()) {
        std::printf("FAIL: menu did not dismiss on ESC\n");
        PostThreadMessageW(g_workerTid.load(), WM_QUIT, 0, 0);
        worker.join();
        return 1;
    }
    worker.join();
    if (blocker) DestroyWindow(blocker);
    return above ? 0 : 1;
}
