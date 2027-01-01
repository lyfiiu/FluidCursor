// Regression tests for the v2.8.0 named user-preset data layer (N1/N3/N4/N5) plus the same-file
// hardening (SameHex alpha, unknown enum keys, NaN through ClampConfig).
// Built and run by tests/run_user_preset_data.ps1; links only src/config.cpp.
#include "../src/config.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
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

bool HasPresetNamed(const fc::AppConfig& cfg, const std::string& name) {
    for (const auto& p : cfg.userPresets) {
        if (p.name == name) return true;
    }
    return false;
}

} // namespace

int main() {
    namespace fs = std::filesystem;
    g_dir = (fs::temp_directory_path() / (L"fc_user_preset_data_" + std::to_wstring(GetCurrentProcessId()))).wstring();
    std::error_code ec;
    fs::create_directories(g_dir, ec);

    // ---------------------------------------------------------------- N1
    // At the 20-preset cap a NEW name must be refused, never silently overwrite the last preset.
    {
        fc::AppConfig a{};
        a.ApplyPreset(fc::ThemePreset::Skydive);
        a.userPresets.clear();
        for (int k = 1; k <= 20; ++k) {
            const int idx = a.SaveOrUpdateUserPreset("p" + std::to_string(k));
            CHECK(idx == k - 1);
        }
        CHECK(a.userPresets.size() == 20);
        const std::string lastBefore = a.userPresets.back().name;
        const auto profileBefore = a.userPresets[19];
        const auto savedMirrorBefore = a.savedProfile;

        // Different appearance, brand-new name at the cap.
        a.ApplyPreset(fc::ThemePreset::Mist);
        a.arrowSize = 41.0f;
        const int idx = a.SaveOrUpdateUserPreset("p21");
        CHECK(idx == -1);
        CHECK(a.userPresets.size() == 20);
        CHECK(a.userPresets.back().name == lastBefore);
        CHECK(a.userPresets[19] == profileBefore);
        CHECK(a.savedProfile == savedMirrorBefore);
        CHECK(HasPresetNamed(a, "p20"));
        CHECK(!HasPresetNamed(a, "p21"));

        // Same-name update still works at the cap (intentional overwrite-by-name design).
        a.userPresets[0].basePreset = fc::ThemePreset::Mist;
        const int upd = a.SaveOrUpdateUserPreset("p1");
        CHECK(upd == 0);
        CHECK(a.userPresets.size() == 20);
        CHECK(a.userPresets[0].name == "p1");
        CHECK(std::abs(a.userPresets[0].arrowSize - 41.0f) < 0.01f);
        CHECK(a.savedProfile == a.userPresets[0]);
        // Names are trimmed before the existing-name match.
        CHECK(a.SaveOrUpdateUserPreset("   p2   ") == 1);
        CHECK(a.userPresets[1].name == "p2");
        // A blank name is a NEW auto name, so at the cap it is refused too (never overwrites).
        CHECK(a.SaveOrUpdateUserPreset("") == -1);
        CHECK(a.userPresets.size() == 20);
        CHECK(a.userPresets[0].name == "p1");
    }
    // Below the cap: blank name -> "Preset N", names truncated to 48 bytes.
    {
        fc::AppConfig a{};
        a.ApplyPreset(fc::ThemePreset::Invert);
        a.userPresets.clear();
        CHECK(a.SaveOrUpdateUserPreset("first") == 0);
        CHECK(a.SaveOrUpdateUserPreset("") == 1);
        CHECK(a.userPresets[1].name == "Preset 2");
        const std::string longName(60, 'z');
        CHECK(a.SaveOrUpdateUserPreset(longName) == 2);
        CHECK(a.userPresets[2].name.size() == 48);
    }

    // ---------------------------------------------------------------- N3
    // Applying a user preset must leave the app matching that preset (FindMatchingUserPreset),
    // including when the stored basePreset disagrees with the fields' built-in template.
    {
        fc::AppConfig a{};
        a.ApplyPreset(fc::ThemePreset::Skydive);
        a.userPresets.clear();
        a.basePreset = fc::ThemePreset::Mist; // stale/hand-edited stored base
        const int idx = a.SaveOrUpdateUserPreset("mine");
        const int before = a.FindMatchingUserPreset();
        CHECK(before == idx);
        fc::AppConfig b = a;
        CHECK(b.ApplyUserPreset(static_cast<size_t>(idx)));
        CHECK(b.FindMatchingUserPreset() == idx);
        CHECK(b.basePreset == fc::ThemePreset::Mist);
        CHECK(b.preset == fc::ThemePreset::Skydive); // label rederived, base kept
        // Applying again is idempotent and still matches.
        CHECK(b.ApplyUserPreset(static_cast<size_t>(idx)));
        CHECK(b.FindMatchingUserPreset() == idx);
    }
    // A preset saved from a Custom look (basePreset stays Custom's fallback) also still matches.
    {
        fc::AppConfig a{};
        a.ApplyPreset(fc::ThemePreset::Pure);
        a.arrowSize = 33.0f; // no longer any built-in template
        a.SyncPresetFromValues();
        CHECK(a.preset == fc::ThemePreset::Custom);
        a.userPresets.clear();
        const int idx = a.SaveOrUpdateUserPreset("custom look");
        CHECK(idx == 0);
        fc::AppConfig b = a;
        CHECK(b.ApplyUserPreset(0));
        CHECK(b.FindMatchingUserPreset() == 0);
    }
    // Legacy ApplySavedProfile path used by tests/config_and_skin.cpp:319.
    {
        fc::AppConfig c{};
        c.ApplyPreset(fc::ThemePreset::Skydive);
        c.arrowSize = 31.0f;
        c.SaveCurrentToProfile();
        c.ApplyPreset(fc::ThemePreset::Pure);
        CHECK(c.ApplySavedProfile());
        CHECK(c.CurrentProfile() == c.savedProfile);
    }

    // ---------------------------------------------------------------- N4
    // Empty / attribute-only profile objects must not load as valid profiles.
    {
        const std::wstring p = WriteJson(L"empty_obj.json",
            "{\"preset\":\"invert\",\"userPresets\":[{}],\"savedProfile\":{}}");
        fc::ConfigManager m(p);
        CHECK(m.Load());
        CHECK(m.Get().userPresets.empty());
        CHECK(!m.Get().savedProfile.valid);
    }
    {
        const std::wstring p = WriteJson(L"name_only.json",
            "{\"preset\":\"invert\",\"userPresets\":[{\"name\":\"x\"},{\"valid\":true},{\"bogus\":1}],"
            "\"savedProfile\":{\"name\":\"legacy\"}}");
        fc::ConfigManager m(p);
        CHECK(m.Load());
        CHECK(m.Get().userPresets.empty());
        CHECK(!m.Get().savedProfile.valid);
    }
    // A profile that has at least one real appearance field stays valid.
    {
        const std::wstring p = WriteJson(L"one_field.json",
            "{\"preset\":\"invert\",\"userPresets\":[{\"name\":\"x\",\"arrowSize\":31}]}");
        fc::ConfigManager m(p);
        CHECK(m.Load());
        CHECK(m.Get().userPresets.size() == 1);
        CHECK(m.Get().userPresets[0].valid);
        CHECK(m.Get().userPresets[0].name == "x");
        CHECK(std::abs(m.Get().userPresets[0].arrowSize - 31.0f) < 0.01f);
        CHECK(m.Get().savedProfile == m.Get().userPresets[0]);
    }
    // Empty entries mixed with valid ones are dropped, not counted against the 20 cap.
    {
        std::string json = "{\"preset\":\"invert\",\"userPresets\":[{},{\"name\":\"real\",\"arrowSize\":30},{}]";
        json += "}";
        const std::wstring p = WriteJson(L"mixed.json", json);
        fc::ConfigManager m(p);
        CHECK(m.Load());
        CHECK(m.Get().userPresets.size() == 1);
        CHECK(m.Get().userPresets[0].name == "real");
    }

    // ---------------------------------------------------------------- N5
    // savedProfile is only the legacy mirror of userPresets[0]; a disagreeing copy is discarded.
    {
        const std::wstring p = WriteJson(L"two_sources.json",
            "{\"preset\":\"invert\","
            "\"savedProfile\":{\"valid\":true,\"name\":\"X\",\"basePreset\":\"Invert\",\"arrowSize\":40},"
            "\"userPresets\":[{\"valid\":true,\"name\":\"Y\",\"basePreset\":\"Skydive\",\"arrowSize\":30}]}");
        fc::ConfigManager m(p);
        CHECK(m.Load());
        const fc::AppConfig& c = m.Get();
        CHECK(c.userPresets.size() == 1);
        CHECK(c.userPresets[0].name == "Y");
        CHECK(c.savedProfile.valid);
        CHECK(c.savedProfile == c.userPresets[0]); // mirror synced, savedProfile(X) gone
        CHECK(c.savedProfile.name == "Y");
        CHECK(std::abs(c.savedProfile.arrowSize - 30.0f) < 0.01f);
        // Save() writes both keys from the reconciled state.
        CHECK(m.Save());
        fc::ConfigManager m2(p);
        CHECK(m2.Load());
        CHECK(m2.Get().savedProfile == m2.Get().userPresets[0]);
    }
    // savedProfile present but userPresets empty array -> no mirror (authoritative empty).
    {
        const std::wstring p = WriteJson(L"empty_arr.json",
            "{\"preset\":\"invert\",\"savedProfile\":{\"arrowSize\":40},\"userPresets\":[]}");
        fc::ConfigManager m(p);
        CHECK(m.Load());
        CHECK(m.Get().userPresets.empty());
        CHECK(!m.Get().savedProfile.valid);
    }
    // Legacy file with only savedProfile still migrates into userPresets[0] (v2.7.0 one-time path).
    {
        const std::wstring p = WriteJson(L"legacy.json",
            "{\"preset\":\"invert\",\"savedProfile\":{\"basePreset\":\"Invert\","
            "\"customColor\":\"#2E3645\",\"customAccent\":\"#FFFFFF\",\"customTrailColor\":\"#EBF2FF\"}}");
        fc::ConfigManager m(p);
        CHECK(m.Load());
        CHECK(m.Get().savedProfile.valid);
        CHECK(m.Get().userPresets.size() == 1);
        CHECK(m.Get().userPresets[0].name == "Preset 1");
        CHECK(m.Get().savedProfile == m.Get().userPresets[0]);
    }

    // ---------------------------------------------------------------- SameHex
    // SameHex is file-local; exercise it through profile matching (colour identity).
    {
        fc::AppConfig base{};
        base.ApplyPreset(fc::ThemePreset::Skydive);
        base.userPresets.clear();
        base.SaveOrUpdateUserPreset("sky"); // Skydive accent #47A3FA
        fc::AppConfig accent = base;
        accent.customAccentHex = "#47A3FA00"; // alpha 0x00, not opaque
        accent.preset = fc::ThemePreset::Custom;
        CHECK(accent.FindMatchingUserPreset() == -1);
        fc::AppConfig shorthand = base;
        shorthand.customAccentHex = "#47A3FA";
        shorthand.preset = fc::ThemePreset::Custom;
        CHECK(shorthand.FindMatchingUserPreset() == 0);
        fc::AppConfig short3 = base;
        short3.customAccentHex = "#47A"; // 3-digit shorthand no longer equals #47A3FA
        short3.preset = fc::ThemePreset::Custom;
        CHECK(short3.FindMatchingUserPreset() == -1);
        fc::AppConfig opaque = base;
        opaque.customAccentHex = "#47A3FAFF"; // explicit opaque == 6-digit
        opaque.preset = fc::ThemePreset::Custom;
        CHECK(opaque.FindMatchingUserPreset() == 0);
    }
    // A built-in template is no longer detected when only alpha differs from its accent.
    {
        fc::AppConfig cfg{};
        cfg.ApplyPreset(fc::ThemePreset::Skydive);
        cfg.customAccentHex = "#47A3FA00";
        CHECK(cfg.DetectMatchingPreset() == fc::ThemePreset::Custom);
    }

    // ---------------------------------------------------------------- unknown enum keys
    // Unknown enum strings are ignored (default kept) instead of silently coercing to another value.
    {
        fc::AppConfig cfg{};
        cfg.cursorStyle = fc::CursorStyle::Dot;
        cfg.trailStyle = fc::TrailStyle::Neon;
        cfg.morphAnimation = fc::MorphAnimStyle::Spin;
        cfg.capsLockIndicatorPos = fc::CapsLockPos::Cursor;
        const std::wstring p = WriteJson(L"unknown_enum.json",
            "{\"language\":\"en\",\"preset\":\"bogus_preset\",\"cursorStyle\":\"bogus_style\","
            "\"trailStyle\":\"bogus_trail\",\"morphAnimation\":\"bogus_morph\","
            "\"capsLockIndicatorPos\":\"bogus_pos\",\"invertMode\":\"bogus_mode\"}");
        {
            fc::ConfigManager m(p);
            CHECK(m.Load());
            // Defaults are untouched for keys whose value cannot be parsed.
            CHECK(m.Get().cursorStyle == fc::CursorStyle::Skydive);
            CHECK(m.Get().trailStyle == fc::TrailStyle::Minimal);
            CHECK(m.Get().morphAnimation == fc::MorphAnimStyle::Spin); // unknown key ignored -> struct default
            CHECK(m.Get().capsLockIndicatorPos == fc::CapsLockPos::BottomCenter);
            // Unknown invertMode is ignored; the legacy realInvertCursor rule (preset Invert -> true)
            // then derives Color exactly as if the key had been absent.
            CHECK(m.Get().realInvertCursor);
            CHECK(m.Get().invertMode == fc::InvertMode::Color);
        }
        // Valid keys still parse (including the 5 valid presets and cursor/trail styles).
        const std::wstring p2 = WriteJson(L"known_enum.json",
            "{\"language\":\"en\",\"preset\":\"skydive\",\"cursorStyle\":\"dot\","
            "\"trailStyle\":\"neon\",\"morphAnimation\":\"spin\","
            "\"capsLockIndicatorPos\":\"cursor\",\"invertMode\":\"bw\"}");
        fc::ConfigManager m2(p2);
        CHECK(m2.Load());
        // The stored values win over the stored label: dot/neon/spin/BW is not the Skydive template,
        // so Load() reports Custom while keeping the file's base preset for the "· Edited" label.
        CHECK(m2.Get().preset == fc::ThemePreset::Custom);
        CHECK(m2.Get().basePreset == fc::ThemePreset::Skydive);
        CHECK(m2.Get().preset == m2.Get().DetectMatchingPreset());
        CHECK(m2.Get().cursorStyle == fc::CursorStyle::Dot);
        CHECK(m2.Get().trailStyle == fc::TrailStyle::Neon);
        CHECK(m2.Get().morphAnimation == fc::MorphAnimStyle::Spin);
        CHECK(m2.Get().capsLockIndicatorPos == fc::CapsLockPos::Cursor);
        CHECK(m2.Get().invertMode == fc::InvertMode::BW);
        // Public parsers keep their documented fallback behaviour.
        CHECK(fc::ParsePresetKey("nonsense") == fc::ThemePreset::Mist);
        CHECK(fc::ParseCursorStyleKey("nonsense") == fc::CursorStyle::Skydive);
    }

    // ---------------------------------------------------------------- NaN / Inf
    // Non-finite floats must never reach Save() as `nan`/`inf` (the strict JSON reader would
    // reject the whole file on the next start).
    {
        fc::AppConfig cfg{};
        const float qnan = std::numeric_limits<float>::quiet_NaN();
        cfg.arrowSize = qnan;
        cfg.glowWidth = qnan;
        cfg.trailOpacity = qnan;
        cfg.shakeMaxScale = qnan;
        cfg.remoteCursorScale = qnan;
        cfg.customSkinOffsetX = qnan;
        // NaN inside a saved profile too.
        cfg.SaveCurrentToProfile();
        cfg.savedProfile.arrowSize = qnan;
        cfg.savedProfile.trailWidth = qnan;
        cfg.userPresets.clear();
        cfg.userPresets.push_back(cfg.CurrentProfile());
        cfg.userPresets[0].arrowSize = qnan;
        fc::ConfigManager::ClampConfig(cfg);
        CHECK(std::isfinite(cfg.arrowSize));
        CHECK(std::isfinite(cfg.glowWidth));
        CHECK(std::isfinite(cfg.trailOpacity));
        CHECK(std::isfinite(cfg.shakeMaxScale));
        CHECK(std::isfinite(cfg.remoteCursorScale));
        CHECK(std::isfinite(cfg.customSkinOffsetX));
        CHECK(std::isfinite(cfg.savedProfile.arrowSize));
        CHECK(std::isfinite(cfg.savedProfile.trailWidth));
        CHECK(std::isfinite(cfg.userPresets[0].arrowSize));
        CHECK(std::abs(cfg.arrowSize - 22.0f) < 0.01f); // factory default restored

        // Infinities are non-finite too and fall back to the factory default (never serialize as inf).
        cfg.arrowSize = std::numeric_limits<float>::infinity();
        cfg.glowStrength = -std::numeric_limits<float>::infinity();
        fc::ConfigManager::ClampConfig(cfg);
        CHECK(cfg.arrowSize == 22.0f);
        CHECK(cfg.glowStrength == 0.14f);
    }
    // End-to-end: a NaN-laden in-memory config saves to valid JSON that reloads cleanly.
    {
        const std::wstring p = g_dir + L"\\nan_save.json";
        fc::ConfigManager mgr(p);
        fc::AppConfig cfg{};
        cfg.arrowSize = std::numeric_limits<float>::quiet_NaN();
        cfg.glowStrength = std::numeric_limits<float>::quiet_NaN();
        cfg.trailWidth = std::numeric_limits<float>::quiet_NaN();
        CHECK(mgr.UpdateConfig(cfg, true));
        std::string text;
        {
            std::ifstream ifs(p, std::ios::binary);
            text.assign((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        }
        CHECK(text.find("nan") == std::string::npos);
        CHECK(text.find("inf") == std::string::npos);
        fc::ConfigManager reload(p);
        CHECK(reload.Load());
        CHECK(std::abs(reload.Get().arrowSize - 22.0f) < 0.01f);
        CHECK(std::abs(reload.Get().trailWidth - 16.0f) < 0.01f);
    }

    fs::remove_all(g_dir, ec);
    std::printf("user_preset_data: all checks passed\n");
    return 0;
}
