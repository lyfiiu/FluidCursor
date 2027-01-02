// Regression test for #59 (excludeFromCapture default false) and #61
// (%APPDATA% Program Files config routing, atomic save, customSkinOffsetX/Y,
// and cold-start PNG skin loading on a thread without pre-initialized COM).
#include "../src/config.h"
#include "../src/custom_skin.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>

namespace {
bool CheckImpl(bool cond, const char* expr, const char* file, int line) {
    if (!cond) {
        std::fprintf(stderr, "FAIL %s:%d: %s\n", file, line, expr);
    }
    return cond;
}
} // namespace
#define CHECK(c) (CheckImpl(static_cast<bool>(c), #c, __FILE__, __LINE__) || (std::exit(1), false))

int main() {
    namespace fs = std::filesystem;

    // 1. #59: excludeFromCapture defaults to false for NVIDIA Instant Replay compatibility
    {
        fc::AppConfig def{};
        CHECK(!def.excludeFromCapture);
        CHECK(def.customSkinOffsetX == 0.0f);
        CHECK(def.customSkinOffsetY == 0.0f);
    }

    // 2. #61a: Program Files routes to %APPDATA%\FluidCursor\config.json; writable temp dir stays portable
    {
        wchar_t pfBuf[MAX_PATH]{};
        DWORD n = GetEnvironmentVariableW(L"ProgramFiles", pfBuf, MAX_PATH);
        if (n > 0 && n < MAX_PATH) {
            std::wstring pfDir = std::wstring(pfBuf) + L"\\FluidCursor";
            std::wstring resolved = fc::ConfigManager::ResolveConfigPath(pfDir);
            std::wstring appDir = fc::ConfigManager::GetAppDataDirectory();
            CHECK(!appDir.empty());
            CHECK(resolved == appDir + L"\\config.json");
        }

        fs::path tmpDir = fs::temp_directory_path() / (L"fc_cfg_test_" + std::to_wstring(GetCurrentProcessId()));
        std::error_code ec;
        fs::create_directories(tmpDir, ec);
        std::wstring portableResolved = fc::ConfigManager::ResolveConfigPath(tmpDir.wstring());
        CHECK(portableResolved == (tmpDir / L"config.json").wstring());

        // Atomic save + reload + offset clamp + SavedProfile round-trip without key leakage
        fc::ConfigManager mgr(portableResolved);
        fc::AppConfig cfg{};
        cfg.cursorStyle = fc::CursorStyle::PaperPlane;
        cfg.trailStyle = fc::TrailStyle::Neon;
        cfg.arrowSize = 31.0f;
        cfg.customColorHex = "#112233";
        cfg.customSkinOffsetX = -18.0f;
        cfg.customSkinOffsetY = 27.0f;
        cfg.excludeFromCapture = false;
        cfg.invertMode = fc::InvertMode::BW;
        cfg.realInvertCursor = true;
        cfg.rainbowCursor = false;
        cfg.SaveCurrentToProfile();
        CHECK(cfg.savedProfile.valid);
        CHECK(cfg.savedProfile.invertMode == fc::InvertMode::BW);
        CHECK(!cfg.savedProfile.rainbowCursor);

        // Switch to a different preset + rainbowCursor after saving profile; root config must reflect the new settings,
        // NOT leak fields from savedProfile on reload!
        cfg.ApplyPreset(fc::ThemePreset::Obsidian);
        cfg.rainbowCursor = true;
        cfg.invertMode = fc::InvertMode::Off;
        cfg.realInvertCursor = false;
        CHECK(cfg.cursorStyle == fc::CursorStyle::Classic);
        mgr.UpdateConfig(cfg, true);

        fc::ConfigManager mgr2(portableResolved);
        CHECK(mgr2.Load());
        CHECK(mgr2.Get().cursorStyle == fc::CursorStyle::Classic);
        CHECK(mgr2.Get().rainbowCursor);
        CHECK(mgr2.Get().invertMode == fc::InvertMode::Off);
        CHECK(!mgr2.Get().realInvertCursor);
        CHECK(std::abs(mgr2.Get().customSkinOffsetX - (-18.0f)) < 0.01f);
        CHECK(std::abs(mgr2.Get().customSkinOffsetY - 27.0f) < 0.01f);
        CHECK(!mgr2.Get().excludeFromCapture);
        CHECK(mgr2.Get().savedProfile.valid);
        CHECK(mgr2.Get().savedProfile.cursorStyle == fc::CursorStyle::PaperPlane);
        CHECK(mgr2.Get().savedProfile.trailStyle == fc::TrailStyle::Neon);
        CHECK(mgr2.Get().savedProfile.invertMode == fc::InvertMode::BW);
        CHECK(!mgr2.Get().savedProfile.rainbowCursor);
        CHECK(std::abs(mgr2.Get().savedProfile.arrowSize - 31.0f) < 0.01f);

        fc::AppConfig restored = mgr2.Get();
        CHECK(restored.ApplySavedProfile());
        CHECK(restored.cursorStyle == fc::CursorStyle::PaperPlane);
        CHECK(restored.trailStyle == fc::TrailStyle::Neon);
        CHECK(restored.invertMode == fc::InvertMode::BW);
        CHECK(restored.realInvertCursor);
        CHECK(!restored.rainbowCursor);
        CHECK(std::abs(restored.arrowSize - 31.0f) < 0.01f);
        CHECK(restored.customColorHex == "#112233");

        // ResetToDefaults must keep the user's saved profile intact
        mgr2.ResetToDefaults();
        CHECK(mgr2.Get().savedProfile.valid);
        CHECK(mgr2.Get().savedProfile.cursorStyle == fc::CursorStyle::PaperPlane);

        fc::AppConfig outOfRange{};
        outOfRange.customSkinOffsetX = 999.0f;
        outOfRange.customSkinOffsetY = -999.0f;
        fc::ConfigManager::ClampConfig(outOfRange);
        CHECK(outOfRange.customSkinOffsetX == 60.0f);
        CHECK(outOfRange.customSkinOffsetY == -60.0f);

        // 2b. Review Bug 1: Truncated/broken JSON must NOT wipe active config or savedProfile,
        // pauses auto-save, and EnsureFileExistsForOpen() must NOT clobber the user's broken file!
        {
            fc::ConfigManager brokenMgr(portableResolved);
            CHECK(brokenMgr.Load());
            CHECK(brokenMgr.Get().savedProfile.valid);
            const auto prevCursor = brokenMgr.Get().cursorStyle;
            const auto prevSavedCursor = brokenMgr.Get().savedProfile.cursorStyle;

            const std::string brokenJson = "{\"arrowSize\": 45, \"language\": \"";
            {
                std::ofstream ofs(portableResolved, std::ios::binary | std::ios::trunc);
                ofs.write(brokenJson.data(), static_cast<std::streamsize>(brokenJson.size()));
            }
            CHECK(!brokenMgr.Load());
            CHECK(brokenMgr.IsAutoSavePaused());
            CHECK(brokenMgr.Get().cursorStyle == prevCursor);
            CHECK(brokenMgr.Get().savedProfile.valid);
            CHECK(brokenMgr.Get().savedProfile.cursorStyle == prevSavedCursor);

            // Auto-save paused: normal Save() refuses to clobber broken config.json
            CHECK(!brokenMgr.Save(false));
            CHECK(!brokenMgr.ResetToDefaults());
            CHECK(brokenMgr.IsAutoSavePaused());
            // EnsureFileExistsForOpen() MUST NOT overwrite an existing broken file!
            CHECK(brokenMgr.EnsureFileExistsForOpen());
            {
                std::ifstream ifs(portableResolved, std::ios::binary);
                std::string onDisk((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
                CHECK(onDisk == brokenJson);
            }

            // Explicit forceOverwrite recovers cleanly and resumes auto-save
            CHECK(brokenMgr.Save(true));
            CHECK(!brokenMgr.IsAutoSavePaused());
            CHECK(!brokenMgr.PollHotReload()); // No self-reload after an explicit retry.
            brokenMgr.Mutable().clickPulse = !brokenMgr.Get().clickPulse;
            CHECK(brokenMgr.Save());
            CHECK(!brokenMgr.PollHotReload());
            // A busy portable file must report failure without switching storage.
            HANDLE lock = CreateFileW(portableResolved.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
            CHECK(lock != INVALID_HANDLE_VALUE);
            const auto appData = tmpDir / L"fakeAppData";
            wchar_t prior[MAX_PATH]{};
            const DWORD priorSize = GetEnvironmentVariableW(L"APPDATA", prior, MAX_PATH);
            CHECK(priorSize < MAX_PATH && SetEnvironmentVariableW(L"APPDATA", appData.c_str()));
            const bool wrote = brokenMgr.Save();
            CHECK(SetEnvironmentVariableW(L"APPDATA", priorSize ? prior : nullptr));
            CloseHandle(lock);
            CHECK(!wrote && brokenMgr.LastSaveFailed() && brokenMgr.Path() == portableResolved);
            CHECK(!fs::exists(appData / L"FluidCursor" / L"config.json"));
            CHECK(brokenMgr.Save() && !brokenMgr.LastSaveFailed());
        }

        // 2c. Review Bug 1b: Unknown top-level JSON fields survive Load -> Save -> Load round-trip,
        // and partial valid JSON produces identical defaults on cold-start vs hot-reload.
        {
            const std::string withUnknown =
                "{\n"
                "  \"arrowSize\": 28,\n"
                "  \"capsLockIndicator\": true,\n"
                "  \"capsLockIndicatorPos\": \"cursor\",\n"
                "  \"userNote\": {\"nested\": [1, 2, \"keep\"], \"ok\": true}\n"
                "}\n";
            {
                std::ofstream ofs(portableResolved, std::ios::binary | std::ios::trunc);
                ofs.write(withUnknown.data(), static_cast<std::streamsize>(withUnknown.size()));
            }
            fc::ConfigManager coldMgr(portableResolved);
            CHECK(coldMgr.Load());
            CHECK(std::abs(coldMgr.Get().arrowSize - 28.0f) < 0.01f);
            CHECK(coldMgr.Get().capsLockIndicator);
            CHECK(coldMgr.Get().capsLockIndicatorPos == fc::CapsLockPos::Cursor);

            // Hot-reload from a previously customized state with the same partial JSON gives identical defaults
            fc::ConfigManager hotMgr(portableResolved);
            fc::AppConfig customized{};
            customized.cursorStyle = fc::CursorStyle::Lightning;
            customized.rainbowCursor = true;
            customized.morphFullSpeed = 2400.0f;
            hotMgr.Mutable() = customized;
            CHECK(hotMgr.Load());
            CHECK(hotMgr.Get().cursorStyle == coldMgr.Get().cursorStyle);
            CHECK(hotMgr.Get().rainbowCursor == coldMgr.Get().rainbowCursor);
            CHECK(std::abs(hotMgr.Get().morphFullSpeed - coldMgr.Get().morphFullSpeed) < 0.01f);

            // Save & verify unknown field is preserved verbatim
            fc::AppConfig edited = coldMgr.Get();
            edited.arrowSize = 30.0f;
            CHECK(coldMgr.UpdateConfig(edited, true));
            {
                std::ifstream ifs(portableResolved, std::ios::binary);
                std::string savedText((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
                CHECK(savedText.find("\"userNote\"") != std::string::npos);
                CHECK(savedText.find("\"nested\"") != std::string::npos);
            }
            fc::ConfigManager reloadMgr(portableResolved);
            CHECK(reloadMgr.Load());
            CHECK(std::abs(reloadMgr.Get().arrowSize - 30.0f) < 0.01f);
            CHECK(reloadMgr.Get().capsLockIndicator);
            CHECK(reloadMgr.Get().capsLockIndicatorPos == fc::CapsLockPos::Cursor);
        }

        // 2d. Review Bug 2: Single-parameter edit on Invert default must NOT jump ResolveTheme() colors!
        {
            fc::AppConfig base{};
            CHECK(base.preset == fc::ThemePreset::Invert);
            CHECK(base.basePreset == fc::ThemePreset::Invert);
            const fc::ThemeColors before = base.ResolveTheme();

            fc::AppConfig edited = base;
            edited.arrowSize = 23.0f;
            edited.SyncPresetFromValues();
            CHECK(edited.preset == fc::ThemePreset::Custom);
            CHECK(edited.basePreset == fc::ThemePreset::Invert);
            const fc::ThemeColors after = edited.ResolveTheme();
            CHECK(std::abs(before.arrowFill.r - after.arrowFill.r) < 0.0001f);
            CHECK(std::abs(before.arrowFill.g - after.arrowFill.g) < 0.0001f);
            CHECK(std::abs(before.arrowFill.b - after.arrowFill.b) < 0.0001f);
            CHECK(std::abs(before.trailCore.r - after.trailCore.r) < 0.0001f);
            CHECK(std::abs(before.trailCore.g - after.trailCore.g) < 0.0001f);
            CHECK(std::abs(before.trailCore.b - after.trailCore.b) < 0.0001f);
            CHECK(std::abs(before.trailEdge.r - after.trailEdge.r) < 0.0001f);
            CHECK(std::abs(before.trailAlphaScale - after.trailAlphaScale) < 0.0001f);
            CHECK(std::abs(before.glowBoost - after.glowBoost) < 0.0001f);
        }

        // 2e. Review Bug 3: SavedProfile & ApplyPreset cover full visual/motion fields including morphFullSpeed, arrowOpacity, shakeToLocate
        {
            fc::AppConfig c{};
            c.morphFullSpeed = 1650.0f;
            c.arrowOpacity = 0.72f;
            c.shakeToLocate = true;
            c.glowWidth = 1.8f;
            c.customGlowColor2Hex = "#AA55FF";
            c.SaveCurrentToProfile();
            CHECK(c.savedProfile.valid);
            CHECK(std::abs(c.savedProfile.morphFullSpeed - 1650.0f) < 0.01f);
            CHECK(std::abs(c.savedProfile.arrowOpacity - 0.72f) < 0.001f);
            CHECK(c.savedProfile.shakeToLocate);

            // ApplyPreset must reset morphFullSpeed back to preset value (1050)
            c.ApplyPreset(fc::ThemePreset::Invert);
            CHECK(std::abs(c.morphFullSpeed - 1050.0f) < 0.01f);
            CHECK(c.ApplySavedProfile());
            CHECK(std::abs(c.morphFullSpeed - 1650.0f) < 0.01f);
            CHECK(std::abs(c.arrowOpacity - 0.72f) < 0.001f);
            CHECK(c.shakeToLocate);
            CHECK(c.customGlowColor2Hex == "#AA55FF");
        }

        // 2f. Review Phase 2: Shared strict hotkey table (accepts Space/Home/Delete/F9, rejects Crtl+M / bare M / Ctrl++M / Ctrl+A+B)
        {
            UINT mods = 0, vk = 0;
            CHECK(fc::ConfigManager::ParseHotkeySpec("Ctrl+Space", mods, vk) && mods == (MOD_CONTROL | MOD_NOREPEAT) && vk == VK_SPACE);
            CHECK(fc::ConfigManager::ParseHotkeySpec("Alt+Home", mods, vk) && mods == (MOD_ALT | MOD_NOREPEAT) && vk == VK_HOME);
            CHECK(fc::ConfigManager::ParseHotkeySpec("Ctrl+Shift+Delete", mods, vk) && mods == (MOD_CONTROL | MOD_SHIFT | MOD_NOREPEAT) && vk == VK_DELETE);
            CHECK(fc::ConfigManager::ParseHotkeySpec("F9", mods, vk) && mods == MOD_NOREPEAT && vk == VK_F9);
            CHECK(fc::ConfigManager::VkToHotkeyName(VK_SPACE) == "Space");
            CHECK(fc::ConfigManager::VkToHotkeyName(VK_HOME) == "Home");
            CHECK(fc::ConfigManager::VkToHotkeyName(VK_DELETE) == "Delete");
            CHECK(fc::ConfigManager::VkToHotkeyName(VK_OEM_3) == "`");

            CHECK(!fc::ConfigManager::ParseHotkeySpec("Crtl+M", mods, vk));
            CHECK(!fc::ConfigManager::ParseHotkeySpec("M", mods, vk));
            CHECK(!fc::ConfigManager::ParseHotkeySpec("Ctrl++M", mods, vk));
            CHECK(!fc::ConfigManager::ParseHotkeySpec("Ctrl+A+B", mods, vk));
            CHECK(!fc::ConfigManager::ParseHotkeySpec("Ctrl+", mods, vk));
            CHECK(!fc::ConfigManager::ParseHotkeySpec("", mods, vk));
        }

        // Even a one-step edit should be marked as edited. Profile restore must
        // preserve engine, application exclusions and keyboard preferences.
        {
            fc::AppConfig base;
            for (const auto preset : {fc::ThemePreset::Mist, fc::ThemePreset::Skydive, fc::ThemePreset::Pure,
                                      fc::ThemePreset::Obsidian, fc::ThemePreset::Invert}) {
                base.ApplyPreset(preset);
                auto edit = base;
                edit.arrowOpacity -= 0.01f;
                CHECK(edit.DetectMatchingPreset() == fc::ThemePreset::Custom);
                edit = base;
                edit.trailWidth += 0.5f;
                CHECK(edit.DetectMatchingPreset() == fc::ThemePreset::Custom);
                edit = base;
                edit.morphFullSpeed += 1;
                CHECK(edit.DetectMatchingPreset() == fc::ThemePreset::Custom);
                edit = base;
                edit.customTrailHex.back() = edit.customTrailHex.back() == 'F' ? 'E' : 'F';
                CHECK(edit.DetectMatchingPreset() == fc::ThemePreset::Custom);
            }
            base.customSkinPath = "user.cur";
            base.customSkinOffsetX = 17;
            base.SaveCurrentToProfile();
            base.ApplyPreset(fc::ThemePreset::Pure);
            CHECK(base.customSkinPath == "user.cur" && base.customSkinOffsetX == 17);
            base.disabledProcesses = {"editor.exe"};
            base.toggleHotkey = "Ctrl+F2";
            base.hardwareCursorMode = true;
            CHECK(base.ApplySavedProfile() && base.CurrentProfile() == base.savedProfile);
            CHECK(base.disabledProcesses.size() == 1 && base.toggleHotkey == "Ctrl+F2" && base.hardwareCursorMode);
        }

        // 2g. Issue #87: Switching default Invert to Fixed Color with white/light colors must
        // restore v2.5.2 soft colored glow/shadow (never stale dark Invert shadow or dark trail outline).
        {
            fc::AppConfig whiteFixed{};
            CHECK(whiteFixed.basePreset == fc::ThemePreset::Invert);
            whiteFixed.invertMode = fc::InvertMode::Off;
            whiteFixed.realInvertCursor = false;
            whiteFixed.rainbowCursor = false;
            whiteFixed.customColorHex = "#FFFFFF";
            whiteFixed.customAccentHex = "#FFFFFF";
            whiteFixed.customTrailHex = "#FFFFFF";
            whiteFixed.SyncPresetFromValues();
            const fc::ThemeColors wt = whiteFixed.ResolveTheme();
            CHECK(std::abs(wt.arrowShadow.r - 0.45f) < 0.01f);
            CHECK(std::abs(wt.arrowShadow.g - 0.45f) < 0.01f);
            CHECK(std::abs(wt.arrowShadow.b - 0.45f) < 0.01f);
            CHECK(std::abs(wt.arrowShadow.a - 0.28f) < 0.01f);
            CHECK(std::abs(wt.trailEdge.r - 1.0f) < 0.01f);
            CHECK(std::abs(wt.trailEdge.g - 1.0f) < 0.01f);
            CHECK(std::abs(wt.trailEdge.b - 1.0f) < 0.01f);
            CHECK(std::abs(wt.trailEdge.a - 0.48f) < 0.01f);

            fc::AppConfig cyanFixed{};
            cyanFixed.invertMode = fc::InvertMode::Off;
            cyanFixed.realInvertCursor = false;
            cyanFixed.rainbowCursor = false;
            cyanFixed.customColorHex = "#F2FAFF";
            cyanFixed.customAccentHex = "#47A3FA";
            cyanFixed.customTrailHex = "#B8E3FF";
            cyanFixed.SyncPresetFromValues();
            const fc::ThemeColors ct = cyanFixed.ResolveTheme();
            CHECK(ct.arrowShadow.b > ct.arrowShadow.r + 0.25f);
            CHECK(std::abs(ct.arrowShadow.a - 0.28f) < 0.01f);
            CHECK(ct.trailEdge.b > ct.trailEdge.r + 0.50f);
            CHECK(std::abs(ct.trailEdge.a - 0.48f) < 0.01f);

            // Default Invert with active invertMode keeps crisp dual-polarity outline/shadow
            fc::AppConfig defInvert{};
            const fc::ThemeColors inv = defInvert.ResolveTheme();
            CHECK(inv.arrowShadow.a > 0.40f && inv.arrowShadow.a > wt.arrowShadow.a + 0.10f);
            CHECK(inv.trailEdge.r < 0.15f && inv.trailEdge.g < 0.15f && inv.trailEdge.b < 0.20f);

            // v2.9 customizable shadow: 0% disables completely, custom hex overrides color, blur clamps
            fc::AppConfig noShadow = whiteFixed;
            noShadow.shadowOpacity = 0.0f;
            CHECK(noShadow.ResolveTheme().arrowShadow.a <= 0.001f);

            fc::AppConfig customShadow = whiteFixed;
            customShadow.customShadowHex = "#3366CC";
            customShadow.shadowOpacity = 0.65f;
            const fc::ThemeColors cs = customShadow.ResolveTheme();
            CHECK(std::abs(cs.arrowShadow.r - 0.20f) < 0.02f);
            CHECK(std::abs(cs.arrowShadow.g - 0.40f) < 0.02f);
            CHECK(std::abs(cs.arrowShadow.b - 0.80f) < 0.02f);
            CHECK(std::abs(cs.arrowShadow.a - 0.65f) < 0.01f);

            // #112 customizable click ripple strength & independent color
            CHECK(std::abs(ct.clickColor.a - 1.0f) < 0.01f);
            CHECK(std::abs(ct.clickColor.r - ct.trailCore.r) < 0.01f &&
                  std::abs(ct.clickColor.b - ct.trailCore.b) < 0.01f);
            fc::AppConfig customClick = cyanFixed;
            customClick.clickPulseStrength = 2.15f;
            customClick.customClickColorHex = "#FF6600";
            const fc::ThemeColors cc = customClick.ResolveTheme();
            CHECK(std::abs(cc.clickColor.r - 1.0f) < 0.02f);
            CHECK(std::abs(cc.clickColor.g - 0.40f) < 0.02f);
            CHECK(std::abs(cc.clickColor.b - 0.0f) < 0.02f);
            CHECK(std::abs(cc.clickColor.a - 2.15f) < 0.01f);
        }

        fs::remove_all(tmpDir, ec);
    }

    // 3. #61b: Cold-start PNG skin decode on a brand-new thread with NO CoInitializeEx called beforehand
    {
        // Minimal valid 2x2 opaque RGBA PNG
        static const uint8_t kTinyPng[] = {
            0x89,0x50,0x4E,0x47,0x0D,0x0A,0x1A,0x0A,
            0x00,0x00,0x00,0x0D,0x49,0x48,0x44,0x52,
            0x00,0x00,0x00,0x02,0x00,0x00,0x00,0x02,
            0x08,0x06,0x00,0x00,0x00,0x72,0xB6,0x0D,0x24,
            0x00,0x00,0x00,0x16,0x49,0x44,0x41,0x54,
            0x78,0x9C,0x63,0xF8,0xCF,0xC0,0xF0,0x1F,
            0x04,0x19,0x18,0x18,0x18,0xFE,0x03,0x01,
            0x00,0x00,0x4D,0xF8,0x07,0xF9,0xAE,0x3E,0x77,0x64,
            0x00,0x00,0x00,0x00,0x49,0x45,0x4E,0x44,
            0xAE,0x42,0x60,0x82
        };
        fs::path pngPath = fs::temp_directory_path() / (L"fc_skin_cold_" + std::to_wstring(GetCurrentProcessId()) + L".png");
        {
            std::ofstream ofs(pngPath, std::ios::binary | std::ios::trunc);
            ofs.write(reinterpret_cast<const char*>(kTinyPng), sizeof(kTinyPng));
        }

        bool loadedOnFreshThread = false;
        int w = 0, h = 0;
        std::thread worker([&]() {
            fc::CustomSkinManager skin;
            if (skin.LoadFromPath(pngPath.wstring())) {
                if (const fc::SkinFrame* fr = skin.SampleFrame(fc::CursorShape::Arrow, 0.0f)) {
                    loadedOnFreshThread = true;
                    w = fr->width;
                    h = fr->height;
                }
            }
        });
        worker.join();
        std::error_code ec;
        fs::remove(pngPath, ec);
        CHECK(loadedOnFreshThread);
        CHECK(w == 2 && h == 2);
    }

    std::puts("config_and_skin tests passed");
    return 0;
}
