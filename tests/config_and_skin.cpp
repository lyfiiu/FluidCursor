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

        // Atomic save + reload + offset clamp
        fc::ConfigManager mgr(portableResolved);
        fc::AppConfig cfg{};
        cfg.customSkinOffsetX = -18.0f;
        cfg.customSkinOffsetY = 27.0f;
        cfg.excludeFromCapture = false;
        mgr.UpdateConfig(cfg, true);

        fc::ConfigManager mgr2(portableResolved);
        CHECK(mgr2.Load());
        CHECK(std::abs(mgr2.Get().customSkinOffsetX - (-18.0f)) < 0.01f);
        CHECK(std::abs(mgr2.Get().customSkinOffsetY - 27.0f) < 0.01f);
        CHECK(!mgr2.Get().excludeFromCapture);

        fc::AppConfig outOfRange{};
        outOfRange.customSkinOffsetX = 999.0f;
        outOfRange.customSkinOffsetY = -999.0f;
        fc::ConfigManager::ClampConfig(outOfRange);
        CHECK(outOfRange.customSkinOffsetX == 60.0f);
        CHECK(outOfRange.customSkinOffsetY == -60.0f);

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
