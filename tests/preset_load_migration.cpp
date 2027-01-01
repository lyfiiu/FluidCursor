// Regression tests for two config.cpp Load() defects:
//   1. Load() must re-derive "preset" from the stored values, so a stale explicit "preset" in a
//      hand-edited or legacy file can never survive (basePreset is preserved when the result is
//      Custom, which is what the tray label renders as "<base> · Edited").
//   2. Files written before v2.6 have no "basePreset" and still carry the v2.5.x built-in HEX
//      defaults. Those exact values are migrated to the current templates (root config, every
//      userPresets entry and the legacy savedProfile) while user-picked colours stay untouched.
// Built and run by tests/run_preset_load_migration.ps1; links only src/config.cpp.
#include "../src/config.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>

namespace {
bool CheckImpl(bool cond, const char* expr, const char* file, int line) {
    if (!cond) {
        std::fprintf(stderr, "FAIL %s:%d: %s\n", file, line, expr);
    }
    return cond;
}
} // namespace
#define CHECK(c) (CheckImpl(static_cast<bool>(c), #c, __FILE__, __LINE__) || (std::exit(1), false))

namespace {

std::wstring g_dir;

std::wstring WriteJson(const wchar_t* name, const std::string& json) {
    const std::wstring path = g_dir + L"\\" + name;
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    ofs.write(json.data(), static_cast<std::streamsize>(json.size()));
    return path;
}

std::string ReadText(const std::wstring& path) {
    std::ifstream ifs(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
}

std::string Quote(const std::string& hex) { return "\"" + hex + "\""; }

void ReplaceAll(std::string& text, const std::string& from, const std::string& to) {
    if (from == to) return;
    size_t pos = 0;
    while ((pos = text.find(from, pos)) != std::string::npos) {
        text.replace(pos, from.size(), to);
        pos += to.size();
    }
}

// Drops the line holding the first "basePreset" key so the file looks like a pre-v2.6 config,
// which is exactly the shape the legacy HEX migration targets.
void StripFirstBasePresetLine(std::string& text) {
    const std::string key = "\"basePreset\"";
    const size_t at = text.find(key);
    if (at == std::string::npos) return;
    size_t lineStart = text.rfind('\n', at);
    lineStart = (lineStart == std::string::npos) ? 0 : lineStart + 1;
    size_t lineEnd = text.find('\n', at);
    lineEnd = (lineEnd == std::string::npos) ? text.size() : lineEnd + 1;
    text.erase(lineStart, lineEnd - lineStart);
}

void StripAllBasePresetLines(std::string& text) {
    while (text.find("\"basePreset\"") != std::string::npos) {
        const size_t before = text.size();
        StripFirstBasePresetLine(text);
        if (text.size() == before) break;
    }
}

// What a fresh Save() of one built-in preset looks like in the current version.
std::string CanonicalJson(fc::ThemePreset p) {
    const std::wstring path = g_dir + L"\\canonical.json";
    {
        fc::ConfigManager mgr(path);
        fc::AppConfig cfg{};
        cfg.ApplyPreset(p);
        CHECK(mgr.UpdateConfig(cfg, true));
    }
    std::string text = ReadText(path);
    std::error_code ec;
    std::filesystem::remove(path, ec);
    return text;
}

} // namespace

int main() {
    namespace fs = std::filesystem;
    g_dir = (fs::temp_directory_path() / (L"fc_preset_load_" + std::to_wstring(GetCurrentProcessId()))).wstring();
    std::error_code ec;
    fs::create_directories(g_dir, ec);

    // ---------------------------------------------------------------- #1 stale explicit preset
    // The stored values are the identity. A partial file whose "preset" disagrees with its fields
    // must not keep that label (it used to survive because Load() only synced when the key was
    // absent from the file).
    {
        const std::wstring p = WriteJson(L"stale_preset.json", "{\"preset\":\"invert\",\"trailWidth\":9.25}");
        fc::ConfigManager m(p);
        CHECK(m.Load());
        CHECK(m.Get().preset == fc::ThemePreset::Custom);
        CHECK(m.Get().preset == m.Get().DetectMatchingPreset());
        CHECK(m.Get().basePreset == fc::ThemePreset::Invert);
        CHECK(std::abs(m.Get().trailWidth - 9.25f) < 0.001f);
    }
    // A config that really matches a built-in template still reports that preset.
    {
        const std::wstring p = WriteJson(L"consistent.json", CanonicalJson(fc::ThemePreset::Pure));
        fc::ConfigManager m(p);
        CHECK(m.Load());
        CHECK(m.Get().preset == fc::ThemePreset::Pure);
        CHECK(m.Get().basePreset == fc::ThemePreset::Pure);
        CHECK(m.Get().preset == m.Get().DetectMatchingPreset());
    }

    // ---------------------------------------------------------------- #2 root HEX migration
    struct LegacyHexes {
        fc::ThemePreset preset;
        const char* color;
        const char* accent;
        const char* trail;
    };
    // Exact v2.5.0/v2.5.1/v2.5.2 MakePresetTemplate() colours (git show v2.5.2:src/config.cpp).
    const LegacyHexes kLegacy[] = {
        {fc::ThemePreset::Mist, "#E3E8F2", "#4B5568", "#A8B2C2"},
        {fc::ThemePreset::Pure, "#F5F3FF", "#7C5CFF", "#67E8F9"},
        {fc::ThemePreset::Obsidian, "#1E222B", "#FFFFFF", "#3D4454"},
        {fc::ThemePreset::Invert, "#1E222B", "#FFFFFF", "#3D4454"},
    };
    for (const auto& legacy : kLegacy) {
        fc::AppConfig tpl{};
        tpl.ApplyPreset(legacy.preset);
        std::string text = CanonicalJson(legacy.preset);
        StripFirstBasePresetLine(text); // pre-v2.6 files carry no basePreset anywhere
        ReplaceAll(text, Quote(tpl.customColorHex), Quote(legacy.color));
        ReplaceAll(text, Quote(tpl.customAccentHex), Quote(legacy.accent));
        ReplaceAll(text, Quote(tpl.customTrailHex), Quote(legacy.trail));
        const std::wstring p = WriteJson(L"legacy_hex.json", text);
        fc::ConfigManager m(p);
        CHECK(m.Load());
        const fc::AppConfig& c = m.Get();
        CHECK(c.customColorHex == tpl.customColorHex);
        CHECK(c.customAccentHex == tpl.customAccentHex);
        CHECK(c.customTrailHex == tpl.customTrailHex);
        CHECK(c.DetectMatchingPreset() == legacy.preset); // no longer Custom
        CHECK(c.preset == legacy.preset);
    }

    // A colour the user picked must survive even when another colour of the same file is migrated.
    {
        fc::AppConfig tpl{};
        tpl.ApplyPreset(fc::ThemePreset::Mist);
        std::string text = CanonicalJson(fc::ThemePreset::Mist);
        StripFirstBasePresetLine(text);
        ReplaceAll(text, Quote(tpl.customAccentHex), Quote("#4B5568")); // old default -> migrated
        ReplaceAll(text, Quote(tpl.customColorHex), Quote("#123456"));  // user colour -> kept
        const std::wstring p = WriteJson(L"custom_hex.json", text);
        fc::ConfigManager m(p);
        CHECK(m.Load());
        CHECK(m.Get().customColorHex == "#123456");
        CHECK(m.Get().customAccentHex == tpl.customAccentHex);
        CHECK(m.Get().DetectMatchingPreset() == fc::ThemePreset::Custom);
    }

    // ------------------------------------- #2 root migration for files that already have basePreset
    // v2.6/v2.7 wrote "basePreset" but only migrated the Invert pair and only for files without it,
    // so the v2.5.x built-in colours survive inside an upgraded file. Their identity is the stored
    // base preset, which must be migrated exactly like a pre-v2.6 file.
    for (const auto& legacy : kLegacy) {
        fc::AppConfig tpl{};
        tpl.ApplyPreset(legacy.preset);
        std::string text = CanonicalJson(legacy.preset); // root "basePreset" line stays in place
        ReplaceAll(text, Quote(tpl.customColorHex), Quote(legacy.color));
        ReplaceAll(text, Quote(tpl.customAccentHex), Quote(legacy.accent));
        ReplaceAll(text, Quote(tpl.customTrailHex), Quote(legacy.trail));
        const std::wstring p = WriteJson(L"legacy_hex_with_base.json", text);
        fc::ConfigManager m(p);
        CHECK(m.Load());
        const fc::AppConfig& c = m.Get();
        CHECK(c.basePreset == legacy.preset);
        CHECK(c.customColorHex == tpl.customColorHex);
        CHECK(c.customAccentHex == tpl.customAccentHex);
        CHECK(c.customTrailHex == tpl.customTrailHex);
        CHECK(c.DetectMatchingPreset() == legacy.preset); // no longer Custom
        CHECK(c.preset == legacy.preset);
    }

    // ...and a user colour still survives in such a file.
    {
        fc::AppConfig tpl{};
        tpl.ApplyPreset(fc::ThemePreset::Mist);
        std::string text = CanonicalJson(fc::ThemePreset::Mist);
        ReplaceAll(text, Quote(tpl.customAccentHex), Quote("#4B5568")); // old default -> migrated
        ReplaceAll(text, Quote(tpl.customColorHex), Quote("#123456"));  // user colour -> kept
        const std::wstring p = WriteJson(L"custom_hex_with_base.json", text);
        fc::ConfigManager m(p);
        CHECK(m.Load());
        CHECK(m.Get().customColorHex == "#123456");
        CHECK(m.Get().customAccentHex == tpl.customAccentHex);
        CHECK(m.Get().basePreset == fc::ThemePreset::Mist);
        CHECK(m.Get().DetectMatchingPreset() == fc::ThemePreset::Custom);
    }

    // ---------------------------------------------------------------- #2 userPresets migration
    {
        fc::AppConfig cfg{};
        cfg.ApplyPreset(fc::ThemePreset::Mist);
        cfg.userPresets.clear();
        CHECK(cfg.SaveOrUpdateUserPreset("legacy mist") == 0);
        cfg.customAccentHex = "#123456"; // a decision the user made by hand
        CHECK(cfg.SaveOrUpdateUserPreset("hand tuned") == 1);

        const std::wstring p = g_dir + L"\\user_presets.json";
        {
            fc::ConfigManager writer(p);
            CHECK(writer.UpdateConfig(cfg, true));
        }
        fc::AppConfig tpl{};
        tpl.ApplyPreset(fc::ThemePreset::Mist);
        std::string text = ReadText(p);
        StripFirstBasePresetLine(text);
        ReplaceAll(text, Quote(tpl.customAccentHex), Quote("#4B5568"));
        WriteJson(L"user_presets.json", text);

        fc::ConfigManager m(p);
        CHECK(m.Load());
        const fc::AppConfig& c = m.Get();
        CHECK(c.userPresets.size() == 2);
        CHECK(c.userPresets[0].name == "legacy mist");
        CHECK(c.userPresets[0].customAccentHex == tpl.customAccentHex);
        CHECK(c.userPresets[1].name == "hand tuned");
        CHECK(c.userPresets[1].customAccentHex == "#123456");
        CHECK(c.savedProfile == c.userPresets[0]);
    }

    // ------------------------------------------- #2 legacy single savedProfile -> userPresets[0]
    // A pre-v2.8 file only has savedProfile and no basePreset anywhere; the record inherits the
    // file's own preset as its migration identity.
    {
        fc::AppConfig cfg{};
        cfg.ApplyPreset(fc::ThemePreset::Obsidian);
        cfg.userPresets.clear();
        cfg.SaveCurrentToProfile();
        const std::wstring p = g_dir + L"\\legacy_profile.json";
        {
            fc::ConfigManager writer(p);
            CHECK(writer.UpdateConfig(cfg, true));
        }
        fc::AppConfig tpl{};
        tpl.ApplyPreset(fc::ThemePreset::Obsidian);
        std::string text = ReadText(p);
        StripAllBasePresetLines(text);
        ReplaceAll(text, Quote(tpl.customColorHex), Quote("#1E222B"));
        ReplaceAll(text, Quote(tpl.customAccentHex), Quote("#FFFFFF"));
        ReplaceAll(text, Quote(tpl.customTrailHex), Quote("#3D4454"));
        WriteJson(L"legacy_profile.json", text);

        fc::ConfigManager m(p);
        CHECK(m.Load());
        const fc::AppConfig& c = m.Get();
        CHECK(c.userPresets.size() == 1);
        CHECK(c.userPresets[0].name == "Preset 1");
        CHECK(c.userPresets[0].customColorHex == tpl.customColorHex);
        CHECK(c.userPresets[0].customAccentHex == tpl.customAccentHex);
        CHECK(c.userPresets[0].customTrailHex == tpl.customTrailHex);
        CHECK(c.savedProfile == c.userPresets[0]);
        CHECK(c.customColorHex == tpl.customColorHex);
        CHECK(c.DetectMatchingPreset() == fc::ThemePreset::Obsidian);
    }

    fs::remove_all(g_dir, ec);
    std::printf("preset_load_migration: all checks passed\n");
    return 0;
}
