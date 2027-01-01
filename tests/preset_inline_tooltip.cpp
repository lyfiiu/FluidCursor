// Regression test: the inline trailing buttons of a Fluent popup menu (the × delete and
// ↻ overwrite buttons of "My presets") show a small Fluent tooltip after the pointer rests
// on them, and the hint follows the pointer from one button to the other / hides when the
// pointer leaves the popup.
//
// The menu runs its own message loop on a worker thread (like TrackFluentPopupMenu in the
// app), while this thread drives the real cursor with SetCursorPos and inspects the popup
// and tooltip windows of the same process. The cursor position is restored afterwards.
#include "../src/fluent_menu.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

namespace {

std::atomic<HWND> g_menu{nullptr};
std::atomic<DWORD> g_workerTid{0};
std::atomic<bool> g_done{false};

LRESULT CALLBACK OwnerProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    return DefWindowProcW(hwnd, msg, wp, lp);
}

HWND FindWindowOfClass(const wchar_t* cls, bool visibleOnly) {
    struct Ctx { const wchar_t* cls; bool visibleOnly; HWND found; } ctx{cls, visibleOnly, nullptr};
    EnumWindows([](HWND h, LPARAM lp) -> BOOL {
        auto* c = reinterpret_cast<Ctx*>(lp);
        wchar_t name[64]{};
        GetClassNameW(h, name, 64);
        if (wcscmp(name, c->cls) != 0) return TRUE;
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid != GetCurrentProcessId()) return TRUE;
        if (c->visibleOnly && !IsWindowVisible(h)) return TRUE;
        c->found = h;
        return FALSE;
    }, reinterpret_cast<LPARAM>(&ctx));
    return ctx.found;
}

std::wstring WindowText(HWND h) {
    wchar_t buf[256]{};
    GetWindowTextW(h, buf, 256);
    return buf;
}

bool WaitFor(const std::function<bool()>& ok, int timeoutMs) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < deadline) {
        if (ok()) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
    return ok();
}

} // namespace

int main() {
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = OwnerProc;
    wc.hInstance = hInst;
    wc.lpszClassName = L"FcFluentTooltipOwner";
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        std::printf("FAIL: RegisterClassExW (%lu)\n", GetLastError());
        return 1;
    }

    std::thread worker([&] {
        g_workerTid.store(GetCurrentThreadId());
        HWND owner = CreateWindowExW(0, L"FcFluentTooltipOwner", L"", WS_OVERLAPPEDWINDOW,
                                     0, 0, 0, 0, nullptr, nullptr, hInst, nullptr);
        std::vector<fc::FluentMenuItem> items;
        auto row = fc::FluentMenuItem::Action(1, L"Probe preset", true);
        row.trailingId = 201;
        row.trailingGlyph = L'×';
        row.trailingDanger = true;
        row.trailingTooltip = L"Delete preset";
        row.trailingId2 = 101;
        row.trailingGlyph2 = L'↻';
        row.trailingTooltip2 = L"Overwrite preset";
        items.push_back(std::move(row));
        items.push_back(fc::FluentMenuItem::Action(300, L"+ Save current as new preset..."));
        fc::TrackFluentPopupMenu(owner, items, POINT{ 300, 300 }, false, 220);
        g_done.store(true);
        if (owner) DestroyWindow(owner);
    });

    HWND menu = nullptr;
    if (!WaitFor([&] { menu = FindWindowOfClass(L"FluidCursorFluentMenuClass", true); return menu != nullptr; }, 4000)) {
        std::printf("FAIL: menu window never appeared\n");
        PostThreadMessageW(g_workerTid.load(), WM_QUIT, 0, 0);
        worker.join();
        return 1;
    }
    // Let OpenPanel settle (show, z-order, first paint).
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

    POINT oldCursor{};
    GetCursorPos(&oldCursor);

    RECT cr{};
    GetClientRect(menu, &cr);
    POINT tl{ 0, 0 };
    ClientToScreen(menu, &tl);
    // Layout mirrors ComputePanelGeometry at 96 DPI (dpiOverride = 0 -> monitor DPI could
    // differ, so derive the button size from the actual client width instead).
    const int width = cr.right;
    const int dpi = static_cast<int>(GetDpiForWindow(menu));
    auto S = [&](int dip) { return MulDiv(dip, dpi, 96); };
    const int padX = S(5), padY = S(5), rowH = S(30), trailBtnW = S(26);
    const int rowTop = padY;
    const int rowBottom = rowTop + rowH;
    const int rx = (width - padX) - S(4);
    const int trail1Left = rx - trailBtnW;                 // × (rightmost)
    const int trail2Left = trail1Left - S(2) - trailBtnW;  // ↻ (to its left)
    const int cy = (rowTop + rowBottom) / 2;
    const POINT overwritePt{ tl.x + trail2Left + trailBtnW / 2, tl.y + cy };
    const POINT deletePt{ tl.x + trail1Left + trailBtnW / 2, tl.y + cy };
    const POINT outsidePt{ tl.x - 80, tl.y - 80 };

    auto tooltipText = [&]() -> std::wstring {
        HWND tip = FindWindowOfClass(L"FluidCursorFluentTooltipClass", true);
        return tip ? WindowText(tip) : std::wstring{};
    };
    auto moveTo = [&](POINT p) {
        SetCursorPos(p.x, p.y);
        // SetCursorPos alone sends no WM_MOUSEMOVE, and a real move is not guaranteed to
        // reach the popup in a headless test session. Post the same message the tracking
        // loop handles; it reads the real cursor position with GetCursorPos().
        PostMessageW(menu, WM_MOUSEMOVE, 0, 0);
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
    };

    int failures = 0;
    auto check = [&](bool ok, const char* what) {
        std::printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
        if (!ok) ++failures;
    };

    // 1. Resting on ↻ shows the overwrite hint after the delay.
    moveTo(overwritePt);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    check(tooltipText().empty(), "no hint before the hover delay elapses");
    const bool showedOverwrite = WaitFor([&] { return tooltipText() == L"Overwrite preset"; }, 3000);
    check(showedOverwrite, "↻ hover shows the Overwrite preset hint");

    // 2. Moving to × switches the hint (and waits for the delay again).
    moveTo(deletePt);
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    check(tooltipText().empty(), "hint hides immediately when moving to the other button");
    const bool showedDelete = WaitFor([&] { return tooltipText() == L"Delete preset"; }, 3000);
    check(showedDelete, "× hover shows the Delete preset hint");

    // 3. Leaving the menu hides the hint without needing another mouse message.
    moveTo(outsidePt);
    const bool hid = WaitFor([&] { return tooltipText().empty(); }, 2000);
    check(hid, "hint hides when the pointer leaves the menu");

    // 4. Resting on the row text (not a trailing button) never shows a hint.
    moveTo(POINT{ tl.x + S(40), tl.y + cy });
    std::this_thread::sleep_for(std::chrono::milliseconds(900));
    check(tooltipText().empty(), "row text hover shows no inline-button hint");

    SetCursorPos(oldCursor.x, oldCursor.y);

    // Dismiss with ESC and wait for the tracking loop to end.
    PostMessageW(menu, WM_KEYDOWN, VK_ESCAPE, 0);
    if (!WaitFor([&] { return g_done.load(); }, 3000)) {
        std::printf("FAIL: menu did not dismiss on ESC\n");
        PostThreadMessageW(g_workerTid.load(), WM_QUIT, 0, 0);
    }
    worker.join();
    return failures == 0 ? 0 : 1;
}
