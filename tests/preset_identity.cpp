// Regression tests for preset identity and the tray tooltip label (issue #7 + #3).
// #7: appearance identity must be decided by visual style fields only. Turning off the trail,
//     morph, breathing, motion blur, click pulse or shake-to-locate is a behaviour choice, so it
//     must NOT stop the current look (or a saved user preset) from matching its preset/template.
// #3: FormatActivePresetLabel() feeds the tray tooltip and must never fall back to the legacy
//     "<built-in name> + middle dot + Edited" wording; an edited built-in look is just "Custom".
// Built and run by tests/run_preset_identity.ps1; links only src/config.cpp.
#include "../src/localization.h"
#include "../src/config.h"

#include <cstdio>
#include <cstdlib>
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

constexpr fc::ThemePreset kBuiltins[] = {
    fc::ThemePreset::Mist,
    fc::ThemePreset::Skydive,
    fc::ThemePreset::Pure,
    fc::ThemePreset::Obsidian,
    fc::ThemePreset::Invert
};

constexpr int kSwitchCount = 6;
const char* const kSwitchNames[kSwitchCount] = {
    "enableTrail", "enableMorph", "breathingEffect",
    "physicsMotionBlur", "clickPulse", "shakeToLocate"
};

// Flips one behaviour toggle, leaving every visual style field untouched.
void FlipSwitch(fc::AppConfig& cfg, int index) {
    switch (index) {
    case 0: cfg.enableTrail = !cfg.enableTrail; break;
    case 1: cfg.enableMorph = !cfg.enableMorph; break;
    case 2: cfg.breathingEffect = !cfg.breathingEffect; break;
    case 3: cfg.physicsMotionBlur = !cfg.physicsMotionBlur; break;
    case 4: cfg.clickPulse = !cfg.clickPulse; break;
    default: cfg.shakeToLocate = !cfg.shakeToLocate; break;
    }
}

void FlipAllSwitches(fc::AppConfig& cfg) {
    for (int i = 0; i < kSwitchCount; ++i) FlipSwitch(cfg, i);
}

bool ContainsEdited(const std::wstring& label) {
    return label.find(L"Edited") != std::wstring::npos;
}

} // namespace

