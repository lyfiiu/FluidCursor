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

using fc::IsShellHostProcessName;
using fc::IsShellUiWindowClass;

int main() {
    // Windows 11 full-screen Start / Task View / Alt+Tab surfaces must not
    // pause the overlay as if they were full-screen games.
    CHECK(IsShellUiWindowClass(L"MultitaskingViewFrame"));
    CHECK(IsShellUiWindowClass(L"TaskSwitcherWnd"));
    CHECK(IsShellUiWindowClass(L"TaskSwitcherOverlayWnd"));
    CHECK(IsShellUiWindowClass(L"XamlExplorerHostIslandWindow"));
    CHECK(IsShellUiWindowClass(L"Progman"));
    CHECK(IsShellUiWindowClass(L"WorkerW"));
    CHECK(IsShellUiWindowClass(L"Shell_TrayWnd"));
    CHECK(IsShellUiWindowClass(L"Shell_SecondaryTrayWnd"));

    // Windows Shell host processes (Search, Quick Settings, Start, IME, Explorer)
    // host captionless full-monitor CoreWindow backdrops and are never games.
    CHECK(IsShellHostProcessName(L"explorer.exe"));
    CHECK(IsShellHostProcessName(L"SearchHost.exe"));
    CHECK(IsShellHostProcessName(L"searchhost.exe"));
    CHECK(IsShellHostProcessName(L"StartMenuExperienceHost.exe"));
    CHECK(IsShellHostProcessName(L"ShellExperienceHost.exe"));
    CHECK(IsShellHostProcessName(L"ShellHost.exe"));
    CHECK(IsShellHostProcessName(L"TextInputHost.exe"));
    CHECK(!IsShellHostProcessName(L"Valorant.exe"));
    CHECK(!IsShellHostProcessName(L"Cyberpunk2077.exe"));

    // A real full-screen game and ordinary application windows are not
    // shell surfaces and must keep the existing pauseInFullscreen behavior.
    CHECK(!IsShellUiWindowClass(L"UnrealWindow"));
    CHECK(!IsShellUiWindowClass(L"Chrome_WidgetWin_1"));
    CHECK(!IsShellUiWindowClass(L"ApplicationFrameWindow"));
    CHECK(!IsShellUiWindowClass(L""));
    CHECK(!IsShellUiWindowClass(L"MultitaskingViewFrameEx"));

    std::puts("full-screen shell UI class exclusions passed");
    return 0;
}
