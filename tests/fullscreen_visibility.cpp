// cl /std:c++20 /EHsc /utf-8 /DUNICODE /D_UNICODE /O2 /MT tests\fullscreen_visibility.cpp
#include "../src/cursor_visibility.h"
#include <cstdio>
#include <cstdlib>

// Explicit checks remain active in Release builds (/DNDEBUG).
namespace {
bool CheckImpl(bool condition, const char* expression, const char* file, int line) {
    if (!condition) {
        std::fprintf(stderr, "FAIL %s:%d: %s\n", file, line, expression);
    }
    return condition;
}
}
#define CHECK(condition) \
    (CheckImpl(static_cast<bool>(condition), #condition, __FILE__, __LINE__) || (std::exit(1), false))

using fc::IsShellUiWindowClass;
using fc::IsShellUiCoreWindow;

int main() {
    // Windows 11 full-screen Start / Task View (observed: explorer.exe,
    // MultitaskingViewFrame, 0,0,2560,1440, no caption) must not pause the
    // overlay as if it were a full-screen game.
    CHECK(IsShellUiWindowClass(L"MultitaskingViewFrame"));
    CHECK(IsShellUiWindowClass(L"TaskSwitcherWnd"));
    CHECK(IsShellUiWindowClass(L"Progman"));
    CHECK(IsShellUiWindowClass(L"WorkerW"));
    CHECK(IsShellUiWindowClass(L"Shell_TrayWnd"));
    CHECK(IsShellUiWindowClass(L"Shell_SecondaryTrayWnd"));

    // A real full-screen game and ordinary application windows are not
    // shell surfaces and must keep the existing pauseInFullscreen behavior.
    CHECK(!IsShellUiWindowClass(L"UnrealWindow"));
    CHECK(!IsShellUiWindowClass(L"Chrome_WidgetWin_1"));
    CHECK(!IsShellUiWindowClass(L"ApplicationFrameWindow"));
    CHECK(!IsShellUiWindowClass(L""));
    CHECK(!IsShellUiWindowClass(L"MultitaskingViewFrameEx"));

    // Windows 11 Win+Tab Task View: explorer.exe's captionless full-screen
    // Windows.UI.Core.CoreWindow titled "Task View" (window band 5) must not
    // pause the overlay as a full-screen game. The same window class is used
    // by real UWP applications, so only the explorer host is excluded.
    CHECK(IsShellUiCoreWindow(L"Windows.UI.Core.CoreWindow", L"explorer.exe"));
    CHECK(IsShellUiCoreWindow(L"Windows.UI.Core.CoreWindow", L"explorer"));
    CHECK(!IsShellUiCoreWindow(L"Windows.UI.Core.CoreWindow", L"Microsoft.Media.Player.exe"));
    CHECK(!IsShellUiCoreWindow(L"Windows.UI.Core.CoreWindow", L"TextInputHost.exe"));
    CHECK(!IsShellUiCoreWindow(L"Windows.UI.Core.CoreWindow", L"SomeUwpGame.exe"));
    CHECK(!IsShellUiCoreWindow(L"UnrealWindow", L"explorer.exe"));
    CHECK(!IsShellUiCoreWindow(L"Windows.UI.Core.CoreWindow", L""));
    CHECK(!IsShellUiCoreWindow(L"Windows.UI.Core.CoreWindowEx", L"explorer.exe"));
    CHECK(!IsShellUiCoreWindow(L"", L"explorer.exe"));

    std::puts("full-screen shell UI class exclusions passed");
    return 0;
}