int main() {
    int checks = 0;
    auto check = [&checks](bool cond, const char* what) {
        ++checks;
        if (!cond) std::fprintf(stderr, "  ^ while checking: %s\n", what);
        return cond;
    };

    // ------------------------------------------------------------------ #7 built-in templates
    // A built-in look must keep matching its template after any behaviour toggle changes.
    for (fc::ThemePreset p : kBuiltins) {
        fc::AppConfig base{};
        base.ApplyPreset(p);
        if (!check(base.DetectMatchingPreset() == p, "pristine template detects itself")) return 1;

        for (int i = 0; i < kSwitchCount; ++i) {
            fc::AppConfig flipped = base;
            FlipSwitch(flipped, i);
            if (!check(flipped.DetectMatchingPreset() == p,
                       (std::string("DetectMatchingPreset after flipping ") + kSwitchNames[i]).c_str())) {
                std::fprintf(stderr, "  preset=%d toggle=%s detected=%d\n", static_cast<int>(p),
                             kSwitchNames[i], static_cast<int>(flipped.DetectMatchingPreset()));
                return 1;
            }
            // The UI re-derives the label after every edit; it must stay on the same preset.
            flipped.SyncPresetFromValues();
            if (!check(flipped.preset == p,
                       (std::string("SyncPresetFromValues keeps preset after flipping ") + kSwitchNames[i]).c_str())) {
                std::fprintf(stderr, "  preset=%d toggle=%s preset became %d\n", static_cast<int>(p),
                             kSwitchNames[i], static_cast<int>(flipped.preset));
                return 1;
            }
        }

        fc::AppConfig all = base;
        FlipAllSwitches(all);
        if (!check(all.DetectMatchingPreset() == p, "all behaviour toggles flipped together still detect the template")) {
            std::fprintf(stderr, "  preset=%d detected=%d\n", static_cast<int>(p),
                         static_cast<int>(all.DetectMatchingPreset()));
            return 1;
        }
    }

    // Visual style fields (including the particle / slash / speed-colour switches) still define
    // identity, so relaxing the behaviour toggles must not make detection always succeed.
    for (fc::ThemePreset p : kBuiltins) {
        for (int variant = 0; variant < 4; ++variant) {
            fc::AppConfig edit{};
            edit.ApplyPreset(p);
            switch (variant) {
            case 0: edit.arrowOpacity -= 0.01f; break;
            case 1: edit.trailWidth += 0.5f; break;
            case 2: edit.customTrailHex = (edit.customTrailHex == "#000000") ? "#000001" : "#000000"; break;
            default: edit.sparkParticles = !edit.sparkParticles; break;
            }
            if (!check(edit.DetectMatchingPreset() == fc::ThemePreset::Custom,
                       "visual style change still breaks template identity")) {
                std::fprintf(stderr, "  preset=%d variant=%d detected=%d\n", static_cast<int>(p), variant,
                             static_cast<int>(edit.DetectMatchingPreset()));
                return 1;
            }
        }
    }

    // ------------------------------------------------------------- #7 saved user presets
    // A preset saved over a built-in template must keep matching after behaviour toggles change.
    for (fc::ThemePreset p : kBuiltins) {
        fc::AppConfig saved{};
        saved.ApplyPreset(p);
        saved.userPresets.clear();
        const int idx = saved.SaveOrUpdateUserPreset("mine");
        if (!check(idx == 0, "user preset saved")) return 1;
        if (!check(saved.FindMatchingUserPreset() == idx, "fresh user preset matches")) return 1;

        for (int i = 0; i < kSwitchCount; ++i) {
            fc::AppConfig flipped = saved;
            FlipSwitch(flipped, i);
            if (!check(flipped.FindMatchingUserPreset() == idx,
                       (std::string("FindMatchingUserPreset after flipping ") + kSwitchNames[i]).c_str())) {
                std::fprintf(stderr, "  preset=%d toggle=%s index=%d\n", static_cast<int>(p),
                             kSwitchNames[i], flipped.FindMatchingUserPreset());
                return 1;
            }
        }

        // Saving the same look again after toggling must update the existing entry, not add one.
        fc::AppConfig again = saved;
        again.enableTrail = !again.enableTrail;
        if (!check(again.SaveOrUpdateUserPreset("mine") == idx,
                   "re-saving after a behaviour toggle updates the same preset")) {
            return 1;
        }
        if (!check(again.userPresets.size() == 1, "no duplicate preset appended")) return 1;
    }

    // A preset saved from a hand-tuned look keeps matching too.
    {
        fc::AppConfig tuned{};
        tuned.ApplyPreset(fc::ThemePreset::Pure);
        tuned.arrowSize += 3.0f;
        tuned.SyncPresetFromValues();
        if (!check(tuned.DetectMatchingPreset() == fc::ThemePreset::Custom, "tuned look is Custom")) return 1;
        tuned.userPresets.clear();
        if (!check(tuned.SaveOrUpdateUserPreset("tuned") == 0, "tuned preset saved")) return 1;
        fc::AppConfig flipped = tuned;
        flipped.enableMorph = false;
        flipped.clickPulse = false;
        if (!check(flipped.FindMatchingUserPreset() == 0, "tuned preset still matches after behaviour toggles")) return 1;
    }

    // ------------------------------------------------ #3 tray tooltip label has no "Edited"
    // An edited built-in look (visual change, base preset still the built-in) reads "Custom".
    for (fc::ThemePreset p : kBuiltins) {
        fc::AppConfig edited{};
        edited.ApplyPreset(p);
        edited.arrowSize += 4.0f;
        if (!check(edited.DetectMatchingPreset() == fc::ThemePreset::Custom, "edited look is Custom")) return 1;
        if (!check(edited.basePreset == p, "edited look keeps its base preset")) return 1;
        const std::wstring label = edited.FormatActivePresetLabel();
        if (!check(!ContainsEdited(label), "edited built-in label has no Edited suffix")) {
            std::fprintf(stderr, "  preset=%d label=%ls\n", static_cast<int>(p), label.c_str());
            return 1;
        }
        if (!check(label == fc::i18n::Tr(L"Custom"), "edited built-in look is labelled Custom")) {
            std::fprintf(stderr, "  preset=%d label=%ls\n", static_cast<int>(p), label.c_str());
            return 1;
        }
    }

    // A look that still matches a built-in after a behaviour toggle shows that built-in's name.
    for (fc::ThemePreset p : kBuiltins) {
        fc::AppConfig cfg{};
        cfg.ApplyPreset(p);
        cfg.enableTrail = !cfg.enableTrail;
        cfg.breathingEffect = !cfg.breathingEffect;
        const std::wstring label = cfg.FormatActivePresetLabel();
        if (!check(!ContainsEdited(label), "matched built-in label has no Edited suffix")) return 1;
        if (!check(label == fc::PresetDisplayName(p), "matched built-in label is the preset name")) {
            std::fprintf(stderr, "  preset=%d label=%ls expected=%ls\n", static_cast<int>(p), label.c_str(),
                         fc::PresetDisplayName(p));
            return 1;
        }
    }

    // A saved user preset keeps its own name in the tooltip after a behaviour toggle.
    {
        fc::AppConfig cfg{};
        cfg.ApplyPreset(fc::ThemePreset::Mist);
        cfg.userPresets.clear();
        if (!check(cfg.SaveOrUpdateUserPreset("my look") == 0, "label preset saved")) return 1;
        fc::AppConfig flipped = cfg;
        flipped.enableMorph = false;
        flipped.shakeToLocate = true;
        const std::wstring label = flipped.FormatActivePresetLabel();
        if (!check(!ContainsEdited(label), "user preset label has no Edited suffix")) return 1;
        if (!check(label == L"my look", "user preset label is the preset name")) {
            std::fprintf(stderr, "  label=%ls\n", label.c_str());
            return 1;
        }
    }

    // An unrecognised look with no base preset falls back to "Custom".
    {
        fc::AppConfig cfg{};
        cfg.basePreset = fc::ThemePreset::Custom;
        cfg.arrowSize += 9.0f;
        const std::wstring label = cfg.FormatActivePresetLabel();
        if (!check(!ContainsEdited(label), "base-less custom label has no Edited suffix")) return 1;
        if (!check(label == fc::i18n::Tr(L"Custom"), "base-less custom label is Custom")) {
            std::fprintf(stderr, "  label=%ls\n", label.c_str());
            return 1;
        }
    }

    // ------------------------------------------------- ApplyPreset still applies the template
    // This PR only changes identity comparison: applying a built-in must still overwrite the
    // behaviour toggles with the template's own values.
    {
        fc::AppConfig cfg{};
        cfg.enableTrail = false;
        cfg.enableMorph = false;
        cfg.breathingEffect = true;
        cfg.physicsMotionBlur = true;
        cfg.clickPulse = false;
        cfg.shakeToLocate = true;
        cfg.ApplyPreset(fc::ThemePreset::Obsidian);
        if (!check(cfg.enableTrail && cfg.enableMorph, "ApplyPreset restores enableTrail/enableMorph")) return 1;
        if (!check(!cfg.breathingEffect && !cfg.physicsMotionBlur, "ApplyPreset restores breathing/physics toggles")) return 1;
        if (!check(cfg.clickPulse && !cfg.shakeToLocate, "ApplyPreset restores clickPulse/shakeToLocate")) return 1;
        if (!check(cfg.preset == fc::ThemePreset::Obsidian, "ApplyPreset sets the preset identity")) return 1;
    }

    std::printf("preset_identity tests passed (%d checks)\n", checks);
    return 0;
}
