// Regression test: the ↻ inline button of "My presets" (menu command 101..120) must ask
// before replacing a saved preset with the current appearance.
//
// SettingsUI::ConfirmOverwriteUserPreset() opens the app's Fluent message box
// (FluidCursorFluentMsgBoxClass, title "Overwrite preset", default button "No").
// The dialog is driven from a worker thread; this thread finds the dialog, presses
// Escape (No) and Left+Enter (Yes) and checks the config / undo history afterwards.
#include "../src/localization.h"
#include "../src/settings_ui.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <functional>
#include <string>
#include <thread>

namespace fc {
struct SettingsLayoutTest {
    static HWND FindDialog() {
        HWND found = nullptr;
        EnumWindows([](HWND h, LPARAM lp) -> BOOL {
            wchar_t cls[64]{};
            GetClassNameW(h, cls, 64);
            if (wcscmp(cls, L"FluidCursorFluentMsgBoxClass") == 0 && IsWindowVisible(h)) {
                DWORD pid = 0;
                GetWindowThreadProcessId(h, &pid);
                if (pid == GetCurrentProcessId()) {
                    *reinterpret_cast<HWND*>(lp) = h;
                    return FALSE;
                }
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&found));
        return found;
    }

    static bool WaitFor(const std::function<bool()>& ok, int timeoutMs) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
        while (std::chrono::steady_clock::now() < deadline) {
            if (ok()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
        return ok();
    }

    static SavedProfile MakePreset(const std::string& name, float arrowSize) {
        SavedProfile p{};
        p.valid = true;
        p.name = name;
        p.arrowSize = arrowSize;
        return p;
    }

    static int Run() {
        int failures = 0;
        auto check = [&](bool ok, const char* what) {
            std::printf("%s: %s\n", ok ? "PASS" : "FAIL", what);
            if (!ok) ++failures;
        };

        // --- 1. Escape / No: nothing changes, no config callback ---
        {
            SettingsUI panel;
            int saves = 0;
            panel.callbacks_.onConfigChanged = [&](const AppConfig&, bool) { ++saves; return true; };
            panel.currentCfg_.arrowSize = 42.0f;
            panel.currentCfg_.userPresets.clear();
            panel.currentCfg_.userPresets.push_back(MakePreset("Alpha", 10.0f));
            panel.committedCfg_ = panel.currentCfg_;
            const AppConfig before = panel.currentCfg_;
            const size_t historyBefore = panel.history_.size();

            bool result = true;
            std::thread worker([&] { result = panel.ConfirmOverwriteUserPreset(0); });
            HWND dlg = nullptr;
            const bool appeared = WaitFor([&] { dlg = FindDialog(); return dlg != nullptr; }, 5000);
            check(appeared, "overwrite asks with a Fluent dialog before replacing the preset");
            if (dlg) {
                wchar_t title[128]{};
                GetWindowTextW(dlg, title, 128);
                check(wcscmp(title, L"Overwrite preset") == 0, "dialog title is the overwrite prompt title");
                PostMessageW(dlg, WM_KEYDOWN, VK_ESCAPE, 0); // Escape = No (default button)
            } else {
                PostThreadMessageW(GetThreadId(worker.native_handle()), WM_QUIT, 0, 0);
            }
            worker.join();
            check(!result, "No leaves the preset untouched");
            check(panel.currentCfg_ == before, "config unchanged after No");
            check(saves == 0, "no config callback after No");
            check(panel.history_.size() == historyBefore, "undo history unchanged after No");
        }

        // --- 2. Yes: the preset is replaced by the current appearance, undoable ---
        {
            SettingsUI panel;
            int saves = 0;
            AppConfig savedCfg;
            panel.callbacks_.onConfigChanged = [&](const AppConfig& cfg, bool) {
                ++saves;
                savedCfg = cfg;
                return true;
            };
            panel.currentCfg_.arrowSize = 42.0f;
            panel.currentCfg_.userPresets.clear();
            panel.currentCfg_.userPresets.push_back(MakePreset("Alpha", 10.0f));
            panel.committedCfg_ = panel.currentCfg_;
            const size_t historyBefore = panel.history_.size();

            bool result = false;
            std::thread worker([&] { result = panel.ConfirmOverwriteUserPreset(0); });
            HWND dlg = nullptr;
            const bool appeared = WaitFor([&] { dlg = FindDialog(); return dlg != nullptr; }, 5000);
            check(appeared, "overwrite dialog appears for the Yes path");
            if (dlg) {
                // Default focus is "No" (MB_DEFBUTTON2); Left moves focus to "Yes".
                PostMessageW(dlg, WM_KEYDOWN, VK_LEFT, 0);
                PostMessageW(dlg, WM_KEYDOWN, VK_RETURN, 0);
            } else {
                PostThreadMessageW(GetThreadId(worker.native_handle()), WM_QUIT, 0, 0);
            }
            worker.join();
            check(result, "Yes reports the preset as replaced");
            check(saves == 1, "config callback runs once after Yes");
            check(savedCfg.userPresets.size() == 1, "preset count unchanged");
            check(savedCfg.userPresets[0].name == "Alpha", "preset name is kept");
            check(savedCfg.userPresets[0].arrowSize == 42.0f, "preset now holds the current appearance");
            check(panel.history_.size() == historyBefore + 1, "overwrite is one undo step");
            check(panel.history_.back().userPresets.size() == 1 &&
                  panel.history_.back().userPresets[0].arrowSize == 10.0f,
                  "undo history holds the preset as it was before the overwrite");
        }

        // --- 3. Out-of-range index: no dialog, no change ---
        {
            SettingsUI panel;
            panel.currentCfg_.userPresets.clear();
            panel.currentCfg_.userPresets.push_back(MakePreset("Alpha", 10.0f));
            const AppConfig before = panel.currentCfg_;
            const bool result = panel.ConfirmOverwriteUserPreset(5);
            check(!result && panel.currentCfg_ == before, "out-of-range index is rejected without a dialog");
        }

        // --- 4. Hot reload while the dialog is open: slot now holds another preset ---
        {
            SettingsUI panel;
            int saves = 0;
            panel.callbacks_.onConfigChanged = [&](const AppConfig&, bool) { ++saves; return true; };
            panel.currentCfg_.arrowSize = 42.0f;
            panel.currentCfg_.userPresets.clear();
            panel.currentCfg_.userPresets.push_back(MakePreset("Alpha", 10.0f));
            panel.committedCfg_ = panel.currentCfg_;

            bool result = true;
            std::thread worker([&] { result = panel.ConfirmOverwriteUserPreset(0); });
            HWND dlg = nullptr;
            const bool appeared = WaitFor([&] { dlg = FindDialog(); return dlg != nullptr; }, 5000);
            check(appeared, "overwrite dialog appears for the hot-reload path");
            if (dlg) {
                // Simulate config.json hot-reload replacing the slot's preset while the
                // prompt is open: the confirmed overwrite must not hit the new entry.
                panel.currentCfg_.userPresets[0].name = "Beta";
                panel.currentCfg_.userPresets[0].arrowSize = 20.0f;
                PostMessageW(dlg, WM_KEYDOWN, VK_LEFT, 0);
                PostMessageW(dlg, WM_KEYDOWN, VK_RETURN, 0);
            } else {
                PostThreadMessageW(GetThreadId(worker.native_handle()), WM_QUIT, 0, 0);
            }
            worker.join();
            check(!result, "overwrite is skipped when the slot changed while the prompt was open");
            check(saves == 0, "no config callback when the slot changed");
            check(panel.currentCfg_.userPresets[0].name == "Beta" &&
                  panel.currentCfg_.userPresets[0].arrowSize == 20.0f,
                  "the new preset in the slot is left untouched");
        }

        return failures == 0 ? 0 : 1;
    }
};
} // namespace fc

int main() {
    fc::i18n::Init(std::filesystem::path{});
    return fc::SettingsLayoutTest::Run();
}
